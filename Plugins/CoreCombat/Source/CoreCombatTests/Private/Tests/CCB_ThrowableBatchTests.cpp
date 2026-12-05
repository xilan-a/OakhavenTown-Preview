// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Solvers/CCB_ThrowableContentSolvers.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * 测试 1: 闪光弹直视 vs 背对衰减与视线遮挡
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ThrowableFlashbangTest,
	"CoreCombat.ThrowableBatch.FlashbangDirectVsBackturn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ThrowableFlashbangTest::RunTest(const FString& Parameters)
{
	const FVector ViewerLoc(0.0f, 0.0f, 100.0f);
	const FVector FlashLoc(500.0f, 0.0f, 100.0f); // 前方 5 米
	const float MaxDist = 2000.0f;
	const float MaxDuration = 5.0f;

	// 1. 直视前方 (Forward = (1, 0, 0))
	const FVector ForwardDir(1.0f, 0.0f, 0.0f);
	const FCCB_FlashbangResult DirectResult = UCCB_ThrowableContentSolvers::EvaluateFlashbang(
		ViewerLoc, ForwardDir, FlashLoc, MaxDist, MaxDuration, true);

	TestTrue(TEXT("直视闪光弹必须判定为 DirectView"), DirectResult.bDirectView);
	TestTrue(TEXT("近距离直视致盲强度必须高于 0.7"), DirectResult.Intensity > 0.7f);
	TestTrue(TEXT("近距离直视致盲时长接近最大值"), DirectResult.BlindDurationSeconds > 3.5f);

	// 2. 背对闪光 (Forward = (-1, 0, 0))
	const FVector BackDir(-1.0f, 0.0f, 0.0f);
	const FCCB_FlashbangResult BackResult = UCCB_ThrowableContentSolvers::EvaluateFlashbang(
		ViewerLoc, BackDir, FlashLoc, MaxDist, MaxDuration, true);

	TestFalse(TEXT("背对闪光弹不可判定为 DirectView"), BackResult.bDirectView);
	TestTrue(TEXT("背对致盲强度必须大幅削减 (< 0.2)"), BackResult.Intensity < 0.2f);
	TestTrue(TEXT("背对致盲时长小于 1.0s"), BackResult.BlindDurationSeconds < 1.0f);

	// 3. 墙体完全遮挡 (bHasLineOfSight = false)
	const FCCB_FlashbangResult OccludedResult = UCCB_ThrowableContentSolvers::EvaluateFlashbang(
		ViewerLoc, ForwardDir, FlashLoc, MaxDist, MaxDuration, false);

	TestEqual(TEXT("无视线通路致盲强度必须为 0"), OccludedResult.Intensity, 0.0f);
	TestEqual(TEXT("无视线通路致盲时长必须为 0"), OccludedResult.BlindDurationSeconds, 0.0f);

	return true;
}

/**
 * 测试 2: 烟雾弹生命周期浓度衰减与视线穿透阻挡判定
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ThrowableSmokeTest,
	"CoreCombat.ThrowableBatch.SmokeVolumeLifecycleAndRaycast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ThrowableSmokeTest::RunTest(const FString& Parameters)
{
	FCCB_SmokeVolume Smoke;
	Smoke.Center = FVector(1000.0f, 0.0f, 0.0f);
	Smoke.Radius = 300.0f;
	Smoke.SpawnTimeSeconds = 10.0f;
	Smoke.TotalDurationSeconds = 15.0f;
	Smoke.ExpandDurationSeconds = 2.0f;
	Smoke.DissipateDurationSeconds = 3.0f;

	// 1. 生命周期不透明度验证
	TestEqual(TEXT("生成前不透明度为 0"), Smoke.GetOpacityAtTime(9.0f), 0.0f);
	TestEqual(TEXT("膨胀中途半透明"), Smoke.GetOpacityAtTime(11.0f), 0.5f);
	TestEqual(TEXT("全盛期完全不透明"), Smoke.GetOpacityAtTime(15.0f), 1.0f);
	TestTrue(TEXT("消散期浓度逐渐下降"), Smoke.GetOpacityAtTime(23.5f) < 1.0f && Smoke.GetOpacityAtTime(23.5f) > 0.0f);
	TestEqual(TEXT("完全消散后不透明度归零"), Smoke.GetOpacityAtTime(26.0f), 0.0f);

	// 2. 射线穿透检测 (穿越球心 vs 偏离球体)
	TArray<FCCB_SmokeVolume> Volumes;
	Volumes.Add(Smoke);

	const FVector RayStart(0.0f, 0.0f, 0.0f);
	const FVector RayPassThrough(2000.0f, 0.0f, 0.0f); // 穿过中心 (1000, 0, 0)
	const FVector RayMiss(2000.0f, 1000.0f, 0.0f);    // 距离中心 1000cm，远大于半径 300cm

	// 在全盛期 (t = 15s)
	const bool bBlockedCenter = UCCB_ThrowableContentSolvers::IsSegmentBlockedBySmoke(
		RayStart, RayPassThrough, Volumes, 15.0f, 0.5f);
	TestTrue(TEXT("穿过烟雾中心的视线必须被阻挡"), bBlockedCenter);

	const bool bBlockedMiss = UCCB_ThrowableContentSolvers::IsSegmentBlockedBySmoke(
		RayStart, RayMiss, Volumes, 15.0f, 0.5f);
	TestFalse(TEXT("远离烟雾边界的视线不可被阻挡"), bBlockedMiss);

	// 在消散后 (t = 26s)
	const bool bBlockedAfterDissipate = UCCB_ThrowableContentSolvers::IsSegmentBlockedBySmoke(
		RayStart, RayPassThrough, Volumes, 26.0f, 0.5f);
	TestFalse(TEXT("烟雾消散后视线不再被阻挡"), bBlockedAfterDissipate);

	return true;
}

/**
 * 测试 3: 爆炸多采样点遮挡覆盖率计算
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ThrowableRadialOcclusionTest,
	"CoreCombat.ThrowableBatch.RadialOcclusionCoverage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ThrowableRadialOcclusionTest::RunTest(const FString& Parameters)
{
	const float FullCoverage = UCCB_ThrowableContentSolvers::CalculateRadialCoverage(4, 4);
	TestEqual(TEXT("4/4 无遮挡覆盖率等于 1.0"), FullCoverage, 1.0f);

	const float HalfCoverage = UCCB_ThrowableContentSolvers::CalculateRadialCoverage(2, 4);
	TestEqual(TEXT("2/4 半遮挡覆盖率等于 0.5"), HalfCoverage, 0.5f);

	const float ZeroCoverage = UCCB_ThrowableContentSolvers::CalculateRadialCoverage(0, 4);
	TestEqual(TEXT("0/4 完全遮挡覆盖率等于 0.0"), ZeroCoverage, 0.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
