// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/Submodules/CCB_MeleeWindowExecutor.h"
#include "CollisionQueryParams.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

FCCB_MeleeWindowExecutor::FCCB_MeleeWindowExecutor()
{
}

void FCCB_MeleeWindowExecutor::BeginSwing(const FCCB_MeleeAttackProfile& InProfile, const FTransform& AttackerRootTransform)
{
	Profile = InProfile;
	SwingRegistry.Reset();
	ElapsedTimeSeconds = 0.0f;
	bIsActive = true;

	FTransform InitialRelative = FTransform::Identity;
	if (Profile.EvaluateTrajectoryTransform(0.0f, InitialRelative))
	{
		PreviousTraceLocation = (InitialRelative * AttackerRootTransform).GetLocation();
	}
	else
	{
		PreviousTraceLocation = AttackerRootTransform.TransformPosition(FVector(50.0f, 0.0f, 0.0f));
	}
	bHasPreviousLocation = true;
}

void FCCB_MeleeWindowExecutor::AdvanceToTimeWithoutHits(float TargetTimeSeconds, const FTransform& AttackerRootTransform)
{
	if (!bIsActive) return;
	ElapsedTimeSeconds = FMath::Max(0.0f, TargetTimeSeconds);

	FTransform RelativeTM = FTransform::Identity;
	if (Profile.EvaluateTrajectoryTransform(ElapsedTimeSeconds, RelativeTM))
	{
		PreviousTraceLocation = (RelativeTM * AttackerRootTransform).GetLocation();
	}
	else
	{
		PreviousTraceLocation = AttackerRootTransform.TransformPosition(FVector(50.0f, 0.0f, 0.0f));
	}
	bHasPreviousLocation = true;
}

void FCCB_MeleeWindowExecutor::EndSwing()
{
	bIsActive = false;
	bHasPreviousLocation = false;
	SwingRegistry.Reset();
}

int32 FCCB_MeleeWindowExecutor::SweepSubsteppedSegmentPoints(
	const FVector& StartTrace,
	const FVector& EndTrace,
	float Radius,
	const TArray<FVector>& CandidatePoints,
	TArray<int32>& OutHitIndices)
{
	if (CandidatePoints.IsEmpty()) return 0;

	// 所有共线子线段的并集与整条线段 [StartTrace, EndTrace] 距离判定数学完全等价，O(N) 且无子步上限风险
	const float SafeRadius = FMath::Max(1.0f, Radius);
	const float SafeRadiusSq = FMath::Square(SafeRadius);

	for (int32 i = 0; i < CandidatePoints.Num(); ++i)
	{
		if (FMath::PointDistToSegmentSquared(CandidatePoints[i], StartTrace, EndTrace) <= SafeRadiusSq)
		{
			OutHitIndices.AddUnique(i);
		}
	}

	return OutHitIndices.Num();
}

bool FCCB_MeleeWindowExecutor::StepWindow(
	float DeltaSeconds,
	const FTransform& AttackerRootTransform,
	UWorld* World,
	AActor* AttackerActor,
	const TArray<AActor*>& CandidateTargets,
	TArray<FCCB_ValidatedHit>& OutHits)
{
	if (!bIsActive) return false;

	ElapsedTimeSeconds += DeltaSeconds;

	// 查找当前是否处于有效打击窗口内
	const FCCB_MeleeTraceWindow* ActiveWindow = nullptr;
	for (const FCCB_MeleeTraceWindow& Window : Profile.Windows)
	{
		if (Window.IsTimeWithinWindow(ElapsedTimeSeconds))
		{
			ActiveWindow = &Window;
			break;
		}
	}

	FTransform CurrentRelative = FTransform::Identity;
	FTransform CurrentWorldTM = AttackerRootTransform;
	FVector CurrentTraceLocation = FVector::ZeroVector;
	if (Profile.EvaluateTrajectoryTransform(ElapsedTimeSeconds, CurrentRelative))
	{
		CurrentWorldTM = CurrentRelative * AttackerRootTransform;
		CurrentTraceLocation = CurrentWorldTM.GetLocation();
	}
	else
	{
		CurrentTraceLocation = AttackerRootTransform.TransformPosition(FVector(100.0f, 0.0f, 0.0f));
		CurrentWorldTM.SetLocation(CurrentTraceLocation);
	}

	if (!ActiveWindow)
	{
		PreviousTraceLocation = CurrentTraceLocation;
		bHasPreviousLocation = true;
		return false;
	}

	if (bHasPreviousLocation)
	{
		// 1. 先构造微步长轨迹折线段（防止大角度横扫割线穿透）
		const float PrevTime = ElapsedTimeSeconds - DeltaSeconds;
		constexpr int32 TrajectorySubsteps = 4;
		TArray<FVector> SubTracePoints;
		SubTracePoints.Reserve(TrajectorySubsteps + 1);
		SubTracePoints.Add(PreviousTraceLocation);
		if (DeltaSeconds > 0.0f && Profile.BakedTrajectory.Num() > 0)
		{
			for (int32 Step = 1; Step < TrajectorySubsteps; ++Step)
			{
				const float SubTime = PrevTime + (DeltaSeconds * static_cast<float>(Step) / static_cast<float>(TrajectorySubsteps));
				FTransform SubRelative = FTransform::Identity;
				if (Profile.EvaluateTrajectoryTransform(SubTime, SubRelative))
				{
					SubTracePoints.Add((SubRelative * AttackerRootTransform).GetLocation());
				}
			}
		}
		SubTracePoints.Add(CurrentTraceLocation);

		// 2. 逐子段执行静态世界阻挡检测，命中墙体后立即截断并丢弃墙后采样点
		if (World && Profile.bBlockByStaticWorld)
		{
			FCollisionQueryParams Params(SCENE_QUERY_STAT(CCB_MeleeWorldStaticTrace), false, AttackerActor);
			for (int32 SegIdx = 0; SegIdx < SubTracePoints.Num() - 1; ++SegIdx)
			{
				FHitResult WorldHit;
				if (World->LineTraceSingleByChannel(WorldHit, SubTracePoints[SegIdx], SubTracePoints[SegIdx + 1], ECC_WorldStatic, Params))
				{
					SubTracePoints[SegIdx + 1] = WorldHit.ImpactPoint;
					SubTracePoints.SetNum(SegIdx + 2);
					break;
				}
			}
		}

		const FVector EffectiveEndTrace = SubTracePoints.Last();
		const int32 NumSegments = FMath::Max(1, SubTracePoints.Num() - 1);

		// 3. 按 ActiveWindow->ShapeType 精确判定候选目标
		const FQuat TraceRot = CurrentWorldTM.GetRotation();
		const FVector CapsuleUp = TraceRot.GetUpVector();
		const float CapsuleAxisHalfLen = FMath::Max(0.0f, ActiveWindow->HalfHeight - ActiveWindow->Radius);

		for (AActor* Target : CandidateTargets)
		{
			if (!Target || Target == AttackerActor) continue;
			if (!SwingRegistry.CanHitTarget(Target, ActiveWindow->MaxHitsPerTarget, ActiveWindow->MaxTargetsPerSwing)) continue;

			const FVector TargetLocation = Target->GetActorLocation();
			const float TargetBoundsRadius = Target->GetSimpleCollisionRadius();

			bool bHitTarget = false;
			int32 HitSegIdx = 0;
			float HitLocalAlpha = 0.0f;

			for (int32 SegIdx = 0; SegIdx < SubTracePoints.Num() - 1; ++SegIdx)
			{
				const FVector& SegA = SubTracePoints[SegIdx];
				const FVector& SegB = SubTracePoints[SegIdx + 1];
				const FVector ClosestOnSeg = FMath::ClosestPointOnSegment(TargetLocation, SegA, SegB);
				const float SegLenSq = FVector::DistSquared(SegA, SegB);
				const float LocalAlpha = (SegLenSq > UE_KINDA_SMALL_NUMBER)
					? FMath::Clamp(FVector::DotProduct(ClosestOnSeg - SegA, SegB - SegA) / SegLenSq, 0.0f, 1.0f)
					: 0.0f;

				if (ActiveWindow->ShapeType == ECCB_MeleeShapeType::Capsule)
				{
					const FVector CapStart = ClosestOnSeg - CapsuleUp * CapsuleAxisHalfLen;
					const FVector CapEnd = ClosestOnSeg + CapsuleUp * CapsuleAxisHalfLen;
					const float EffectiveRadius = ActiveWindow->Radius + TargetBoundsRadius;
					if (FMath::PointDistToSegmentSquared(TargetLocation, CapStart, CapEnd) <= FMath::Square(EffectiveRadius))
					{
						bHitTarget = true;
						HitSegIdx = SegIdx;
						HitLocalAlpha = LocalAlpha;
						break;
					}
				}
				else if (ActiveWindow->ShapeType == ECCB_MeleeShapeType::Box)
				{
					const FVector LocalDelta = TraceRot.UnrotateVector(TargetLocation - ClosestOnSeg);
					const FVector SafeExtents = FVector::Max(ActiveWindow->BoxExtents, FVector(1.0f));
					const FVector ClampedLocal(
						FMath::Clamp(LocalDelta.X, -SafeExtents.X, SafeExtents.X),
						FMath::Clamp(LocalDelta.Y, -SafeExtents.Y, SafeExtents.Y),
						FMath::Clamp(LocalDelta.Z, -SafeExtents.Z, SafeExtents.Z));
					if (FVector::DistSquared(LocalDelta, ClampedLocal) <= FMath::Square(TargetBoundsRadius))
					{
						bHitTarget = true;
						HitSegIdx = SegIdx;
						HitLocalAlpha = LocalAlpha;
						break;
					}
				}
				else
				{
					const float EffectiveRadius = ActiveWindow->Radius + TargetBoundsRadius;
					if (FVector::DistSquared(TargetLocation, ClosestOnSeg) <= FMath::Square(EffectiveRadius))
					{
						bHitTarget = true;
						HitSegIdx = SegIdx;
						HitLocalAlpha = LocalAlpha;
						break;
					}
				}
			}

			if (bHitTarget)
			{
				FCCB_ValidatedHit ValidHit;
				ValidHit.TargetActor = Target;
				ValidHit.HitResult.bBlockingHit = true;
				ValidHit.HitResult.HitObjectHandle = FActorInstanceHandle(Target);
				ValidHit.HitResult.Location = TargetLocation;
				ValidHit.HitResult.ImpactPoint = TargetLocation;
				ValidHit.HitResult.ImpactNormal = (PreviousTraceLocation - EffectiveEndTrace).GetSafeNormal();
				ValidHit.HitResult.Distance = FVector::Dist(PreviousTraceLocation, TargetLocation);
				ValidHit.HitResult.Time = FMath::Clamp(
					(static_cast<float>(HitSegIdx) + HitLocalAlpha) / static_cast<float>(NumSegments), 0.0f, 1.0f);
				ValidHit.DamageScale = 1.0f;
				OutHits.Add(ValidHit);

				SwingRegistry.RecordHit(Target);
			}
		}
	}

	PreviousTraceLocation = CurrentTraceLocation;
	bHasPreviousLocation = true;

	return OutHits.Num() > 0;
}
