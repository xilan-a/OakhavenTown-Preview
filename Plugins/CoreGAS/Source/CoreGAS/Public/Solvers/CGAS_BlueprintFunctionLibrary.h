#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CGAS_BlueprintFunctionLibrary.generated.h"

class UCGAS_AbilitySystemComponent;
class UCGAS_CharacterClassInfo;

/**
 * Decoupled API toolkit for CoreGAS initialization and utilities
 */
UCLASS()
class COREGAS_API UCGAS_BlueprintFunctionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** 
	 * Initializes character attributes and grants default abilities from the CharacterClassInfo data asset.
	 * Can be called at any appropriate time (e.g. BeginPlay, PossessedBy) based on game type.
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Initialization")
	static void InitializeCharacterClassInfo(AActor* AvatarActor, UCGAS_AbilitySystemComponent* ASC, UCGAS_CharacterClassInfo* ClassInfo, int32 Level = 1);

	/**
	 * Generic death teardown for a GAS-owned actor. Does NOT destroy the avatar or trigger
	 * ragdoll — those are gameplay-level concerns. Performs pure GAS bookkeeping:
	 *   - Cancels all active abilities on the ASC
	 *   - Adds the replicated "State.Dead" loose tag (so every client observes death)
	 *   - Optionally clears granted abilities (useful when respawn will re-grant from ClassInfo)
	 *
	 * Authority only. Safe to call from BP; no-ops on clients.
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Lifecycle")
	static void HandleDeath(UCGAS_AbilitySystemComponent* ASC, bool bClearAbilities = false);

	/**
	 * Generic respawn preparation on a GAS actor. Performs pure GAS bookkeeping:
	 *   - Removes the "State.Dead" replicated loose tag
	 *   - Removes all active gameplay effects
	 *   - Re-applies the DefaultAttributes GE from ClassInfo (restoring Health/Stamina/etc.)
	 *   - Re-grants DefaultAbilities if bClearAbilities was used during death (optional)
	 *
	 * Authority only. The caller is responsible for repositioning the avatar, re-enabling
	 * collision/input, and reactivating any non-GAS visual state.
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Lifecycle")
	static void HandleRespawn(AActor* AvatarActor, UCGAS_AbilitySystemComponent* ASC, UCGAS_CharacterClassInfo* ClassInfo, int32 Level = 1, bool bRegrantAbilities = false);
};
