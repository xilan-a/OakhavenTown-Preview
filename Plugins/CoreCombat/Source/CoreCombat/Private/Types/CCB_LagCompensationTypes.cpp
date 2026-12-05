// Copyright Epic Games, Inc. All Rights Reserved.

#include "Types/CCB_LagCompensationTypes.h"

FCCB_TargetFrameSnapshot FCCB_TargetFrameSnapshot::Interpolate(
	const FCCB_TargetFrameSnapshot& A,
	const FCCB_TargetFrameSnapshot& B,
	double TargetTimeSeconds)
{
	if (TargetTimeSeconds <= A.ServerTimeSeconds) return A;
	if (TargetTimeSeconds >= B.ServerTimeSeconds) return B;

	const double TimeDelta = B.ServerTimeSeconds - A.ServerTimeSeconds;
	const float Alpha = (TimeDelta > 0.00001) ? static_cast<float>((TargetTimeSeconds - A.ServerTimeSeconds) / TimeDelta) : 0.0f;

	FCCB_TargetFrameSnapshot Out;
	Out.ServerTimeSeconds = TargetTimeSeconds;
	Out.bIsAlive = (Alpha < 0.5f) ? A.bIsAlive : B.bIsAlive;
	Out.bHasSpawnProtection = (Alpha < 0.5f) ? A.bHasSpawnProtection : B.bHasSpawnProtection;

	// Interpolate Actor Transform
	const FVector InterpLoc = FMath::Lerp(A.ActorTransform.GetLocation(), B.ActorTransform.GetLocation(), Alpha);
	const FQuat InterpRot = FQuat::Slerp(A.ActorTransform.GetRotation(), B.ActorTransform.GetRotation(), Alpha);
	const FVector InterpScale = FMath::Lerp(A.ActorTransform.GetScale3D(), B.ActorTransform.GetScale3D(), Alpha);
	Out.ActorTransform = FTransform(InterpRot, InterpLoc, InterpScale);

	Out.BoundsCenter = FMath::Lerp(A.BoundsCenter, B.BoundsCenter, Alpha);
	Out.BoundsRadius = FMath::Lerp(A.BoundsRadius, B.BoundsRadius, Alpha);

	// Interpolate Rigid Bodies
	const int32 BodyCountA = A.RigidBodies.Num();
	const int32 BodyCountB = B.RigidBodies.Num();
	Out.RigidBodies.Reserve(BodyCountA);

	for (int32 i = 0; i < BodyCountA; ++i)
	{
		const FCCB_RigidBodySnapshot& BodyA = A.RigidBodies[i];
		const FCCB_RigidBodySnapshot* FoundB = nullptr;

		// 报告三(1): 快速 O(1) 路径：同 Profile 骨骼刚体顺序严格一致，优先按索引对齐
		if (i < BodyCountB && B.RigidBodies[i].BoneOrBodyName == BodyA.BoneOrBodyName)
		{
			FoundB = &B.RigidBodies[i];
		}
		else
		{
			FoundB = B.RigidBodies.FindByPredicate(
				[&BodyA](const FCCB_RigidBodySnapshot& Item) { return Item.BoneOrBodyName == BodyA.BoneOrBodyName; });
		}

		if (!FoundB)
		{
			Out.RigidBodies.Add(BodyA);
			continue;
		}

		FCCB_RigidBodySnapshot Blended = BodyA;
		const FVector Loc = FMath::Lerp(BodyA.ShapeTransform.GetLocation(), FoundB->ShapeTransform.GetLocation(), Alpha);
		const FQuat Rot = FQuat::Slerp(BodyA.ShapeTransform.GetRotation(), FoundB->ShapeTransform.GetRotation(), Alpha);
		const FVector Scale = FMath::Lerp(BodyA.ShapeTransform.GetScale3D(), FoundB->ShapeTransform.GetScale3D(), Alpha);
		Blended.ShapeTransform = FTransform(Rot, Loc, Scale);
		Blended.Dimensions = FMath::Lerp(BodyA.Dimensions, FoundB->Dimensions, Alpha);

		Out.RigidBodies.Add(Blended);
	}

	return Out;
}
