// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CCB_WeaponMechanicsSolvers.generated.h"

/**
 * 武器过热与冷却配置 (转管机枪/能量武器)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_WeaponHeatConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Heat")
	float HeatPerShot = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Heat")
	float CoolingRatePerSecond = 0.20f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Heat")
	float OverheatThreshold = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Heat")
	float OverheatLockoutDurationSeconds = 2.5f;
};

/**
 * 武器过热运行时状态
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_WeaponHeatState
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Heat")
	float CurrentHeat = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Heat")
	bool bIsOverheated = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Heat")
	float LockoutRemainingSeconds = 0.0f;
};

/**
 * 屏息瞄准配置与状态 (狙击步枪)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_BreathConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Breath")
	float MaxBreathDurationSeconds = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Breath")
	float BreathRegenRate = 0.5f; // 每秒恢复的秒数

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Breath")
	float AimSwayReductionMultiplier = 0.15f; // 晃动削减至 15%
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_BreathState
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Breath")
	float BreathRemainingSeconds = 4.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Breath")
	bool bIsHoldingBreath = false;
};

/**
 * 武器批次 B/C 机制解算器集合 (WP5.5)
 */
UCLASS()
class CORECOMBAT_API UCCB_WeaponMechanicsSolvers : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 单步步进武器热量与过热锁定状态
	 * @return 当前是否允许正常开火 (过热锁定时返回 false)
	 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Mechanics|Heat")
	static bool StepHeat(
		UPARAM(ref) FCCB_WeaponHeatState& InOutState,
		const FCCB_WeaponHeatConfig& Config,
		bool bFiredThisStep,
		float DeltaTime);

	/**
	 * 屏息时长与瞄准稳定性步进
	 * @param InOutBreathRemaining 当前剩余屏息时长 (秒)
	 * @param bWantsHoldBreath 玩家是否有意图屏息
	 * @param Config 屏息参数
	 * @param DeltaTime 步进时间
	 * @param OutSwayMultiplier 输出晃动乘数 (屏息时大幅降低，耗尽时恢复 1.0)
	 * @return 是否当前处于有效屏息稳定状态
	 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Mechanics|Breath")
	static bool StepBreath(
		UPARAM(ref) float& InOutBreathRemaining,
		bool bWantsHoldBreath,
		const FCCB_BreathConfig& Config,
		float DeltaTime,
		float& OutSwayMultiplier);

	/**
	 * 弓/弩/蓄力武器充能倍率非线性映射
	 * @param HeldDurationSeconds 蓄力按住时长
	 * @param MaxChargeDurationSeconds 达到 100% 蓄力的时长
	 * @param Exponent 曲线指数 (1.0 = 线性, 2.0 = 前缓后急)
	 * @return 0.0 ~ 1.0 的蓄力完成比例
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Mechanics|Charge")
	static float ComputeChargeRatio(
		float HeldDurationSeconds,
		float MaxChargeDurationSeconds,
		float Exponent = 1.0f);

	/**
	 * 架枪 (Bipod Deploy) 可行性几何检查
	 * @param SurfaceNormal 支撑表面法线 (必须向上倾斜)
	 * @param SurfaceHeight 支撑面相对于脚底的高度 (cm)
	 * @return 是否满足架枪条件 (掩体高 70~125cm 或 俯卧地面 0~25cm)
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Mechanics|Deploy")
	static bool CheckDeployFeasibility(
		const FVector& SurfaceNormal,
		float SurfaceHeight);

	/**
	 * 喷火器锥形窗口范围检测
	 * @param ConeOrigin 喷火口起点
	 * @param ConeForward 喷火朝向
	 * @param ConeHalfAngleDeg 锥形半角 (度)
	 * @param ConeRange 最大喷射距离 (cm)
	 * @param TargetPoint 目标检测点
	 * @return 目标是否位于火焰锥形内
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Mechanics|Flamethrower")
	static bool IsPointInFlameCone(
		const FVector& ConeOrigin,
		const FVector& ConeForward,
		float ConeHalfAngleDeg,
		float ConeRange,
		const FVector& TargetPoint);

	/**
	 * 双持交替扳机步进
	 * @param CurrentWeaponIndex 当前击发枪位索引 (0 或 1)
	 * @param NumWeapons 枪位总数 (默认 2)
	 * @return 下一次应击发的枪位索引
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Mechanics|DualWield")
	static int32 StepAlternatingTrigger(
		int32 CurrentWeaponIndex,
		int32 NumWeapons = 2);
};
