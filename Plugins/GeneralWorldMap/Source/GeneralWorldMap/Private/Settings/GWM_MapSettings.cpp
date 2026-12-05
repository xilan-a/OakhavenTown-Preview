// Copyright @Xilan

#include "Settings/GWM_MapSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

UGWM_MapSettings::FGWM_OnActiveConfigChanged UGWM_MapSettings::OnActiveConfigChanged;
FGWM_FeatureConfig UGWM_MapSettings::CachedActiveConfig;
FGWM_FeatureConfig UGWM_MapSettings::RuntimeOverrideConfig;
TWeakObjectPtr<const UGWM_ConfigDataAsset> UGWM_MapSettings::RuntimeOverrideAsset;
bool UGWM_MapSettings::bHasRuntimeConfigOverride = false;
bool UGWM_MapSettings::bActiveConfigCacheInitialized = false;

#if WITH_EDITOR
FDelegateHandle UGWM_MapSettings::ObjectPropertyChangedHandle;
FDelegateHandle UGWM_MapSettings::PIEEndedHandle;
#endif

UGWM_MapSettings::UGWM_MapSettings()
{
}

void UGWM_MapSettings::PostInitProperties()
{
	Super::PostInitProperties();
	// 严禁在 CDO 构造 / PostInitProperties 期触发 LoadSynchronous()，改为首次读取懒初始化
	bActiveConfigCacheInitialized = false;
#if WITH_EDITOR
	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		EnsureEditorHooksRegistered();
	}
#endif
}

void UGWM_MapSettings::BeginDestroy()
{
#if WITH_EDITOR
	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		UnregisterEditorHooks();
	}
#endif
	Super::BeginDestroy();
}

#if WITH_EDITOR
void UGWM_MapSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	RefreshActiveConfigCacheInternal(/*bBroadcastChange*/ true);
}

void UGWM_MapSettings::EnsureEditorHooksRegistered()
{
	if (!ObjectPropertyChangedHandle.IsValid())
	{
		ObjectPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddStatic(&UGWM_MapSettings::HandleObjectPropertyChanged);
	}
	if (!PIEEndedHandle.IsValid())
	{
		PIEEndedHandle = FWorldDelegates::OnPIEEnded.AddStatic(&UGWM_MapSettings::HandlePIEEnded);
	}
}

void UGWM_MapSettings::UnregisterEditorHooks()
{
	if (ObjectPropertyChangedHandle.IsValid())
	{
		FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ObjectPropertyChangedHandle);
		ObjectPropertyChangedHandle.Reset();
	}
	if (PIEEndedHandle.IsValid())
	{
		FWorldDelegates::OnPIEEnded.Remove(PIEEndedHandle);
		PIEEndedHandle.Reset();
	}
}

void UGWM_MapSettings::HandleObjectPropertyChanged(UObject* ChangedObject, FPropertyChangedEvent& PropertyChangedEvent)
{
	const UGWM_ConfigDataAsset* ChangedAsset = Cast<UGWM_ConfigDataAsset>(ChangedObject);
	if (!ChangedAsset) return;

	if (bHasRuntimeConfigOverride && RuntimeOverrideAsset.Get() == ChangedAsset)
	{
		RuntimeOverrideConfig = ChangedAsset->Config;
		OnActiveConfigChanged.Broadcast();
		return;
	}

	const UGWM_MapSettings* Settings = GetDefault<UGWM_MapSettings>();
	if (!Settings || Settings->OverrideConfigAsset.IsNull()) return;

	if (Settings->OverrideConfigAsset.Get() == ChangedAsset ||
		Settings->OverrideConfigAsset.ToSoftObjectPath() == FSoftObjectPath(ChangedAsset))
	{
		RefreshActiveConfigCacheInternal(/*bBroadcastChange*/ true);
	}
}

void UGWM_MapSettings::HandlePIEEnded(UGameInstance* EndedGameInstance)
{
	if (!bHasRuntimeConfigOverride) return;

	// 多 PIE 实例下，等待最后一个 PIE 世界退出后再自动清理进程级静态覆盖
	if (GEngine)
	{
		const UWorld* EndingWorld = EndedGameInstance ? EndedGameInstance->GetWorld() : nullptr;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			const UWorld* ContextWorld = Context.World();
			if (ContextWorld && ContextWorld != EndingWorld && ContextWorld->WorldType == EWorldType::PIE) return;
		}
	}

	ClearRuntimeConfigOverride();
}
#endif

const UGWM_MapSettings* UGWM_MapSettings::Get()
{
	return GetDefault<UGWM_MapSettings>();
}

const FGWM_FeatureConfig& UGWM_MapSettings::GetActiveConfig()
{
#if WITH_EDITOR
	EnsureEditorHooksRegistered();
#endif
	if (bHasRuntimeConfigOverride) return RuntimeOverrideConfig;

	if (!bActiveConfigCacheInitialized) RefreshActiveConfigCacheInternal(/*bBroadcastChange*/ false);

	return CachedActiveConfig;
}

void UGWM_MapSettings::SetRuntimeConfigOverride(const UGWM_ConfigDataAsset* InOverrideAsset)
{
#if WITH_EDITOR
	EnsureEditorHooksRegistered();
#endif
	if (InOverrideAsset)
	{
		RuntimeOverrideConfig = InOverrideAsset->Config;
		RuntimeOverrideAsset = InOverrideAsset;
		bHasRuntimeConfigOverride = true;
		OnActiveConfigChanged.Broadcast();
	}
	else
	{
		ClearRuntimeConfigOverride();
	}
}

void UGWM_MapSettings::SetRuntimeFeatureConfigOverride(const FGWM_FeatureConfig& InOverrideConfig)
{
#if WITH_EDITOR
	EnsureEditorHooksRegistered();
#endif
	RuntimeOverrideConfig = InOverrideConfig;
	RuntimeOverrideAsset.Reset();
	bHasRuntimeConfigOverride = true;
	OnActiveConfigChanged.Broadcast();
}

void UGWM_MapSettings::ClearRuntimeConfigOverride()
{
	bHasRuntimeConfigOverride = false;
	RuntimeOverrideAsset.Reset();
	RefreshActiveConfigCacheInternal(/*bBroadcastChange*/ true);
}

void UGWM_MapSettings::RefreshActiveConfigCache()
{
	RefreshActiveConfigCacheInternal(/*bBroadcastChange*/ true);
}

void UGWM_MapSettings::RefreshActiveConfigCacheInternal(bool bBroadcastChange)
{
	const UGWM_MapSettings* Settings = GetDefault<UGWM_MapSettings>();
	if (!Settings)
	{
		CachedActiveConfig = FGWM_FeatureConfig();
		bActiveConfigCacheInitialized = true;
		if (bBroadcastChange) OnActiveConfigChanged.Broadcast();
		return;
	}

	if (!Settings->OverrideConfigAsset.IsNull())
	{
		const UGWM_ConfigDataAsset* OverrideAsset = Settings->OverrideConfigAsset.Get();
		if (!OverrideAsset)
		{
			OverrideAsset = Settings->OverrideConfigAsset.LoadSynchronous();
		}
		if (OverrideAsset)
		{
			CachedActiveConfig = OverrideAsset->Config;
			bActiveConfigCacheInitialized = true;
			if (bBroadcastChange) OnActiveConfigChanged.Broadcast();
			return;
		}
	}

	CachedActiveConfig = Settings->DefaultConfig;
	bActiveConfigCacheInitialized = true;
	if (bBroadcastChange) OnActiveConfigChanged.Broadcast();
}
