// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/HB_SnapSocketMarkerComponent.h"

#include "GameFramework/Actor.h"

UHB_SnapSocketMarkerComponent::UHB_SnapSocketMarkerComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);
	SetCollisionProfileName(TEXT("NoCollision"));
	SetHiddenInGame(true);
	SetArrowColor(FLinearColor(0.1f, 0.9f, 0.25f));
	SetArrowLength(40.f);
	SetArrowSize(0.7f);
	SetIsScreenSizeScaled(true);
	SetScreenSize(0.0025f);
}

FHB_SnapSocket UHB_SnapSocketMarkerComponent::ToSnapSocket() const
{
	FHB_SnapSocket Socket;
	Socket.SocketId = SocketId.IsNone() ? GetFName() : SocketId;

	const AActor* OwnerActor = GetOwner();
	const USceneComponent* RootComp = OwnerActor ? OwnerActor->GetRootComponent() : nullptr;

	if (!RootComp || this == RootComp)
	{
		Socket.LocalOffset = (this == RootComp) ? FVector::ZeroVector : GetRelativeLocation();
		Socket.LocalRotation = (this == RootComp) ? FRotator::ZeroRotator : GetRelativeRotation();
	}
	else if (GetAttachParent() == RootComp
		&& GetAttachSocketName().IsNone()
		&& !IsUsingAbsoluteLocation()
		&& !IsUsingAbsoluteRotation()
		&& !IsUsingAbsoluteScale())
	{
		Socket.LocalOffset = GetRelativeLocation();
		Socket.LocalRotation = GetRelativeRotation();
	}
	else if (IsRegistered() && RootComp->IsRegistered() && IsAttachedTo(RootComp))
	{
		const FTransform RelativeToRoot = GetComponentTransform().GetRelativeTransform(RootComp->GetComponentTransform());
		Socket.LocalOffset = RelativeToRoot.GetLocation();
		Socket.LocalRotation = RelativeToRoot.Rotator();
	}
	else
	{
		// 未注册/CDO 嵌套层级兜底：沿 AttachParent 链逐级累加局部变换至 Actor RootComp (P2-13)
		FTransform RelativeToRoot = GetRelativeTransform();
		const USceneComponent* CurParent = GetAttachParent();
		int32 Guard = 0;
		while (CurParent && CurParent != RootComp && Guard < 64)
		{
			RelativeToRoot = RelativeToRoot * CurParent->GetRelativeTransform();
			CurParent = CurParent->GetAttachParent();
			++Guard;
		}
		Socket.LocalOffset = RelativeToRoot.GetLocation();
		Socket.LocalRotation = RelativeToRoot.Rotator();
	}

	Socket.SurfaceNormal = SurfaceNormal;
	Socket.CategoryTag = CategoryTag;
	Socket.Priority = Priority;
	Socket.OccupancyPolicy = OccupancyPolicy;
	Socket.MaxChainDepth = MaxChainDepth;
	Socket.bConstrainYaw = bConstrainYaw;
	return Socket;
}
