// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Solvers/CCB_SimulationLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

// 1. 发射时间轴测试 (全自动 vs 点射)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SimShotTimelineTest, "CoreCombat.Simulation.ShotTimeline.FullAutoAndBurst",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SimShotTimelineTest::RunTest(const FString& Parameters)
{
	// 全自动 600 RPM -> 每发 0.1 秒
	const TArray<float> FullAutoTimeline = UCCB_SimulationLibrary::Sim_ShotTimeline(600.0f, 5, ECCB_FireModeType::Auto);
	TestEqual(TEXT("全自动发数"), FullAutoTimeline.Num(), 5);
	if (FullAutoTimeline.Num() == 5)
	{
		TestNearlyEqual(TEXT("首发时间"), FullAutoTimeline[0], 0.0f, 1e-4f);
		TestNearlyEqual(TEXT("第 1 发时间"), FullAutoTimeline[1], 0.1f, 1e-4f);
		TestNearlyEqual(TEXT("第 2 发时间"), FullAutoTimeline[2], 0.2f, 1e-4f);
		TestNearlyEqual(TEXT("第 3 发时间"), FullAutoTimeline[3], 0.3f, 1e-4f);
		TestNearlyEqual(TEXT("第 4 发时间"), FullAutoTimeline[4], 0.4f, 1e-4f);
	}

	// 点射 3 发：前 3 发间隔 BurstInterval (0.04s)，下一轮首发间隔 BaseCycle (0.1s)
	const TArray<float> BurstTimeline = UCCB_SimulationLibrary::Sim_ShotTimeline(600.0f, 4, ECCB_FireModeType::Burst, 3, 0.04f);
	TestEqual(TEXT("点射发数"), BurstTimeline.Num(), 4);
	if (BurstTimeline.Num() == 4)
	{
		TestNearlyEqual(TEXT("点射首发"), BurstTimeline[0], 0.0f, 1e-4f);
		TestNearlyEqual(TEXT("点射第 2 发"), BurstTimeline[1], 0.04f, 1e-4f);
		TestNearlyEqual(TEXT("点射第 3 发"), BurstTimeline[2], 0.08f, 1e-4f);
		// 第 4 发为下一轮点射首发，间隔 BaseCycle (0.1s) -> 0.08 + 0.1 = 0.18s
		TestNearlyEqual(TEXT("下轮首发"), BurstTimeline[3], 0.18f, 1e-4f);
	}

	return true;
}

// 2. 后坐力轨迹确定性与压枪补偿
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SimRecoilPatternTest, "CoreCombat.Simulation.RecoilPattern.DeterministicAndCompensation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SimRecoilPatternTest::RunTest(const FString& Parameters)
{
	FCCB_RecoilModelConfiguration Config;
	Config.VerticalRecoilMinDegrees = 1.8f;
	Config.VerticalRecoilMaxDegrees = 2.2f;
	Config.HorizontalRecoilMinDegrees = -0.4f;
	Config.HorizontalRecoilMaxDegrees = 0.4f;
	Config.RecoilRandomness = 0.2f;
	Config.RulesetRandomnessScale = 1.0f;
	Config.FirstShotScale = 0.5f;

	const TArray<FVector2D> RunA = UCCB_SimulationLibrary::Sim_RecoilPattern(Config, 10, 42, 0.0f);
	const TArray<FVector2D> RunB = UCCB_SimulationLibrary::Sim_RecoilPattern(Config, 10, 42, 0.0f);

	TestEqual(TEXT("轨迹采样数"), RunA.Num(), 10);
	TestEqual(TEXT("两次同种子抽样数"), RunB.Num(), 10);

	for (int32 i = 0; i < RunA.Num(); ++i)
	{
		TestNearlyEqual(TEXT("Yaw (X) 确定性"), static_cast<double>(RunA[i].X), static_cast<double>(RunB[i].X), 1e-6);
		TestNearlyEqual(TEXT("Pitch (Y) 确定性"), static_cast<double>(RunA[i].Y), static_cast<double>(RunB[i].Y), 1e-6);
	}

	// 测试压枪补偿 (Sim_RecoilPattern 约定 X=Yaw, Y=Pitch)
	const TArray<FVector2D> CompRun = UCCB_SimulationLibrary::Sim_RecoilPattern(Config, 10, 42, 1.0f);
	TestTrue(TEXT("压枪后 Pitch (Y) 小于未压枪"), CompRun.Last().Y < RunA.Last().Y);
	TestTrue(TEXT("压枪后 Pitch (Y) 非负"), CompRun.Last().Y >= 0.0f);

	return true;
}

// 3. 散布圆锥与命中概率
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SimSpreadConeTest, "CoreCombat.Simulation.SpreadConeAndHitProbability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SimSpreadConeTest::RunTest(const FString& Parameters)
{
	FCCB_SpreadModelConfiguration Config;
	Config.BaseHipSpreadDegrees = 2.0f;
	FCCB_SpreadState State;

	const float RadiusAt0m = UCCB_SimulationLibrary::Sim_SpreadCone(Config, State, 0.0f);
	const float RadiusAt20m = UCCB_SimulationLibrary::Sim_SpreadCone(Config, State, 20.0f);
	const float RadiusAt40m = UCCB_SimulationLibrary::Sim_SpreadCone(Config, State, 40.0f);

	TestNearlyEqual(TEXT("0m 散布半径为 0"), RadiusAt0m, 0.0f, 1e-4f);
	TestTrue(TEXT("散布半径随距离增大"), RadiusAt20m > 0.0f);
	TestNearlyEqual(TEXT("40m 散布半径是 20m 的 2 倍"), RadiusAt40m, RadiusAt20m * 2.0f, 1e-2f);

	// 命中概率单调性
	const float ProbClose = UCCB_SimulationLibrary::Sim_HitProbability(10.0f, 50.0f, 180.0f);
	const float ProbFar = UCCB_SimulationLibrary::Sim_HitProbability(200.0f, 50.0f, 180.0f);

	TestNearlyEqual(TEXT("极小散布半径命中率为 100%"), ProbClose, 1.0f, 1e-4f);
	TestTrue(TEXT("远距离大散布命中率下降"), ProbFar < ProbClose && ProbFar > 0.0f);

	return true;
}

// 4. TTK 理论值与含前置延迟计算
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SimTTKCalculationTest, "CoreCombat.Simulation.TTK.TheoreticalAndPreAttack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SimTTKCalculationTest::RunTest(const FString& Parameters)
{
	FCCB_TTKWeaponStats Weapon;
	Weapon.BaseDamage = 34.0f; // 3 发击倒 100 血 (34*3 = 102)
	Weapon.RoundsPerMinute = 600.0f; // 0.1s 间隔
	Weapon.MagazineCapacity = 30;
	Weapon.ReloadTimeSeconds = 2.0f;

	FCCB_TargetScenario Scenario;
	Scenario.Health = 100.0f;
	Scenario.Armor = 0.0f;
	Scenario.HeadRatio = 0.0f; // 纯身体射击
	Scenario.TorsoRatio = 1.0f;
	Scenario.LimbsRatio = 0.0f;

	const FCCB_SimTTKResult Result = UCCB_SimulationLibrary::Sim_TTK(
		Weapon, Scenario, 20.0f, 0.25f, 0.15f, 0.5f, 100, 1337);

	TestEqual(TEXT("击杀所需发数"), Result.ShotsToKill, 3);
	// 3 发发射间隔为 2 次 0.1s = 0.2s 理论 TTK
	TestNearlyEqual(TEXT("理论 TTK 为 0.2s"), Result.TheoreticalTTK, 0.2f, 1e-3f);
	// 前置延迟 0.25 + 0.15 + 0.5 = 0.9s -> 0.2 + 0.9 = 1.1s
	TestNearlyEqual(TEXT("含前置 TTK 为 1.1s"), Result.PreAttackTTK, 1.1f, 1e-3f);
	TestFalse(TEXT("弹药充裕无需换弹"), Result.bRequiresReload);

	return true;
}

// 5. 护甲与弹匣换弹对 TTK 的影响
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SimTTKArmorAndReloadTest, "CoreCombat.Simulation.TTK.ArmorAndReloadImpact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SimTTKArmorAndReloadTest::RunTest(const FString& Parameters)
{
	FCCB_TTKWeaponStats Weapon;
	Weapon.BaseDamage = 25.0f;
	Weapon.RoundsPerMinute = 600.0f; // 0.1s 间隔
	Weapon.MagazineCapacity = 3;     // 极小弹匣，强制在中途换弹
	Weapon.ReloadTimeSeconds = 1.5f;

	FCCB_TargetScenario Scenario;
	Scenario.Health = 100.0f;
	Scenario.Armor = 0.0f;
	Scenario.HeadRatio = 0.0f;
	Scenario.TorsoRatio = 1.0f;
	Scenario.LimbsRatio = 0.0f;

	// 无护甲：需 4 发致死 (25 * 4 = 100)。第 3 发射出后需换弹 1 次 (1.5s)
	// 4 发发射时间 (4-1)*0.1 = 0.3s，加上换弹 1.5s = 1.8s
	const FCCB_SimTTKResult Result = UCCB_SimulationLibrary::Sim_TTK(
		Weapon, Scenario, 10.0f, 0.0f, 0.0f, 0.0f, 100, 1337);

	TestEqual(TEXT("需 4 发致死"), Result.ShotsToKill, 4);
	TestTrue(TEXT("触发中途换弹"), Result.bRequiresReload);
	TestNearlyEqual(TEXT("计入换弹时间后的理论 TTK"), Result.TheoreticalTTK, 1.8f, 1e-3f);

	// 带护甲：护甲减伤后发数增加
	Scenario.Armor = 50.0f;
	Scenario.ArmorAbsorptionRatio = 0.5f;
	const FCCB_SimTTKResult ArmoredResult = UCCB_SimulationLibrary::Sim_TTK(
		Weapon, Scenario, 10.0f, 0.0f, 0.0f, 0.0f, 100, 1337);

	TestTrue(TEXT("护甲目标需要更多发数"), ArmoredResult.ShotsToKill > Result.ShotsToKill);
	TestTrue(TEXT("护甲目标 TTK 延长"), ArmoredResult.TheoreticalTTK > Result.TheoreticalTTK);

	return true;
}

// 6. 蒙特卡洛确定性测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SimTTKMonteCarloTest, "CoreCombat.Simulation.TTK.MonteCarloDeterministic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SimTTKMonteCarloTest::RunTest(const FString& Parameters)
{
	FCCB_TTKWeaponStats Weapon;
	Weapon.BaseDamage = 30.0f;
	Weapon.RoundsPerMinute = 700.0f;
	Weapon.MagazineCapacity = 30;

	FCCB_TargetScenario Scenario;
	Scenario.Health = 100.0f;
	Scenario.HeadRatio = 0.2f;
	Scenario.TorsoRatio = 0.6f;
	Scenario.LimbsRatio = 0.2f;

	const FCCB_SimTTKResult Run1 = UCCB_SimulationLibrary::Sim_TTK(Weapon, Scenario, 35.0f, 0.2f, 0.1f, 0.3f, 200, 9999);
	const FCCB_SimTTKResult Run2 = UCCB_SimulationLibrary::Sim_TTK(Weapon, Scenario, 35.0f, 0.2f, 0.1f, 0.3f, 200, 9999);

	TestNearlyEqual(TEXT("中位数确定性"), Run1.ExpectedTTK_Median, Run2.ExpectedTTK_Median, 1e-4f);
	TestNearlyEqual(TEXT("P90 确定性"), Run1.ExpectedTTK_P90, Run2.ExpectedTTK_P90, 1e-4f);
	TestTrue(TEXT("P90 大于等于中位数"), Run1.ExpectedTTK_P90 >= Run1.ExpectedTTK_Median);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
