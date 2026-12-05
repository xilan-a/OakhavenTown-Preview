// Copyright @Xilan

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/CCB_Tags.h"
#include "Types/CCB_StatTypes.h"
#include "Solvers/CCB_StatResolver.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StatResolverFormulaOrderTest,
	"CoreCombat.StatResolver.FormulaOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StatResolverFormulaOrderTest::RunTest(const FString& Parameters)
{
	// Formula: (Base + SumAdd) * (1 + SumAddPct) * ProdMul
	// Base = 100, Add = 20, AddPct = 0.5 (+50%), Mul = 2.0
	// Expected: (100 + 20) * 1.5 * 2.0 = 120 * 1.5 * 2.0 = 360.0
	const ECCB_StatKey Key = ECCB_StatKey::Damage_Base;

	TArray<FCCB_StatModifier> Modifiers;
	FCCB_StatModifier ModAdd;
	ModAdd.Key = Key;
	ModAdd.Op = ECCB_StatModifierOp::Add;
	ModAdd.Value = 20.0f;
	Modifiers.Add(ModAdd);

	FCCB_StatModifier ModAddPct;
	ModAddPct.Key = Key;
	ModAddPct.Op = ECCB_StatModifierOp::AddPct;
	ModAddPct.Value = 0.5f;
	Modifiers.Add(ModAddPct);

	FCCB_StatModifier ModMul;
	ModMul.Key = Key;
	ModMul.Op = ECCB_StatModifierOp::Mul;
	ModMul.Value = 2.0f;
	Modifiers.Add(ModMul);

	const float Result = FCCB_StatResolver::ResolveSingleStat(Key, 100.0f, Modifiers);
	TestNearlyEqual(TEXT("Formula (100 + 20) * 1.5 * 2 = 360"), Result, 360.0f, 1e-4f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StatResolverOverridePriorityTest,
	"CoreCombat.StatResolver.OverridePriority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StatResolverOverridePriorityTest::RunTest(const FString& Parameters)
{
	const ECCB_StatKey Key = ECCB_StatKey::Damage_Base;

	TArray<FCCB_StatModifier> Modifiers;

	// Arithmetic modifier
	FCCB_StatModifier ModAdd;
	ModAdd.Key = Key;
	ModAdd.Op = ECCB_StatModifierOp::Add;
	ModAdd.Value = 100.0f;
	Modifiers.Add(ModAdd);

	// Lower priority override
	FCCB_StatModifier LowOverride;
	LowOverride.Key = Key;
	LowOverride.Op = ECCB_StatModifierOp::Override;
	LowOverride.Value = 50.0f;
	LowOverride.Priority = 1;
	Modifiers.Add(LowOverride);

	// Higher priority override
	FCCB_StatModifier HighOverride;
	HighOverride.Key = Key;
	HighOverride.Op = ECCB_StatModifierOp::Override;
	HighOverride.Value = 75.0f;
	HighOverride.Priority = 10;
	Modifiers.Add(HighOverride);

	const float Result = FCCB_StatResolver::ResolveSingleStat(Key, 100.0f, Modifiers);
	TestNearlyEqual(TEXT("High priority override 75.0 wins over 50.0 and arithmetic 200.0"), Result, 75.0f, 1e-4f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StatResolverClampingTest,
	"CoreCombat.StatResolver.ClampingBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StatResolverClampingTest::RunTest(const FString& Parameters)
{
	// Recoil_Vertical metadata: Min = 0.0, Max = 100.0
	const ECCB_StatKey Key = ECCB_StatKey::Recoil_Vertical;
	const FCCB_StatMetadata* Meta = FCCB_StatRegistry::GetMetadata(Key);
	TestNotNull(TEXT("Recoil_Vertical metadata exists"), Meta);
	if (!Meta) return false;

	// Case 1: Negative clamp
	TArray<FCCB_StatModifier> SubMods;
	FCCB_StatModifier ModSub;
	ModSub.Key = Key;
	ModSub.Op = ECCB_StatModifierOp::Add;
	ModSub.Value = -500.0f;
	SubMods.Add(ModSub);

	const float ClampedMin = FCCB_StatResolver::ResolveSingleStat(Key, 10.0f, SubMods);
	TestEqual(TEXT("Negative recoil clamped to MinValue"), ClampedMin, Meta->MinValue);

	// Case 2: Max overflow clamp
	TArray<FCCB_StatModifier> HugeMods;
	FCCB_StatModifier ModHuge;
	ModHuge.Key = Key;
	ModHuge.Op = ECCB_StatModifierOp::Add;
	ModHuge.Value = 999999.0f;
	HugeMods.Add(ModHuge);

	const float ClampedMax = FCCB_StatResolver::ResolveSingleStat(Key, 10.0f, HugeMods);
	TestEqual(TEXT("Excess recoil clamped to MaxValue"), ClampedMax, Meta->MaxValue);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StatResolverConditionalLayerTest,
	"CoreCombat.StatResolver.ConditionalLayerEvaluation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StatResolverConditionalLayerTest::RunTest(const FString& Parameters)
{
	FCCB_DenseStatArray BaseValues;
	const ECCB_StatKey Key = ECCB_StatKey::Spread_Hip;
	BaseValues.Set(Key, 4.0f); // Base spread 4.0 degrees

	const FGameplayTag AdsTag = CCB_CoreTags::State_Ads;
	TestTrue(TEXT("AdsTag is valid"), AdsTag.IsValid());

	TArray<FCCB_StatModifier> AllModifiers;

	// Static modifier: -1.0 spread
	FCCB_StatModifier StaticMod;
	StaticMod.Key = Key;
	StaticMod.Op = ECCB_StatModifierOp::Add;
	StaticMod.Value = -1.0f;
	AllModifiers.Add(StaticMod);

	// Conditional modifier: -50% spread when Aiming (ADS)
	FCCB_StatModifier CondMod;
	CondMod.Key = Key;
	CondMod.Op = ECCB_StatModifierOp::AddPct;
	CondMod.Value = -0.5f;
	CondMod.ConditionTag = AdsTag;
	AllModifiers.Add(CondMod);

	// 1. Resolve Static Layer
	FCCB_DenseStatArray StaticStats;
	TArray<FCCB_StatModifier> ConditionalMods;
	FCCB_StatResolver::ResolveStaticLayer(BaseValues, AllModifiers, StaticStats, ConditionalMods);

	TestEqual(TEXT("Static layer has 1 conditional modifier"), ConditionalMods.Num(), 1);
	TestNearlyEqual(TEXT("Static layer resolved (4.0 - 1.0 = 3.0)"), StaticStats.Get(Key), 3.0f, 1e-4f);

	// 2. Evaluate Conditional Layer without Aiming tag
	FGameplayTagContainer InactiveTags;
	FCCB_DenseStatArray InactiveFinalStats;
	FCCB_StatResolver::EvaluateConditionalLayer(StaticStats, ConditionalMods, InactiveTags, InactiveFinalStats);
	TestNearlyEqual(TEXT("Inactive state remains static resolved 3.0"), InactiveFinalStats.Get(Key), 3.0f, 1e-4f);

	// 3. Evaluate Conditional Layer with Aiming tag
	FGameplayTagContainer ActiveTags;
	ActiveTags.AddTag(AdsTag);
	FCCB_DenseStatArray ActiveFinalStats;
	FCCB_StatResolver::EvaluateConditionalLayer(StaticStats, ConditionalMods, ActiveTags, ActiveFinalStats);
	TestNearlyEqual(TEXT("Active state resolves with -50% (3.0 * 0.5 = 1.5)"), ActiveFinalStats.Get(Key), 1.5f, 1e-4f);

	// 4. Create Snapshot
	const FCCB_ResolvedStatsSnapshot Snapshot = FCCB_StatResolver::CreateSnapshot(5, ActiveFinalStats);
	TestEqual(TEXT("Snapshot revision matches"), Snapshot.Revision, 5);
	TestNearlyEqual(TEXT("Snapshot value matches"), Snapshot.GetStat(Key), 1.5f, 1e-4f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StatResolverDeterminismTest,
	"CoreCombat.StatResolver.Determinism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StatResolverDeterminismTest::RunTest(const FString& Parameters)
{
	FCCB_DenseStatArray BaseValues;
	for (int32 i = 0; i < CCB_STAT_KEY_COUNT; ++i)
	{
		BaseValues.Values[i] = 10.0f + static_cast<float>(i);
	}

	TArray<FCCB_StatModifier> Modifiers;
	for (int32 i = 0; i < CCB_STAT_KEY_COUNT; ++i)
	{
		FCCB_StatModifier Mod;
		Mod.Key = static_cast<ECCB_StatKey>(i);
		Mod.Op = (i % 2 == 0) ? ECCB_StatModifierOp::Add : ECCB_StatModifierOp::AddPct;
		Mod.Value = static_cast<float>(i) * 0.1f;
		Modifiers.Add(Mod);
	}

	FCCB_DenseStatArray BaselineStats;
	TArray<FCCB_StatModifier> CondMods;
	FCCB_StatResolver::ResolveStaticLayer(BaseValues, Modifiers, BaselineStats, CondMods);

	// Run 1000 repetitions and check bit-exact equality
	for (int32 Iter = 0; Iter < 1000; ++Iter)
	{
		FCCB_DenseStatArray IterStats;
		TArray<FCCB_StatModifier> IterCondMods;
		FCCB_StatResolver::ResolveStaticLayer(BaseValues, Modifiers, IterStats, IterCondMods);

		for (int32 KeyIdx = 0; KeyIdx < CCB_STAT_KEY_COUNT; ++KeyIdx)
		{
			if (IterStats.Values[KeyIdx] != BaselineStats.Values[KeyIdx])
			{
				TestTrue(TEXT("Deterministic exact match failed across iterations"), false);
				return false;
			}
		}
	}

	TestTrue(TEXT("1000 iterations produced 100% bit-exact results"), true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
