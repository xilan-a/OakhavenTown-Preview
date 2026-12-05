// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "SDQ_PlayerState.generated.h"

class USDQ_PlayerQuestComponent;

/**
 * Default SDQ PlayerState hosting the personal quest & narrative state component.
 * Preserves persistent personal narrative state across Seamless Travel via CopyProperties.
 */
UCLASS()
class SIMPLEDIALOGUE_QUEST_API ASDQ_PlayerState : public APlayerState
{
	GENERATED_BODY()

public:
	ASDQ_PlayerState();

	/** Component to manage personal quests for this player. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Narrative|Quest")
	TObjectPtr<USDQ_PlayerQuestComponent> PlayerQuestComponent;

protected:
	virtual void CopyProperties(APlayerState* PlayerState) override;
};
