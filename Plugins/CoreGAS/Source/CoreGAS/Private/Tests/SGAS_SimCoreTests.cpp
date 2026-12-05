// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Solvers/SGAS_SimCore.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_TagRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Types/CGAS_Tags.h"
#include "UObject/Package.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SimCoreRuleStateTest,
	"CoreGAS.SimGAS.SimCore.ComputeRuleState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SimCoreRuleStateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FSGAS_StatThreshold Rule;
	Rule.StatId = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger);
	Rule.Stat = ESGAS_Stat::Hunger;
	Rule.EnterThreshold = 50;
	Rule.ExitThreshold = 40;

	// 1. GreaterOrEqual with hysteresis
	Rule.Comparison = ESGAS_ThresholdComparison::GreaterOrEqual;
	TestFalse(TEXT("GE: 49 when OFF -> false"), FSGAS_SimCore::ComputeRuleState(49, Rule, false));
	TestTrue(TEXT("GE: 50 when OFF -> true"), FSGAS_SimCore::ComputeRuleState(50, Rule, false));
	TestTrue(TEXT("GE: 45 when ON -> true"), FSGAS_SimCore::ComputeRuleState(45, Rule, true));
	TestFalse(TEXT("GE: 39 when ON -> false"), FSGAS_SimCore::ComputeRuleState(39, Rule, true));

	// 2. LessOrEqual with hysteresis
	Rule.EnterThreshold = 40;
	Rule.ExitThreshold = 50;
	Rule.Comparison = ESGAS_ThresholdComparison::LessOrEqual;
	TestFalse(TEXT("LE: 41 when OFF -> false"), FSGAS_SimCore::ComputeRuleState(41, Rule, false));
	TestTrue(TEXT("LE: 40 when OFF -> true"), FSGAS_SimCore::ComputeRuleState(40, Rule, false));
	TestTrue(TEXT("LE: 45 when ON -> true"), FSGAS_SimCore::ComputeRuleState(45, Rule, true));
	TestFalse(TEXT("LE: 51 when ON -> false"), FSGAS_SimCore::ComputeRuleState(51, Rule, true));

	// 3. Greater
	Rule.EnterThreshold = 50;
	Rule.ExitThreshold = 50;
	Rule.Comparison = ESGAS_ThresholdComparison::Greater;
	TestFalse(TEXT("Greater: 50 -> false"), FSGAS_SimCore::ComputeRuleState(50, Rule, false));
	TestTrue(TEXT("Greater: 51 -> true"), FSGAS_SimCore::ComputeRuleState(51, Rule, false));

	// 4. Less
	Rule.Comparison = ESGAS_ThresholdComparison::Less;
	TestFalse(TEXT("Less: 50 -> false"), FSGAS_SimCore::ComputeRuleState(50, Rule, false));
	TestTrue(TEXT("Less: 49 -> true"), FSGAS_SimCore::ComputeRuleState(49, Rule, false));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SimCoreRateMultiplierTest,
	"CoreGAS.SimGAS.SimCore.ComputeRateMultiplier",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SimCoreRateMultiplierTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USGAS_TagRegistry* TagReg = NewObject<USGAS_TagRegistry>(GetTransientPackage());
	if (!TestNotNull(TEXT("TagReg valid"), TagReg)) return false;

	const FGameplayTag TestTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	if (!TestTrue(TEXT("Brave tag valid"), TestTag.IsValid())) return false;

	TagReg->TagBindings.Reset();
	FSGAS_TagBinding Binding;
	Binding.Tag = TestTag;
	Binding.Bit = 0;
	TagReg->TagBindings.Add(Binding);
	TagReg->RebuildRuntimeCache();

	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(GetTransientPackage());
	if (!TestNotNull(TEXT("RuleSet valid"), RuleSet)) return false;

	FSGAS_RateModifierRule Rule;
	Rule.TargetStat = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Energy);
	Rule.TargetStatEnum = ESGAS_Stat::Energy;
	Rule.ConditionTag = TestTag;
	Rule.RateMultiplier = 2.5f;
	RuleSet->RateModifierRules.Add(Rule);

	TArray<TObjectPtr<USGAS_StatThresholdRuleSet>> RuleSets;
	RuleSets.Add(RuleSet);

	FSGAS_TagMask Mask;
	// 1. Tag not set -> 1.0f
	float Mult = FSGAS_SimCore::ComputeRateMultiplier(ESGAS_Stat::Energy, Mask, TagReg, RuleSets, 1.0f);
	TestEqual(TEXT("No tag active -> 1.0"), Mult, 1.0f);

	// 2. Tag set -> 2.5f
	Mask.Set(0);
	Mult = FSGAS_SimCore::ComputeRateMultiplier(ESGAS_Stat::Energy, Mask, TagReg, RuleSets, 1.0f);
	TestEqual(TEXT("Tag active -> 2.5"), Mult, 2.5f);

	// 3. Global rate factor = 2.0f
	RuleSet->RateModifierRules[0].GlobalFactorTag = CGAS_Tags::Sim::Factor::Temperature.GetTag();
	Mult = FSGAS_SimCore::ComputeRateMultiplier(ESGAS_Stat::Energy, Mask, TagReg, RuleSets, 2.0f);
	TestEqual(TEXT("Tag active + GlobalFactor -> 5.0"), Mult, 5.0f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SimCoreStepAndSimulateTest,
	"CoreGAS.SimGAS.SimCore.StepAndSimulate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SimCoreStepAndSimulateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USGAS_StatRegistry* StatReg = NewObject<USGAS_StatRegistry>(GetTransientPackage());
	if (!TestNotNull(TEXT("StatReg valid"), StatReg)) return false;

	// Setup Hunger decay: -60 per minute = -1.0 per second
	FSGAS_StatConfig HungerCfg;
	HungerCfg.DecayPerMinute = -60.0f;
	HungerCfg.DefaultValue = 100;
	HungerCfg.MaxValue = 255;
	StatReg->StatConfigs.Add(ESGAS_Stat::Hunger, HungerCfg);
	StatReg->SyncAndRebuildCache();

	USGAS_TagRegistry* TagReg = NewObject<USGAS_TagRegistry>(GetTransientPackage());
	if (!TestNotNull(TEXT("TagReg valid"), TagReg)) return false;
	TagReg->TagBindings.Reset();
	TagReg->RebuildRuntimeCache();

	TArray<TObjectPtr<USGAS_StatThresholdRuleSet>> RuleSets;

	// 1. Step test
	FSGAS_SimSnapshot Snapshot;
	Snapshot.Stats.SetStat(ESGAS_Stat::Hunger, 100);

	FSGAS_SimCore::Step(Snapshot, 5.0f, StatReg, RuleSets, TagReg);
	TestEqual(TEXT("Step 5s Hunger: 100 -> 95"), Snapshot.Stats.GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(95));
	TestEqual(TEXT("Timestamp advanced to 5.0s"), Snapshot.Timestamp, 5.0f);
	TestTrue(TEXT("Transition event recorded"), Snapshot.TransitionEvents.Num() > 0);

	// 2. Continuous Simulate test
	FSGAS_SimSnapshot InitialState;
	InitialState.Stats.SetStat(ESGAS_Stat::Hunger, 100);

	FSGAS_SimTrajectory Trajectory = FSGAS_SimCore::Simulate(InitialState, 10.0f, 1.0f, StatReg, RuleSets, TagReg);
	TestEqual(TEXT("Total step count = 10"), Trajectory.TotalStepCount, 10);
	TestEqual(TEXT("Total simulated duration = 10.0s"), Trajectory.TotalSimulatedSeconds, 10.0f);
	TestEqual(TEXT("Snapshots count = 11 (T=0..10)"), Trajectory.Snapshots.Num(), 11);
	TestEqual(TEXT("Final snapshot Hunger = 90"), Trajectory.Snapshots.Last().Stats.GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(90));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
