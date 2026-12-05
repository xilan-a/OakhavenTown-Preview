// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Audio/CCB_ProceduralFeelAudioBank.h"
#include "Camera/CCB_ViewKick.h"
#include "Components/CCB_CombatComponent.h"
#include "Components/Submodules/CCB_ActionStateMachine.h"
#include "Data/CCB_WeaponDefinition.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "SaveGame/CCB_WeaponStateBlob.h"
#include "Serialization/BitReader.h"
#include "Serialization/BitWriter.h"
#include "Solvers/CCB_LagCompensationSolver.h"
#include "Sound/SoundGenerator.h"
#include "Stubs/CCB_ScopedTestWorld.h"
#include "Stubs/CCB_TestResourceProvider.h"
#include "Types/CCB_ActionTypes.h"
#include "Types/CCB_CombatTypes.h"
#include "Types/CCB_FireModeTypes.h"
#include "Types/CCB_LagCompensationTypes.h"
#include "Types/CCB_Tags.h"
#include "Types/CCB_WeaponRuntimeState.h"
#include <limits>

// ================================================================================================
// CORE-04: PerRound Reload State Machine (No Premature Commit on Start/End + Loop Transitions)
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AuditRegressionCore04PerRoundReloadTest,
	"CoreCombat.AuditRegression.CORE04_PerRoundReloadLoopAndCommit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AuditRegressionCore04PerRoundReloadTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Pure ActionStateMachine contract: CommitPointSeconds < 0 sentinel must never fire ammo commit
	{
		FCCB_ActionStateMachine ActionFSM;

		FCCB_ActionTimingProfile StartTiming;
		StartTiming.TotalDurationSeconds = 0.40f;
		StartTiming.CommitPointSeconds = -1.0f; // Sentinel: ReloadingStart commits 0 rounds
		TestTrue(TEXT("CORE-04: ReloadingStart started"),
			ActionFSM.RequestAction(ECCB_ActionState::ReloadingStart, StartTiming, 1.0));

		bool bCommitted = false;
		bool bFinished = false;
		ECCB_ActionState FinishedState = ECCB_ActionState::Idle;
		ECCB_ActionState CommittedState = ECCB_ActionState::Idle;

		ActionFSM.Tick(1.20, bCommitted, bFinished, &FinishedState, &CommittedState);
		TestFalse(TEXT("CORE-04: ReloadingStart mid-action does not commit"), bCommitted);
		TestFalse(TEXT("CORE-04: ReloadingStart mid-action is not finished"), bFinished);

		ActionFSM.Tick(1.45, bCommitted, bFinished, &FinishedState, &CommittedState);
		TestFalse(TEXT("CORE-04: ReloadingStart completion does NOT emit ammo commit"), bCommitted);
		TestTrue(TEXT("CORE-04: ReloadingStart finishes on schedule"), bFinished);
		TestEqual(TEXT("CORE-04: OutFinishedState reports ReloadingStart"), FinishedState, ECCB_ActionState::ReloadingStart);
		TestEqual(TEXT("CORE-04: OutCommittedState remains Idle for ReloadingStart"), CommittedState, ECCB_ActionState::Idle);

		// ReloadingLoop commits 1 shell at CommitPointSeconds and reports ReloadingLoop on finish
		FCCB_ActionTimingProfile LoopTiming;
		LoopTiming.TotalDurationSeconds = 0.50f;
		LoopTiming.CommitPointSeconds = 0.30f;
		TestTrue(TEXT("CORE-04: ReloadingLoop started"),
			ActionFSM.RequestAction(ECCB_ActionState::ReloadingLoop, LoopTiming, 1.45));

		ActionFSM.Tick(1.80, bCommitted, bFinished, &FinishedState, &CommittedState);
		TestTrue(TEXT("CORE-04: ReloadingLoop commits round at commit point"), bCommitted);
		TestEqual(TEXT("CORE-04: OutCommittedState reports ReloadingLoop"), CommittedState, ECCB_ActionState::ReloadingLoop);
		TestFalse(TEXT("CORE-04: ReloadingLoop not yet finished at commit point"), bFinished);

		ActionFSM.Tick(2.00, bCommitted, bFinished, &FinishedState, &CommittedState);
		TestFalse(TEXT("CORE-04: ReloadingLoop does not double-commit on finish"), bCommitted);
		TestTrue(TEXT("CORE-04: ReloadingLoop finishes cleanly"), bFinished);
		TestEqual(TEXT("CORE-04: OutFinishedState reports ReloadingLoop"), FinishedState, ECCB_ActionState::ReloadingLoop);

		// ReloadingEnd with -1.0 sentinel commits 0 rounds
		FCCB_ActionTimingProfile EndTiming;
		EndTiming.TotalDurationSeconds = 0.30f;
		EndTiming.CommitPointSeconds = -1.0f;
		TestTrue(TEXT("CORE-04: ReloadingEnd started"),
			ActionFSM.RequestAction(ECCB_ActionState::ReloadingEnd, EndTiming, 2.00));

		ActionFSM.Tick(2.35, bCommitted, bFinished, &FinishedState, &CommittedState);
		TestFalse(TEXT("CORE-04: ReloadingEnd does NOT emit ammo commit"), bCommitted);
		TestTrue(TEXT("CORE-04: ReloadingEnd finishes cleanly"), bFinished);
		TestEqual(TEXT("CORE-04: OutFinishedState reports ReloadingEnd"), FinishedState, ECCB_ActionState::ReloadingEnd);
	}

	// 2. End-to-end CombatComponent PerRound reload: 1 -> 3 shells with exactly 2 CommitWeaponReload calls
	{
		FCCB_ScopedTestWorld ScopedWorld(TEXT("CCB_Core04PerRoundWorld"));
		if (!TestTrue(TEXT("CORE-04: Scoped test world created"), ScopedWorld.IsValid())) return false;

		AActor* Owner = ScopedWorld->SpawnActor<AActor>();
		if (!TestNotNull(TEXT("CORE-04: Owner actor spawned"), Owner)) return false;

		UCCB_CombatComponent* CombatComp = NewObject<UCCB_CombatComponent>(Owner);
		CombatComp->RegisterComponent();

		UCCB_WeaponDefinition* ShotgunDef = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
		ShotgunDef->WeaponTag = CCB_Tags::Weapon_Shotgun.GetTag();
		ShotgunDef->HandlingConfiguration.ReloadStyle = ECCB_ReloadStyle::PerRound;
		ShotgunDef->HandlingConfiguration.ReloadStartSeconds = 0.20f;
		ShotgunDef->HandlingConfiguration.ReloadInsertSeconds = 0.20f;
		ShotgunDef->HandlingConfiguration.ReloadEndSeconds = 0.20f;

		UCCB_TestResourceProvider* Provider = NewObject<UCCB_TestResourceProvider>(Owner);
		Provider->WeaponResourceSnapshot.bHasMagazine = true;
		Provider->WeaponResourceSnapshot.MagazineCapacity = 3;
		Provider->WeaponResourceSnapshot.MagazineRounds = 1;
		Provider->WeaponResourceSnapshot.ReserveRounds = 6;
		Provider->bCheckMagazineSpaceAndReserveInCanReload = true;

		CombatComp->SetWeaponDefinition(ShotgunDef);
		CombatComp->SetResourceProviderObject(Provider);

		ScopedWorld->TimeSeconds = 1.0;
		CombatComp->RequestReload();
		TestEqual(TEXT("CORE-04: Component entered Reloading state"),
			CombatComp->GetWeaponActionState(), ECCB_WeaponActionState::Reloading);

		// Advance past ReloadingStart (0.20s): zero shells should be committed during start-up
		for (int32 i = 0; i < 4; ++i)
		{
			ScopedWorld->TimeSeconds += 0.05;
			static_cast<UActorComponent*>(CombatComp)->TickComponent(0.05f, LEVELTICK_All, nullptr);
		}
		TestEqual(TEXT("CORE-04: Zero rounds committed during ReloadingStart"),
			Provider->CommitReloadCallCount, 0);

		// Advance through two ReloadingLoop shells + ReloadingEnd (up to 1.2s total)
		for (int32 i = 0; i < 24; ++i)
		{
			ScopedWorld->TimeSeconds += 0.05;
			static_cast<UActorComponent*>(CombatComp)->TickComponent(0.05f, LEVELTICK_All, nullptr);
			if (CombatComp->GetWeaponActionState() == ECCB_WeaponActionState::Ready) break;
		}

		TestEqual(TEXT("CORE-04: Component returned to Ready after PerRound sequence"),
			CombatComp->GetWeaponActionState(), ECCB_WeaponActionState::Ready);
		TestEqual(TEXT("CORE-04: Magazine filled from 1 to 3 shells"),
			Provider->WeaponResourceSnapshot.MagazineRounds, 3);
		TestEqual(TEXT("CORE-04: Reserve decremented by exactly 2 shells (6 -> 4)"),
			Provider->WeaponResourceSnapshot.ReserveRounds, 4);
		TestEqual(TEXT("CORE-04: CommitWeaponReload called exactly once per inserted shell (2)"),
			Provider->CommitReloadCallCount, 2);
	}

	return true;
}

// ================================================================================================
// CORE-12: WeaponStateBlob Rejects Corrupt NumAttachments, Truncation & Non-Finite Values
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AuditRegressionCore12WeaponBlobHardeningTest,
	"CoreCombat.AuditRegression.CORE12_WeaponStateBlobHardening",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AuditRegressionCore12WeaponBlobHardeningTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_WeaponPublicState Pub0;
	Pub0.SlotTag = CCB_Tags::Slot_Primary.GetTag();
	Pub0.DefinitionId = FPrimaryAssetId(TEXT("WeaponDefinition"), TEXT("DA_W_Test"));
	Pub0.CurrentFireModeTag = CCB_Tags::FireMode_Auto.GetTag();
	Pub0.Durability = 0.75f;
	Pub0.Revision = 7;

	FCCB_WeaponPrivateState Priv;
	Priv.SlotTag = Pub0.SlotTag;
	Priv.ChamberRounds = 1;
	Priv.ChamberAmmoTag = CCB_Tags::Ammo_Standard.GetTag();
	Priv.MagazineRounds = 28;
	Priv.MagazineAmmoTag = CCB_Tags::Ammo_Standard.GetTag();

	FCCB_WeaponPublicState Pub1 = Pub0;
	Pub1.AddOrReplaceAttachment(CCB_Tags::Attachment_Slot_Optic.GetTag(), FPrimaryAssetId(TEXT("WeaponAttachment"), TEXT("DA_Optic_Test")));
	Pub1.Revision = Pub0.Revision; // Keep header identical up to NumAttachments

	const FCCB_WeaponStateBlob Blob0 = FCCB_WeaponStateBlob::ExportFrom(Pub0, Priv);
	const FCCB_WeaponStateBlob Blob1 = FCCB_WeaponStateBlob::ExportFrom(Pub1, Priv);

	// Locate the exact byte offset of NumAttachments where Blob0 (0) and Blob1 (1) first diverge
	int32 NumAttachmentsOffset = INDEX_NONE;
	const int32 MinLen = FMath::Min(Blob0.RawBytes.Num(), Blob1.RawBytes.Num());
	for (int32 i = 0; i < MinLen; ++i)
	{
		if (Blob0.RawBytes[i] != Blob1.RawBytes[i])
		{
			NumAttachmentsOffset = i;
			break;
		}
	}
	if (!TestTrue(TEXT("CORE-12: Located NumAttachments offset in blob"),
		NumAttachmentsOffset != INDEX_NONE && NumAttachmentsOffset + static_cast<int32>(sizeof(int32)) <= Blob1.RawBytes.Num()))
	{
		return false;
	}

	// Verify sentinel output state is preserved untouched on failed imports
	FCCB_WeaponPublicState SentinelPub;
	SentinelPub.Revision = 999;
	FCCB_WeaponPrivateState SentinelPriv;
	SentinelPriv.MagazineRounds = 77;
	FString ErrorReport;

	// Case 1: Oversized NumAttachments (1000 > CCB_MAX_ATTACHMENT_SLOTS) -> rejected cleanly
	{
		FCCB_WeaponStateBlob CorruptHuge = Blob1;
		const int32 HugeCount = 1000;
		FMemory::Memcpy(CorruptHuge.RawBytes.GetData() + NumAttachmentsOffset, &HugeCount, sizeof(int32));
		TestFalse(TEXT("CORE-12: Oversized NumAttachments rejected"),
			FCCB_WeaponStateBlob::ImportTo(CorruptHuge, SentinelPub, SentinelPriv, ErrorReport));
		TestTrue(TEXT("CORE-12: Error report mentions invalid attachment count"),
			ErrorReport.Contains(TEXT("attachment count")));
		TestEqual(TEXT("CORE-12: Failed import leaves output public state untouched"), SentinelPub.Revision, 999);
		TestEqual(TEXT("CORE-12: Failed import leaves output private state untouched"), SentinelPriv.MagazineRounds, 77);
	}

	// Case 2: Negative NumAttachments (-5) -> rejected cleanly
	{
		FCCB_WeaponStateBlob CorruptNeg = Blob1;
		const int32 NegCount = -5;
		FMemory::Memcpy(CorruptNeg.RawBytes.GetData() + NumAttachmentsOffset, &NegCount, sizeof(int32));
		TestFalse(TEXT("CORE-12: Negative NumAttachments rejected"),
			FCCB_WeaponStateBlob::ImportTo(CorruptNeg, SentinelPub, SentinelPriv, ErrorReport));
	}

	// Case 3: Mid-attachment truncation & mid-private-state truncation -> rejected cleanly
	{
		FCCB_WeaponStateBlob TruncAtt = Blob1;
		TruncAtt.RawBytes.SetNum(NumAttachmentsOffset + static_cast<int32>(sizeof(int32)) + 2);
		TestFalse(TEXT("CORE-12: Truncated attachment payload rejected"),
			FCCB_WeaponStateBlob::ImportTo(TruncAtt, SentinelPub, SentinelPriv, ErrorReport));

		FCCB_WeaponStateBlob TruncPriv = Blob1;
		TruncPriv.RawBytes.SetNum(Blob1.RawBytes.Num() - 2);
		TestFalse(TEXT("CORE-12: Truncated private payload rejected"),
			FCCB_WeaponStateBlob::ImportTo(TruncPriv, SentinelPub, SentinelPriv, ErrorReport));
	}

	// Case 4: NaN Durability and negative ammo sanitized on import
	{
		FCCB_WeaponPublicState DirtyPub = Pub0;
		DirtyPub.Durability = std::numeric_limits<float>::quiet_NaN();
		FCCB_WeaponPrivateState DirtyPriv = Priv;
		DirtyPriv.MagazineRounds = -12;
		DirtyPriv.ChamberRounds = -3;

		const FCCB_WeaponStateBlob DirtyBlob = FCCB_WeaponStateBlob::ExportFrom(DirtyPub, DirtyPriv);
		FCCB_WeaponPublicState CleanPub;
		FCCB_WeaponPrivateState CleanPriv;
		TestTrue(TEXT("CORE-12: Dirty numeric values still import safely with sanitization"),
			FCCB_WeaponStateBlob::ImportTo(DirtyBlob, CleanPub, CleanPriv, ErrorReport));
		TestTrue(TEXT("CORE-12: NaN durability sanitized to finite value"), FMath::IsFinite(CleanPub.Durability));
		TestNearlyEqual(TEXT("CORE-12: NaN durability defaults to 1.0"), CleanPub.Durability, 1.0f, 1e-4f);
		TestEqual(TEXT("CORE-12: Negative magazine rounds clamped to 0"), CleanPriv.MagazineRounds, 0);
		TestEqual(TEXT("CORE-12: Negative chamber rounds clamped to 0"), CleanPriv.ChamberRounds, 0);
	}

	return true;
}

// ================================================================================================
// DATA-01: FireModeValidator Bypass Prevention (Burst, Charge, SpinUp, Session Replay)
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AuditRegressionData01FireModeValidatorTest,
	"CoreCombat.AuditRegression.DATA01_FireModeValidatorBypassPrevention",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AuditRegressionData01FireModeValidatorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FText Reason;

	// 1. Burst mode: reject non-zero first shot, intra-burst cadence cheat, burst-abort cooldown bypass, and session replay
	{
		FCCB_FireModeConfig BurstCfg;
		BurstCfg.ModeType = ECCB_FireModeType::Burst;
		BurstCfg.BurstCount = 3;
		BurstCfg.BurstIntervalSeconds = 0.08f;
		BurstCfg.BurstCooldownSeconds = 0.30f;

		FCCB_FireModeValidator Validator;

		TestFalse(TEXT("DATA-01: Fresh Burst session starting at ShotIndex=1 is rejected"),
			Validator.ValidateModeShot(BurstCfg, 10, 1, 1.0, 1.0, Reason));

		TestTrue(TEXT("DATA-01: Valid Burst shot 0 accepted"),
			Validator.ValidateModeShot(BurstCfg, 10, 0, 1.0, 1.0, Reason));

		// Intra-burst speedhack (0.01s < 0.08s interval)
		TestFalse(TEXT("DATA-01: Intra-burst shot faster than BurstIntervalSeconds rejected"),
			Validator.ValidateModeShot(BurstCfg, 10, 1, 1.01, 1.0, Reason));

		// Valid shot 1 at 0.08s
		TestTrue(TEXT("DATA-01: Valid Burst shot 1 at interval accepted"),
			Validator.ValidateModeShot(BurstCfg, 10, 1, 1.08, 1.0, Reason));

		// Burst abort bypass attempt: start new session 11 only 0.05s after aborted session 10 (< 0.30s cooldown)
		TestFalse(TEXT("DATA-01: Aborted Burst cannot skip BurstCooldownSeconds via new FireSessionId"),
			Validator.ValidateModeShot(BurstCfg, 11, 0, 1.13, 1.13, Reason));

		// After full cooldown (1.08 + 0.30 = 1.38), new session 11 succeeds
		TestTrue(TEXT("DATA-01: New Burst session accepted after post-burst cooldown"),
			Validator.ValidateModeShot(BurstCfg, 11, 0, 1.40, 1.40, Reason));

		// Replayed older FireSessionId (10 < 11) must be rejected
		TestFalse(TEXT("DATA-01: Replayed older FireSessionId rejected"),
			Validator.ValidateModeShot(BurstCfg, 10, 0, 2.00, 2.00, Reason));
	}

	// 2. Charge mode: reject premature charge, ShotIndex=1 bypass, and 2nd shot in same Charge session
	{
		FCCB_FireModeConfig ChargeCfg;
		ChargeCfg.ModeType = ECCB_FireModeType::Charge;
		ChargeCfg.ChargeDurationSeconds = 0.80f;

		FCCB_FireModeValidator Validator;

		TestFalse(TEXT("DATA-01: Charge shot with ShotIndex=1 on fresh session rejected"),
			Validator.ValidateModeShot(ChargeCfg, 20, 1, 2.0, 1.0, Reason));
		TestFalse(TEXT("DATA-01: Premature Charge shot (0.2s < 0.8s) rejected"),
			Validator.ValidateModeShot(ChargeCfg, 20, 0, 1.2, 1.0, Reason));
		TestTrue(TEXT("DATA-01: Fully charged shot (0.85s >= 0.8s) accepted"),
			Validator.ValidateModeShot(ChargeCfg, 20, 0, 1.85, 1.0, Reason));
		TestFalse(TEXT("DATA-01: Second shot in same Charge session rejected"),
			Validator.ValidateModeShot(ChargeCfg, 20, 1, 2.50, 1.0, Reason));
	}

	// 3. SpinUp mode: enforce warmup unconditionally
	{
		FCCB_FireModeConfig SpinCfg;
		SpinCfg.ModeType = ECCB_FireModeType::SpinUp;
		SpinCfg.SpinUpDurationSeconds = 0.60f;

		FCCB_FireModeValidator Validator;

		TestFalse(TEXT("DATA-01: Premature SpinUp shot (0.1s < 0.6s) rejected"),
			Validator.ValidateModeShot(SpinCfg, 30, 0, 1.1, 1.0, Reason));
		TestFalse(TEXT("DATA-01: SpinUp bypass with ShotIndex=1 rejected"),
			Validator.ValidateModeShot(SpinCfg, 30, 1, 1.1, 1.0, Reason));
		TestTrue(TEXT("DATA-01: Spun-up shot (0.65s >= 0.6s) accepted"),
			Validator.ValidateModeShot(SpinCfg, 30, 0, 1.65, 1.0, Reason));
	}

	return true;
}

// ================================================================================================
// DATA-03: CompactAttackPayload ImpactLocation & ImpactNormal Round-Trip
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AuditRegressionData03CompactPayloadImpactTest,
	"CoreCombat.AuditRegression.DATA03_CompactPayloadImpactRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AuditRegressionData03CompactPayloadImpactTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_AttackResult Source;
	Source.FireSessionId = 77;
	Source.ShotIndexInSession = 9;
	Source.ShotOrigin = FVector(100.0, 200.0, 150.0);
	Source.ShotDirection = FVector::ForwardVector;
	Source.bHasImpact = true;
	Source.bAnyHeadshot = true;
	Source.bAnyArmorHit = true;

	FCCB_ValidatedHit& Hit = Source.ValidatedHits.AddDefaulted_GetRef();
	Hit.HitResult.ImpactPoint = FVector(4321.5, -987.2, 312.4);
	Hit.HitResult.ImpactNormal = FVector(0.0, -1.0, 0.0);
	Hit.bCriticalHit = true;
	Hit.bArmorHit = true;

	FCCB_CompactAttackPayload Wire = FCCB_CompactAttackPayload::FromAttackResult(Source, 5555u);

	FBitWriter Writer(512, true);
	bool bWriteOk = false;
	Wire.NetSerialize(Writer, nullptr, bWriteOk);
	TestTrue(TEXT("DATA-03: CompactAttackPayload NetSerialize write succeeded"), bWriteOk);

	FBitReader Reader(Writer.GetData(), Writer.GetNumBits());
	FCCB_CompactAttackPayload Loaded;
	bool bReadOk = false;
	Loaded.NetSerialize(Reader, nullptr, bReadOk);
	TestTrue(TEXT("DATA-03: CompactAttackPayload NetSerialize read succeeded"), bReadOk);

	FCCB_AttackResult Unpacked;
	Loaded.ToAttackResult(Unpacked);

	TestTrue(TEXT("DATA-03: Unpacked bHasImpact is true"), Unpacked.bHasImpact);
	TestFalse(TEXT("DATA-03: ImpactLocation is not collapsed to origin"), Unpacked.ImpactLocation.IsNearlyZero());
	TestNearlyEqual(TEXT("DATA-03: ImpactLocation X matches"), Unpacked.ImpactLocation.X, 4321.5, 0.25);
	TestNearlyEqual(TEXT("DATA-03: ImpactLocation Y matches"), Unpacked.ImpactLocation.Y, -987.2, 0.25);
	TestNearlyEqual(TEXT("DATA-03: ImpactLocation Z matches"), Unpacked.ImpactLocation.Z, 312.4, 0.25);
	TestNearlyEqual(TEXT("DATA-03: ImpactNormal Y matches"), Unpacked.ImpactNormal.Y, -1.0, 0.05);
	TestTrue(TEXT("DATA-03: bAnyHeadshot preserved"), Unpacked.bAnyHeadshot);
	TestTrue(TEXT("DATA-03: bAnyArmorHit preserved"), Unpacked.bAnyArmorHit);

	return true;
}

// ================================================================================================
// DATA-06: LagCompensationSolver Point-Blank Entry, Scaled Capsule & Priority Determinism
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AuditRegressionData06LagCompPointBlankAndScaleTest,
	"CoreCombat.AuditRegression.DATA06_LagCompPointBlankAndScaledCapsule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AuditRegressionData06LagCompPointBlankAndScaleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Point-blank ray inside bounding sphere returns distance 0 (not far exit distance)
	{
		float Dist = -1.0f;
		FVector HitLoc = FVector::ZeroVector;
		FVector HitNorm = FVector::ZeroVector;
		const FVector Origin(10.0, 0.0, 0.0);
		TestTrue(TEXT("DATA-06: Point-blank ray inside sphere hits"),
			FCCB_LagCompensationSolver::IntersectRaySphere(Origin, FVector::ForwardVector, FVector::ZeroVector, 100.0f, Dist, HitLoc, HitNorm));
		TestNearlyEqual(TEXT("DATA-06: Point-blank sphere hit distance is 0.0"), Dist, 0.0f, 1e-4f);
		TestTrue(TEXT("DATA-06: Point-blank hit location equals ray origin"), HitLoc.Equals(Origin, 1e-3));

		// EvaluateSnapshotHit with short MaxRange (25cm < sphere exit 195cm) must STILL hit at distance 0
		FCCB_TargetFrameSnapshot Snap;
		Snap.bIsAlive = true;
		Snap.BoundsCenter = FVector::ZeroVector;
		Snap.BoundsRadius = 200.0f;

		FCCB_RigidBodySnapshot Body;
		Body.BoneOrBodyName = TEXT("spine_03");
		Body.ZoneTag = CCB_CoreTags::Zone_Chest.GetTag();
		Body.Priority = 1;
		Body.ShapeType = ECCB_ShapeType::Capsule;
		Body.ShapeTransform = FTransform::Identity;
		Body.Dimensions = FVector(40.0, 90.0, 0.0);
		Snap.RigidBodies.Add(Body);

		FCCB_RewindHitResult RewindRes;
		TestTrue(TEXT("DATA-06: Point-blank EvaluateSnapshotHit succeeds within short MaxRange"),
			FCCB_LagCompensationSolver::EvaluateSnapshotHit(Snap, FVector(5.0, 0.0, 0.0), FVector::ForwardVector, 25.0f, RewindRes));
		TestNearlyEqual(TEXT("DATA-06: Point-blank snapshot hit distance is 0.0"), RewindRes.HitDistance, 0.0f, 1e-4f);
	}

	// 2. Scaled capsule intersection respects transform scale and produces unit-length normal
	{
		const FTransform ScaledTM(FRotator::ZeroRotator, FVector(1000.0, 0.0, 0.0), FVector(2.0, 2.0, 2.0));
		float Dist = 0.0f;
		FVector HitLoc = FVector::ZeroVector;
		FVector HitNorm = FVector::ZeroVector;

		// Y=30 is outside unscaled radius (20) but inside 2x scaled radius (40)
		TestTrue(TEXT("DATA-06: Uniform 2x scaled capsule hits ray at Y=30"),
			FCCB_LagCompensationSolver::IntersectRayCapsule(
				FVector(0.0, 30.0, 0.0), FVector::ForwardVector, ScaledTM, 20.0f, 50.0f, Dist, HitLoc, HitNorm));
		const float ExpectedDist = 1000.0f - FMath::Sqrt(40.0f * 40.0f - 30.0f * 30.0f);
		TestNearlyEqual(TEXT("DATA-06: Scaled capsule hit distance matches world radius 40cm"), Dist, ExpectedDist, 0.5f);
		TestNearlyEqual(TEXT("DATA-06: Scaled capsule hit normal is unit length"), static_cast<float>(HitNorm.Size()), 1.0f, 1e-3f);

		// Non-uniform scale inverse-transpose normal check
		const FTransform NonUniformTM(FRotator::ZeroRotator, FVector(1000.0, 0.0, 0.0), FVector(2.0, 1.0, 1.0));
		TestTrue(TEXT("DATA-06: Non-uniform scaled capsule hit succeeds"),
			FCCB_LagCompensationSolver::IntersectRayCapsule(
				FVector(0.0, 10.0, 0.0), FVector::ForwardVector, NonUniformTM, 20.0f, 50.0f, Dist, HitLoc, HitNorm));
		TestNearlyEqual(TEXT("DATA-06: Non-uniform scaled capsule hit normal is unit length"), static_cast<float>(HitNorm.Size()), 1.0f, 1e-3f);
	}

	// 3. Order-independent HitZone priority selection within 20cm overlap window
	{
		FCCB_RigidBodySnapshot Chest;
		Chest.BoneOrBodyName = TEXT("spine_03");
		Chest.ZoneTag = CCB_CoreTags::Zone_Chest.GetTag();
		Chest.Priority = 1;
		Chest.ShapeType = ECCB_ShapeType::Sphere;
		Chest.ShapeTransform = FTransform(FVector(1000.0, 0.0, 0.0));
		Chest.Dimensions = FVector(25.0, 0.0, 0.0);

		FCCB_RigidBodySnapshot Head;
		Head.BoneOrBodyName = TEXT("head");
		Head.ZoneTag = CCB_CoreTags::Zone_Head.GetTag();
		Head.Priority = 3;
		Head.ShapeType = ECCB_ShapeType::Sphere;
		Head.ShapeTransform = FTransform(FVector(1008.0, 0.0, 0.0));
		Head.Dimensions = FVector(20.0, 0.0, 0.0);

		FCCB_TargetFrameSnapshot SnapA;
		SnapA.bIsAlive = true;
		SnapA.BoundsCenter = FVector(1000.0, 0.0, 0.0);
		SnapA.BoundsRadius = 100.0f;
		SnapA.RigidBodies = { Chest, Head };

		FCCB_TargetFrameSnapshot SnapB = SnapA;
		SnapB.RigidBodies = { Head, Chest };

		FCCB_RewindHitResult ResA, ResB;
		TestTrue(TEXT("DATA-06: Order A hits"),
			FCCB_LagCompensationSolver::EvaluateSnapshotHit(SnapA, FVector::ZeroVector, FVector::ForwardVector, 2000.0f, ResA));
		TestTrue(TEXT("DATA-06: Order B hits"),
			FCCB_LagCompensationSolver::EvaluateSnapshotHit(SnapB, FVector::ZeroVector, FVector::ForwardVector, 2000.0f, ResB));
		TestEqual(TEXT("DATA-06: Order A selects higher-priority Head within 20cm window"), ResA.HitZoneTag, CCB_CoreTags::Zone_Head.GetTag());
		TestEqual(TEXT("DATA-06: Order B selects identical Head regardless of RigidBodies order"), ResB.HitZoneTag, CCB_CoreTags::Zone_Head.GetTag());
	}

	return true;
}

// ================================================================================================
// FEEL-01: UCCB_OneShotProceduralSoundWave ISoundGenerator Pull & Finite Completion
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AuditRegressionFeel01OneShotSoundGeneratorTest,
	"CoreCombat.AuditRegression.FEEL01_OneShotSoundGeneratorCompletion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AuditRegressionFeel01OneShotSoundGeneratorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	TArray<uint8> PCMBytes;
	int32 SampleRate = 0;
	float DurationSeconds = 0.0f;
	const bool bSynthesized = UCCB_ProceduralFeelAudioBank::GetSynthesizedPCM(
		FName(TEXT("SW_CCB_Fire_AR")), PCMBytes, SampleRate, DurationSeconds);
	if (!TestTrue(TEXT("FEEL-01: Synthesized Fire_AR PCM succeeded"), bSynthesized)) return false;

	const int32 ExpectedTotalSamples = PCMBytes.Num() / static_cast<int32>(sizeof(int16));
	TestTrue(TEXT("FEEL-01: PCM sample count is positive"), ExpectedTotalSamples > 0);
	TestEqual(TEXT("FEEL-01: Sample rate is 44100 Hz"), SampleRate, UCCB_ProceduralFeelAudioBank::DefaultSampleRate);

	UCCB_OneShotProceduralSoundWave* Wave = NewObject<UCCB_OneShotProceduralSoundWave>(GetTransientPackage());
	if (!TestNotNull(TEXT("FEEL-01: OneShot procedural sound wave created"), Wave)) return false;
	Wave->InitializeFromPCMTemplate(PCMBytes, SampleRate);

	FSoundGeneratorInitParams InitParams;
	InitParams.SampleRate = static_cast<float>(SampleRate);
	InitParams.NumChannels = 1;
	InitParams.StartTime = 0.0f;

	ISoundGeneratorPtr Generator = Wave->CreateSoundGenerator(InitParams);
	if (!TestTrue(TEXT("FEEL-01: CreateSoundGenerator returned valid ISoundGenerator"), Generator.IsValid())) return false;
	TestFalse(TEXT("FEEL-01: Generator is not finished before rendering"), Generator->IsFinished());

	constexpr int32 ChunkSize = 1024;
	TArray<float> ChunkBuffer;
	ChunkBuffer.SetNumZeroed(ChunkSize);

	int32 TotalRendered = 0;
	bool bHasNonZeroSample = false;
	bool bAllSamplesValid = true;
	int32 Iterations = 0;
	constexpr int32 MaxIterations = 512;

	while (!Generator->IsFinished() && Iterations < MaxIterations)
	{
		const int32 Produced = Generator->OnGenerateAudio(ChunkBuffer.GetData(), ChunkSize);
		if (Produced <= 0) break;
		for (int32 i = 0; i < Produced; ++i)
		{
			const float Sample = ChunkBuffer[i];
			if (!FMath::IsFinite(Sample) || Sample < -1.01f || Sample > 1.01f) bAllSamplesValid = false;
			if (FMath::Abs(Sample) > 0.001f) bHasNonZeroSample = true;
		}
		TotalRendered += Produced;
		++Iterations;
	}

	TestTrue(TEXT("FEEL-01: Generator reached IsFinished() in finite chunks"), Generator->IsFinished());
	TestTrue(TEXT("FEEL-01: Completed well below iteration guard"), Iterations < MaxIterations);
	TestEqual(TEXT("FEEL-01: Rendered exact PCM sample count"), TotalRendered, ExpectedTotalSamples);
	TestTrue(TEXT("FEEL-01: Audio contains non-silent waveform energy"), bHasNonZeroSample);
	TestTrue(TEXT("FEEL-01: All rendered samples finite and within [-1, 1]"), bAllSamplesValid);
	TestEqual(TEXT("FEEL-01: Subsequent pull after finish yields 0 samples (strict one-shot)"),
		Generator->OnGenerateAudio(ChunkBuffer.GetData(), ChunkSize), 0);

	return true;
}

// ================================================================================================
// FEEL-03 & FEEL-08: Non-Recovering ViewKick Elevation & GunKick Reset
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AuditRegressionFeel03NonRecoveringViewKickTest,
	"CoreCombat.AuditRegression.FEEL03_NonRecoveringViewKickAndReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AuditRegressionFeel03NonRecoveringViewKickTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedTestWorld ScopedWorld(TEXT("CCB_Feel03ViewKickWorld"));
	if (!TestTrue(TEXT("FEEL-03: Scoped test world created"), ScopedWorld.IsValid())) return false;

	APlayerController* PC = ScopedWorld->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("FEEL-03: PlayerController spawned"), PC)) return false;
	PC->SetControlRotation(FRotator::ZeroRotator);

	FCCB_ViewKick ViewKick;
	ViewKick.ApplyLocalViewRecoil(
		/*PitchUpDegrees=*/4.0f,
		/*YawDegrees=*/1.5f,
		/*bRecoverViewRotation=*/false,
		/*RecoveryDelaySeconds=*/0.0f,
		/*RecoverySpeedDegreesPerSecond=*/60.0f,
		/*KickApplicationSpeed=*/25.0f,
		/*RecoveryPercentage=*/1.0f);

	TestNearlyEqual(TEXT("FEEL-03: Non-recovering kick sets PitchRemaining to 0"), ViewKick.GetLocalRecoilPitchRemaining(), 0.0f, 1e-4f);
	TestNearlyEqual(TEXT("FEEL-03: Non-recovering kick sets YawRemaining to 0"), ViewKick.GetLocalRecoilYawRemaining(), 0.0f, 1e-4f);

	// Step smooth kick application to completion (60 frames ~ 1.0s)
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		ViewKick.Tick(0.016f, PC, false);
	}

	const FRotator PostKickRot = PC->GetControlRotation();
	const float PostKickPitch = FRotator::NormalizeAxis(PostKickRot.Pitch);
	const float PostKickYaw = FRotator::NormalizeAxis(PostKickRot.Yaw);
	TestTrue(FString::Printf(TEXT("FEEL-03: Pitch genuinely climbed to ~4.0 deg (actual=%.3f)"), PostKickPitch),
		PostKickPitch > 3.5f && PostKickPitch <= 4.1f);
	TestTrue(FString::Printf(TEXT("FEEL-03: Yaw genuinely shifted to ~1.5 deg (actual=%.3f)"), PostKickYaw),
		PostKickYaw > 1.2f && PostKickYaw <= 1.6f);

	// Step another 60 idle frames: rotation must NOT recover back down to zero
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		ViewKick.Tick(0.016f, PC, false);
	}

	const float AfterIdlePitch = FRotator::NormalizeAxis(PC->GetControlRotation().Pitch);
	const float AfterIdleYaw = FRotator::NormalizeAxis(PC->GetControlRotation().Yaw);
	TestNearlyEqual(TEXT("FEEL-03: Non-recovering pitch holds steady after idle ticks"), AfterIdlePitch, PostKickPitch, 0.05f);
	TestNearlyEqual(TEXT("FEEL-03: Non-recovering yaw holds steady after idle ticks"), AfterIdleYaw, PostKickYaw, 0.05f);

	// FEEL-08: Reset() zeroes GunKick spring state completely
	ViewKick.ApplyLocalGunKick(2.0f, 1.0f);
	ViewKick.Tick(0.016f, PC, false);
	FVector GunTrans;
	FRotator GunRot;
	ViewKick.GetGunKickTransform(GunTrans, GunRot);
	TestFalse(TEXT("FEEL-08: GunKick produced non-zero spring displacement before Reset"), GunTrans.IsNearlyZero());

	ViewKick.Reset();
	ViewKick.GetGunKickTransform(GunTrans, GunRot);
	TestTrue(TEXT("FEEL-08: Reset() clears GunKick spring translation to zero"), GunTrans.IsNearlyZero());
	TestTrue(TEXT("FEEL-08: Reset() clears GunKick spring rotation to zero"), GunRot.IsNearlyZero());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
