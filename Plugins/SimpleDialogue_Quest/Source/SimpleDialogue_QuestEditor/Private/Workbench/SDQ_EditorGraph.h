#pragma once

#include "Data/SDQ_DialogueAsset.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "Types/SDQ_QuestTypes.h"
#include "Data/SDQ_NPCDefinition.h"

#include "SDQ_EditorGraph.generated.h"

UENUM()
enum class ESDQ_EditorGraphKind : uint8
{
	Dialogue,
	Quest
};

UCLASS(Transient)
class USDQ_EditorGraph final : public UEdGraph
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient)
	ESDQ_EditorGraphKind GraphKind = ESDQ_EditorGraphKind::Dialogue;

	UPROPERTY(Transient)
	TWeakObjectPtr<UObject> SourceAsset;
};

UCLASS(Transient)
class USDQ_EditorGraphNode final : public UEdGraphNode
{
	GENERATED_BODY()

public:
	static const FName InputPinName;
	static const FName NextPinName;
	static const FName TimeoutPinName;

	void InitializeDialogueNode(FName InNodeID, const FSDQ_DialogueNode& InData, const FGuid& InStableGuid);
	void InitializeQuestNode(FGameplayTag InStageTag, const FSDQ_QuestStageDef& InData, const FGuid& InStableGuid);
	void InitializeNewNode(ESDQ_EditorGraphKind InGraphKind);

	FSDQ_DialogueNode BuildDialogueNode() const;
	FSDQ_QuestStageDef BuildQuestStage() const;
	void AcceptSavedDialogueNode(FName InNodeID, const FSDQ_DialogueNode& InData);
	void AcceptSavedQuestNode(FGameplayTag InStageTag, const FSDQ_QuestStageDef& InData);

	FName GetOriginalDialogueNodeID() const;
	FGameplayTag GetOriginalQuestStageTag() const;
	FName GetLoadedStageIdentifier() const { return LoadedStageIdentifier; }
	UEdGraphPin* FindOptionPin(const FGuid& OptionGuid) const;
	UEdGraphPin* FindTransitionPin(const FGuid& TransitionGuid) const;
	UEdGraphPin* GetInputPin() const;
	UEdGraphPin* GetNextPin() const;
	UEdGraphPin* GetTimeoutPin() const;
	void RefreshLocalizedPinNames();

	virtual void AllocateDefaultPins() override;
	virtual void ReconstructNode() override;
	virtual void PostPlacedNewNode() override;
	virtual void PostPasteNode() override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void AutowireNewNode(UEdGraphPin* FromPin) override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FText GetTooltipText() const override;
	virtual bool CanUserDeleteNode() const override;
	virtual void PinConnectionListChanged(UEdGraphPin* Pin) override;
	virtual void OnRenameNode(const FString& NewName) override;

	void SetAsDefaultEntry();
	void AddDialogueOption();
	void RemoveDialogueOption(int32 OptionIndex);
	void AddQuestTransition();
	void RemoveQuestTransition(int32 TransitionIndex);
	void RemovePinByObject(UEdGraphPin* Pin);
	void RemovePinByName(FName PinName);

	/** 计算该节点在当前任务前缀下的唯一规范期望阶段标签字符串（纯只读、无副作用） */
	FString ComputeDesiredStageTagString(const FString& QuestPrefix, int32 AutoIndex, int32 TerminalOccurrenceIndex = 1) const;

	/** 根据任务资产设置与节点状态自动生成规范的分层阶段 GameplayTag */
	FGameplayTag ResolveAutoStageTag(const class USDQ_QuestAsset* QuestAsset, int32 AutoIndex) const;

	/** 获取当前编辑图表中所有有效的对话节点 ID 列表（供节点 Details 面板中的选项下拉菜单点选） */
	UFUNCTION()
	TArray<FName> GetValidDialogueNodeIDs() const;

	UPROPERTY()
	ESDQ_EditorGraphKind GraphKind = ESDQ_EditorGraphKind::Dialogue;

	UPROPERTY()
	FGuid ModelGuid;

	/** Dialogue default entry or quest initial stage. Only one node may be selected. */
	UPROPERTY(EditAnywhere, Category = "Flow")
	bool bDefaultEntry = false;

	/** Editor-only: the node is drawn in its compact form. Persisted on the asset node data (editor-only field). */
	UPROPERTY()
	bool bEditorCollapsed = false;

	UPROPERTY(EditAnywhere, Category = "Dialogue", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Dialogue", EditConditionHides))
	FName DialogueNodeID;

	/** 说话者 NPC 资产定义（DA驱动）。推荐优先配置，底层将自动映射解析 NPCTag */
	UPROPERTY(EditAnywhere, Category = "Dialogue", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Dialogue", EditConditionHides))
	TObjectPtr<USDQ_NPCDefinition> NPCDef;

	UPROPERTY(EditAnywhere, Category = "Dialogue", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Dialogue", EditConditionHides))
	FText DialogueText;

	/** 该节点触发时播放的语音资产（可选，支持 USoundBase） */
	UPROPERTY(EditAnywhere, Category = "Presentation|Audio", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Dialogue", EditConditionHides))
	TObjectPtr<USoundBase> VoiceSound;

	/** 该节点说话者播放的蒙太奇动画（可选） */
	UPROPERTY(EditAnywhere, Category = "Presentation|Animation", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Dialogue", EditConditionHides))
	TObjectPtr<UAnimMontage> SpeakerMontage;

	/** 说话者的情绪/表情标签（驱动面部表情或姿势） */
	UPROPERTY(EditAnywhere, Category = "Presentation|Animation", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Dialogue", EditConditionHides, Categories = "Narrative.Emotion,Emotion"))
	FGameplayTag EmotionTag;

	UPROPERTY(EditAnywhere, Category = "Dialogue", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Dialogue", EditConditionHides))
	bool bAutoSkip = false;

	UPROPERTY(EditAnywhere, Category = "Dialogue", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Dialogue", EditConditionHides, BaseStruct = "/Script/SimpleDialogue_Quest.SDQ_DialogueActionBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> DialogueOnEnterActions;

	UPROPERTY(EditAnywhere, Category = "Dialogue", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Dialogue", EditConditionHides))
	bool bMarkAssetAsPlayed = false;

	UPROPERTY(EditAnywhere, Category = "Dialogue", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Dialogue", EditConditionHides))
	TArray<FSDQ_DialogueOption> DialogueOptions;

	/** 阶段简短别名（可选，如 GatherOre）。留空时系统将按节点流顺序自动编号命名为 Node1、Node2... */
	UPROPERTY(EditAnywhere, Category = "Quest", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides, ToolTip = "阶段简短别名（可选）。留空时系统将自动生成 Node1、Node2 等规范编号。"))
	FName StageIdentifier;

	/** 该阶段的 GameplayTag（由系统根据任务类型、任务名、阶段类型与别名自动计算生成，底层自动同步与注册） */
	UPROPERTY(VisibleAnywhere, Category = "Quest", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides, Categories = "Quest.Main,Quest.Side,Quest.Stage", ToolTip = "该阶段的 GameplayTag（只读显示当前生成的最终完整标签，无需策划手动配置）。"))
	FGameplayTag QuestStageTag;

	UPROPERTY(EditAnywhere, Category = "Quest", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides))
	ESDQ_QuestState QuestStateIfReached = ESDQ_QuestState::Active;

	/** 是否允许在前面阶段尚未完成时，若玩家直接触发了本阶段的目标，自动跨阶段顺向跳步至本阶段 */
	UPROPERTY(EditAnywhere, Category = "Quest", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides))
	bool bAllowOutOfOrderSkipToStage = false;

	/** 该阶段关注的目标 NPC 资产定义（DA驱动，如需要寻找、复命或交互的 NPC） */
	UPROPERTY(EditAnywhere, Category = "Quest", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides))
	TObjectPtr<USDQ_NPCDefinition> StageTargetNPC;

	UPROPERTY(EditAnywhere, Category = "Quest", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides))
	FText ShortDirective;

	UPROPERTY(EditAnywhere, Category = "Quest", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides))
	FText StageJournalAddendum;

	UPROPERTY(EditAnywhere, Category = "Quest", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides))
	FText StageCompletedJournalAddendum;

	UPROPERTY(EditAnywhere, Category = "Quest", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides))
	bool bReplaceStartTextWithCompletedText = true;

	UPROPERTY(EditAnywhere, Category = "Quest", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides, BaseStruct = "/Script/SimpleDialogue_Quest.SDQ_DialogueActionBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> QuestOnEnterActions;

	UPROPERTY(EditAnywhere, Instanced, Category = "Quest", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides))
	TArray<TObjectPtr<class USDQ_QuestObjective>> QuestObjectives;

	UPROPERTY(EditAnywhere, Category = "Quest", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides))
	TArray<FSDQ_QuestTransition> QuestTransitions;

	UPROPERTY(EditAnywhere, Category = "Quest", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides, BaseStruct = "/Script/SimpleDialogue_Quest.SDQ_DialogueConditionBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> QuestFailureConditions;

	UPROPERTY(EditAnywhere, Category = "Quest", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides, ClampMin = "0.0", Units = "s"))
	float TimeLimit = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Quest|Map Tracking", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides))
	bool bQuestSearchArea = false;

	UPROPERTY(EditAnywhere, Category = "Quest|Map Tracking", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides))
	TArray<FVector> QuestPOILocations;

	/** 地图追踪目标 NPC 列表（DA驱动）。推荐优先配置，底层将自动解析并同步到地图追踪系统 */
	UPROPERTY(EditAnywhere, Category = "Quest|Map Tracking", meta = (EditCondition = "GraphKind == ESDQ_EditorGraphKind::Quest", EditConditionHides))
	TArray<TObjectPtr<USDQ_NPCDefinition>> QuestPOINPCs;

private:
	static FName MakeGuidPinName(FName Prefix, const FGuid& Guid);
	void EnsureModelGuids();

	UPROPERTY(Transient)
	FName OriginalDialogueNodeID;

	UPROPERTY(Transient, meta = (Categories = "Quest.Main,Quest.Side,Quest.Stage"))
	FGameplayTag OriginalQuestStageTag;

	UPROPERTY(Transient)
	FName LoadedStageIdentifier;

	UPROPERTY(Transient)
	FSDQ_DialogueNode DialogueSnapshot;

	UPROPERTY(Transient)
	FSDQ_QuestStageDef QuestSnapshot;
};
