// Copyright @Cooker Dev

#include "Actors/MGC_RoomState.h"

#include "Actors/MGC_GameStateBase.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

AMGC_RoomState::AMGC_RoomState()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;
	NetDormancy = DORM_Never;
}

void AMGC_RoomState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AMGC_RoomState, Phase, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_RoomState, MaxSeats, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_RoomState, MinPlayers, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_RoomState, Seats, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_RoomState, Spectators, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_RoomState, MatchResult, COND_None);
}

AMGC_RoomState* AMGC_RoomState::Get(const UObject* WorldContextObject)
{
	if (!GEngine) return nullptr;
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull);
	if (!World) return nullptr;

	if (const AMGC_GameStateBase* GameState = World->GetGameState<AMGC_GameStateBase>())
	{
		return GameState->Room;
	}
	return nullptr;
}

// ---------------- 房间生命周期 ----------------

void AMGC_RoomState::InitRoom(int32 InMaxSeats)
{
	if (!HasAuthority()) return;

	MaxSeats = FMath::Max(InMaxSeats, 1);
	Seats.Init(FMGC_PlayerSlot(), MaxSeats);
	Spectators.Reset();
	Phase = EMGC_RoomPhase::Lobby;
}

void AMGC_RoomState::SetPhase(EMGC_RoomPhase NewPhase)
{
	if (!HasAuthority() || Phase == NewPhase) return;

	const bool bLegalTransition =
		Phase != EMGC_RoomPhase::Closed &&
		(NewPhase == EMGC_RoomPhase::Closed || Phase != EMGC_RoomPhase::Finished);
	if (!bLegalTransition)
	{
		UE_LOG(LogTemp, Warning, TEXT("[MGC] SetPhase 非法迁移 %d → %d，已拒绝"),
			static_cast<int32>(Phase), static_cast<int32>(NewPhase));
		return;
	}

	Phase = NewPhase;
	BroadcastPhase();
}

bool AMGC_RoomState::SettleMatch(const FMGC_MatchResult& InResult)
{
	if (!HasAuthority()) return false;

	if (Phase != EMGC_RoomPhase::Starting && Phase != EMGC_RoomPhase::Playing)
	{
		UE_LOG(LogTemp, Warning, TEXT("[MGC] SettleMatch 在阶段 %d 下被拒绝（仅 Starting/Playing 可结算）"), static_cast<int32>(Phase));
		return false;
	}

	MatchResult = InResult;
	MatchResult.MatchId = NextMatchId++;

	SetPhase(EMGC_RoomPhase::Settling);
	OnMatchSettled.Broadcast(MatchResult);
	return true;
}

void AMGC_RoomState::CloseRoom()
{
	if (!HasAuthority()) return;
	SetPhase(EMGC_RoomPhase::Closed);
}

// ---------------- 席位 ----------------

bool AMGC_RoomState::AssignSeat(AMGC_PlayerStateBase* PlayerState)
{
	if (!HasAuthority() || !PlayerState) return false;
	if (IsSeated(PlayerState)) return true;

	const int32 SeatIndex = FindFreeSeat();
	if (SeatIndex == INDEX_NONE) return false;

	FMGC_PlayerSlot& Slot = Seats[SeatIndex];
	Slot.State = EMGC_PlayerSlotState::Occupied;
	Slot.Player = PlayerState;
	Spectators.Remove(PlayerState);

	PlayerState->SeatIndex = SeatIndex;
	PlayerState->bDisconnected = false;

	BroadcastSeats();
	return true;
}

bool AMGC_RoomState::TrySitAtSeat(AMGC_PlayerStateBase* PlayerState, int32 SeatIndex)
{
	if (!HasAuthority() || !PlayerState || !IsSeatFree(SeatIndex)) return false;

	for (int32 Index = 0; Index < Seats.Num(); ++Index)
	{
		if (Seats[Index].Player == PlayerState)
		{
			Seats[Index].State = EMGC_PlayerSlotState::Empty;
			Seats[Index].Player = nullptr;
		}
	}
	Spectators.Remove(PlayerState);

	FMGC_PlayerSlot& Slot = Seats[SeatIndex];
	Slot.State = EMGC_PlayerSlotState::Occupied;
	Slot.Player = PlayerState;

	PlayerState->SeatIndex = SeatIndex;
	PlayerState->bReady = false;
	PlayerState->bDisconnected = false;

	BroadcastSeats();
	return true;
}

void AMGC_RoomState::ClearSeatBinding(AMGC_PlayerStateBase* PlayerState)
{
	for (FMGC_PlayerSlot& Slot : Seats)
	{
		if (Slot.Player == PlayerState)
		{
			Slot.State = EMGC_PlayerSlotState::Empty;
			Slot.Player = nullptr;
		}
	}

	PlayerState->SeatIndex = INDEX_NONE;
	PlayerState->bReady = false;
}

void AMGC_RoomState::LeaveSeat(AMGC_PlayerStateBase* PlayerState)
{
	if (!HasAuthority() || !PlayerState) return;
	ClearSeatBinding(PlayerState);
	MakeSpectator(PlayerState);
}

void AMGC_RoomState::MakeSpectator(AMGC_PlayerStateBase* PlayerState)
{
	if (!HasAuthority() || !PlayerState) return;
	ClearSeatBinding(PlayerState);
	Spectators.AddUnique(PlayerState);
	BroadcastSeats();
}

void AMGC_RoomState::RemoveSpectator(AMGC_PlayerStateBase* PlayerState)
{
	if (!HasAuthority() || !PlayerState) return;
	Spectators.Remove(PlayerState);
	BroadcastSeats();
}

void AMGC_RoomState::MarkDisconnected(AMGC_PlayerStateBase* PlayerState)
{
	if (!HasAuthority() || !PlayerState) return;

	for (FMGC_PlayerSlot& Slot : Seats)
	{
		if (Slot.Player == PlayerState)
		{
			Slot.State = EMGC_PlayerSlotState::Disconnected;
			Slot.NetId = PlayerState->GetUniqueId();
			Slot.SavedScore = PlayerState->GetScore();
			Slot.SavedTeamId = PlayerState->TeamId;
			Slot.bSavedReady = PlayerState->bReady;
			break;
		}
	}

	PlayerState->bDisconnected = true;
	BroadcastSeats();
}

bool AMGC_RoomState::TryRestoreConnection(AMGC_PlayerStateBase* NewPlayerState)
{
	if (!HasAuthority() || !NewPlayerState) return false;
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnableReconnectRestore) return false;

	const FUniqueNetIdRepl& NetId = NewPlayerState->GetUniqueId();
	if (!NetId.IsValid()) return false;

	for (int32 Index = 0; Index < Seats.Num(); ++Index)
	{
		FMGC_PlayerSlot& Slot = Seats[Index];
		if (Slot.State != EMGC_PlayerSlotState::Disconnected || !Slot.NetId.IsValid() || !(Slot.NetId == NetId)) continue;

		Slot.Player = NewPlayerState;
		Slot.State = Slot.bSavedReady ? EMGC_PlayerSlotState::Ready : EMGC_PlayerSlotState::Occupied;

		NewPlayerState->SeatIndex = Index;
		NewPlayerState->bReady = Slot.bSavedReady;
		NewPlayerState->TeamId = Slot.SavedTeamId;
		NewPlayerState->bDisconnected = false;
		NewPlayerState->SetScore(Slot.SavedScore);

		BroadcastSeats();
		return true;
	}

	return false;
}

void AMGC_RoomState::RebindSeatToPlayerState(int32 SeatIndex, AMGC_PlayerStateBase* NewPS)
{
	if (!HasAuthority() || !NewPS || !Seats.IsValidIndex(SeatIndex)) return;

	FMGC_PlayerSlot& Slot = Seats[SeatIndex];
	Slot.Player = NewPS;
	NewPS->SeatIndex = SeatIndex;
	NewPS->SetScore(Slot.SavedScore);
	NewPS->TeamId = Slot.SavedTeamId;
	NewPS->bReady = Slot.bSavedReady;
	NewPS->bDisconnected = false;

	BroadcastSeats();
}

void AMGC_RoomState::ReleaseDisconnectedSeat(int32 SeatIndex)
{
	if (!HasAuthority() || !Seats.IsValidIndex(SeatIndex)) return;

	FMGC_PlayerSlot& Slot = Seats[SeatIndex];
	if (Slot.State != EMGC_PlayerSlotState::Disconnected) return;

	Slot.State = EMGC_PlayerSlotState::Empty;
	Slot.Player = nullptr;
	Slot.NetId = nullptr;
	Slot.SavedScore = 0.f;
	Slot.SavedTeamId = 0;
	Slot.bSavedReady = false;

	BroadcastSeats();
}

void AMGC_RoomState::SetReady(AMGC_PlayerStateBase* PlayerState, bool bInReady)
{
	if (!HasAuthority() || !PlayerState) return;

	for (FMGC_PlayerSlot& Slot : Seats)
	{
		if (Slot.Player == PlayerState && Slot.State != EMGC_PlayerSlotState::Disconnected)
		{
			Slot.State = bInReady ? EMGC_PlayerSlotState::Ready : EMGC_PlayerSlotState::Occupied;
			PlayerState->bReady = bInReady;
			BroadcastSeats();
			return;
		}
	}
}

// ---------------- 查询 ----------------

bool AMGC_RoomState::IsSeatFree(int32 SeatIndex) const
{
	return Seats.IsValidIndex(SeatIndex) && Seats[SeatIndex].State == EMGC_PlayerSlotState::Empty;
}

AMGC_PlayerStateBase* AMGC_RoomState::GetPlayerAtSeat(int32 SeatIndex) const
{
	return Seats.IsValidIndex(SeatIndex) && Seats[SeatIndex].State != EMGC_PlayerSlotState::Empty
		? Seats[SeatIndex].Player.Get()
		: nullptr;
}

bool AMGC_RoomState::IsSeated(AMGC_PlayerStateBase* PlayerState) const
{
	return PlayerState && PlayerState->IsSeated() &&
		Seats.IsValidIndex(PlayerState->SeatIndex) && Seats[PlayerState->SeatIndex].Player == PlayerState;
}

bool AMGC_RoomState::IsSpectator(AMGC_PlayerStateBase* PlayerState) const
{
	return PlayerState && Spectators.Contains(PlayerState);
}

int32 AMGC_RoomState::NumSeated() const
{
	int32 Count = 0;
	for (const FMGC_PlayerSlot& Slot : Seats)
	{
		if (Slot.State != EMGC_PlayerSlotState::Empty) ++Count;
	}
	return Count;
}

int32 AMGC_RoomState::NumActiveSeated() const
{
	int32 Count = 0;
	for (const FMGC_PlayerSlot& Slot : Seats)
	{
		if (Slot.State == EMGC_PlayerSlotState::Occupied || Slot.State == EMGC_PlayerSlotState::Ready) ++Count;
	}
	return Count;
}

int32 AMGC_RoomState::NumReady() const
{
	int32 Count = 0;
	for (const FMGC_PlayerSlot& Slot : Seats)
	{
		if (Slot.State == EMGC_PlayerSlotState::Ready) ++Count;
	}
	return Count;
}

int32 AMGC_RoomState::NumFreeSeats() const
{
	return Seats.Num() - NumSeated();
}

bool AMGC_RoomState::IsFull() const
{
	return NumFreeSeats() == 0;
}

int32 AMGC_RoomState::FindFreeSeat() const
{
	for (int32 Index = 0; Index < Seats.Num(); ++Index)
	{
		if (Seats[Index].State == EMGC_PlayerSlotState::Empty) return Index;
	}
	return INDEX_NONE;
}

// ---------------- 复制回调 ----------------

void AMGC_RoomState::OnRep_Phase()
{
	BroadcastPhase();
}

void AMGC_RoomState::OnRep_Seats()
{
	BroadcastSeats();
}

void AMGC_RoomState::OnRep_MatchResult()
{
	OnMatchSettled.Broadcast(MatchResult);
}

void AMGC_RoomState::BroadcastPhase()
{
	OnPhaseChanged.Broadcast(Phase);
}

void AMGC_RoomState::BroadcastSeats()
{
	OnSeatsUpdated.Broadcast();
}
