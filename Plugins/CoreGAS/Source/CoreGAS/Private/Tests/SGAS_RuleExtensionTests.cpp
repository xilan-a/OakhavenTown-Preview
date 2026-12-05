// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Data/SGAS_TagRegistry.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Subsystems/SGAS_SimulationSubsystem.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Types/CGAS_Tags.h"
#include "Types/SGAS_StatTypes.h"
#include "Types/SGAS_ThresholdTypes.h"
#include "UObject/Package.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace SGAS_RuleExtTest
{
	struct FScopedDefaultConfig
	{
		FScopedDefaultConfig()
		{
			FCGAS_FeatureConfig DefaultCfg;
			UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(DefaultCfg);
		}
		~FScopedDefaultConfig()
		{
			UCGAS_DeveloperSettings::ClearRuntimeConfigOverride();
		}
	};

	struct FFixture
	{
		FScopedDefaultConfig ConfigGuard;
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
				FSGAS_StatConfig HungerCfg;
				HungerCfg.MaxValue = 255;
				HungerCfg.DefaultValue = 100;
				HungerCfg.DecayPerMinute = -60.f; // -1/sec
				StatReg->StatConfigs.Add(ESGAS_Stat::Hunger, HungerCfg);

				FSGAS_StatConfig MoodCfg;
				MoodCfg.MaxValue = 255;
				MoodCfg.DefaultValue = 100;
				MoodCfg.DecayPerMinute = 0.f;
				StatReg->StatConfigs.Add(ESGAS_Stat::Mood, MoodCfg);
				StatReg->SyncAndRebuildCache();
			}
			Component->StatRegistry = StatReg;

			TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(World);
			if (!TagReg) return false;
			{
				FSGAS_TagBinding B1;
				B1.Tag = CGAS_Tags::Sim::State::Hungry.GetTag();
				B1.Bit = 0;

				FSGAS_TagBinding B2;
				B2.Tag = CGAS_Tags::Sim::Trait::Shy.GetTag();
				B2.Bit = 1;

				TagReg->TagBindings = { B1, B2 };
				TagReg->RebuildRuntimeCache();
			}
			Component->TagRegistry = TagReg;
			Component->InitializeFromRegistry();

			return true;
		}
	};
}

// -----------------------------------------------------------------------------
// Test 1: RateModifier — 状态标签动态修正衰减速率倍率
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_RateModifierTest,
	"CoreGAS.SimGAS.Rules.RateModifier",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_RateModifierTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_RuleExtTest::FFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	const FGameplayTag HungryTag = CGAS_Tags::Sim::State::Hungry.GetTag();

	USGAS_StatThresholdRuleSet* RS = NewObject<USGAS_StatThresholdRuleSet>(F.WorldScope.GetWorld());
	if (!TestNotNull(TEXT("RuleSet"), RS)) return false;
	{
		FSGAS_RateModifierRule RateRule(ESGAS_Stat::Hunger, HungryTag, 2.0f);
		RS->RateModifierRules.Add(RateRule);
	}

	F.Component->ThresholdRuleSets.Add(RS);
	F.Component->BuildThresholdIndex();

	// 初始状态：未获得 HungryTag，速率倍率应为 1.0f
	TestEqual(TEXT("Initial rate multiplier is 1.0"), F.Component->ComputeRateMultiplier(ESGAS_Stat::Hunger), 1.0f);

	// 未加标签时衰减 1 秒：基础衰减 1/s，应扣减 1 点 (100 -> 99)
	F.Component->ApplyDecay(1.0f);
	TestEqual(TEXT("Normal decay hunger 100 -> 99"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(99));

	// 挂载条件标签
	F.Component->AddSimTag(HungryTag);
	TestTrue(TEXT("Condition tag added"), F.Component->HasTag(HungryTag));

	// 此时倍率应更新为 2.0f
	TestEqual(TEXT("Multiplier becomes 2.0 with condition tag"), F.Component->ComputeRateMultiplier(ESGAS_Stat::Hunger), 2.0f);

	// 再次衰减 1 秒：倍率为 2.0，每秒扣减 2 点 (99 -> 97)
	F.Component->ApplyDecay(1.0f);
	TestEqual(TEXT("Accelerated decay hunger 99 -> 97"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(97));

	// 移除标签后，恢复正常倍率 1.0f
	F.Component->ClearSimTagAllSources(HungryTag);
	TestFalse(TEXT("Condition tag removed"), F.Component->HasTag(HungryTag));
	TestEqual(TEXT("Multiplier recovers to 1.0"), F.Component->ComputeRateMultiplier(ESGAS_Stat::Hunger), 1.0f);

	// 再次衰减 1 秒：恢复扣减 1 点 (97 -> 96)
	F.Component->ApplyDecay(1.0f);
	TestEqual(TEXT("Decay recovers to normal 97 -> 96"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(96));

	return true;
}

// -----------------------------------------------------------------------------
// Test 2: EventImpulse — 即时数值冲击、饱和截断与广播事件
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_EventImpulseTest,
	"CoreGAS.SimGAS.Rules.EventImpulse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_EventImpulseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_RuleExtTest::FFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	// 注册原生委托监听
	int32 EventCount = 0;
	FGameplayTag LastStatTag;
	int32 LastDelta = 0;
	uint8 LastNewValue = 0;
	FName LastSource = NAME_None;

	F.Component->OnSimImpulseAppliedNative.AddLambda([&](FGameplayTag InStatTag, int32 InDelta, uint8 InNewValue, FName InSource)
	{
		++EventCount;
		LastStatTag = InStatTag;
		LastDelta = InDelta;
		LastNewValue = InNewValue;
		LastSource = InSource;
	});

	// 1. 标准数值冲击：-20 心情
	const FSGAS_StatId MoodId = FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Mood);
	const uint8 Result1 = F.Component->ApplySimImpulse(MoodId, -20, FSGAS_TagSource(FName(TEXT("QueueTimeout"))));
	TestEqual(TEXT("Impulse -20 applied (100 -> 80)"), Result1, static_cast<uint8>(80));
	TestEqual(TEXT("Component mood is 80"), F.Component->GetStat(ESGAS_Stat::Mood), static_cast<uint8>(80));
	TestEqual(TEXT("Delegate fired once"), EventCount, 1);
	TestEqual(TEXT("Delegate delta -20"), LastDelta, -20);
	TestEqual(TEXT("Delegate new value 80"), LastNewValue, static_cast<uint8>(80));
	TestEqual(TEXT("Delegate source name matches"), LastSource, FName(TEXT("QueueTimeout")));

	// 2. 饱和截断 (下界 0 钳制)
	const uint8 Result2 = F.Component->ApplySimImpulse(MoodId, -200);
	TestEqual(TEXT("Impulse clamped to 0"), Result2, static_cast<uint8>(0));
	TestEqual(TEXT("Component mood clamped to 0"), F.Component->GetStat(ESGAS_Stat::Mood), static_cast<uint8>(0));

	// 3. 饱和截断 (上界 Max=255 钳制)
	const uint8 Result3 = F.Component->ApplySimImpulseByEnum(ESGAS_Stat::Mood, 500, FName(TEXT("SuperBuff")));
	TestEqual(TEXT("Impulse clamped to Max 255"), Result3, static_cast<uint8>(255));
	TestEqual(TEXT("Component mood clamped to 255"), F.Component->GetStat(ESGAS_Stat::Mood), static_cast<uint8>(255));
	TestEqual(TEXT("Source matches SuperBuff"), LastSource, FName(TEXT("SuperBuff")));

	// 4. Tag 快捷方式调用
	const uint8 Result4 = F.Component->ApplySimImpulseByTag(MoodId.GetTag(), -55);
	TestEqual(TEXT("ApplySimImpulseByTag (255 - 55 = 200)"), Result4, static_cast<uint8>(200));
	TestEqual(TEXT("Component mood is 200"), F.Component->GetStat(ESGAS_Stat::Mood), static_cast<uint8>(200));

	return true;
}

// -----------------------------------------------------------------------------
// Test 3: GlobalFactor — 环境因子注入与子系统倍率联动
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_GlobalFactorTest,
	"CoreGAS.SimGAS.Rules.GlobalFactor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_GlobalFactorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_RuleExtTest::FScopedDefaultConfig ConfigGuard;
	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("World"), WorldScope.IsValid())) return false;
	UWorld* World = WorldScope.GetWorld();

	USGAS_SimulationSubsystem* Subsystem = World->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem)) return false;

	const FGameplayTag FactorTag = CGAS_Tags::Sim::Factor::Temperature.GetTag();
	const FGameplayTag HungryTag = CGAS_Tags::Sim::State::Hungry.GetTag();

	// 1. 测试子系统全局因子存取与清除
	TestEqual(TEXT("Unset factor returns default 1.0"), Subsystem->GetGlobalFactor(FactorTag, 1.0f), 1.0f);

	int32 FactorChangedCount = 0;
	FGameplayTag ChangedTag;
	float ChangedVal = 0.0f;
	Subsystem->OnGlobalFactorChangedNative.AddLambda([&](FGameplayTag InTag, float InVal)
	{
		++FactorChangedCount;
		ChangedTag = InTag;
		ChangedVal = InVal;
	});

	Subsystem->SetGlobalFactor(FactorTag, 1.5f);
	TestEqual(TEXT("Factor stored as 1.5"), Subsystem->GetGlobalFactor(FactorTag), 1.5f);
	TestEqual(TEXT("Factor changed event fired"), FactorChangedCount, 1);
	TestTrue(TEXT("Event tag matches"), ChangedTag == FactorTag);
	TestEqual(TEXT("Event value matches"), ChangedVal, 1.5f);

	// 2. 创建 World 下的 NPCComponent 并赋予环境规则
	AActor* Actor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;
	Actor->SetRole(ROLE_Authority);
	USGAS_NPCComponent* Comp = FCGAS_TestScaffold::AddSimNPCComponent(Actor);
	if (!TestNotNull(TEXT("Comp"), Comp)) return false;

	USGAS_StatRegistry* StatReg = FCGAS_TestScaffold::CreateTransientStatRegistry(World);
	if (!TestNotNull(TEXT("StatReg"), StatReg)) return false;
	{
		FSGAS_StatConfig HungerCfg;
		HungerCfg.MaxValue = 255;
		HungerCfg.DefaultValue = 100;
		HungerCfg.DecayPerMinute = -60.f;
		StatReg->StatConfigs.Add(ESGAS_Stat::Hunger, HungerCfg);
		StatReg->SyncAndRebuildCache();
	}
	Comp->StatRegistry = StatReg;

	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(World);
	if (!TestNotNull(TEXT("TagReg"), TagReg)) return false;
	{
		FSGAS_TagBinding B1;
		B1.Tag = HungryTag;
		B1.Bit = 0;
		TagReg->TagBindings = { B1 };
		TagReg->RebuildRuntimeCache();
	}
	Comp->TagRegistry = TagReg;
	Comp->InitializeFromRegistry();

	USGAS_StatThresholdRuleSet* RS = NewObject<USGAS_StatThresholdRuleSet>(World);
	if (!TestNotNull(TEXT("RuleSet"), RS)) return false;
	{
		FSGAS_RateModifierRule RateRule(ESGAS_Stat::Hunger, HungryTag, 2.0f, FactorTag);
		RS->RateModifierRules.Add(RateRule);
	}
	Comp->ThresholdRuleSets.Add(RS);
	Comp->BuildThresholdIndex();

	// 未获得条件标签时：倍率为 1.0f
	TestEqual(TEXT("Without condition tag, multiplier is 1.0"), Comp->ComputeRateMultiplier(ESGAS_Stat::Hunger), 1.0f);

	// 挂载条件标签后：倍率 = RateMultiplier (2.0) * Factor (1.5) = 3.0f!
	Comp->AddSimTag(HungryTag);
	TestEqual(TEXT("Multiplier combined with factor is 2.0 * 1.5 = 3.0"), Comp->ComputeRateMultiplier(ESGAS_Stat::Hunger), 3.0f);

	// 动态调整环境因子为 2.0 -> 倍率 = 2.0 * 2.0 = 4.0f
	Subsystem->SetGlobalFactor(FactorTag, 2.0f);
	TestEqual(TEXT("Dynamically updated factor gives 2.0 * 2.0 = 4.0"), Comp->ComputeRateMultiplier(ESGAS_Stat::Hunger), 4.0f);

	// 清除环境因子 -> 默认 1.0 -> 倍率 = 2.0 * 1.0 = 2.0f
	Subsystem->ClearGlobalFactor(FactorTag);
	TestEqual(TEXT("Cleared factor defaults to 1.0 giving 2.0"), Comp->ComputeRateMultiplier(ESGAS_Stat::Hunger), 2.0f);

	return true;
}

// -----------------------------------------------------------------------------
// Test 4: DataValidationAndCycles — 环路检测与数据校验 (Editor-Only)
// -----------------------------------------------------------------------------
#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_RuleCycleValidationTest,
	"CoreGAS.SimGAS.Rules.DataValidationAndCycles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_RuleCycleValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag HungryTag = CGAS_Tags::Sim::State::Hungry.GetTag();
	const FGameplayTag ShyTag = CGAS_Tags::Sim::Trait::Shy.GetTag();
	const FGameplayTag FriendlyTag = CGAS_Tags::Sim::Trait::Friendly.GetTag();
	const FSGAS_StatId CustomWarmthId(CGAS_Tags::Sim::Stat::CustomWarmth.GetTag());

	// 1. 正常有效规则 (Hunger -> Hungry, Hungry -> Mood 衰减修正)：无环，应通过验证
	{
		USGAS_StatThresholdRuleSet* RS = NewObject<USGAS_StatThresholdRuleSet>(GetTransientPackage());

		FSGAS_StatThreshold TRule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::GreaterOrEqual, 200, 190, HungryTag);
		RS->ThresholdRules.Add(TRule);

		FSGAS_RateModifierRule RRule(ESGAS_Stat::Mood, HungryTag, 1.5f);
		RS->RateModifierRules.Add(RRule);

		FDataValidationContext Context;
		const EDataValidationResult Res = RS->IsDataValid(Context);
		TestEqual(TEXT("Independent acyclic rules should be Valid"), Res, EDataValidationResult::Valid);
	}

	// 2. 闭环反馈规则 (Hunger -> Hungry, Hungry -> Hunger 速率倍率)：构成 Hunger-Hungry-Hunger 有向环！
	{
		USGAS_StatThresholdRuleSet* RS = NewObject<USGAS_StatThresholdRuleSet>(GetTransientPackage());

		FSGAS_StatThreshold TRule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::GreaterOrEqual, 200, 190, HungryTag);
		RS->ThresholdRules.Add(TRule);

		FSGAS_RateModifierRule CycleRule(ESGAS_Stat::Hunger, HungryTag, 2.0f);
		RS->RateModifierRules.Add(CycleRule);

		FDataValidationContext Context;
		const EDataValidationResult Res = RS->IsDataValid(Context);
		TestEqual(TEXT("Cyclic dependency should be detected as Invalid"), Res, EDataValidationResult::Invalid);
	}

	// 3. 非法规则：负倍率
	{
		USGAS_StatThresholdRuleSet* RS = NewObject<USGAS_StatThresholdRuleSet>(GetTransientPackage());

		FSGAS_RateModifierRule BadRule(ESGAS_Stat::Mood, ShyTag, -0.5f);
		RS->RateModifierRules.Add(BadRule);

		FDataValidationContext Context;
		const EDataValidationResult Res = RS->IsDataValid(Context);
		TestEqual(TEXT("Negative rate multiplier should be Invalid"), Res, EDataValidationResult::Invalid);
	}

	// 4. 自定义 StatId 闭环反馈规则 (CustomWarmthId -> Friendly, Friendly -> CustomWarmthId 速率倍率)
	{
		USGAS_StatThresholdRuleSet* RS = NewObject<USGAS_StatThresholdRuleSet>(GetTransientPackage());

		FSGAS_StatThreshold TRule(CustomWarmthId, ESGAS_ThresholdComparison::GreaterOrEqual, 150, 140, FriendlyTag);
		RS->ThresholdRules.Add(TRule);

		FSGAS_RateModifierRule CycleRule(CustomWarmthId, FriendlyTag, 2.0f);
		RS->RateModifierRules.Add(CycleRule);

		FDataValidationContext Context;
		const EDataValidationResult Res = RS->IsDataValid(Context);
		TestEqual(TEXT("Custom StatId cyclic dependency should be detected as Invalid"), Res, EDataValidationResult::Invalid);
	}

	return true;
}
#endif // WITH_EDITOR

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_CustomStatRuleCacheAndEvaluationTest,
	"CoreGAS.SimGAS.RuleExtension.CustomStatRuleCacheAndEvaluation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_CustomStatRuleCacheAndEvaluationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("World"), WorldScope.IsValid())) return false;
	UWorld* World = WorldScope.GetWorld();

	USGAS_SimulationSubsystem* Sim = World->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Sim)) return false;

	USGAS_StatRegistry* Reg = FCGAS_TestScaffold::CreateTransientStatRegistry(World);
	if (!TestNotNull(TEXT("StatRegistry"), Reg)) return false;
	const FSGAS_StatId CustomStatId(CGAS_Tags::Sim::Stat::CustomWarmth.GetTag());
	FSGAS_StatConfig CustomCfg;
	CustomCfg.StatId = CustomStatId;
	CustomCfg.DefaultValue = 100;
	CustomCfg.MaxValue = 255;
	CustomCfg.DecayPerMinute = -60.0f;
	Reg->IdStatConfigs.Add(CustomStatId, CustomCfg);
	Reg->SyncAndRebuildCache();

	uint8 SlotIndex = static_cast<uint8>(INDEX_NONE);
	TestTrue(TEXT("Custom stat assigned slot"), Reg->TryGetSlotIndex(CustomStatId, SlotIndex));
	TestTrue(TEXT("Slot is in custom range 13..31"), SlotIndex >= FSGAS_RuntimeStats::NumLegacyStats && SlotIndex < FSGAS_RuntimeStats::NumStats);

	const FGameplayTag TargetTag = CGAS_Tags::Sim::Trait::Friendly.GetTag();
	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(World);
	if (!TestNotNull(TEXT("RuleSet"), RuleSet)) return false;
	FSGAS_StatThreshold Rule(CustomStatId, ESGAS_ThresholdComparison::LessOrEqual, 50, 60, TargetTag);
	RuleSet->ThresholdRules.Add(Rule);

	TSharedPtr<const FSGAS_CompiledRuleCache> Cache = Sim->GetOrCompileRuleCache({ RuleSet });
	if (!TestNotNull(TEXT("Rule cache compiled"), Cache.Get())) return false;

	TestTrue(TEXT("StatIdToRuleIndices contains CustomStatId"), Cache->StatIdToRuleIndices.Contains(CustomStatId));
	TestEqual(TEXT("StatIdToRuleIndices count for CustomStatId is 1"), Cache->StatIdToRuleIndices.FindRef(CustomStatId).Num(), 1);

	AActor* Actor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;
	Actor->SetRole(ROLE_Authority);
	USGAS_NPCComponent* Comp = FCGAS_TestScaffold::AddSimNPCComponent(Actor);
	if (!TestNotNull(TEXT("Comp"), Comp)) return false;

	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(World);
	if (!TestNotNull(TEXT("TagReg"), TagReg)) return false;
	TagReg->TagBindings.Reset();
	{
		FSGAS_TagBinding Binding;
		Binding.Tag = TargetTag;
		Binding.Bit = 0;
		TagReg->TagBindings.Add(Binding);
	}
	TagReg->RebuildRuntimeCache();

	Comp->StatRegistry = Reg;
	Comp->TagRegistry = TagReg;
	Comp->ThresholdRuleSets.Add(RuleSet);
	Comp->InitializeFromRegistry();
	Comp->BuildThresholdIndex();

	TestFalse(TEXT("Initially target tag not applied"), Comp->HasTag(TargetTag));

	// 改变自定义属性值进入阈值 (<= 50) -> 触发挂载标签
	Comp->SetStat(CustomStatId, 40);
	TestTrue(TEXT("Target tag applied via custom slot threshold"), Comp->HasTag(TargetTag));

	// 离开退出阈值 (> 60) -> 触发解除标签
	Comp->SetStat(CustomStatId, 75);
	TestFalse(TEXT("Target tag removed on threshold exit"), Comp->HasTag(TargetTag));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_CustomStatMultiRuleCollisionTest,
	"CoreGAS.SimGAS.RuleExtension.CustomStatMultiRuleCollision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_CustomStatMultiRuleCollisionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("World"), WorldScope.IsValid())) return false;
	UWorld* World = WorldScope.GetWorld();

	USGAS_SimulationSubsystem* Sim = World->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Sim)) return false;

	USGAS_StatRegistry* Reg = FCGAS_TestScaffold::CreateTransientStatRegistry(World);
	if (!TestNotNull(TEXT("StatRegistry"), Reg)) return false;
	const FSGAS_StatId CustomStatIdA(CGAS_Tags::Sim::Stat::CustomWarmth.GetTag());
	const FSGAS_StatId CustomStatIdB(CGAS_Tags::Sim::Stat::CustomSanity.GetTag());

	FSGAS_StatConfig CfgA;
	CfgA.StatId = CustomStatIdA;
	CfgA.DefaultValue = 100;
	CfgA.MaxValue = 255;
	CfgA.DecayPerMinute = -60.0f;
	Reg->IdStatConfigs.Add(CustomStatIdA, CfgA);

	FSGAS_StatConfig CfgB;
	CfgB.StatId = CustomStatIdB;
	CfgB.DefaultValue = 0;
	CfgB.MaxValue = 255;
	CfgB.DecayPerMinute = 60.0f;
	Reg->IdStatConfigs.Add(CustomStatIdB, CfgB);
	Reg->SyncAndRebuildCache();

	uint8 SlotA = static_cast<uint8>(INDEX_NONE);
	uint8 SlotB = static_cast<uint8>(INDEX_NONE);
	TestTrue(TEXT("SlotA assigned"), Reg->TryGetSlotIndex(CustomStatIdA, SlotA));
	TestTrue(TEXT("SlotB assigned"), Reg->TryGetSlotIndex(CustomStatIdB, SlotB));
	TestNotEqual(TEXT("SlotA and SlotB differ"), SlotA, SlotB);

	const FGameplayTag SharedAlarmTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(World);
	if (!TestNotNull(TEXT("RuleSet"), RuleSet)) return false;
	FSGAS_StatThreshold RuleA(CustomStatIdA, ESGAS_ThresholdComparison::LessOrEqual, 50, 60, SharedAlarmTag);
	FSGAS_StatThreshold RuleB(CustomStatIdB, ESGAS_ThresholdComparison::GreaterOrEqual, 100, 80, SharedAlarmTag);
	RuleSet->ThresholdRules.Add(RuleA);
	RuleSet->ThresholdRules.Add(RuleB);

	TSharedPtr<const FSGAS_CompiledRuleCache> Cache = Sim->GetOrCompileRuleCache({ RuleSet });
	if (!TestNotNull(TEXT("Rule cache compiled"), Cache.Get())) return false;

	// 关键验证：两个不同的自定义 StatId 即使施加相同的 TagToApply，也不得在去重阶段互相覆盖
	TestEqual(TEXT("Both custom rules preserved without collision"), Cache->FlattenedRules.Num(), 2);
	TestTrue(TEXT("StatIdToRuleIndices has CustomStatIdA"), Cache->StatIdToRuleIndices.Contains(CustomStatIdA));
	TestTrue(TEXT("StatIdToRuleIndices has CustomStatIdB"), Cache->StatIdToRuleIndices.Contains(CustomStatIdB));

	AActor* Actor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Actor"), Actor)) return false;
	Actor->SetRole(ROLE_Authority);
	USGAS_NPCComponent* Comp = FCGAS_TestScaffold::AddSimNPCComponent(Actor);
	if (!TestNotNull(TEXT("Comp"), Comp)) return false;

	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(World);
	if (!TestNotNull(TEXT("TagReg"), TagReg)) return false;
	TagReg->TagBindings.Reset();
	{
		FSGAS_TagBinding Binding;
		Binding.Tag = SharedAlarmTag;
		Binding.Bit = 0;
		TagReg->TagBindings.Add(Binding);
	}
	TagReg->RebuildRuntimeCache();

	Comp->StatRegistry = Reg;
	Comp->TagRegistry = TagReg;
	Comp->ThresholdRuleSets.Add(RuleSet);
	Comp->InitializeFromRegistry();
	Comp->BuildThresholdIndex();

	TestFalse(TEXT("Alarm tag initially inactive"), Comp->HasTag(SharedAlarmTag));

	// 触发规则 A (Warmth <= 50)
	Comp->SetStat(CustomStatIdA, 40);
	TestTrue(TEXT("Alarm tag applied via Rule A"), Comp->HasTag(SharedAlarmTag));

	// 触发规则 B (Sanity >= 100)
	Comp->SetStat(CustomStatIdB, 120);
	TestTrue(TEXT("Alarm tag remains applied when both rules active"), Comp->HasTag(SharedAlarmTag));

	// 规则 A 退出 (Warmth > 60)，但规则 B 仍激活 -> 标签必须保持挂载
	Comp->SetStat(CustomStatIdA, 80);
	TestTrue(TEXT("Alarm tag remains applied via Rule B"), Comp->HasTag(SharedAlarmTag));

	// 规则 B 退出 (Sanity < 80) -> 两条规则皆失效，标签移除
	Comp->SetStat(CustomStatIdB, 50);
	TestFalse(TEXT("Alarm tag removed when both rules inactive"), Comp->HasTag(SharedAlarmTag));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentSlotOutOfBoundsDefenseTest,
	"CoreGAS.SimGAS.NPCComponent.SlotOutOfBoundsDefense",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentSlotOutOfBoundsDefenseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_RuleExtTest::FFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	const FGameplayTag HungryTag = CGAS_Tags::Sim::State::Hungry.GetTag();
	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(F.WorldScope.GetWorld());
	if (!TestNotNull(TEXT("RuleSet"), RuleSet)) return false;
	RuleSet->ThresholdRules.Add(FSGAS_StatThreshold(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::LessOrEqual, 50, 60, HungryTag));

	F.Component->ThresholdRuleSets.Add(RuleSet);
	F.Component->BuildThresholdIndex();
	F.Component->SetStat(ESGAS_Stat::Hunger, 100);
	TestFalse(TEXT("HungryTag initially off at Hunger=100"), F.Component->HasTag(HungryTag));

	// 验证越界槽位索引调用不会造成内存越界、崩溃或污染合法槽位与标签状态
	F.Component->EvaluateThresholdsForSlot(32);
	F.Component->EvaluateThresholdsForSlot(255);

	TestEqual(TEXT("Hunger slot remains uncorrupted after OOB evaluation"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(100));
	TestFalse(TEXT("HungryTag remains off after OOB evaluation"), F.Component->HasTag(HungryTag));

	// 验证合法槽位在越界防御后仍正常工作
	F.Component->SetStat(ESGAS_Stat::Hunger, 40);
	TestTrue(TEXT("Valid slot threshold still triggers normally after OOB defense"), F.Component->HasTag(HungryTag));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
