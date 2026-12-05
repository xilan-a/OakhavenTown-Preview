// Copyright @Cooker Dev

#include "Actors/MGC_FloorGameState.h"

#include "Actors/MGC_FloorArena.h"
#include "Net/UnrealNetwork.h"

AMGC_FloorGameState::AMGC_FloorGameState()
{
	PrimaryActorTick.bCanEverTick = false;
}

void AMGC_FloorGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AMGC_FloorGameState, FloorArena, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_FloorGameState, TriggeredTiles, COND_None);
	DOREPLIFETIME_CONDITION_NOTIFY(AMGC_FloorGameState, FloorPhase, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(AMGC_FloorGameState, EliminatedSeats, COND_None, REPNOTIFY_Always);
}

// ---------------- 服务端写入 ----------------

void AMGC_FloorGameState::AddTriggeredTile(int32 TileId, float TriggerTime, float Delay)
{
	if (!HasAuthority()) return;

	FMGC_TileTriggerNet Trigger;
	Trigger.TileId = TileId;
	Trigger.TriggerTime = TriggerTime;
	Trigger.Delay = Delay;
	TriggeredTiles.Add(Trigger);
	OnNetTileTriggeredNative.Broadcast(Trigger);
}

void AMGC_FloorGameState::SetFloorPhase(EMGC_FloorPhase NewPhase)
{
	if (!HasAuthority() || FloorPhase == NewPhase) return;

	FloorPhase = NewPhase;
	OnFloorPhaseChanged.Broadcast(NewPhase);
}

void AMGC_FloorGameState::AddEliminatedSeat(int32 SeatIndex)
{
	if (!HasAuthority()) return;

	EliminatedSeats.Add(SeatIndex);
	// Bug#5：与客户端 OnRep 路径同构 —— 服务端本端立即广播
	OnEliminatedSeatsChanged.Broadcast(EliminatedSeats);
}

// ---------------- 复制回调 ----------------

void AMGC_FloorGameState::OnRep_TriggeredTiles()
{
	// 只广播新到的条目；重连全量重发时跳过已应用部分
	for (int32 Index = NetAppliedIndex; Index < TriggeredTiles.Num(); ++Index)
	{
		OnNetTileTriggeredNative.Broadcast(TriggeredTiles[Index]);
	}
	NetAppliedIndex = TriggeredTiles.Num();
}

void AMGC_FloorGameState::OnRep_FloorPhase()
{
	OnFloorPhaseChanged.Broadcast(FloorPhase);
}

void AMGC_FloorGameState::OnRep_EliminatedSeats()
{
	OnEliminatedSeatsChanged.Broadcast(EliminatedSeats);
}
