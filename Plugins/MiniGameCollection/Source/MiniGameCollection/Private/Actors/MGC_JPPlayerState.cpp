// Copyright @Cooker Dev

#include "Actors/MGC_JPPlayerState.h"

#include "Actors/MGC_JPTable.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

void AMGC_JPPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AMGC_JPPlayerState, HandIds, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AMGC_JPPlayerState, Jokers, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AMGC_JPPlayerState, ShopOffers, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AMGC_JPPlayerState, LastBreakdown, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AMGC_JPPlayerState, BreakdownVersion, COND_OwnerOnly);
}

void AMGC_JPPlayerState::SetHand(const TArray<int32>& InHandIds)
{
	HandIds = InHandIds;
	OnRep_Hand();
}

void AMGC_JPPlayerState::SetJokers(const TArray<FMGC_JokerDef>& InJokers)
{
	Jokers = InJokers;
	OnRep_Jokers();
}

void AMGC_JPPlayerState::SetShopOffers(const TArray<FMGC_JPShopItem>& InShopOffers)
{
	ShopOffers = InShopOffers;
	OnRep_Shop();
}

void AMGC_JPPlayerState::SetLastBreakdown(const FMGC_JPScoreBreakdown& InBreakdown)
{
	LastBreakdown = InBreakdown;
	++BreakdownVersion;
	// 不在此处本地调 OnRep：服务端（listen 本机）演出由 AMGC_JPTable::HandlePlay 在同步后直接驱动，
	// 客户端演出由 BreakdownVersion 复制到达时的 OnRep_ScoreBreakdown 驱动，双路径不会重复播
}

void AMGC_JPPlayerState::OnRep_Hand()
{
	OnHandUpdated.Broadcast();
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AMGC_JPTable> It(World); It; ++It)
		{
			It->RebuildVisuals();
		}
	}
}

void AMGC_JPPlayerState::OnRep_Jokers()
{
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AMGC_JPTable> It(World); It; ++It)
		{
			It->RebuildVisuals();
		}
	}
}

void AMGC_JPPlayerState::OnRep_Shop()
{
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AMGC_JPTable> It(World); It; ++It)
		{
			It->RebuildVisuals();
		}
	}
}

void AMGC_JPPlayerState::OnRep_ScoreBreakdown()
{
	UWorld* World = GetWorld();
	if (!World) return;

	// 首包（连接建立/中途加入的初始复制）只记录不补播：旧明细残演会误导当前局势
	if (!bHasSeenBreakdownVersion)
	{
		bHasSeenBreakdownVersion = true;
		return;
	}

	// 本机席位的新算分明细到达 → 牌桌置入待播演出（静默窗口内等待，否则立即播）
	for (TActorIterator<AMGC_JPTable> It(World); It; ++It)
	{
		It->SetPendingScorePresentation(LastBreakdown, BreakdownVersion, SeatIndex);
	}
}
