// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Data/SDQ_DialogueAsset.h"
#include "Types/SDQ_DynamicQuestTypes.h"
#include "Types/SDQ_QuestTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "TimerManager.h"
#include "SDQ_PlayerQuestComponent.generated.h"

class USDQ_QuestAsset;
class USDQ_QuestObjective;
struct FSDQ_ResolvedDialoguePath;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSDQOnPersonalQuestUpdated, USDQ_QuestAsset*, QuestAsset);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSDQOnPlayerRelationshipChanged, FGameplayTag, NPCTag, int32, OldValue, int32, NewValue);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSDQOnRelationshipsSynced);

enum class ESDQ_ApprovedActionKind : uint8
{
	StartQuest,
	ChangeQuestStage,
	CompleteQuest,
	AddRelationship,
	SetRelationship
};

struct FSDQ_DialogueSession
{
	TWeakObjectPtr<class USDQ_DialogueComponent> DialogueComponent;
	TWeakObjectPtr<class USDQ_DialogueAsset> DialogueAsset;
	FName CurrentNodeID;
	FGuid CurrentNodeGuid;
	TWeakObjectPtr<AActor> Interactor;
	ESDQ_DialoguePresentationMode PresentationMode = ESDQ_DialoguePresentationMode::Blocking;
	bool bPaused = false;
	bool bInteractionReported = false;
	bool bRegisterInAvailableDialogues = true;
	float BreakDistance = 0.f;
	FGuid SessionGuid;
};

/**
 * Server-authoritative quest component for PlayerState.
 * Manages personal quests (owner-only FastArray replicated) and routes world quest RPCs.
 * Also stores per-player NPC relationship values (owner-only replicated).
 */
UCLASS(ClassGroup=(Narrative), meta=(BlueprintSpawnableComponent))
class SIMPLEDIALOGUE_QUEST_API USDQ_PlayerQuestComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USDQ_PlayerQuestComponent();

	virtual void OnRegister() override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ==== World Quest Server RPC routing ====

	/** Client requests the server to start a world quest. */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestStartWorldQuest(USDQ_QuestAsset* QuestAsset);

	/** Client requests the server to change a world quest stage. */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestChangeWorldQuestStage(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag);

	// ==== Narrative Event routing ====

	/** Stable session variant; strictly requires a valid active SessionGuid. */
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_ReportNPCInteractionByGuid(FGameplayTag NPCTag, FGuid SessionGuid);

	// ==== Personal Quests (server-authoritative, owner-only FastArray replicated) ====

	UPROPERTY(BlueprintReadOnly, Replicated, Category = "Quest|Personal")
	FSDQ_QuestStateArray ActivePersonalQuests;

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_CompletedPersonalQuests, Category = "Quest|Personal")
	TArray<FSDQ_CompletedQuest> CompletedPersonalQuests;

	/** Starts a new personal quest. Routes to server if called on client. */
	UFUNCTION(BlueprintCallable, Category = "Quest|Personal")
	void StartQuest(USDQ_QuestAsset* QuestAsset);

	/** Force changes the stage of an active personal quest. Routes to server if called on client. */
	UFUNCTION(BlueprintCallable, Category = "Quest|Personal")
	void ChangeStage(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag);

	/** Evaluates transitions for an active personal quest. Server only. */
	UFUNCTION(BlueprintCallable, Category = "Quest|Personal")
	void EvaluateTransitions(USDQ_QuestAsset* QuestAsset);

	/** Evaluates transitions for all active personal quests. */
	UFUNCTION(BlueprintCallable, Category = "Quest|Personal")
	void EvaluateAllTransitions();

	/** Force completes/fails an active personal quest. Routes to server if called on client. */
	UFUNCTION(BlueprintCallable, Category = "Quest|Personal")
	void CompleteQuest(USDQ_QuestAsset* QuestAsset, ESDQ_QuestState FinalState);

	/** Fails an active personal quest. Kept separate for designer clarity. */
	UFUNCTION(BlueprintCallable, Category = "Quest|Personal")
	void FailQuest(USDQ_QuestAsset* QuestAsset);

	/** Remaining authoritative stage duration in seconds; zero means expired or unlimited. */
	UFUNCTION(BlueprintPure, Category = "Quest|Personal")
	float GetRemainingStageTimeSeconds(const USDQ_QuestAsset* QuestAsset) const;

	/** Triggered when any personal quest state updates. */
	UPROPERTY(BlueprintAssignable, Category = "Quest|Events")
	FSDQOnPersonalQuestUpdated OnQuestUpdated;

	/** Triggered on authority when a quest item reward cannot be delivered (e.g. inventory full or missing). */
	UPROPERTY(BlueprintAssignable, Category = "Quest|Events")
	FSDQOnQuestRewardDeliveryFailed OnQuestRewardDeliveryFailed;

	FSDQ_QuestStateEntry* GetActiveQuestEntry(const USDQ_QuestAsset* QuestAsset);
	const TArray<FSDQ_QuestStateEntry>& GetActiveQuests() const { return ActivePersonalQuests.Items; }
	const TArray<FSDQ_QuestStateEntry>& GetActivePersonalQuests() const { return ActivePersonalQuests.Items; }
	void ClearAllActiveQuests();
	bool HasCompletedQuest(const USDQ_QuestAsset* QuestAsset) const;

	/** True when Objective is currently tracked inside ActivePersonalQuests (prevents double subsystem binding). */
	bool OwnsActiveObjective(const USDQ_QuestObjective* Objective) const;

	/** Ensures authority subsystem event delegates are bound (idempotent, supports headless tests without BeginPlay). */
	void EnsureSubsystemBindings();

	/** FastArray client callbacks routed from FSDQ_QuestStateEntry. */
	void HandleReplicatedQuestAddOrChange(FSDQ_QuestStateEntry& Entry);
	void HandleReplicatedQuestRemove(FSDQ_QuestStateEntry& Entry);

	/** Copies persistent quest/relationship/blackboard state across SeamlessTravel PlayerState transitions (server-only). */
	void CopyPersistentStateFrom(const USDQ_PlayerQuestComponent* Source);

	/** Currently tracked quest for UI */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_TrackedQuest, Transient, Category = "Quest|Tracking")
	TObjectPtr<USDQ_QuestAsset> TrackedQuest;

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_TrackedQuestGuid, Category = "Quest|Tracking")
	FGuid TrackedQuestGuid;

	UPROPERTY(BlueprintAssignable, Category = "Quest|Events")
	FSDQOnPersonalQuestUpdated OnTrackedQuestChanged;

	/** Sets the currently tracked quest. Routes to server if called on client. */
	UFUNCTION(BlueprintCallable, Category = "Quest|Tracking")
	void SetTrackedQuest(USDQ_QuestAsset* QuestAsset);

	const FGuid& GetTrackedQuestGuid() const { return TrackedQuestGuid; }
	void ResolveTrackedQuestFromGuid();

	// ==== Runtime Dynamic Quests (Owner-Only Tracking & Validated Server RPCs) ====

	/** Currently tracked runtime dynamic quest GUID (replicated COND_OwnerOnly). */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_TrackedDynamicQuestGuid, Category = "Quest|Dynamic")
	FGuid TrackedDynamicQuestGuid;

	/** Broadcast when TrackedDynamicQuestGuid updates on server or owning client. */
	UPROPERTY(BlueprintAssignable, Category = "Quest|Dynamic")
	FSDQOnTrackedDynamicQuestChanged OnTrackedDynamicQuestChanged;

	/** Native multicast mirror of OnTrackedDynamicQuestChanged (for pure Slate / non-UObject listeners). */
	FSDQ_OnTrackedDynamicQuestChangedNative OnTrackedDynamicQuestChangedNative;

	/** Broadcast on owning client when a dynamic quest Server RPC completes or is rejected. */
	UPROPERTY(BlueprintAssignable, Category = "Quest|Dynamic")
	FSDQOnDynamicQuestActionFeedback OnDynamicQuestActionFeedback;

	/** Native multicast mirror of OnDynamicQuestActionFeedback (for pure Slate / non-UObject listeners). */
	FSDQ_OnDynamicQuestActionFeedbackNative OnDynamicQuestActionFeedbackNative;

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Quest|Dynamic")
	const FGuid& GetTrackedDynamicQuestGuid() const { return TrackedDynamicQuestGuid; }

	/** Requests server to publish a player-authored dynamic quest (non-bounty; routes via Server RPC on client). */
	UFUNCTION(BlueprintCallable, Category = "Quest|Dynamic")
	void RequestPublishDynamicQuest(const FSDQ_DynamicQuestPublishRequest& Request);

	/** Requests server to accept an open dynamic quest or bounty (routes via Server RPC on client). */
	UFUNCTION(BlueprintCallable, Category = "Quest|Dynamic")
	void RequestAcceptDynamicQuest(const FGuid& QuestId);

	/** Requests server to cancel (if issuer) or abandon (if assignee) a dynamic quest (routes via Server RPC on client). */
	UFUNCTION(BlueprintCallable, Category = "Quest|Dynamic")
	void RequestCancelOrAbandonDynamicQuest(const FGuid& QuestId, const FString& Reason = TEXT(""));

	/** Requests server to verify and turn in an accepted dynamic quest or bounty (routes via Server RPC on client). */
	UFUNCTION(BlueprintCallable, Category = "Quest|Dynamic")
	void RequestTurnInDynamicQuest(const FGuid& QuestId);

	/** Sets the currently tracked runtime dynamic quest GUID (routes via Server RPC on client; clears static TrackedQuest when valid). */
	UFUNCTION(BlueprintCallable, Category = "Quest|Dynamic")
	void SetTrackedDynamicQuest(const FGuid& QuestId);

	/** Server-only save restore helper for TrackedDynamicQuestGuid. */
	void RestoreTrackedDynamicQuestGuid(const FGuid& SavedGuid);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestPublishDynamicQuest(const FSDQ_DynamicQuestPublishRequest& Request);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestAcceptDynamicQuest(const FGuid& QuestId);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestCancelOrAbandonDynamicQuest(const FGuid& QuestId, const FString& Reason);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestTurnInDynamicQuest(const FGuid& QuestId);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SetTrackedDynamicQuest(const FGuid& QuestId);

	UFUNCTION(Client, Reliable)
	void Client_NotifyDynamicQuestActionResult(const FGuid& QuestId, bool bSuccess, const FString& Message);

	void RestoreLoadedObjectives(FSDQ_QuestStateEntry* Entry);

	/** Builds a persistence snapshot without mutating live replicated state. */
	void CaptureQuestSaveData(
		TArray<FSDQ_QuestStateEntry>& OutActiveQuests,
		TArray<FSDQ_CompletedQuest>& OutCompletedQuests) const;

	/** Replaces personal quest state from a trusted server save and rebuilds deadlines/objectives. */
	bool RestoreQuestSaveData(
		const TArray<FSDQ_QuestStateEntry>& SavedActiveQuests,
		const TArray<FSDQ_CompletedQuest>& SavedCompletedQuests);

	/** 汇报 GameplayEvent 事件，若当前阶段包含该目标则推进当前目标；若当前阶段不包含但后续可达阶段支持跳步则顺向跳步至该阶段并推进 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Events")
	bool ReportGameplayEvent(FGameplayTag EventTag, int32 Count = 1, FGameplayTag TargetTag = FGameplayTag());

	/** 汇报到达地点事件，若当前阶段包含该目标则推进；若后续可达阶段支持跳步则顺向跳步至该阶段并推进 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quest|Events")
	bool ReportLocationReached(FGameplayTag LocationTag);

	/** 尝试对指定任务实例执行跨阶段顺向跳步 */
	bool TryOutOfOrderStageSkipForEvent(int32 InstanceIndex, FGameplayTag InEventTag, FGameplayTag InTargetTag, int32 Count, bool bIsLocationEvent);

	// ==== Per-player dialogue memory (server-authoritative, owner-only replicated) ====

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

	// ==== NPC Relationship (per-player, server-authoritative, owner-only replicated) ====

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Narrative|Relationship")
	int32 GetRelationship(FGameplayTag NPCTag) const;

	UFUNCTION(BlueprintCallable, Category = "Narrative|Relationship")
	void AddRelationship(FGameplayTag NPCTag, int32 Amount);

	UFUNCTION(BlueprintCallable, Category = "Narrative|Relationship")
	void SetRelationship(FGameplayTag NPCTag, int32 NewValue);

	/** Returns all relationships as a TMap for save/UI convenience. */
	UFUNCTION(BlueprintCallable, Category = "Narrative|Relationship")
	TMap<FGameplayTag, int32> GetAllRelationships() const;

	/** Bulk set from TMap (used during save/load). Server-only. */
	void SetAllRelationships(const TMap<FGameplayTag, int32>& InRelationships);

	UPROPERTY(BlueprintAssignable, Category = "Narrative|Relationship")
	FSDQOnPlayerRelationshipChanged OnRelationshipChanged;

	UPROPERTY(BlueprintAssignable, Category = "Narrative|Relationship")
	FSDQOnRelationshipsSynced OnRelationshipsSynced;

	UFUNCTION(BlueprintCallable, Category = "Quest")
	ESDQ_QuestState GetQuestState(const USDQ_QuestAsset* QuestAsset) const;

	UFUNCTION(BlueprintCallable, Category = "Quest")
	FGameplayTag GetQuestStageTag(const USDQ_QuestAsset* QuestAsset) const;

	// ==== Narrative Blackboard (per-player, server-authoritative, owner-only replicated) ====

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

	// ==== Option read memory ====

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_ReadOptionGuids, SaveGame, Category = "Dialogue|Memory")
	TArray<FGuid> ReadOptionGuids;

	UFUNCTION(BlueprintPure, Category = "Dialogue|Memory")
	bool HasReadOption(const FGuid& OptionGuid) const;

	bool IsOptionRead(const FGuid& OptionGuid) const { return HasReadOption(OptionGuid); }

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Dialogue|Memory")
	void MarkOptionRead(const FGuid& OptionGuid);

	/** Local client prediction for read options until replicated ReadOptionGuids arrives (AUD-P2-09). */
	void AddClientPredictedReadOptionGuid(const FGuid& OptionGuid);

	UFUNCTION()
	void OnRep_ReadOptionGuids();

	const FGameplayTagContainer& GetNarrativeFlags() const { return NarrativeFlags; }
	void RestoreNarrativeFlags(const FGameplayTagContainer& InFlags);

	const TArray<FSDQ_NarrativeIntEntry>& GetNarrativeInts() const { return NarrativeInts; }
	void RestoreNarrativeInts(const TArray<FSDQ_NarrativeIntEntry>& InInts);

	const TArray<FGuid>& GetReadOptionGuids() const { return ReadOptionGuids; }
	void RestoreReadOptionGuids(const TArray<FGuid>& InGuids);

	// ==== Dialogue Component / Speaker accessors & Authoritative Session API ====
	class USDQ_DialogueComponent* GetActiveDialogueComponent() const { return ActiveDialogueSession.DialogueComponent.Get(); }
	class USDQ_DialogueAsset* GetActiveDialogueAsset() const { return ActiveDialogueSession.DialogueAsset.Get(); }
	AActor* GetActiveDialogueSpeaker() const;

	bool BeginAuthoritativeDialogueSession(class USDQ_DialogueComponent* DialogueComp, AActor* Interactor);
	bool BeginAuthoritativeDialogueSessionWithAsset(
		class USDQ_DialogueComponent* DialogueComp,
		AActor* Interactor,
		class USDQ_DialogueAsset* ExplicitDialogueAsset,
		bool bEvaluateAssetConditions = true,
		bool bRegisterInAvailableDialogues = false,
		bool bSoftFocusOnClient = false,
		bool bStopTargetMovement = false);

	/** Authority API: cleanly terminates the player's current active dialogue session and notifies owning client. */
	void EndActiveDialogueSession(bool bReportInteraction = false);

	/** Authority API: resumes a paused NonBlocking dialogue session when the player re-enters range. */
	bool TryResumePausedDialogueSession(class USDQ_DialogueComponent* DialogueComp, AActor* Interactor);

private:
#if WITH_DEV_AUTOMATION_TESTS || WITH_AUTOMATION_TESTS
	friend class FSDQ_PredictionRejectionTest;
	friend class FSDQ_StageObjectiveRebuildTest;
	friend class FSDQ_DialogueContextValidationTest;
	friend class FSDQ_ExampleNPCAuthoritativeStartTest;
	friend class FC_Dialogue_NPCCharacterAuthoritativeStartTest;
	friend class FSDQ_Audit_P0_01_RpcSecurityTest;
#endif

	UPROPERTY(Transient, meta = (Categories = "Quest.Main,Quest.Side,Quest.Stage"))
	TMap<TObjectPtr<USDQ_QuestAsset>, FGameplayTag> PredictedQuestStages;

	UPROPERTY(Transient)
	TMap<TObjectPtr<USDQ_QuestAsset>, ESDQ_QuestState> PredictedQuestStates;

	UPROPERTY(Transient, meta = (Categories = "NPC"))
	TMap<FGameplayTag, int32> PredictedRelationships;

	UPROPERTY(Transient)
	TArray<FSDQ_RelationshipEntry> LastSyncedNPCRelationships;

	UPROPERTY(Transient)
	TArray<FGuid> ClientPredictedReadOptionGuids;

	/** One-time consumable approved client dialogue actions; cleared automatically after authority execution. */
	UPROPERTY(Transient)
	TArray<FInstancedStruct> ApprovedDialogueActions;

	FSDQ_DialogueSession ActiveDialogueSession;
	bool bIsInitializingStage = false;
	bool bSubsystemDelegatesBound = false;
	TSet<FGuid> ActiveTransitionEvalQuestGuids;

	/** Server RPC rate-limiting sliding window state (anti-flood protection). */
	double ServerRpcWindowStartTime = 0.0;
	int32 ServerRpcCountInWindow = 0;

	bool CheckServerRpcRateLimit();
	bool IsDialogueSessionInRange(const FSDQ_DialogueSession& Session, float ExtraSlack = 0.f) const;
	bool IsDialogueSessionRequestValid(
		class USDQ_DialogueComponent* DialogueComp,
		const FGuid& SessionGuid) const;
	bool ExecuteAuthoritativeDialoguePath(
		class USDQ_DialogueComponent* DialogueComp,
		const FSDQ_ResolvedDialoguePath& Path);
	void MarkDialoguePlayedForSession(const FSDQ_ResolvedDialoguePath& Path);
	void ReportActiveDialogueInteractionOnce();
	void ClearActiveDialogueSession();
	AActor* ResolveClientDialogueInteractor() const;
	void SyncAllReplicatedQuestsOnClientBeginPlay();
	void UnbindSubsystemDelegates();

public:
	// ---- Personal quest Server RPCs ----
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_StartPersonalQuest(USDQ_QuestAsset* QuestAsset);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_ChangePersonalStage(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_CompletePersonalQuest(USDQ_QuestAsset* QuestAsset, ESDQ_QuestState FinalState);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SetTrackedQuestByGuid(const FGuid& InQuestGuid);

public:
	// ---- Relationship Server RPCs ----
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_AddRelationship(FGameplayTag NPCTag, int32 Amount);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SetRelationship(FGameplayTag NPCTag, int32 NewValue);

	// ---- Dialogue State Sync Server RPCs ----
	UFUNCTION(Server, Reliable, WithValidation)
	void Server_NotifyStartDialogueByGuid(
		class USDQ_DialogueComponent* DialogueComp,
		FGuid SessionGuid);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_NotifySelectOptionByGuid(
		class USDQ_DialogueComponent* DialogueComp,
		FGuid SessionGuid,
		FGuid ExpectedSourceNodeGuid,
		FGuid OptionGuid);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_NotifyContinueDialogueByGuid(
		class USDQ_DialogueComponent* DialogueComp,
		FGuid SessionGuid,
		FGuid ExpectedSourceNodeGuid);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_NotifyPauseDialogueByGuid(
		class USDQ_DialogueComponent* DialogueComp,
		FGuid SessionGuid);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_NotifyResumeDialogueByGuid(
		class USDQ_DialogueComponent* DialogueComp,
		FGuid SessionGuid);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_NotifyEndDialogueByGuid(
		class USDQ_DialogueComponent* DialogueComp,
		FGuid SessionGuid);

	// ---- Dialogue Client RPCs ----
	UFUNCTION(Client, Reliable)
	void Client_StartDialogueSessionByGuid(
		class USDQ_DialogueComponent* DialogueComp,
		class USDQ_DialogueAsset* DialogueAsset,
		FGuid StartNodeGuid,
		FGuid SessionGuid);

	UFUNCTION(Client, Reliable)
	void Client_StartPassiveDialogueSessionByGuid(
		class USDQ_DialogueComponent* DialogueComp,
		class USDQ_DialogueAsset* DialogueAsset,
		FGuid DialogueAssetGuid,
		FGuid StartNodeGuid,
		FGuid SessionGuid,
		bool bSoftFocusSpeaker,
		bool bStopTargetMovement);

	UFUNCTION(Client, Reliable)
	void Client_PauseDialogueSessionByGuid(
		class USDQ_DialogueComponent* DialogueComp,
		FGuid SessionGuid);

	UFUNCTION(Client, Reliable)
	void Client_ResumeDialogueSessionByGuid(
		class USDQ_DialogueComponent* DialogueComp,
		FGuid SessionGuid);

	UFUNCTION(Client, Reliable)
	void Client_EndDialogueSessionByGuid(
		class USDQ_DialogueComponent* DialogueComp,
		FGuid SessionGuid);

	UFUNCTION(Client, Reliable)
	void Client_AcceptDialogueOptionByGuid(
		class USDQ_DialogueComponent* DialogueComp,
		FGuid SessionGuid,
		FGuid OptionGuid,
		FGuid PresentedNodeGuid);

	UFUNCTION(Client, Reliable)
	void Client_AcceptDialogueContinueByGuid(
		class USDQ_DialogueComponent* DialogueComp,
		FGuid SessionGuid,
		FGuid PresentedNodeGuid);

	// ---- Client Reject RPCs ----
	UFUNCTION(Client, Reliable)
	void Client_RejectQuestPrediction(USDQ_QuestAsset* QuestAsset);

	UFUNCTION(Client, Reliable)
	void Client_RejectRelationshipPrediction(FGameplayTag NPCTag);

	UFUNCTION(Client, Reliable)
	void Client_RejectWorldQuestPrediction(USDQ_QuestAsset* QuestAsset);

	// ---- Replication callbacks ----
	UFUNCTION()
	void OnRep_ActivePersonalQuests();

	UPROPERTY(Transient)
	int32 LastSyncedActiveQuestsNum = -1;

	UFUNCTION()
	void OnRep_CompletedPersonalQuests();

	UFUNCTION()
	void OnRep_NPCRelationships();

	UFUNCTION()
	void OnRep_TrackedQuest();

	UFUNCTION()
	void OnRep_TrackedQuestGuid();

	UFUNCTION()
	void OnRep_TrackedDynamicQuestGuid();

	UFUNCTION()
	void OnRep_PlayedDialogueGuids();

	// ---- Internal quest logic (server-side only) ----
	void Internal_StartQuest(USDQ_QuestAsset* QuestAsset);
	void Internal_ChangeStage(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag);
	bool Internal_ChangeStageSingleStep(USDQ_QuestAsset* QuestAsset, FGameplayTag NewStageTag);
	void Internal_CompleteQuest(USDQ_QuestAsset* QuestAsset, ESDQ_QuestState FinalState);

	UFUNCTION()
	void OnObjectiveProgressChanged(USDQ_QuestObjective* Objective);

	void InitializeStageObjectives(FSDQ_QuestStateEntry* Entry);
	void CleanupStageObjectives(FSDQ_QuestStateEntry* Entry);
	void InitializeStageDeadline(FSDQ_QuestStateEntry* Entry, bool bRestoringFromSave);
	void RefreshStageDeadlineTimer();
	void HandleStageDeadlineTimer();
	void HandleStageTimeout(USDQ_QuestAsset* QuestAsset);
	double GetServerQuestTimeSeconds() const;
	void NormalizeQuestEntryIdentity(FSDQ_QuestStateEntry& Entry, USDQ_QuestAsset* QuestAsset) const;
	void NormalizeCompletedQuestIdentity(FSDQ_CompletedQuest& CompletedQuest, USDQ_QuestAsset* QuestAsset) const;

	UFUNCTION()
	void HandleSubsystemGameplayEvent(AActor* Instigator, FGameplayTag EventTag, FGameplayTag TargetTag, int32 Count);

	UFUNCTION()
	void HandleSubsystemLocationReached(AActor* Instigator, AActor* Volume, FGameplayTag LocationTag);

	FTimerHandle StageDeadlineTimerHandle;

	// ---- Relationship storage (TArray for replication; TMap cannot be replicated) ----
	UPROPERTY(ReplicatedUsing = OnRep_NPCRelationships)
	TArray<FSDQ_RelationshipEntry> NPCRelationships;

	/** Find index of an NPC in the relationship array, or INDEX_NONE. */
	int32 FindRelationshipIndex(FGameplayTag NPCTag) const;

	bool VerifyDialogueContextForQuestAction(
		class USDQ_QuestAsset* QuestAsset,
		FGameplayTag RequestStageTag,
		bool bIsGlobalQuest = false,
		ESDQ_ApprovedActionKind ExpectedKind = ESDQ_ApprovedActionKind::StartQuest,
		ESDQ_QuestState ExpectedFinalState = ESDQ_QuestState::Unstarted) const;
	bool ConsumeDialogueContextForQuestAction(
		ESDQ_ApprovedActionKind ExpectedKind,
		class USDQ_QuestAsset* QuestAsset,
		FGameplayTag RequestStageTag,
		ESDQ_QuestState ExpectedFinalState = ESDQ_QuestState::Unstarted,
		bool bIsGlobalQuest = false);

	bool VerifyDialogueContextForRelationshipAction(FGameplayTag NPCTag, int32 Amount, bool bIsSet) const;
	bool ConsumeDialogueContextForRelationshipAction(FGameplayTag NPCTag, int32 Amount, bool bIsSet);

	int32 FindMatchingApprovedQuestActionIndex(
		ESDQ_ApprovedActionKind ExpectedKind,
		const USDQ_QuestAsset* QuestAsset,
		FGameplayTag RequestStageTag,
		ESDQ_QuestState ExpectedFinalState,
		bool bIsGlobalQuest) const;
	int32 FindMatchingApprovedRelationshipActionIndex(FGameplayTag NPCTag, int32 Amount, bool bIsSet) const;
	bool IsSessionInteractorValid(AActor* Interactor) const;
};
