// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Types/MGC_ShooterTypes.h"

/**
 * 伤害计算（纯函数，可单测）。
 * Hitscan：基础伤害 × 距离衰减 × 部位倍率；
 * Splash（爆炸）：中心 100%，线性衰减到边缘 SplashEdgeMul。
 */
namespace MGC_ShooterDamage
{
	inline float Hitscan(const FMGC_ShooterWeaponStats& Weapon, float DistanceCm, EMGC_ShooterHitZone Zone)
	{
		const float Fall = Weapon.GetFalloffMul(DistanceCm);
		const float ZoneMul = (Zone == EMGC_ShooterHitZone::Head) ? Weapon.HeadMul : 1.f;
		return Weapon.Damage * Fall * ZoneMul;
	}

	inline float Splash(const FMGC_ShooterWeaponStats& Weapon, float DistanceCm)
	{
		const float k = FMath::Clamp(DistanceCm / FMath::Max(Weapon.ExplosionRadius, 1.f), 0.f, 1.f);
		return Weapon.Damage * (1.f + (Weapon.SplashEdgeMul - 1.f) * k);
	}
}
