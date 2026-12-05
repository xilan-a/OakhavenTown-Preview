// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Ports/CCB_MovementPort.h"
#include "Stubs/CCB_StubKinematicMovement.h"
#include "Types/CCB_Tags.h"

/**
 * 1. 移动档案纯函数解算确定性测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_MovementProfileComputationTest, "CoreCombat.MovementContract.ProfileComputation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_MovementProfileComputationTest::RunTest(const FString& Parameters)
{
	// 1.1 腰射、非开火状态
	const FCCB_MovementCombatProfile HipProfile = FCCB_MovementPortLibrary::ComputeMovementProfile(0.1f, 0.0f, false, true);
	TestNearlyEqual(TEXT("Hipfire speed mult should match penalty"), HipProfile.HipfireSpeedMult, 0.9f, 1e-4f);
	TestTrue(TEXT("Hipfire allows sprint"), HipProfile.bAllowSprint);
	TestTrue(TEXT("Hipfire allows slide"), HipProfile.bAllowSlide);

	// 1.2 开火状态：必须撤销冲刺与滑行许可
	const FCCB_MovementCombatProfile FiringProfile = FCCB_MovementPortLibrary::ComputeMovementProfile(0.1f, 0.0f, true, true);
	TestFalse(TEXT("Firing must revoke sprint allowance"), FiringProfile.bAllowSprint);
	TestFalse(TEXT("Firing must revoke slide allowance"), FiringProfile.bAllowSlide);

	// 1.3 开镜 (ADS) 状态：移动速度与转向速率受限
	const FCCB_MovementCombatProfile AdsProfile = FCCB_MovementPortLibrary::ComputeMovementProfile(0.1f, 1.0f, false, false);
	TestTrue(TEXT("ADS speed must be lower than hipfire"), AdsProfile.AdsSpeedMult < AdsProfile.HipfireSpeedMult);
	TestFalse(TEXT("Full ADS does not allow sprint"), AdsProfile.bAllowSprint);
	TestTrue(TEXT("Turn rate mult is constrained in ADS"), AdsProfile.TurnRateMult <= 0.65f);

	return true;
}

/**
 * 2. 运动学桩事实获取与历史时刻插值测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_MovementStubHistoryTest, "CoreCombat.MovementContract.StubFactsHistoryInterpolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_MovementStubHistoryTest::RunTest(const FString& Parameters)
{
	UCCB_StubKinematicMovement* Stub = NewObject<UCCB_StubKinematicMovement>();

	// 模拟 4 个仿真帧 (每帧 10ms，速度从 100 递增到 400)
	Stub->AdvanceSimulationStep(0.010f, FVector(100.0f, 0.0f, 0.0f)); // 10ms
	Stub->AdvanceSimulationStep(0.010f, FVector(200.0f, 0.0f, 0.0f)); // 20ms
	Stub->AdvanceSimulationStep(0.010f, FVector(300.0f, 0.0f, 0.0f)); // 30ms
	Stub->AdvanceSimulationStep(0.010f, FVector(400.0f, 0.0f, 0.0f)); // 40ms

	// 验证最新事实
	FCCB_MovementFacts Latest = Stub->GetFacts();
	TestEqual(TEXT("Latest SimFrame must be 4"), Latest.SimFrame, (int64)4);
	TestEqual(TEXT("Latest GroundSpeed must be 400"), Latest.GroundSpeed, 400.0f);

	// 验证历史时刻精确插值 (25ms 应处于 200 与 300 之间的 250)
	FCCB_MovementFacts InterpFacts = Stub->GetFactsAtTime(25.0f);
	TestNearlyEqual(TEXT("Interpolated velocity at 25ms must be 250"), InterpFacts.Velocity.X, 250.0, 0.1);
	TestNearlyEqual(TEXT("Interpolated ground speed at 25ms must be 250"), (double)InterpFacts.GroundSpeed, 250.0, 0.1);

	return true;
}

/**
 * 3. 重模拟去重幂等性与表现抑制测试 (R16)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_MovementResimulationTest, "CoreCombat.MovementContract.ResimulationAndIdempotency",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_MovementResimulationTest::RunTest(const FString& Parameters)
{
	UCCB_StubKinematicMovement* Stub = NewObject<UCCB_StubKinematicMovement>();

	// 3.1 验证重模拟标记
	Stub->SetResimulating(false);
	TestFalse(TEXT("Normal state is not resimulating"), Stub->IsResimulating());

	Stub->SetResimulating(true);
	TestTrue(TEXT("Resimulating state must be detected"), Stub->IsResimulating());

	// 3.2 验证帧号幂等去重 (同一 SimFrame 只能成功消费一次)
	const int64 TargetFrame = 1042;
	const bool bFirstAttempt = Stub->TryConsumeSimEvent(TargetFrame);
	TestTrue(TEXT("First event on SimFrame must succeed"), bFirstAttempt);

	const bool bSecondAttempt = Stub->TryConsumeSimEvent(TargetFrame);
	TestFalse(TEXT("Second event on same SimFrame during resimulation must be dropped"), bSecondAttempt);

	return true;
}

/**
 * 4. 移动效果请求与生命周期管理测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_MovementEffectLifecycleTest, "CoreCombat.MovementContract.MovementEffectLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_MovementEffectLifecycleTest::RunTest(const FString& Parameters)
{
	UCCB_StubKinematicMovement* Stub = NewObject<UCCB_StubKinematicMovement>();

	FCCB_MovementEffectRequest KnockbackReq;
	KnockbackReq.Type = ECCB_MovementEffectType::Knockback;
	KnockbackReq.Direction = FVector(1.0f, 0.0f, 0.0f);
	KnockbackReq.Strength = 800.0f;
	KnockbackReq.Duration = 0.3f;
	KnockbackReq.SourceTag = CCB_CoreTags::Zone_Chest.GetTag();
	TestTrue(TEXT("Native Zone_Chest tag is valid"), KnockbackReq.SourceTag.IsValid());

	const int64 EffectId = Stub->RequestMovementEffect(KnockbackReq);
	TestTrue(TEXT("Effect ID must be assigned"), EffectId > 0);
	TestEqual(TEXT("Active effects count must be 1"), Stub->GetActiveEffectCount(), 1);

	// 取消效果
	Stub->CancelMovementEffect(EffectId);
	TestEqual(TEXT("Active effects count must be 0 after cancel"), Stub->GetActiveEffectCount(), 0);

	return true;
}

/**
 * 5. 战斗移动档案下发与版本号对账测试
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_MovementProfileApplicationTest, "CoreCombat.MovementContract.ProfileApplicationParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_MovementProfileApplicationTest::RunTest(const FString& Parameters)
{
	UCCB_StubKinematicMovement* Stub = NewObject<UCCB_StubKinematicMovement>();

	FCCB_MovementCombatProfile Profile;
	Profile.HipfireSpeedMult = 0.85f;
	Profile.AdsSpeedMult = 0.40f;
	Profile.bAllowSprint = false;

	const int32 Revision = 5;
	const bool bApplied = Stub->ApplyCombatProfile(Profile, Revision);
	TestTrue(TEXT("Combat profile must apply successfully"), bApplied);
	TestEqual(TEXT("Applied revision must match"), Stub->GetAppliedRevision(), Revision);
	TestNearlyEqual(TEXT("Applied HipfireSpeedMult must match"), Stub->GetAppliedProfile().HipfireSpeedMult, 0.85f, 1e-4f);
	TestFalse(TEXT("Applied bAllowSprint must match"), Stub->GetAppliedProfile().bAllowSprint);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
