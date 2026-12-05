// Copyright Epic Games, Inc. All Rights Reserved.

#include "Solvers/CCB_LagCompensationSolver.h"

namespace
{
	FVector TransformLocalNormalInverseTranspose(const FTransform& Transform, const FVector& LocalNormal, const FVector& FallbackWorldNormal)
	{
		const FVector Scale = Transform.GetScale3D();
		const FVector InvScaledNormal(
			FMath::IsNearlyZero(Scale.X) ? LocalNormal.X : LocalNormal.X / Scale.X,
			FMath::IsNearlyZero(Scale.Y) ? LocalNormal.Y : LocalNormal.Y / Scale.Y,
			FMath::IsNearlyZero(Scale.Z) ? LocalNormal.Z : LocalNormal.Z / Scale.Z);
		return Transform.TransformVectorNoScale(InvScaledNormal).GetSafeNormal(1e-4f, FallbackWorldNormal);
	}

	bool IntersectRaySphereScaled(
		const FVector& RayOrigin,
		const FVector& SafeWorldDir,
		const FTransform& SphereTransform,
		float LocalRadius,
		float& OutDistance,
		FVector& OutHitLocation,
		FVector& OutHitNormal)
	{
		if (LocalRadius < 0.0f) return false;
		if (SphereTransform.GetScale3D().Equals(FVector::OneVector, 1e-4f))
		{
			return FCCB_LagCompensationSolver::IntersectRaySphere(
				RayOrigin, SafeWorldDir, SphereTransform.GetLocation(), LocalRadius, OutDistance, OutHitLocation, OutHitNormal);
		}

		const FVector LocalOrigin = SphereTransform.InverseTransformPosition(RayOrigin);
		const FVector LocalDir = SphereTransform.InverseTransformVector(SafeWorldDir).GetSafeNormal();
		if (LocalDir.IsNearlyZero()) return false;

		float LocalDist = 0.0f;
		FVector LocalHit = FVector::ZeroVector;
		FVector LocalNorm = FVector::UpVector;
		if (!FCCB_LagCompensationSolver::IntersectRaySphere(LocalOrigin, LocalDir, FVector::ZeroVector, LocalRadius, LocalDist, LocalHit, LocalNorm))
		{
			return false;
		}

		OutHitLocation = SphereTransform.TransformPosition(LocalHit);
		OutDistance = (LocalDist <= 0.0f) ? 0.0f : static_cast<float>(FVector::Dist(RayOrigin, OutHitLocation));
		OutHitNormal = TransformLocalNormalInverseTranspose(SphereTransform, LocalNorm, -SafeWorldDir);
		return true;
	}
}

bool FCCB_LagCompensationSolver::IntersectRaySphere(
	const FVector& RayOrigin,
	const FVector& RayDir,
	const FVector& SphereCenter,
	float SphereRadius,
	float& OutDistance,
	FVector& OutHitLocation,
	FVector& OutHitNormal)
{
	if (SphereRadius < 0.0f) return false;
	const FVector SafeDir = RayDir.GetSafeNormal();
	if (SafeDir.IsNearlyZero()) return false;

	const FVector L = SphereCenter - RayOrigin;
	const double R2 = static_cast<double>(SphereRadius) * static_cast<double>(SphereRadius);

	// Point-blank: ray origin is inside or on the sphere surface
	if (L.SizeSquared() <= R2)
	{
		OutDistance = 0.0f;
		OutHitLocation = RayOrigin;
		OutHitNormal = (RayOrigin - SphereCenter).GetSafeNormal(1e-4f, -SafeDir);
		return true;
	}

	const double Tca = FVector::DotProduct(L, SafeDir);
	if (Tca < 0.0) return false;

	const double D2 = L.SizeSquared() - Tca * Tca;
	if (D2 > R2) return false;

	const double Thc = FMath::Sqrt(FMath::Max(0.0, R2 - D2));
	const double T0 = Tca - Thc;
	if (T0 < 0.0) return false;

	OutDistance = static_cast<float>(T0);
	OutHitLocation = RayOrigin + SafeDir * OutDistance;
	OutHitNormal = (OutHitLocation - SphereCenter).GetSafeNormal(1e-4f, -SafeDir);
	return true;
}

bool FCCB_LagCompensationSolver::IntersectRayBox(
	const FVector& RayOrigin,
	const FVector& RayDir,
	const FTransform& BoxTransform,
	const FVector& BoxExtent,
	float& OutDistance,
	FVector& OutHitLocation,
	FVector& OutHitNormal)
{
	if (BoxExtent.X < 0.0f || BoxExtent.Y < 0.0f || BoxExtent.Z < 0.0f) return false;
	const FVector SafeWorldDir = RayDir.GetSafeNormal();
	if (SafeWorldDir.IsNearlyZero()) return false;

	const FVector LocalOrigin = BoxTransform.InverseTransformPosition(RayOrigin);
	const FVector LocalDir = BoxTransform.InverseTransformVector(SafeWorldDir).GetSafeNormal();
	if (LocalDir.IsNearlyZero()) return false;

	float TMin = -MAX_flt;
	float TMax = MAX_flt;
	FVector Normal = FVector::ZeroVector;

	// Slab method for 3 axes (supports ray origin inside box via signed TMin)
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		const float OriginCoord = static_cast<float>(LocalOrigin[Axis]);
		const float DirCoord = static_cast<float>(LocalDir[Axis]);
		const float MinBound = static_cast<float>(-BoxExtent[Axis]);
		const float MaxBound = static_cast<float>(BoxExtent[Axis]);

		if (FMath::IsNearlyZero(DirCoord))
		{
			if (OriginCoord < MinBound || OriginCoord > MaxBound) return false;
		}
		else
		{
			const float InvD = 1.0f / DirCoord;
			float T1 = (MinBound - OriginCoord) * InvD;
			float T2 = (MaxBound - OriginCoord) * InvD;
			float AxisNormalSign = -1.0f;

			if (T1 > T2)
			{
				Swap(T1, T2);
				AxisNormalSign = 1.0f;
			}

			if (T1 > TMin)
			{
				TMin = T1;
				Normal = FVector::ZeroVector;
				Normal[Axis] = AxisNormalSign;
			}
			TMax = FMath::Min(TMax, T2);

			if (TMin > TMax) return false;
		}
	}

	if (TMax < 0.0f) return false;

	if (TMin < 0.0f)
	{
		// Ray origin is inside the box: report point-blank hit with nearest-face outward normal
		OutDistance = 0.0f;
		OutHitLocation = RayOrigin;

		int32 BestAxis = 0;
		float MinPenetration = MAX_flt;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const float Pen = static_cast<float>(BoxExtent[Axis] - FMath::Abs(LocalOrigin[Axis]));
			if (Pen < MinPenetration)
			{
				MinPenetration = Pen;
				BestAxis = Axis;
			}
		}
		FVector InsideLocalNormal = FVector::ZeroVector;
		InsideLocalNormal[BestAxis] = (LocalOrigin[BestAxis] >= 0.0) ? 1.0f : -1.0f;
		OutHitNormal = TransformLocalNormalInverseTranspose(BoxTransform, InsideLocalNormal, -SafeWorldDir);
		return true;
	}

	const FVector LocalHit = LocalOrigin + LocalDir * TMin;
	OutHitLocation = BoxTransform.TransformPosition(LocalHit);
	OutDistance = static_cast<float>(FVector::Dist(RayOrigin, OutHitLocation));
	OutHitNormal = TransformLocalNormalInverseTranspose(BoxTransform, Normal, -SafeWorldDir);
	return true;
}

bool FCCB_LagCompensationSolver::IntersectRayCapsule(
	const FVector& RayOrigin,
	const FVector& RayDir,
	const FTransform& CapsuleTransform,
	float Radius,
	float HalfHeight,
	float& OutDistance,
	FVector& OutHitLocation,
	FVector& OutHitNormal)
{
	if (Radius < 0.0f || HalfHeight < 0.0f) return false;
	const FVector SafeWorldDir = RayDir.GetSafeNormal();
	if (SafeWorldDir.IsNearlyZero()) return false;

	const float CylinderH = FMath::Max(0.0f, HalfHeight - Radius);
	if (CylinderH <= 0.001f)
	{
		return IntersectRaySphereScaled(RayOrigin, SafeWorldDir, CapsuleTransform, Radius, OutDistance, OutHitLocation, OutHitNormal);
	}

	const FVector LocalOrigin = CapsuleTransform.InverseTransformPosition(RayOrigin);
	const FVector LocalDir = CapsuleTransform.InverseTransformVector(SafeWorldDir).GetSafeNormal();
	if (LocalDir.IsNearlyZero()) return false;

	// Point-blank check: ray origin inside capsule volume
	const FVector ClosestAxisPt(0.0, 0.0, FMath::Clamp(LocalOrigin.Z, static_cast<double>(-CylinderH), static_cast<double>(CylinderH)));
	const FVector OriginFromAxis = LocalOrigin - ClosestAxisPt;
	if (OriginFromAxis.SizeSquared() <= static_cast<double>(Radius) * static_cast<double>(Radius))
	{
		OutDistance = 0.0f;
		OutHitLocation = RayOrigin;
		const FVector LocalNorm = OriginFromAxis.GetSafeNormal(1e-4f, -LocalDir);
		OutHitNormal = TransformLocalNormalInverseTranspose(CapsuleTransform, LocalNorm, -SafeWorldDir);
		return true;
	}

	float BestT = MAX_flt;
	FVector BestLocalNormal = FVector::UpVector;

	// 1. Ray vs Cylinder along Z axis: x^2 + y^2 = R^2
	const double A = LocalDir.X * LocalDir.X + LocalDir.Y * LocalDir.Y;
	const double B = 2.0 * (LocalOrigin.X * LocalDir.X + LocalOrigin.Y * LocalDir.Y);
	const double C = LocalOrigin.X * LocalOrigin.X + LocalOrigin.Y * LocalOrigin.Y - static_cast<double>(Radius) * static_cast<double>(Radius);

	if (!FMath::IsNearlyZero(A))
	{
		const double Discr = B * B - 4.0 * A * C;
		if (Discr >= 0.0)
		{
			const double SqrtD = FMath::Sqrt(Discr);
			const double T0 = (-B - SqrtD) / (2.0 * A);
			const double T1 = (-B + SqrtD) / (2.0 * A);

			const double CandT = (T0 >= 0.0) ? T0 : T1;
			if (CandT >= 0.0 && CandT < static_cast<double>(BestT))
			{
				const double HitZ = LocalOrigin.Z + CandT * LocalDir.Z;
				if (HitZ >= -CylinderH && HitZ <= CylinderH)
				{
					BestT = static_cast<float>(CandT);
					BestLocalNormal = FVector(LocalOrigin.X + CandT * LocalDir.X, LocalOrigin.Y + CandT * LocalDir.Y, 0.0).GetSafeNormal(1e-4f, -LocalDir);
				}
			}
		}
	}

	// 2. Top Hemisphere (Z = +CylinderH)
	float DistTop = 0.0f;
	FVector HitTopLoc, HitTopNorm;
	if (IntersectRaySphere(LocalOrigin, LocalDir, FVector(0.0, 0.0, CylinderH), Radius, DistTop, HitTopLoc, HitTopNorm))
	{
		if (HitTopLoc.Z >= CylinderH && DistTop < BestT)
		{
			BestT = DistTop;
			BestLocalNormal = HitTopNorm;
		}
	}

	// 3. Bottom Hemisphere (Z = -CylinderH)
	float DistBot = 0.0f;
	FVector HitBotLoc, HitBotNorm;
	if (IntersectRaySphere(LocalOrigin, LocalDir, FVector(0.0, 0.0, -CylinderH), Radius, DistBot, HitBotLoc, HitBotNorm))
	{
		if (HitBotLoc.Z <= -CylinderH && DistBot < BestT)
		{
			BestT = DistBot;
			BestLocalNormal = HitBotNorm;
		}
	}

	if (BestT >= MAX_flt || BestT < 0.0f) return false;

	const FVector LocalHit = LocalOrigin + LocalDir * BestT;
	OutHitLocation = CapsuleTransform.TransformPosition(LocalHit);
	OutDistance = static_cast<float>(FVector::Dist(RayOrigin, OutHitLocation));
	OutHitNormal = TransformLocalNormalInverseTranspose(CapsuleTransform, BestLocalNormal, -SafeWorldDir);
	return true;
}

bool FCCB_LagCompensationSolver::EvaluateSnapshotHit(
	const FCCB_TargetFrameSnapshot& Snapshot,
	const FVector& RayOrigin,
	const FVector& RayDir,
	float MaxRange,
	FCCB_RewindHitResult& OutResult)
{
	if (!Snapshot.bIsAlive || Snapshot.bHasSpawnProtection) return false;
	if (MaxRange < 0.0f) return false;

	const FVector SafeDir = RayDir.GetSafeNormal();
	if (SafeDir.IsNearlyZero()) return false;

	// Coarse screening using bounding sphere
	float CoarseDist = 0.0f;
	FVector CoarseLoc, CoarseNorm;
	if (!IntersectRaySphere(RayOrigin, SafeDir, Snapshot.BoundsCenter, Snapshot.BoundsRadius, CoarseDist, CoarseLoc, CoarseNorm))
	{
		return false;
	}
	if (CoarseDist > MaxRange) return false;

	struct FCCB_CandidateHit
	{
		const FCCB_RigidBodySnapshot* Body = nullptr;
		FVector HitLocation = FVector::ZeroVector;
		FVector HitNormal = FVector::UpVector;
		float HitDistance = MAX_flt;
	};

	// Two-pass order-independent selection (DATA-06):
	// Pass 1 collects all intersected bodies and determines global MinHitDist.
	TArray<FCCB_CandidateHit, TInlineAllocator<16>> Candidates;
	float MinHitDist = MaxRange;

	for (const FCCB_RigidBodySnapshot& Body : Snapshot.RigidBodies)
	{
		float HitDist = 0.0f;
		FVector HitLoc = FVector::ZeroVector;
		FVector HitNorm = FVector::UpVector;
		bool bBodyHit = false;

		switch (Body.ShapeType)
		{
		case ECCB_ShapeType::Sphere:
			bBodyHit = IntersectRaySphereScaled(RayOrigin, SafeDir, Body.ShapeTransform, Body.Dimensions.X, HitDist, HitLoc, HitNorm);
			break;
		case ECCB_ShapeType::Capsule:
			bBodyHit = IntersectRayCapsule(RayOrigin, SafeDir, Body.ShapeTransform, Body.Dimensions.X, Body.Dimensions.Y, HitDist, HitLoc, HitNorm);
			break;
		case ECCB_ShapeType::Box:
			bBodyHit = IntersectRayBox(RayOrigin, SafeDir, Body.ShapeTransform, Body.Dimensions, HitDist, HitLoc, HitNorm);
			break;
		}

		if (bBodyHit && HitDist >= 0.0f && HitDist <= MaxRange)
		{
			FCCB_CandidateHit& Cand = Candidates.AddDefaulted_GetRef();
			Cand.Body = &Body;
			Cand.HitLocation = HitLoc;
			Cand.HitNormal = HitNorm;
			Cand.HitDistance = HitDist;
			MinHitDist = FMath::Min(MinHitDist, HitDist);
		}
	}

	if (Candidates.IsEmpty()) return false;

	// Pass 2 selects the highest-priority body within [MinHitDist, MinHitDist + 20cm],
	// breaking ties deterministically by distance then bone/body name.
	constexpr float OverlapDepthWindowCm = 20.0f;
	const float WindowLimit = MinHitDist + OverlapDepthWindowCm;
	const FCCB_CandidateHit* BestCandidate = nullptr;

	for (const FCCB_CandidateHit& Cand : Candidates)
	{
		if (Cand.HitDistance > WindowLimit) continue;

		if (!BestCandidate)
		{
			BestCandidate = &Cand;
			continue;
		}

		const bool bHigherPriority = Cand.Body->Priority > BestCandidate->Body->Priority;
		const bool bSamePriority = Cand.Body->Priority == BestCandidate->Body->Priority;
		const bool bCloser = Cand.HitDistance < BestCandidate->HitDistance - KINDA_SMALL_NUMBER;
		const bool bSameDist = FMath::IsNearlyEqual(Cand.HitDistance, BestCandidate->HitDistance, KINDA_SMALL_NUMBER);
		const bool bLexSmallerName = Cand.Body->BoneOrBodyName.LexicalLess(BestCandidate->Body->BoneOrBodyName);

		if (bHigherPriority || (bSamePriority && (bCloser || (bSameDist && bLexSmallerName))))
		{
			BestCandidate = &Cand;
		}
	}

	if (!BestCandidate) return false;

	OutResult.bHit = true;
	OutResult.HitBoneName = BestCandidate->Body->BoneOrBodyName;
	OutResult.HitZoneTag = BestCandidate->Body->ZoneTag;
	OutResult.HitPriority = BestCandidate->Body->Priority;
	OutResult.HitLocation = BestCandidate->HitLocation;
	OutResult.HitNormal = BestCandidate->HitNormal;
	OutResult.HitDistance = BestCandidate->HitDistance;
	OutResult.UsedSnapshotTime = Snapshot.ServerTimeSeconds;
	return true;
}
