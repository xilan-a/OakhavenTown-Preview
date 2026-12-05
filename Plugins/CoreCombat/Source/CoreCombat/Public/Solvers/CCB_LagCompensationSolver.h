// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/CCB_LagCompensationTypes.h"

/**
 * High-performance analytical intersection solvers for lag compensation.
 * Completely decoupled from PhysX/Chaos physics scenes for 100% deterministic, thread-safe evaluation.
 */
class CORECOMBAT_API FCCB_LagCompensationSolver
{
public:
	/** Analytical Ray vs Sphere intersection test */
	static bool IntersectRaySphere(
		const FVector& RayOrigin,
		const FVector& RayDir,
		const FVector& SphereCenter,
		float SphereRadius,
		float& OutDistance,
		FVector& OutHitLocation,
		FVector& OutHitNormal);

	/** Analytical Ray vs Capsule intersection test */
	static bool IntersectRayCapsule(
		const FVector& RayOrigin,
		const FVector& RayDir,
		const FTransform& CapsuleTransform,
		float Radius,
		float HalfHeight,
		float& OutDistance,
		FVector& OutHitLocation,
		FVector& OutHitNormal);

	/** Analytical Ray vs Oriented Bounding Box (OBB) intersection test */
	static bool IntersectRayBox(
		const FVector& RayOrigin,
		const FVector& RayDir,
		const FTransform& BoxTransform,
		const FVector& BoxExtent,
		float& OutDistance,
		FVector& OutHitLocation,
		FVector& OutHitNormal);

	/**
	 * Performs authoritative analytical hit evaluation against a full target snapshot.
	 * Returns true if any rigid body was hit, respecting HitZone priorities.
	 */
	static bool EvaluateSnapshotHit(
		const FCCB_TargetFrameSnapshot& Snapshot,
		const FVector& RayOrigin,
		const FVector& RayDir,
		float MaxRange,
		FCCB_RewindHitResult& OutResult);
};
