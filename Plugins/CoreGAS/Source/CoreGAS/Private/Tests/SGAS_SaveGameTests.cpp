// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SGAS_NPCComponent.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_TagRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "SaveGame/SGAS_SaveGame.h"
#include "SaveGame/CGAS_SaveGame.h"
#include "Tests/CGAS_TestScaffold.h"
#include "Types/CGAS_Tags.h"
#include "Types/SGAS_StatTypes.h"
#include "Types/SGAS_TagTypes.h"
#include "Types/SGAS_ThresholdTypes.h"
#include "UObject/Package.h"

namespace SGAS_SaveTest
{
	struct FFixture
	{
		FCGAS_TestWorldScope WorldScope;
		AActor* Actor = nullptr;
		USGAS_NPCComponent* Component = nullptr;
		USGAS_StatRegistry* StatReg = nullptr;
		USGAS_TagRegistry* TagReg = nullptr;

		bool Build(FName Identifier)
		{
			if (!WorldScope.IsValid()) return false;
			UWorld* World = WorldScope.GetWorld();

			Actor = World->SpawnActor<AActor>();
			if (!Actor) return false;
			Actor->SetRole(ROLE_Authority);

			Component = FCGAS_TestScaffold::AddSimNPCComponent(Actor);
			if (!Component) return false;
			Component->SimNPCIdentifier = Identifier;

			StatReg = FCGAS_TestScaffold::CreateTransientStatRegistry(World);
			if (!StatReg) return false;
			{
				FSGAS_StatConfig Cfg;
				Cfg.MaxValue = 200;
				Cfg.DefaultValue = 0;
				StatReg->StatConfigs.Add(ESGAS_Stat::Hunger, Cfg);
			}
			{
				FSGAS_StatConfig Cfg;
				Cfg.MaxValue = 100;
				Cfg.DefaultValue = 0;
				StatReg->StatConfigs.Add(ESGAS_Stat::Mood, Cfg);
			}
			StatReg->SyncAndRebuildCache();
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
	};
}

// -----------------------------------------------------------------------------
// Test 1: full roundtrip — set stats + tags, capture, reset, apply, verify.
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SaveGameRoundtripTest,
	"CoreGAS.SimGAS.SaveGame.Roundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SaveGameRoundtripTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_SaveTest::FFixture F;
	if (!TestTrue(TEXT("Failed to build NPC fixture"), F.Build(FName(TEXT("Mary"))))) return false;

	// Seed stats.
	F.Component->SetStat(ESGAS_Stat::Hunger, 137);
	F.Component->SetStat(ESGAS_Stat::Mood, 42);

	// Seed native Brave tag (must be valid and mapped in registry).
	const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	if (!TestTrue(TEXT("BraveTag valid"), BraveTag.IsValid())) return false;
	if (!TestNotEqual(TEXT("BraveTag mapped in registry"), F.TagReg->GetBitIndex(BraveTag), static_cast<int32>(INDEX_NONE))) return false;
	F.Component->AddTag(BraveTag);
	TestTrue(TEXT("BraveTag active before capture"), F.Component->HasTag(BraveTag));

	// Capture into a SaveGame.
	USGAS_SaveGame* Save = NewObject<USGAS_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("SaveGame instance"), Save)) return false;
	const bool bCaptured = Save->CaptureFromComponent(F.Component);
	TestTrue(TEXT("CaptureFromComponent returns true"), bCaptured);
	TestEqual(TEXT("Entries count after capture"), Save->Entries.Num(), 1);

	// Verify entry contents directly.
	FSGAS_NPCSaveEntry CopiedEntry;
	const bool bFound = Save->FindEntry(F.Component->SimNPCIdentifier, CopiedEntry);
	TestTrue(TEXT("FindEntry by identifier"), bFound);
	TestEqual(TEXT("Entry Hunger"), CopiedEntry.RuntimeStats.GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(137));
	TestEqual(TEXT("Entry Mood"), CopiedEntry.RuntimeStats.GetStat(ESGAS_Stat::Mood), static_cast<uint8>(42));

	// Reset live state, then apply from the save.
	F.Component->SetStat(ESGAS_Stat::Hunger, 0);
	F.Component->SetStat(ESGAS_Stat::Mood, 0);
	F.Component->RemoveTag(BraveTag);
	TestFalse(TEXT("BraveTag cleared before restore"), F.Component->HasTag(BraveTag));

	const bool bApplied = Save->ApplyToComponent(F.Component);
	TestTrue(TEXT("ApplyToComponent returns true"), bApplied);

	TestEqual(TEXT("Hunger restored"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(137));
	TestEqual(TEXT("Mood restored"), F.Component->GetStat(ESGAS_Stat::Mood), static_cast<uint8>(42));
	TestTrue(TEXT("Brave tag restored"), F.Component->HasTag(BraveTag));

	return true;
}

// -----------------------------------------------------------------------------
// Test 2: identifier filtering — components with NAME_None must NOT be saved.
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SaveGameIdentifierFilterTest,
	"CoreGAS.SimGAS.SaveGame.IdentifierFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SaveGameIdentifierFilterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_SaveTest::FFixture Persistent;
	if (!TestTrue(TEXT("Persistent fixture"), Persistent.Build(FName(TEXT("John"))))) return false;

	SGAS_SaveTest::FFixture Transient;
	if (!TestTrue(TEXT("Transient fixture"), Transient.Build(NAME_None))) return false;

	Persistent.Component->SetStat(ESGAS_Stat::Hunger, 50);
	Transient.Component->SetStat(ESGAS_Stat::Hunger, 99);

	USGAS_SaveGame* Save = NewObject<USGAS_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("SaveGame"), Save)) return false;

	const bool bCapPersist = Save->CaptureFromComponent(Persistent.Component);
	const bool bCapTrans = Save->CaptureFromComponent(Transient.Component);

	TestTrue(TEXT("Persistent NPC captured"), bCapPersist);
	TestFalse(TEXT("Transient NPC NOT captured"), bCapTrans);
	TestEqual(TEXT("Only persistent in entries"), Save->Entries.Num(), 1);
	if (Save->Entries.Num() == 1)
	{
		TestEqual(TEXT("Entry identifier matches"), Save->Entries[0].SimNPCIdentifier, FName(TEXT("John")));
	}

	return true;
}

// -----------------------------------------------------------------------------
// Test 3: RestoreState — atomic stat+tag overwrite + diff broadcast.
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SaveGameRestoreStateTest,
	"CoreGAS.SimGAS.SaveGame.RestoreState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SaveGameRestoreStateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_SaveTest::FFixture F;
	if (!TestTrue(TEXT("Fixture build"), F.Build(FName(TEXT("Elena"))))) return false;

	// Start from defaults (all zero), no tag.
	TestEqual(TEXT("Initial Hunger == 0"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(0));

	// Build a target state: Hunger=200, Mood=80, plus bit 0 (CGAS_Tags::Sim::Trait::Brave).
	if (!TestTrue(TEXT("TagRegistry has bit 0 mapped"), F.TagReg->GetMappedTagCount() >= 1 && F.TagReg->GetTagByBit(0).IsValid())) return false;

	FSGAS_RuntimeStats TargetStats;
	TargetStats.SetStat(ESGAS_Stat::Hunger, 200);
	TargetStats.SetStat(ESGAS_Stat::Mood, 80);

	FSGAS_TagMask TargetMask;
	TargetMask.Set(0);

	// Record stat and tag broadcasts.
	int32 StatBroadcastCount = 0;
	F.Component->OnStatChangedNative.AddLambda(
		[&StatBroadcastCount](ESGAS_Stat, uint8, uint8) { ++StatBroadcastCount; });

	int32 TagBroadcastCount = 0;
	F.Component->OnTagChangedNative.AddLambda(
		[&TagBroadcastCount](FGameplayTag, bool) { ++TagBroadcastCount; });

	F.Component->RestoreState(TargetStats, TargetMask);

	// Stats: 2 differing bytes (Hunger, Mood) -> 2 broadcasts.
	TestEqual(TEXT("Hunger after restore"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(200));
	TestEqual(TEXT("Mood after restore"), F.Component->GetStat(ESGAS_Stat::Mood), static_cast<uint8>(80));
	TestEqual(TEXT("StatBroadcastCount"), StatBroadcastCount, 2);
	TestEqual(TEXT("TagBroadcastCount when bit 0 is mapped"), TagBroadcastCount, 1);

	// Calling RestoreState with the same state again should NOT broadcast (no diff).
	const int32 StatCountBefore = StatBroadcastCount;
	const int32 TagCountBefore = TagBroadcastCount;
	F.Component->RestoreState(TargetStats, TargetMask);
	TestEqual(TEXT("No stat re-broadcast on identical apply"), StatBroadcastCount, StatCountBefore);
	TestEqual(TEXT("No tag re-broadcast on identical apply"), TagBroadcastCount, TagCountBefore);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SaveGameCaptureFromWorldClearsStaleEntriesTest,
	"CoreGAS.SimGAS.SaveGame.CaptureFromWorldClearsStaleEntries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SaveGameCaptureFromWorldClearsStaleEntriesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("World"), WorldScope.IsValid())) return false;

	USGAS_SaveGame* Save = NewObject<USGAS_SaveGame>(GetTransientPackage());
	if (!TestNotNull(TEXT("SaveGame"), Save)) return false;

	FSGAS_NPCSaveEntry StaleEntry;
	StaleEntry.SimNPCIdentifier = FName(TEXT("StaleNPC"));
	Save->Entries.Add(StaleEntry);

	const int32 CapturedCount = Save->CaptureFromWorld(WorldScope.GetWorld());
	TestEqual(TEXT("No SimGAS NPCs captured"), CapturedCount, 0);
	TestEqual(TEXT("Stale SimGAS entries cleared"), Save->Entries.Num(), 0);

	return true;
}

// -----------------------------------------------------------------------------
// Test 5: SimTagRebuildAndMigration — 纯 Tag 列表还原、位图索引重映射与废弃标签平滑降级
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SaveGameTagRebuildAndMigrationTest,
	"CoreGAS.SimGAS.SaveGame.TagRebuildAndMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SaveGameTagRebuildAndMigrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag ActiveAlphaTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	const FGameplayTag ActiveBetaTag = CGAS_Tags::Sim::Trait::Friendly.GetTag();
	const FGameplayTag DeprecatedTag = CGAS_Tags::Sim::Trait::Shy.GetTag();
	const FGameplayTag UnregisteredTag = CGAS_Tags::Sim::Identity::Villager.GetTag();

	// 1. 构建源 Fixture 并配置 TagRegistry
	SGAS_SaveTest::FFixture FSource;
	if (!TestTrue(TEXT("Source fixture"), FSource.Build(FName(TEXT("TestNPC_Source"))))) return false;

	// 清空并配置显式 TagBindings
	FSource.TagReg->TagBindings.Reset();
	{
		FSGAS_TagBinding BindingA;
		BindingA.Tag = ActiveAlphaTag;
		BindingA.Bit = 3;
		FSource.TagReg->TagBindings.Add(BindingA);

		FSGAS_TagBinding BindingB;
		BindingB.Tag = ActiveBetaTag;
		BindingB.Bit = 7;
		FSource.TagReg->TagBindings.Add(BindingB);

		FSGAS_TagBinding BindingDep;
		BindingDep.Tag = DeprecatedTag;
		BindingDep.Bit = 11;
		BindingDep.bDeprecated = true;
		FSource.TagReg->TagBindings.Add(BindingDep);
	}
	FSource.TagReg->RebuildRuntimeCache();

	// 激活 Alpha 与 Beta
	FSource.Component->AddTag(ActiveAlphaTag);
	FSource.Component->AddTag(ActiveBetaTag);
	FSource.Component->SetStat(ESGAS_Stat::Hunger, 88);

	// 2. 捕获到快照
	FCGAS_AttributeSnapshot Snap;
	const bool bCapOk = UCGAS_SaveGame::CaptureFromSimComponent(FSource.Component, Snap);
	TestTrue(TEXT("CaptureFromSimComponent succeeded"), bCapOk);
	TestTrue(TEXT("SimStateTags contains Alpha"), Snap.SimStateTags.Contains(ActiveAlphaTag));
	TestTrue(TEXT("SimStateTags contains Beta"), Snap.SimStateTags.Contains(ActiveBetaTag));

	// 3. 模拟存档迁移场景：存档中额外带有废弃标签与未知标签
	Snap.SimStateTags.Add(DeprecatedTag);
	Snap.SimStateTags.Add(UnregisteredTag);

	// 4. 目标 1：同版本 TagRegistry，测试废弃标签与未注册标签平滑忽略
	SGAS_SaveTest::FFixture FTarget1;
	if (!TestTrue(TEXT("Target1 fixture"), FTarget1.Build(FName(TEXT("TestNPC_Target1"))))) return false;
	FTarget1.Component->TagRegistry = FSource.TagReg; // 共享同一 Registry

	const bool bApply1 = UCGAS_SaveGame::ApplyToSimComponent(FTarget1.Component, Snap);
	TestTrue(TEXT("ApplyToSimComponent Target1 succeeded"), bApply1);
	TestEqual(TEXT("Target1 Hunger restored"), FTarget1.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(88));
	TestTrue(TEXT("Target1 Alpha restored"), FTarget1.Component->HasTag(ActiveAlphaTag));
	TestTrue(TEXT("Target1 Beta restored"), FTarget1.Component->HasTag(ActiveBetaTag));
	TestFalse(TEXT("Target1 Deprecated tag ignored"), FTarget1.Component->HasTag(DeprecatedTag));
	TestFalse(TEXT("Target1 Unregistered tag ignored"), FTarget1.Component->HasTag(UnregisteredTag));

	// 5. 目标 2：新版本 TagRegistry（位索引发生变动），测试按 Tag 名动态重建位掩码
	SGAS_SaveTest::FFixture FTarget2;
	if (!TestTrue(TEXT("Target2 fixture"), FTarget2.Build(FName(TEXT("TestNPC_Target2"))))) return false;
	FTarget2.TagReg->TagBindings.Reset();
	{
		// 在新版本中，Alpha 变更为 Bit 14，Beta 变更为 Bit 22
		FSGAS_TagBinding ReboundA;
		ReboundA.Tag = ActiveAlphaTag;
		ReboundA.Bit = 14;
		FTarget2.TagReg->TagBindings.Add(ReboundA);

		FSGAS_TagBinding ReboundB;
		ReboundB.Tag = ActiveBetaTag;
		ReboundB.Bit = 22;
		FTarget2.TagReg->TagBindings.Add(ReboundB);
	}
	FTarget2.TagReg->RebuildRuntimeCache();

	const bool bApply2 = UCGAS_SaveGame::ApplyToSimComponent(FTarget2.Component, Snap);
	TestTrue(TEXT("ApplyToSimComponent Target2 succeeded with new bit layout"), bApply2);
	TestTrue(TEXT("Target2 Alpha resolved correctly under bit 14"), FTarget2.Component->HasTag(ActiveAlphaTag));
	TestTrue(TEXT("Target2 Beta resolved correctly under bit 22"), FTarget2.Component->HasTag(ActiveBetaTag));

	// 验证在 Target2 中，位映射已准确指向新索引
	TestEqual(TEXT("Bit 14 maps to Alpha"), FTarget2.TagReg->GetBitIndex(ActiveAlphaTag), 14);
	TestEqual(TEXT("Bit 22 maps to Beta"), FTarget2.TagReg->GetBitIndex(ActiveBetaTag), 22);

	return true;
}

/**
 * 6. 验证在 TagMask 相同情况下读档恢复仍能保证 TagSourceMap 彻底重构 (P0-2 鲁棒性验证)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCGAS_SimSaveGameIdenticalMaskTest,
	"CoreGAS.SimGAS.SaveGame.IdenticalTagMaskRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCGAS_SimSaveGameIdenticalMaskTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FGameplayTag ActiveAlphaTag = CGAS_Tags::Sim::Trait::Brave.GetTag();

	SGAS_SaveTest::FFixture F;
	if (!TestTrue(TEXT("Fixture build"), F.Build(FName(TEXT("TestNPC_IdenticalMask"))))) return false;

	F.TagReg->TagBindings.Reset();
	{
		FSGAS_TagBinding BindA;
		BindA.Tag = ActiveAlphaTag;
		BindA.Bit = 3;
		F.TagReg->TagBindings.Add(BindA);
	}
	F.TagReg->RebuildRuntimeCache();

	// 1. 设置组件带有 ActiveAlphaTag 且包含临时外部来源
	static const FSGAS_TagSource TempSource(FName(TEXT("StaleTempSource")));
	F.Component->AddSimTag(ActiveAlphaTag, TempSource);
	TestTrue(TEXT("Component has Alpha tag initially"), F.Component->HasTag(ActiveAlphaTag));
	TestEqual(TEXT("Alpha has TempSource"), F.Component->GetSimTagSourceCountFor(ActiveAlphaTag, TempSource), 1);

	// 2. 构造一个具有相同 TagMask 的快照 (仅含 Alpha)
	FCGAS_AttributeSnapshot Snap;
	Snap.SimStateTags.Add(ActiveAlphaTag);
	Snap.LastSimTime = 120.0;

	// 3. 执行恢复：虽然 TagMask 保持相同，但 TagSourceMap 必须被干净重建，StaleTempSource 必须被清除
	const bool bApplied = UCGAS_SaveGame::ApplyToSimComponent(F.Component, Snap);
	TestTrue(TEXT("ApplyToSimComponent succeeded"), bApplied);
	TestTrue(TEXT("Component still has Alpha tag"), F.Component->HasTag(ActiveAlphaTag));
	TestEqual(TEXT("StaleTempSource cleanly purged from TagSourceMap"), F.Component->GetSimTagSourceCountFor(ActiveAlphaTag, TempSource), 0);
	static const FSGAS_TagSource SaveGameSource(FName(TEXT("SaveGame")));
	TestEqual(TEXT("Alpha tag correctly owned by SaveGame source"), F.Component->GetSimTagSourceCountFor(ActiveAlphaTag, SaveGameSource), 1);

	return true;
}

// -----------------------------------------------------------------------------
// Test 9: RestoreState — 迟滞区间状态保持与无主标签清理 (P0-2 Fix 验收)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SaveGameRestoreHysteresisDeadBandTest,
	"CoreGAS.SimGAS.SaveGame.RestoreHysteresisDeadBand",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SaveGameRestoreHysteresisDeadBandTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_SaveTest::FFixture F;
	if (!TestTrue(TEXT("Fixture build"), F.Build(FName(TEXT("HysteresisTestActor"))))) return false;

	const FGameplayTag HungryTag = CGAS_Tags::Sim::State::Hungry.GetTag();
	if (!TestTrue(TEXT("HungryTag valid"), HungryTag.IsValid())) return false;

	F.TagReg->TagBindings.Reset();
	{
		FSGAS_TagBinding Bind;
		Bind.Tag = HungryTag;
		Bind.Bit = 0;
		F.TagReg->TagBindings.Add(Bind);
	}
	F.TagReg->RebuildRuntimeCache();

	// 配置规则：Hunger <= 30 进入 (挂 HungryTag)，Hunger > 40 退出 (移除 HungryTag)
	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(F.WorldScope.GetWorld());
	FSGAS_StatThreshold Rule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::LessOrEqual, 30, 40, HungryTag);
	RuleSet->ThresholdRules.Add(Rule);

	F.Component->ThresholdRuleSets.Reset();
	F.Component->ThresholdRuleSets.Add(RuleSet);
	F.Component->BuildThresholdIndex();

	// 1. 模拟存档：NPC 饥饿度 = 35 (处于 30~40 迟滞区间)，且存档中记录拥有 HungryTag
	FSGAS_RuntimeStats TargetStats;
	TargetStats.SetStat(ESGAS_Stat::Hunger, 35);

	FSGAS_TagMask TargetMask;
	TargetMask.Set(0); // HungryTag

	F.Component->RestoreState(TargetStats, TargetMask);

	// 验证：处于迟滞区间且存档有 Tag 时，恢复后应该正确保持 Hungry 状态！
	TestTrue(TEXT("Hungry tag maintained across restore in hysteresis zone"), F.Component->HasTag(HungryTag));
	static const FSGAS_TagSource ThresholdSource(FName(TEXT("ThresholdRules")));
	TestEqual(TEXT("Hungry tag owned by ThresholdRules source"), F.Component->GetSimTagSourceCountFor(HungryTag, ThresholdSource), 1);

	// 2. 喂食 NPC 到 Hunger = 50 (超出退出阈值 40)，验证标签能被正常解除（无幽灵/无主位残留）
	F.Component->SetStat(ESGAS_Stat::Hunger, 50);
	TestFalse(TEXT("Hungry tag cleanly cleared after exceeding exit threshold"), F.Component->HasTag(HungryTag));
	TestEqual(TEXT("Hungry tag source count is 0 after exceeding exit threshold"), F.Component->GetSimTagSourceCountFor(HungryTag, ThresholdSource), 0);

	return true;
}

// -----------------------------------------------------------------------------
// Test 10: RestoreState — 规则托管标签广播去重与幂等恢复无冗余广播
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SaveGameRestoreDeduplicatedBroadcastTest,
	"CoreGAS.SimGAS.SaveGame.RestoreDeduplicatedBroadcast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SaveGameRestoreDeduplicatedBroadcastTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_SaveTest::FFixture F;
	if (!TestTrue(TEXT("Fixture build"), F.Build(FName(TEXT("DedupBroadcastActor"))))) return false;

	const FGameplayTag HungryTag = CGAS_Tags::Sim::State::Hungry.GetTag();
	if (!TestTrue(TEXT("HungryTag valid"), HungryTag.IsValid())) return false;

	F.TagReg->TagBindings.Reset();
	{
		FSGAS_TagBinding Bind;
		Bind.Tag = HungryTag;
		Bind.Bit = 0;
		F.TagReg->TagBindings.Add(Bind);
	}
	F.TagReg->RebuildRuntimeCache();

	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(F.WorldScope.GetWorld());
	FSGAS_StatThreshold Rule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::LessOrEqual, 30, 40, HungryTag);
	RuleSet->ThresholdRules.Add(Rule);

	F.Component->ThresholdRuleSets.Reset();
	F.Component->ThresholdRuleSets.Add(RuleSet);
	F.Component->BuildThresholdIndex();

	// 初始状态：Hunger = 100, 无 HungryTag
	F.Component->SetStat(ESGAS_Stat::Hunger, 100);
	TestFalse(TEXT("Initially no HungryTag"), F.Component->HasTag(HungryTag));

	int32 TagBroadcastCount = 0;
	F.Component->OnTagChangedNative.AddLambda([&](FGameplayTag Tag, bool bAdded)
	{
		if (Tag == HungryTag && bAdded)
		{
			++TagBroadcastCount;
		}
	});

	// 1. 模拟读档：Hunger = 20, 存档包含 HungryTag
	FSGAS_RuntimeStats TargetStats;
	TargetStats.SetStat(ESGAS_Stat::Hunger, 20);
	FSGAS_TagMask TargetMask;
	TargetMask.Set(0); // HungryTag bit 0

	F.Component->RestoreState(TargetStats, TargetMask);

	// 验证：标签变化广播应该恰好只触发 1 次（严禁内部 ApplyTagBitChange + 尾部 BroadcastTagDiffs 导致双重广播！）
	TestEqual(TEXT("TagBroadcastCount must be exactly 1 on state change"), TagBroadcastCount, 1);
	TestTrue(TEXT("NPC has HungryTag after restore"), F.Component->HasTag(HungryTag));

	// 2. 模拟再次以相同状态恢复读档（幂等性）
	const int32 CountBeforeSecond = TagBroadcastCount;
	F.Component->RestoreState(TargetStats, TargetMask);
	TestEqual(TEXT("TagBroadcastCount must NOT increase on identical state restore"), TagBroadcastCount, CountBeforeSecond);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_SaveGameRestoreCustomStatHysteresisTest,
	"CoreGAS.SimGAS.SaveGame.RestoreCustomStatHysteresis",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_SaveGameRestoreCustomStatHysteresisTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_SaveTest::FFixture F;
	if (!TestTrue(TEXT("Fixture build"), F.Build(FName(TEXT("TestCustomStatRestoreNPC"))))) return false;

	const FSGAS_StatId CustomStatId(CGAS_Tags::Sim::Stat::CustomWarmth.GetTag());
	FSGAS_StatConfig CustomCfg;
	CustomCfg.StatId = CustomStatId;
	CustomCfg.MaxValue = 100;
	CustomCfg.DefaultValue = 50;
	F.StatReg->IdStatConfigs.Add(CustomStatId, CustomCfg);
	F.StatReg->SyncAndRebuildCache();

	const FGameplayTag WarmTag = CGAS_Tags::Sim::Identity::Guard.GetTag();
	F.TagReg->TagBindings.Reset();
	{
		FSGAS_TagBinding Bind;
		Bind.Tag = WarmTag;
		Bind.Bit = 0;
		F.TagReg->TagBindings.Add(Bind);
	}
	F.TagReg->RebuildRuntimeCache();

	uint8 CustomSlot = static_cast<uint8>(INDEX_NONE);
	if (!TestTrue(TEXT("Custom stat slot allocated"), F.StatReg->TryGetSlotIndex(CustomStatId, CustomSlot))) return false;

	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(F.WorldScope.GetWorld());
	FSGAS_StatThreshold Rule(CustomStatId, ESGAS_ThresholdComparison::LessOrEqual, 30, 40, WarmTag);
	RuleSet->ThresholdRules.Add(Rule);

	F.Component->ThresholdRuleSets.Reset();
	F.Component->ThresholdRuleSets.Add(RuleSet);
	F.Component->BuildThresholdIndex();

	const int32 WarmBit = F.TagReg->GetBitIndex(WarmTag);
	if (!TestTrue(TEXT("WarmBit is valid"), WarmBit >= 0 && WarmBit < FSGAS_TagMask::MaxBits)) return false;

	// Case 1: 恢复读档，数值为 35 (处于 [30, 40] 迟滞保持区间)，存档时处于激活状态 (bWasSavedOn == true)
	// 期望：ComputeRuleState(GetStat(Rule.GetResolvedStatId()), Rule, true) 评估为 true，保持标签激活
	{
		FSGAS_RuntimeStats TargetStats;
		TargetStats.Stats[CustomSlot] = 35;
		FSGAS_TagMask TargetMask;
		TargetMask.Set(static_cast<uint8>(WarmBit));

		F.Component->RestoreState(TargetStats, TargetMask);
		TestTrue(TEXT("Custom stat hysteresis maintains tag ON when bWasSavedOn is true"), F.Component->HasTag(WarmTag));
	}

	// Case 2: 恢复读档，数值同为 35，但存档时处于未激活状态 (bWasSavedOn == false)
	// 期望：未跨越进入阈值 (<= 30)，故保持未激活
	{
		FSGAS_RuntimeStats TargetStats;
		TargetStats.Stats[CustomSlot] = 35;
		FSGAS_TagMask TargetMask;

		F.Component->RestoreState(TargetStats, TargetMask);
		TestFalse(TEXT("Custom stat hysteresis stays tag OFF when bWasSavedOn is false"), F.Component->HasTag(WarmTag));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
