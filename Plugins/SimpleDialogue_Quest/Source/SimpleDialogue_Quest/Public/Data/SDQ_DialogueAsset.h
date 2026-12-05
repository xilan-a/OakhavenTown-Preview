// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "Types/SDQ_DialogueCondition.h"
#include "Types/SDQ_DialogueAction.h"
#include "Types/SDQ_NarrativeTypes.h"
#include "Data/SDQ_NPCDefinition.h"
#include "SDQ_DialogueAsset.generated.h"

class USDQ_QuestAsset;
class USoundBase;
class UAnimMontage;

/**
 * 表示对话节点中的单个选项。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_DialogueOption
{
	GENERATED_BODY()

	/** Stable runtime/editor identity. (Hidden from Details) */
	UPROPERTY()
	FGuid OptionGuid;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Option")
	FText OptionText;

	/** 此选项关联的任务资产（可选，DA驱动）。设置后可直观标记任务意图并在选项前显示任务徽标 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Option", meta = (ToolTip = "此选项关联的任务资产（可选）。"))
	TObjectPtr<USDQ_QuestAsset> RelatedQuestAsset;

	// 必须满足这些条件才能使此选项可见/可选。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Option", meta = (BaseStruct = "/Script/SimpleDialogue_Quest.SDQ_DialogueConditionBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> ShowConditions;

	// 启用/解锁条件：即使 ShowConditions 满足，如果这些条件未全部满足，选项置灰不可点。若留空则默认可用。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Option", meta = (BaseStruct = "/Script/SimpleDialogue_Quest.SDQ_DialogueConditionBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> EnableConditions;

	// 当置灰不可选时向玩家展示的悬浮/提示原因（例如“需要力量等级 5”）。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Option")
	FText LockedReasonText;

	// 是否记录此选项已被点击/选择过的状态（用于 UI 显示已读变色）。默认为 true。若取消勾选，则不会记录已读且不显示[已读]。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Option", meta = (DisplayName = "启用已读状态 (Track Read State)", ToolTip = "是否为此选项启用已读功能。若取消勾选，点击后不会记录已读状态，UI上也不会显示[已读]标识。"))
	bool bTrackReadState = true;

	// 选择此选项时执行的动作。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Option", meta = (BaseStruct = "/Script/SimpleDialogue_Quest.SDQ_DialogueActionBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> OnSelectActions;

	// 选择此选项时要过渡到的下一个节点的ID。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Option", meta = (GetOptions = "GetValidDialogueNodeIDs"))
	FName NextNodeID;

	/** Stable target identity populated by the SDQ authoring/migration tools. (Hidden from Details) */
	UPROPERTY()
	FGuid NextNodeGuid;
};

/**
 * 表示单个对话状态/气泡。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_DialogueNode
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid NodeGuid;

	/** 说话者 NPC 资产定义（DA驱动）。推荐优先配置，底层将自动映射解析 NPCTag */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Node")
	TObjectPtr<USDQ_NPCDefinition> NPCActorDef;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Node")
	FText DialogueText;

	// 该节点触发时播放的语音资产（可选，支持 USoundBase）
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation|Audio")
	TObjectPtr<USoundBase> VoiceSound;

	// 该节点说话者播放的蒙太奇动画（可选）
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation|Animation")
	TObjectPtr<UAnimMontage> SpeakerMontage;

	// 说话者的情绪/表情标签（驱动面部表情或姿势）
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation|Animation", meta = (Categories = "Narrative.Emotion,Emotion"))
	FGameplayTag EmotionTag;

	// 如果勾选，该节点不会显示UI，进入时会瞬间执行 OnEnterActions 并跳转到 NextNodeID 或结束。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Node")
	bool bAutoSkip = false;

	// 进入该节点时立即执行的动作（无需玩家点击选项即可执行，常用于发放奖励或打开商店界面）
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Node", meta = (BaseStruct = "/Script/SimpleDialogue_Quest.SDQ_DialogueActionBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> OnEnterActions;

	// 如果勾选，当执行到此节点时，整个对话资产将被加入黑名单，该 NPC 以后不再触发此对话。适用于任务完成后的最后一句。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Node")
	bool bMarkAssetAsPlayed = false;

	// 如果没有选项，要过渡到的下一个节点的 ID。如果为 "None"，则对话结束。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Node", meta = (GetOptions = "GetValidDialogueNodeIDs"))
	FName NextNodeID;

	UPROPERTY()
	FGuid NextNodeGuid;

	// 供玩家回应的可用选项。如果留空，当玩家点击继续时将自动使用 NextNodeID。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Node", meta = (EditCondition = "!bAutoSkip"))
	TArray<FSDQ_DialogueOption> Options;

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	int32 NodePosX = 0;

	UPROPERTY()
	int32 NodePosY = 0;

	/** Editor-only: graph node is shown in its compact form. Not present in packaged builds. */
	UPROPERTY()
	bool bEditorCollapsed = false;
#endif

	/** 获取解析后的说话人标签（从 NPCActorDef 解析） */
	FGameplayTag GetResolvedSpeakerTag() const
	{
		return IsValid(NPCActorDef) ? NPCActorDef->NPCTag : FGameplayTag();
	}
};

/**
 * 定义仅在其条件满足时才使用的动态起始节点。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_DialogueEntryPoint
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid EntryGuid;

	// 满足这些条件才能使用该入口
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Entry", meta = (BaseStruct = "/Script/SimpleDialogue_Quest.SDQ_DialogueConditionBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> Conditions;

	// 入口节点 ID
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Entry", meta = (GetOptions = "GetValidDialogueNodeIDs"))
	FName StartNodeID;

	UPROPERTY()
	FGuid StartNodeGuid;
};

UENUM(BlueprintType)
enum class ESDQ_DialogueType : uint8
{
	Daily		UMETA(DisplayName = "日常对话 (Daily)"),
	Quest		UMETA(DisplayName = "任务对话 (Quest)"),
	Function	UMETA(DisplayName = "功能对话 (Function)")
};

UENUM(BlueprintType)
enum class ESDQ_DialoguePresentationMode : uint8
{
	Blocking	UMETA(DisplayName = "Blocking"),
	NonBlocking	UMETA(DisplayName = "Non-Blocking")
};

/**
 * 包含对话交互的完整流程和调度数据的数据资产。
 */
UCLASS(BlueprintType)
class SIMPLEDIALOGUE_QUEST_API USDQ_DialogueAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	USDQ_DialogueAsset();

	/** 返回此数据资产的主资产ID */
	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

	virtual void PostLoad() override;
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;

	/** Ensures DialogueGuid / NodeGuid / OptionGuid / EntryGuid are valid and unique across runtime and editor builds. */
	void EnsureStableGuids(bool bRegenerateAll = false);

	/** Invalidates the transient NodeGuid -> NodeID reverse lookup cache. */
	void InvalidateGuidCache() const;

#if WITH_EDITOR
	DECLARE_DELEGATE_OneParam(FOnSyncDialogueTags, USDQ_DialogueAsset*);
	static FOnSyncDialogueTags OnSyncDialogueTagsDelegate;

	DECLARE_DELEGATE_RetVal_OneParam(TArray<FName>, FOnGetEditorDialogueNodeIDs, const USDQ_DialogueAsset*);
	static FOnGetEditorDialogueNodeIDs OnGetEditorDialogueNodeIDsDelegate;

	/** 一键在当前项目中注册/同步本对话相关 GameplayTag 至 DefaultGameplayTags.ini */
	UFUNCTION(CallInEditor, Category = "Tag Operations", meta = (DisplayName = "同步/注册对话标签到项目 (Register Dialogue Tags)"))
	void SyncAndRegisterDialogueTags()
	{
		if (OnSyncDialogueTagsDelegate.IsBound()) OnSyncDialogueTagsDelegate.Execute(this);
	}

	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif

	/** 对话自定义标识名（系统根据 DialogueType 使用固定前缀 "Dialogue.<Type>."，策划仅需编辑此名称部分，如 "OrderFood"） */
	UPROPERTY(EditDefaultsOnly, Category = "Tag Operations", meta = (DisplayName = "对话标识名 (Dialogue Identifier)", ToolTip = "系统已固定前缀 'Dialogue.<Type>.'（由下方的 DialogueType 决定）。在此输入自定义名称（例如 OrderFood），底层将自动拼接为 Dialogue.<Type>.OrderFood 并支持一键注册。"))
	FName DialogueIdentifier;

	/** 拼接后的完整对话标签预览（只读显示，点击注册按钮后将写入 DefaultGameplayTags.ini 并生效） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, AssetRegistrySearchable, Category = "Tag Operations", meta = (Categories = "Dialogue", DisplayName = "完整对话标签 (Resolved Tag)", ToolTip = "最终生效的完整 GameplayTag，点击注册按钮后将写入 DefaultGameplayTags.ini 并生效。"))
	FGameplayTag DialogueTag;

	/** 获取固定前缀（来自 SDQ_Tags::Dialogue::{Daily,Quest,Function}） */
	FString GetDialogueTypePrefix() const;

	/** 获取解析后的完整对话标签（根据 DialogueType 前缀与 DialogueIdentifier 自动拼接） */
	FGameplayTag GetResolvedDialogueTag() const;

	/** 获取当前有效的所有对话节点 ID 列表（供 Details 面板下拉菜单实时选择） */
	UFUNCTION()
	TArray<FName> GetValidDialogueNodeIDs() const;

	/** Returns a stable identity even before a legacy asset has been explicitly migrated. */
	FGuid GetStableDialogueGuid() const;
	FGuid ResolveNodeGuid(FName NodeID) const;
	FName ResolveNodeID(const FGuid& NodeGuid) const;
	const FSDQ_DialogueNode* FindNodeByGuid(const FGuid& NodeGuid) const;
	FGuid ResolveOptionGuid(FName NodeID, int32 OptionIndex) const;
	int32 ResolveOptionIndex(FName NodeID, const FGuid& OptionGuid) const;

	UPROPERTY()
	FGuid DialogueGuid;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Dialogue Info")
	ESDQ_DialogueMemoryScope MemoryScope = ESDQ_DialogueMemoryScope::PerPlayer;

	// 用于在编辑器中直观标识当前对话的类型，方便策划管理
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Dialogue Info", meta = (ToolTip = "对话用途分类。只影响策划筛选和阅读，不会改变播放方式。"))
	ESDQ_DialogueType DialogueType = ESDQ_DialogueType::Quest;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Dialogue Info", meta = (ToolTip = "对话呈现方式。Blocking 会锁定玩家操作；Non-Blocking 只显示底部一行字幕，玩家仍可移动，出现选项时用 1/2/3 选择。"))
	ESDQ_DialoguePresentationMode PresentationMode = ESDQ_DialoguePresentationMode::Blocking;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Dialogue Info|NonBlocking", meta = (EditCondition = "PresentationMode == ESDQ_DialoguePresentationMode::NonBlocking", ClampMin = "100.0", Units = "cm", ToolTip = "非阻塞对话中断距离。玩家离说话 NPC 超过这个距离后，对话暂停并隐藏当前输入状态。"))
	float NonBlockingBreakDistance = 800.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Dialogue Info|NonBlocking", meta = (EditCondition = "PresentationMode == ESDQ_DialoguePresentationMode::NonBlocking", ClampMin = "100.0", Units = "cm", ToolTip = "非阻塞对话恢复距离。玩家重新靠近到这个距离内时，会显示恢复文本并继续后续对话。必须小于或等于中断距离。"))
	float NonBlockingResumeDistance = 650.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Dialogue Info|NonBlocking", meta = (EditCondition = "PresentationMode == ESDQ_DialoguePresentationMode::NonBlocking", ClampMin = "0.1", Units = "s", ToolTip = "没有选项的非阻塞节点自动继续等待时间。用于 NPC 一边走一边说的连续台词。"))
	float NonBlockingAutoAdvanceDelay = 2.5f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Dialogue Info|NonBlocking", meta = (EditCondition = "PresentationMode == ESDQ_DialoguePresentationMode::NonBlocking", ClampMin = "1", ClampMax = "3", ToolTip = "非阻塞对话最多显示几个选项。当前输入只支持 1/2/3，建议固定为 3。"))
	int32 NonBlockingMaxOptions = 3;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Dialogue Info|NonBlocking", meta = (EditCondition = "PresentationMode == ESDQ_DialoguePresentationMode::NonBlocking", ToolTip = "玩家离开后再次靠近时显示的一句恢复台词，例如：哦，我们刚才说到哪儿来着。"))
	FText NonBlockingResumeText = NSLOCTEXT("SDQ_Dialogue", "NonBlockingResumeText", "Where were we?");

	// 调度优先级。较高的值优先。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Dialogue Info")
	int32 Priority = 0;

	// 如果勾选，该对话在被该 NPC 触发过一次后，将永久不再进入候选池（按 MemoryScope 归属）。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Dialogue Info")
	bool bPlayOnce = false;

	// 是否为本对话的所有选项启用已读变色功能。若取消勾选，本对话中的所有选项均不显示[已读]标识并不记录已读。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Dialogue Info|Options", meta = (DisplayName = "启用选项已读状态 (Enable Option Read State)", ToolTip = "是否为本对话的所有选项启用已读变色功能。若取消勾选，本对话中的所有选项均不显示[已读]标识并不记录已读。"))
	bool bEnableOptionReadState = true;

	// 使此对话作为选项可用所需的条件。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Dialogue Info", meta = (BaseStruct = "/Script/SimpleDialogue_Quest.SDQ_DialogueConditionBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> AvailabilityConditions;

	// 是否启用多入口随机抽取（适用于配置了多条无关联闲聊的日常对话集合）
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Graph")
	bool bRandomizeStartNode = false;

	// 如果启用了随机入口，将从该数组中随机抽取一个作为 StartNode
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Graph", meta = (EditCondition = "bRandomizeStartNode", GetOptions = "GetValidDialogueNodeIDs"))
	TArray<FName> RandomStartNodeIDs;

	// 触发此对话时要从其开始的节点 ID（如果不随机）。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Graph", meta = (EditCondition = "!bRandomizeStartNode", GetOptions = "GetValidDialogueNodeIDs"))
	FName StartNodeID;

	// 动态条件入口。按顺序评估，使用第一个所有条件均满足的入口点。
	// 非常适合把一个任务的不同阶段全写在一个 Asset 里，通过条件指定不同的起点。如果都不满足，则回退到 StartNodeID。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Graph", meta = (EditCondition = "!bRandomizeStartNode"))
	TArray<FSDQ_DialogueEntryPoint> ConditionalStartNodes;

	// 所有对话节点的映射，可通过其唯一 ID 访问。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Graph")
	TMap<FName, FSDQ_DialogueNode> GraphNodes;

#if WITH_EDITORONLY_DATA
	/** 编辑器图表注释框数据（图编辑器中按 C 键创建，保存时自动持久化） */
	UPROPERTY()
	TArray<FSDQ_GraphCommentData> EditorComments;
#endif

private:
	void EnsureNodeGuidCache() const;

	mutable TMap<FGuid, FName> CachedNodeGuidToID;
	mutable int32 CachedGraphNodeCount = INDEX_NONE;
	mutable bool bNodeGuidCacheDirty = true;
};
