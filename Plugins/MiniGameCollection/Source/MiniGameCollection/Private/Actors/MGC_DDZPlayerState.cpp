// Copyright @Cooker Dev

#include "Actors/MGC_DDZPlayerState.h"

#include "Actors/MGC_DDZTable.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

void AMGC_DDZPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AMGC_DDZPlayerState, HandIds, COND_OwnerOnly);
}

void AMGC_DDZPlayerState::SetHand(const TArray<int32>& InHandIds)
{
	HandIds = InHandIds;
	// 重发/出牌后旧选中 id 可能与新牌重合，残留会令新手牌凭空保持抬起态（BUG-8）
	SelectedIds.Reset();
	OnRep_Hand();
}

void AMGC_DDZPlayerState::OnRep_Hand()
{
	// 复制路径同样重置（SetHand 内已调一次，此处覆盖纯客户端 OnRep 触发）
	SelectedIds.Reset();
	OnHandUpdated.Broadcast();
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<AMGC_DDZTable> It(World); It; ++It)
		{
			It->RebuildVisualsFromPlayerState();
		}
	}
}
