// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Solvers/CCB_ThrowableSolver.h"
#include "Data/CCB_ThrowableDefinition.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * 测试 1: 发射初速计算与运动速度继承
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ThrowableVelocityInheritanceTest,
	"CoreCombat.Throwable.VelocityInheritance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ThrowableVelocityInheritanceTest::RunTest(const FString& Parameters)
{
	UCCB_ThrowableDefinition* Def = NewObject<UCCB_ThrowableDefinition>();
	Def->OverhandSpeed = 1500.0f;
	Def->UnderhandSpeed = 800.0f;
	Def->VelocityInheritanceScale = 0.5f;

	const FVector AimDir = FVector(1.0f, 0.0f, 0.0f);
	const FVector ThrowerVel = FVector(0.0f, 400.0f, 0.0f); // 横向移动 400 cm/s

	// 过手模式
	const FVector OverhandLaunch = UCCB_ThrowableSolver::ComputeLaunchVelocity(
		AimDir, ECCB_ThrowMode::Overhand, Def, ThrowerVel);

	TestEqual(TEXT("过手 X 方向速度等于 1500"), OverhandLaunch.X, 1500.0);
	TestEqual(TEXT("横向继承 50% 移速 (200 cm/s)"), OverhandLaunch.Y, 200.0);

	// 欠手模式
	const FVector UnderhandLaunch = UCCB_ThrowableSolver::ComputeLaunchVelocity(
		AimDir, ECCB_ThrowMode::Underhand, Def, ThrowerVel);

	TestEqual(TEXT("欠手 X 方向速度等于 800"), UnderhandLaunch.X, 800.0);
	TestEqual(TEXT("欠手横向同样继承 200 cm/s"), UnderhandLaunch.Y, 200.0);

	return true;
}

/**
 * 测试 2: 捏雷 (Cooking) 引信扣减与超时起爆
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ThrowableCookingFuseTest,
	"CoreCombat.Throwable.CookingFuse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ThrowableCookingFuseTest::RunTest(const FString& Parameters)
{
	UCCB_ThrowableDefinition* Def = NewObject<UCCB_ThrowableDefinition>();
	Def->FuseTimeSeconds = 4.0f;
	Def->bAllowCooking = true;
	Def->MaxCookingTimeSeconds = 4.0f;
	Def->bExplodeInHandOnCookingTimeout = true;

	// 未捏雷直接投出
	const float FullFuse = UCCB_ThrowableSolver::ComputeRemainingFuse(Def, 0.0f);
	TestEqual(TEXT("未捏雷剩余引信等于总引信 4.0s"), FullFuse, 4.0f);

	// 持握 1.5 秒后投出
	const float PartialFuse = UCCB_ThrowableSolver::ComputeRemainingFuse(Def, 1.5f);
	TestEqual(TEXT("持握 1.5s 后投出剩余引信为 2.5s"), PartialFuse, 2.5f);

	// 持握 4.0 秒 (达到超时)
	const float TimeoutFuse = UCCB_ThrowableSolver::ComputeRemainingFuse(Def, 4.0f);
	TestEqual(TEXT("持握超时引信归零 (手中爆炸)"), TimeoutFuse, 0.0f);

	return true;
}

/**
 * 测试 3: 确定性轨迹预测弧线连续性与两端一致性
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ThrowableTrajectoryParityTest,
	"CoreCombat.Throwable.TrajectoryParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ThrowableTrajectoryParityTest::RunTest(const FString& Parameters)
{
	const FVector StartLoc(0.0f, 0.0f, 100.0f);
	const FVector LaunchVel(1000.0f, 0.0f, 500.0f);
	const float GravityScale = 1.0f;
	const float StepDt = 0.05f;
	const float MaxSimTime = 2.0f;

	TArray<FVector> PointsA;
	UCCB_ThrowableSolver::PredictThrowArc(StartLoc, LaunchVel, GravityScale, StepDt, MaxSimTime, PointsA);

	TArray<FVector> PointsB;
	UCCB_ThrowableSolver::PredictThrowArc(StartLoc, LaunchVel, GravityScale, StepDt, MaxSimTime, PointsB);

	TestTrue(TEXT("轨迹必须生成多个点"), PointsA.Num() > 10);
	TestEqual(TEXT("两批预测点数量必须严格一致"), PointsA.Num(), PointsB.Num());

	for (int32 i = 0; i < PointsA.Num(); ++i)
	{
		TestEqual(FString::Printf(TEXT("轨迹点 %d 坐标确定性一致"), i), PointsA[i], PointsB[i]);
	}

	// 验证重力导致的 Z 坐标先升后降或逐渐下坠
	const float PeakZ = PointsA[10].Z;
	const float FinalZ = PointsA.Last().Z;
	TestTrue(TEXT("受重力影响最终高度必须低于最高点"), FinalZ < PeakZ);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
