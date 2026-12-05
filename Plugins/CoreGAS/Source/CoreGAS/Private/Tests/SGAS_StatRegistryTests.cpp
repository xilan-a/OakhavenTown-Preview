// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/SGAS_StatRegistry.h"
#include "Types/CGAS_Tags.h"
#include "NativeGameplayTags.h"
#include "UObject/Package.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_00, "Sim.Stat.TestCustom00");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_01, "Sim.Stat.TestCustom01");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_02, "Sim.Stat.TestCustom02");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_03, "Sim.Stat.TestCustom03");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_04, "Sim.Stat.TestCustom04");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_05, "Sim.Stat.TestCustom05");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_06, "Sim.Stat.TestCustom06");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_07, "Sim.Stat.TestCustom07");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_08, "Sim.Stat.TestCustom08");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_09, "Sim.Stat.TestCustom09");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_10, "Sim.Stat.TestCustom10");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_11, "Sim.Stat.TestCustom11");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_12, "Sim.Stat.TestCustom12");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_13, "Sim.Stat.TestCustom13");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_14, "Sim.Stat.TestCustom14");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_15, "Sim.Stat.TestCustom15");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_16, "Sim.Stat.TestCustom16");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_17, "Sim.Stat.TestCustom17");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_18, "Sim.Stat.TestCustom18");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_19, "Sim.Stat.TestCustom19");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_20, "Sim.Stat.TestCustom20");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Sim_Stat_Custom_21, "Sim.Stat.TestCustom21");

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_StatRegistryLookupTest,
	"CoreGAS.SimGAS.StatRegistry.Lookup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_StatRegistryLookupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USGAS_StatRegistry* Registry = NewObject<USGAS_StatRegistry>(GetTransientPackage());
	if (!TestNotNull(TEXT("Registry"), Registry)) return false;

	// Configured entry — Hunger with custom values.
	FSGAS_StatConfig HungerConfig;
	HungerConfig.MaxValue = 200;
	HungerConfig.DefaultValue = 50;
	HungerConfig.DecayPerMinute = -1.5f;
	HungerConfig.AssociatedTag = CGAS_Tags::Sim::Stat::Hunger.GetTag();

	Registry->StatConfigs.Add(ESGAS_Stat::Hunger, HungerConfig);
	Registry->SyncAndRebuildCache();

	const FSGAS_StatConfig& Hunger = Registry->GetConfig(ESGAS_Stat::Hunger);
	TestEqual(TEXT("Hunger.MaxValue"), Hunger.MaxValue, static_cast<uint8>(200));
	TestEqual(TEXT("Hunger.DefaultValue"), Hunger.DefaultValue, static_cast<uint8>(50));
	TestEqual(TEXT("Hunger.DecayPerMinute"), Hunger.DecayPerMinute, -1.5f);

	TestEqual(TEXT("BP getter — DefaultValue"),
		Registry->GetDefaultValue(ESGAS_Stat::Hunger), static_cast<uint8>(50));
	TestEqual(TEXT("BP getter — MaxValue"),
		Registry->GetMaxValue(ESGAS_Stat::Hunger), static_cast<uint8>(200));

	// Reverse lookup tag -> stat.
	const ESGAS_Stat Found = Registry->FindStatByTag(CGAS_Tags::Sim::Stat::Hunger.GetTag());
	TestEqual(TEXT("FindStatByTag(Sim.Stat.Hunger)"), static_cast<uint8>(Found), static_cast<uint8>(ESGAS_Stat::Hunger));

	// Reverse lookup misses cleanly.
	const ESGAS_Stat NotFound = Registry->FindStatByTag(CGAS_Tags::Sim::Stat::Mood.GetTag());
	TestEqual(TEXT("FindStatByTag(unmapped) -> MAX_STATS"), static_cast<uint8>(NotFound), static_cast<uint8>(ESGAS_Stat::MAX_STATS));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_StatRegistryFallbackTest,
	"CoreGAS.SimGAS.StatRegistry.Fallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_StatRegistryFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USGAS_StatRegistry* Registry = NewObject<USGAS_StatRegistry>(GetTransientPackage());
	if (!TestNotNull(TEXT("Registry"), Registry)) return false;

	// Missing entry — fallback config with hard-coded defaults must still be safe.
	const FSGAS_StatConfig& Fallback = Registry->GetConfig(ESGAS_Stat::Mood);
	TestEqual(TEXT("Fallback MaxValue"), Fallback.MaxValue, static_cast<uint8>(255));
	TestEqual(TEXT("Fallback DefaultValue"), Fallback.DefaultValue, static_cast<uint8>(100));
	TestEqual(TEXT("Fallback DecayPerMinute"), Fallback.DecayPerMinute, 0.f);
	TestFalse(TEXT("Fallback AssociatedTag invalid"), Fallback.AssociatedTag.IsValid());

	return true;
}

// -----------------------------------------------------------------------------
// WP3.2 StatId 资产化与数据校验测试
// -----------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_StatRegistryIdAssetizationTest,
	"CoreGAS.SimGAS.StatRegistry.IdAssetization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_StatRegistryIdAssetizationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USGAS_StatRegistry* Registry = NewObject<USGAS_StatRegistry>(GetTransientPackage());
	if (!TestNotNull(TEXT("Registry 实例化成功"), Registry)) return false;

	// 1. 注册 Hunger (存在于旧枚举)
	FSGAS_StatId HungerId(CGAS_Tags::Sim::Stat::Hunger.GetTag());
	FSGAS_StatConfig HungerCfg;
	HungerCfg.StatId = HungerId;
	HungerCfg.DisplayName = NSLOCTEXT("Test", "Hunger", "饥饿度");
	HungerCfg.DefaultValue = 60;
	HungerCfg.MaxValue = 200;
	HungerCfg.DecayPerMinute = -2.0f;
	HungerCfg.bReplicateToClient = true;
	HungerCfg.QuantizationBits = 4;
	Registry->IdStatConfigs.Add(HungerId, HungerCfg);

	// 2. 注册纯 Tag 属性 (对应旧枚举 Energy)
	const FSGAS_StatId EnergyId(CGAS_Tags::Sim::Stat::Energy.GetTag());
	FSGAS_StatConfig EnergyCfg;
	EnergyCfg.StatId = EnergyId;
	EnergyCfg.DisplayName = NSLOCTEXT("Test", "Energy", "精力值");
	EnergyCfg.DefaultValue = 100;
	EnergyCfg.MaxValue = 100;
	EnergyCfg.DecayPerMinute = -0.5f;
	EnergyCfg.bReplicateToClient = false;
	EnergyCfg.QuantizationBits = 0;
	Registry->IdStatConfigs.Add(EnergyId, EnergyCfg);

	Registry->SyncAndRebuildCache();

	// 验证 HasStat 与快速检索
	TestTrue(TEXT("HasStat(HungerId) 应为 true"), Registry->HasStat(HungerId));
	TestTrue(TEXT("HasStat(EnergyId) 应为 true"), Registry->HasStat(EnergyId));
	TestEqual(TEXT("GetDefaultValueById(HungerId)"), Registry->GetDefaultValueById(HungerId), static_cast<uint8>(60));
	TestEqual(TEXT("GetMaxValueById(HungerId)"), Registry->GetMaxValueById(HungerId), static_cast<uint8>(200));
	TestEqual(TEXT("GetDecayPerMinuteById(HungerId)"), Registry->GetDecayPerMinuteById(HungerId), -2.0f);
	TestTrue(TEXT("ShouldReplicate(HungerId) 应为 true"), Registry->ShouldReplicate(HungerId));
	TestEqual(TEXT("GetQuantizationBits(HungerId) 应为 4"), Registry->GetQuantizationBits(HungerId), static_cast<uint8>(4));

	// 验证双向同步到旧版接口
	const FSGAS_StatConfig& LegacyHunger = Registry->GetConfig(ESGAS_Stat::Hunger);
	TestEqual(TEXT("通过旧版枚举 GetConfig 获取到新值"), LegacyHunger.DefaultValue, static_cast<uint8>(60));

	TArray<FSGAS_StatId> AllIds;
	Registry->GetAllStatIds(AllIds);
	TestTrue(TEXT("AllIds 包含 HungerId"), AllIds.Contains(HungerId));
	TestTrue(TEXT("AllIds 包含 EnergyId"), AllIds.Contains(EnergyId));

	// 验证旧枚举属性映射到 0..12 槽位
	uint8 EnergySlot = 255;
	TestTrue(TEXT("TryGetSlotIndex(EnergyId) 应返回 true"), Registry->TryGetSlotIndex(EnergyId, EnergySlot));
	TestEqual(TEXT("EnergySlot 对应旧枚举槽位 (5)"), EnergySlot, static_cast<uint8>(ESGAS_Stat::Energy));

	// 3. 注册真正的自定义扩展属性 (无对应 C++ 枚举，分配在 13..31 动态槽位) [P1-3]
	const FSGAS_StatId WarmthId(CGAS_Tags::Sim::Stat::CustomWarmth.GetTag());
	FSGAS_StatConfig WarmthCfg;
	WarmthCfg.StatId = WarmthId;
	WarmthCfg.DisplayName = NSLOCTEXT("Test", "Warmth", "温暖度");
	WarmthCfg.DefaultValue = 80;
	WarmthCfg.MaxValue = 100;
	WarmthCfg.DecayPerMinute = -1.0f;
	Registry->IdStatConfigs.Add(WarmthId, WarmthCfg);
	Registry->SyncAndRebuildCache();

	// 验证动态槽位索引分配 (P1-3 修复验收)
	uint8 CustomSlot = 255;
	TestTrue(TEXT("TryGetSlotIndex(WarmthId) 应返回 true"), Registry->TryGetSlotIndex(WarmthId, CustomSlot));
	TestTrue(TEXT("CustomSlot 必须在 13..31 范围内"), CustomSlot >= FSGAS_RuntimeStats::NumLegacyStats && CustomSlot < FSGAS_RuntimeStats::NumStats);
	const FSGAS_StatConfig* SlotCfg = Registry->GetConfigBySlot(CustomSlot);
	TestNotNull(TEXT("GetConfigBySlot(CustomSlot) 必须返回有效配置"), SlotCfg);
	if (SlotCfg)
	{
		TestEqual(TEXT("SlotCfg->StatId 必须等于 WarmthId"), SlotCfg->StatId, WarmthId);
		TestEqual(TEXT("SlotCfg->DefaultValue"), SlotCfg->DefaultValue, static_cast<uint8>(80));
	}

#if WITH_EDITOR
	// 验证有效配置的 DataValidation
	{
		FDataValidationContext Context;
		const EDataValidationResult Res = Registry->IsDataValid(Context);
		TestEqual(TEXT("合法注册表应当通过 DataValidation"), Res, EDataValidationResult::Valid);
	}

	// 验证 DefaultValue > MaxValue 拦截
	EnergyCfg.DefaultValue = 150;
	EnergyCfg.MaxValue = 100;
	Registry->IdStatConfigs.Add(EnergyId, EnergyCfg);
	{
		FDataValidationContext Context;
		const EDataValidationResult Res = Registry->IsDataValid(Context);
		TestEqual(TEXT("DefaultValue > MaxValue 应当拦截失败"), Res, EDataValidationResult::Invalid);
	}
#endif

	return true;
}

// -----------------------------------------------------------------------------
// Test 4: 验证动态注册超过 19 个自定义属性时的槽位耗尽安全防线与字典序稳定分配
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_StatRegistryExceedCustomSlotsTest,
	"CoreGAS.SimGAS.StatRegistry.ExceedCustomSlots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_StatRegistryExceedCustomSlotsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USGAS_StatRegistry* Registry = NewObject<USGAS_StatRegistry>(GetTransientPackage());
	if (!TestNotNull(TEXT("Registry"), Registry)) return false;

	const FGameplayTag Tags[] = {
		TAG_Sim_Stat_Custom_00, TAG_Sim_Stat_Custom_01, TAG_Sim_Stat_Custom_02, TAG_Sim_Stat_Custom_03,
		TAG_Sim_Stat_Custom_04, TAG_Sim_Stat_Custom_05, TAG_Sim_Stat_Custom_06, TAG_Sim_Stat_Custom_07,
		TAG_Sim_Stat_Custom_08, TAG_Sim_Stat_Custom_09, TAG_Sim_Stat_Custom_10, TAG_Sim_Stat_Custom_11,
		TAG_Sim_Stat_Custom_12, TAG_Sim_Stat_Custom_13, TAG_Sim_Stat_Custom_14, TAG_Sim_Stat_Custom_15,
		TAG_Sim_Stat_Custom_16, TAG_Sim_Stat_Custom_17, TAG_Sim_Stat_Custom_18, TAG_Sim_Stat_Custom_19,
		TAG_Sim_Stat_Custom_20, TAG_Sim_Stat_Custom_21
	};
	constexpr int32 TotalTags = UE_ARRAY_COUNT(Tags);

	for (int32 i = 0; i < TotalTags; ++i)
	{
		const FSGAS_StatId StatId(Tags[i]);
		FSGAS_StatConfig Cfg;
		Cfg.StatId = StatId;
		Cfg.DefaultValue = static_cast<uint8>(i);
		Cfg.MaxValue = 100;
		Registry->IdStatConfigs.Add(StatId, Cfg);
	}

	Registry->SyncAndRebuildCache();

	// 前 19 个自定义属性 (00..18) 必须按字典序稳定映射到 13..31 物理槽位
	for (int32 i = 0; i < 19; ++i)
	{
		const FSGAS_StatId StatId(Tags[i]);
		uint8 OutSlot = 255;
		TestTrue(*FString::Printf(TEXT("Custom_%02d must be assigned a slot"), i), Registry->TryGetSlotIndex(StatId, OutSlot));
		TestEqual(*FString::Printf(TEXT("Custom_%02d slot must equal %d"), i, 13 + i), OutSlot, static_cast<uint8>(13 + i));
		const FSGAS_StatConfig* Cfg = Registry->GetConfigBySlot(OutSlot);
		TestNotNull(*FString::Printf(TEXT("GetConfigBySlot(%d) not null"), OutSlot), Cfg);
		if (Cfg)
		{
			TestEqual(TEXT("Config StatId matches"), Cfg->StatId, StatId);
		}
	}

	// 第 20 个及后续超出上限的属性 (19..21) 必须安全降级
	for (int32 i = 19; i < TotalTags; ++i)
	{
		const FSGAS_StatId StatId(Tags[i]);
		uint8 OutSlot = 0;
		TestFalse(*FString::Printf(TEXT("Custom_%02d (exceeded) must return false"), i), Registry->TryGetSlotIndex(StatId, OutSlot));
		TestEqual(*FString::Printf(TEXT("Custom_%02d GetSlotIndex must return INDEX_NONE"), i), Registry->GetSlotIndex(StatId), static_cast<uint8>(INDEX_NONE));
		const FSGAS_StatConfig& Cfg = Registry->GetConfigById(StatId);
		TestEqual(TEXT("Exceeded Cfg.SlotIndex must be INDEX_NONE"), Cfg.SlotIndex, static_cast<uint8>(INDEX_NONE));
	}

	// 越界槽位查询保护
	TestNull(TEXT("GetConfigBySlot(32) returns nullptr"), Registry->GetConfigBySlot(32));
	TestNull(TEXT("GetConfigBySlot(255) returns nullptr"), Registry->GetConfigBySlot(255));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_StatRegistryAutoStatIdSyncTest,
	"CoreGAS.SimGAS.StatRegistry.AutoStatIdSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_StatRegistryAutoStatIdSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	USGAS_StatRegistry* Registry = NewObject<USGAS_StatRegistry>(GetTransientPackage());
	if (!TestNotNull(TEXT("Registry"), Registry)) return false;

	const FSGAS_StatId CustomStatId(CGAS_Tags::Sim::Stat::CustomWarmth.GetTag());

	// 模拟策划在配置 Map 时仅填写了 Key，Value 内部 StatId 与 AssociatedTag 留空
	FSGAS_StatConfig UnsetFieldsConfig;
	UnsetFieldsConfig.MaxValue = 100;
	UnsetFieldsConfig.DefaultValue = 50;
	Registry->IdStatConfigs.Add(CustomStatId, UnsetFieldsConfig);

	Registry->SyncAndRebuildCache();

	// 验证 1：Value 内部 StatId 与 AssociatedTag 自动同步自 Key
	const FSGAS_StatConfig& CachedCfg = Registry->GetConfigById(CustomStatId);
	TestEqual(TEXT("Config StatId synced from Key"), CachedCfg.StatId, CustomStatId);
	TestEqual(TEXT("Config AssociatedTag defaulted to Key Tag"), CachedCfg.AssociatedTag, CustomStatId.Tag);

	// 验证 2：按分配的槽位读取 Config，StatId 必须有效且一致
	uint8 SlotIndex = static_cast<uint8>(INDEX_NONE);
	TestTrue(TEXT("Custom stat allocated a slot"), Registry->TryGetSlotIndex(CustomStatId, SlotIndex));
	const FSGAS_StatConfig* SlotCfg = Registry->GetConfigBySlot(SlotIndex);
	if (TestNotNull(TEXT("ConfigBySlot not null"), SlotCfg))
	{
		TestEqual(TEXT("SlotConfig StatId matches Key"), SlotCfg->StatId, CustomStatId);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
