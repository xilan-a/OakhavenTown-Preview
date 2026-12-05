// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/HB_SnapProviderComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HomelandBuilderLog.h"
#include "Actors/HB_PlacedActorBase.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Components/HB_SnapSocketMarkerComponent.h"

UHB_SnapProviderComponent::UHB_SnapProviderComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);
}

void UHB_SnapProviderComponent::BeginPlay()
{
	Super::BeginPlay();

	// Owner 是 PlacedActorBase 时订阅 OnPlacedFromLayoutNative，便于 Authority 在 BeginPlay 之后
	// 才注入 PlacedObjectId（pickup 重放置 / 服务端 spawn 客户端 receive 等场景）。
	if (AHB_PlacedActorBase* PlacedBase = Cast<AHB_PlacedActorBase>(GetOwner()))
	{
		PlacedFromLayoutHandle = PlacedBase->OnPlacedFromLayoutNative.AddUObject(
			this, &UHB_SnapProviderComponent::HandleOwnerPlacedFromLayout);
	}

	RefreshRegistration();
}

void UHB_SnapProviderComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AHB_PlacedActorBase* PlacedBase = Cast<AHB_PlacedActorBase>(GetOwner()))
	{
		if (PlacedFromLayoutHandle.IsValid())
		{
			PlacedBase->OnPlacedFromLayoutNative.Remove(PlacedFromLayoutHandle);
			PlacedFromLayoutHandle.Reset();
		}
	}

	if (UHB_SnapRegistry* Registry = GetSnapRegistry())
	{
		if (CachedProviderId.IsValid())
		{
			Registry->UnregisterProvider(CachedProviderId);
		}
	}
	CachedProviderId.Invalidate();

	Super::EndPlay(EndPlayReason);
}

void UHB_SnapProviderComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	// 双重保险：BP 在 EndPlay 之外被销毁的情况（如 Live Coding 重建）也尝试 unregister。
	if (UHB_SnapRegistry* Registry = GetSnapRegistry())
	{
		if (CachedProviderId.IsValid())
		{
			Registry->UnregisterProvider(CachedProviderId);
		}
	}
	CachedProviderId.Invalidate();

	Super::OnComponentDestroyed(bDestroyingHierarchy);
}

void UHB_SnapProviderComponent::RefreshRegistration()
{
	UHB_SnapRegistry* Registry = GetSnapRegistry();
	if (!Registry)
	{
		return;
	}

	const FGuid DesiredProviderId = ResolveDesiredProviderId();
	if (!DesiredProviderId.IsValid())
	{
		// Owner 既没有 PlacedActorBase，CachedProviderId 也无效 —— 不应该到这里
		return;
	}

	// 若 ProviderId 变化（先用 Local guid，后来 Authority 注入了 PlacedObjectId），先注销旧的。
	if (CachedProviderId.IsValid() && CachedProviderId != DesiredProviderId)
	{
		Registry->UnregisterProvider(CachedProviderId);
	}

	CachedProviderId = DesiredProviderId;
	const TArray<FHB_SnapSocket> ResolvedSockets = GetResolvedSockets();
	Registry->RegisterProvider(CachedProviderId, ResolveOwnerWorldTransform(), ResolvedSockets, GetOwner());

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("SnapProviderComponent: registered provider %s with %d sockets on owner %s."),
		*CachedProviderId.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		ResolvedSockets.Num(),
		*GetNameSafe(GetOwner()));
}

TArray<FHB_SnapSocket> UHB_SnapProviderComponent::GetResolvedSockets() const
{
	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor)
	{
		return Sockets;
	}

	TInlineComponentArray<UHB_SnapSocketMarkerComponent*> Markers(OwnerActor);
	if (Markers.IsEmpty())
	{
		return Sockets;
	}

	Markers.Sort([](const UHB_SnapSocketMarkerComponent& Left, const UHB_SnapSocketMarkerComponent& Right)
	{
		if (Left.SocketOrder != Right.SocketOrder)
		{
			return Left.SocketOrder < Right.SocketOrder;
		}
		return Left.GetFName().LexicalLess(Right.GetFName());
	});

	TArray<FHB_SnapSocket> ResolvedSockets;
	ResolvedSockets.Reserve(Markers.Num());
	for (const UHB_SnapSocketMarkerComponent* Marker : Markers)
	{
		if (Marker)
		{
			ResolvedSockets.Add(Marker->ToSnapSocket());
		}
	}
	return ResolvedSockets;
}

void UHB_SnapProviderComponent::RefreshTransform()
{
	if (UHB_SnapRegistry* Registry = GetSnapRegistry())
	{
		if (CachedProviderId.IsValid())
		{
			Registry->RefreshProviderTransform(CachedProviderId, ResolveOwnerWorldTransform());
		}
	}
}

FGuid UHB_SnapProviderComponent::ResolveDesiredProviderId() const
{
	if (const AHB_PlacedActorBase* PlacedBase = Cast<AHB_PlacedActorBase>(GetOwner()))
	{
		const FGuid& PlacedId = PlacedBase->GetPlacedObjectId();
		if (PlacedId.IsValid())
		{
			return PlacedId;
		}
	}
	if (CachedProviderId.IsValid())
	{
		return CachedProviderId;
	}
	return FGuid::NewGuid();
}

FTransform UHB_SnapProviderComponent::ResolveOwnerWorldTransform() const
{
	if (const AActor* OwnerActor = GetOwner())
	{
		return OwnerActor->GetActorTransform();
	}
	return FTransform::Identity;
}

UHB_SnapRegistry* UHB_SnapProviderComponent::GetSnapRegistry() const
{
	if (UWorld* World = GetWorld())
	{
		return World->GetSubsystem<UHB_SnapRegistry>();
	}
	return nullptr;
}

void UHB_SnapProviderComponent::HandleOwnerPlacedFromLayout(const FGuid& InObjectId, int32 InVariantBits, const TArray<uint8>& InRuntimeState)
{
	(void)InObjectId;
	(void)InVariantBits;
	(void)InRuntimeState;

	// PlacedObjectId 现在已经注入到 Owner 上，重新 resolve 一遍 ProviderId 并刷新注册。
	RefreshRegistration();
}
