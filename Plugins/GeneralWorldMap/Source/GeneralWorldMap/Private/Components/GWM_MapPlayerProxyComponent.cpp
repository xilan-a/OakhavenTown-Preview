// Copyright @Xilan

#include "Components/GWM_MapPlayerProxyComponent.h"

#include "Actors/GWM_RegionUnlockVolume.h"
#include "Settings/GWM_MapSettings.h"
#include "Data/GWM_MapDataAsset.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/MovementComponent.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Character.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Templates/UnrealTemplate.h"
#include "TimerManager.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Subsystems/GWM_TrackingSubsystem.h"
#include "Net/UnrealNetwork.h"

UGWM_MapPlayerProxyComponent::UGWM_MapPlayerProxyComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(true);
	bIsStatic = false;

	TargetLocation = FVector::ZeroVector;
	TargetYaw = 0.0f;
}

bool UGWM_MapPlayerProxyComponent::IsBotProxy() const
{
	if (bIsSimulatedBotProxy) return true;

	const AActor* OwnerActor = GetOwner();
	if (!OwnerActor) return false;

	if (const APlayerState* PS = Cast<APlayerState>(OwnerActor)) return PS->IsABot();
	if (const APawn* PawnOwner = Cast<APawn>(OwnerActor))
	{
		if (const APlayerState* PS = PawnOwner->GetPlayerState()) return PS->IsABot();
	}
	if (const AController* CtrlOwner = Cast<AController>(OwnerActor))
	{
		if (const APlayerState* PS = CtrlOwner->PlayerState) return PS->IsABot();
	}
	return false;
}

void UGWM_MapPlayerProxyComponent::UpdateServerTickInterval()
{
	const UWorld* World = GetWorld();
	const bool bIsDedicatedServer = IsRunningDedicatedServer() || (World && World->IsNetMode(NM_DedicatedServer));
	if (bIsDedicatedServer)
	{
		const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
		const float EffectiveUpdateInterval = FMath::Max(PositionUpdateInterval * FMath::Max(0.1f, ActiveConfig.PlayerProxySyncIntervalScale), 0.05f);
		SetComponentTickInterval(EffectiveUpdateInterval);
	}
	else
	{
		SetComponentTickInterval(0.0f);
	}
}

void UGWM_MapPlayerProxyComponent::HandleProxyActiveConfigChanged()
{
	UpdateServerTickInterval();
}

void UGWM_MapPlayerProxyComponent::CheckOverlappingRegionUnlockVolumes()
{
	if (GetOwnerRole() != ROLE_Authority && GetNetMode() != NM_Standalone) return;
	if (IsBotProxy()) return;

	APawn* TrackedPawn = ResolveTrackedPawn();
	if (!IsValid(TrackedPawn) || !TrackedPawn->IsPlayerControlled()) return;

	bHasCheckedInitialOverlapVolumes = true;

	TArray<AActor*> OverlappingVolumes;
	TrackedPawn->GetOverlappingActors(OverlappingVolumes, AGWM_RegionUnlockVolume::StaticClass());
	for (AActor* VolumeActor : OverlappingVolumes)
	{
		if (AGWM_RegionUnlockVolume* UnlockVolume = Cast<AGWM_RegionUnlockVolume>(VolumeActor))
		{
			UnlockVolume->TryUnlockForOverlappingPawn(TrackedPawn);
		}
	}
}

void UGWM_MapPlayerProxyComponent::BeginPlay()
{
	// Intentionally skip UGWM_MapPOIComponent::BeginPlay so player proxies are not
	// registered as normal POIs.
	UActorComponent::BeginPlay();

	// 启用 Tick 并按 DedicatedServer / Client 差异设置 Tick 周期（DS 按同步周期节流，Client 保持平滑显示更新）
	SetComponentTickEnabled(true);
	UpdateServerTickInterval();

	if (!ProxyConfigChangedHandle.IsValid())
	{
		ProxyConfigChangedHandle = UGWM_MapSettings::OnActiveConfigChanged.AddUObject(this, &UGWM_MapPlayerProxyComponent::HandleProxyActiveConfigChanged);
	}

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			Subsystem->RegisterPlayerProxy(this);
			SyncUnlockedRegionsToLocalSubsystem(/*bBroadcastNewlyUnlocked*/ false);

			if (Subsystem->IsProxyLocalPlayer(this))
			{
				BindLocalTrackingDelegates();
			}
		}
	}

	// 注意：若初始复制 OnRep 早于 BeginPlay 到达，绝不可将已置位的 bHasReceivedInitialUnlockedRegions 覆写回 false
	if (!bHasReceivedInitialUnlockedRegions)
	{
		for (const FGameplayTag& Tag : UnlockedRegions)
		{
			if (Tag.IsValid()) PreviouslyKnownRegions.Add(Tag);
		}
		if (GetOwnerRole() == ROLE_Authority && UnlockedRegions.Num() > 0)
		{
			if (InitialSyncRegionCount == 0) InitialSyncRegionCount = UnlockedRegions.Num();
			if (ReplicatedUnlockedRegionsState.SyncSerial == 0)
			{
				ReplicatedUnlockedRegionsState.Regions = UnlockedRegions;
				ReplicatedUnlockedRegionsState.Epoch = InitialSyncEpoch;
				ReplicatedUnlockedRegionsState.bSilentSync = true;
				ReplicatedUnlockedRegionsState.SyncSerial = 1;
				LastHandledSyncSerial = 1;
			}
		}
		if (UnlockedRegions.Num() > 0 && InitialSyncRegionCount > 0)
		{
			bHasReceivedInitialUnlockedRegions = true;
		}
	}

	CheckOverlappingRegionUnlockVolumes();
}

void UGWM_MapPlayerProxyComponent::BindLocalTrackingDelegates()
{
	if (bHasBoundTrackingDelegates) return;
	if (UWorld* World = GetWorld())
	{
		if (UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>())
		{
			TrackingSub->OnPrimaryTargetChanged.AddUniqueDynamic(this, &UGWM_MapPlayerProxyComponent::HandleLocalPrimaryTargetChanged);
			bHasBoundTrackingDelegates = true;
		}
	}
}

void UGWM_MapPlayerProxyComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ProxyConfigChangedHandle.IsValid())
	{
		UGWM_MapSettings::OnActiveConfigChanged.Remove(ProxyConfigChangedHandle);
		ProxyConfigChangedHandle.Reset();
	}

	EndLatentGroundHold();

	bHasBoundTrackingDelegates = false;
	if (UWorld* World = GetWorld())
	{
		if (UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>())
		{
			TrackingSub->OnPrimaryTargetChanged.RemoveAll(this);
		}

		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			Subsystem->UnregisterPlayerProxy(this);
		}
	}

	UActorComponent::EndPlay(EndPlayReason);
}

void UGWM_MapPlayerProxyComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const bool bIsAuthority = (GetOwnerRole() == ROLE_Authority);
	bool bIsLocal = false;
	if (UWorld* World = GetWorld())
	{
		if (const UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			bIsLocal = MapSub->IsProxyLocalPlayer(this);
		}
	}

	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();

	if (!bIsLocal && !bIsAuthority)
	{
		// 客户端远端玩家代理：若本地已加载该远端 Pawn，直接每帧读取其实时坐标与朝向，彻底消除 5Hz 跳变；否则基于复制坐标插值
		if (APawn* RemotePawn = ResolveTrackedPawn())
		{
			if (UWorld* World = GetWorld())
			{
				if (const UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
				{
					CachedNormalized2D = MapSub->ConvertWorldToNormalized2D(RemotePawn->GetActorLocation());
					// 统一朝向源（GetBaseAimRotation().Yaw），保证相关性内外视角方向一致
					const float DesiredYaw = RemotePawn->GetBaseAimRotation().Yaw;
					if (!ActiveConfig.bEnableRemotePlayerInterpolation || !bHasDisplayUV || FVector2D::DistSquared(CurrentDisplayUV, CachedNormalized2D) > 0.01f)
					{
						CurrentDisplayUV = CachedNormalized2D;
						CurrentDisplayYaw = DesiredYaw;
						bHasDisplayUV = true;
					}
					else
					{
						CurrentDisplayUV = FMath::Vector2DInterpTo(CurrentDisplayUV, CachedNormalized2D, DeltaTime, 24.0f);
						const float DeltaYaw = FRotator::NormalizeAxis(DesiredYaw - CurrentDisplayYaw);
						CurrentDisplayYaw = FRotator::ClampAxis(CurrentDisplayYaw + DeltaYaw * FMath::Clamp(DeltaTime * 24.0f, 0.0f, 1.0f));
						bHasDisplayUV = true;
					}
					return;
				}
			}
		}

		if (bHasInitialPosition)
		{
			if (!ActiveConfig.bEnableRemotePlayerInterpolation || !bHasDisplayUV)
			{
				CurrentDisplayUV = CachedNormalized2D;
				bHasDisplayUV = true;
			}
			else
			{
				CurrentDisplayUV = FMath::Vector2DInterpTo(CurrentDisplayUV, CachedNormalized2D, DeltaTime, 12.0f);
			}
		}
		if (!ActiveConfig.bEnableRemotePlayerInterpolation)
		{
			CurrentDisplayYaw = TargetYaw;
		}
		else
		{
			const float DeltaYaw = FRotator::NormalizeAxis(TargetYaw - CurrentDisplayYaw);
			CurrentDisplayYaw = FRotator::ClampAxis(CurrentDisplayYaw + DeltaYaw * FMath::Clamp(DeltaTime * 12.0f, 0.0f, 1.0f));
		}
		return;
	}

	APawn* TrackedPawn = ResolveTrackedPawn();
	if (!TrackedPawn) return;

	// 出生在解锁体积内但晚于 BeginPlay 才 Possess 时，首次就绪主动复检当前重叠的区域解锁体积
	if (!bHasCheckedInitialOverlapVolumes && (bIsAuthority || GetNetMode() == NM_Standalone) && TrackedPawn->IsPlayerControlled())
	{
		CheckOverlappingRegionUnlockVolumes();
	}

	// 本地客户端（非权威或本地主机）：每帧直接读取本地视角朝向与实时坐标，保证 60+ FPS 丝滑更新且绝不在客户端覆写网络复制变量 TargetLocation
	if (bIsLocal)
	{
		TargetYaw = TrackedPawn->GetBaseAimRotation().Yaw;
		CurrentDisplayYaw = TargetYaw;

		if (UWorld* World = GetWorld())
		{
			if (const UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
			{
				CachedNormalized2D = MapSub->ConvertWorldToNormalized2D(TrackedPawn->GetActorLocation());
				CurrentDisplayUV = CachedNormalized2D;
				bHasDisplayUV = true;
			}
		}
	}

	// 仅服务端负责更新 TargetLocation 与 TargetYaw 并向全服网络复制（节流同步，避免高频脏标记）
	if (bIsAuthority)
	{
		// Listen Server 主机观察远端队友：每帧直接基于其权威实时 Pawn 坐标与朝向更新本地显示，杜绝 5Hz 跳动
		if (!bIsLocal)
		{
			if (UWorld* World = GetWorld())
			{
				if (!World->IsNetMode(NM_DedicatedServer))
				{
					if (const UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
					{
						const FVector2D RealtimeUV = MapSub->ConvertWorldToNormalized2D(TrackedPawn->GetActorLocation());
						CachedNormalized2D = RealtimeUV;
						CurrentDisplayUV = RealtimeUV;
						CurrentDisplayYaw = TrackedPawn->GetBaseAimRotation().Yaw;
						bHasDisplayUV = true;
					}
				}
			}
		}

		PositionUpdateAccumulator += DeltaTime;
		const float EffectiveUpdateInterval = FMath::Max(PositionUpdateInterval * FMath::Max(0.1f, ActiveConfig.PlayerProxySyncIntervalScale), 0.05f);
		if (bHasInitialPosition && PositionUpdateAccumulator < EffectiveUpdateInterval) return;

		const FVector CurrentPawnLoc = TrackedPawn->GetActorLocation();
		const float CurrentPawnYaw = TrackedPawn->GetBaseAimRotation().Yaw;
		// 使用角度归一化差值规避 0°/360° 交界抖动，静止早退时清零累加器避免后续满帧空转检测
		if (bHasInitialPosition && FVector::DistSquared(TargetLocation, CurrentPawnLoc) < FMath::Square(25.0f) && FMath::Abs(FRotator::NormalizeAxis(TargetYaw - CurrentPawnYaw)) < 1.0f)
		{
			PositionUpdateAccumulator = 0.0f;
			return;
		}

		TargetLocation = CurrentPawnLoc;
		TargetYaw = CurrentPawnYaw;
		RefreshCachedNormalizedLocation();
		if (bIsLocal)
		{
			CurrentDisplayUV = CachedNormalized2D;
			CurrentDisplayYaw = TargetYaw;
			bHasDisplayUV = true;
		}

		PositionUpdateAccumulator = 0.0f;
		bHasInitialPosition = true;
	}
}

void UGWM_MapPlayerProxyComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// 本地客户端已直接从本地 Pawn 实时读取位置与朝向，无需由服务端下行回传自身坐标与朝向
	DOREPLIFETIME_CONDITION(UGWM_MapPlayerProxyComponent, TargetLocation, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(UGWM_MapPlayerProxyComponent, TargetYaw, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(UGWM_MapPlayerProxyComponent, PersistentPlayerId, COND_OwnerOnly);
	DOREPLIFETIME(UGWM_MapPlayerProxyComponent, bIsSimulatedBotProxy);

	// CustomMarkers 设计上对所有玩家可见（远端只能本地隐藏不能删除），保持广播。
	DOREPLIFETIME(UGWM_MapPlayerProxyComponent, CustomMarkers);

	// #2 修复：UnlockedRegions 与原子同步包均为玩家私有数据（战争迷雾），
	// 必须 owner-only 复制，避免泄漏给其他玩家。
	DOREPLIFETIME_CONDITION(UGWM_MapPlayerProxyComponent, ReplicatedUnlockedRegionsState, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UGWM_MapPlayerProxyComponent, UnlockedRegions, COND_OwnerOnly);

	// 追踪目标 ID 按 owner-only 复制，各玩家独立维护自己的追踪目标
	DOREPLIFETIME_CONDITION(UGWM_MapPlayerProxyComponent, ReplicatedPrimaryTargetId, COND_OwnerOnly);

	DOREPLIFETIME_CONDITION(UGWM_MapPlayerProxyComponent, InitialSyncRegionCount, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UGWM_MapPlayerProxyComponent, InitialSyncEpoch, COND_OwnerOnly);
}

void UGWM_MapPlayerProxyComponent::SetFastTravelSafetyOptions(bool bInEnableGroundSweep, bool bInHoldUntilGroundValid)
{
	bEnableFastTravelGroundSweep = bInEnableGroundSweep;
	bHoldPlayerUntilGroundValid = bInHoldUntilGroundValid;
	if (!bEnableFastTravelGroundSweep || !bHoldPlayerUntilGroundValid)
	{
		EndLatentGroundHold();
	}
}

void UGWM_MapPlayerProxyComponent::HandleLocalPrimaryTargetChanged(const FGWM_TrackableId& NewTargetId)
{
	if (bApplyingReplicatedPrimaryTarget) return;
	if (ReplicatedPrimaryTargetId == NewTargetId) return;
	Server_SetPrimaryTargetId(NewTargetId);
}

void UGWM_MapPlayerProxyComponent::Server_SetPrimaryTargetId_Implementation(const FGWM_TrackableId& InTargetId)
{
	if (ReplicatedPrimaryTargetId == InTargetId) return;

	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	if (InTargetId.IsValid() && !ActiveConfig.bEnablePrimaryTargetTracking) return;

	// 校验 ExternalId 长度，防止客户端注入超长非法 FName
	if (!InTargetId.ExternalId.IsNone() && InTargetId.ExternalId.GetStringLength() > 128) return;

	// 令牌桶频控：容忍正常突发切换/测试调用，同时拦截恶意 Reliable RPC 高频轰炸
	if (PrimaryTargetSetCooldownSeconds > 0.0f)
	{
		if (const UWorld* World = GetWorld())
		{
			const float Now = World->GetTimeSeconds();
			if (LastPrimaryTargetTokenTime < 0.0f)
			{
				LastPrimaryTargetTokenTime = Now;
				PrimaryTargetRateTokens = 8.0f;
			}
			else
			{
				const float Elapsed = FMath::Max(0.0f, Now - LastPrimaryTargetTokenTime);
				const float RefillRate = 1.0f / FMath::Max(0.01f, PrimaryTargetSetCooldownSeconds);
				PrimaryTargetRateTokens = FMath::Min(8.0f, PrimaryTargetRateTokens + Elapsed * RefillRate);
				LastPrimaryTargetTokenTime = Now;
			}

			if (PrimaryTargetRateTokens < 1.0f) return;
			PrimaryTargetRateTokens -= 1.0f;
		}
	}

	ReplicatedPrimaryTargetId = InTargetId;
}

void UGWM_MapPlayerProxyComponent::OnRep_PrimaryTargetId()
{
	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			if (MapSub->IsProxyLocalPlayer(this))
			{
				if (UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>())
				{
					if (TrackingSub->GetPrimaryTargetId() != ReplicatedPrimaryTargetId)
					{
						// 递归守卫：应用服务端复制/读档主目标期间，严禁反向触发 HandleLocalPrimaryTargetChanged 回发冗余 RPC
						TGuardValue<bool> ReentryGuard(bApplyingReplicatedPrimaryTarget, true);
						if (ReplicatedPrimaryTargetId.IsValid())
						{
							TrackingSub->SetPrimaryTarget(ReplicatedPrimaryTargetId);
						}
						else
						{
							TrackingSub->ClearPrimaryTarget();
						}
					}
				}
			}
		}
	}
}

void UGWM_MapPlayerProxyComponent::OnRep_TargetLocation()
{
	if (UWorld* World = GetWorld())
	{
		if (const UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			// 本地客户端已在 Tick 中每帧从本地 Pawn 读取最新坐标，无需被延迟的服务端复制坐标拉扯
			if (MapSub->IsProxyLocalPlayer(this)) return;
		}
	}

	bHasInitialPosition = true;
	RefreshCachedNormalizedLocation();
	if (!bHasDisplayUV)
	{
		CurrentDisplayUV = CachedNormalized2D;
		CurrentDisplayYaw = TargetYaw;
		bHasDisplayUV = true;
	}
}

void UGWM_MapPlayerProxyComponent::OnRep_CustomMarkers()
{
	MarkCustomMarkerCacheDirty();
}

void UGWM_MapPlayerProxyComponent::ApplyReplicatedUnlockedRegionsCommon(bool bForceSilentSync, bool bFromAtomicStruct)
{
	// 找出真正新增的 Region
	TArray<FGameplayTag> NewRegions;
	for (const FGameplayTag& Tag : UnlockedRegions)
	{
		if (Tag.IsValid() && !PreviouslyKnownRegions.Contains(Tag))
		{
			NewRegions.Add(Tag);
		}
	}

	bool bIsInitialOrSilentSync = false;
	if (bFromAtomicStruct)
	{
		// 原子复制包：显式静默标记、初始 Actor 复制早于 BeginPlay 到达、或首次同步多条历史区域均视为静默同步，不误播 N 次动画
		bIsInitialOrSilentSync = bForceSilentSync
			|| !HasBegunPlay()
			|| (!bHasReceivedInitialUnlockedRegions && (UnlockedRegions.Num() > 1 || InitialSyncRegionCount > 0));
	}
	else
	{
		// 兼容旧路径及测试直写 UnlockedRegions / InitialSyncEpoch 后手动调用 OnRep_*
		bIsInitialOrSilentSync = bForceSilentSync
			|| (InitialSyncRegionCount > 0 && InitialSyncEpoch != LastHandledSyncEpoch)
			|| (!bHasReceivedInitialUnlockedRegions && InitialSyncRegionCount > 0);
	}

	LastHandledSyncEpoch = InitialSyncEpoch;
	bHasReceivedInitialUnlockedRegions = true;

	const bool bBroadcastNewlyUnlocked = !bIsInitialOrSilentSync && (NewRegions.Num() > 0);
	const UWorld* World = GetWorld();
	const UGWM_MapManagerSubsystem* MapSub = World ? World->GetSubsystem<UGWM_MapManagerSubsystem>() : nullptr;
	const bool bHasOtherLocalProxy = MapSub && MapSub->GetLocalPlayerProxy() && MapSub->GetLocalPlayerProxy() != this;
	const bool bRequireLocal = (World && World->GetNetMode() != NM_Standalone) || bHasOtherLocalProxy || IsBotProxy();
	ReplaceUnlockedRegionsInLocalSubsystem(bRequireLocal, bBroadcastNewlyUnlocked);

	// 将 PreviouslyKnownRegions 收拢重置为与 UnlockedRegions 一致
	PreviouslyKnownRegions.Reset();
	for (const FGameplayTag& Tag : UnlockedRegions)
	{
		if (Tag.IsValid()) PreviouslyKnownRegions.Add(Tag);
	}

	if (!bIsInitialOrSilentSync)
	{
		// 仅对运行时真正新增的 tag 广播事件
		for (const FGameplayTag& Tag : NewRegions)
		{
			OnRegionUnlockedForOwner.Broadcast(Tag);
			OnRegionUnlockedForOwnerNative.Broadcast(Tag);
		}
	}
}

void UGWM_MapPlayerProxyComponent::OnRep_ReplicatedUnlockedRegions()
{
	if (ReplicatedUnlockedRegionsState.SyncSerial == LastHandledSyncSerial && bHasReceivedInitialUnlockedRegions) return;

	LastHandledSyncSerial = ReplicatedUnlockedRegionsState.SyncSerial;
	UnlockedRegions = ReplicatedUnlockedRegionsState.Regions;
	InitialSyncEpoch = ReplicatedUnlockedRegionsState.Epoch;
	InitialSyncRegionCount = ReplicatedUnlockedRegionsState.bSilentSync ? ReplicatedUnlockedRegionsState.Regions.Num() : 0;

	ApplyReplicatedUnlockedRegionsCommon(ReplicatedUnlockedRegionsState.bSilentSync, /*bFromAtomicStruct*/ true);
}

void UGWM_MapPlayerProxyComponent::OnRep_InitialSyncEpoch()
{
	if (ReplicatedUnlockedRegionsState.SyncSerial > LastHandledSyncSerial)
	{
		OnRep_ReplicatedUnlockedRegions();
		return;
	}

	if (InitialSyncEpoch != LastHandledSyncEpoch)
	{
		ApplyReplicatedUnlockedRegionsCommon(/*bForceSilentSync*/ true, /*bFromAtomicStruct*/ false);
	}
}

void UGWM_MapPlayerProxyComponent::OnRep_UnlockedRegions()
{
	if (ReplicatedUnlockedRegionsState.SyncSerial > LastHandledSyncSerial)
	{
		OnRep_ReplicatedUnlockedRegions();
		return;
	}

	// 若同网络包内已由原子包处理且数据完全一致，跳过重复回调，杜绝同帧双触发 OnUnlockedRegionsReplaced
	const bool bAlreadyHandledAtomically = (ReplicatedUnlockedRegionsState.SyncSerial > 0)
		&& (ReplicatedUnlockedRegionsState.SyncSerial == LastHandledSyncSerial)
		&& (UnlockedRegions == ReplicatedUnlockedRegionsState.Regions)
		&& (InitialSyncEpoch == ReplicatedUnlockedRegionsState.Epoch);
	if (bAlreadyHandledAtomically) return;

	ApplyReplicatedUnlockedRegionsCommon(/*bForceSilentSync*/ false, /*bFromAtomicStruct*/ false);
}

bool UGWM_MapPlayerProxyComponent::HasUnlockedRegion(FGameplayTag InRegionTag) const
{
	if (!InRegionTag.IsValid()) return false;
	if (!UGWM_MapSettings::GetActiveConfig().bEnableFogOfWar) return true;
	return UnlockedRegions.Contains(InRegionTag);
}

bool UGWM_MapPlayerProxyComponent::UnlockRegionForOwner(FGameplayTag InRegionTag)
{
	if (!InRegionTag.IsValid()) return false;
	if (GetOwnerRole() != ROLE_Authority && GetNetMode() != NM_Standalone) return false;
	if (UnlockedRegions.Contains(InRegionTag)) return false;

	UnlockedRegions.Add(InRegionTag);

	// 同步写入单属性原子复制包（非静默运行时解锁）
	ReplicatedUnlockedRegionsState.Regions = UnlockedRegions;
	ReplicatedUnlockedRegionsState.Epoch = InitialSyncEpoch;
	ReplicatedUnlockedRegionsState.bSilentSync = false;
	ReplicatedUnlockedRegionsState.SyncSerial++;
	LastHandledSyncSerial = ReplicatedUnlockedRegionsState.SyncSerial;

	SyncUnlockedRegionsToLocalSubsystem(/*bBroadcastNewlyUnlocked*/ true);

	// #6 修复：在服务端立刻广播一次"新解锁"事件给本端 BP；
	// 客户端走 OnRep_ReplicatedUnlockedRegions / OnRep_UnlockedRegions 路径补一次广播。
	// 配合 PreviouslyKnownRegions 去重避免重复触发。
	PreviouslyKnownRegions.Add(InRegionTag);
	OnRegionUnlockedForOwner.Broadcast(InRegionTag);
	OnRegionUnlockedForOwnerNative.Broadcast(InRegionTag);
	return true;
}

void UGWM_MapPlayerProxyComponent::ReplaceUnlockedRegionsAuthority(const TArray<FGameplayTag>& InRegions, bool bSilentSync)
{
	if (GetOwnerRole() != ROLE_Authority && GetNetMode() != NM_Standalone) return;

	TArray<FGameplayTag> SanitizedRegions;
	SanitizedRegions.Reserve(InRegions.Num());
	for (const FGameplayTag& Tag : InRegions)
	{
		if (Tag.IsValid()) SanitizedRegions.AddUnique(Tag);
	}

	if (bSilentSync)
	{
		InitialSyncEpoch++;
		LastHandledSyncEpoch = InitialSyncEpoch;
		InitialSyncRegionCount = SanitizedRegions.Num();
	}

	UnlockedRegions = MoveTemp(SanitizedRegions);

	ReplicatedUnlockedRegionsState.Regions = UnlockedRegions;
	ReplicatedUnlockedRegionsState.Epoch = InitialSyncEpoch;
	ReplicatedUnlockedRegionsState.bSilentSync = bSilentSync;
	ReplicatedUnlockedRegionsState.SyncSerial++;
	LastHandledSyncSerial = ReplicatedUnlockedRegionsState.SyncSerial;

	PreviouslyKnownRegions.Reset();
	for (const FGameplayTag& Tag : UnlockedRegions)
	{
		PreviouslyKnownRegions.Add(Tag);
	}
	bHasReceivedInitialUnlockedRegions = true;

	ReplaceUnlockedRegionsInLocalSubsystem(/*bRequireLocalPlayer*/ true, /*bBroadcastNewlyUnlocked*/ !bSilentSync);
}

void UGWM_MapPlayerProxyComponent::Server_AddCustomMarker_Implementation(FVector2D UV, FGameplayTag Tag)
{
	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableCustomMarkers) return;
	if (!Tag.IsValid()) return;

	if (!FMath::IsFinite(UV.X) || !FMath::IsFinite(UV.Y) || UV.X < 0.0f || UV.X > 1.0f || UV.Y < 0.0f || UV.Y > 1.0f) return;

	const int32 EffectiveMaxMarkers = MaxCustomMarkersPerPlayer > 0
		? FMath::Max(1, FMath::RoundToInt(static_cast<float>(MaxCustomMarkersPerPlayer) * FMath::Max(0.1f, ActiveConfig.GlobalMaxCustomMarkersScale)))
		: 0;
	if (EffectiveMaxMarkers > 0 && CustomMarkers.Num() >= EffectiveMaxMarkers) return;

	UWorld* MarkerWorld = GetWorld();
	if (MarkerWorld)
	{
		const float Now = MarkerWorld->GetTimeSeconds();
		const float EffectiveCooldown = CustomMarkerAddCooldownSeconds * FMath::Max(0.0f, ActiveConfig.GlobalCustomMarkerCooldownScale);
		if (EffectiveCooldown > 0.0f && Now - LastCustomMarkerAddServerTime < EffectiveCooldown) return;
	}

	const FName OwnerId = GetResolvedPlayerPersistentId();

	if (CustomMarkerDuplicateDistanceUV > 0.0f)
	{
		const float DuplicateDistanceSq = FMath::Square(CustomMarkerDuplicateDistanceUV);
		for (const FGWM_CustomMarker& Marker : CustomMarkers)
		{
			if (Marker.IconTag == Tag && Marker.OwnerPersistentId == OwnerId && FVector2D::DistSquared(Marker.Normalized2D, UV) <= DuplicateDistanceSq) return;
		}
	}

	UWorld* World = GetWorld();
	if (!World) return;
	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	const UGWM_MapDataAsset* DataAsset = Subsystem ? Subsystem->GetMapDataAsset() : nullptr;
	if (!DataAsset) return;

	bool bIsAllowedMarkerTag = false;
	for (const FGameplayTag& AllowedTag : DataAsset->CustomMarkerOptions)
	{
		if (Tag.MatchesTag(AllowedTag))
		{
			bIsAllowedMarkerTag = true;
			break;
		}
	}
	if (!bIsAllowedMarkerTag) return;

	if (MarkerWorld)
	{
		LastCustomMarkerAddServerTime = MarkerWorld->GetTimeSeconds();
	}

	FGWM_CustomMarker NewMarker;
	NewMarker.MarkerID = FGuid::NewGuid();
	NewMarker.Normalized2D = UV;
	NewMarker.IconTag = Tag;

	// #4 修复：归属用稳定的持久化 ID（FName），与存档 PlayerPersistentId 同源。
	NewMarker.OwnerPersistentId = OwnerId;

	CustomMarkers.Add(NewMarker);
	MarkCustomMarkerCacheDirty();
}

void UGWM_MapPlayerProxyComponent::Server_RemoveCustomMarker_Implementation(FGuid MarkerID)
{
	if (!MarkerID.IsValid()) return;

	const FName OwnerId = GetResolvedPlayerPersistentId();
	const int32 RemovedCount = CustomMarkers.RemoveAll([MarkerID, OwnerId](const FGWM_CustomMarker& Marker)
	{
		return Marker.MarkerID == MarkerID && Marker.OwnerPersistentId == OwnerId;
	});

	if (RemovedCount > 0)
	{
		if (ReplicatedPrimaryTargetId.StableId == MarkerID)
		{
			ReplicatedPrimaryTargetId = FGWM_TrackableId();
			// ListenServer / Standalone 宿主机不会收到自身 RepNotify，需显式调用消除本端幽灵追踪
			OnRep_PrimaryTargetId();
		}
		MarkCustomMarkerCacheDirty();
	}
}

void UGWM_MapPlayerProxyComponent::EndLatentGroundHold(ACharacter* OptionalTargetChar, bool bForceRestoreFromFalling)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LatentFastTravelTimerHandle);
	}
	LatentFastTravelRetryCount = 0;

	if (!bIsHoldingForLatentGround)
	{
		LatentHoldCharacter.Reset();
		return;
	}

	bIsHoldingForLatentGround = false;
	ACharacter* CharToRestore = OptionalTargetChar ? OptionalTargetChar : LatentHoldCharacter.Get();
	if (!IsValid(CharToRestore)) CharToRestore = Cast<ACharacter>(ResolveTrackedPawn());
	LatentHoldCharacter.Reset();

	if (IsValid(CharToRestore))
	{
		if (UCharacterMovementComponent* CMC = CharToRestore->GetCharacterMovement())
		{
			if (CMC->MovementMode == MOVE_None || (bForceRestoreFromFalling && CMC->MovementMode == MOVE_Falling))
			{
				const EMovementMode TargetMode = (PreHoldMovementMode != MOVE_None && PreHoldMovementMode != MOVE_Falling)
					? PreHoldMovementMode.GetValue()
					: CMC->DefaultLandMovementMode.GetValue();
				CMC->SetMovementMode(TargetMode);
			}
		}
	}
}

void UGWM_MapPlayerProxyComponent::Server_RequestFastTravelById_Implementation(FGuid TargetStablePOIId)
{
	auto SendFastTravelResult = [this, TargetStablePOIId](bool bSuccess, const UGWM_MapPOIComponent* DestinationPOI, const FVector& ResultLocation, FGameplayTag FallbackTag = FGameplayTag())
	{
		FVector_NetQuantize QuantizedLocation = FVector::ZeroVector;
		if (!ResultLocation.ContainsNaN() && FMath::IsFinite(ResultLocation.X) && FMath::IsFinite(ResultLocation.Y) && FMath::IsFinite(ResultLocation.Z))
		{
			QuantizedLocation = ResultLocation;
		}

		const FGameplayTag POITag = DestinationPOI ? DestinationPOI->POIType : FallbackTag;
		Client_OnFastTravelResult(bSuccess, POITag, QuantizedLocation, TargetStablePOIId);
	};

	if (!UGWM_MapSettings::GetActiveConfig().bEnableFastTravel)
	{
		SendFastTravelResult(false, nullptr, FVector::ZeroVector);
		return;
	}

	if (!TargetStablePOIId.IsValid())
	{
		SendFastTravelResult(false, nullptr, FVector::ZeroVector);
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		SendFastTravelResult(false, nullptr, FVector::ZeroVector);
		return;
	}

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!Subsystem)
	{
		SendFastTravelResult(false, nullptr, FVector::ZeroVector);
		return;
	}

	UGWM_MapPOIComponent* DestinationPOI = Subsystem->FindPOIByStableId(TargetStablePOIId);
	FGWM_BakedPOIEntry BakedEntry;
	const bool bHasBaked = (!DestinationPOI && Subsystem->FindBakedPOIByStableId(TargetStablePOIId, BakedEntry));
	if (!DestinationPOI && !bHasBaked)
	{
		SendFastTravelResult(false, nullptr, FVector::ZeroVector);
		return;
	}

	Internal_ExecuteFastTravel(DestinationPOI, bHasBaked ? &BakedEntry : nullptr, DestinationPOI ? DestinationPOI->GetWorldLocation() : BakedEntry.WorldLocation);
}

void UGWM_MapPlayerProxyComponent::Server_RequestFastTravel_Implementation(FVector_NetQuantize DestinationLocation)
{
	auto SendFastTravelResult = [this](bool bSuccess, const UGWM_MapPOIComponent* DestinationPOI, const FVector& ResultLocation, FGuid FallbackId = FGuid(), FGameplayTag FallbackTag = FGameplayTag())
	{
		FVector_NetQuantize QuantizedLocation = FVector::ZeroVector;
		if (!ResultLocation.ContainsNaN() && FMath::IsFinite(ResultLocation.X) && FMath::IsFinite(ResultLocation.Y) && FMath::IsFinite(ResultLocation.Z))
		{
			QuantizedLocation = ResultLocation;
		}

		const FGameplayTag TagToSend = DestinationPOI ? DestinationPOI->POIType : FallbackTag;
		const FGuid IdToSend = DestinationPOI ? DestinationPOI->GetStablePOIId() : FallbackId;
		Client_OnFastTravelResult(bSuccess, TagToSend, QuantizedLocation, IdToSend);
	};

	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableFastTravel)
	{
		SendFastTravelResult(false, nullptr, DestinationLocation);
		return;
	}

	if (DestinationLocation.ContainsNaN() || !FMath::IsFinite(DestinationLocation.X) || !FMath::IsFinite(DestinationLocation.Y) || !FMath::IsFinite(DestinationLocation.Z))
	{
		SendFastTravelResult(false, nullptr, FVector::ZeroVector);
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		SendFastTravelResult(false, nullptr, DestinationLocation);
		return;
	}

	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	if (!Subsystem)
	{
		SendFastTravelResult(false, nullptr, DestinationLocation);
		return;
	}

	const float EffectiveValidationRadius = FastTravelValidationRadius * FMath::Max(0.1f, ActiveConfig.GlobalFastTravelValidationRadiusScale);
	UGWM_MapPOIComponent* DestinationPOI = Subsystem->FindFastTravelPOINearLocation(DestinationLocation, EffectiveValidationRadius);
	FGWM_BakedPOIEntry BakedEntry;
	const bool bHasBaked = (!DestinationPOI && Subsystem->FindBakedPOINearLocation(DestinationLocation, EffectiveValidationRadius, BakedEntry));
	if (!DestinationPOI && !bHasBaked)
	{
		SendFastTravelResult(false, nullptr, DestinationLocation);
		return;
	}

	Internal_ExecuteFastTravel(DestinationPOI, bHasBaked ? &BakedEntry : nullptr, DestinationLocation);
}

bool UGWM_MapPlayerProxyComponent::Internal_ExecuteFastTravel(
	const UGWM_MapPOIComponent* DestinationPOI,
	const FGWM_BakedPOIEntry* OptionalBakedEntry,
	const FVector& FallbackLocation)
{
	// 将已精确命中的离线烘焙 POI 透传给 CanFastTravel / ResolveFastTravelArrivalLocation，避免空间二次反查串目标
	TGuardValue<const FGWM_BakedPOIEntry*> BakedEntryGuard(ActiveFastTravelBakedEntry, OptionalBakedEntry);

	auto SendFastTravelResult = [this](bool bSuccess, const UGWM_MapPOIComponent* InPOI, const FVector& ResultLocation, FGuid FallbackId = FGuid(), FGameplayTag FallbackTag = FGameplayTag())
	{
		FVector_NetQuantize QuantizedLocation = FVector::ZeroVector;
		if (!ResultLocation.ContainsNaN() && FMath::IsFinite(ResultLocation.X) && FMath::IsFinite(ResultLocation.Y) && FMath::IsFinite(ResultLocation.Z))
		{
			QuantizedLocation = ResultLocation;
		}

		const FGameplayTag TagToSend = InPOI ? InPOI->POIType : FallbackTag;
		const FGuid IdToSend = InPOI ? InPOI->GetStablePOIId() : FallbackId;
		Client_OnFastTravelResult(bSuccess, TagToSend, QuantizedLocation, IdToSend);
	};

	UWorld* World = GetWorld();
	if (!World) return false;

	const FVector TargetLocationToUse = DestinationPOI ? DestinationPOI->GetWorldLocation() : (OptionalBakedEntry ? OptionalBakedEntry->WorldLocation : FallbackLocation);
	const FGuid StableIdToUse = DestinationPOI ? DestinationPOI->GetStablePOIId() : (OptionalBakedEntry ? OptionalBakedEntry->StablePOIId : FGuid());
	const FGameplayTag TagToUse = DestinationPOI ? DestinationPOI->POIType : (OptionalBakedEntry ? OptionalBakedEntry->POIType : FGameplayTag());

	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableFastTravel)
	{
		SendFastTravelResult(false, DestinationPOI, TargetLocationToUse, StableIdToUse, TagToUse);
		return false;
	}

	// 1. 服务端防刷冷却校验（首次传送由 bHasFastTraveled 保护，避免 >100s 冷却配置开局误拒）
	const float Now = World->GetTimeSeconds();
	const float EffectiveCooldown = FastTravelCooldownSeconds * FMath::Max(0.0f, ActiveConfig.GlobalFastTravelCooldownScale);
	const bool bCooldownActive = bHasFastTraveled && (LastFastTravelServerTime >= 0.0f) && (EffectiveCooldown > 0.0f) && ((Now - LastFastTravelServerTime) < EffectiveCooldown);
	if (bCooldownActive)
	{
		SendFastTravelResult(false, DestinationPOI, TargetLocationToUse, StableIdToUse, TagToUse);
		return false;
	}

	// 2. 校验传送权限与迷雾探索状态
	UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>();
	const UGWM_MapDataAsset* DataAsset = Subsystem ? Subsystem->GetMapDataAsset() : nullptr;
	const bool bAllowUndiscovered = ActiveConfig.bAllowFastTravelToUndiscoveredOverride || (DataAsset ? DataAsset->bAllowFastTravelToUndiscovered : false);

	if (DestinationPOI)
	{
		if (!DestinationPOI->bCanFastTravel || !CanFastTravel(DestinationPOI, TargetLocationToUse))
		{
			SendFastTravelResult(false, DestinationPOI, TargetLocationToUse, StableIdToUse, TagToUse);
			return false;
		}

		if (!bAllowUndiscovered && !DestinationPOI->bShowWhenUnrevealed && DestinationPOI->RegionTag.IsValid())
		{
			if (!HasUnlockedRegion(DestinationPOI->RegionTag))
			{
				SendFastTravelResult(false, DestinationPOI, TargetLocationToUse, StableIdToUse, TagToUse);
				return false;
			}
		}
	}
	else if (OptionalBakedEntry)
	{
		if (!OptionalBakedEntry->bCanFastTravel || !CanFastTravel(nullptr, TargetLocationToUse))
		{
			SendFastTravelResult(false, nullptr, TargetLocationToUse, StableIdToUse, TagToUse);
			return false;
		}

		if (!bAllowUndiscovered && !OptionalBakedEntry->bShowWhenUnrevealed && OptionalBakedEntry->RegionTag.IsValid())
		{
			if (!HasUnlockedRegion(OptionalBakedEntry->RegionTag))
			{
				SendFastTravelResult(false, nullptr, TargetLocationToUse, StableIdToUse, TagToUse);
				return false;
			}
		}
	}
	else
	{
		SendFastTravelResult(false, nullptr, FallbackLocation);
		return false;
	}

	// 3. Pawn 与落点解析
	APawn* TrackedPawn = ResolveTrackedPawn();
	AActor* POIActor = DestinationPOI ? DestinationPOI->GetOwner() : nullptr;
	if (!TrackedPawn)
	{
		SendFastTravelResult(false, DestinationPOI, TargetLocationToUse, StableIdToUse, TagToUse);
		return false;
	}

	FVector ArrivalLocation = FVector::ZeroVector;
	if (!ResolveFastTravelArrivalLocation(DestinationPOI, TargetLocationToUse, ArrivalLocation))
	{
		SendFastTravelResult(false, DestinationPOI, TargetLocationToUse, StableIdToUse, TagToUse);
		return false;
	}

	// 4. 先完整解除上次可能挂起的地面保护移动冻结，杜绝二次传送/失败路径永久卡死 MOVE_None
	EndLatentGroundHold(Cast<ACharacter>(TrackedPawn));

	// 在 TeleportTo 之前预先快照有效移动模式：UE 5.9 TeleportTo -> CMC::OnTeleported() 在无地面虚空会立刻切为 MOVE_Falling
	EMovementMode PreTeleportMovementMode = MOVE_Walking;
	if (ACharacter* PreChar = Cast<ACharacter>(TrackedPawn))
	{
		if (const UCharacterMovementComponent* PreCMC = PreChar->GetCharacterMovement())
		{
			PreTeleportMovementMode = (PreCMC->MovementMode != MOVE_None && PreCMC->MovementMode != MOVE_Falling)
				? PreCMC->MovementMode.GetValue()
				: PreCMC->DefaultLandMovementMode.GetValue();
		}
	}

	if (UMovementComponent* MoveComp = TrackedPawn->GetMovementComponent())
	{
		MoveComp->StopMovementImmediately();
	}

	// World Partition / 地形碰撞保护：向下做胶囊体扫描与探测真实地面，防止落入未加载虚空或穿透房顶
	FHitResult GroundHit;
	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(GWM_FastTravelGroundTrace), false, TrackedPawn);
	if (POIActor) TraceParams.AddIgnoredActor(POIActor);

	float CapsuleHalfHeight = 88.0f;
	float CapsuleRadius = 34.0f;
	if (const ACharacter* Char = Cast<ACharacter>(TrackedPawn))
	{
		if (const UCapsuleComponent* Capsule = Char->GetCapsuleComponent())
		{
			CapsuleHalfHeight = Capsule->GetScaledCapsuleHalfHeight();
			CapsuleRadius = Capsule->GetScaledCapsuleRadius();
		}
	}
	else if (const UCapsuleComponent* Capsule = TrackedPawn->FindComponentByClass<UCapsuleComponent>())
	{
		CapsuleHalfHeight = Capsule->GetScaledCapsuleHalfHeight();
		CapsuleRadius = Capsule->GetScaledCapsuleRadius();
	}

	// 优先从落点自身向上半高处向下扫描，避免从过高处发射击中屋顶/树冠，限制向下 800cm 避免高空未加载平台误命中底层地面
	const FVector SweepStart = ArrivalLocation + FVector(0.0f, 0.0f, CapsuleHalfHeight);
	const FVector SweepEnd = ArrivalLocation - FVector(0.0f, 0.0f, 800.0f);
	const FCollisionShape CapsuleShape = FCollisionShape::MakeCapsule(CapsuleRadius, CapsuleHalfHeight);
	const bool bGroundSweepEnabled = bEnableFastTravelGroundSweep && ActiveConfig.bEnableFastTravelGroundSweep;
	bool bGroundDetected = false;
	if (bGroundSweepEnabled)
	{
		bGroundDetected = World->SweepSingleByChannel(GroundHit, SweepStart, SweepEnd, FQuat::Identity, ECC_WorldStatic, CapsuleShape, TraceParams);

		// 若未检测到地面或起点即发生穿透，再尝试回退
		if (!bGroundDetected || GroundHit.bStartPenetrating)
		{
			const FVector FallbackStart = ArrivalLocation + FVector(0.0f, 0.0f, 150.0f);
			const FVector FallbackEnd = ArrivalLocation - FVector(0.0f, 0.0f, 800.0f);
			bGroundDetected = World->LineTraceSingleByChannel(GroundHit, FallbackStart, FallbackEnd, ECC_WorldStatic, TraceParams);
		}

		if (bGroundDetected && !GroundHit.bStartPenetrating)
		{
			ArrivalLocation.Z = GroundHit.ImpactPoint.Z + CapsuleHalfHeight + 2.0f;
		}
	}

	const FRotator TargetRotation(0.0f, POIActor ? POIActor->GetActorRotation().Yaw : TrackedPawn->GetActorRotation().Yaw, 0.0f);
	// 确保在调整高度后胶囊体不嵌入斜坡或墙壁
	World->FindTeleportSpot(TrackedPawn, ArrivalLocation, TargetRotation);

	const bool bTeleported = TrackedPawn->TeleportTo(ArrivalLocation, TargetRotation, false, false);
	if (!bTeleported)
	{
		SendFastTravelResult(false, DestinationPOI, TargetLocationToUse, StableIdToUse, TagToUse);
		return false;
	}

	if (AController* PawnController = TrackedPawn->GetController())
	{
		PawnController->SetControlRotation(TargetRotation);
		// 多人模式下 ControlRotation 由客户端主导，需调用 ClientSetRotation 保证远端客户端同步转向
		if (APlayerController* PC = Cast<APlayerController>(PawnController))
		{
			PC->ClientSetRotation(TargetRotation);
		}
	}

	// 若已探测到真实地面并完成贴地传送，确保移动模式落回地面行走态而非残留 MOVE_None / MOVE_Falling
	if (bGroundDetected)
	{
		if (ACharacter* GroundedChar = Cast<ACharacter>(TrackedPawn))
		{
			if (UCharacterMovementComponent* GroundedCMC = GroundedChar->GetCharacterMovement())
			{
				if (GroundedCMC->MovementMode == MOVE_None || GroundedCMC->MovementMode == MOVE_Falling)
				{
					GroundedCMC->SetMovementMode(PreTeleportMovementMode);
				}
			}
		}
	}
	// 仅在启用地面扫描且落点未检测到地面时，挂起移动与重力等待 World Partition 流式地面加载就绪
	else if (bGroundSweepEnabled && bHoldPlayerUntilGroundValid && ActiveConfig.bEnableFastTravelLatentGroundHold)
	{
		if (ACharacter* Char = Cast<ACharacter>(TrackedPawn))
		{
			if (UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
			{
				PreHoldMovementMode = PreTeleportMovementMode;
				bIsHoldingForLatentGround = true;
				LatentHoldCharacter = Char;
				CMC->SetMovementMode(MOVE_None);

				TWeakObjectPtr<UGWM_MapPlayerProxyComponent> WeakThis = this;
				TWeakObjectPtr<ACharacter> WeakChar = Char;
				TWeakObjectPtr<UWorld> WeakWorld = World;
				TWeakObjectPtr<AActor> WeakPOIActor = POIActor;
				const FVector PendingArrival = ArrivalLocation;

				auto AttemptGroundSnap = [WeakThis, WeakChar, WeakWorld, WeakPOIActor, PendingArrival]()
				{
					UWorld* CurrentWorld = WeakWorld.Get();
					if (!CurrentWorld) return;

					UGWM_MapPlayerProxyComponent* Proxy = WeakThis.Get();
					ACharacter* TargetChar = WeakChar.Get();
					if (!Proxy || !IsValid(TargetChar))
					{
						if (Proxy)
						{
							Proxy->EndLatentGroundHold(nullptr);
						}
						return;
					}

					const FGWM_FeatureConfig& LiveConfig = UGWM_MapSettings::GetActiveConfig();
					if (!Proxy->bEnableFastTravelGroundSweep || !LiveConfig.bEnableFastTravelGroundSweep ||
						!Proxy->bHoldPlayerUntilGroundValid || !LiveConfig.bEnableFastTravelLatentGroundHold)
					{
						Proxy->EndLatentGroundHold(TargetChar);
						return;
					}

					float CapHalfHeight = 88.0f;
					float CapRadius = 34.0f;
					if (const UCapsuleComponent* Cap = TargetChar->GetCapsuleComponent())
					{
						CapHalfHeight = Cap->GetScaledCapsuleHalfHeight();
						CapRadius = Cap->GetScaledCapsuleRadius();
					}

					FHitResult LatentHit;
					FCollisionQueryParams LatentParams(SCENE_QUERY_STAT(GWM_LatentFastTravelGroundTrace), false, TargetChar);
					if (AActor* IgnoredPOI = WeakPOIActor.Get()) LatentParams.AddIgnoredActor(IgnoredPOI);
					const FVector LatentStart = PendingArrival + FVector(0.0f, 0.0f, CapHalfHeight);
					const FVector LatentEnd = PendingArrival - FVector(0.0f, 0.0f, 800.0f);
					const FCollisionShape LatentCapShape = FCollisionShape::MakeCapsule(CapRadius, CapHalfHeight);
					bool bHitGround = CurrentWorld->SweepSingleByChannel(LatentHit, LatentStart, LatentEnd, FQuat::Identity, ECC_WorldStatic, LatentCapShape, LatentParams);
					if (!bHitGround || LatentHit.bStartPenetrating)
					{
						bHitGround = CurrentWorld->LineTraceSingleByChannel(LatentHit, PendingArrival + FVector(0.0f, 0.0f, 150.0f), PendingArrival - FVector(0.0f, 0.0f, 800.0f), ECC_WorldStatic, LatentParams);
					}

					if (bHitGround && !LatentHit.bStartPenetrating)
					{
						FVector GroundedLoc = FVector(PendingArrival.X, PendingArrival.Y, LatentHit.ImpactPoint.Z + CapHalfHeight + 2.0f);
						CurrentWorld->FindTeleportSpot(TargetChar, GroundedLoc, TargetChar->GetActorRotation());
						TargetChar->TeleportTo(GroundedLoc, TargetChar->GetActorRotation(), false, false);
						Proxy->TargetLocation = GroundedLoc;
						Proxy->RefreshCachedNormalizedLocation();
						Proxy->CurrentDisplayUV = Proxy->CachedNormalized2D;
						Proxy->bHasDisplayUV = true;
						Proxy->PositionUpdateAccumulator = 0.0f;

						Proxy->EndLatentGroundHold(TargetChar, /*bForceRestoreFromFalling*/ true);
						return;
					}

					Proxy->LatentFastTravelRetryCount++;
					// 重试最多 15 次 (每 0.3 秒一次，共计等待 4.5 秒关卡流式网格加载)
					if (Proxy->LatentFastTravelRetryCount >= 15)
					{
						Proxy->EndLatentGroundHold(TargetChar);
					}
				};

				World->GetTimerManager().SetTimer(LatentFastTravelTimerHandle, FTimerDelegate::CreateLambda(AttemptGroundSnap), 0.3f, true);
			}
		}
	}

	LastFastTravelServerTime = Now;
	bHasFastTraveled = true;
	TargetLocation = TrackedPawn->GetActorLocation();
	RefreshCachedNormalizedLocation();
	PositionUpdateAccumulator = 0.0f;
	bHasInitialPosition = true;

	SendFastTravelResult(true, DestinationPOI, ArrivalLocation, StableIdToUse, TagToUse);
	return true;
}

bool UGWM_MapPlayerProxyComponent::CanFastTravel_Implementation(const UGWM_MapPOIComponent* DestinationPOI, FVector_NetQuantize DestinationLocation)
{
	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableFastTravel) return false;

	// 默认实现：通用基础校验。
	// 1) 目标点不能 NaN。
	if (DestinationLocation.ContainsNaN()) return false;

	// 2) tracked Pawn 必须存在且未被销毁（载具/死亡场景请在子类覆盖时一并处理）。
	APawn* TrackedPawn = ResolveTrackedPawn();
	if (!IsValid(TrackedPawn)) return false;

	auto ResolveAllowUndiscovered = [this, &ActiveConfig]() -> bool
	{
		if (ActiveConfig.bAllowFastTravelToUndiscoveredOverride) return true;
		if (const UWorld* World = GetWorld())
		{
			if (const UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
			{
				if (const UGWM_MapDataAsset* DataAsset = Subsystem->GetMapDataAsset()) return DataAsset->bAllowFastTravelToUndiscovered;
			}
		}
		return false;
	};

	// 3) 运行时活跃 POI 校验
	if (DestinationPOI)
	{
		if (!DestinationPOI->bCanFastTravel) return false;

		const bool bAllowUndiscovered = ResolveAllowUndiscovered();
		if (!bAllowUndiscovered && !DestinationPOI->bShowWhenUnrevealed && DestinationPOI->RegionTag.IsValid())
		{
			if (!HasUnlockedRegion(DestinationPOI->RegionTag)) return false;
		}

		return true;
	}

	// 4) 当 DestinationPOI 为空时：优先使用上游已按 StablePOIId 精确解析的离线烘焙条目，避免空间二次反查跨目标绕过迷雾
	if (ActiveFastTravelBakedEntry)
	{
		if (!ActiveFastTravelBakedEntry->bCanFastTravel) return false;
		const bool bAllowUndiscovered = ResolveAllowUndiscovered();
		if (!bAllowUndiscovered && !ActiveFastTravelBakedEntry->bShowWhenUnrevealed && ActiveFastTravelBakedEntry->RegionTag.IsValid())
		{
			if (!HasUnlockedRegion(ActiveFastTravelBakedEntry->RegionTag)) return false;
		}
		return true;
	}

	// 兜底：外部直接调 CanFastTravel(nullptr, Location) 时按坐标范围查烘焙条目
	if (UWorld* World = GetWorld())
	{
		if (const UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			FGWM_BakedPOIEntry Entry;
			const float EffectiveValidationRadius = FastTravelValidationRadius * FMath::Max(0.1f, ActiveConfig.GlobalFastTravelValidationRadiusScale);
			if (Subsystem->FindBakedPOINearLocation(FVector(DestinationLocation), EffectiveValidationRadius, Entry))
			{
				const bool bAllowUndiscovered = ResolveAllowUndiscovered();
				if (!bAllowUndiscovered && !Entry.bShowWhenUnrevealed && Entry.RegionTag.IsValid() && !HasUnlockedRegion(Entry.RegionTag)) return false;
				return true;
			}
		}
	}

	return false;
}

bool UGWM_MapPlayerProxyComponent::ResolveFastTravelArrivalLocation_Implementation(const UGWM_MapPOIComponent* DestinationPOI, FVector_NetQuantize DestinationLocation, FVector& OutArrivalLocation) const
{
	OutArrivalLocation = FVector::ZeroVector;

	if (DestinationLocation.ContainsNaN() || !FMath::IsFinite(DestinationLocation.X) || !FMath::IsFinite(DestinationLocation.Y) || !FMath::IsFinite(DestinationLocation.Z)) return false;

	APawn* TrackedPawn = ResolveTrackedPawn();
	UWorld* World = GetWorld();
	if (!IsValid(TrackedPawn) || !World) return false;

	const AActor* POIActor = DestinationPOI ? DestinationPOI->GetOwner() : nullptr;

	// 优先级：POI 专属 TeleportOffset -> 烘焙 POI 专属 TeleportOffset -> DataAsset 全局 FastTravelSafetyOffset -> Proxy 默认偏移
	FVector EffectiveOffset = DestinationPOI ? DestinationPOI->TeleportOffset : FVector::ZeroVector;
	FVector TargetBaseLocation = IsValid(POIActor) ? POIActor->GetActorLocation() : FVector(DestinationLocation);

	if (!DestinationPOI)
	{
		if (ActiveFastTravelBakedEntry)
		{
			// 优先复用精确命中的烘焙条目坐标与偏移，消除量化误差与相邻 POI 误匹配
			TargetBaseLocation = ActiveFastTravelBakedEntry->WorldLocation;
			if (EffectiveOffset.IsNearlyZero())
			{
				EffectiveOffset = ActiveFastTravelBakedEntry->TeleportOffset;
			}
		}
		else if (EffectiveOffset.IsNearlyZero())
		{
			if (const UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
			{
				FGWM_BakedPOIEntry BakedEntry;
				const float EffectiveValidationRadius = FastTravelValidationRadius * FMath::Max(0.1f, UGWM_MapSettings::GetActiveConfig().GlobalFastTravelValidationRadiusScale);
				if (Subsystem->FindBakedPOINearLocation(FVector(DestinationLocation), EffectiveValidationRadius, BakedEntry))
				{
					EffectiveOffset = BakedEntry.TeleportOffset;
				}
			}
		}
	}
	if (EffectiveOffset.IsNearlyZero())
	{
		if (const UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			if (const UGWM_MapDataAsset* DataAsset = Subsystem->GetMapDataAsset())
			{
				EffectiveOffset = DataAsset->FastTravelSafetyOffset;
			}
		}
	}
	if (EffectiveOffset.IsNearlyZero())
	{
		EffectiveOffset = FastTravelArrivalOffset;
	}

	OutArrivalLocation = TargetBaseLocation + EffectiveOffset;
	if (OutArrivalLocation.ContainsNaN() || !FMath::IsFinite(OutArrivalLocation.X) || !FMath::IsFinite(OutArrivalLocation.Y) || !FMath::IsFinite(OutArrivalLocation.Z)) return false;

	const FRotator TargetRot(0.0f, IsValid(POIActor) ? POIActor->GetActorRotation().Yaw : TrackedPawn->GetActorRotation().Yaw, 0.0f);
	if (!World->FindTeleportSpot(TrackedPawn, OutArrivalLocation, TargetRot))
	{
		OutArrivalLocation = TargetBaseLocation + EffectiveOffset;
	}
	return true;
}

void UGWM_MapPlayerProxyComponent::Client_OnFastTravelResult_Implementation(bool bSuccess, FGameplayTag DestinationPOITag, FVector_NetQuantize DestinationLocation, FGuid DestinationStablePOIId)
{
	OnFastTravelResultDelegate.Broadcast(bSuccess, DestinationPOITag, DestinationLocation, DestinationStablePOIId);
	OnFastTravelResultNative.Broadcast(bSuccess, DestinationPOITag, DestinationLocation, DestinationStablePOIId);
}

FVector UGWM_MapPlayerProxyComponent::GetWorldLocation() const
{
	if (const UWorld* World = GetWorld())
	{
		if (const UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			if (MapSub->IsProxyLocalPlayer(this))
			{
				if (const APawn* LocalPawn = ResolveTrackedPawn()) return LocalPawn->GetActorLocation();
			}
		}
	}
	return TargetLocation;
}

APawn* UGWM_MapPlayerProxyComponent::ResolveTrackedPawn() const
{
	if (APlayerState* PS = Cast<APlayerState>(GetOwner())) return PS->GetPawn();
	if (AController* Ctrl = Cast<AController>(GetOwner())) return Ctrl->GetPawn();

	return Cast<APawn>(GetOwner());
}

void UGWM_MapPlayerProxyComponent::RefreshCachedNormalizedLocation()
{
	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			CachedNormalized2D = Subsystem->ConvertWorldToNormalized2D(TargetLocation);
		}
	}
}

void UGWM_MapPlayerProxyComponent::SyncUnlockedRegionsToLocalSubsystem(bool bBroadcastNewlyUnlocked)
{
	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			Subsystem->ReplaceUnlockedRegionsFromProxy(this, true, bBroadcastNewlyUnlocked);
		}
	}
}

void UGWM_MapPlayerProxyComponent::ReplaceUnlockedRegionsInLocalSubsystem(bool bRequireLocalPlayer, bool bBroadcastNewlyUnlocked)
{
	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			Subsystem->ReplaceUnlockedRegionsFromProxy(this, bRequireLocalPlayer, bBroadcastNewlyUnlocked);
		}
	}
}

void UGWM_MapPlayerProxyComponent::MarkCustomMarkerCacheDirty()
{
	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			Subsystem->MarkCustomMarkerCacheDirty();
		}
	}
}

// ==================== 存档序列化 ====================

FGWM_PlayerMapSaveData UGWM_MapPlayerProxyComponent::CaptureMapSaveData() const
{
	FGWM_PlayerMapSaveData SaveData;
	SaveData.PlayerPersistentId = GetResolvedPlayerPersistentId();
	SaveData.UnlockedRegions = UnlockedRegions;

	SaveData.SavedPrimaryTargetId = ReplicatedPrimaryTargetId;
	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* MapSub = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			if (MapSub->IsProxyLocalPlayer(this))
			{
				if (UGWM_TrackingSubsystem* TrackingSub = World->GetSubsystem<UGWM_TrackingSubsystem>())
				{
					SaveData.SavedPrimaryTargetId = TrackingSub->GetPrimaryTargetId();
				}
			}
		}
	}

	SaveData.CustomMarkers.Reserve(CustomMarkers.Num());
	for (const FGWM_CustomMarker& Marker : CustomMarkers)
	{
		FGWM_CustomMarkerSaveData MarkerSave;
		MarkerSave.MarkerID = Marker.MarkerID;
		MarkerSave.Normalized2D = Marker.Normalized2D;
		MarkerSave.IconTag = Marker.IconTag;
		MarkerSave.OwnerPersistentId = Marker.OwnerPersistentId;
		SaveData.CustomMarkers.Add(MoveTemp(MarkerSave));
	}

	return SaveData;
}

bool UGWM_MapPlayerProxyComponent::ApplyMapSaveData(const FGWM_PlayerMapSaveData& SaveData)
{
	// 联机读档仅允许在服务端权威端或单机执行，禁止客户端非法篡改本地组件状态
	if (GetOwnerRole() != ROLE_Authority && GetNetMode() != NM_Standalone) return false;

	// 严禁将历史存档的 SaveData.PlayerPersistentId 盲目回写覆盖到实时 PersistentPlayerId，防止身份污染与后缀叠加

	// 清洗并去重已解锁区域（过滤无效 Tag）
	TArray<FGameplayTag> SanitizedRegions;
	SanitizedRegions.Reserve(SaveData.UnlockedRegions.Num());
	for (const FGameplayTag& Tag : SaveData.UnlockedRegions)
	{
		if (Tag.IsValid()) SanitizedRegions.AddUnique(Tag);
	}

	// 递增初始同步版本号并同步更新原子复制包，确保客户端识别为读档静默全量同步，不触发新解锁广播
	InitialSyncEpoch++;
	LastHandledSyncEpoch = InitialSyncEpoch;
	InitialSyncRegionCount = SanitizedRegions.Num();

	UnlockedRegions = MoveTemp(SanitizedRegions);

	ReplicatedUnlockedRegionsState.Regions = UnlockedRegions;
	ReplicatedUnlockedRegionsState.Epoch = InitialSyncEpoch;
	ReplicatedUnlockedRegionsState.bSilentSync = true;
	ReplicatedUnlockedRegionsState.SyncSerial++;
	LastHandledSyncSerial = ReplicatedUnlockedRegionsState.SyncSerial;

	// #6：把读档恢复的所有区域都标记为"已知"，避免读档时误广播 N 次发现事件。
	PreviouslyKnownRegions.Reset();
	for (const FGameplayTag& Tag : UnlockedRegions)
	{
		PreviouslyKnownRegions.Add(Tag);
	}
	bHasReceivedInitialUnlockedRegions = true;

	const FName CurrentResolvedId = GetResolvedPlayerPersistentId();
	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	const int32 EffectiveMaxMarkers = MaxCustomMarkersPerPlayer > 0
		? FMath::Max(1, FMath::RoundToInt(static_cast<float>(MaxCustomMarkersPerPlayer) * FMath::Max(0.1f, ActiveConfig.GlobalMaxCustomMarkersScale)))
		: 0;

	// 恢复并清洗自定义标记（校验 GUID、非 NaN 有效 UV、有效 IconTag、数量上限及去重）
	CustomMarkers.Reset(SaveData.CustomMarkers.Num());
	TSet<FGuid> SeenMarkerIds;
	for (const FGWM_CustomMarkerSaveData& MarkerSave : SaveData.CustomMarkers)
	{
		if (EffectiveMaxMarkers > 0 && CustomMarkers.Num() >= EffectiveMaxMarkers) break;
		if (!MarkerSave.MarkerID.IsValid() || SeenMarkerIds.Contains(MarkerSave.MarkerID)) continue;
		if (!MarkerSave.IconTag.IsValid()) continue;
		if (!FMath::IsFinite(MarkerSave.Normalized2D.X) || !FMath::IsFinite(MarkerSave.Normalized2D.Y)) continue;
		if (MarkerSave.Normalized2D.X < 0.0f || MarkerSave.Normalized2D.X > 1.0f || MarkerSave.Normalized2D.Y < 0.0f || MarkerSave.Normalized2D.Y > 1.0f) continue;

		FGWM_CustomMarker Marker;
		Marker.MarkerID = MarkerSave.MarkerID;
		Marker.Normalized2D = MarkerSave.Normalized2D;
		Marker.IconTag = MarkerSave.IconTag;
		Marker.OwnerPersistentId = MarkerSave.OwnerPersistentId;
		// 若存档中标记原归属为空或属于单机回退前的旧存档 ID，则重新绑定至当前解析出的稳定 ID，保证玩家可管理自有标记
		const bool bMatchesLegacySaveOwner = !SaveData.PlayerPersistentId.IsNone() && (Marker.OwnerPersistentId == SaveData.PlayerPersistentId);
		if ((Marker.OwnerPersistentId.IsNone() || bMatchesLegacySaveOwner) && !CurrentResolvedId.IsNone())
		{
			Marker.OwnerPersistentId = CurrentResolvedId;
		}
		SeenMarkerIds.Add(Marker.MarkerID);
		CustomMarkers.Add(MoveTemp(Marker));
	}

	// 同步到本地子系统（静默同步读档数据，不广播解锁动画）
	ReplaceUnlockedRegionsInLocalSubsystem(/*bRequireLocalPlayer*/ true, /*bBroadcastNewlyUnlocked*/ false);
	MarkCustomMarkerCacheDirty();

	ReplicatedPrimaryTargetId = SaveData.SavedPrimaryTargetId;
	OnRep_PrimaryTargetId();

	return true;
}

FName UGWM_MapPlayerProxyComponent::GetResolvedPlayerPersistentId() const
{
	// 严格按跨会话稳定优先级推导：显式 PersistentPlayerId > UniqueNetId > PlayerName（彻底移除联机瞬态 _P%d 后缀）
	if (!PersistentPlayerId.IsNone()) return PersistentPlayerId;

	const UWorld* World = GetWorld();
	const bool bIsMultiplayer = World && (World->GetNetMode() != NM_Standalone);

	APlayerState* PS = Cast<APlayerState>(GetOwner());
	if (!PS)
	{
		if (const APawn* PawnOwner = Cast<APawn>(GetOwner())) PS = PawnOwner->GetPlayerState();
		else if (const AController* CtrlOwner = Cast<AController>(GetOwner())) PS = CtrlOwner->PlayerState;
	}

	if (PS)
	{
		const FUniqueNetIdRepl UniqueId = PS->GetUniqueId();
		if (UniqueId.IsValid()) return FName(*UniqueId.ToString());

		const FString PlayerName = PS->GetPlayerName();
		if (!PlayerName.IsEmpty() && !PlayerName.Equals(TEXT("Player"), ESearchCase::IgnoreCase)) return FName(*PlayerName);

		const int32 PlayerId = PS->GetPlayerId();
		if (bIsMultiplayer || PlayerId > 0) return FName(*FString::Printf(TEXT("PlayerId_%d"), PlayerId));

		if (!PlayerName.IsEmpty()) return FName(*PlayerName);
	}
	else if (const APawn* PawnOwner = Cast<APawn>(GetOwner()))
	{
		return FName(*FString::Printf(TEXT("Pawn_%s"), *PawnOwner->GetName()));
	}
	else if (const AController* CtrlOwner = Cast<AController>(GetOwner()))
	{
		return FName(*FString::Printf(TEXT("Controller_%s"), *CtrlOwner->GetName()));
	}

	return NAME_None;
}

bool UGWM_MapPlayerProxyComponent::HasExplicitPersistentId() const
{
	return !PersistentPlayerId.IsNone();
}
