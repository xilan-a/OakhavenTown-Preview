// Copyright Epic Games, Inc. All Rights Reserved.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/CCB_LagCompensationTypes.h"
#include "Solvers/CCB_LagCompensationSolver.h"
#include "Components/Submodules/CCB_HistoricalTargetTrack.h"
#include "Types/CCB_Tags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_LagCompensationAnalyticalMathTest,
	"CoreCombat.LagCompensation.AnalyticalMath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_LagCompensationAnalyticalMathTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Ray vs Sphere
	const FVector SphereCenter(100.0f, 0.0f, 0.0f);
	const float SphereRadius = 20.0f;

	float HitDist = 0.0f;
	FVector HitLoc, HitNorm;

	// Direct hit through center
	const bool bHitCenter = FCCB_LagCompensationSolver::IntersectRaySphere(
		FVector(0.0f, 0.0f, 0.0f), FVector(1.0f, 0.0f, 0.0f),
		SphereCenter, SphereRadius, HitDist, HitLoc, HitNorm);

	TestTrue(TEXT("Ray through center hits sphere"), bHitCenter);
	TestNearlyEqual(TEXT("Hit distance is 80cm"), HitDist, 80.0f, 0.01f);
	TestNearlyEqual(TEXT("Hit X is 80cm"), HitLoc.X, 80.0, 0.01);
	TestEqual(TEXT("Hit normal faces ray (-X)"), HitNorm, FVector(-1.0f, 0.0f, 0.0f));

	// Ray missing sphere
	const bool bMissSphere = FCCB_LagCompensationSolver::IntersectRaySphere(
		FVector(0.0f, 0.0f, 0.0f), FVector(0.0f, 1.0f, 0.0f),
		SphereCenter, SphereRadius, HitDist, HitLoc, HitNorm);
	TestFalse(TEXT("Perpendicular ray misses sphere"), bMissSphere);

	// 2. Ray vs Capsule
	// Vertical capsule at X=200, Radius=15, HalfHeight=40 (cylinder Z in [-25, +25])
	const FTransform CapsuleTransform(FVector(200.0f, 0.0f, 0.0f));
	const bool bHitCapsuleSide = FCCB_LagCompensationSolver::IntersectRayCapsule(
		FVector(0.0f, 0.0f, 0.0f), FVector(1.0f, 0.0f, 0.0f),
		CapsuleTransform, 15.0f, 40.0f, HitDist, HitLoc, HitNorm);

	TestTrue(TEXT("Ray hits capsule side cylinder"), bHitCapsuleSide);
	TestNearlyEqual(TEXT("Capsule hit distance is 185cm"), HitDist, 185.0f, 0.01f);

	// 3. Ray vs Box
	// Box at X=300, Extents=(10, 20, 30)
	const FTransform BoxTransform(FVector(300.0f, 0.0f, 0.0f));
	const bool bHitBox = FCCB_LagCompensationSolver::IntersectRayBox(
		FVector(0.0f, 0.0f, 0.0f), FVector(1.0f, 0.0f, 0.0f),
		BoxTransform, FVector(10.0f, 20.0f, 30.0f), HitDist, HitLoc, HitNorm);

	TestTrue(TEXT("Ray hits box front face"), bHitBox);
	TestNearlyEqual(TEXT("Box front face at 290cm"), HitDist, 290.0f, 0.01f);
	TestEqual(TEXT("Box normal is -X"), HitNorm, FVector(-1.0f, 0.0f, 0.0f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_LagCompensationPriorityAndProtectionTest,
	"CoreCombat.LagCompensation.PriorityAndProtection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_LagCompensationPriorityAndProtectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_TargetFrameSnapshot Snapshot;
	Snapshot.ServerTimeSeconds = 10.0;
	Snapshot.BoundsCenter = FVector(200.0f, 0.0f, 0.0f);
	Snapshot.BoundsRadius = 100.0f;
	Snapshot.bIsAlive = true;
	Snapshot.bHasSpawnProtection = false;

	// Chest: Capsule, priority 5
	FCCB_RigidBodySnapshot Chest;
	Chest.BoneOrBodyName = FName(TEXT("ChestBone"));
	Chest.ZoneTag = CCB_CoreTags::Zone_Chest.GetTag();
	Chest.Priority = 5;
	Chest.ShapeType = ECCB_ShapeType::Capsule;
	Chest.ShapeTransform = FTransform(FVector(200.0f, 0.0f, 0.0f));
	Chest.Dimensions = FVector(20.0f, 30.0f, 0.0f);
	Snapshot.RigidBodies.Add(Chest);

	// Head: Sphere inside chest region, priority 10
	FCCB_RigidBodySnapshot Head;
	Head.BoneOrBodyName = FName(TEXT("HeadBone"));
	Head.ZoneTag = CCB_CoreTags::Zone_Head.GetTag();
	Head.Priority = 10;
	Head.ShapeType = ECCB_ShapeType::Sphere;
	Head.ShapeTransform = FTransform(FVector(200.0f, 0.0f, 0.0f)); // Overlapping location
	Head.Dimensions = FVector(15.0f, 0.0f, 0.0f);
	Snapshot.RigidBodies.Add(Head);

	// 1. Ray through overlapping region: Head must win due to Priority 10 > 5
	FCCB_RewindHitResult HitResult;
	const bool bHit = FCCB_LagCompensationSolver::EvaluateSnapshotHit(
		Snapshot, FVector(0.0f, 0.0f, 0.0f), FVector(1.0f, 0.0f, 0.0f), 1000.0f, HitResult);

	TestTrue(TEXT("Snapshot hit detected"), bHit);
	TestEqual(TEXT("Higher priority head wins overlapping ray"), HitResult.HitZoneTag, CCB_CoreTags::Zone_Head.GetTag());
	TestEqual(TEXT("Hit priority recorded as 10"), HitResult.HitPriority, 10);

	// 2. Spawn Protection: When active, all hits are rejected
	Snapshot.bHasSpawnProtection = true;
	FCCB_RewindHitResult ProtectedResult;
	const bool bProtectedHit = FCCB_LagCompensationSolver::EvaluateSnapshotHit(
		Snapshot, FVector(0.0f, 0.0f, 0.0f), FVector(1.0f, 0.0f, 0.0f), 1000.0f, ProtectedResult);

	TestFalse(TEXT("Spawn protected target cannot be hit via rewind"), bProtectedHit);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_LagCompensationInterpolationTrackTest,
	"CoreCombat.LagCompensation.TrackInterpolationAndBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_LagCompensationInterpolationTrackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_HistoricalTargetTrack Track;
	Track.HistoryDurationSeconds = 2.0f;

	// Frame 0 at t=1.0s, Loc = (0, 0, 0)
	FCCB_TargetFrameSnapshot Frame0;
	Frame0.ServerTimeSeconds = 1.0;
	Frame0.ActorTransform = FTransform(FVector(0.0f, 0.0f, 0.0f));
	Frame0.BoundsCenter = FVector(0.0f, 0.0f, 0.0f);
	Frame0.BoundsRadius = 50.0f;
	Track.AddSnapshot(Frame0);

	// Frame 1 at t=2.0s, Loc = (100, 0, 0)
	FCCB_TargetFrameSnapshot Frame1;
	Frame1.ServerTimeSeconds = 2.0;
	Frame1.ActorTransform = FTransform(FVector(100.0f, 0.0f, 0.0f));
	Frame1.BoundsCenter = FVector(100.0f, 0.0f, 0.0f);
	Frame1.BoundsRadius = 50.0f;
	Track.AddSnapshot(Frame1);

	// 1. Exact midpoint sampling at t=1.5s
	FCCB_TargetFrameSnapshot MidSnapshot;
	TestTrue(TEXT("Midpoint sampled successfully"), Track.SampleAtTime(1.5, MidSnapshot));
	TestNearlyEqual(TEXT("Interpolated Location X is 50.0"), MidSnapshot.ActorTransform.GetLocation().X, 50.0, 0.01);
	TestNearlyEqual(TEXT("Interpolated Bounds X is 50.0"), MidSnapshot.BoundsCenter.X, 50.0, 0.01);

	// 2. Future timestamp clamped to latest snapshot (no extrapolation)
	FCCB_TargetFrameSnapshot FutureSnapshot;
	TestTrue(TEXT("Future timestamp sampled"), Track.SampleAtTime(3.0, FutureSnapshot));
	TestNearlyEqual(TEXT("Future sample clamped to latest snapshot at 100.0"), FutureSnapshot.ActorTransform.GetLocation().X, 100.0, 0.01);

	// 3. Pre-spawn timestamp predating oldest snapshot is rejected (CORE-08)
	FCCB_TargetFrameSnapshot PreSpawnSnapshot;
	TestFalse(TEXT("Pre-spawn timestamp predating oldest snapshot is rejected"), Track.SampleAtTime(0.5, PreSpawnSnapshot));

	// 4. Exact oldest boundary timestamp succeeds
	FCCB_TargetFrameSnapshot OldestBoundarySnapshot;
	TestTrue(TEXT("Exact oldest boundary timestamp sampled"), Track.SampleAtTime(1.0, OldestBoundarySnapshot));
	TestNearlyEqual(TEXT("Oldest boundary location X is 0.0"), OldestBoundarySnapshot.ActorTransform.GetLocation().X, 0.0, 0.01);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
