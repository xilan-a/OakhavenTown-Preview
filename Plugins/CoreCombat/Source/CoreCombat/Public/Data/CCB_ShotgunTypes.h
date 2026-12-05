// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "CCB_ShotgunTypes.generated.h"

struct FCCB_ValidatedHit;

/**
 * Shotgun pellet dispersion pattern distribution type.
 */
UENUM(BlueprintType)
enum class ECCB_ShotgunPatternType : uint8
{
	/** Author-defined normalized (X, Y) coordinate points on unit disc. */
	FixedOffsets,

	/** Deterministic pseudo-random distribution within cone base disc. */
	RandomInCone,

	/** 1 central pellet surrounded by an evenly spaced circular ring of (N-1) pellets. */
	CenterAndRing,

	/** Hexagonal honeycomb layout with concentric rings. */
	Honeycomb
};

/**
 * Pure C++ math and consolidation rules for multi-pellet shotgun attacks.
 * Follows R10 (pure logic priority) and R11 (single source of truth).
 */
class CORECOMBAT_API FCCB_ShotgunRules
{
public:
	/** Generates normalized 2D offsets on unit disc for N pellets based on pattern type and seed. */
	static void GeneratePatternOffsets(
		ECCB_ShotgunPatternType PatternType,
		int32 PelletCount,
		const TArray<FVector2D>& CustomFixedOffsets,
		float RingRadius,
		uint32 Seed,
		TArray<FVector2D>& OutOffsets);

	/** Converts a normalized 2D disc offset into a dispersed 3D unit direction around BaseDirection. */
	static FVector OffsetToDirection(
		const FVector& BaseDirection,
		const FVector2D& Offset,
		float HalfAngleDegrees);
};

/**
 * Data asset defining shotgun pellet dispersion geometry and parameters.
 */
UCLASS(BlueprintType)
class CORECOMBAT_API UCCB_ShotgunPatternAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Pattern distribution algorithm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Shotgun")
	ECCB_ShotgunPatternType PatternType = ECCB_ShotgunPatternType::CenterAndRing;

	/** Normalized (X, Y) disc offsets when using FixedOffsets pattern type. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Shotgun",
		meta=(EditCondition="PatternType == ECCB_ShotgunPatternType::FixedOffsets"))
	TArray<FVector2D> FixedOffsets;

	/** Radius of the outer ring for CenterAndRing pattern (0.0 to 1.0). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Shotgun",
		meta=(ClampMin="0.1", ClampMax="1.0", EditCondition="PatternType == ECCB_ShotgunPatternType::CenterAndRing"))
	float RingRadius = 0.75f;

	/** Default half-angle dispersion spread in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Shotgun",
		meta=(ClampMin="0.5", ClampMax="45.0", Units="deg"))
	float PatternHalfAngleDegrees = 8.0f;

	/** Generates the array of normalized 2D disc offsets for the requested pellet count. */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Shotgun")
	void ResolvePelletOffsets(int32 InPelletCount, int32 Seed, TArray<FVector2D>& OutOffsets) const;

	/** Resolves the 3D shot direction for an individual pellet. */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Shotgun")
	FVector ResolvePelletDirection(
		const FVector& BaseDirection,
		int32 PelletIndex,
		int32 InPelletCount,
		int32 Seed,
		float CustomHalfAngle = -1.0f) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
