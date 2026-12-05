// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Types/SDQ_NarrativeTypes.h"
#include "GameplayTagContainer.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Solvers/SDQ_ItemAssetHelpers.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/Object.h"
#include "SDQ_DialogueAction.generated.h"

/**
 * 所有对话动作的基础结构体。
 * 与 FInstancedStruct 一起使用，以在数据资产中提供多态动作。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_DialogueActionBase
{
	GENERATED_BODY()

	FSDQ_DialogueActionBase() = default;
	virtual ~FSDQ_DialogueActionBase() = default;

	/** Per-instance failure handling visible to designers for every action type. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action")
	ESDQ_ActionFailurePolicy FailurePolicy = ESDQ_ActionFailurePolicy::SkipAndContinue;

	/** External actions default to owning-client actions unless they explicitly opt in. */
	virtual ESDQ_ActionExecutionDomain GetExecutionDomain() const
	{
		return ESDQ_ActionExecutionDomain::OwningClient;
	}

	/** Side-effect-free validation executed for the whole batch before any action runs. */
	virtual bool CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const;

	/** Strongly typed execution entry. */
	virtual bool ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const;
};

/**
 * 一个在屏幕上打印日志消息的简单动作。可用于测试。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Action_PrintLog : public FSDQ_DialogueActionBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action")
	FString MessageToPrint = TEXT("Default Print Message");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action")
	FColor TextColor = FColor::Yellow;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Action")
	float Duration = 5.0f;

	virtual bool ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
};

/**
 * 修改特定 NPC 好感度的动作。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Action_AddRelationship : public FSDQ_DialogueActionBase
{
	GENERATED_BODY()

	FSDQ_Action_AddRelationship()
		: Amount(5)
	{
		FailurePolicy = ESDQ_ActionFailurePolicy::AbortBatch;
	}

	/** 目标 NPC 资产定义（DA驱动）。推荐优先配置，底层将自动解析主 NPCTag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Relationship")
	TObjectPtr<USDQ_NPCDefinition> NPCDef;

	/** 要添加到的好感度数量（可以是负数） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Relationship")
	int32 Amount;

	FGameplayTag GetResolvedNPCTag() const;

	virtual ESDQ_ActionExecutionDomain GetExecutionDomain() const override { return ESDQ_ActionExecutionDomain::Authority; }
	virtual bool CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
	virtual bool ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
};

/**
 * 直接设置特定 NPC 好感度的动作。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Action_SetRelationship : public FSDQ_DialogueActionBase
{
	GENERATED_BODY()

	FSDQ_Action_SetRelationship()
		: NewValue(0)
	{
		FailurePolicy = ESDQ_ActionFailurePolicy::AbortBatch;
	}

	/** 目标 NPC 资产定义（DA驱动）。推荐优先配置，底层将自动解析主 NPCTag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Relationship")
	TObjectPtr<USDQ_NPCDefinition> NPCDef;

	/** 要设置的好感度数值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Relationship")
	int32 NewValue;

	FGameplayTag GetResolvedNPCTag() const;

	virtual ESDQ_ActionExecutionDomain GetExecutionDomain() const override { return ESDQ_ActionExecutionDomain::Authority; }
	virtual bool CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
	virtual bool ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
};

/**
 * 将物品给予目标背包的动作。
 * 注意：通过 ISDQ_NarrativeInventoryInterface 解耦。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Action_GiveItem : public FSDQ_DialogueActionBase
{
	GENERATED_BODY()

	FSDQ_Action_GiveItem()
		: Target(ESDQ_InventoryTarget::Player)
		, Count(1)
	{
		FailurePolicy = ESDQ_ActionFailurePolicy::AbortBatch;
	}

	/** 谁接收该物品 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	ESDQ_InventoryTarget Target;

	/** 物品定义资产（DA驱动）。推荐优先配置，底层自动关联对应 ItemTag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	TObjectPtr<UPrimaryDataAsset> ItemDef;

	/** 给予的数量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	int32 Count;

	FGameplayTag GetResolvedItemTag() const;

	virtual ESDQ_ActionExecutionDomain GetExecutionDomain() const override { return ESDQ_ActionExecutionDomain::Authority; }
	virtual bool CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
	virtual bool ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
};

/**
 * 从目标背包中移除物品的动作。
 * 注意：通过 ISDQ_NarrativeInventoryInterface 解耦。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Action_RemoveItem : public FSDQ_DialogueActionBase
{
	GENERATED_BODY()

	FSDQ_Action_RemoveItem()
		: Target(ESDQ_InventoryTarget::Player)
		, Count(1)
	{
		FailurePolicy = ESDQ_ActionFailurePolicy::AbortBatch;
	}

	/** 谁失去该物品 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	ESDQ_InventoryTarget Target;

	/** 物品定义资产（DA驱动）。推荐优先配置，底层自动关联对应 ItemTag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	TObjectPtr<UPrimaryDataAsset> ItemDef;

	/** 移除的数量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	int32 Count;

	FGameplayTag GetResolvedItemTag() const;

	virtual ESDQ_ActionExecutionDomain GetExecutionDomain() const override { return ESDQ_ActionExecutionDomain::Authority; }
	virtual bool CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
	virtual bool ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
};

/**
 * 在目标背包中增加或减少货币的动作。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Action_MoneyModifier : public FSDQ_DialogueActionBase
{
	GENERATED_BODY()

	FSDQ_Action_MoneyModifier()
		: Target(ESDQ_InventoryTarget::Player)
		, Amount(0)
	{
		FailurePolicy = ESDQ_ActionFailurePolicy::AbortBatch;
	}

	/** 谁接收货币修改 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	ESDQ_InventoryTarget Target;

	/** 正值增加货币；负值减少货币。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	int32 Amount;

	virtual ESDQ_ActionExecutionDomain GetExecutionDomain() const override { return ESDQ_ActionExecutionDomain::Authority; }
	virtual bool CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
	virtual bool ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
};

class USDQ_QuestAsset;

/**
 * 接受/开始任务的动作。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Action_StartQuest : public FSDQ_DialogueActionBase
{
	GENERATED_BODY()

	FSDQ_Action_StartQuest() : bIsGlobalQuest(false) { FailurePolicy = ESDQ_ActionFailurePolicy::AbortBatch; }

	/** 要开始的任务 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest")
	TObjectPtr<USDQ_QuestAsset> QuestAsset;

	/** 如果为 true，则通过 WorldQuestComponent 开始。如果为 false，则通过 PlayerQuestComponent 开始。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest")
	bool bIsGlobalQuest;

	virtual ESDQ_ActionExecutionDomain GetExecutionDomain() const override { return ESDQ_ActionExecutionDomain::Authority; }
	virtual bool CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
	virtual bool ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
};

/**
 * 强制将任务推进到特定阶段的动作。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Action_ChangeQuestStage : public FSDQ_DialogueActionBase
{
	GENERATED_BODY()

	FSDQ_Action_ChangeQuestStage() : bIsGlobalQuest(false) { FailurePolicy = ESDQ_ActionFailurePolicy::AbortBatch; }

	/** 要修改的任务 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest")
	TObjectPtr<USDQ_QuestAsset> QuestAsset;

	/** 目标阶段标签 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest", meta = (Categories = "Quest.Main,Quest.Side,Quest.Stage"))
	FGameplayTag NewStageTag;

	/** 如果为 true，则目标为 WorldQuestComponent。如果为 false，则目标为 PlayerQuestComponent。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest")
	bool bIsGlobalQuest;

	virtual ESDQ_ActionExecutionDomain GetExecutionDomain() const override { return ESDQ_ActionExecutionDomain::Authority; }
	virtual bool CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
	virtual bool ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
};

/**
 * 在当前对话所有者上打开商店界面的动作。
 * 所有者可以是 NPC，或者是具有 NI_ShopInteractionComponent 和
 * NI_InventoryBaseComponent 的任何 Actor。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Action_OpenShop : public FSDQ_DialogueActionBase
{
	GENERATED_BODY()

	FSDQ_Action_OpenShop()
		: bCloseDialogueBeforeOpening(true)
		, bRequireShopComponent(false)
	{}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shop")
	bool bCloseDialogueBeforeOpening;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shop",
		meta = (DisplayName = "Require Shop Interaction Component"))
	bool bRequireShopComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Shop",
		meta = (DisplayName = "Shop Interaction Component Name"))
	FName ShopComponentName;

	virtual bool CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
	virtual bool ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
};

/**
 * 设置或清除叙事黑板 Flag 的动作。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Action_SetNarrativeFlag : public FSDQ_DialogueActionBase
{
	GENERATED_BODY()

	FSDQ_Action_SetNarrativeFlag()
		: bValue(true)
		, Scope(ESDQ_QuestScope::Personal)
	{
		FailurePolicy = ESDQ_ActionFailurePolicy::SkipAndContinue;
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard", meta = (Categories = "Narrative,Story,Blackboard,Flag"))
	FGameplayTag FlagTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard")
	bool bValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard")
	ESDQ_QuestScope Scope;

	virtual ESDQ_ActionExecutionDomain GetExecutionDomain() const override { return ESDQ_ActionExecutionDomain::Authority; }
	virtual bool CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
	virtual bool ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
};

/**
 * 增减叙事黑板整型数值的动作。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Action_ModifyNarrativeInt : public FSDQ_DialogueActionBase
{
	GENERATED_BODY()

	FSDQ_Action_ModifyNarrativeInt()
		: Delta(1)
		, Scope(ESDQ_QuestScope::Personal)
	{
		FailurePolicy = ESDQ_ActionFailurePolicy::SkipAndContinue;
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard", meta = (Categories = "Narrative,Story,Blackboard,Flag"))
	FGameplayTag IntTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard")
	int32 Delta;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard")
	ESDQ_QuestScope Scope;

	virtual ESDQ_ActionExecutionDomain GetExecutionDomain() const override { return ESDQ_ActionExecutionDomain::Authority; }
	virtual bool CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
	virtual bool ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
};

/**
 * 直接设置叙事黑板整型数值的动作。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Action_SetNarrativeInt : public FSDQ_DialogueActionBase
{
	GENERATED_BODY()

	FSDQ_Action_SetNarrativeInt()
		: Value(0)
		, Scope(ESDQ_QuestScope::Personal)
	{
		FailurePolicy = ESDQ_ActionFailurePolicy::SkipAndContinue;
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard", meta = (Categories = "Narrative,Story,Blackboard,Flag"))
	FGameplayTag IntTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard")
	int32 Value;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard")
	ESDQ_QuestScope Scope;

	virtual ESDQ_ActionExecutionDomain GetExecutionDomain() const override { return ESDQ_ActionExecutionDomain::Authority; }
	virtual bool CanExecuteAction(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
	virtual bool ExecuteActionWithContext(const FSDQ_NarrativeExecutionContext& Context, FText& OutFailureReason) const override;
};

USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_ActionBatchResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Narrative|Action")
	bool bSucceeded = true;

	UPROPERTY(BlueprintReadOnly, Category = "Narrative|Action")
	int32 ExecutedCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Narrative|Action")
	int32 SkippedCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Narrative|Action")
	FText FailureReason;
};

/** Executes one domain of a batch with a complete cumulative preflight pass and compensating rollback. */
SIMPLEDIALOGUE_QUEST_API FSDQ_ActionBatchResult SDQ_ExecuteActionBatch(
	const TArray<FInstancedStruct>& Actions,
	const FSDQ_NarrativeExecutionContext& Context,
	ESDQ_ActionExecutionDomain Domain);
