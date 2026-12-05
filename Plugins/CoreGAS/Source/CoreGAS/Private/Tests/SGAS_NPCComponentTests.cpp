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
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace SGAS_Test
{
	struct FScopedDefaultSimConfig
	{
		FScopedDefaultSimConfig()
		{
			FCGAS_FeatureConfig DefaultCfg;
			UCGAS_DeveloperSettings::SetRuntimeFeatureConfigOverride(DefaultCfg);
		}
		~FScopedDefaultSimConfig()
		{
			UCGAS_DeveloperSettings::ClearRuntimeConfigOverride();
		}
	};

	/** Authoritative world-hosted actor + component + registry fixture. */
	struct FNPCFixture
	{
		FScopedDefaultSimConfig ConfigGuard;
		FCGAS_TestWorldScope WorldScope;
		AActor* Actor = nullptr;
		USGAS_NPCComponent* Component = nullptr;
		USGAS_StatRegistry* Registry = nullptr;

		bool Build()
		{
			if (!WorldScope.IsValid()) return false;
			UWorld* World = WorldScope.GetWorld();

			Actor = World->SpawnActor<AActor>();
			if (!Actor) return false;
			Actor->SetRole(ROLE_Authority);

			Component = FCGAS_TestScaffold::AddSimNPCComponent(Actor);
			if (!Component) return false;

			Registry = FCGAS_TestScaffold::CreateTransientStatRegistry(World);
			if (!Registry) return false;
			Component->StatRegistry = Registry;
			return true;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentBasicTest,
	"CoreGAS.SimGAS.NPCComponent.Basic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentBasicTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FNPCFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	// Configure registry: Hunger max=200, default=100; Mood max=100, default=50.
	{
		FSGAS_StatConfig Cfg;
		Cfg.MaxValue = 200;
		Cfg.DefaultValue = 100;
		F.Registry->StatConfigs.Add(ESGAS_Stat::Hunger, Cfg);
	}
	{
		FSGAS_StatConfig Cfg;
		Cfg.MaxValue = 100;
		Cfg.DefaultValue = 50;
		F.Registry->StatConfigs.Add(ESGAS_Stat::Mood, Cfg);
	}
	F.Registry->SyncAndRebuildCache();

	// Capture broadcast events for verification.
	struct FRecord { ESGAS_Stat Stat; uint8 Old; uint8 New; };
	TArray<FRecord> Records;
	F.Component->OnStatChangedNative.AddLambda([&Records](ESGAS_Stat S, uint8 O, uint8 N)
	{
		Records.Add({ S, O, N });
	});

	// Initialize from registry — Hunger should land at 100, Mood at 50, others stay 0.
	F.Component->InitializeFromRegistry();

	TestEqual(TEXT("Hunger initialized"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(100));
	TestEqual(TEXT("Mood initialized"), F.Component->GetStat(ESGAS_Stat::Mood), static_cast<uint8>(50));
	TestEqual(TEXT("Money untouched"), F.Component->GetStat(ESGAS_Stat::Money), static_cast<uint8>(0));

	// SetStat respects per-stat MaxValue.
	F.Component->SetStat(ESGAS_Stat::Mood, 250);
	TestEqual(TEXT("Mood clamped to MaxValue 100"), F.Component->GetStat(ESGAS_Stat::Mood), static_cast<uint8>(100));

	// AddStat with negative delta clamps at 0.
	const uint8 Result = F.Component->AddStat(ESGAS_Stat::Hunger, -300);
	TestEqual(TEXT("Hunger underflow clamps at 0"), Result, static_cast<uint8>(0));

	// Broadcast count: 2 inits (Hunger 0->100, Mood 0->50), 1 Set (Mood 50->100), 1 Add (Hunger 100->0).
	TestEqual(TEXT("Got 4 broadcasts"), Records.Num(), 4);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentInitFromRegistryTest,
	"CoreGAS.SimGAS.NPCComponent.InitFromRegistry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentInitFromRegistryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FNPCFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	// Empty registry — InitializeFromRegistry only writes configured stats.
	// With zero configs, every slot must remain at its zero-initialized value.
	F.Component->InitializeFromRegistry();

	for (uint8 i = 0; i < FSGAS_RuntimeStats::NumLegacyStats; ++i)
	{
		const ESGAS_Stat Stat = static_cast<ESGAS_Stat>(i);
		TestEqual(FString::Printf(TEXT("Stat[%u] stays 0 with empty Registry"), i),
			F.Component->GetStat(Stat), static_cast<uint8>(0));
	}

	// Add one config — Hunger default = 80 — and re-init.
	{
		FSGAS_StatConfig Cfg;
		Cfg.MaxValue = 200;
		Cfg.DefaultValue = 80;
		F.Registry->StatConfigs.Add(ESGAS_Stat::Hunger, Cfg);
		F.Registry->SyncAndRebuildCache();
	}
	F.Component->InitializeFromRegistry();
	TestEqual(TEXT("Hunger applied"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(80));
	TestEqual(TEXT("Mood untouched"), F.Component->GetStat(ESGAS_Stat::Mood), static_cast<uint8>(0));

	// Re-init with same values — must NOT broadcast (ApplyStatChange early-outs on equality).
	int32 BroadcastCount = 0;
	F.Component->OnStatChangedNative.AddLambda([&BroadcastCount](ESGAS_Stat, uint8, uint8)
	{
		++BroadcastCount;
	});
	F.Component->InitializeFromRegistry();
	TestEqual(TEXT("Re-init with same values silent"), BroadcastCount, 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentOnRepTest,
	"CoreGAS.SimGAS.NPCComponent.OnRepDiff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentOnRepTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FNPCFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	// Pre-load runtime block (simulates state already replicated to client).
	F.Component->RuntimeStats.SetStat(ESGAS_Stat::Hunger, 100);
	F.Component->RuntimeStats.SetStat(ESGAS_Stat::Mood, 80);

	// Set up listener.
	struct FRecord { ESGAS_Stat Stat; uint8 Old; uint8 New; };
	TArray<FRecord> Records;
	F.Component->OnStatChangedNative.AddLambda([&Records](ESGAS_Stat S, uint8 O, uint8 N)
	{
		Records.Add({ S, O, N });
	});

	// Simulate a network update: build "old" snapshot, mutate the block to look
	// like it was just replicated (Hunger 100->60, Mood unchanged), invoke OnRep.
	FSGAS_RuntimeStats OldSnapshot = F.Component->RuntimeStats;
	F.Component->RuntimeStats.SetStat(ESGAS_Stat::Hunger, 60);
	F.Component->RuntimeStats.SetStat(ESGAS_Stat::Money, 200); // also new

	F.Component->OnRep_RuntimeStats(OldSnapshot);

	// Exactly two diffs: Hunger 100->60, Money 0->200; Mood unchanged.
	TestEqual(TEXT("Two diffs broadcast"), Records.Num(), 2);

	bool bSawHunger = false;
	bool bSawMoney = false;
	for (const FRecord& R : Records)
	{
		if (R.Stat == ESGAS_Stat::Hunger)
		{
			bSawHunger = true;
			TestEqual(TEXT("Hunger old"), R.Old, static_cast<uint8>(100));
			TestEqual(TEXT("Hunger new"), R.New, static_cast<uint8>(60));
		}
		else if (R.Stat == ESGAS_Stat::Money)
		{
			bSawMoney = true;
			TestEqual(TEXT("Money old"), R.Old, static_cast<uint8>(0));
			TestEqual(TEXT("Money new"), R.New, static_cast<uint8>(200));
		}
	}
	TestTrue(TEXT("Saw Hunger diff"), bSawHunger);
	TestTrue(TEXT("Saw Money diff"), bSawMoney);

	// Re-replicating the same state must produce zero diffs.
	Records.Reset();
	F.Component->OnRep_RuntimeStats(F.Component->RuntimeStats); // current == "old"
	TestEqual(TEXT("No-op OnRep silent"), Records.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentTagBasicTest,
	"CoreGAS.SimGAS.NPCComponent.TagBasic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentTagBasicTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FNPCFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	// Build a transient TagRegistry restricted to Sim.Trait via RebuildFromScannedRoots.
	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(F.WorldScope.GetWorld());
	if (!TestNotNull(TEXT("TagReg"), TagReg)) return false;
	TagReg->TagBindings.Reset();
	TagReg->ScannedRoots.Reset();
	TagReg->ScannedRoots.AddTag(CGAS_Tags::Sim::Trait::Root.GetTag());
	TagReg->RebuildFromScannedRoots();
	F.Component->TagRegistry = TagReg;

	const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	const FGameplayTag FriendlyTag = CGAS_Tags::Sim::Trait::Friendly.GetTag();
	const FGameplayTag ShyTag = CGAS_Tags::Sim::Trait::Shy.GetTag();

	// Initially no tags set.
	TestFalse(TEXT("HasTag(Brave) before"), F.Component->HasTag(BraveTag));

	// Add/remove via API.
	F.Component->AddTag(BraveTag);
	F.Component->AddTag(FriendlyTag);
	TestTrue(TEXT("HasTag(Brave) after add"), F.Component->HasTag(BraveTag));
	TestTrue(TEXT("HasTag(Friendly) after add"), F.Component->HasTag(FriendlyTag));
	TestFalse(TEXT("HasTag(Shy) untouched"), F.Component->HasTag(ShyTag));

	F.Component->RemoveTag(BraveTag);
	TestFalse(TEXT("HasTag(Brave) after remove"), F.Component->HasTag(BraveTag));
	TestTrue(TEXT("HasTag(Friendly) still set"), F.Component->HasTag(FriendlyTag));

	// GetOwnedTagsContainer reflects the bitmap.
	FGameplayTagContainer Owned;
	F.Component->GetOwnedTagsContainer(Owned);
	TestEqual(TEXT("Owned count = 1"), Owned.Num(), 1);
	TestTrue(TEXT("Owned has Friendly"), Owned.HasTagExact(FriendlyTag));

	// Adding the same tag is idempotent — no extra broadcast.
	int32 BroadcastCount = 0;
	F.Component->OnTagChangedNative.AddLambda([&BroadcastCount](FGameplayTag, bool)
	{
		++BroadcastCount;
	});
	F.Component->AddTag(FriendlyTag); // already set
	TestEqual(TEXT("Re-adding silent"), BroadcastCount, 0);

	F.Component->AddTag(ShyTag);
	TestEqual(TEXT("New add broadcasts"), BroadcastCount, 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentTagOnRepTest,
	"CoreGAS.SimGAS.NPCComponent.TagOnRepDiff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentTagOnRepTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FNPCFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(F.WorldScope.GetWorld());
	if (!TestNotNull(TEXT("TagReg"), TagReg)) return false;
	TagReg->TagBindings.Reset();
	TagReg->ScannedRoots.Reset();
	TagReg->ScannedRoots.AddTag(CGAS_Tags::Sim::Trait::Root.GetTag());
	TagReg->RebuildFromScannedRoots();
	F.Component->TagRegistry = TagReg;

	const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	const FGameplayTag FriendlyTag = CGAS_Tags::Sim::Trait::Friendly.GetTag();
	const FGameplayTag ShyTag = CGAS_Tags::Sim::Trait::Shy.GetTag();

	// Pre-load: Brave + Friendly set on client (simulated), with safe int32 -> uint8 bounds checks.
	const int32 BraveBit = TagReg->GetBitIndex(BraveTag);
	const int32 FriendlyBit = TagReg->GetBitIndex(FriendlyTag);
	const int32 ShyBit = TagReg->GetBitIndex(ShyTag);
	if (!TestTrue(TEXT("BraveBit valid"), BraveBit >= 0 && BraveBit < FSGAS_TagMask::MaxBits)) return false;
	if (!TestTrue(TEXT("FriendlyBit valid"), FriendlyBit >= 0 && FriendlyBit < FSGAS_TagMask::MaxBits)) return false;
	if (!TestTrue(TEXT("ShyBit valid"), ShyBit >= 0 && ShyBit < FSGAS_TagMask::MaxBits)) return false;

	F.Component->TagMask.Set(static_cast<uint8>(BraveBit));
	F.Component->TagMask.Set(static_cast<uint8>(FriendlyBit));

	struct FRecord { FGameplayTag Tag; bool bAdded; };
	TArray<FRecord> Records;
	F.Component->OnTagChangedNative.AddLambda([&Records](FGameplayTag T, bool bAdded)
	{
		Records.Add({ T, bAdded });
	});

	// Simulate replication: snapshot old, mutate to "Brave removed + Shy added", invoke OnRep.
	FSGAS_TagMask OldSnapshot = F.Component->TagMask;
	F.Component->TagMask.Clear(static_cast<uint8>(BraveBit));
	F.Component->TagMask.Set(static_cast<uint8>(ShyBit));

	F.Component->OnRep_TagMask(OldSnapshot);

	TestEqual(TEXT("Two diffs broadcast"), Records.Num(), 2);

	bool bSawBraveRemove = false;
	bool bSawShyAdd = false;
	for (const FRecord& R : Records)
	{
		if (R.Tag == BraveTag && !R.bAdded) bSawBraveRemove = true;
		if (R.Tag == ShyTag && R.bAdded) bSawShyAdd = true;
	}
	TestTrue(TEXT("Saw Brave remove"), bSawBraveRemove);
	TestTrue(TEXT("Saw Shy add"), bSawShyAdd);

	// No-op OnRep silent.
	Records.Reset();
	F.Component->OnRep_TagMask(F.Component->TagMask);
	TestEqual(TEXT("No-op OnRep silent"), Records.Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentTagSourceCountingTest,
	"CoreGAS.SimGAS.NPCComponent.TagSourceCounting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentTagSourceCountingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FNPCFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(F.WorldScope.GetWorld());
	if (!TestNotNull(TEXT("TagReg"), TagReg)) return false;
	TagReg->TagBindings.Reset();
	TagReg->ScannedRoots.Reset();
	TagReg->ScannedRoots.AddTag(CGAS_Tags::Sim::Trait::Root.GetTag());
	TagReg->RebuildFromScannedRoots();
	F.Component->TagRegistry = TagReg;

	const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave.GetTag();
	const FGameplayTag FriendlyTag = CGAS_Tags::Sim::Trait::Friendly.GetTag();

	const FSGAS_TagSource SourceA(FName(TEXT("Buff_A")));
	const FSGAS_TagSource SourceB(FName(TEXT("Buff_B")));

	// 1. 首次添加，来源从 0 -> 1，返回 true，标签激活
	const bool bAdded1 = F.Component->AddSimTag(BraveTag, SourceA);
	TestTrue(TEXT("First source adds Brave"), bAdded1);
	TestTrue(TEXT("HasTag Brave is true"), F.Component->HasTag(BraveTag));
	TestEqual(TEXT("Total source count is 1"), F.Component->GetSimTagSourceCount(BraveTag), 1);
	TestEqual(TEXT("SourceA count is 1"), F.Component->GetSimTagSourceCountFor(BraveTag, SourceA), 1);

	// 2. 第二个来源叠加，从 1 -> 2，返回 false（位图已置位未发生翻转）
	const bool bAdded2 = F.Component->AddSimTag(BraveTag, SourceB);
	TestFalse(TEXT("Second source does not flip bit"), bAdded2);
	TestTrue(TEXT("HasTag Brave still true"), F.Component->HasTag(BraveTag));
	TestEqual(TEXT("Total source count is 2"), F.Component->GetSimTagSourceCount(BraveTag), 2);
	TestEqual(TEXT("SourceB count is 1"), F.Component->GetSimTagSourceCountFor(BraveTag, SourceB), 1);

	// 3. 移除 SourceA，剩余 SourceB，总计数从 2 -> 1，返回 false，标签依然存在
	const bool bRemoved1 = F.Component->RemoveSimTag(BraveTag, SourceA);
	TestFalse(TEXT("Removing SourceA does not flip bit off"), bRemoved1);
	TestTrue(TEXT("HasTag Brave still true with remaining SourceB"), F.Component->HasTag(BraveTag));
	TestEqual(TEXT("Total source count is 1"), F.Component->GetSimTagSourceCount(BraveTag), 1);
	TestEqual(TEXT("SourceA count is 0"), F.Component->GetSimTagSourceCountFor(BraveTag, SourceA), 0);
	TestEqual(TEXT("SourceB count is 1"), F.Component->GetSimTagSourceCountFor(BraveTag, SourceB), 1);

	// 4. 移除 SourceB，总计数从 1 -> 0，返回 true，位图被清零
	const bool bRemoved2 = F.Component->RemoveSimTag(BraveTag, SourceB);
	TestTrue(TEXT("Removing SourceB flips bit off"), bRemoved2);
	TestFalse(TEXT("HasTag Brave is now false"), F.Component->HasTag(BraveTag));
	TestEqual(TEXT("Total source count is 0"), F.Component->GetSimTagSourceCount(BraveTag), 0);

	// 5. 测试 ClearSimTagAllSources
	F.Component->AddSimTag(BraveTag, SourceA);
	F.Component->AddSimTag(BraveTag, SourceB);
	TestEqual(TEXT("Brave count is 2 before clear"), F.Component->GetSimTagSourceCount(BraveTag), 2);
	F.Component->ClearSimTagAllSources(BraveTag);
	TestFalse(TEXT("Brave cleared completely"), F.Component->HasTag(BraveTag));
	TestEqual(TEXT("Brave source count is 0 after clear"), F.Component->GetSimTagSourceCount(BraveTag), 0);

	// 6. 测试 RemoveAllTagsFromSource
	F.Component->AddSimTag(BraveTag, SourceA);
	F.Component->AddSimTag(FriendlyTag, SourceA);
	F.Component->AddSimTag(FriendlyTag, SourceB);
	TestTrue(TEXT("Brave has SourceA"), F.Component->HasTag(BraveTag));
	TestTrue(TEXT("Friendly has SourceA+SourceB"), F.Component->HasTag(FriendlyTag));

	F.Component->RemoveAllTagsFromSource(SourceA);
	TestFalse(TEXT("Brave cleared after removing SourceA"), F.Component->HasTag(BraveTag));
	TestTrue(TEXT("Friendly still retained by SourceB"), F.Component->HasTag(FriendlyTag));
	TestEqual(TEXT("Friendly source count is 1"), F.Component->GetSimTagSourceCount(FriendlyTag), 1);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentExclusiveGroupTest,
	"CoreGAS.SimGAS.NPCComponent.ExclusiveGroup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentExclusiveGroupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FNPCFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(F.WorldScope.GetWorld());
	if (!TestNotNull(TEXT("TagReg"), TagReg)) return false;
	TagReg->TagBindings.Reset();

	const FGameplayTag VillagerTag = CGAS_Tags::Sim::Identity::Villager.GetTag();
	const FGameplayTag GuardTag = CGAS_Tags::Sim::Identity::Guard.GetTag();
	const FGameplayTag MerchantTag = CGAS_Tags::Sim::Identity::Merchant.GetTag();
	const FName GroupName(TEXT("IdentityGroup"));

	FSGAS_TagBinding B0; B0.Tag = VillagerTag; B0.Bit = 0; B0.ExclusiveGroup = GroupName; TagReg->TagBindings.Add(B0);
	FSGAS_TagBinding B1; B1.Tag = GuardTag; B1.Bit = 1; B1.ExclusiveGroup = GroupName; TagReg->TagBindings.Add(B1);
	FSGAS_TagBinding B2; B2.Tag = MerchantTag; B2.Bit = 2; B2.ExclusiveGroup = GroupName; TagReg->TagBindings.Add(B2);

	TagReg->RebuildRuntimeCache();
	F.Component->TagRegistry = TagReg;

	// 默认策略为 Override
	TestEqual(TEXT("Default policy is Override"), F.Component->GetExclusiveGroupPolicy(), ESGAS_ExclusiveGroupPolicy::Override);

	// 添加 VillagerTag
	F.Component->AddSimTag(VillagerTag);
	TestTrue(TEXT("Villager is active"), F.Component->HasTag(VillagerTag));

	// 覆盖策略：添加 GuardTag 应该自动清空同组的 VillagerTag
	const bool bAddedGuard = F.Component->AddSimTag(GuardTag);
	TestTrue(TEXT("Guard added successfully under Override"), bAddedGuard);
	TestFalse(TEXT("Villager overridden and removed"), F.Component->HasTag(VillagerTag));
	TestTrue(TEXT("Guard is active"), F.Component->HasTag(GuardTag));
	TestEqual(TEXT("Villager source count cleared"), F.Component->GetSimTagSourceCount(VillagerTag), 0);

	// 切换策略为 Reject
	F.Component->SetExclusiveGroupPolicy(ESGAS_ExclusiveGroupPolicy::Reject);
	TestEqual(TEXT("Policy switched to Reject"), F.Component->GetExclusiveGroupPolicy(), ESGAS_ExclusiveGroupPolicy::Reject);

	// 在 Guard 激活时尝试添加 MerchantTag，应当被拒绝
	const bool bAddedMerchant = F.Component->AddSimTag(MerchantTag);
	TestFalse(TEXT("Merchant rejected when Guard already active in same group"), bAddedMerchant);
	TestFalse(TEXT("Merchant is not active"), F.Component->HasTag(MerchantTag));
	TestTrue(TEXT("Guard remains active"), F.Component->HasTag(GuardTag));

	// 移除 Guard 之后，添加 MerchantTag 成功
	F.Component->RemoveSimTag(GuardTag);
	TestFalse(TEXT("Guard removed"), F.Component->HasTag(GuardTag));

	const bool bAddedMerchantAfter = F.Component->AddSimTag(MerchantTag);
	TestTrue(TEXT("Merchant added successfully when group was empty"), bAddedMerchantAfter);
	TestTrue(TEXT("Merchant is now active"), F.Component->HasTag(MerchantTag));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentOnSimTagChangedTest,
	"CoreGAS.SimGAS.NPCComponent.OnSimTagChangedDelegates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentOnSimTagChangedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FNPCFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(F.WorldScope.GetWorld());
	if (!TestNotNull(TEXT("TagReg"), TagReg)) return false;
	TagReg->TagBindings.Reset();
	TagReg->ScannedRoots.Reset();
	TagReg->ScannedRoots.AddTag(CGAS_Tags::Sim::Trait::Root.GetTag());
	TagReg->RebuildFromScannedRoots();
	F.Component->TagRegistry = TagReg;

	const FGameplayTag BraveTag = CGAS_Tags::Sim::Trait::Brave.GetTag();

	// 注册新委托与旧委托监听
	struct FRecord { FGameplayTag Tag; bool bAdded; };
	TArray<FRecord> NewRecords;
	TArray<FRecord> OldRecords;

	F.Component->OnSimTagChangedNative.AddLambda([&NewRecords](FGameplayTag T, bool bAdded)
	{
		NewRecords.Add({ T, bAdded });
	});
	F.Component->OnTagChangedNative.AddLambda([&OldRecords](FGameplayTag T, bool bAdded)
	{
		OldRecords.Add({ T, bAdded });
	});

	// 服务端 Add
	F.Component->AddSimTag(BraveTag);
	TestEqual(TEXT("OnSimTagChanged fired on Add"), NewRecords.Num(), 1);
	TestEqual(TEXT("Legacy OnTagChanged also fired on Add"), OldRecords.Num(), 1);
	if (NewRecords.Num() > 0)
	{
		TestEqual(TEXT("Tag matches"), NewRecords[0].Tag, BraveTag);
		TestTrue(TEXT("bAdded is true"), NewRecords[0].bAdded);
	}

	// 服务端 Remove
	F.Component->RemoveSimTag(BraveTag);
	TestEqual(TEXT("OnSimTagChanged fired on Remove"), NewRecords.Num(), 2);
	TestEqual(TEXT("Legacy OnTagChanged also fired on Remove"), OldRecords.Num(), 2);
	if (NewRecords.Num() > 1)
	{
		TestEqual(TEXT("Tag matches"), NewRecords[1].Tag, BraveTag);
		TestFalse(TEXT("bAdded is false"), NewRecords[1].bAdded);
	}

	// 客户端 OnRep 测试 (含安全 int32 -> uint8 越界校验)
	NewRecords.Reset();
	OldRecords.Reset();

	const int32 BraveBit = TagReg->GetBitIndex(BraveTag);
	if (!TestTrue(TEXT("BraveBit valid"), BraveBit >= 0 && BraveBit < FSGAS_TagMask::MaxBits)) return false;
	FSGAS_TagMask OldMask = F.Component->TagMask; // 此时为 0
	F.Component->TagMask.Set(static_cast<uint8>(BraveBit)); // 模拟客户端收到同步

	F.Component->OnRep_TagMask(OldMask);
	TestEqual(TEXT("OnSimTagChanged fired on Client OnRep"), NewRecords.Num(), 1);
	TestEqual(TEXT("Legacy OnTagChanged fired on Client OnRep"), OldRecords.Num(), 1);
	if (NewRecords.Num() > 0)
	{
		TestEqual(TEXT("Client Tag matches"), NewRecords[0].Tag, BraveTag);
		TestTrue(TEXT("Client bAdded is true"), NewRecords[0].bAdded);
	}

	return true;
}

// -----------------------------------------------------------------------------
// Test 10: Sub-byte Decay Precision — 0.1/min decay drops exactly 1 after 10 min
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentSubByteDecayPrecisionTest,
	"CoreGAS.SimGAS.NPCComponent.SubByteDecayPrecision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentSubByteDecayPrecisionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FNPCFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	FSGAS_StatConfig Config;
	Config.MaxValue = 255;
	Config.DefaultValue = 100;
	Config.DecayPerMinute = -0.1f; // 0.1 reduction per minute
	F.Registry->StatConfigs.Add(ESGAS_Stat::Hunger, Config);
	F.Registry->SyncAndRebuildCache();

	F.Component->SetStat(ESGAS_Stat::Hunger, 100);
	TestEqual(TEXT("Initial Hunger is 100"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(100));

	// Tick 9 minutes (540 seconds) in 1-minute steps
	for (int32 Minute = 1; Minute <= 9; ++Minute)
	{
		F.Component->ApplyDecay(60.0f);
		TestEqual(TEXT("Hunger should still be 100 before minute 10"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(100));
	}

	// 10th minute (600 seconds total) -> crosses -1.0 threshold -> should drop to 99
	F.Component->ApplyDecay(60.0f);
	TestEqual(TEXT("Hunger should decrease by exactly 1 after 10 minutes"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(99));

	return true;
}

// -----------------------------------------------------------------------------
// Test 11: Saturation & Overflow — clamping and carry truncation at boundaries
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentSaturationOverflowTest,
	"CoreGAS.SimGAS.NPCComponent.SaturationOverflow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentSaturationOverflowTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FNPCFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	FSGAS_StatConfig Config;
	Config.MaxValue = 255;
	Config.DefaultValue = 200;
	Config.DecayPerMinute = -60.0f; // Rapid decay for saturation test
	F.Registry->StatConfigs.Add(ESGAS_Stat::Hunger, Config);
	F.Registry->SyncAndRebuildCache();

	// 1. Upper bound saturation: 250 + 100 -> 255 (no wrap)
	F.Component->SetStat(ESGAS_Stat::Hunger, 250);
	const uint8 HighResult = F.Component->AddStat(ESGAS_Stat::Hunger, 100);
	TestEqual(TEXT("Upper saturation should clamp to 255"), HighResult, static_cast<uint8>(255));
	TestEqual(TEXT("GetStat should be 255"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(255));

	// 2. Lower bound saturation: 10 - 50 -> 0 (no underflow)
	F.Component->SetStat(ESGAS_Stat::Hunger, 10);
	const uint8 LowResult = F.Component->AddStat(ESGAS_Stat::Hunger, -50);
	TestEqual(TEXT("Lower saturation should clamp to 0"), LowResult, static_cast<uint8>(0));
	TestEqual(TEXT("GetStat should be 0"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(0));

	// 3. Extreme negative decay while already at 0 should not accumulate negative drift
	F.Component->ApplyDecay(100.0f); // Tries to decay -100 points while at 0
	TestEqual(TEXT("Stat remains at 0"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(0));

	// Because carry was zeroed on boundary hit, adding +1 should immediately recover to 1
	const uint8 Recovered = F.Component->AddStat(ESGAS_Stat::Hunger, 1);
	TestEqual(TEXT("Immediate recovery from 0 saturation"), Recovered, static_cast<uint8>(1));

	return true;
}

// -----------------------------------------------------------------------------
// Test 12: 批处理更新与唤醒时间基准对齐 [二轮审计-问题1 & 问题2]
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentBatchUpdateAndWakeTimeBaseTest,
	"CoreGAS.SimGAS.NPCComponent.BatchUpdateAndWakeTimeBase",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentBatchUpdateAndWakeTimeBaseTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FNPCFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	USGAS_SimulationSubsystem* Sub = F.WorldScope.GetWorld()->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("SimulationSubsystem"), Sub)) return false;

	FSGAS_StatConfig HungerCfg;
	HungerCfg.MaxValue = 100;
	HungerCfg.DefaultValue = 60;
	HungerCfg.DecayPerMinute = -60.0f; // -1.0/s
	F.Registry->StatConfigs.Add(ESGAS_Stat::Hunger, HungerCfg);
	F.Registry->SyncAndRebuildCache();

	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(F.WorldScope.GetWorld());
	if (!TestNotNull(TEXT("TagReg"), TagReg)) return false;
	TagReg->TagBindings.Reset();
	TagReg->ScannedRoots.Reset();
	TagReg->ScannedRoots.AddTag(CGAS_Tags::Sim::State::Root.GetTag());
	TagReg->RebuildFromScannedRoots();
	F.Component->TagRegistry = TagReg;

	const FGameplayTag HungryTag = CGAS_Tags::Sim::State::Hungry.GetTag();
	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(F.WorldScope.GetWorld());
	if (!TestNotNull(TEXT("RuleSet"), RuleSet)) return false;
	FSGAS_StatThreshold Rule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::LessOrEqual, 50, 55, HungryTag);
	RuleSet->ThresholdRules.Add(Rule);
	F.Component->ThresholdRuleSets.Add(RuleSet);
	F.Component->BuildThresholdIndex();

	Sub->SetCurrentSimTime(100.0);
	F.Component->SetLastSimTime(100.0);
	F.Component->SetStat(ESGAS_Stat::Hunger, 60);
	F.Component->ScheduledWakeSimTime = -1.0;

	// 1. 验证批处理更新标志对级联调度的抑制，以及退出批处理后 ScheduleGeneration 正确递增
	F.Component->ScheduleGeneration = 10;
	{
		USGAS_NPCComponent::FScopedBatchUpdate BatchScope(F.Component->bIsBatchUpdating);
		TestTrue(TEXT("bIsBatchUpdating is true inside scope"), F.Component->IsBatchUpdating());

		// 模拟批量修改多个属性：期间不应触发 ScheduleThresholdEvent 递增 ScheduleGeneration
		F.Component->SetStat(ESGAS_Stat::Hunger, 55);
		F.Component->SetStat(ESGAS_Stat::Mood, 70);
		TestEqual(TEXT("ScheduleGeneration suppressed inside batch update"), F.Component->ScheduleGeneration, static_cast<uint32>(10));
	}
	TestFalse(TEXT("bIsBatchUpdating is false outside scope"), F.Component->IsBatchUpdating());

	// 退出批处理后外部修改属性应触发重新调度并递增 ScheduleGeneration (10 -> 11)
	F.Component->SetStat(ESGAS_Stat::Hunger, 54);
	TestEqual(TEXT("ScheduleGeneration incremented after non-batch SetStat"), F.Component->ScheduleGeneration, static_cast<uint32>(11));

	// 2. 验证 ComputeNextThresholdEventTime 基于 LastSimTime 而非 InCurrentSimTime 的基准对齐
	// 当前 Hunger=55，衰减率 -1.0/s，差 5 点跨过 <= 50 (到达 50 需要 5 秒)
	F.Component->SetStat(ESGAS_Stat::Hunger, 55);
	F.Component->LastSimTime = 100.0; // 上次落盘时间为 100.0s
	F.Component->RefreshAllAnchors(100.0);

	// 当前外部请求调度的时间为 120.0s（大于 LastSimTime 100.0s）
	// 修复后应基于 BaseSimTime(100.0) 算出 100.0 + 5.0 + 0.01 = 105.01s！
	ESGAS_Stat OutStat = ESGAS_Stat::MAX_STATS;
	const double WakeTime = F.Component->ComputeNextThresholdEventTime(120.0, OutStat);
	TestEqual(TEXT("Triggering stat is Hunger"), OutStat, ESGAS_Stat::Hunger);
	TestTrue(TEXT("WakeTime is aligned to BaseSimTime (~105s, not delayed to ~125s)"),
		WakeTime >= 105.0 && WakeTime <= 105.05);

	return true;
}

/**
 * 验证 ApplyTagBitChange 在变更 Tag 前先结清旧速率下的衰减并推进 LastSimTime [二轮审计-问题1 深度验收]
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGAS_NPCComponentTagBitChangeAdvanceSimulationTest,
	"CoreGAS.SimGAS.NPCComponent.TagBitChangeAdvanceSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentTagBitChangeAdvanceSimulationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FScopedDefaultSimConfig ConfigGuard;
	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("World created"), WorldScope.IsValid())) return false;
	UWorld* World = WorldScope.GetWorld();

	AActor* Actor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Actor spawned"), Actor)) return false;
	Actor->SetRole(ROLE_Authority);

	USGAS_NPCComponent* Comp = FCGAS_TestScaffold::AddSimNPCComponent(Actor);
	if (!TestNotNull(TEXT("Comp"), Comp)) return false;

	USGAS_StatRegistry* StatReg = FCGAS_TestScaffold::CreateTransientStatRegistry(World);
	if (!TestNotNull(TEXT("StatReg"), StatReg)) return false;
	{
		FSGAS_StatConfig Cfg;
		Cfg.MaxValue = 200;
		Cfg.DefaultValue = 100;
		Cfg.DecayPerMinute = -60.0f; // -1.0/s
		StatReg->StatConfigs.Add(ESGAS_Stat::Hunger, Cfg);
		StatReg->SyncAndRebuildCache();
	}
	Comp->StatRegistry = StatReg;

	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(World);
	if (!TestNotNull(TEXT("TagReg"), TagReg)) return false;
	TagReg->TagBindings.Reset();
	TagReg->ScannedRoots.Reset();
	TagReg->ScannedRoots.AddTag(CGAS_Tags::Sim::State::Root.GetTag());
	TagReg->RebuildFromScannedRoots();
	Comp->TagRegistry = TagReg;

	Comp->InitializeFromRegistry();

	// 模拟处于 t = 10.0s 时落盘：Hunger = 100
	Comp->SetStat(ESGAS_Stat::Hunger, 100);
	Comp->SetLastSimTime(10.0);
	Comp->RefreshAllAnchors(10.0);

	USGAS_SimulationSubsystem* Sub = World->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("SimulationSubsystem exists"), Sub)) return false;
	Sub->SetCurrentSimTime(50.0);

	// 在 t = 50.0s 时由外部玩法添加 Tag，此时 !bIsBatchUpdating
	const FGameplayTag HungryTag = CGAS_Tags::Sim::State::Hungry.GetTag();
	Comp->AddSimTag(HungryTag);

	// 1. LastSimTime 应已对齐至 50.0s
	TestEqual(TEXT("LastSimTime advanced to 50.0s on tag change"), Comp->GetLastSimTime(), 50.0);

	// 2. 10s~50s 期间的 40 秒衰减已正确落盘到 RuntimeStats (100 - 40 = 60)
	TestEqual(TEXT("RuntimeStats Hunger decayed to 60"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(60));

	// 3. 锚点基础数值更新为 60 且 AnchorSimTime 对齐为 50.0s
	TestEqual(TEXT("StatAnchor BaseValue is 60"), Comp->GetStatAnchor(ESGAS_Stat::Hunger).BaseValue, 60.0f);
	TestEqual(TEXT("StatAnchor AnchorSimTime is 50.0"), Comp->GetStatAnchor(ESGAS_Stat::Hunger).AnchorSimTime, 50.0);

	// 4. 验证 bIsPromotedToFullGAS 在权威端的设置与接口联动
	TestFalse(TEXT("Initially not promoted"), Comp->IsPromotedToFullGAS());
	Comp->SetPromotedToFullGAS(true);
	TestTrue(TEXT("Now promoted to FullGAS"), Comp->IsPromotedToFullGAS());
	Comp->SetPromotedToFullGAS(false);
	TestFalse(TEXT("Demoted back to SimGAS"), Comp->IsPromotedToFullGAS());

	return true;
}

/**
 * 验证外部直接调用 SetStat / AddStat / ApplySimImpulse 时先结清历史衰减并推进 LastSimTime，
 * 以及 ApplyTagBitChange 期间的重入防护 [终审边缘细节1 深度验收]
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSGAS_NPCComponentExternalStatMutationTest,
	"CoreGAS.SimGAS.NPCComponent.ExternalStatMutationAdvanceSimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentExternalStatMutationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FScopedDefaultSimConfig ConfigGuard;
	FCGAS_TestWorldScope WorldScope;
	if (!TestTrue(TEXT("World created"), WorldScope.IsValid())) return false;
	UWorld* World = WorldScope.GetWorld();

	AActor* Actor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Actor spawned"), Actor)) return false;
	Actor->SetRole(ROLE_Authority);

	USGAS_NPCComponent* Comp = FCGAS_TestScaffold::AddSimNPCComponent(Actor);
	if (!TestNotNull(TEXT("Comp"), Comp)) return false;

	USGAS_StatRegistry* StatReg = FCGAS_TestScaffold::CreateTransientStatRegistry(World);
	if (!TestNotNull(TEXT("StatReg"), StatReg)) return false;
	{
		FSGAS_StatConfig Cfg;
		Cfg.MaxValue = 200;
		Cfg.DefaultValue = 100;
		Cfg.DecayPerMinute = -60.0f; // -1.0/s
		StatReg->StatConfigs.Add(ESGAS_Stat::Hunger, Cfg);
		StatReg->SyncAndRebuildCache();
	}
	Comp->StatRegistry = StatReg;

	USGAS_TagRegistry* TagReg = FCGAS_TestScaffold::CreateTransientTagRegistry(World);
	if (!TestNotNull(TEXT("TagReg"), TagReg)) return false;
	TagReg->TagBindings.Reset();
	TagReg->ScannedRoots.Reset();
	TagReg->ScannedRoots.AddTag(CGAS_Tags::Sim::State::Root.GetTag());
	TagReg->RebuildFromScannedRoots();
	Comp->TagRegistry = TagReg;

	Comp->InitializeFromRegistry();

	USGAS_SimulationSubsystem* Sub = World->GetSubsystem<USGAS_SimulationSubsystem>();
	if (!TestNotNull(TEXT("SimulationSubsystem exists"), Sub)) return false;

	// 1. 测试 AddStat 在外部调用时先结清历史衰减
	// 初始: t = 10.0s, Hunger = 100
	Comp->SetStat(ESGAS_Stat::Hunger, 100);
	Comp->SetLastSimTime(10.0);
	Comp->RefreshAllAnchors(10.0);

	// 当前时钟推到 50.0s (过去 40s，衰减 40 点)
	Sub->SetCurrentSimTime(50.0);

	// 调用 AddStat(Hunger, +15)：期望先衰减 40 (100 -> 60)，再加 15 -> 75
	const uint8 AddResult = Comp->AddStat(ESGAS_Stat::Hunger, 15);
	TestEqual(TEXT("AddStat correctly applied on post-decay base"), AddResult, static_cast<uint8>(75));
	TestEqual(TEXT("LastSimTime updated to 50.0s"), Comp->GetLastSimTime(), 50.0);

	// 2. 测试 SetStat 在外部调用时推进 LastSimTime
	// 时钟推到 70.0s (过去 20s，75 衰减到 55)
	Sub->SetCurrentSimTime(70.0);
	Comp->SetStat(ESGAS_Stat::Hunger, 90);
	TestEqual(TEXT("SetStat set value to 90"), Comp->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(90));
	TestEqual(TEXT("LastSimTime updated to 70.0s on SetStat"), Comp->GetLastSimTime(), 70.0);

	// 3. 测试 ApplySimImpulse 在外部调用时结清衰减
	// 时钟推到 80.0s (过去 10s，90 衰减到 80)
	Sub->SetCurrentSimTime(80.0);
	const uint8 ImpulseResult = Comp->ApplySimImpulse(FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger), -10, FSGAS_TagSource(FName("TestImpulse")));
	TestEqual(TEXT("ApplySimImpulse applied on post-decay base"), ImpulseResult, static_cast<uint8>(70));
	TestEqual(TEXT("LastSimTime updated to 80.0s on ApplySimImpulse"), Comp->GetLastSimTime(), 80.0);

	// 4. 测试 ApplyTagBitChange 重入防护 (含安全 int32 -> uint8 越界校验)
	// 添加阈值规则：Hunger <= 50 时挂载 Sim.State.Hungry
	const FGameplayTag HungryTag = CGAS_Tags::Sim::State::Hungry.GetTag();
	const int32 HungryBitIndex = TagReg->GetBitIndex(HungryTag);
	if (!TestTrue(TEXT("HungryBit valid"), HungryBitIndex >= 0 && HungryBitIndex < FSGAS_TagMask::MaxBits)) return false;
	const uint8 HungryBit = static_cast<uint8>(HungryBitIndex);

	USGAS_StatThresholdRuleSet* RuleSet = NewObject<USGAS_StatThresholdRuleSet>(World);
	if (!TestNotNull(TEXT("RuleSet"), RuleSet)) return false;
	FSGAS_StatThreshold Rule(ESGAS_Stat::Hunger, ESGAS_ThresholdComparison::LessOrEqual, 50, 60, HungryTag);
	RuleSet->ThresholdRules.Add(Rule);
	Comp->ThresholdRuleSets.Add(RuleSet);
	Comp->BuildThresholdIndex();

	// 当前 t = 80s, Hunger = 70. 时钟推到 110s (过去 30s，Hunger 从 70 衰减到 40 <= 50)
	Sub->SetCurrentSimTime(110.0);

	int32 TagBroadcastCount = 0;
	Comp->OnSimTagChangedNative.AddLambda([&TagBroadcastCount, HungryTag](FGameplayTag Tag, bool bSet)
	{
		if (Tag == HungryTag && bSet) TagBroadcastCount++;
	});

	// 直接调用 ApplyTagBitChange：外部以未置位状态进入，其内部在修改前执行 SettlePendingDecayBeforeExternalChange() ->
	// AdvanceSimulation(110.0) 衰减使 Hunger 降至 40 -> 阈值规则触发 AddSimTag(HungryTag) ->
	// 嵌套设置 TagMask 位并广播一次；随后外层通过 if (TagMask.Test(BitIndex) == bSet) return; 成功拦截二次重复广播！
	Comp->ApplyTagBitChange(HungryBit, true);
	TestTrue(TEXT("HungryTag is set on bitmap"), Comp->HasTag(HungryTag));
	TestEqual(TEXT("Tag was broadcast exactly once (re-entrance avoided duplicate broadcast)"), TagBroadcastCount, 1);

	// 5. 验证未初始化 LastSimTime (-1.0) 外部修改时正确锚定当前时钟
	USGAS_NPCComponent* FreshComp = FCGAS_TestScaffold::AddSimNPCComponent(Actor);
	if (!TestNotNull(TEXT("FreshComp"), FreshComp)) return false;
	FreshComp->StatRegistry = StatReg;
	FreshComp->TagRegistry = TagReg;
	FreshComp->SetLastSimTime(-1.0);
	Sub->SetCurrentSimTime(200.0);
	FreshComp->SetStat(ESGAS_Stat::Hunger, 95);
	TestEqual(TEXT("LastSimTime initialized from negative on external SetStat"), FreshComp->GetLastSimTime(), 200.0);

	return true;
}

// -----------------------------------------------------------------------------
// Test 17: ApplyDecay — 验证单步衰减时亚整数累加器浮点余量不被 ApplyStatChange 抹除 (P0-3 Fix 验收)
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentDecayAccumulatorPreservedTest,
	"CoreGAS.SimGAS.NPCComponent.DecayAccumulatorPreserved",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentDecayAccumulatorPreservedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FNPCFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	FSGAS_StatConfig HungerConfig;
	HungerConfig.MaxValue = 100;
	HungerConfig.DefaultValue = 100;
	HungerConfig.DecayPerMinute = -60.0f; // 每秒 -1.0
	F.Registry->StatConfigs.Add(ESGAS_Stat::Hunger, HungerConfig);
	F.Registry->SyncAndRebuildCache();

	F.Component->SetStat(ESGAS_Stat::Hunger, 100);

	// 1. 调用 ApplyDecay(1.4s) -> -1.4f: 整数步长 Step = -1 (Hunger 变成 99), 余量为 -0.4f
	F.Component->ApplyDecay(1.4f);
	TestEqual(TEXT("Hunger stepped by -1"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(99));
	const uint8 HungerIdx = static_cast<uint8>(ESGAS_Stat::Hunger);
	TestNearlyEqual(TEXT("DecayAccumulator preserved fractional remainder (-0.4)"), F.Component->DecayAccumulator[HungerIdx], -0.4f, 0.01f);

	// 2. 再次调用 ApplyDecay(0.8s) -> 累积 -0.4 + (-0.8) = -1.2f -> 整数步长 -1 (Hunger 变成 98), 余量为 -0.2f
	F.Component->ApplyDecay(0.8f);
	TestEqual(TEXT("Hunger stepped by -1 again"), F.Component->GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(98));
	TestNearlyEqual(TEXT("DecayAccumulator preserved fractional remainder (-0.2)"), F.Component->DecayAccumulator[HungerIdx], -0.2f, 0.01f);

	return true;
}

// -----------------------------------------------------------------------------
// Test 18: 统一属性变化广播与锚点重载安全访问验收
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentUnifiedBroadcastAndAnchorOverloadsTest,
	"CoreGAS.SimGAS.NPCComponent.UnifiedBroadcastAndAnchorOverloads",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentUnifiedBroadcastAndAnchorOverloadsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FNPCFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	FSGAS_StatConfig HungerConfig;
	HungerConfig.MaxValue = 100;
	HungerConfig.DefaultValue = 100;
	HungerConfig.DecayPerMinute = -10.0f;
	F.Registry->StatConfigs.Add(ESGAS_Stat::Hunger, HungerConfig);

	const FSGAS_StatId WarmthId(CGAS_Tags::Sim::Stat::CustomWarmth.GetTag());
	FSGAS_StatConfig WarmthConfig;
	WarmthConfig.StatId = WarmthId;
	WarmthConfig.MaxValue = 100;
	WarmthConfig.DefaultValue = 80;
	WarmthConfig.DecayPerMinute = -5.0f;
	F.Registry->IdStatConfigs.Add(WarmthId, WarmthConfig);
	F.Registry->SyncAndRebuildCache();

	F.Component->InitializeFromRegistry();

	// 1. 验证订阅统一 OnSimStatChangedNative 时，旧版枚举属性的变更亦能正常通知
	FSGAS_StatId ReceivedStatId;
	uint8 ReceivedValue = 0;
	int32 BroadcastCount = 0;
	F.Component->OnSimStatChangedNative.AddLambda([&](FSGAS_StatId InId, uint8 InVal)
	{
		ReceivedStatId = InId;
		ReceivedValue = InVal;
		++BroadcastCount;
	});

	F.Component->SetStat(ESGAS_Stat::Hunger, 75);
	TestEqual(TEXT("Hunger broadcast count"), BroadcastCount, 1);
	TestEqual(TEXT("Unified broadcast received Hunger StatId"), ReceivedStatId, FSGAS_StatId::FromLegacyEnum(ESGAS_Stat::Hunger));
	TestEqual(TEXT("Unified broadcast received Hunger value"), ReceivedValue, static_cast<uint8>(75));

	// 2. 验证自定义属性变更亦触发统一通知
	F.Component->SetStat(WarmthId, 90);
	TestEqual(TEXT("Total broadcast count after Warmth"), BroadcastCount, 2);
	TestEqual(TEXT("Unified broadcast received WarmthId"), ReceivedStatId, WarmthId);
	TestEqual(TEXT("Unified broadcast received Warmth value"), ReceivedValue, static_cast<uint8>(90));

	// 3. 验证 GetStatAnchor 对 MAX_STATS 的边界安全性与重载查询
	const FSGAS_StatAnchor& SentinelAnchor = F.Component->GetStatAnchor(ESGAS_Stat::MAX_STATS);
	TestEqual(TEXT("GetStatAnchor(MAX_STATS) defensively returns empty anchor (Rate=0)"), SentinelAnchor.RatePerMinute, 0.0f);

	uint8 WarmthSlot = 255;
	TestTrue(TEXT("TryGetSlotIndex(WarmthId) must succeed"), F.Registry->TryGetSlotIndex(WarmthId, WarmthSlot));
	const FSGAS_StatAnchor& WarmthAnchorById = F.Component->GetStatAnchor(WarmthId);
	const FSGAS_StatAnchor& WarmthAnchorBySlot = F.Component->GetStatAnchorBySlot(WarmthSlot);
	TestEqual(TEXT("Warmth Anchor BaseValue matches 90"), WarmthAnchorById.BaseValue, 90.0f);
	TestEqual(TEXT("Warmth Anchor by slot matches by id"), WarmthAnchorBySlot.BaseValue, WarmthAnchorById.BaseValue);

	// 4. 验证 GetRuntimeStats 与 GetStatBySlot 访问一致性
	TestEqual(TEXT("GetStatBySlot(WarmthSlot)"), F.Component->GetStatBySlot(WarmthSlot), static_cast<uint8>(90));
	TestEqual(TEXT("GetRuntimeStats().GetStatBySlot(WarmthSlot)"), F.Component->GetRuntimeStats().GetStatBySlot(WarmthSlot), static_cast<uint8>(90));

	return true;
}

// -----------------------------------------------------------------------------
// Test 21: 自定义扩展属性（13..31）的 Profile 注入钳制与 ApplySimImpulse 闭环测试
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_NPCComponentCustomStatImpulseAndInitTest,
	"CoreGAS.SimGAS.NPCComponent.CustomStatImpulseAndInit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_NPCComponentCustomStatImpulseAndInitTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	SGAS_Test::FNPCFixture F;
	if (!TestTrue(TEXT("Fixture built"), F.Build())) return false;

	const FSGAS_StatId CustomSanityId(CGAS_Tags::Sim::Stat::CustomSanity.GetTag());
	FSGAS_StatConfig SanityCfg;
	SanityCfg.StatId = CustomSanityId;
	SanityCfg.MaxValue = 100;
	SanityCfg.DefaultValue = 50;
	SanityCfg.DecayPerMinute = -10.0f;
	F.Registry->IdStatConfigs.Add(CustomSanityId, SanityCfg);
	F.Registry->SyncAndRebuildCache();

	// 1. 测试 InitializeFromSimProfileData 对超限数值的规范钳制与脏标记
	TMap<FSGAS_StatId, uint8> InitOverrides;
	InitOverrides.Add(CustomSanityId, 150); // 超过 MaxValue(100)

	F.Component->InitializeFromSimProfileData(
		F.Registry,
		InitOverrides,
		FGameplayTagContainer(),
		TArray<USGAS_StatThresholdRuleSet*>(),
		/*bInAutoSimulate=*/true);

	TestEqual(TEXT("Custom stat clamped to MaxValue(100) on profile init"),
		F.Component->GetStat(CustomSanityId), static_cast<uint8>(100));

	// 2. 测试 ApplySimImpulse 对自定义属性的完整闭环
	FSGAS_StatId BroadcastStatId;
	uint8 BroadcastVal = 0;
	int32 StatBroadcastCount = 0;
	F.Component->OnSimStatChangedNative.AddLambda([&](FSGAS_StatId InId, uint8 InVal)
	{
		BroadcastStatId = InId;
		BroadcastVal = InVal;
		++StatBroadcastCount;
	});

	FGameplayTag AttrChangedTag;
	float AttrChangedVal = 0.0f;
	int32 AttrChangedCount = 0;
	F.Component->AttributeChangedNative.AddLambda([&](FGameplayTag InTag, float InVal)
	{
		AttrChangedTag = InTag;
		AttrChangedVal = InVal;
		++AttrChangedCount;
	});

	FGameplayTag ImpulseTag;
	int32 ImpulseDelta = 0;
	uint8 ImpulseNewVal = 0;
	FName ImpulseSource;
	int32 ImpulseBroadcastCount = 0;
	F.Component->OnSimImpulseAppliedNative.AddLambda([&](FGameplayTag InTag, int32 InDelta, uint8 InNewVal, FName InSource)
	{
		ImpulseTag = InTag;
		ImpulseDelta = InDelta;
		ImpulseNewVal = InNewVal;
		ImpulseSource = InSource;
		++ImpulseBroadcastCount;
	});

	const uint8 ImpulseResult = F.Component->ApplySimImpulse(
		CustomSanityId,
		-30,
		FSGAS_TagSource(FName(TEXT("CombatExertion"))));

	TestEqual(TEXT("ApplySimImpulse returned clamped value 70"), ImpulseResult, static_cast<uint8>(70));
	TestEqual(TEXT("GetStat reflects impulse 70"), F.Component->GetStat(CustomSanityId), static_cast<uint8>(70));

	// 验证广播正常触发
	TestEqual(TEXT("OnSimStatChangedNative fired for custom stat"), StatBroadcastCount, 1);
	TestEqual(TEXT("Broadcast StatId matches CustomSanityId"), BroadcastStatId, CustomSanityId);
	TestEqual(TEXT("Broadcast value is 70"), BroadcastVal, static_cast<uint8>(70));

	TestEqual(TEXT("AttributeChangedNative fired for custom stat"), AttrChangedCount, 1);
	TestEqual(TEXT("AttributeChangedTag matches custom stat tag"), AttrChangedTag, CustomSanityId.GetTag());
	TestEqual(TEXT("AttributeChangedVal is 70.0f"), AttrChangedVal, 70.0f);

	TestEqual(TEXT("OnSimImpulseAppliedNative fired"), ImpulseBroadcastCount, 1);
	TestEqual(TEXT("ImpulseTag matches custom stat tag"), ImpulseTag, CustomSanityId.GetTag());
	TestEqual(TEXT("ImpulseDelta matches -30"), ImpulseDelta, -30);
	TestEqual(TEXT("ImpulseNewVal matches 70"), ImpulseNewVal, static_cast<uint8>(70));
	TestEqual(TEXT("ImpulseSource matches CombatExertion"), ImpulseSource, FName(TEXT("CombatExertion")));

	// 验证 StatAnchors 正确刷新
	uint8 SlotIndex = 255;
	TestTrue(TEXT("TryGetSlotIndex succeeds for CustomSanityId"), F.Registry->TryGetSlotIndex(CustomSanityId, SlotIndex));
	const FSGAS_StatAnchor& Anchor = F.Component->GetStatAnchorBySlot(SlotIndex);
	TestEqual(TEXT("Anchor BaseValue refreshed to 70.0f"), Anchor.BaseValue, 70.0f);
	TestEqual(TEXT("Anchor RatePerMinute refreshed to -10.0f"), Anchor.RatePerMinute, -10.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
