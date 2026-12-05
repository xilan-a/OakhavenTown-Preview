// Copyright Epic Games, Inc. All Rights Reserved.

#include "Modules/HB_Rule_TerrainSlope.h"

#include "CollisionQueryParams.h"
#include "Types/HB_Tags.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Actors/HB_PlacedActorBase.h"
#include "Actors/HB_PlacedBuildingElements.h"
#include "Actors/HB_PickupActor.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Solvers/HB_PlacementValidation.h"

#define LOCTEXT_NAMESPACE "HB_Rule_TerrainSlope"

FBuildResult UHB_Rule_TerrainSlope::EvaluateWithNormalAndNeighbors(
	const FBuildPlacementRequest& Request,
	const FVector& GroundNormal,
	const TArray<FVector>& NeighborLocations,
	const TArray<FPlacedObjectId>& NeighborIds) const
{
	FBuildResult Result;
	Result.bSuccess = true;
	Result.ValidationResult = EBuildValidationResult::Valid;
	Result.ResultTag = HB_Tags::RuleResult::Success;
	Result.Message = LOCTEXT("TerrainSlope_Valid", "放置符合坡度与间距要求。");

	if (bCheckSlope)
	{
		const FVector Normal = GroundNormal.IsNearlyZero() ? FVector::UpVector : GroundNormal.GetSafeNormal();
		const float Dot = FMath::Clamp(FVector::DotProduct(Normal, FVector::UpVector), -1.0f, 1.0f);
		const float SlopeDeg = FMath::RadiansToDegrees(FMath::Acos(Dot));

		if (SlopeDeg > MaxSlopeDegrees)
		{
			Result.bSuccess = false;
			Result.ValidationResult = EBuildValidationResult::RuleRejected;
			Result.ResultTag = HB_Tags::RuleResult::SlopeExceeded;
			Result.FailureDetails.SlopeAngleDegrees = SlopeDeg;
			Result.FailureDetails.MaxAllowedSlopeDegrees = MaxSlopeDegrees;
			Result.Message = FText::Format(
				LOCTEXT("TerrainSlope_SlopeExceeded", "地面坡度 {0}° 超过最大允许坡度 {1}°。"),
				FText::AsNumber(FMath::RoundToInt(SlopeDeg)),
				FText::AsNumber(FMath::RoundToInt(MaxSlopeDegrees)));
			return Result;
		}
	}

	if (MinSpacingDistance > 0.0f)
	{
		for (int32 Index = 0; Index < NeighborLocations.Num(); ++Index)
		{
			const float Distance = FVector::Dist(Request.RequestedTransform.Location, NeighborLocations[Index]);
			if (Distance < MinSpacingDistance)
			{
				Result.bSuccess = false;
				Result.ValidationResult = EBuildValidationResult::RuleRejected;
				Result.ResultTag = HB_Tags::RuleResult::SpacingTooClose;
				Result.FailureDetails.CurrentSpacingDistance = Distance;
				Result.FailureDetails.MinRequiredSpacing = MinSpacingDistance;
				if (NeighborIds.IsValidIndex(Index)) Result.FailureDetails.ConflictingObjectId = NeighborIds[Index];
				Result.Message = FText::Format(
					LOCTEXT("TerrainSlope_SpacingTooClose", "与相邻物体间距 {0} 厘米小于最小要求 {1} 厘米。"),
					FText::AsNumber(FMath::RoundToInt(Distance)),
					FText::AsNumber(FMath::RoundToInt(MinSpacingDistance)));
				return Result;
			}
		}
	}

	return Result;
}

FBuildResult UHB_Rule_TerrainSlope::Evaluate(
	const FBuildPlacementContext& Context,
	const FBuildPlacementRequest& Request,
	const UBuildingAssetDefinition* AssetDefinition) const
{
	(void)AssetDefinition;

	FVector GroundNormal = FVector::UpVector;
	const UWorld* World = Context.World ? Context.World.Get() : GetWorld();
	if (World && bCheckSlope)
	{
		const FVector TraceStart = Request.RequestedTransform.Location + FVector(0.f, 0.f, 100.f);
		const FVector TraceEnd = Request.RequestedTransform.Location - FVector(0.f, 0.f, 200.f);

		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(TerrainSlopeTrace), false);
		for (int32 Attempt = 0; Attempt < 16; ++Attempt)
		{
			FHitResult HitResult;
			if (!World->LineTraceSingleByChannel(HitResult, TraceStart, TraceEnd, GroundTraceChannel, QueryParams)) break;

			AActor* HitActor = HitResult.GetActor();
			UPrimitiveComponent* HitComp = HitResult.GetComponent();

			// 忽略非阻挡触发器/无碰撞组件
			if (HitComp)
			{
				const ECollisionEnabled::Type ColEnabled = HitComp->GetCollisionEnabled();
				const bool bIsNonBlocking = (ColEnabled == ECollisionEnabled::NoCollision) ||
					(ColEnabled == ECollisionEnabled::QueryOnly &&
						HitComp->GetCollisionResponseToChannel(ECC_WorldStatic) != ECR_Block &&
						HitComp->GetCollisionResponseToChannel(ECC_WorldDynamic) != ECR_Block);
				if (bIsNonBlocking)
				{
					QueryParams.AddIgnoredComponent(HitComp);
					continue;
				}
			}

			if (HitActor && (HitActor->IsA<APawn>() || HitActor->IsA<AHB_PickupActor>()))
			{
				QueryParams.AddIgnoredActor(HitActor);
				continue;
			}

			// 使用共享的 ResolvePlacedHitKind，确保 DedicatedServer 的地板 HISM 与客户端 AHB_PlacedFloor 同样识别为 0° 水平地面 (P0-01)
			FHB_ResolvedPlacedHit HitResolved;
			if (UHB_PlacementValidationLibrary::ResolvePlacedHitKind(HitActor, HitComp, HitResult.Item, World, HitResolved))
			{
				if (HitResolved.bIsPlacedObject && HitResolved.bIsFloor)
				{
					if (FMath::Abs(HitResult.ImpactNormal.Z) < 0.5f)
					{
						if (HitResolved.bIsHismInstance && HitComp) QueryParams.AddIgnoredComponent(HitComp);
						else if (HitActor) QueryParams.AddIgnoredActor(HitActor);
						continue;
					}
					GroundNormal = HitResult.ImpactNormal;
					break;
				}

				if (HitResolved.bIsHismInstance && HitComp)
				{
					QueryParams.AddIgnoredComponent(HitComp);
					continue;
				}
				if (HitActor)
				{
					QueryParams.AddIgnoredActor(HitActor);
					continue;
				}
			}

			if (HitActor && HitActor->IsA<AParcelRuntimeActor>())
			{
				if (HitComp) QueryParams.AddIgnoredComponent(HitComp);
				else QueryParams.AddIgnoredActor(HitActor);
				continue;
			}

			GroundNormal = HitResult.ImpactNormal;
			break;
		}
	}

	if (MinSpacingDistance > 0.f && World && Context.ParcelDefinition.ParcelId.IsValid())
	{
		if (UHB_ParcelRegistry* ParcelRegistry = UHB_ParcelRegistry::Get(World))
		{
			if (AParcelRuntimeActor* ParcelActor = ParcelRegistry->FindParcel(Context.ParcelDefinition.ParcelId))
			{
				if (const UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent())
				{
					const float MinDistSq = FMath::Square(MinSpacingDistance);
					for (const FPlacedObjectItem& Item : RepComp->GetItems())
					{
						if (Item.InstanceId == Request.ObjectId.Value) continue;
						const float DistSq = FVector::DistSquared(Request.RequestedTransform.Location, (FVector)Item.Location);
						if (DistSq < MinDistSq)
						{
							FBuildResult Result;
							Result.bSuccess = false;
							Result.ValidationResult = EBuildValidationResult::RuleRejected;
							Result.ResultTag = HB_Tags::RuleResult::SpacingTooClose;
							Result.FailureDetails.CurrentSpacingDistance = FMath::Sqrt(DistSq);
							Result.FailureDetails.MinRequiredSpacing = MinSpacingDistance;
							Result.FailureDetails.ConflictingObjectId = Item.GetObjectId();
							Result.Message = FText::Format(
								LOCTEXT("TerrainSlope_SpacingTooClose", "与相邻物体间距 {0} 厘米小于最小要求 {1} 厘米。"),
								FText::AsNumber(FMath::RoundToInt(Result.FailureDetails.CurrentSpacingDistance)),
								FText::AsNumber(FMath::RoundToInt(MinSpacingDistance)));
							return Result;
						}
					}
				}
			}
		}
	}

	return EvaluateWithNormalAndNeighbors(Request, GroundNormal, {}, {});
}

#undef LOCTEXT_NAMESPACE
