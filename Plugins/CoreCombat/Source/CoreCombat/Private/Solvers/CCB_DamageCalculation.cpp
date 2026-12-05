// Copyright Epic Games, Inc. All Rights Reserved.

#include "Solvers/CCB_DamageCalculation.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Types/CCB_Tags.h"

float FCCB_FalloffProfile::Evaluate(float DistanceMeters, float RangeMult, float MinScale) const
{
	if (Points.Num() == 0) return 1.0f;
	if (Points.Num() == 1) return FMath::Max(Points[0].DamageScale, MinScale);

	// Ensure ascending distance order even if authored points were unsorted (DATA-22)
	bool bIsSorted = true;
	for (int32 Index = 1; Index < Points.Num(); ++Index)
	{
		if (Points[Index].DistanceMeters < Points[Index - 1].DistanceMeters)
		{
			bIsSorted = false;
			break;
		}
	}

	TArray<FCCB_FalloffPoint, TInlineAllocator<8>> SortedStorage;
	const FCCB_FalloffPoint* EvalPoints = Points.GetData();
	const int32 NumPoints = Points.Num();
	if (!bIsSorted)
	{
		SortedStorage.Append(Points);
		SortedStorage.Sort([](const FCCB_FalloffPoint& A, const FCCB_FalloffPoint& B)
		{
			return A.DistanceMeters < B.DistanceMeters;
		});
		EvalPoints = SortedStorage.GetData();
	}

	const float SafeRangeMult = FMath::Max(RangeMult, 0.001f);
	// Scaling distance axis by RangeMult means effective distance is Distance / RangeMult
	const float EffectiveDistance = FMath::Max(DistanceMeters, 0.0f) / SafeRangeMult;

	if (EffectiveDistance <= EvalPoints[0].DistanceMeters) return FMath::Max(EvalPoints[0].DamageScale, MinScale);
	if (EffectiveDistance >= EvalPoints[NumPoints - 1].DistanceMeters) return FMath::Max(EvalPoints[NumPoints - 1].DamageScale, MinScale);

	if (Interpolation == ECCB_FalloffInterpolation::Step)
	{
		for (int32 Index = NumPoints - 1; Index >= 0; --Index)
		{
			if (EffectiveDistance >= EvalPoints[Index].DistanceMeters)
			{
				return FMath::Max(EvalPoints[Index].DamageScale, MinScale);
			}
		}
		return FMath::Max(EvalPoints[0].DamageScale, MinScale);
	}

	for (int32 Index = 1; Index < NumPoints; ++Index)
	{
		const FCCB_FalloffPoint& Prev = EvalPoints[Index - 1];
		const FCCB_FalloffPoint& Curr = EvalPoints[Index];

		if (EffectiveDistance <= Curr.DistanceMeters)
		{
			const float Denom = FMath::Max(Curr.DistanceMeters - Prev.DistanceMeters, 0.0001f);
			const float Alpha = FMath::Clamp((EffectiveDistance - Prev.DistanceMeters) / Denom, 0.0f, 1.0f);
			const float LerpedScale = FMath::Lerp(Prev.DamageScale, Curr.DamageScale, Alpha);
			return FMath::Max(LerpedScale, MinScale);
		}
	}

	return FMath::Max(EvalPoints[NumPoints - 1].DamageScale, MinScale);
}

FCCB_FalloffProfile FCCB_FalloffProfile::MakeLegacyLinearProfile(float RangeStartMeters, float RangeEndMeters, float MinScale)
{
	FCCB_FalloffProfile Profile;
	Profile.Interpolation = ECCB_FalloffInterpolation::Linear;

	FCCB_FalloffPoint Point0;
	Point0.DistanceMeters = FMath::Max(RangeStartMeters, 0.0f);
	Point0.DamageScale = 1.0f;
	Profile.Points.Add(Point0);

	FCCB_FalloffPoint Point1;
	Point1.DistanceMeters = FMath::Max(RangeEndMeters, Point0.DistanceMeters + 0.1f);
	Point1.DamageScale = FMath::Clamp(MinScale, 0.0f, 1.0f);
	Profile.Points.Add(Point1);

	return Profile;
}

FCCB_DamageCalculationResult FCCB_DamageCalculator::ComputeDamage(const FCCB_DamageCalculationInput& Input)
{
	FCCB_DamageCalculationResult Result;
	const FCCB_DamageAndDefenseFeatureConfig& DmgCfg = UCCB_DeveloperSettings::GetActiveConfig().DamageAndDefense;

	// 1. Base Damage
	const float BaseDamage = FMath::Max(Input.BaseDamage, 0.0f);
	float Subtotal = BaseDamage;
	Result.Breakdown.Add(FCCB_DamageFactorBreakdown{ FName(TEXT("Base")), 1.0f, Subtotal });

	// 2. Falloff Scale
	const float FalloffScale = DmgCfg.bEnableDamageFalloff
		? Input.FalloffProfile.Evaluate(Input.DistanceMeters, Input.RangeMult, Input.MinScale)
		: 1.0f;
	Subtotal *= FalloffScale;
	Result.Breakdown.Add(FCCB_DamageFactorBreakdown{ FName(TEXT("Falloff")), FalloffScale, Subtotal });

	// 3. HitZone Multiplier (unified across CoreCombat.HitRegion.Head, CCB.Zone.Head, CCB.Damage.Zone.Head)
	const bool bIsHeadshot = CCB_Tags::IsHeadHitRegion(Input.HitZoneTag);
	float RawZoneMult = 1.0f;
	if (DmgCfg.bEnableHitZoneMultipliers)
	{
		if (Input.ZoneMultiplierTable.Multipliers.Contains(Input.HitZoneTag))
		{
			RawZoneMult = Input.ZoneMultiplierTable.GetMultiplier(Input.HitZoneTag, 1.0f);
		}
		else if (bIsHeadshot)
		{
			RawZoneMult = Input.ZoneMultiplierTable.GetMultiplier(CCB_CoreTags::Zone_Head.GetTag(), 1.0f);
		}
		else
		{
			RawZoneMult = Input.ZoneMultiplierTable.GetMultiplier(Input.HitZoneTag, 1.0f);
		}
	}
	float EffectiveZoneMult = FMath::Max(RawZoneMult, 0.0f);

	if (bIsHeadshot)
	{
		if (DmgCfg.bEnableHitZoneMultipliers)
		{
			const float CombinedHeadshotScale = FMath::Max(Input.HeadshotMultiplierScale, 0.0f) * FMath::Max(DmgCfg.GlobalHeadshotScale, 0.0f);
			EffectiveZoneMult = FMath::Max(1.0f + (RawZoneMult - 1.0f) * CombinedHeadshotScale, 0.0f);
		}
		Result.UsedTags.AddTag(CCB_CoreTags::Damage_Zone_Head.GetTag());
	}

	Subtotal *= EffectiveZoneMult;
	Result.Breakdown.Add(FCCB_DamageFactorBreakdown{ FName(TEXT("HitZone")), EffectiveZoneMult, Subtotal });

	// 4. Penetration Loss
	const float PenetrationScale = FMath::Clamp(Input.CumulativePenetrationScale, 0.0f, 1.0f);
	Subtotal *= PenetrationScale;
	Result.Breakdown.Add(FCCB_DamageFactorBreakdown{ FName(TEXT("Penetration")), PenetrationScale, Subtotal });
	if (Input.PenetrationCount > 0) Result.UsedTags.AddTag(CCB_CoreTags::Damage_Flag_Penetrated.GetTag());

	// 5. Ammo Type Multiplier
	const float AmmoMult = FMath::Max(Input.AmmoDamageMultiplier, 0.0f);
	Subtotal *= AmmoMult;
	Result.Breakdown.Add(FCCB_DamageFactorBreakdown{ FName(TEXT("Ammo")), AmmoMult, Subtotal });

	// 6. Ruleset Damage Scale & Global Damage Scale
	const float RulesetMult = FMath::Max(Input.RulesetDamageScale, 0.0f) * FMath::Max(DmgCfg.GlobalDamageScale, 0.0f);
	Subtotal *= RulesetMult;
	Result.Breakdown.Add(FCCB_DamageFactorBreakdown{ FName(TEXT("Ruleset")), RulesetMult, Subtotal });

	// 7. Armor Mitigation
	const float ArmorMitigation = (DmgCfg.bEnableArmorMitigation && Input.TargetArmor > 0.0f)
		? (100.0f / (100.0f + Input.TargetArmor))
		: 1.0f;
	Subtotal *= ArmorMitigation;
	Result.Breakdown.Add(FCCB_DamageFactorBreakdown{ FName(TEXT("ArmorMitigation")), ArmorMitigation, Subtotal });

	// Guard against NaN/Inf and clamp non-negative
	if (FMath::IsNaN(Subtotal) || !FMath::IsFinite(Subtotal)) Subtotal = 0.0f;
	Result.FinalDamage = FMath::Max(Subtotal, 0.0f);

	return Result;
}

float FCCB_DamageCalculator::CalculateMitigatedDamage(
	const float BaseDamage,
	const float HitRegionMultiplier,
	const float Armor)
{
	const FCCB_DamageAndDefenseFeatureConfig& DmgCfg = UCCB_DeveloperSettings::GetActiveConfig().DamageAndDefense;
	const float SafeBaseDamage = FMath::Max(BaseDamage, 0.0f) * FMath::Max(DmgCfg.GlobalDamageScale, 0.0f);
	const float SafeHitRegionMultiplier = DmgCfg.bEnableHitZoneMultipliers ? FMath::Max(HitRegionMultiplier, 0.0f) : 1.0f;
	const float SafeArmor = DmgCfg.bEnableArmorMitigation ? FMath::Max(Armor, 0.0f) : 0.0f;
	return SafeBaseDamage * SafeHitRegionMultiplier * (100.0f / (100.0f + SafeArmor));
}

float FCCB_DamageCalculator::CalculatePoiseDamage(const float BasePoiseDamage)
{
	const float GlobalPoiseScale = FMath::Max(UCCB_DeveloperSettings::GetActiveConfig().DamageAndDefense.GlobalPoiseDamageScale, 0.0f);
	return FMath::Max(BasePoiseDamage, 0.0f) * GlobalPoiseScale;
}

FGameplayTag FCCB_DamageCalculator::GetHitRegionMultiplierSetByCallerTag()
{
	return CCB_Tags::Data_HitRegionMultiplier.GetTag();
}
