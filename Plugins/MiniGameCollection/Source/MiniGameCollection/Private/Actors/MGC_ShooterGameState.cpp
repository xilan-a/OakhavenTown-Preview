// Copyright @Cooker Dev

#include "Actors/MGC_ShooterGameState.h"

#include "Actors/MGC_FloatingTextActor.h"
#include "Actors/MGC_ShotImpactFlash.h"
#include "Actors/MGC_ShrinkRingVisual.h"
#include "Data/MGC_ShooterWeaponDef.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

AMGC_ShooterGameState::AMGC_ShooterGameState()
{
	PrimaryActorTick.bCanEverTick = true; // 本地表现驱动：惰性生成缩圈可视化（其余状态全部事件/OnRep 推导）
	ShrinkRingVisualClass = AMGC_ShrinkRingVisual::StaticClass();
}

void AMGC_ShooterGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AMGC_ShooterGameState, Config);
	DOREPLIFETIME(AMGC_ShooterGameState, WeaponCatalog);
	DOREPLIFETIME(AMGC_ShooterGameState, WeaponStatsCatalog);
	DOREPLIFETIME_CONDITION_NOTIFY(AMGC_ShooterGameState, Phase, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME(AMGC_ShooterGameState, PhaseStartTime);
	DOREPLIFETIME(AMGC_ShooterGameState, Round);
	DOREPLIFETIME(AMGC_ShooterGameState, Scores);
	DOREPLIFETIME(AMGC_ShooterGameState, LastRoundWinnerTeam);
	DOREPLIFETIME(AMGC_ShooterGameState, KillFeed);
	DOREPLIFETIME(AMGC_ShooterGameState, ShotFeed);
	DOREPLIFETIME(AMGC_ShooterGameState, TracerClass);
}

void AMGC_ShooterGameState::InitMatchConfig(const FMGC_ShooterConfig& InConfig, const TArray<UMGC_ShooterWeaponDef*>& InCatalog, const TArray<FMGC_ShooterWeaponStats>& InCatalogStats)
{
	Config = InConfig;
	WeaponCatalog = InCatalog;
	WeaponStatsCatalog = InCatalogStats;
}

void AMGC_ShooterGameState::SetShooterPhase(EMGC_ShooterPhase NewPhase, float PhaseStartMatchTime)
{
	if (Phase != NewPhase || FMath::Abs(PhaseStartTime - PhaseStartMatchTime) > KINDA_SMALL_NUMBER)
	{
		Phase = NewPhase;
		PhaseStartTime = PhaseStartMatchTime;
		OnRep_Phase();
	}
}

void AMGC_ShooterGameState::SetRoundNumber(int32 InRound)
{
	Round = InRound;
}

void AMGC_ShooterGameState::SetScores(const TArray<int32>& InScores)
{
	Scores = InScores;
}

void AMGC_ShooterGameState::AddKillFeed(const FMGC_ShooterKillFeedEntry& Entry)
{
	FMGC_ShooterKillFeedEntry Stamped = Entry;
	Stamped.FeedId = ++NextKillFeedId;
	KillFeed.Add(Stamped);
	while (KillFeed.Num() > KeepFeedCount)
	{
		KillFeed.RemoveAt(0);
	}
	OnRep_KillFeed();
}

void AMGC_ShooterGameState::AddShotEvent(const FMGC_ShooterShotNet& Shot)
{
	FMGC_ShooterShotNet Stamped = Shot;
	Stamped.FeedId = ++NextShotId;
	ShotFeed.Add(Stamped);
	while (ShotFeed.Num() > KeepFeedCount)
	{
		ShotFeed.RemoveAt(0);
	}
	OnRep_ShotFeed();
}

float AMGC_ShooterGameState::GetPhaseTime() const
{
	return FMath::Max(GetSyncedMatchTime() - PhaseStartTime, 0.f);
}

void AMGC_ShooterGameState::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	EnsureLocalRingVisual();
}

bool AMGC_ShooterGameState::FindWeaponStatsById(FName WeaponId, FMGC_ShooterWeaponStats& OutStats) const
{
	for (const FMGC_ShooterWeaponStats& Stats : WeaponStatsCatalog)
	{
		if (Stats.WeaponId == WeaponId)
		{
			OutStats = Stats;
			return true;
		}
	}
	return false;
}

void AMGC_ShooterGameState::OnRep_Phase()
{
	OnShooterPhaseChanged.Broadcast(Phase);
	QueueLocalPhaseBanner();
}

void AMGC_ShooterGameState::OnRep_KillFeed()
{
	// 按 FeedId 去重：滚动数组平移/重连全量重发都不会漏播或重播
	for (const FMGC_ShooterKillFeedEntry& Entry : KillFeed)
	{
		if (Entry.FeedId > LastAppliedKillFeedId)
		{
			OnKillFeedAdded.Broadcast(Entry);
			LastAppliedKillFeedId = Entry.FeedId;
		}
	}
}

void AMGC_ShooterGameState::OnRep_ShotFeed()
{
	for (const FMGC_ShooterShotNet& Shot : ShotFeed)
	{
		if (Shot.FeedId > LastAppliedShotId)
		{
			OnNetShotFired.Broadcast(Shot);
			LastAppliedShotId = Shot.FeedId;

			if (TracerClass && GetWorld())
			{
				FActorSpawnParameters SpawnParams;
				SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				GetWorld()->SpawnActor<AActor>(TracerClass, Shot.MuzzleLoc, Shot.AimDir.Rotation(), SpawnParams);
			}

			// 弹着点短促小球闪光（本地 spawn 0.1s 球体；未命中任何物体的弹道不带 ImpactLoc）
			if (!Shot.ImpactLoc.IsZero() && GetWorld() && GetNetMode() != NM_DedicatedServer)
			{
				AMGC_ShotImpactFlash::SpawnImpactFlash(GetWorld(), Shot.ImpactLoc);
			}
		}
	}
}

// ---------------- 本地表现（各端各自驱动；专用服务器跳过） ----------------

void AMGC_ShooterGameState::EnsureLocalRingVisual()
{
	if (GetNetMode() == NM_DedicatedServer || !ShrinkRingVisualClass || !GetWorld()) return;

	if (!LocalRingVisual.IsValid())
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.ObjectFlags |= RF_Transient; // 纯本地临时表现：不随关卡保存序列化
		LocalRingVisual = GetWorld()->SpawnActor<AMGC_ShrinkRingVisual>(ShrinkRingVisualClass, FVector::ZeroVector, FRotator::ZeroRotator, Params);
	}
}

void AMGC_ShooterGameState::QueueLocalPhaseBanner()
{
	if (GetNetMode() == NM_DedicatedServer) return;
	if (Phase != EMGC_ShooterPhase::Live && Phase != EMGC_ShooterPhase::RoundEnd) return;

	// 延迟一 tick 播放：Phase 与 Round/LastRoundWinnerTeam 在同一网络束下发，
	// OnRep_Phase 触发时同束后序属性可能尚未应用，下一 tick 全部就绪
	GetWorldTimerManager().SetTimerForNextTick(this, &AMGC_ShooterGameState::PlayLocalPhaseBanner);
}

void AMGC_ShooterGameState::PlayLocalPhaseBanner()
{
	const UWorld* World = GetWorld();
	if (!World) return;

	// 横幅锚点：本机玩家头顶（越肩相机永远在画面内）；观战/无 Pawn 无锚点跳过（击杀播报/KillFeed 已覆盖）
	const APlayerController* LocalPC = World->GetFirstPlayerController();
	const APawn* LocalPawn = LocalPC ? LocalPC->GetPawn() : nullptr;
	if (!LocalPawn) return;

	const FVector BannerLocation = LocalPawn->GetActorLocation() +
		FVector(0.f, 0.f, LocalPawn->GetSimpleCollisionHalfHeight() + 60.f);

	if (Phase == EMGC_ShooterPhase::Live)
	{
		AMGC_FloatingTextActor::SpawnFloatingText(
			GetWorld(),
			BannerLocation,
			FText::Format(NSLOCTEXT("MGC", "ShooterRoundFight", "ROUND {0} FIGHT!"), FText::AsNumber(Round)),
			FLinearColor(1.0f, 0.82f, 0.25f),
			1.8f,
			30.f,
			14.f);
	}
	else if (Phase == EMGC_ShooterPhase::RoundEnd)
	{
		const FText Message = LastRoundWinnerTeam >= 0
			? FText::Format(NSLOCTEXT("MGC", "ShooterRoundWin", "ROUND WIN: TEAM {0}"), FText::AsNumber(LastRoundWinnerTeam))
			: NSLOCTEXT("MGC", "ShooterRoundDraw", "ROUND DRAW");
		AMGC_FloatingTextActor::SpawnFloatingText(
			GetWorld(),
			BannerLocation,
			Message,
			FLinearColor(0.25f, 0.85f, 0.35f),
			2.f,
			24.f,
			14.f);
	}
}
