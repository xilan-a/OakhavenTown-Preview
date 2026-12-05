// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CCB_DeployableSolvers.generated.h"

/**
 * 部署物系统纯函数解算器库 (WP5.6)
 * 无状态、两端确定性，覆盖放置校验、触发逻辑、补给换算与掩体吸收
 */
UCLASS()
class CORECOMBAT_API UCCB_DeployableSolvers : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 放置表面坡度与有效性判定
	 * @param SurfaceNormal 支撑表面法线
	 * @param MaxSlopeDeg 允许的最大坡度夹角 (默认 45°)
	 * @return 坡度是否在允许范围内
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Deployable|Placement")
	static bool CheckPlacementValidity(
		const FVector& SurfaceNormal,
		float MaxSlopeDeg = 45.0f);

	/**
	 * 玩家所有者当前部署物数量上限配额检查
	 * @param CurrentCount 当前已存活部署物数
	 * @param MaxAllowedPerOwner 每人最大部署上限
	 * @return 是否允许继续放置
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Deployable|Placement")
	static bool CanDeployMore(
		int32 CurrentCount,
		int32 MaxAllowedPerOwner);

	/**
	 * 感应地雷 (Proximity Mine) 触发判定
	 * @param MineLocation 地雷世界位置
	 * @param TriggerRadius 感应半径 (cm)
	 * @param TargetLocation 目标位置
	 * @param TargetTeam 目标队伍 ID
	 * @param MineTeam 地雷归属队伍 ID
	 * @param bArmed 是否已完成布防
	 * @param bDisabled 是否处于 EMP 瘫痪状态
	 * @return 是否满足引爆条件
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Deployable|Triggers")
	static bool CheckProximityTrigger(
		const FVector& MineLocation,
		float TriggerRadius,
		const FVector& TargetLocation,
		uint8 TargetTeam,
		uint8 MineTeam,
		bool bArmed,
		bool bDisabled);

	/**
	 * 阔剑 (Claymore) 前方扇区定向触发判定
	 * @param MineLocation 阔剑位置
	 * @param MineForward 阔剑朝向
	 * @param TriggerRange 触发射程 (cm)
	 * @param HalfAngleDeg 扇区半角 (度，如 45°)
	 * @param TargetLocation 目标位置
	 * @param TargetTeam 目标队伍 ID
	 * @param MineTeam 阔剑队伍 ID
	 * @param bArmed 是否已完成布防
	 * @param bDisabled 是否处于 EMP 瘫痪状态
	 * @return 是否满足引爆条件
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Deployable|Triggers")
	static bool CheckClaymoreTrigger(
		const FVector& MineLocation,
		const FVector& MineForward,
		float TriggerRange,
		float HalfAngleDeg,
		const FVector& TargetLocation,
		uint8 TargetTeam,
		uint8 MineTeam,
		bool bArmed,
		bool bDisabled);

	/**
	 * 弹药箱补给行为计算
	 * @param CurrentAmmo 当前已有弹药量
	 * @param MaxAmmo 最大弹药容量
	 * @param RestockRatio 补给比例 (0.0 ~ 1.0)
	 * @return 本次增加的弹药数
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Deployable|Supply")
	static int32 ComputeAmmoRestock(
		int32 CurrentAmmo,
		int32 MaxAmmo,
		float RestockRatio);

	/**
	 * 可放置掩体伤害吸收与穿透衰减计算
	 * @param IncomingDamage 来袭伤害
	 * @param CurrentCoverIntegrity 掩体现有耐久
	 * @param AbsorptionRatio 掩体吸收比例 (如 0.70 表示吸收 70% 伤害，30% 穿透)
	 * @param OutDamageToCover 实际作用于掩体的损耗
	 * @param OutPenetratedDamage 穿透至掩体后方的伤害
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Deployable|Cover")
	static void ComputeCoverAbsorption(
		float IncomingDamage,
		float CurrentCoverIntegrity,
		float AbsorptionRatio,
		float& OutDamageToCover,
		float& OutPenetratedDamage);
};
