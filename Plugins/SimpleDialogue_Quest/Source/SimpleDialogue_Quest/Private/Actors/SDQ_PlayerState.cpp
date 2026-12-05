// Copyright @Xilan

#include "Actors/SDQ_PlayerState.h"
#include "Components/SDQ_PlayerQuestComponent.h"

ASDQ_PlayerState::ASDQ_PlayerState()
{
	PlayerQuestComponent = CreateDefaultSubobject<USDQ_PlayerQuestComponent>(TEXT("PlayerQuestComponent"));
}

void ASDQ_PlayerState::CopyProperties(APlayerState* PlayerState)
{
	Super::CopyProperties(PlayerState);

	ASDQ_PlayerState* TargetPlayerState = Cast<ASDQ_PlayerState>(PlayerState);
	if (!IsValid(TargetPlayerState) || !IsValid(PlayerQuestComponent) || !IsValid(TargetPlayerState->PlayerQuestComponent)) return;

	TargetPlayerState->PlayerQuestComponent->CopyPersistentStateFrom(PlayerQuestComponent);
}
