// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "GameFramework/Actor.h"
#include "Camera/IHB_CameraProvider.h"
#include "Camera/PlayerCameraManager.h"
#include "HB_BuildCameraActor.generated.h"

class UCameraComponent;
class USceneComponent;
class USpringArmComponent;

/**
 * 用作建造会话期间的基础相机。挂载 SpringArm + UCameraComponent。
 * 纯 Core 实现，零依赖外部 GameplayCameras 插件。
 */
UCLASS(BlueprintType, Blueprintable, NotPlaceable, meta=(DisplayName="HB Build Camera Actor"))
class HOMELANDBUILDER_API AHB_BuildCameraActor : public AActor, public IHB_CameraProvider
{
	GENERATED_BODY()

public:
	AHB_BuildCameraActor();

	//~ Begin IHB_CameraProvider
	virtual void ApplyCameraDefaults(float InArmLength, float InPitchDegrees) override { ApplyDefaults(InArmLength, InPitchDegrees); }
	virtual void SetPivotLocation(const FVector& InWorldLocation) override;
	virtual void SetPivotYaw(float InYawDegrees) override;
	virtual void SetArmLength(float InArmLength) override;
	virtual FVector GetPivotLocation() const override;
	virtual float GetPivotYaw() const override;
	virtual float GetArmLength() const override;
	//~ End IHB_CameraProvider

	/** 激活该相机会话（纯 Core 基础实现调用带可选混合参数的 SetViewTarget；Bridge 子类可接驳 GameplayCameras 栈）。 */
	virtual void ActivateForPlayer(APlayerController* PC, float BlendTime = 0.0f, EViewTargetBlendFunction BlendFunction = VTBlend_Cubic);

	/** 结束该相机会话时的清理。 */
	virtual void DeactivateForPlayer(APlayerController* PC);

	/** Subsystem 在进入会话前调用，传入由 Settings 解析出的默认参数；之后由 Subsystem 直接驱动。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Camera")
	void ApplyDefaults(float InArmLength, float InPitchDegrees);

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Camera")
	USpringArmComponent* GetSpringArm() const { return SpringArm; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Camera")
	UCameraComponent* GetCameraComponent() const { return CameraComponent; }

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Camera")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Camera")
	TObjectPtr<USpringArmComponent> SpringArm;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Camera")
	TObjectPtr<UCameraComponent> CameraComponent;
};
