// Copyright (c) 2026 Cooker. All Rights Reserved.

#include "Framework/UDSC_LevelGameMode.h"
#include "Actors/UDSC_LevelArenaBuilder.h"
#include "Framework/UDSC_LevelCharacter.h"
#include "Framework/UDSC_LevelPlayerController.h"
#include "Utils/UDSC_LevelFontUtils.h"
#include "Data/UDSC_CalendarConfigAsset.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "Solvers/UDSC_WeatherProbabilityEngine.h"
#include "Solvers/UDSC_ReflectionCache.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Components/UDSC_WeatherSensorComponent.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Solvers/UDSC_ProfileBindings.h"
#include "Data/UDSC_SkyWeatherProfile.h"
#include "Engine/DataTable.h"
#include "Engine/DirectionalLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerStart.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Net/UnrealNetwork.h"
#include "Data/UDSC_UserSettings.h"

AUDSC_LevelPlayerState::AUDSC_LevelPlayerState()
{
	bReplicates = true;
	bAlwaysRelevant = true;
}

void AUDSC_LevelPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUDSC_LevelPlayerState, bWantsToSleep);
	DOREPLIFETIME(AUDSC_LevelPlayerState, BoundBed);
}

void AUDSC_LevelPlayerState::SetWantsToSleep(bool bInWantsToSleep)
{
	bWantsToSleep = bInWantsToSleep;
	if (!bWantsToSleep) BoundBed = nullptr;
}

namespace UDSCLevelDateHelper
{
	static FUDSC_CalendarDate MakeDate(int32 Year, int32 Month, int32 Day, FName EventId = NAME_None, bool bFixed = false)
	{
		FUDSC_CalendarDate D;
		D.Year = Year;
		D.Month = Month;
		D.Day = Day;
		D.MonthSequenceIndex = FMath::Max(0, Day - 1);
		D.EventId = EventId;
		D.bFixedEvent = bFixed;
		return D;
	}

	static bool ResolveShowcaseUseChinese(const UWorld* World)
	{
		if (!World) return true;
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (const AUDSC_LevelPlayerController* PC = Cast<AUDSC_LevelPlayerController>(It->Get()))
			{
				if (PC->IsLocalController()) return PC->IsUsingChinese();
			}
		}
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (const AUDSC_LevelPlayerController* PC = Cast<AUDSC_LevelPlayerController>(It->Get())) return PC->IsUsingChinese();
		}
		return true;
	}

	static bool ResolveUseChinese(const UWorld* World, TOptional<bool> bOverride)
	{
		return bOverride.IsSet() ? bOverride.GetValue() : ResolveShowcaseUseChinese(World);
	}

	static FString LocalizeSeasonName(FName SeasonId, bool bUseChinese)
	{
		return FUDSC_LevelFontUtils::LocalizeSeasonName(SeasonId, bUseChinese);
	}

	static FString LocalizeWeatherName(FName WeatherPresetId, bool bUseChinese)
	{
		return FUDSC_LevelFontUtils::LocalizeWeatherPresetName(WeatherPresetId, bUseChinese);
	}
}

AUDSC_LevelGameState::AUDSC_LevelGameState()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	TimeWeatherComponent = CreateDefaultSubobject<UUDSC_TimeWeatherComponent>(TEXT("TimeWeatherComponent"));
}

AUDSC_LevelGameState* AUDSC_LevelGameState::Get(const UObject* WorldContextObject)
{
	if (!WorldContextObject) return nullptr;
	UWorld* World = WorldContextObject->GetWorld();
	if (!World) return nullptr;
	return World->GetGameState<AUDSC_LevelGameState>();
}

void AUDSC_LevelGameState::BeginPlay()
{
	Super::BeginPlay();
	AUDSC_LevelArenaBuilder::EnsureStaticArenaFloorsForWorld(GetWorld());
	BuildLocalRuntimeDataAssetsIfNeeded();

	if (HasAuthority())
	{
		BindTimeWeatherDelegates();
		EnsureRuntimeCalendarAndClimateAssets();
	}
	else
	{
		if (ReplicatedShowcaseConfig.ConfigRevision > 0) OnRep_ShowcaseConfigSnapshot();
		if (TimeWeatherComponent)
		{
			TimeWeatherComponent->ApplyClientFallbackConfigAssets(
				RuntimeCalendarConfig,
				RuntimeClimateProfile,
				CustomMutableSkyProfile ? CustomMutableSkyProfile.Get() : (RuntimeSkyProfiles.Num() > 0 ? RuntimeSkyProfiles[0].Get() : nullptr));
		}
		RefreshSkyEnvironmentRig();
	}
}

void AUDSC_LevelGameState::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (TimeWeatherComponent)
	{
		TimeWeatherComponent->OnHourChangedNative.RemoveAll(this);
		TimeWeatherComponent->OnClockStopTimeReachedNative.RemoveAll(this);
		TimeWeatherComponent->OnDayAdvancedNative.RemoveAll(this);
	}
	bDelegatesBound = false;
	SavedUDSComponentVisibility.Reset();
	Super::EndPlay(EndPlayReason);
}

void AUDSC_LevelGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUDSC_LevelGameState, HourChangedCount);
	DOREPLIFETIME(AUDSC_LevelGameState, LastTriggeredHour);
	DOREPLIFETIME(AUDSC_LevelGameState, ClockStopReachedCount);
	DOREPLIFETIME(AUDSC_LevelGameState, DayAdvancedCount);
	DOREPLIFETIME(AUDSC_LevelGameState, LastDayAdvancedSeasonId);
	DOREPLIFETIME(AUDSC_LevelGameState, bLastDayAdvancedRainy);
	DOREPLIFETIME(AUDSC_LevelGameState, bHasSavedSnapshot);
	DOREPLIFETIME(AUDSC_LevelGameState, SavedSnapshotSummary);
	DOREPLIFETIME(AUDSC_LevelGameState, LastMarkovAuditReport);
	DOREPLIFETIME(AUDSC_LevelGameState, LastBindingAuditReport);
	DOREPLIFETIME(AUDSC_LevelGameState, LastQAStressReport);
	DOREPLIFETIME(AUDSC_LevelGameState, ActiveSkyPresetName);
	DOREPLIFETIME(AUDSC_LevelGameState, bCustomVisualsActive);
	DOREPLIFETIME(AUDSC_LevelGameState, bPreferRealUDS);
	DOREPLIFETIME(AUDSC_LevelGameState, ReplicatedShowcaseConfig);
}

void AUDSC_LevelGameState::OnRep_PreferRealUDS()
{
	RefreshSkyEnvironmentRig();
}

void AUDSC_LevelGameState::SyncShowcaseConfigSnapshotFromRuntime()
{
	if (!HasAuthority()) return;
	BuildLocalRuntimeDataAssetsIfNeeded();

	FUDSC_LevelShowcaseConfigSnapshot Snap;
	Snap.ConfigRevision = ReplicatedShowcaseConfig.ConfigRevision + 1;
	if (RuntimeCalendarConfig)
	{
		Snap.CalendarMode = RuntimeCalendarConfig->CalendarMode;
		Snap.FixedDaysCount = RuntimeCalendarConfig->FixedDaysCount;
		Snap.DefaultRandomDaysWithoutEvents = RuntimeCalendarConfig->DefaultRandomDaysWithoutEvents;
		Snap.ScheduleRandomSeed = CurrentScheduleRandomSeed;
	}
	if (RuntimeClimateProfile)
	{
		Snap.ClimateSourceType = RuntimeClimateProfile->SourceType;
		Snap.WeatherGranularity = RuntimeClimateProfile->Granularity;
		Snap.ContinuityRules = RuntimeClimateProfile->ContinuityRules;
		Snap.Geography = RuntimeClimateProfile->Geography;
	}
	Snap.ActiveSkyPresetIndex = ActiveSkyPresetIndex;
	Snap.bVisualsActive = bCustomVisualsActive;
	if (CustomMutableSkyProfile)
	{
		Snap.CloudCoverage = CustomMutableSkyProfile->Clouds.CloudCoverage;
		Snap.CloudSpeed = CustomMutableSkyProfile->Clouds.CloudSpeed;
		Snap.LayerHeightScale = CustomMutableSkyProfile->Clouds.LayerHeightScale;
		Snap.WispsOpacityScale = CustomMutableSkyProfile->Clouds.WispsOpacityScale;
		Snap.MoonScale = CustomMutableSkyProfile->Celestial.MoonScale;
		Snap.StarsIntensity = CustomMutableSkyProfile->Celestial.StarsIntensity;
		Snap.AuroraIntensity = CustomMutableSkyProfile->Celestial.AuroraIntensity;
		Snap.bEnableVolumetricFog = CustomMutableSkyProfile->AtmosphereAndFog.bEnableVolumetricFog;
		Snap.VolumetricFogExtinction = CustomMutableSkyProfile->AtmosphereAndFog.VolumetricFogExtinction;
		Snap.AbsorptionScale = CustomMutableSkyProfile->AtmosphereAndFog.AbsorptionScale;
		Snap.MaxMaterialDustCoverage = CustomMutableSkyProfile->SurfaceAndWind.MaxMaterialDustCoverage;
		Snap.WindIntensity = CustomMutableSkyProfile->SurfaceAndWind.WindIntensity;
		Snap.MaxMaterialWetness = CustomMutableSkyProfile->SurfaceAndWind.MaxMaterialWetness;
		Snap.MaxMaterialSnowCoverage = CustomMutableSkyProfile->SurfaceAndWind.MaxMaterialSnowCoverage;
		Snap.LightningFlashIntensityScale = CustomMutableSkyProfile->SurfaceAndWind.LightningFlashIntensityScale;
	}

	ReplicatedShowcaseConfig = Snap;
	ForceNetUpdate();
}

void AUDSC_LevelGameState::OnRep_ShowcaseConfigSnapshot()
{
	if (HasAuthority()) return;
	BuildLocalRuntimeDataAssetsIfNeeded();

	const FUDSC_LevelShowcaseConfigSnapshot& Snap = ReplicatedShowcaseConfig;
	if (RuntimeCalendarConfig)
	{
		RuntimeCalendarConfig->CalendarMode = Snap.CalendarMode;
		RuntimeCalendarConfig->FixedDaysCount = FMath::Clamp(Snap.FixedDaysCount, 1, 31);
		RuntimeCalendarConfig->DefaultRandomDaysWithoutEvents = FMath::Max(0, Snap.DefaultRandomDaysWithoutEvents);
		CurrentScheduleRandomSeed = Snap.ScheduleRandomSeed;
		for (FUDSC_MonthCalendarRule& Rule : RuntimeCalendarConfig->MonthRules)
		{
			Rule.RandomSeed = CurrentScheduleRandomSeed + Rule.Month;
		}
	}

	if (RuntimeClimateProfile)
	{
		const bool bGranularityChanged = (RuntimeClimateProfile->Granularity != Snap.WeatherGranularity);
		RuntimeClimateProfile->SourceType = Snap.ClimateSourceType;
		RuntimeClimateProfile->Granularity = Snap.WeatherGranularity;
		RuntimeClimateProfile->ContinuityRules = Snap.ContinuityRules;
		RuntimeClimateProfile->Geography = Snap.Geography;
		if (bGranularityChanged && RuntimeClimateDataTable)
		{
			FString CompileErr;
			UUDSC_WeatherProbabilityEngine::CompileDataTableToCompiledEntries(
				RuntimeClimateDataTable,
				RuntimeClimateProfile->WeatherPalette,
				RuntimeClimateProfile->Granularity,
				RuntimeClimateProfile->CompiledEntries,
				CompileErr);
		}
	}

	ActiveSkyPresetIndex = Snap.ActiveSkyPresetIndex;
	bCustomVisualsActive = Snap.bVisualsActive;
	if (CustomMutableSkyProfile)
	{
		CustomMutableSkyProfile->Clouds.bFollowWeatherCloudCoverage = false;
		CustomMutableSkyProfile->Clouds.CloudCoverage = Snap.CloudCoverage;
		CustomMutableSkyProfile->Clouds.CloudSpeed = Snap.CloudSpeed;
		CustomMutableSkyProfile->Clouds.LayerHeightScale = Snap.LayerHeightScale;
		CustomMutableSkyProfile->Clouds.WispsOpacityScale = Snap.WispsOpacityScale;
		CustomMutableSkyProfile->Celestial.MoonScale = Snap.MoonScale;
		CustomMutableSkyProfile->Celestial.StarsIntensity = Snap.StarsIntensity;
		CustomMutableSkyProfile->Celestial.AuroraIntensity = Snap.AuroraIntensity;
		CustomMutableSkyProfile->AtmosphereAndFog.bEnableVolumetricFog = Snap.bEnableVolumetricFog;
		CustomMutableSkyProfile->AtmosphereAndFog.VolumetricFogExtinction = Snap.VolumetricFogExtinction;
		CustomMutableSkyProfile->AtmosphereAndFog.AbsorptionScale = Snap.AbsorptionScale;
		CustomMutableSkyProfile->SurfaceAndWind.MaxMaterialDustCoverage = Snap.MaxMaterialDustCoverage;
		CustomMutableSkyProfile->SurfaceAndWind.WindIntensity = Snap.WindIntensity;
		CustomMutableSkyProfile->SurfaceAndWind.MaxMaterialWetness = Snap.MaxMaterialWetness;
		CustomMutableSkyProfile->SurfaceAndWind.MaxMaterialSnowCoverage = Snap.MaxMaterialSnowCoverage;
		CustomMutableSkyProfile->SurfaceAndWind.LightningFlashIntensityScale = Snap.LightningFlashIntensityScale;
	}

	if (TimeWeatherComponent)
	{
		TimeWeatherComponent->ApplyClientFallbackConfigAssets(
			RuntimeCalendarConfig,
			RuntimeClimateProfile,
			CustomMutableSkyProfile.Get());
	}

	if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this))
	{
		Subsys->SetVisualsActive(Snap.bVisualsActive);
		if (RuntimeClimateProfile) Subsys->ApplySolarSimulationSettings(RuntimeClimateProfile->Geography);
		if (CustomMutableSkyProfile) Subsys->ApplySkyWeatherProfile(CustomMutableSkyProfile);
	}
}

void AUDSC_LevelGameState::Multicast_TriggerLightningStrike_Implementation(FVector StrikeLocation, bool bUseCustomLocation)
{
	if (HasAuthority()) return;
	if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this))
	{
		Subsys->TriggerLightningStrike(StrikeLocation, bUseCustomLocation);
	}
}

void AUDSC_LevelGameState::Multicast_SetConflictingLightsSuppressed_Implementation(bool bSuppress)
{
	if (HasAuthority()) return;
	if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this))
	{
		if (bSuppress) Subsys->DisableConflictingLevelEnvironmentActors(true);
		else Subsys->RestoreConflictingLevelEnvironmentActors();
	}
}

void AUDSC_LevelGameState::Multicast_ResumeMidTransition_Implementation(FUDSC_WeatherTransitionSaveState MidState)
{
	if (HasAuthority()) return;
	if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this))
	{
		Subsys->RestoreWeatherTransitionState(MidState);
	}
}

void AUDSC_LevelGameState::BindTimeWeatherDelegates()
{
	if (!HasAuthority() || !TimeWeatherComponent || bDelegatesBound) return;
	bDelegatesBound = true;

	TimeWeatherComponent->OnHourChangedNative.RemoveAll(this);
	TimeWeatherComponent->OnClockStopTimeReachedNative.RemoveAll(this);
	TimeWeatherComponent->OnDayAdvancedNative.RemoveAll(this);

	TimeWeatherComponent->OnHourChangedNative.AddUObject(this, &AUDSC_LevelGameState::HandleHourChanged);
	TimeWeatherComponent->OnClockStopTimeReachedNative.AddUObject(this, &AUDSC_LevelGameState::HandleClockStopReached);
	TimeWeatherComponent->OnDayAdvancedNative.AddUObject(this, &AUDSC_LevelGameState::HandleDayAdvanced);
}

void AUDSC_LevelGameState::HandleHourChanged(int32 NewHour, const FUDSC_TimeWeatherState& State)
{
	if (!HasAuthority()) return;
	HourChangedCount++;
	LastTriggeredHour = NewHour;
}

void AUDSC_LevelGameState::HandleClockStopReached(const FUDSC_TimeWeatherState& State)
{
	if (!HasAuthority()) return;
	ClockStopReachedCount++;
	if (bAutoPassOutOnClockStop && !bRunningQAStressSuite && TimeWeatherComponent)
	{
		bAutoPassOutOnClockStop = false;
		TimeWeatherComponent->ServerPassOutAndAdvanceToNextDay();
	}
}

void AUDSC_LevelGameState::HandleDayAdvanced(int32 DaysAdvanced, FName SeasonId, bool bIsRainyWeather)
{
	if (!HasAuthority()) return;
	DayAdvancedCount += FMath::Max(1, DaysAdvanced);
	LastDayAdvancedSeasonId = SeasonId;
	bLastDayAdvancedRainy = bIsRainyWeather;
}

static UUDSC_SkyWeatherProfile* LoadOrBuildPresetProfile(
	UObject* Outer,
	const TCHAR* AssetPath,
	float CloudCoverage,
	float CloudSpeed,
	float FogExtinction,
	float MaxWetness,
	float MaxSnow,
	float WindIntensity,
	float LightningScale,
	float StarsVal,
	float AuroraVal)
{
	if (UUDSC_SkyWeatherProfile* Loaded = LoadObject<UUDSC_SkyWeatherProfile>(nullptr, AssetPath)) return Loaded;

	UUDSC_SkyWeatherProfile* RuntimeProfile = NewObject<UUDSC_SkyWeatherProfile>(Outer, NAME_None, RF_Transient);
	RuntimeProfile->Clouds.bFollowWeatherCloudCoverage = false;
	RuntimeProfile->Clouds.CloudCoverage = CloudCoverage;
	RuntimeProfile->Clouds.CloudSpeed = CloudSpeed;
	RuntimeProfile->AtmosphereAndFog.bEnableVolumetricFog = true;
	RuntimeProfile->AtmosphereAndFog.VolumetricFogExtinction = FogExtinction;
	RuntimeProfile->SurfaceAndWind.MaxMaterialWetness = MaxWetness;
	RuntimeProfile->SurfaceAndWind.MaxMaterialSnowCoverage = MaxSnow;
	RuntimeProfile->SurfaceAndWind.WindIntensity = WindIntensity;
	RuntimeProfile->SurfaceAndWind.LightningFlashIntensityScale = LightningScale;
	RuntimeProfile->Celestial.StarsIntensity = StarsVal;
	RuntimeProfile->Celestial.AuroraIntensity = AuroraVal;
	return RuntimeProfile;
}

void AUDSC_LevelGameState::BuildLocalRuntimeDataAssetsIfNeeded()
{
	if (!RuntimeCalendarConfig)
	{
		RuntimeCalendarConfig = NewObject<UUDSC_CalendarConfigAsset>(this, TEXT("RuntimeCalendarConfig"), RF_Transient);
		RuntimeCalendarConfig->CalendarMode = EUDSC_CalendarMode::ContinuousGregorian;
		RuntimeCalendarConfig->FixedDaysCount = 28;
		RuntimeCalendarConfig->DefaultRandomDaysWithoutEvents = 5;

		// Populate SparseEventDriven schedules for months 1..12
		for (int32 M = 1; M <= 12; ++M)
		{
			FUDSC_MonthCalendarRule MonthRule;
			MonthRule.Year = 0; // Applies to any year
			MonthRule.Month = M;
			MonthRule.RandomSeed = 202600 + M;
			MonthRule.RandomTownDaysWithoutEvents = 4;

			FUDSC_CalendarEventRule EventA;
			EventA.Day = 5;
			EventA.EventId = FName(*FString::Printf(TEXT("M%02d_Festival_Alpha"), M));
			EventA.DisplayName = FText::FromString(FString::Printf(TEXT("%d月节庆日"), M));
			EventA.RandomTownDaysBefore = 2;
			EventA.RandomTownDaysAfter = 2;
			EventA.bEndMonthAfterEvent = false;
			MonthRule.FixedEvents.Add(EventA);

			FUDSC_CalendarEventRule EventB;
			EventB.Day = 15;
			EventB.EventId = FName(*FString::Printf(TEXT("M%02d_Finale_Omega"), M));
			EventB.DisplayName = FText::FromString(FString::Printf(TEXT("%d月月末盛典"), M));
			EventB.RandomTownDaysBefore = 1;
			EventB.RandomTownDaysAfter = 1;
			EventB.bEndMonthAfterEvent = true;
			MonthRule.FixedEvents.Add(EventB);

			RuntimeCalendarConfig->MonthRules.Add(MonthRule);
		}

		// Populate CustomSequence (including Leap Day 2028-02-29)
		RuntimeCalendarConfig->CustomSequence.Add(UDSCLevelDateHelper::MakeDate(2026, 3, 1, FName(TEXT("Spring_Opening")), true));
		RuntimeCalendarConfig->CustomSequence.Add(UDSCLevelDateHelper::MakeDate(2026, 6, 21, FName(TEXT("Summer_Solstice")), true));
		RuntimeCalendarConfig->CustomSequence.Add(UDSCLevelDateHelper::MakeDate(2026, 9, 23, FName(TEXT("Autumn_Equinox")), true));
		RuntimeCalendarConfig->CustomSequence.Add(UDSCLevelDateHelper::MakeDate(2026, 12, 25, FName(TEXT("Winter_Feast")), true));
		RuntimeCalendarConfig->CustomSequence.Add(UDSCLevelDateHelper::MakeDate(2028, 2, 29, FName(TEXT("Leap_Day_Special")), true));
		RuntimeCalendarConfig->CustomSequence.Add(UDSCLevelDateHelper::MakeDate(2028, 3, 1, FName(TEXT("Post_Leap_Dawn")), false));
	}

	if (RuntimeSkyProfiles.Num() == 0)
	{
		RuntimeSkyProfiles.Add(LoadOrBuildPresetProfile(this, TEXT("/UDSController/Presets/DA_UDSC_Preset_ClearMorning.DA_UDSC_Preset_ClearMorning"), 0.8f, 0.2f, 1.0f, 0.0f, 0.0f, 0.2f, 1.0f, 0.2f, 0.0f));
		RuntimeSkyProfiles.Add(LoadOrBuildPresetProfile(this, TEXT("/UDSController/Presets/DA_UDSC_Preset_OvercastNoon.DA_UDSC_Preset_OvercastNoon"), 3.2f, 0.45f, 2.2f, 0.35f, 0.0f, 0.45f, 1.0f, 0.0f, 0.0f));
		RuntimeSkyProfiles.Add(LoadOrBuildPresetProfile(this, TEXT("/UDSController/Presets/DA_UDSC_Preset_StormDusk.DA_UDSC_Preset_StormDusk"), 4.6f, 1.35f, 3.8f, 1.0f, 0.0f, 0.92f, 1.0f, 0.0f, 0.0f));
		RuntimeSkyProfiles.Add(LoadOrBuildPresetProfile(this, TEXT("/UDSController/Presets/DA_UDSC_Preset_ClearNight.DA_UDSC_Preset_ClearNight"), 0.35f, 0.15f, 0.8f, 0.0f, 0.0f, 0.15f, 1.0f, 1.8f, 0.65f));
		RuntimeSkyProfiles.Add(LoadOrBuildPresetProfile(this, TEXT("/UDSController/Presets/DA_UDSC_Preset_SnowNight.DA_UDSC_Preset_SnowNight"), 3.8f, 0.6f, 2.6f, 0.4f, 0.95f, 0.65f, 1.0f, 0.4f, 0.35f));
	}

	if (!CustomMutableSkyProfile)
	{
		CustomMutableSkyProfile = NewObject<UUDSC_SkyWeatherProfile>(this, TEXT("CustomMutableSkyProfile"), RF_Transient);
		if (RuntimeSkyProfiles.Num() > 0 && RuntimeSkyProfiles[0])
		{
			CustomMutableSkyProfile->Clouds = RuntimeSkyProfiles[0]->Clouds;
			CustomMutableSkyProfile->Celestial = RuntimeSkyProfiles[0]->Celestial;
			CustomMutableSkyProfile->AtmosphereAndFog = RuntimeSkyProfiles[0]->AtmosphereAndFog;
			CustomMutableSkyProfile->SurfaceAndWind = RuntimeSkyProfiles[0]->SurfaceAndWind;
		}
	}

	if (!RuntimeClimateProfile)
	{
		RuntimeClimateProfile = NewObject<UUDSC_ClimateProfileAsset>(this, TEXT("RuntimeClimateProfile"), RF_Transient);
		RuntimeClimateProfile->SourceType = EUDSC_ClimateSourceType::DataTableCSV;
		RuntimeClimateProfile->Granularity = EUDSC_WeatherGranularity::Period;

		struct FPaletteInit
		{
			const TCHAR* Id;
			const TCHAR* Display;
			const TCHAR* AssetPath;
			EUDSC_WeatherFamily Family;
			bool bRain;
		};

		const FPaletteInit PaletteSpecs[] = {
			{ TEXT("Clear_Skies"), TEXT("晴"), TEXT("/Game/UltraDynamicSky/Blueprints/Weather_Effects/Weather_Presets/Clear_Skies.Clear_Skies"), EUDSC_WeatherFamily::Clear, false },
			{ TEXT("Partly_Cloudy"), TEXT("晴间多云"), TEXT("/Game/UltraDynamicSky/Blueprints/Weather_Effects/Weather_Presets/Partly_Cloudy.Partly_Cloudy"), EUDSC_WeatherFamily::Cloudy, false },
			{ TEXT("Cloudy"), TEXT("多云"), TEXT("/Game/UltraDynamicSky/Blueprints/Weather_Effects/Weather_Presets/Cloudy.Cloudy"), EUDSC_WeatherFamily::Cloudy, false },
			{ TEXT("Overcast"), TEXT("阴"), TEXT("/Game/UltraDynamicSky/Blueprints/Weather_Effects/Weather_Presets/Overcast.Overcast"), EUDSC_WeatherFamily::Cloudy, false },
			{ TEXT("Foggy"), TEXT("雾"), TEXT("/Game/UltraDynamicSky/Blueprints/Weather_Effects/Weather_Presets/Foggy.Foggy"), EUDSC_WeatherFamily::Fog, false },
			{ TEXT("Rain_Light"), TEXT("小雨"), TEXT("/Game/UltraDynamicSky/Blueprints/Weather_Effects/Weather_Presets/Rain_Light.Rain_Light"), EUDSC_WeatherFamily::Rain, true },
			{ TEXT("Rain"), TEXT("中雨"), TEXT("/Game/UltraDynamicSky/Blueprints/Weather_Effects/Weather_Presets/Rain.Rain"), EUDSC_WeatherFamily::Rain, true },
			{ TEXT("Rain_Thunderstorm"), TEXT("雷阵雨"), TEXT("/Game/UltraDynamicSky/Blueprints/Weather_Effects/Weather_Presets/Rain_Thunderstorm.Rain_Thunderstorm"), EUDSC_WeatherFamily::Storm, true },
			{ TEXT("Snow"), TEXT("降雪"), TEXT("/Game/UltraDynamicSky/Blueprints/Weather_Effects/Weather_Presets/Snow.Snow"), EUDSC_WeatherFamily::Snow, false }
		};

		for (const FPaletteInit& Spec : PaletteSpecs)
		{
			FUDSC_WeatherPaletteEntry Entry;
			Entry.WeatherPresetId = FName(Spec.Id);
			Entry.DisplayName = FText::FromString(Spec.Display);
			Entry.UDWWeatherPreset = TSoftObjectPtr<UObject>(FSoftObjectPath(Spec.AssetPath));
			Entry.Family = Spec.Family;
			Entry.bCountsAsRainForGameplay = Spec.bRain;
			RuntimeClimateProfile->WeatherPalette.Add(Entry);
		}

		// Build Mode A ProbabilityDataTable covering all 4 specificity levels: (M,D,S) > (M,D,-1) > (M,0,-1) > (0,0,-1)
		RuntimeClimateDataTable = NewObject<UDataTable>(this, TEXT("RuntimeClimateDataTable"), RF_Transient);
		RuntimeClimateDataTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();

		auto AddRow = [this](const FName& RowName, int32 M, int32 D, int32 Slot, float ClearW, float CloudyW, float RainW, float StormW, float SnowW, float MinT, float MaxT)
		{
			FUDSC_ClimateProbabilityRow Row;
			Row.Month = M;
			Row.Day = D;
			Row.TimeSlot = Slot;
			Row.TemperatureRangeCelsius = FVector2D(MinT, MaxT);
			Row.HumidityRangePercent = FVector2D(35.0, 85.0);
			Row.WeatherWeights.Add(FName(TEXT("Clear_Skies")), ClearW);
			Row.WeatherWeights.Add(FName(TEXT("Partly_Cloudy")), CloudyW * 0.6f);
			Row.WeatherWeights.Add(FName(TEXT("Cloudy")), CloudyW);
			Row.WeatherWeights.Add(FName(TEXT("Overcast")), CloudyW * 0.5f);
			Row.WeatherWeights.Add(FName(TEXT("Foggy")), CloudyW * 0.25f);
			Row.WeatherWeights.Add(FName(TEXT("Rain_Light")), RainW * 0.7f);
			Row.WeatherWeights.Add(FName(TEXT("Rain")), RainW);
			Row.WeatherWeights.Add(FName(TEXT("Rain_Thunderstorm")), StormW);
			Row.WeatherWeights.Add(FName(TEXT("Snow")), SnowW);
			RuntimeClimateDataTable->AddRow(RowName, Row);
		};

		// Global fallback (0, 0, -1)
		AddRow(TEXT("Global_Fallback"), 0, 0, -1, 45.0f, 30.0f, 18.0f, 5.0f, 2.0f, 12.0f, 24.0f);
		// Monthly defaults (M, 0, -1)
		for (int32 M = 1; M <= 12; ++M)
		{
			const bool bWinter = (M == 12 || M == 1 || M == 2);
			const bool bSummer = (M >= 6 && M <= 8);
			AddRow(
				*FString::Printf(TEXT("Month_%02d_Default"), M),
				M, 0, -1,
				bWinter ? 30.0f : (bSummer ? 44.0f : 42.0f),
				32.0f,
				bSummer ? 28.0f : (bWinter ? 5.0f : 18.0f),
				bSummer ? 14.0f : (bWinter ? 0.0f : 3.0f),
				bWinter ? 35.0f : 0.0f,
				bWinter ? -5.0f : (bSummer ? 24.0f : 14.0f),
				bWinter ? 6.0f : (bSummer ? 34.0f : 23.0f));
		}
		// Specific day (3, 1, -1) and exact slot (3, 1, 2) + Leap Day (2, 29, -1)
		AddRow(TEXT("Spring_Opening_Day"), 3, 1, -1, 60.0f, 25.0f, 12.0f, 3.0f, 0.0f, 15.0f, 23.0f);
		AddRow(TEXT("Spring_Opening_Slot2"), 3, 1, 2, 20.0f, 40.0f, 30.0f, 10.0f, 0.0f, 16.0f, 22.0f);
		AddRow(TEXT("LeapDay_Feb29"), 2, 29, -1, 15.0f, 30.0f, 5.0f, 0.0f, 50.0f, -4.0f, 3.0f);

		RuntimeClimateProfile->ProbabilityDataTable = RuntimeClimateDataTable;

		// Compile Mode C BakedAssetData (365/366 days O(1) index table)
		FString CompileErr;
		UUDSC_WeatherProbabilityEngine::CompileDataTableToCompiledEntries(
			RuntimeClimateDataTable,
			RuntimeClimateProfile->WeatherPalette,
			RuntimeClimateProfile->Granularity,
			RuntimeClimateProfile->CompiledEntries,
			CompileErr);

		// Write valid Mode B External JSON (Schema v2) file in Saved/UDSCLevel/ClimateTest_v2.json (Authority only)
		const FString JsonRelPath = TEXT("Saved/UDSCLevel/ClimateTest_v2.json");
		const FString JsonFullPath = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), JsonRelPath));
		if (HasAuthority())
		{
			TArray<FString> EntryJsonLines;
			EntryJsonLines.Reserve(RuntimeClimateProfile->CompiledEntries.Num());
			for (const FUDSC_CompiledClimateDayEntry& DayEntry : RuntimeClimateProfile->CompiledEntries)
			{
				TArray<FString> SlotStrings;
				for (const FUDSC_CompiledClimateSlot& Slot : DayEntry.Slots)
				{
					TArray<FString> WeightStrings;
					for (float W : Slot.NormalizedWeights)
					{
						WeightStrings.Add(FString::Printf(TEXT("%.4f"), W));
					}
					SlotStrings.Add(FString::Printf(TEXT("[%s]"), *FString::Join(WeightStrings, TEXT(","))));
				}
				EntryJsonLines.Add(FString::Printf(
					TEXT("    { \"m\": %d, \"d\": %d, \"sample_years\": %d, \"temp_min\": %.1f, \"temp_max\": %.1f, \"humidity_min\": %.1f, \"humidity_max\": %.1f, \"slots\": [ %s ] }"),
					DayEntry.Month,
					DayEntry.Day,
					DayEntry.SampleYears,
					DayEntry.TemperatureRangeCelsius.X,
					DayEntry.TemperatureRangeCelsius.Y,
					DayEntry.HumidityRangePercent.X,
					DayEntry.HumidityRangePercent.Y,
					*FString::Join(SlotStrings, TEXT(", "))));
			}

			const FString JsonContent = FString::Printf(
				TEXT("{\n")
				TEXT("  \"schema_version\": 2,\n")
				TEXT("  \"granularity\": \"Period\",\n")
				TEXT("  \"weather_ids\": [ \"Clear_Skies\", \"Partly_Cloudy\", \"Cloudy\", \"Overcast\", \"Foggy\", \"Rain_Light\", \"Rain\", \"Rain_Thunderstorm\", \"Snow\" ],\n")
				TEXT("  \"entries\": [\n%s\n  ]\n")
				TEXT("}\n"),
				*FString::Join(EntryJsonLines, TEXT(",\n")));
			FFileHelper::SaveStringToFile(JsonContent, *JsonFullPath);
		}
		RuntimeClimateProfile->ExternalJsonRelativePath = JsonFullPath;
	}
}

AUDSC_LevelMockEnvironmentActor* AUDSC_LevelGameState::FindZone4MockProbe() const
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	for (TActorIterator<AUDSC_LevelMockEnvironmentActor> It(World); It; ++It)
	{
		AUDSC_LevelMockEnvironmentActor* Mock = *It;
		if (!IsValid(Mock) || Mock == LocalStandaloneFallbackProbe) continue;
		return Mock;
	}
	return LocalStandaloneFallbackProbe.Get();
}

void AUDSC_LevelGameState::SetManagedSkyActorVisible(AActor* Actor, bool bVisible)
{
	if (!IsValid(Actor)) return;
	Actor->SetActorHiddenInGame(!bVisible);
	Actor->SetActorTickEnabled(bVisible);

	TInlineComponentArray<USceneComponent*> SceneComps(Actor);
	if (!bVisible)
	{
		for (USceneComponent* Comp : SceneComps)
		{
			if (!Comp) continue;
			if (!SavedUDSComponentVisibility.Contains(Comp))
			{
				SavedUDSComponentVisibility.Add(Comp, Comp->IsVisible());
			}
			Comp->SetVisibility(false, false);
		}
	}
	else
	{
		for (USceneComponent* Comp : SceneComps)
		{
			if (!Comp) continue;
			if (const bool* bWasVisible = SavedUDSComponentVisibility.Find(Comp))
			{
				Comp->SetVisibility(*bWasVisible, false);
				SavedUDSComponentVisibility.Remove(Comp);
			}
		}
	}
}

void AUDSC_LevelGameState::RefreshSkyEnvironmentRig()
{
	UWorld* World = GetWorld();
	if (!World) return;

	UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(World);
	if (!Subsys) return;

	AUDSC_LevelMockEnvironmentActor* Zone4Probe = nullptr;
	for (TActorIterator<AUDSC_LevelMockEnvironmentActor> It(World); It; ++It)
	{
		AUDSC_LevelMockEnvironmentActor* Candidate = *It;
		if (!IsValid(Candidate) || Candidate == LocalStandaloneFallbackProbe) continue;
		Zone4Probe = Candidate;
		break;
	}

	if (Zone4Probe && IsValid(LocalStandaloneFallbackProbe))
	{
		LocalStandaloneFallbackProbe->Destroy();
		LocalStandaloneFallbackProbe = nullptr;
	}

	const bool bCanRenderRealUDS = FApp::CanEverRender() && !GIsAutomationTesting;
	bool bActivatedRealUDS = false;

	if (!IsValid(LocalFallbackSkyActor))
	{
		for (TActorIterator<AUDSC_LevelFallbackSkyActor> It(World); It; ++It)
		{
			if (IsValid(*It))
			{
				LocalFallbackSkyActor = *It;
				break;
			}
		}
	}

	if (bPreferRealUDS && bCanRenderRealUDS &&
		FPackageName::DoesPackageExist(TEXT("/Game/UltraDynamicSky/Blueprints/Ultra_Dynamic_Sky")))
	{
		UClass* UDSSkyClass = StaticLoadClass(
			AActor::StaticClass(),
			nullptr,
			TEXT("/Game/UltraDynamicSky/Blueprints/Ultra_Dynamic_Sky.Ultra_Dynamic_Sky_C"));

		UClass* UDWWeatherClass = FPackageName::DoesPackageExist(TEXT("/Game/UltraDynamicSky/Blueprints/Ultra_Dynamic_Weather"))
			? StaticLoadClass(
				AActor::StaticClass(),
				nullptr,
				TEXT("/Game/UltraDynamicSky/Blueprints/Ultra_Dynamic_Weather.Ultra_Dynamic_Weather_C"))
			: nullptr;

		if (UDSSkyClass)
		{
			if (!IsValid(LocalRealUDSSkyActor))
			{
				for (TActorIterator<AActor> It(World, UDSSkyClass); It; ++It)
				{
					if (IsValid(*It))
					{
						LocalRealUDSSkyActor = *It;
						break;
					}
				}
			}
			if (!IsValid(LocalRealUDSSkyActor))
			{
				AActor* SpawnedUDS = World->SpawnActorDeferred<AActor>(
					UDSSkyClass,
					FTransform::Identity,
					nullptr,
					nullptr,
					ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
				if (SpawnedUDS)
				{
					SpawnedUDS->SetReplicates(false);
					SpawnedUDS->Tags.AddUnique(FName(TEXT("UDSC.Sky")));
					SpawnedUDS->Tags.AddUnique(FName(TEXT("Ultra_Dynamic_Sky")));
					SpawnedUDS->Tags.AddUnique(FName(TEXT("UDSC_KeepEnvironment")));
					SpawnedUDS->FinishSpawning(FTransform::Identity);
					LocalRealUDSSkyActor = SpawnedUDS;
				}
			}

			if (UDWWeatherClass && !IsValid(LocalRealUDWWeatherActor))
			{
				for (TActorIterator<AActor> It(World, UDWWeatherClass); It; ++It)
				{
					if (IsValid(*It))
					{
						LocalRealUDWWeatherActor = *It;
						break;
					}
				}
				if (!IsValid(LocalRealUDWWeatherActor))
				{
					AActor* SpawnedUDW = World->SpawnActorDeferred<AActor>(
						UDWWeatherClass,
						FTransform::Identity,
						nullptr,
						nullptr,
						ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
					if (SpawnedUDW)
					{
						SpawnedUDW->SetReplicates(false);
						SpawnedUDW->Tags.AddUnique(FName(TEXT("UDSC.Weather")));
						SpawnedUDW->Tags.AddUnique(FName(TEXT("Ultra_Dynamic_Weather")));
						SpawnedUDW->Tags.AddUnique(FName(TEXT("UDSC_KeepEnvironment")));
						SpawnedUDW->FinishSpawning(FTransform::Identity);
						LocalRealUDWWeatherActor = SpawnedUDW;
					}
				}
			}

			if (IsValid(LocalRealUDSSkyActor))
			{
				SetManagedSkyActorVisible(LocalRealUDSSkyActor, true);
				if (IsValid(LocalRealUDWWeatherActor))
				{
					SetManagedSkyActorVisible(LocalRealUDWWeatherActor, true);
				}
				if (IsValid(LocalFallbackSkyActor))
				{
					LocalFallbackSkyActor->SetFallbackSkyEnabled(false);
				}
				if (Zone4Probe)
				{
					Zone4Probe->SetActiveAsReflectionDriver(false);
				}

				Subsys->SetSkyActor(LocalRealUDSSkyActor);
				Subsys->SetWeatherActor(IsValid(LocalRealUDWWeatherActor) ? LocalRealUDWWeatherActor.Get() : static_cast<AActor*>(Zone4Probe));
				bActivatedRealUDS = true;
			}
		}
	}

	bUsingRealUDSActive = bActivatedRealUDS;

	if (!bActivatedRealUDS)
	{
		if (IsValid(LocalRealUDSSkyActor))
		{
			SetManagedSkyActorVisible(LocalRealUDSSkyActor, false);
		}
		if (IsValid(LocalRealUDWWeatherActor))
		{
			SetManagedSkyActorVisible(LocalRealUDWWeatherActor, false);
		}

		if (!IsValid(LocalFallbackSkyActor))
		{
			for (TActorIterator<AUDSC_LevelFallbackSkyActor> It(World); It; ++It)
			{
				if (IsValid(*It))
				{
					LocalFallbackSkyActor = *It;
					break;
				}
			}
		}
		if (!IsValid(LocalFallbackSkyActor))
		{
			FActorSpawnParameters FallbackParams;
			FallbackParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			LocalFallbackSkyActor = World->SpawnActor<AUDSC_LevelFallbackSkyActor>(
				AUDSC_LevelFallbackSkyActor::StaticClass(),
				FVector::ZeroVector,
				FRotator::ZeroRotator,
				FallbackParams);
		}
		if (IsValid(LocalFallbackSkyActor))
		{
			LocalFallbackSkyActor->SetFallbackSkyEnabled(true);
		}

		AUDSC_LevelMockEnvironmentActor* ActiveMock = Zone4Probe;
		// On multiplayer clients, wait for the replicated Zone 4 probe instead of spawning a duplicate overlapping sphere.
		if (!ActiveMock && (HasAuthority() || World->GetNetMode() != NM_Client))
		{
			if (!IsValid(LocalStandaloneFallbackProbe))
			{
				AActor* DeferredProbe = World->SpawnActorDeferred<AUDSC_LevelMockEnvironmentActor>(
					AUDSC_LevelMockEnvironmentActor::StaticClass(),
					FTransform(FRotator(0.0f, -135.0f, 0.0f), FVector(640.0f, 3660.0f, 10.0f)),
					nullptr,
					nullptr,
					ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
				if (AUDSC_LevelMockEnvironmentActor* CastProbe = Cast<AUDSC_LevelMockEnvironmentActor>(DeferredProbe))
				{
					CastProbe->SetReplicates(false);
					CastProbe->ConfigureMockRole(true);
					CastProbe->FinishSpawning(FTransform(FRotator(0.0f, -135.0f, 0.0f), FVector(640.0f, 3660.0f, 10.0f)));
					LocalStandaloneFallbackProbe = CastProbe;
				}
			}
			ActiveMock = LocalStandaloneFallbackProbe.Get();
		}

		if (ActiveMock)
		{
			ActiveMock->SetActiveAsReflectionDriver(true);
			Subsys->SetSkyActor(ActiveMock);
			Subsys->SetWeatherActor(ActiveMock);
		}
	}

	if (TimeWeatherComponent)
	{
		TimeWeatherComponent->NotifyWeatherActorChanged();
		const FUDSC_TimeWeatherState& St = TimeWeatherComponent->GetState();
		Subsys->SetSkyDate(St.Year, St.Month, St.Day);

		UUDSC_ClimateProfileAsset* ActiveClimate = TimeWeatherComponent->GetClimateProfile()
			? TimeWeatherComponent->GetClimateProfile()
			: RuntimeClimateProfile.Get();
		if (ActiveClimate)
		{
			Subsys->ApplySolarSimulationSettings(ActiveClimate->Geography);
			if (!St.WeatherPresetId.IsNone())
			{
				const TSoftObjectPtr<UObject> SoftPreset = ActiveClimate->GetUDWWeatherPreset(St.WeatherPresetId);
				if (UObject* PresetObj = SoftPreset.IsNull() ? nullptr : SoftPreset.LoadSynchronous())
				{
					Subsys->SetWeatherPreset(PresetObj, 0.0f);
				}
			}
		}

		UUDSC_SkyWeatherProfile* ProfileToApply = CustomMutableSkyProfile
			? CustomMutableSkyProfile.Get()
			: (RuntimeSkyProfiles.Num() > 0 ? RuntimeSkyProfiles[0].Get() : nullptr);
		if (ProfileToApply)
		{
			Subsys->ApplySkyWeatherProfile(ProfileToApply);
		}

		Subsys->ConfigureSkyContinuousTime(TimeWeatherComponent->ShouldAnimateUDSTimeOfDay(), St.FullDayRealSeconds, St.TimeSpeed);
		Subsys->SetTimeOfDay(TimeWeatherComponent->CalculateContinuousUDSTimeOfDay());
	}
}

FString AUDSC_LevelGameState::ToggleSkyDriverModeAuthoritative(TOptional<bool> bUseChineseOverride)
{
	bPreferRealUDS = !bPreferRealUDS;
	RefreshSkyEnvironmentRig();
	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);

	if (bUsingRealUDSActive)
	{
		return bZh
			? TEXT("天空驱动 -> 真实 UDS + UDW 已激活（展区 4 模拟探针转为被动遥测）。")
			: TEXT("Sky Driver -> REAL UDS + UDW Active (Zone 4 Mock Probe in passive telemetry mode).");
	}
	if (bPreferRealUDS)
	{
		return bZh
			? TEXT("天空驱动 -> 已请求真实 UDS，但 UDS 资产缺失或为无头环境；当前使用纯 C++ 天空与模拟探针。")
			: TEXT("Sky Driver -> Requested Real UDS, but UDS package absent/headless; Pure-C++ Movable Sky + Mock Probe active.");
	}
	return bZh
		? TEXT("天空驱动 -> 纯 C++ 可动天空 + 展区 4 单反射探针已激活。")
		: TEXT("Sky Driver -> PURE C++ MOVABLE SKY + Zone 4 Single Reflection Probe Active.");
}

void AUDSC_LevelGameState::EnsureRuntimeCalendarAndClimateAssets()
{
	BindTimeWeatherDelegates();
	if (!TimeWeatherComponent) return;

	BuildLocalRuntimeDataAssetsIfNeeded();

	TimeWeatherComponent->ServerConfigureCalendarAndClimate(
		RuntimeCalendarConfig,
		RuntimeClimateProfile,
		CustomMutableSkyProfile ? CustomMutableSkyProfile.Get() : (RuntimeSkyProfiles.Num() > 0 ? RuntimeSkyProfiles[0].Get() : nullptr));

	if (!bAssetsProvisioned)
	{
		bAssetsProvisioned = true;
		TimeWeatherComponent->ServerInitializeCalendar(2026, 3);
		TimeWeatherComponent->ServerSetTimeOfDay(836.0f);
		TimeWeatherComponent->ServerSetWeatherByPresetId(FName(TEXT("Clear_Skies")), 0.0f);
	}

	SyncShowcaseConfigSnapshotFromRuntime();
	RefreshSkyEnvironmentRig();
}

FString AUDSC_LevelGameState::SetCalendarModeAuthoritative(EUDSC_CalendarMode NewMode, int32 FixedDays, TOptional<bool> bUseChineseOverride)
{
	EnsureRuntimeCalendarAndClimateAssets();
	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);
	if (!RuntimeCalendarConfig || !TimeWeatherComponent) return bZh ? TEXT("缺少日历配置或时间天气组件") : TEXT("Missing CalendarConfig or TimeWeatherComponent");

	RuntimeCalendarConfig->CalendarMode = NewMode;
	RuntimeCalendarConfig->FixedDaysCount = FMath::Clamp(FixedDays, 1, 31);
	TimeWeatherComponent->ServerSetCalendarConfig(RuntimeCalendarConfig, true);
	SyncShowcaseConfigSnapshotFromRuntime();

	const TCHAR* ModeName = bZh ? TEXT("连续公历") : TEXT("ContinuousGregorian");
	switch (NewMode)
	{
	case EUDSC_CalendarMode::ContinuousGregorian: ModeName = bZh ? TEXT("连续公历（含闰年）") : TEXT("ContinuousGregorian (Gregorian + Leap Years)"); break;
	case EUDSC_CalendarMode::FixedDaysPerMonth: ModeName = bZh ? TEXT("每月固定天数") : TEXT("FixedDaysPerMonth"); break;
	case EUDSC_CalendarMode::SparseEventDriven: ModeName = bZh ? TEXT("稀疏事件驱动（随机小镇日 + 固定节日）") : TEXT("SparseEventDriven (RandomTown + FixedEvents)"); break;
	case EUDSC_CalendarMode::CustomDateSequence: ModeName = bZh ? TEXT("自定义日期序列") : TEXT("CustomDateSequence (Hand-Authored Sequence)"); break;
	}

	return bZh
		? FString::Printf(
			TEXT("日历模式 -> %s | 固定天数=%d | 当前日期=%s（本月 %d 天）"),
			ModeName,
			RuntimeCalendarConfig->FixedDaysCount,
			*TimeWeatherComponent->GetCurrentDate().ToDateString(),
			TimeWeatherComponent->GetState().MonthDayCount)
		: FString::Printf(
			TEXT("CalendarMode -> %s | FixedDays=%d | ActiveDate=%s (MonthDays=%d)"),
			ModeName,
			RuntimeCalendarConfig->FixedDaysCount,
			*TimeWeatherComponent->GetCurrentDate().ToDateString(),
			TimeWeatherComponent->GetState().MonthDayCount);
}

FString AUDSC_LevelGameState::JumpToCalendarDateAuthoritative(int32 Year, int32 Month, int32 Day, float TimeOfDay, TOptional<bool> bUseChineseOverride)
{
	EnsureRuntimeCalendarAndClimateAssets();
	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);
	if (!TimeWeatherComponent) return bZh ? TEXT("缺少时间天气组件") : TEXT("Missing TimeWeatherComponent");

	FUDSC_TimeWeatherSaveData JumpSave;
	TimeWeatherComponent->CaptureSaveState(JumpSave);

	const int32 SafeYear = FMath::Clamp(Year, 1, 9999);
	const int32 SafeMonth = FMath::Clamp(Month, 1, 12);
	const int32 MaxDaysInMonth = FMath::Max(
		1,
		RuntimeCalendarConfig
			? RuntimeCalendarConfig->GetDaysInMonth(SafeYear, SafeMonth)
			: FDateTime::DaysInMonth(SafeYear, SafeMonth));
	const int32 SafeDay = FMath::Clamp(Day, 1, MaxDaysInMonth);
	const float SafeTimeOfDay = FMath::IsFinite(TimeOfDay) ? FMath::Clamp(TimeOfDay, 0.0f, 2600.0f) : 800.0f;

	JumpSave.State.CurrentDate = UDSCLevelDateHelper::MakeDate(SafeYear, SafeMonth, SafeDay);
	JumpSave.State.Year = SafeYear;
	JumpSave.State.Month = SafeMonth;
	JumpSave.State.Day = SafeDay;
	const int32 GregDay = FMath::Clamp(SafeDay, 1, FDateTime::DaysInMonth(SafeYear, SafeMonth));
	JumpSave.State.DayOfWeek = static_cast<int32>(FDateTime(SafeYear, SafeMonth, GregDay).GetDayOfWeek());
	JumpSave.State.TimeOfDay = SafeTimeOfDay;
	JumpSave.State.CurrentTimeOfDay = SafeTimeOfDay;
	JumpSave.State.bClockStopReached = false;
	JumpSave.WeatherTransition = FUDSC_WeatherTransitionSaveState();
	JumpSave.WeatherTransitionState = FUDSC_WeatherTransitionSaveState();

	const TArray<FUDSC_CalendarDate> Schedule = TimeWeatherComponent->GetMonthSchedule(JumpSave.State.Year, JumpSave.State.Month);
	JumpSave.State.MonthDayCount = Schedule.Num() > 0 ? Schedule.Num() : MaxDaysInMonth;
	for (int32 i = 0; i < Schedule.Num(); ++i)
	{
		if (Schedule[i].Day == JumpSave.State.Day)
		{
			JumpSave.State.CurrentDate = Schedule[i];
			JumpSave.State.CompletedDaysInMonth = i;
			break;
		}
	}

	if (RuntimeClimateProfile)
	{
		FName OutPreset = JumpSave.State.WeatherPresetId;
		float OutTemp = JumpSave.State.CurrentTemperatureCelsius;
		float OutHum = JumpSave.State.CurrentHumidityPercent;
		const int32 SeedSalt = JumpSave.State.Year * 10000 + JumpSave.State.Month * 100 + JumpSave.State.Day;
		if (UUDSC_WeatherProbabilityEngine::EvaluateWeatherForTimeOfDay(
			RuntimeClimateProfile,
			JumpSave.State.Year,
			JumpSave.State.Month,
			JumpSave.State.Day,
			JumpSave.State.TimeOfDay,
			RuntimeClimateProfile->Granularity,
			SeedSalt,
			JumpSave.State.WeatherPresetId,
			JumpSave.State.WeatherConsecutiveSlots,
			true,
			OutPreset,
			OutTemp,
			OutHum))
		{
			JumpSave.State.WeatherPresetId = OutPreset;
			JumpSave.State.WeatherFamily = RuntimeClimateProfile->FindFamily(OutPreset);
			JumpSave.State.bCountsAsRain = RuntimeClimateProfile->IsRainyWeatherPreset(OutPreset);
			JumpSave.State.CurrentTemperatureCelsius = OutTemp;
			JumpSave.State.CurrentHumidityPercent = OutHum;
		}
	}

	TimeWeatherComponent->ApplySaveState(JumpSave);

	const FUDSC_TimeWeatherState& St = TimeWeatherComponent->GetState();
	return bZh
		? FString::Printf(
			TEXT("已跳转日期=%s | 星期=%d | 季节=%s | 时间=%.0f | 天气=%s (%.1fC)"),
			*St.CurrentDate.ToDateString(),
			St.DayOfWeek,
			*UDSCLevelDateHelper::LocalizeSeasonName(TimeWeatherComponent->GetSeasonId(), true),
			St.TimeOfDay,
			*UDSCLevelDateHelper::LocalizeWeatherName(St.WeatherPresetId, true),
			St.CurrentTemperatureCelsius)
		: FString::Printf(
			TEXT("Jumped to Date=%s | DayOfWeek=%d | Season=%s | Time=%.0f | Weather=%s (%.1fC)"),
			*St.CurrentDate.ToDateString(),
			St.DayOfWeek,
			*TimeWeatherComponent->GetSeasonId().ToString(),
			St.TimeOfDay,
			*St.WeatherPresetId.ToString(),
			St.CurrentTemperatureCelsius);
}

FString AUDSC_LevelGameState::SetClimateSourceAuthoritative(EUDSC_ClimateSourceType NewSourceType, TOptional<bool> bUseChineseOverride)
{
	EnsureRuntimeCalendarAndClimateAssets();
	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);
	if (!RuntimeClimateProfile || !TimeWeatherComponent) return bZh ? TEXT("缺少气候配置") : TEXT("Missing ClimateProfile");

	RuntimeClimateProfile->SourceType = NewSourceType;
	if (NewSourceType == EUDSC_ClimateSourceType::BakedAssetData && RuntimeClimateProfile->CompiledEntries.Num() == 0)
	{
		FString CompileErr;
		UUDSC_WeatherProbabilityEngine::CompileDataTableToCompiledEntries(
			RuntimeClimateDataTable,
			RuntimeClimateProfile->WeatherPalette,
			RuntimeClimateProfile->Granularity,
			RuntimeClimateProfile->CompiledEntries,
			CompileErr);
	}
	TimeWeatherComponent->ServerSetClimateProfile(RuntimeClimateProfile);
	SyncShowcaseConfigSnapshotFromRuntime();

	const FUDSC_CalendarDate CurrDate = TimeWeatherComponent->GetCurrentDate();
	JumpToCalendarDateAuthoritative(CurrDate.Year, CurrDate.Month, CurrDate.Day, TimeWeatherComponent->GetTimeOfDay(), bZh);

	const TCHAR* SourceStr = bZh ? TEXT("数据表 CSV") : TEXT("DataTableCSV");
	if (NewSourceType == EUDSC_ClimateSourceType::ExternalJson) SourceStr = bZh ? TEXT("外部 JSON (Saved/UDSCLevel/ClimateTest_v2.json)") : TEXT("ExternalJson (Saved/UDSCLevel/ClimateTest_v2.json)");
	else if (NewSourceType == EUDSC_ClimateSourceType::BakedAssetData) SourceStr = bZh ? TEXT("烘焙资产（365天 O(1) 查表数组）") : TEXT("BakedAssetData (365-Day O(1) Compiled Array)");

	const FUDSC_TimeWeatherState& St = TimeWeatherComponent->GetState();
	return bZh
		? FString::Printf(
			TEXT("气候数据源 -> %s | 天气=%s | 温度=%.1fC"),
			SourceStr,
			*UDSCLevelDateHelper::LocalizeWeatherName(St.WeatherPresetId, true),
			St.CurrentTemperatureCelsius)
		: FString::Printf(
			TEXT("Climate Source -> %s | Weather=%s | Temp=%.1fC"),
			SourceStr,
			*St.WeatherPresetId.ToString(),
			St.CurrentTemperatureCelsius);
}

FString AUDSC_LevelGameState::SetGranularityAuthoritative(EUDSC_WeatherGranularity NewGranularity, TOptional<bool> bUseChineseOverride)
{
	EnsureRuntimeCalendarAndClimateAssets();
	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);
	if (!RuntimeClimateProfile || !TimeWeatherComponent) return bZh ? TEXT("缺少气候配置") : TEXT("Missing ClimateProfile");

	RuntimeClimateProfile->Granularity = NewGranularity;
	SyncShowcaseConfigSnapshotFromRuntime();
	TimeWeatherComponent->ServerSetTimeOfDay(TimeWeatherComponent->GetTimeOfDay());

	const int32 SlotsPerDay = (NewGranularity == EUDSC_WeatherGranularity::Daily)
		? 1
		: ((NewGranularity == EUDSC_WeatherGranularity::Period) ? 4 : 24);
	const int32 ActiveSlot = UUDSC_WeatherProbabilityEngine::GetSlotIndexForTimeOfDay(TimeWeatherComponent->GetTimeOfDay(), NewGranularity);
	return bZh
		? FString::Printf(
			TEXT("时间粒度 -> 每日 %d 槽 | 当前槽位=%d | 天气=%s"),
			SlotsPerDay,
			ActiveSlot,
			*UDSCLevelDateHelper::LocalizeWeatherName(TimeWeatherComponent->GetWeatherPresetId(), true))
		: FString::Printf(
			TEXT("Granularity -> %d Slots/Day | Current Slot=%d | Weather=%s"),
			SlotsPerDay,
			ActiveSlot,
			*TimeWeatherComponent->GetWeatherPresetId().ToString());
}

FString AUDSC_LevelGameState::ResampleCurrentSlotWeatherAuthoritative(TOptional<bool> bUseChineseOverride)
{
	EnsureRuntimeCalendarAndClimateAssets();
	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);
	if (!RuntimeClimateProfile || !TimeWeatherComponent) return bZh ? TEXT("缺少气候配置或时间天气组件") : TEXT("Missing ClimateProfile or TimeWeatherComponent");

	const FUDSC_TimeWeatherState& St = TimeWeatherComponent->GetState();
	FName OutPreset = St.WeatherPresetId;
	float OutTemp = St.CurrentTemperatureCelsius;
	float OutHum = St.CurrentHumidityPercent;
	++ResampleSaltCounter;
	const int32 SeedSalt = St.Year * 10000 + St.Month * 100 + St.Day + ResampleSaltCounter * 7919;

	if (!UUDSC_WeatherProbabilityEngine::EvaluateWeatherForTimeOfDay(
		RuntimeClimateProfile,
		St.Year,
		St.Month,
		St.Day,
		St.TimeOfDay,
		RuntimeClimateProfile->Granularity,
		SeedSalt,
		St.WeatherPresetId,
		St.WeatherConsecutiveSlots,
		false,
		OutPreset,
		OutTemp,
		OutHum))
	{
		return bZh ? TEXT("当前时段重采样天气失败。") : TEXT("Failed to resample weather for current slot.");
	}

	FUDSC_TimeWeatherSaveData ResampleSave;
	TimeWeatherComponent->CaptureSaveState(ResampleSave);
	ResampleSave.State.WeatherPresetId = OutPreset;
	ResampleSave.State.WeatherFamily = RuntimeClimateProfile->FindFamily(OutPreset);
	ResampleSave.State.bCountsAsRain = RuntimeClimateProfile->IsRainyWeatherPreset(OutPreset);
	ResampleSave.State.CurrentTemperatureCelsius = OutTemp;
	ResampleSave.State.CurrentHumidityPercent = OutHum;
	ResampleSave.State.WeatherConsecutiveSlots = (OutPreset == St.WeatherPresetId) ? (St.WeatherConsecutiveSlots + 1) : 1;
	ResampleSave.State.WeatherPresetConsecutiveSlots = ResampleSave.State.WeatherConsecutiveSlots;
	ResampleSave.WeatherTransition = FUDSC_WeatherTransitionSaveState();
	ResampleSave.WeatherTransitionState = FUDSC_WeatherTransitionSaveState();
	TimeWeatherComponent->ApplySaveState(ResampleSave);

	return bZh
		? FString::Printf(
			TEXT("已重采样当前时段天气 -> %s (%.1f°C, 湿度 %.0f%%)"),
			*UDSCLevelDateHelper::LocalizeWeatherName(OutPreset, true),
			OutTemp,
			OutHum)
		: FString::Printf(
			TEXT("Resampled Current Slot Weather -> %s (%.1fC, Humidity %.0f%%)"),
			*OutPreset.ToString(),
			OutTemp,
			OutHum);
}

FString AUDSC_LevelGameState::Run100StepMarkovAudit(TOptional<bool> bUseChineseOverride)
{
	EnsureRuntimeCalendarAndClimateAssets();
	if (!RuntimeClimateProfile) return TEXT("Missing ClimateProfile");

	FName CurrWeather = FName(TEXT("Clear_Skies"));
	EUDSC_WeatherFamily CurrFamily = EUDSC_WeatherFamily::Clear;
	int32 ConsecutiveSlots = 1;

	int32 DirectClearToPrecipViolations = 0;
	int32 AbruptRainSnowTransitions = 0;
	int32 TotalTransitions = 0;
	TMap<FName, int32> Histogram;

	FUDSC_ResolvedClimateSlotData SlotData;
	UUDSC_WeatherProbabilityEngine::ResolveSlotDistribution(RuntimeClimateProfile, 3, 1, 1, SlotData);
	SlotData.WeatherIds.Add(FName(TEXT("Snow")));
	SlotData.BaseWeights.Add(12.0f);

	for (int32 Step = 0; Step < 100; ++Step)
	{
		FName SampledId = NAME_None;
		float SampledTemp = 18.0f;
		float SampledHum = 55.0f;
		UUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
			RuntimeClimateProfile,
			SlotData,
			2026,
			3,
			1,
			Step,
			20261105 + Step * 17,
			CurrWeather,
			ConsecutiveSlots,
			false,
			SampledId,
			SampledTemp,
			SampledHum);

		const EUDSC_WeatherFamily SampledFamily = RuntimeClimateProfile->FindFamily(SampledId);
		Histogram.FindOrAdd(SampledId)++;

		if (SampledId != CurrWeather)
		{
			TotalTransitions++;
			const bool bPrevClear = (CurrFamily == EUDSC_WeatherFamily::Clear);
			const bool bNextPrecip = UUDSC_WeatherProbabilityEngine::IsPrecipitationFamily(SampledFamily);
			if (RuntimeClimateProfile->ContinuityRules.bEnableWeatherContinuity &&
				RuntimeClimateProfile->ContinuityRules.bRequireCloudTransitionForPrecipitation &&
				bPrevClear && bNextPrecip)
			{
				DirectClearToPrecipViolations++;
			}

			if (UUDSC_WeatherProbabilityEngine::IsAbruptFamilyTransition(CurrFamily, SampledFamily))
			{
				AbruptRainSnowTransitions++;
			}
			ConsecutiveSlots = 1;
		}
		else
		{
			ConsecutiveSlots++;
		}

		CurrWeather = SampledId;
		CurrFamily = SampledFamily;
	}

	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);
	TArray<FString> DistParts;
	for (const TPair<FName, int32>& Pair : Histogram)
	{
		DistParts.Add(FString::Printf(TEXT("%s:%d"), *UDSCLevelDateHelper::LocalizeWeatherName(Pair.Key, bZh), Pair.Value));
	}

	LastMarkovAuditReport = bZh
		? FString::Printf(
			TEXT("[100步马尔可夫审计] 切换=%d | DirectClear->PrecipViolations=%d (云桥开启时应为0) | 突变切换=%d | 分布: %s"),
			TotalTransitions,
			DirectClearToPrecipViolations,
			AbruptRainSnowTransitions,
			*FString::Join(DistParts, TEXT(", ")))
		: FString::Printf(
			TEXT("[100-Step Markov Audit] Transitions=%d | DirectClear->PrecipViolations=%d (Expected 0 when CloudBridge ON) | AbruptTransitions=%d | Distribution: %s"),
			TotalTransitions,
			DirectClearToPrecipViolations,
			AbruptRainSnowTransitions,
			*FString::Join(DistParts, TEXT(", ")));

	return LastMarkovAuditReport;
}

FString AUDSC_LevelGameState::Run26FieldBindingAudit(TOptional<bool> bUseChineseOverride)
{
	EnsureRuntimeCalendarAndClimateAssets();
	UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this);
	if (!Subsys) return TEXT("Missing UUDSC_ControlSubsystem");

	AActor* SkyActor = Subsys->GetSkyActor();
	AActor* WeatherActor = Subsys->GetWeatherActor();
	if (!SkyActor && !WeatherActor)
	{
		if (AUDSC_LevelMockEnvironmentActor* MockProbe = FindZone4MockProbe())
		{
			SkyActor = MockProbe;
			WeatherActor = MockProbe;
		}
	}

	const TConstArrayView<FUDSC_ProfileBinding> AllBindings = FUDSC_ProfileBindings::GetAll();
	TArray<FString> UnboundList;
	const int32 UnboundCount = FUDSC_ProfileBindings::FindUnbound(SkyActor, WeatherActor, UnboundList);
	const int32 TotalBindings = AllBindings.Num();
	const int32 BoundCount = FMath::Max(0, TotalBindings - UnboundCount);

	FString UnboundDetail;
	if (UnboundList.Num() > 0)
	{
		TArray<FString> Preview;
		const int32 PreviewCount = FMath::Min(5, UnboundList.Num());
		for (int32 i = 0; i < PreviewCount; ++i) Preview.Add(UnboundList[i]);
		UnboundDetail = FString::Printf(TEXT(" | Missing=[%s%s]"), *FString::Join(Preview, TEXT(", ")), UnboundList.Num() > PreviewCount ? TEXT(", ...") : TEXT(""));
	}

	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);
	LastBindingAuditReport = bZh
		? FString::Printf(
			TEXT("[%d字段绑定审计] Bound=%d / %d (Unbound=%d) | 天空目标=%s | 天气目标=%s%s"),
			TotalBindings,
			BoundCount,
			TotalBindings,
			UnboundCount,
			SkyActor ? *SkyActor->GetClass()->GetName() : TEXT("None"),
			WeatherActor ? *WeatherActor->GetClass()->GetName() : TEXT("None"),
			*UnboundDetail)
		: FString::Printf(
			TEXT("[%d-Field ProfileBindings Audit] Bound=%d / %d (Unbound=%d) | SkyTarget=%s | WeatherTarget=%s%s"),
			TotalBindings,
			BoundCount,
			TotalBindings,
			UnboundCount,
			SkyActor ? *SkyActor->GetClass()->GetName() : TEXT("None"),
			WeatherActor ? *WeatherActor->GetClass()->GetName() : TEXT("None"),
			*UnboundDetail);

	return LastBindingAuditReport;
}

FString AUDSC_LevelGameState::LoadSkyPresetByIndex(int32 PresetIndex, TOptional<bool> bUseChineseOverride)
{
	EnsureRuntimeCalendarAndClimateAssets();
	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);
	if (!RuntimeSkyProfiles.IsValidIndex(PresetIndex) || !RuntimeSkyProfiles[PresetIndex]) return bZh ? TEXT("无效的天空天气预设索引") : TEXT("Invalid SkyWeatherProfile preset index");

	static const TCHAR* PresetNames[] = {
		TEXT("ClearMorning"),
		TEXT("OvercastNoon"),
		TEXT("StormDusk"),
		TEXT("ClearNight"),
		TEXT("SnowNight")
	};

	UUDSC_SkyWeatherProfile* Preset = RuntimeSkyProfiles[PresetIndex];
	ActiveSkyPresetIndex = PresetIndex;
	if (CustomMutableSkyProfile)
	{
		CustomMutableSkyProfile->Clouds = Preset->Clouds;
		CustomMutableSkyProfile->Celestial = Preset->Celestial;
		CustomMutableSkyProfile->AtmosphereAndFog = Preset->AtmosphereAndFog;
		CustomMutableSkyProfile->SurfaceAndWind = Preset->SurfaceAndWind;
	}

	ActiveSkyPresetName = (PresetIndex >= 0 && PresetIndex < UE_ARRAY_COUNT(PresetNames))
		? PresetNames[PresetIndex]
		: TEXT("PresetProfile");

	if (TimeWeatherComponent)
	{
		TimeWeatherComponent->ServerSetVisualProfile(CustomMutableSkyProfile ? CustomMutableSkyProfile.Get() : Preset);
	}
	if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this))
	{
		Subsys->ApplySkyWeatherProfile(CustomMutableSkyProfile ? CustomMutableSkyProfile.Get() : Preset);
		if (AUDSC_LevelMockEnvironmentActor* MockProbe = FindZone4MockProbe())
		{
			if (Subsys->GetSkyActor() != MockProbe)
			{
				MockProbe->CloudCoverage = Preset->Clouds.CloudCoverage;
				MockProbe->CloudSpeed = Preset->Clouds.CloudSpeed;
				MockProbe->VolumetricFogExtinction = Preset->AtmosphereAndFog.VolumetricFogExtinction;
				MockProbe->MaxMaterialWetness = Preset->SurfaceAndWind.MaxMaterialWetness;
				MockProbe->MaxMaterialSnowCoverage = Preset->SurfaceAndWind.MaxMaterialSnowCoverage;
				MockProbe->WindIntensity = Preset->SurfaceAndWind.WindIntensity;
				MockProbe->StarsIntensity = Preset->Celestial.StarsIntensity;
				MockProbe->AuroraIntensity = Preset->Celestial.AuroraIntensity;
			}
		}
	}
	SyncShowcaseConfigSnapshotFromRuntime();

	return bZh
		? FString::Printf(
			TEXT("已应用天空配置 [%s] -> 云量=%.2f, 湿润=%.2f, 积雪=%.2f, 风力=%.2f"),
			*ActiveSkyPresetName,
			Preset->Clouds.CloudCoverage,
			Preset->SurfaceAndWind.MaxMaterialWetness,
			Preset->SurfaceAndWind.MaxMaterialSnowCoverage,
			Preset->SurfaceAndWind.WindIntensity)
		: FString::Printf(
			TEXT("Applied SkyWeatherProfile [%s] -> Clouds=%.2f, Wetness=%.2f, Snow=%.2f, Wind=%.2f"),
			*ActiveSkyPresetName,
			Preset->Clouds.CloudCoverage,
			Preset->SurfaceAndWind.MaxMaterialWetness,
			Preset->SurfaceAndWind.MaxMaterialSnowCoverage,
			Preset->SurfaceAndWind.WindIntensity);
}

FString AUDSC_LevelGameState::ApplyCustomSkyProfileValues(
	bool bVisualsActive,
	bool bRealSun,
	bool bRealMoon,
	bool bRealStars,
	float CloudCoverage,
	float CloudSpeed,
	float LayerHeightScale,
	float WispsOpacityScale,
	float MoonScale,
	float StarsIntensity,
	float AuroraIntensity,
	float FogExtinction,
	float MaxDustCoverage,
	float WindIntensity,
	float AbsorptionScale,
	float MaxSnowCoverage,
	float MaxMaterialWetness,
	float LightningFlashScale,
	TOptional<bool> bUseChineseOverride)
{
	EnsureRuntimeCalendarAndClimateAssets();
	if (!CustomMutableSkyProfile) return TEXT("Missing CustomMutableSkyProfile");

	ActiveSkyPresetIndex = -1;
	bCustomVisualsActive = bVisualsActive;
	if (RuntimeClimateProfile)
	{
		RuntimeClimateProfile->Geography.bSimulateRealSun = bRealSun;
		RuntimeClimateProfile->Geography.bSimulateRealMoon = bRealMoon;
		RuntimeClimateProfile->Geography.bSimulateRealStars = bRealStars;
	}

	CustomMutableSkyProfile->Clouds.bFollowWeatherCloudCoverage = false;
	CustomMutableSkyProfile->Clouds.CloudCoverage = FMath::Clamp(CloudCoverage, 0.0f, 6.0f);
	CustomMutableSkyProfile->Clouds.CloudSpeed = FMath::Clamp(CloudSpeed, 0.0f, 5.0f);
	CustomMutableSkyProfile->Clouds.LayerHeightScale = FMath::Clamp(LayerHeightScale, 0.1f, 3.0f);
	CustomMutableSkyProfile->Clouds.WispsOpacityScale = FMath::Clamp(WispsOpacityScale, 0.0f, 2.0f);
	CustomMutableSkyProfile->Celestial.MoonScale = FMath::Clamp(MoonScale, 0.1f, 3.0f);
	CustomMutableSkyProfile->Celestial.StarsIntensity = FMath::Clamp(StarsIntensity, 0.0f, 5.0f);
	CustomMutableSkyProfile->Celestial.AuroraIntensity = FMath::Clamp(AuroraIntensity, 0.0f, 2.0f);
	CustomMutableSkyProfile->AtmosphereAndFog.bEnableVolumetricFog = (FogExtinction > 0.01f);
	CustomMutableSkyProfile->AtmosphereAndFog.VolumetricFogExtinction = FMath::Clamp(FogExtinction, 0.0f, 8.0f);
	CustomMutableSkyProfile->AtmosphereAndFog.AbsorptionScale = FMath::Clamp(AbsorptionScale, 0.0f, 3.0f);
	CustomMutableSkyProfile->SurfaceAndWind.MaxMaterialDustCoverage = FMath::Clamp(MaxDustCoverage, 0.0f, 1.0f);
	CustomMutableSkyProfile->SurfaceAndWind.WindIntensity = FMath::Clamp(WindIntensity, 0.0f, 2.0f);
	CustomMutableSkyProfile->SurfaceAndWind.MaxMaterialWetness = FMath::Clamp(MaxMaterialWetness, 0.0f, 1.0f);
	CustomMutableSkyProfile->SurfaceAndWind.MaxMaterialSnowCoverage = FMath::Clamp(MaxSnowCoverage, 0.0f, 1.0f);
	CustomMutableSkyProfile->SurfaceAndWind.LightningFlashIntensityScale = FMath::Clamp(LightningFlashScale, 0.0f, 1.0f);

	ActiveSkyPresetName = bVisualsActive ? TEXT("CustomLiveProfile") : TEXT("CustomLiveProfile (Visuals Inactive)");
	if (TimeWeatherComponent)
	{
		TimeWeatherComponent->ServerSetVisualsActive(bVisualsActive);
		TimeWeatherComponent->ServerSetVisualProfile(CustomMutableSkyProfile);
	}
	if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this))
	{
		Subsys->SetVisualsActive(bVisualsActive);
		if (RuntimeClimateProfile) Subsys->ApplySolarSimulationSettings(RuntimeClimateProfile->Geography);
		Subsys->ApplySkyWeatherProfile(CustomMutableSkyProfile);
	}
	SyncShowcaseConfigSnapshotFromRuntime();

	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);
	return bZh
		? FString::Printf(
			TEXT("已更新自定义天空天气配置 (视觉启用=%s, 云量=%.2f, 湿润=%.2f, 积雪=%.2f)"),
			bVisualsActive ? TEXT("是") : TEXT("否"),
			CustomMutableSkyProfile->Clouds.CloudCoverage,
			CustomMutableSkyProfile->SurfaceAndWind.MaxMaterialWetness,
			CustomMutableSkyProfile->SurfaceAndWind.MaxMaterialSnowCoverage)
		: FString::Printf(
			TEXT("Updated Custom SkyWeatherProfile (bVisualsActive=%s, Cloud=%.2f, Wetness=%.2f, Snow=%.2f)"),
			bVisualsActive ? TEXT("true") : TEXT("false"),
			CustomMutableSkyProfile->Clouds.CloudCoverage,
			CustomMutableSkyProfile->SurfaceAndWind.MaxMaterialWetness,
			CustomMutableSkyProfile->SurfaceAndWind.MaxMaterialSnowCoverage);
}

FString AUDSC_LevelGameState::CaptureToSaveSlot(TOptional<bool> bUseChineseOverride)
{
	EnsureRuntimeCalendarAndClimateAssets();
	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);
	if (!TimeWeatherComponent) return bZh ? TEXT("缺少时间天气组件") : TEXT("Missing TimeWeatherComponent");

	TimeWeatherComponent->CaptureSaveState(SavedTimeWeatherSlot);
	bHasSavedSnapshot = true;
	SavedSnapshotSummary = bZh
		? FString::Printf(
			TEXT("日期=%s | 时间=%.0f | 天气=%s | 温度=%.1fC | 暂停=%s (令牌数=%d) | 过渡=%s"),
			*SavedTimeWeatherSlot.State.CurrentDate.ToDateString(),
			SavedTimeWeatherSlot.State.TimeOfDay,
			*UDSCLevelDateHelper::LocalizeWeatherName(SavedTimeWeatherSlot.State.WeatherPresetId, true),
			SavedTimeWeatherSlot.State.CurrentTemperatureCelsius,
			SavedTimeWeatherSlot.State.bClockPaused ? TEXT("是") : TEXT("否"),
			SavedTimeWeatherSlot.ActivePauseReasons.Num(),
			SavedTimeWeatherSlot.WeatherTransitionState.IsResumable() ? TEXT("可恢复") : TEXT("空闲"))
		: FString::Printf(
			TEXT("Date=%s | Time=%.0f | Weather=%s | Temp=%.1fC | Paused=%s (Tokens=%d) | MidTrans=%s"),
			*SavedTimeWeatherSlot.State.CurrentDate.ToDateString(),
			SavedTimeWeatherSlot.State.TimeOfDay,
			*SavedTimeWeatherSlot.State.WeatherPresetId.ToString(),
			SavedTimeWeatherSlot.State.CurrentTemperatureCelsius,
			SavedTimeWeatherSlot.State.bClockPaused ? TEXT("Yes") : TEXT("No"),
			SavedTimeWeatherSlot.ActivePauseReasons.Num(),
			SavedTimeWeatherSlot.WeatherTransitionState.IsResumable() ? TEXT("Resumable") : TEXT("Idle"));

	return bZh
		? FString::Printf(TEXT("[已捕获存档快照] %s"), *SavedSnapshotSummary)
		: FString::Printf(TEXT("[Save Slot Captured] %s"), *SavedSnapshotSummary);
}

FString AUDSC_LevelGameState::MutateForSaveTest(TOptional<bool> bUseChineseOverride)
{
	EnsureRuntimeCalendarAndClimateAssets();
	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);
	if (!TimeWeatherComponent) return bZh ? TEXT("缺少时间天气组件") : TEXT("Missing TimeWeatherComponent");

	JumpToCalendarDateAuthoritative(2027, 11, 19, 2140.0f, bZh);
	TimeWeatherComponent->ServerSetWeatherByPresetId(FName(TEXT("Rain_Thunderstorm")), 12.0f);
	TimeWeatherComponent->ServerSetClockPaused(FName(TEXT("SaveMutateTest")), true);

	return bZh
		? FString::Printf(
			TEXT("[状态已变更] 日期=%s | 时间=%.0f | 天气=%s | 暂停=是（可测试恢复存档！）"),
			*TimeWeatherComponent->GetCurrentDate().ToDateString(),
			TimeWeatherComponent->GetTimeOfDay(),
			*UDSCLevelDateHelper::LocalizeWeatherName(TimeWeatherComponent->GetWeatherPresetId(), true))
		: FString::Printf(
			TEXT("[State Mutated] Date=%s | Time=%.0f | Weather=%s | Paused=true (Ready to test Restore!)"),
			*TimeWeatherComponent->GetCurrentDate().ToDateString(),
			TimeWeatherComponent->GetTimeOfDay(),
			*TimeWeatherComponent->GetWeatherPresetId().ToString());
}

FString AUDSC_LevelGameState::RestoreFromSaveSlot(TOptional<bool> bUseChineseOverride)
{
	EnsureRuntimeCalendarAndClimateAssets();
	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);
	if (!TimeWeatherComponent) return bZh ? TEXT("缺少时间天气组件") : TEXT("Missing TimeWeatherComponent");
	if (!bHasSavedSnapshot) return bZh ? TEXT("尚未捕获存档快照，请先保存！") : TEXT("No Save Slot Captured yet! Capture first.");

	TimeWeatherComponent->ApplySaveState(SavedTimeWeatherSlot);
	SyncShowcaseConfigSnapshotFromRuntime();
	return bZh
		? FString::Printf(
			TEXT("[已恢复存档快照] 日期=%s | 时间=%.0f | 天气=%s | 温度=%.1fC | 暂停=%s"),
			*TimeWeatherComponent->GetCurrentDate().ToDateString(),
			TimeWeatherComponent->GetTimeOfDay(),
			*UDSCLevelDateHelper::LocalizeWeatherName(TimeWeatherComponent->GetWeatherPresetId(), true),
			TimeWeatherComponent->GetState().CurrentTemperatureCelsius,
			TimeWeatherComponent->IsClockPaused() ? TEXT("是") : TEXT("否"))
		: FString::Printf(
			TEXT("[Save Slot Restored] Date=%s | Time=%.0f | Weather=%s | Temp=%.1fC | Paused=%s"),
			*TimeWeatherComponent->GetCurrentDate().ToDateString(),
			TimeWeatherComponent->GetTimeOfDay(),
			*TimeWeatherComponent->GetWeatherPresetId().ToString(),
			TimeWeatherComponent->GetState().CurrentTemperatureCelsius,
			TimeWeatherComponent->IsClockPaused() ? TEXT("Yes") : TEXT("No"));
}

FString AUDSC_LevelGameState::InjectAndResumeMidTransition(TOptional<bool> bUseChineseOverride)
{
	EnsureRuntimeCalendarAndClimateAssets();
	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);
	if (!TimeWeatherComponent) return bZh ? TEXT("缺少时间天气组件") : TEXT("Missing TimeWeatherComponent");

	FUDSC_WeatherTransitionSaveState MidState;
	MidState.bTransitionActive = true;
	MidState.bHasOldWeatherState = true;
	MidState.TransitionDuration = 16.0;
	MidState.TransitionTimer = 8.0;
	MidState.OldWeatherState.CloudCoverage = 2.85;
	MidState.OldWeatherState.Rain = 0.52;
	MidState.OldWeatherState.Snow = 0.0;
	MidState.OldWeatherState.ThunderLightning = 0.44;
	MidState.OldWeatherState.WindIntensity = 0.68;
	MidState.OldWeatherState.Fog = 0.36;
	MidState.OldWeatherState.Dust = 0.05;
	MidState.OldWeatherState.MaterialWetness = 0.64;
	MidState.OldWeatherState.MaterialSnowCoverage = 0.12;
	MidState.OldWeatherState.MaterialDustCoverage = 0.08;

	TimeWeatherComponent->CaptureSaveState(SavedTimeWeatherSlot);
	SavedTimeWeatherSlot.WeatherTransition = MidState;
	SavedTimeWeatherSlot.WeatherTransitionState = MidState;
	bHasSavedSnapshot = true;

	bool bResumed = MidState.IsResumable();
	if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this))
	{
		const bool bSubsysResumed = Subsys->RestoreWeatherTransitionState(MidState);
		if (AUDSC_LevelMockEnvironmentActor* MockProbe = FindZone4MockProbe())
		{
			if (Subsys->GetWeatherActor() != MockProbe)
			{
				MockProbe->ClientResumeSavedWeatherChange(MidState.TransitionDuration, MidState.TransitionTimer, MidState.OldWeatherState);
			}
			bResumed = bResumed && (bSubsysResumed || MockProbe->ResumeTransitionCallCount > 0);
		}
		else
		{
			bResumed = bResumed && bSubsysResumed;
		}
	}
	if (HasAuthority()) Multicast_ResumeMidTransition(MidState);

	SavedSnapshotSummary = bZh
		? FString::Printf(
			TEXT("过渡进行中 (%.1f/%.1fs) | 云量=%.2f | 降雨=%.2f | 湿润=%.2f"),
			MidState.TransitionTimer,
			MidState.TransitionDuration,
			MidState.OldWeatherState.CloudCoverage,
			MidState.OldWeatherState.Rain,
			MidState.OldWeatherState.MaterialWetness)
		: FString::Printf(
			TEXT("MidTransition Active (%.1f/%.1fs) | Cloud=%.2f | Rain=%.2f | Wetness=%.2f"),
			MidState.TransitionTimer,
			MidState.TransitionDuration,
			MidState.OldWeatherState.CloudCoverage,
			MidState.OldWeatherState.Rain,
			MidState.OldWeatherState.MaterialWetness);

	return bZh
		? FString::Printf(
			TEXT("[过渡中快照 Injected=%s] 云量=%.2f | 降雨=%.2f | 湿润=%.2f | 剩余时间=%.1f/%.1fs"),
			bResumed ? TEXT("TRUE") : TEXT("FALSE"),
			MidState.OldWeatherState.CloudCoverage,
			MidState.OldWeatherState.Rain,
			MidState.OldWeatherState.MaterialWetness,
			MidState.TransitionTimer,
			MidState.TransitionDuration)
		: FString::Printf(
			TEXT("[Mid-Transition Snapshot Injected=%s] Cloud=%.2f | Rain=%.2f | Wetness=%.2f | RemainingTimer=%.1f/%.1fs"),
			bResumed ? TEXT("TRUE") : TEXT("FALSE"),
			MidState.OldWeatherState.CloudCoverage,
			MidState.OldWeatherState.Rain,
			MidState.OldWeatherState.MaterialWetness,
			MidState.TransitionTimer,
			MidState.TransitionDuration);
}

FString AUDSC_LevelGameState::ExecuteServerAction(EUDSC_PedestalActionType ActionType, TOptional<bool> bUseChineseOverride)
{
	EnsureRuntimeCalendarAndClimateAssets();
	const bool bZh = UDSCLevelDateHelper::ResolveUseChinese(GetWorld(), bUseChineseOverride);
	if (!TimeWeatherComponent) return bZh ? TEXT("时间天气组件不可用") : TEXT("TimeWeatherComponent unavailable");

	switch (ActionType)
	{
	case EUDSC_PedestalActionType::ResetShowcaseDefault:
		bAutoPassOutOnClockStop = false;
		TimeWeatherComponent->ServerClearAllPauseReasons();
		TimeWeatherComponent->ServerSetClockWindow(800.0f, 2400.0f, false, 720.0f, 1.0f);
		TimeWeatherComponent->ServerSetTimeSpeed(1.0f);
		SetCalendarModeAuthoritative(EUDSC_CalendarMode::ContinuousGregorian, 28, bZh);
		SetClimateSourceAuthoritative(EUDSC_ClimateSourceType::DataTableCSV, bZh);
		SetGranularityAuthoritative(EUDSC_WeatherGranularity::Period, bZh);
		LoadSkyPresetByIndex(0, bZh);
		JumpToCalendarDateAuthoritative(2026, 3, 1, 836.0f, bZh);
		TimeWeatherComponent->ServerSetWeatherByPresetId(FName(TEXT("Clear_Skies")), 2.0f);
		SyncShowcaseConfigSnapshotFromRuntime();
		return bZh
			? TEXT("已重置展厅为默认状态（2026-03-01 08:36，晴，公历，数据表 CSV）。")
			: TEXT("Reset Showcase to Default (2026-03-01 08:36, Clear_Skies, Gregorian, DataTableCSV).");

	// Zone 1: Calendar Modes
	case EUDSC_PedestalActionType::Calendar_ModeGregorian:
		return SetCalendarModeAuthoritative(EUDSC_CalendarMode::ContinuousGregorian, 28, bZh);
	case EUDSC_PedestalActionType::Calendar_ModeFixed28:
		return SetCalendarModeAuthoritative(EUDSC_CalendarMode::FixedDaysPerMonth, 28, bZh);
	case EUDSC_PedestalActionType::Calendar_ModeSparseEvents:
		return SetCalendarModeAuthoritative(EUDSC_CalendarMode::SparseEventDriven, 28, bZh);
	case EUDSC_PedestalActionType::Calendar_ModeCustomSequence:
		return SetCalendarModeAuthoritative(EUDSC_CalendarMode::CustomDateSequence, 28, bZh);
	case EUDSC_PedestalActionType::Calendar_JumpLeapEve2028:
		SetCalendarModeAuthoritative(EUDSC_CalendarMode::ContinuousGregorian, 28, bZh);
		return JumpToCalendarDateAuthoritative(2028, 2, 28, 1000.0f, bZh);
	case EUDSC_PedestalActionType::Calendar_JumpNonLeapEve2026:
		SetCalendarModeAuthoritative(EUDSC_CalendarMode::ContinuousGregorian, 28, bZh);
		return JumpToCalendarDateAuthoritative(2026, 2, 28, 1000.0f, bZh);
	case EUDSC_PedestalActionType::Calendar_JumpYearEndDec31:
		SetCalendarModeAuthoritative(EUDSC_CalendarMode::ContinuousGregorian, 28, bZh);
		return JumpToCalendarDateAuthoritative(2026, 12, 31, 1000.0f, bZh);
	case EUDSC_PedestalActionType::Calendar_AdvanceNextDay:
		TimeWeatherComponent->ServerAdvanceToNextDay();
		return bZh
			? FString::Printf(
				TEXT("已推进至下一天 -> %s | 季节=%s | 天气=%s（降水=%s）"),
				*TimeWeatherComponent->GetCurrentDate().ToDateString(),
				*UDSCLevelDateHelper::LocalizeSeasonName(TimeWeatherComponent->GetSeasonId(), true),
				*UDSCLevelDateHelper::LocalizeWeatherName(TimeWeatherComponent->GetWeatherPresetId(), true),
				bLastDayAdvancedRainy ? TEXT("是") : TEXT("否"))
			: FString::Printf(
				TEXT("Advanced to Next Day -> %s | Season=%s | Weather=%s (Rainy=%s)"),
				*TimeWeatherComponent->GetCurrentDate().ToDateString(),
				*TimeWeatherComponent->GetSeasonId().ToString(),
				*TimeWeatherComponent->GetWeatherPresetId().ToString(),
				bLastDayAdvancedRainy ? TEXT("YES") : TEXT("NO"));

	// Zone 2: Clock Window & Pause Tokens
	case EUDSC_PedestalActionType::Clock_JumpDawn0600:
		TimeWeatherComponent->ServerSetTimeOfDay(600.0f);
		return bZh
			? FString::Printf(TEXT("设置时间 06:00 -> 当前=%.0f（窗口起点=%.0f）"), TimeWeatherComponent->GetTimeOfDay(), TimeWeatherComponent->GetState().ClockStartTime)
			: FString::Printf(TEXT("Set TimeOfDay(600) -> Time=%.0f (Window Start=%.0f)"), TimeWeatherComponent->GetTimeOfDay(), TimeWeatherComponent->GetState().ClockStartTime);
	case EUDSC_PedestalActionType::Clock_JumpNoon1200:
		TimeWeatherComponent->ServerSetTimeOfDay(1200.0f);
		return bZh
			? FString::Printf(TEXT("设置时间 -> 12:00 正午（%.0f）"), TimeWeatherComponent->GetTimeOfDay())
			: FString::Printf(TEXT("Set TimeOfDay -> 12:00 Solar Noon (%.0f)"), TimeWeatherComponent->GetTimeOfDay());
	case EUDSC_PedestalActionType::Clock_JumpNearDeadline2350:
		TimeWeatherComponent->ServerSetTimeOfDay(2350.0f);
		return bZh
			? FString::Printf(TEXT("设置时间 -> 23:50（%.0f），接近截止时间 %.0f"), TimeWeatherComponent->GetTimeOfDay(), TimeWeatherComponent->GetState().ClockStopTime)
			: FString::Printf(TEXT("Set TimeOfDay -> 23:50 (%.0f), approaching ClockStopTime=%.0f"), TimeWeatherComponent->GetTimeOfDay(), TimeWeatherComponent->GetState().ClockStopTime);
	case EUDSC_PedestalActionType::Clock_JumpPlus3Hours:
	{
		const float NewTime = FMath::Min(TimeWeatherComponent->GetState().ClockStopTime, TimeWeatherComponent->GetTimeOfDay() + 300.0f);
		TimeWeatherComponent->ServerSetTimeOfDay(NewTime);
		return bZh
			? FString::Printf(TEXT("快进 +3 小时 -> 时间=%.0f | 整点次数=%d | 截止锁定=%s"),
				TimeWeatherComponent->GetTimeOfDay(), HourChangedCount, TimeWeatherComponent->GetState().bClockStopReached ? TEXT("是") : TEXT("否"))
			: FString::Printf(TEXT("Jumped +3 Hours -> Time=%.0f | HourChangedCount=%d | Latched=%s"),
				TimeWeatherComponent->GetTimeOfDay(), HourChangedCount, TimeWeatherComponent->GetState().bClockStopReached ? TEXT("TRUE") : TEXT("FALSE"));
	}
	case EUDSC_PedestalActionType::Clock_TogglePauseTokenUI:
	{
		const bool bHasUI = TimeWeatherComponent->HasPauseReason(FName(TEXT("UI_Menu")));
		TimeWeatherComponent->ServerSetClockPaused(FName(TEXT("UI_Menu")), !bHasUI);
		return bZh
			? FString::Printf(TEXT("暂停令牌 'UI_Menu' -> %s | 时钟暂停=%s（总令牌数=%d）"),
				!bHasUI ? TEXT("已添加") : TEXT("已移除"),
				TimeWeatherComponent->IsClockPaused() ? TEXT("是") : TEXT("否"),
				TimeWeatherComponent->GetActivePauseReasons().Num())
			: FString::Printf(TEXT("Pause Token 'UI_Menu' -> %s | ClockPaused=%s (Total Tokens=%d)"),
				!bHasUI ? TEXT("ADDED") : TEXT("REMOVED"),
				TimeWeatherComponent->IsClockPaused() ? TEXT("TRUE") : TEXT("FALSE"),
				TimeWeatherComponent->GetActivePauseReasons().Num());
	}
	case EUDSC_PedestalActionType::Clock_TogglePauseTokenCutscene:
	{
		const bool bHasCutscene = TimeWeatherComponent->HasPauseReason(FName(TEXT("Cutscene")));
		TimeWeatherComponent->ServerSetClockPaused(FName(TEXT("Cutscene")), !bHasCutscene);
		return bZh
			? FString::Printf(TEXT("暂停令牌 'Cutscene' -> %s | 时钟暂停=%s（总令牌数=%d）"),
				!bHasCutscene ? TEXT("已添加") : TEXT("已移除"),
				TimeWeatherComponent->IsClockPaused() ? TEXT("是") : TEXT("否"),
				TimeWeatherComponent->GetActivePauseReasons().Num())
			: FString::Printf(TEXT("Pause Token 'Cutscene' -> %s | ClockPaused=%s (Total Tokens=%d)"),
				!bHasCutscene ? TEXT("ADDED") : TEXT("REMOVED"),
				TimeWeatherComponent->IsClockPaused() ? TEXT("TRUE") : TEXT("FALSE"),
				TimeWeatherComponent->GetActivePauseReasons().Num());
	}
	case EUDSC_PedestalActionType::Clock_ClearAllPauseTokens:
		TimeWeatherComponent->ServerClearAllPauseReasons();
		return bZh ? TEXT("已清除全部暂停令牌 -> 时钟继续运行！") : TEXT("Cleared all Pause Tokens -> Clock Resumed!");
	case EUDSC_PedestalActionType::Clock_CycleTimeSpeed:
	{
		const float Curr = TimeWeatherComponent->GetState().TimeSpeed;
		const float Next = (Curr < 2.0f) ? 5.0f : ((Curr < 10.0f) ? 20.0f : 1.0f);
		TimeWeatherComponent->ServerSetTimeSpeed(Next);
		return bZh
			? FString::Printf(TEXT("切换时间流速 -> %.1fx"), TimeWeatherComponent->GetState().TimeSpeed)
			: FString::Printf(TEXT("Cycled TimeSpeed -> %.1fx"), TimeWeatherComponent->GetState().TimeSpeed);
	}

	// Zone 3: Climate & Markov
	case EUDSC_PedestalActionType::Climate_SourceDataTableCSV:
		return SetClimateSourceAuthoritative(EUDSC_ClimateSourceType::DataTableCSV, bZh);
	case EUDSC_PedestalActionType::Climate_SourceExternalJson:
		return SetClimateSourceAuthoritative(EUDSC_ClimateSourceType::ExternalJson, bZh);
	case EUDSC_PedestalActionType::Climate_SourceBakedAsset:
		return SetClimateSourceAuthoritative(EUDSC_ClimateSourceType::BakedAssetData, bZh);
	case EUDSC_PedestalActionType::Climate_GranularityDaily:
		return SetGranularityAuthoritative(EUDSC_WeatherGranularity::Daily, bZh);
	case EUDSC_PedestalActionType::Climate_GranularityPeriod:
		return SetGranularityAuthoritative(EUDSC_WeatherGranularity::Period, bZh);
	case EUDSC_PedestalActionType::Climate_GranularityHourly:
		return SetGranularityAuthoritative(EUDSC_WeatherGranularity::Hourly, bZh);
	case EUDSC_PedestalActionType::Climate_ToggleCloudBridgeRule:
		if (RuntimeClimateProfile)
		{
			RuntimeClimateProfile->ContinuityRules.bRequireCloudTransitionForPrecipitation =
				!RuntimeClimateProfile->ContinuityRules.bRequireCloudTransitionForPrecipitation;
			SyncShowcaseConfigSnapshotFromRuntime();
			return bZh
				? FString::Printf(
					TEXT("马尔可夫云桥过渡规则 -> %s"),
					RuntimeClimateProfile->ContinuityRules.bRequireCloudTransitionForPrecipitation ? TEXT("已开启") : TEXT("已关闭"))
				: FString::Printf(
					TEXT("Markov bRequireCloudTransitionForPrecipitation -> %s"),
					RuntimeClimateProfile->ContinuityRules.bRequireCloudTransitionForPrecipitation ? TEXT("ENABLED") : TEXT("DISABLED"));
		}
		return bZh ? TEXT("无气候配置") : TEXT("No ClimateProfile");
	case EUDSC_PedestalActionType::Climate_Run100RollMarkovAudit:
		return Run100StepMarkovAudit(bZh);

	// Zone 4: SkyWeatherProfile & Conflicting Lights
	case EUDSC_PedestalActionType::Profile_PresetClearMorning:
		return LoadSkyPresetByIndex(0, bZh);
	case EUDSC_PedestalActionType::Profile_PresetOvercastNoon:
		return LoadSkyPresetByIndex(1, bZh);
	case EUDSC_PedestalActionType::Profile_PresetStormDusk:
		return LoadSkyPresetByIndex(2, bZh);
	case EUDSC_PedestalActionType::Profile_PresetClearNight:
		return LoadSkyPresetByIndex(3, bZh);
	case EUDSC_PedestalActionType::Profile_PresetSnowNight:
		return LoadSkyPresetByIndex(4, bZh);
	case EUDSC_PedestalActionType::Profile_DisableConflictingLights:
		if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this))
		{
			Subsys->DisableConflictingLevelEnvironmentActors(true);
			if (HasAuthority()) Multicast_SetConflictingLightsSuppressed(true);
			return bZh
				? TEXT("已压制关卡冲突光源 -> 标准关卡灯光已隐藏，保留带 'UDSC_KeepEnvironment' 标签光源！")
				: TEXT("Executed DisableConflictingLevelEnvironmentActors -> Standard level lights suppressed; 'UDSC_KeepEnvironment' light preserved!");
		}
		return bZh ? TEXT("缺少 ControlSubsystem") : TEXT("Missing ControlSubsystem");
	case EUDSC_PedestalActionType::Profile_RestoreConflictingLights:
		if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this))
		{
			Subsys->RestoreConflictingLevelEnvironmentActors();
			if (HasAuthority()) Multicast_SetConflictingLightsSuppressed(false);
			return bZh
				? TEXT("已恢复关卡冲突光源 -> 此前被压制的关卡灯光已重新显示！")
				: TEXT("Executed RestoreConflictingLevelEnvironmentActors -> Previously suppressed level lights restored!");
		}
		return bZh ? TEXT("缺少 ControlSubsystem") : TEXT("Missing ControlSubsystem");
	case EUDSC_PedestalActionType::Profile_Run26FieldBindingAudit:
		return Run26FieldBindingAudit(bZh);

	// Zone 5: Local Weather Sensor & Shelter
	case EUDSC_PedestalActionType::Sensor_ForceRainStormForShelterTest:
		TimeWeatherComponent->ServerSetWeatherByPresetId(FName(TEXT("Rain_Thunderstorm")), 1.5f);
		LoadSkyPresetByIndex(2, bZh);
		return bZh
			? TEXT("已强制切换为雷阵雨（湿润度=1.0）。请分别走入展区 5 避雨亭与露天甲板对比直射淋雨状态！")
			: TEXT("Forced Rain_Thunderstorm (Wetness=1.0). Walk under Zone 5 Shelter Roof vs Open Deck to compare DirectRainHit!");
	case EUDSC_PedestalActionType::Sensor_AdvanceRainyDayForCropPlot:
		TimeWeatherComponent->ServerSetWeatherByPresetId(FName(TEXT("Rain")), 0.0f);
		TimeWeatherComponent->ServerAdvanceToNextDay();
		return bZh
			? TEXT("已模拟雨天推进下一日 -> 展区 5 农田已接收 OnDayAdvanced 并刷新浇水状态！")
			: TEXT("Simulated Rainy Day Advance -> Zone 5 Crop Bed received OnDayAdvanced and updated!");

	// Zone 6: Scalability & Accessibility
	case EUDSC_PedestalActionType::Scalability_TriggerLightningStrike:
		if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this))
		{
			const FVector StrikePos(-3200.0f, 350.0f, 120.0f);
			bool bTriggered = Subsys->TriggerLightningStrike(StrikePos, true);
			if (AUDSC_LevelMockEnvironmentActor* MockProbe = FindZone4MockProbe())
			{
				if (Subsys->GetWeatherActor() != MockProbe)
				{
					MockProbe->FlashLightning(true, StrikePos);
					bTriggered = true;
				}
			}
			if (HasAuthority()) Multicast_TriggerLightningStrike(StrikePos, true);
			return bZh
				? FString::Printf(
					TEXT("已在 (%.0f, %.0f, %.0f) 触发自定义雷击 -> Invoked=%s"),
					StrikePos.X, StrikePos.Y, StrikePos.Z, bTriggered ? TEXT("TRUE") : TEXT("FALSE"))
				: FString::Printf(
					TEXT("Triggered Custom Lightning Strike at (%.0f, %.0f, %.0f) -> Invoked=%s"),
					StrikePos.X, StrikePos.Y, StrikePos.Z, bTriggered ? TEXT("TRUE") : TEXT("FALSE"));
		}
		return bZh ? TEXT("缺少 ControlSubsystem") : TEXT("Missing ControlSubsystem");

	// Zone 7: Save/Load & QA Stress
	case EUDSC_PedestalActionType::SaveLoad_CaptureSlot:
		return CaptureToSaveSlot(bZh);
	case EUDSC_PedestalActionType::SaveLoad_MutateWorldState:
		return MutateForSaveTest(bZh);
	case EUDSC_PedestalActionType::SaveLoad_RestoreSlot:
		return RestoreFromSaveSlot(bZh);
	case EUDSC_PedestalActionType::SaveLoad_InjectMidTransition50Pct:
		return InjectAndResumeMidTransition(bZh);
	case EUDSC_PedestalActionType::QA_RunAll10StressSuites:
		return RunQAStressSuite(10);

	// Extended QA Exhibits: Sky Toggle, Late-Night Pass-Out, Cold Storm Shelter Contrast & Outdoor Brazier Relight
	case EUDSC_PedestalActionType::Sky_ToggleRealUDSOrMock:
		return ToggleSkyDriverModeAuthoritative(bZh);

	case EUDSC_PedestalActionType::Sleep_FastForwardLateNight2550:
	{
		bAutoPassOutOnClockStop = true;
		TimeWeatherComponent->ServerClearAllPauseReasons();
		TimeWeatherComponent->ServerSetClockWindow(800.0f, 2600.0f, true, 720.0f, 1.0f);
		TimeWeatherComponent->ServerSetTimeSpeed(1.0f);
		TimeWeatherComponent->ServerSetClockAdvancementEnabled(true);
		TimeWeatherComponent->ServerSetTimeOfDay(2550.0f);
		if (TimeWeatherComponent->GetTimeOfDay() < 2540.0f)
		{
			FUDSC_TimeWeatherSaveData LateSave;
			TimeWeatherComponent->CaptureSaveState(LateSave);
			LateSave.State.ClockStartTime = 800.0f;
			LateSave.State.ClockStopTime = 2600.0f;
			LateSave.State.TimeOfDay = 2550.0f;
			LateSave.State.CurrentTimeOfDay = 2550.0f;
			LateSave.State.bClockStopReached = false;
			TimeWeatherComponent->ApplySaveState(LateSave);
		}
		return bZh
			? TEXT("已快进至深夜 25:50（凌晨 01:50）。到 26:00 时玩家将自动昏睡并进入次日！")
			: TEXT("Fast-forwarded to Late Night 25:50 (01:50 AM). At 26:00 players automatically pass out & wake into the next day!");
	}

	case EUDSC_PedestalActionType::Sensor_ForceColdRainStormContrast:
	{
		JumpToCalendarDateAuthoritative(2026, 1, 15, 1800.0f, bZh);
		TimeWeatherComponent->ServerSetWeatherByPresetId(FName(TEXT("Rain_Thunderstorm")), 0.5f);
		LoadSkyPresetByIndex(2, bZh);
		FUDSC_TimeWeatherSaveData ColdSave;
		TimeWeatherComponent->CaptureSaveState(ColdSave);
		ColdSave.State.CurrentTemperatureCelsius = 1.5f;
		ColdSave.State.CurrentHumidityPercent = 96.0f;
		ColdSave.State.WeatherPresetId = FName(TEXT("Rain_Thunderstorm"));
		ColdSave.State.WeatherFamily = EUDSC_WeatherFamily::Storm;
		ColdSave.State.bCountsAsRain = true;
		TimeWeatherComponent->ApplySaveState(ColdSave);
		return bZh
			? TEXT("已激活寒潮雷暴对比环境（1.5C + 暴雨）！请对比户外寒湿熄灭火盆与凉亭干燥温暖区。")
			: TEXT("Cold Rainstorm Contrast Active (1.5C + Heavy Rain)! Compare Outdoor Cold/Wet & Extinguished Brazier vs Pavilion Dry/Warm!");
	}

	case EUDSC_PedestalActionType::Heat_RelightOutdoorBrazier:
	{
		int32 RelitCount = 0;
		if (UWorld* World = GetWorld())
		{
			for (TActorIterator<AUDSC_LevelFireBrazierActor> It(World); It; ++It)
			{
				if (IsValid(*It))
				{
					It->RelightBrazier();
					RelitCount++;
				}
			}
		}
		return bZh
			? FString::Printf(TEXT("已重新点燃 %d 个火盆！（注：若户外持续降雨，露天火盆仍会再次熄灭。）"), RelitCount)
			: FString::Printf(TEXT("Relit %d Fire Brazier(s)! (Note: Outdoor brazier will extinguish again if Rain continues.)"), RelitCount);
	}

	default:
		return FString();
	}
}

FString AUDSC_LevelGameState::RunQAStressSuite(int32 SuiteIndex, bool* OutAllPassed)
{
	if (OutAllPassed) *OutAllPassed = false;
	if (!HasAuthority()) return TEXT("[FAIL] QA Stress Suite requires server authority.");
	if (bRunningQAStressSuite) return TEXT("[FAIL] QA Stress Suite is already running.");
	if (SuiteIndex < 1 || SuiteIndex > 10) return TEXT("[FAIL] Unknown QA Suite Index (expected 1..10).");

	EnsureRuntimeCalendarAndClimateAssets();
	if (!TimeWeatherComponent || !RuntimeCalendarConfig || !RuntimeClimateProfile) return TEXT("[FAIL] Runtime UDSC components/assets not ready.");

	// Capture full baseline state so QA stress suites leave the world, save slots, rules, lights & counters completely clean afterward
	TGuardValue<bool> ScopedStressRun(bRunningQAStressSuite, true);
	FUDSC_TimeWeatherSaveData BaselineSave;
	TimeWeatherComponent->CaptureSaveState(BaselineSave);
	const EUDSC_CalendarMode OrigCalMode = RuntimeCalendarConfig->CalendarMode;
	const int32 OrigFixedDays = RuntimeCalendarConfig->FixedDaysCount;
	const EUDSC_ClimateSourceType OrigSource = RuntimeClimateProfile->SourceType;
	const EUDSC_WeatherGranularity OrigGranularity = RuntimeClimateProfile->Granularity;
	const FUDSC_WeatherContinuityRules OrigContinuityRules = RuntimeClimateProfile->ContinuityRules;
	const FUDSC_SolarSimulationSettings OrigGeography = RuntimeClimateProfile->Geography;
	const FUDSC_TimeWeatherSaveData OrigSavedSlot = SavedTimeWeatherSlot;
	const bool bOrigHasSavedSnapshot = bHasSavedSnapshot;
	const FString OrigSavedSummary = SavedSnapshotSummary;
	const int32 OrigHourChangedCount = HourChangedCount;
	const int32 OrigLastTriggeredHour = LastTriggeredHour;
	const int32 OrigClockStopReachedCount = ClockStopReachedCount;
	const int32 OrigDayAdvancedCount = DayAdvancedCount;
	const FName OrigLastDaySeason = LastDayAdvancedSeasonId;
	const bool bOrigLastDayRainy = bLastDayAdvancedRainy;
	const FString OrigActiveSkyPresetName = ActiveSkyPresetName;
	const float OrigCustomLightningScale = CustomMutableSkyProfile ? CustomMutableSkyProfile->SurfaceAndWind.LightningFlashIntensityScale : 1.0f;
	bool bModifiedConflictingLights = false;

	auto RunSingleSuite = [&](int32 Idx, bool& bOutPass) -> FString
	{
		bOutPass = true;
		switch (Idx)
		{
		case 1: // QA 1: Leap Year (2028-02-29 vs 2026-02-28) & Year Rollover
		{
			RuntimeCalendarConfig->CalendarMode = EUDSC_CalendarMode::ContinuousGregorian;
			const FUDSC_CalendarDate D2028 = UDSCLevelDateHelper::MakeDate(2028, 2, 28);
			FUDSC_CalendarDate Next2028;
			const bool bLeapOk = RuntimeCalendarConfig->GetNextDate(D2028, Next2028)
				&& (Next2028.Year == 2028 && Next2028.Month == 2 && Next2028.Day == 29);

			const FUDSC_CalendarDate D2026 = UDSCLevelDateHelper::MakeDate(2026, 2, 28);
			FUDSC_CalendarDate Next2026;
			const bool bNonLeapOk = RuntimeCalendarConfig->GetNextDate(D2026, Next2026)
				&& (Next2026.Year == 2026 && Next2026.Month == 3 && Next2026.Day == 1);

			const FUDSC_CalendarDate Dec31 = UDSCLevelDateHelper::MakeDate(2026, 12, 31);
			FUDSC_CalendarDate Jan1;
			const bool bRolloverOk = RuntimeCalendarConfig->GetNextDate(Dec31, Jan1)
				&& (Jan1.Year == 2027 && Jan1.Month == 1 && Jan1.Day == 1);

			bOutPass = bLeapOk && bNonLeapOk && bRolloverOk;
			return FString::Printf(
				TEXT("[QA-1 %s] Leap 2028-02-28->%s | NonLeap 2026-02-28->%s | YearEnd->%s"),
				bOutPass ? TEXT("PASS") : TEXT("FAIL"),
				*Next2028.ToDateString(), *Next2026.ToDateString(), *Jan1.ToDateString());
		}
		case 2: // QA 2: Multi-Source Pause Token Ref-Counting & Idempotency
		{
			TimeWeatherComponent->ServerClearAllPauseReasons();
			TimeWeatherComponent->ServerSetClockPaused(FName(TEXT("QA_UI")), true);
			TimeWeatherComponent->ServerSetClockPaused(FName(TEXT("QA_UI")), true); // duplicate add
			TimeWeatherComponent->ServerSetClockPaused(FName(TEXT("QA_Cutscene")), true);
			const bool bTwoTokens = (TimeWeatherComponent->GetActivePauseReasons().Num() == 2) && TimeWeatherComponent->IsClockPaused();

			TimeWeatherComponent->ServerSetClockPaused(FName(TEXT("QA_UI")), false);
			const bool bStillPausedWithOne = TimeWeatherComponent->IsClockPaused() && (TimeWeatherComponent->GetActivePauseReasons().Num() == 1);

			TimeWeatherComponent->ServerSetClockPaused(FName(TEXT("QA_Cutscene")), false);
			const bool bResumedWhenEmpty = !TimeWeatherComponent->IsClockPaused() && (TimeWeatherComponent->GetActivePauseReasons().Num() == 0);

			bOutPass = bTwoTokens && bStillPausedWithOne && bResumedWhenEmpty;
			return FString::Printf(
				TEXT("[QA-2 %s] RefCount TwoTokens=%d | StillPausedWithOne=%d | ResumedWhenEmpty=%d"),
				bOutPass ? TEXT("PASS") : TEXT("FAIL"),
				bTwoTokens ? 1 : 0, bStillPausedWithOne ? 1 : 0, bResumedWhenEmpty ? 1 : 0);
		}
		case 3: // QA 3: Multi-Hour Jump Catch-Up & ClockStopTime Deadline Latch
		{
			TimeWeatherComponent->ServerClearAllPauseReasons();
			TimeWeatherComponent->ServerSetClockWindow(800.0f, 2400.0f, false, 240.0f, 10.0f);
			TimeWeatherComponent->ServerSetTimeOfDay(900.0f);
			const int32 BeforeHours = HourChangedCount;
			TimeWeatherComponent->ServerSetTimeOfDay(1300.0f); // +4 hours jump
			const int32 DeltaHours = HourChangedCount - BeforeHours;

			const int32 BeforeStop = ClockStopReachedCount;
			TimeWeatherComponent->ServerSetTimeOfDay(2350.0f);
			TimeWeatherComponent->ServerSetTimeSpeed(1.0f);
			TimeWeatherComponent->ServerSetClockAdvancementEnabled(true);
			TimeWeatherComponent->TickComponent(10.0f, LEVELTICK_All, nullptr);
			const bool bLatched = TimeWeatherComponent->GetState().bClockStopReached && (ClockStopReachedCount == BeforeStop + 1);

			bOutPass = (DeltaHours == 4) && bLatched;
			return FString::Printf(
				TEXT("[QA-3 %s] +4h Catch-Up Fired=%d (Expected 4) | Deadline Latched=%s"),
				bOutPass ? TEXT("PASS") : TEXT("FAIL"),
				DeltaHours, bLatched ? TEXT("TRUE") : TEXT("FALSE"));
		}
		case 4: // QA 4: Markov Cloud Bridge Enforcement & Abrupt Family Transition Guard
		{
			RuntimeClimateProfile->ContinuityRules.bEnableWeatherContinuity = true;
			RuntimeClimateProfile->ContinuityRules.bRequireCloudTransitionForPrecipitation = true;
			Run100StepMarkovAudit();
			const bool bNoViolations = LastMarkovAuditReport.Contains(TEXT("DirectClear->PrecipViolations=0"));
			const bool bAbruptCheck = UUDSC_WeatherProbabilityEngine::IsAbruptFamilyTransition(EUDSC_WeatherFamily::Rain, EUDSC_WeatherFamily::Snow);
			bOutPass = bNoViolations && bAbruptCheck;
			return FString::Printf(
				TEXT("[QA-4 %s] CloudBridgeViolations=0 (%s) | Rain<->Snow AbruptDetected=%s"),
				bOutPass ? TEXT("PASS") : TEXT("FAIL"),
				bNoViolations ? TEXT("YES") : TEXT("NO"),
				bAbruptCheck ? TEXT("YES") : TEXT("NO"));
		}
		case 5: // QA 5: 3-Mode Climate Source Resolution (CSV, Schema v2 JSON, Baked) & Feb 29 Fallback
		{
			FUDSC_ResolvedClimateSlotData SlotA, SlotB, SlotC, SlotLeap;
			RuntimeClimateProfile->SourceType = EUDSC_ClimateSourceType::DataTableCSV;
			const bool bOkA = UUDSC_WeatherProbabilityEngine::ResolveSlotDistribution(RuntimeClimateProfile, 3, 1, 2, SlotA) && (SlotA.WeatherIds.Num() > 0);

			RuntimeClimateProfile->SourceType = EUDSC_ClimateSourceType::ExternalJson;
			FUDSC_ParsedClimateData ParsedJson;
			FString JsonErr;
			const bool bJsonLoaded = UUDSC_WeatherProbabilityEngine::LoadJsonClimateFile(RuntimeClimateProfile->ExternalJsonRelativePath, ParsedJson, JsonErr)
				&& ParsedJson.IsValid()
				&& (ParsedJson.DayEntries.Num() >= 365);
			const bool bOkB = bJsonLoaded
				&& UUDSC_WeatherProbabilityEngine::ResolveSlotDistribution(RuntimeClimateProfile, 3, 1, 0, SlotB)
				&& (SlotB.WeatherIds.Num() > 0);

			RuntimeClimateProfile->SourceType = EUDSC_ClimateSourceType::BakedAssetData;
			if (RuntimeClimateProfile->CompiledEntries.Num() < 365)
			{
				FString Err;
				UUDSC_WeatherProbabilityEngine::CompileDataTableToCompiledEntries(
					RuntimeClimateDataTable,
					RuntimeClimateProfile->WeatherPalette,
					RuntimeClimateProfile->Granularity,
					RuntimeClimateProfile->CompiledEntries,
					Err);
			}
			const bool bOkC = UUDSC_WeatherProbabilityEngine::ResolveSlotDistribution(RuntimeClimateProfile, 3, 1, 0, SlotC) && (SlotC.WeatherIds.Num() > 0);
			const bool bOkLeap = UUDSC_WeatherProbabilityEngine::ResolveSlotDistribution(RuntimeClimateProfile, 2, 29, 0, SlotLeap) && (SlotLeap.WeatherIds.Num() > 0);

			bOutPass = bOkA && bOkB && bOkC && bOkLeap;
			return FString::Printf(
				TEXT("[QA-5 %s] ModeA(CSV)=%d | ModeB(JSON v2 Days=%d)=%d | ModeC(Baked=%d)=%d | Feb29=%d"),
				bOutPass ? TEXT("PASS") : TEXT("FAIL"),
				bOkA ? 1 : 0, ParsedJson.DayEntries.Num(), bOkB ? 1 : 0, RuntimeClimateProfile->CompiledEntries.Num(), bOkC ? 1 : 0, bOkLeap ? 1 : 0);
		}
		case 6: // QA 6: Photosensitive Lightning Clamp (<= 0.10) & Custom Lightning Strike Verification
		{
			UUDSC_UserSettings* Settings = GetMutableDefault<UUDSC_UserSettings>();
			UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this);
			if (!Settings || !Subsys || !CustomMutableSkyProfile)
			{
				bOutPass = false;
				return TEXT("[QA-6 FAIL] Missing UserSettings or ControlSubsystem");
			}
			const bool bOrigFlash = Settings->bReduceLightningFlashes;
			const float OrigProfileFlash = CustomMutableSkyProfile->SurfaceAndWind.LightningFlashIntensityScale;
			Settings->bReduceLightningFlashes = true;
			CustomMutableSkyProfile->SurfaceAndWind.LightningFlashIntensityScale = 0.95f;
			Subsys->ApplySkyWeatherProfile(CustomMutableSkyProfile);

			const float EffectiveScale = Settings->GetEffectiveLightningFlashScale(0.95f);
			double ReadFlash = 999.0;
			bool bReadAppliedFlash = false;
			if (AActor* WeatherActor = Subsys->GetWeatherActor())
			{
				bReadAppliedFlash = FUDSC_ReflectionCache::GetFloat(
					WeatherActor,
					"DaytimeLightningFlashIntensity",
					{ TEXT("Daytime Lightning Flash Intensity"), TEXT("DaytimeLightningFlashIntensity") },
					ReadFlash);
			}
			const bool bStrikeInvoked = Subsys->TriggerLightningStrike(FVector(-3200.0f, 350.0f, 120.0f), true);

			Settings->bReduceLightningFlashes = bOrigFlash;
			CustomMutableSkyProfile->SurfaceAndWind.LightningFlashIntensityScale = OrigProfileFlash;
			Subsys->ApplySkyWeatherProfile(CustomMutableSkyProfile);
			Subsys->ApplyUserSettings(Settings);

			bOutPass = (EffectiveScale <= 0.1001f) && bReadAppliedFlash && (ReadFlash <= 0.1001) && bStrikeInvoked;
			return FString::Printf(
				TEXT("[QA-6 %s] Input Thunder=0.95 with bReduceLightningFlashes=true -> Effective=%.3f, Applied=%.3f (Read=%s, <= 0.10) | StrikeInvoked=%s"),
				bOutPass ? TEXT("PASS") : TEXT("FAIL"),
				EffectiveScale,
				bReadAppliedFlash ? ReadFlash : -1.0,
				bReadAppliedFlash ? TEXT("TRUE") : TEXT("FALSE"),
				bStrikeInvoked ? TEXT("TRUE") : TEXT("FALSE"));
		}
		case 7: // QA 7: Mid-Transition Save/Restore 10-Field Fidelity & Resume Invocation
		{
			const FString InjectMsg = InjectAndResumeMidTransition();
			const FUDSC_WeatherTransitionSaveState& Mid = SavedTimeWeatherSlot.WeatherTransitionState;
			FUDSC_UDWWeatherStateSnapshot RoundTrip;
			const bool bCopyOk = UUDSC_ControlSubsystem::CopyUDWWeatherStateToSnapshot(
				FUDSC_UDWWeatherStateSnapshot::StaticStruct(),
				&Mid.OldWeatherState,
				RoundTrip);
			const bool bResumeInvoked = InjectMsg.Contains(TEXT("Injected=TRUE"));
			bOutPass = Mid.IsResumable()
				&& bResumeInvoked
				&& bCopyOk
				&& (RoundTrip == Mid.OldWeatherState)
				&& FMath::IsNearlyEqual(RoundTrip.CloudCoverage, 2.85, 0.01)
				&& FMath::IsNearlyEqual(RoundTrip.Rain, 0.52, 0.01)
				&& FMath::IsNearlyEqual(RoundTrip.MaterialWetness, 0.64, 0.01)
				&& FMath::IsNearlyEqual(Mid.TransitionTimer, 8.0, 0.01);
			return FString::Printf(
				TEXT("[QA-7 %s] 10-Field MidTransition Fidelity: Cloud=%.2f, Rain=%.2f, Wet=%.2f, Timer=%.1fs, Resumed=%s"),
				bOutPass ? TEXT("PASS") : TEXT("FAIL"),
				RoundTrip.CloudCoverage,
				RoundTrip.Rain,
				RoundTrip.MaterialWetness,
				Mid.TransitionTimer,
				bResumeInvoked ? TEXT("TRUE") : TEXT("FALSE"));
		}
		case 8: // QA 8: Conflicting Light Suppression & Exempt Tag Guard
		{
			UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this);
			UWorld* World = GetWorld();
			if (!Subsys || !World)
			{
				bOutPass = false;
				return TEXT("[QA-8 FAIL] Missing World/ControlSubsystem");
			}
			bModifiedConflictingLights = true;
			Subsys->DisableConflictingLevelEnvironmentActors(true);
			int32 ConflictTotal = 0;
			int32 ConflictSuppressed = 0;
			int32 ExemptTotal = 0;
			int32 ExemptVisible = 0;
			for (TActorIterator<ADirectionalLight> It(World); It; ++It)
			{
				ADirectionalLight* DirLight = *It;
				if (!IsValid(DirLight)) continue;
				UDirectionalLightComponent* Comp = DirLight->FindComponentByClass<UDirectionalLightComponent>();
				if (!Comp) continue;
				if (DirLight->ActorHasTag(FName(TEXT("UDSC_KeepEnvironment"))) || DirLight->ActorHasTag(FName(TEXT("UDSC.KeepEnvironment"))))
				{
					++ExemptTotal;
					if (!DirLight->IsHidden() && Comp->IsVisible()) ++ExemptVisible;
				}
				else
				{
					++ConflictTotal;
					if (DirLight->IsHidden() || !Comp->IsVisible()) ++ConflictSuppressed;
				}
			}
			const bool bAllConflictHidden = (ConflictTotal > 0 && ConflictSuppressed == ConflictTotal);
			const bool bAllExemptVisible = (ExemptTotal > 0 && ExemptVisible == ExemptTotal);
			bOutPass = bAllConflictHidden && bAllExemptVisible;
			return FString::Printf(
				TEXT("[QA-8 %s] ConflictingLightsSuppressed=%d/%d | ExemptLightsPreserved=%d/%d"),
				bOutPass ? TEXT("PASS") : TEXT("FAIL"),
				ConflictSuppressed, ConflictTotal,
				ExemptVisible, ExemptTotal);
		}
		case 9: // QA 9: Live Shelter Raycast Occlusion, Mock Override & Thermal Sanitization
		{
			UWorld* World = GetWorld();
			if (!World)
			{
				bOutPass = false;
				return TEXT("[QA-9 FAIL] Missing World");
			}

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

			AUDSC_LevelShelterPavilion* Pavilion = nullptr;
			for (TActorIterator<AUDSC_LevelShelterPavilion> It(World); It; ++It)
			{
				if (IsValid(*It))
				{
					Pavilion = *It;
					break;
				}
			}
			bool bTempPavilion = false;
			if (!Pavilion)
			{
				Pavilion = World->SpawnActor<AUDSC_LevelShelterPavilion>(
					AUDSC_LevelShelterPavilion::StaticClass(),
					FVector(-3620.0f, 2140.0f, 10.0f),
					FRotator::ZeroRotator,
					SpawnParams);
				bTempPavilion = (Pavilion != nullptr);
			}

			TimeWeatherComponent->ServerSetWeatherByPresetId(FName(TEXT("Rain_Thunderstorm")), 0.0f);

			const FVector PavilionLoc = Pavilion ? Pavilion->GetActorLocation() : FVector(-3620.0f, 2140.0f, 10.0f);
			const FTransform OutdoorTransform(FRotator::ZeroRotator, PavilionLoc + FVector(900.0f, 900.0f, 90.0f));
			AUDSC_LevelCharacter* TestChar = World->SpawnActorDeferred<AUDSC_LevelCharacter>(
				AUDSC_LevelCharacter::StaticClass(),
				OutdoorTransform,
				nullptr,
				nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (TestChar)
			{
				TestChar->SetReplicates(false);
				TestChar->SetActorHiddenInGame(true);
				TestChar->SetActorEnableCollision(false);
				TestChar->FinishSpawning(OutdoorTransform);
			}

			bool bOutdoorOk = false;
			bool bIndoorOk = false;
			bool bMockOk = false;
			bool bSanitizeOk = false;
			FUDSC_LocalWeatherSample OutdoorSample, IndoorSample, ReadMockSample;

			if (TestChar && TestChar->GetWeatherSensorComponent())
			{
				UUDSC_WeatherSensorComponent* Sensor = TestChar->GetWeatherSensorComponent();
				Sensor->SetSampleThrottleInterval(0.0f);
				Sensor->SetMockMode(false);

				// 1. Outdoor open-sky sample during Rain_Thunderstorm
				TestChar->UpdateLiveWeatherSensorStatus();
				bOutdoorOk = Sensor->SampleLocalWeather(OutdoorSample, true)
					&& OutdoorSample.bValid
					&& FMath::IsNearlyZero(OutdoorSample.InteriorAlpha)
					&& (OutdoorSample.DirectRainHit > 0.5f);

				// 2. Indoor sample directly underneath AUDSC_LevelShelterPavilion roof
				TestChar->SetActorLocation(PavilionLoc + FVector(0.0f, 0.0f, 80.0f));
				TestChar->UpdateLiveWeatherSensorStatus();
				bIndoorOk = Sensor->SampleLocalWeather(IndoorSample, true)
					&& IndoorSample.bValid
					&& FMath::IsNearlyEqual(IndoorSample.InteriorAlpha, 1.0f)
					&& FMath::IsNearlyZero(IndoorSample.DirectRainHit);

				// 3. Explicit Mock Override & Thermal Sanitization
				FUDSC_LocalWeatherSample MockSample;
				MockSample.TemperatureCelsius = -18.5f;
				MockSample.Wetness = 0.85f;
				MockSample.DirectRainHit = 0.0f;
				MockSample.WindExposure = 0.15f;
				MockSample.InteriorAlpha = 1.0f;
				MockSample.bValid = true;
				Sensor->SetMockMode(true, MockSample);
				bMockOk = Sensor->SampleLocalWeather(ReadMockSample, true)
					&& FMath::IsNearlyEqual(ReadMockSample.InteriorAlpha, 1.0f)
					&& FMath::IsNearlyZero(ReadMockSample.DirectRainHit)
					&& FMath::IsNearlyEqual(ReadMockSample.TemperatureCelsius, -18.5f);

				TestChar->SetManualScreenThermalFeedback(2.5f, -1.2f);
				const bool bClampedHighLow = FMath::IsNearlyEqual(TestChar->ThermalFrostAlpha, 1.0f) && FMath::IsNearlyZero(TestChar->ThermalHeatAlpha);
				TestChar->ClearManualScreenThermalFeedback();
				const bool bCleared = FMath::IsNearlyZero(TestChar->ThermalFrostAlpha) && FMath::IsNearlyZero(TestChar->ThermalHeatAlpha);
				bSanitizeOk = bClampedHighLow && bCleared;
				Sensor->SetMockMode(false);
			}

			if (TestChar) TestChar->Destroy();
			if (bTempPavilion && Pavilion) Pavilion->Destroy();

			bOutPass = bOutdoorOk && bIndoorOk && bMockOk && bSanitizeOk;
			return FString::Printf(
				TEXT("[QA-9 %s] Outdoor(Rain=%.2f,Shelter=%.2f)=%d | UnderPavilion(Rain=%.2f,Shelter=%.2f)=%d | Mock=%d | Sanitize=%d"),
				bOutPass ? TEXT("PASS") : TEXT("FAIL"),
				OutdoorSample.DirectRainHit, OutdoorSample.InteriorAlpha, bOutdoorOk ? 1 : 0,
				IndoorSample.DirectRainHit, IndoorSample.InteriorAlpha, bIndoorOk ? 1 : 0,
				bMockOk ? 1 : 0,
				bSanitizeOk ? 1 : 0);
		}
		}
		bOutPass = false;
		return TEXT("Unknown QA Suite Index");
	};

	FString FinalReport;
	bool bOverallPass = true;

	if (SuiteIndex >= 1 && SuiteIndex <= 9)
	{
		FinalReport = RunSingleSuite(SuiteIndex, bOverallPass);
	}
	else
	{
		TArray<FString> Lines;
		int32 PassedCount = 0;
		for (int32 i = 1; i <= 9; ++i)
		{
			bool bSinglePass = false;
			Lines.Add(RunSingleSuite(i, bSinglePass));
			if (bSinglePass) PassedCount++;
			else bOverallPass = false;
		}
		Lines.Insert(FString::Printf(TEXT("=== FULL QA STRESS VERIFICATION: %d / 9 SUITES PASSED ==="), PassedCount), 0);
		FinalReport = FString::Join(Lines, TEXT("\n"));
	}

	// Restore full baseline state (calendar, climate, continuity, geography, save slot, counters, profile, conflicting lights)
	RuntimeCalendarConfig->CalendarMode = OrigCalMode;
	RuntimeCalendarConfig->FixedDaysCount = OrigFixedDays;
	RuntimeClimateProfile->SourceType = OrigSource;
	RuntimeClimateProfile->Granularity = OrigGranularity;
	RuntimeClimateProfile->ContinuityRules = OrigContinuityRules;
	RuntimeClimateProfile->Geography = OrigGeography;
	SavedTimeWeatherSlot = OrigSavedSlot;
	bHasSavedSnapshot = bOrigHasSavedSnapshot;
	SavedSnapshotSummary = OrigSavedSummary;
	ActiveSkyPresetName = OrigActiveSkyPresetName;
	if (CustomMutableSkyProfile) CustomMutableSkyProfile->SurfaceAndWind.LightningFlashIntensityScale = OrigCustomLightningScale;
	if (bModifiedConflictingLights)
	{
		if (UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(this))
		{
			Subsys->RestoreConflictingLevelEnvironmentActors();
		}
	}
	TimeWeatherComponent->ApplySaveState(BaselineSave);
	HourChangedCount = OrigHourChangedCount;
	LastTriggeredHour = OrigLastTriggeredHour;
	ClockStopReachedCount = OrigClockStopReachedCount;
	DayAdvancedCount = OrigDayAdvancedCount;
	LastDayAdvancedSeasonId = OrigLastDaySeason;
	bLastDayAdvancedRainy = bOrigLastDayRainy;
	SyncShowcaseConfigSnapshotFromRuntime();

	if (OutAllPassed) *OutAllPassed = bOverallPass;
	LastQAStressReport = FinalReport;
	return FinalReport;
}

// ============================================================================
// AUDSC_LevelGameMode
// ============================================================================

AUDSC_LevelGameMode::AUDSC_LevelGameMode()
{
	DefaultPawnClass = AUDSC_LevelCharacter::StaticClass();
	PlayerControllerClass = AUDSC_LevelPlayerController::StaticClass();
	GameStateClass = AUDSC_LevelGameState::StaticClass();
	PlayerStateClass = AUDSC_LevelPlayerState::StaticClass();
}

AUDSC_LevelArenaBuilder* AUDSC_LevelGameMode::EnsureArenaReadyForSpawning()
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	AUDSC_LevelArenaBuilder* ExistingBuilder = nullptr;
	for (TActorIterator<AUDSC_LevelArenaBuilder> It(World); It; ++It)
	{
		if (IsValid(*It))
		{
			ExistingBuilder = *It;
			break;
		}
	}

	if (!ExistingBuilder)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ExistingBuilder = World->SpawnActor<AUDSC_LevelArenaBuilder>(
			AUDSC_LevelArenaBuilder::StaticClass(),
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			Params);
	}

	if (ExistingBuilder)
	{
		if (!ExistingBuilder->IsStaticGeometryBuilt()) ExistingBuilder->BuildStaticArenaGeometry();
		if (ExistingBuilder->GetSpawnedPlayerStarts().Num() < 4) ExistingBuilder->EnsureSpacedPlayerStarts();
	}
	else
	{
		AUDSC_LevelArenaBuilder::EnsureStaticArenaFloorsForWorld(World);
	}

	return ExistingBuilder;
}

void AUDSC_LevelGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	AssignedStartSlotByController.Reset();
	EnsureArenaReadyForSpawning();
}

AActor* AUDSC_LevelGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	AUDSC_LevelArenaBuilder* Builder = EnsureArenaReadyForSpawning();
	UWorld* World = GetWorld();
	if (Builder && World)
	{
		const TArray<TObjectPtr<APlayerStart>>& Starts = Builder->GetSpawnedPlayerStarts();
		if (Starts.Num() > 0)
		{
			if (Player)
			{
				if (const int32* ExistingSlot = AssignedStartSlotByController.Find(Player))
				{
					if (Starts.IsValidIndex(*ExistingSlot) && IsValid(Starts[*ExistingSlot])) return Starts[*ExistingSlot];
				}
			}

			TSet<int32> UsedSlots;
			for (auto It = AssignedStartSlotByController.CreateIterator(); It; ++It)
			{
				if (!It.Key().IsValid())
				{
					It.RemoveCurrent();
				}
				else
				{
					UsedSlots.Add(It.Value());
				}
			}

			for (int32 Index = 0; Index < Starts.Num(); ++Index)
			{
				APlayerStart* Candidate = Starts[Index];
				if (!IsValid(Candidate) || UsedSlots.Contains(Index)) continue;

				bool bOccupiedByPawn = false;
				for (TActorIterator<APawn> PawnIt(World); PawnIt; ++PawnIt)
				{
					APawn* ExistingPawn = *PawnIt;
					if (!IsValid(ExistingPawn)) continue;
					if (FVector::DistSquared2D(ExistingPawn->GetActorLocation(), Candidate->GetActorLocation()) < FMath::Square(130.0f))
					{
						bOccupiedByPawn = true;
						break;
					}
				}

				if (!bOccupiedByPawn)
				{
					if (Player) AssignedStartSlotByController.Add(Player, Index);
					return Candidate;
				}
			}

			const int32 FallbackIndex = AssignedStartSlotByController.Num() % Starts.Num();
			if (IsValid(Starts[FallbackIndex]))
			{
				if (Player) AssignedStartSlotByController.Add(Player, FallbackIndex);
				return Starts[FallbackIndex];
			}
		}
	}

	return Super::ChoosePlayerStart_Implementation(Player);
}

void AUDSC_LevelGameMode::Logout(AController* Exiting)
{
	if (Exiting)
	{
		AssignedStartSlotByController.Remove(Exiting);
		if (AUDSC_LevelPlayerController* LevelPC = Cast<AUDSC_LevelPlayerController>(Exiting))
		{
			LevelPC->ReleaseCalendarPauseTokenOnServer();
		}
	}
	if (AUDSC_LevelGameState* LevelGS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = LevelGS->GetTimeWeatherComponent())
		{
			if (Exiting && Exiting->PlayerState)
			{
				TW->ServerSetClockPaused(AUDSC_LevelPlayerController::MakeCalendarPauseTokenForPlayer(Exiting->PlayerState), false);
			}
			TW->ServerHandlePlayerLogout(Exiting);
		}
	}
	Super::Logout(Exiting);
}

void AUDSC_LevelGameMode::BeginPlay()
{
	Super::BeginPlay();

	if (AUDSC_LevelArenaBuilder* ExistingBuilder = EnsureArenaReadyForSpawning())
	{
		ExistingBuilder->BuildAuthorityInteractiveActors();
	}

	if (AUDSC_LevelGameState* LevelGS = GetGameState<AUDSC_LevelGameState>())
	{
		LevelGS->EnsureRuntimeCalendarAndClimateAssets();
	}
}
