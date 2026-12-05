// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimMontage.h"
#include "GameplayTagContainer.h"
#include "Ports/CCB_PortD_Gating.h"
#include "CCB_DirectionalHitReactionTypes.generated.h"

/** 受击来袭扇区 (4 向 / 8 向) */
UENUM(BlueprintType)
enum class ECCB_HitDirectionSector : uint8
{
	Front,
	Back,
	Left,
	Right,
	FrontLeft,
	FrontRight,
	BackLeft,
	BackRight
};

/** 部位组分类 */
UENUM(BlueprintType)
enum class ECCB_HitRegionGroup : uint8
{
	UpperBody,
	Head,
	LowerBody
};

/**
 * 单条方向性受击反应配置表项
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_DirectionalHitReactionEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Reaction")
	ECCB_HitReactionType ReactionType = ECCB_HitReactionType::Flinch;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Reaction")
	ECCB_HitDirectionSector Sector = ECCB_HitDirectionSector::Front;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Reaction")
	ECCB_HitRegionGroup RegionGroup = ECCB_HitRegionGroup::UpperBody;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Reaction", meta=(Categories="CoreCombat.Event.Impact"))
	FGameplayTag ReactionTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Reaction", meta=(AssetBundles="Game"))
	TSoftObjectPtr<UAnimMontage> Montage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Reaction", meta=(Units="s"))
	float DurationSeconds = 0.5f;

	/** 打断优先级：数值越大优先级越高，高优先级可无条件打断低优先级 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Reaction")
	int32 Priority = 1;
};

/**
 * 纯数学方向解算纯函数库
 */
class CORECOMBAT_API FCCB_HitDirectionSolver
{
public:
	/**
	 * 计算 4 向受击扇区
	 * 扇区划分 (单侧闭区间，严格避免临界抖动)：
	 * Front: [-45°, 45°)
	 * Right: [45°, 135°)
	 * Left:  [-135°, -45°)
	 * Back:  [135°, 180°] U [-180°, -135°)
	 */
	static ECCB_HitDirectionSector ComputeHitDirection4Way(
		const FVector& DefenderFacing2D,
		const FVector& IncomingVector2D,
		float& OutRelativeAngleDegrees)
	{
		const FVector Fwd = DefenderFacing2D.GetSafeNormal2D();
		const FVector Inc = IncomingVector2D.GetSafeNormal2D();
		if (Fwd.IsNearlyZero() || Inc.IsNearlyZero())
		{
			OutRelativeAngleDegrees = 0.0f;
			return ECCB_HitDirectionSector::Front;
		}

		// 计算带符号相对角度 (-180° 到 180°)
		const float Dot = FMath::Clamp(FVector::DotProduct(Fwd, Inc), -1.0f, 1.0f);
		const float CrossZ = Fwd.X * Inc.Y - Fwd.Y * Inc.X;
		float Angle = FMath::RadiansToDegrees(FMath::Acos(Dot));
		if (CrossZ < 0.0f) Angle = -Angle;

		OutRelativeAngleDegrees = Angle;

		if (Angle >= -45.0f && Angle < 45.0f) return ECCB_HitDirectionSector::Front;
		if (Angle >= 45.0f && Angle < 135.0f) return ECCB_HitDirectionSector::Right;
		if (Angle >= -135.0f && Angle < -45.0f) return ECCB_HitDirectionSector::Left;
		return ECCB_HitDirectionSector::Back;
	}

	/**
	 * 计算 8 向受击扇区 (每扇区 45°)
	 */
	static ECCB_HitDirectionSector ComputeHitDirection8Way(
		const FVector& DefenderFacing2D,
		const FVector& IncomingVector2D,
		float& OutRelativeAngleDegrees)
	{
		const FVector Fwd = DefenderFacing2D.GetSafeNormal2D();
		const FVector Inc = IncomingVector2D.GetSafeNormal2D();
		if (Fwd.IsNearlyZero() || Inc.IsNearlyZero())
		{
			OutRelativeAngleDegrees = 0.0f;
			return ECCB_HitDirectionSector::Front;
		}

		const float Dot = FMath::Clamp(FVector::DotProduct(Fwd, Inc), -1.0f, 1.0f);
		const float CrossZ = Fwd.X * Inc.Y - Fwd.Y * Inc.X;
		float Angle = FMath::RadiansToDegrees(FMath::Acos(Dot));
		if (CrossZ < 0.0f) Angle = -Angle;

		OutRelativeAngleDegrees = Angle;

		if (Angle >= -22.5f && Angle < 22.5f) return ECCB_HitDirectionSector::Front;
		if (Angle >= 22.5f && Angle < 67.5f) return ECCB_HitDirectionSector::FrontRight;
		if (Angle >= 67.5f && Angle < 112.5f) return ECCB_HitDirectionSector::Right;
		if (Angle >= 112.5f && Angle < 157.5f) return ECCB_HitDirectionSector::BackRight;
		if (Angle >= -67.5f && Angle < -22.5f) return ECCB_HitDirectionSector::FrontLeft;
		if (Angle >= -112.5f && Angle < -67.5f) return ECCB_HitDirectionSector::Left;
		if (Angle >= -157.5f && Angle < -112.5f) return ECCB_HitDirectionSector::BackLeft;
		return ECCB_HitDirectionSector::Back;
	}
};
