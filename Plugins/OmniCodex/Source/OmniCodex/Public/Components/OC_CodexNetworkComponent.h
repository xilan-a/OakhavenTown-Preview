// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "OC_CodexNetworkComponent.generated.h"

class AActor;
class UGameInstance;

/**
 * Component attached to PlayerController for OmniCodex server-authoritative networking.
 * Handles authoritative unlocks and replicates them via COND_OwnerOnly to the owning client's local Subsystem.
 */
UCLASS(ClassGroup = (OmniCodex), meta = (BlueprintSpawnableComponent))
class OMNICODEX_API UOC_CodexNetworkComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UOC_CodexNetworkComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/**
	 * Called by server gameplay logic to unlock an entry for this player.
	 * Validates authority, domain root, registry membership, and replicates to the owning client.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OmniCodex|Network")
	void ServerUnlockEntry(UPARAM(meta = (Categories = "Codex")) FGameplayTag EntryTag);

	/**
	 * Server-authoritative bulk restore for save-game systems.
	 * Sanitizes entries, updates replication state/version, and suppresses secondary plugin disk writes unless explicitly allowed.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OmniCodex|Network")
	void ServerRestoreUnlockedEntries(UPARAM(meta = (Categories = "Codex")) const TArray<FGameplayTag>& InEntries, bool bAllowDiskAutoSave = false);

	/**
	 * Server-authoritative generic notification when this player interacts with an Actor in the world.
	 * Queries IOC_CodexDisplayableInterface on the interacted actor and unlocks its EntryTag if found.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OmniCodex|Network")
	void NotifyActorInteracted(AActor* InteractedActor);

	/**
	 * Server-authoritative generic notification when an item is acquired by this player.
	 * Checks CodexSubsystem for any entries registered to auto-unlock on first acquisition for ItemTag.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "OmniCodex|Network")
	void NotifyItemAcquired(UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag, int32 NewCount = 1);

	/** Read-only accessor for the player's replicated authoritative unlocked entries. */
	UFUNCTION(BlueprintPure, Category = "OmniCodex|Network")
	const TArray<FGameplayTag>& GetUnlockedEntries() const { return UnlockedEntries; }

	/** O(1) check for whether this player's authoritative state includes the specified EntryTag. */
	UFUNCTION(BlueprintPure, Category = "OmniCodex|Network")
	bool HasUnlockedEntry(UPARAM(meta = (Categories = "Codex")) FGameplayTag EntryTag) const;

	/** Current replicated authority state revision (increments on every authoritative change or restore). */
	uint32 GetReplicatedStateVersion() const { return ReplicatedStateVersion; }

	/**
	 * Reentrant guard suspending first-acquisition auditing while authoritative inventory save data is being restored.
	 */
	void SetInventoryRestoreInProgress(bool bInProgress);
	bool IsInventoryRestoreInProgress() const { return InventoryRestoreDepth > 0; }

	/**
	 * Client-side helper to submit locally cached entries to the server once when bEnableClientInitialSync is enabled.
	 */
	UFUNCTION(BlueprintCallable, Category = "OmniCodex|Network")
	void RequestInitialSyncFromLocalSubsystem();

	/**
	 * Client reports initially unlocked local entries to server (validated against batch limit and server-authorized entries).
	 */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SyncInitialUnlockedEntries(const TArray<FGameplayTag>& ClientEntries);

	UFUNCTION()
	void OnRep_UnlockedEntries();

	UFUNCTION()
	void OnRep_ReplicatedStateVersion();

private:
	/** Replicated facts cache representing authoritative unlocked codex entries (COND_OwnerOnly). */
	UPROPERTY(ReplicatedUsing = OnRep_UnlockedEntries, BlueprintReadOnly, Category = "OmniCodex|Network", meta = (Categories = "Codex", AllowPrivateAccess = "true"))
	TArray<FGameplayTag> UnlockedEntries;

	/** Monotonic authority revision replicated to the owning client so even empty snapshots trigger local reconciliation. */
	UPROPERTY(ReplicatedUsing = OnRep_ReplicatedStateVersion)
	uint32 ReplicatedStateVersion = 0;

	/** Non-replicated O(1) lookup mirror synchronized with UnlockedEntries. */
	TSet<FGameplayTag> UnlockedEntryLookup;

	UGameInstance* ResolveGameInstance() const;
	void RebuildUnlockedEntryLookup();
	void SyncReplicatedStateToLocalSubsystem();

	int32 InventoryRestoreDepth = 0;
	bool bHasProcessedInitialSync = false;
};
