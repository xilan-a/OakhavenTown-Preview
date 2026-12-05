// Copyright @Cooker Dev

#include "Actors/MGC_PlayerStateBase.h"

#include "Net/UnrealNetwork.h"

AMGC_PlayerStateBase::AMGC_PlayerStateBase()
{
	PrimaryActorTick.bCanEverTick = false;
}

void AMGC_PlayerStateBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AMGC_PlayerStateBase, SeatIndex, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_PlayerStateBase, bReady, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_PlayerStateBase, TeamId, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_PlayerStateBase, bDisconnected, COND_None);
}
