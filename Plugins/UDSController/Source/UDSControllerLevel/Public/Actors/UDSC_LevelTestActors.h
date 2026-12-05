// Copyright (c) 2026 Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Types/UDSC_CalendarTypes.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Components/UDSC_HeatSourceComponent.h"
#include "Actors/UDSC_CalendarForecastActor.h"
#include "Actors/UDSC_BedActor.h"
#include "UDSC_LevelTestActors.generated.h"

class UStaticMeshComponent;
class USphereComponent;
class UBoxComponent;
class UTextRenderComponent;
class UMaterialInstanceDynamic;
class UDirectionalLightComponent;
class UExponentialHeightFogComponent;
class USkyLightComponent;
class USkyAtmosphereComponent;
class UPointLightComponent;
class UUDSC_WeatherSensorComponent;
class UUDSC_LevelWeatherStatusComponent;
class AUDSC_LevelPlayerController;

/**
 * Interactive Pedestal Action Types covering all 8 Showcase & QA Test Zones.
 */
UENUM(BlueprintType)
enum class EUDSC_PedestalActionType : uint8
{
	// Zone 0: Central Command Hub
	OpenControlCenter UMETA(DisplayName = "Open Control Center UI [Tab]"),
	OpenCalendarForecast UMETA(DisplayName = "Open Calendar Forecast UI [C]"),
	OpenWeatherSettings UMETA(DisplayName = "Open Weather Settings UI [O]"),
	ResetShowcaseDefault UMETA(DisplayName = "Reset Showcase To Default"),

	// Zone 1: 4 Calendar Modes & Leap Year / Schedule Lab
	Calendar_ModeGregorian UMETA(DisplayName = "Calendar: Continuous Gregorian"),
	Calendar_ModeFixed28 UMETA(DisplayName = "Calendar: Fixed 28 Days/Month"),
	Calendar_ModeSparseEvents UMETA(DisplayName = "Calendar: Sparse Event-Driven"),
	Calendar_ModeCustomSequence UMETA(DisplayName = "Calendar: Custom Date Sequence"),
	Calendar_JumpLeapEve2028 UMETA(DisplayName = "Jump To 2028-02-28 (Leap Year Eve)"),
	Calendar_JumpNonLeapEve2026 UMETA(DisplayName = "Jump To 2026-02-28 (Non-Leap Eve)"),
	Calendar_JumpYearEndDec31 UMETA(DisplayName = "Jump To 2026-12-31 (Year Rollover)"),
	Calendar_AdvanceNextDay UMETA(DisplayName = "Advance To Next Day [N]"),

	// Zone 2: Authoritative Clock Window, Multi-Token Pause & Deadline Lab
	Clock_JumpDawn0600 UMETA(DisplayName = "Time: 06:00 Dawn (Clamp To Start)"),
	Clock_JumpNoon1200 UMETA(DisplayName = "Time: 12:00 Solar Noon"),
	Clock_JumpNearDeadline2350 UMETA(DisplayName = "Time: 23:50 Near Pass-Out Deadline"),
	Clock_JumpPlus3Hours UMETA(DisplayName = "Time: +3 Hours Multi-Hour Catch-Up"),
	Clock_TogglePauseTokenUI UMETA(DisplayName = "Pause Token: Toggle 'UI_Menu'"),
	Clock_TogglePauseTokenCutscene UMETA(DisplayName = "Pause Token: Toggle 'Cutscene'"),
	Clock_ClearAllPauseTokens UMETA(DisplayName = "Pause Token: Clear All Reasons"),
	Clock_CycleTimeSpeed UMETA(DisplayName = "Clock: Cycle Time Speed (1x/5x/20x)"),

	// Zone 3: 3-Source Climate Probability & Markov Continuity Lab
	Climate_SourceDataTableCSV UMETA(DisplayName = "Climate Source: Mode A (DataTable CSV)"),
	Climate_SourceExternalJson UMETA(DisplayName = "Climate Source: Mode B (External JSON)"),
	Climate_SourceBakedAsset UMETA(DisplayName = "Climate Source: Mode C (Baked Asset O(1))"),
	Climate_GranularityDaily UMETA(DisplayName = "Granularity: Daily (1 Slot/Day)"),
	Climate_GranularityPeriod UMETA(DisplayName = "Granularity: Period (4 Slots/Day)"),
	Climate_GranularityHourly UMETA(DisplayName = "Granularity: Hourly (24 Slots/Day)"),
	Climate_ToggleCloudBridgeRule UMETA(DisplayName = "Markov: Toggle Cloud Bridge Rule"),
	Climate_Run100RollMarkovAudit UMETA(DisplayName = "Markov: Run 100-Step Continuity Audit"),

	// Zone 4: Secondary Sky/Weather Profiles & Conflicting Light Lab
	Profile_PresetClearMorning UMETA(DisplayName = "SkyProfile: Clear Morning"),
	Profile_PresetOvercastNoon UMETA(DisplayName = "SkyProfile: Overcast Noon"),
	Profile_PresetStormDusk UMETA(DisplayName = "SkyProfile: Storm Dusk"),
	Profile_PresetClearNight UMETA(DisplayName = "SkyProfile: Clear Night"),
	Profile_PresetSnowNight UMETA(DisplayName = "SkyProfile: Snow Night"),
	Profile_DisableConflictingLights UMETA(DisplayName = "Suppress Conflicting Level Lights"),
	Profile_RestoreConflictingLights UMETA(DisplayName = "Restore Conflicting Level Lights"),
	Profile_Run26FieldBindingAudit UMETA(DisplayName = "Audit All 26 Reflection Bindings"),

	// Zone 5: Local Weather Sensor, Physical Shelter & Thermal Camera Lab
	Sensor_ForceRainStormForShelterTest UMETA(DisplayName = "Force Heavy Rain For Shelter Test"),
	Sensor_ToggleMockSensorOverride UMETA(DisplayName = "Toggle Mock Sensor Override"),
	Sensor_ApplyFrostFeedback UMETA(DisplayName = "Thermal: Apply Frost Screen (0.85)"),
	Sensor_ApplyHeatFeedback UMETA(DisplayName = "Thermal: Apply Heat Distortion (0.85)"),
	Sensor_ClearThermalFeedback UMETA(DisplayName = "Thermal: Clear Screen Feedback"),
	Sensor_AdvanceRainyDayForCropPlot UMETA(DisplayName = "Simulate Rainy Day Advance (Water Crops)"),

	// Zone 6: User Scalability Presets & Photosensitive Accessibility Lab
	Scalability_PresetLow UMETA(DisplayName = "Quality Preset: Low"),
	Scalability_PresetMedium UMETA(DisplayName = "Quality Preset: Medium"),
	Scalability_PresetHigh UMETA(DisplayName = "Quality Preset: High"),
	Scalability_PresetEpic UMETA(DisplayName = "Quality Preset: Epic"),
	Scalability_TogglePhotosensitiveClamp UMETA(DisplayName = "Toggle Photosensitive Flash Clamp (<=0.10)"),
	Scalability_TriggerLightningStrike UMETA(DisplayName = "Trigger Lightning Strike At Range"),
	Scalability_ToggleVolumetricFog UMETA(DisplayName = "Toggle Volumetric Fog"),

	// Zone 7: Save/Restore, Mid-Transition Blend Recovery & QA Stress Lab
	SaveLoad_CaptureSlot UMETA(DisplayName = "1. Capture Save Snapshot (Slot A)"),
	SaveLoad_MutateWorldState UMETA(DisplayName = "2. Mutate Date/Weather/Pause State"),
	SaveLoad_RestoreSlot UMETA(DisplayName = "3. Restore Save Snapshot (Slot A)"),
	SaveLoad_InjectMidTransition50Pct UMETA(DisplayName = "4. Inject & Resume 50% Weather Blend"),
	QA_RunAll10StressSuites UMETA(DisplayName = "5. Run All 10 Automated QA Stress Suites"),

	// Extended QA & Playability Exhibits (Sky Driver Toggle, Sleep/Pass-Out, Shelter Thermal & Rain-Extinguish Brazier)
	Sky_ToggleRealUDSOrMock UMETA(DisplayName = "Toggle Sky Driver: Real UDS <-> Pure C++ Mock"),
	Sleep_FastForwardLateNight2550 UMETA(DisplayName = "Fast-Forward To 25:50 (Test 26:00 Pass-Out)"),
	Sensor_ForceColdRainStormContrast UMETA(DisplayName = "Cold Rainstorm Shelter Contrast Preset"),
	Heat_RelightOutdoorBrazier UMETA(DisplayName = "Relight Outdoor Fire Brazier")
};

/**
 * Interactive Pedestal Actor used across all 8 UDSCLevel zones.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelInteractPedestal : public AActor
{
	GENERATED_BODY()

public:
	AUDSC_LevelInteractPedestal();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void ConfigurePedestal(
		EUDSC_PedestalActionType InAction,
		const FString& InTitleZh,
		const FString& InTitleEn,
		const FString& InDescZh,
		const FString& InDescEn,
		const FLinearColor& InColor);

	void Interact(AUDSC_LevelPlayerController* InteractingPC);
	void RefreshDisplayLanguage(bool bUseChinese);
	FString GetPromptText(bool bUseChinese) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> BaseMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> OrbMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<USphereComponent> InteractSphere;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UTextRenderComponent> TitleTextComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UTextRenderComponent> DescTextComp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PedestalConfig, Category = "UDSCLevel|Pedestal")
	EUDSC_PedestalActionType ActionType = EUDSC_PedestalActionType::OpenControlCenter;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PedestalConfig, Category = "UDSCLevel|Pedestal")
	FString TitleZh = TEXT("控制台");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PedestalConfig, Category = "UDSCLevel|Pedestal")
	FString TitleEn = TEXT("Control Pedestal");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PedestalConfig, Category = "UDSCLevel|Pedestal")
	FString DescZh = TEXT("按 [F] 触发测试动作");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PedestalConfig, Category = "UDSCLevel|Pedestal")
	FString DescEn = TEXT("Press [F] to execute action");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PedestalConfig, Category = "UDSCLevel|Pedestal")
	FLinearColor OrbColor = FLinearColor(0.15f, 0.65f, 1.0f, 1.0f);

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_InteractCount, Category = "UDSCLevel|Pedestal")
	int32 InteractCount = 0;

protected:
	UFUNCTION()
	void OnRep_PedestalConfig();

	UFUNCTION()
	void OnRep_InteractCount();

	void ApplyVisualStyle();

private:
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> OrbMID;

	float PulsePhase = 0.0f;
	float FlashBoost = 0.0f;
	bool bCachedUseChinese = true;
};

/**
 * Zone Teleport Pillar Actor allowing instant navigation from Central Hub to any Zone (and back).
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelTeleportPillar : public AActor
{
	GENERATED_BODY()

public:
	AUDSC_LevelTeleportPillar();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void ConfigureTeleportPillar(
		int32 InTargetZoneIndex,
		const FVector& InTargetLocation,
		const FRotator& InTargetRotation,
		const FString& InTitleZh,
		const FString& InTitleEn,
		const FLinearColor& InColor);

	void Interact(AUDSC_LevelPlayerController* InteractingPC);
	void RefreshDisplayLanguage(bool bUseChinese);
	FString GetPromptText(bool bUseChinese) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> PadMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> PillarMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<USphereComponent> OverlapSphere;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UTextRenderComponent> LabelTextComp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PillarConfig, Category = "UDSCLevel|Teleport")
	int32 TargetZoneIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PillarConfig, Category = "UDSCLevel|Teleport")
	FVector TargetLocation = FVector(0.0f, 0.0f, 120.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PillarConfig, Category = "UDSCLevel|Teleport")
	FRotator TargetRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PillarConfig, Category = "UDSCLevel|Teleport")
	FString TitleZh = TEXT("传送柱");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PillarConfig, Category = "UDSCLevel|Teleport")
	FString TitleEn = TEXT("Teleport Pillar");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_PillarConfig, Category = "UDSCLevel|Teleport")
	FLinearColor BeamColor = FLinearColor(0.2f, 0.85f, 1.0f, 1.0f);

protected:
	UFUNCTION()
	void OnRep_PillarConfig();

	UFUNCTION()
	void HandleOverlapBegin(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex,
		bool bFromSweep,
		const FHitResult& SweepResult);

private:
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PillarMID;

	bool bCachedUseChinese = true;
};

/**
 * 3D Bilingual Signboard Actor explaining the QA test objectives and verification criteria of each zone.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelSignboard : public AActor
{
	GENERATED_BODY()

public:
	AUDSC_LevelSignboard();

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void ConfigureSignboard(
		int32 InZoneIndex,
		const FString& InTitleZh,
		const FString& InTitleEn,
		const FString& InBodyZh,
		const FString& InBodyEn,
		const FLinearColor& InAccentColor);

	void RefreshDisplayLanguage(bool bUseChinese);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> BackingMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> HeaderBarMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UTextRenderComponent> HeaderTextComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UTextRenderComponent> BodyTextComp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_SignConfig, Category = "UDSCLevel|Signboard")
	int32 ZoneIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_SignConfig, Category = "UDSCLevel|Signboard")
	FString TitleZh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_SignConfig, Category = "UDSCLevel|Signboard")
	FString TitleEn;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_SignConfig, Category = "UDSCLevel|Signboard")
	FString BodyZh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_SignConfig, Category = "UDSCLevel|Signboard")
	FString BodyEn;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_SignConfig, Category = "UDSCLevel|Signboard")
	FLinearColor AccentColor = FLinearColor(0.2f, 0.7f, 1.0f, 1.0f);

protected:
	UFUNCTION()
	void OnRep_SignConfig();

private:
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HeaderMID;

	bool bCachedUseChinese = true;
};

/**
 * Pure-C++ configured subclass of AUDSC_CalendarForecastActor that defaults its ForecastWidgetClass
 * to UUDSC_LevelCalendarForecastWidget and provides a visible 3D notice board stand.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelCalendarForecastActor : public AUDSC_CalendarForecastActor
{
	GENERATED_BODY()

public:
	AUDSC_LevelCalendarForecastActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void RefreshBoardSummary(bool bUseChinese);
	FString GetPromptText(bool bUseChinese) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> StandFrameMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UTextRenderComponent> BoardHeaderTextComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UTextRenderComponent> BoardLiveTextComp;

private:
	float RefreshAccumulator = 0.0f;
	bool bCachedUseChinese = true;
};

/**
 * Zone 2 Live Clock & Event Listener Tower reacting visually to OnHourChanged, OnClockStopTimeReached,
 * and OnDayAdvanced delegates from UUDSC_TimeWeatherComponent.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelClockEventTower : public AActor
{
	GENERATED_BODY()

public:
	AUDSC_LevelClockEventTower();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void BindToTimeWeatherComponent(UUDSC_TimeWeatherComponent* InComp);
	void RefreshDisplayLanguage(bool bUseChinese);
	void RefreshTowerDisplay();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> TowerColumnMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> HourOrbMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> DeadlineOrbMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UTextRenderComponent> TelemetryTextComp;

	UPROPERTY(ReplicatedUsing = OnRep_ClockTelemetry, BlueprintReadOnly, Category = "UDSCLevel|Telemetry")
	int32 ObservedHourChangeCount = 0;

	UPROPERTY(ReplicatedUsing = OnRep_ClockTelemetry, BlueprintReadOnly, Category = "UDSCLevel|Telemetry")
	int32 LastObservedHour = -1;

	UPROPERTY(ReplicatedUsing = OnRep_ClockTelemetry, BlueprintReadOnly, Category = "UDSCLevel|Telemetry")
	int32 ObservedDeadlineCount = 0;

	UPROPERTY(ReplicatedUsing = OnRep_ClockTelemetry, BlueprintReadOnly, Category = "UDSCLevel|Telemetry")
	int32 ObservedDayAdvanceCount = 0;

	UPROPERTY(ReplicatedUsing = OnRep_ClockTelemetry, BlueprintReadOnly, Category = "UDSCLevel|Telemetry")
	FName LastObservedSeasonId = NAME_None;

	UPROPERTY(ReplicatedUsing = OnRep_ClockTelemetry, BlueprintReadOnly, Category = "UDSCLevel|Telemetry")
	bool bLastObservedDayRainy = false;

protected:
	UFUNCTION()
	void OnRep_ClockTelemetry();

	UFUNCTION()
	void HandleHourChanged(int32 NewHour, const FUDSC_TimeWeatherState& State);

	UFUNCTION()
	void HandleClockStopReached(const FUDSC_TimeWeatherState& State);

	UFUNCTION()
	void HandleDayAdvanced(int32 DaysAdvanced, FName SeasonId, bool bIsRainyWeather);

private:
	TWeakObjectPtr<UUDSC_TimeWeatherComponent> BoundComp;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HourOrbMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DeadlineOrbMID;

	float RefreshTimer = 0.0f;
	bool bCachedUseChinese = true;
};

/**
 * Zone 5 Physical Shelter Pavilion for testing UUDSC_WeatherSensorComponent vertical raycast occlusion
 * (InteriorAlpha, DirectRainHit, Wetness, and Local Temperature).
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelShelterPavilion : public AActor
{
	GENERATED_BODY()

public:
	AUDSC_LevelShelterPavilion();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void ConfigurePavilion(const FString& InTitleZh, const FString& InTitleEn, const FLinearColor& InColor);
	void RefreshDisplayLanguage(bool bUseChinese);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> RoofMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> PillarNW;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> PillarNE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> PillarSW;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> PillarSE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UBoxComponent> ShelterZoneBox;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UTextRenderComponent> PavilionLabelTextComp;

	UPROPERTY(ReplicatedUsing = OnRep_PavilionConfig, EditAnywhere, BlueprintReadWrite, Category = "UDSCLevel|Pavilion")
	FString TitleZh = TEXT("展区 5: 遮挡检测亭 (走入亭下观察遮蔽度)");

	UPROPERTY(ReplicatedUsing = OnRep_PavilionConfig, EditAnywhere, BlueprintReadWrite, Category = "UDSCLevel|Pavilion")
	FString TitleEn = TEXT("Zone 5: Shelter Raycast Pavilion");

	UPROPERTY(ReplicatedUsing = OnRep_PavilionConfig, EditAnywhere, BlueprintReadWrite, Category = "UDSCLevel|Pavilion")
	FLinearColor RoofColor = FLinearColor(0.14f, 0.36f, 0.28f, 1.0f);

protected:
	UFUNCTION()
	void OnRep_PavilionConfig();

private:
	float LabelRefreshAccumulator = 0.0f;
	bool bPendingImmediateRefresh = true;
	bool bCachedUseChinese = true;
};

/**
 * Zone 5 Agricultural Crop Plot Actor for testing OnDayAdvanced(DaysAdvanced, SeasonId, bIsRainyWeather)
 * auto-watering and multi-day crop growth progression.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelCropPlotActor : public AActor
{
	GENERATED_BODY()

public:
	AUDSC_LevelCropPlotActor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void RefreshDisplayLanguage(bool bUseChinese);
	void EnsureBoundToTimeWeather();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> SoilBedMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TArray<TObjectPtr<UStaticMeshComponent>> CropSproutMeshes;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UTextRenderComponent> PlotInfoTextComp;

	UPROPERTY(ReplicatedUsing = OnRep_CropState, BlueprintReadOnly, Category = "UDSCLevel|CropPlot")
	int32 TotalDaysObserved = 0;

	UPROPERTY(ReplicatedUsing = OnRep_CropState, BlueprintReadOnly, Category = "UDSCLevel|CropPlot")
	int32 RainyWateredDaysCount = 0;

	UPROPERTY(ReplicatedUsing = OnRep_CropState, BlueprintReadOnly, Category = "UDSCLevel|CropPlot")
	int32 CropGrowthStage = 1;

	UPROPERTY(ReplicatedUsing = OnRep_CropState, BlueprintReadOnly, Category = "UDSCLevel|CropPlot")
	bool bIsSoilWatered = false;

	UPROPERTY(ReplicatedUsing = OnRep_CropState, BlueprintReadOnly, Category = "UDSCLevel|CropPlot")
	FName LastObservedSeasonId = FName(TEXT("Spring"));

	UFUNCTION()
	void HandleDayAdvanced(int32 DaysAdvanced, FName SeasonId, bool bIsRainyWeather);

protected:
	UFUNCTION()
	void OnRep_CropState();

private:
	void UpdatePlotVisuals();

	TWeakObjectPtr<UUDSC_TimeWeatherComponent> BoundComp;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SoilMID;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> SproutMIDs;

	bool bCachedUseChinese = true;
};

/**
 * Zone 5 Thermal Step-Pad Actor (Blue Frost Pad / Orange Heat Pad) for testing
 * UUDSC_WeatherSensorComponent::SetLocalScreenThermalFeedback and ClearLocalScreenThermalFeedback on overlap.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelThermalPadActor : public AActor
{
	GENERATED_BODY()

public:
	AUDSC_LevelThermalPadActor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void ConfigureThermalPad(bool bInIsFrostPad, float InAlpha = 0.85f);
	void RefreshDisplayLanguage(bool bUseChinese);
	void ApplyThermalPadToCharacter(class AUDSC_LevelCharacter* InChar, bool bEntering);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> PadBaseMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> PadGlowMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UBoxComponent> TriggerBox;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UTextRenderComponent> PadLabelTextComp;

	UPROPERTY(ReplicatedUsing = OnRep_ThermalPadConfig, EditAnywhere, BlueprintReadWrite, Category = "UDSCLevel|ThermalPad")
	bool bIsFrostPad = true;

	UPROPERTY(ReplicatedUsing = OnRep_ThermalPadConfig, EditAnywhere, BlueprintReadWrite, Category = "UDSCLevel|ThermalPad")
	float TargetFrostAlpha = 0.85f;

	UPROPERTY(ReplicatedUsing = OnRep_ThermalPadConfig, EditAnywhere, BlueprintReadWrite, Category = "UDSCLevel|ThermalPad")
	float TargetHeatAlpha = 0.0f;

protected:
	UFUNCTION()
	void OnRep_ThermalPadConfig();
	UFUNCTION()
	void OnPadBeginOverlap(
		UPrimitiveComponent* OverlappedComp,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex,
		bool bFromSweep,
		const FHitResult& SweepResult);

	UFUNCTION()
	void OnPadEndOverlap(
		UPrimitiveComponent* OverlappedComp,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex);

private:
	bool bCachedUseChinese = true;
};

/**
 * Mock Sky & Weather Reflection Target Actor for Zone 4 (exposing all 27 FUDSC_ProfileBindings properties
 * plus all UDS/UDW reflection functions queried by UUDSC_ControlSubsystem and UUDSC_WeatherSensorComponent).
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelMockEnvironmentActor : public AActor
{
	GENERATED_BODY()

public:
	AUDSC_LevelMockEnvironmentActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void ConfigureMockRole(bool bInIsSkyActor, bool bExposeUDSTags = false);
	void SetActiveAsReflectionDriver(bool bInActiveDriver);
	void RefreshReadout(bool bUseChinese);

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSCLevel|Mock")
	bool bIsSkyActor = true;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSCLevel|Mock")
	bool bIsActiveSkyDriver = false;

	// ========================================================================
	// Reflected UDS / UDW Variables (Matching all 27 FUDSC_ProfileBindings + Subsystem queries)
	// ========================================================================
	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float TimeOfDay = 960.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Animate Time of Day"))
	bool bAnimateTimeOfDay = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Dawn Time"))
	float DawnTime = 600.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Dusk Time"))
	float DuskTime = 1800.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Day Length"))
	float DayLength = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Night Length"))
	float NightLength = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Time Speed"))
	float TimeSpeed = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Simulation Speed"))
	float SimulationSpeed = 360.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Simulation Speed Night Multiplier"))
	float SimulationSpeedNightMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Replicated Time of Day"))
	float ReplicatedTimeOfDay = 960.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Use System Time"))
	bool bUseSystemTime = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Disable All Runtime Updating"))
	bool bDisableAllRuntimeUpdating = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Half Rate Tick"))
	bool bHalfRateTick = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Use Periodic Light Update"))
	bool bUsePeriodicLightUpdate = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Use Angle Threshold Light Update"))
	bool bUseAngleThresholdLightUpdate = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	int32 BindEventsToTickCallCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	int32 HardResetCacheCallCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	int32 StaticSimulationCallCount = 0;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float CloudCoverage = 1.1f;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float CloudSpeed = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float Foggy = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float WispsCoverage = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Cloud Wisps Opacity (Clear)"))
	float CloudWispsOpacityClear = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Cloud Wisps Opacity (Cloudy)"))
	float CloudWispsOpacityCloudy = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float CloudDirection = 45.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float BottomAltitude = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float LayerHeightScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float MoonScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float MoonLightIntensity = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float StarsIntensity = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float TwinkleSpeed = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float AuroraIntensity = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Sunset/Sunrise Color Intensity (Absorption Scale)"))
	float SunsetSunriseColorIntensityAbsorptionScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Twilight Color Intensity (Absorption Scale)"))
	float TwilightColorIntensityAbsorptionScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float MieAnisotropyMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Use Volumetric Fog"))
	bool bUseVolumetricFog = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float VolumetricFogExtinction = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float VolumetricFogDistance = 8000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Simulate Real Sun"))
	bool bSimulateRealSun = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Simulate Real Moon"))
	bool bSimulateRealMoon = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Simulate Real Stars"))
	bool bSimulateRealStars = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float Latitude = 35.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float Longitude = 120.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	float TimeZone = 8.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS", meta = (DisplayName = "Daylight Saving Time"))
	bool bDaylightSavingTime = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	int32 Year = 2026;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	int32 Month = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	int32 Day = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	FRotator SunWorldRotation = FRotator(-45.0f, 120.0f, 0.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDS")
	FRotator MoonWorldRotation = FRotator(45.0f, 300.0f, 0.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float Fog = 0.12f;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float Rain = 0.0f;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float Snow = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float Dust = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW", meta = (DisplayName = "Thunder / Lightning"))
	float ThunderLightning = 0.0f;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float WindIntensity = 0.25f;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float WindDirection = 45.0f;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float MaterialWetness = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float MaterialSnowCoverage = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float MaterialDustCoverage = 0.0f;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float MaxMaterialWetness = 1.0f;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float MaxMaterialSnowCoverage = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float MaxDustCoverage = 0.5f;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float DaytimeLightningFlashIntensity = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float NighttimeLightningFlashIntensity = 1.0f;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW", meta = (DisplayName = "Cloud Coverage - Manual Override"))
	bool bCloudCoverageManualOverride = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW", meta = (DisplayName = "Enable Material Weather Effects"))
	bool bEnableMaterialWeatherEffects = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	uint8 ParticleCollisionQuality = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float SpawnRateScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float WeatherParticleMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	float PlayerOcclusion = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	TObjectPtr<UObject> Weather = nullptr;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	int32 RefreshCallCount = 0;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	int32 LightningStrikeCallCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	FVector LastLightningStrikeLocation = FVector::ZeroVector;

	UPROPERTY(ReplicatedUsing = OnRep_MockTelemetry, EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	int32 ResumeTransitionCallCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	double LastResumedTransitionDuration = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	double LastResumedTransitionTimer = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|ReflectedUDW")
	FUDSC_UDWWeatherStateSnapshot LastResumedSnapshot;

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void RefreshSettings() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void UpdateActiveVariables() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void StaticPropertiesClouds() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void StaticPropertiesCloudMovement() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void StaticPropertiesVolumetricClouds() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void StaticPropertiesVolumetricCloudsAltitude() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void StaticPropertiesSkySphereAndMaterial() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void StaticPropertiesSun() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void StaticPropertiesMoon() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void StaticPropertiesStars() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void StaticPropertiesAurora() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void StaticPropertiesSkyAtmosphere() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void StaticPropertiesHeightFog() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void StaticPropertiesFog() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void UpdateSunAndMoon() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void UpdateSunRotation() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void BindEventsToTick() { ++BindEventsToTickCallCount; ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void HardResetCache() { ++HardResetCacheCallCount; ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDS")
	void StaticPropertiesSimulation() { ++StaticSimulationCallCount; ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDW")
	void ForceStartupTick() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDW")
	void ForceTick() { ++RefreshCallCount; RefreshReadout(bCachedUseChinese); }

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDW")
	void ChangeWeather(UObject* NewWeatherType, float TimeToTransitionToNewWeather)
	{
		Weather = NewWeatherType;
		++RefreshCallCount;
		RefreshReadout(bCachedUseChinese);
	}

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDW")
	void FlashLightning(bool bUseCustomLightningLocation, FVector CustomLightningLocation)
	{
		++LightningStrikeCallCount;
		LastLightningStrikeLocation = CustomLightningLocation;
		++RefreshCallCount;
		RefreshReadout(bCachedUseChinese);
	}

	UFUNCTION(BlueprintCallable, CallInEditor, Category = "UDSC|ReflectedUDW")
	void ClientResumeSavedWeatherChange(double TransitionDuration, double TransitionTimer, FUDSC_UDWWeatherStateSnapshot OldState)
	{
		++ResumeTransitionCallCount;
		LastResumedTransitionDuration = TransitionDuration;
		LastResumedTransitionTimer = TransitionTimer;
		LastResumedSnapshot = OldState;
		++RefreshCallCount;
		RefreshReadout(bCachedUseChinese);
	}

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> OrbMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<class UPointLightComponent> OrbLight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UTextRenderComponent> InfoTextComp;

protected:
	UFUNCTION()
	void OnRep_MockTelemetry();

private:
	bool bCachedUseChinese = true;
};

/**
 * Pure-C++ Movable Native Sky Fallback Rig spawned locally per-world (bReplicates = false)
 * when Real UDS/UDW Blueprint assets are absent or when the user toggles Mock/Pure-C++ Sky Mode.
 * Tagged UDSC.FallbackSky and UDSC_KeepEnvironment so UUDSC_ControlSubsystem never disables it.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelFallbackSkyActor : public AActor
{
	GENERATED_BODY()

public:
	AUDSC_LevelFallbackSkyActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	void SetFallbackSkyEnabled(bool bEnabled);
	bool IsFallbackSkyEnabled() const { return bFallbackSkyEnabled; }
	void SyncSkyToCurrentTimeAndWeather(float DeltaSeconds, bool bSnapImmediate);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<USkyAtmosphereComponent> SkyAtmosphereComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UDirectionalLightComponent> SunLightComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<USkyLightComponent> SkyLightComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UExponentialHeightFogComponent> HeightFogComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> SunOrbVisualMesh;

private:
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SunOrbMID;

	bool bFallbackSkyEnabled = true;
	bool bLocalVisualTimeInitialized = false;
	float LocalVisualTimeOfDay = 900.0f;
	uint32 LastObservedTimeJumpSerial = 0;
};

/**
 * Zone 1 Replicated Bed Exhibit Actor subclassing AUDSC_BedActor with visible frame/mattress/pillow
 * static meshes and live sleep-consensus status display ([F/E] Sleep / Leave | Sleeping X/Y).
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelBedExhibitActor : public AUDSC_BedActor
{
	GENERATED_BODY()

public:
	AUDSC_LevelBedExhibitActor();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void ConfigureBedExhibit(int32 InBedIndex, const FGuid& InBedGuid);
	void RefreshDisplayLanguage(bool bUseChinese);
	FString GetPromptText(bool bUseChinese, bool bViewerIsSleeping = false) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> MattressMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> PillowMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> HeadboardMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UTextRenderComponent> BedStatusTextComp;

	UPROPERTY(ReplicatedUsing = OnRep_BedConfig, BlueprintReadOnly, Category = "UDSCLevel|Bed")
	int32 BedIndex = 1;

	UPROPERTY(ReplicatedUsing = OnRep_BedConfig, BlueprintReadOnly, Category = "UDSCLevel|Bed")
	FGuid ReplicatedBedGuid;

protected:
	UFUNCTION()
	void OnRep_BedConfig();

private:
	void RefreshBedStatusDisplay();

	bool bCachedUseChinese = true;
	float StatusRefreshAccumulator = 0.0f;
};

/**
 * Showcase subclass of UUDSC_HeatSourceComponent exposing public tuning for Zone 5 fire braziers.
 */
UCLASS(ClassGroup = (UDSCLevel))
class UDSCONTROLLERLEVEL_API UUDSC_LevelHeatSourceComponent : public UUDSC_HeatSourceComponent
{
	GENERATED_BODY()

public:
	UUDSC_LevelHeatSourceComponent();

	void ConfigureBrazierHeat(
		float InPeakTemperatureDeltaCelsius,
		float InEffectiveRadiusCm,
		float InSecondsToExtinguishAtFullRain,
		float InRainEvaluationPeriodSeconds,
		bool bInAffectedByRain = true);
};

/**
 * Zone 5 Fire Brazier Exhibit Actor hosting UUDSC_LevelHeatSourceComponent + UUDSC_WeatherSensorComponent.
 * Outdoor braziers automatically extinguish during Rain/Storm when rain exposure reaches 100%,
 * whereas sheltered braziers under the Zone 5 Pavilion roof remain lit and warm nearby players.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelFireBrazierActor : public AActor
{
	GENERATED_BODY()

public:
	AUDSC_LevelFireBrazierActor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void ConfigureBrazier(bool bInIsShelteredExhibit);
	void RelightBrazier();
	void RefreshDisplayLanguage(bool bUseChinese);
	void UpdateLiveRainExposureStatus();

	UUDSC_LevelHeatSourceComponent* GetHeatSourceComponent() const { return HeatSourceComp; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> BasinMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> EmberBedMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UStaticMeshComponent> FlameMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UPointLightComponent> FirePointLight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UUDSC_LevelHeatSourceComponent> HeatSourceComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UUDSC_WeatherSensorComponent> WeatherSensorComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UUDSC_LevelWeatherStatusComponent> WeatherStatusComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Components")
	TObjectPtr<UTextRenderComponent> BrazierStatusTextComp;

	UPROPERTY(ReplicatedUsing = OnRep_BrazierConfig, EditAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Brazier")
	bool bIsShelteredExhibit = false;

protected:
	UFUNCTION()
	void OnRep_BrazierConfig();

	UFUNCTION()
	void HandleHeatSourceStateChanged(bool bIsProducingHeat, bool bExtinguishedByRain, float HeatOutputMultiplier);

private:
	void RefreshFlameVisualsAndReadout();

	bool bCachedUseChinese = true;
	float SensorRefreshAccumulator = 0.0f;
	float FlameFlickerPhase = 0.0f;
};

