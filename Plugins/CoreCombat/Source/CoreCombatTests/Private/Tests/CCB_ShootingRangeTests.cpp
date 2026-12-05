// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Sandbox/CCB_ShootingTargetActor.h"
#include "Sandbox/CCB_ShootingRangeManager.h"
#include "Solvers/CCB_SimulationLibrary.h"
#include "Stubs/CCB_ScopedTestWorld.h"
#include "Subsystems/CCB_RulesetSubsystem.h"
#include "Types/CCB_Tags.h"

/**
 * 1. 靶标运动模式与重置测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_TargetMovementTest, "CoreCombat.ShootingRange.TargetMovement", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TargetMovementTest::RunTest(const FString& Parameters)
{
	FCCB_ScopedTestWorld TestWorld;
	TestNotNull(TEXT("World must be valid"), TestWorld.Get());
	if (!TestWorld) return false;

	FActorSpawnParameters SpawnParams;
	ACCB_ShootingTargetActor* Target = TestWorld->SpawnActor<ACCB_ShootingTargetActor>(FVector(100.0f, 200.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Target actor must be spawned"), Target);
	if (!Target) return false;
	Target->SetInitialSpawnLocation(FVector(100.0f, 200.0f, 0.0f));

	// 1.1 静止模式
	const FVector PosStatic = Target->EvaluatePositionAtTime(1.0);
	TestEqual(TEXT("Static target remains at initial location"), PosStatic, FVector(100.0f, 200.0f, 0.0f));

	// 1.2 匀速线性移动 (Speed=200, Distance=300, Y轴)
	FCCB_TargetMovementConfig LinearConfig;
	LinearConfig.Mode = ECCB_TargetMovementMode::Linear;
	LinearConfig.Speed = 200.0f;
	LinearConfig.Distance = 300.0f;
	LinearConfig.AxisDirection = FVector(0.0f, 1.0f, 0.0f);
	Target->SetMovementConfig(LinearConfig);

	// t=1.0s: 向正方向移动 200cm -> Y = 200 + 200 = 400
	const FVector PosLinear1 = Target->EvaluatePositionAtTime(1.0);
	TestNearlyEqual(TEXT("Linear moved 200cm along Y at t=1.0s"), static_cast<float>(PosLinear1.Y), 400.0f, 1e-3f);

	// t=2.0s: 在 t=1.5s 达到 300cm 边界后折返 100cm -> Y = 200 + 200 = 400
	const FVector PosLinear2 = Target->EvaluatePositionAtTime(2.0);
	TestNearlyEqual(TEXT("Linear bounced at limit at t=2.0s"), static_cast<float>(PosLinear2.Y), 400.0f, 1e-3f);

	// 验证 UpdateMovement 按累计时间步进而非卡在单帧 DeltaSeconds
	Target->UpdateMovement(0.5f);
	TestNearlyEqual(TEXT("UpdateMovement 1st 0.5s moves +100cm"), static_cast<float>(Target->GetActorLocation().Y), 300.0f, 1e-2f);
	Target->UpdateMovement(0.5f);
	TestNearlyEqual(TEXT("UpdateMovement 2nd 0.5s accumulates to +200cm"), static_cast<float>(Target->GetActorLocation().Y), 400.0f, 1e-2f);

	// 1.3 蹲起跳跃模式
	FCCB_TargetMovementConfig CJConfig;
	CJConfig.Mode = ECCB_TargetMovementMode::CrouchJump;
	CJConfig.CycleDuration = 1.0f;
	Target->SetMovementConfig(CJConfig);
	Target->ResetTarget();

	const FVector PosCrouch = Target->EvaluatePositionAtTime(0.2);
	TestTrue(TEXT("Z offset should be negative during crouch phase"), PosCrouch.Z < 0.0f);

	const FVector PosJump = Target->EvaluatePositionAtTime(0.7);
	TestTrue(TEXT("Z offset should be positive during jump phase"), PosJump.Z > 0.0f);

	// 1.4 重置
	Target->ResetTarget();
	TestEqual(TEXT("Target resets to initial position"), Target->GetActorLocation(), FVector(100.0f, 200.0f, 0.0f));

	return true;
}

/**
 * 2. 靶标护甲与受击扣血反馈测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_TargetHitDamageTest, "CoreCombat.ShootingRange.HitAndDamageFeedback", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TargetHitDamageTest::RunTest(const FString& Parameters)
{
	FCCB_ScopedTestWorld TestWorld;
	TestNotNull(TEXT("World must be valid"), TestWorld.Get());
	if (!TestWorld) return false;

	ACCB_ShootingTargetActor* Target = TestWorld->SpawnActor<ACCB_ShootingTargetActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	TestNotNull(TEXT("Target actor must be spawned"), Target);
	if (!Target) return false;

	// 设置 100 生命，50 护甲，50% 吸收率
	Target->SetVitals(100.0f, 50.0f, 0.5f);
	TestEqual(TEXT("Initial Health"), Target->CurrentHealth, 100.0f);
	TestEqual(TEXT("Initial Armor"), Target->CurrentArmor, 50.0f);

	const FGameplayTag ChestTag = CCB_CoreTags::Zone_Chest.GetTag();
	TestTrue(TEXT("Native Zone_Chest tag is valid"), ChestTag.IsValid());

	// 受击 40 伤害：护甲吸收 40 * 0.5 = 20，肉身扣 40 - 20 = 20
	const float Dealt = Target->ApplyHit(40.0f, ChestTag, false);
	TestEqual(TEXT("Damage dealt is 40"), Dealt, 40.0f);
	TestEqual(TEXT("Armor reduced to 30"), Target->CurrentArmor, 30.0f);
	TestEqual(TEXT("Health reduced to 80"), Target->CurrentHealth, 80.0f);
	TestFalse(TEXT("Target should not be dead"), Target->bIsDead);

	// 再受击 100 伤害：护甲剩 30 (全部消耗)，肉身扣 100 - 30 = 70 -> Health 剩 10
	Target->ApplyHit(100.0f, ChestTag, false);
	TestEqual(TEXT("Armor completely depleted"), Target->CurrentArmor, 0.0f);
	TestEqual(TEXT("Health reduced to 10"), Target->CurrentHealth, 10.0f);
	TestFalse(TEXT("Target still alive with 10 HP"), Target->bIsDead);

	// 致死一击 20 伤害 -> 死亡
	Target->ApplyHit(20.0f, ChestTag, false);
	TestEqual(TEXT("Health clamped at 0"), Target->CurrentHealth, 0.0f);
	TestTrue(TEXT("Target is dead"), Target->bIsDead);

	// 死亡后进一步受击无效
	const float Overkill = Target->ApplyHit(50.0f, ChestTag, false);
	TestEqual(TEXT("Hit on dead target returns 0"), Overkill, 0.0f);

	// 重置恢复满血满甲
	Target->ResetTarget();
	TestEqual(TEXT("Restored Max Health"), Target->CurrentHealth, 100.0f);
	TestEqual(TEXT("Restored Max Armor"), Target->CurrentArmor, 50.0f);
	TestFalse(TEXT("Target resurrected"), Target->bIsDead);

	return true;
}

/**
 * 3. 统计追踪器与秒表 TTK 测试 (含一击必杀无 1000x DPS 尖峰验证)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_RangeStopwatchTTKTest, "CoreCombat.ShootingRange.StopwatchTTKAndDPS", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RangeStopwatchTTKTest::RunTest(const FString& Parameters)
{
	FCCB_RangeStatsTracker Tracker;
	const FGameplayTag BodyTag = CCB_CoreTags::Zone_Chest.GetTag();
	const FGameplayTag HeadTag = CCB_CoreTags::Zone_Head.GetTag();
	TestTrue(TEXT("Native Zone_Chest tag is valid"), BodyTag.IsValid());
	TestTrue(TEXT("Native Zone_Head tag is valid"), HeadTag.IsValid());

	// 3.1 一枪击杀验证：首枪 120 伤害致死时 DPS 不应因除 0.001 虚高至 120,000
	Tracker.RecordShotFired();
	Tracker.RecordHit(120.0f, HeadTag, true, true, 1.0f);
	const FCCB_RangeSessionStats OneShotStats = Tracker.GetStats(1.0f);
	TestTrue(TEXT("One-shot kill marks target killed"), OneShotStats.bTargetKilled);
	TestNearlyEqual(TEXT("One-shot kill TTK is 0.0s"), OneShotStats.StopwatchTTK, 0.0f, 1e-4f);
	TestNearlyEqual(TEXT("One-shot kill DPS equals TotalDamageDealt (no 1000x spike)"), OneShotStats.DPS, 120.0f, 1e-2f);
	Tracker.Reset();

	// 3.2 记录 5 次射击，其中 3 次命中（第 1 发 0.0s, 第 2 发 0.1s, 第 3 发 0.2s 致命）
	Tracker.RecordShotFired();
	Tracker.RecordHit(35.0f, BodyTag, false, false, 0.0f); // 命中 1 (T=0.0s)

	Tracker.RecordShotFired(); // 脱靶

	Tracker.RecordShotFired();
	Tracker.RecordHit(35.0f, BodyTag, false, false, 0.1f); // 命中 2 (T=0.1s)

	Tracker.RecordShotFired(); // 脱靶

	Tracker.RecordShotFired();
	Tracker.RecordHit(70.0f, HeadTag, true, true, 0.2f);   // 命中 3 爆头致死 (T=0.2s)

	const FCCB_RangeSessionStats Stats = Tracker.GetStats(0.2f);
	TestEqual(TEXT("Total shots fired"), Stats.TotalShotsFired, 5);
	TestEqual(TEXT("Total hits"), Stats.TotalHits, 3);
	TestEqual(TEXT("Headshot hits"), Stats.HeadshotHits, 1);
	TestEqual(TEXT("Hit rate 3/5"), Stats.HitRate, 0.6f);
	TestEqual(TEXT("Total damage"), Stats.TotalDamageDealt, 140.0f);
	TestTrue(TEXT("Target killed flag"), Stats.bTargetKilled);
	TestEqual(TEXT("First hit timestamp"), Stats.FirstHitTime, 0.0f);
	TestEqual(TEXT("Kill timestamp"), Stats.KillTime, 0.2f);
	TestEqual(TEXT("Stopwatch TTK is 0.2s"), Stats.StopwatchTTK, 0.2f);

	return true;
}

/**
 * 4. 控制面板与脚本驱动测试 (含重复注册幂等性与 RulesetSubsystem 联动)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_RangeControlScriptingTest, "CoreCombat.ShootingRange.ControlAndScripting", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RangeControlScriptingTest::RunTest(const FString& Parameters)
{
	FCCB_ScopedTestWorld TestWorld;
	TestNotNull(TEXT("World must be valid"), TestWorld.Get());
	if (!TestWorld) return false;

	ACCB_ShootingRangeManager* RangeMgr = TestWorld->SpawnActor<ACCB_ShootingRangeManager>();
	ACCB_ShootingTargetActor* Target = TestWorld->SpawnActor<ACCB_ShootingTargetActor>();
	TestNotNull(TEXT("RangeMgr valid"), RangeMgr);
	TestNotNull(TEXT("Target valid"), Target);
	if (!RangeMgr || !Target) return false;

	// 重复注册同一靶标必须幂等且不触发 AddDynamic ensure
	RangeMgr->RegisterTarget(Target);
	RangeMgr->RegisterTarget(Target);
	TestEqual(TEXT("Target registered uniquely in manager"), RangeMgr->RegisteredTargets.Num(), 1);

	// 切换控制面板
	RangeMgr->SetActiveWeapon(TEXT("Sniper_Heavy"), TEXT("CCB.Archetype.Sniper"));
	TestEqual(TEXT("Weapon ID updated"), RangeMgr->CurrentWeaponId, FName(TEXT("Sniper_Heavy")));

	TArray<FName> Mods = { TEXT("Optic_8x"), TEXT("Muzzle_Compensator") };
	RangeMgr->SetActiveAttachments(Mods);
	TestEqual(TEXT("Attachments updated"), RangeMgr->CurrentAttachmentTags.Num(), 2);

	RangeMgr->SetActiveFireMode(1);
	TestEqual(TEXT("Fire mode updated"), RangeMgr->CurrentFireMode, static_cast<uint8>(1));

	RangeMgr->SetPvPRuleset(true);
	TestTrue(TEXT("PvP ruleset enabled"), RangeMgr->bPvPRuleset);
	if (UCCB_RulesetSubsystem* RulesetSub = UCCB_RulesetSubsystem::Get(RangeMgr))
	{
		TestTrue(TEXT("RulesetSubsystem wired to PvP setting"), RulesetSub->GetActiveRuleset()->bEnablePvP);
	}

	RangeMgr->SetNetworkSimulation(true, 100.0f, 2.5f);
	TestTrue(TEXT("Net sim active"), RangeMgr->bNetworkSimulationEnabled);
	TestEqual(TEXT("Net latency 100ms"), RangeMgr->NetworkLatencyMs, 100.0f);
	RangeMgr->SetNetworkSimulation(false, 0.0f, 0.0f);

	// 重置射击场
	RangeMgr->ResetRange();
	const FCCB_RangeSessionStats ClearedStats = RangeMgr->GetCurrentStats();
	TestEqual(TEXT("Total shots cleared"), ClearedStats.TotalShotsFired, 0);
	TestEqual(TEXT("Target health reset"), Target->CurrentHealth, Target->MaxHealth);

	return true;
}

/**
 * 5. Gate-3 终验关键项：实测秒表 TTK 与 WP3.0 理论 TTK 跨库对账 (无双重记账回归验证)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_RangeTTKCrossValidationTest, "CoreCombat.ShootingRange.TTKCrossValidation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RangeTTKCrossValidationTest::RunTest(const FString& Parameters)
{
	FCCB_ScopedTestWorld TestWorld;
	TestNotNull(TEXT("World must be valid"), TestWorld.Get());
	if (!TestWorld) return false;

	ACCB_ShootingRangeManager* RangeMgr = TestWorld->SpawnActor<ACCB_ShootingRangeManager>();
	ACCB_ShootingTargetActor* Target = TestWorld->SpawnActor<ACCB_ShootingTargetActor>();
	if (!RangeMgr || !Target) return false;

	RangeMgr->RegisterTarget(Target);
	Target->SetVitals(100.0f, 0.0f, 0.0f); // 100 HP, 无甲

	// 武器配置：RPM 600 (发射间隔 0.1s), 单发伤害 30
	const float RPM = 600.0f;
	const float DamagePerShot = 30.0f;
	const float ShotInterval = 60.0f / RPM;

	// 1. 理论 TTK 计算（WP3.0 Sim_TTK 模型）：
	// 击杀需 4 发 (30 * 4 = 120 >= 100)，所需时间 = (4 - 1) * 0.1s = 0.3s
	FCCB_TTKWeaponStats WeaponStats;
	WeaponStats.BaseDamage = DamagePerShot;
	WeaponStats.RoundsPerMinute = RPM;
	WeaponStats.PelletsPerShot = 1;
	WeaponStats.MagazineCapacity = 30;
	WeaponStats.ReloadTimeSeconds = 2.0f;

	FCCB_TargetScenario Scenario;
	Scenario.Health = 100.0f;
	Scenario.Armor = 0.0f;
	Scenario.HeadRatio = 0.0f;
	Scenario.TorsoRatio = 1.0f;
	Scenario.LimbsRatio = 0.0f;

	const FCCB_SimTTKResult TheoreticalResult = UCCB_SimulationLibrary::Sim_TTK(WeaponStats, Scenario, 10.0f, 0.0f, 0.0f, 0.0f, 100, 1337);
	TestNearlyEqual(TEXT("Theoretical TTK is 0.30s"), TheoreticalResult.TheoreticalTTK, 0.30f, 1e-3f);

	// 2. 射击场实测驱动射击：
	const FGameplayTag ChestTag = CCB_CoreTags::Zone_Chest.GetTag();
	TestTrue(TEXT("Native Zone_Chest tag is valid"), ChestTag.IsValid());
	const FCCB_RangeSessionStats MeasuredStats = RangeMgr->SimulateShotSequence(Target, 10, RPM, DamagePerShot, 1.0f, ChestTag, false, 0.0f);

	// 3. 对账验证：必须严格记录 4 发 4 中 (无双重记账)，且秒表 TTK == 0.30s
	TestTrue(TEXT("Target must be killed in range session"), MeasuredStats.bTargetKilled);
	TestEqual(TEXT("Exactly 4 shots fired"), MeasuredStats.TotalShotsFired, 4);
	TestEqual(TEXT("Exactly 4 hits recorded (no double counting)"), MeasuredStats.TotalHits, 4);
	TestNearlyEqual(TEXT("HitRate is 1.0 (not 2.0)"), MeasuredStats.HitRate, 1.0f, 1e-4f);
	TestNearlyEqual(TEXT("Total damage dealt is 120.0"), MeasuredStats.TotalDamageDealt, 120.0f, 1e-2f);
	TestNearlyEqual(TEXT("Measured stopwatch TTK exactly matches theoretical sequence"), MeasuredStats.StopwatchTTK, 0.30f, 1e-3f);

	const float TTKDifference = FMath::Abs(MeasuredStats.StopwatchTTK - TheoreticalResult.TheoreticalTTK);
	TestTrue(TEXT("Gate-3: Stopwatch TTK diff <= 1 shot interval"), TTKDifference <= ShotInterval + 1e-4f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
