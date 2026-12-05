// Copyright Cooker. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/SGAS_StatTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_RuntimeStatsBasicTest,
	"CoreGAS.SimGAS.RuntimeStats.Basic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_RuntimeStatsBasicTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Compile-time guarantees we rely on for replication & layout.
	static_assert(sizeof(FSGAS_RuntimeStats::Stats) == FSGAS_RuntimeStats::NumStats,
		"Stats array must be tightly packed.");
	TestTrue(TEXT("NumStats <= 32"), FSGAS_RuntimeStats::NumStats <= 32);

	FSGAS_RuntimeStats Block;

	// Constructor must zero the whole array.
	for (uint8 i = 0; i < FSGAS_RuntimeStats::NumStats; ++i)
	{
		TestEqual(FString::Printf(TEXT("Stats[%u] zeroed"), i), Block.Stats[i], static_cast<uint8>(0));
	}

	// Set/Get round-trip.
	Block.SetStat(ESGAS_Stat::Hunger, 100);
	Block.SetStat(ESGAS_Stat::Money, 250);
	TestEqual(TEXT("Hunger after Set"), Block.GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(100));
	TestEqual(TEXT("Money after Set"),  Block.GetStat(ESGAS_Stat::Money),  static_cast<uint8>(250));

	// Other slots untouched.
	TestEqual(TEXT("Mood untouched"), Block.GetStat(ESGAS_Stat::Mood), static_cast<uint8>(0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_RuntimeStatsAddClampTest,
	"CoreGAS.SimGAS.RuntimeStats.AddClamp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_RuntimeStatsAddClampTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FSGAS_RuntimeStats Block;
	Block.SetStat(ESGAS_Stat::Hunger, 50);

	// Positive delta within range.
	uint8 Result = Block.AddStat(ESGAS_Stat::Hunger, 30, /*MaxValue=*/255);
	TestEqual(TEXT("Add +30 → 80"), Result, static_cast<uint8>(80));
	TestEqual(TEXT("Stored 80"),    Block.GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(80));

	// Negative delta within range.
	Result = Block.AddStat(ESGAS_Stat::Hunger, -10);
	TestEqual(TEXT("Add -10 → 70"), Result, static_cast<uint8>(70));

	// Underflow clamp at 0.
	Result = Block.AddStat(ESGAS_Stat::Hunger, -200);
	TestEqual(TEXT("Underflow clamps to 0"), Result, static_cast<uint8>(0));
	TestEqual(TEXT("Stored 0"),              Block.GetStat(ESGAS_Stat::Hunger), static_cast<uint8>(0));

	// Overflow clamp respecting custom MaxValue (e.g., relationship cap = 100).
	Block.SetStat(ESGAS_Stat::RelationshipPlayer1, 90);
	Result = Block.AddStat(ESGAS_Stat::RelationshipPlayer1, 50, /*MaxValue=*/100);
	TestEqual(TEXT("Overflow clamps to MaxValue=100"), Result, static_cast<uint8>(100));

	// Overflow clamp at default 255.
	Block.SetStat(ESGAS_Stat::Money, 250);
	Result = Block.AddStat(ESGAS_Stat::Money, 100);
	TestEqual(TEXT("Overflow clamps to 255"), Result, static_cast<uint8>(255));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_RuntimeStatsEqualityTest,
	"CoreGAS.SimGAS.RuntimeStats.Equality",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_RuntimeStatsEqualityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FSGAS_RuntimeStats A;
	FSGAS_RuntimeStats B;
	TestTrue(TEXT("Default-constructed blocks equal"), A == B);

	A.SetStat(ESGAS_Stat::Hunger, 1);
	TestTrue(TEXT("Differing blocks unequal"), A != B);
	TestFalse(TEXT("operator== returns false on diff"), A == B);

	B.SetStat(ESGAS_Stat::Hunger, 1);
	TestTrue(TEXT("After matching, equal again"), A == B);

	// ResetAll wipes everything.
	A.SetStat(ESGAS_Stat::Money, 200);
	A.ResetAll();
	for (uint8 i = 0; i < FSGAS_RuntimeStats::NumStats; ++i)
	{
		TestEqual(FString::Printf(TEXT("After Reset Stats[%u] == 0"), i), A.Stats[i], static_cast<uint8>(0));
	}

	return true;
}

// -----------------------------------------------------------------------------
// Test 4: 验证 Legacy 枚举边界保护与自定义物理槽位 (13..31) 访问隔离
// -----------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSGAS_RuntimeStatsSlotBoundaryIsolationTest,
	"CoreGAS.SimGAS.RuntimeStats.SlotBoundaryIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSGAS_RuntimeStatsSlotBoundaryIsolationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FSGAS_RuntimeStats Block;

	// 1. 验证通过 MAX_STATS (13) 访问被严格拦截，绝不越界读写槽位 13
	TestEqual(TEXT("GetStat(MAX_STATS) defensively returns 0"), Block.GetStat(ESGAS_Stat::MAX_STATS), static_cast<uint8>(0));

	Block.SetStat(ESGAS_Stat::MAX_STATS, 123);
	TestEqual(TEXT("SetStat(MAX_STATS) must not write to Stats[13]"), Block.Stats[13], static_cast<uint8>(0));

	const uint8 AddRes = Block.AddStat(ESGAS_Stat::MAX_STATS, 50);
	TestEqual(TEXT("AddStat(MAX_STATS) must return 0"), AddRes, static_cast<uint8>(0));
	TestEqual(TEXT("AddStat(MAX_STATS) must not mutate Stats[13]"), Block.Stats[13], static_cast<uint8>(0));

	// 2. 验证通过 Slot 接口读写 13..31 正常工作
	Block.SetStatBySlot(13, 88);
	TestEqual(TEXT("SetStatBySlot(13) sets Stats[13]"), Block.GetStatBySlot(13), static_cast<uint8>(88));
	TestEqual(TEXT("Stats[13] matches"), Block.Stats[13], static_cast<uint8>(88));

	const uint8 AddedSlot = Block.AddStatBySlot(13, 12, 100);
	TestEqual(TEXT("AddStatBySlot(13, +12) -> 100"), AddedSlot, static_cast<uint8>(100));
	TestEqual(TEXT("Stats[13] updated to 100"), Block.GetStatBySlot(13), static_cast<uint8>(100));

	// 3. 验证 Slot >= 32 越界访问安全防御
	TestEqual(TEXT("GetStatBySlot(32) returns 0"), Block.GetStatBySlot(32), static_cast<uint8>(0));
	Block.SetStatBySlot(32, 200); // 必须是安全 no-op
	TestEqual(TEXT("AddStatBySlot(32) returns 0"), Block.AddStatBySlot(32, 10), static_cast<uint8>(0));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
