// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Types/CCB_DownedCombatTypes.h"
#include "CCB_DownedCombatSolver.generated.h"

/**
 * 倒地战斗行为纯函数解算器 (WP5.8)
 * 无状态、两端确定性，负责白名单、限制计算、转向限制、处决与伤害修正
 */
UCLASS()
class CORECOMBAT_API UCCB_DownedCombatSolver : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 校验指定武器类别是否在倒地白名单中
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Downed|Weapon")
	static bool IsWeaponCategoryAllowed(
		const FGameplayTag& WeaponCategoryTag,
		const FCCB_DownedCombatConfig& Config);

	/**
	 * 计算倒地状态下的移动限制快照
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Downed|Movement")
	static FCCB_DownedMovementRestrictions ComputeDownedMovementRestrictions(
		const FCCB_DownedCombatConfig& Config);

	/**
	 * 钳制倒地状态瞄准俯仰角 (限制抬头/低头幅度)
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Downed|Aim")
	static float ClampDownedAimPitch(
		float DesiredPitch,
		const FCCB_DownedCombatConfig& Config);

	/**
	 * 处决有效性几何判定
	 * @param ExecutionerLocation 处决发起者位置
	 * @param DownedTargetLocation 倒地目标位置
	 * @param bTargetIsDowned 目标是否处于倒地状态
	 * @param Config 倒地配置
	 * @return 是否满足处决距离与状态条件
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Downed|Execution")
	static bool CheckExecutionEligibility(
		const FVector& ExecutionerLocation,
		const FVector& DownedTargetLocation,
		bool bTargetIsDowned,
		const FCCB_DownedCombatConfig& Config);

	/**
	 * 计算倒地受击伤害修正
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Downed|Damage")
	static float ApplyDownedDamageModifier(
		float IncomingDamage,
		const FCCB_DownedCombatConfig& Config);

	/**
	 * 构造默认倒地配置 (默认白名单包含 Pistol 与 MachinePistol)
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Downed|Config")
	static FCCB_DownedCombatConfig MakeDefaultConfig();
};
