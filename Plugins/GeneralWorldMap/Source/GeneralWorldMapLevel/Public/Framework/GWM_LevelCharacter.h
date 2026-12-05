// Copyright @Xilan. Showcase Level & QA Testbed Character.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GWM_LevelCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UGWM_MapPlayerProxyComponent;

/**
 * 演示关卡专属自包含可操控角色。
 * 内置第三人称弹簧臂、相机、移动与跳跃输入响应、以及地图玩家代理组件。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AGWM_LevelCharacter(const FObjectInitializer& ObjectInitializer);

	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;
	virtual void BeginPlay() override;
	virtual void NotifyControllerChanged() override;

	UGWM_MapPlayerProxyComponent* GetPlayerProxyComponent() const { return PlayerProxyComponent; }

	/** 冲刺加速与减速 */
	void StartSprint();
	void StopSprint();

	/** 设置玩家移动速度倍率（支持控制中心实时滑块调节） */
	UFUNCTION(BlueprintCallable, Category = "Movement")
	void SetMovementSpeedMultiplier(float InMultiplier);

	UFUNCTION(BlueprintPure, Category = "Movement")
	float GetMovementSpeedMultiplier() const { return MovementSpeedMultiplier; }

	UFUNCTION(BlueprintPure, Category = "Movement")
	float GetEffectiveNormalWalkSpeed() const { return NormalWalkSpeed * MovementSpeedMultiplier; }

	UFUNCTION(BlueprintPure, Category = "Movement")
	float GetEffectiveSprintWalkSpeed() const { return SprintWalkSpeed * MovementSpeedMultiplier; }

	/** 多人联机：服务端权威同步冲刺状态，由服务端计算有效移动速度 */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SetSprintState(bool bInSprinting);

	/** 多人联机：服务端权威同步演示移动速度倍率（非 Shipping 调试） */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SetMovementSpeedMultiplier(float InMultiplier);

	/** 多人联机：服务端权威同步最大移动速度（含有限值与合法区间校验，Shipping 下严格限幅至合法常规/冲刺区间） */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SetMaxWalkSpeed(float NewSpeed);

#if WITH_DEV_AUTOMATION_TESTS
	friend class FGWM_LevelCharacterLocomotionTest;
#endif

protected:
	/** 根据当前本地控制归属刷新地图代理 POI 类型（Player vs OtherPlayer） */
	void UpdatePlayerProxyPOIType();

	/** 根据当前冲刺状态与倍率刷新 CharacterMovement 最大速度 */
	void ApplyEffectiveWalkSpeed();

	/** 前后移动轴输入回调 */
	void MoveForwardAxis(float Value);

	/** 左右移动轴输入回调 */
	void MoveRightAxis(float Value);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visual")
	TObjectPtr<UStaticMeshComponent> BodyMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Visual")
	TObjectPtr<UStaticMeshComponent> NoseMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapSystem")
	TObjectPtr<UGWM_MapPlayerProxyComponent> PlayerProxyComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float NormalWalkSpeed = 1200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float SprintWalkSpeed = 2800.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float MovementSpeedMultiplier = 1.0f;

	bool bIsSprinting = false;
};
