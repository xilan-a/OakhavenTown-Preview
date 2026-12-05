// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Data/SDQ_DialogueAsset.h"
#include "GameplayTagContainer.h"
#include "SDQ_DialogueComponent.generated.h"

class UUserWidget;

/**
 * A deterministic dialogue traversal resolved without performing side effects.
 * The authority and owning client can execute the same collected action batch in
 * their respective domains before presenting the final non-auto-skip node.
 */
struct SIMPLEDIALOGUE_QUEST_API FSDQ_ResolvedDialoguePath
{
	/** First node that caused this traversal (or the option's source node). */
	FGuid SourceNodeGuid;

	/** Selected option for option traversals; invalid for start/continue. */
	FGuid OptionGuid;

	/** Final node displayed to the player. Invalid when the dialogue ends. */
	FGuid PresentedNodeGuid;
	FName PresentedNodeID = NAME_None;

	/** Nodes entered by this traversal, including auto-skip nodes. */
	TArray<FGuid> EnteredNodeGuids;

	/** Selected-option actions followed by every entered node's OnEnterActions. */
	TArray<FInstancedStruct> Actions;

	bool bEndsDialogue = false;
	bool bMarkDialoguePlayed = false;
	bool bTrackOptionReadState = false;
};


UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class SIMPLEDIALOGUE_QUEST_API USDQ_DialogueComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	USDQ_DialogueComponent();

	/** The GameplayTag that uniquely identifies this NPC for Quests and Relationships */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Dialogue", meta = (Categories = "NPC"))
	FGameplayTag NPCTag;

	// The list of dialogues this NPC can potentially offer.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Dialogue", meta = (ToolTip = "这个 NPC 可播放的候选对话列表。交互时会按条件和 Priority 选择最合适的一条。非阻塞测试时必须在这里放入 PresentationMode=Non-Blocking 的 DialogueAsset。"))
	TArray<TObjectPtr<USDQ_DialogueAsset>> AvailableDialogues;

	// The UI Widget Class to use for dialogue display
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Dialogue|UI", meta = (ToolTip = "阻塞式对话使用的大对话框 UI。会切到 UI 输入并锁住玩家操作。"))
	TSubclassOf<class USDQ_DialogueWidget> DialogueWidgetClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Dialogue|UI", meta = (ToolTip = "非阻塞对话使用的轻量 UI。留空时默认使用 WBP_NonBlockingDialogueWidget，只显示底部一行字幕和右侧最多 3 个选项。"))
	TSubclassOf<class USDQ_DialogueWidget> NonBlockingDialogueWidgetClass;

	/** If true, only one player can interact with this NPC at a time. Defaults to false. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Narrative|Dialogue")
	bool bExclusiveSingleInteractor = false;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> ActiveExclusiveInteractor;

	/** Server-authoritative exclusive lock API (decoupled from local presentation slots). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Dialogue")
	void SetExclusiveInteractor(AActor* Interactor);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Narrative|Dialogue")
	void ClearExclusiveInteractor(AActor* ExpectedInteractor = nullptr);

	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue")
	AActor* GetExclusiveInteractor() const;

	UFUNCTION()
	void StartDialogue(AActor* Interactor);

	UFUNCTION(BlueprintCallable, Category = "Narrative|Dialogue")
	void EndDialogue();

	/** Called by USDQ_DialogueWidget::NativeDestruct() to prevent input soft-lock on unexpected UI removal. */
	void HandleDialogueWidgetDestroyed(class USDQ_DialogueWidget* DestroyedWidget);

	UFUNCTION(BlueprintCallable, Category = "Narrative|Dialogue")
	void PauseDialogue();

	UFUNCTION(BlueprintCallable, Category = "Narrative|Dialogue")
	void ResumeDialogue();

	// Used to progress to the next node when the current node has no options.
	UFUNCTION(BlueprintCallable, Category = "Narrative|Dialogue")
	void ContinueDialogue();

	UFUNCTION(BlueprintCallable, Category = "Narrative|Dialogue")
	void SelectOption(int32 OptionIndex);

	/** Selects by stable identity. Prefer this for network requests and editor-authored integrations. */
	UFUNCTION(BlueprintCallable, Category = "Narrative|Dialogue")
	void SelectOptionByGuid(FGuid OptionGuid);

	UFUNCTION(BlueprintCallable, Category = "Narrative|Dialogue|UI")
	void RefreshDialogueInputMode();

	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue")
	bool HasActiveDialogue() const { return CurrentDialogue != nullptr; }

	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue")
	AActor* GetCurrentInteractor() const { return CurrentInteractor; }

	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue")
	USDQ_DialogueAsset* GetCurrentDialogue() const { return CurrentDialogue; }

	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue")
	FName GetCurrentNodeID() const { return CurrentNodeID; }

	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue")
	FGuid GetCurrentNodeGuid() const;

	FGuid GetCurrentDialogueSessionGuid() const { return CurrentDialogueSessionGuid; }
	void SetCurrentDialogueSessionGuid(const FGuid& InSessionGuid) { CurrentDialogueSessionGuid = InSessionGuid; }
	bool HasAuthoritativeDialogueSession() const;

	/** Stable GUID session entry used by the production multiplayer path. */
	void StartAuthoritativeDialogueSession(
		AActor* Interactor,
		USDQ_DialogueAsset* Dialogue,
		const FGuid& StartNodeGuid,
		const FGuid& SessionGuid,
		bool bRegisterInAvailableDialogues = true,
		bool bSkipRedundantServerNotify = true);

	/** GUID accepts reject stale sessions before executing owning-client actions. */
	void ApplyAuthoritativeDialogueOption(
		const FGuid& SessionGuid,
		const FGuid& OptionGuid,
		const FGuid& PresentedNodeGuid);
	void ApplyAuthoritativeDialogueContinue(
		const FGuid& SessionGuid,
		const FGuid& PresentedNodeGuid);
	void ApplyAuthoritativeDialoguePause(const FGuid& SessionGuid);

	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue")
	bool IsDialoguePaused() const { return bDialoguePaused; }

	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue")
	ESDQ_DialoguePresentationMode GetCurrentDialoguePresentationMode() const;

	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue")
	bool IsCurrentDialogueNonBlocking() const;

	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue|NonBlocking")
	float GetNonBlockingBreakDistance() const;

	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue|NonBlocking")
	float GetNonBlockingResumeDistance() const;

	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue|NonBlocking")
	float GetNonBlockingAutoAdvanceDelay() const;

	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue|NonBlocking")
	int32 GetMaxVisibleOptionsForCurrentDialogue() const;

	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue|NonBlocking")
	bool ShouldAutoContinueCurrentNode() const;

	UFUNCTION(BlueprintCallable, Category = "Narrative|Dialogue|NonBlocking")
	void RequestDialogueSoftFocus() const;

	UUserWidget* GetActiveDialogueWidget() const;

	UFUNCTION(BlueprintCallable, Category = "Narrative|Dialogue|Audio")
	void StopActiveVoice();

	class UAudioComponent* GetActiveVoiceAudioComponent() const { return ActiveVoiceAudioComponent; }

	/** Rebuilds the local visible-slot -> stable option identity mapping. */
	void RebuildVisibleOptionMapping();
	const TArray<FGuid>& GetVisibleOptionGuids() const { return VisibleOptionGuids; }
	FGuid GetVisibleOptionGuid(int32 VisibleOptionIndex) const;
	int32 ResolveVisibleOptionSourceIndex(int32 VisibleOptionIndex) const;

	const TSet<FGuid>& GetPlayedDialogueGuids() const { return PlayedDialogueGuids; }
	void SetPlayedDialogueGuids(const TSet<FGuid>& InGuids);

	/** Restores played dialogue memory from the global USDQ_NarrativeSubsystem cache across World Partition streams. */
	UFUNCTION(BlueprintCallable, Category = "Narrative|Dialogue")
	void RestoreDialogueStateFromSubsystem();

	/** Sets the current dialogue session state on the server. */
	void SetDialogueSessionState(AActor* InInteractor, USDQ_DialogueAsset* InDialogue, FName InNodeID, bool bRegisterInAvailableDialogues = true);

public:
	/** Evaluates bPlayOnce memory and optional AvailabilityConditions for a dialogue asset. */
	UFUNCTION(BlueprintPure, Category = "Narrative|Dialogue")
	bool CanPlayDialogueAsset(const USDQ_DialogueAsset* Asset, AActor* Interactor, bool bEvaluateConditions = true) const;

	// Evaluates and picks the highest priority valid dialogue from AvailableDialogues.
	USDQ_DialogueAsset* GetBestDialogue() const;
	USDQ_DialogueAsset* GetBestDialogue(AActor* Interactor) const;

	/** Resolves the server-selected start node using an explicit player context. */
	bool ResolveDialogueStartNode(
		const USDQ_DialogueAsset* Dialogue,
		AActor* Interactor,
		FGuid& OutStartNodeGuid) const;

	/** Pure traversal helpers used by the authoritative session owner and client accepts. */
	bool ResolveDialogueStartPath(
		const USDQ_DialogueAsset* Dialogue,
		const FGuid& StartNodeGuid,
		FSDQ_ResolvedDialoguePath& OutPath,
		FText& OutFailureReason) const;
	bool ResolveDialogueOptionPath(
		const USDQ_DialogueAsset* Dialogue,
		const FGuid& CurrentNodeGuid,
		const FGuid& OptionGuid,
		AActor* Interactor,
		FSDQ_ResolvedDialoguePath& OutPath,
		FText& OutFailureReason,
		bool bEvaluateConditions = true) const;
	bool ResolveDialogueContinuePath(
		const USDQ_DialogueAsset* Dialogue,
		const FGuid& CurrentNodeGuid,
		AActor* Interactor,
		FSDQ_ResolvedDialoguePath& OutPath,
		FText& OutFailureReason,
		bool bRequireNoVisibleOptions = true) const;

	/** Executes a previously resolved batch using explicit dialogue and interactor contexts (preferred for multiplayer authority). */
	FSDQ_ActionBatchResult ExecuteResolvedDialoguePath(
		const USDQ_DialogueAsset* Dialogue,
		AActor* Interactor,
		const FSDQ_ResolvedDialoguePath& Path,
		ESDQ_ActionExecutionDomain Domain,
		const FGuid& SessionGuid) const;

	/** Executes a previously resolved batch in exactly one execution domain (fallback using local component state). */
	FSDQ_ActionBatchResult ExecuteResolvedDialoguePath(
		const FSDQ_ResolvedDialoguePath& Path,
		ESDQ_ActionExecutionDomain Domain,
		const FGuid& SessionGuid) const;

	FSDQ_NarrativeExecutionContext BuildNarrativeExecutionContext(
		const USDQ_DialogueAsset* Dialogue,
		const FGuid& NodeGuid,
		const FGuid& OptionGuid,
		const FGuid& SessionGuid,
		AActor* Interactor) const;

	bool AreDialogueConditionsSatisfied(
		const TArray<FInstancedStruct>& Conditions,
		const USDQ_DialogueAsset* Dialogue,
		const FGuid& NodeGuid,
		AActor* Interactor) const;
	void GetVisibleOptionGuidsForNode(
		const USDQ_DialogueAsset* Dialogue,
		const FGuid& NodeGuid,
		AActor* Interactor,
		TArray<FGuid>& OutOptionGuids) const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	void PlayNode(FName NodeID);

private:
	// State variables
	UPROPERTY(Transient)
	TObjectPtr<USDQ_DialogueAsset> CurrentDialogue;

	FName CurrentNodeID;

	UPROPERTY(Transient)
	TObjectPtr<AActor> CurrentInteractor;

	UPROPERTY(Transient)
	TObjectPtr<class USDQ_DialogueWidget> ActiveDialogueWidget;

	UPROPERTY(Transient)
	TObjectPtr<class UAudioComponent> ActiveVoiceAudioComponent;

	bool bDialoguePaused = false;
	FGuid CurrentDialogueSessionGuid;
	TArray<FGuid> VisibleOptionGuids;

	// Records the stable GUIDs of dialogues that have been played and marked as 'bPlayOnce' (offline/legacy fallback)
	UPROPERTY(VisibleAnywhere, Category = "Narrative|Dialogue|State", SaveGame)
	TSet<FGuid> PlayedDialogueGuids;

	/** Cached default widget classes keyed by their configured soft class path to avoid repeated LoadSynchronous calls. */
	mutable FSoftObjectPath CachedBlockingWidgetClassPath;
	mutable TWeakObjectPtr<UClass> CachedBlockingWidgetClass;
	mutable FSoftObjectPath CachedNonBlockingWidgetClassPath;
	mutable TWeakObjectPtr<UClass> CachedNonBlockingWidgetClass;

	bool bIsEndingDialogue = false;
	bool bSuppressNextStartServerNotify = false;

	void SetPlayerInputMode(bool bUIOnly);
	void UpdateDialogueTickState();
	void CreateDialogueWidget(AActor* Interactor, TSubclassOf<class USDQ_DialogueWidget> ResolvedWidgetClassOverride = nullptr);
	TSubclassOf<class USDQ_DialogueWidget> ResolveDialogueWidgetClass() const;
	void DisplayCurrentNodeWithoutActions();
	void SetInteractionPromptSuppressedForDialogue(bool bSuppressed, AActor* InteractorOverride = nullptr) const;
	void PauseDialogueInternal(bool bNotifyServer);
	void EndDialogueInternal(bool bSkipServerNotify, class APlayerController* FallbackPCOverride = nullptr, bool bReportInteraction = true);
	bool ShouldWaitForAuthoritativeAdvance() const;
	bool AreDialogueConditionsSatisfiedWithContext(
		const TArray<FInstancedStruct>& Conditions,
		const FSDQ_NarrativeExecutionContext& Context) const;
	bool CanPlayDialogueAssetWithContext(
		const USDQ_DialogueAsset* Asset,
		AActor* Interactor,
		const FSDQ_NarrativeExecutionContext* PrebuiltContext,
		bool bEvaluateConditions = true) const;
	bool ResolvePathFromNodeID(
		const USDQ_DialogueAsset* Dialogue,
		FName FirstNodeID,
		FSDQ_ResolvedDialoguePath& InOutPath,
		FText& OutFailureReason) const;
	void ApplyResolvedDialoguePathLocally(
		const FSDQ_ResolvedDialoguePath& Path,
		bool bExecuteOwningClientActions);

#if WITH_DEV_AUTOMATION_TESTS
	friend class FSDQ_DialogueComponentEndPlayCleanupTest;
#endif
};

