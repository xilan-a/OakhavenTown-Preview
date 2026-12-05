// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/CCB_CombatComponent.h"
#include "Camera/CCB_ViewKick.h"
#include "Components/Submodules/CCB_AimStance.h"
#include "Components/Submodules/CCB_ActionStateMachine.h"
#include "Types/CCB_ActionTypes.h"
#include "Components/Submodules/CCB_FireController.h"
#include "Components/Submodules/CCB_PredictionLedger.h"
#include "GameplayTagContainer.h"

/**
 * 1. FCCB_ViewKick 单元测试：后坐衰减、压枪扣除与 GunKick 震颤
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StranglerViewKickTest, "CoreCombat.Strangler.ViewKick",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StranglerViewKickTest::RunTest(const FString& Parameters)
{
	FCCB_ViewKick KickModule;
	KickModule.ApplyLocalViewRecoil(4.0f, 2.0f, true, 0.1f, 10.0f, 20.0f, 1.0f);
	TestEqual(TEXT("Initial pitch recoil must match"), KickModule.GetLocalRecoilPitchRemaining(), 4.0f);
	TestEqual(TEXT("Initial yaw recoil must match"), KickModule.GetLocalRecoilYawRemaining(), 2.0f);

	// 玩家手动下压（反冲 -1.5 度），应当扣除后坐剩余量
	KickModule.AccumulateUserCounterRecoil(-1.5f, 0.0f);
	TestNearlyEqual(TEXT("Pitch recoil should decrease after counter-pull"), KickModule.GetLocalRecoilPitchRemaining(), 2.5f, 1e-4f);

	// GunKick 弹簧模拟
	KickModule.ApplyLocalGunKick(1.0f, 0.5f);
	KickModule.Tick(0.016f);
	FVector Translation;
	FRotator Rotation;
	KickModule.GetGunKickTransform(Translation, Rotation);
	TestTrue(TEXT("GunKick spring should generate non-zero translation"), !Translation.IsNearlyZero());

	return true;
}

/**
 * 2. FCCB_AimStance 单元测试：开镜连续插值、冲刺倒计时与端口 F 移动档案
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StranglerAimStanceTest, "CoreCombat.Strangler.AimStance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StranglerAimStanceTest::RunTest(const FString& Parameters)
{
	FCCB_AimStance Stance;
	TestFalse(TEXT("Initially not aiming"), Stance.IsAiming());
	TestEqual(TEXT("Initial AimAlpha is 0"), Stance.GetAimAlpha(), 0.0f);

	Stance.SetAiming(true);
	TestTrue(TEXT("Aiming state true"), Stance.IsAiming());

	// 步进过渡
	Stance.Tick(0.1f, 5.0f); // 0.1s * 5.0 = 0.5
	TestNearlyEqual(TEXT("AimAlpha should interpolate towards 1.0"), Stance.GetAimAlpha(), 0.5f, 1e-4f);
	Stance.Tick(0.2f, 5.0f);
	TestEqual(TEXT("AimAlpha reaches 1.0"), Stance.GetAimAlpha(), 1.0f);

	// 冲刺与开火延迟
	Stance.SetOwnerSprinting(true, 0.25f);
	TestTrue(TEXT("Owner is sprinting"), Stance.IsOwnerSprinting());
	TestEqual(TEXT("While sprinting delay is 0"), Stance.GetRemainingSprintToFireDelaySeconds(), 0.0f);

	Stance.SetOwnerSprinting(false, 0.25f);
	TestEqual(TEXT("Sprint to fire delay initialized on sprint exit"), Stance.GetRemainingSprintToFireDelaySeconds(), 0.25f);
	Stance.Tick(0.15f);
	TestNearlyEqual(TEXT("Sprint to fire delay decreases"), Stance.GetRemainingSprintToFireDelaySeconds(), 0.10f, 1e-4f);

	// 端口 F 档案解算
	FCCB_MovementCombatProfile Profile = Stance.ComputeMovementProfile(0.15f, false);
	TestFalse(TEXT("Full ADS restricts sprint"), Profile.bAllowSprint);

	return true;
}

/**
 * 3. FCCB_ActionStateMachine 单元测试：换弹时序、提交点触发与早开火
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StranglerActionStateMachineTest, "CoreCombat.Strangler.ActionStateMachine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StranglerActionStateMachineTest::RunTest(const FString& Parameters)
{
	FCCB_ActionStateMachine StateMachine;
	TestEqual(TEXT("Initial state idle"), StateMachine.GetCurrentState(), ECCB_ActionState::Idle);
	TestTrue(TEXT("Can fire now when idle"), StateMachine.CanFireNow(0.0));

	FCCB_ActionTimingProfile ReloadTiming;
	ReloadTiming.TotalDurationSeconds = 2.0f;
	ReloadTiming.CommitPointSeconds = 1.2f;
	ReloadTiming.CancelWindowEndSeconds = 0.8f;
	ReloadTiming.CanFireEarlySeconds = 1.8f;

	const bool bStarted = StateMachine.RequestAction(ECCB_ActionState::ReloadingTactical, ReloadTiming, 0.0);
	TestTrue(TEXT("Reload action accepted"), bStarted);
	TestEqual(TEXT("State is ReloadingTactical"), StateMachine.GetCurrentState(), ECCB_ActionState::ReloadingTactical);
	TestFalse(TEXT("Cannot fire early at 0.0s"), StateMachine.CanFireNow(0.0));

	bool bCommitted = false;
	bool bFinished = false;
	StateMachine.Tick(1.0, bCommitted, bFinished);
	TestFalse(TEXT("Not committed at 1.0s"), bCommitted);
	TestFalse(TEXT("Not finished at 1.0s"), bFinished);

	StateMachine.Tick(1.3, bCommitted, bFinished);
	TestTrue(TEXT("Committed at 1.3s"), bCommitted);
	TestTrue(TEXT("IsPastCommitPoint returns true"), StateMachine.IsPastCommitPoint());

	TestTrue(TEXT("Can fire early at 1.85s"), StateMachine.CanFireNow(1.85));

	StateMachine.Tick(2.0, bCommitted, bFinished);
	TestTrue(TEXT("Finished at 2.0s"), bFinished);
	TestEqual(TEXT("State back to Idle"), StateMachine.GetCurrentState(), ECCB_ActionState::Idle);

	return true;
}

/**
 * 4. FCCB_FireController 单元测试：会话管理、节奏推进与抗抖动
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StranglerFireControllerTest, "CoreCombat.Strangler.FireController",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StranglerFireControllerTest::RunTest(const FString& Parameters)
{
	FCCB_FireController FireCtrl;
	TestEqual(TEXT("Initial SessionId is 0"), FireCtrl.GetFireSessionId(), 0u);
	uint32 S1 = FireCtrl.BeginNewFireSession();
	uint32 S2 = FireCtrl.BeginNewFireSession();
	TestEqual(TEXT("SessionId increments"), S2, S1 + 1);

	// AdvanceCadenceDeadline 纯函数测试
	const double Interval = 0.1; // 10 rounds/sec
	double Deadline = 1.0;
	// 正常下一发
	Deadline = FCCB_FireController::AdvanceCadenceDeadline(Deadline, Interval, 1.05);
	TestNearlyEqual(TEXT("Next deadline on track"), Deadline, 1.1, 1e-6);

	// 发生卡顿/丢帧（当前时间跳跃到 1.55s，落后多个间隔），必须跳过积压射击防爆弹
	Deadline = FCCB_FireController::AdvanceCadenceDeadline(Deadline, Interval, 1.55);
	TestTrue(TEXT("Deadline jumped ahead of current time"), Deadline > 1.55);

	return true;
}

/**
 * 5. FCCB_PredictionLedger 单元测试：预测射击条目、Ack 对账出队与回滚
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StranglerPredictionLedgerTest, "CoreCombat.Strangler.PredictionLedger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StranglerPredictionLedgerTest::RunTest(const FString& Parameters)
{
	FCCB_PredictionLedger Ledger;
	uint32 Seq1 = Ledger.AllocateNextSequence();
	uint32 Seq2 = Ledger.AllocateNextSequence();
	uint32 Seq3 = Ledger.AllocateNextSequence();
	TestEqual(TEXT("Sequence allocates incrementally"), Seq3, 3u);

	Ledger.RecordPredictedShot(Seq1, 0.1f, 1);
	Ledger.RecordPredictedShot(Seq2, 0.2f, 1);
	Ledger.RecordPredictedShot(Seq3, 0.3f, 1);
	TestEqual(TEXT("3 pending entries recorded"), Ledger.GetPendingCount(), 3);

	// 服务端确认到 Seq2，Seq1 和 Seq2 出队
	Ledger.AcknowledgeSequence(Seq2);
	TestEqual(TEXT("Pending count drops to 1"), Ledger.GetPendingCount(), 1);

	// 服务端拒判 Seq3，回滚弹药并清空
	int32 RecoveredAmmo = Ledger.RollbackRejectedShot(Seq3);
	TestEqual(TEXT("Recovered 1 ammo on rollback"), RecoveredAmmo, 1);
	TestEqual(TEXT("Pending count is now 0"), Ledger.GetPendingCount(), 0);

	return true;
}

/**
 * 6. 绞杀者集成测试：验证 UCCB_CombatComponent 组合子模块与接口兼容性
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_StranglerCombatComponentIntegrationTest, "CoreCombat.Strangler.CombatComponentIntegration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_StranglerCombatComponentIntegrationTest::RunTest(const FString& Parameters)
{
	UCCB_CombatComponent* Comp = NewObject<UCCB_CombatComponent>();
	TestNotNull(TEXT("CombatComponent must be valid"), Comp);

	// 子模块访问器非空引用检查
	FCCB_ViewKick& Kick = Comp->GetViewKickSubmodule();
	FCCB_AimStance& Stance = Comp->GetAimStanceSubmodule();
	FCCB_ActionStateMachine& ActionSM = Comp->GetActionStateMachine();
	TestTrue(TEXT("Action state machine starts idle"), ActionSM.IsIdle());
	FCCB_FireController& FireCtrl = Comp->GetFireControllerSubmodule();
	FCCB_PredictionLedger& Ledger = Comp->GetPredictionLedgerSubmodule();

	// 验证 AdvanceCadenceDeadline 委托
	const double NextTime = UCCB_CombatComponent::AdvanceCadenceDeadline(1.0, 0.1, 1.05);
	TestNearlyEqual(TEXT("AdvanceCadenceDeadline via component must match"), NextTime, 1.1, 1e-6);

	// 验证冲刺状态同步
	Comp->SetOwnerSprinting(true);
	TestTrue(TEXT("Stance submodule received sprinting true"), Stance.IsOwnerSprinting());
	Comp->SetOwnerSprinting(false);
	TestFalse(TEXT("Stance submodule received sprinting false"), Stance.IsOwnerSprinting());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
