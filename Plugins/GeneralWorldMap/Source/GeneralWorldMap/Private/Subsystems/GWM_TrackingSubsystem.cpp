// Copyright @Xilan

#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Settings/GWM_MapSettings.h"
#include "Data/GWM_MapDataAsset.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"

#define LOCTEXT_NAMESPACE "GWM_TrackingSubsystem"

namespace GWM_TrackingSubsystemInternal
{
	static bool IsDedicatedServerWorld(const UWorld* World)
	{
		return IsRunningDedicatedServer() || (World && World->IsNetMode(NM_DedicatedServer));
	}

	static bool IsFiniteVector(const FVector& Vec)
	{
		return FMath::IsFinite(Vec.X) && FMath::IsFinite(Vec.Y) && FMath::IsFinite(Vec.Z);
	}
}

bool UGWM_TrackingSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer)) return false;
	const UWorld* OuterWorld = Cast<UWorld>(Outer);
	if (GWM_TrackingSubsystemInternal::IsDedicatedServerWorld(OuterWorld)) return false;
	return true;
}

void UGWM_TrackingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	PrimaryTargetId = FGWM_TrackableId();
	CachedTargetInfo = FGWM_TrackingTarget();
	CurrentSnapshot = FGWM_TrackingSnapshot();
	ResetBroadcastThrottle();

	ActiveConfigChangedHandle = UGWM_MapSettings::OnActiveConfigChanged.AddUObject(
		this, &UGWM_TrackingSubsystem::HandleActiveConfigChanged);

	if (UWorld* World = GetWorld())
	{
		WorldBeginPlayHandle = World->OnWorldBeginPlay.AddUObject(
			this, &UGWM_TrackingSubsystem::HandleWorldBeginPlay);
		RefreshTrackingTimer();
	}
}

void UGWM_TrackingSubsystem::Deinitialize()
{
	if (ActiveConfigChangedHandle.IsValid())
	{
		UGWM_MapSettings::OnActiveConfigChanged.Remove(ActiveConfigChangedHandle);
		ActiveConfigChangedHandle.Reset();
	}

	if (UWorld* World = GetWorld())
	{
		if (WorldBeginPlayHandle.IsValid())
		{
			World->OnWorldBeginPlay.Remove(WorldBeginPlayHandle);
			WorldBeginPlayHandle.Reset();
		}
		World->GetTimerManager().ClearTimer(TrackingTimerHandle);
	}

	RegisteredProviders.Empty();
	PrimaryTargetId = FGWM_TrackableId();
	CachedTargetInfo = FGWM_TrackingTarget();
	CurrentSnapshot = FGWM_TrackingSnapshot();
	ResetBroadcastThrottle();

	Super::Deinitialize();
}

void UGWM_TrackingSubsystem::RefreshTrackingTimer()
{
	UWorld* World = GetWorld();
	if (!World) return;

	if (GWM_TrackingSubsystemInternal::IsDedicatedServerWorld(World))
	{
		World->GetTimerManager().ClearTimer(TrackingTimerHandle);
		return;
	}

	const float RawScale = UGWM_MapSettings::GetActiveConfig().TrackingTickIntervalScale;
	const float SafeScale = FMath::IsFinite(RawScale) ? FMath::Max(0.1f, RawScale) : 1.0f;
	const float EffectiveTickRate = FMath::Max(0.01f, TrackingTickRate * SafeScale);
	World->GetTimerManager().SetTimer(TrackingTimerHandle, this, &UGWM_TrackingSubsystem::UpdateTrackingTick, EffectiveTickRate, true);
}

void UGWM_TrackingSubsystem::HandleActiveConfigChanged()
{
	RefreshTrackingTimer();
	ForceUpdateSnapshot();
}

void UGWM_TrackingSubsystem::HandleWorldBeginPlay()
{
	RefreshTrackingTimer();
}

void UGWM_TrackingSubsystem::ResetBroadcastThrottle()
{
	bHasBroadcastSnapshot = false;
	LastBroadcastDistance = -1.0f;
	LastBroadcastPlayerLocation = FVector::ZeroVector;
	LastBroadcastTargetLocation = FVector::ZeroVector;
	bLastBroadcastInViewport = false;
	bLastBroadcastClampedToScreenEdge = false;
}

void UGWM_TrackingSubsystem::ResetSnapshotFields(const FGWM_TrackableId& InTargetId)
{
	CurrentSnapshot.TargetId = InTargetId;
	CurrentSnapshot.TargetLocation = FVector::ZeroVector;
	CurrentSnapshot.PlayerLocation = FVector::ZeroVector;
	CurrentSnapshot.Direction2D = FVector2D::ZeroVector;
	CurrentSnapshot.Distance = 0.0f;
	CurrentSnapshot.bIsInViewport = false;
	CurrentSnapshot.bIsClampedToScreenEdge = false;
}

void UGWM_TrackingSubsystem::TransitionToUnavailableState(EGWM_TrackingTargetState UnavailableState)
{
	const bool bStateChanged = (CurrentSnapshot.State != UnavailableState);
	const bool bHadStaleSnapshot = (CurrentSnapshot.TargetId != PrimaryTargetId)
		|| !CurrentSnapshot.TargetLocation.IsZero()
		|| !CurrentSnapshot.PlayerLocation.IsZero()
		|| !CurrentSnapshot.Direction2D.IsZero()
		|| (CurrentSnapshot.Distance != 0.0f)
		|| CurrentSnapshot.bIsInViewport
		|| CurrentSnapshot.bIsClampedToScreenEdge;

	ResetSnapshotFields(PrimaryTargetId);
	ResetBroadcastThrottle();
	SetTrackingState(UnavailableState);

	if (bStateChanged || bHadStaleSnapshot)
	{
		if (!bStateChanged) CurrentSnapshot.SnapshotVersion++;
		OnTrackingSnapshotUpdated.Broadcast(CurrentSnapshot);
	}
}

float UGWM_TrackingSubsystem::ResolveDefaultArrivalRadius(const UGWM_MapManagerSubsystem* MapSub) const
{
	constexpr float FallbackArrivalRadius = 500.0f;
	if (!IsValid(MapSub)) return FallbackArrivalRadius;

	const UGWM_MapDataAsset* Asset = MapSub->GetMapDataAsset();
	if (IsValid(Asset) && FMath::IsFinite(Asset->TrackingArrivalDistance) && Asset->TrackingArrivalDistance > 0.0f) return Asset->TrackingArrivalDistance;
	return FallbackArrivalRadius;
}

bool UGWM_TrackingSubsystem::SetPrimaryTarget(const FGWM_TrackableId& TargetId)
{
	if (GWM_TrackingSubsystemInternal::IsDedicatedServerWorld(GetWorld())) return false;

	if (!UGWM_MapSettings::GetActiveConfig().bEnablePrimaryTargetTracking)
	{
		ClearPrimaryTarget();
		return false;
	}
	if (!TargetId.IsValid())
	{
		ClearPrimaryTarget();
		return false;
	}

	// 幂等守卫：相同目标且已处于活跃或到达状态则不重复派发变更
	if (PrimaryTargetId == TargetId && (CurrentSnapshot.State == EGWM_TrackingTargetState::Active || CurrentSnapshot.State == EGWM_TrackingTargetState::Reached)) return true;

	// 先解析并校验 bCanTrack，若新目标不可追踪则直接拒绝且绝不破坏原有有效主追踪目标
	FGWM_TrackingTarget ResolvedTarget;
	const bool bResolved = ResolveTarget(TargetId, ResolvedTarget);
	if (bResolved && !ResolvedTarget.bCanTrack) return false;

	PrimaryTargetId = TargetId;
	ResetBroadcastThrottle();

	if (bResolved)
	{
		ApplyResolvedTargetAndSnapshot(ResolvedTarget, /*bForceBroadcast=*/ true);
	}
	else
	{
		CachedTargetInfo = FGWM_TrackingTarget();
		CachedTargetInfo.TrackableId = TargetId;
		TransitionToUnavailableState(EGWM_TrackingTargetState::Unresolved);
	}

	OnPrimaryTargetChanged.Broadcast(PrimaryTargetId);
	return bResolved;
}

bool UGWM_TrackingSubsystem::SetPrimaryTargetFromPOI(UGWM_MapPOIComponent* POI)
{
	if (!IsValid(POI)) return false;

	FGWM_TrackableId TargetId;
	TargetId.StableId = POI->GetStablePOIId();
	TargetId.SemanticTag = POI->POIType;

	return SetPrimaryTarget(TargetId);
}

void UGWM_TrackingSubsystem::ClearPrimaryTarget()
{
	const bool bHadTarget = PrimaryTargetId.IsValid();
	const bool bNeedsStateReset = (CurrentSnapshot.State != EGWM_TrackingTargetState::Invalid)
		|| CurrentSnapshot.TargetId.IsValid()
		|| !CurrentSnapshot.TargetLocation.IsZero()
		|| (CurrentSnapshot.Distance != 0.0f)
		|| CurrentSnapshot.bIsInViewport
		|| CurrentSnapshot.bIsClampedToScreenEdge;
	if (!bHadTarget && !bNeedsStateReset) return;

	PrimaryTargetId = FGWM_TrackableId();
	CachedTargetInfo = FGWM_TrackingTarget();
	ResetBroadcastThrottle();
	ResetSnapshotFields(FGWM_TrackableId());

	const bool bStateChanged = (CurrentSnapshot.State != EGWM_TrackingTargetState::Invalid);
	SetTrackingState(EGWM_TrackingTargetState::Invalid);
	if (!bStateChanged) CurrentSnapshot.SnapshotVersion++;
	OnTrackingSnapshotUpdated.Broadcast(CurrentSnapshot);

	if (bHadTarget)
	{
		OnPrimaryTargetChanged.Broadcast(PrimaryTargetId);
	}
}

void UGWM_TrackingSubsystem::CompletePrimaryTarget()
{
	if (!PrimaryTargetId.IsValid()) return;

	CurrentSnapshot.TargetId = PrimaryTargetId;
	const bool bStateChanged = (CurrentSnapshot.State != EGWM_TrackingTargetState::Completed);
	SetTrackingState(EGWM_TrackingTargetState::Completed);
	if (!bStateChanged) CurrentSnapshot.SnapshotVersion++;
	OnTrackingSnapshotUpdated.Broadcast(CurrentSnapshot);
}

void UGWM_TrackingSubsystem::RegisterTrackingProvider(TScriptInterface<IGWM_TrackingProviderInterface> Provider)
{
	if (!IsValid(Provider.GetObject())) return;
	if (!RegisteredProviders.Contains(Provider)) RegisteredProviders.Add(Provider);

	// 若当前处于未解析状态，尝试通过新注册的 Provider 重新解析（同步校验 bCanTrack）
	if (PrimaryTargetId.IsValid() && CurrentSnapshot.State == EGWM_TrackingTargetState::Unresolved)
	{
		FGWM_TrackingTarget Resolved;
		if (ResolveTarget(PrimaryTargetId, Resolved))
		{
			if (!Resolved.bCanTrack)
			{
				ClearPrimaryTarget();
				return;
			}
			ResetBroadcastThrottle();
			ApplyResolvedTargetAndSnapshot(Resolved, /*bForceBroadcast=*/ true);
		}
	}
}

void UGWM_TrackingSubsystem::UnregisterTrackingProvider(TScriptInterface<IGWM_TrackingProviderInterface> Provider)
{
	if (!Provider.GetObject()) return;
	RegisteredProviders.Remove(Provider);
}

bool UGWM_TrackingSubsystem::ResolveTarget(const FGWM_TrackableId& TargetId, FGWM_TrackingTarget& OutTarget) const
{
	if (!TargetId.IsValid()) return false;

	// 1. 优先尝试从注册的外部 Provider 解析（严格使用 IsValid 防御已销毁但尚未 GC 对象）
	for (int32 i = RegisteredProviders.Num() - 1; i >= 0; --i)
	{
		UObject* ProviderObj = RegisteredProviders[i].GetObject();
		if (IsValid(ProviderObj) && IGWM_TrackingProviderInterface::Execute_GWM_ResolveTrackableTarget(ProviderObj, TargetId, OutTarget)) return true;
	}

	// 2. 尝试从 MapManagerSubsystem 的 POI 注册表中检索
	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			if (TargetId.StableId.IsValid())
			{
				if (UGWM_MapPOIComponent* POI = MapSub->FindPOIByStableId(TargetId.StableId))
				{
					if (IsValid(POI))
					{
						OutTarget = FGWM_TrackingTarget();
						OutTarget.TrackableId = TargetId;
						OutTarget.DisplayName = POI->LocationName;
						OutTarget.IconTag = POI->POIType;
						OutTarget.SourceType = EGWM_TrackingSourceType::POI;
						OutTarget.WorldLocation = POI->GetWorldLocation();
						OutTarget.POIType = POI->POIType;
						OutTarget.RegionTag = POI->RegionTag;
						OutTarget.bCanTrack = POI->bCanTrack;
						OutTarget.bShowWhenUnrevealed = POI->bShowWhenUnrevealed;
						OutTarget.ArrivalRadius = POI->ArrivalRadius;
						OutTarget.Priority = POI->DisplayPriority;
						return true;
					}
				}

				FGWM_BakedPOIEntry BakedEntry;
				if (MapSub->FindBakedPOIByStableId(TargetId.StableId, BakedEntry))
				{
					OutTarget = FGWM_TrackingTarget();
					OutTarget.TrackableId = TargetId;
					OutTarget.DisplayName = BakedEntry.LocationName;
					OutTarget.IconTag = BakedEntry.POIType;
					OutTarget.SourceType = EGWM_TrackingSourceType::POI;
					OutTarget.WorldLocation = BakedEntry.WorldLocation;
					OutTarget.POIType = BakedEntry.POIType;
					OutTarget.RegionTag = BakedEntry.RegionTag;
					OutTarget.bCanTrack = BakedEntry.bCanTrack;
					OutTarget.bShowWhenUnrevealed = BakedEntry.bShowWhenUnrevealed;
					OutTarget.ArrivalRadius = BakedEntry.ArrivalRadius;
					OutTarget.Priority = BakedEntry.DisplayPriority;
					return true;
				}

				const float DefaultArrivalRadius = ResolveDefaultArrivalRadius(MapSub);
				for (const FGWM_CustomMarker& Marker : MapSub->GetVisibleCustomMarkerCache())
				{
					if (Marker.MarkerID == TargetId.StableId)
					{
						OutTarget = FGWM_TrackingTarget();
						OutTarget.TrackableId = TargetId;
						OutTarget.DisplayName = LOCTEXT("CustomMarkerDisplayName", "Custom Marker");
						OutTarget.IconTag = Marker.IconTag;
						OutTarget.SourceType = EGWM_TrackingSourceType::CustomMarker;
						const FVector ObserverLoc = GetLocalObserverLocation();
						OutTarget.WorldLocation = MapSub->ConvertNormalized2DToWorld(Marker.Normalized2D, static_cast<float>(ObserverLoc.Z));
						OutTarget.POIType = Marker.IconTag;
						OutTarget.RegionTag = FGameplayTag();
						OutTarget.bCanTrack = true;
						OutTarget.bShowWhenUnrevealed = true;
						OutTarget.ArrivalRadius = DefaultArrivalRadius;
						OutTarget.Priority = 100;
						return true;
					}
				}
			}
		}
	}

	return false;
}

void UGWM_TrackingSubsystem::ForceUpdateSnapshot()
{
	UpdateTrackingTick();
}

void UGWM_TrackingSubsystem::SetTrackingState(EGWM_TrackingTargetState NewState)
{
	if (CurrentSnapshot.State == NewState) return;

	const EGWM_TrackingTargetState OldState = CurrentSnapshot.State;
	CurrentSnapshot.State = NewState;
	CurrentSnapshot.SnapshotVersion++;
	OnTrackingStateChanged.Broadcast(NewState, OldState);
}

APlayerController* UGWM_TrackingSubsystem::FindLocalPlayerController() const
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (IsValid(PC) && PC->IsLocalController()) return PC;
	}
	return nullptr;
}

FVector UGWM_TrackingSubsystem::GetLocalObserverLocation() const
{
	UWorld* World = GetWorld();
	if (!World) return FVector::ZeroVector;

	// 1. 优先从本地玩家控制器获取 Pawn 或相机视点（禁止跳过 (0,0,0) 合法坐标）
	if (APlayerController* PC = FindLocalPlayerController())
	{
		if (APawn* Pawn = PC->GetPawn())
		{
			if (IsValid(Pawn)) return Pawn->GetActorLocation();
		}
		FVector CamLoc = FVector::ZeroVector;
		FRotator CamRot = FRotator::ZeroRotator;
		PC->GetPlayerViewPoint(CamLoc, CamRot);
		if (GWM_TrackingSubsystemInternal::IsFiniteVector(CamLoc)) return CamLoc;
	}

	// 2. 尝试从本地玩家代理获取
	if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
	{
		if (UGWM_MapPlayerProxyComponent* LocalProxy = MapSub->GetLocalPlayerProxy())
		{
			if (IsValid(LocalProxy))
			{
				if (APawn* Pawn = LocalProxy->ResolveTrackedPawn())
				{
					if (IsValid(Pawn)) return Pawn->GetActorLocation();
				}
				if (AActor* OwnerActor = LocalProxy->GetOwner())
				{
					if (IsValid(OwnerActor)) return OwnerActor->GetActorLocation();
				}
			}
		}

		// 3. 代理数组兜底严格限定 NM_Standalone（杜绝多人客户端抓取远端队友坐标并排除 Bot 代理）
		if (World->GetNetMode() == NM_Standalone)
		{
			const TArray<TWeakObjectPtr<UGWM_MapPlayerProxyComponent>>& Proxies = MapSub->GetPlayerProxyCache();
			for (const TWeakObjectPtr<UGWM_MapPlayerProxyComponent>& ProxyWeak : Proxies)
			{
				UGWM_MapPlayerProxyComponent* Proxy = ProxyWeak.Get();
				if (!IsValid(Proxy) || Proxy->bIsSimulatedBotProxy) continue;

				if (APawn* Pawn = Proxy->ResolveTrackedPawn())
				{
					if (IsValid(Pawn)) return Pawn->GetActorLocation();
				}
				if (AActor* OwnerActor = Proxy->GetOwner())
				{
					if (IsValid(OwnerActor)) return OwnerActor->GetActorLocation();
				}
			}
		}
	}

	return FVector::ZeroVector;
}

void UGWM_TrackingSubsystem::ApplyResolvedTargetAndSnapshot(const FGWM_TrackingTarget& Resolved, bool bForceBroadcast)
{
	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	CachedTargetInfo = Resolved;

	if (!GWM_TrackingSubsystemInternal::IsFiniteVector(CachedTargetInfo.WorldLocation))
	{
		TransitionToUnavailableState(EGWM_TrackingTargetState::Unresolved);
		return;
	}

	// 1. 检查迷雾可见性
	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			if (!CachedTargetInfo.bShowWhenUnrevealed && CachedTargetInfo.RegionTag.IsValid())
			{
				if (!MapSub->IsRegionUnlocked(CachedTargetInfo.RegionTag))
				{
					TransitionToUnavailableState(EGWM_TrackingTargetState::Hidden);
					return;
				}
			}
		}
	}

	// 2. 计算相对空间关系
	const FVector PlayerLoc = GetLocalObserverLocation();
	const FVector TargetLoc = CachedTargetInfo.WorldLocation;
	const double DistDouble = (CachedTargetInfo.SourceType == EGWM_TrackingSourceType::CustomMarker)
		? FVector::Dist2D(PlayerLoc, TargetLoc)
		: FVector::Dist(PlayerLoc, TargetLoc);
	const float Dist = FMath::IsFinite(DistDouble) ? static_cast<float>(DistDouble) : 0.0f;

	// 3. 到达状态计算
	const float RawScale = ActiveConfig.GlobalArrivalRadiusScale;
	const float SafeScale = FMath::IsFinite(RawScale) ? FMath::Max(0.1f, RawScale) : 1.0f;
	const float EffectiveArrivalRadius = (FMath::IsFinite(CachedTargetInfo.ArrivalRadius) && CachedTargetInfo.ArrivalRadius > 0.0f)
		? (CachedTargetInfo.ArrivalRadius * SafeScale)
		: 0.0f;
	const EGWM_TrackingTargetState DesiredState = (EffectiveArrivalRadius > 0.0f && Dist <= EffectiveArrivalRadius)
		? EGWM_TrackingTargetState::Reached
		: EGWM_TrackingTargetState::Active;

	// 4. 屏幕视口内投影与边缘钳制判定（严格查找本地 PC 并使用玩家相对视口坐标系，兼容分屏）
	bool bTargetInViewport = false;
	bool bClampedEdge = false;
	if (APlayerController* PC = FindLocalPlayerController())
	{
		FVector2D ScreenPos = FVector2D::ZeroVector;
		if (PC->ProjectWorldLocationToScreen(TargetLoc, ScreenPos, true)
			&& FMath::IsFinite(ScreenPos.X) && FMath::IsFinite(ScreenPos.Y))
		{
			int32 SizeX = 0;
			int32 SizeY = 0;
			PC->GetViewportSize(SizeX, SizeY);
			double ViewWidth = static_cast<double>(SizeX);
			double ViewHeight = static_cast<double>(SizeY);
			if (const ULocalPlayer* LP = PC->GetLocalPlayer())
			{
				if (FMath::IsFinite(LP->Size.X) && FMath::IsFinite(LP->Size.Y) && LP->Size.X > 0.0 && LP->Size.Y > 0.0)
				{
					ViewWidth *= LP->Size.X;
					ViewHeight *= LP->Size.Y;
				}
			}

			if (ViewWidth > 0.0 && ViewHeight > 0.0)
			{
				if (ScreenPos.X >= 0.0 && ScreenPos.X <= ViewWidth && ScreenPos.Y >= 0.0 && ScreenPos.Y <= ViewHeight)
				{
					bTargetInViewport = true;
				}
				else
				{
					bClampedEdge = true;
				}
			}
		}
		else
		{
			bClampedEdge = true;
		}
	}

	// 5. 先填充最新快照数据再派发状态变更，保证 OnTrackingStateChanged 回调读到完整快照
	const FVector Delta = TargetLoc - PlayerLoc;
	FVector2D Dir2D(Delta.X, Delta.Y);
	Dir2D.Normalize();

	CurrentSnapshot.TargetId = PrimaryTargetId;
	CurrentSnapshot.TargetLocation = TargetLoc;
	CurrentSnapshot.PlayerLocation = PlayerLoc;
	CurrentSnapshot.Direction2D = Dir2D;
	CurrentSnapshot.Distance = Dist;
	CurrentSnapshot.bIsInViewport = bTargetInViewport;
	CurrentSnapshot.bIsClampedToScreenEdge = bClampedEdge;

	const bool bStateChanged = (CurrentSnapshot.State != DesiredState);
	SetTrackingState(DesiredState);

	// 6. 节流广播快照（纳入 bIsInViewport 与 bIsClampedToScreenEdge 变化检测）
	const double DistSqThreshold = FMath::Square(static_cast<double>(PositionUpdateThreshold));
	const bool bDistanceExceeded = !bHasBroadcastSnapshot || FMath::Abs(LastBroadcastDistance - Dist) > PositionUpdateThreshold;
	const bool bPlayerMoved = !bHasBroadcastSnapshot || FVector::DistSquared(LastBroadcastPlayerLocation, PlayerLoc) > DistSqThreshold;
	const bool bTargetMoved = !bHasBroadcastSnapshot || FVector::DistSquared(LastBroadcastTargetLocation, TargetLoc) > DistSqThreshold;
	const bool bViewportFlagsChanged = !bHasBroadcastSnapshot
		|| (bLastBroadcastInViewport != bTargetInViewport)
		|| (bLastBroadcastClampedToScreenEdge != bClampedEdge);
	const bool bShouldBroadcast = bForceBroadcast || bStateChanged || bDistanceExceeded || bPlayerMoved || bTargetMoved || bViewportFlagsChanged;

	if (bShouldBroadcast)
	{
		bHasBroadcastSnapshot = true;
		LastBroadcastDistance = Dist;
		LastBroadcastPlayerLocation = PlayerLoc;
		LastBroadcastTargetLocation = TargetLoc;
		bLastBroadcastInViewport = bTargetInViewport;
		bLastBroadcastClampedToScreenEdge = bClampedEdge;
		if (!bStateChanged) CurrentSnapshot.SnapshotVersion++;
		OnTrackingSnapshotUpdated.Broadcast(CurrentSnapshot);
	}
}

void UGWM_TrackingSubsystem::UpdateTrackingTick()
{
	UWorld* World = GetWorld();
	if (GWM_TrackingSubsystemInternal::IsDedicatedServerWorld(World))
	{
		if (World) World->GetTimerManager().ClearTimer(TrackingTimerHandle);
		return;
	}

	// 定期清理已销毁但漏调 UnregisterTrackingProvider 的失效 Provider
	for (int32 i = RegisteredProviders.Num() - 1; i >= 0; --i)
	{
		if (!IsValid(RegisteredProviders[i].GetObject())) RegisteredProviders.RemoveAt(i);
	}

	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	if (!ActiveConfig.bEnablePrimaryTargetTracking)
	{
		ClearPrimaryTarget();
		return;
	}

	if (!PrimaryTargetId.IsValid())
	{
		ClearPrimaryTarget();
		return;
	}

	if (CurrentSnapshot.State == EGWM_TrackingTargetState::Completed) return;

	// 1. 尝试动态解析或刷新目标位置
	FGWM_TrackingTarget Resolved;
	if (!ResolveTarget(PrimaryTargetId, Resolved))
	{
		CachedTargetInfo = FGWM_TrackingTarget();
		CachedTargetInfo.TrackableId = PrimaryTargetId;
		TransitionToUnavailableState(EGWM_TrackingTargetState::Unresolved);
		return;
	}
	if (!Resolved.bCanTrack)
	{
		ClearPrimaryTarget();
		return;
	}

	ApplyResolvedTargetAndSnapshot(Resolved, /*bForceBroadcast=*/ false);
}

#undef LOCTEXT_NAMESPACE
