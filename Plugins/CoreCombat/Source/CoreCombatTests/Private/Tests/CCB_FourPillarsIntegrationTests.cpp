// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/Submodules/CCB_PredictionLedger.h"
#include "Components/Submodules/CCB_FireModeStateMachine.h"
#include "Types/CCB_FireModeTypes.h"
#include "Components/Submodules/CCB_ActionStateMachine.h"
#include "Types/CCB_ActionTypes.h"
#include "Types/CCB_Tags.h"
#include "Types/CCB_CombatTypes.h"
#include "Subsystems/CCB_LagCompensationSubsystem.h"
#include "Solvers/CCB_FeelSolver.h"
#include "Sandbox/CCB_ShootingTargetActor.h"
#include "Stubs/CCB_ScopedTestWorld.h"
#include "Serialization/BitReader.h"
#include "Serialization/BitWriter.h"

// ================================================================================================
// PILLAR 1: Precision Lag Compensation, Unified Timeline & Deterministic Target
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_FourPillarsPillar1Test,
	"CoreCombat.FourPillars.Pillar1_UnifiedTimelineLagComp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FourPillarsPillar1Test::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Validate FCCB_AttackRequest ClientInterpDelayMs round-trip bitstream serialization & GetTargetRewindTimeSeconds()
	FCCB_AttackRequest Request;
	Request.ClientSequence = 42;
	Request.ClientWorldTimeSeconds = 123.456;
	Request.ClientInterpDelayMs = 100; // 100ms interpolation delay (within MaxAllowedClientInterpDelayMs)

	FBitWriter Writer(512, true);
	bool bWriteSuccess = false;
	Request.NetSerialize(Writer, nullptr, bWriteSuccess);
	TestTrue(TEXT("Pillar1: Request NetSerialize write succeeded"), bWriteSuccess);

	FBitReader Reader(Writer.GetData(), Writer.GetNumBits());
	FCCB_AttackRequest DeserializedRequest;
	bool bReadSuccess = false;
	DeserializedRequest.NetSerialize(Reader, nullptr, bReadSuccess);
	TestTrue(TEXT("Pillar1: Request NetSerialize read succeeded"), bReadSuccess);
	TestEqual(TEXT("Pillar1: ClientInterpDelayMs bitstream preservation"), DeserializedRequest.ClientInterpDelayMs, static_cast<uint8>(100));

	// 2. Validate production GetTargetRewindTimeSeconds() on deserialized request
	TestNearlyEqual(TEXT("Pillar1: Deserialized GetTargetRewindTimeSeconds subtracts interpolation delay"),
		DeserializedRequest.GetTargetRewindTimeSeconds(), 123.356, 1e-4);

	// 3. Validate Deterministic Target Actor + Real LagCompensationSubsystem Historical Rewind
	FCCB_ScopedTestWorld ScopedWorld;
	if (!TestTrue(TEXT("Pillar1: Test world created"), ScopedWorld.IsValid())) return false;

	UCCB_LagCompensationSubsystem* Subsystem = ScopedWorld.World->GetSubsystem<UCCB_LagCompensationSubsystem>();
	if (!TestNotNull(TEXT("Pillar1: LagCompensationSubsystem exists"), Subsystem)) return false;

	FCCB_TargetMovementConfig TargetConfig;
	TargetConfig.Mode = ECCB_TargetMovementMode::Linear;
	TargetConfig.Speed = 1000.0f; // 1000 cm/s => 100cm displacement over 100ms (> capsule radius 40cm)
	TargetConfig.Distance = 2000.0f;
	TargetConfig.AxisDirection = FVector(0.0f, 1.0f, 0.0f);

	const FVector BaseLocation(1000.0f, 200.0f, 50.0f);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACCB_ShootingTargetActor* Target = ScopedWorld.World->SpawnActor<ACCB_ShootingTargetActor>(
		ACCB_ShootingTargetActor::StaticClass(),
		FTransform(FRotator::ZeroRotator, BaseLocation),
		SpawnParams);
	if (!TestNotNull(TEXT("Pillar1: Moving target actor spawned"), Target)) return false;

	Target->SetInitialSpawnLocation(BaseLocation);
	Target->SetMovementConfig(TargetConfig);
	Subsystem->RegisterTarget(Target);

	constexpr float StepDt = 0.025f;
	for (int32 Step = 1; Step <= 20; ++Step) // Advance from T=0.0s to T=0.5s
	{
		ScopedWorld.World->TimeSeconds = static_cast<double>(Step) * static_cast<double>(StepDt);
		Target->UpdateMovement(StepDt);
		Subsystem->Tick(StepDt);
	}

	// At T=0.5s target is at Y = 200 + 500 = 700; rewound by 100ms (T=0.40s) target was at Y = 200 + 400 = 600
	const FVector PosAtNow = ACCB_ShootingTargetActor::EvaluatePositionAtTime(TargetConfig, BaseLocation, 0.5);
	const FVector PosRewound = ACCB_ShootingTargetActor::EvaluatePositionAtTime(TargetConfig, BaseLocation, 0.40);
	TestNearlyEqual(TEXT("Pillar1: Live target actor Y at T=0.5s matches deterministic model"), Target->GetActorLocation().Y, PosAtNow.Y, 1.0);
	TestNearlyEqual(TEXT("Pillar1: Rewound target Y at T=0.40s is 600"), PosRewound.Y, 600.0, 1e-2);

	FCCB_RewindHitResult HitWithDelay;
	AActor* HitActor = nullptr;
	const bool bRewindHit = Subsystem->QueryRewindHit(
		0.5,
		FVector(0.0, PosRewound.Y, PosRewound.Z),
		FVector(2000.0, PosRewound.Y, PosRewound.Z),
		0.5f,
		HitWithDelay,
		HitActor,
		nullptr,
		DeserializedRequest.ClientInterpDelayMs);
	TestTrue(TEXT("Pillar1: Real subsystem rewind with 100ms ClientInterpDelayMs hits T=0.40s target"), bRewindHit);
	TestEqual(TEXT("Pillar1: Rewound hit actor matches target"), HitActor, static_cast<AActor*>(Target));

	// Same ray aimed at T=0.35s WITHOUT interp delay misses the target now at Y=700
	FCCB_RewindHitResult HitWithoutDelay;
	AActor* MissActor = nullptr;
	const bool bNoDelayHit = Subsystem->QueryRewindHit(
		0.5,
		FVector(0.0, PosRewound.Y, PosRewound.Z),
		FVector(2000.0, PosRewound.Y, PosRewound.Z),
		0.5f,
		HitWithoutDelay,
		MissActor,
		nullptr,
		0);
	TestFalse(TEXT("Pillar1: Without interp delay, ray aimed at old position misses current target"), bNoDelayHit);

	Subsystem->UnregisterTarget(Target);
	return true;
}

// ================================================================================================
// PILLAR 2: Client Prediction, Authoritative Reconciliation Replay & Sliding Window
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_FourPillarsPillar2Test,
	"CoreCombat.FourPillars.Pillar2_PredictionAndReconciliationReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FourPillarsPillar2Test::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_PredictionLedger Ledger;

	// Baseline authoritative state: Magazine = 30
	FCCB_AuthoritativeCombatState BaseState;
	BaseState.LastProcessedClientSequence = 100;
	BaseState.ActiveFireSessionId = 1;
	BaseState.AuthoritativeMagazineRounds = 30;
	BaseState.ConsecutiveShotIndex = -1;
	BaseState.AccuracyBloomDegrees = 0.0f;
	BaseState.LastShotServerTimeSeconds = 10.0;
	Ledger.SetAuthoritativeState(BaseState);

	// Record 3 predicted client commands
	for (uint32 Seq = 101; Seq <= 103; ++Seq)
	{
		FCCB_PredictedShotCommand Cmd;
		Cmd.Request.ClientSequence = Seq;
		Cmd.Request.FireSessionId = 1;
		Cmd.Request.ShotIndexInSession = Seq - 101;
		Cmd.Request.ClientWorldTimeSeconds = 10.0 + static_cast<double>(Seq - 100) * 0.1;
		Cmd.PredictedAmmoCost = 1;
		Ledger.RecordPredictedCommand(Cmd);
	}

	TestEqual(TEXT("Pillar2: Pending commands count is 3"), Ledger.GetPendingCount(), 3);
	TestEqual(TEXT("Pillar2: Total unacknowledged ammo is 3"), Ledger.GetTotalUnackedAmmoCost(), 3);

	// Step authoritative state: Server confirms Seq 101, AuthoritativeMagazineRounds becomes 29
	FCCB_AuthoritativeCombatState ServerAckState = BaseState;
	ServerAckState.LastProcessedClientSequence = 101;
	ServerAckState.HighestProcessedShotIndex = 0;
	ServerAckState.AuthoritativeMagazineRounds = 29;

	// Reconcile with server state: Seq 101 pruned, Seq 102 & 103 replayed on top of 29
	Ledger.ReconcileWithServerState(
		ServerAckState,
		[](FGameplayTag) -> const UCCB_AttackDefinition* { return nullptr; },
		[](FGameplayTag) -> const UCCB_HitscanTargetingModule* { return nullptr; });

	TestEqual(TEXT("Pillar2: After Ack Seq 101, pending count is 2"), Ledger.GetPendingCount(), 2);
	TestEqual(TEXT("Pillar2: Reconciled predicted magazine is 27 (29 - 2)"), Ledger.GetReconciledPredictedState().AuthoritativeMagazineRounds, 27);
	TestEqual(TEXT("Pillar2: Remaining unacked ammo is 2"), Ledger.GetTotalUnackedAmmoCost(), 2);

	// Server rejects Seq 102 via RollbackRejectedCommand
	const int32 RestoredAmmo = Ledger.RollbackRejectedCommand(
		102,
		[](FGameplayTag) -> const UCCB_AttackDefinition* { return nullptr; },
		[](FGameplayTag) -> const UCCB_HitscanTargetingModule* { return nullptr; });
	TestEqual(TEXT("Pillar2: Rollback of Seq 102 restores 1 ammo"), RestoredAmmo, 1);
	TestEqual(TEXT("Pillar2: Pending count after rejection is 1"), Ledger.GetPendingCount(), 1);
	TestEqual(TEXT("Pillar2: Reconciled predicted magazine after rejection is 28 (29 - 1)"), Ledger.GetReconciledPredictedState().AuthoritativeMagazineRounds, 28);

	// Sliding window unacknowledged batch extraction
	FCCB_ShotBatch Batch = Ledger.BuildUnackedShotBatch(1, 8);
	TestEqual(TEXT("Pillar2: Sliding window batch contains 1 trailing command"), Batch.Shots.Num(), 1);
	TestEqual(TEXT("Pillar2: Trailing command sequence is 103"), Batch.Shots[0].ClientSequence, 103u);

	return true;
}

// ================================================================================================
// PILLAR 3: Pure Logic State Machines Activation (FireMode & Action)
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_FourPillarsPillar3Test,
	"CoreCombat.FourPillars.Pillar3_StateMachinesActivation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FourPillarsPillar3Test::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. FireMode State Machine: Burst Mode (3 shots, burst interval 0.08s, cooldown 0.2s)
	FCCB_FireModeConfig BurstConfig;
	BurstConfig.ModeType = ECCB_FireModeType::Burst;
	BurstConfig.BurstCount = 3;
	BurstConfig.BurstIntervalSeconds = 0.08f;
	BurstConfig.BurstCooldownSeconds = 0.20f;
	BurstConfig.bBurstRequiresFullCycle = true;

	FCCB_FireModeStateMachine FireFSM(BurstConfig);

	TArray<double> FiredShots;
	// Press trigger at t = 1.0s
	FireFSM.PressTrigger(1.0);
	const bool bFiredInitial = FireFSM.AdvanceTime(1.0, 30, false, FiredShots);
	TestTrue(TEXT("Pillar3: Initial burst shot fired immediately"), bFiredInitial);
	TestEqual(TEXT("Pillar3: Fired shot count at T=1.0 is 1"), FiredShots.Num(), 1);

	// Advance time to t = 1.08s (second burst round)
	FiredShots.Reset();
	const bool bFiredSecond = FireFSM.AdvanceTime(1.08, 29, false, FiredShots);
	TestTrue(TEXT("Pillar3: Second burst shot fired at cadence"), bFiredSecond);
	TestEqual(TEXT("Pillar3: Fired shot count at T=1.08 is 1"), FiredShots.Num(), 1);

	// Advance time to t = 1.16s (third burst round)
	FiredShots.Reset();
	const bool bFiredThird = FireFSM.AdvanceTime(1.16, 28, false, FiredShots);
	TestTrue(TEXT("Pillar3: Third burst shot fired"), bFiredThird);
	TestEqual(TEXT("Pillar3: Fired shot count at T=1.16 is 1"), FiredShots.Num(), 1);

	// Next frame at t = 1.20s should enter BurstCooling and not fire
	FiredShots.Reset();
	const bool bFiredFourth = FireFSM.AdvanceTime(1.20, 27, false, FiredShots);
	TestFalse(TEXT("Pillar3: Fourth shot blocked during BurstCooling"), bFiredFourth);
	TestEqual(TEXT("Pillar3: Current state is BurstCooling"), FireFSM.GetCurrentState(), FCCB_FireModeStateMachine::EState::BurstCooling);

	// 2. Action State Machine: Reload Commit Point & 1-Slot Input Buffering
	FCCB_ActionStateMachine ActionFSM;
	FCCB_ActionTimingProfile ReloadProfile;
	ReloadProfile.TotalDurationSeconds = 2.0f;
	ReloadProfile.CommitPointSeconds = 1.2f; // Ammo committed at 1.2s
	ReloadProfile.CancelWindowStartSeconds = 0.0f;
	ReloadProfile.CancelWindowEndSeconds = 0.8f;
	ReloadProfile.BufferWindowStartSeconds = 1.6f; // Input buffer open at 1.6s

	const bool bStarted = ActionFSM.RequestAction(ECCB_ActionState::ReloadingTactical, ReloadProfile, 10.0);
	TestTrue(TEXT("Pillar3: Reload action started"), bStarted);

	// At t = 10.5s: before commit point
	bool bAmmoCommitted = false;
	bool bActionFinished = false;
	ActionFSM.Tick(10.5, bAmmoCommitted, bActionFinished);
	TestFalse(TEXT("Pillar3: Ammo not committed before commit point"), bAmmoCommitted);
	TestFalse(TEXT("Pillar3: Action not finished at T=10.5"), bActionFinished);
	TestFalse(TEXT("Pillar3: IsPastCommitPoint is false"), ActionFSM.IsPastCommitPoint());

	// At t = 11.3s: passed commit point (1.3s > 1.2s)
	ActionFSM.Tick(11.3, bAmmoCommitted, bActionFinished);
	TestTrue(TEXT("Pillar3: Ammo committed at commit point"), bAmmoCommitted);
	TestTrue(TEXT("Pillar3: IsPastCommitPoint is true"), ActionFSM.IsPastCommitPoint());

	// At t = 11.7s: buffer window open, buffer next action (Equipping)
	FCCB_ActionTimingProfile EquipProfile;
	EquipProfile.TotalDurationSeconds = 0.8f;
	const bool bBuffered = ActionFSM.RequestAction(ECCB_ActionState::Equipping, EquipProfile, 11.7);
	TestTrue(TEXT("Pillar3: Next action buffered successfully"), bBuffered);
	TestTrue(TEXT("Pillar3: HasBufferedAction is true"), ActionFSM.HasBufferedAction());
	TestEqual(TEXT("Pillar3: Buffered action is Equipping"), ActionFSM.GetBufferedAction(), ECCB_ActionState::Equipping);

	return true;
}

// ================================================================================================
// PILLAR 4: Decoupled Presentation, Multicast Race Prevention & Compact Payload
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_FourPillarsPillar4Test,
	"CoreCombat.FourPillars.Pillar4_DecoupledPresentationAndCompactMulticast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FourPillarsPillar4Test::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Compact Attack Payload Bitstream Round-trip (including ImpactLocation & ImpactNormal)
	FCCB_AttackResult FullResult;
	FullResult.FireSessionId = 5;
	FullResult.ShotIndexInSession = 2;
	FullResult.AuthoritativeShotSequence = 2048;
	FullResult.bHasImpact = true;
	FullResult.bAnyHeadshot = true;
	FullResult.ValidatedHits.SetNum(3);

	for (int32 i = 0; i < 3; ++i)
	{
		FullResult.ValidatedHits[i].TargetActor = nullptr;
		FullResult.ValidatedHits[i].HitResult.ImpactPoint = FVector(100.0f * (i + 1), 50.0f, 25.0f);
		FullResult.ValidatedHits[i].HitResult.ImpactNormal = FVector(0.0f, 1.0f, 0.0f);
		FullResult.ValidatedHits[i].HitRegionTag = CCB_CoreTags::Zone_Chest.GetTag();
		FullResult.ValidatedHits[i].bCriticalHit = (i == 0);
	}

	FCCB_CompactAttackPayload CompactPayload = FCCB_CompactAttackPayload::FromAttackResult(FullResult, 1337);

	FBitWriter Writer(512, true);
	bool bWriteOk = false;
	CompactPayload.NetSerialize(Writer, nullptr, bWriteOk);
	TestTrue(TEXT("Pillar4: Compact payload serialized successfully"), bWriteOk);

	FBitReader Reader(Writer.GetData(), Writer.GetNumBits());
	FCCB_CompactAttackPayload UnpackedPayload;
	bool bReadOk = false;
	UnpackedPayload.NetSerialize(Reader, nullptr, bReadOk);
	TestTrue(TEXT("Pillar4: Compact payload deserialized successfully"), bReadOk);

	FCCB_AttackResult UnpackedResult;
	UnpackedPayload.ToAttackResult(UnpackedResult);

	TestEqual(TEXT("Pillar4: Session ID preserved"), static_cast<uint32>(UnpackedResult.FireSessionId), 5u);
	TestEqual(TEXT("Pillar4: Shot index in session preserved"), static_cast<uint32>(UnpackedResult.ShotIndexInSession), 2u);
	TestEqual(TEXT("Pillar4: Random seed preserved"), UnpackedPayload.Seed, 1337u);
	TestEqual(TEXT("Pillar4: Hit count preserved"), UnpackedResult.ValidatedHits.Num(), 3);
	TestTrue(TEXT("Pillar4: bHasImpact preserved"), UnpackedResult.bHasImpact);
	TestTrue(TEXT("Pillar4: bAnyHeadshot preserved"), UnpackedResult.bAnyHeadshot);
	TestNearlyEqual(TEXT("Pillar4: Primary ImpactLocation X preserved (DATA-03)"), UnpackedResult.ImpactLocation.X, 100.0, 0.25);
	TestNearlyEqual(TEXT("Pillar4: Primary ImpactLocation Y preserved (DATA-03)"), UnpackedResult.ImpactLocation.Y, 50.0, 0.25);
	TestNearlyEqual(TEXT("Pillar4: Primary ImpactLocation Z preserved (DATA-03)"), UnpackedResult.ImpactLocation.Z, 25.0, 0.25);
	TestNearlyEqual(TEXT("Pillar4: Primary ImpactNormal Y preserved"), UnpackedResult.ImpactNormal.Y, 1.0, 0.05);
	for (int32 i = 0; i < UnpackedResult.ValidatedHits.Num(); ++i)
	{
		TestNearlyEqual(FString::Printf(TEXT("Pillar4: Hit %d ImpactPoint X matches"), i),
			UnpackedResult.ValidatedHits[i].HitResult.ImpactPoint.X, 100.0 * (i + 1), 0.25);
	}

	// 2. Autonomous Proxy Presentation Correlation, Pruning & Role Gating
	FCCB_PredictionLedger ClientLedger;
	FCCB_PredictedShotCommand ClientCmd;
	ClientCmd.Request.ClientSequence = 2048;
	ClientCmd.Request.FireSessionId = 5;
	ClientCmd.Request.ShotIndexInSession = 2;
	ClientCmd.bPresentationHandled = true;
	ClientLedger.RecordPredictedCommand(ClientCmd);

	FCCB_PredictedShotCommand* FoundCmd = ClientLedger.FindCommandBySessionIndex16(
		UnpackedPayload.FireSessionId, UnpackedPayload.ShotIndexInSession);
	TestNotNull(TEXT("Pillar4: Owning client matches predicted command via 16-bit indices"), FoundCmd);
	if (FoundCmd)
	{
		TestEqual(TEXT("Pillar4: Matched predicted command sequence is 2048"), FoundCmd->Request.ClientSequence, 2048u);
		TestTrue(TEXT("Pillar4: Matched command retains bPresentationHandled=true"), FoundCmd->bPresentationHandled);
	}

	// Pruning via session ACK removes matched command from ledger
	ClientLedger.AcknowledgeSessionShotIndex(5, 2);
	TestNull(TEXT("Pillar4: Command pruned after session ACK"),
		ClientLedger.FindCommandBySessionIndex16(UnpackedPayload.FireSessionId, UnpackedPayload.ShotIndexInSession));
	TestFalse(TEXT("Pillar4: DedicatedServer never renders presentation"),
		UCCB_FeelSolver::ShouldRenderPresentation(ECCB_PresentationRole::DedicatedServer, false));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
