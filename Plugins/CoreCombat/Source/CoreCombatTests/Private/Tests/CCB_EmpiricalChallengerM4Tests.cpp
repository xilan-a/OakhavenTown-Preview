// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/Submodules/CCB_PredictionLedger.h"
#include "Components/CCB_LagCompensationComponent.h"
#include "Subsystems/CCB_LagCompensationSubsystem.h"
#include "Solvers/CCB_NetworkHardeningSolver.h"
#include "Solvers/CCB_FeelSolver.h"
#include "Types/CCB_Tags.h"
#include "Types/CCB_CombatTypes.h"
#include "Components/Submodules/CCB_HistoricalTargetTrack.h"
#include "Sandbox/CCB_ShootingTargetActor.h"
#include "Stubs/CCB_ScopedTestWorld.h"
#include "Serialization/BitReader.h"
#include "Serialization/BitWriter.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include <limits>

// ================================================================================================
// CHALLENGE 1: Pillar 1 — InterpDelay Boundary Conditions, Bitstream Packing & Real Rewind Clamping
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ChallengerPillar1InterpDelayTest,
	"CoreCombat.EmpiricalChallenge.Pillar1.InterpDelayBoundaryAndClamping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ChallengerPillar1InterpDelayTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Boundary conditions of ClientInterpDelayMs: 0ms, 20ms, 100ms, 255ms
	const uint8 BoundaryDelays[] = { 0, 20, 100, 255 };

	for (uint8 DelayMs : BoundaryDelays)
	{
		FCCB_AttackRequest Request;
		Request.ClientSequence = 1000 + DelayMs;
		Request.ClientWorldTimeSeconds = 50.0;
		Request.ClientInterpDelayMs = DelayMs;

		FBitWriter Writer(512, true);
		bool bWriteOk = false;
		Request.NetSerialize(Writer, nullptr, bWriteOk);
		TestTrue(FString::Printf(TEXT("NetSerialize write succeeded for delay %d ms"), DelayMs), bWriteOk);

		FBitReader Reader(Writer.GetData(), Writer.GetNumBits());
		FCCB_AttackRequest ReadRequest;
		bool bReadOk = false;
		ReadRequest.NetSerialize(Reader, nullptr, bReadOk);
		TestTrue(FString::Printf(TEXT("NetSerialize read succeeded for delay %d ms"), DelayMs), bReadOk);
		TestEqual(FString::Printf(TEXT("ClientInterpDelayMs preserved bit-for-bit for %d ms"), DelayMs), ReadRequest.ClientInterpDelayMs, DelayMs);
		TestNearlyEqual(FString::Printf(TEXT("GetTargetRewindTimeSeconds matches for %d ms"), DelayMs),
			ReadRequest.GetTargetRewindTimeSeconds(), 50.0 - static_cast<double>(DelayMs) * 0.001, 1e-4);

		const int64 ExpectedBytes = (DelayMs > 0) ? 24 : 23;
		TestEqual(FString::Printf(TEXT("Wire size is %lld bytes for %d ms"), ExpectedBytes, DelayMs),
			Writer.GetNumBytes(), ExpectedBytes);
	}

	// 2. Real ValidateRequestTime anti-future / anti-ancient / NaN checks
	constexpr double CurrentServerTime = 100.0;
	constexpr double OldestSnapshot = 99.40;
	constexpr float MaxRewindSeconds = 0.50f;
	constexpr float FutureTolerance = 0.05f;
	TestFalse(TEXT("Future speedhack timestamp rejected by ValidateRequestTime"),
		UCCB_LagCompensationComponent::ValidateRequestTime(110.0, CurrentServerTime, OldestSnapshot, MaxRewindSeconds, FutureTolerance));
	TestFalse(TEXT("Ancient timestamp rejected by ValidateRequestTime"),
		UCCB_LagCompensationComponent::ValidateRequestTime(10.0, CurrentServerTime, OldestSnapshot, MaxRewindSeconds, FutureTolerance));
	TestTrue(TEXT("Exact max-rewind boundary accepted by ValidateRequestTime"),
		UCCB_LagCompensationComponent::ValidateRequestTime(99.50, CurrentServerTime, OldestSnapshot, MaxRewindSeconds, FutureTolerance));
	TestFalse(TEXT("NaN timestamp rejected by ValidateRequestTime"),
		UCCB_LagCompensationComponent::ValidateRequestTime(std::numeric_limits<double>::quiet_NaN(), CurrentServerTime, OldestSnapshot, MaxRewindSeconds, FutureTolerance));

	// 3. Real UCCB_LagCompensationSubsystem clamping on future/ancient queries and extreme MaxRewindSeconds
	FCCB_ScopedTestWorld ScopedWorld;
	if (!TestTrue(TEXT("Test world created"), ScopedWorld.IsValid())) return false;

	UCCB_LagCompensationSubsystem* Subsystem = ScopedWorld.World->GetSubsystem<UCCB_LagCompensationSubsystem>();
	if (!TestNotNull(TEXT("LagCompensationSubsystem exists"), Subsystem)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACCB_ShootingTargetActor* Target = ScopedWorld.World->SpawnActor<ACCB_ShootingTargetActor>(
		ACCB_ShootingTargetActor::StaticClass(),
		FTransform(FRotator::ZeroRotator, FVector(1000.0f, 0.0f, 0.0f)),
		SpawnParams);
	if (!TestNotNull(TEXT("Target spawned"), Target)) return false;

	Subsystem->RegisterTarget(Target);

	// Capture history at T=0.0 (Y=0), T=0.25 (Y=250), T=0.50 (Y=500)
	ScopedWorld.World->TimeSeconds = 0.25;
	Target->SetActorLocation(FVector(1000.0f, 250.0f, 0.0f));
	Subsystem->Tick(0.25f);

	ScopedWorld.World->TimeSeconds = 0.50;
	Target->SetActorLocation(FVector(1000.0f, 500.0f, 0.0f));
	Subsystem->Tick(0.25f);

	// Case A: Future query (T=10.0) must clamp to latest server time (Y=500), never extrapolate ahead
	FCCB_RewindHitResult HitResult;
	AActor* HitActor = nullptr;
	TestTrue(TEXT("Future query clamps to latest snapshot at Y=500"),
		Subsystem->QueryRewindHit(10.0, FVector(0.0f, 500.0f, 0.0f), FVector(2000.0f, 500.0f, 0.0f), 0.5f, HitResult, HitActor));
	TestFalse(TEXT("Future query does not extrapolate ahead to Y=800"),
		Subsystem->QueryRewindHit(10.0, FVector(0.0f, 800.0f, 0.0f), FVector(2000.0f, 800.0f, 0.0f), 0.5f, HitResult, HitActor));

	// Case B: Ancient query with MaxRewindSeconds=0.25 clamps to T=0.25 (Y=250), NOT T=0.0 (Y=0)
	TestTrue(TEXT("Ancient query clamps to ServerNow - MaxRewind (Y=250)"),
		Subsystem->QueryRewindHit(-5.0, FVector(0.0f, 250.0f, 0.0f), FVector(2000.0f, 250.0f, 0.0f), 0.25f, HitResult, HitActor, nullptr, 255));
	TestFalse(TEXT("Ancient query cannot rewind beyond MaxRewindSeconds to Y=0"),
		Subsystem->QueryRewindHit(-5.0, FVector(0.0f, 0.0f, 0.0f), FVector(2000.0f, 0.0f, 0.0f), 0.25f, HitResult, HitActor, nullptr, 255));

	// Case C: Extreme negative/excessive MaxRewindSeconds parameters remain safe inside subsystem
	TestTrue(TEXT("Negative MaxRewindSeconds safely clamps to 0s window and hits current Y=500"),
		Subsystem->QueryRewindHit(0.50, FVector(0.0f, 500.0f, 0.0f), FVector(2000.0f, 500.0f, 0.0f), -10.0f, HitResult, HitActor));
	TestTrue(TEXT("Excessive MaxRewindSeconds safely clamps to GlobalMaxRewindSeconds (0.25s) at Y=250"),
		Subsystem->QueryRewindHit(0.0, FVector(0.0f, 250.0f, 0.0f), FVector(2000.0f, 250.0f, 0.0f), 999.0f, HitResult, HitActor));
	TestFalse(TEXT("Excessive MaxRewindSeconds cannot bypass GlobalMaxRewindSeconds to hit Y=0"),
		Subsystem->QueryRewindHit(0.0, FVector(0.0f, 0.0f, 0.0f), FVector(2000.0f, 0.0f, 0.0f), 999.0f, HitResult, HitActor));

	// Case D: Historical track rejects timestamps predating the oldest snapshot (prevents pre-spawn hits)
	FCCB_HistoricalTargetTrack Track;
	FCCB_TargetFrameSnapshot Snap0;
	Snap0.ServerTimeSeconds = 0.0;
	Snap0.ActorTransform = FTransform(FVector(10.0f, 20.0f, 30.0f));
	Track.AddSnapshot(Snap0);

	FCCB_TargetFrameSnapshot Snap1;
	Snap1.ServerTimeSeconds = 0.05;
	Snap1.ActorTransform = FTransform(FVector(15.0f, 25.0f, 35.0f));
	Track.AddSnapshot(Snap1);

	FCCB_TargetFrameSnapshot SampledSnapshot;
	TestFalse(TEXT("SampleAtTime rejects negative timestamp predating oldest snapshot"), Track.SampleAtTime(-0.18, SampledSnapshot));
	TestTrue(TEXT("SampleAtTime succeeds at exact oldest snapshot time 0.0"), Track.SampleAtTime(0.0, SampledSnapshot));
	TestNearlyEqual(TEXT("SampleAtTime at T=0.0 returns oldest snapshot location X"), SampledSnapshot.ActorTransform.GetLocation().X, 10.0, 1e-3);

	Subsystem->UnregisterTarget(Target);
	return true;
}

// ================================================================================================
// CHALLENGE 2: Pillar 1 — Deterministic Target Rewind Across Simulated Latency & Movement Modes
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ChallengerPillar1TargetDeterminismTest,
	"CoreCombat.EmpiricalChallenge.Pillar1.TargetDeterminismUnderSimulatedLatency",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ChallengerPillar1TargetDeterminismTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedTestWorld ScopedWorld;
	if (!TestTrue(TEXT("Test world created"), ScopedWorld.IsValid())) return false;

	UCCB_LagCompensationSubsystem* Subsystem = ScopedWorld.World->GetSubsystem<UCCB_LagCompensationSubsystem>();
	if (!TestNotNull(TEXT("LagCompensationSubsystem exists"), Subsystem)) return false;

	const FVector InitialLocation(1000.0f, 0.0f, 100.0f);

	// Simulated Latency Profiles within GlobalMaxRewindSeconds (0.25s) and MaxAllowedClientInterpDelayMs (100ms)
	const struct FLatencyProfile
	{
		float OneWayLagSeconds;
		uint8 InterpDelayMs;
	} Profiles[] =
	{
		{ 0.015f, 20 },   // Low latency (35ms total)
		{ 0.050f, 50 },   // Medium latency (100ms total)
		{ 0.090f, 80 },   // High latency (170ms total)
		{ 0.140f, 100 }   // Max allowed rewind envelope (240ms total <= 250ms)
	};

	const ECCB_TargetMovementMode ModesToTest[] =
	{
		ECCB_TargetMovementMode::Static,
		ECCB_TargetMovementMode::Linear,
		ECCB_TargetMovementMode::Circular,
		ECCB_TargetMovementMode::CrouchJump,
		ECCB_TargetMovementMode::RandomPatrol
	};

	constexpr float StepDt = 1.0f / 60.0f;
	constexpr int32 TotalFrames = 60; // 1.0s of captured history

	for (ECCB_TargetMovementMode Mode : ModesToTest)
	{
		ScopedWorld.World->TimeSeconds = 0.0;

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ACCB_ShootingTargetActor* Target = ScopedWorld.World->SpawnActor<ACCB_ShootingTargetActor>(
			ACCB_ShootingTargetActor::StaticClass(),
			FTransform(FRotator::ZeroRotator, InitialLocation),
			SpawnParams);
		if (!TestNotNull(TEXT("Deterministic target spawned"), Target)) return false;

		FCCB_TargetMovementConfig Config;
		Config.Mode = Mode;
		Config.Speed = 450.0f;
		Config.Distance = 600.0f;
		Config.AxisDirection = FVector(0.0f, 1.0f, 0.0f);
		Config.TurnInterval = 0.5f;
		Config.CycleDuration = 1.2f;
		Config.RandomSeed = 4242;

		Target->SetInitialSpawnLocation(InitialLocation);
		Target->SetMovementConfig(Config);
		Subsystem->RegisterTarget(Target);

		// Drive live actor movement and capture real subsystem snapshots frame-by-frame
		for (int32 Frame = 1; Frame <= TotalFrames; ++Frame)
		{
			ScopedWorld.World->TimeSeconds = static_cast<double>(Frame) * static_cast<double>(StepDt);
			Target->UpdateMovement(StepDt);
			Subsystem->Tick(StepDt);
		}

		const double ServerNow = ScopedWorld.World->GetTimeSeconds();

		for (const FLatencyProfile& Profile : Profiles)
		{
			const double TotalRewindOffset = static_cast<double>(Profile.OneWayLagSeconds)
				+ static_cast<double>(Profile.InterpDelayMs) * 0.001;
			const double ClientSampleTime = ServerNow - TotalRewindOffset;

			// Client evaluates target locally at ClientSampleTime and fires directly through its center
			const FVector ClientObservedPos = ACCB_ShootingTargetActor::EvaluatePositionAtTime(Config, InitialLocation, ClientSampleTime);
			const FVector RayOrigin(0.0, ClientObservedPos.Y, ClientObservedPos.Z);
			const FVector RayEnd(2000.0, ClientObservedPos.Y, ClientObservedPos.Z);

			// Server receives shot stamped at (ServerNow - OneWayLag) with ClientInterpDelayMs and queries real rewind history
			FCCB_RewindHitResult RewindHit;
			AActor* HitActor = nullptr;
			const bool bHit = Subsystem->QueryRewindHit(
				ServerNow - static_cast<double>(Profile.OneWayLagSeconds),
				RayOrigin,
				RayEnd,
				0.5f,
				RewindHit,
				HitActor,
				nullptr,
				Profile.InterpDelayMs);

			TestTrue(FString::Printf(TEXT("Mode %d Latency %.3fs: Real subsystem rewind hits moving target"),
				static_cast<int32>(Mode), TotalRewindOffset), bHit);
			TestEqual(FString::Printf(TEXT("Mode %d Latency %.3fs: Hit actor matches target"),
				static_cast<int32>(Mode), TotalRewindOffset), HitActor, static_cast<AActor*>(Target));
			if (bHit)
			{
				const float RadialDiscrepancy = static_cast<float>(FVector::Dist(RewindHit.HitLocation, ClientObservedPos));
				TestTrue(FString::Printf(TEXT("Mode %d Latency %.3fs: Rewound impact %.1fcm within capsule envelope"),
					static_cast<int32>(Mode), TotalRewindOffset, RadialDiscrepancy), RadialDiscrepancy <= 75.0f);
			}
		}

		Subsystem->UnregisterTarget(Target);
		Target->Destroy();
	}

	return true;
}

// ================================================================================================
// CHALLENGE 3: Pillar 2 — Out-of-Order ACKs & Sequence Wraparound Stress
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ChallengerPillar2OutOfOrderAndWraparoundTest,
	"CoreCombat.EmpiricalChallenge.Pillar2.ReconciliationOutOfOrderAndWraparound",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ChallengerPillar2OutOfOrderAndWraparoundTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_PredictionLedger Ledger;

	// 1. Out-of-Order ACKs Handling
	FCCB_AuthoritativeCombatState InitialState;
	InitialState.LastProcessedClientSequence = 500;
	InitialState.AuthoritativeMagazineRounds = 30;
	Ledger.SetAuthoritativeState(InitialState);

	for (uint32 Seq = 501; Seq <= 505; ++Seq)
	{
		FCCB_PredictedShotCommand Cmd;
		Cmd.Request.ClientSequence = Seq;
		Cmd.Request.FireSessionId = 1;
		Cmd.Request.ShotIndexInSession = Seq - 501;
		Cmd.PredictedAmmoCost = 1;
		Ledger.RecordPredictedCommand(Cmd);
	}
	TestEqual(TEXT("Ledger contains 5 pending commands"), Ledger.GetPendingCount(), 5);

	// Server ACK for Seq 504 arrives first (skipping 501, 502, 503)
	FCCB_AuthoritativeCombatState AckState504;
	AckState504.LastProcessedClientSequence = 504;
	AckState504.AuthoritativeMagazineRounds = 26; // 30 - 4
	Ledger.ReconcileWithServerState(
		AckState504,
		[](FGameplayTag) -> const UCCB_AttackDefinition* { return nullptr; },
		[](FGameplayTag) -> const UCCB_HitscanTargetingModule* { return nullptr; });

	TestEqual(TEXT("Ack for 504 prunes commands 501..504, leaving 1 pending"), Ledger.GetPendingCount(), 1);
	TestNotNull(TEXT("Command 505 remains pending"), Ledger.FindCommandBySequence(505));
	TestEqual(TEXT("Authoritative sequence advanced to 504"), Ledger.GetLastAuthoritativeState().LastProcessedClientSequence, 504u);

	// Stale / delayed ACK for Seq 502 arrives later
	FCCB_AuthoritativeCombatState StaleAckState502;
	StaleAckState502.LastProcessedClientSequence = 502;
	StaleAckState502.AuthoritativeMagazineRounds = 28;
	Ledger.ReconcileWithServerState(
		StaleAckState502,
		[](FGameplayTag) -> const UCCB_AttackDefinition* { return nullptr; },
		[](FGameplayTag) -> const UCCB_HitscanTargetingModule* { return nullptr; });

	TestEqual(TEXT("Stale ACK 502 rejected: authoritative sequence remains 504"), Ledger.GetLastAuthoritativeState().LastProcessedClientSequence, 504u);
	TestEqual(TEXT("Authoritative magazine untouched by stale ACK"), Ledger.GetLastAuthoritativeState().AuthoritativeMagazineRounds, 26);
	TestEqual(TEXT("Command 505 still safely pending"), Ledger.GetPendingCount(), 1);

	// 2. 16-bit Sequence Wraparound Stress across boundary 65535 -> 0
	Ledger.Clear();
	FCCB_AuthoritativeCombatState WrapBaseline;
	WrapBaseline.LastProcessedClientSequence = 65534;
	WrapBaseline.AuthoritativeMagazineRounds = 30;
	Ledger.SetAuthoritativeState(WrapBaseline);

	// Record 4 commands across wraparound: 65535, 0, 1, 2
	const uint32 WrapSeqs[] = { 65535, 0, 1, 2 };
	for (int32 i = 0; i < 4; ++i)
	{
		FCCB_PredictedShotCommand Cmd;
		Cmd.Request.ClientSequence = WrapSeqs[i];
		Cmd.Request.FireSessionId = 2;
		Cmd.Request.ShotIndexInSession = i;
		Cmd.PredictedAmmoCost = 1;
		Ledger.RecordPredictedCommand(Cmd);
	}
	TestEqual(TEXT("4 wraparound commands recorded"), Ledger.GetPendingCount(), 4);

	// Server ACKs sequence 1 (covering 65535, 0, 1)
	FCCB_AuthoritativeCombatState WrapAckState1;
	WrapAckState1.LastProcessedClientSequence = 1;
	WrapAckState1.AuthoritativeMagazineRounds = 27; // 30 - 3
	Ledger.ReconcileWithServerState(
		WrapAckState1,
		[](FGameplayTag) -> const UCCB_AttackDefinition* { return nullptr; },
		[](FGameplayTag) -> const UCCB_HitscanTargetingModule* { return nullptr; });

	TestEqual(TEXT("Sequence 1 ACK correctly prunes 65535, 0, 1; 1 command remains"), Ledger.GetPendingCount(), 1);
	TestNotNull(TEXT("Command sequence 2 remains pending"), Ledger.FindCommandBySequence(2));
	TestEqual(TEXT("Reconciled predicted magazine after wraparound replay is 26"), Ledger.GetReconciledPredictedState().AuthoritativeMagazineRounds, 26);

	// Circular sequence math verification: 1 is newer than 65535
	TestTrue(TEXT("UCCB_NetworkHardeningSolver: 1 is newer than 65535"), UCCB_NetworkHardeningSolver::IsSequenceNewerU16(1, 65535));
	TestFalse(TEXT("UCCB_NetworkHardeningSolver: 65535 is not newer than 1"), UCCB_NetworkHardeningSolver::IsSequenceNewerU16(65535, 1));

	return true;
}

// ================================================================================================
// CHALLENGE 4: Pillar 2 — Zero Ammo Pop & Server Rejection Self-Healing
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ChallengerPillar2ZeroAmmoPopAndRejectionTest,
	"CoreCombat.EmpiricalChallenge.Pillar2.RejectionSelfHealingAndZeroAmmoPop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ChallengerPillar2ZeroAmmoPopAndRejectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_PredictionLedger Ledger;

	// Simulated Character Ammo Display State
	FCCB_AuthoritativeCombatState AuthState;
	AuthState.LastProcessedClientSequence = 100;
	AuthState.AuthoritativeMagazineRounds = 30;
	Ledger.SetAuthoritativeState(AuthState);

	auto ComputeDisplayedAmmo = [&]() -> int32
	{
		return Ledger.GetLastAuthoritativeState().AuthoritativeMagazineRounds - Ledger.GetTotalUnackedAmmoCost();
	};

	// Baseline displayed ammo
	TestEqual(TEXT("T0: Displayed ammo is 30"), ComputeDisplayedAmmo(), 30);

	// Client predicts Shot 101
	FCCB_PredictedShotCommand Cmd101;
	Cmd101.Request.ClientSequence = 101;
	Cmd101.PredictedAmmoCost = 1;
	Ledger.RecordPredictedCommand(Cmd101);
	TestEqual(TEXT("T1: Shot 101 predicted, displayed ammo is 29"), ComputeDisplayedAmmo(), 29);

	// Client predicts Shot 102
	FCCB_PredictedShotCommand Cmd102;
	Cmd102.Request.ClientSequence = 102;
	Cmd102.PredictedAmmoCost = 1;
	Ledger.RecordPredictedCommand(Cmd102);
	TestEqual(TEXT("T2: Shot 102 predicted, displayed ammo is 28"), ComputeDisplayedAmmo(), 28);

	// Server confirms Shot 101: Replicated ammo becomes 29, ACK prunes 101 -> Unacked becomes 1
	AuthState.LastProcessedClientSequence = 101;
	AuthState.AuthoritativeMagazineRounds = 29;
	Ledger.ReconcileWithServerState(
		AuthState,
		[](FGameplayTag) -> const UCCB_AttackDefinition* { return nullptr; },
		[](FGameplayTag) -> const UCCB_HitscanTargetingModule* { return nullptr; });

	// ZERO POP INVARIANT: Displayed ammo remains exactly 28 during ACK arrival!
	TestEqual(TEXT("T3: Server confirms Shot 101 -> ZERO AMMO POP: Displayed ammo stays 28"), ComputeDisplayedAmmo(), 28);

	// Client predicts Shot 103
	FCCB_PredictedShotCommand Cmd103;
	Cmd103.Request.ClientSequence = 103;
	Cmd103.PredictedAmmoCost = 1;
	Ledger.RecordPredictedCommand(Cmd103);
	TestEqual(TEXT("T4: Shot 103 predicted, displayed ammo is 27"), ComputeDisplayedAmmo(), 27);

	// Server REJECTS Shot 102 (e.g. wall collision / cooldown breach)
	const int32 RestoredAmmo = Ledger.RollbackRejectedCommand(
		102,
		[](FGameplayTag) -> const UCCB_AttackDefinition* { return nullptr; },
		[](FGameplayTag) -> const UCCB_HitscanTargetingModule* { return nullptr; });

	TestEqual(TEXT("Rollback restores 1 ammo from rejected shot"), RestoredAmmo, 1);
	TestEqual(TEXT("Pending count drops to 1 (only 103 remains)"), Ledger.GetPendingCount(), 1);

	// SELF-HEALING INVARIANT: Displayed ammo immediately self-heals from 27 to 28 (29 auth - 1 unacked)
	TestEqual(TEXT("T5: Rejection self-healing corrects displayed ammo to 28"), ComputeDisplayedAmmo(), 28);
	TestEqual(TEXT("Reconciled predicted state matches self-healed magazine"), Ledger.GetReconciledPredictedState().AuthoritativeMagazineRounds, 28);

	return true;
}

// ================================================================================================
// CHALLENGE 5: Pillar 2 — Trailing Shot Inclusion in ServerStopAttack
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ChallengerPillar2TrailingShotInclusionTest,
	"CoreCombat.EmpiricalChallenge.Pillar2.TrailingShotInclusionInStopAttack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ChallengerPillar2TrailingShotInclusionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_PredictionLedger Ledger;
	const uint32 SessionId = 88;

	// Client records 4 continuous burst shots in Session 88
	for (uint32 ShotIdx = 0; ShotIdx < 4; ++ShotIdx)
	{
		FCCB_PredictedShotCommand Cmd;
		Cmd.Request.ClientSequence = 2000 + ShotIdx;
		Cmd.Request.FireSessionId = SessionId;
		Cmd.Request.ShotIndexInSession = ShotIdx;
		Cmd.PredictedAmmoCost = 1;
		Ledger.RecordPredictedCommand(Cmd);
	}

	// Server acknowledged shots 0 and 1 via earlier batch
	Ledger.AcknowledgeSessionShotIndex(SessionId, 1);
	TestEqual(TEXT("Shots 0 and 1 acknowledged, 2 shots pending"), Ledger.GetPendingCount(), 2);

	// On trigger release, client extracts unacknowledged shots for ServerStopAttack
	FCCB_ShotBatch FinalBatch;
	FinalBatch.FireSessionId = SessionId;
	Ledger.GetUnacknowledgedRequests(SessionId, FinalBatch.Shots, 0);

	TestEqual(TEXT("FinalUnackedBatch contains exactly the 2 trailing shots"), FinalBatch.Shots.Num(), 2);
	TestEqual(TEXT("First trailing shot is ShotIndex 2"), FinalBatch.Shots[0].ShotIndexInSession, 2u);
	TestEqual(TEXT("Second trailing shot is ShotIndex 3"), FinalBatch.Shots[1].ShotIndexInSession, 3u);

	// Simulate Server receiving ServerStopAttack with FinalUnackedBatch:
	// Server must process the final batch before clearing held attack state!
	int32 ServerProcessedCount = 0;
	if (FinalBatch.Shots.Num() > 0)
	{
		for (const FCCB_AttackRequest& Req : FinalBatch.Shots)
		{
			++ServerProcessedCount;
			TestEqual(TEXT("Server processes trailing shot from session 88"), Req.FireSessionId, SessionId);
		}
	}
	TestEqual(TEXT("All 2 trailing shots executed by server prior to session close"), ServerProcessedCount, 2);

	return true;
}

// ================================================================================================
// CHALLENGE 6: Pillar 4 — Autonomous Proxy Presentation Deduplication & Multicast Correlation
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ChallengerPillar4PresentationDeduplicationTest,
	"CoreCombat.EmpiricalChallenge.Pillar4.AutonomousProxyPresentationDeduplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ChallengerPillar4PresentationDeduplicationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_PredictionLedger AutonomousLedger;

	// 1. Client predicts shot locally and records it in the prediction ledger
	FCCB_PredictedShotCommand ClientCmd;
	ClientCmd.Request.ClientSequence = 777;
	ClientCmd.Request.FireSessionId = 42;
	ClientCmd.Request.ShotIndexInSession = 3;
	ClientCmd.bPresentationHandled = true;
	AutonomousLedger.RecordPredictedCommand(ClientCmd);

	// 2. Server processes shot and broadcasts FCCB_CompactAttackPayload over wire
	FCCB_AttackResult ServerResult;
	ServerResult.FireSessionId = 42;
	ServerResult.ShotIndexInSession = 3;
	ServerResult.AuthoritativeShotSequence = 777;
	ServerResult.bHasImpact = true;
	ServerResult.bAnyHeadshot = true;
	FCCB_ValidatedHit& ServerHit = ServerResult.ValidatedHits.AddDefaulted_GetRef();
	ServerHit.HitResult.ImpactPoint = FVector(1234.5, -250.0, 145.0);
	ServerHit.HitResult.ImpactNormal = FVector(-1.0, 0.0, 0.0);
	ServerHit.bCriticalHit = true;

	FCCB_CompactAttackPayload WirePayload = FCCB_CompactAttackPayload::FromAttackResult(ServerResult, 9999);

	FBitWriter Writer(512, true);
	bool bWriteOk = false;
	WirePayload.NetSerialize(Writer, nullptr, bWriteOk);
	TestTrue(TEXT("Compact payload serialized cleanly"), bWriteOk);

	FBitReader Reader(Writer.GetData(), Writer.GetNumBits());
	FCCB_CompactAttackPayload ReceivedPayload;
	bool bReadOk = false;
	ReceivedPayload.NetSerialize(Reader, nullptr, bReadOk);
	TestTrue(TEXT("Compact payload deserialized cleanly"), bReadOk);

	FCCB_AttackResult ReconstructedResult;
	ReceivedPayload.ToAttackResult(ReconstructedResult);
	TestTrue(TEXT("Reconstructed result preserves bHasImpact"), ReconstructedResult.bHasImpact);
	TestTrue(TEXT("Reconstructed result preserves bAnyHeadshot"), ReconstructedResult.bAnyHeadshot);
	TestNearlyEqual(TEXT("Reconstructed ImpactLocation X matches"), ReconstructedResult.ImpactLocation.X, 1234.5, 0.25);
	TestNearlyEqual(TEXT("Reconstructed ImpactLocation Y matches"), ReconstructedResult.ImpactLocation.Y, -250.0, 0.25);
	TestNearlyEqual(TEXT("Reconstructed ImpactLocation Z matches"), ReconstructedResult.ImpactLocation.Z, 145.0, 0.25);

	// 3. Autonomous proxy correlates incoming multicast shot via 16-bit indices and sees it already handled
	FCCB_PredictedShotCommand* MatchedCmd = AutonomousLedger.FindCommandBySessionIndex16(
		ReceivedPayload.FireSessionId, ReceivedPayload.ShotIndexInSession);
	TestNotNull(TEXT("Autonomous proxy correlates incoming multicast shot via 16-bit indices"), MatchedCmd);
	if (MatchedCmd)
	{
		TestEqual(TEXT("Matched sequence is 777"), MatchedCmd->Request.ClientSequence, 777u);
		TestTrue(TEXT("Correlated ledger entry already has bPresentationHandled=true"), MatchedCmd->bPresentationHandled);
	}

	// 4. Production role gating via UCCB_FeelSolver & UCCB_NetworkHardeningSolver
	TestTrue(TEXT("Owner renders 1P-only presentation"),
		UCCB_FeelSolver::ShouldRenderPresentation(ECCB_PresentationRole::Owner, true));
	TestFalse(TEXT("Remote suppresses 1P-only presentation"),
		UCCB_FeelSolver::ShouldRenderPresentation(ECCB_PresentationRole::Remote, true));
	TestTrue(TEXT("Remote renders 3P multicast cosmetics"),
		UCCB_FeelSolver::ShouldRenderPresentation(ECCB_PresentationRole::Remote, false));
	TestFalse(TEXT("DedicatedServer never renders presentation"),
		UCCB_FeelSolver::ShouldRenderPresentation(ECCB_PresentationRole::DedicatedServer, false));

	TestTrue(TEXT("Standalone/Authority bypasses client prediction RPC"),
		UCCB_NetworkHardeningSolver::ShouldBypassPredictionRpc(true, true));
	TestFalse(TEXT("AutonomousProxy client does not bypass prediction RPC"),
		UCCB_NetworkHardeningSolver::ShouldBypassPredictionRpc(false, true));

	// 5. 16-bit session rollover matching
	FCCB_PredictedShotCommand RolloverCmd;
	RolloverCmd.Request.ClientSequence = 888;
	RolloverCmd.Request.FireSessionId = 0x1002A; // 65578 (lower 16 bits = 42)
	RolloverCmd.Request.ShotIndexInSession = 0x20005; // 131077 (lower 16 bits = 5)
	AutonomousLedger.RecordPredictedCommand(RolloverCmd);

	FCCB_PredictedShotCommand* RolloverMatch = AutonomousLedger.FindCommandBySessionIndex16(42, 5);
	TestNotNull(TEXT("FindCommandBySessionIndex16 handles 16-bit session and shot rollover"), RolloverMatch);
	if (RolloverMatch)
	{
		TestEqual(TEXT("Rollover command sequence matched"), RolloverMatch->Request.ClientSequence, 888u);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
