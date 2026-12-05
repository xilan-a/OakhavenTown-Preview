// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Sandbox/CCB_ShootingTargetActor.h"
#include "Stubs/CCB_ScopedTestWorld.h"
#include "Engine/World.h"

/**
 * 1. 验证 Linear 运动在精确周期节点 (t=0, 1/4T, 1/2T, 3/4T, T) 上的数学确定性
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_TargetLinearBoundariesTest,
	"CoreCombat.Target.LinearBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TargetLinearBoundariesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FVector InitialLocation(100.0f, 50.0f, 200.0f);
	FCCB_TargetMovementConfig Config;
	Config.Mode = ECCB_TargetMovementMode::Linear;
	Config.Speed = 500.0f;     // 500 cm/s
	Config.Distance = 1000.0f;  // 1000 cm
	Config.AxisDirection = FVector(0.0f, 1.0f, 0.0f); // Y 轴

	// 周期 T = 4 * 1000 / 500 = 8.0 秒
	// t=0.0s: 初始位置 (100, 50, 200)
	const FVector P0 = ACCB_ShootingTargetActor::EvaluatePositionAtTime(Config, InitialLocation, 0.0);
	TestNearlyEqual(TEXT("T=0: Y matches initial"), (float)P0.Y, 50.0f, 1e-3f);

	// t=2.0s (1/4 周期): 达到正向极值 (+1000cm) -> Y = 50 + 1000 = 1050
	const FVector P1 = ACCB_ShootingTargetActor::EvaluatePositionAtTime(Config, InitialLocation, 2.0);
	TestNearlyEqual(TEXT("T=2: Positive apex reached (+1000cm)"), (float)P1.Y, 1050.0f, 1e-3f);

	// t=4.0s (1/2 周期): 折返穿过中心点 -> Y = 50
	const FVector P2 = ACCB_ShootingTargetActor::EvaluatePositionAtTime(Config, InitialLocation, 4.0);
	TestNearlyEqual(TEXT("T=4: Center point crossing"), (float)P2.Y, 50.0f, 1e-3f);

	// t=6.0s (3/4 周期): 达到负向极值 (-1000cm) -> Y = 50 - 1000 = -950
	const FVector P3 = ACCB_ShootingTargetActor::EvaluatePositionAtTime(Config, InitialLocation, 6.0);
	TestNearlyEqual(TEXT("T=6: Negative apex reached (-1000cm)"), (float)P3.Y, -950.0f, 1e-3f);

	// t=8.0s (整周期): 返回初始位置 -> Y = 50
	const FVector P4 = ACCB_ShootingTargetActor::EvaluatePositionAtTime(Config, InitialLocation, 8.0);
	TestNearlyEqual(TEXT("T=8: Full cycle return"), (float)P4.Y, 50.0f, 1e-3f);

	// t=9.0s (下一周期进行 1s): 走 500cm -> Y = 50 + 500 = 550
	const FVector P5 = ACCB_ShootingTargetActor::EvaluatePositionAtTime(Config, InitialLocation, 9.0);
	TestNearlyEqual(TEXT("T=9: Next cycle progress"), (float)P5.Y, 550.0f, 1e-3f);

	return true;
}

/**
 * 2. 验证极端长时间跨度 (t > 10,000s) 下的周期无漂移与周期不变性
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_TargetLongHorizonTest,
	"CoreCombat.Target.LongHorizonAndPeriodicity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TargetLongHorizonTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FVector InitialLocation(0.0f, 0.0f, 100.0f);

	// 1. 验证 Linear 长时间周期的确定性
	FCCB_TargetMovementConfig LinearConfig;
	LinearConfig.Mode = ECCB_TargetMovementMode::Linear;
	LinearConfig.Speed = 400.0f;
	LinearConfig.Distance = 800.0f;
	LinearConfig.AxisDirection = FVector(1.0f, 0.0f, 0.0f);
	const double LinearPeriod = 4.0 * 800.0 / 400.0; // 8.0 秒

	const double BaseTime = 1.35;
	const FVector PosBase = ACCB_ShootingTargetActor::EvaluatePositionAtTime(LinearConfig, InitialLocation, BaseTime);

	// 模拟 5,000 个周期后 (40,000 秒 / 约 11 小时)
	const double LongTime = BaseTime + 5000.0 * LinearPeriod;
	const FVector PosLong = ACCB_ShootingTargetActor::EvaluatePositionAtTime(LinearConfig, InitialLocation, LongTime);

	TestNearlyEqual(TEXT("Linear position invariant after 40,000s"), (float)PosLong.X, (float)PosBase.X, 1e-2f);

	// 2. 验证 CrouchJump 极端长时间周期
	FCCB_TargetMovementConfig CJConfig;
	CJConfig.Mode = ECCB_TargetMovementMode::CrouchJump;
	CJConfig.CycleDuration = 1.25f;

	const double CJBaseTime = 0.25;
	const FVector CJPosBase = ACCB_ShootingTargetActor::EvaluatePositionAtTime(CJConfig, InitialLocation, CJBaseTime);

	const double CJLongTime = CJBaseTime + 10000.0 * (double)CJConfig.CycleDuration;
	const FVector CJPosLong = ACCB_ShootingTargetActor::EvaluatePositionAtTime(CJConfig, InitialLocation, CJLongTime);

	TestNearlyEqual(TEXT("CrouchJump Z offset invariant after 10,000 cycles"), (float)CJPosLong.Z, (float)CJPosBase.Z, 1e-2f);

	// 3. 负数时刻平滑防护（回退时钟容错）
	const FVector CJNegative = ACCB_ShootingTargetActor::EvaluatePositionAtTime(CJConfig, InitialLocation, -1.0);
	TestFalse(TEXT("Negative time evaluation does not produce NaN"), CJNegative.ContainsNaN());

	return true;
}

/**
 * 3. 验证退化/边界配置（零速度、零距离、零轴向、零周期、负数参数）下的鲁棒性
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_TargetDegenerateConfigsTest,
	"CoreCombat.Target.DegenerateConfigs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TargetDegenerateConfigsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FVector InitialLocation(123.0f, 456.0f, 789.0f);

	// 1. 速度为 0
	FCCB_TargetMovementConfig ZeroSpeed;
	ZeroSpeed.Mode = ECCB_TargetMovementMode::Linear;
	ZeroSpeed.Speed = 0.0f;
	ZeroSpeed.Distance = 500.0f;
	ZeroSpeed.AxisDirection = FVector(0.0f, 1.0f, 0.0f);
	const FVector ResZeroSpeed = ACCB_ShootingTargetActor::EvaluatePositionAtTime(ZeroSpeed, InitialLocation, 10.0);
	TestEqual(TEXT("Zero speed returns initial location"), ResZeroSpeed, InitialLocation);

	// 2. 距离为 0
	FCCB_TargetMovementConfig ZeroDist;
	ZeroDist.Mode = ECCB_TargetMovementMode::Linear;
	ZeroDist.Speed = 300.0f;
	ZeroDist.Distance = 0.0f;
	ZeroDist.AxisDirection = FVector(1.0f, 0.0f, 0.0f);
	const FVector ResZeroDist = ACCB_ShootingTargetActor::EvaluatePositionAtTime(ZeroDist, InitialLocation, 10.0);
	TestEqual(TEXT("Zero distance returns initial location"), ResZeroDist, InitialLocation);

	// 3. 轴向量为零向量
	FCCB_TargetMovementConfig ZeroAxis;
	ZeroAxis.Mode = ECCB_TargetMovementMode::Linear;
	ZeroAxis.Speed = 300.0f;
	ZeroAxis.Distance = 500.0f;
	ZeroAxis.AxisDirection = FVector::ZeroVector;
	const FVector ResZeroAxis = ACCB_ShootingTargetActor::EvaluatePositionAtTime(ZeroAxis, InitialLocation, 10.0);
	TestEqual(TEXT("Zero axis returns initial location"), ResZeroAxis, InitialLocation);

	// 4. 蹲跳周期为 0 (触发防除零保底)
	FCCB_TargetMovementConfig ZeroCycle;
	ZeroCycle.Mode = ECCB_TargetMovementMode::CrouchJump;
	ZeroCycle.CycleDuration = 0.0f;
	const FVector ResZeroCycle = ACCB_ShootingTargetActor::EvaluatePositionAtTime(ZeroCycle, InitialLocation, 0.5);
	TestFalse(TEXT("Zero cycle duration handled gracefully without NaN"), ResZeroCycle.ContainsNaN());

	// 5. 负数速度与负数距离平滑绝对值修正
	FCCB_TargetMovementConfig NegativeConfig;
	NegativeConfig.Mode = ECCB_TargetMovementMode::Linear;
	NegativeConfig.Speed = -200.0f;
	NegativeConfig.Distance = -300.0f;
	NegativeConfig.AxisDirection = FVector(0.0f, 1.0f, 0.0f);
	const FVector ResNegative = ACCB_ShootingTargetActor::EvaluatePositionAtTime(NegativeConfig, InitialLocation, 1.0);
	TestNearlyEqual(TEXT("Negative speed and distance handled via Abs"), (float)ResNegative.Y, 456.0f + 200.0f, 1e-3f);

	return true;
}

/**
 * 4. 验证在世界原点 (0, 0, 0) 生成的靶标在 20 个 0.1s Tick 连续推进下的位置确定性（防累加暴走与原点退化漂移）
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_TargetOriginPlacementStabilityTest,
	"CoreCombat.Target.OriginPlacementStability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TargetOriginPlacementStabilityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedTestWorld TestWorld;
	TestNotNull(TEXT("World must be valid"), TestWorld.Get());
	if (!TestWorld) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACCB_ShootingTargetActor* Target = TestWorld->SpawnActor<ACCB_ShootingTargetActor>(
		FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Target actor must be spawned at origin"), Target);
	if (!Target) return false;

	// 初始位置严格位于世界原点且标志位已置位
	TestEqual(TEXT("Initial location is exactly at origin (0,0,0)"), Target->GetActorLocation(), FVector::ZeroVector);
	TestTrue(TEXT("bInitialSpawnLocationSet is true after spawning at origin"), Target->bInitialSpawnLocationSet);
	TestEqual(TEXT("InitialSpawnLocation is ZeroVector"), Target->InitialSpawnLocation, FVector::ZeroVector);

	// 配置 Linear 匀速往复移动：速度 500 cm/s，单程距离 2000 cm，Y 轴正向
	FCCB_TargetMovementConfig Config;
	Config.Mode = ECCB_TargetMovementMode::Linear;
	Config.Speed = 500.0f;
	Config.Distance = 2000.0f;
	Config.AxisDirection = FVector(0.0f, 1.0f, 0.0f);
	Target->SetMovementConfig(Config);
	Target->ResetTarget();

	const float DeltaSeconds = 0.1f;
	constexpr int32 NumTicks = 20;

	for (int32 TickIdx = 1; TickIdx <= NumTicks; ++TickIdx)
	{
		TestWorld->TimeSeconds += DeltaSeconds;
		Target->Tick(DeltaSeconds);

		const double ElapsedTime = static_cast<double>(TickIdx) * static_cast<double>(DeltaSeconds);
		const FVector ExpectedPos = ACCB_ShootingTargetActor::EvaluatePositionAtTime(Config, FVector::ZeroVector, ElapsedTime);
		const FVector ActualPos = Target->GetActorLocation();

		TestNearlyEqual(
			FString::Printf(TEXT("Tick %02d (t=%.1fs): Target position matches deterministic trajectory"), TickIdx, ElapsedTime),
			ActualPos,
			ExpectedPos,
			1e-2f);
	}

	TestNearlyEqual(TEXT("Final Y position after 2.0s is exactly 1000.0cm"), static_cast<float>(Target->GetActorLocation().Y), 1000.0f, 1e-2f);
	TestNearlyEqual(TEXT("Final X position remains 0.0cm"), static_cast<float>(Target->GetActorLocation().X), 0.0f, 1e-2f);
	TestNearlyEqual(TEXT("Final Z position remains 0.0cm"), static_cast<float>(Target->GetActorLocation().Z), 0.0f, 1e-2f);

	Target->ResetTarget();
	TestEqual(TEXT("ResetTarget returns actor back to origin (0,0,0)"), Target->GetActorLocation(), FVector::ZeroVector);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
