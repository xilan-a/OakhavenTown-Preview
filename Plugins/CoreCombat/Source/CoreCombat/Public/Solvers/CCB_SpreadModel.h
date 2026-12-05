// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Curves/CurveFloat.h"
#include "CCB_SpreadModel.generated.h"

/**
 * Static configuration parameters for weapon spread (hip-fire, aiming, stance, and bloom).
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_SpreadModelConfiguration
{
	GENERATED_BODY()

	/** Base half-angle spread in degrees when firing from the hip. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread", meta=(ClampMin="0.0", Units="deg"))
	float BaseHipSpreadDegrees = 2.0f;

	/** Base half-angle spread in degrees when fully aiming down sights (ADS). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread", meta=(ClampMin="0.0", Units="deg"))
	float BaseAimedSpreadDegrees = 0.2f;

	/** Multiplier applied to base spread while moving horizontally. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread|Stance", meta=(ClampMin="0.0"))
	float MovementMultiplier = 1.5f;

	/** Multiplier applied to base spread while airborne (jumping or falling). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread|Stance", meta=(ClampMin="0.0"))
	float InAirMultiplier = 2.5f;

	/** Multiplier applied briefly upon landing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread|Stance", meta=(ClampMin="0.0"))
	float LandingMultiplier = 1.8f;

	/** Multiplier applied while crouching. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread|Stance", meta=(ClampMin="0.0"))
	float CrouchMultiplier = 0.75f;

	/** Spread bloom expansion added per consecutive shot in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread|Bloom", meta=(ClampMin="0.0", Units="deg"))
	float BloomPerShotDegrees = 0.35f;

	/** Maximum cumulative bloom cap in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread|Bloom", meta=(ClampMin="0.0", Units="deg"))
	float MaxBloomDegrees = 4.0f;

	/** Rate at which bloom recovers back to zero (degrees per second). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread|Recovery", meta=(ClampMin="0.0", Units="deg/s"))
	float RecoveryRateDegreesPerSecond = 8.0f;

	/** Delay in seconds after firing before bloom recovery commences. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread|Recovery", meta=(ClampMin="0.0", Units="s"))
	float RecoveryDelaySeconds = 0.05f;

	/** Multiplier applied to spread for the very first shot in a burst/sequence. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread|FirstShot", meta=(ClampMin="0.0"))
	float FirstShotSpreadMultiplier = 1.0f;

	/** Optional convergence curve mapping AimProgress [0,1] to effective ADS factor [0,1]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread|ADS")
	TObjectPtr<UCurveFloat> AdsConvergenceCurve = nullptr;
};

/**
 * Transient state tracking dynamic posture, aiming progress, and bloom accumulation.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_SpreadState
{
	GENERATED_BODY()

	/** Current aiming progress from 0.0 (hip) to 1.0 (fully aimed). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread")
	float AimProgress = 0.0f;

	/** Whether the character is currently moving. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread")
	bool bIsMoving = false;

	/** Whether the character is in the air. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread")
	bool bIsInAir = false;

	/** Whether the character recently landed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread")
	bool bIsLanding = false;

	/** Whether the character is crouched. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread")
	bool bIsCrouched = false;

	/** Current accumulated accuracy bloom in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread")
	float CurrentBloomDegrees = 0.0f;

	/** Elapsed seconds since the most recent shot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread")
	float SecondsSinceLastShot = 100.0f;
};

/**
 * Fully evaluated spread resolution result containing angle, direction, and 2D disc offset.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_SpreadResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread")
	float EffectiveSpreadHalfAngleDegrees = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread")
	FVector Direction = FVector::ForwardVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Spread")
	FVector2D DiscOffsetDegrees = FVector2D::ZeroVector;
};

/**
 * Pure C++ spread model providing deterministic cone dispersion, recovery, and authoritative calculation.
 * Follows R10 (pure logic priority) and R11 (single source of truth).
 */
class CORECOMBAT_API FCCB_SpreadModel
{
public:
	/** Calculates the effective spread half-angle considering base spread, ADS curve, posture, and bloom. */
	static float ComputeEffectiveSpreadHalfAngle(
		const FCCB_SpreadModelConfiguration& Config,
		const FCCB_SpreadState& State,
		int32 ShotIndex = 0);

	/** Steps bloom recovery forward in time by DeltaTime. */
	static void StepSpreadRecovery(
		FCCB_SpreadState& InOutState,
		float DeltaTime,
		const FCCB_SpreadModelConfiguration& Config);

	/** Adds a single shot's bloom increment and resets the recovery timer. */
	static void AddSpreadBloom(
		FCCB_SpreadState& InOutState,
		const FCCB_SpreadModelConfiguration& Config);

	/**
	 * Computes a deterministic dispersed 3D unit direction vector within a circular cone.
	 * Distribution is uniform over the cone base disc, with zero expected deviation across samples.
	 */
	static FVector ComputeSpreadDirection(
		const FVector& BaseDirection,
		float SpreadHalfAngleDegrees,
		uint32 Seed,
		int32 ShotIndex = 0);

	/**
	 * Computes a deterministic 2D angular displacement in degrees on the perpendicular disc.
	 * Expected values E[X] = 0 and E[Y] = 0, magnitude <= SpreadHalfAngleDegrees.
	 */
	static FVector2D Compute2DSpreadOffset(
		float SpreadHalfAngleDegrees,
		uint32 Seed,
		int32 ShotIndex = 0);

	/** Evaluates the complete spread outcome including angle, 3D direction, and 2D offset. */
	static FCCB_SpreadResult EvaluateSpread(
		const FCCB_SpreadModelConfiguration& Config,
		const FCCB_SpreadState& State,
		const FVector& BaseDirection,
		uint32 Seed,
		int32 ShotIndex = 0);
};
