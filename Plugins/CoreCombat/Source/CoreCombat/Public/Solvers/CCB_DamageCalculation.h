// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Data/CCB_HitZoneProfile.h"
#include "CCB_DamageCalculation.generated.h"

UENUM(BlueprintType)
enum class ECCB_FalloffInterpolation : uint8
{
	Linear,  // Smooth linear lerp between distance breakpoints
	Step     // Hard step breakpoint (COD style: value remains constant until next threshold)
};

/** Individual breakpoint on a multi-stage falloff curve */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_FalloffPoint
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Falloff", meta=(ClampMin="0.0", Units="m"))
	float DistanceMeters = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Falloff", meta=(ClampMin="0.0", ClampMax="2.0"))
	float DamageScale = 1.0f;
};

/** Multi-stage damage falloff curve profile */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_FalloffProfile
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Falloff")
	ECCB_FalloffInterpolation Interpolation = ECCB_FalloffInterpolation::Linear;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Falloff")
	TArray<FCCB_FalloffPoint> Points;

	/** Evaluates damage scale at a given distance in meters */
	float Evaluate(float DistanceMeters, float RangeMult = 1.0f, float MinScale = 0.0f) const;

	/** Factory: creates a legacy two-breakpoint linear falloff matching RangeStart/RangeEnd/MinScale */
	static FCCB_FalloffProfile MakeLegacyLinearProfile(float RangeStartMeters, float RangeEndMeters, float MinScale);
};

/** Individual breakdown item of damage calculation factors */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_DamageFactorBreakdown
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage")
	FName FactorName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage")
	float Multiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage")
	float Subtotal = 0.0f;
};

/** Complete input parameters for pure damage calculation */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_DamageCalculationInput
{
	GENERATED_BODY()

	/** Base raw weapon damage */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage")
	float BaseDamage = 0.0f;

	/** Target distance in meters */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage", meta=(ClampMin="0.0", Units="m"))
	float DistanceMeters = 0.0f;

	/** Multiplier scaling the distance axis (e.g. 1.2 for +20% effective range) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage")
	float RangeMult = 1.0f;

	/** Minimum damage scale floor at maximum falloff distance */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage", meta=(ClampMin="0.0", ClampMax="1.0"))
	float MinScale = 0.0f;

	/** Falloff profile configuration */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage")
	FCCB_FalloffProfile FalloffProfile;

	/** Hit zone categorization tag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage", meta=(Categories="CCB.Zone,CoreCombat.HitRegion"))
	FGameplayTag HitZoneTag;

	/** Hit zone multiplier mapping table */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage")
	FCCB_ZoneMultiplierTable ZoneMultiplierTable;

	/** Cumulative penetration damage factor retained (1.0 = undamaged, 0.7 = 30% lost) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage", meta=(ClampMin="0.0", ClampMax="1.0"))
	float CumulativePenetrationScale = 1.0f;

	/** Number of previous object/character penetrations */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage")
	int32 PenetrationCount = 0;

	/** Ammo specific damage modifier scale */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage")
	float AmmoDamageMultiplier = 1.0f;

	/** Ruleset scaling applied to headshots specifically */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage")
	float HeadshotMultiplierScale = 1.0f;

	/** Global ruleset damage scale (PvE vs PvP tuning) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage")
	float RulesetDamageScale = 1.0f;

	/** Target armor rating (100 / (100 + Armor)) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage", meta=(ClampMin="0.0"))
	float TargetArmor = 0.0f;
};

/** Full result of damage calculation including details and tags */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_DamageCalculationResult
{
	GENERATED_BODY()

	/** Final calculated damage value */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage")
	float FinalDamage = 0.0f;

	/** Sequential breakdown of each calculation step and factor */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage")
	TArray<FCCB_DamageFactorBreakdown> Breakdown;

	/** Gameplay tags associated with this hit (e.g. Crit, Penetrated) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Damage", meta=(Categories="CCB.Damage,CoreCombat.HitRegion"))
	FGameplayTagContainer UsedTags;
};

/**
 * Pure, deterministic combat damage calculation engine.
 * Single source of truth for TTK simulation, damage floaters, hit validation, and unit tests.
 */
class CORECOMBAT_API FCCB_DamageCalculator
{
public:
	/**
	 * Computes damage deterministically from input parameters.
	 * Evaluation Order:
	 * 1. Base Damage
	 * 2. Falloff Scale (FCCB_FalloffProfile)
	 * 3. HitZone Multiplier (FCCB_ZoneMultiplierTable + HeadshotMultiplierScale)
	 * 4. Penetration Loss (CumulativePenetrationScale)
	 * 5. Ammo Type Multiplier (AmmoDamageMultiplier)
	 * 6. Ruleset Scaling (RulesetDamageScale)
	 * 7. Armor Mitigation (100 / (100 + TargetArmor))
	 */
	static FCCB_DamageCalculationResult ComputeDamage(const FCCB_DamageCalculationInput& Input);

	/** BaseDamage * HitRegionMultiplier * 100 / (100 + max(Armor, 0)). */
	static float CalculateMitigatedDamage(float BaseDamage, float HitRegionMultiplier, float Armor);

	/** Poise damage intentionally bypasses armor. Negative inputs are treated as zero. */
	static float CalculatePoiseDamage(float BasePoiseDamage);

	/** Optional SetByCaller key. Missing values resolve to a multiplier of 1.0. */
	static FGameplayTag GetHitRegionMultiplierSetByCallerTag();
};
