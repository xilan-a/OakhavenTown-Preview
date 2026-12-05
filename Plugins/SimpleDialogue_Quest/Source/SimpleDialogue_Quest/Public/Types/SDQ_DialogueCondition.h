// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Types/SDQ_NarrativeTypes.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "Interfaces/SDQ_NarrativeInventoryInterface.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Solvers/SDQ_ItemAssetHelpers.h"
#include "Types/SDQ_QuestState.h"
#include "SDQ_DialogueCondition.generated.h"

/**
 * 所有对话条件的基础结构体。
 * 与 FInstancedStruct 一起使用，以在数据资产中提供多态条件。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_DialogueConditionBase
{
	GENERATED_BODY()

	FSDQ_DialogueConditionBase() = default;
	virtual ~FSDQ_DialogueConditionBase() = default;

	/** 如果为true，则反转条件的判断结果 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Condition")
	bool bInverseCondition = false;

	/**
	 * 校验条件的静态配置是否完整有效（如 Tag/资产已填写）。
	 * 配置无效时 IsSatisfied() 将告警并直接返回 false，不受 bInverseCondition 取反影响。
	 */
	virtual bool IsConfigurationValid() const { return true; }

	/**
	 * 评估此条件是否满足。
	 * @param Context - 用于评估条件的强类型叙事上下文。
	 * @return 如果条件满足则返回 true。
	 */
	bool IsSatisfied(const FSDQ_NarrativeExecutionContext& Context) const;

protected:
	virtual bool EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const
	{
		return true;
	}
};

/**
 * 条件中使用的常见比较运算符
 */
UENUM(BlueprintType)
enum class ESDQ_CompareOp : uint8
{
	EqualTo UMETA(DisplayName = "等于 (==)"),
	NotEqualTo UMETA(DisplayName = "不等于 (!=)"),
	GreaterThan UMETA(DisplayName = "大于 (>)"),
	GreaterThanOrEqualTo UMETA(DisplayName = "大于等于 (>=)"),
	LessThan UMETA(DisplayName = "小于 (<)"),
	LessThanOrEqualTo UMETA(DisplayName = "小于等于 (<=)")
};

/**
 * 检查 NPC 好感度值的条件。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Condition_Relationship : public FSDQ_DialogueConditionBase
{
	GENERATED_BODY()

public:
	FSDQ_Condition_Relationship()
		: RequiredValue(0)
		, CompareOp(ESDQ_CompareOp::GreaterThanOrEqualTo)
	{}

	/** 目标 NPC 资产定义（DA驱动）。推荐优先配置，底层将自动解析主 NPCTag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Relationship")
	TObjectPtr<USDQ_NPCDefinition> NPCDef;

	/** 要比较的值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Relationship")
	int32 RequiredValue;

	/** 如何将当前好感度与所需值进行比较 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Relationship")
	ESDQ_CompareOp CompareOp;

	FGameplayTag GetResolvedNPCTag() const;

	virtual bool IsConfigurationValid() const override;

protected:
	virtual bool EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const override;
};

class USDQ_QuestAsset;

/**
 * 检查任务当前阶段的所有目标是否已完成的条件。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Condition_StageObjectivesComplete : public FSDQ_DialogueConditionBase
{
	GENERATED_BODY()

public:
	/** 要检查的任务 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest")
	TObjectPtr<USDQ_QuestAsset> QuestAsset;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest")
	ESDQ_QuestScope Scope = ESDQ_QuestScope::Personal;

	virtual bool IsConfigurationValid() const override;

protected:
	virtual bool EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const override;
};

/**
 * 检查目标背包中是否有特定物品的条件。
 * 注意：通过 ISDQ_NarrativeInventoryInterface 解耦。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Condition_HasItem : public FSDQ_DialogueConditionBase
{
	GENERATED_BODY()

public:
	FSDQ_Condition_HasItem()
		: Target(ESDQ_InventoryTarget::Player)
		, RequiredCount(1)
	{}

	/** 检查谁的物品（Player 或 NPC） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	ESDQ_InventoryTarget Target;

	/** 物品定义资产（DA驱动）。推荐优先配置，底层自动关联对应 ItemTag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	TObjectPtr<UPrimaryDataAsset> ItemDef;

	/** 所需数量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	int32 RequiredCount;

	FGameplayTag GetResolvedItemTag() const;

	virtual bool IsConfigurationValid() const override;

protected:
	virtual bool EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const override;
};

/**
 * 检查目标是否至少有所需金钱的条件。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Condition_HasMoney : public FSDQ_DialogueConditionBase
{
	GENERATED_BODY()

public:
	FSDQ_Condition_HasMoney()
		: Target(ESDQ_InventoryTarget::Player)
		, RequiredAmount(0)
	{}

	/** 检查谁的金钱（Player 或 NPC） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	ESDQ_InventoryTarget Target;

	/** 所需金钱数量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory", meta = (ClampMin = "0"))
	int32 RequiredAmount;

	virtual bool IsConfigurationValid() const override;

protected:
	virtual bool EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const override;
};

class USDQ_QuestAsset;

/**
 * 检查任务状态（Active、Succeeded、Failed 或 Unstarted）的条件。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Condition_QuestState : public FSDQ_DialogueConditionBase
{
	GENERATED_BODY()

public:
	FSDQ_Condition_QuestState();

	/** 要检查的任务 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest")
	TObjectPtr<USDQ_QuestAsset> QuestAsset;

	/** Prevents an identically tagged world quest from shadowing a personal quest (or vice versa). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest")
	ESDQ_QuestScope Scope = ESDQ_QuestScope::Personal;

	/** 我们是在检查它是否为 active、succeeded、failed 还是 unstarted 状态？ */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest")
	bool bCheckUnstarted = false;

	/** 如果为 true，则检查任务是否为 Succeeded 或 Failed（即不再是 active 或 unstarted）。如果 bCheckUnstarted 为 true，则忽略此项。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest", meta = (EditCondition = "!bCheckUnstarted"))
	bool bCheckEnded = false;

	/** 如果 bCheckUnstarted 或 bCheckEnded 为 true，则忽略此项 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest", meta = (EditCondition = "!bCheckUnstarted && !bCheckEnded"))
	ESDQ_QuestState RequiredState;

	/** 如果为 true，则检查任务是否在特定阶段。需要 RequiredState 为 Active 且 bCheckEnded 为 false。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest", meta = (EditCondition = "!bCheckUnstarted && !bCheckEnded"))
	bool bCheckSpecificStage = false;

	/** 如果 bCheckSpecificStage 为 true，所需的阶段标签 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest", meta = (EditCondition = "bCheckSpecificStage && !bCheckUnstarted && !bCheckEnded", Categories = "Quest.Main,Quest.Side,Quest.Stage"))
	FGameplayTag RequiredStageTag;

	virtual bool IsConfigurationValid() const override;

protected:
	virtual bool EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const override;
};

/**
 * 检查叙事黑板中是否设置了特定 Flag 的条件。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Condition_HasNarrativeFlag : public FSDQ_DialogueConditionBase
{
	GENERATED_BODY()

public:
	FSDQ_Condition_HasNarrativeFlag()
		: Scope(ESDQ_QuestScope::Personal)
	{}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard", meta = (Categories = "Narrative,Story,Blackboard,Flag"))
	FGameplayTag FlagTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard")
	ESDQ_QuestScope Scope;

	virtual bool IsConfigurationValid() const override;

protected:
	virtual bool EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const override;
};

/**
 * 比较叙事黑板中整型变量数值的条件。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_Condition_NarrativeInt : public FSDQ_DialogueConditionBase
{
	GENERATED_BODY()

public:
	FSDQ_Condition_NarrativeInt()
		: RequiredValue(0)
		, CompareOp(ESDQ_CompareOp::GreaterThanOrEqualTo)
		, Scope(ESDQ_QuestScope::Personal)
	{}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard", meta = (Categories = "Narrative,Story,Blackboard,Flag"))
	FGameplayTag IntTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard")
	int32 RequiredValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard")
	ESDQ_CompareOp CompareOp;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Blackboard")
	ESDQ_QuestScope Scope;

	virtual bool IsConfigurationValid() const override;

protected:
	virtual bool EvaluateConditionWithContext(const FSDQ_NarrativeExecutionContext& Context) const override;
};



