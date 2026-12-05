// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Data/SGAS_TagRegistry.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Types/CGAS_Tags.h"
#include "Types/SGAS_ThresholdTypes.h"
#include "UObject/Package.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace SGAS_ThresholdTest
{
	struct FFixture
	{
		FCGAS_TestWorldScope WorldScope;
		AActor* Actor = nullptr;
		USGAS_NPCComponent* Component = nullptr;
		USGAS_StatRegistry* StatReg = nullptr;
		USGAS_TagRegistry* TagReg = nullptr;

		bool Build()
		{
			if (!WorldScope.IsValid()) return false;
			UWorld* World = WorldScope.GetWorld();

			Actor = World->SpawnActor<AActor>();
			if (!Actor) return false;
			Actor->SetRole(ROLE_Authority);

			Component = FCGAS_TestScaffold::AddSimNPCComponent(Actor);
			if (!Component) return false;

			StatReg = FCGAS_TestScaffold::CreateTransientStatRegistry(World);
			if (!StatReg) return false;
			{
				FSGAS_StatConfig Cfg;
				Cfg.MaxValue = 255;
				Cfg.DefaultValue = 100;
				StatReg->StatConfigs.Add(ESGAS_Stat::Hunger, Cfg);
				StatReg->StatConfigs.Add(ESGAS_Stat::Mood, Cfg);
				StatReg->SyncAndRebuildCache();
			}
			Component->StatRegistry = StatReg;

			TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(World);
			if (!TagReg) return false;
			TagReg->TagBindings.Reset();
			{
				FSGAS_TagBinding BraveBind;
				BraveBind.Tag = CGAS_Tags::Sim::Trait::Brave.GetTag();
				BraveBind.Bit = 0;
				TagReg->TagBindings.Add(BraveBind);

				FSGAS_TagBinding FriendlyBind;
				FriendlyBind.Tag = CGAS_Tags::Sim::Trait::Friendly.GetTag();
				FriendlyBind.Bit = 1;
				TagReg->TagBindings.Add(FriendlyBind);
			}
			TagReg->RebuildRuntimeCache();
			Component->TagRegistry = TagReg;

			return true;
		}

		USGAS_StatThresholdRuleSet* MakeRuleSet() const
		{
			return NewObject<USGAS_StatThresholdRuleSet>(WorldScope.GetWorld());
		}

		void AddRuleSet(USGAS_StatThresholdRuleSet* RuleSet)
		{
			Component->ThresholdRuleSets.Add(RuleSet);
		}

		void Compile()
		{
			Component->BuildThresholdIndex();
			Component->EvaluateAllThresholds();
		}
	};
}

// -----------------------------------------------------------------------------
// Test 1: Basic — crossing the threshold flips the tag on/off (no Hysteresis).
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_ThresholdBasicTest,
	"CoreGAS.SimGAS.Threshold.Basic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_ThresholdBasicTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_ThresholdTest::FFixture F;
	if (!TestTrue(TEXT("Fixture build succeeded"), F.Build())) return false;

	const FGameplayTag HungryTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	if (!TestTrue(TEXT("CGAS_Tags::Sim::Trait::Brave must be valid"), HungryTag.IsValid())) return false;
	if (!TestNotEqual(TEXT("Brave tag mapped in TagRegistry"), F.TagReg->GetBitIndex(HungryTag), static_cast<int32>(INDEX_NONE))) return false;

	// Rule: Hunger >= 220 -> Brave (we reuse Brave as a stand-in tag for the test)
	USGAS_StatThresholdRuleSet* RS = F.MakeRuleSet();
	if (!TestNotNull(TEXT("RuleSet"), RS)) return false;
	{
		FSGAS_StatThreshold Rule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::GreaterOrEqual, 220, 220, HungryTag);
		RS->ThresholdRules.Add(Rule);
	}
	F.AddRuleSet(RS);
	F.Compile();

	// Pre: Hunger=100, tag should be off.
	F.Component->SetStat(ESGAS_Stat::Hunger, 100);
	TestFalse(TEXT("tag off below threshold"), F.Component->HasTag(HungryTag));

	// Cross: Hunger=220 -> tag on.
	F.Component->SetStat(ESGAS_Stat::Hunger, 220);
	TestTrue(TEXT("tag on at threshold"), F.Component->HasTag(HungryTag));

	// Stay above: Hunger=240 -> still on.
	F.Component->SetStat(ESGAS_Stat::Hunger, 240);
	TestTrue(TEXT("tag still on above"), F.Component->HasTag(HungryTag));

	// Drop just below: Hunger=219 -> tag off (no hysteresis).
	F.Component->SetStat(ESGAS_Stat::Hunger, 219);
	TestFalse(TEXT("tag off when dropping below"), F.Component->HasTag(HungryTag));

	return true;
}

// -----------------------------------------------------------------------------
// Test 2: Hysteresis — leaving the threshold needs to cross the dead-band.
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_ThresholdHysteresisTest,
	"CoreGAS.SimGAS.Threshold.Hysteresis",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_ThresholdHysteresisTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_ThresholdTest::FFixture F;
	if (!TestTrue(TEXT("Fixture build succeeded"), F.Build())) return false;

	const FGameplayTag HungryTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	if (!TestTrue(TEXT("CGAS_Tags::Sim::Trait::Brave must be valid"), HungryTag.IsValid())) return false;
	if (!TestNotEqual(TEXT("Brave tag mapped in TagRegistry"), F.TagReg->GetBitIndex(HungryTag), static_cast<int32>(INDEX_NONE))) return false;

	USGAS_StatThresholdRuleSet* RS = F.MakeRuleSet();
	if (!TestNotNull(TEXT("RuleSet"), RS)) return false;
	{
		FSGAS_StatThreshold Rule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::GreaterOrEqual, 220, 210, HungryTag);
		RS->ThresholdRules.Add(Rule);
	}
	F.AddRuleSet(RS);
	F.Compile();

	// Cross up: 220 -> on.
	F.Component->SetStat(ESGAS_Stat::Hunger, 220);
	TestTrue(TEXT("on at 220"), F.Component->HasTag(HungryTag));

	// 215 -> still on (within dead-band).
	F.Component->SetStat(ESGAS_Stat::Hunger, 215);
	TestTrue(TEXT("on at 215 (dead-band)"), F.Component->HasTag(HungryTag));

	// 211 -> still on.
	F.Component->SetStat(ESGAS_Stat::Hunger, 211);
	TestTrue(TEXT("on at 211 (dead-band)"), F.Component->HasTag(HungryTag));

	// 209 -> off (crossed exit boundary 210).
	F.Component->SetStat(ESGAS_Stat::Hunger, 209);
	TestFalse(TEXT("off at 209 (crossed exit)"), F.Component->HasTag(HungryTag));

	// Climb back to 215 (still below entry 220) -> stays off.
	F.Component->SetStat(ESGAS_Stat::Hunger, 215);
	TestFalse(TEXT("off at 215 (below entry, never re-armed)"), F.Component->HasTag(HungryTag));

	// 220 -> on again (entry condition met).
	F.Component->SetStat(ESGAS_Stat::Hunger, 220);
	TestTrue(TEXT("on at 220 second time"), F.Component->HasTag(HungryTag));

	return true;
}

// -----------------------------------------------------------------------------
// Test 3: Multi-RuleSet — two RuleSets with rules on the same stat both fire.
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_ThresholdMultiRuleSetTest,
	"CoreGAS.SimGAS.Threshold.MultiRuleSet",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_ThresholdMultiRuleSetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_ThresholdTest::FFixture F;
	if (!TestTrue(TEXT("Fixture build succeeded"), F.Build())) return false;

	const FGameplayTag TagA = CGAS_Tags::Sim::Trait::Brave.GetTag();
	const FGameplayTag TagB = CGAS_Tags::Sim::Trait::Friendly.GetTag();
	if (!TestTrue(TEXT("TagA valid"), TagA.IsValid())) return false;
	if (!TestTrue(TEXT("TagB valid"), TagB.IsValid())) return false;
	if (!TestNotEqual(TEXT("TagA mapped in registry"), F.TagReg->GetBitIndex(TagA), static_cast<int32>(INDEX_NONE))) return false;
	if (!TestNotEqual(TEXT("TagB mapped in registry"), F.TagReg->GetBitIndex(TagB), static_cast<int32>(INDEX_NONE))) return false;

	// RuleSet 1: Hunger >= 200 -> TagA
	USGAS_StatThresholdRuleSet* RS1 = F.MakeRuleSet();
	if (!TestNotNull(TEXT("RuleSet 1"), RS1)) return false;
	RS1->ThresholdRules.Add(FSGAS_StatThreshold(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::GreaterOrEqual, 200, 200, TagA));

	// RuleSet 2: Hunger >= 250 -> TagB (more severe)
	USGAS_StatThresholdRuleSet* RS2 = F.MakeRuleSet();
	if (!TestNotNull(TEXT("RuleSet 2"), RS2)) return false;
	RS2->ThresholdRules.Add(FSGAS_StatThreshold(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::GreaterOrEqual, 250, 250, TagB));

	F.AddRuleSet(RS1);
	F.AddRuleSet(RS2);
	F.Compile();

	// 100: neither
	F.Component->SetStat(ESGAS_Stat::Hunger, 100);
	TestFalse(TEXT("TagA off at 100"), F.Component->HasTag(TagA));
	TestFalse(TEXT("TagB off at 100"), F.Component->HasTag(TagB));

	// 220: only TagA
	F.Component->SetStat(ESGAS_Stat::Hunger, 220);
	TestTrue(TEXT("TagA on at 220"), F.Component->HasTag(TagA));
	TestFalse(TEXT("TagB off at 220"), F.Component->HasTag(TagB));

	// 250: both
	F.Component->SetStat(ESGAS_Stat::Hunger, 250);
	TestTrue(TEXT("TagA still on at 250"), F.Component->HasTag(TagA));
	TestTrue(TEXT("TagB on at 250"), F.Component->HasTag(TagB));

	// Drop to 240: TagB off, TagA still on
	F.Component->SetStat(ESGAS_Stat::Hunger, 240);
	TestTrue(TEXT("TagA still on at 240"), F.Component->HasTag(TagA));
	TestFalse(TEXT("TagB off at 240"), F.Component->HasTag(TagB));

	// Drop to 100: both off
	F.Component->SetStat(ESGAS_Stat::Hunger, 100);
	TestFalse(TEXT("TagA off at 100 (drop)"), F.Component->HasTag(TagA));
	TestFalse(TEXT("TagB off at 100 (drop)"), F.Component->HasTag(TagB));

	return true;
}

// -----------------------------------------------------------------------------
// Test 4: Same tag driven by different stats stays on until every source turns off.
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_ThresholdSameTagUnionTest,
	"CoreGAS.SimGAS.Threshold.SameTagUnion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_ThresholdSameTagUnionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_ThresholdTest::FFixture F;
	if (!TestTrue(TEXT("Fixture build succeeded"), F.Build())) return false;

	const FGameplayTag SharedTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	if (!TestTrue(TEXT("SharedTag valid"), SharedTag.IsValid())) return false;
	if (!TestNotEqual(TEXT("SharedTag mapped in registry"), F.TagReg->GetBitIndex(SharedTag), static_cast<int32>(INDEX_NONE))) return false;

	USGAS_StatThresholdRuleSet* RS1 = F.MakeRuleSet();
	if (!TestNotNull(TEXT("RuleSet 1"), RS1)) return false;
	RS1->ThresholdRules.Add(FSGAS_StatThreshold(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::GreaterOrEqual, 200, 200, SharedTag));

	USGAS_StatThresholdRuleSet* RS2 = F.MakeRuleSet();
	if (!TestNotNull(TEXT("RuleSet 2"), RS2)) return false;
	RS2->ThresholdRules.Add(FSGAS_StatThreshold(ESGAS_Stat::Mood, ESGAS_ThresholdComparison::GreaterOrEqual, 200, 200, SharedTag));

	F.AddRuleSet(RS1);
	F.AddRuleSet(RS2);
	F.Compile();

	F.Component->SetStat(ESGAS_Stat::Hunger, 220);
	TestTrue(TEXT("Shared tag on from Hunger"), F.Component->HasTag(SharedTag));

	F.Component->SetStat(ESGAS_Stat::Mood, 220);
	TestTrue(TEXT("Shared tag still on after Mood also activates"), F.Component->HasTag(SharedTag));

	F.Component->SetStat(ESGAS_Stat::Hunger, 100);
	TestTrue(TEXT("Shared tag remains on while Mood rule is active"), F.Component->HasTag(SharedTag));

	F.Component->SetStat(ESGAS_Stat::Mood, 100);
	TestFalse(TEXT("Shared tag off only after all rules turn off"), F.Component->HasTag(SharedTag));

	return true;
}

// -----------------------------------------------------------------------------
// Test 5: DataValidation — verify direction consistency checks and Sim.* namespace
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_ThresholdDataValidationTest,
	"CoreGAS.SimGAS.Threshold.DataValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_ThresholdDataValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag ValidTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	if (!TestTrue(TEXT("ValidTag must be valid"), ValidTag.IsValid())) return false;

	// 1. Valid rule (GTE, 200 enter, 190 exit)
	{
		FSGAS_StatThreshold Rule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::GreaterOrEqual, 200, 190, ValidTag);
		FString Error;
		TestTrue(TEXT("Valid GTE rule should pass"), Rule.IsValidRule(&Error));
	}

	// 2. Invalid GTE rule (exit > enter, e.g. 200 enter, 210 exit)
	{
		FSGAS_StatThreshold Rule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::GreaterOrEqual, 200, 210, ValidTag);
		FString Error;
		TestFalse(TEXT("GTE with Exit > Enter should fail"), Rule.IsValidRule(&Error));
		TestTrue(TEXT("Error message should mention ExitThreshold"), Error.Contains(TEXT("ExitThreshold")));
	}

	// 3. Valid LTE rule (LTE, 30 enter, 40 exit)
	{
		FSGAS_StatThreshold Rule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::LessOrEqual, 30, 40, ValidTag);
		FString Error;
		TestTrue(TEXT("Valid LTE rule should pass"), Rule.IsValidRule(&Error));
	}

	// 4. Invalid LTE rule (exit < enter, e.g. 30 enter, 20 exit)
	{
		FSGAS_StatThreshold Rule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::LessOrEqual, 30, 20, ValidTag);
		FString Error;
		TestFalse(TEXT("LTE with Exit < Enter should fail"), Rule.IsValidRule(&Error));
		TestTrue(TEXT("Error message should mention ExitThreshold"), Error.Contains(TEXT("ExitThreshold")));
	}

	// 5. Invalid tag
	{
		FSGAS_StatThreshold Rule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::GreaterOrEqual, 200, 190, FGameplayTag());
		FString Error;
		TestFalse(TEXT("Empty tag should fail"), Rule.IsValidRule(&Error));
	}

#if WITH_EDITOR
	// 6. Test USGAS_StatThresholdRuleSet::IsDataValid with DataValidationContext
	{
		USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(GetTransientPackage());
		FSGAS_StatThreshold BadRule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::GreaterOrEqual, 200, 210, ValidTag);
		RuleSet->ThresholdRules.Add(BadRule);

		FDataValidationContext Context;
		const EDataValidationResult ValResult = RuleSet->IsDataValid(Context);
		TestEqual(TEXT("RuleSet with inverted thresholds should be Invalid"), ValResult, EDataValidationResult::Invalid);
	}
#endif

	return true;
}

// -----------------------------------------------------------------------------
// Test 6: Anti-Jitter — hovering around threshold 100 times results in <= 2 tag flips
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_ThresholdAntiJitterTest,
	"CoreGAS.SimGAS.Threshold.AntiJitter100",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_ThresholdAntiJitterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_ThresholdTest::FFixture F;
	if (!TestTrue(TEXT("Fixture build succeeded"), F.Build())) return false;

	const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	if (!TestTrue(TEXT("BraveTag valid"), BraveTag.IsValid())) return false;
	if (!TestNotEqual(TEXT("BraveTag mapped in registry"), F.TagReg->GetBitIndex(BraveTag), static_cast<int32>(INDEX_NONE))) return false;

	USGAS_StatThresholdRuleSet* RS = F.MakeRuleSet();
	if (!TestNotNull(TEXT("RuleSet"), RS)) return false;
	{
		// GTE, Enter=200, Exit=190
		FSGAS_StatThreshold Rule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::GreaterOrEqual, 200, 190, BraveTag);
		RS->ThresholdRules.Add(Rule);
	}
	F.AddRuleSet(RS);
	F.Compile();

	int32 TagFlipCount = 0;
	F.Component->OnSimTagChangedNative.AddLambda([&TagFlipCount, BraveTag](FGameplayTag Tag, bool bAdded)
	{
		if (Tag == BraveTag)
		{
			++TagFlipCount;
		}
	});

	// Step 1: Start at 100 (off)
	F.Component->SetStat(ESGAS_Stat::Hunger, 100);
	TestEqual(TEXT("Initial flip count is 0"), TagFlipCount, 0);
	TestFalse(TEXT("Initially off"), F.Component->HasTag(BraveTag));

	// Step 2: Cross up into enter threshold (200) -> flips on (Flip #1)
	F.Component->SetStat(ESGAS_Stat::Hunger, 200);
	TestEqual(TEXT("Flip count is 1 after reaching 200"), TagFlipCount, 1);
	TestTrue(TEXT("Tag is on at 200"), F.Component->HasTag(BraveTag));

	// Step 3: Hover/jitter 100 times strictly within the dead-band [191, 199]
	for (int32 i = 0; i < 100; ++i)
	{
		const uint8 JitterVal = static_cast<uint8>(191 + (i % 9)); // 191..199
		F.Component->SetStat(ESGAS_Stat::Hunger, JitterVal);
		TestTrue(TEXT("Tag must remain on during deadband jitter"), F.Component->HasTag(BraveTag));
	}
	TestEqual(TEXT("Flip count must still be 1 after 100 deadband jitters"), TagFlipCount, 1);

	// Step 4: Drop below exit threshold (189) -> flips off (Flip #2)
	F.Component->SetStat(ESGAS_Stat::Hunger, 189);
	TestEqual(TEXT("Flip count is 2 after dropping below exit threshold"), TagFlipCount, 2);
	TestFalse(TEXT("Tag is off after dropping below exit"), F.Component->HasTag(BraveTag));

	// Step 5: Hover/jitter another 100 times in [191, 199] (below entry threshold 200)
	for (int32 i = 0; i < 100; ++i)
	{
		const uint8 JitterVal = static_cast<uint8>(191 + (i % 9));
		F.Component->SetStat(ESGAS_Stat::Hunger, JitterVal);
		TestFalse(TEXT("Tag must remain off during jitter below entry"), F.Component->HasTag(BraveTag));
	}
	TestEqual(TEXT("Flip count must still be 2 after 100 sub-entry jitters"), TagFlipCount, 2);

	// Total flips <= 2 requirement satisfied
	TestTrue(TEXT("Total Tag flip count <= 2 across 200 boundary jitters"), TagFlipCount <= 2);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
