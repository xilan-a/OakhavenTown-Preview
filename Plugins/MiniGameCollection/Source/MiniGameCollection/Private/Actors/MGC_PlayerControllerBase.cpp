// Copyright @Cooker Dev

#include "Actors/MGC_PlayerControllerBase.h"

#include "Actors/MGC_FloatingTextActor.h"
#include "Actors/MGC_GameModeBase.h"
#include "Actors/MGC_GameStateBase.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "Actors/MGC_RoomState.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"

const FName AMGC_PlayerControllerBase::SpectatingStateName = FName(TEXT("Spectating"));

AMGC_PlayerControllerBase::AMGC_PlayerControllerBase()
{
	PrimaryActorTick.bCanEverTick = true;
}

AMGC_RoomState* AMGC_PlayerControllerBase::GetRoom() const
{
	const UWorld* World = GetWorld();
	if (!World) return nullptr;

	if (const AMGC_GameStateBase* GameState = World->GetGameState<AMGC_GameStateBase>())
	{
		return GameState->Room;
	}
	return nullptr;
}

// ---------------- 服务端 RPC ----------------

void AMGC_PlayerControllerBase::Server_RequestSeat_Implementation(int32 DesiredSeatIndex)
{
	AMGC_RoomState* Room = GetRoom();
	AMGC_PlayerStateBase* PS = Cast<AMGC_PlayerStateBase>(PlayerState);
	if (!Room || !PS || Room->Phase != EMGC_RoomPhase::Lobby)
	{
		Client_NotifyRejected(TEXT("CANNOT CHANGE SEAT NOW"));
		return;
	}

	if (Room->TrySitAtSeat(PS, DesiredSeatIndex))
	{
		Client_OnSeatAssigned(DesiredSeatIndex);
	}
	else
	{
		Client_NotifyRejected(TEXT("SEAT UNAVAILABLE"));
	}
}

bool AMGC_PlayerControllerBase::Server_RequestSeat_Validate(int32 DesiredSeatIndex)
{
	return true;
}

void AMGC_PlayerControllerBase::Server_SetReady_Implementation(bool bNewReady)
{
	AMGC_RoomState* Room = GetRoom();
	AMGC_PlayerStateBase* PS = Cast<AMGC_PlayerStateBase>(PlayerState);
	if (Room && PS && Room->Phase == EMGC_RoomPhase::Lobby)
	{
		Room->SetReady(PS, bNewReady);
	}
}

bool AMGC_PlayerControllerBase::Server_SetReady_Validate(bool bNewReady)
{
	return true;
}

void AMGC_PlayerControllerBase::Server_LeaveSeat_Implementation()
{
	AMGC_RoomState* Room = GetRoom();
	AMGC_PlayerStateBase* PS = Cast<AMGC_PlayerStateBase>(PlayerState);
	if (Room && PS && Room->Phase == EMGC_RoomPhase::Lobby && Room->IsSeated(PS))
	{
		Room->LeaveSeat(PS);
	}
}

bool AMGC_PlayerControllerBase::Server_LeaveSeat_Validate()
{
	return true;
}

void AMGC_PlayerControllerBase::Server_RequestStartMatch_Implementation()
{
	AMGC_GameModeBase* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AMGC_GameModeBase>() : nullptr;
	if (!GameMode) return;

	FString Error;
	if (GameMode->TryStartMatchFromLobby(Error))
	{
		GameMode->StartMatchFromLobby();
	}
	else
	{
		Client_NotifyRejected(Error);
	}
}

bool AMGC_PlayerControllerBase::Server_RequestStartMatch_Validate()
{
	return true;
}

void AMGC_PlayerControllerBase::Server_SpectateSeat_Implementation(int32 SeatIndex)
{
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnableSpectating)
	{
		Client_NotifyRejected(TEXT("SPECTATING DISABLED"));
		return;
	}

	AMGC_RoomState* Room = GetRoom();
	if (!Room) return;

	const AMGC_PlayerStateBase* MyPS = Cast<AMGC_PlayerStateBase>(PlayerState);
	if (!MyPS) return;
	if (MyPS->IsSeated() && GetPawn() && !GetPawn()->IsHidden() && Room->Phase == EMGC_RoomPhase::Playing)
	{
		Client_NotifyRejected(TEXT("CANNOT SPECTATE WHILE ALIVE"));
		return;
	}

	const AMGC_PlayerStateBase* TargetPS = Room->GetPlayerAtSeat(SeatIndex);
	APawn* TargetPawn = TargetPS ? TargetPS->GetPawn() : nullptr;
	if (TargetPawn && !TargetPawn->IsHidden())
	{
		LastSpectateSeatIndex = SeatIndex;
		SetViewTarget(TargetPawn);
		Client_SpectateTarget(TargetPawn);
	}
	else
	{
		Client_NotifyRejected(TEXT("NO TARGET TO SPECTATE"));
	}
}

bool AMGC_PlayerControllerBase::Server_SpectateSeat_Validate(int32 SeatIndex)
{
	return true;
}

void AMGC_PlayerControllerBase::Server_SpectateNext_Implementation(bool bNext)
{
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnableSpectating)
	{
		Client_NotifyRejected(TEXT("SPECTATING DISABLED"));
		return;
	}

	const AMGC_RoomState* Room = GetRoom();
	if (!Room) return;

	const AMGC_PlayerStateBase* MyPS = Cast<AMGC_PlayerStateBase>(PlayerState);
	if (!MyPS) return;
	if (MyPS->IsSeated() && GetPawn() && !GetPawn()->IsHidden() && Room->Phase == EMGC_RoomPhase::Playing)
	{
		Client_NotifyRejected(TEXT("CANNOT SPECTATE WHILE ALIVE"));
		return;
	}

	const int32 SeatIndex = FindNextSpectatableSeat(bNext);
	if (SeatIndex == INDEX_NONE)
	{
		Client_NotifyRejected(TEXT("NO TARGET TO SPECTATE"));
		return;
	}

	LastSpectateSeatIndex = SeatIndex;
	if (const AMGC_PlayerStateBase* TargetPS = Room->GetPlayerAtSeat(SeatIndex))
	{
		if (APawn* TargetPawn = TargetPS->GetPawn())
		{
			SetViewTarget(TargetPawn);
			Client_SpectateTarget(TargetPawn);
		}
	}
}

bool AMGC_PlayerControllerBase::Server_SpectateNext_Validate(bool bNext)
{
	return true;
}

int32 AMGC_PlayerControllerBase::FindNextSpectatableSeat(bool bNext) const
{
	const AMGC_RoomState* Room = GetRoom();
	if (!Room) return INDEX_NONE;

	const int32 Num = Room->Seats.Num();
	if (Num <= 0) return INDEX_NONE;
	const int32 StartIndex = LastSpectateSeatIndex != INDEX_NONE ? LastSpectateSeatIndex : (bNext ? Num - 1 : 0);

	for (int32 Step = 1; Step <= Num; ++Step)
	{
		const int32 Candidate = bNext
			? (StartIndex + Step) % Num
			: ((StartIndex - Step) % Num + Num) % Num;
		if (!Room->Seats.IsValidIndex(Candidate)) continue;

		const FMGC_PlayerSlot& Slot = Room->Seats[Candidate];
		if (Slot.State == EMGC_PlayerSlotState::Occupied || Slot.State == EMGC_PlayerSlotState::Ready)
		{
			const AMGC_PlayerStateBase* TargetPS = Slot.Player.Get();
			if (TargetPS && TargetPS != PlayerState && TargetPS->GetPawn() && !TargetPS->GetPawn()->IsHidden()) return Candidate;
		}
	}

	return INDEX_NONE;
}

// ---------------- 客户端 RPC ----------------

void AMGC_PlayerControllerBase::Client_NotifyRejected_Implementation(const FString& Reason)
{
	UE_LOG(LogTemp, Log, TEXT("[MGC] 请求被拒绝: %s"), *Reason);

	if (!IsLocalController() || Reason.IsEmpty()) return;

	UWorld* World = GetWorld();
	LastRejectReason = Reason;
	LastRejectWorldTime = World ? World->GetTimeSeconds() : 0.0;

	APawn* MyPawn = GetPawn();
	if (!MyPawn || !World) return;

	float HeadOffset = 40.f;
	if (const ACharacter* AsCharacter = Cast<ACharacter>(MyPawn))
	{
		if (const UCapsuleComponent* Capsule = AsCharacter->GetCapsuleComponent())
		{
			HeadOffset = Capsule->GetScaledCapsuleHalfHeight() + 20.f;
		}
	}

	AMGC_FloatingTextActor::SpawnFloatingText(
		World,
		MyPawn->GetActorLocation() + FVector(0.f, 0.f, HeadOffset),
		FText::FromString(Reason),
		FLinearColor(0.95f, 0.25f, 0.25f),
		1.2f, 60.f, 6.f);
}

void AMGC_PlayerControllerBase::Client_OnSeatAssigned_Implementation(int32 SeatIndex)
{
	UE_LOG(LogTemp, Log, TEXT("[MGC] 已入座 %d"), SeatIndex);
}

void AMGC_PlayerControllerBase::Client_OnReconnected_Implementation(int32 RestoredSeatIndex)
{
	UE_LOG(LogTemp, Log, TEXT("[MGC] 断线重连完成，座位 %d 已恢复"), RestoredSeatIndex);
}

void AMGC_PlayerControllerBase::Client_SpectateTarget_Implementation(AActor* NewViewTarget)
{
	if (NewViewTarget) SetViewTargetWithBlend(NewViewTarget, 0.5f);
}
