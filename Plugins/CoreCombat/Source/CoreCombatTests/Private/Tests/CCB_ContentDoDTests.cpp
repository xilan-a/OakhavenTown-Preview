// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Validation/CCB_AssetValidator.h"
#include "GameplayTagContainer.h"
#include "Solvers/CCB_WeaponMechanicsSolvers.h"
#include "Solvers/CCB_DeployableSolvers.h"
#include "Components/CCB_DeployableIntegrity.h"
#include "Solvers/CCB_UseActionSolver.h"
#include "Solvers/CCB_DownedCombatSolver.h"
#include "Solvers/CCB_MeleeComboSolver.h"
#include "Solvers/CCB_FeelSolver.h"
#include "Solvers/CCB_SuppressionSolver.h"
#include "Solvers/CCB_AimAssistSolver.h"
#include "Solvers/CCB_PerformanceBudget.h"
#include "Solvers/CCB_NetworkHardeningSolver.h"
#include "Solvers/CCB_SecurityHardening.h"
#include "Solvers/CCB_VersionTypes.h"
#include "Solvers/CCB_TelemetryExporter.h"
#include "Types/CCB_Tags.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * 测试 1: 符合 DoD 规范的试点卡宾枪 (0 Error, 0 Warning)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ContentDoDCompliantCarbineTest,
	"CoreCombat.ContentDoD.CompliantCarbine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ContentDoDCompliantCarbineTest::RunTest(const FString& Parameters)
{
	FCCB_WeaponDoDInput CarbineInput;
	CarbineInput.AssetPath = TEXT("/Game/CoreCombat/Weapons/DA_Carbine_Test");
	CarbineInput.CategoryTag = CCB_Tags::Weapon_AssaultRifle.GetTag();
	TestTrue(TEXT("Native Weapon_AssaultRifle tag is valid"), CarbineInput.CategoryTag.IsValid());
	CarbineInput.AvailableSockets = {
		FName(TEXT("Muzzle")),
		FName(TEXT("Ejection")),
		FName(TEXT("Optic")),
		FName(TEXT("Grip")),
		FName(TEXT("Mag"))
	};
	CarbineInput.bHasEquipMontage = true;
	CarbineInput.bHasTacticalReloadMontage = true;
	CarbineInput.bHasEmptyReloadMontage = true;
	CarbineInput.ActualTTK = 0.35f; // 落入 [0.28s, 0.42s] 目标带

	TArray<FCCB_ValidationIssue> Issues;
	UCCB_AssetValidator::ValidateWeaponDoD(CarbineInput, Issues);

	const int32 ErrorCount = UCCB_AssetValidator::CountActiveErrors(Issues);
	TestEqual(TEXT("符合 DoD 规范的卡宾枪必须零 Error"), ErrorCount, 0);
	TestEqual(TEXT("符合 DoD 规范的卡宾枪必须零 Warning"), Issues.Num(), 0);

	return true;
}

/**
 * 测试 2: 缺失必需 Socket 与动画且无回退时长 (产生致命 Error)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ContentDoDMissingSocketAndAnimationTest,
	"CoreCombat.ContentDoD.MissingSocketAndAnimation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ContentDoDMissingSocketAndAnimationTest::RunTest(const FString& Parameters)
{
	FCCB_WeaponDoDInput BrokenInput;
	BrokenInput.AssetPath = TEXT("/Game/CoreCombat/Weapons/DA_Broken_Test");
	BrokenInput.CategoryTag = CCB_Tags::Weapon_Pistol.GetTag();
	TestTrue(TEXT("Native Weapon_Pistol tag is valid"), BrokenInput.CategoryTag.IsValid());
	BrokenInput.AvailableSockets = { FName(TEXT("SomeRandomSocket")) }; // 缺少 Muzzle
	BrokenInput.bHasEquipMontage = false;
	BrokenInput.FallbackEquipDuration = 0.0f; // 非法回退时长
	BrokenInput.bHasTacticalReloadMontage = false;
	BrokenInput.bHasEmptyReloadMontage = false;
	BrokenInput.FallbackReloadDuration = -1.0f; // 非法回退时长

	TArray<FCCB_ValidationIssue> Issues;
	UCCB_AssetValidator::ValidateWeaponDoD(BrokenInput, Issues);

	const int32 ErrorCount = UCCB_AssetValidator::CountActiveErrors(Issues);
	TestTrue(TEXT("缺少 Muzzle 与动画/回退时长的武器必须被拦截产生 Error"), ErrorCount >= 2);

	return true;
}

/**
 * 测试 3: TTK 超出所属类别目标带 (产生 CCB_VAL_D003 Warning)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ContentDoDTTKOutOfBandTest,
	"CoreCombat.ContentDoD.TTKOutOfBand",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ContentDoDTTKOutOfBandTest::RunTest(const FString& Parameters)
{
	FCCB_WeaponDoDInput OutOfBandInput;
	OutOfBandInput.AssetPath = TEXT("/Game/CoreCombat/Weapons/DA_Overpowered_Test");
	OutOfBandInput.CategoryTag = CCB_Tags::Weapon_Pistol.GetTag();
	TestTrue(TEXT("Native Weapon_Pistol tag is valid"), OutOfBandInput.CategoryTag.IsValid());
	OutOfBandInput.AvailableSockets = { FName(TEXT("Muzzle")) };
	OutOfBandInput.bHasEquipMontage = true;
	OutOfBandInput.bHasTacticalReloadMontage = true;
	OutOfBandInput.ActualTTK = 0.15f; // 手枪目标带为 [0.40s, 0.65s]，0.15s 过强

	TArray<FCCB_ValidationIssue> Issues;
	UCCB_AssetValidator::ValidateWeaponDoD(OutOfBandInput, Issues);

	bool bFoundTTKWarning = false;
	for (const FCCB_ValidationIssue& Issue : Issues)
	{
		if (Issue.RuleId == TEXT("CCB_VAL_D003"))
		{
			bFoundTTKWarning = true;
			break;
		}
	}

	TestTrue(TEXT("TTK 超出目标带必须产生 CCB_VAL_D003 平衡性警告"), bFoundTTKWarning);

	return true;
}

/**
 * 测试 4: 武器批次 A 全部 11 款武器 DoD 合规性校验 (使用原生 CCB_Tags，零 Error 且零 Warning)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ContentDoDBatchAComplianceTest,
	"CoreCombat.ContentDoD.BatchACompliance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ContentDoDBatchAComplianceTest::RunTest(const FString& Parameters)
{
	struct FWeaponEntry
	{
		FString Name;
		FGameplayTag CategoryTag;
		float TTK;
	};

	const TArray<FWeaponEntry> Weapons = {
		{ TEXT("Carbine"), CCB_Tags::Weapon_AssaultRifle.GetTag(), 0.32f },
		{ TEXT("BattleRifle"), CCB_Tags::Weapon_AssaultRifle.GetTag(), 0.36f },
		{ TEXT("SubmachineGun"), CCB_Tags::Weapon_SubmachineGun.GetTag(), 0.28f },
		{ TEXT("HeavyMachineGun"), CCB_Tags::Weapon_HeavyMachineGun.GetTag(), 0.38f },
		{ TEXT("DoubleBarrelShotgun"), CCB_Tags::Weapon_Shotgun.GetTag(), 0.0f },
		{ TEXT("AutoShotgun"), CCB_Tags::Weapon_Shotgun.GetTag(), 0.20f },
		{ TEXT("SlugShotgun"), CCB_Tags::Weapon_Shotgun.GetTag(), 0.0f },
		{ TEXT("BoltSniper"), CCB_Tags::Weapon_SniperRifle.GetTag(), 0.0f },
		{ TEXT("SemiSniper"), CCB_Tags::Weapon_SniperRifle.GetTag(), 0.05f },
		{ TEXT("Revolver"), CCB_Tags::Weapon_Pistol.GetTag(), 0.50f },
		{ TEXT("LightPistol"), CCB_Tags::Weapon_LightPistol.GetTag(), 0.30f }
	};

	for (const FWeaponEntry& Entry : Weapons)
	{
		TestTrue(FString::Printf(TEXT("批次 A [%s] CategoryTag 必须为有效原生 Tag"), *Entry.Name), Entry.CategoryTag.IsValid());

		FCCB_WeaponDoDInput Input;
		Input.AssetPath = FString::Printf(TEXT("/Game/CoreCombat/Weapons/DA_%s"), *Entry.Name);
		Input.CategoryTag = Entry.CategoryTag;
		Input.AvailableSockets = {
			FName(TEXT("Muzzle")),
			FName(TEXT("Ejection")),
			FName(TEXT("Optic")),
			FName(TEXT("Grip")),
			FName(TEXT("Mag"))
		};
		Input.bHasEquipMontage = true;
		Input.bHasTacticalReloadMontage = true;
		Input.bHasEmptyReloadMontage = true;
		Input.FallbackEquipDuration = 0.4f;
		Input.FallbackReloadDuration = 2.0f;
		Input.ActualTTK = Entry.TTK;

		TArray<FCCB_ValidationIssue> Issues;
		UCCB_AssetValidator::ValidateWeaponDoD(Input, Issues);

		const int32 ErrorCount = UCCB_AssetValidator::CountActiveErrors(Issues);
		TestEqual(FString::Printf(TEXT("批次 A 装备 [%s] 必须零 Error"), *Entry.Name), ErrorCount, 0);
		TestEqual(FString::Printf(TEXT("批次 A 装备 [%s] 必须在原生分类目标带内零 Warning"), *Entry.Name), Issues.Num(), 0);
	}

	return true;
}

/**
 * 测试 5: 武器机制 - 过热与锁定步进 (转管机枪/能量武器)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_WeaponMechanicsHeatTest,
	"CoreCombat.WeaponMechanics.HeatAndLockout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponMechanicsHeatTest::RunTest(const FString& Parameters)
{
	FCCB_WeaponHeatConfig Config;
	Config.HeatPerShot = 0.2f;
	Config.CoolingRatePerSecond = 0.5f;
	Config.OverheatThreshold = 1.0f;
	Config.OverheatLockoutDurationSeconds = 2.0f;

	FCCB_WeaponHeatState State;

	// 连续开火 4 发: 4 * 0.2 = 0.8 < 1.0 (未过热)
	for (int32 i = 0; i < 4; ++i)
	{
		const bool bCanFire = UCCB_WeaponMechanicsSolvers::StepHeat(State, Config, true, 0.05f);
		TestTrue(TEXT("未达到过热阈值前应允许开火"), bCanFire);
	}
	TestFalse(TEXT("热量 0.8 时不应标记过热"), State.bIsOverheated);

	// 第 5 发: 0.8 + 0.2 = 1.0 >= 1.0 (触发过热与锁定)
	const bool bOverheatFire = UCCB_WeaponMechanicsSolvers::StepHeat(State, Config, true, 0.05f);
	TestFalse(TEXT("触发过热时击发必须被拒绝"), bOverheatFire);
	TestTrue(TEXT("必须处于过热状态"), State.bIsOverheated);
	TestEqual(TEXT("锁定倒计时初始化"), State.LockoutRemainingSeconds, 2.0f);

	// 锁定期间步进 1.0s: 锁定倒计时剩余 1.0s，热量降至 1.0 - 0.5 = 0.5
	const bool bDuringLockout = UCCB_WeaponMechanicsSolvers::StepHeat(State, Config, false, 1.0f);
	TestFalse(TEXT("锁定期间禁止开火"), bDuringLockout);
	TestTrue(TEXT("仍然处于过热锁定"), State.bIsOverheated);
	TestEqual(TEXT("锁定倒计时剩余 1.0s"), State.LockoutRemainingSeconds, 1.0f);
	TestEqual(TEXT("冷却后热量应为 0.5f"), State.CurrentHeat, 0.5f);

	// 步进 1.0s: 锁定倒计时清零，热量降至 0.0，锁定解除
	const bool bRecovered = UCCB_WeaponMechanicsSolvers::StepHeat(State, Config, false, 1.0f);
	TestFalse(TEXT("步进解除帧返回 false(冷却中未开火)"), bRecovered);
	TestFalse(TEXT("过热状态解除"), State.bIsOverheated);
	TestEqual(TEXT("热量完全冷却至 0"), State.CurrentHeat, 0.0f);

	// 恢复后可再次开火
	const bool bCanFireAgain = UCCB_WeaponMechanicsSolvers::StepHeat(State, Config, true, 0.05f);
	TestTrue(TEXT("解除过热后恢复正常开火"), bCanFireAgain);

	return true;
}

/**
 * 回归: 默认过热配置下 (Cooling 0.2/s, Lockout 2.5s) 倒计时不得为负、锁定不得超时。
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_WeaponMechanicsHeatLockoutAlignmentTest,
	"CoreCombat.WeaponMechanics.HeatLockoutAlignment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponMechanicsHeatLockoutAlignmentTest::RunTest(const FString& Parameters)
{
	FCCB_WeaponHeatConfig Config;
	Config.HeatPerShot = 0.05f;
	Config.CoolingRatePerSecond = 0.20f;
	Config.OverheatThreshold = 1.0f;
	Config.OverheatLockoutDurationSeconds = 2.5f;

	FCCB_WeaponHeatState State;
	while (!State.bIsOverheated)
	{
		UCCB_WeaponMechanicsSolvers::StepHeat(State, Config, true, 0.05f);
	}
	TestTrue(TEXT("触发过热"), State.bIsOverheated);

	// 以 0.1s 步进 4s（超过 2.5s 锁定窗）: 每一步倒计时必须 >= 0，且在 锁定时长内解锁
	bool bUnlocked = false;
	for (float Elapsed = 0.0f; Elapsed < 4.0f && !bUnlocked; Elapsed += 0.1f)
	{
		UCCB_WeaponMechanicsSolvers::StepHeat(State, Config, false, 0.1f);
		TestTrue(TEXT("倒计时不得为负"), State.LockoutRemainingSeconds >= 0.0f);
		bUnlocked = !State.bIsOverheated;
	}
	TestTrue(TEXT("在锁定窗口内解锁 (<=2.6s)"), bUnlocked);
	return true;
}

/**
 * 测试 6: 武器机制 - 屏息瞄准稳定性与体力消耗
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_WeaponMechanicsBreathTest,
	"CoreCombat.WeaponMechanics.BreathAndSway",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponMechanicsBreathTest::RunTest(const FString& Parameters)
{
	FCCB_BreathConfig Config;
	Config.MaxBreathDurationSeconds = 3.0f;
	Config.BreathRegenRate = 1.0f;
	Config.AimSwayReductionMultiplier = 0.15f;

	float BreathRemaining = 3.0f;
	float OutSway = 1.0f;

	// 屏息 1.0s
	bool bHolding = UCCB_WeaponMechanicsSolvers::StepBreath(BreathRemaining, true, Config, 1.0f, OutSway);
	TestTrue(TEXT("屏息生效"), bHolding);
	TestEqual(TEXT("晃动乘数大幅降低"), OutSway, 0.15f);
	TestEqual(TEXT("屏息储备剩余 2.0s"), BreathRemaining, 2.0f);

	// 继续屏息 2.0s (耗尽)
	bHolding = UCCB_WeaponMechanicsSolvers::StepBreath(BreathRemaining, true, Config, 2.0f, OutSway);
	TestTrue(TEXT("消耗完毕最后一刻生效"), bHolding);
	TestEqual(TEXT("屏息储备归零"), BreathRemaining, 0.0f);

	// 储备为 0 时再请求屏息: 应当失败并恢复 1.0 晃动
	bHolding = UCCB_WeaponMechanicsSolvers::StepBreath(BreathRemaining, true, Config, 0.1f, OutSway);
	TestFalse(TEXT("屏息耗尽不可继续维持"), bHolding);
	TestEqual(TEXT("晃动恢复 1.0"), OutSway, 1.0f);

	// 松开按键恢复体力 1.5s
	bHolding = UCCB_WeaponMechanicsSolvers::StepBreath(BreathRemaining, false, Config, 1.5f, OutSway);
	TestFalse(TEXT("松开按键不处于屏息状态"), bHolding);
	TestEqual(TEXT("体力恢复至 1.5s"), BreathRemaining, 1.5f);

	return true;
}

/**
 * 测试 7: 武器机制 - 蓄力曲线、架枪几何判定、喷火锥形与双持交替扳机
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_WeaponMechanicsAdvancedBatchCTest,
	"CoreCombat.WeaponMechanics.ChargeAndDeployAndFlame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponMechanicsAdvancedBatchCTest::RunTest(const FString& Parameters)
{
	// 1. 蓄力非线性曲线
	const float HalfChargeLinear = UCCB_WeaponMechanicsSolvers::ComputeChargeRatio(0.5f, 1.0f, 1.0f);
	TestEqual(TEXT("线性蓄力 50%"), HalfChargeLinear, 0.5f);

	const float HalfChargeQuad = UCCB_WeaponMechanicsSolvers::ComputeChargeRatio(0.5f, 1.0f, 2.0f);
	TestEqual(TEXT("二次蓄力 50% 映射至 25%"), HalfChargeQuad, 0.25f);

	// 2. 架枪几何判定
	const bool bValidCover = UCCB_WeaponMechanicsSolvers::CheckDeployFeasibility(FVector::UpVector, 90.0f);
	TestTrue(TEXT("掩体高度 90cm 且表面水平允许架枪"), bValidCover);

	const bool bValidProne = UCCB_WeaponMechanicsSolvers::CheckDeployFeasibility(FVector::UpVector, 10.0f);
	TestTrue(TEXT("地面趴卧高度 10cm 允许架枪"), bValidProne);

	const bool bInvalidSlope = UCCB_WeaponMechanicsSolvers::CheckDeployFeasibility(FVector(1.0f, 0.0f, 0.0f), 90.0f);
	TestFalse(TEXT("垂直墙面不允许架枪"), bInvalidSlope);

	const bool bInvalidAir = UCCB_WeaponMechanicsSolvers::CheckDeployFeasibility(FVector::UpVector, 160.0f);
	TestFalse(TEXT("悬空高度 160cm 不允许架枪"), bInvalidAir);

	// 3. 喷火器锥形检测
	const FVector Muzzle(0.0, 0.0, 100.0);
	const FVector Forward(1.0, 0.0, 0.0);
	const float HalfAngle = 30.0f;
	const float Range = 500.0f;

	const bool bHitFront = UCCB_WeaponMechanicsSolvers::IsPointInFlameCone(Muzzle, Forward, HalfAngle, Range, FVector(200.0, 50.0, 100.0));
	TestTrue(TEXT("锥形内前方目标命中"), bHitFront);

	const bool bMissBehind = UCCB_WeaponMechanicsSolvers::IsPointInFlameCone(Muzzle, Forward, HalfAngle, Range, FVector(-100.0, 0.0, 100.0));
	TestFalse(TEXT("身后目标不被喷火器命中"), bMissBehind);

	const bool bMissOutOfRange = UCCB_WeaponMechanicsSolvers::IsPointInFlameCone(Muzzle, Forward, HalfAngle, Range, FVector(600.0, 0.0, 100.0));
	TestFalse(TEXT("超出射程不被命中"), bMissOutOfRange);

	// 4. 双持交替扳机
	int32 WeaponIdx = 0;
	WeaponIdx = UCCB_WeaponMechanicsSolvers::StepAlternatingTrigger(WeaponIdx, 2);
	TestEqual(TEXT("第 1 次交替应切换为枪位 1"), WeaponIdx, 1);
	WeaponIdx = UCCB_WeaponMechanicsSolvers::StepAlternatingTrigger(WeaponIdx, 2);
	TestEqual(TEXT("第 2 次交替应循环回枪位 0"), WeaponIdx, 0);

	return true;
}

/**
 * 测试 8: 部署物 - 放置坡度校验与数量配额
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_DeployablePlacementTest,
	"CoreCombat.Deployable.PlacementAndQuota",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_DeployablePlacementTest::RunTest(const FString& Parameters)
{
	// 1. 放置坡度检测 (上限 45 度)
	const bool bValidFlat = UCCB_DeployableSolvers::CheckPlacementValidity(FVector::UpVector, 45.0f);
	TestTrue(TEXT("水平地面法线允许放置"), bValidFlat);

	// 30 度斜面: 法线 Z = cos(30 deg) ≈ 0.866
	const FVector Slope30Normal(0.5f, 0.0f, 0.866025f);
	const bool bValid30Slope = UCCB_DeployableSolvers::CheckPlacementValidity(Slope30Normal, 45.0f);
	TestTrue(TEXT("30 度坡面允许放置"), bValid30Slope);

	// 60 度陡坡: 法线 Z = cos(60 deg) = 0.50 < 0.707 (超出 45 度)
	const FVector SteepSlopeNormal(0.866025f, 0.0f, 0.50f);
	const bool bInvalidSteepSlope = UCCB_DeployableSolvers::CheckPlacementValidity(SteepSlopeNormal, 45.0f);
	TestFalse(TEXT("60 度陡坡必须拒绝放置"), bInvalidSteepSlope);

	// 垂直墙面
	const bool bInvalidWall = UCCB_DeployableSolvers::CheckPlacementValidity(FVector(1.0f, 0.0f, 0.0f), 45.0f);
	TestFalse(TEXT("垂直墙面必须拒绝放置"), bInvalidWall);

	// 2. 数量配额检测 (上限 2)
	TestTrue(TEXT("存活 0 个时允许放置"), UCCB_DeployableSolvers::CanDeployMore(0, 2));
	TestTrue(TEXT("存活 1 个时允许放置"), UCCB_DeployableSolvers::CanDeployMore(1, 2));
	TestFalse(TEXT("存活 2 个时达到上限拒绝放置"), UCCB_DeployableSolvers::CanDeployMore(2, 2));
	TestFalse(TEXT("存活 3 个时超额拒绝放置"), UCCB_DeployableSolvers::CanDeployMore(3, 2));

	return true;
}

/**
 * 测试 9: 部署物 - 感应地雷与阔剑定向触发
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_DeployableTriggersTest,
	"CoreCombat.Deployable.Triggers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_DeployableTriggersTest::RunTest(const FString& Parameters)
{
	const FVector MinePos(0.0, 0.0, 0.0);
	const uint8 EnemyTeam = 1;
	const uint8 FriendlyTeam = 0;
	const uint8 MineTeam = 0;

	// 1. 感应地雷触发测试
	// 未布防状态
	const bool bUnarmedTrigger = UCCB_DeployableSolvers::CheckProximityTrigger(MinePos, 200.0f, FVector(100.0, 0.0, 0.0), EnemyTeam, MineTeam, false, false);
	TestFalse(TEXT("未完成布防前禁止引爆"), bUnarmedTrigger);

	// EMP 禁用状态
	const bool bDisabledTrigger = UCCB_DeployableSolvers::CheckProximityTrigger(MinePos, 200.0f, FVector(100.0, 0.0, 0.0), EnemyTeam, MineTeam, true, true);
	TestFalse(TEXT("EMP 禁用状态下禁止引爆"), bDisabledTrigger);

	// 友军踏入
	const bool bFriendlyTrigger = UCCB_DeployableSolvers::CheckProximityTrigger(MinePos, 200.0f, FVector(100.0, 0.0, 0.0), FriendlyTeam, MineTeam, true, false);
	TestFalse(TEXT("友军踩入感应范围不引爆"), bFriendlyTrigger);

	// 敌军踏入 150cm (<= 200cm 半径)
	const bool bEnemyTrigger = UCCB_DeployableSolvers::CheckProximityTrigger(MinePos, 200.0f, FVector(150.0, 0.0, 0.0), EnemyTeam, MineTeam, true, false);
	TestTrue(TEXT("敌军踏入感应范围必须引爆"), bEnemyTrigger);

	// 敌军超出范围 250cm
	const bool bOutOfRangeTrigger = UCCB_DeployableSolvers::CheckProximityTrigger(MinePos, 200.0f, FVector(250.0, 0.0, 0.0), EnemyTeam, MineTeam, true, false);
	TestFalse(TEXT("超出范围敌军不引爆"), bOutOfRangeTrigger);

	// 2. 阔剑定向触发测试 (前向 (1,0,0), 半角 45 度, 射程 300cm)
	const FVector Forward(1.0, 0.0, 0.0);
	const float ClaymoreRange = 300.0f;
	const float HalfAngle = 45.0f;

	// 正前方 200cm 敌军 (命中)
	const bool bClaymoreHit = UCCB_DeployableSolvers::CheckClaymoreTrigger(MinePos, Forward, ClaymoreRange, HalfAngle, FVector(200.0, 50.0, 0.0), EnemyTeam, MineTeam, true, false);
	TestTrue(TEXT("阔剑前方有效扇区内敌军触发"), bClaymoreHit);

	// 身后 100cm 敌军 (不触发)
	const bool bClaymoreBehind = UCCB_DeployableSolvers::CheckClaymoreTrigger(MinePos, Forward, ClaymoreRange, HalfAngle, FVector(-100.0, 0.0, 0.0), EnemyTeam, MineTeam, true, false);
	TestFalse(TEXT("阔剑身后敌军不触发"), bClaymoreBehind);

	// 正前方 400cm 敌军 (超出射程不触发)
	const bool bClaymoreFar = UCCB_DeployableSolvers::CheckClaymoreTrigger(MinePos, Forward, ClaymoreRange, HalfAngle, FVector(400.0, 0.0, 0.0), EnemyTeam, MineTeam, true, false);
	TestFalse(TEXT("超出阔剑射程敌军不触发"), bClaymoreFar);

	return true;
}

/**
 * 测试 10: 部署物 - 弹药箱补给与掩体吸收计算
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_DeployableSupplyAndCoverTest,
	"CoreCombat.Deployable.SupplyAndCover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_DeployableSupplyAndCoverTest::RunTest(const FString& Parameters)
{
	// 1. 弹药箱补给
	// 当前 30 / 最大 100, 补给 30% -> 补 30 发
	const int32 Add1 = UCCB_DeployableSolvers::ComputeAmmoRestock(30, 100, 0.30f);
	TestEqual(TEXT("补给 30% 增加 30 发"), Add1, 30);

	// 当前 95 / 最大 100, 补给 30% -> 只能补 5 发到达上限
	const int32 Add2 = UCCB_DeployableSolvers::ComputeAmmoRestock(95, 100, 0.30f);
	TestEqual(TEXT("补给截断至最大上限"), Add2, 5);

	// 已满 100 / 最大 100 -> 补给 0 发
	const int32 Add3 = UCCB_DeployableSolvers::ComputeAmmoRestock(100, 100, 0.30f);
	TestEqual(TEXT("满弹药时不补给"), Add3, 0);

	// 2. 可放置掩体伤害吸收
	// 100 伤害, 掩体耐久 100, 吸收比 70%: 掩体吸收 70 伤害, 30 穿透
	float CoverDmg = 0.0f;
	float PenDmg = 0.0f;
	UCCB_DeployableSolvers::ComputeCoverAbsorption(100.0f, 100.0f, 0.70f, CoverDmg, PenDmg);
	TestEqual(TEXT("掩体承担吸收部分 70 伤害"), CoverDmg, 70.0f);
	TestEqual(TEXT("穿透剩余 30 伤害"), PenDmg, 30.0f);

	// 100 伤害, 掩体耐久仅剩 20, 吸收比 70%: 掩体承担 20 并击穿破裂, 穿透 30 + 50 = 80
	UCCB_DeployableSolvers::ComputeCoverAbsorption(100.0f, 20.0f, 0.70f, CoverDmg, PenDmg);
	TestEqual(TEXT("掩体承受剩余所有 20 耐久"), CoverDmg, 20.0f);
	TestEqual(TEXT("溢出穿透伤害为 80"), PenDmg, 80.0f);

	return true;
}

/**
 * 测试 11: 部署物 - 结构完整度组件事件与 EMP 禁用
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_DeployableIntegrityComponentTest,
	"CoreCombat.Deployable.IntegrityComponent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_DeployableIntegrityComponentTest::RunTest(const FString& Parameters)
{
	UCCB_DeployableIntegrity* Integrity = NewObject<UCCB_DeployableIntegrity>();
	Integrity->MaxHealth = 100.0f;
	Integrity->CurrentHealth = 100.0f;

	// 受击 40
	const float Taken1 = Integrity->TakeDamage(40.0f, FGameplayTag::EmptyTag, nullptr);
	TestEqual(TEXT("受到 40 伤害"), Taken1, 40.0f);
	TestEqual(TEXT("剩余 60 耐久"), Integrity->CurrentHealth, 60.0f);
	TestFalse(TEXT("未彻底摧毁"), Integrity->bIsDestroyed);

	// 修复 20
	Integrity->Repair(20.0f);
	TestEqual(TEXT("修复后耐久回升至 80"), Integrity->CurrentHealth, 80.0f);

	// 受致命伤 100
	const float Taken2 = Integrity->TakeDamage(100.0f, FGameplayTag::EmptyTag, nullptr);
	TestEqual(TEXT("实际扣除 80 耐久"), Taken2, 80.0f);
	TestEqual(TEXT("耐久归零"), Integrity->CurrentHealth, 0.0f);
	TestTrue(TEXT("标记已摧毁"), Integrity->bIsDestroyed);

	// EMP 禁用测试
	Integrity->ResetIntegrity();
	TestFalse(TEXT("重置后未禁用"), Integrity->bIsDisabled);
	Integrity->SetDisabled(true);
	TestTrue(TEXT("EMP 禁用生效"), Integrity->bIsDisabled);

	return true;
}

/**
 * 测试 12: 使用动作 - 时序步进、提交点生效与打断判定 (WP5.7)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_UseActionLifecycleTest,
	"CoreCombat.UseAction.LifecycleAndInterrupt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_UseActionLifecycleTest::RunTest(const FString& Parameters)
{
	const FCCB_UseActionDefinition BandageDef = UCCB_UseActionSolver::MakePresetDefinition(TEXT("Bandage"));
	FCCB_UseActionState State;
	State.bIsActive = true;

	bool bJustCommitted = false;
	bool bJustFinished = false;

	// 步进 2.0s: 尚未达到提交点 (3.0 * 0.85 = 2.55s)
	UCCB_UseActionSolver::StepUseAction(State, BandageDef, 2.0f, bJustCommitted, bJustFinished);
	TestFalse(TEXT("2.0s 时未到达提交点"), bJustCommitted);
	TestFalse(TEXT("2.0s 时未完成"), bJustFinished);
	TestFalse(TEXT("State.bCommitted 应为 false"), State.bCommitted);

	// 步进 0.6s (累计 2.6s >= 2.55s): 触发提交点
	UCCB_UseActionSolver::StepUseAction(State, BandageDef, 0.6f, bJustCommitted, bJustFinished);
	TestTrue(TEXT("2.6s 时越过提交点"), bJustCommitted);
	TestFalse(TEXT("尚未彻底完成动作"), bJustFinished);
	TestTrue(TEXT("State.bCommitted 已标记"), State.bCommitted);

	// 步进 0.5s (累计 3.1s >= 3.0s): 动作执行完成
	UCCB_UseActionSolver::StepUseAction(State, BandageDef, 0.5f, bJustCommitted, bJustFinished);
	TestFalse(TEXT("完成帧不再触发提交"), bJustCommitted);
	TestTrue(TEXT("3.1s 动作完成"), bJustFinished);
	TestTrue(TEXT("State.bCompleted 已标记"), State.bCompleted);
	TestFalse(TEXT("激活状态解除"), State.bIsActive);

	// 打断判定测试
	// 移速 150cm/s > 120cm/s (触发移动打断)
	TestTrue(TEXT("超速移动触发打断"), UCCB_UseActionSolver::CheckInterrupt(BandageDef, 150.0f, 0.0f, false, false));
	// 移速 80cm/s <= 120cm/s (允许缓慢移动)
	TestFalse(TEXT("慢速移动不打断"), UCCB_UseActionSolver::CheckInterrupt(BandageDef, 80.0f, 0.0f, false, false));
	// 受击 10.0 伤害 >= 5.0 (触发打断)
	TestTrue(TEXT("受击伤害超阈值触发打断"), UCCB_UseActionSolver::CheckInterrupt(BandageDef, 0.0f, 10.0f, false, false));
	// 切枪意图打断
	TestTrue(TEXT("切枪意图触发打断"), UCCB_UseActionSolver::CheckInterrupt(BandageDef, 0.0f, 0.0f, true, false));
	// 开火意图打断
	TestTrue(TEXT("开火意图触发打断"), UCCB_UseActionSolver::CheckInterrupt(BandageDef, 0.0f, 0.0f, false, true));

	return true;
}

/**
 * 测试 13: 倒地战斗行为 - 武器白名单、限制快照、处决与伤害修正 (WP5.8)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_DownedCombatBehaviorTest,
	"CoreCombat.DownedCombat.WhitelistAndProfile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_DownedCombatBehaviorTest::RunTest(const FString& Parameters)
{
	const FCCB_DownedCombatConfig Config = UCCB_DownedCombatSolver::MakeDefaultConfig();

	// 1. 武器白名单测试
	const FGameplayTag PistolTag = CCB_Tags::Weapon_Pistol;
	const FGameplayTag LightPistolTag = CCB_Tags::Weapon_LightPistol;
	const FGameplayTag RifleTag = CCB_Tags::Weapon_AssaultRifle;
	const FGameplayTag SniperTag = CCB_Tags::Weapon_SniperRifle;

	TestTrue(TEXT("手枪必须在倒地白名单中"), UCCB_DownedCombatSolver::IsWeaponCategoryAllowed(PistolTag, Config));
	TestTrue(TEXT("轻型手枪必须在倒地白名单中"), UCCB_DownedCombatSolver::IsWeaponCategoryAllowed(LightPistolTag, Config));
	TestFalse(TEXT("突击步枪禁止在倒地时使用"), UCCB_DownedCombatSolver::IsWeaponCategoryAllowed(RifleTag, Config));
	TestFalse(TEXT("狙击步枪禁止在倒地时使用"), UCCB_DownedCombatSolver::IsWeaponCategoryAllowed(SniperTag, Config));

	// 2. 移动限制快照
	const FCCB_DownedMovementRestrictions Restrictions = UCCB_DownedCombatSolver::ComputeDownedMovementRestrictions(Config);
	TestEqual(TEXT("倒地爬行移速系数为 0.25"), Restrictions.SpeedMultiplier, 0.25f);
	TestFalse(TEXT("倒地禁止冲刺"), Restrictions.bAllowSprint);
	TestFalse(TEXT("倒地禁止跳跃"), Restrictions.bAllowJump);
	TestFalse(TEXT("倒地禁止瞄准ADS"), Restrictions.bAllowAds);
	TestTrue(TEXT("倒地强制进入爬行姿态"), Restrictions.bForcedCrawling);

	// 3. 俯仰角限制
	TestEqual(TEXT("仰角 60 钳制至 30"), UCCB_DownedCombatSolver::ClampDownedAimPitch(60.0f, Config), 30.0f);
	TestEqual(TEXT("俯角 -50 钳制至 -30"), UCCB_DownedCombatSolver::ClampDownedAimPitch(-50.0f, Config), -30.0f);
	TestEqual(TEXT("正常角度 15 保持不变"), UCCB_DownedCombatSolver::ClampDownedAimPitch(15.0f, Config), 15.0f);

	// 4. 处决有效性
	const FVector TargetLoc(100.0, 0.0, 0.0);
	TestTrue(TEXT("100cm 倒地目标允许处决"), UCCB_DownedCombatSolver::CheckExecutionEligibility(FVector::ZeroVector, TargetLoc, true, Config));
	TestFalse(TEXT("未倒地目标禁止处决"), UCCB_DownedCombatSolver::CheckExecutionEligibility(FVector::ZeroVector, TargetLoc, false, Config));
	TestFalse(TEXT("超距(200cm)目标禁止处决"), UCCB_DownedCombatSolver::CheckExecutionEligibility(FVector::ZeroVector, FVector(200.0, 0.0, 0.0), true, Config));

	// 5. 伤害减免修正
	TestEqual(TEXT("100 伤害经 0.80 修正为 80"), UCCB_DownedCombatSolver::ApplyDownedDamageModifier(100.0f, Config), 80.0f);

	return true;
}

/**
 * 测试 14: 近战连招图 - 缓冲转移、背刺扇区判定与耐久 (WP5.9)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_MeleeComboAdvancedTest,
	"CoreCombat.MeleeCombo.GraphAndBackstab",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_MeleeComboAdvancedTest::RunTest(const FString& Parameters)
{
	// 1. 构建测试连招图: Node_L1 -> Node_L2 -> Node_H3
	TArray<FCCB_MeleeComboNode> Nodes;
	FCCB_MeleeComboNode L1;
	L1.NodeId = FName(TEXT("L1"));
	L1.DurationSeconds = 0.8f;
	L1.ComboWindowStart = 0.3f;
	L1.ComboWindowEnd = 0.6f;
	L1.EarlyCancelTime = 0.45f;
	Nodes.Add(L1);

	FCCB_MeleeComboNode L2;
	L2.NodeId = FName(TEXT("L2"));
	L2.DurationSeconds = 0.8f;
	L2.ComboWindowStart = 0.3f;
	L2.ComboWindowEnd = 0.6f;
	Nodes.Add(L2);

	TArray<FCCB_MeleeComboEdge> Edges;
	FCCB_MeleeComboEdge Edge1;
	Edge1.FromNodeId = FName(TEXT("L1"));
	Edge1.ToNodeId = FName(TEXT("L2"));
	Edge1.RequiredInput = ECCB_MeleeInputType::Light;
	Edges.Add(Edge1);

	FCCB_MeleeComboRuntimeState State;
	State.bIsAttacking = true;
	State.CurrentNodeId = FName(TEXT("L1"));
	State.ElapsedTime = 0.4f; // 处于 [0.3s, 0.6s] 窗口内

	// 缓存轻击输入
	const bool bBuffered = UCCB_MeleeComboSolver::TryBufferInput(State, L1, ECCB_MeleeInputType::Light);
	TestTrue(TEXT("窗口期内成功缓存轻击输入"), bBuffered);
	TestTrue(TEXT("BufferedInput 记录为 Light"), State.BufferedInput == ECCB_MeleeInputType::Light);

	// 步进触发转移
	FName NewNode = NAME_None;
	UCCB_MeleeComboSolver::StepCombo(State, Nodes, Edges, 0.05f, NewNode);
	TestEqual(TEXT("成功转移至下一段 L2"), NewNode, FName(TEXT("L2")));
	TestEqual(TEXT("当前节点更新为 L2"), State.CurrentNodeId, FName(TEXT("L2")));
	TestTrue(TEXT("缓冲输入被消费清空"), State.BufferedInput == ECCB_MeleeInputType::None);

	// 2. 背刺与背后处决扇区判定
	const FVector TargetLoc(0.0, 0.0, 0.0);
	const FVector TargetForward(1.0, 0.0, 0.0); // 目标面朝 +X, 背后在 -X

	// 攻击者在 (-100, 0, 0), 面朝 +X (直视目标后背)
	const bool bBackstabValid = UCCB_MeleeComboSolver::CheckBackstabEligibility(
		FVector(-100.0, 0.0, 0.0),
		FVector(1.0, 0.0, 0.0),
		TargetLoc,
		TargetForward,
		150.0f,
		60.0f);
	TestTrue(TEXT("背后有效扇区内攻击触发背刺"), bBackstabValid);

	// 攻击者在正前方 (100, 0, 0)
	const bool bFrontInvalid = UCCB_MeleeComboSolver::CheckBackstabEligibility(
		FVector(100.0, 0.0, 0.0),
		FVector(-1.0, 0.0, 0.0),
		TargetLoc,
		TargetForward,
		150.0f,
		60.0f);
	TestFalse(TEXT("目标正前方攻击禁止背刺"), bFrontInvalid);

	// 3. 蓄力倍率
	const float HalfCharge = UCCB_MeleeComboSolver::ComputeHeavyChargeMultiplier(0.5f, 1.0f, 2.5f);
	TestEqual(TEXT("蓄力 50% 增幅至 1.75 倍"), HalfCharge, 1.75f);

	// 4. 耐久磨损
	State.CurrentDurability = 10.0f;
	UCCB_MeleeComboSolver::StepDurability(State, 15.0f);
	TestEqual(TEXT("耐久彻底磨损归零"), State.CurrentDurability, 0.0f);
	TestTrue(TEXT("武器标记损坏失效"), State.bIsBroken);

	return true;
}

/**
 * 测试 15: 手感数据层与表现事件分发 (WP6.1 / R21)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_FeelAndPresentationTest,
	"CoreCombat.Phase6.FeelAndPresentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FeelAndPresentationTest::RunTest(const FString& Parameters)
{
	const UCCB_FeelProfile* Profile = UCCB_FeelSolver::MakeDefaultFeelProfile();
	TestNotNull(TEXT("默认手感资产成功创建"), Profile);

	// 1. 曳光触发时机判定
	FCCB_TracerVisualSettings TracerSettings;
	TracerSettings.TracerFrequency = 3; // 每3发一发曳光
	TestTrue(TEXT("第 0 发触发曳光"), UCCB_FeelSolver::ShouldTriggerTracer(0, TracerSettings));
	TestFalse(TEXT("第 1 发不触发曳光"), UCCB_FeelSolver::ShouldTriggerTracer(1, TracerSettings));
	TestFalse(TEXT("第 2 发不触发曳光"), UCCB_FeelSolver::ShouldTriggerTracer(2, TracerSettings));
	TestTrue(TEXT("第 3 发触发曳光"), UCCB_FeelSolver::ShouldTriggerTracer(3, TracerSettings));

	// 2. 命中停顿 R19 铁律硬上限 (≤ 0.08s)
	FCCB_HitStopSettings HitStop;
	HitStop.bEnableHitStop = true;
	HitStop.DurationSeconds = 0.20f; // 故意超出
	const float ClampedDuration = UCCB_FeelSolver::GetClampedHitStopDuration(HitStop);
	TestEqual(TEXT("命中停顿硬钳制至 0.08 秒"), ClampedDuration, 0.08f);

	// 3. 表现角色过滤 (专用服务器跳过表现)
	TestFalse(TEXT("专用服务器完全跳过表现事件"), UCCB_FeelSolver::ShouldRenderPresentation(ECCB_PresentationRole::DedicatedServer, false));
	TestTrue(TEXT("本地主控允许渲染第一人称表现"), UCCB_FeelSolver::ShouldRenderPresentation(ECCB_PresentationRole::Owner, true));
	TestFalse(TEXT("远端代理禁止渲染第一人称表现"), UCCB_FeelSolver::ShouldRenderPresentation(ECCB_PresentationRole::Remote, true));

	// 4. 视口模型偏移计算
	const FCCB_ViewModelOffsets Offsets = UCCB_FeelSolver::ComputeViewModelOffsets(
		300.0f,
		1.0f,
		0.5f,
		0.0f,
		FVector(10.0f, 2.0f, 5.0f),
		Profile);
	TestTrue(TEXT("生成有效的视口位移偏移"), !Offsets.LocationOffset.IsNearlyZero());

	return true;
}

/**
 * 测试 16: 压制近失与瞄准辅助解算 (WP6.2 & WP6.3)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_SuppressionAndAimAssistTest,
	"CoreCombat.Phase6.SuppressionAndAimAssist",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SuppressionAndAimAssistTest::RunTest(const FString& Parameters)
{
	// 1. 近失压制空间几何
	const FCCB_SuppressionConfig SuppConfig = UCCB_SuppressionSolver::MakeDefaultSuppressionConfig();
	const FVector TargetHead(0.0, 50.0, 160.0);
	const FVector BulletStart(-500.0, 0.0, 160.0);
	const FVector BulletEnd(500.0, 0.0, 160.0);

	FCCB_SuppressionEvent SuppEvent;
	const bool bNearMiss = UCCB_SuppressionSolver::CheckNearMiss(TargetHead, BulletStart, BulletEnd, SuppConfig, SuppEvent);
	TestTrue(TEXT("弹道掠过 50cm 触发近失压制"), bNearMiss);
	TestTrue(TEXT("压制强度归一化在 0~1 之间"), SuppEvent.CalculatedIntensity > 0.0f && SuppEvent.CalculatedIntensity <= 1.0f);

	// 2. 超出近失半径
	const FVector FarTarget(0.0, 300.0, 160.0);
	const bool bFarMiss = UCCB_SuppressionSolver::CheckNearMiss(FarTarget, BulletStart, BulletEnd, SuppConfig, SuppEvent);
	TestFalse(TEXT("超出 150cm 近失半径不触发压制"), bFarMiss);

	// 3. 手柄死区切除与响应曲线
	const FCCB_InputFeelSettings InputSettings = UCCB_AimAssistSolver::MakeDefaultInputFeelSettings();
	const FVector2D DeadzoneInput = UCCB_AimAssistSolver::ApplyDeadzoneAndCurve(FVector2D(0.05f, 0.0f), InputSettings);
	TestEqual(TEXT("摇杆微小输入被内死区切除"), DeadzoneInput.Size(), 0.0);

	const FVector2D FullInput = UCCB_AimAssistSolver::ApplyDeadzoneAndCurve(FVector2D(1.0f, 0.0f), InputSettings);
	TestEqual(TEXT("推满摇杆输出满量程 1.0"), FullInput.Size(), 1.0);

	// 4. 瞄准辅助摩擦减速
	FCCB_AimAssistParams AssistParams = UCCB_AimAssistSolver::MakeDefaultAimAssistParams();
	TArray<FCCB_AimAssistCandidate> Candidates;
	FCCB_AimAssistCandidate Cand;
	Cand.ScreenPosition = FVector2D(0.05f, 0.0f); // 接近准星中心
	Cand.bIsOccluded = false;
	Candidates.Add(Cand);

	const FVector2D RawLookInput(10.0f, 0.0f);
	const FVector2D AdjustedInput = UCCB_AimAssistSolver::ComputeAimAssistDelta(RawLookInput, Candidates, AssistParams, false);
	TestTrue(TEXT("准星接近目标时转向速率减速摩擦"), AdjustedInput.X < RawLookInput.X);

	return true;
}

/**
 * 测试 17: 性能预算、网络回绕与输入加固 (WP6.4, WP6.5, WP6.6, WP6.7, WP6.8)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_HardeningAndIntegrityTest,
	"CoreCombat.Phase6.HardeningAndIntegrity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_HardeningAndIntegrityTest::RunTest(const FString& Parameters)
{
	// 1. 性能预算规则 (R23)
	FCCB_PerformanceSnapshot Snapshot;
	Snapshot.LagCompensationMs = 0.15f;
	Snapshot.FireControllerMs = 0.20f;
	Snapshot.PresentationMs = 0.10f;
	Snapshot.SteadyStateAllocationsPerShot = 0;
	FString Reason;
	TestTrue(TEXT("合规耗时通过性能预算"), UCCB_PerformanceBudget::ValidatePerformanceBudget(Snapshot, Reason));

	Snapshot.SteadyStateAllocationsPerShot = 1;
	TestFalse(TEXT("稳态开火存在内存分配被预算拒绝"), UCCB_PerformanceBudget::ValidatePerformanceBudget(Snapshot, Reason));

	// 2. 网络回绕鲁棒性 (WP6.5)
	// 序列号回绕: 0xFFFF 进位到 0x0002 依然是更新的序号
	TestTrue(TEXT("16位序列号 0xFFFF -> 0x0002 回绕判定最新"), UCCB_NetworkHardeningSolver::IsSequenceNewerU16(2, 65535));
	TestFalse(TEXT("旧序号被正确判定为落后"), UCCB_NetworkHardeningSolver::IsSequenceNewerU16(65535, 2));

	// 32位毫秒时钟跨边界回绕 (DATA-18: 返回有符号 int32 支持前后双向差值)
	const int32 DeltaMs = UCCB_NetworkHardeningSolver::ComputeClockDeltaU32(100, 0xFFFFFFFFu);
	TestEqual(TEXT("32位毫秒时钟正向回绕计算正确"), DeltaMs, 101);
	const int32 NegDeltaMs = UCCB_NetworkHardeningSolver::ComputeClockDeltaU32(0xFFFFFFFFu, 100);
	TestEqual(TEXT("32位毫秒时钟负向回绕计算正确"), NegDeltaMs, -101);

	// 3. 向量输入消毒 (R22: NaN/Inf 过滤)
	const FVector NanVector(FMath::Sqrt(-1.0f), 0.0, 0.0);
	const FVector Sanitized = UCCB_SecurityHardening::SanitizeVector(NanVector, FVector::ZeroVector);
	TestEqual(TEXT("NaN 向量被消毒置为零向量"), Sanitized, FVector::ZeroVector);

	// 4. 批次硬上限
	TestFalse(TEXT("超过 32 发批次被硬上限拦截"), UCCB_SecurityHardening::ValidateBatchSize(64, 32));
	TestTrue(TEXT("合法 12 发散弹批次被允许"), UCCB_SecurityHardening::ValidateBatchSize(12, 32));

	// 5. 协议版本握手 (WP6.7 / DATA-08)
	FString HandshakeReject;
	TestTrue(TEXT("相同主版本号且客户端副版本 <= 服务端副版本握手成功"), UCCB_VersionManager::ValidateProtocolHandshake(0x00060001u, 0x00060002u, HandshakeReject));
	TestFalse(TEXT("不同主版本号握手拒绝"), UCCB_VersionManager::ValidateProtocolHandshake(0x00050001u, 0x00060001u, HandshakeReject));
	TestFalse(TEXT("Major == 0 非法版本拒绝"), UCCB_VersionManager::ValidateProtocolHandshake(0x00000001u, 0x00000001u, HandshakeReject));
	TestFalse(TEXT("客户端副版本高于服务端握手拒绝"), UCCB_VersionManager::ValidateProtocolHandshake(0x00060003u, 0x00060002u, HandshakeReject));

	// 6. 战斗遥测输出 (WP6.8)
	FCCB_MatchTelemetryRecord Record;
	Record.WeaponId = TEXT("Carbine_Alpha");
	Record.TotalShotsFired = 100;
	Record.TotalHitsConfirmed = 45;
	Record.Kills = 3;
	const FString JsonLine = UCCB_TelemetryExporter::FormatRecordToJsonLine(Record);
	TestTrue(TEXT("遥测包含武器 ID"), JsonLine.Contains(TEXT("Carbine_Alpha")));
	TestTrue(TEXT("遥测命中率格式化正确"), JsonLine.Contains(TEXT("0.4500")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
