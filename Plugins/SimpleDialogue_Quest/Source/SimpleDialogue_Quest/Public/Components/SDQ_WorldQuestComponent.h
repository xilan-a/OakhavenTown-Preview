// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Types/SDQ_DynamicQuestTypes.h"
#include "Types/SDQ_QuestTypes.h"
#include "TimerManager.h"
#include "SDQ_WorldQuestComponent.generated.h"

class AActor;
class USDQ_QuestAsset;
class USDQ_QuestObjective;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSDQOnQuestUpdated, USDQ_QuestAsset*, QuestAsset);

/**
 * Replicated quest component for GameState. Manages global quests.
 */
UCLASS(ClassGroup=(Narrative), meta=(BlueprintSpawnableComponent))
class SIMPLEDIALOGUE_QUEST_API USDQ_WorldQuestComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USDQ_WorldQuestComponent();

	virtual void OnRegister() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Triggered when any quest state updates (e.g. stage changed, progress changed). Clients can use this to update UI. */
	UPROPERTY(BlueprintAssignable, Category = "Quest|Events")
	FSDQOnQuestUpdated OnQuestUpdated;

	/** Triggered on authority when a quest item reward cannot be delivered (e.g. inventory full or missing). */
	UPROPERTY(BlueprintAssignable, Category = "Quest|Events")
	FSDQOnQuestRewardDeliveryFailed OnQuestRewardDeliveryFailed;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

public:
	/** The fast array for replicating active global quests */
	UPROPERTY(Replicated)
	FSDQ_QuestStateArray ActiveQuests;

	/** Array of completed/failed global quests, replicated to clients */
	UPROPERTY(ReplicatedUsing = OnRep_CompletedQuests)
	TArray<FSDQ_CompletedQuest> CompletedQuests;

	UFUNCTION()
	void OnRep_CompletedQuests();

	/** Shared-world play-once memory, replicated to every relevant client. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_PlayedDialogueGuids, SaveGame, Category = "Dialogue|Memory")
	TArray<FGuid> PlayedDialogueGuids;

	UFUNCTION(BlueprintPure, Category = "Dialogue|Memory")
	bool HasPlayedDialogue(FGuid DialogueGuid) const;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Dialogue|Memory")
	bool MarkDialoguePlayed(FGuid DialogueGuid);

	const TArray<FGuid>& GetPlayedDialogueGuids() const { return PlayedDialogueGuids; }
	bool RestorePlayedDialogueGuids(const TArray<FGuid>& SavedDialogueGuids);

	UPROPERTY(BlueprintAssignable, Category = "Dialogue|Memory")
	FSDQOnDialogueMemoryChanged OnDialogueMemoryChanged;

	UFUNCTION()
	void OnRep_PlayedDialogueGuids();

	// ==== Narrative Blackboard (world-scope, server-authoritative, replicated to all) ====

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_NarrativeFlags, SaveGame, Category = "Narrative|Blackboard", meta = (Categories = "Narrative,Story,Blackboard,Flag"))
	FGameplayTagContainer NarrativeFlags;

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_NarrativeInts, SaveGame, Category = "Narrative|Blackboard")
	TArray<FSDQ_NarrativeIntEntry> NarrativeInts;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Blackboard")
	void SetNarrativeFlag(FGameplayTag FlagTag, bool bValue = true);

	UFUNCTION(BlueprintPure, Category = "Narrative|Blackboard")
	bool HasNarrativeFlag(FGameplayTag FlagTag) const;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Blackboard")
	void SetNarrativeInt(FGameplayTag IntTag, int32 Value);

	UFUNCTION(BlueprintPure, Category = "Narrative|Blackboard")
	int32 GetNarrativeInt(FGameplayTag IntTag) const;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Blackboard")
	void ModifyNarrativeInt(FGameplayTag IntTag, int32 Delta);

	UPROPERTY(BlueprintAssignable, Category = "Narrative|Blackboard")
	FSDQOnNarrativeFlagChanged OnNarrativeFlagChanged;

	UPROPERTY(BlueprintAssignable, Category = "Narrative|Blackboard")
	FSDQOnNarrativeIntChanged OnNarrativeIntChanged;

	UFUNCTION()
	void OnRep_NarrativeFlags();

	UFUNCTION()
	void OnRep_NarrativeInts();

	UPROPERTY(Transient, meta = (Categories = "Narrative,Story,Blackboard,Flag"))
	FGameplayTagContainer LastSyncedNarrativeFlags;

	UPROPERTY(Transient)
	TArray<FSDQ_NarrativeIntEntry> LastSyncedNarrativeInts;

	const FGameplayTagContainer& GetNarrativeFlags() const { return NarrativeFlags; }
	void RestoreNarrativeFlags(const FGameplayTagContainer& InFlags);

	const TArray<FSDQ_NarrativeIntEntry>& GetNarrativeInts() const { return NarrativeInts; }
	void RestoreNarrativeInts(const TArray<FSDQ_NarrativeIntEntry>& InInts);

	void PredictStartQuest(const USDQ_QuestAsset* QuestAsset);
	void PredictChangeStage(const USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag);

	ESDQ_QuestState GetQuestState(const USDQ_QuestAsset* QuestAsset) const;
	FGameplayTag GetQuestStageTag(const USDQ_QuestAsset* QuestAsset) const;

protected:
	UPROPERTY(Transient, meta = (Categories = "Quest.Main,Quest.Side,Quest.Stage"))
	TMap<TObjectPtr<USDQ_QuestAsset>, FGameplayTag> PredictedQuestStages;

	UPROPERTY(Transient)
	TMap<TObjectPtr<USDQ_QuestAsset>, ESDQ_QuestState> PredictedQuestStates;

public:
	/** Starts a new global quest. Server only. Optional InstigatorActor is passed to OnEnterActions per stage target policy. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Global")
	void StartQuest(USDQ_QuestAsset* QuestAsset, AActor* InstigatorActor = nullptr);

	/** Force changes the stage of an active quest. Server only. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Global")
	void ChangeStage(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag, AActor* InstigatorActor = nullptr);

	/** Force completes/fails an active quest. Server only. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Global")
	void CompleteQuest(USDQ_QuestAsset* QuestAsset, ESDQ_QuestState FinalState);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Global")
	void FailQuest(USDQ_QuestAsset* QuestAsset);

	UFUNCTION(BlueprintPure, Category = "Quest|Global")
	float GetRemainingStageTimeSeconds(const USDQ_QuestAsset* QuestAsset) const;

	/** Evaluates transitions for an active quest to see if it should advance automatically. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Global")
	void EvaluateTransitions(USDQ_QuestAsset* QuestAsset);

	/** Evaluates transitions for all active global quests. Useful to call after significant narrative state changes. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Global")
	void EvaluateAllTransitions();

	/** Helper to find an active quest entry. */
	FSDQ_QuestStateEntry* GetActiveQuestEntry(const USDQ_QuestAsset* QuestAsset);

	/** Returns the owning active quest GUID for a live objective instance (used by shared LocationVolume consumption). */
	FGuid FindQuestGuidForObjective(const USDQ_QuestObjective* Objective) const;

	/** Clears all active quests, cleaning up their objectives. Used when loading state. */
	void ClearAllActiveQuests();

	/** Helper to check if a quest is already completed */
	bool HasCompletedQuest(const USDQ_QuestAsset* QuestAsset) const;

	/** Synchronizes client-side instanced objectives with the replicated state. */
	void SyncClientObjectives(FSDQ_QuestStateEntry* Entry);

	/** FastArray client removal callback handler. */
	void HandleReplicatedQuestRemove(FSDQ_QuestStateEntry& Entry);

	/** Restores active objectives after loading from a save game on the server. */
	void RestoreLoadedObjectives(FSDQ_QuestStateEntry* Entry);

	/** Builds a persistence snapshot without mutating live replicated state. */
	void CaptureQuestSaveData(
		TArray<FSDQ_QuestStateEntry>& OutActiveQuests,
		TArray<FSDQ_CompletedQuest>& OutCompletedQuests) const;

	/** Replaces world quest state from a trusted server save and rebuilds deadlines/objectives. */
	bool RestoreQuestSaveData(
		const TArray<FSDQ_QuestStateEntry>& SavedActiveQuests,
		const TArray<FSDQ_CompletedQuest>& SavedCompletedQuests);

	/** Clears client-side prediction for a global quest. */
	void ClearPrediction(const USDQ_QuestAsset* QuestAsset);

	// ==== Native Runtime Dynamic Quests & Official Bounties (FastArray Replicated) ====

	/** FastArray replicating runtime dynamic quests and official town bounties to all clients. */
	UPROPERTY(Replicated)
	FSDQ_DynamicQuestArray DynamicQuests;

	/** Broadcast on server mutations and client FastArray replication updates. */
	UPROPERTY(BlueprintAssignable, Category = "Quest|Dynamic")
	FSDQOnDynamicQuestsChanged OnDynamicQuestsChanged;

	/** Native multicast mirror of OnDynamicQuestsChanged (for pure Slate / non-UObject listeners on Server & Clients). */
	FSDQ_OnDynamicQuestsChangedNative OnDynamicQuestsChangedNative;

	/** Native server-side hook fired when a dynamic quest or bounty is published. */
	FSDQ_OnDynamicQuestPublishedDelegate OnDynamicQuestPublishedNative;

	/** Native server-side hook fired when any dynamic quest changes status. */
	FSDQ_OnDynamicQuestStateChangedDelegate OnDynamicQuestStateChangedNative;

	/**
	 * Optional native server-side host hook for authoritative turn-in verification & non-escrow payout / debt fallback.
	 * Bound by the host bridge layer so Player RPC turn-ins and autonomous agent turn-ins share one authoritative settlement path.
	 */
	FSDQ_OnDynamicQuestTurnInVerifyDelegate OnDynamicQuestTurnInSettlementNative;

	/** Optional native server-side host hook resolving APlayerState -> canonical cross-system EntityId + display name. */
	FSDQ_ResolvePlayerEntityIdDelegate ResolvePlayerEntityIdNative;

	/** Convenience lookup for the current world's USDQ_WorldQuestComponent (GameState). */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Quest|Dynamic", meta = (WorldContext = "WorldContextObject"))
	static USDQ_WorldQuestComponent* Get(const UObject* WorldContextObject);

	/** Authoritatively publishes a dynamic quest or official bounty (enforces anti-spam caps & sanitization). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Dynamic")
	bool PublishDynamicQuest(
		const FSDQ_DynamicQuestPublishRequest& Request,
		FName IssuerEntityId,
		const FText& IssuerDisplayName,
		bool bIssuerIsPlayer,
		double CurrentSimTimeHours,
		FGuid& OutQuestId,
		FString& OutError);

	/** Authoritatively accepts an Open dynamic quest (forbids self-accept and validates DirectOffer target). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Dynamic")
	bool AcceptDynamicQuest(
		const FGuid& QuestId,
		FName AssigneeEntityId,
		const FText& AssigneeDisplayName,
		bool bAssigneeIsPlayer,
		FString& OutError);

	/** Authoritatively updates progress on an active dynamic quest; auto-promotes Accepted -> ReadyToTurnIn when target met. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Dynamic")
	bool UpdateDynamicQuestProgress(
		const FGuid& QuestId,
		int32 ProgressDelta,
		const FString& Note,
		bool bAbsoluteValue,
		FString& OutError);

	/** Authoritatively transitions a dynamic quest into a terminal status (Completed / Failed / Cancelled / Expired). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Dynamic")
	bool ResolveDynamicQuest(
		const FGuid& QuestId,
		ESDQ_DynamicQuestStatus FinalStatus,
		const FString& ResolutionNote,
		FString& OutError);

	/**
	 * Authoritatively executes verified turn-in: invokes OnDynamicQuestTurnInSettlementNative if bound
	 * (or standalone progress check when unbound) and resolves to Completed on approval.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Dynamic")
	bool RequestTurnInDynamicQuest(
		const FGuid& QuestId,
		AActor* TurnInActor,
		FName TurnInEntityId,
		FSDQ_DynamicQuestSettlementResult& OutSettlement);

	/** Authoritatively cancels (when issuer) or abandons (when assignee; reopens public board quests) a dynamic quest. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Dynamic")
	bool CancelOrAbandonDynamicQuest(
		const FGuid& QuestId,
		FName RequesterEntityId,
		const FString& Reason,
		ESDQ_DynamicQuestStatus& OutResultStatus,
		FString& OutError);

	/** Authoritatively revokes one specific bounty (if OptionalSpecificQuestId valid) or all active bounties for TargetEntityId. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Dynamic")
	int32 RevokeBountiesForTarget(
		FName TargetEntityId,
		const FGuid& OptionalSpecificQuestId,
		const FString& Reason,
		TArray<FGuid>& OutRevokedQuestIds);

	/** Authoritatively expires any active dynamic quests whose DeadlineSimTimeHours > 0 and <= CurrentSimTimeHours. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Dynamic")
	int32 ExpireOverdueDynamicQuests(double CurrentSimTimeHours);

	/** Finds a dynamic quest by GUID (read-only; works on both server and replicated clients). */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Quest|Dynamic")
	bool FindDynamicQuest(const FGuid& QuestId, FSDQ_DynamicQuestEntry& OutEntry) const;

	const FSDQ_DynamicQuestEntry* FindDynamicQuestPtr(const FGuid& QuestId) const;
	FSDQ_DynamicQuestEntry* FindDynamicQuestPtr(const FGuid& QuestId);

	/** Queries dynamic quests matching the filter (works on both server and replicated clients). */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Quest|Dynamic")
	TArray<FSDQ_DynamicQuestEntry> QueryDynamicQuests(const FSDQ_DynamicQuestQueryFilter& Filter) const;

	const TArray<FSDQ_DynamicQuestEntry>& GetAllDynamicQuests() const { return DynamicQuests.Items; }

	/** Captures dynamic quests into a SaveGame array without mutating live replicated state. */
	void CaptureDynamicQuestSaveData(TArray<FSDQ_DynamicQuestEntry>& OutDynamicQuests) const;

	/** Replaces live dynamic quests from a trusted server save snapshot and marks FastArray dirty. */
	bool RestoreDynamicQuestSaveData(const TArray<FSDQ_DynamicQuestEntry>& SavedDynamicQuests);

	/** Clears all dynamic quests on authority and marks FastArray dirty. */
	void ClearAllDynamicQuests();

	/** Invoked by FSDQ_DynamicQuestEntry FastArray callbacks on replicated clients. */
	void HandleReplicatedDynamicQuestChanged(const FGuid& ChangedQuestId);

	/** Resolves a player's canonical EntityId & DisplayName (uses ResolvePlayerEntityIdNative if bound, else deterministic fallback). */
	FName ResolvePlayerEntityId(const APlayerState* PlayerState, FText& OutDisplayName) const;

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FSDQ_PredictionRejectionTest;
#endif

	bool ChangeStageSingleStep(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag, AActor* InstigatorActor = nullptr);

	/** Internal callback when an objective updates its progress. */
	UFUNCTION()
	void OnObjectiveProgressChanged(USDQ_QuestObjective* Objective);

	/** Creates instanced objectives from the asset and binds them. */
	void InitializeStageObjectives(FSDQ_QuestStateEntry* Entry);

	/** Cleans up instanced objectives. */
	void CleanupStageObjectives(FSDQ_QuestStateEntry* Entry);
	void InitializeStageDeadline(FSDQ_QuestStateEntry* Entry, bool bRestoringFromSave);
	void RefreshStageDeadlineTimer();
	void HandleStageDeadlineTimer();
	void HandleStageTimeout(USDQ_QuestAsset* QuestAsset);
	double GetServerQuestTimeSeconds() const;
	void NormalizeQuestEntryIdentity(FSDQ_QuestStateEntry& Entry, USDQ_QuestAsset* QuestAsset) const;
	void NormalizeCompletedQuestIdentity(FSDQ_CompletedQuest& CompletedQuest, USDQ_QuestAsset* QuestAsset) const;
	void SyncAllReplicatedQuestsOnClientBeginPlay();

	FTimerHandle StageDeadlineTimerHandle;
	bool bIsInitializingStage = false;
	TSet<FGuid> ActiveTransitionEvalQuestGuids;
};
