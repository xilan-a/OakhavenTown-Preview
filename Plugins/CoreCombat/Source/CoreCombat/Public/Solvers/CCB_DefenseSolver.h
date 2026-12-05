// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Data/CCB_GuardProfile.h"
#include "GameplayTagContainer.h"

/** 防御判定详细输出 */
struct CORECOMBAT_API FCCB_DefenseOutput
{
	ECCB_DefenseResult Result = ECCB_DefenseResult::None;
	float FinalDamage = 0.0f;
	float StaminaConsumed = 0.0f;
	bool bTriggerStaggerOnAttacker = false;
};

/**
 * 纯数学格挡、招架与破防判定求解器 (纯 C++，支持无头单测)
 */
class CORECOMBAT_API FCCB_DefenseSolver
{
public:
	/**
	 * 评估格挡/招架结果
	 * @param DefenderFacing2D 防守者水平朝向
	 * @param DirectionToAttacker2D 从防守者指向攻击者的方向向量 (若仅持有弹道速度方向 ShotDirection，请传入 -ShotDirection)
	 */
	static FCCB_DefenseOutput EvaluateDefense(
		const FVector& DefenderFacing2D,
		const FVector& DirectionToAttacker2D,
		const FGameplayTag& HitRegionTag,
		const UCCB_GuardProfile* Profile,
		float RawDamage,
		float CurrentStamina,
		double GuardStartTimeSeconds,
		double HitTimeSeconds,
		float DefenderRTTSeconds = 0.0f,
		bool bIsProjectileOrRanged = false);
};
