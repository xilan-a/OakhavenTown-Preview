// Copyright @Xilan

#include "Actors/SDQ_GameState.h"
#include "Components/SDQ_WorldQuestComponent.h"

ASDQ_GameState::ASDQ_GameState()
{
	WorldQuestComponent = CreateDefaultSubobject<USDQ_WorldQuestComponent>(TEXT("WorldQuestComponent"));
}
