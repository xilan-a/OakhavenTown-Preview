// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Solvers/CCB_DefenseSolver.h"
#include "Data/CCB_GuardProfile.h"

/**
 * 1. 防护扇区半角边界临界测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_DefenseAngleThresholdTest, "CoreCombat.Defense.FacingAngleThreshold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_DefenseAngleThresholdTest::RunTest(const FString& Parameters)
{
	UCCB_GuardProfile* Profile = NewObject<UCCB_GuardProfile>();
	Profile->HalfAngleDegrees = 75.0f;
	Profile->DamageMitigationRatio = 0.8f;
	Profile->ParryWindowDurationSeconds = 0.1f;

	const FVector Facing(1.0f, 0.0f, 0.0f);

	// 正面 0 度 -> Blocked
	FCCB_DefenseOutput Out0 = FCCB_DefenseSolver::EvaluateDefense(Facing, FVector(1.0f, 0.0f, 0.0f), FGameplayTag::EmptyTag, Profile, 100.0f, 100.0f, 0.0, 1.0);
	TestEqual(TEXT("0 deg is Blocked"), Out0.Result, ECCB_DefenseResult::Blocked);
	TestNearlyEqual(TEXT("80% damage mitigated"), Out0.FinalDamage, 20.0f, 1e-3f);

	// 74.9 度 -> 仍处于 75 度保护角内 -> Blocked
	const float Rad749 = FMath::DegreesToRadians(74.9f);
	FCCB_DefenseOutput Out749 = FCCB_DefenseSolver::EvaluateDefense(Facing, FVector(FMath::Cos(Rad749), FMath::Sin(Rad749), 0.0f), FGameplayTag::EmptyTag, Profile, 100.0f, 100.0f, 0.0, 1.0);
	TestEqual(TEXT("74.9 deg is Blocked"), Out749.Result, ECCB_DefenseResult::Blocked);

	// 75.1 度 -> 超出 75 度保护角 -> None
	const float Rad751 = FMath::DegreesToRadians(75.1f);
	FCCB_DefenseOutput Out751 = FCCB_DefenseSolver::EvaluateDefense(Facing, FVector(FMath::Cos(Rad751), FMath::Sin(Rad751), 0.0f), FGameplayTag::EmptyTag, Profile, 100.0f, 100.0f, 0.0, 1.0);
	TestEqual(TEXT("75.1 deg is None"), Out751.Result, ECCB_DefenseResult::None);
	TestNearlyEqual(TEXT("Full damage received"), Out751.FinalDamage, 100.0f, 1e-3f);

	return true;
}

/**
 * 2. 招架窗口与网络延迟公平宽限测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_DefenseParryGraceTest, "CoreCombat.Defense.ParryWindowAndLatencyGrace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_DefenseParryGraceTest::RunTest(const FString& Parameters)
{
	UCCB_GuardProfile* Profile = NewObject<UCCB_GuardProfile>();
	Profile->HalfAngleDegrees = 90.0f;
	Profile->ParryWindowDurationSeconds = 0.20f;
	Profile->ParryLatencyGraceCapSeconds = 0.08f;
	Profile->ParryMitigationRatio = 1.0f;

	const FVector Facing(1.0f, 0.0f, 0.0f);
	const FVector Incoming(1.0f, 0.0f, 0.0f);

	// 1. 本地举盾 0.10s 受击 -> 在 0.20s 窗口内 -> 完美招架 (免伤 100%)
	FCCB_DefenseOutput OutParry = FCCB_DefenseSolver::EvaluateDefense(Facing, Incoming, FGameplayTag::EmptyTag, Profile, 100.0f, 100.0f, 10.0, 10.10, 0.0f);
	TestEqual(TEXT("Hit at 0.10s is Parried"), OutParry.Result, ECCB_DefenseResult::Parried);
	TestNearlyEqual(TEXT("0 damage on parry"), OutParry.FinalDamage, 0.0f, 1e-3f);
	TestTrue(TEXT("Attacker stagger triggered"), OutParry.bTriggerStaggerOnAttacker);

	// 2. 本地举盾 0.24s 受击，零延迟 (RTT = 0) -> 超过 0.20s -> 普通格挡
	FCCB_DefenseOutput OutZeroRTT = FCCB_DefenseSolver::EvaluateDefense(Facing, Incoming, FGameplayTag::EmptyTag, Profile, 100.0f, 100.0f, 10.0, 10.24, 0.0f);
	TestEqual(TEXT("Hit at 0.24s without lag is Blocked"), OutZeroRTT.Result, ECCB_DefenseResult::Blocked);

	// 3. 相同举盾 0.24s 受击，但防御方存在 100ms 延迟 (RTT = 0.10s -> 宽限 50ms -> 有效窗口 0.25s) -> 成功招架！
	FCCB_DefenseOutput OutLagGrace = FCCB_DefenseSolver::EvaluateDefense(Facing, Incoming, FGameplayTag::EmptyTag, Profile, 100.0f, 100.0f, 10.0, 10.24, 0.10f);
	TestEqual(TEXT("Hit at 0.24s with 100ms RTT is Parried via grace"), OutLagGrace.Result, ECCB_DefenseResult::Parried);

	return true;
}

/**
 * 3. 体力不足破防 (GuardBreak) 测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_DefenseStaminaBreakTest, "CoreCombat.Defense.StaminaBreakAndMitigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_DefenseStaminaBreakTest::RunTest(const FString& Parameters)
{
	UCCB_GuardProfile* Profile = NewObject<UCCB_GuardProfile>();
	Profile->HalfAngleDegrees = 90.0f;
	Profile->DamageMitigationRatio = 0.8f;      // 减免 80% (吸收 80 点)
	Profile->StaminaCostPerDamage = 0.5f;       // 80 * 0.5 = 40 点体力
	Profile->ParryWindowDurationSeconds = 0.05f;

	const FVector Facing(1.0f, 0.0f, 0.0f);
	const FVector Incoming(1.0f, 0.0f, 0.0f);

	// 充足体力 (50 点) -> 格挡成功，消耗 40 体力
	FCCB_DefenseOutput OutSuccess = FCCB_DefenseSolver::EvaluateDefense(Facing, Incoming, FGameplayTag::EmptyTag, Profile, 100.0f, 50.0f, 0.0, 1.0);
	TestEqual(TEXT("Sufficient stamina results in Blocked"), OutSuccess.Result, ECCB_DefenseResult::Blocked);
	TestNearlyEqual(TEXT("Consumed 40 stamina"), OutSuccess.StaminaConsumed, 40.0f, 1e-3f);
	TestNearlyEqual(TEXT("Took 20 damage"), OutSuccess.FinalDamage, 20.0f, 1e-3f);

	// 不足体力 (20 点 < 40 点) -> 触发破防 (GuardBroken)
	FCCB_DefenseOutput OutBroken = FCCB_DefenseSolver::EvaluateDefense(Facing, Incoming, FGameplayTag::EmptyTag, Profile, 100.0f, 20.0f, 0.0, 1.0);
	TestEqual(TEXT("Insufficient stamina results in GuardBroken"), OutBroken.Result, ECCB_DefenseResult::GuardBroken);
	TestNearlyEqual(TEXT("Consumed all remaining 20 stamina"), OutBroken.StaminaConsumed, 20.0f, 1e-3f);
	TestTrue(TEXT("Took partial break damage"), OutBroken.FinalDamage > 20.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
