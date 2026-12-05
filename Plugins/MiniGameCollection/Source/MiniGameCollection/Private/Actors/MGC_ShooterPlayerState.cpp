// Copyright @Cooker Dev

#include "Actors/MGC_ShooterPlayerState.h"

#include "Net/UnrealNetwork.h"

void AMGC_ShooterPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AMGC_ShooterPlayerState, Health);
	DOREPLIFETIME(AMGC_ShooterPlayerState, bAlive);
	DOREPLIFETIME(AMGC_ShooterPlayerState, Kills);
	DOREPLIFETIME(AMGC_ShooterPlayerState, Deaths);
	DOREPLIFETIME(AMGC_ShooterPlayerState, CurrentWeaponId);
	DOREPLIFETIME(AMGC_ShooterPlayerState, bAds);
	// 弹量与换弹态是私有情报：仅同步给 Owner
	DOREPLIFETIME_CONDITION(AMGC_ShooterPlayerState, MagAmmo, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AMGC_ShooterPlayerState, ReserveAmmo, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AMGC_ShooterPlayerState, bReloading, COND_OwnerOnly);
}

void AMGC_ShooterPlayerState::ServerSetCombatState(float InHealth, bool bInAlive)
{
	Health = InHealth;
	bAlive = bInAlive;
}
