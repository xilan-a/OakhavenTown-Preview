// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/Texture2D.h"
#include "GameplayTagContainer.h"
#include "Types/SDQ_QuestTypes.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Solvers/SDQ_ItemAssetHelpers.h"
#include "SDQ_QuestAsset.generated.h"

USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_QuestItemReward
{
	GENERATED_BODY()

	/** 奖励的物品定义资产（DA驱动） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reward")
	TObjectPtr<UPrimaryDataAsset> ItemDef;

	/** 奖励数量 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Reward", meta = (ClampMin = "1"))
	int32 Quantity = 1;

	FGameplayTag GetResolvedItemTag() const
	{
		return SDQ::ItemAssetHelpers::ResolveItemTag(ItemDef);
	}
};

UENUM(BlueprintType)
enum class ESDQ_QuestLineType : uint8
{
	Main	UMETA(DisplayName = "主线任务 (Main)"),
	Side	UMETA(DisplayName = "支线任务 (Side)")
};

/**
 * 包含单个任务完整流程图的数据资产。
 */
UCLASS(BlueprintType)
class SIMPLEDIALOGUE_QUEST_API USDQ_QuestAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	USDQ_QuestAsset();

	/** 返回此数据资产的主资产ID */
	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;
	virtual void PostLoad() override;

#if WITH_EDITOR
	DECLARE_DELEGATE_OneParam(FOnSyncQuestTags, USDQ_QuestAsset*);
	static FOnSyncQuestTags OnSyncQuestTagsDelegate;

	/** 一键在当前项目中注册/同步本任务所有 GameplayTag（包括主任务标签与所有阶段标签）至 DefaultGameplayTags.ini */
	UFUNCTION(CallInEditor, Category = "Tag Operations", meta = (DisplayName = "同步/注册任务标签到项目 (Register Quest Tags)"))
	void SyncAndRegisterQuestTags()
	{
		if (OnSyncQuestTagsDelegate.IsBound()) OnSyncQuestTagsDelegate.Execute(this);
	}

	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif

	void EnsureStableGuids(bool bRegenerateAll = false);

	FGuid GetStableQuestGuid() const;
	FGuid ResolveStageGuid(FGameplayTag StageTag) const;
	FGameplayTag ResolveStageTag(const FGuid& StageGuid) const;
	const FSDQ_QuestStageDef* FindStageByGuid(const FGuid& StageGuid) const;

	/** 获取解析后的任务标签（优先使用 QuestLineType 与 QuestIdentifier 组合，留空时回退 QuestTag） */
	FGameplayTag GetResolvedQuestTag() const;

	UPROPERTY()
	FGuid QuestGuid;

	/** 任务线类型（主线/支线），用于自动构造规范的分层 GameplayTag */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Identity")
	ESDQ_QuestLineType QuestLineType = ESDQ_QuestLineType::Main;

	/** 任务自定义标识名（例如 RepairForge），与任务线类型拼接生成规范的 Quest.Main.RepairForge 标签 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Identity", meta = (ToolTip = "任务自定义标识名（例如 RepairForge）。系统将自动将其拼接为 Quest.Main.RepairForge 或 Quest.Side.RepairForge。"))
	FName QuestIdentifier;

	/** 标识此任务的唯一标签（底层序列化及解析结果，自动根据 QuestLineType 与 QuestIdentifier 生成） */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, AssetRegistrySearchable, Category = "Identity", meta = (Categories = "Quest"))
	FGameplayTag QuestTag;

	/** 任务日志的显示名称 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Narrative")
	FText QuestName;

	/** 解释任务背景的初始描述 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Narrative")
	FText BaseDescription;

	/** 任务委托人（发布者 NPC 资产定义，DA驱动） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Characters")
	TObjectPtr<USDQ_NPCDefinition> QuestGiverNPC;

	/** 任务交付人（完成交付 NPC 资产定义，DA驱动） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Characters")
	TObjectPtr<USDQ_NPCDefinition> QuestTurnInNPC;

	/** 前置任务要求（DA驱动，接取此前必须已完成这些任务资产） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Prerequisites")
	TArray<TObjectPtr<USDQ_QuestAsset>> PrerequisiteQuests;

	/** 任务完成奖励物品列表（DA驱动） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rewards")
	TArray<FSDQ_QuestItemReward> ItemRewards;

	/** 任务专属图标（用于在节点图表胶囊与资产选择器中直观识别，如任务卷轴、徽章） */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Visual")
	TSoftObjectPtr<UTexture2D> Icon;

	/** 获取解析后的任务图标贴图 */
	UTexture2D* GetResolvedIcon() const
	{
		if (!Icon.IsNull()) return Icon.LoadSynchronous();
		return nullptr;
	}

	TSoftObjectPtr<UTexture2D> GetIconSoftPtr() const { return Icon; }

	/** 首次接受此任务时要跳转的阶段标签 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flow", meta = (Categories = "Quest.Main,Quest.Side,Quest.Stage"))
	FGameplayTag InitialStageTag;

	UPROPERTY()
	FGuid InitialStageGuid;

	/** 基于叙事事件评估的全局过渡。适用于跳过阶段（例如，直接找到凶手）。在阶段局部过渡之前进行评估。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flow")
	TArray<FSDQ_QuestTransition> GlobalTransitions;

	/** 如果全部满足，则任务立即失败的全局条件。在其他过渡之前进行评估。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flow", meta = (BaseStruct = "/Script/SimpleDialogue_Quest.SDQ_DialogueConditionBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> GlobalFailureConditions;

	/** 此任务图中所有可能阶段（节点）的集合。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Flow", meta = (Categories = "Quest.Main,Quest.Side,Quest.Stage"))
	TMap<FGameplayTag, FSDQ_QuestStageDef> Stages;

#if WITH_EDITORONLY_DATA
	/** 编辑器图表注释框数据（图编辑器中按 C 键创建，保存时自动持久化） */
	UPROPERTY()
	TArray<FSDQ_GraphCommentData> EditorComments;
#endif
};
