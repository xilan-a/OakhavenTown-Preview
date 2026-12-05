// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/Submodules/CCB_PredictionLedger.h"
#include "Components/CCB_CombatComponent.h"
#include "Data/CCB_AttackDefinition.h"
#include "Types/CCB_CombatTypes.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Tests/CCB_ScopedTestWorld.h"
#include "GameFramework/Actor.h"
#include "Engine/World.h"

// ================================================================================================
// TEST 1: StepShotCombatState — Ammo Deduction and Underflow Clamping
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PredictionStepShotAmmoTest,
	"CoreCombat.Prediction.StepShotCombatState.AmmoAndClamping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PredictionStepShotAmmoTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	int32 MagazineRounds = 30;
	int32 ConsecutiveIndex = -1;
	float BloomDegrees = 0.0f;
	double LastShotTime = -1.0;
	float OutBloomUsed = 0.0f;

	// Step 1: Normal single round cost
	FCCB_PredictionLedger::StepShotCombatState(
		nullptr, nullptr, 10.0, 1,
		MagazineRounds, ConsecutiveIndex, BloomDegrees, LastShotTime, OutBloomUsed);
	TestEqual(TEXT("Magazine decrements by 1"), MagazineRounds, 29);
	TestEqual(TEXT("LastShotTime updated to 10.0"), LastShotTime, 10.0);

	// Step 2: Multi-round burst cost (3 rounds)
	FCCB_PredictionLedger::StepShotCombatState(
		nullptr, nullptr, 10.1, 3,
		MagazineRounds, ConsecutiveIndex, BloomDegrees, LastShotTime, OutBloomUsed);
	TestEqual(TEXT("Magazine decrements by 3"), MagazineRounds, 26);
	TestEqual(TEXT("LastShotTime updated to 10.1"), LastShotTime, 10.1);

	// Step 3: Clamping to 0 when cost exceeds available rounds
	MagazineRounds = 2;
	FCCB_PredictionLedger::StepShotCombatState(
		nullptr, nullptr, 10.2, 5,
		MagazineRounds, ConsecutiveIndex, BloomDegrees, LastShotTime, OutBloomUsed);
	TestEqual(TEXT("Magazine clamped to 0 without underflow"), MagazineRounds, 0);

	// Step 4: Zero or negative ammo cost does not alter magazine
	MagazineRounds = 15;
	FCCB_PredictionLedger::StepShotCombatState(
		nullptr, nullptr, 10.3, 0,
		MagazineRounds, ConsecutiveIndex, BloomDegrees, LastShotTime, OutBloomUsed);
	TestEqual(TEXT("Zero cost leaves magazine untouched"), MagazineRounds, 15);

	FCCB_PredictionLedger::StepShotCombatState(
		nullptr, nullptr, 10.4, -2,
		MagazineRounds, ConsecutiveIndex, BloomDegrees, LastShotTime, OutBloomUsed);
	TestEqual(TEXT("Negative cost clamped to 0 deduction"), MagazineRounds, 15);

	return true;
}

// ================================================================================================
// TEST 2: StepShotCombatState — Consecutive Shot Index & ResetSeconds Evaluation
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PredictionStepShotCadenceTest,
	"CoreCombat.Prediction.StepShotCombatState.ConsecutiveCadenceReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PredictionStepShotCadenceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCCB_AttackDefinition* AttackDef = NewObject<UCCB_AttackDefinition>();
	AttackDef->ConsecutiveShotResetSeconds = 0.4f;

	int32 MagazineRounds = 30;
	int32 ConsecutiveIndex = -1;
	float BloomDegrees = 0.0f;
	double LastShotTime = -1.0;
	float OutBloomUsed = 0.0f;

	// Shot 1: Initial shot from idle -> index becomes 0
	FCCB_PredictionLedger::StepShotCombatState(
		AttackDef, nullptr, 1.0, 1,
		MagazineRounds, ConsecutiveIndex, BloomDegrees, LastShotTime, OutBloomUsed);
	TestEqual(TEXT("Initial shot has ConsecutiveShotIndex 0"), ConsecutiveIndex, 0);
	TestEqual(TEXT("LastShotTime is 1.0"), LastShotTime, 1.0);

	// Shot 2: Fired 0.1s later (<= 0.4s) -> index advances to 1
	FCCB_PredictionLedger::StepShotCombatState(
		AttackDef, nullptr, 1.1, 1,
		MagazineRounds, ConsecutiveIndex, BloomDegrees, LastShotTime, OutBloomUsed);
	TestEqual(TEXT("Rapid second shot increments ConsecutiveShotIndex to 1"), ConsecutiveIndex, 1);

	// Shot 3: Fired 0.15s later (<= 0.4s) -> index advances to 2
	FCCB_PredictionLedger::StepShotCombatState(
		AttackDef, nullptr, 1.25, 1,
		MagazineRounds, ConsecutiveIndex, BloomDegrees, LastShotTime, OutBloomUsed);
	TestEqual(TEXT("Rapid third shot increments ConsecutiveShotIndex to 2"), ConsecutiveIndex, 2);

	// Shot 4: Fired 0.5s later (> 0.4s) -> cadence reset to 0!
	FCCB_PredictionLedger::StepShotCombatState(
		AttackDef, nullptr, 1.75, 1,
		MagazineRounds, ConsecutiveIndex, BloomDegrees, LastShotTime, OutBloomUsed);
	TestEqual(TEXT("Shot after pause resets ConsecutiveShotIndex to 0"), ConsecutiveIndex, 0);

	// Shot 5: Out of order timestamp (earlier than previous) -> cadence reset to 0
	FCCB_PredictionLedger::StepShotCombatState(
		AttackDef, nullptr, 1.70, 1,
		MagazineRounds, ConsecutiveIndex, BloomDegrees, LastShotTime, OutBloomUsed);
	TestEqual(TEXT("Out-of-order time resets ConsecutiveShotIndex to 0"), ConsecutiveIndex, 0);

	return true;
}

// ================================================================================================
// TEST 3: StepShotCombatState — Bloom Recovery and Advance Progression
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PredictionStepShotBloomTest,
	"CoreCombat.Prediction.StepShotCombatState.BloomRecoveryAndProgression",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PredictionStepShotBloomTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCCB_HitscanTargetingModule* AccuracyModule = NewObject<UCCB_HitscanTargetingModule>();
	AccuracyModule->SpreadPerConsecutiveShotDegrees = 0.5f;
	AccuracyModule->MaximumConsecutiveSpreadDegrees = 5.0f;
	AccuracyModule->BloomRecoveryDelaySeconds = 0.0f;
	AccuracyModule->BloomRecoveryDegreesPerSecond = 2.0f;

	int32 MagazineRounds = 30;
	int32 ConsecutiveIndex = -1;
	float BloomDegrees = 1.0f; // Start at 1.0 degree bloom
	double LastShotTime = -1.0;
	float OutBloomUsed = 0.0f;

	// Shot 1 at t=10.0: First shot uses initial bloom (1.0), then advances by 0.5 to 1.5
	FCCB_PredictionLedger::StepShotCombatState(
		nullptr, AccuracyModule, 10.0, 1,
		MagazineRounds, ConsecutiveIndex, BloomDegrees, LastShotTime, OutBloomUsed);
	TestNearlyEqual(TEXT("Shot 1 used bloom matches initial bloom (1.0)"), OutBloomUsed, 1.0f, 1e-4f);
	TestNearlyEqual(TEXT("Shot 1 post-advance bloom is 1.5"), BloomDegrees, 1.5f, 1e-4f);

	// Shot 2 at t=10.2: DeltaTime = 0.2s. Recovery = 2.0 * 0.2 = 0.4.
	// Recovered bloom = 1.5 - 0.4 = 1.1. Shot uses 1.1, then advances by 0.5 to 1.6.
	FCCB_PredictionLedger::StepShotCombatState(
		nullptr, AccuracyModule, 10.2, 1,
		MagazineRounds, ConsecutiveIndex, BloomDegrees, LastShotTime, OutBloomUsed);
	TestNearlyEqual(TEXT("Shot 2 used bloom is 1.1 after 0.2s recovery"), OutBloomUsed, 1.1f, 1e-4f);
	TestNearlyEqual(TEXT("Shot 2 post-advance bloom is 1.6"), BloomDegrees, 1.6f, 1e-4f);

	// Shot 3 at t=12.0: DeltaTime = 1.8s. Full recovery clamps at 0.0f.
	// Shot uses 0.0, then advances by 0.5 to 0.5.
	FCCB_PredictionLedger::StepShotCombatState(
		nullptr, AccuracyModule, 12.0, 1,
		MagazineRounds, ConsecutiveIndex, BloomDegrees, LastShotTime, OutBloomUsed);
	TestNearlyEqual(TEXT("Shot 3 used bloom clamped at 0.0"), OutBloomUsed, 0.0f, 1e-4f);
	TestNearlyEqual(TEXT("Shot 3 post-advance bloom is 0.5"), BloomDegrees, 0.5f, 1e-4f);

	return true;
}

// ================================================================================================
// TEST 4: PredictionLedger — Command Lifecycle, Monotonic Sequence & Cumulative Ack Pruning
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PredictionLedgerLifecycleTest,
	"CoreCombat.Prediction.Ledger.CommandLifecycleAndAckPruning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PredictionLedgerLifecycleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_PredictionLedger Ledger;

	// Sequence monotonicity
	const uint32 S1 = Ledger.AllocateNextSequence();
	const uint32 S2 = Ledger.AllocateNextSequence();
	const uint32 S3 = Ledger.AllocateNextSequence();
	const uint32 S4 = Ledger.AllocateNextSequence();
	const uint32 S5 = Ledger.AllocateNextSequence();
	TestEqual(TEXT("Allocated sequence 1"), S1, 1u);
	TestEqual(TEXT("Allocated sequence 5"), S5, 5u);
	TestEqual(TEXT("Current sequence matches last allocated"), Ledger.GetCurrentSequence(), 5u);

	// Record 5 predicted commands
	for (uint32 Seq = 1; Seq <= 5; ++Seq)
	{
		FCCB_PredictedShotCommand Cmd;
		Cmd.Request.ClientSequence = Seq;
		Cmd.Request.FireSessionId = 100;
		Cmd.Request.ShotIndexInSession = Seq - 1;
		Cmd.Request.ClientWorldTimeSeconds = 10.0 + (Seq * 0.1);
		Cmd.PredictedAmmoCost = 1;
		Ledger.RecordPredictedCommand(Cmd);
	}
	TestEqual(TEXT("5 commands pending in ledger"), Ledger.GetPendingCount(), 5);
	TestEqual(TEXT("Total unacked ammo cost is 5"), Ledger.GetTotalUnackedAmmoCost(), 5);

	// Query find by sequence
	TestNotNull(TEXT("FindCommandBySequence 3 exists"), Ledger.FindCommandBySequence(3));
	TestNull(TEXT("FindCommandBySequence 99 returns null"), Ledger.FindCommandBySequence(99));

	// Cumulative ACK for sequence 3 -> prunes Seq 1, 2, 3
	Ledger.AcknowledgeSequence(3);
	TestEqual(TEXT("Pending count after Ack(3) is 2"), Ledger.GetPendingCount(), 2);
	TestEqual(TEXT("Total unacked ammo cost after Ack(3) is 2"), Ledger.GetTotalUnackedAmmoCost(), 2);
	TestNull(TEXT("Seq 1 was pruned"), Ledger.FindCommandBySequence(1));
	TestNull(TEXT("Seq 2 was pruned"), Ledger.FindCommandBySequence(2));
	TestNull(TEXT("Seq 3 was pruned"), Ledger.FindCommandBySequence(3));
	TestNotNull(TEXT("Seq 4 remains pending"), Ledger.FindCommandBySequence(4));
	TestNotNull(TEXT("Seq 5 remains pending"), Ledger.FindCommandBySequence(5));

	// Stale / Duplicate Ack for sequence 2 -> ignored
	Ledger.AcknowledgeSequence(2);
	TestEqual(TEXT("Stale Ack(2) does not prune remaining commands"), Ledger.GetPendingCount(), 2);

	// Full Ack up to sequence 5
	Ledger.AcknowledgeSequence(5);
	TestEqual(TEXT("Pending count after Ack(5) is 0"), Ledger.GetPendingCount(), 0);
	TestEqual(TEXT("Total unacked ammo cost is 0"), Ledger.GetTotalUnackedAmmoCost(), 0);

	return true;
}

// ================================================================================================
// TEST 5: PredictionLedger — Client Reconciliation Replay Zero-Pop Proof
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PredictionReconciliationZeroPopTest,
	"CoreCombat.Prediction.Ledger.ReconciliationReplayZeroPop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PredictionReconciliationZeroPopTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_PredictionLedger Ledger;

	// Initial Authoritative State: Magazine = 30, Time = 0.0
	FCCB_AuthoritativeCombatState InitialState;
	InitialState.LastProcessedClientSequence = 0;
	InitialState.AuthoritativeMagazineRounds = 30;
	InitialState.AuthoritativeReserveRounds = 90;
	InitialState.ConsecutiveShotIndex = -1;
	InitialState.AccuracyBloomDegrees = 1.0f;
	InitialState.LastShotServerTimeSeconds = 0.0;
	Ledger.SetAuthoritativeState(InitialState);

	// Client locally predicts 3 shots:
	// Shot 1: Seq 1, t=0.1s -> Local Ammo = 29
	// Shot 2: Seq 2, t=0.2s -> Local Ammo = 28
	// Shot 3: Seq 3, t=0.3s -> Local Ammo = 27
	for (uint32 Seq = 1; Seq <= 3; ++Seq)
	{
		FCCB_PredictedShotCommand Cmd;
		Cmd.Request.ClientSequence = Seq;
		Cmd.Request.FireSessionId = 1;
		Cmd.Request.ShotIndexInSession = Seq - 1;
		Cmd.Request.ClientWorldTimeSeconds = Seq * 0.1;
		Cmd.PredictedAmmoCost = 1;
		Ledger.RecordPredictedCommand(Cmd);
	}
	TestEqual(TEXT("3 unacked commands recorded"), Ledger.GetPendingCount(), 3);
	TestEqual(TEXT("Unacked ammo cost is 3"), Ledger.GetTotalUnackedAmmoCost(), 3);

	// Server processes Shot 1 and replies with authoritative state
	FCCB_AuthoritativeCombatState ServerStateShot1;
	ServerStateShot1.LastProcessedClientSequence = 1;
	ServerStateShot1.ActiveFireSessionId = 1;
	ServerStateShot1.HighestProcessedShotIndex = 0;
	ServerStateShot1.AuthoritativeMagazineRounds = 29;
	ServerStateShot1.AuthoritativeReserveRounds = 90;
	ServerStateShot1.ConsecutiveShotIndex = 0;
	ServerStateShot1.AccuracyBloomDegrees = 1.5f;
	ServerStateShot1.LastShotServerTimeSeconds = 0.1;

	// Client reconciles against ServerStateShot1
	Ledger.ReconcileWithServerState(
		ServerStateShot1,
		[](FGameplayTag) -> const UCCB_AttackDefinition* { return nullptr; },
		[](FGameplayTag) -> const UCCB_HitscanTargetingModule* { return nullptr; });

	// Assertions verifying Gambetta Part II Theorem:
	// 1. Seq 1 pruned; Seq 2 and 3 remain
	TestEqual(TEXT("Pending count after reconciliation is 2"), Ledger.GetPendingCount(), 2);
	TestEqual(TEXT("Unacked ammo cost is now 2"), Ledger.GetTotalUnackedAmmoCost(), 2);

	// 2. Reconciled predicted state after replaying Seq 2 and Seq 3:
	// Magazine = 29 (baseline) - 1 (Seq 2) - 1 (Seq 3) = 27!
	const FCCB_AuthoritativeCombatState& Reconciled = Ledger.GetReconciledPredictedState();
	TestEqual(TEXT("Reconciled magazine rounds strictly equals 27 (Zero Ammo Pop!)"),
		Reconciled.AuthoritativeMagazineRounds, 27);
	TestEqual(TEXT("Reconciled ConsecutiveShotIndex is 2"), Reconciled.ConsecutiveShotIndex, 2);

	return true;
}

// ================================================================================================
// TEST 6: PredictionLedger — Rejection Self-Healing
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PredictionRejectionSelfHealingTest,
	"CoreCombat.Prediction.Ledger.RejectionSelfHealing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PredictionRejectionSelfHealingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_PredictionLedger Ledger;

	// Initial State: Magazine = 30
	FCCB_AuthoritativeCombatState InitialState;
	InitialState.LastProcessedClientSequence = 0;
	InitialState.AuthoritativeMagazineRounds = 30;
	InitialState.ConsecutiveShotIndex = -1;
	InitialState.LastShotServerTimeSeconds = 0.0;
	Ledger.SetAuthoritativeState(InitialState);

	// Client predicts 3 shots:
	// Shot 1: Seq 1, t=0.1s
	// Shot 2: Seq 2, t=0.15s (rejected by server due to rate limit)
	// Shot 3: Seq 3, t=0.35s
	for (uint32 Seq = 1; Seq <= 3; ++Seq)
	{
		FCCB_PredictedShotCommand Cmd;
		Cmd.Request.ClientSequence = Seq;
		Cmd.Request.FireSessionId = 1;
		Cmd.Request.ShotIndexInSession = Seq - 1;
		Cmd.Request.ClientWorldTimeSeconds = (Seq == 1) ? 0.1 : ((Seq == 2) ? 0.15 : 0.35);
		Cmd.PredictedAmmoCost = 1;
		Ledger.RecordPredictedCommand(Cmd);
	}

	// Server processed Shot 1: Authoritative Mag = 29
	FCCB_AuthoritativeCombatState ServerStateShot1;
	ServerStateShot1.LastProcessedClientSequence = 1;
	ServerStateShot1.AuthoritativeMagazineRounds = 29;
	ServerStateShot1.ConsecutiveShotIndex = 0;
	ServerStateShot1.LastShotServerTimeSeconds = 0.1;
	Ledger.SetAuthoritativeState(ServerStateShot1);
	Ledger.AcknowledgeSequence(1);

	// Prior to rejection, pending count is 2 (Seq 2, Seq 3)
	TestEqual(TEXT("Pending count before rejection is 2"), Ledger.GetPendingCount(), 2);

	// Server REJECTS Shot 2! Client triggers RollbackRejectedCommand(2)
	const int32 RefundedAmmo = Ledger.RollbackRejectedCommand(
		2,
		[](FGameplayTag) -> const UCCB_AttackDefinition* { return nullptr; },
		[](FGameplayTag) -> const UCCB_HitscanTargetingModule* { return nullptr; });

	TestEqual(TEXT("Refunded ammo for rejected command is 1"), RefundedAmmo, 1);
	TestEqual(TEXT("Pending count after rejection is 1 (only Seq 3)"), Ledger.GetPendingCount(), 1);
	TestNull(TEXT("Seq 2 was excised from ledger"), Ledger.FindCommandBySequence(2));
	TestNotNull(TEXT("Seq 3 remains in ledger"), Ledger.FindCommandBySequence(3));

	// Reconciled predicted state after replaying remaining unacked commands (Seq 3 only):
	// Magazine = 29 (baseline) - 1 (Seq 3) = 28!
	const FCCB_AuthoritativeCombatState& Reconciled = Ledger.GetReconciledPredictedState();
	TestEqual(TEXT("Self-healed magazine rounds automatically restored to 28"),
		Reconciled.AuthoritativeMagazineRounds, 28);

	return true;
}

// ================================================================================================
// TEST 7: PredictionLedger — Sliding Window Batching and StopAttack Trailing Delivery
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PredictionSlidingWindowBatchTest,
	"CoreCombat.Prediction.Batching.SlidingWindowAndStopAttack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PredictionSlidingWindowBatchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_PredictionLedger Ledger;
	constexpr uint32 SessionId = 777;

	// Client records 4 shots for session 777
	for (uint32 Idx = 0; Idx < 4; ++Idx)
	{
		FCCB_PredictedShotCommand Cmd;
		Cmd.Request.ClientSequence = Ledger.AllocateNextSequence();
		Cmd.Request.FireSessionId = SessionId;
		Cmd.Request.ShotIndexInSession = Idx;
		Cmd.Request.ClientWorldTimeSeconds = 10.0 + (Idx * 0.1);
		Cmd.PredictedAmmoCost = 1;
		Ledger.RecordPredictedCommand(Cmd);
	}

	// 1. Initial window contains all 4 unacked shots
	FCCB_ShotBatch Batch1 = Ledger.BuildUnackedShotBatch(SessionId, 8);
	TestEqual(TEXT("Batch contains 4 unacked shots"), Batch1.Shots.Num(), 4);
	TestEqual(TEXT("Batch FireSessionId matches"), Batch1.FireSessionId, SessionId);
	TestEqual(TEXT("Batch first shot index is 0"), Batch1.Shots[0].ShotIndexInSession, 0u);
	TestEqual(TEXT("Batch last shot index is 3"), Batch1.Shots[3].ShotIndexInSession, 3u);

	// 2. Server acks shots 0 and 1 via AcknowledgeSessionShot
	Ledger.AcknowledgeSessionShot(SessionId, 1);
	TestEqual(TEXT("Pending count after session ack(1) is 2"), Ledger.GetPendingCount(), 2);

	// 3. Next sliding window contains only unacked shots 2 and 3
	FCCB_ShotBatch Batch2 = Ledger.BuildUnackedShotBatch(SessionId, 8);
	TestEqual(TEXT("Sliding window extracted exactly 2 unacked shots"), Batch2.Shots.Num(), 2);
	TestEqual(TEXT("Sliding window starts with shot 2"), Batch2.Shots[0].ShotIndexInSession, 2u);
	TestEqual(TEXT("Sliding window ends with shot 3"), Batch2.Shots[1].ShotIndexInSession, 3u);

	// 4. Verify MaxShots cap (e.g. MaxShots = 1 returns only the latest 1 shot)
	FCCB_ShotBatch CappedBatch = Ledger.BuildUnackedShotBatch(SessionId, 1);
	TestEqual(TEXT("Capped batch respects MaxShots limit of 1"), CappedBatch.Shots.Num(), 1);
	TestEqual(TEXT("Capped batch contains latest shot (shot 3)"), CappedBatch.Shots[0].ShotIndexInSession, 3u);

	return true;
}

// ================================================================================================
// TEST 8: Character & PredictionLedger — Ammo Snapshot Stability Verification
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PredictionAmmoSnapshotStabilityTest,
	"CoreCombat.Prediction.Character.AmmoSnapshotStability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PredictionAmmoSnapshotStabilityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Verify the exact mathematical invariant utilized by ACCB_ProvingGroundsCharacter::OnRep_ReplicatedAmmoSnapshot
	FCCB_PredictionLedger Ledger;

	// Initial full magazine: 30 rounds
	int32 ClientPredictedMagazine = 30;

	// Client predicts Shot 1: Cost 1 -> Predicted = 29
	FCCB_PredictedShotCommand Cmd1;
	Cmd1.Request.ClientSequence = Ledger.AllocateNextSequence(); // Seq 1
	Cmd1.PredictedAmmoCost = 1;
	Ledger.RecordPredictedCommand(Cmd1);
	ClientPredictedMagazine -= Cmd1.PredictedAmmoCost;
	TestEqual(TEXT("Client predicted ammo is 29"), ClientPredictedMagazine, 29);

	// Client predicts Shot 2: Cost 1 -> Predicted = 28
	FCCB_PredictedShotCommand Cmd2;
	Cmd2.Request.ClientSequence = Ledger.AllocateNextSequence(); // Seq 2
	Cmd2.PredictedAmmoCost = 1;
	Ledger.RecordPredictedCommand(Cmd2);
	ClientPredictedMagazine -= Cmd2.PredictedAmmoCost;
	TestEqual(TEXT("Client predicted ammo is 28"), ClientPredictedMagazine, 28);

	// Server replicates snapshot from processing Shot 1:
	// Server Authoritative Magazine = 29, Acked Seq = 1
	FCCB_WeaponResourceSnapshot ReplicatedSnapshot;
	ReplicatedSnapshot.bHasMagazine = true;
	ReplicatedSnapshot.MagazineCapacity = 30;
	ReplicatedSnapshot.MagazineRounds = 29; // Server processed 1 shot
	ReplicatedSnapshot.ReserveRounds = 90;

	// Server ACK arrives -> prunes Seq 1 from ledger
	Ledger.AcknowledgeSequence(1);

	// OnRep executes: ReconciledMag = ReplicatedMag - UnackedAmmoCost
	const int32 UnackedCost = Ledger.GetTotalUnackedAmmoCost();
	TestEqual(TEXT("Unacked cost for remaining Shot 2 is 1"), UnackedCost, 1);

	const int32 ReconciledMagazine = FMath::Max(0, ReplicatedSnapshot.MagazineRounds - UnackedCost);
	TestEqual(TEXT("Reconciled magazine strictly matches client predicted (28) — Zero Pop!"),
		ReconciledMagazine, ClientPredictedMagazine);

	// Server replicates snapshot from processing Shot 2:
	ReplicatedSnapshot.MagazineRounds = 28;
	Ledger.AcknowledgeSequence(2);

	const int32 UnackedCostFinal = Ledger.GetTotalUnackedAmmoCost();
	TestEqual(TEXT("Final unacked cost is 0"), UnackedCostFinal, 0);

	const int32 FinalReconciledMagazine = FMath::Max(0, ReplicatedSnapshot.MagazineRounds - UnackedCostFinal);
	TestEqual(TEXT("Final reconciled magazine matches 28 without pop"), FinalReconciledMagazine, 28);

	return true;
}

// ================================================================================================
// CHALLENGE TEST 1: Sequence Wraparound (uint16 boundary 65535 -> 0)
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PredictionChallengerWraparoundTest,
	"CoreCombat.Prediction.Challenger.SequenceWraparound",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PredictionChallengerWraparoundTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_PredictionLedger Ledger;

	// Set baseline at sequence 65535
	FCCB_AuthoritativeCombatState StateAt65535;
	StateAt65535.LastProcessedClientSequence = 65535;
	StateAt65535.AuthoritativeMagazineRounds = 30;
	Ledger.SetAuthoritativeState(StateAt65535);

	// Client records wrapped sequence 0 and sequence 1
	FCCB_PredictedShotCommand WrappedCmd0;
	WrappedCmd0.Request.ClientSequence = 0;
	WrappedCmd0.PredictedAmmoCost = 1;
	Ledger.RecordPredictedCommand(WrappedCmd0);

	FCCB_PredictedShotCommand WrappedCmd1;
	WrappedCmd1.Request.ClientSequence = 1;
	WrappedCmd1.PredictedAmmoCost = 1;
	Ledger.RecordPredictedCommand(WrappedCmd1);
	TestEqual(TEXT("Ledger has 2 pending commands across wraparound boundary"), Ledger.GetPendingCount(), 2);

	// Server processes sequence 0 and replies
	FCCB_AuthoritativeCombatState ServerStateAt0;
	ServerStateAt0.LastProcessedClientSequence = 0;
	ServerStateAt0.AuthoritativeMagazineRounds = 29;

	Ledger.ReconcileWithServerState(
		ServerStateAt0,
		[](FGameplayTag) -> const UCCB_AttackDefinition* { return nullptr; },
		[](FGameplayTag) -> const UCCB_HitscanTargetingModule* { return nullptr; });

	const bool bReconciledWrappedSequence = (Ledger.GetLastAuthoritativeState().LastProcessedClientSequence == 0);
	TestTrue(TEXT("Wraparound sequence 0 should update authoritative state from 65535"), bReconciledWrappedSequence);
	TestEqual(TEXT("Sequence 0 was pruned, leaving Sequence 1 pending"), Ledger.GetPendingCount(), 1);
	TestNotNull(TEXT("Sequence 1 is still pending"), Ledger.FindCommandBySequence(1));

	// Test stale server packet rejection: Server packet at 65535 arriving after 0 is rejected
	FCCB_AuthoritativeCombatState StaleServerState65535;
	StaleServerState65535.LastProcessedClientSequence = 65535;
	StaleServerState65535.AuthoritativeMagazineRounds = 999;
	Ledger.ReconcileWithServerState(
		StaleServerState65535,
		[](FGameplayTag) -> const UCCB_AttackDefinition* { return nullptr; },
		[](FGameplayTag) -> const UCCB_HitscanTargetingModule* { return nullptr; });

	TestEqual(TEXT("Stale server state at 65535 was rejected, sequence remains 0"),
		Ledger.GetLastAuthoritativeState().LastProcessedClientSequence, 0u);
	TestEqual(TEXT("Authoritative magazine was not corrupted by stale state"),
		Ledger.GetLastAuthoritativeState().AuthoritativeMagazineRounds, 29);

	return true;
}

// ================================================================================================
// ================================================================================================
// CHALLENGE TEST 2: Duplicate Command Excision and Replay Leak
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PredictionChallengerDuplicateExcisionTest,
	"CoreCombat.Prediction.Challenger.DuplicateExcisionAndReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PredictionChallengerDuplicateExcisionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedTestWorld ScopedWorld(TEXT("CCB_PredictionTest"));
	TestTrue(TEXT("Transient World created successfully"), ScopedWorld.IsValid());
	if (!ScopedWorld.IsValid()) return false;
	UWorld* World = ScopedWorld.World;

	AActor* Actor1 = World->SpawnActor<AActor>(AActor::StaticClass());
	AActor* Actor2 = World->SpawnActor<AActor>(AActor::StaticClass());
	AActor* Actor3 = World->SpawnActor<AActor>(AActor::StaticClass());
	TestNotNull(TEXT("Actor1 spawned"), Actor1);
	TestNotNull(TEXT("Actor2 spawned"), Actor2);
	TestNotNull(TEXT("Actor3 spawned"), Actor3);

	FCCB_PredictionLedger Ledger;
	FCCB_AuthoritativeCombatState Baseline;
	Baseline.AuthoritativeMagazineRounds = 30;
	Ledger.SetAuthoritativeState(Baseline);

	// Simulating the double-recording produced by CCB_CombatComponent::PredictLocalAttack (lines 1509 & 1554):
	// Entry 1: Command with Actor1
	FCCB_PredictedShotCommand Cmd1;
	Cmd1.Request.ClientSequence = 1;
	Cmd1.PredictedAmmoCost = 1;
	Cmd1.CosmeticActor = Actor1;
	Ledger.RecordPredictedCommand(Cmd1);

	// Entry 2: Command with duplicate sequence 1 and new Actor2
	FCCB_PredictedShotCommand FullCmd;
	FullCmd.Request.ClientSequence = 1;
	FullCmd.Request.FireSessionId = 100;
	FullCmd.Request.ShotIndexInSession = 0;
	FullCmd.PredictedAmmoCost = 1;
	FullCmd.CosmeticActor = Actor2;
	Ledger.RecordPredictedCommand(FullCmd);

	TestEqual(TEXT("Deduplication prevents second entry with same sequence"), Ledger.GetPendingCount(), 1);
	TestEqual(TEXT("Unacked ammo cost is single (1 round) after deduplication"), Ledger.GetTotalUnackedAmmoCost(), 1);
	TestTrue(TEXT("Old cosmetic actor (Actor1) is destroyed upon duplicate in-place replacement"), !IsValid(Actor1) || Actor1->IsActorBeingDestroyed());
	TestTrue(TEXT("New cosmetic actor (Actor2) remains valid"), IsValid(Actor2) && !Actor2->IsActorBeingDestroyed());

	// Manually inject duplicate entry with Actor3 to test multi-entry rollback excision defense-in-depth
	FCCB_PredictedShotCommand ForcedCmd = FullCmd;
	ForcedCmd.CosmeticActor = Actor3;
	Ledger.GetPendingCommands().Add(ForcedCmd);
	TestEqual(TEXT("Forced duplicate creates 2 entries"), Ledger.GetPendingCount(), 2);

	// Server rejects Sequence 1: RollbackRejectedCommand should excise ALL entries for Sequence 1
	Ledger.RollbackRejectedCommand(
		1,
		[](FGameplayTag) -> const UCCB_AttackDefinition* { return nullptr; },
		[](FGameplayTag) -> const UCCB_HitscanTargetingModule* { return nullptr; });

	// Defense-in-depth: all entries for sequence 1 excised
	const int32 RemainingPending = Ledger.GetPendingCount();
	TestEqual(TEXT("All instances of rejected sequence 1 should be excised (expected 0)"), RemainingPending, 0);
	TestTrue(TEXT("Actor2 destroyed upon rollback excision"), !IsValid(Actor2) || Actor2->IsActorBeingDestroyed());
	TestTrue(TEXT("Actor3 destroyed upon rollback excision"), !IsValid(Actor3) || Actor3->IsActorBeingDestroyed());

	return true;
}

// ================================================================================================
// CHALLENGE TEST 3: Queue Bounding Behavior
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PredictionChallengerQueueBoundingTest,
	"CoreCombat.Prediction.Challenger.QueueBoundingBehavior",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PredictionChallengerQueueBoundingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedTestWorld ScopedWorld(TEXT("CCB_PredictionTest"));
	TestTrue(TEXT("Transient World created successfully"), ScopedWorld.IsValid());
	if (!ScopedWorld.IsValid()) return false;
	UWorld* World = ScopedWorld.World;

	AActor* OldestCosmetic = World->SpawnActor<AActor>(AActor::StaticClass());
	TestNotNull(TEXT("Oldest cosmetic actor spawned"), OldestCosmetic);

	FCCB_PredictionLedger Ledger;

	// Fill ledger with 128 commands
	for (uint32 i = 0; i < 128; ++i)
	{
		FCCB_PredictedShotCommand Cmd;
		Cmd.Request.ClientSequence = i;
		if (i == 0) Cmd.CosmeticActor = OldestCosmetic;
		Ledger.RecordPredictedCommand(Cmd);
	}
	TestEqual(TEXT("Ledger has reached MaxTrackedCommands (128)"), Ledger.GetPendingCount(), 128);
	TestTrue(TEXT("Oldest cosmetic actor remains alive while within capacity"), IsValid(OldestCosmetic) && !OldestCosmetic->IsActorBeingDestroyed());

	// Add 129th command
	FCCB_PredictedShotCommand ExtraCmd;
	ExtraCmd.Request.ClientSequence = 128;
	Ledger.RecordPredictedCommand(ExtraCmd);

	TestEqual(TEXT("Queue properly bounded to 128 commands"), Ledger.GetPendingCount(), 128);
	TestNull(TEXT("Oldest command sequence 0 was evicted"), Ledger.FindCommandBySequence(0));
	TestNotNull(TEXT("Newest command sequence 128 is present"), Ledger.FindCommandBySequence(128));
	TestTrue(TEXT("Oldest cosmetic actor was destroyed on queue overflow"), !IsValid(OldestCosmetic) || OldestCosmetic->IsActorBeingDestroyed());

	return true;
}

// ================================================================================================
// TEST: Trailing Shot Session ACK Pruning & Multi-Session Isolation
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PredictionTrailingShotAckPruningTest,
	"CoreCombat.Prediction.Ledger.TrailingShotAckPruning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PredictionTrailingShotAckPruningTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_PredictionLedger Ledger;

	// Simulate Session 1 (shots 0, 1)
	FCCB_PredictedShotCommand CmdS1_0;
	CmdS1_0.Request.ClientSequence = 1;
	CmdS1_0.Request.FireSessionId = 100;
	CmdS1_0.Request.ShotIndexInSession = 0;
	CmdS1_0.PredictedAmmoCost = 1;
	Ledger.RecordPredictedCommand(CmdS1_0);

	FCCB_PredictedShotCommand CmdS1_1;
	CmdS1_1.Request.ClientSequence = 2;
	CmdS1_1.Request.FireSessionId = 100;
	CmdS1_1.Request.ShotIndexInSession = 1;
	CmdS1_1.PredictedAmmoCost = 1;
	Ledger.RecordPredictedCommand(CmdS1_1);

	// Simulate rapid trigger re-press: Session 2 (shots 0, 1)
	FCCB_PredictedShotCommand CmdS2_0;
	CmdS2_0.Request.ClientSequence = 3;
	CmdS2_0.Request.FireSessionId = 101;
	CmdS2_0.Request.ShotIndexInSession = 0;
	CmdS2_0.PredictedAmmoCost = 1;
	Ledger.RecordPredictedCommand(CmdS2_0);

	FCCB_PredictedShotCommand CmdS2_1;
	CmdS2_1.Request.ClientSequence = 4;
	CmdS2_1.Request.FireSessionId = 101;
	CmdS2_1.Request.ShotIndexInSession = 1;
	CmdS2_1.PredictedAmmoCost = 1;
	Ledger.RecordPredictedCommand(CmdS2_1);

	TestEqual(TEXT("Total pending commands recorded across 2 sessions"), Ledger.GetPendingCount(), 4);
	TestEqual(TEXT("Total unacked ammo across 2 sessions"), Ledger.GetTotalUnackedAmmoCost(), 4);

	// Trailing ACK for Session 100 arrives while Session 101 is already active
	Ledger.AcknowledgeSessionShotIndex(100, 1);

	TestEqual(TEXT("Trailing ACK prunes all Session 100 shots"), Ledger.GetPendingCount(), 2);
	TestEqual(TEXT("Unacked ammo drops by 2"), Ledger.GetTotalUnackedAmmoCost(), 2);
	TestNull(TEXT("Session 100 Shot 0 pruned"), Ledger.FindCommandBySequence(1));
	TestNull(TEXT("Session 100 Shot 1 pruned"), Ledger.FindCommandBySequence(2));
	TestNotNull(TEXT("Session 101 Shot 0 preserved"), Ledger.FindCommandBySequence(3));
	TestNotNull(TEXT("Session 101 Shot 1 preserved"), Ledger.FindCommandBySequence(4));

	// Trailing ACK for Session 101 arrives
	Ledger.AcknowledgeSessionShotIndex(101, 1);
	TestEqual(TEXT("Trailing ACK prunes all Session 101 shots"), Ledger.GetPendingCount(), 0);
	TestEqual(TEXT("Unacked ammo reaches 0"), Ledger.GetTotalUnackedAmmoCost(), 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
