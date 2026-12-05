#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/CCB_LagCompensationComponent.h"
#include "Subsystems/CCB_LagCompensationSubsystem.h"
#include "Solvers/CCB_LagCompensationSolver.h"
#include "Components/CapsuleComponent.h"
#include "Types/CCB_CombatTypes.h"
#include "Types/CCB_Tags.h"
#include "Tests/CCB_ScopedTestWorld.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Serialization/BitReader.h"
#include "Serialization/BitWriter.h"

#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCBLagCompensationTimeValidationTest,
	"CoreCombat.Networking.LagCompensation.TimeValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCBLagCompensationTimeValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	constexpr double ServerNow = 100.0;
	constexpr double OldestSnapshot = 99.70;
	constexpr float MaximumAge = 0.25f;
	constexpr float FutureTolerance = 0.05f;

	TestTrue(TEXT("Current server time is accepted"),
		UCCB_LagCompensationComponent::ValidateRequestTime(
			ServerNow, ServerNow, OldestSnapshot, MaximumAge, FutureTolerance));
	TestTrue(TEXT("Maximum accepted age boundary is inclusive"),
		UCCB_LagCompensationComponent::ValidateRequestTime(
			99.75, ServerNow, OldestSnapshot, MaximumAge, FutureTolerance));
	TestFalse(TEXT("Older than the maximum age is rejected"),
		UCCB_LagCompensationComponent::ValidateRequestTime(
			99.749, ServerNow, OldestSnapshot, MaximumAge, FutureTolerance));
	TestTrue(TEXT("Future tolerance boundary is inclusive"),
		UCCB_LagCompensationComponent::ValidateRequestTime(
			100.05, ServerNow, OldestSnapshot, MaximumAge, FutureTolerance));
	TestFalse(TEXT("Timestamp beyond future tolerance is rejected"),
		UCCB_LagCompensationComponent::ValidateRequestTime(
			100.051, ServerNow, OldestSnapshot, MaximumAge, FutureTolerance));
	TestFalse(TEXT("Timestamp older than available history is rejected"),
		UCCB_LagCompensationComponent::ValidateRequestTime(
			99.69, ServerNow, OldestSnapshot, 1.0f, FutureTolerance));
	TestFalse(TEXT("Non-finite timestamp is rejected"),
		UCCB_LagCompensationComponent::ValidateRequestTime(
			std::numeric_limits<double>::quiet_NaN(), ServerNow, OldestSnapshot,
			MaximumAge, FutureTolerance));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCBLagCompensationLongRangeIntersectionTest,
	"CoreCombat.Networking.LagCompensation.LongRangeIntersection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCBLagCompensationLongRangeIntersectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedTestWorld ScopedWorld;
	if (!TestTrue(TEXT("Long-range rewind test world exists"), ScopedWorld.IsValid())) return false;
	UWorld* World = ScopedWorld.World;

	UCCB_LagCompensationSubsystem* Subsystem = World->GetSubsystem<UCCB_LagCompensationSubsystem>();
	if (!TestNotNull(TEXT("Lag compensation subsystem exists"), Subsystem)) return false;

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACharacter* Target = World->SpawnActor<ACharacter>(
		ACharacter::StaticClass(),
		FTransform(FRotator::ZeroRotator, FVector(15000.0f, 0.0f, 0.0f)),
		SpawnParameters);
	UCCB_LagCompensationComponent* LagComponent = Target
		? NewObject<UCCB_LagCompensationComponent>(Target)
		: nullptr;
	if (!TestNotNull(TEXT("Long-range rewind target exists"), Target)
		|| !TestNotNull(TEXT("Long-range rewind component exists"), LagComponent))
	{
		return false;
	}

	FCCB_RewindHitResult HitResult;
	AActor* HitActor = nullptr;
	const double QueryTime = World->GetTimeSeconds();

	// 1. Missing history / before registration produces no hit
	const bool bHitBefore = Subsystem->QueryRewindHit(
		QueryTime,
		FVector::ZeroVector, FVector(30000.0f, 0.0f, 0.0f),
		0.5f, HitResult, HitActor);
	TestFalse(TEXT("Missing history or unregistered target produces no hit"), bHitBefore);

	// 2. Register target with subsystem using component configuration
	Subsystem->RegisterTarget(Target, LagComponent->HitZoneProfile, LagComponent->RewindPrecision);

	// 3. A 300-meter trace intersects the historical capsule
	const bool bHitCenter = Subsystem->QueryRewindHit(
		QueryTime,
		FVector::ZeroVector, FVector(30000.0f, 0.0f, 0.0f),
		0.5f, HitResult, HitActor);
	TestTrue(TEXT("A 300-meter trace intersects the historical capsule via subsystem"), bHitCenter);
	TestEqual(TEXT("Hit actor matches registered target"), HitActor, static_cast<AActor*>(Target));

	const float CapsuleRadius = Target->GetCapsuleComponent()
		? Target->GetCapsuleComponent()->GetScaledCapsuleRadius()
		: 0.0f;
	const float ExpectedHitDistance = 15000.0f - CapsuleRadius;
	TestNearlyEqual(TEXT("Long-range hit distance remains in world centimeters"),
		HitResult.HitDistance, ExpectedHitDistance, 1.0f);

	// 4. A parallel ray outside the capsule is a valid miss
	const bool bParallelMiss = Subsystem->QueryRewindHit(
		QueryTime,
		FVector(0.0f, 100.0f, 0.0f),
		FVector(30000.0f, 100.0f, 0.0f),
		0.5f, HitResult, HitActor);
	TestFalse(TEXT("A parallel ray outside the capsule is a valid miss"), bParallelMiss);

	// Clean up registration
	Subsystem->UnregisterTarget(Target);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_InterpDelayRequestSerializationTest,
	"CoreCombat.LagCompensation.InterpDelayRequestSerialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_InterpDelayRequestSerializationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Default request with ClientInterpDelayMs == 0 serializes into exactly 21 bytes (168 bits)
	{
		FCCB_AttackRequest DefaultRequest;
		DefaultRequest.FireSessionId = 101;
		DefaultRequest.ShotIndexInSession = 1;
		DefaultRequest.ClientWorldTimeSeconds = 120.0;
		DefaultRequest.AimOrigin = FVector(10.0, 20.0, 30.0);
		DefaultRequest.AimDirection = FVector::ForwardVector;
		DefaultRequest.ClientInterpDelayMs = 0;

		FBitWriter Writer(512, true);
		bool bSuccess = false;
		TestTrue(TEXT("Default request serialize"), DefaultRequest.NetSerialize(Writer, nullptr, bSuccess) && bSuccess);
		TestEqual(TEXT("Compact request remains 21 bytes when InterpDelay is 0"), Writer.GetNumBytes(), static_cast<int64>(21));
		TestEqual(TEXT("GetTargetRewindTimeSeconds equals ClientWorldTimeSeconds when InterpDelay is 0"),
			DefaultRequest.GetTargetRewindTimeSeconds(), 120.0);
	}

	// 2. Request with ClientInterpDelayMs > 0 serializes 1 extra byte (22 bytes total)
	{
		FCCB_AttackRequest RequestWithInterp;
		RequestWithInterp.FireSessionId = 102;
		RequestWithInterp.ShotIndexInSession = 2;
		RequestWithInterp.ClientWorldTimeSeconds = 250.500;
		RequestWithInterp.AimOrigin = FVector(10.0, 20.0, 30.0);
		RequestWithInterp.AimDirection = FVector::ForwardVector;
		RequestWithInterp.ClientInterpDelayMs = 64; // 64ms delay

		TestNearlyEqual(TEXT("Target rewind time subtracts delay in seconds"),
			RequestWithInterp.GetTargetRewindTimeSeconds(), 250.500 - 0.064, 1e-6);

		FBitWriter Writer(512, true);
		bool bSaveSuccess = false;
		TestTrue(TEXT("Saving with interp delay"), RequestWithInterp.NetSerialize(Writer, nullptr, bSaveSuccess) && bSaveSuccess);
		TestEqual(TEXT("Request with interp delay consumes 22 bytes"), Writer.GetNumBytes(), static_cast<int64>(22));

		FBitReader Reader(Writer.GetData(), Writer.GetNumBits());
		FCCB_AttackRequest LoadedRequest;
		bool bLoadSuccess = false;
		TestTrue(TEXT("Loading with interp delay"), LoadedRequest.NetSerialize(Reader, nullptr, bLoadSuccess) && bLoadSuccess);
		TestEqual(TEXT("Loaded interp delay matches original"), LoadedRequest.ClientInterpDelayMs, static_cast<uint8>(64));
		TestNearlyEqual(TEXT("Loaded target rewind time matches"),
			LoadedRequest.GetTargetRewindTimeSeconds(), RequestWithInterp.GetTargetRewindTimeSeconds(), 1e-4);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_InterpDelayHistoricalRewindAccuracyTest,
	"CoreCombat.LagCompensation.InterpDelayHistoricalRewindAccuracy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_InterpDelayHistoricalRewindAccuracyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedTestWorld ScopedWorld;
	if (!TestTrue(TEXT("Rewind test world exists"), ScopedWorld.IsValid())) return false;
	UWorld* World = ScopedWorld.World;

	UCCB_LagCompensationSubsystem* Subsystem = World->GetSubsystem<UCCB_LagCompensationSubsystem>();
	if (!TestNotNull(TEXT("LagSubsystem exists"), Subsystem)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACharacter* Target = World->SpawnActor<ACharacter>(
		ACharacter::StaticClass(),
		FTransform(FRotator::ZeroRotator, FVector(1000.0f, 0.0f, 0.0f)),
		SpawnParams);
	if (!TestNotNull(TEXT("Target spawned"), Target)) return false;

	// Register at T0 (Target at Y=0)
	Subsystem->RegisterTarget(Target);

	// Advance time by 100ms and move target to Y=200 (outside ray aimed at Y=0)
	Target->SetActorLocation(FVector(1000.0f, 200.0f, 0.0f));
	World->TimeSeconds += 0.1;
	Subsystem->Tick(0.1f);

	const double ServerNow = World->GetTimeSeconds();

	// Case A: Query at ServerNow without interp delay (aimed at Y=0) -> Misses moving target now at Y=200
	FCCB_RewindHitResult HitResultA;
	AActor* HitActorA = nullptr;
	const bool bHitA = Subsystem->QueryRewindHit(
		ServerNow,
		FVector::ZeroVector, FVector(2000.0f, 0.0f, 0.0f),
		0.5f, HitResultA, HitActorA, nullptr, 0);
	TestFalse(TEXT("Without interp delay, ray aimed at old position misses current target"), bHitA);

	// Case B: Query at ServerNow with ClientInterpDelayMs = 100ms -> Rewinds to T0 and hits!
	FCCB_RewindHitResult HitResultB;
	AActor* HitActorB = nullptr;
	const bool bHitB = Subsystem->QueryRewindHit(
		ServerNow,
		FVector::ZeroVector, FVector(2000.0f, 0.0f, 0.0f),
		0.5f, HitResultB, HitActorB, nullptr, 100);
	TestTrue(TEXT("With 100ms interp delay, historical rewind hits target at previous position"), bHitB);
	TestEqual(TEXT("Hit actor matches target"), HitActorB, static_cast<AActor*>(Target));

	Subsystem->UnregisterTarget(Target);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_LegGapNoCapsuleFallbackMissTest,
	"CoreCombat.LagCompensation.LegGapNoCapsuleFallbackMiss",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_LegGapNoCapsuleFallbackMissTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Real leg-gap geometry inside coarse bounding sphere must MISS (no coarse capsule fallback)
	const FGameplayTag LegZoneTag = CCB_CoreTags::Zone_Leg.GetTag();
	TestTrue(TEXT("Zone_Leg native tag is valid"), LegZoneTag.IsValid());

	FCCB_TargetFrameSnapshot Snapshot;
	Snapshot.ServerTimeSeconds = 1.0;
	Snapshot.bIsAlive = true;
	Snapshot.bHasSpawnProtection = false;
	Snapshot.BoundsCenter = FVector(1000.0, 0.0, 0.0);
	Snapshot.BoundsRadius = 150.0f;

	FCCB_RigidBodySnapshot LeftLeg;
	LeftLeg.BoneOrBodyName = TEXT("thigh_l");
	LeftLeg.ZoneTag = LegZoneTag;
	LeftLeg.Priority = 1;
	LeftLeg.ShapeType = ECCB_ShapeType::Capsule;
	LeftLeg.ShapeTransform = FTransform(FVector(1000.0, -25.0, 0.0));
	LeftLeg.Dimensions = FVector(8.0, 40.0, 0.0);

	FCCB_RigidBodySnapshot RightLeg;
	RightLeg.BoneOrBodyName = TEXT("thigh_r");
	RightLeg.ZoneTag = LegZoneTag;
	RightLeg.Priority = 1;
	RightLeg.ShapeType = ECCB_ShapeType::Capsule;
	RightLeg.ShapeTransform = FTransform(FVector(1000.0, 25.0, 0.0));
	RightLeg.Dimensions = FVector(8.0, 40.0, 0.0);

	Snapshot.RigidBodies.Add(LeftLeg);
	Snapshot.RigidBodies.Add(RightLeg);

	// Ray passes right through BoundsCenter (Y=0) between the two legs -> MUST MISS
	FCCB_RewindHitResult GapResult;
	const bool bGapHit = FCCB_LagCompensationSolver::EvaluateSnapshotHit(
		Snapshot, FVector::ZeroVector, FVector::ForwardVector, 2000.0f, GapResult);
	TestFalse(TEXT("Ray through gap between legs inside coarse bounding sphere misses cleanly"), bGapHit);

	// Ray aimed at left leg (Y=-25) -> MUST HIT thigh_l
	FCCB_RewindHitResult LeftHit;
	TestTrue(TEXT("Ray aimed at left leg hits"),
		FCCB_LagCompensationSolver::EvaluateSnapshotHit(
			Snapshot, FVector(0.0, -25.0, 0.0), FVector::ForwardVector, 2000.0f, LeftHit));
	TestEqual(TEXT("Left leg bone name matches"), LeftHit.HitBoneName, FName(TEXT("thigh_l")));
	TestEqual(TEXT("Left leg zone tag matches"), LeftHit.HitZoneTag, LegZoneTag);

	// Ray aimed at right leg (Y=+25) -> MUST HIT thigh_r
	FCCB_RewindHitResult RightHit;
	TestTrue(TEXT("Ray aimed at right leg hits"),
		FCCB_LagCompensationSolver::EvaluateSnapshotHit(
			Snapshot, FVector(0.0, 25.0, 0.0), FVector::ForwardVector, 2000.0f, RightHit));
	TestEqual(TEXT("Right leg bone name matches"), RightHit.HitBoneName, FName(TEXT("thigh_r")));
	TestEqual(TEXT("Right leg zone tag matches"), RightHit.HitZoneTag, LegZoneTag);

	// Snapshot with coarse bounds but zero rigid bodies -> MUST NOT fall back to coarse sphere
	FCCB_TargetFrameSnapshot EmptyBodiesSnap = Snapshot;
	EmptyBodiesSnap.RigidBodies.Reset();
	FCCB_RewindHitResult EmptyHit;
	TestFalse(TEXT("Empty RigidBodies snapshot does not fall back to coarse bounding sphere"),
		FCCB_LagCompensationSolver::EvaluateSnapshotHit(
			EmptyBodiesSnap, FVector::ZeroVector, FVector::ForwardVector, 2000.0f, EmptyHit));

	// 2. Subsystem sanity: offset ray outside live actor capsule misses
	FCCB_ScopedTestWorld ScopedWorld;
	if (!TestTrue(TEXT("World exists"), ScopedWorld.IsValid())) return false;
	UCCB_LagCompensationSubsystem* Subsystem = ScopedWorld.World->GetSubsystem<UCCB_LagCompensationSubsystem>();
	if (!TestNotNull(TEXT("Subsystem exists"), Subsystem)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACharacter* Target = ScopedWorld.World->SpawnActor<ACharacter>(
		ACharacter::StaticClass(),
		FTransform(FRotator::ZeroRotator, FVector(1000.0f, 0.0f, 0.0f)),
		SpawnParams);
	if (!TestNotNull(TEXT("Target exists"), Target)) return false;

	Subsystem->RegisterTarget(Target);
	FCCB_RewindHitResult SubMissResult;
	AActor* HitActor = nullptr;
	const bool bHitMiss = Subsystem->QueryRewindHit(
		ScopedWorld.World->GetTimeSeconds(),
		FVector(0.0f, 150.0f, 0.0f),
		FVector(2000.0f, 150.0f, 0.0f),
		0.5f, SubMissResult, HitActor, nullptr, 0);
	TestFalse(TEXT("Ray offset 150cm outside registered character capsule misses"), bHitMiss);

	Subsystem->UnregisterTarget(Target);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
