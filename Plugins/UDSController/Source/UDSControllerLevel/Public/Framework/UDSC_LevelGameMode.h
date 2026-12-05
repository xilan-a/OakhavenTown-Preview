// Copyright (c) 2026 Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Types/UDSC_CalendarTypes.h"
#include "Types/UDSC_ClimateTypes.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Actors/UDSC_LevelTestActors.h"
#include "UDSC_LevelGameMode.generated.h"

class UUDSC_CalendarConfigAsset;
class UUDSC_ClimateProfileAsset;
class UUDSC_SkyWeatherProfile;
class AUDSC_LevelArenaBuilder;
class UDataTable;

/**
 * Replicated PlayerState supporting multiplayer sleep consensus inspection on both Server and Clients.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelPlayerState : public APlayerState
{
	GENERATED_BODY()

public:
	AUDSC_LevelPlayerState();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "UDSCLevel|Sleep")
	bool IsWantsToSleep() const { return bWantsToSleep; }

	UFUNCTION(BlueprintCallable, Category = "UDSCLevel|Sleep")
	void SetWantsToSleep(bool bInWantsToSleep);

	UFUNCTION(BlueprintCallable, Category = "UDSCLevel|Sleep")
	void SetBoundBed(AUDSC_BedActor* InBed) { BoundBed = InBed; }

	UFUNCTION(BlueprintPure, Category = "UDSCLevel|Sleep")
	AUDSC_BedActor* GetBoundBed() const { return BoundBed; }

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Sleep")
	bool bWantsToSleep = false;

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Sleep")
	TObjectPtr<AUDSC_BedActor> BoundBed = nullptr;
};

/**
 * Replicated snapshot of runtime transient showcase settings (Calendar, Climate, Continuity, Solar, Sky Profile)
 * so multiplayer clients synchronize configuration changes made on the server.
 */
USTRUCT()
struct UDSCONTROLLERLEVEL_API FUDSC_LevelShowcaseConfigSnapshot
{
	GENERATED_BODY()

	UPROPERTY()
	uint32 ConfigRevision = 0;

	UPROPERTY()
	EUDSC_CalendarMode CalendarMode = EUDSC_CalendarMode::ContinuousGregorian;

	UPROPERTY()
	int32 FixedDaysCount = 28;

	UPROPERTY()
	int32 DefaultRandomDaysWithoutEvents = 5;

	UPROPERTY()
	int32 ScheduleRandomSeed = 202600;

	UPROPERTY()
	EUDSC_ClimateSourceType ClimateSourceType = EUDSC_ClimateSourceType::DataTableCSV;

	UPROPERTY()
	EUDSC_WeatherGranularity WeatherGranularity = EUDSC_WeatherGranularity::Period;

	UPROPERTY()
	FUDSC_WeatherContinuityRules ContinuityRules;

	UPROPERTY()
	FUDSC_SolarSimulationSettings Geography;

	UPROPERTY()
	int32 ActiveSkyPresetIndex = 0;

	UPROPERTY()
	bool bVisualsActive = true;

	UPROPERTY()
	float CloudCoverage = 0.8f;

	UPROPERTY()
	float CloudSpeed = 0.2f;

	UPROPERTY()
	float LayerHeightScale = 1.0f;

	UPROPERTY()
	float WispsOpacityScale = 1.0f;

	UPROPERTY()
	float MoonScale = 1.0f;

	UPROPERTY()
	float StarsIntensity = 0.2f;

	UPROPERTY()
	float AuroraIntensity = 0.0f;

	UPROPERTY()
	bool bEnableVolumetricFog = true;

	UPROPERTY()
	float VolumetricFogExtinction = 1.0f;

	UPROPERTY()
	float AbsorptionScale = 1.0f;

	UPROPERTY()
	float MaxMaterialDustCoverage = 0.0f;

	UPROPERTY()
	float WindIntensity = 0.2f;

	UPROPERTY()
	float MaxMaterialWetness = 0.0f;

	UPROPERTY()
	float MaxMaterialSnowCoverage = 0.0f;

	UPROPERTY()
	float LightningFlashIntensityScale = 1.0f;
};

/**
 * Showcase & QA Testbed GameState hosting the authoritative UUDSC_TimeWeatherComponent,
 * runtime-provisioned Calendar/Climate/Profile assets, save slot storage, and 10 QA stress suites.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelGameState : public AGameStateBase
{
	GENERATED_BODY()

public:
	AUDSC_LevelGameState();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	static AUDSC_LevelGameState* Get(const UObject* WorldContextObject);

	UUDSC_TimeWeatherComponent* GetTimeWeatherComponent() const { return TimeWeatherComponent; }
	UUDSC_CalendarConfigAsset* GetRuntimeCalendarConfig() const { return RuntimeCalendarConfig; }
	UUDSC_ClimateProfileAsset* GetRuntimeClimateProfile() const { return RuntimeClimateProfile; }
	UUDSC_SkyWeatherProfile* GetCustomMutableSkyProfile() const { return CustomMutableSkyProfile; }

	/** Provision runtime CalendarConfig, ClimateProfile (DataTable + JSON + Baked), SkyWeatherProfiles, and Sky/Weather actors. */
	void EnsureRuntimeCalendarAndClimateAssets();

	/** Ensures per-world sky actors (soft-loaded Real UDS/UDW when present & preferred, or pure-C++ movable AUDSC_LevelFallbackSkyActor) are active on Server & Clients. */
	void RefreshSkyEnvironmentRig();

	/** Authoritative toggle between Real UDS/UDW (if present) and Pure-C++ Fallback Sky + Reflection Probe. */
	FString ToggleSkyDriverModeAuthoritative(TOptional<bool> bUseChineseOverride = TOptional<bool>());

	/** Syncs server-authoritative runtime config snapshot for replication to multiplayer clients. */
	void SyncShowcaseConfigSnapshotFromRuntime();

	int32 GetScheduleRandomSeed() const { return CurrentScheduleRandomSeed; }
	void SetScheduleRandomSeed(int32 NewSeed) { CurrentScheduleRandomSeed = NewSeed; }

	bool IsPreferringRealUDS() const { return bPreferRealUDS; }
	bool IsRealUDSCurrentlyActive() const { return bUsingRealUDSActive; }
	AUDSC_LevelMockEnvironmentActor* FindZone4MockProbe() const;

	/** Bind delegate listeners to TimeWeatherComponent (authority only, safe to call multiple times). */
	void BindTimeWeatherDelegates();

	// ========================================================================
	// Authoritative Actions & QA Verification Suites
	// ========================================================================
	FString ExecuteServerAction(EUDSC_PedestalActionType ActionType, TOptional<bool> bUseChineseOverride = TOptional<bool>());
	FString SetCalendarModeAuthoritative(EUDSC_CalendarMode NewMode, int32 FixedDays = 28, TOptional<bool> bUseChineseOverride = TOptional<bool>());
	FString JumpToCalendarDateAuthoritative(int32 Year, int32 Month, int32 Day, float TimeOfDay = 800.0f, TOptional<bool> bUseChineseOverride = TOptional<bool>());
	FString SetClimateSourceAuthoritative(EUDSC_ClimateSourceType NewSourceType, TOptional<bool> bUseChineseOverride = TOptional<bool>());
	FString SetGranularityAuthoritative(EUDSC_WeatherGranularity NewGranularity, TOptional<bool> bUseChineseOverride = TOptional<bool>());
	FString ResampleCurrentSlotWeatherAuthoritative(TOptional<bool> bUseChineseOverride = TOptional<bool>());
	FString Run100StepMarkovAudit(TOptional<bool> bUseChineseOverride = TOptional<bool>());
	FString Run26FieldBindingAudit(TOptional<bool> bUseChineseOverride = TOptional<bool>());
	FString LoadSkyPresetByIndex(int32 PresetIndex, TOptional<bool> bUseChineseOverride = TOptional<bool>());
	FString ApplyCustomSkyProfileValues(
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
		TOptional<bool> bUseChineseOverride = TOptional<bool>());

	FString CaptureToSaveSlot(TOptional<bool> bUseChineseOverride = TOptional<bool>());
	FString MutateForSaveTest(TOptional<bool> bUseChineseOverride = TOptional<bool>());
	FString RestoreFromSaveSlot(TOptional<bool> bUseChineseOverride = TOptional<bool>());
	FString InjectAndResumeMidTransition(TOptional<bool> bUseChineseOverride = TOptional<bool>());

	/** Run QA Suite 1..9 individually, or 10 to execute all 9 suites and return a full pass/fail report. */
	FString RunQAStressSuite(int32 SuiteIndex, bool* OutAllPassed = nullptr);

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_TriggerLightningStrike(FVector StrikeLocation, bool bUseCustomLocation);

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_SetConflictingLightsSuppressed(bool bSuppress);

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_ResumeMidTransition(FUDSC_WeatherTransitionSaveState MidState);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UUDSC_TimeWeatherComponent> TimeWeatherComponent;

	UPROPERTY(Transient)
	TObjectPtr<UUDSC_CalendarConfigAsset> RuntimeCalendarConfig;

	UPROPERTY(Transient)
	TObjectPtr<UUDSC_ClimateProfileAsset> RuntimeClimateProfile;

	UPROPERTY(Transient)
	TObjectPtr<UDataTable> RuntimeClimateDataTable;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UUDSC_SkyWeatherProfile>> RuntimeSkyProfiles;

	UPROPERTY(Transient)
	TObjectPtr<UUDSC_SkyWeatherProfile> CustomMutableSkyProfile;

	// ========================================================================
	// Replicated Telemetry & QA Reports
	// ========================================================================
	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Telemetry")
	int32 HourChangedCount = 0;

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Telemetry")
	int32 LastTriggeredHour = -1;

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Telemetry")
	int32 ClockStopReachedCount = 0;

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Telemetry")
	int32 DayAdvancedCount = 0;

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Telemetry")
	FName LastDayAdvancedSeasonId = NAME_None;

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Telemetry")
	bool bLastDayAdvancedRainy = false;

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Telemetry")
	bool bHasSavedSnapshot = false;

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Telemetry")
	FString SavedSnapshotSummary = TEXT("Slot Empty");

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Telemetry")
	FString LastMarkovAuditReport = TEXT("Click [Run 100-Step Markov Audit] to evaluate.");

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Telemetry")
	FString LastBindingAuditReport = TEXT("Click [Run 26-Field Binding Audit] to inspect reflection bindings.");

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Telemetry")
	FString LastQAStressReport = TEXT("Ready to execute 10 Professional QA Verification Suites.");

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Telemetry")
	FString ActiveSkyPresetName = TEXT("ClearMorning");

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "UDSCLevel|Telemetry")
	bool bCustomVisualsActive = true;

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_PreferRealUDS, Category = "UDSCLevel|Sky")
	bool bPreferRealUDS = true;

	UPROPERTY(ReplicatedUsing = OnRep_ShowcaseConfigSnapshot)
	FUDSC_LevelShowcaseConfigSnapshot ReplicatedShowcaseConfig;

	FUDSC_TimeWeatherSaveData SavedTimeWeatherSlot;

protected:
	UFUNCTION()
	void OnRep_PreferRealUDS();

	UFUNCTION()
	void OnRep_ShowcaseConfigSnapshot();

	UFUNCTION()
	void HandleHourChanged(int32 NewHour, const FUDSC_TimeWeatherState& State);

	UFUNCTION()
	void HandleClockStopReached(const FUDSC_TimeWeatherState& State);

	UFUNCTION()
	void HandleDayAdvanced(int32 DaysAdvanced, FName SeasonId, bool bIsRainyWeather);

private:
	void BuildLocalRuntimeDataAssetsIfNeeded();
	void SetManagedSkyActorVisible(AActor* Actor, bool bVisible);

	UPROPERTY(Transient)
	TObjectPtr<AActor> LocalRealUDSSkyActor = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AActor> LocalRealUDWWeatherActor = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AUDSC_LevelFallbackSkyActor> LocalFallbackSkyActor = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AUDSC_LevelMockEnvironmentActor> LocalStandaloneFallbackProbe = nullptr;

	TMap<TWeakObjectPtr<USceneComponent>, bool> SavedUDSComponentVisibility;

	int32 ActiveSkyPresetIndex = 0;
	int32 CurrentScheduleRandomSeed = 202600;
	int32 ResampleSaltCounter = 0;
	bool bUsingRealUDSActive = false;
	bool bAutoPassOutOnClockStop = false;
	bool bRunningQAStressSuite = false;
	bool bDelegatesBound = false;
	bool bAssetsProvisioned = false;
};

/**
 * Self-contained GameMode for the UDSCLevel showcase and QA testbed.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AUDSC_LevelGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;
	virtual void Logout(AController* Exiting) override;
	virtual void BeginPlay() override;

private:
	AUDSC_LevelArenaBuilder* EnsureArenaReadyForSpawning();

	TMap<TWeakObjectPtr<AController>, int32> AssignedStartSlotByController;
};
