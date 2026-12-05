// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "GameplayTagContainer.h"
#include "OC_CodexSaveGame.generated.h"

/**
 * Local save data object for OmniCodex.
 * Stores schema metadata and the player's personal unlocked facts.
 */
UCLASS()
class OMNICODEX_API UOC_CodexSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentSaveVersion = 1;

	/** Schema version for forward-compatible save migrations. */
	UPROPERTY(BlueprintReadWrite, SaveGame, Category = "OmniCodex|Save")
	int32 SaveVersion = CurrentSaveVersion;

	/** Optional stable player identifier associated with this save slot. */
	UPROPERTY(BlueprintReadWrite, SaveGame, Category = "OmniCodex|Save")
	FString OwnerPlayerId;

	UPROPERTY(BlueprintReadWrite, SaveGame, Category = "OmniCodex|Save", meta = (Categories = "Codex"))
	FGameplayTagContainer UnlockedFactsContainer;
};
