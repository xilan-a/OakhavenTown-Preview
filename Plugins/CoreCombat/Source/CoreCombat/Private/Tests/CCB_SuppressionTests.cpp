// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Solvers/CCB_SuppressionSolver.h"
#include "Components/CCB_SuppressionComponent.h"
#include "Types/CCB_SuppressionTypes.h"

/**
 * P1/压制落地：纯累积函数——规则集缩放生效、上限钳制到 1。
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SuppressionAccumulateTest,
	"CoreCombat.Suppression.AccumulateScalesAndClamps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SuppressionAccumulateTest::RunTest(const FString& Parameters)
{
	const FCCB_SuppressionConfig Config =
		UCCB_SuppressionSolver::MakeDefaultSuppressionConfig();

	FCCB_SuppressionEvent Event;
	Event.CalculatedIntensity = 0.8f;

	// 基础累积
	TestNearlyEqual(TEXT("Accumulate adds intensity"),
		UCCB_SuppressionComponent::AccumulateSuppression(0.0f, Event, Config, 1.0f),
		0.8f, 1e-4f);

	// 规则集缩放（PvE 目标压制减半）
	TestNearlyEqual(TEXT("Accumulate applies ruleset scale"),
		UCCB_SuppressionComponent::AccumulateSuppression(0.0f, Event, Config, 0.5f),
		0.4f, 1e-4f);

	// 上限钳制
	TestNearlyEqual(TEXT("Accumulate clamps to 1"),
		UCCB_SuppressionComponent::AccumulateSuppression(0.9f, Event, Config, 1.0f),
		1.0f, 1e-4f);

	// 规则集缩放为 0 时不得施加
	TestNearlyEqual(TEXT("Accumulate ignores zero-scaled events"),
		UCCB_SuppressionComponent::AccumulateSuppression(0.25f, Event, Config, 0.0f),
		0.25f, 1e-4f);

	return true;
}

/**
 * P1/压制落地：纯衰减函数——宽限期内不衰减、宽限期后线性衰减、归零钳制。
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SuppressionDecayTest,
	"CoreCombat.Suppression.DecayGraceAndLinear",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SuppressionDecayTest::RunTest(const FString& Parameters)
{
	// 宽限期内：保持原值
	TestNearlyEqual(TEXT("No decay inside grace window"),
		UCCB_SuppressionComponent::DecaySuppression(0.8f, 0.1f, 0.35f, 0.1f, 0.3f),
		0.8f, 1e-4f);

	// 宽限期后：线性衰减 0.35/s
	TestNearlyEqual(TEXT("Linear decay after grace"),
		UCCB_SuppressionComponent::DecaySuppression(0.8f, 0.2f, 0.35f, 1.0f, 0.3f),
		0.73f, 1e-4f);

	// 归零钳制
	TestNearlyEqual(TEXT("Decay clamps to zero"),
		UCCB_SuppressionComponent::DecaySuppression(0.05f, 1.0f, 0.35f, 1.0f, 0.3f),
		0.0f, 1e-4f);

	// 已为零时保持零
	TestNearlyEqual(TEXT("Zero stays zero"),
		UCCB_SuppressionComponent::DecaySuppression(0.0f, 1.0f, 0.35f, 1.0f, 0.3f),
		0.0f, 1e-4f);

	return true;
}

/**
 * P1/压制落地：求解器近失判定 → 累积 → 阈值 全链路数学。
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SuppressionNearMissPipelineTest,
	"CoreCombat.Suppression.NearMissPipeline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SuppressionNearMissPipelineTest::RunTest(const FString& Parameters)
{
	const FCCB_SuppressionConfig Config =
		UCCB_SuppressionSolver::MakeDefaultSuppressionConfig();

	// 弹道沿 +X 从 (0,0,160) 射向 (1000,0,160)；受害者头部位于 (500, 0, 160+60)，
	// 距弹道 60cm < NearMissRadius(150cm) → 应产生近失事件。
	const FVector Head(500.0, 0.0, 220.0);
	FCCB_SuppressionEvent Event;
	const bool bNearMiss = UCCB_SuppressionSolver::CheckNearMiss(
		Head, FVector(0.0, 0.0, 160.0), FVector(1000.0, 0.0, 160.0), Config, Event);
	TestTrue(TEXT("Bullet passing 60cm from head triggers near miss"), bNearMiss);
	if (!bNearMiss) return false;

	TestNearlyEqual(TEXT("Closest distance reported"),
		Event.ClosestDistanceToHead, 60.0f, 0.1f);

	// 单次事件强度足以越过默认被压制阈值 0.3
	const float AfterOne =
		UCCB_SuppressionComponent::AccumulateSuppression(0.0f, Event, Config, 1.0f);
	TestTrue(TEXT("Single close near miss crosses suppression threshold"), AfterOne >= 0.3f);

	// 距弹道 400cm 的远距近失不触发（超出 NearMissRadius）
	FCCB_SuppressionEvent FarEvent;
	const bool bFarMiss = UCCB_SuppressionSolver::CheckNearMiss(
		FVector(500.0, 400.0, 160.0), FVector(0.0, 0.0, 160.0),
		FVector(1000.0, 0.0, 160.0), Config, FarEvent);
	TestFalse(TEXT("Bullet 400cm away does not suppress"), bFarMiss);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
