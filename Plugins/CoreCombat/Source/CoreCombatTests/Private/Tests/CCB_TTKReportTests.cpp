// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Commandlets/CCB_TTKReportCommandlet.h"

#if WITH_DEV_AUTOMATION_TESTS

// 1. 报告矩阵生成与 CSV/JSON 格式测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_TTKReportMatrixTest, "CoreCombat.TTK.ReportMatrixGeneration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TTKReportMatrixTest::RunTest(const FString& Parameters)
{
	const TArray<FCCB_TTKWeaponStats> Arsenal = UCCB_TTKReportCommandlet::GetStandardWeaponArsenal();
	TestEqual(TEXT("8 把标准武器"), Arsenal.Num(), 8);

	TArray<TTuple<FString, FCCB_TargetScenario>> Scenarios;
	FCCB_TargetScenario S1;
	Scenarios.Add(MakeTuple(TEXT("Unarmored"), S1));
	FCCB_TargetScenario S2;
	S2.Armor = 50.0f;
	Scenarios.Add(MakeTuple(TEXT("Armored"), S2));

	const TArray<float> Distances = { 10.0f, 25.0f, 50.0f };
	const TArray<FCCB_TTKTargetBand> Bands;

	const TArray<FCCB_TTKReportEntry> Matrix = UCCB_TTKReportCommandlet::GenerateReportMatrix(
		Arsenal, Scenarios, Distances, Bands);

	// 8 武器 x 2 场景 x 3 距离 = 48 条记录
	TestEqual(TEXT("矩阵条目总数"), Matrix.Num(), 48);

	const FString CSV = UCCB_TTKReportCommandlet::MatrixToCSV(Matrix);
	TestTrue(TEXT("CSV 包含表头"), CSV.StartsWith(TEXT("Weapon,Scenario,DistanceM")));

	const FString JSON = UCCB_TTKReportCommandlet::MatrixToJSON(Matrix);
	TestTrue(TEXT("JSON 为数组格式"), JSON.StartsWith(TEXT("[")) && JSON.TrimEnd().EndsWith(TEXT("]")));

	return true;
}

// 2. 目标带合规与越界检测
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_TTKTargetBandTest, "CoreCombat.TTK.TargetBandCompliance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TTKTargetBandTest::RunTest(const FString& Parameters)
{
	TArray<FCCB_TTKWeaponStats> Weapons;
	FCCB_TTKWeaponStats AR;
	AR.WeaponName = TEXT("AssaultRifle");
	AR.BaseDamage = 32.0f;
	AR.RoundsPerMinute = 600.0f; // 0.1s 间隔，3 发击杀 100 血，理论 TTK = 0.2s
	Weapons.Add(AR);

	TArray<TTuple<FString, FCCB_TargetScenario>> Scenarios;
	FCCB_TargetScenario S;
	Scenarios.Add(MakeTuple(TEXT("Default"), S));

	const TArray<float> Distances = { 25.0f };

	// 合规目标带：[0.15s, 0.40s] -> 0.2s 不违规
	TArray<FCCB_TTKTargetBand> CompliantBands;
	FCCB_TTKTargetBand B1;
	B1.WeaponCategory = TEXT("AssaultRifle");
	B1.DistanceMeters = 25.0f;
	B1.MinAllowedTTK = 0.15f;
	B1.MaxAllowedTTK = 0.40f;
	CompliantBands.Add(B1);

	const TArray<FCCB_TTKReportEntry> PassMatrix = UCCB_TTKReportCommandlet::GenerateReportMatrix(
		Weapons, Scenarios, Distances, CompliantBands);
	TestEqual(TEXT("单条记录"), PassMatrix.Num(), 1);
	TestFalse(TEXT("未超标目标带不报错"), PassMatrix[0].bTargetBandViolation);

	// 严苛目标带：[0.01s, 0.10s] -> 0.2s 严重超标
	TArray<FCCB_TTKTargetBand> StrictBands;
	FCCB_TTKTargetBand B2;
	B2.WeaponCategory = TEXT("AssaultRifle");
	B2.DistanceMeters = 25.0f;
	B2.MinAllowedTTK = 0.01f;
	B2.MaxAllowedTTK = 0.10f;
	StrictBands.Add(B2);

	const TArray<FCCB_TTKReportEntry> FailMatrix = UCCB_TTKReportCommandlet::GenerateReportMatrix(
		Weapons, Scenarios, Distances, StrictBands);
	TestEqual(TEXT("单条记录"), FailMatrix.Num(), 1);
	TestTrue(TEXT("超出目标带准确标记违规"), FailMatrix[0].bTargetBandViolation);

	return true;
}

// 3. 武器改装前后对比测试
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_TTKComparisonTest, "CoreCombat.TTK.WeaponComparisonDiff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TTKComparisonTest::RunTest(const FString& Parameters)
{
	FCCB_TTKWeaponStats BaseWeapon;
	BaseWeapon.WeaponName = TEXT("Pistol_Base");
	BaseWeapon.BaseDamage = 25.0f; // 4 发致死 (0.3s)
	BaseWeapon.RoundsPerMinute = 600.0f;

	FCCB_TTKWeaponStats ModWeapon = BaseWeapon;
	ModWeapon.WeaponName = TEXT("Pistol_HeavyAmmo");
	ModWeapon.BaseDamage = 35.0f; // 3 发致死 (0.2s)

	FCCB_TargetScenario Scenario;
	Scenario.Health = 100.0f;

	const FCCB_TTKComparisonResult Comp = UCCB_TTKReportCommandlet::CompareWeapons(
		BaseWeapon, ModWeapon, Scenario, 15.0f);

	TestEqual(TEXT("击杀所需发数减少 1 发"), Comp.ShotsToKillDelta, -1);
	TestTrue(TEXT("改装后 TTK 缩短"), Comp.TTKDelta < 0.0f);
	TestTrue(TEXT("改装后 DPS 提升"), Comp.RawDPSDelta > 0.0f);

	return true;
}

// 4. Golden Table 对比验证与变异拦截
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_TTKGoldenCompareTest, "CoreCombat.TTK.GoldenComparisonPassAndCatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TTKGoldenCompareTest::RunTest(const FString& Parameters)
{
	const FString ValidGolden = TEXT(
		"Weapon,Scenario,DistanceM,TheoreticalTTK,ExpectedTTK_Median,ExpectedTTK_P90,PreAttackTTK,ShotsToKill,RawDPS,EffectiveDPS,Violation\n"
		"AssaultRifle,Default,20.0,0.2000,0.2500,0.3000,1.1000,3,320.0,500.0,NO\n"
	);

	const FString IdenticalCur = ValidGolden;
	FString Report;
	TestTrue(TEXT("完全一致时通过"), UCCB_TTKReportCommandlet::CompareWithGolden(IdenticalCur, ValidGolden, 0.05f, Report));

	// 5% 以内浮动容差通过
	const FString ToleratedCur = TEXT(
		"Weapon,Scenario,DistanceM,TheoreticalTTK,ExpectedTTK_Median,ExpectedTTK_P90,PreAttackTTK,ShotsToKill,RawDPS,EffectiveDPS,Violation\n"
		"AssaultRifle,Default,20.0,0.2050,0.2500,0.3000,1.1000,3,320.0,500.0,NO\n"
	);
	TestTrue(TEXT("容差范围内通过"), UCCB_TTKReportCommandlet::CompareWithGolden(ToleratedCur, ValidGolden, 0.05f, Report));

	// 超出容差变异拦截
	const FString MutatedCur = TEXT(
		"Weapon,Scenario,DistanceM,TheoreticalTTK,ExpectedTTK_Median,ExpectedTTK_P90,PreAttackTTK,ShotsToKill,RawDPS,EffectiveDPS,Violation\n"
		"AssaultRifle,Default,20.0,0.5000,0.2500,0.3000,1.1000,3,320.0,500.0,NO\n"
	);
	TestFalse(TEXT("超出容差准确拦截报错"), UCCB_TTKReportCommandlet::CompareWithGolden(MutatedCur, ValidGolden, 0.05f, Report));
	TestTrue(TEXT("包含违规说明"), Report.Contains(TEXT("TTK 超出容差")));

	// 畸形行、行标识篡改、ShotsToKill/P90/DPS/Violation 变更均必须拦截
	const FString MalformedCur = TEXT(
		"Weapon,Scenario,DistanceM,TheoreticalTTK,ExpectedTTK_Median,ExpectedTTK_P90,PreAttackTTK,ShotsToKill,RawDPS,EffectiveDPS,Violation\n"
		"AssaultRifle,Default,20.0,0.2000\n"
	);
	TestFalse(TEXT("畸形列数行必须失败"), UCCB_TTKReportCommandlet::CompareWithGolden(MalformedCur, ValidGolden, 0.05f, Report));

	const FString SwappedWeaponCur = TEXT(
		"Weapon,Scenario,DistanceM,TheoreticalTTK,ExpectedTTK_Median,ExpectedTTK_P90,PreAttackTTK,ShotsToKill,RawDPS,EffectiveDPS,Violation\n"
		"SniperRifle,Default,20.0,0.2000,0.2500,0.3000,1.1000,3,320.0,500.0,NO\n"
	);
	TestFalse(TEXT("武器标识不匹配必须拦截"), UCCB_TTKReportCommandlet::CompareWithGolden(SwappedWeaponCur, ValidGolden, 0.05f, Report));

	const FString MutatedP90AndShotsCur = TEXT(
		"Weapon,Scenario,DistanceM,TheoreticalTTK,ExpectedTTK_Median,ExpectedTTK_P90,PreAttackTTK,ShotsToKill,RawDPS,EffectiveDPS,Violation\n"
		"AssaultRifle,Default,20.0,0.2000,0.2500,0.9000,1.1000,5,320.0,500.0,YES\n"
	);
	TestFalse(TEXT("P90/ShotsToKill/Violation 变化必须拦截"), UCCB_TTKReportCommandlet::CompareWithGolden(MutatedP90AndShotsCur, ValidGolden, 0.05f, Report));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
