// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "UDSC_HeatSourceComponent.generated.h"

class UUDSC_WeatherSensorComponent;

/**
 * Atomic replicated runtime state for UUDSC_HeatSourceComponent.
 * Consolidates enabled flag, rain-extinguished latch, and heat output percentage
 * into a single replicated struct so clients receive one coherent OnRep notification.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_HeatSourceNetState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UDSController|Temperature")
	bool bRequestedEnabled = true;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="UDSController|Temperature")
	bool bExtinguishedByRain = false;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="UDSController|Temperature")
	uint8 OutputPercent = 100;

	bool operator==(const FUDSC_HeatSourceNetState& Other) const
	{
		return bRequestedEnabled == Other.bRequestedEnabled
			&& bExtinguishedByRain == Other.bExtinguishedByRain
			&& OutputPercent == Other.OutputPercent;
	}

	bool operator!=(const FUDSC_HeatSourceNetState& Other) const
	{
		return !(*this == Other);
	}
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FUDSC_OnHeatSourceStateChanged,
	bool,
	bProducingHeat,
	bool,
	bExtinguishedByRain,
	float,
	HeatOutputMultiplier);

/**
 * 局部空间热源组件 (UUDSC_HeatSourceComponent)。
 * 挂载于火把、篝火、炉灶等 Actor 上，向 UUDSC_HeatSourceSubsystem 提供带距离衰减的升温增量，
 * 并通过 UUDSC_WeatherSensorComponent 采样局部淋雨强度以驱动热输出衰减与持续淋雨熄灭。
 */
UCLASS(ClassGroup=(UDSController), BlueprintType, Blueprintable, meta=(BlueprintSpawnableComponent))
class UDSCONTROLLER_API UUDSC_HeatSourceComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UUDSC_HeatSourceComponent();

	virtual void PostInitProperties() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSController|Temperature")
	void SetHeatSourceEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category="UDSController|Temperature")
	bool IsHeatSourceEnabled() const { return NetState.bRequestedEnabled && !NetState.bExtinguishedByRain; }

	UFUNCTION(BlueprintPure, Category="UDSController|Temperature")
	bool IsProducingHeat() const
	{
		return IsHeatSourceEnabled()
			&& PeakTemperatureDeltaCelsius > 0.0f
			&& EffectiveRadiusCm > 0.0f
			&& GetHeatOutputMultiplier() > KINDA_SMALL_NUMBER;
	}

	UFUNCTION(BlueprintPure, Category="UDSController|Temperature")
	bool IsExtinguishedByRain() const { return NetState.bExtinguishedByRain; }

	UFUNCTION(BlueprintPure, Category="UDSController|Temperature")
	float GetHeatOutputMultiplier() const
	{
		return FMath::Clamp(static_cast<float>(NetState.OutputPercent) / 100.0f, 0.0f, 1.0f);
	}

	UFUNCTION(BlueprintPure, Category="UDSController|Temperature")
	const FUDSC_HeatSourceNetState& GetNetState() const { return NetState; }

	UFUNCTION(BlueprintPure, Category="UDSController|Temperature")
	float GetTemperatureDeltaAtLocation(const FVector& SampleLocation) const;

	UFUNCTION(BlueprintPure, Category="UDSController|Temperature")
	static float CalculateTemperatureDeltaCelsius(
		float PeakTemperatureDeltaCelsius,
		float RadiusCm,
		float FalloffExponent,
		float DistanceCm);

	UFUNCTION(BlueprintPure, Category="UDSController|Temperature")
	static float CalculateRainHeatOutputMultiplier(
		float NormalizedRainExposure,
		float MaxHeatSuppression);

	UFUNCTION(BlueprintPure, Category="UDSController|Temperature")
	static float AdvanceRainExtinguishProgress(
		float CurrentProgress,
		float NormalizedRainExposure,
		float DeltaSeconds,
		float ExtinguishExposureThreshold,
		float SecondsToExtinguishAtFullRain,
		float RecoverySeconds);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="UDSController|Temperature")
	void ApplyRainExposure(float NormalizedRainExposure, float DeltaSeconds);

	UPROPERTY(BlueprintAssignable, Category="UDSController|Temperature")
	FUDSC_OnHeatSourceStateChanged OnHeatSourceStateChanged;

protected:
	/** Initial/default requested enabled state (non-replicated config; runtime state replicates atomically via NetState). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UDSController|Temperature")
	bool bHeatSourceRequestedEnabled = true;

	/** Consolidated replicated runtime state (enabled, rain extinguished, output percent). */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, ReplicatedUsing=OnRep_HeatSourceState, Category="UDSController|Temperature")
	FUDSC_HeatSourceNetState NetState;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Temperature", meta=(ClampMin="0.0", Units="Celsius"))
	float PeakTemperatureDeltaCelsius = 6.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Temperature", meta=(ClampMin="1.0", Units="cm"))
	float EffectiveRadiusCm = 450.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Temperature", meta=(ClampMin="0.1", ClampMax="8.0"))
	float DistanceFalloffExponent = 1.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Temperature|Rain")
	bool bAffectedByRain = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Temperature|Rain", meta=(EditCondition="bAffectedByRain"))
	bool bCanBeExtinguishedByRain = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Temperature|Rain", meta=(EditCondition="bAffectedByRain", ClampMin="0.0", ClampMax="1.0"))
	float MaxRainHeatSuppression = 0.70f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Temperature|Rain", meta=(EditCondition="bAffectedByRain && bCanBeExtinguishedByRain", ClampMin="0.0", ClampMax="1.0"))
	float RainExtinguishExposureThreshold = 0.65f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Temperature|Rain", meta=(EditCondition="bAffectedByRain && bCanBeExtinguishedByRain", ClampMin="0.1", Units="s"))
	float SecondsToExtinguishAtFullRain = 8.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Temperature|Rain", meta=(EditCondition="bAffectedByRain && bCanBeExtinguishedByRain", ClampMin="0.1", Units="s"))
	float RainExtinguishRecoverySeconds = 5.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="UDSController|Temperature|Rain", meta=(EditCondition="bAffectedByRain", ClampMin="0.25", Units="s"))
	float RainEvaluationPeriodSeconds = 1.0f;

private:
	void EvaluateRainExposure();
	UUDSC_WeatherSensorComponent* ResolveWeatherSensor();
	void RefreshActiveState();
	void SetHeatOutputMultiplier(float NewMultiplier);
	void BroadcastStateChanged();
	void StartRainEvaluation();
	void StopRainEvaluation();

	UFUNCTION()
	void OnRep_HeatSourceState();

	FTimerHandle RainEvaluationTimerHandle;
	TWeakObjectPtr<UUDSC_WeatherSensorComponent> WeatherSensor;
	float RainExtinguishProgress = 0.0f;
};
