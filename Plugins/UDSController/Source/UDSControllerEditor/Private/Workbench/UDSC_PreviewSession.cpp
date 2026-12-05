// Copyright @Cooker Dev

#include "Workbench/UDSC_PreviewSession.h"

#include "Data/UDSC_SkyWeatherProfile.h"
#include "Editor.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Solvers/UDSC_ProfileBindings.h"
#include "Solvers/UDSC_ReflectionCache.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Types/UDSC_ClimateTypes.h"
#include "UObject/Package.h"
#include "UObject/UObjectBase.h"
#include "UObject/UnrealType.h"

FUDSC_PreviewSession::~FUDSC_PreviewSession()
{
	UnbindEditorDelegates();
	OnSessionRestored.Clear();
	OnSessionEnded.Clear();
	if (UObjectInitialized())
	{
		if (bActive) End();
		DesignSettings.Reset();
	}
}

const UUDSC_UserSettings* FUDSC_PreviewSession::GetDesignSettings()
{
	if (!DesignSettings.IsValid())
	{
		UUDSC_UserSettings* Neutral = NewObject<UUDSC_UserSettings>(GetTransientPackage(), NAME_None, RF_Transient);
		// NewObject 会读取项目配置，这里显式设为中性值，保证预览不受玩家画质设置缩放。
		Neutral->ParticleDensityScale = 1.0f;
		Neutral->bEnableVolumetricFog = true;
		Neutral->VolumetricFogIntensity = 1.0f;
		Neutral->CloudSpeedScale = 1.0f;
		Neutral->bReduceLightningFlashes = false;
		Neutral->ScreenShakeScale = 1.0f;
		Neutral->bEnableMaterialWeatherEffects = true;
		Neutral->MaterialWetnessIntensity = 1.0f;
		Neutral->bEnableTemperatureVisualEffects = true;
		Neutral->CollisionQuality = 2;
		DesignSettings.Reset(Neutral);
	}
	return DesignSettings.Get();
}

UWorld* FUDSC_PreviewSession::GetWorld() const
{
	return World.Get();
}

UUDSC_ControlSubsystem* FUDSC_PreviewSession::GetControl() const
{
	UWorld* W = World.Get();
	return IsValid(W) ? W->GetSubsystem<UUDSC_ControlSubsystem>() : nullptr;
}

void FUDSC_PreviewSession::Begin()
{
	if (!GEditor || !IsValid(GEditor)) return;
	Begin(GEditor->GetEditorWorldContext().World());
}

void FUDSC_PreviewSession::Begin(UWorld* EditorWorld)
{
	if (!IsValid(EditorWorld)) return;

	if (bActive && World.IsValid() && World.Get() != EditorWorld) End();

	World = EditorWorld;
	UUDSC_ControlSubsystem* Control = EditorWorld->GetSubsystem<UUDSC_ControlSubsystem>();
	if (!Control) return;

	AActor* OldSky = SkyActor.Get();
	AActor* OldWeather = WeatherActor.Get();
	const bool bWasActive = bActive;
	const bool bHadSnapshot = bHasSnapshot;

	// 在 DiscoverActors 可能触发任何变更前先记录 Subsystem 原本持有的天气与配置资产
	if (!bHadSnapshot)
	{
		SavedWeatherPreset = Control->GetCurrentWeatherPreset();
		SavedProfile = Control->GetActiveProfile();
	}

	Control->DiscoverActors(true);
	AActor* NewSky = Control->GetSkyActor(false);
	AActor* NewWeather = Control->GetWeatherActor(false);

	const bool bSkyChanged = (OldSky != NewSky) || (bHasSkySnapshot && !IsValid(OldSky));
	const bool bWeatherChanged = (OldWeather != NewWeather) || (bHasWeatherSnapshot && !IsValid(OldWeather));

	// 若之前已有有效快照但 UDS/UDW 指针发生变化（替换、新增或删除），先还原旧目标再重新快照新目标。
	if (bWasActive && bHadSnapshot && (bSkyChanged || bWeatherChanged))
	{
		RestoreInternal(/*bBroadcastRestored*/ false);
		bHasSnapshot = false;
		bHasSkySnapshot = false;
		bHasWeatherSnapshot = false;
		bHasSnapshotTime = false;
		bWeatherMutated = false;
		Snapshot.Reset();
		SavedWeatherPreset = Control->GetCurrentWeatherPreset();
		SavedProfile = Control->GetActiveProfile();
	}

	SkyActor = NewSky;
	WeatherActor = NewWeather;

	if (!bHasSnapshot) EnsureSnapshot();
	BindEditorDelegates();
	bActive = true;
}

void FUDSC_PreviewSession::EnsureSnapshot()
{
	if (bHasSnapshot) return;

	// 无有效 Sky/Weather Actor 时不得将 bHasSnapshot 置为 true，避免空场景锁死默认时间并在后续重连时跳过快照。
	if (!SkyActor.IsValid() && !WeatherActor.IsValid())
	{
		bHasSnapshot = false;
		bHasSkySnapshot = false;
		bHasWeatherSnapshot = false;
		bHasSnapshotTime = false;
		Snapshot.Reset();
		return;
	}

	UUDSC_ControlSubsystem* Sub = GetControl();
	if (!SavedWeatherPreset.IsValid() && Sub) SavedWeatherPreset = Sub->GetCurrentWeatherPreset();
	if (!SavedWeatherPreset.IsValid())
	{
		if (AActor* Weather = WeatherActor.Get())
		{
			if (FProperty* Prop = FUDSC_ReflectionCache::GetProperty(Weather, FName(TEXT("Weather")), { TEXT("Weather") }))
			{
				if (FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(Prop))
				{
					SavedWeatherPreset = ObjProp->GetObjectPropertyValue_InContainer(Weather);
				}
			}
		}
	}
	if (!SavedProfile.IsValid() && Sub) SavedProfile = Sub->GetActiveProfile();

	Snapshot.Reset();
	for (const FUDSC_ProfileBinding& Binding : FUDSC_ProfileBindings::GetAll())
	{
		AActor* Target = Binding.bOnWeatherActor ? WeatherActor.Get() : SkyActor.Get();
		FSnapshotValue Value;
		Value.RealName = Binding.RealName;
		if (Binding.RefreshFunction) Value.RefreshFunction = Binding.RefreshFunction;
		Value.bOnWeather = Binding.bOnWeatherActor;
		Value.bBool = Binding.bBool;
		if (IsValid(Target))
		{
			if (Binding.bBool) Value.bValid = FUDSC_ReflectionCache::GetBool(Target, FName(Binding.RealName), { Binding.RealName }, Value.bFlag);
			else Value.bValid = FUDSC_ReflectionCache::GetFloat(Target, FName(Binding.RealName), { Binding.RealName }, Value.Number);
		}
		Snapshot.Add(MoveTemp(Value));
	}

	bHasSnapshotTime = false;
	if (AActor* Sky = SkyActor.Get())
	{
		bHasSnapshotTime = FUDSC_ReflectionCache::GetFloat(Sky, FName(UDSC_Names::Sky::TimeOfDay), { UDSC_Names::Sky::TimeOfDay }, SnapshotTimeOfDay);
	}
	if (!bHasSnapshotTime && Sub)
	{
		SnapshotTimeOfDay = Sub->GetCurrentTimeOfDay();
		bHasSnapshotTime = true;
	}
	if (bHasSnapshotTime)
	{
		SavedTimeHours = static_cast<float>(SnapshotTimeOfDay / 100.0);
		PreviewHours = SavedTimeHours;
	}

	bHasSkySnapshot = SkyActor.IsValid();
	bHasWeatherSnapshot = WeatherActor.IsValid();
	bHasSnapshot = bHasSkySnapshot || bHasWeatherSnapshot;
}

void FUDSC_PreviewSession::ClearWeatherPresetOnTarget(UUDSC_ControlSubsystem* Sub, AActor* TargetWeather)
{
	if (IsValid(TargetWeather))
	{
		if (FProperty* Prop = FUDSC_ReflectionCache::GetProperty(TargetWeather, FName(TEXT("Weather")), { TEXT("Weather") }))
		{
			if (FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(Prop))
			{
				ObjProp->SetObjectPropertyValue_InContainer(TargetWeather, nullptr);
			}
		}
	}

	if (IsValid(Sub) && (!IsValid(TargetWeather) || Sub->GetWeatherActor(false) == TargetWeather))
	{
		if (FProperty* SubProp = Sub->GetClass()->FindPropertyByName(FName(TEXT("CurrentWeatherPreset"))))
		{
			if (FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(SubProp))
			{
				ObjProp->SetObjectPropertyValue_InContainer(Sub, nullptr);
			}
		}
	}
}

void FUDSC_PreviewSession::Restore()
{
	RestoreInternal(/*bBroadcastRestored*/ true);
}

void FUDSC_PreviewSession::RestoreInternal(bool bBroadcastRestored)
{
	UUDSC_ControlSubsystem* Sub = GetControl();
	if (!bHasSnapshot)
	{
		if (Sub) Sub->RestoreConflictingLevelEnvironmentActors();
		bWeatherMutated = false;
		if (bBroadcastRestored) OnSessionRestored.Broadcast();
		return;
	}

	AActor* TargetSky = SkyActor.Get();
	AActor* TargetWeather = WeatherActor.Get();

	if (Sub)
	{
		UObject* OrigPreset = SavedWeatherPreset.Get();
		if (IsValid(OrigPreset))
		{
			if (bWeatherMutated || Sub->GetCurrentWeatherPreset() != OrigPreset)
			{
				if (!IsValid(TargetWeather) || Sub->GetWeatherActor(false) == TargetWeather)
				{
					Sub->SetWeatherPreset(OrigPreset, 0.0f);
				}
			}
		}
		else if (bWeatherMutated || Sub->GetCurrentWeatherPreset() != nullptr)
		{
			// 关卡原本未设置天气预设：清空 UDW Weather 属性与 Subsystem 当前预设记录。
			ClearWeatherPresetOnTarget(Sub, TargetWeather);
		}

		const UUDSC_SkyWeatherProfile* OrigProfile = SavedProfile.Get();
		if (IsValid(OrigProfile))
		{
			if (Sub->GetActiveProfile() != OrigProfile) Sub->ApplySkyWeatherProfile(OrigProfile, 0.0f);
		}
		else if (Sub->GetActiveProfile() != nullptr)
		{
			Sub->ApplySkyWeatherProfile(nullptr, 0.0f);
		}
	}
	else if (bWeatherMutated && !SavedWeatherPreset.IsValid())
	{
		ClearWeatherPresetOnTarget(nullptr, TargetWeather);
	}

	TArray<FString> SkyRefreshes;
	TSet<FName> SeenSkyRefreshes;
	TArray<FString> WeatherRefreshes;
	TSet<FName> SeenWeatherRefreshes;

	for (const FSnapshotValue& Value : Snapshot)
	{
		if (!Value.bValid) continue;
		AActor* Target = Value.bOnWeather ? TargetWeather : TargetSky;
		if (!IsValid(Target)) continue;
		if (Value.bBool) FUDSC_ReflectionCache::SetBool(Target, FName(*Value.RealName), { *Value.RealName }, Value.bFlag);
		else FUDSC_ReflectionCache::SetFloat(Target, FName(*Value.RealName), { *Value.RealName }, Value.Number);

		if (!Value.RefreshFunction.IsEmpty())
		{
			const FName FnKey(*Value.RefreshFunction);
			if (Value.bOnWeather)
			{
				if (!SeenWeatherRefreshes.Contains(FnKey))
				{
					SeenWeatherRefreshes.Add(FnKey);
					WeatherRefreshes.Add(Value.RefreshFunction);
				}
			}
			else
			{
				if (!SeenSkyRefreshes.Contains(FnKey))
				{
					SeenSkyRefreshes.Add(FnKey);
					SkyRefreshes.Add(Value.RefreshFunction);
				}
			}
		}
	}

	if (bHasSnapshotTime)
	{
		if (Sub && (!IsValid(TargetSky) || Sub->GetSkyActor(false) == TargetSky))
		{
			Sub->SetTimeOfDay(SavedTimeHours * 100.0f, /*bUpdateSunRotation*/ true);
		}
		else if (IsValid(TargetSky))
		{
			FUDSC_ReflectionCache::SetFloat(TargetSky, FName(UDSC_Names::Sky::TimeOfDay), { UDSC_Names::Sky::TimeOfDay }, SnapshotTimeOfDay);
		}
		PreviewHours = SavedTimeHours;
	}

	if (IsValid(TargetSky))
	{
		for (const FString& RefreshFn : SkyRefreshes)
		{
			FUDSC_ReflectionCache::Invoke(TargetSky, FName(*RefreshFn), { *RefreshFn });
		}
		FUDSC_ReflectionCache::Invoke(TargetSky, FName(UDSC_Names::Refresh::SkyActiveVariables), { UDSC_Names::Refresh::SkyActiveVariables });
		FUDSC_ReflectionCache::Invoke(TargetSky, FName(UDSC_Names::Refresh::SkyHardResetCache), { UDSC_Names::Refresh::SkyHardResetCache });
	}
	if (IsValid(TargetWeather))
	{
		for (const FString& RefreshFn : WeatherRefreshes)
		{
			FUDSC_ReflectionCache::Invoke(TargetWeather, FName(*RefreshFn), { *RefreshFn });
		}
		const FName ForceTickKey(UDSC_Names::Refresh::WeatherForceTick);
		if (!SeenWeatherRefreshes.Contains(ForceTickKey))
		{
			FUDSC_ReflectionCache::Invoke(TargetWeather, ForceTickKey, { UDSC_Names::Refresh::WeatherForceTick });
		}
	}

	if (Sub) Sub->RestoreConflictingLevelEnvironmentActors();
	bWeatherMutated = false;
	if (GEditor && IsValid(GEditor)) GEditor->RedrawLevelEditingViewports(false);
	if (bBroadcastRestored) OnSessionRestored.Broadcast();
}

void FUDSC_PreviewSession::End()
{
	UnbindEditorDelegates();
	const bool bWasActive = bActive;
	if (bActive)
	{
		RestoreInternal(/*bBroadcastRestored*/ false);
		bActive = false;
	}
	bHasSnapshot = false;
	bHasSkySnapshot = false;
	bHasWeatherSnapshot = false;
	bHasSnapshotTime = false;
	bWeatherMutated = false;
	Snapshot.Reset();
	SavedWeatherPreset.Reset();
	SavedProfile.Reset();
	SkyActor.Reset();
	WeatherActor.Reset();
	World.Reset();
	DesignSettings.Reset();
	if (bWasActive) OnSessionEnded.Broadcast();
}

void FUDSC_PreviewSession::BindEditorDelegates()
{
	if (!PreBeginPIEHandle.IsValid())
	{
		PreBeginPIEHandle = FEditorDelegates::PreBeginPIE.AddRaw(this, &FUDSC_PreviewSession::HandlePreBeginPIE);
	}
	if (!MapChangeHandle.IsValid())
	{
		MapChangeHandle = FEditorDelegates::MapChange.AddRaw(this, &FUDSC_PreviewSession::HandleMapChange);
	}
	if (!PreSaveWorldHandle.IsValid())
	{
		PreSaveWorldHandle = FEditorDelegates::PreSaveWorldWithContext.AddRaw(this, &FUDSC_PreviewSession::HandlePreSaveWorld);
	}
	if (!PreSaveExternalActorsHandle.IsValid())
	{
		PreSaveExternalActorsHandle = FEditorDelegates::PreSaveExternalActors.AddRaw(this, &FUDSC_PreviewSession::HandlePreSaveExternalActors);
	}
}

void FUDSC_PreviewSession::UnbindEditorDelegates()
{
	if (PreBeginPIEHandle.IsValid())
	{
		FEditorDelegates::PreBeginPIE.Remove(PreBeginPIEHandle);
		PreBeginPIEHandle.Reset();
	}
	if (MapChangeHandle.IsValid())
	{
		FEditorDelegates::MapChange.Remove(MapChangeHandle);
		MapChangeHandle.Reset();
	}
	if (PreSaveWorldHandle.IsValid())
	{
		FEditorDelegates::PreSaveWorldWithContext.Remove(PreSaveWorldHandle);
		PreSaveWorldHandle.Reset();
	}
	if (PreSaveExternalActorsHandle.IsValid())
	{
		FEditorDelegates::PreSaveExternalActors.Remove(PreSaveExternalActorsHandle);
		PreSaveExternalActorsHandle.Reset();
	}
}

void FUDSC_PreviewSession::HandlePreBeginPIE(const bool bIsSimulating)
{
	(void)bIsSimulating;
	if (bActive) Restore();
}

void FUDSC_PreviewSession::HandleMapChange(uint32 MapChangeFlags)
{
	(void)MapChangeFlags;
	if (bActive) End();
}

void FUDSC_PreviewSession::HandlePreSaveWorld(UWorld* InWorld, FObjectPreSaveContext ObjectSaveContext)
{
	(void)ObjectSaveContext;
	if (!bActive) return;
	if (!InWorld || InWorld == World.Get()) Restore();
}

void FUDSC_PreviewSession::HandlePreSaveExternalActors(UWorld* InWorld)
{
	if (!bActive) return;
	if (!InWorld || InWorld == World.Get()) Restore();
}

int32 FUDSC_PreviewSession::CountUnbound(TArray<FString>& OutUnbound) const
{
	return FUDSC_ProfileBindings::FindUnbound(SkyActor.Get(), WeatherActor.Get(), OutUnbound);
}

void FUDSC_PreviewSession::ApplyProfile(const UUDSC_SkyWeatherProfile* Profile)
{
	if (!Profile) return;
	EnsureSnapshot();
	if (UUDSC_ControlSubsystem* Control = GetControl())
	{
		if (Control->bAutoDisableConflictingLights) Control->DisableConflictingLevelEnvironmentActors(false);
	}
	const UUDSC_UserSettings* Settings = GetDesignSettings();
	if (AActor* Sky = SkyActor.Get()) Profile->ApplyToUDS(Sky, Settings);
	if (AActor* Weather = WeatherActor.Get()) Profile->ApplyToUDW(Weather, Settings);
	if (GEditor && IsValid(GEditor)) GEditor->RedrawLevelEditingViewports(false);
}

void FUDSC_PreviewSession::RefreshSkyActive() const
{
	if (AActor* Sky = SkyActor.Get()) FUDSC_ReflectionCache::Invoke(Sky, FName(UDSC_Names::Refresh::SkyActiveVariables), { UDSC_Names::Refresh::SkyActiveVariables });
}

void FUDSC_PreviewSession::SetTimeHours(float Hours)
{
	EnsureSnapshot();
	PreviewHours = FMath::Clamp(Hours, 0.0f, 24.0f);
	if (UUDSC_ControlSubsystem* Control = GetControl())
	{
		if (Control->bAutoDisableConflictingLights) Control->DisableConflictingLevelEnvironmentActors(false);
		Control->SetTimeOfDay(PreviewHours * 100.0f, /*bUpdateSunRotation*/ true);
		RefreshSkyActive();
	}
	if (GEditor && IsValid(GEditor)) GEditor->RedrawLevelEditingViewports(false);
}

bool FUDSC_PreviewSession::SetWeather(const FUDSC_WeatherPaletteEntry& Entry, float TransitionSeconds)
{
	UUDSC_ControlSubsystem* Control = GetControl();
	if (!Control || Entry.UDWWeatherPreset.IsNull()) return false;
	EnsureSnapshot();
	if (Control->bAutoDisableConflictingLights) Control->DisableConflictingLevelEnvironmentActors(false);
	const bool bOk = Control->SetWeatherPresetBySoftPath(Entry.UDWWeatherPreset.ToSoftObjectPath(), TransitionSeconds);
	if (bOk) bWeatherMutated = true;
	if (GEditor && IsValid(GEditor)) GEditor->RedrawLevelEditingViewports(false);
	return bOk;
}

void FUDSC_PreviewSession::HardRefresh()
{
	if (AActor* Sky = SkyActor.Get()) FUDSC_ReflectionCache::Invoke(Sky, FName(UDSC_Names::Refresh::SkyHardResetCache), { UDSC_Names::Refresh::SkyHardResetCache });
	if (GEditor && IsValid(GEditor)) GEditor->RedrawLevelEditingViewports(false);
}
