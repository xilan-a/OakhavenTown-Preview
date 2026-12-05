// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "SDQ_GameState.generated.h"

class USDQ_WorldQuestComponent;

/**
 * Default SDQ GameState hosting the replicated world quest component.
 */
UCLASS()
class SIMPLEDIALOGUE_QUEST_API ASDQ_GameState : public AGameStateBase
{
	GENERATED_BODY()

public:
	ASDQ_GameState();

	/** Component to manage global quests (replicated to all clients). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Narrative|Quest")
	TObjectPtr<USDQ_WorldQuestComponent> WorldQuestComponent;
};
