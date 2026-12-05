// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Validation/CCB_AssetValidator.h"
#include "Commandlets/CCB_ValidateCommandlet.h"
#include "Types/CCB_Tags.h"
#include <limits>

/**
 * 1. 武器基础规则正反例夹具测试 (W系列 + NaN 守卫)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ValidationWeaponRulesTest, "CoreCombat.Validation.WeaponRulesPassAndFail", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ValidationWeaponRulesTest::RunTest(const FString& Parameters)
{
	// 1.1 正例 (Pass)
	TArray<FCCB_ValidationIssue> PassIssues;
	TArray<ECCB_FireModeType> GoodModes = { ECCB_FireModeType::Auto, ECCB_FireModeType::Semi };
	UCCB_AssetValidator::ValidateWeaponParams(
		TEXT("DA_Weapon_Rifle_Pass"), 600.0f, 1, 30, FName(TEXT("Muzzle_Socket")), GoodModes, ECCB_FireModeType::Auto, PassIssues);

	TestEqual(TEXT("Good weapon passes all rules with 0 issues"), PassIssues.Num(), 0);

	// 1.2 反例 (Fail: 故意注入负数 RPM、非法模式与空 Socket)
	TArray<FCCB_ValidationIssue> FailIssues;
	TArray<ECCB_FireModeType> BadModes; // 空列表
	UCCB_AssetValidator::ValidateWeaponParams(
		TEXT("DA_Weapon_Broken_Fail"), -10.0f, 0, -5, NAME_None, BadModes, ECCB_FireModeType::Burst, FailIssues);

	TestTrue(TEXT("Broken weapon caught by validator"), FailIssues.Num() >= 3);

	bool bHasW001 = false;
	bool bHasW002 = false;
	bool bHasW003 = false;
	for (const auto& Issue : FailIssues)
	{
		if (Issue.RuleId == TEXT("CCB_VAL_W001")) bHasW001 = true;
		if (Issue.RuleId == TEXT("CCB_VAL_W002")) bHasW002 = true;
		if (Issue.RuleId == TEXT("CCB_VAL_W003")) bHasW003 = true;
	}

	TestTrue(TEXT("Caught CCB_VAL_W001 (Invalid stats)"), bHasW001);
	TestTrue(TEXT("Caught CCB_VAL_W002 (Empty/invalid fire mode)"), bHasW002);
	TestTrue(TEXT("Caught CCB_VAL_W003 (Missing muzzle socket)"), bHasW003);

	// 1.3 NaN 注入必须触发 CCB_VAL_W001 Error
	TArray<FCCB_ValidationIssue> NanIssues;
	UCCB_AssetValidator::ValidateWeaponParams(
		TEXT("DA_Weapon_NaN"), std::numeric_limits<float>::quiet_NaN(), 1, 30, FName(TEXT("Muzzle")), GoodModes, ECCB_FireModeType::Auto, NanIssues);
	TestEqual(TEXT("NaN RPM caught with 1 Error"), UCCB_AssetValidator::CountActiveErrors(NanIssues), 1);

	return true;
}

/**
 * 2. 衰减曲线单调性、空数组警告与 NaN 守卫测试 (N系列)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ValidationFalloffTest, "CoreCombat.Validation.FalloffCurveMonotonicity", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ValidationFalloffTest::RunTest(const FString& Parameters)
{
	// 2.1 正例
	TArray<FCCB_ValidationIssue> PassIssues;
	TArray<TPair<float, float>> GoodPoints = { {0.0f, 1.0f}, {20.0f, 0.8f}, {50.0f, 0.5f} };
	UCCB_AssetValidator::ValidateFalloffPoints(TEXT("DA_Falloff_Pass"), GoodPoints, PassIssues);
	TestEqual(TEXT("Good falloff curve has 0 issues"), PassIssues.Num(), 0);

	// 2.2 空数组必须产生警告
	TArray<FCCB_ValidationIssue> EmptyIssues;
	TArray<TPair<float, float>> EmptyPoints;
	UCCB_AssetValidator::ValidateFalloffPoints(TEXT("DA_Falloff_Empty"), EmptyPoints, EmptyIssues);
	TestEqual(TEXT("Empty falloff curve emits 1 warning"), EmptyIssues.Num(), 1);
	TestEqual(TEXT("Empty falloff warning severity"), EmptyIssues[0].Severity, ECCB_ValidationSeverity::Warning);

	// 2.3 反例：距离非严格递增 (30m -> 20m 倒置) 且 系数越界 (1.5 > 1.0)
	TArray<FCCB_ValidationIssue> FailIssues;
	TArray<TPair<float, float>> BadPoints = { {0.0f, 1.0f}, {30.0f, 0.7f}, {20.0f, 1.5f} };
	UCCB_AssetValidator::ValidateFalloffPoints(TEXT("DA_Falloff_Fail"), BadPoints, FailIssues);

	bool bCaughtInversion = false;
	bool bCaughtScaleExceeded = false;
	for (const auto& Issue : FailIssues)
	{
		if (Issue.RuleId == TEXT("CCB_VAL_N001")) bCaughtInversion = true;
		if (Issue.RuleId == TEXT("CCB_VAL_N002")) bCaughtScaleExceeded = true;
	}

	TestTrue(TEXT("Caught CCB_VAL_N001 (Distance inversion)"), bCaughtInversion);
	TestTrue(TEXT("Caught CCB_VAL_N002 (Scale > 1.0)"), bCaughtScaleExceeded);

	// 2.4 NaN 距离与 NaN 系数必须触发 Error
	TArray<FCCB_ValidationIssue> NanIssues;
	const float NanVal = std::numeric_limits<float>::quiet_NaN();
	TArray<TPair<float, float>> NanPoints = { {NanVal, NanVal} };
	UCCB_AssetValidator::ValidateFalloffPoints(TEXT("DA_Falloff_NaN"), NanPoints, NanIssues);
	TestEqual(TEXT("NaN falloff distance and scale produce 2 errors"), UCCB_AssetValidator::CountActiveErrors(NanIssues), 2);

	return true;
}

/**
 * 3. 命中区域缺失与平衡目标带 Warning/NaN 测试 (H系列 & B系列)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ValidationHitZoneAndBalanceTest, "CoreCombat.Validation.HitZoneAndBalanceWarnings", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ValidationHitZoneAndBalanceTest::RunTest(const FString& Parameters)
{
	// 缺少头部映射
	TArray<FCCB_ValidationIssue> HIssues;
	UCCB_AssetValidator::ValidateHitZoneSetup(TEXT("Profile_NoHead"), false, true, HIssues);
	TestEqual(TEXT("1 issue caught for missing head"), HIssues.Num(), 1);
	TestEqual(TEXT("Error severity for missing head"), HIssues[0].Severity, ECCB_ValidationSeverity::Error);

	// 平衡目标带：预期 [0.4, 0.7]，实际 1.2s -> Warning
	TArray<FCCB_ValidationIssue> BIssues;
	UCCB_AssetValidator::ValidateBalanceTTK(TEXT("Weapon_Underpowered"), 1.2f, 0.4f, 0.7f, BIssues);
	TestEqual(TEXT("1 issue caught for balance drift"), BIssues.Num(), 1);
	TestEqual(TEXT("Severity is Warning (not Error)"), BIssues[0].Severity, ECCB_ValidationSeverity::Warning);
	TestEqual(TEXT("RuleId is CCB_VAL_B001"), BIssues[0].RuleId, FString(TEXT("CCB_VAL_B001")));

	// NaN TTK 必须报 Error
	TArray<FCCB_ValidationIssue> NanBIssues;
	UCCB_AssetValidator::ValidateBalanceTTK(TEXT("Weapon_NaN"), std::numeric_limits<float>::quiet_NaN(), 0.4f, 0.7f, NanBIssues);
	TestEqual(TEXT("NaN TTK produces 1 Error"), UCCB_AssetValidator::CountActiveErrors(NanBIssues), 1);

	return true;
}

/**
 * 4. 配件多对互斥冲突与依赖校验测试 (A系列)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ValidationAttachmentConflictTest, "CoreCombat.Validation.AttachmentConflicts", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ValidationAttachmentConflictTest::RunTest(const FString& Parameters)
{
	// 单个配件 Optic_8x 可同时配置多条互斥项 (Optic_RedDot 与 Optic_Holo)
	TArray<TPair<FName, FName>> IncompatiblePairs;
	IncompatiblePairs.Emplace(FName(TEXT("Optic_8x")), FName(TEXT("Optic_RedDot")));
	IncompatiblePairs.Emplace(FName(TEXT("Optic_8x")), FName(TEXT("Optic_Holo")));

	TArray<TPair<FName, FName>> Dependencies;
	Dependencies.Emplace(FName(TEXT("Optic_8x")), FName(TEXT("Rail_Picatinny")));

	// 正例：满足前置依赖且无互斥冲突
	TArray<FCCB_ValidationIssue> PassIssues;
	TArray<FName> GoodAttachments = { FName(TEXT("Optic_8x")), FName(TEXT("Rail_Picatinny")), FName(TEXT("Grip_Angled")) };
	UCCB_AssetValidator::ValidateAttachments(TEXT("Weapon_Build_Good"), GoodAttachments, IncompatiblePairs, PassIssues, Dependencies);
	TestEqual(TEXT("No conflict for valid build"), PassIssues.Num(), 0);

	// 反例 1：同时装备多个互斥光学镜 + 缺少前置导轨依赖
	TArray<FCCB_ValidationIssue> FailIssues;
	TArray<FName> BadAttachments = { FName(TEXT("Optic_8x")), FName(TEXT("Optic_RedDot")), FName(TEXT("Optic_Holo")) };
	UCCB_AssetValidator::ValidateAttachments(TEXT("Weapon_Build_Bad"), BadAttachments, IncompatiblePairs, FailIssues, Dependencies);

	int32 ConflictCount = 0;
	int32 DepMissingCount = 0;
	for (const FCCB_ValidationIssue& Issue : FailIssues)
	{
		if (Issue.RuleId == TEXT("CCB_VAL_A001")) ++ConflictCount;
		if (Issue.RuleId == TEXT("CCB_VAL_A002")) ++DepMissingCount;
	}
	TestEqual(TEXT("Caught both multi-pair conflicts (CCB_VAL_A001)"), ConflictCount, 2);
	TestEqual(TEXT("Caught missing dependency (CCB_VAL_A002)"), DepMissingCount, 1);

	return true;
}

/**
 * 5. Gate-3 终验关键项：基线抑制生效 (含 CCB_VAL_D003) 与 Commandlet 退出码拦截对账
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ValidationSuppressionAndCommandletTest, "CoreCombat.Validation.BaselineSuppressionAndExitCode", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ValidationSuppressionAndCommandletTest::RunTest(const FString& Parameters)
{
	TArray<FCCB_ValidationIssue> BatchIssues;

	FCCB_ValidationIssue BrokenIssue;
	BrokenIssue.RuleId = TEXT("CCB_VAL_W001");
	BrokenIssue.Severity = ECCB_ValidationSeverity::Error;
	BrokenIssue.AssetPath = TEXT("DA_Weapon_Legacy");
	BrokenIssue.Message = TEXT("Legacy weapon has invalid RPM");
	BatchIssues.Add(BrokenIssue);

	// 5.1 未配置抑制文件时：存在 1 个未抑制 Error -> 退出码必须为 1 (拦截)
	TSet<FString> EmptySuppressions;
	FString Summary1;
	const int32 UnsuppressedExitCode = UCCB_ValidateCommandlet::RunValidationBatch(
		BatchIssues, EmptySuppressions, Summary1);
	TestEqual(TEXT("Unsuppressed error causes ExitCode 1"), UnsuppressedExitCode, 1);

	// 5.2 注册基线抑制条目后："CCB_VAL_W001:DA_Weapon_Legacy"
	TSet<FString> ActiveSuppressions = { TEXT("CCB_VAL_W001:DA_Weapon_Legacy") };
	FString Summary2;
	const int32 SuppressedExitCode = UCCB_ValidateCommandlet::RunValidationBatch(
		BatchIssues, ActiveSuppressions, Summary2);

	TestEqual(TEXT("Suppressed legacy error allows ExitCode 0"), SuppressedExitCode, 0);
	TestTrue(TEXT("Summary reports suppressed item"), Summary2.Contains(TEXT("Suppressed=1")));

	// 5.3 验证 DoD 规则使用统一 CCB_VAL_D003 且可被精确抑制
	FCCB_WeaponDoDInput DoDInput;
	DoDInput.AssetPath = TEXT("DA_Pistol_Fast");
	DoDInput.CategoryTag = CCB_Tags::Weapon_Pistol;
	DoDInput.AvailableSockets = { FName(TEXT("Muzzle")), FName(TEXT("Ejection")), FName(TEXT("Optic")), FName(TEXT("Grip")), FName(TEXT("Mag")) };
	DoDInput.bHasEquipMontage = true;
	DoDInput.bHasTacticalReloadMontage = true;
	DoDInput.ActualTTK = 0.15f; // Pistol 区间 [0.40, 0.65]

	TArray<FCCB_ValidationIssue> DoDIssues;
	UCCB_AssetValidator::ValidateWeaponDoD(DoDInput, DoDIssues);
	TestEqual(TEXT("Pistol out-of-band produces 1 CCB_VAL_D003 issue"), DoDIssues.Num(), 1);
	if (DoDIssues.Num() > 0)
	{
		TestEqual(TEXT("DoD TTK rule ID is CCB_VAL_D003"), DoDIssues[0].RuleId, FString(TEXT("CCB_VAL_D003")));
		UCCB_AssetValidator::ApplySuppression(DoDIssues, { TEXT("CCB_VAL_D003:DA_Pistol_Fast") });
		TestTrue(TEXT("CCB_VAL_D003 suppression matches"), DoDIssues[0].bSuppressed);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
