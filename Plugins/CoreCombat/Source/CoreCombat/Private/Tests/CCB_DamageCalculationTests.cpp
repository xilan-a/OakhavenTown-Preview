// Copyright Epic Games, Inc. All Rights Reserved.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Solvers/CCB_DamageCalculation.h"
#include "Types/CCB_Tags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_DamageFormulaTest,
	"CoreCombat.Damage.Formula",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_DamageFormulaTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Mitigated damage basic cases
	TestNearlyEqual(TEXT("No armor, 1.0x region"), FCCB_DamageCalculator::CalculateMitigatedDamage(50.0f, 1.0f, 0.0f), 50.0f, 0.001f);
	TestNearlyEqual(TEXT("100 armor halves damage, 2.0x headshot"), FCCB_DamageCalculator::CalculateMitigatedDamage(50.0f, 2.0f, 100.0f), 50.0f, 0.001f);
	TestNearlyEqual(TEXT("Negative armor clamps to 0"), FCCB_DamageCalculator::CalculateMitigatedDamage(40.0f, 1.0f, -50.0f), 40.0f, 0.001f);
	TestNearlyEqual(TEXT("Negative base damage clamps to 0"), FCCB_DamageCalculator::CalculateMitigatedDamage(-20.0f, 1.5f, 50.0f), 0.0f, 0.001f);

	// 2. Poise damage bypasses armor and clamps negative to 0
	TestNearlyEqual(TEXT("Positive poise damage unchanged"), FCCB_DamageCalculator::CalculatePoiseDamage(35.0f), 35.0f, 0.001f);
	TestNearlyEqual(TEXT("Negative poise damage clamped to 0"), FCCB_DamageCalculator::CalculatePoiseDamage(-10.0f), 0.0f, 0.001f);

	// 3. SetByCaller tag valid
	TestTrue(TEXT("SetByCaller tag is valid"), FCCB_DamageCalculator::GetHitRegionMultiplierSetByCallerTag().IsValid());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_DamageFalloffProfileTest,
	"CoreCombat.Damage.FalloffProfile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_DamageFalloffProfileTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Legacy Linear Falloff: 15m -> 50m, min scale 0.3f
	FCCB_FalloffProfile LinearProfile = FCCB_FalloffProfile::MakeLegacyLinearProfile(15.0f, 50.0f, 0.3f);
	TestEqual(TEXT("Interpolation is Linear"), LinearProfile.Interpolation, ECCB_FalloffInterpolation::Linear);
	TestEqual(TEXT("Two breakpoints present"), LinearProfile.Points.Num(), 2);

	// Within RangeStart (<= 15m): 1.0f
	TestNearlyEqual(TEXT("0m scale is 1.0"), LinearProfile.Evaluate(0.0f), 1.0f, 0.0001f);
	TestNearlyEqual(TEXT("10m scale is 1.0"), LinearProfile.Evaluate(10.0f), 1.0f, 0.0001f);
	TestNearlyEqual(TEXT("15m scale is 1.0"), LinearProfile.Evaluate(15.0f), 1.0f, 0.0001f);

	// Midpoint (32.5m): 1.0 - (0.5 * 0.7) = 0.65f
	TestNearlyEqual(TEXT("32.5m midpoint scale is 0.65"), LinearProfile.Evaluate(32.5f), 0.65f, 0.0001f);

	// Beyond RangeEnd (>= 50m): 0.3f
	TestNearlyEqual(TEXT("50m scale is 0.3"), LinearProfile.Evaluate(50.0f), 0.3f, 0.0001f);
	TestNearlyEqual(TEXT("100m scale is 0.3"), LinearProfile.Evaluate(100.0f), 0.3f, 0.0001f);

	// RangeMult scaling test (RangeMult = 2.0 -> effective range doubles: 30m to 100m)
	TestNearlyEqual(TEXT("30m with 2.0x RangeMult is still 1.0"), LinearProfile.Evaluate(30.0f, 2.0f), 1.0f, 0.0001f);
	TestNearlyEqual(TEXT("65m with 2.0x RangeMult is 0.65"), LinearProfile.Evaluate(65.0f, 2.0f), 0.65f, 0.0001f);

	// Step Mode (COD style hard breakpoints)
	FCCB_FalloffProfile StepProfile;
	StepProfile.Interpolation = ECCB_FalloffInterpolation::Step;
	StepProfile.Points.Add(FCCB_FalloffPoint{ 10.0f, 1.0f });
	StepProfile.Points.Add(FCCB_FalloffPoint{ 25.0f, 0.75f });
	StepProfile.Points.Add(FCCB_FalloffPoint{ 40.0f, 0.5f });

	TestNearlyEqual(TEXT("Step at 5m is 1.0"), StepProfile.Evaluate(5.0f), 1.0f, 0.0001f);
	TestNearlyEqual(TEXT("Step at 15m is 1.0 (before 25m)"), StepProfile.Evaluate(15.0f), 1.0f, 0.0001f);
	TestNearlyEqual(TEXT("Step at 25m reaches 0.75"), StepProfile.Evaluate(25.0f), 0.75f, 0.0001f);
	TestNearlyEqual(TEXT("Step at 35m is 0.75 (before 40m)"), StepProfile.Evaluate(35.0f), 0.75f, 0.0001f);
	TestNearlyEqual(TEXT("Step at 45m is 0.50"), StepProfile.Evaluate(45.0f), 0.5f, 0.0001f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_DamageComputationPureFunctionTest,
	"CoreCombat.Damage.ComputePureFunction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_DamageComputationPureFunctionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_DamageCalculationInput Input;
	Input.BaseDamage = 100.0f;
	Input.DistanceMeters = 32.5f;
	Input.FalloffProfile = FCCB_FalloffProfile::MakeLegacyLinearProfile(15.0f, 50.0f, 0.3f);
	Input.HitZoneTag = CCB_CoreTags::Zone_Head.GetTag();
	Input.ZoneMultiplierTable = FCCB_ZoneMultiplierTable::MakeDefaultTable(); // Head = 2.0x
	Input.HeadshotMultiplierScale = 1.0f;
	Input.CumulativePenetrationScale = 0.8f; // 20% lost through wall
	Input.PenetrationCount = 1;
	Input.AmmoDamageMultiplier = 1.1f; // +10% ammo damage
	Input.RulesetDamageScale = 1.0f;
	Input.TargetArmor = 100.0f; // Armor mitigation: 100 / (100 + 100) = 0.5x

	FCCB_DamageCalculationResult Result = FCCB_DamageCalculator::ComputeDamage(Input);

	// Expected calculation:
	// Base: 100
	// Falloff: 0.65 -> 65
	// Headshot: 2.0 -> 130
	// Penetration: 0.8 -> 104
	// Ammo: 1.1 -> 114.4
	// Ruleset: 1.0 -> 114.4
	// ArmorMitigation: 0.5 -> 57.2
	const float ExpectedDamage = 100.0f * 0.65f * 2.0f * 0.8f * 1.1f * 1.0f * 0.5f; // 57.2f
	TestNearlyEqual(TEXT("Final damage matches theoretical formula"), Result.FinalDamage, ExpectedDamage, 0.001f);

	// Verify Tags
	TestTrue(TEXT("Result has Head damage tag"), Result.UsedTags.HasTag(CCB_CoreTags::Damage_Zone_Head.GetTag()));
	TestTrue(TEXT("Result has Penetrated flag"), Result.UsedTags.HasTag(CCB_CoreTags::Damage_Flag_Penetrated.GetTag()));

	// Verify Breakdown Multiplier Product equals FinalDamage / BaseDamage
	float MultiplierProduct = 1.0f;
	for (const FCCB_DamageFactorBreakdown& Item : Result.Breakdown)
	{
		MultiplierProduct *= Item.Multiplier;
	}
	const float ProductDamage = Input.BaseDamage * MultiplierProduct;
	TestNearlyEqual(TEXT("Breakdown multiplier product strictly equals final damage"), ProductDamage, Result.FinalDamage, 0.001f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_DamageCalculationPropertyTest,
	"CoreCombat.Damage.PropertySafetyAndMonotonicity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_DamageCalculationPropertyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_DamageCalculationInput Input;
	Input.BaseDamage = 50.0f;
	Input.FalloffProfile = FCCB_FalloffProfile::MakeLegacyLinearProfile(10.0f, 60.0f, 0.2f);
	Input.HitZoneTag = CCB_CoreTags::Zone_Chest.GetTag();
	Input.ZoneMultiplierTable = FCCB_ZoneMultiplierTable::MakeDefaultTable();

	// 1. Monotonicity test: Damage must be non-increasing as distance increases
	float PrevDamage = 999999.0f;
	for (float Dist = 0.0f; Dist <= 100.0f; Dist += 5.0f)
	{
		Input.DistanceMeters = Dist;
		FCCB_DamageCalculationResult Res = FCCB_DamageCalculator::ComputeDamage(Input);

		TestTrue(TEXT("Damage must be non-increasing with distance"), Res.FinalDamage <= PrevDamage + 0.0001f);
		TestTrue(TEXT("Damage must be non-negative"), Res.FinalDamage >= 0.0f);
		TestFalse(TEXT("Damage must not be NaN"), FMath::IsNaN(Res.FinalDamage));
		TestTrue(TEXT("Damage must be finite"), FMath::IsFinite(Res.FinalDamage));

		PrevDamage = Res.FinalDamage;
	}

	// 2. Extreme edge case safety
	Input.BaseDamage = -50.0f; // Negative base damage should clamp to 0
	Input.TargetArmor = 10000.0f; // Extreme armor
	Input.DistanceMeters = -10.0f; // Negative distance
	Input.CumulativePenetrationScale = -0.5f;

	FCCB_DamageCalculationResult EdgeResult = FCCB_DamageCalculator::ComputeDamage(Input);
	TestEqual(TEXT("Negative base damage clamps to 0"), EdgeResult.FinalDamage, 0.0f);
	TestFalse(TEXT("Edge case must not be NaN"), FMath::IsNaN(EdgeResult.FinalDamage));

	// 3. Bitwise determinism: Identical inputs produce identical outputs
	Input.BaseDamage = 35.0f;
	Input.DistanceMeters = 24.5f;
	Input.TargetArmor = 50.0f;
	Input.CumulativePenetrationScale = 0.9f;

	FCCB_DamageCalculationResult ResA = FCCB_DamageCalculator::ComputeDamage(Input);
	FCCB_DamageCalculationResult ResB = FCCB_DamageCalculator::ComputeDamage(Input);
	TestEqual(TEXT("Calculation is bitwise deterministic"), ResA.FinalDamage, ResB.FinalDamage);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
