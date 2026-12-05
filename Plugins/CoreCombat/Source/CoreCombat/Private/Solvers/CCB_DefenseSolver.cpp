// Copyright Epic Games, Inc. All Rights Reserved.

#include "Solvers/CCB_DefenseSolver.h"
#include "Settings/CCB_DeveloperSettings.h"

FCCB_DefenseOutput FCCB_DefenseSolver::EvaluateDefense(
	const FVector& DefenderFacing2D,
	const FVector& DirectionToAttacker2D,
	const FGameplayTag& HitRegionTag,
	const UCCB_GuardProfile* Profile,
	float RawDamage,
	float CurrentStamina,
	double GuardStartTimeSeconds,
	double HitTimeSeconds,
	float DefenderRTTSeconds,
	bool bIsProjectileOrRanged)
{
	FCCB_DefenseOutput Output;
	Output.FinalDamage = RawDamage;

	const FCCB_DamageAndDefenseFeatureConfig& DefCfg = UCCB_DeveloperSettings::GetActiveConfig().DamageAndDefense;
	if (!DefCfg.bEnableDefenseAndParry || !Profile) return Output;
	if (bIsProjectileOrRanged && !Profile->bBlockProjectiles) return Output;

	// 1. 判定攻击者方向是否在水平防护半角内 (DirectionToAttacker2D 由防守者指向攻击者)
	const FVector Fwd = DefenderFacing2D.GetSafeNormal2D();
	const FVector Inc = DirectionToAttacker2D.GetSafeNormal2D();
	if (Fwd.IsNearlyZero() || Inc.IsNearlyZero()) return Output;

	const float Dot = FMath::Clamp(FVector::DotProduct(Fwd, Inc), -1.0f, 1.0f);
	const float Angle = FMath::RadiansToDegrees(FMath::Acos(Dot));
	if (Angle > Profile->HalfAngleDegrees) return Output;

	// 2. 判定受击部位是否受保护 (受保护列表非空时，无效部位 Tag 同样不受保护)
	if (Profile->ProtectedHitRegions.Num() > 0)
	{
		if (!HitRegionTag.IsValid() || !Profile->ProtectedHitRegions.HasTag(HitRegionTag)) return Output;
	}

	// 3. 判定招架 (Parry) 窗口 (仅当基础招架窗口 > 0 时才施加延迟宽限补偿)
	const double ElapsedSeconds = HitTimeSeconds - GuardStartTimeSeconds;
	const float SafeRTT = FMath::IsFinite(DefenderRTTSeconds) ? FMath::Max(DefenderRTTSeconds, 0.0f) : 0.0f;
	const float BaseParryWindow = FMath::Max(Profile->ParryWindowDurationSeconds, 0.0f) * FMath::Max(DefCfg.GlobalParryWindowScale, 0.0f);
	const float LatencyGrace = (BaseParryWindow > 0.0f)
		? FMath::Min(SafeRTT * 0.5f, FMath::Max(Profile->ParryLatencyGraceCapSeconds, 0.0f))
		: 0.0f;
	const float EffectiveParryWindow = BaseParryWindow + LatencyGrace;

	if (EffectiveParryWindow > 0.0f && ElapsedSeconds >= 0.0 && ElapsedSeconds <= EffectiveParryWindow)
	{
		Output.Result = ECCB_DefenseResult::Parried;
		Output.FinalDamage = RawDamage * (1.0f - FMath::Clamp(Profile->ParryMitigationRatio, 0.0f, 1.0f));
		Output.StaminaConsumed = 0.0f;
		Output.bTriggerStaggerOnAttacker = true;
		return Output;
	}

	// 4. 普通格挡 (Block) 与破防 (GuardBreak)
	const float SafeStamina = FMath::Max(CurrentStamina, 0.0f);
	const float Mitigation = FMath::Clamp(Profile->DamageMitigationRatio, 0.0f, 1.0f);
	const float StaminaCostPerDmg = FMath::Max(0.0f, Profile->StaminaCostPerDamage);
	const float AbsorbedDamage = RawDamage * Mitigation;
	const float StaminaNeeded = AbsorbedDamage * StaminaCostPerDmg;

	if (SafeStamina < StaminaNeeded)
	{
		// 体力耗尽破防：剩余体力按比例部分吸收，未吸收伤害穿透且绝不低于成功格挡的剩余伤害
		const float PartialAbsorbed = (StaminaCostPerDmg > KINDA_SMALL_NUMBER)
			? FMath::Min(AbsorbedDamage, SafeStamina / StaminaCostPerDmg)
			: 0.0f;
		const float MinBlockedDamage = RawDamage * (1.0f - Mitigation);
		Output.Result = ECCB_DefenseResult::GuardBroken;
		Output.FinalDamage = FMath::Clamp(RawDamage - PartialAbsorbed, MinBlockedDamage, RawDamage);
		Output.StaminaConsumed = SafeStamina;
		Output.bTriggerStaggerOnAttacker = false;
		return Output;
	}

	// 格挡成功
	Output.Result = ECCB_DefenseResult::Blocked;
	Output.FinalDamage = RawDamage - AbsorbedDamage;
	Output.StaminaConsumed = StaminaNeeded;
	Output.bTriggerStaggerOnAttacker = false;
	return Output;
}
