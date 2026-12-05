// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "OC_CodexDisplayableInterface.generated.h"

class UOC_CodexEntryData;

UINTERFACE(MinimalAPI, Blueprintable)
class UOC_CodexDisplayableInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * Hexagonal port interface for any entity (Actor, Item, NPC) that can be displayed in the OmniCodex.
 * Implemented in the host project or bridge layer to keep OmniCodex decoupled from feature plugins.
 */
class OMNICODEX_API IOC_CodexDisplayableInterface
{
	GENERATED_BODY()

public:
	/**
	 * Retrieves the static codex configuration data asset bound to this entity.
	 * Returning nullptr (including from Blueprint overrides) intentionally suppresses codex unlock/display.
	 * @return The Primary Data Asset representing the codex entry, or nullptr if suppressed/unlinked.
	 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "OmniCodex|Interface")
	const UOC_CodexEntryData* GetCodexEntryData() const;

	/**
	 * Determines if this entity is unlocked in the local player's presentation codex cache.
	 * Intended for local UI/cosmetic queries; server-authoritative multiplayer logic should query
	 * the specific player's UOC_CodexNetworkComponent::HasUnlockedEntry directly.
	 * @return True if the entry is unlocked in the local codex cache.
	 */
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "OmniCodex|Interface")
	bool IsEntryUnlocked() const;
};
