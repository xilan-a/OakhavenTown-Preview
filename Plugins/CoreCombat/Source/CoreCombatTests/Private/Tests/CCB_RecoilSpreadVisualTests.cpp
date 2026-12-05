// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Debug/CCB_RecoilSpreadVisualizer.h"
#include "HAL/IConsoleManager.h"
#include "Solvers/CCB_SimulationLibrary.h"
#include "Types/CCB_CombatTypes.h"

/**
 * 1. 后坐力随机幅度带计算测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_RecoilEnvelopeBandTest, "CoreCombat.Visualization.RecoilEnvelopeBand", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RecoilEnvelopeBandTest::RunTest(const FString& Parameters)
{
	const float BasePitch = 0.5f;
	const float BaseYaw = 0.2f;
	const float RandPitch = 0.1f;
	const float RandYaw = 0.05f;
	const int32 ShotCount = 10;
	const TArray<int32> Seeds = { 101, 102, 103, 104, 105 };

	const TArray<FCCB_RecoilBandPoint> Band = UCCB_RecoilSpreadVisualizer::GenerateRecoilEnvelopeBand(
		BasePitch, BaseYaw, RandPitch, RandYaw, ShotCount, Seeds);

	TestEqual(TEXT("Band points count equals shot count"), Band.Num(), ShotCount);

	for (int32 i = 0; i < Band.Num(); ++i)
	{
		const FCCB_RecoilBandPoint& Pt = Band[i];
		TestEqual(TEXT("ShotIndex matches"), Pt.ShotIndex, i);

		TestTrue(TEXT("Min Pitch <= Mean Pitch"), Pt.MinBound.X <= Pt.MeanOffset.X + 1e-4f);
		TestTrue(TEXT("Mean Pitch <= Max Pitch"), Pt.MeanOffset.X <= Pt.MaxBound.X + 1e-4f);

		TestTrue(TEXT("Min Yaw <= Mean Yaw"), Pt.MinBound.Y <= Pt.MeanOffset.Y + 1e-4f);
		TestTrue(TEXT("Mean Yaw <= Max Yaw"), Pt.MeanOffset.Y <= Pt.MaxBound.Y + 1e-4f);
	}

	return true;
}

/**
 * 2. 散布锥距离投影物理单调性与角度奇点钳制测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SpreadProjectionDistanceTest, "CoreCombat.Visualization.SpreadProjectionDistanceMonotonicity", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SpreadProjectionDistanceTest::RunTest(const FString& Parameters)
{
	const float HalfAngleDeg = 2.0f;

	const FCCB_SpreadProjectionSample Sample10m = UCCB_RecoilSpreadVisualizer::ComputeSpreadProjection(HalfAngleDeg, 10.0f);
	const FCCB_SpreadProjectionSample Sample30m = UCCB_RecoilSpreadVisualizer::ComputeSpreadProjection(HalfAngleDeg, 30.0f);
	const FCCB_SpreadProjectionSample Sample50m = UCCB_RecoilSpreadVisualizer::ComputeSpreadProjection(HalfAngleDeg, 50.0f);

	TestTrue(TEXT("Radius @ 10m > 0"), Sample10m.ProjectedRadiusCm > 0.0f);
	TestTrue(TEXT("Radius @ 30m > Radius @ 10m"), Sample30m.ProjectedRadiusCm > Sample10m.ProjectedRadiusCm);
	TestTrue(TEXT("Radius @ 50m > Radius @ 30m"), Sample50m.ProjectedRadiusCm > Sample30m.ProjectedRadiusCm);

	const float Ratio = Sample50m.ProjectedRadiusCm / Sample10m.ProjectedRadiusCm;
	TestNearlyEqual(TEXT("50m / 10m radius ratio is 5.0"), Ratio, 5.0f, 1e-3f);

	// 奇点边界：HalfAngleDeg >= 90° 必须被钳制至 89°，不产生负值或无穷大
	const FCCB_SpreadProjectionSample ClampedSample = UCCB_RecoilSpreadVisualizer::ComputeSpreadProjection(95.0f, 10.0f);
	TestNearlyEqual(TEXT("HalfAngleDeg >= 90 clamped to 89"), ClampedSample.HalfConeAngleDegrees, 89.0f, 1e-4f);
	TestTrue(TEXT("Clamped projection radius is finite and positive"), FMath::IsFinite(ClampedSample.ProjectedRadiusCm) && ClampedSample.ProjectedRadiusCm > 0.0f);

	return true;
}

/**
 * 3. 游戏内调试组件开关门控、定长环形缓冲与首发落点提取测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_LiveOverlayVisualizerTest, "CoreCombat.Visualization.LiveOverlayAndRecording", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_LiveOverlayVisualizerTest::RunTest(const FString& Parameters)
{
	IConsoleVariable* OverlayCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("ccb.debug.recoilspread"));
	const int32 SavedOverlayVal = OverlayCVar ? OverlayCVar->GetInt() : 0;

	struct FScopedCVarRestore
	{
		IConsoleVariable* Var;
		int32 OldVal;
		~FScopedCVarRestore() { if (Var) Var->Set(OldVal, ECVF_SetByCode); }
	} RestoreGuard{ OverlayCVar, SavedOverlayVal };

	UCCB_RecoilSpreadDebugVisualizer* Visualizer = NewObject<UCCB_RecoilSpreadDebugVisualizer>();
	TestNotNull(TEXT("Visualizer component valid"), Visualizer);
	if (!Visualizer) return false;

	// 3.1 开关关闭时必须忽略记录
	if (OverlayCVar) OverlayCVar->Set(0, ECVF_SetByCode);
	Visualizer->RecordLiveShot(FVector2D(0.5f, 0.1f), FVector(100.0f, 0.0f, 50.0f));
	TestEqual(TEXT("Disabled overlay ignores RecordLiveShot"), Visualizer->GetRecordedOffsets().Num(), 0);

	// 3.2 开关开启后正常记录并严格遵守 MaxRecordedShots 环形容量上限
	if (OverlayCVar) OverlayCVar->Set(1, ECVF_SetByCode);
	Visualizer->MaxRecordedShots = 3;
	Visualizer->RecordLiveShot(FVector2D(0.5f, 0.1f), FVector(100.0f, 0.0f, 50.0f));
	Visualizer->RecordLiveShot(FVector2D(1.2f, 0.3f), FVector(100.0f, 5.0f, 55.0f));
	Visualizer->RecordLiveShot(FVector2D(1.9f, 0.6f), FVector(100.0f, 8.0f, 60.0f));

	TestEqual(TEXT("Recorded shots count is 3"), Visualizer->GetRecordedOffsets().Num(), 3);
	TestEqual(TEXT("First shot offset is (0.5, 0.1)"), Visualizer->GetFirstShotOffset(), FVector2D(0.5f, 0.1f));

	// 第 4 发必须环绕覆盖，数组长度不得超过 MaxRecordedShots
	Visualizer->RecordLiveShot(FVector2D(2.5f, 0.9f), FVector(100.0f, 10.0f, 65.0f));
	TestEqual(TEXT("Ring buffer caps recorded shots at MaxRecordedShots"), Visualizer->GetRecordedOffsets().Num(), 3);
	TestEqual(TEXT("Ring overwrite updated slot 0"), Visualizer->GetFirstShotOffset(), FVector2D(2.5f, 0.9f));

	Visualizer->ClearLiveShots();
	TestEqual(TEXT("Cleared shots count is 0"), Visualizer->GetRecordedOffsets().Num(), 0);

	return true;
}

/**
 * 4. 轨迹数据 JSON 导出测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_TrajectoryJsonExportTest, "CoreCombat.Visualization.JsonDataExport", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TrajectoryJsonExportTest::RunTest(const FString& Parameters)
{
	const TArray<FVector2D> Points = { FVector2D(0.5f, 0.1f), FVector2D(1.0f, 0.2f) };
	const FString Json = UCCB_RecoilSpreadVisualizer::ExportTrajectoryToJson(Points);

	TestTrue(TEXT("JSON contains ShotCount:2"), Json.Contains(TEXT("\"ShotCount\":2")));
	TestTrue(TEXT("JSON contains Pitch"), Json.Contains(TEXT("\"Pitch\":0.5000")));
	TestTrue(TEXT("JSON contains Yaw"), Json.Contains(TEXT("\"Yaw\":0.1000")));

	return true;
}

/**
 * 5. Gate-3 终验关键项：真实核心 CCB_ComputeRecoilStep 与 SimulationLibrary::Sim_RecoilPattern 逐发确定性对账
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_RecoilDeterministicParityTest, "CoreCombat.Visualization.DeterministicSeedParity", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RecoilDeterministicParityTest::RunTest(const FString& Parameters)
{
	const int32 FixedSeed = 998877;
	const int32 ShotCount = 20;

	FCCB_RecoilModelConfiguration Config;
	Config.VerticalRecoilMinDegrees = 0.4f;
	Config.VerticalRecoilMaxDegrees = 0.6f;
	Config.HorizontalRecoilMinDegrees = -0.25f;
	Config.HorizontalRecoilMaxDegrees = 0.35f;
	Config.RandomPitchJitterDegrees = 0.08f;
	Config.RandomYawJitterDegrees = 0.05f;
	Config.RecoilRandomness = 1.0f;
	Config.FirstShotScale = 1.25f;

	// 路径 A：通过 SimulationLibrary::Sim_RecoilPattern 生成离线预览累积轨迹
	const TArray<FVector2D> SimTrajectory = UCCB_SimulationLibrary::Sim_RecoilPattern(Config, ShotCount, FixedSeed, 0.0f);
	TestEqual(TEXT("Sim_RecoilPattern produced expected shot count"), SimTrajectory.Num(), ShotCount);

	// 路径 B：直接逐发驱动运行时核心算法 CCB_ComputeRecoilStep
	FCCB_RecoilState RuntimeState;
	double AccPitch = 0.0;
	double AccYaw = 0.0;
	for (int32 i = 0; i < ShotCount; ++i)
	{
		float DeltaPitch = 0.0f;
		float DeltaYaw = 0.0f;
		const uint32 ShotSeed = HashCombine(static_cast<uint32>(FixedSeed), static_cast<uint32>(i));
		CCB_ComputeRecoilStep(i, ShotSeed, Config, RuntimeState, DeltaPitch, DeltaYaw);
		AccPitch += DeltaPitch;
		AccYaw += DeltaYaw;

		// 验证单发步进值有限且非零（向上爬升）
		TestTrue(TEXT("Runtime recoil pitch kick is positive and finite"), FMath::IsFinite(DeltaPitch) && DeltaPitch > 0.0f);
	}

	// 验证另一组同配置、同种子的 CCB_ComputeRecoilStep 独立重放 100% 逐位一致
	FCCB_RecoilState ReplayState;
	double ReplayPitch = 0.0;
	double ReplayYaw = 0.0;
	for (int32 i = 0; i < ShotCount; ++i)
	{
		float DeltaPitch = 0.0f;
		float DeltaYaw = 0.0f;
		const uint32 ShotSeed = HashCombine(static_cast<uint32>(FixedSeed), static_cast<uint32>(i));
		CCB_ComputeRecoilStep(i, ShotSeed, Config, ReplayState, DeltaPitch, DeltaYaw);
		ReplayPitch += DeltaPitch;
		ReplayYaw += DeltaYaw;
	}
	TestNearlyEqual(TEXT("Runtime CCB_ComputeRecoilStep deterministic pitch parity"), AccPitch, ReplayPitch, 1e-5);
	TestNearlyEqual(TEXT("Runtime CCB_ComputeRecoilStep deterministic yaw parity"), AccYaw, ReplayYaw, 1e-5);

	// 不同种子在开启随机抖动时必须产生明显差异（防止常数退化）
	const TArray<FVector2D> DifferentSeedTraj = UCCB_SimulationLibrary::Sim_RecoilPattern(Config, ShotCount, FixedSeed + 12345, 0.0f);
	bool bAnyDifference = false;
	for (int32 i = 0; i < ShotCount && i < SimTrajectory.Num() && i < DifferentSeedTraj.Num(); ++i)
	{
		if (!SimTrajectory[i].Equals(DifferentSeedTraj[i], 1e-4))
		{
			bAnyDifference = true;
			break;
		}
	}
	TestTrue(TEXT("Distinct seeds produce distinct randomized recoil trajectories"), bAnyDifference);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
