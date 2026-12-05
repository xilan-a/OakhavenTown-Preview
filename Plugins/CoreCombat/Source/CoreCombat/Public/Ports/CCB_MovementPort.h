// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "GameplayTagContainer.h"
#include "CCB_MovementPort.generated.h"

/**
 * 端口 F-1: 移动事实快照（纯数据）
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MovementFacts
{
	GENERATED_BODY()

	/** 空间速度矢量 (cm/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	FVector Velocity = FVector::ZeroVector;

	/** 平面地面速度 (cm/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	float GroundSpeed = 0.0f;

	/** 是否着地处于地面行走模式 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	bool bIsOnGround = true;

	/** 是否处于蹲伏姿态 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	bool bIsCrouching = false;

	/** 是否处于滑行状态 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	bool bIsSliding = false;

	/** 是否处于已确认的冲刺状态 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	bool bIsSprinting = false;

	/** 是否处于翻越/攀爬状态 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	bool bIsVaulting = false;

	/** 距上次落地的时间差 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	float TimeSinceLastLanded = 0.0f;

	/** 最近一次落地的垂直冲击速度 (cm/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	float LastLandingImpactSpeed = 0.0f;

	/** 移动后端仿真帧号 (用于重模拟幂等性去重 R16) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	int64 SimFrame = 0;
};

/**
 * 端口 F-2: 战斗对移动层的调控档案（纯数据）
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MovementCombatProfile
{
	GENERATED_BODY()

	/** 腰射移动速度倍率 [0.0, 2.0] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	float HipfireSpeedMult = 1.0f;

	/** 开镜瞄准 (ADS) 移动速度倍率 [0.0, 1.0] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	float AdsSpeedMult = 0.5f;

	/** 冲刺移动速度倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	float SprintSpeedMult = 1.4f;

	/** 是否授予冲刺许可 (开火或换弹时可被撤销) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	bool bAllowSprint = true;

	/** 是否允许跳跃 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	bool bAllowJump = true;

	/** 是否允许蹲伏 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	bool bAllowCrouch = true;

	/** 是否允许滑行 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	bool bAllowSlide = true;

	/** 转向速率限制系数 [0.1, 1.0] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	float TurnRateMult = 1.0f;

	/** 硬限速上限 (cm/s, 0 表示无限制，用于架枪或重伤) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	float MaxSpeedCap = 0.0f;

	/** 强制姿态掩码 (例如 1=强制爬行倒地) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	int32 ForceStanceMask = 0;
};

/**
 * 移动瞬时/持续效果类型
 */
UENUM(BlueprintType)
enum class ECCB_MovementEffectType : uint8
{
	Knockback UMETA(DisplayName = "Knockback"),
	Lunge     UMETA(DisplayName = "Lunge"),
	SlowZone  UMETA(DisplayName = "Slow Zone"),
	Root      UMETA(DisplayName = "Root")
};

/**
 * 端口 F-2: 移动效果请求（击退、近战前冲、减速与定身）
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MovementEffectRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	ECCB_MovementEffectType Type = ECCB_MovementEffectType::Knockback;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	FVector Direction = FVector::ForwardVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	float Strength = 500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	float Duration = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	int32 Priority = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement", meta = (Categories = "CCB.Effect"))
	FGameplayTag SourceTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Movement")
	int64 EffectId = 0;
};

// ============================================================================
// UInterface 声明
// ============================================================================

UINTERFACE(MinimalAPI, BlueprintType, meta=(CannotImplementInterfaceInBlueprint))
class UCCB_MovementFactsInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * 端口 F-1 接口：移动事实观察者（移动层 → CCB 战斗系统）
 */
class CORECOMBAT_API ICCB_MovementFactsInterface
{
	GENERATED_BODY()

public:
	/** 获取当前最新移动物理事实 */
	virtual FCCB_MovementFacts GetFacts() const = 0;

	/** 获取指定服务器历史时刻的事实（用于回溯射击散布惩罚插值） */
	virtual FCCB_MovementFacts GetFactsAtTime(float ServerTimeMs) const = 0;

	/** 当前是否正在回滚重模拟中 (R16 表现抑制) */
	virtual bool IsResimulating() const = 0;
};

UINTERFACE(MinimalAPI, BlueprintType, meta=(CannotImplementInterfaceInBlueprint))
class UCCB_MovementActuatorInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * 端口 F-2 接口：移动动作执行器（CCB 战斗系统 → 移动层）
 */
class CORECOMBAT_API ICCB_MovementActuatorInterface
{
	GENERATED_BODY()

public:
	/** 下发战斗移动控制档案 */
	virtual bool ApplyCombatProfile(const FCCB_MovementCombatProfile& Profile, int32 Revision) = 0;

	/** 请求位移效果（击退、近战突进、减速区），返回分配的 EffectId */
	virtual int64 RequestMovementEffect(const FCCB_MovementEffectRequest& Request) = 0;

	/** 提前取消指定位移效果 */
	virtual void CancelMovementEffect(int64 EffectId) = 0;
};

/**
 * 端口 F 纯函数计算库 (R10 纯逻辑)
 */
class CORECOMBAT_API FCCB_MovementPortLibrary
{
public:
	/**
	 * 纯函数：根据当前武器负重惩罚、开镜瞄准进度、射击动作状态与冲刺意图解算战斗移动档案
	 */
	static FCCB_MovementCombatProfile ComputeMovementProfile(
		float WeaponWeightPenalty,
		float AdsBlendAlpha,
		bool bIsFiring,
		bool bWantsSprint);
};
