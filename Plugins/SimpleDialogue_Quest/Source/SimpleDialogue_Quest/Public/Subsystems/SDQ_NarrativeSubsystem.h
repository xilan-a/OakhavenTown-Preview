// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "SaveGame/SDQ_SaveGame.h"
#include "GameplayTagContainer.h"
#include "SDQ_NarrativeSubsystem.generated.h"

class AActor;
class APlayerController;
class USDQ_DialogueAsset;
class USDQ_DialogueComponent;
class USDQ_QuestAsset;
class USDQ_SaveGame;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSDQOnReachLocation, AActor*, Instigator, AActor*, Volume, FGameplayTag, LocationTag);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSDQOnInteractNPC, AActor*, Instigator, FGameplayTag, NPCTag);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSDQOnCollectItem, AActor*, Instigator, FGameplayTag, ItemTag, int32, Quantity);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FSDQOnNarrativeGameplayEvent, AActor*, Instigator, FGameplayTag, EventTag, FGameplayTag, TargetTag, int32, Count);

/**
 * GameInstance-scoped narrative event bus, persistence coordinator, and lightweight asset GUID cache.
 */
UCLASS()
class SIMPLEDIALOGUE_QUEST_API USDQ_NarrativeSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Fired when a player reaches a designated quest location volume. */
	UPROPERTY(BlueprintAssignable, Category = "Narrative|Events")
	FSDQOnReachLocation OnReachLocation;

	/** Fired when a player finishes interacting (or a specific dialogue node) with an NPC. */
	UPROPERTY(BlueprintAssignable, Category = "Narrative|Events")
	FSDQOnInteractNPC OnInteractNPC;

	/** Fired when a player collects an item (inventory system should broadcast this here). */
	UPROPERTY(BlueprintAssignable, Category = "Narrative|Events")
	FSDQOnCollectItem OnCollectItem;

	/** Fired for generic narrative gameplay events (e.g. killing monsters, crafting, activating levers). */
	UPROPERTY(BlueprintAssignable, Category = "Narrative|Events")
	FSDQOnNarrativeGameplayEvent OnNarrativeGameplayEvent;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Events")
	void BroadcastReachLocation(AActor* Instigator, AActor* Volume, UPARAM(meta = (Categories = "Quest.Location")) FGameplayTag LocationTag);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Events")
	void BroadcastInteractNPC(AActor* Instigator, UPARAM(meta = (Categories = "NPC")) FGameplayTag NPCTag);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Events")
	void BroadcastCollectItem(AActor* Instigator, UPARAM(meta = (Categories = "GameItems,Item,Quest")) FGameplayTag ItemTag, int32 Quantity);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Events")
	void BroadcastNarrativeEvent(
		AActor* Instigator,
		UPARAM(meta = (Categories = "Narrative,Quest")) FGameplayTag EventTag,
		UPARAM(meta = (Categories = "Narrative,Quest,NPC,GameItems,Item")) FGameplayTag TargetTag,
		int32 Count = 1);

	/** Queries cached played dialogue history for a given NPC tag across World Partition streams. */
	UFUNCTION(BlueprintCallable, Category = "Narrative|Dialogue")
	bool GetCachedNPCDialogueState(UPARAM(meta = (Categories = "NPC")) FGameplayTag InNPCTag, TSet<FGuid>& OutPlayedDialogueGuids) const;

	/** Records or updates cached played dialogue history for a given NPC tag. */
	UFUNCTION(BlueprintCallable, Category = "Narrative|Dialogue")
	void RecordNPCDialogueState(UPARAM(meta = (Categories = "NPC")) FGameplayTag InNPCTag, const TSet<FGuid>& InPlayedDialogueGuids);

	/**
	 * Gathers all current narrative state (relationships, world quests, player quests)
	 * and stores it into the provided SaveObject.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Save")
	void SaveNarrativeState(USDQ_SaveGame* SaveObject, APlayerController* LocalPlayerPC);

	/** True only for the current non-migrating SDQ save format. */
	UFUNCTION(BlueprintPure, Category = "Narrative|Save")
	bool IsSaveDataCompatible(const USDQ_SaveGame* SaveObject) const;

	/**
	 * Restores narrative state from the provided SaveObject on authority with transactional rollback on failure.
	 * Restores all connected players (including LocalPlayerPC if supplied).
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Save")
	bool LoadNarrativeState(const USDQ_SaveGame* SaveObject, APlayerController* LocalPlayerPC, bool bLoadWorldState = true);

	/**
	 * Restores a joining or reconnecting player's personal quests, relationships,
	 * tracked quest and played dialogues from the cached save state.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Save")
	bool RestorePlayerStateFromSavedData(APlayerController* PC);

	/** Clears cached cross-stream NPC states and offline player save caches (e.g. reset / new game). */
	UFUNCTION(BlueprintCallable, Category = "Narrative|Save")
	void ClearCachedNarrativeState();

	void RegisterDialogueComponent(USDQ_DialogueComponent* Comp);
	void UnregisterDialogueComponent(USDQ_DialogueComponent* Comp);

	/** Lightweight weak asset GUID cache to avoid hot-path TObjectIterator scans. */
	void RegisterQuestAssetGuid(USDQ_QuestAsset* Asset);
	USDQ_QuestAsset* FindCachedQuestAssetByGuid(const FGuid& QuestGuid) const;
	void RegisterDialogueAssetGuid(USDQ_DialogueAsset* Asset);
	USDQ_DialogueAsset* FindCachedDialogueAssetByGuid(const FGuid& DialogueGuid) const;

	UPROPERTY(Transient)
	TSet<TWeakObjectPtr<USDQ_DialogueComponent>> RegisteredDialogueComponents;

protected:
	UPROPERTY(Transient, meta = (Categories = "NPC"))
	TMap<FGameplayTag, FSDQ_DialogueSaveData> CachedNPCStates;

	UPROPERTY(Transient)
	TMap<FString, FSDQ_PlayerSaveData> CachedPlayerQuestData;

private:
	mutable TMap<FGuid, TWeakObjectPtr<USDQ_QuestAsset>> CachedQuestAssetsByGuid;
	mutable TMap<FGuid, TWeakObjectPtr<USDQ_DialogueAsset>> CachedDialogueAssetsByGuid;
	FDelegateHandle WorldCleanupDelegateHandle;

	void HandleWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);
};
