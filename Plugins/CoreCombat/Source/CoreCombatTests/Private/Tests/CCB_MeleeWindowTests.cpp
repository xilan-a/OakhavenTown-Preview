// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/CCB_MeleeTypes.h"
#include "Components/Submodules/CCB_MeleeWindowExecutor.h"
#include "Stubs/CCB_ScopedTestWorld.h"
#include "GameFramework/Actor.h"

/**
 * 1. 近战高速挥击防穿透 (Anti-Tunneling) 测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_MeleeAntiTunnelingTest, "CoreCombat.Melee.AntiTunneling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_MeleeAntiTunnelingTest::RunTest(const FString& Parameters)
{
	// 挥击起点与终点相距 1200cm (模拟超高速甩刀/高速挥击)
	const FVector Start(0.0f, 0.0f, 0.0f);
	const FVector End(1200.0f, 0.0f, 0.0f);
	const float Radius = 40.0f;

	// 沿途布置 3 个薄弱目标点：正中 (600, 10, 0)、近端 (200, 0, 0)、远端 (1000, 0, 0)，以及一个远离线段的外部点 (600, 200, 0)
	TArray<FVector> Candidates;
	Candidates.Add(FVector(200.0f, 0.0f, 0.0f));  // 0: 命中
	Candidates.Add(FVector(600.0f, 15.0f, 0.0f)); // 1: 命中 (正中且靠近)
	Candidates.Add(FVector(1000.0f, 0.0f, 0.0f)); // 2: 命中
	Candidates.Add(FVector(600.0f, 200.0f, 0.0f)); // 3: 未命中 (外部)

	TArray<int32> HitIndices;
	const int32 HitCount = FCCB_MeleeWindowExecutor::SweepSubsteppedSegmentPoints(Start, End, Radius, Candidates, HitIndices);

	TestEqual(TEXT("3 internal targets must be caught by substepped sweep"), HitCount, 3);
	TestTrue(TEXT("Candidate 0 hit"), HitIndices.Contains(0));
	TestTrue(TEXT("Candidate 1 hit"), HitIndices.Contains(1));
	TestTrue(TEXT("Candidate 2 hit"), HitIndices.Contains(2));
	TestFalse(TEXT("External candidate 3 must not be hit"), HitIndices.Contains(3));

	return true;
}

/**
 * 2. 近战每挥去重与目标数量上限测试 (Deduplication & Target Limits)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_MeleeDeduplicationTest, "CoreCombat.Melee.Deduplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_MeleeDeduplicationTest::RunTest(const FString& Parameters)
{
	FCCB_ScopedTestWorld TestWorld(TEXT("CCB_MeleeDedupWorld"));
	if (!TestNotNull(TEXT("TestWorld valid"), TestWorld.Get())) return false;

	FCCB_MeleeSwingRegistry Registry;

	// 在临时 UWorld 中合法生成测试目标 Actor
	AActor* TargetA = TestWorld->SpawnActor<AActor>();
	AActor* TargetB = TestWorld->SpawnActor<AActor>();
	AActor* TargetC = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("TargetA spawned"), TargetA)
		|| !TestNotNull(TEXT("TargetB spawned"), TargetB)
		|| !TestNotNull(TEXT("TargetC spawned"), TargetC))
	{
		return false;
	}

	// 规则：每目标最多 1 次，每挥最多 2 个目标
	const int32 MaxHitsPerTarget = 1;
	const int32 MaxTargetsPerSwing = 2;

	// 首次命中 TargetA
	TestTrue(TEXT("TargetA eligible initially"), Registry.CanHitTarget(TargetA, MaxHitsPerTarget, MaxTargetsPerSwing));
	Registry.RecordHit(TargetA);

	// TargetA 再次尝试命中，应当被去重拦截
	TestFalse(TEXT("TargetA must be deduplicated on 2nd attempt"), Registry.CanHitTarget(TargetA, MaxHitsPerTarget, MaxTargetsPerSwing));

	// 首次命中 TargetB
	TestTrue(TEXT("TargetB eligible"), Registry.CanHitTarget(TargetB, MaxHitsPerTarget, MaxTargetsPerSwing));
	Registry.RecordHit(TargetB);

	// 此时已达到 MaxTargetsPerSwing = 2，TargetC 应当被拦截
	TestFalse(TEXT("TargetC blocked by MaxTargetsPerSwing limit"), Registry.CanHitTarget(TargetC, MaxHitsPerTarget, MaxTargetsPerSwing));

	// 重置挥击登记表后，全部恢复可命中
	Registry.Reset();
	TestTrue(TEXT("TargetA eligible again after reset"), Registry.CanHitTarget(TargetA, MaxHitsPerTarget, MaxTargetsPerSwing));
	TestTrue(TEXT("TargetC eligible after reset"), Registry.CanHitTarget(TargetC, MaxHitsPerTarget, MaxTargetsPerSwing));

	return true;
}

/**
 * 3. 烘焙轨迹插值连续性与确定性测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_MeleeTrajectoryInterpolationTest, "CoreCombat.Melee.TrajectoryInterpolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_MeleeTrajectoryInterpolationTest::RunTest(const FString& Parameters)
{
	FCCB_MeleeAttackProfile Profile;

	FCCB_MeleeTrajectorySample S0;
	S0.TimestampSeconds = 0.0f;
	S0.RelativeTransform = FTransform(FVector(0.0f, 0.0f, 0.0f));

	FCCB_MeleeTrajectorySample S1;
	S1.TimestampSeconds = 0.2f;
	S1.RelativeTransform = FTransform(FVector(100.0f, 50.0f, 0.0f));

	Profile.BakedTrajectory.Add(S0);
	Profile.BakedTrajectory.Add(S1);

	FTransform OutT;
	// 边界钳制 (时间小于 0)
	Profile.EvaluateTrajectoryTransform(-0.1f, OutT);
	TestNearlyEqual(TEXT("Clamped to start at t<0"), OutT.GetLocation().X, 0.0, 1e-4);

	// 边界钳制 (时间大于 0.2)
	Profile.EvaluateTrajectoryTransform(0.5f, OutT);
	TestNearlyEqual(TEXT("Clamped to end at t>0.2"), OutT.GetLocation().X, 100.0, 1e-4);

	// 中间插值 (t = 0.1s，正好位于 50%)
	Profile.EvaluateTrajectoryTransform(0.1f, OutT);
	TestNearlyEqual(TEXT("Interpolated X at 50%"), OutT.GetLocation().X, 50.0, 1e-4);
	TestNearlyEqual(TEXT("Interpolated Y at 50%"), OutT.GetLocation().Y, 25.0, 1e-4);

	return true;
}

/**
 * 4. 采样频率一致性测试：验证在 30Hz、60Hz 与 120Hz 下命中目标集合 100% 一致
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_MeleeFrequencyParityTest, "CoreCombat.Melee.FrequencyParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_MeleeFrequencyParityTest::RunTest(const FString& Parameters)
{
	const float Radius = 30.0f;
	const FVector SwingStart(0.0f, 0.0f, 0.0f);
	const FVector SwingEnd(300.0f, 0.0f, 0.0f);
	const float TotalDuration = 0.2f;

	TArray<FVector> Candidates;
	Candidates.Add(FVector(50.0f, 10.0f, 0.0f));
	Candidates.Add(FVector(150.0f, -10.0f, 0.0f));
	Candidates.Add(FVector(250.0f, 5.0f, 0.0f));
	Candidates.Add(FVector(150.0f, 80.0f, 0.0f)); // 距离过远，不应命中

	auto SimulateFrequency = [&](int32 Fps) -> TArray<int32>
	{
		TArray<int32> HitIndices;
		const float Dt = 1.0f / static_cast<float>(Fps);
		const int32 TotalSteps = FMath::CeilToInt(TotalDuration / Dt);
		FVector PrevLoc = SwingStart;

		for (int32 Step = 1; Step <= TotalSteps; ++Step)
		{
			const float Alpha = FMath::Clamp(static_cast<float>(Step) / static_cast<float>(TotalSteps), 0.0f, 1.0f);
			const FVector CurrLoc = FMath::Lerp(SwingStart, SwingEnd, Alpha);

			FCCB_MeleeWindowExecutor::SweepSubsteppedSegmentPoints(PrevLoc, CurrLoc, Radius, Candidates, HitIndices);
			PrevLoc = CurrLoc;
		}
		HitIndices.Sort();
		return HitIndices;
	};

	const TArray<int32> Hits30 = SimulateFrequency(30);
	const TArray<int32> Hits60 = SimulateFrequency(60);
	const TArray<int32> Hits120 = SimulateFrequency(120);

	TestEqual(TEXT("30Hz hits count"), Hits30.Num(), 3);
	TestEqual(TEXT("60Hz hits count must match 30Hz"), Hits60.Num(), Hits30.Num());
	TestEqual(TEXT("120Hz hits count must match 60Hz"), Hits120.Num(), Hits60.Num());

	for (int32 i = 0; i < Hits30.Num(); ++i)
	{
		TestEqual(TEXT("Hit index parity 30 vs 60"), Hits60[i], Hits30[i]);
		TestEqual(TEXT("Hit index parity 60 vs 120"), Hits120[i], Hits60[i]);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
