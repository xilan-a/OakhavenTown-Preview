// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "UDSC_WeatherSensorComponent.generated.h"

class UCameraComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

/**
 * 冷热状态机枚举 (EUDSC_ThermalState)。
 * 由 UUDSC_WeatherSensorComponent 根据体感温度与热压迫 (ThermalStress) 迟滞阈值推导。
 */
UENUM(BlueprintType)
enum class EUDSC_ThermalState : uint8
{
	Comfortable UMETA(DisplayName="舒适"),
	Cold        UMETA(DisplayName="寒冷预警"),
	Hypothermia UMETA(DisplayName="失温"),
	Hot         UMETA(DisplayName="高温预警"),
	Heatstroke  UMETA(DisplayName="中暑")
};

/**
 * 体感温度与热压迫完整快照 (FUDSC_ThermalSnapshot)。
 * 支持服务端权威评估并按 COND_OwnerOnly 复制给拥有者客户端。
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_ThermalSnapshot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UDSC|Thermal", meta=(Units="Celsius"))
	float AmbientTemperatureCelsius = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UDSC|Thermal", meta=(ClampMin="0.0", Units="Celsius"))
	float LocalHeatDeltaCelsius = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UDSC|Thermal", meta=(Units="Celsius"))
	float EffectiveTemperatureCelsius = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UDSC|Thermal", meta=(ClampMin="0.0", ClampMax="1.0"))
	float Wetness = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UDSC|Thermal", meta=(ClampMin="0.0", ClampMax="1.0"))
	float WindExposure = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UDSC|Thermal", meta=(ClampMin="0.0", ClampMax="1.0"))
	float ColdProtection = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UDSC|Thermal", meta=(ClampMin="0.0", ClampMax="1.0"))
	float HeatProtection = 0.0f;

	/** Negative values represent cold stress [-1, 0]; positive values represent heat stress [0, 1]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UDSC|Thermal", meta=(ClampMin="-1.0", ClampMax="1.0"))
	float ThermalStress = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UDSC|Thermal")
	EUDSC_ThermalState State = EUDSC_ThermalState::Comfortable;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FUDSC_OnThermalSnapshotUpdated,
	const FUDSC_ThermalSnapshot&,
	NewSnapshot);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FUDSC_OnThermalStateChanged,
	EUDSC_ThermalState,
	OldState,
	EUDSC_ThermalState,
	NewState);

/**
 * Local weather sample representing atmospheric conditions at an actor's world location.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_LocalWeatherSample
{
	GENERATED_BODY()

	/** Ambient or local temperature in degrees Celsius (default: 20.0 C). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Weather", meta=(Units="Celsius"))
	float TemperatureCelsius = 20.0f;

	/** Surface/character wetness level [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Weather", meta=(ClampMin=0.0, ClampMax=1.0))
	float Wetness = 0.0f;

	/** Direct rain impact intensity [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Weather", meta=(ClampMin=0.0, ClampMax=1.0))
	float DirectRainHit = 0.0f;

	/** Direct snow impact intensity [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Weather", meta=(ClampMin=0.0, ClampMax=1.0))
	float DirectSnowHit = 0.0f;

	/** Local wind exposure factor [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Weather", meta=(ClampMin=0.0, ClampMax=1.0))
	float WindExposure = 0.0f;

	/** Interior occlusion factor [0.0, 1.0] (0.0 = full outdoor, 1.0 = fully sheltered/indoor). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Weather", meta=(ClampMin=0.0, ClampMax=1.0))
	float InteriorAlpha = 0.0f;

	/** True if sample was obtained from an active UDW sensor target or subsystem; false if fallback defaults were used. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSC|Weather")
	bool bValid = false;

	/** World timestamp when sample was gathered. */
	UPROPERTY(BlueprintReadOnly, Category="UDSC|Weather")
	double SampleTimestamp = -1.0;
};

/**
 * Universal weather sensor & environmental thermodynamics component.
 * Mountable on characters (e.g. AC_PlayerCharacter), heat sources, crops, outdoor drying racks, etc.
 *
 * Key Capabilities:
 * - Discovers or creates UDW Actor_Weather_Status components via O(1) reflection cache.
 * - Provides zero-crash safe fallback defaults when UDS/UDW is uninitialized or absent.
 * - Throttles high-frequency queries using configurable intervals.
 * - Computes effective temperature (ambient + UUDSC_HeatSourceSubsystem - wetness/wind penalties),
 *   thermal stress [-1, 1], and hysteresis thermal state machine (Comfortable / Cold / Hypothermia / Hot / Heatstroke).
 * - Drives local player screen frost and heat distortion camera feedback and broadcasts OnThermalSnapshotUpdated / OnThermalStateChanged.
 */
UCLASS(ClassGroup=(UDSController), BlueprintType, Blueprintable, meta=(BlueprintSpawnableComponent))
class UDSCONTROLLER_API UUDSC_WeatherSensorComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UUDSC_WeatherSensorComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/**
	 * Samples weather conditions at this actor's position.
	 * Returns cached sample if called within SampleThrottleInterval, avoiding redundant reflection overhead.
	 *
	 * @param OutSample Output sample structure.
	 * @param bForceRefresh If true, bypasses throttle cache and queries sensor target immediately.
	 * @return True if sample was obtained from active sensor target; false if fallback defaults were used.
	 */
	UFUNCTION(BlueprintCallable, Category="UDSController|Sensor")
	bool SampleLocalWeather(FUDSC_LocalWeatherSample& OutSample, bool bForceRefresh = false);

	/**
	 * Samples weather conditions at an explicit world location (e.g. an offset heat source component).
	 * Bypasses owner-origin roof trace and UDW query location while respecting mock mode.
	 */
	UFUNCTION(BlueprintCallable, Category="UDSController|Sensor")
	bool SampleLocalWeatherAtLocation(const FVector& WorldLocation, FUDSC_LocalWeatherSample& OutSample, bool bForceRefresh = false);

	/**
	 * Configures screen thermal feedback (frost and heat distortion) for local player viewport.
	 * Safely ignored if owner is not a locally controlled pawn or on dedicated server.
	 *
	 * @param FrostAlpha Cold screen frost intensity [0.0, 1.0].
	 * @param HeatDistortionAlpha Heat shimmer intensity [0.0, 1.0].
	 */
	UFUNCTION(BlueprintCallable, Category="UDSController|Sensor")
	void SetLocalScreenThermalFeedback(float FrostAlpha, float HeatDistortionAlpha);

	/** Clears local screen frost and heat distortion camera feedback to 0.0. */
	UFUNCTION(BlueprintCallable, Category="UDSController|Sensor")
	void ClearLocalScreenThermalFeedback();

	/** Returns the current local screen frost intensity [0.0, 1.0]. */
	UFUNCTION(BlueprintPure, Category="UDSController|Camera")
	float GetCurrentFrostAlpha() const { return CurrentFrostAlpha; }

	/** Returns the current local screen heat distortion intensity [0.0, 1.0]. */
	UFUNCTION(BlueprintPure, Category="UDSController|Camera")
	float GetCurrentHeatDistortionAlpha() const { return CurrentHeatDistortionAlpha; }

	/** Returns the active local thermal post-process dynamic material instance, if created. */
	UFUNCTION(BlueprintPure, Category="UDSController|Camera")
	UMaterialInstanceDynamic* GetThermalPostProcessMID() const { return ThermalPostProcessMID; }

	/** Resolves or creates the UDW Actor_Weather_Status component on Owner. */
	UFUNCTION(BlueprintCallable, Category="UDSController|Sensor")
	UActorComponent* ResolveSensorTarget();

	/** Ensures a local UDW Actor_Weather_Status component is attached on Owner (Server or Client) when UDW exists. */
	UFUNCTION(BlueprintCallable, Category="UDSController|Sensor")
	UActorComponent* EnsureUDWStatusComponent();

	/** Manually assigns a sensor target component (useful for mocks and custom tests). */
	UFUNCTION(BlueprintCallable, Category="UDSController|Sensor")
	void SetSensorTarget(UActorComponent* InTargetComponent);

	/** Injects mock sample mode for deterministic testing. */
	UFUNCTION(BlueprintCallable, Category="UDSController|Sensor")
	void SetMockMode(bool bEnabled, const FUDSC_LocalWeatherSample& InMockSample = FUDSC_LocalWeatherSample());

	/** Returns the most recently gathered sample. */
	UFUNCTION(BlueprintPure, Category="UDSController|Sensor")
	const FUDSC_LocalWeatherSample& GetLastSample() const { return CachedSample; }

	/** Returns true if sensor target is resolved and active. */
	UFUNCTION(BlueprintPure, Category="UDSController|Sensor")
	bool HasValidSensorTarget() const;

	/** Updates query throttle interval in seconds. */
	UFUNCTION(BlueprintCallable, Category="UDSController|Sensor")
	void SetSampleThrottleInterval(float NewInterval) { SampleThrottleInterval = FMath::Max(0.0f, NewInterval); }

	/** Updates fallback temperature in Celsius. */
	UFUNCTION(BlueprintCallable, Category="UDSController|Sensor")
	void SetFallbackTemperature(float NewTemp) { FallbackSample.TemperatureCelsius = NewTemp; }

	// ============================================================================
	// Thermal Evaluation & State Machine API (Zero GAS Dependency)
	// ============================================================================

	/** Enables or disables periodic thermal evaluation on authority. */
	UFUNCTION(BlueprintCallable, Category="UDSController|Thermal")
	void SetThermalEvaluationEnabled(bool bEnabled);

	/** Returns current thermal snapshot. */
	UFUNCTION(BlueprintPure, Category="UDSController|Thermal")
	const FUDSC_ThermalSnapshot& GetThermalSnapshot() const { return ThermalSnapshot; }

	/** Returns current thermal state. */
	UFUNCTION(BlueprintPure, Category="UDSController|Thermal")
	EUDSC_ThermalState GetThermalState() const { return ThermalSnapshot.State; }

	/** Returns true when in Hypothermia or Heatstroke. */
	UFUNCTION(BlueprintPure, Category="UDSController|Thermal")
	bool IsSevereThermalState() const
	{
		return ThermalSnapshot.State == EUDSC_ThermalState::Hypothermia
			|| ThermalSnapshot.State == EUDSC_ThermalState::Heatstroke;
	}

	/** Future clothing/buff hook on authority. Values are clamped to [0, 1]. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSController|Thermal")
	void SetThermalProtection(float NewColdProtection, float NewHeatProtection);

	/** Authority debug override for ambient temperature. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSController|Thermal")
	void SetDebugAmbientTemperatureOverride(bool bEnabled, float TemperatureCelsius);

	/** Immediately evaluates thermal state once on authority. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSController|Thermal")
	void EvaluateThermalState();

	/** Pure model helper: computes effective felt temperature in Celsius. */
	UFUNCTION(BlueprintPure, Category="UDSController|Thermal")
	static float CalculateEffectiveTemperatureCelsius(
		float AmbientTemperatureCelsius,
		float Wetness,
		float WindExposure,
		float WetColdPenaltyCelsius,
		float WindColdPenaltyCelsius,
		float LocalHeatDeltaCelsius = 0.0f);

	/** Pure model helper: computes target thermal stress in [-1, 1]. */
	UFUNCTION(BlueprintPure, Category="UDSController|Thermal")
	static float CalculateThermalStressTarget(
		float EffectiveTemperatureCelsius,
		float ColdStressStartCelsius,
		float SevereColdCelsius,
		float HeatStressStartCelsius,
		float SevereHeatCelsius,
		float ColdProtection,
		float HeatProtection);

	/** Pure model helper: advances thermal stress toward target with build/recovery rates. */
	UFUNCTION(BlueprintPure, Category="UDSController|Thermal")
	static float AdvanceThermalStress(
		float CurrentStress,
		float TargetStress,
		float DeltaSeconds,
		float BuildSeconds,
		float RecoverySeconds);

	/** Pure model helper: computes normalized thermal severity in [0, 1] from effective temperature. */
	UFUNCTION(BlueprintPure, Category="UDSController|Thermal")
	static float CalculateThermalSeverity(
		float EffectiveTemperatureCelsius,
		float ColdStressStartCelsius,
		float SevereColdCelsius,
		float HeatStressStartCelsius,
		float SevereHeatCelsius);

	/** Optional native bridge hook (Step 1): sync raw wetness [0, 1] with external attribute system (e.g. GAS Humidity) and read back GE-adjusted wetness. */
	TFunction<void(float& /*InOutWetness*/)> OnSynchronizeWetness;

	/** Optional native bridge hook (Step 2): sync computed effective temperature (Celsius) with external attribute system (e.g. GAS Temperature) and read back GE-adjusted temperature. */
	TFunction<void(float& /*InOutEffectiveTemperatureCelsius*/)> OnSynchronizeEffectiveTemperature;

	/** Legacy combined native bridge hook (kept for backward compatibility; prefer OnSynchronizeWetness + OnSynchronizeEffectiveTemperature). */
	TFunction<void(float& /*InOutWetness*/, float& /*InOutEffectiveTemperatureCelsius*/)> OnSynchronizeThermalInputs;

	/** Broadcast whenever a thermal evaluation completes on authority or replicates to owning client. */
	UPROPERTY(BlueprintAssignable, Category="UDSController|Thermal")
	FUDSC_OnThermalSnapshotUpdated OnThermalSnapshotUpdated;

	/** Broadcast whenever the thermal state transitions (e.g. Comfortable -> Cold -> Hypothermia). */
	UPROPERTY(BlueprintAssignable, Category="UDSController|Thermal")
	FUDSC_OnThermalStateChanged OnThermalStateChanged;

public:
	/** If true, automatically resolves UDW Actor_Weather_Status on BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Sensor")
	bool bAutoDiscoverSensorTarget = true;

	/** If true, spawns a local non-replicated Actor_Weather_Status component on Owner (Server or Client) if missing when UDW exists. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Sensor")
	bool bAutoSpawnUDWStatusComponent = true;

	/** If true, runs periodic thermal evaluation timer on authority to update ThermalSnapshot and camera feedback. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Thermal")
	bool bEnableThermalEvaluation = false;

	/** Component class path to instantiate if bAutoSpawnUDWStatusComponent is enabled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Sensor", meta=(MetaClass="/Script/Engine.ActorComponent"))
	FSoftClassPath UDWActorWeatherStatusComponentClass = FSoftClassPath(
		TEXT("/Game/UltraDynamicSky/Blueprints/Weather_Effects/Actor_Weather_Status.Actor_Weather_Status_C"));

	/** Minimum duration (seconds) between reflection queries. Calls within this window return cached sample. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Sensor", meta=(ClampMin=0.0))
	float SampleThrottleInterval = 0.10f;

	/** Default sample returned when no active sensor target or UDW actor exists. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Sensor")
	FUDSC_LocalWeatherSample FallbackSample;

	/** Optional custom post-process material for screen thermal feedback. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Camera")
	TSoftObjectPtr<UMaterialInterface> ScreenThermalMaterial;

protected:
	bool QuerySensorTargetProperties(UActorComponent* Target, FUDSC_LocalWeatherSample& OutSample, const FVector* LocationOverride = nullptr);
	bool QueryUDWGlobalWeather(FUDSC_LocalWeatherSample& OutSample, const FVector* LocationOverride = nullptr);
	bool EvaluateOverheadShelter(FUDSC_LocalWeatherSample& InOutSample, bool bHasPropertyEnclosure = false, float PropertyInteriorAlpha = 0.0f, const FVector* LocationOverride = nullptr) const;
	bool SynthesizeWeatherFromTimeComponent(FUDSC_LocalWeatherSample& OutSample, const FVector* LocationOverride = nullptr) const;
	AActor* ResolveUDWActor() const;

	bool EnsureThermalPostProcessMID();
	void DetachThermalPostProcessMID();
	void StartThermalEvaluationTimer();
	void StopThermalEvaluationTimer();
	void UpdateThermalStateFromStress(const FUDSC_ThermalSnapshot& PreviousSnapshot);
	void ApplyThermalSnapshotCameraFeedback();

	UFUNCTION()
	void OnRep_ThermalSnapshot(FUDSC_ThermalSnapshot PreviousSnapshot);

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, ReplicatedUsing=OnRep_ThermalSnapshot, Category="UDSController|Thermal")
	FUDSC_ThermalSnapshot ThermalSnapshot;

private:
	UPROPERTY(Transient)
	mutable TWeakObjectPtr<UActorComponent> CachedUDWStatusComponent;

	UPROPERTY(Transient)
	mutable TWeakObjectPtr<AActor> CachedUDWActor;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ThermalPostProcessMID;

	UPROPERTY(Transient)
	TWeakObjectPtr<UCameraComponent> BoundCameraComponent;

	UPROPERTY(Transient)
	FUDSC_LocalWeatherSample CachedSample;

	FTimerHandle ThermalEvaluationTimerHandle;

	double LastSampleTimestamp = -1000.0;
	double LastThermalEvaluationWorldSeconds = -1.0;
	bool bHasEvaluatedThermalState = false;
	FUDSC_ThermalSnapshot LastNetSyncedSnapshot;
	bool bHasNetSyncedSnapshot = false;
	float CurrentFrostAlpha = 0.0f;
	float CurrentHeatDistortionAlpha = 0.0f;

	bool bMockMode = false;
	FUDSC_LocalWeatherSample MockSampleData;

	bool bDebugAmbientTemperatureOverride = false;
	float DebugAmbientTemperatureCelsius = 20.0f;
};
