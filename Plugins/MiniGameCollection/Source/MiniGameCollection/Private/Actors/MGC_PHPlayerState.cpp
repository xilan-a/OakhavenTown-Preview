// Copyright @Cooker Dev

#include "Actors/MGC_PHPlayerState.h"

#include "Net/UnrealNetwork.h"

void AMGC_PHPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AMGC_PHPlayerState, Hp);
	DOREPLIFETIME(AMGC_PHPlayerState, MaxHp);
	DOREPLIFETIME(AMGC_PHPlayerState, bAlive);
}
