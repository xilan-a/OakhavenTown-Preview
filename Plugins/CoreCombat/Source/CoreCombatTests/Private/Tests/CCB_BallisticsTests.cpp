// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Solvers/CCB_BallisticsSolver.h"
#include "Types/CCB_BallisticsTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * 测试 1: 无阻力下数值微步长积分与解析重力抛物线公式对比 (误差 < 0.1cm)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_BallisticsAnalyticParityTest,
	"CoreCombat.Ballistics.AnalyticParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_BallisticsAnalyticParityTest::RunTest(const FString& Parameters)
{
	FCCB_BallisticBulletConfig Config;
	Config.MuzzleVelocity = 50000.0f;
	Config.GravityScale = 1.0f;
	Config.DragCoefficient = 0.0f; // 无阻力

	FVector Pos = FVector::ZeroVector;
	FVector Vel = FVector(50000.0f, 0.0f, 0.0f);

	const int32 NumSteps = 100;
	const float Dt = 0.01f; // 100 步严格对应 1.0 秒
	for (int32 Step = 0; Step < NumSteps; ++Step)
	{
		UCCB_BallisticsSolver::StepBullet(Pos, Vel, Config, Dt);
	}

	// 理论解析解: X = V0 * t = 50000.0 cm, Z = -0.5 * 980.0 * 1.0^2 = -490.0 cm
	const double ExpectedX = 50000.0;
	const double ExpectedZ = -490.0;

	TestNearlyEqual(TEXT("X 轴位移与解析解吻合"), Pos.X, ExpectedX, 1.0);
	TestNearlyEqual(TEXT("Z 轴重力下坠与解析解吻合"), Pos.Z, ExpectedZ, 0.1);

	return true;
}

/**
 * 测试 2: 开火延迟追赶模拟等价性
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_BallisticsCatchUpEquivalenceTest,
	"CoreCombat.Ballistics.CatchUpEquivalence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_BallisticsCatchUpEquivalenceTest::RunTest(const FString& Parameters)
{
	FCCB_BallisticBulletConfig Config;
	Config.MuzzleVelocity = 60000.0f;
	Config.GravityScale = 1.0f;
	Config.DragCoefficient = 0.0001f;
	Config.ProjectileCatchUpMaxSeconds = 0.2f;

	// 路径 A: 通过 SimulateCatchUp 一次性追赶 0.1s
	FVector PosA = FVector::ZeroVector;
	FVector VelA = FVector(60000.0f, 0.0f, 0.0f);
	float AgeA = 0.0f;
	UCCB_BallisticsSolver::SimulateCatchUp(PosA, VelA, AgeA, Config, 0.1f);

	// 路径 B: 直接调用 StepBullet 以 1/120s 固定微步长逐步模拟 12 步 (累计 0.1s)
	FVector PosB = FVector::ZeroVector;
	FVector VelB = FVector(60000.0f, 0.0f, 0.0f);
	float AgeB = 0.0f;
	constexpr int32 Substeps = 12;
	constexpr float SubDt = 1.0f / 120.0f;
	for (int32 i = 0; i < Substeps; ++i)
	{
		UCCB_BallisticsSolver::StepBullet(PosB, VelB, Config, SubDt);
		AgeB += SubDt;
	}

	TestNearlyEqual(TEXT("SimulateCatchUp 与逐帧 1/120s StepBullet X 位移等价"), PosA.X, PosB.X, 1.0);
	TestNearlyEqual(TEXT("SimulateCatchUp 与逐帧 1/120s StepBullet Z 下坠等价"), PosA.Z, PosB.Z, 0.5);
	TestNearlyEqual(TEXT("SimulateCatchUp 与逐帧 1/120s StepBullet 速度等价"), VelA.Size(), VelB.Size(), 5.0);
	TestNearlyEqual(TEXT("追赶后年龄增加 0.1s"), static_cast<double>(AgeA), 0.1, 0.001);

	// 校验追赶时间受 ProjectileCatchUpMaxSeconds (0.2s) 硬上限钳制
	FVector PosCapped = FVector::ZeroVector;
	FVector VelCapped = FVector(60000.0f, 0.0f, 0.0f);
	float AgeCapped = 0.0f;
	UCCB_BallisticsSolver::SimulateCatchUp(PosCapped, VelCapped, AgeCapped, Config, 1.5f);
	TestNearlyEqual(TEXT("超限追赶时长被钳制至 ProjectileCatchUpMaxSeconds"), static_cast<double>(AgeCapped), 0.2, 0.005);

	return true;
}

/**
 * 测试 3: 空气阻力减速与单调收敛
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_BallisticsDragDecelerationTest,
	"CoreCombat.Ballistics.DragDeceleration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_BallisticsDragDecelerationTest::RunTest(const FString& Parameters)
{
	FCCB_BallisticBulletConfig NoDragConfig;
	NoDragConfig.MuzzleVelocity = 80000.0f;
	NoDragConfig.DragCoefficient = 0.0f;

	FCCB_BallisticBulletConfig WithDragConfig;
	WithDragConfig.MuzzleVelocity = 80000.0f;
	WithDragConfig.DragCoefficient = 0.0001f; // 存在阻力

	FVector PosNoDrag = FVector::ZeroVector;
	FVector VelNoDrag = FVector(80000.0f, 0.0f, 0.0f);

	FVector PosWithDrag = FVector::ZeroVector;
	FVector VelWithDrag = FVector(80000.0f, 0.0f, 0.0f);

	for (int32 i = 0; i < 50; ++i)
	{
		UCCB_BallisticsSolver::StepBullet(PosNoDrag, VelNoDrag, NoDragConfig, 0.01f);
		UCCB_BallisticsSolver::StepBullet(PosWithDrag, VelWithDrag, WithDragConfig, 0.01f);
	}

	TestTrue(TEXT("存在阻力时水平末速度低于无阻力情况"), VelWithDrag.X < VelNoDrag.X);
	TestTrue(TEXT("存在阻力时飞行距离短于无阻力情况"), PosWithDrag.X < PosNoDrag.X);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
