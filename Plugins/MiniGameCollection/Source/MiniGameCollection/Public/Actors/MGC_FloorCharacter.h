// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "MGC_FloorCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UInputAction;
class UInputMappingContext;
struct FInputActionValue;

/**
 * 《地板消失》角色：常规 Character 行走/跳跃，参数从竞技场配置读取
 * （MoveSpeed/JumpHeight/AirControl）。落板判定与淘汰由服务器完成。
 *
 * 输入与相机内建（代码构建 EnhancedInput 上下文，斜俯视跟随相机），
 * 不依赖项目侧任何 Input/蓝图资产。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_FloorCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AMGC_FloorCharacter();

	virtual void BeginPlay() override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void OnRep_PlayerState() override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void UnPossessed() override;

	/** 按配置应用移动参数（服务器与客户端各自的 BeginPlay 都会调用） */
	void ApplyMovementConfig();

protected:
	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void HandleJumpStarted();
	void RefreshSeatTint();

	/** 占位躯干与头部网格（按座位号染色，无需外部骨骼网格即可清晰辨识所有玩家） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Floor")
	TObjectPtr<UStaticMeshComponent> BodyVisual;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Floor")
	TObjectPtr<UStaticMeshComponent> HeadVisual;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BodyMID;

	/** 斜俯视跟随相机（支持鼠标自由环视场地） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Floor")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Floor")
	TObjectPtr<UCameraComponent> FollowCamera;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> InputContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Move;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Jump;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> IA_Look;
};
