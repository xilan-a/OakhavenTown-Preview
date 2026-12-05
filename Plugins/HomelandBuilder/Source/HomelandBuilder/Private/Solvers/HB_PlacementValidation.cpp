// Copyright Epic Games, Inc. All Rights Reserved.

#include "Solvers/HB_PlacementValidation.h"

#include "Solvers/HB_FootprintHelper.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "HomelandBuilderLog.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/OverlapResult.h"
#include "GameFramework/Actor.h"
#include "Modules/HB_Rule_RequireSnap.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Components/HB_SnapProviderComponent.h"
#include "Actors/HB_PlacedBuildingElements.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Actors/HB_PickupActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/HB_InstancedLayoutRendererComponent.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "GameFramework/Pawn.h"
#include "Subsystems/HB_BuildAssetRegistry.h"
#include "Actors/HB_PlacedActorBase.h"
#include "Settings/HB_DeveloperSettings.h"
#include "Types/HB_Tags.h"

namespace
{
	struct FHB_AssetClassification
	{
		bool bIsSnapAttachment = false;
		bool bIsFloor = false;
		bool bIsWall = false;
		bool bIsCeiling = false;
		bool bIsTable = false;
		bool bIsWallDecor = false;
		bool bIsTableDecor = false;
		bool bIsCeilingDecor = false;
	};

	FVector ResolveFootprintSize(const UBuildingAssetDefinition* AssetDefinition)
	{
		return HB_FootprintHelper::ResolveFootprintSize(AssetDefinition);
	}

	const UBuildingAssetDefinition* ResolveAssetDefForHit(const FPrimaryAssetId& AssetId, const UWorld* World, const UObject* FallbackContext)
	{
		if (!AssetId.IsValid()) return nullptr;
		const UObject* ContextObj = World ? static_cast<const UObject*>(World) : FallbackContext;
		if (const UHB_BuildAssetRegistry* Registry = UHB_BuildAssetRegistry::Get(ContextObj))
		{
			if (const UBuildingAssetDefinition* Cached = Registry->FindAssetDefinition(AssetId)) return Cached;
		}
		const FSoftObjectPath AssetPath = UAssetManager::Get().GetPrimaryAssetPath(AssetId);
		if (!AssetPath.IsValid()) return nullptr;
		return Cast<UBuildingAssetDefinition>(AssetPath.TryLoad());
	}

	FHB_AssetClassification ClassifyAssetDefinition(const UBuildingAssetDefinition* AssetDef)
	{
		FHB_AssetClassification Info;
		if (!AssetDef) return Info;

		UClass* ActorClass = AssetDef->ActorClass.Get();
		if (!ActorClass && !AssetDef->ActorClass.IsNull()) ActorClass = AssetDef->ActorClass.LoadSynchronous();

		bool bSnapsToWallSurface = false;
		bool bSnapsToTableSurface = false;
		bool bSnapsToCeilingSurface = false;
		for (const UBuildPlacementRuleBase* Rule : AssetDef->PlacementRules)
		{
			if (const UHB_Rule_RequireSnap* RequireSnap = Cast<UHB_Rule_RequireSnap>(Rule))
			{
				Info.bIsSnapAttachment = true;
				if (RequireSnap->RequiredSocketCategoryTag.MatchesTag(HB_Tags::Surface::Wall)) bSnapsToWallSurface = true;
				if (RequireSnap->RequiredSocketCategoryTag.MatchesTag(HB_Tags::Surface::Table)) bSnapsToTableSurface = true;
				if (RequireSnap->RequiredSocketCategoryTag.MatchesTag(HB_Tags::Surface::Ceiling)) bSnapsToCeilingSurface = true;
			}
		}

		// 检查 CDO 是否提供 Surface.Table 槽位，避免将自定义桌子资产与桌饰混淆 (P1-13)
		bool bProvidesTableSurface = false;
		if (ActorClass && !ActorClass->IsChildOf(AHB_PlacedTableDecor::StaticClass()))
		{
			if (const AActor* CDO = ActorClass->GetDefaultObject<AActor>())
			{
				if (const UHB_SnapProviderComponent* Provider = CDO->FindComponentByClass<UHB_SnapProviderComponent>())
				{
					for (const FHB_SnapSocket& Sock : Provider->Sockets)
					{
						if (Sock.CategoryTag.MatchesTagExact(HB_Tags::Surface::Table))
						{
							bProvidesTableSurface = true;
							break;
						}
					}
				}
			}
		}

		Info.bIsFloor = (ActorClass && ActorClass->IsChildOf(AHB_PlacedFloor::StaticClass())) ||
			AssetDef->AssetTags.HasTag(HB_Tags::Socket::Floor) ||
			AssetDef->AssetTags.HasTag(HB_Tags::Surface::Floor);

		Info.bIsTable = (ActorClass && ActorClass->IsChildOf(AHB_PlacedTable::StaticClass())) ||
			(!bSnapsToTableSurface && bProvidesTableSurface);

		Info.bIsWallDecor = (ActorClass && ActorClass->IsChildOf(AHB_PlacedWallDecor::StaticClass())) ||
			bSnapsToWallSurface ||
			(!(ActorClass && ActorClass->IsChildOf(AHB_PlacedWall::StaticClass())) && AssetDef->AssetTags.HasTag(HB_Tags::Surface::Wall));

		// Table 与 TableDecor 严格互斥，杜绝桌子叠桌子自我豁免 (P1-13)
		Info.bIsTableDecor = !Info.bIsTable && (
			(ActorClass && ActorClass->IsChildOf(AHB_PlacedTableDecor::StaticClass())) ||
			bSnapsToTableSurface ||
			AssetDef->AssetTags.HasTag(HB_Tags::Surface::Table));

		Info.bIsCeilingDecor = (ActorClass && ActorClass->IsChildOf(AHB_PlacedCeilingDecor::StaticClass())) ||
			bSnapsToCeilingSurface ||
			(!(ActorClass && ActorClass->IsChildOf(AHB_PlacedCeiling::StaticClass())) && AssetDef->AssetTags.HasTag(HB_Tags::Surface::Ceiling));

		Info.bIsWall = !Info.bIsWallDecor && (
			(ActorClass && ActorClass->IsChildOf(AHB_PlacedWall::StaticClass())) ||
			AssetDef->AssetTags.HasTag(HB_Tags::Socket::Wall));

		Info.bIsCeiling = !Info.bIsCeilingDecor && (
			(ActorClass && ActorClass->IsChildOf(AHB_PlacedCeiling::StaticClass())) ||
			AssetDef->AssetTags.HasTag(HB_Tags::Socket::Ceiling));

		return Info;
	}

	/** 精确判断 Actor 是否派生自 ALandscapeProxy（无须额外链接 Landscape 模块，杜绝名称子串误伤，P1-13）。 */
	bool IsLandscapeProxyActor(const AActor* Actor)
	{
		if (!Actor) return false;
		static const FName LandscapeProxyClassName(TEXT("LandscapeProxy"));
		for (const UClass* Cls = Actor->GetClass(); Cls; Cls = Cls->GetSuperClass())
		{
			if (Cls->GetFName() == LandscapeProxyClassName) return true;
		}
		return false;
	}

	bool IsParcelLocked(const FParcelDefinition& ParcelDefinition)
	{
		if (!ParcelDefinition.bLocked) return false;
		if (ParcelDefinition.LockExpiresAt.GetTicks() > 0 && FDateTime::UtcNow() >= ParcelDefinition.LockExpiresAt)
		{
			return false;
		}
		return true;
	}

	bool IsWallNeighborExempt(
		const FVector& LocA,
		const FQuat& RotA,
		const FVector& LocB,
		const FQuat& RotB,
		const FVector& FootprintA,
		const FVector& FootprintB)
	{
		if (FMath::Abs(LocA.Z - LocB.Z) > 25.0f) return false;

		const FVector FwdA = FVector(RotA.GetForwardVector().X, RotA.GetForwardVector().Y, 0.0f).GetSafeNormal();
		const FVector FwdB = FVector(RotB.GetForwardVector().X, RotB.GetForwardVector().Y, 0.0f).GetSafeNormal();
		if (FwdA.IsNearlyZero() || FwdB.IsNearlyZero()) return false;

		const FVector EffB = FootprintB.IsNearlyZero() ? FootprintA : FootprintB;
		const float LenA = FMath::Max(FootprintA.X, 20.0f);
		const float LenB = FMath::Max(EffB.X, 20.0f);
		const float ThickA = FMath::Max(FootprintA.Y, 5.0f);
		const float ThickB = FMath::Max(EffB.Y, 5.0f);
		const float MaxThick = FMath::Max(ThickA, ThickB);

		const float AbsDot = FMath::Abs(FVector::DotProduct(FwdA, FwdB));
		const float Dist2D = FVector::Dist2D(LocA, LocB);

		// 垂直/斜交转角与 T 型连接豁免（按实际墙体长度动态计算最小中心距，阻断交叉互穿，P1-13）
		if (AbsDot < 0.95f)
		{
			const float MinCornerDist = FMath::Max(0.45f * FMath::Min(LenA, LenB) - 0.5f * MaxThick, 50.0f);
			return Dist2D >= MinCornerDist;
		}

		// 共线首尾拼接或相邻地板背靠背平行墙豁免（按实际墙长与墙厚动态计算，P1-13）
		const FVector Delta2D(LocA.X - LocB.X, LocA.Y - LocB.Y, 0.0f);
		const float LongitudinalDist = FMath::Abs(FVector::DotProduct(Delta2D, FwdA));
		const float MinLongitudinal = FMath::Max(0.5f * (LenA + LenB) - MaxThick - 2.0f, 10.0f);
		if (LongitudinalDist >= MinLongitudinal) return true;

		const FVector RightA(-FwdA.Y, FwdA.X, 0.0f);
		const float LateralDist = FMath::Abs(FVector::DotProduct(Delta2D, RightA));
		const float MinLateral = FMath::Max(0.5f * (ThickA + ThickB) - 1.0f, 5.0f);
		return LateralDist >= MinLateral;
	}

	bool IsSlabNeighborExempt(
		const FVector& LocA,
		const FVector& LocB,
		const FVector& FootprintA,
		const FVector& FootprintB)
	{
		if (FMath::Abs(LocA.Z - LocB.Z) > 10.0f) return false;
		const FVector EffB = FootprintB.IsNearlyZero() ? FootprintA : FootprintB;
		const float SpanX = 0.5f * (FMath::Max(FootprintA.X, 20.0f) + FMath::Max(EffB.X, 20.0f));
		const float SpanY = 0.5f * (FMath::Max(FootprintA.Y, 20.0f) + FMath::Max(EffB.Y, 20.0f));
		const float MinSlabDist = FMath::Max(FMath::Min(SpanX, SpanY) - 2.0f, 10.0f);
		return FVector::Dist2D(LocA, LocB) >= MinSlabDist;
	}

	bool IsNonBlockingOverlapComponent(const UPrimitiveComponent* Comp)
	{
		if (!Comp) return true;
		const ECollisionEnabled::Type CollisionEnabled = Comp->GetCollisionEnabled();
		if (CollisionEnabled == ECollisionEnabled::NoCollision) return true;
		if (CollisionEnabled == ECollisionEnabled::QueryOnly)
		{
			const bool bBlocksPlacement =
				Comp->GetCollisionResponseToChannel(ECC_WorldStatic) == ECR_Block ||
				Comp->GetCollisionResponseToChannel(ECC_WorldDynamic) == ECR_Block ||
				Comp->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block;
			if (!bBlocksPlacement) return true;
		}
		return false;
	}

	double Cross2D(const FVector2D& A, const FVector2D& B)
	{
		return A.X * B.Y - A.Y * B.X;
	}

	bool IsPointOnSegment2D(const FVector2D& Point, const FVector2D& A, const FVector2D& B, double Tolerance)
	{
		const FVector2D AB = B - A;
		const double LenSq = AB.SizeSquared();
		if (LenSq <= UE_DOUBLE_SMALL_NUMBER)
		{
			return FVector2D::DistSquared(Point, A) <= Tolerance * Tolerance;
		}
		const double T = FMath::Clamp(FVector2D::DotProduct(Point - A, AB) / LenSq, 0.0, 1.0);
		const FVector2D Closest = A + AB * T;
		return FVector2D::DistSquared(Point, Closest) <= Tolerance * Tolerance;
	}

	bool IsPointInsidePolygon(const FVector2D& Point, const FParcelBoundaryPolygon& Boundary, double EdgeTolerance = 1.5)
	{
		if (!Boundary.bClosed || Boundary.Points.Num() < 3) return true;

		bool bInside = false;
		const int32 PointCount = Boundary.Points.Num();

		for (int32 Index = 0, PreviousIndex = PointCount - 1; Index < PointCount; PreviousIndex = Index++)
		{
			const FVector2D& Current = Boundary.Points[Index].Position;
			const FVector2D& Previous = Boundary.Points[PreviousIndex].Position;

			// 边界边容差包含（避免半开射线法误拒落在最大 X/Y 边上的合法边缘建筑，P1-12）
			if (EdgeTolerance > 0.0 && IsPointOnSegment2D(Point, Previous, Current, EdgeTolerance))
			{
				return true;
			}

			const bool bCrossesY = (Current.Y > Point.Y) != (Previous.Y > Point.Y);
			if (bCrossesY)
			{
				// bCrossesY 为 true 时保证 Previous.Y != Current.Y，彻底消除 +KINDA_SMALL_NUMBER 除零漏洞 (P1-12)
				const double DeltaY = Previous.Y - Current.Y;
				if (FMath::Abs(DeltaY) > UE_DOUBLE_SMALL_NUMBER)
				{
					const double IntersectX = (Previous.X - Current.X) * (Point.Y - Current.Y) / DeltaY + Current.X;
					if (Point.X < IntersectX)
					{
						bInside = !bInside;
					}
				}
			}
		}

		return bInside;
	}

	/** 判断两条 2D 线段是否严格内交（排除端点贴边接触，用于凹多边形穿角检测，P1-12）。 */
	bool DoSegmentsStrictlyIntersect2D(const FVector2D& A1, const FVector2D& A2, const FVector2D& B1, const FVector2D& B2, double EndpointMargin = 2.0)
	{
		const FVector2D D1 = A2 - A1;
		const FVector2D D2 = B2 - B1;
		const double Denom = Cross2D(D1, D2);
		if (FMath::Abs(Denom) <= 1e-6) return false;

		const double Len1 = D1.Size();
		const double Len2 = D2.Size();
		if (Len1 <= EndpointMargin * 2.0 || Len2 <= EndpointMargin * 2.0) return false;

		const FVector2D Diff = B1 - A1;
		const double T = Cross2D(Diff, D2) / Denom;
		const double U = Cross2D(Diff, D1) / Denom;
		const double EpsT = FMath::Min(0.49, EndpointMargin / Len1);
		const double EpsU = FMath::Min(0.49, EndpointMargin / Len2);
		return (T > EpsT && T < 1.0 - EpsT) && (U > EpsU && U < 1.0 - EpsU);
	}

	/** 判断点是否严格位于凸四边形 OBB 内部（带内缩容差，检测凹多边形内凹顶点落入 OBB，P1-12）。 */
	bool IsPointStrictlyInsideConvexQuad2D(const FVector2D& Point, const TArray<FVector2D>& Quad, double InnerMargin = 2.0)
	{
		if (Quad.Num() != 4) return false;

		bool bAllPositive = true;
		bool bAllNegative = true;
		for (int32 i = 0; i < 4; ++i)
		{
			const FVector2D& A = Quad[i];
			const FVector2D& B = Quad[(i + 1) % 4];
			const FVector2D Edge = B - A;
			const double EdgeLen = Edge.Size();
			if (EdgeLen <= UE_DOUBLE_SMALL_NUMBER) return false;

			const double SignedDist = Cross2D(Edge, Point - A) / EdgeLen;
			if (SignedDist <= InnerMargin) bAllPositive = false;
			if (SignedDist >= -InnerMargin) bAllNegative = false;
		}
		return bAllPositive || bAllNegative;
	}

	TArray<FVector2D> BuildFootprintPoints(const FBuildPlacementQuery& Query, const FVector& FootprintSize)
	{
		TArray<FVector2D> Points;
		Points.Reserve(4);

		const FVector Scale = Query.PreviewTransform.GetScale3D();
		const float HalfX = FMath::Max(FMath::Abs(FootprintSize.X * Scale.X) * 0.5f, 1.f);
		const float HalfY = FMath::Max(FMath::Abs(FootprintSize.Y * Scale.Y) * 0.5f, 1.f);
		const FTransform ParcelInverse = Query.PlacementContext.ParcelWorldTransform.Inverse();
		const FTransform FootprintTransform(Query.PreviewTransform.GetRotation(), Query.PreviewTransform.GetLocation(), FVector::OneVector);
		const FVector LocalCorners[4] =
		{
			FVector(HalfX, HalfY, 0.f),
			FVector(HalfX, -HalfY, 0.f),
			FVector(-HalfX, -HalfY, 0.f),
			FVector(-HalfX, HalfY, 0.f)
		};

		for (const FVector& LocalCorner : LocalCorners)
		{
			const FVector WorldCorner = FootprintTransform.TransformPosition(LocalCorner);
			const FVector ParcelLocalCorner = ParcelInverse.TransformPosition(WorldCorner);
			Points.Add(FVector2D(ParcelLocalCorner.X, ParcelLocalCorner.Y));
		}

		return Points;
	}

	bool IsFootprintInsidePolygon(const FBuildPlacementQuery& Query, const FVector& FootprintSize, const FParcelBoundaryPolygon& Boundary, double EdgeTolerance = 1.5)
	{
		const TArray<FVector2D> FootprintPoints = BuildFootprintPoints(Query, FootprintSize);
		for (const FVector2D& Corner : FootprintPoints)
		{
			if (!IsPointInsidePolygon(Corner, Boundary, EdgeTolerance)) return false;
		}

		const FTransform ParcelInverse = Query.PlacementContext.ParcelWorldTransform.Inverse();
		const FVector CenterLocal = ParcelInverse.TransformPosition(Query.PreviewTransform.GetLocation());
		if (!IsPointInsidePolygon(FVector2D(CenterLocal.X, CenterLocal.Y), Boundary, EdgeTolerance)) return false;

		// 凹多边形检测：检查 OBB 边中点、OBB 边与多边形边严格相交、以及多边形凹顶点落入 OBB 内部 (P1-12)
		const int32 PolyCount = Boundary.Points.Num();
		if (Boundary.bClosed && PolyCount >= 3 && FootprintPoints.Num() == 4)
		{
			for (int32 EdgeIdx = 0; EdgeIdx < 4; ++EdgeIdx)
			{
				const FVector2D& Q0 = FootprintPoints[EdgeIdx];
				const FVector2D& Q1 = FootprintPoints[(EdgeIdx + 1) % 4];
				const FVector2D Mid = (Q0 + Q1) * 0.5;
				if (!IsPointInsidePolygon(Mid, Boundary, EdgeTolerance)) return false;

				for (int32 PolyIdx = 0; PolyIdx < PolyCount; ++PolyIdx)
				{
					const FVector2D& P0 = Boundary.Points[PolyIdx].Position;
					const FVector2D& P1 = Boundary.Points[(PolyIdx + 1) % PolyCount].Position;
					if (DoSegmentsStrictlyIntersect2D(Q0, Q1, P0, P1, FMath::Max(EdgeTolerance, 2.0)))
					{
						return false;
					}
				}
			}

			for (int32 PolyIdx = 0; PolyIdx < PolyCount; ++PolyIdx)
			{
				if (IsPointStrictlyInsideConvexQuad2D(Boundary.Points[PolyIdx].Position, FootprintPoints, FMath::Max(EdgeTolerance, 2.0)))
				{
					return false;
				}
			}
		}

		return true;
	}

	FBuildValidationStageResult MakeStageResult(bool bEvaluated, bool bPassed, EBuildValidationResult Result, const FText& Message)
	{
		FBuildValidationStageResult StageResult;
		StageResult.bEvaluated = bEvaluated;
		StageResult.bPassed = bPassed;
		StageResult.Result = Result;
		StageResult.Message = Message;
		return StageResult;
	}

	FBuildValidationStageResult ValidateCoarsePlacementInternal(const FBuildPlacementQuery& Query, bool bCheckFullFootprintForSnapStructurals)
	{
		const FParcelDefinition& ParcelDefinition = Query.PlacementContext.ParcelDefinition;

		const bool bHasRequestedParcel = Query.PlacementRequest.ParcelId.IsValid();
		const bool bHasContextParcel = ParcelDefinition.ParcelId.IsValid();

		if (bHasRequestedParcel || bHasContextParcel)
		{
			if (!bHasRequestedParcel || !bHasContextParcel) return MakeStageResult(true, false, EBuildValidationResult::UnknownParcel, NSLOCTEXT("HomelandBuilder", "NoParcelBound", "未绑定有效建造地皮。"));
			if (Query.PlacementRequest.ParcelId.Value != ParcelDefinition.ParcelId.Value) return MakeStageResult(true, false, EBuildValidationResult::OwnershipDenied, NSLOCTEXT("HomelandBuilder", "ParcelMismatch", "Placement request targets a different parcel."));
			if (IsParcelLocked(ParcelDefinition)) return MakeStageResult(true, false, EBuildValidationResult::OwnershipDenied, NSLOCTEXT("HomelandBuilder", "ParcelLocked", "地皮当前处于锁定状态，无法建造。"));
			if (ParcelDefinition.Boundary.Points.Num() < 3 || !ParcelDefinition.Boundary.bClosed) return MakeStageResult(true, false, EBuildValidationResult::OutOfBounds, NSLOCTEXT("HomelandBuilder", "BoundaryUndefined", "地皮边界未定义或未闭合。"));

			const FHB_AssetClassification AssetInfo = ClassifyAssetDefinition(Query.AssetDefinition);

			// 地板（Floor）必须放置在地皮地表标高容差范围内（±38cm 兼容平地与缓坡，拦截 >=50cm 高台与悬空放置）
			if (AssetInfo.bIsFloor)
			{
				const float PlacementZ = Query.PreviewTransform.GetLocation().Z;
				const float ParcelGroundZ = Query.PlacementContext.ParcelWorldTransform.GetLocation().Z;
				if (PlacementZ < ParcelGroundZ - 38.0f) return MakeStageResult(true, false, EBuildValidationResult::HeightOutOfBounds, NSLOCTEXT("HomelandBuilder", "FloorHeightOutOfBoundsBelow", "地板不能放置在建造区地表以下。"));
				if (FMath::Abs(PlacementZ - ParcelGroundZ) > 38.0f && !AssetInfo.bIsSnapAttachment) return MakeStageResult(true, false, EBuildValidationResult::HeightOutOfBounds, NSLOCTEXT("HomelandBuilder", "FloorHeightOutOfBounds", "地板只能放置在建造区地表或吸附结构上。"));
			}

			// 附着型小挂饰（墙饰、桌饰、吊灯、作物等）仅校验中心点在地皮多边形内；
			// 吸附型大结构件（墙、天花板、地板）在解析最终吸附变换后（或直接调用粗检时）校验完整占地四角与凹边界相交 (P1-12)
			const bool bIsStructuralBuilding = AssetInfo.bIsFloor || AssetInfo.bIsWall || AssetInfo.bIsCeiling;
			if (AssetInfo.bIsSnapAttachment && (!bIsStructuralBuilding || !bCheckFullFootprintForSnapStructurals))
			{
				const FTransform ParcelInverse = Query.PlacementContext.ParcelWorldTransform.Inverse();
				const FVector ParcelLocalPos = ParcelInverse.TransformPosition(Query.PreviewTransform.GetLocation());
				if (!IsPointInsidePolygon(FVector2D(ParcelLocalPos.X, ParcelLocalPos.Y), ParcelDefinition.Boundary, 5.0))
				{
					return MakeStageResult(true, false, EBuildValidationResult::OutOfBounds, NSLOCTEXT("HomelandBuilder", "OutsideBoundary", "Placement footprint is outside the parcel boundary."));
				}
				return MakeStageResult(true, true, EBuildValidationResult::Valid, NSLOCTEXT("HomelandBuilder", "InsideBoundary", "Placement footprint is inside the parcel boundary."));
			}

			const FVector FootprintSize = ResolveFootprintSize(Query.AssetDefinition);
			const double EdgeTolerance = AssetInfo.bIsSnapAttachment ? 5.0 : 1.5;
			if (!IsFootprintInsidePolygon(Query, FootprintSize, ParcelDefinition.Boundary, EdgeTolerance))
			{
				return MakeStageResult(true, false, EBuildValidationResult::OutOfBounds, NSLOCTEXT("HomelandBuilder", "OutsideBoundary", "Placement footprint is outside the parcel boundary."));
			}

			return MakeStageResult(true, true, EBuildValidationResult::Valid, NSLOCTEXT("HomelandBuilder", "InsideBoundary", "Placement footprint is inside the parcel boundary."));
		}

		if (IsParcelLocked(ParcelDefinition)) return MakeStageResult(true, false, EBuildValidationResult::OwnershipDenied, NSLOCTEXT("HomelandBuilder", "ParcelLocked", "地皮当前处于锁定状态，无法建造。"));
		if (ParcelDefinition.Boundary.Points.Num() < 3 || !ParcelDefinition.Boundary.bClosed) return MakeStageResult(true, true, EBuildValidationResult::Valid, NSLOCTEXT("HomelandBuilder", "BoundarySkipped", "Parcel boundary is not defined; coarse validation skipped."));

		const FVector FootprintSize = ResolveFootprintSize(Query.AssetDefinition);
		if (!IsFootprintInsidePolygon(Query, FootprintSize, ParcelDefinition.Boundary, 1.5))
		{
			return MakeStageResult(true, false, EBuildValidationResult::OutOfBounds, NSLOCTEXT("HomelandBuilder", "OutsideBoundary", "Placement footprint is outside the parcel boundary."));
		}

		return MakeStageResult(true, true, EBuildValidationResult::Valid, NSLOCTEXT("HomelandBuilder", "InsideBoundary", "Placement footprint is inside the parcel boundary."));
	}
}

FBuildPlacementValidationResult UHB_PlacementValidationLibrary::ValidatePlacement(const FBuildPlacementQuery& Query)
{
	FBuildPlacementValidationResult Validation;

	const UObject* SettingsContext = Query.World ? static_cast<const UObject*>(Query.World.Get()) : static_cast<const UObject*>(Query.PlacementContext.World.Get());
	const FHB_FeatureConfig& ActiveConfig = UHB_DeveloperSettings::GetActiveConfig(SettingsContext);
	if (!ActiveConfig.BuildPlacement.bEnableBuildingPlacement)
	{
		Validation.bCanPlace = false;
		Validation.FinalResult = EBuildValidationResult::RuleRejected;
		Validation.FinalMessage = NSLOCTEXT("HomelandBuilder", "PlacementDisabledBySettings", "Building placement is disabled in global settings.");
		return Validation;
	}

	if (!Query.AssetDefinition)
	{
		Validation.FinalResult = EBuildValidationResult::AssetMissing;
		Validation.FinalMessage = NSLOCTEXT("HomelandBuilder", "AssetMissing", "Building asset is missing.");
		return Validation;
	}

	// 吸附规则解析前，吸附型结构件先按光标中心做预筛（允许边缘向内吸附）；吸附后下方再以 ResolvedSnapTransform 复跑完整边界校验 (P1-12)
	Validation.Coarse = ValidateCoarsePlacementInternal(Query, /*bCheckFullFootprintForSnapStructurals*/ false);
	if (!Validation.Coarse.bPassed)
	{
		Validation.bCanPlace = false;
		Validation.FinalResult = Validation.Coarse.Result;
		Validation.FinalMessage = Validation.Coarse.Message;
		return Validation;
	}

	Validation.Medium = ValidateMediumPlacement(Query);
	if (!Validation.Medium.bPassed)
	{
		Validation.bCanPlace = false;
		Validation.FinalResult = Validation.Medium.Result;
		Validation.FinalMessage = Validation.Medium.Message;
		return Validation;
	}

	Validation.Rules = ValidateAssetPlacementRules(Query);
	if (!Validation.Rules.bPassed)
	{
		Validation.bCanPlace = false;
		Validation.FinalResult = Validation.Rules.Result;
		Validation.FinalMessage = Validation.Rules.Message;
		return Validation;
	}

	// Rules stage 命中 Snap Rule 时把 ResolvedSnapTransform 与 ResolvedSnapHandle 透传到主 result。
	// 调用方（BuildAuthorityService / BuildModeSubsystem）在 IsAllowed() 通过后据此替换 RequestedTransform。
	if (Validation.Rules.bResolvedSnapTransformValid)
	{
		Validation.bResolvedSnapTransformValid = true;
		Validation.ResolvedSnapTransform = Validation.Rules.ResolvedSnapTransform;
		Validation.ResolvedSnapHandle = Validation.Rules.ResolvedSnapHandle;
	}

	FBuildPlacementQuery FineQuery = Query;
	if (Validation.Rules.bResolvedSnapTransformValid)
	{
		FineQuery.PreviewTransform = Validation.Rules.ResolvedSnapTransform;
		FineQuery.CachedSnapHandle = Validation.Rules.ResolvedSnapHandle;

		// 吸附解析后用最终 ResolvedSnapTransform 复跑 Coarse 边界校验，彻底堵死经吸附偏移逃逸地皮边界的漏洞 (P1-12)
		const FBuildValidationStageResult PostSnapCoarse = ValidateCoarsePlacementInternal(FineQuery, /*bCheckFullFootprintForSnapStructurals*/ true);
		if (!PostSnapCoarse.bPassed)
		{
			Validation.Coarse = PostSnapCoarse;
			Validation.bCanPlace = false;
			Validation.FinalResult = PostSnapCoarse.Result;
			Validation.FinalMessage = PostSnapCoarse.Message;
			return Validation;
		}
	}

	Validation.Fine = ValidateFinePlacement(FineQuery);
	if (!Validation.Fine.bPassed)
	{
		Validation.bCanPlace = false;
		Validation.FinalResult = Validation.Fine.Result;
		Validation.FinalMessage = Validation.Fine.Message;
		return Validation;
	}

	Validation.bCanPlace = true;
	Validation.FinalResult = EBuildValidationResult::Valid;
	Validation.FinalMessage = NSLOCTEXT("HomelandBuilder", "PlacementValid", "Placement is valid.");
	return Validation;
}

FBuildValidationStageResult UHB_PlacementValidationLibrary::ValidateCoarsePlacement(const FBuildPlacementQuery& Query)
{
	return ValidateCoarsePlacementInternal(Query, /*bCheckFullFootprintForSnapStructurals*/ true);
}

FBuildValidationStageResult UHB_PlacementValidationLibrary::ValidateMediumPlacement(const FBuildPlacementQuery& Query)
{
	const UBuildingAssetDefinition* AssetDefinition = Query.AssetDefinition;
	if (!AssetDefinition)
	{
		return MakeStageResult(true, false, EBuildValidationResult::AssetMissing, NSLOCTEXT("HomelandBuilder", "AssetMissingMedium", "Building asset is missing."));
	}

	const FParcelDefinition& ParcelDefinition = Query.PlacementContext.ParcelDefinition;
	if (AssetDefinition->AllowedSocketTags.IsEmpty() && ParcelDefinition.AllowedTemplateTags.IsEmpty() && ParcelDefinition.Sockets.Num() == 0)
	{
		return MakeStageResult(true, true, EBuildValidationResult::Valid, NSLOCTEXT("HomelandBuilder", "MediumSkipped", "No socket or template restrictions are defined."));
	}

	if (!ParcelDefinition.AllowedTemplateTags.IsEmpty() && !AssetDefinition->AssetTags.HasAny(ParcelDefinition.AllowedTemplateTags))
	{
		return MakeStageResult(true, false, EBuildValidationResult::SocketMismatch, NSLOCTEXT("HomelandBuilder", "TemplateTagMismatch", "Asset tags do not match the parcel template tags."));
	}

	const bool bHasRequestedSocket = !Query.PlacementRequest.TargetSocketName.IsNone() || Query.PlacementRequest.TargetSocketTag.IsValid();
	if (bHasRequestedSocket && !AssetDefinition->AllowedSocketTags.IsEmpty() && ParcelDefinition.Sockets.Num() > 0)
	{
		const FTransform ParcelTransform = Query.PlacementContext.ParcelWorldTransform;
		const float SnapTolerance = FMath::Max(Query.PlacementRequest.SocketSnapTolerance, 0.f);
		for (const FParcelSocketDefinition& ParcelSocket : ParcelDefinition.Sockets)
		{
			if (!ParcelSocket.SocketTag.IsValid())
			{
				continue;
			}

			FGameplayTagContainer SocketTags;
			SocketTags.AddTag(ParcelSocket.SocketTag);
			const bool bTagAllowed = AssetDefinition->AllowedSocketTags.HasAny(SocketTags);
			const bool bRequestedTagMatches = !Query.PlacementRequest.TargetSocketTag.IsValid() ||
				Query.PlacementRequest.TargetSocketTag.MatchesTag(ParcelSocket.SocketTag) ||
				ParcelSocket.SocketTag.MatchesTag(Query.PlacementRequest.TargetSocketTag);
			const bool bRequestedNameMatches = Query.PlacementRequest.TargetSocketName.IsNone() ||
				Query.PlacementRequest.TargetSocketName == ParcelSocket.SocketName;
			if (!bTagAllowed || !bRequestedTagMatches || !bRequestedNameMatches)
			{
				continue;
			}

			const FTransform SocketLocalTransform(
				ParcelSocket.LocalTransform.Rotation,
				ParcelSocket.LocalTransform.Location,
				ParcelSocket.LocalTransform.Scale3D);
			const FVector SocketWorldLocation = ParcelTransform.TransformPosition(SocketLocalTransform.GetLocation());
			if (FVector::DistSquared(SocketWorldLocation, Query.PreviewTransform.GetLocation()) <= FMath::Square(SnapTolerance))
			{
				return MakeStageResult(true, true, EBuildValidationResult::Valid, NSLOCTEXT("HomelandBuilder", "MediumValid", "Template and socket validation passed."));
			}
		}

		return MakeStageResult(true, false, EBuildValidationResult::SocketMismatch, NSLOCTEXT("HomelandBuilder", "SocketMismatch", "No matching parcel socket is within snap tolerance."));
	}

	return MakeStageResult(true, true, EBuildValidationResult::Valid, NSLOCTEXT("HomelandBuilder", "MediumValid", "Template and socket validation passed."));
}

FBuildValidationStageResult UHB_PlacementValidationLibrary::ValidateAssetPlacementRules(const FBuildPlacementQuery& Query)
{
	const UObject* SettingsContext = Query.World ? static_cast<const UObject*>(Query.World.Get()) : static_cast<const UObject*>(Query.PlacementContext.World.Get());
	if (!UHB_DeveloperSettings::GetActiveConfig(SettingsContext).BuildPlacement.bEnablePlacementAssetRules)
	{
		return MakeStageResult(false, true, EBuildValidationResult::Valid, NSLOCTEXT("HomelandBuilder", "AssetRulesDisabled", "Asset placement rules disabled by global settings."));
	}

	const UBuildingAssetDefinition* AssetDefinition = Query.AssetDefinition;
	if (!AssetDefinition)
	{
		return MakeStageResult(true, false, EBuildValidationResult::AssetMissing, NSLOCTEXT("HomelandBuilder", "AssetMissingRules", "Building asset is missing."));
	}

	if (AssetDefinition->PlacementRules.IsEmpty())
	{
		return MakeStageResult(false, true, EBuildValidationResult::Valid, NSLOCTEXT("HomelandBuilder", "AssetRulesSkipped", "No asset placement rules are defined."));
	}

	FBuildPlacementContext RuleContext = Query.PlacementContext;
	if (!RuleContext.World)
	{
		RuleContext.World = Query.World;
	}

	bool StageOutSnapTransformValid = false;
	FTransform ResolvedSnap = FTransform::Identity;
	FHB_SnapSocketHandle ResolvedSnapHandle;

	for (const TObjectPtr<UBuildPlacementRuleBase>& Rule : AssetDefinition->PlacementRules)
	{
		if (!Rule)
		{
			return MakeStageResult(true, false, EBuildValidationResult::RuleRejected, NSLOCTEXT("HomelandBuilder", "AssetRuleMissing", "Asset contains an empty placement rule entry."));
		}

		FBuildResult RuleResult = Rule->Evaluate(RuleContext, Query.PlacementRequest, AssetDefinition);
		if (!RuleResult.bSuccess || RuleResult.ValidationResult != EBuildValidationResult::Valid)
		{
			const EBuildValidationResult RejectionResult = RuleResult.ValidationResult == EBuildValidationResult::Valid
				? EBuildValidationResult::RuleRejected
				: RuleResult.ValidationResult;
			const FText RejectionMessage = RuleResult.Message.IsEmpty()
				? NSLOCTEXT("HomelandBuilder", "AssetRuleRejected", "Asset placement rule rejected the request.")
				: RuleResult.Message;
			return MakeStageResult(true, false, RejectionResult, RejectionMessage);
		}

		// 透传 Snap Rule 输出的 ResolvedSnapTransform。第一个填的赢；后续 Rule 若也输出非空
		// 但与已有的 transform 不一致，记 Warning（设计期问题，不阻断验证）。
		if (RuleResult.bResolvedSnapTransformValid)
		{
			if (StageOutSnapTransformValid && !ResolvedSnap.Equals(RuleResult.ResolvedSnapTransform, KINDA_SMALL_NUMBER))
			{
				UE_LOG(LogHomelandBuilder, Warning,
					TEXT("ValidateAssetPlacementRules: multiple rules on asset %s output ResolvedSnapTransform; "
					     "later rule output is ignored. Designer should ensure at most one snap rule per asset."),
					*GetNameSafe(AssetDefinition));
			}
			else if (!StageOutSnapTransformValid)
			{
				StageOutSnapTransformValid = true;
				ResolvedSnap = RuleResult.ResolvedSnapTransform;
				ResolvedSnapHandle = RuleResult.ResolvedSnapHandle;
			}
		}
	}

	FBuildValidationStageResult Stage = MakeStageResult(true, true, EBuildValidationResult::Valid, NSLOCTEXT("HomelandBuilder", "AssetRulesValid", "Asset placement rules passed."));
	Stage.bResolvedSnapTransformValid = StageOutSnapTransformValid;
	Stage.ResolvedSnapTransform = ResolvedSnap;
	Stage.ResolvedSnapHandle = ResolvedSnapHandle;
	return Stage;
}

bool UHB_PlacementValidationLibrary::ResolvePlacedHitKind(
	const AActor* HitActor,
	const UPrimitiveComponent* HitComp,
	int32 HitItemIndex,
	const UWorld* World,
	FHB_ResolvedPlacedHit& OutResolved)
{
	OutResolved = FHB_ResolvedPlacedHit();
	if (!HitActor) return false;

	if (const AHB_PlacedActorBase* PlacedActor = Cast<AHB_PlacedActorBase>(HitActor))
	{
		OutResolved.bIsPlacedObject = true;
		OutResolved.bIsHismInstance = false;
		OutResolved.ObjectId = PlacedActor->GetPlacedObjectId();
		OutResolved.WorldLocation = PlacedActor->GetActorLocation();
		OutResolved.WorldRotation = PlacedActor->GetActorQuat();
		OutResolved.bIsFloor = PlacedActor->IsA<AHB_PlacedFloor>();
		OutResolved.bIsWall = PlacedActor->IsA<AHB_PlacedWall>();
		OutResolved.bIsCeiling = PlacedActor->IsA<AHB_PlacedCeiling>();
		OutResolved.bIsTable = PlacedActor->IsA<AHB_PlacedTable>();
		OutResolved.bIsWallDecor = PlacedActor->IsA<AHB_PlacedWallDecor>();
		OutResolved.bIsTableDecor = PlacedActor->IsA<AHB_PlacedTableDecor>();
		OutResolved.bIsCeilingDecor = PlacedActor->IsA<AHB_PlacedCeilingDecor>();

		if (const UStaticMeshComponent* RootMesh = PlacedActor->GetRootMeshComponent())
		{
			const FBox LocalBox = RootMesh->CalcBounds(FTransform::Identity).GetBox();
			if (LocalBox.IsValid)
			{
				OutResolved.FootprintSize = (LocalBox.GetSize() * RootMesh->GetComponentScale().GetAbs()).GetAbs();
			}
		}
		return true;
	}

	if (const AParcelRuntimeActor* ParcelActor = Cast<AParcelRuntimeActor>(HitActor))
	{
		if (HitComp && HitComp->IsA<UInstancedStaticMeshComponent>())
		{
			OutResolved.bIsHismInstance = true;
			if (const UHB_InstancedLayoutRendererComponent* InstRenderer = ParcelActor->GetInstancedLayoutRenderer())
			{
				FGuid HitGuid;
				if (HitItemIndex != INDEX_NONE && InstRenderer->FindGuidByInstance(HitComp, HitItemIndex, HitGuid))
				{
					OutResolved.bIsPlacedObject = true;
					OutResolved.ObjectId = HitGuid;

					FPlacedObjectRecord HitRecord;
					if (ParcelActor->GetBuildReplicationComponent() &&
						ParcelActor->GetBuildReplicationComponent()->FindRecord(FPlacedObjectId(HitGuid), HitRecord))
					{
						OutResolved.WorldLocation = HitRecord.Transform.Location;
						OutResolved.WorldRotation = HitRecord.Transform.Rotation.Quaternion();

						if (const UBuildingAssetDefinition* HitDef = ResolveAssetDefForHit(HitRecord.AssetId, World, ParcelActor))
						{
							OutResolved.AssetDefinition = HitDef;
							const FVector RecordScale = HitRecord.Transform.Scale3D.IsNearlyZero()
								? FVector::OneVector
								: HitRecord.Transform.Scale3D.GetAbs();
							OutResolved.FootprintSize = (ResolveFootprintSize(HitDef) * RecordScale).GetAbs();

							const FHB_AssetClassification Info = ClassifyAssetDefinition(HitDef);
							OutResolved.bIsFloor = Info.bIsFloor;
							OutResolved.bIsWall = Info.bIsWall;
							OutResolved.bIsCeiling = Info.bIsCeiling;
							OutResolved.bIsTable = Info.bIsTable;
							OutResolved.bIsWallDecor = Info.bIsWallDecor;
							OutResolved.bIsTableDecor = Info.bIsTableDecor;
							OutResolved.bIsCeilingDecor = Info.bIsCeilingDecor;
						}
					}
					return true;
				}
			}
			return true;
		}
	}

	return false;
}

bool UHB_PlacementValidationLibrary::IsValidFreePlacementSupport(
	const AActor* Actor,
	const UPrimitiveComponent* Comp,
	bool bPlacingFloor,
	int32 HitItemIndex,
	const UWorld* World)
{
	if (!Actor) return false;
	if (Actor->IsA<APawn>() || Actor->IsA<AHB_PickupActor>()) return false;

	FHB_ResolvedPlacedHit Resolved;
	if (ResolvePlacedHitKind(Actor, Comp, HitItemIndex, World ? World : Actor->GetWorld(), Resolved))
	{
		if (Resolved.bIsPlacedObject)
		{
			// 客户端 AHB_PlacedFloor 与 DedicatedServer HISM 地板行为 100% 对齐 (P0-01)
			if (!Resolved.bIsFloor) return false;
			if (bPlacingFloor) return false;
			return true;
		}
		if (Resolved.bIsHismInstance) return false;
	}

	if (Actor->IsA<AParcelRuntimeActor>()) return false;
	return true;
}

FBuildValidationStageResult UHB_PlacementValidationLibrary::ValidateFinePlacement(const FBuildPlacementQuery& Query)
{
	const UObject* SettingsContext = Query.World ? static_cast<const UObject*>(Query.World.Get()) : static_cast<const UObject*>(Query.PlacementContext.World.Get());
	if (!UHB_DeveloperSettings::GetActiveConfig(SettingsContext).BuildPlacement.bEnablePlacementCollisionCheck)
	{
		return MakeStageResult(false, true, EBuildValidationResult::Valid, NSLOCTEXT("HomelandBuilder", "FineCollisionDisabled", "Fine collision validation disabled by global settings."));
	}

	const UWorld* World = Query.World;
	if (!World)
	{
		return MakeStageResult(false, true, EBuildValidationResult::Valid, NSLOCTEXT("HomelandBuilder", "FineSkipped", "World is unavailable; collision validation skipped."));
	}

	const FHB_AssetClassification AssetInfo = ClassifyAssetDefinition(Query.AssetDefinition);
	const bool bIsSnapAttachment = AssetInfo.bIsSnapAttachment;
	const bool bIsWallDecor = AssetInfo.bIsWallDecor;
	const bool bIsTableDecor = AssetInfo.bIsTableDecor;
	const bool bIsCeilingDecor = AssetInfo.bIsCeilingDecor;
	const bool bIsFloor = AssetInfo.bIsFloor;
	const bool bIsWall = AssetInfo.bIsWall;
	const bool bIsCeiling = AssetInfo.bIsCeiling;

	const FVector FootprintSize = ResolveFootprintSize(Query.AssetDefinition);
	const FVector Scale = Query.PreviewTransform.GetScale3D();
	const FVector AbsScale(FMath::Abs(Scale.X), FMath::Abs(Scale.Y), FMath::Abs(Scale.Z));
	const FVector EffectiveFootprintSize(
		FMath::Max(FootprintSize.X * AbsScale.X, 2.f),
		FMath::Max(FootprintSize.Y * AbsScale.Y, 2.f),
		FMath::Max(FootprintSize.Z * AbsScale.Z, 2.f));
	FVector BoxExtent = EffectiveFootprintSize * 0.5f;

	// Shift the collision box along PlacementQuat.GetUpVector() so upright buildings clear supporting ground
	// and inverted ceiling lamps/decors project downward below the ceiling rather than upward into it (P1-13).
	const float BaseHalfZ = BoxExtent.Z;
	const float GroundClearance = BaseHalfZ <= 15.f ? FMath::Max(3.0f, BaseHalfZ * 0.3f) : FMath::Clamp(BaseHalfZ * 0.1f, 2.5f, FMath::Max(2.5f, BaseHalfZ * 0.5f));
	const float EffectiveHalfZ = FMath::Max(1.0f, BaseHalfZ - GroundClearance * 0.5f);
	const FVector PlacementLoc = Query.PreviewTransform.GetLocation();
	const FQuat PlacementQuat = Query.PreviewTransform.GetRotation();
	const FVector PlacementUp = PlacementQuat.GetUpVector().GetSafeNormal();
	const float PlacementBottomZ = PlacementLoc.Z;
	const FVector QueryLocation = PlacementLoc + PlacementUp * (GroundClearance + EffectiveHalfZ);
	BoxExtent.Z = EffectiveHalfZ * 0.95f;
	BoxExtent.X *= 0.95f;
	BoxExtent.Y *= 0.95f;

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_WorldStatic);
	ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);
	ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);

	FCollisionQueryParams QueryParams(TEXT("HomelandBuilderPlacementValidation"), false);
	QueryParams.bTraceComplex = false;
	if (Query.IgnoredActor) QueryParams.AddIgnoredActor(Query.IgnoredActor);
	for (const TObjectPtr<AActor>& IgnoredActor : Query.IgnoredActors)
	{
		if (IgnoredActor) QueryParams.AddIgnoredActor(IgnoredActor.Get());
	}
	for (const TObjectPtr<UPrimitiveComponent>& IgnoredComp : Query.IgnoredComponents)
	{
		if (IgnoredComp) QueryParams.AddIgnoredComponent(IgnoredComp.Get());
	}

	// 记录经由地面支撑探测确认的合法地板 HISM 实例 GUID（避免在 DS 上误忽略整桶 HISM 组件）
	TSet<FGuid> SupportedHismInstanceGuids;
	bool bHasValidGroundSupport = false;

	// 向下探测 [Z+5 .. Z-15] 识别底部承载面（Client Actor 与 DS HISM 共用 ResolvePlacedHitKind，P0-01 / P1-13）
	{
		FCollisionQueryParams GroundTraceParams(TEXT("HomelandBuilderGroundSupportTrace"), false);
		if (Query.IgnoredActor) GroundTraceParams.AddIgnoredActor(Query.IgnoredActor);
		for (const TObjectPtr<AActor>& IgnoredActor : Query.IgnoredActors)
		{
			if (IgnoredActor) GroundTraceParams.AddIgnoredActor(IgnoredActor.Get());
		}
		for (const TObjectPtr<UPrimitiveComponent>& IgnoredComp : Query.IgnoredComponents)
		{
			if (IgnoredComp) GroundTraceParams.AddIgnoredComponent(IgnoredComp.Get());
		}

		const FVector SupportTraceStart = PlacementLoc + FVector(0.f, 0.f, 5.f);
		const FVector SupportTraceEnd = PlacementLoc - FVector(0.f, 0.f, 15.f);
		const FCollisionShape SupportBox = FCollisionShape::MakeBox(FVector(FMath::Max(1.f, BoxExtent.X * 0.8f), FMath::Max(1.f, BoxExtent.Y * 0.8f), 1.0f));

		TArray<FHitResult> GroundHits;
		if (!World->SweepMultiByChannel(GroundHits, SupportTraceStart, SupportTraceEnd, PlacementQuat, ECC_WorldStatic, SupportBox, GroundTraceParams))
		{
			World->SweepMultiByChannel(GroundHits, SupportTraceStart, SupportTraceEnd, PlacementQuat, ECC_Visibility, SupportBox, GroundTraceParams);
		}

		FHitResult CenterHit;
		if (World->LineTraceSingleByChannel(CenterHit, PlacementLoc + FVector(0.f, 0.f, 15.f), SupportTraceEnd, ECC_WorldStatic, GroundTraceParams) ||
			World->LineTraceSingleByChannel(CenterHit, PlacementLoc + FVector(0.f, 0.f, 15.f), SupportTraceEnd, ECC_Visibility, GroundTraceParams))
		{
			GroundHits.Add(CenterHit);
		}

		for (const FHitResult& GHit : GroundHits)
		{
			AActor* GroundActor = GHit.GetActor();
			if (!GroundActor) continue;
			UPrimitiveComponent* HitComp = GHit.GetComponent();
			if (HitComp && IsNonBlockingOverlapComponent(HitComp)) continue;

			FHB_ResolvedPlacedHit GroundResolved;
			ResolvePlacedHitKind(GroundActor, HitComp, GHit.Item, World, GroundResolved);

			if (!IsValidFreePlacementSupport(GroundActor, HitComp, bIsFloor, GHit.Item, World))
			{
				if (!bIsSnapAttachment)
				{
					if (bIsWall && GroundResolved.bIsWall && IsWallNeighborExempt(PlacementLoc, PlacementQuat, GroundResolved.WorldLocation, GroundResolved.WorldRotation, EffectiveFootprintSize, GroundResolved.FootprintSize)) continue;
					if (bIsFloor && GroundResolved.bIsFloor && IsSlabNeighborExempt(PlacementLoc, GroundResolved.WorldLocation, EffectiveFootprintSize, GroundResolved.FootprintSize)) continue;
					if (bIsFloor && GroundResolved.bIsWall && GroundResolved.WorldLocation.Z >= PlacementBottomZ + EffectiveFootprintSize.Z - 2.0f) continue;
					return MakeStageResult(true, false, EBuildValidationResult::CollisionBlocked, NSLOCTEXT("HomelandBuilder", "CannotStackOnBuilding", "不能在该建筑上方直接叠放。"));
				}
				continue;
			}

			bHasValidGroundSupport = true;

			if (IsLandscapeProxyActor(GroundActor))
			{
				QueryParams.AddIgnoredActor(GroundActor);
			}
			else if (GHit.ImpactNormal.Z >= 0.7f && FMath::Abs(GHit.ImpactPoint.Z - PlacementBottomZ) <= 10.0f)
			{
				if (GroundResolved.bIsHismInstance && GroundResolved.bIsPlacedObject)
				{
					SupportedHismInstanceGuids.Add(GroundResolved.ObjectId);
				}
				else if (HitComp)
				{
					QueryParams.AddIgnoredComponent(HitComp);
				}
				else if (!GroundActor->IsA<AParcelRuntimeActor>())
				{
					QueryParams.AddIgnoredActor(GroundActor);
				}
			}
		}

		// 防悬空放置校验：非吸附自由构件无底部支撑时，若下方存在真实地面或高度偏离地皮基准面 > 38cm，拒绝悬空放置 (P1-13)
		if (!bIsSnapAttachment && !bHasValidGroundSupport)
		{
			const float ParcelGroundZ = Query.PlacementContext.ParcelWorldTransform.GetLocation().Z;
			bool bHasWorldGeometryBelow = false;
			FHitResult DeepHit;
			const FVector DeepStart = PlacementLoc - FVector(0.f, 0.f, 10.f);
			const FVector DeepEnd = PlacementLoc - FVector(0.f, 0.f, 10000.f);
			if (World->LineTraceSingleByChannel(DeepHit, DeepStart, DeepEnd, ECC_WorldStatic, GroundTraceParams) ||
				World->LineTraceSingleByChannel(DeepHit, DeepStart, DeepEnd, ECC_Visibility, GroundTraceParams))
			{
				const UPrimitiveComponent* DeepComp = DeepHit.GetComponent();
				if (DeepHit.GetActor() && (!DeepComp || !IsNonBlockingOverlapComponent(DeepComp)))
				{
					bHasWorldGeometryBelow = true;
				}
			}

			if (bHasWorldGeometryBelow || FMath::Abs(PlacementBottomZ - ParcelGroundZ) > 38.0f)
			{
				return MakeStageResult(true, false, EBuildValidationResult::HeightOutOfBounds, NSLOCTEXT("HomelandBuilder", "AirbornePlacementRejected", "物体必须放置在地面或有效支撑面上，不能悬空放置。"));
			}
		}
	}

	auto IsSameKindStructuralActor = [&](const AActor* OtherActor) -> bool
	{
		if (!OtherActor) return false;
		return (bIsFloor && OtherActor->IsA<AHB_PlacedFloor>()) ||
			(bIsWall && OtherActor->IsA<AHB_PlacedWall>()) ||
			(bIsCeiling && OtherActor->IsA<AHB_PlacedCeiling>());
	};

	// 通用化：若资产带 RequireSnap rule 且能找到匹配 socket，把非同类承载基座 Provider OwnerActor 加进 ignore list，
	// 让 Fine 物理 sweep 不被基座本身挡住（同类地板/墙壁/天花板邻居仍交由 IsSlabNeighborExempt / IsWallNeighborExempt 判定重叠）。
	FHB_SnapSocketHandle EffectiveSnapHandle = Query.CachedSnapHandle;
	if (EffectiveSnapHandle.IsValid())
	{
		if (UHB_SnapRegistry* SnapRegistry = World->GetSubsystem<UHB_SnapRegistry>())
		{
			if (AActor* ProviderOwner = SnapRegistry->GetProviderOwnerActor(EffectiveSnapHandle.ProviderId))
			{
				if (!IsSameKindStructuralActor(ProviderOwner)) QueryParams.AddIgnoredActor(ProviderOwner);
			}
		}
	}
	else if (Query.AssetDefinition)
	{
		if (UHB_SnapRegistry* SnapRegistry = World->GetSubsystem<UHB_SnapRegistry>())
		{
			for (UBuildPlacementRuleBase* Rule : Query.AssetDefinition->PlacementRules)
			{
				if (UHB_Rule_RequireSnap* RequireSnap = Cast<UHB_Rule_RequireSnap>(Rule))
				{
					FHB_SnapSocketHandle Handle;
					FTransform Unused;
					const float BaseSearchDist = bIsCeiling ? FMath::Max(RequireSnap->SearchDistance, 350.0f) : RequireSnap->SearchDistance;
					if (SnapRegistry->FindCompatibleSocket(
						PlacementLoc,
						RequireSnap->AttachDirection,
						RequireSnap->RequiredSocketCategoryTag,
						BaseSearchDist * 2.0f + 100.0f,
						Handle, Unused))
					{
						EffectiveSnapHandle = Handle;
						if (AActor* ProviderOwner = SnapRegistry->GetProviderOwnerActor(Handle.ProviderId))
						{
							if (!IsSameKindStructuralActor(ProviderOwner)) QueryParams.AddIgnoredActor(ProviderOwner);
						}
						break;
					}
				}
			}
		}
	}

	TArray<FOverlapResult> Overlaps;
	bool bBlocked = false;
	if (Query.AssetDefinition && !Query.AssetDefinition->CollisionProfileName.IsNone())
	{
		bBlocked = World->OverlapMultiByProfile(
			Overlaps,
			QueryLocation,
			PlacementQuat,
			Query.AssetDefinition->CollisionProfileName,
			FCollisionShape::MakeBox(BoxExtent),
			QueryParams);
	}
	else
	{
		bBlocked = World->OverlapMultiByObjectType(
			Overlaps,
			QueryLocation,
			PlacementQuat,
			ObjectParams,
			FCollisionShape::MakeBox(BoxExtent),
			QueryParams);
	}

	TArray<FOverlapResult> FilteredOverlaps;
	if (bBlocked)
	{
		const float EffectiveFootprintZ = EffectiveFootprintSize.Z;
		const bool bUprightPlacement = PlacementUp.Z >= 0.5f;

		for (const FOverlapResult& Hit : Overlaps)
		{
			AActor* HitActor = Hit.GetActor();
			UPrimitiveComponent* HitComp = Hit.GetComponent();
			if (!HitActor || !HitComp) continue;
			if (IsNonBlockingOverlapComponent(HitComp)) continue;
			if (IsLandscapeProxyActor(HitActor)) continue;

			FHB_ResolvedPlacedHit HitResolved;
			ResolvePlacedHitKind(HitActor, HitComp, Hit.GetItemIndex(), World, HitResolved);

			// 合法自由支撑面底部接触容差：Client 地板与 DedicatedServer HISM 地板统一生效 (P0-01)
			if (bUprightPlacement)
			{
				if (HitResolved.bIsHismInstance && HitResolved.bIsPlacedObject)
				{
					if (SupportedHismInstanceGuids.Contains(HitResolved.ObjectId)) continue;
					if (!bIsFloor && HitResolved.bIsFloor)
					{
						const float InstanceTopZ = HitResolved.WorldLocation.Z + HitResolved.FootprintSize.Z;
						if (InstanceTopZ <= PlacementBottomZ + 10.0f) continue;
					}
				}
				else if (IsValidFreePlacementSupport(HitActor, HitComp, bIsFloor, Hit.GetItemIndex(), World))
				{
					const FBox HitBox = HitComp->Bounds.GetBox();
					if (HitBox.IsValid && HitBox.Max.Z <= PlacementBottomZ + 10.0f) continue;
				}
			}

			// 统一处理已放置对象（Client Actor 与 DS HISM 完全走同一条豁免管线，P0-01 / P1-13）
			if (HitResolved.bIsPlacedObject)
			{
				const bool bSameKindStructural = (bIsFloor && HitResolved.bIsFloor) || (bIsWall && HitResolved.bIsWall) || (bIsCeiling && HitResolved.bIsCeiling);
				const bool bIsDirectSnapHost = EffectiveSnapHandle.IsValid() && HitResolved.ObjectId == EffectiveSnapHandle.ProviderId;
				if (bIsDirectSnapHost && !bSameKindStructural) continue;

				if (bIsWallDecor && HitResolved.bIsWall && (!EffectiveSnapHandle.IsValid() || bIsDirectSnapHost)) continue;
				if (bIsTableDecor && HitResolved.bIsTable && (!EffectiveSnapHandle.IsValid() || bIsDirectSnapHost)) continue;
				if (bIsCeilingDecor && HitResolved.bIsCeiling && (!EffectiveSnapHandle.IsValid() || bIsDirectSnapHost)) continue;
				if (bIsCeilingDecor && HitResolved.bIsWall) continue;
				if (bIsCeiling && HitResolved.bIsWall) continue;
				if (bIsWall && (HitResolved.bIsCeiling || HitResolved.bIsCeilingDecor) && HitResolved.WorldLocation.Z >= PlacementBottomZ + EffectiveFootprintZ - 25.0f) continue;
				if (bIsFloor && HitResolved.bIsWall && HitResolved.WorldLocation.Z >= PlacementBottomZ + EffectiveFootprintZ - 2.0f) continue;
				if (bIsWall && HitResolved.bIsWall && IsWallNeighborExempt(PlacementLoc, PlacementQuat, HitResolved.WorldLocation, HitResolved.WorldRotation, EffectiveFootprintSize, HitResolved.FootprintSize)) continue;
				if (bIsFloor && HitResolved.bIsFloor && IsSlabNeighborExempt(PlacementLoc, HitResolved.WorldLocation, EffectiveFootprintSize, HitResolved.FootprintSize)) continue;
				if (bIsCeiling && HitResolved.bIsCeiling && IsSlabNeighborExempt(PlacementLoc, HitResolved.WorldLocation, EffectiveFootprintSize, HitResolved.FootprintSize)) continue;
			}

			FilteredOverlaps.Add(Hit);
		}
	}

	if (!FilteredOverlaps.IsEmpty())
	{
		for (const FOverlapResult& Hit : FilteredOverlaps)
		{
			AActor* HitActor = Hit.GetActor();
			UPrimitiveComponent* HitComp = Hit.GetComponent();
			UE_LOG(LogHomelandBuilder, Warning,
				TEXT("ValidateFinePlacement BLOCKED: Asset=%s at %s by Actor=%s (%s), Comp=%s (%s) Bounds=%s"),
				*GetNameSafe(Query.AssetDefinition),
				*Query.PreviewTransform.GetLocation().ToString(),
				*GetNameSafe(HitActor),
				HitActor ? *HitActor->GetClass()->GetName() : TEXT("None"),
				*GetNameSafe(HitComp),
				HitComp ? *HitComp->GetClass()->GetName() : TEXT("None"),
				HitComp ? *HitComp->Bounds.GetBox().ToString() : TEXT("None"));
		}
		return MakeStageResult(true, false, EBuildValidationResult::CollisionBlocked, NSLOCTEXT("HomelandBuilder", "CollisionBlocked", "Placement overlaps existing geometry."));
	}

	return MakeStageResult(true, true, EBuildValidationResult::Valid, NSLOCTEXT("HomelandBuilder", "FineValid", "Collision validation passed."));
}
