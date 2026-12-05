// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Components/EGA_PlayerDialogueComponent.h"
#include "Ports/EGA_CorePorts.h"
#include "TimerManager.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/SlateEnums.h"
#include "CB_EGAPlayerSessionComponent.generated.h"

class AActor;
class SEditableTextBox;
class SWidget;
class UEGA_AgentComponent;
class UEGA_HarnessWorldSubsystem;
class USDQ_DialogueWidget;
struct FEGA_ReplicatedEmbodimentState;

/**
 * 城镇实机展示专用的 EGA 玩家对话会话组件（挂载于 PlayerController）。
 * 继承 UEGA_PlayerDialogueComponent，实现 IEGA_DialoguePresentationPort 双模呈现端口：
 * - 默认非阻塞“边走边聊”模式（WBP_NonBlockingDialogueWidget，不锁定 WASD/相机，支持 1/2/3 快捷选项与 Enter 行内自由输入条、450cm 离场检测与警告期无视升级）；
 * - 冲突期动态将选项 #1 固定为紧急投降求饶/认罚停手；
 * - 正式交易/物证/罚金场景可无缝升级为阻塞焦点模态（WBP_DialogueWidget），完整保留聊天记录。
 */
UCLASS(ClassGroup = (OakhavenTown), meta = (BlueprintSpawnableComponent))
class OAKHAVENTOWN_API UCB_EGAPlayerSessionComponent
	: public UEGA_PlayerDialogueComponent
	, public IEGA_DialoguePresentationPort
{
	GENERATED_BODY()

public:
	UCB_EGAPlayerSessionComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Server_EndDialogueWithNPC_Implementation(AActor* TargetNPC) override;

	// ~Begin IEGA_DialoguePresentationPort
	virtual bool ShowNonBlockingUtterance(
		AActor* SpeakerActor,
		AActor* TargetPlayer,
		const FString& LineText,
		const TArray<FEGA_QuickReplyOption>& QuickOptions,
		float BreakDistanceCm = 450.0f) override;
	virtual bool UpgradeToBlockingModal(AActor* SpeakerActor, AActor* TargetPlayer, FName UpgradeReasonTag) override;
	virtual void DismissDialoguePresentation(AActor* SpeakerActor, AActor* TargetPlayer) override;
	virtual void ReleaseConversationLockKeepBubble(
		AActor* SpeakerActor,
		AActor* TargetPlayer,
		const FString& FinalSpeechText,
		float BubbleHoldSeconds = 4.0f) override;
	virtual bool InjectRuntimeDialogueOptions(
		AActor* SpeakerActor,
		AActor* TargetPlayer,
		const TArray<FString>& Options,
		const FString& PromptHint = FString()) override;
	virtual bool InjectStructuredDialogueOptions(
		AActor* SpeakerActor,
		AActor* TargetPlayer,
		const TArray<FEGA_QuickReplyOption>& StructuredOptions,
		const FString& PromptHint = FString()) override;
	virtual bool SetActiveDialogueMode(
		AActor* SpeakerActor,
		AActor* TargetPlayer,
		bool bBlockingMode,
		bool bPaused = false) override;
	virtual bool ForceStartInterrogationSession(
		AActor* GuardActor,
		AActor* TargetActor,
		const FString& OpeningLine,
		const TArray<FString>& Options,
		bool bBlockingMode = true) override;
	// ~End IEGA_DialoguePresentationPort

	/** 服务端记录当前玩家已进入的活跃 EGA 对话 NPC（供断线/销毁时兜底解锁与离场固化） */
	void NotifyServerDialogueSessionStarted(AActor* TargetNPC);

	/** 服务端清理并解锁当前玩家占用的活跃 EGA 对话 NPC */
	void ReleaseServerActiveDialogueSession();

	/** 服务端通知归属客户端打开与指定 EGA NPC 的阻塞焦点模态对话界面 */
	UFUNCTION(Client, Reliable)
	void Client_OpenDialogueWithNPC(AActor* TargetNPC);

	/** 服务端通知归属客户端打开非阻塞“边走边聊”悬浮对话条（不锁定 WASD/相机） */
	UFUNCTION(Client, Reliable)
	void Client_OpenNonBlockingDialogueWithNPC(
		AActor* TargetNPC,
		const FString& OptionalOpeningLine = TEXT(""),
		bool bIsSeriousWarningOrDebt = false);

	/** 服务端通知归属客户端将当前会话无缝升级为阻塞焦点模态对话界面 */
	UFUNCTION(Client, Reliable)
	void Client_UpgradeDialogueToBlockingModal(AActor* TargetNPC, FName ReasonTag);

	/** 服务端向归属客户端推送一条非阻塞即时反馈台词并同步冲突快捷选项 */
	UFUNCTION(Client, Reliable)
	void Client_ShowNonBlockingFeedbackLine(AActor* TargetNPC, const FString& LineText);

	/** 服务端通知归属客户端关闭当前 EGA 对话界面 */
	UFUNCTION(Client, Reliable)
	void Client_CloseDialogue();

	/** 服务端通知归属客户端立刻解除 NPC 对话锁定（允许 NPC 立即离场执行外勤任务），同时保留末句非阻塞气泡约 4 秒后自动淡出 */
	UFUNCTION(Client, Reliable)
	void Client_ReleaseDialogueKeepBubble(AActor* TargetNPC, const FString& FinalSpeechText, float BubbleHoldSeconds = 4.0f);

	/** EGA v4.1: 服务端向归属客户端动态注入/替换 `Shift+1/2/3` 快捷选项与可选提示条 */
	UFUNCTION(Client, Reliable)
	void Client_InjectRuntimeDialogueOptions(AActor* TargetNPC, const TArray<FString>& Options, const FString& PromptHint);

	/** EGA v4.1.2: 服务端向归属客户端注入结构化 `FEGA_QuickReplyOption` 快捷选项（保留 `SDQ_AcceptQuest:<Guid>` / `SDQ_DeclineQuest:<Guid>` 等 OptionId） */
	UFUNCTION(Client, Reliable)
	void Client_InjectStructuredDialogueOptions(
		AActor* TargetNPC,
		const TArray<FEGA_QuickReplyOption>& StructuredOptions,
		const FString& PromptHint);

	/** EGA v4.1: 服务端切换归属客户端活跃对话的阻塞/非阻塞模式及暂停/恢复状态 */
	UFUNCTION(Client, Reliable)
	void Client_SetActiveDialogueMode(AActor* TargetNPC, bool bBlockingMode, bool bPaused);

	/** EGA v4.1: 服务端强制打开镇卫盘问/警告对话会话（默认阻塞焦点并自动注入合法应对选项，保留 Shift+ 按键隔离） */
	UFUNCTION(Client, Reliable)
	void Client_ForceStartInterrogationSession(
		AActor* GuardActor,
		const FString& OpeningLine,
		const TArray<FString>& Options,
		bool bBlockingMode = true);

	/** 本地展示玩家昏迷倒计时 HUD（保留视角可转动观察四周 NPC 反应） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA|Combat")
	void UpdateLocalKnockedOutHUD(bool bKnockedOut, float RemainingSeconds = 0.0f);

	/** 玩家从原地昏迷苏醒时展示失物与肇事者追责提示（Toast + 最近摘要记录） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA|Combat")
	void ShowUnconsciousWakeUpLossToast(const TArray<FString>& LossSummaries, bool bEmergencyCottageTeleport = false);

	/** 返回最近一次昏迷苏醒时生成的失物追责摘要（供 UI 与自动化测试校验） */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|Combat")
	const FString& GetLastWakeUpLossReportSummary() const { return LastWakeUpLossReportSummary; }

	/** 服务端权威：处理冲突期紧急选项 #1（投降求饶/认罚停手） */
	UFUNCTION(Server, Reliable)
	void Server_SubmitSurrenderPlea(AActor* TargetNPC);

	/** 服务端权威：玩家超出 BreakDistance 走开非阻塞对话；警告/欠款期触发 RudeWalkAway 升级，和平期正常结束固化记忆 */
	UFUNCTION(Server, Reliable)
	void Server_NotifyWalkedOutOfNonBlockingDialogue(AActor* TargetNPC, bool bWasSeriousWarningOrDebt);

	/** 服务端权威：玩家在冲突警告期选择拒绝配合/挑衅，立即触发冲突升级 */
	UFUNCTION(Server, Reliable)
	void Server_ProvokeEscalateConflict(AActor* TargetNPC);

	/** 玩家通过快捷选项 [Shift+1] 领取已完成（ReadyToClaim）的铁匠/工匠委托订单 */
	UFUNCTION(Server, Reliable)
	void Server_ClaimOpenCraftOrder(AActor* TargetNPC);

	/** EGA v5: 玩家通过钉选快捷选项 (`EGA_AcceptProposal:<Guid>` / `EGA_RejectProposal:<Guid>`) 向服务端权威签字或拒绝双边契约提议 */
	UFUNCTION(Server, Reliable)
	void Server_RespondToCommitmentProposal(FGuid ProposalId, bool bAccept, const FString& Note);

	/** 服务端通知客户端延迟打开商店 UI（先让玩家完整阅读 NPC 回复与语音，期间可用 Shift+1 立即打开） */
	UFUNCTION(Client, Reliable)
	void Client_SchedulePendingShopOpen(AActor* ShopOwnerActor, float DelaySeconds, const FString& ActionHint);

	/** 客户端延迟到期或玩家按 Shift+1 时请求服务端打开该商户的原生 NI 商店 */
	UFUNCTION(Server, Reliable)
	void Server_ExecuteScheduledShopOpen(AActor* ShopOwnerActor);

	/** 立即触发当前等待中的商店打开请求 */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA|UI")
	bool TriggerPendingShopOpenNow();

	/** 取消当前等待中的商店打开定时器 */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA|UI")
	void CancelPendingShopOpen();

	/** 当前是否存在待打开的延迟商店请求 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	bool HasPendingShopOpen() const { return bHasPendingShopOpen && PendingShopOwnerActor.IsValid(); }

	/** 返回当前待打开商店的商户 Actor */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	AActor* GetPendingShopOwnerActor() const { return PendingShopOwnerActor.Get(); }

	/** 返回距离延迟商店自动打开的剩余秒数 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	float GetPendingShopRemainingSeconds() const;

	/** 当前是否存在因 NPC 主动结束对话而排队的优雅收起定时任务 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	bool HasPendingSelfEndDismiss() const { return bHasPendingSelfEndDismiss; }

	/** 返回当前正在展示的多步 ReAct 中间思考/核实状态提示（完成发言后自动清空） */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	const FString& GetActiveReActThinkingCue() const { return ActiveReActThinkingCue; }

	/** 本地打开阻塞焦点模态 EGA 对话面板（复用 SDQ 对话 UI） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EmbodiedAgent")
	void OpenDialogueUI(AActor* TargetNPC);

	/** 本地打开非阻塞“边走边聊”悬浮对话面板（不锁定移动与视角） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA|UI")
	void OpenNonBlockingDialogueUI(
		AActor* TargetNPC,
		const FString& OpeningLine = TEXT(""),
		bool bIsSeriousWarningOrDebt = false);

	/** 将当前活跃的非阻塞对话无缝升级为阻塞焦点模态，完整保留 TranscriptRichLines */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA|UI")
	void UpgradeDialogueToBlockingModal(FName ReasonTag = NAME_None);

	/** 本地关闭 EGA 对话面板，并向服务端发起 Hippocampus 离场记忆固化 */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EmbodiedAgent")
	void CloseDialogueUI(bool bNotifyServerConsolidate = true);

	/** 切换至商店/背包等其他模态 UI 时的无闪烁关闭（保留按 NPC 持久对话历史且不强切 GameOnly 隐藏光标） */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA|UI")
	void CloseDialogueUIForModalHandoff(bool bNotifyServerConsolidate = true);

	/** 响应非阻塞模式下的 1/2/3 快捷选项按键（0-based 索引），已处理返回 true */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA|UI")
	bool HandleNonBlockingQuickOptionKey(int32 ZeroBasedIndex);

	/** 非阻塞模式下按 Enter 切换轻量级纯 Slate 行内自由文本输入条 */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA|UI")
	void ToggleInlineFreeTextBar();

	/** 关闭行内自由文本输入条并按需恢复游戏移动输入模式 */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA|UI")
	void CloseInlineFreeTextBar(bool bRestoreGameInputMode = true);

	/** 当前本地 EGA 对话面板是否处于打开状态（非阻塞或阻塞模态任一） */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	bool IsDialogueUIOpen() const { return bDialogueUIOpen; }

	/** IsDialogueUIOpen 同义查询接口 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	bool IsDialogueOpen() const { return bDialogueUIOpen; }

	/** 当前是否处于非阻塞“边走边聊”对话模式 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	bool IsNonBlockingDialogueOpen() const
	{
		return bDialogueUIOpen && ActivePresentationMode == EEGA_DialoguePresentationMode::NonBlocking;
	}

	/** 当前是否处于阻塞焦点模态对话模式（仅此模式返回 true，用于驱动 HasActiveBridgeBlockingUI） */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	bool IsBlockingModalDialogueOpen() const
	{
		return bDialogueUIOpen && ActivePresentationMode == EEGA_DialoguePresentationMode::BlockingModal;
	}

	/** 非阻塞行内自由文本输入条当前是否展开 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	bool IsInlineFreeTextOpen() const { return bInlineFreeTextOpen; }

	/** 获取当前对话呈现模式 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	EEGA_DialoguePresentationMode GetActivePresentationMode() const { return ActivePresentationMode; }

	/** 获取当前活跃的快捷回复选项列表 */
	const TArray<FEGA_QuickReplyOption>& GetActiveQuickReplyOptions() const { return ActiveQuickReplyOptions; }

	/** EGA v4.1: 返回最近一次通过 `sdq_inject_dialogue_options` / `ForceStartInterrogationSession` 注入的选项文本 */
	const TArray<FString>& GetLastInjectedRuntimeOptions() const { return LastInjectedRuntimeOptions; }

	/** EGA v4.1: 返回最近一次注入选项附带的提示语 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	const FString& GetActiveDialogueOptionPromptHint() const { return ActiveDialogueOptionPromptHint; }

	/** EGA v4.1: 当前活跃对话是否由 `sdq_switch_dialogue_mode` 暂停 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	bool IsDialogueSessionPaused() const { return bDialogueSessionPaused; }

	/** EGA v4.1: 当前对话是否处于镇卫强制盘问/警告焦点态 */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	bool IsForcedInterrogationActive() const { return bDialogueUIOpen && bForcedInterrogationActive; }

	/** 获取当前会话渲染的对话富文本行列表（用于单轮合并校验与测试断言） */
	const TArray<FString>& GetTranscriptRichLines() const { return TranscriptRichLines; }

	/** 查询按 NPC 持久保留的对话历史（最多保留最近 30 条，不因打开商店/关闭对话而丢失） */
	const TArray<FString>* FindPersistentTranscriptForNPC(FName NPCId) const { return PersistentTranscriptByNPC.Find(NPCId); }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	int32 GetPersistentTranscriptLineCount(FName NPCId) const;

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|UI")
	TArray<FString> GetPersistentTranscriptLines(FName NPCId) const;

	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA|UI")
	void ClearPersistentTranscriptForNPC(FName NPCId);

	/** 提交一条玩家自由输入或快捷短语至当前对话中的 EGA NPC */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EmbodiedAgent")
	bool SubmitDialogueMessage(const FString& MessageText);

	/** 返回当前本地对话中的目标 NPC Actor */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EmbodiedAgent")
	AActor* GetCurrentDialogueTargetNPC() const { return CurrentDialogueNPC.Get(); }

protected:
	/** 承载阻塞模态 EGA 对话的 SDQ 对话控件类（默认指向 /SimpleDialogue_Quest/UI/Dialogue/WBP_DialogueWidget） */
	UPROPERTY(EditDefaultsOnly, Category = "OakhavenTown|EmbodiedAgent")
	TSoftClassPtr<USDQ_DialogueWidget> DialogueWidgetClass;

	/** 承载非阻塞“边走边聊” EGA 对话的 SDQ 悬浮控件类（默认指向 /SimpleDialogue_Quest/UI/Dialogue/WBP_NonBlockingDialogueWidget） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "OakhavenTown|EGA|UI")
	TSoftClassPtr<USDQ_DialogueWidget> NonBlockingDialogueWidgetClass;

	/** 非阻塞对话超出此距离（厘米）时自动关闭并通知服务端校验无视警告/离场 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "OakhavenTown|EGA|UI", meta = (ClampMin = "150.0"))
	float NonBlockingBreakDistanceCm = 450.0f;

private:
	void BindTargetNPCDelegates(AActor* TargetNPC);
	void EnsureHarnessAndDomainDelegatesBound();
	void UnbindTargetNPCDelegates();
	void UnbindDialogueWidgetDelegates();
	void HandleTargetSpeechSentence(const FString& SentenceText, EEGA_FaceEmotion Emotion, uint32 TurnSequence);
	void HandleTargetEmbodimentUpdated(const FEGA_ReplicatedEmbodimentState& EmbodimentState);
	void HandleTargetSuggestedOptionsUpdated(FName NPCId, const TArray<FString>& SuggestedOptions);
	void HandleTargetDialogueSelfEnded(FName NPCId, AActor* InitiatorActor, bool bImmediateUrgent, const FString& Reason);
	void HandleConversationReleaseRequested(AActor* SpeakerActor, AActor* InterlocutorActor, const FString& FinalSpeechText, float BubbleHoldSeconds);
	void HandleReActStepProgress(FName NPCId, FGuid ConversationId, int32 StepIndex, const FString& StatusLabel);
	void HandleSessionStateUpdated(const FEGA_PrivateDialogueSessionState& SessionState);
	void HandleExternalOptionSelected(int32 OptionIndex);
	void HandleExternalFreeTextSubmitted(const FString& SubmittedText);
	void HandleExternalCloseRequested();
	void HandleSubmittedUserMessage(const FString& RawText);
	void AppendTranscriptRichLine(const FString& RichLine);
	void RefreshTelemetryFromAgent();
	void ApplyDialogueInputMode(bool bOpen);
	void ClearDialogueOccupancyOnNPC(AActor* TargetNPC, AActor* ExpectedInterlocutor) const;
	void RebuildDynamicQuickReplyOptions(AActor* TargetNPC, const TArray<FEGA_QuickReplyOption>* ExplicitOverrideOptions = nullptr);
	void RenderActiveQuickReplyOptions();
	void StartBreakDistanceCheckTimer();
	void StopBreakDistanceCheckTimer();
	void HandleBreakDistanceCheckTick();
	void OpenInlineFreeTextBar();
	void HandleInlineFreeTextCommitted(const FText& SubmittedText, ETextCommit::Type CommitMethod);
	void ConfigureBlockingModalWidget(
		USDQ_DialogueWidget* Widget,
		AActor* TargetNPC,
		bool bPreserveExistingTranscript,
		FName UpgradeReasonTag);
	void CloseDialogueUIInternal(bool bNotifyServerConsolidate, bool bRestoreGameInputMode);
	void SyncCurrentTranscriptToPersistentCache();
	void RestorePersistentTranscriptForNPC(AActor* TargetNPC);
	void HandlePendingShopOpenTimerElapsed();
	void HandlePendingSelfEndDismissTimerElapsed();
	void CancelPendingSelfEndDismiss();
	UCB_EGAPlayerSessionComponent* ResolveTargetPlayerSessionComponent(AActor* TargetPlayer);

	TWeakObjectPtr<AActor> CurrentDialogueNPC;
	TWeakObjectPtr<AActor> ServerActiveDialogueNPC;
	TWeakObjectPtr<UEGA_AgentComponent> BoundTargetAgent;
	TWeakObjectPtr<UEGA_HarnessWorldSubsystem> BoundHarnessForReActProgress;
	FString ActiveReActThinkingCue;

	UPROPERTY(Transient)
	TObjectPtr<USDQ_DialogueWidget> ActiveDialogueWidget = nullptr;

	EEGA_DialoguePresentationMode ActivePresentationMode = EEGA_DialoguePresentationMode::NonBlocking;
	TArray<FEGA_QuickReplyOption> ActiveQuickReplyOptions;
	TArray<FEGA_QuickReplyOption> PinnedStructuredQuickOptions;
	TWeakObjectPtr<AActor> PinnedStructuredOptionsNPC;

	TSharedPtr<SWidget> InlineFreeTextWrapper;
	TSharedPtr<SEditableTextBox> InlineFreeTextBox;
	bool bInlineFreeTextOpen = false;
	double LastInlineFreeTextCloseTimeSeconds = -1.0;

	FTimerHandle BreakDistanceCheckTimerHandle;
	bool bCurrentSessionIsSeriousWarning = false;
	float ActiveSessionBreakDistanceOverrideCm = 0.0f;
	double NonBlockingSessionOpenedWorldSeconds = -100.0;
	EEGA_CombatEscalationLevel LastRenderedEscalationLevel = EEGA_CombatEscalationLevel::Peaceful;

	TArray<FString> CachedQuickPrompts;
	TArray<FString> TranscriptRichLines;
	TMap<FName, TArray<FString>> PersistentTranscriptByNPC;
	uint32 LastSpeechTurnSequence = 0;
	int32 LastSpeechTranscriptLineIndex = INDEX_NONE;
	FString LastSpeechAccumulatedText;

	FTimerHandle PendingShopOpenTimerHandle;
	TWeakObjectPtr<AActor> PendingShopOwnerActor;
	FString PendingShopActionHint;
	double PendingShopTriggerWorldSeconds = 0.0;
	bool bHasPendingShopOpen = false;
	FTimerHandle PendingSelfEndDismissTimerHandle;
	TWeakObjectPtr<AActor> PendingSelfEndTargetNPC;
	bool bHasPendingSelfEndDismiss = false;
	FDelegateHandle TargetSpeechHandle;
	FDelegateHandle TargetEmbodimentHandle;
	FDelegateHandle TargetSuggestedOptionsHandle;
	FDelegateHandle TargetDialogueSelfEndedHandle;
	FDelegateHandle ConversationReleaseRequestedHandle;
	FDelegateHandle ReActStepProgressHandle;
	FDelegateHandle LocalSessionHandle;
	FDelegateHandle ExternalOptionSelectedHandle;
	FDelegateHandle ExternalFreeTextSubmittedHandle;
	FDelegateHandle ExternalCloseRequestedHandle;
	FString LastWakeUpLossReportSummary;
	FString ActiveDialogueOptionPromptHint;
	TArray<FString> LastInjectedRuntimeOptions;
	bool bDialogueSessionPaused = false;
	bool bForcedInterrogationActive = false;
	bool bDialogueUIOpen = false;
};
