// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Validation/CCB_TestInfrastructureTypes.h"
#include "Solvers/CCB_SimulationLibrary.h"
#include "Validation/CCB_AssetValidator.h"

/**
 * 1. 快速层门禁测试：验证基础纯函数与核心校验链路确定性输出 (不含脆弱墙钟耗时断言)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_FastTierSuiteTest, "CoreCombat.CI.FastTierSuite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FastTierSuiteTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. 验证模拟库纯函数
	FCCB_TTKWeaponStats Weapon;
	Weapon.BaseDamage = 30.0f;
	Weapon.RoundsPerMinute = 600.0f;
	Weapon.MagazineCapacity = 30;

	FCCB_TargetScenario Target;
	Target.Health = 100.0f;
	Target.Armor = 0.0f;
	Target.HeadRatio = 0.0f;
	Target.TorsoRatio = 1.0f;
	Target.LimbsRatio = 0.0f;

	const FCCB_SimTTKResult TTKRes = UCCB_SimulationLibrary::Sim_TTK(Weapon, Target, 10.0f);
	TestTrue(TEXT("FastTier TTK must be positive"), TTKRes.TheoreticalTTK > 0.0f);
	TestEqual(TEXT("FastTier 30dmg vs 100hp takes 4 shots"), TTKRes.ShotsToKill, 4);

	// 2. 验证资产校验器基础规则
	TArray<FCCB_ValidationIssue> PassIssues;
	TArray<ECCB_FireModeType> GoodModes = { ECCB_FireModeType::Auto, ECCB_FireModeType::Semi };
	UCCB_AssetValidator::ValidateWeaponParams(
		TEXT("DA_FastTier_Weapon_Pass"), 600.0f, 1, 30, FName(TEXT("Muzzle_Socket")), GoodModes, ECCB_FireModeType::Auto, PassIssues);
	TestEqual(TEXT("Valid weapon config must produce zero validation issues"), PassIssues.Num(), 0);

	return true;
}

/**
 * 2. 夜间网络矩阵执行：基于真实 UWorld / UCCB_LagCompensationSubsystem / ACCB_ShootingTargetActor 验证误判率与爆头一致率
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_NightlyMatrixExecutionTest, "CoreCombat.CI.NightlyMatrixExecution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_NightlyMatrixExecutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_QualityBudget Budget;
	Budget.MaxMispredictionRate = 0.08f; // 极限网络允许 8% 上限
	Budget.MinHeadshotConsistency = 0.90f; // 极限网络允许 90% 下限
	Budget.MaxCpuMicrosecondsPerShot = 500.0f; // 真实 UCCB_LagCompensationSubsystem::QueryRewindHit 预算

	const TArray<FCCB_MatrixRunResult> Results = FCCB_NightlyMatrixRunner::RunStandardMatrixSuite(Budget);
	TestEqual(TEXT("Standard matrix suite must contain 4 scenarios"), Results.Num(), 4);

	for (int32 i = 0; i < Results.Num(); ++i)
	{
		const FCCB_MatrixRunResult& R = Results[i];
		TestTrue(FString::Printf(TEXT("Scenario %d (%s) must pass budget: %s"), i, *R.Scenario.WeaponCategory.ToString(), *R.DetailMessage), R.bPassBudget);
		TestTrue(TEXT("Total shots must match request"), R.TotalShots >= 100);
		TestTrue(TEXT("Real wire bandwidth estimate must be positive"), R.EstimatedBandwidthBps > 0.0f);
	}

	return true;
}

/**
 * 3. 性能预算拦截测试：验证超出预算门限时能精确拦截
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PerformanceBudgetCheckTest, "CoreCombat.CI.PerformanceBudgetCheck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PerformanceBudgetCheckTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_NetworkMatrixScenario Scenario;
	Scenario.WeaponCategory = TEXT("Rifle");
	Scenario.TargetMovement = ECCB_TargetMovementMode::Static;
	Scenario.ShotCount = 100;

	// 1. 合理预算应通过
	FCCB_QualityBudget NormalBudget;
	NormalBudget.MaxCpuMicrosecondsPerShot = 500.0f;
	NormalBudget.MaxMispredictionRate = 0.1f;
	const FCCB_MatrixRunResult NormalResult = FCCB_NightlyMatrixRunner::RunScenario(Scenario, NormalBudget);
	TestTrue(FString::Printf(TEXT("Normal budget must pass: %s"), *NormalResult.DetailMessage), NormalResult.bPassBudget);

	// 2. 故意设置不可达的苛刻预算（CPU 上限 0.0001 微秒），应精准触发拦截
	FCCB_QualityBudget UnreachableBudget;
	UnreachableBudget.MaxCpuMicrosecondsPerShot = 0.0001f;
	const FCCB_MatrixRunResult FailedResult = FCCB_NightlyMatrixRunner::RunScenario(Scenario, UnreachableBudget);
	TestFalse(TEXT("Unreachable CPU budget must fail and trigger CI block"), FailedResult.bPassBudget);

	return true;
}

/**
 * 4. 长期浸泡稳定性测试：基于真实 FCCB_ClockSync 验证 10,000 次步进无累积时钟漂移、环形缓冲循环正常
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SoakStabilitySimulationTest, "CoreCombat.CI.SoakStabilitySimulation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SoakStabilitySimulationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const int32 SoakIterations = 10000;
	const float StepDeltaSeconds = 0.016f; // 60 FPS 步长
	const uint32 Seed = 9999;

	const FCCB_SoakTestResult Result = FCCB_NightlyMatrixRunner::RunSoakSimulation(SoakIterations, StepDeltaSeconds, Seed);
	TestTrue(FString::Printf(TEXT("Soak simulation must succeed: %s"), *Result.Summary), Result.bSuccess);
	TestTrue(TEXT("Final clock drift must be <= 1.0 ms"), Result.FinalClockDriftMs <= 1.0f);
	TestTrue(TEXT("Buffer overwrite cycles must be > 70"), Result.OverwriteCycleCount > 70);

	return true;
}

/**
 * 5. 指标时间序列导出测试：验证 JSON 格式合法性与字段完整性
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_TrendTimeSeriesExportTest, "CoreCombat.CI.TrendTimeSeriesExport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TrendTimeSeriesExportTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_QualityBudget Budget;
	Budget.MaxCpuMicrosecondsPerShot = 500.0f;
	const TArray<FCCB_MatrixRunResult> Results = FCCB_NightlyMatrixRunner::RunStandardMatrixSuite(Budget);

	const FString JsonOutput = FCCB_NightlyMatrixRunner::ExportResultsToJson(Results);
	TestTrue(TEXT("Json must not be empty"), !JsonOutput.IsEmpty());
	TestTrue(TEXT("Json must contain MatrixResults array"), JsonOutput.Contains(TEXT("\"MatrixResults\"")));
	TestTrue(TEXT("Json must contain MispredictionRate"), JsonOutput.Contains(TEXT("\"MispredictionRate\"")));
	TestTrue(TEXT("Json must contain HeadshotConsistency"), JsonOutput.Contains(TEXT("\"HeadshotConsistency\"")));
	TestTrue(TEXT("Json must contain AverageCpuMicroseconds"), JsonOutput.Contains(TEXT("\"AverageCpuMicroseconds\"")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
