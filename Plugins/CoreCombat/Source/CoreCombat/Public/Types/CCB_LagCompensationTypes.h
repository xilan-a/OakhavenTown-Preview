// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Data/CCB_HitZoneProfile.h"
#include "CCB_LagCompensationTypes.generated.h"

UENUM(BlueprintType)
enum class ECCB_ShapeType : uint8
{
	Sphere,
	Capsule,
	Box
};

/** Geometric shape descriptor for a single historical rigid body */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_RigidBodySnapshot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	FName BoneOrBodyName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation", meta=(Categories="CCB.Zone"))
	FGameplayTag ZoneTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	int32 Priority = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	ECCB_ShapeType ShapeType = ECCB_ShapeType::Capsule;

	/** Transform of the rigid body in world space */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	FTransform ShapeTransform = FTransform::Identity;

	/** Dimensions: Sphere: X=Radius; Capsule: X=Radius, Y=HalfHeight; Box: XYZ=BoxExtent */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	FVector Dimensions = FVector::ZeroVector;
};

/** Complete frame snapshot of an authoritative combatant */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_TargetFrameSnapshot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	double ServerTimeSeconds = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	FTransform ActorTransform = FTransform::Identity;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	FVector BoundsCenter = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	float BoundsRadius = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	bool bIsAlive = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	bool bHasSpawnProtection = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	TArray<FCCB_RigidBodySnapshot> RigidBodies;

	/** Interpolates linearly between two snapshots (Pos: Lerp, Rot: Slerp) */
	static FCCB_TargetFrameSnapshot Interpolate(
		const FCCB_TargetFrameSnapshot& A,
		const FCCB_TargetFrameSnapshot& B,
		double TargetTimeSeconds);
};

/** Analytical hit test result against historical rigid bodies */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_RewindHitResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	bool bHit = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	FName HitBoneName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation", meta=(Categories="CCB.Zone"))
	FGameplayTag HitZoneTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	int32 HitPriority = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	FVector HitLocation = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	FVector HitNormal = FVector::UpVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	float HitDistance = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="LagCompensation")
	double UsedSnapshotTime = 0.0;
};
