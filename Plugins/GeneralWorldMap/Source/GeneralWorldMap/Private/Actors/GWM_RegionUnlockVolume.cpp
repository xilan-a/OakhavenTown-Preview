// Copyright @Xilan

#include "Actors/GWM_RegionUnlockVolume.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Settings/GWM_MapSettings.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Components/ShapeComponent.h"

AGWM_RegionUnlockVolume::AGWM_RegionUnlockVolume()
{
	// 允许 Tick 和 overlap 检测
	PrimaryActorTick.bCanEverTick = false;

	if (UShapeComponent* CollisionComp = GetCollisionComponent())
	{
		CollisionComp->SetCollisionProfileName(TEXT("Trigger"));
		CollisionComp->SetGenerateOverlapEvents(true);
	}
	
	bGenerateOverlapEventsDuringLevelStreaming = true;
}

void AGWM_RegionUnlockVolume::BeginPlay()
{
	Super::BeginPlay();

	// 非权威端直接禁用碰撞，彻底节约客户端物理开销
	if (!HasAuthority() && GetNetMode() != NM_Standalone)
	{
		SetActorEnableCollision(false);
		return;
	}

	// 如果已经在别的存档中解锁了，关闭碰撞检测并订阅存档替换事件以动态恢复（仅限单机，多人模式下各玩家拥有独立探索进度）
	if (GetNetMode() == NM_Standalone && bDestroyOnUnlock && RegionToUnlock.IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
			{
				if (Subsystem->IsRegionUnlocked(RegionToUnlock)) SetActorEnableCollision(false);
				Subsystem->OnUnlockedRegionsReplaced.AddUniqueDynamic(this, &AGWM_RegionUnlockVolume::HandleUnlockedRegionsReplaced);
			}
		}
	}

	// 初始流式加载或出生在 Volume 内的 Pawn 重叠保底检测
	if (GetActorEnableCollision())
	{
		TArray<AActor*> OverlappingPawns;
		GetOverlappingActors(OverlappingPawns, APawn::StaticClass());
		for (AActor* PawnActor : OverlappingPawns)
		{
			NotifyActorBeginOverlap(PawnActor);
		}
	}
}

void AGWM_RegionUnlockVolume::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingPawnRetryTimerHandle);
		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			Subsystem->OnUnlockedRegionsReplaced.RemoveDynamic(this, &AGWM_RegionUnlockVolume::HandleUnlockedRegionsReplaced);
		}
	}
	PendingUnpossessedPawns.Empty();
	Super::EndPlay(EndPlayReason);
}

void AGWM_RegionUnlockVolume::HandleUnlockedRegionsReplaced()
{
	if (GetNetMode() != NM_Standalone || !bDestroyOnUnlock || !RegionToUnlock.IsValid()) return;

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			const bool bUnlocked = Subsystem->IsRegionUnlocked(RegionToUnlock);
			SetActorEnableCollision(!bUnlocked);
		}
	}
}

void AGWM_RegionUnlockVolume::TryUnlockForOverlappingPawn(APawn* OverlappingPawn)
{
	if (!IsValid(OverlappingPawn)) return;
	if (!GetActorEnableCollision()) return;
	if (!IsOverlappingActor(OverlappingPawn)) return;
	NotifyActorBeginOverlap(OverlappingPawn);
}

void AGWM_RegionUnlockVolume::NotifyRegionDiscovered(APawn* TriggeringPawn, UGWM_MapPlayerProxyComponent* PlayerProxy)
{
	OnRegionDiscovered();
	OnRegionDiscoveredWithInstigator(TriggeringPawn, PlayerProxy);
	OnRegionDiscoveredByPlayer.Broadcast(RegionToUnlock, TriggeringPawn, PlayerProxy);
}

void AGWM_RegionUnlockVolume::RetryPendingUnpossessedPawns()
{
	UWorld* World = GetWorld();
	if (!World || !GetActorEnableCollision())
	{
		PendingUnpossessedPawns.Empty();
		if (World) World->GetTimerManager().ClearTimer(PendingPawnRetryTimerHandle);
		return;
	}

	TArray<APawn*> ReadyPawns;
	for (auto It = PendingUnpossessedPawns.CreateIterator(); It; ++It)
	{
		APawn* Pawn = It.Key().Get();
		if (!IsValid(Pawn) || !IsOverlappingActor(Pawn))
		{
			It.RemoveCurrent();
			continue;
		}
		if (Pawn->IsPlayerControlled())
		{
			ReadyPawns.Add(Pawn);
			It.RemoveCurrent();
			continue;
		}
		if (--It.Value() <= 0)
		{
			It.RemoveCurrent();
		}
	}

	if (PendingUnpossessedPawns.IsEmpty())
	{
		World->GetTimerManager().ClearTimer(PendingPawnRetryTimerHandle);
	}

	for (APawn* ReadyPawn : ReadyPawns)
	{
		NotifyActorBeginOverlap(ReadyPawn);
	}
}

void AGWM_RegionUnlockVolume::NotifyActorBeginOverlap(AActor* OtherActor)
{
	Super::NotifyActorBeginOverlap(OtherActor);

	const FGWM_FeatureConfig& ActiveConfig = UGWM_MapSettings::GetActiveConfig();
	if (!ActiveConfig.bEnableFogOfWar || !ActiveConfig.bEnableRegionUnlockVolumes) return;
	if (!RegionToUnlock.IsValid()) return;
	if (!HasAuthority()) return;

	APawn* OverlappingPawn = Cast<APawn>(OtherActor);

	// 检查是否是玩家触发的：若 Pawn 出生在体积内但尚未 Possess，登记短时延迟复检，避免永久漏解锁
	if (bOnlyPlayerCanUnlock)
	{
		if (!OverlappingPawn) return;
		if (!OverlappingPawn->IsPlayerControlled())
		{
			if (!OverlappingPawn->GetController())
			{
				if (UWorld* World = GetWorld())
				{
					PendingUnpossessedPawns.Add(OverlappingPawn, 15);
					if (!PendingPawnRetryTimerHandle.IsValid())
					{
						World->GetTimerManager().SetTimer(
							PendingPawnRetryTimerHandle,
							this,
							&AGWM_RegionUnlockVolume::RetryPendingUnpossessedPawns,
							0.2f,
							true);
					}
				}
			}
			return;
		}
	}

	// 触发解锁逻辑
	UGWM_MapPlayerProxyComponent* PlayerProxy = nullptr;
	if (OverlappingPawn)
	{
		PlayerProxy = OverlappingPawn->FindComponentByClass<UGWM_MapPlayerProxyComponent>();
		if (!PlayerProxy)
		{
			if (APlayerState* PlayerState = OverlappingPawn->GetPlayerState()) PlayerProxy = PlayerState->FindComponentByClass<UGWM_MapPlayerProxyComponent>();
		}
		if (!PlayerProxy)
		{
			if (AController* Controller = OverlappingPawn->GetController()) PlayerProxy = Controller->FindComponentByClass<UGWM_MapPlayerProxyComponent>();
		}
	}

	if (PlayerProxy)
	{
		if (PlayerProxy->UnlockRegionForOwner(RegionToUnlock))
		{
			NotifyRegionDiscovered(OverlappingPawn, PlayerProxy);
			if (GetNetMode() == NM_Standalone && bDestroyOnUnlock) SetActorEnableCollision(false);
		}
		return;
	}

	if (GetNetMode() != NM_Standalone)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("AGWM_RegionUnlockVolume: no GWM_MapPlayerProxyComponent found for %s; region %s was not unlocked."),
			*GetNameSafe(OverlappingPawn),
			*RegionToUnlock.ToString());
		return;
	}

	if (UWorld* World = GetWorld())
	{
		if (UGWM_MapManagerSubsystem* Subsystem = World->GetSubsystem<UGWM_MapManagerSubsystem>())
		{
			// 如果还没解锁，则解锁
			if (!Subsystem->IsRegionUnlocked(RegionToUnlock))
			{
				Subsystem->UnlockRegion(RegionToUnlock);
				NotifyRegionDiscovered(OverlappingPawn, nullptr); // 通知蓝图层可以播放音效、UI 提示（如 "发现了黑松林"）
				
				if (GetNetMode() == NM_Standalone && bDestroyOnUnlock) SetActorEnableCollision(false);
			}
		}
	}
}
