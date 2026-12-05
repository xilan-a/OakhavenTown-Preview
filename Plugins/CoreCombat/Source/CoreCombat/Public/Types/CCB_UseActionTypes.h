// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "CCB_UseActionTypes.generated.h"

/**
 * 使用动作目标类型
 */
UENUM(BlueprintType)
enum class ECCB_UseActionTargetType : uint8
{
	Self UMETA(DisplayName = "仅自身 (Self)"),
	OtherActor UMETA(DisplayName = "他人/目标对象 (Other Actor)"),
	GroundLocation UMETA(DisplayName = "地面/空间点 (Ground Location)")
};

/**
 * 使用动作打断规则 (WP5.7)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_UseActionInterruptRules
{
	GENERATED_BODY()

	/** 移动速度超过阈值时是否打断 (如奔跑/跳跃) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interrupt")
	bool bInterruptOnMovement = true;

	/** 触发移动打断的速度阈值 (cm/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interrupt", meta = (EditCondition = "bInterruptOnMovement"))
	float MaxAllowedMovementSpeed = 150.0f;

	/** 受到伤害时是否打断 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interrupt")
	bool bInterruptOnDamage = true;

	/** 受到伤害打断所需的单次最低伤害量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interrupt", meta = (EditCondition = "bInterruptOnDamage"))
	float MinDamageToInterrupt = 1.0f;

	/** 切换武器时是否打断 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interrupt")
	bool bInterruptOnWeaponSwitch = true;

	/** 按下开火扳机时是否打断 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interrupt")
	bool bInterruptOnFire = true;
};

/**
 * 使用动作数据配置 (绷带/医疗包/护甲板/除颤器/测距仪等)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_UseActionDefinition
{
	GENERATED_BODY()

	/** 动作类型标识 (必须带 Action.Use 类别约束) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Identity", meta = (Categories = "Action.Use"))
	FGameplayTag ActionTag;

	/** 动作总时长 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timing")
	float DurationSeconds = 3.0f;

	/** 提交生效时间比例 (0.0 ~ 1.0，到达此进度时扣减消耗并生效) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timing")
	float CommitPointRatio = 0.85f;

	/** 允许的目标类型 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Targeting")
	ECCB_UseActionTargetType TargetType = ECCB_UseActionTargetType::Self;

	/** 打断规则 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rules")
	FCCB_UseActionInterruptRules InterruptRules;

	/** 若在提交点前被取消，是否返还消耗 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Economy")
	bool bRefundOnEarlyCancel = true;

	/** 消耗品数量/费用 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Economy")
	int32 ResourceCost = 1;
};

/**
 * 使用动作运行时追踪状态
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_UseActionState
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State")
	bool bIsActive = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State")
	float ElapsedTime = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State")
	bool bCommitted = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State")
	bool bCompleted = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "State")
	bool bInterrupted = false;
};
