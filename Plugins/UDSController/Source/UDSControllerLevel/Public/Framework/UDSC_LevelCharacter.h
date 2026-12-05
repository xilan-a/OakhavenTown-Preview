// Copyright (c) 2026 Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Components/UDSC_WeatherSensorComponent.h"
#include "GameFramework/Character.h"
#include "UDSC_LevelCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UTextRenderComponent;

/**
 * Pure-C++ reflection target component named "Actor_Weather_Status" attached to AUDSC_LevelCharacter.
 * Exposes the exact reflected properties queried by UUDSC_WeatherSensorComponent (TemperatureC, Wet,
 * HitByRain, Wind, PlayerOcclusion) and updates them from overhead shelter raycasts + active weather.
 */
UCLASS(ClassGroup = (UDSCLevel))
class UDSCONTROLLERLEVEL_API UUDSC_LevelWeatherStatusComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UUDSC_LevelWeatherStatusComponent()
	{
		bAutoActivate = true;
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|WeatherStatus", meta = (DisplayName = "Temperature C"))
	float TemperatureC = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|WeatherStatus", meta = (DisplayName = "Wet"))
	float Wet = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|WeatherStatus", meta = (DisplayName = "Hit by Rain"))
	float HitByRain = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|WeatherStatus", meta = (DisplayName = "Wind"))
	float Wind = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UDSC|WeatherStatus", meta = (DisplayName = "Player Occlusion"))
	float PlayerOcclusion = 0.0f;
};

/**
 * Self-contained 3rd-person showcase Character for UDSCLevel.
 * Hosts a local UUDSC_WeatherSensorComponent and UUDSC_LevelWeatherStatusComponent ("Actor_Weather_Status")
 * to test overhead shelter detection, rain/wind exposure, and thermal screen feedback in real time.
 */
UCLASS()
class UDSCONTROLLERLEVEL_API AUDSC_LevelCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AUDSC_LevelCharacter();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

	UUDSC_WeatherSensorComponent* GetWeatherSensorComponent() const { return WeatherSensorComponent; }
	UUDSC_LevelWeatherStatusComponent* GetWeatherStatusComponent() const { return WeatherStatusComponent; }

	/** Performs overhead shelter raycast + pavilion bounds check and syncs live weather into Actor_Weather_Status. */
	void UpdateLiveWeatherSensorStatus();

	/** Applies manual screen frost/heat feedback that persists across automatic 1Hz thermal evaluations. */
	void SetManualScreenThermalFeedback(float FrostAlpha, float HeatAlpha);

	/** Clears manual screen frost/heat feedback and restores automatic thermal camera feedback. */
	void ClearManualScreenThermalFeedback();

	/** Resets sprint walk speed back to default walking speed (called on modal open / sleep lock). */
	void ResetSprintSpeed();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Weather")
	TObjectPtr<UUDSC_WeatherSensorComponent> WeatherSensorComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|Weather")
	TObjectPtr<UUDSC_LevelWeatherStatusComponent> WeatherStatusComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "UDSCLevel|UI")
	TObjectPtr<UTextRenderComponent> OverheadSensorTextComp;

	UPROPERTY(BlueprintReadWrite, Category = "UDSCLevel|Weather")
	bool bMockSensorActive = false;

	UPROPERTY(BlueprintReadWrite, Category = "UDSCLevel|Weather")
	float ThermalFrostAlpha = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category = "UDSCLevel|Weather")
	float ThermalHeatAlpha = 0.0f;

protected:
	void MoveForward(float Value);
	void MoveRight(float Value);
	void Turn(float Value);
	void LookUp(float Value);
	void HandleJumpPressed();
	void StartSprint();
	void StopSprint();
	bool IsModalOrSleepBlockingMovement() const;
	bool IsModalBlockingInput() const;

	UFUNCTION()
	void HandleThermalSnapshotUpdated(const FUDSC_ThermalSnapshot& NewSnapshot);

	UFUNCTION(Server, Reliable)
	void Server_SetMaxWalkSpeed(float NewSpeed);

private:
	float LabelUpdateTimer = 0.0f;
	bool bManualThermalFeedbackOverride = false;
};

