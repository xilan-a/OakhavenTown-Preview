// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "GameplayTagContainer.h"
#include "TimerManager.h"
#include "Types/OC_CodexFragments.h"
#include "OC_CodexSubsystem.generated.h"

class APlayerController;
class IAssetRegistry;
class UOC_CodexEntryData;
struct FAssetData;
struct FOC_FeatureConfig;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnOCCodexEntryStateChanged, FGameplayTag, UnlockedTag);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnOCCodexEntryStateUpdated, FGameplayTag, EntryTag, bool, bIsUnlocked);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnOCCodexStateReset);

/**
 * Global lifecycle controller for the Codex System.
 * Manages static entry indexing and the local presentation cache of unlocked facts (Gameplay Tags).
 */
UCLASS()
class OMNICODEX_API UOC_CodexSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	UOC_CodexSubsystem() : Super() {}

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/**
	 * Attempt to unlock a specific entry locally (blocked on NM_Client; use GrantEntryToPlayer in multiplayer).
	 * @param EntryTag The tag of the entry to unlock.
	 * @return True if successfully unlocked for the first time.
	 */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Runtime")
	bool UnlockEntryLocal(UPARAM(meta = (Categories = "Codex")) FGameplayTag EntryTag);

	/**
	 * Replace the local presentation cache with the replicated server-authoritative entries.
	 * Prunes any stale or locally polluted tags that are not in the authoritative list.
	 * @param ServerEntries The authoritative list of unlocked tags from the server.
	 * @param bExplicitSaveIntent If true, triggers save regardless of client net mode (unless suppressed).
	 * @param bSuppressDiskAutoSave If true, suppresses local disk auto-save (e.g. during host-managed save restore).
	 */
	void ReplaceUnlockedEntriesFromServer(
		const TArray<FGameplayTag>& ServerEntries,
		bool bExplicitSaveIntent = false,
		bool bSuppressDiskAutoSave = false);

	/**
	 * Server-authoritative helper to grant a codex entry to a player.
	 * Calls ServerUnlockEntry on the player's UOC_CodexNetworkComponent.
	 * @return True if the player's authoritative component holds the unlocked entry after the request.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OmniCodex|Runtime")
	bool GrantEntryToPlayer(APlayerController* PlayerController, UPARAM(meta = (Categories = "Codex")) FGameplayTag EntryTag);

	/**
	 * Check if a specific entry is unlocked in the local presentation cache.
	 * @param EntryTag The tag to check.
	 * @return True if unlocked and the codex system is enabled.
	 */
	UFUNCTION(BlueprintPure, Category = "OmniCodex|Runtime")
	bool IsEntryUnlocked(UPARAM(meta = (Categories = "Codex")) FGameplayTag EntryTag) const;

	/**
	 * Retrieve all codex data assets belonging to a specific category (deterministically sorted by EntryTag).
	 * @param CategoryTag The category tag to query.
	 * @return Array of codex entry data pointers.
	 */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Runtime")
	TArray<UOC_CodexEntryData*> QueryEntriesByCategory(UPARAM(meta = (Categories = "Codex")) FGameplayTag CategoryTag);

	/**
	 * Look up an already-loaded codex data asset by EntryTag without triggering a disk load.
	 */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Runtime")
	UOC_CodexEntryData* FindEntryDataByTag(UPARAM(meta = (Categories = "Codex")) FGameplayTag EntryTag) const;

	/**
	 * Look up a codex data asset by EntryTag, synchronously loading and caching it on demand if indexed by metadata.
	 */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Runtime")
	UOC_CodexEntryData* FindOrLoadEntryDataByTag(UPARAM(meta = (Categories = "Codex")) FGameplayTag EntryTag);

	/**
	 * Retrieve all codex EntryTags linked to the given ItemTag via RelatedItemTag (regardless of bUnlockOnFirstAcquisition).
	 */
	UFUNCTION(BlueprintPure, Category = "OmniCodex|Runtime")
	TArray<FGameplayTag> GetEntryTagsByRelatedItem(UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag) const;

	/** Item tags that have at least one entry configured for first acquisition. */
	UFUNCTION(BlueprintPure, Category = "OmniCodex|Runtime")
	TArray<FGameplayTag> GetFirstAcquisitionItemTags() const;

	/** Entry tags unlocked by the first acquisition of the exact Item tag. */
	UFUNCTION(BlueprintPure, Category = "OmniCodex|Runtime")
	TArray<FGameplayTag> GetFirstAcquisitionEntryTags(UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag) const;

	/** Releases strongly-held UOC_CodexEntryData references while retaining lightweight metadata indices. */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Runtime")
	void ReleaseLoadedEntryCache();

	/** Explicitly overrides the default save slot name for subsequent default save/load operations (empty resets to settings). */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Save")
	void SetActiveSaveSlotName(const FString& InSaveSlotName);

	/** Load codex data from local disk. Empty SaveSlotName resolves the configured DefaultSaveSlotName dynamically. */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Save")
	void LoadCodexFromDisk(const FString& SaveSlotName = TEXT(""));

	/** Save current codex state synchronously to local disk. Empty SaveSlotName resolves the configured DefaultSaveSlotName dynamically. */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Save")
	void SaveCodexToDisk(const FString& SaveSlotName = TEXT(""));

	/** Save current codex state asynchronously to local disk with coalesced in-flight protection. */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Save")
	void SaveCodexToDiskAsync(const FString& SaveSlotName = TEXT(""));

	/** Legacy delegate fired when an entry's unlocked state changes (retained for backward compatibility). */
	UPROPERTY(BlueprintAssignable, Category = "OmniCodex|Delegates")
	FOnOCCodexEntryStateChanged OnCodexEntryStateChanged;

	/** Granular delegate fired when an entry is unlocked (true) or pruned/locked (false). */
	UPROPERTY(BlueprintAssignable, Category = "OmniCodex|Delegates")
	FOnOCCodexEntryStateUpdated OnCodexEntryStateUpdated;

	/** Delegate fired when the full unlocked state is bulk-reloaded or reset (e.g. from disk). */
	UPROPERTY(BlueprintAssignable, Category = "OmniCodex|Delegates")
	FOnOCCodexStateReset OnCodexStateReset;

	UFUNCTION(BlueprintPure, Category = "OmniCodex|Runtime")
	const FGameplayTagContainer& GetUnlockedFactsContainer() const { return UnlockedFactsContainer; }

	bool IsRegisteredEntryTag(FGameplayTag EntryTag) const;

#if WITH_DEV_AUTOMATION_TESTS
	void AddTestEntry(FGameplayTag EntryTag, UOC_CodexEntryData* EntryData);
	void ResetForAutomationTest(bool bClearRegistryCache = false);
	void ClearUnlockedFactsForTest();
#endif

private:
	UPROPERTY(meta = (Categories = "Codex"))
	TMap<FGameplayTag, TObjectPtr<UOC_CodexEntryData>> EntryTagToDataMap;

	UPROPERTY(meta = (Categories = "Codex"))
	FGameplayTagContainer UnlockedFactsContainer;

	UPROPERTY()
	TArray<TObjectPtr<UOC_CodexEntryData>> RegistryDatabase;

	UPROPERTY(meta = (Categories = "Codex"))
	TMap<FGameplayTag, FOC_CodexEntryArray> CategoryDatabase;

	/** O(1) lookup mirrors avoiding O(N^2) AddUnique scans on cached data assets. */
	TSet<const UOC_CodexEntryData*> RegistryDatabaseLookup;
	TMap<FGameplayTag, TSet<const UOC_CodexEntryData*>> CategoryEntryLookup;

	/** Lightweight indices populated from Asset Registry metadata. */
	TMap<FGameplayTag, FSoftObjectPath> EntryTagToAssetPathMap;
	TMap<FSoftObjectPath, FGameplayTag> AssetPathToEntryTagMap;
	TMap<FGameplayTag, FOC_CodexEntryAssetPathArray> CategoryAssetPathDatabase;
	TMap<FGameplayTag, TSet<FSoftObjectPath>> CategoryAssetPathLookup;
	TMap<FGameplayTag, FGameplayTagContainer> FirstAcquisitionEntryTagsByItemTag;
	TMap<FGameplayTag, FGameplayTagContainer> RelatedItemToEntryTagsMap;

	IAssetRegistry* ResolveAssetRegistry() const;
	bool IsDedicatedServerContext() const;
	FString ResolveSaveSlotName(const FString& RequestedSlotName, const FOC_FeatureConfig& Config) const;
	void ScheduleAutoSave(const FOC_FeatureConfig& Config);
	void SaveCodexInternal(const FString& SaveSlotName, bool bSynchronous);
	void ApplyLoadedTagsFromDisk(const TArray<FGameplayTag>& RawTags);
	void CacheLoadedEntry(UOC_CodexEntryData* LoadedEntry, FGameplayTag FallbackCategoryTag, const FSoftObjectPath& AssetPath);

	/** Scans project for all UOC_CodexEntryData assets and indexes them. */
	void BuildStaticRegistryCache();
	void IndexEntryMetadata(
		FGameplayTag EntryTag,
		FGameplayTag CategoryTag,
		FGameplayTag RelatedItemTag,
		bool bUnlockOnFirstAcquisition,
		const FSoftObjectPath& AssetPath,
		UOC_CodexEntryData* LoadedEntry = nullptr);

	void HandleAssetRegistryGathersComplete();
	void HandleAssetAddedOrUpdated(const FAssetData& AssetData);
	void HandleAssetRemoved(const FAssetData& AssetData);
	void HandleAssetRenamed(const FAssetData& AssetData, const FString& OldObjectPath);
	static bool IsCodexEntryAssetData(const FAssetData& AssetData);

	FString ActiveSaveSlotOverride;
	bool bIsSaveDirty = false;
	bool bAsyncSaveInFlight = false;
	bool bPendingAsyncSaveRetry = false;
	FString PendingAsyncSaveSlotName;

	bool bRegistryReady = false;
	bool bPendingAutoLoadAfterRegistryReady = false;
	bool bHasPendingRawLoadedTags = false;
	TArray<FGameplayTag> PendingRawLoadedTags;

	FTimerHandle SaveTimerHandle;

	void OnSaveTimerTriggered();
};
