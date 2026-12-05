// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/HitResult.h"
#include "Data/CCB_BallisticMaterialTable.h"
#include "CCB_PenetrationSolver.generated.h"

/** A single segment in a multi-stage ballistic trajectory */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_BallisticSegment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	int32 SegmentIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	FVector StartPoint = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	FVector EndPoint = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	FVector Direction = FVector::ForwardVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	float DistanceCm = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	bool bHit = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	bool bPenetrated = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	bool bRicocheted = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	float PhysicalThicknessCm = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	float EffectiveThicknessCm = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	float CumulativeDamageMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	FHitResult HitResult;
};

/** Input configuration for ballistic penetration and ricochet solver */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_BallisticSolverParams
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics")
	FVector StartPoint = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics")
	FVector Direction = FVector::ForwardVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics", meta=(ClampMin="10.0", Units="cm"))
	float MaxRangeCm = 10000.0f;

	/** Bullet penetration capability in cm of standard resistance material */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics", meta=(ClampMin="0.0", Units="cm"))
	float PenetrationPowerCm = 30.0f;

	/** Maximum allowed object penetrations */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics", meta=(ClampMin="0", ClampMax="5"))
	int32 MaxPenetrations = 3;

	/** Maximum allowed ricochets */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics", meta=(ClampMin="0", ClampMax="2"))
	int32 MaxRicochets = 1;

	/** Maximum total trajectory segments */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics", meta=(ClampMin="1", ClampMax="10"))
	int32 MaxSegments = 6;

	/** Deterministic seed for reproducible ricochet spread and penetration perturbations */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics")
	int32 RandomSeed = 1337;

	/** Legacy compatibility switch: stop penetration upon encountering WorldStatic geometry */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Ballistics")
	bool bStopPenetrationOnWorldStatic = false;
};

/** Output result containing all segments of a resolved ballistic path */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_BallisticSolverResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	TArray<FCCB_BallisticSegment> Segments;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	float TotalDistanceTraveledCm = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	int32 PenetrationCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	int32 RicochetCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Ballistics")
	bool bTerminatedBySolidGeometry = false;
};

/**
 * Pure ballistic calculations engine for multi-layer penetration and deterministic ricochets.
 * Independent of UWorld state for unit tests and deterministic replay.
 */
class CORECOMBAT_API FCCB_PenetrationSolver
{
public:
	/** Calculates the grazing angle in degrees between incoming ray direction and surface normal */
	static float CalculateGrazingAngleDeg(const FVector& InDirection, const FVector& SurfaceNormal);

	/**
	 * Attempts to calculate a deterministic ricochet direction with bounded perturbation.
	 * Returns false (with OutDirection = ZeroVector) if ricochet is disabled, inputs are degenerate,
	 * or incoming direction points away from the surface.
	 */
	static bool TryCalculateRicochetDirection(
		const FVector& InDirection,
		const FVector& SurfaceNormal,
		int32 Seed,
		int32 BounceIndex,
		FVector& OutDirection);

	/** Calculates deterministic ricochet direction with bounded pseudo-random perturbation (ZeroVector on failure) */
	static FVector CalculateRicochetDirection(const FVector& InDirection, const FVector& SurfaceNormal, int32 Seed, int32 BounceIndex);

	/**
	 * Solves material penetration physics given entry point and back-face exit point.
	 * Returns true if the bullet penetrates the material, false if stopped.
	 */
	static bool EvaluateMaterialPenetration(
		const FCCB_BallisticMaterialEntry& MatEntry,
		float PhysicalThicknessCm,
		float& InOutRemainingPowerCm,
		float& InOutCumulativeDamageMultiplier,
		float& OutEffectiveThicknessCm);
};
