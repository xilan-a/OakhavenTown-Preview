// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Modules/SDQ_QuestObjective.h"
#include "Data/SDQ_NPCDefinition.h"
#include "Solvers/SDQ_ItemAssetHelpers.h"
#include "SDQ_QuestObjectives.generated.h"

class USDQ_NarrativeSubsystem;

/** 物品收集目标的计数策略 */
UENUM(BlueprintType)
enum class ESDQ_CollectItemPolicy : uint8
{
	/** 按当前背包持有数量统计（支持预扫存量，防止丢弃重捡刷进度） */
	CurrentInventoryCount UMETA(DisplayName = "当前持有数量 (Current Inventory Count)"),
	/** 按激活后累计拾取数量统计 */
	CumulativePickupCount UMETA(DisplayName = "累计拾取数量 (Cumulative Pickup Count)")
};

/**
 * 当玩家与指定的 QuestLocationVolume 发生重叠时完成的目标。
 */
UCLASS(DisplayName = "Reach Location")
class SIMPLEDIALOGUE_QUEST_API UQuestObjective_ReachLocation : public USDQ_QuestObjective
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FSDQ_StageObjectiveRebuildTest;
	friend class FSDQ_LocationVolumeWorldVsPersonalTest;
	friend class FSDQ_StageObjectivesCompleteTransitionTest;
	friend class FSDQ_OutOfOrderStageSkipEventTest;
#endif

public:
	virtual void ActivateObjective(UObject* ContextObject) override;
	virtual void DeactivateObjective(UObject* ContextObject) override;

	void SetTargetLocationTag(const FGameplayTag& InTag) { TargetLocationTag = InTag; }
	FGameplayTag GetTargetLocationTag() const { return TargetLocationTag; }

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Objective", meta = (Categories = "Quest.Location"))
	FGameplayTag TargetLocationTag;

private:
	UFUNCTION()
	void OnReachLocationFired(AActor* Instigator, AActor* Volume, FGameplayTag LocationTag);

	TWeakObjectPtr<USDQ_NarrativeSubsystem> BoundSubsystem;
};

/**
 * 当玩家与特定 NPC 对话（或完成其对话）时完成的目标。
 */
UCLASS(DisplayName = "Talk To NPC")
class SIMPLEDIALOGUE_QUEST_API UQuestObjective_TalkToNPC : public USDQ_QuestObjective
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FSDQ_DialogueContextValidationTest;
#endif

public:
	virtual void ActivateObjective(UObject* ContextObject) override;
	virtual void DeactivateObjective(UObject* ContextObject) override;

	void SetTargetNPCDef(USDQ_NPCDefinition* InNPCDef) { TargetNPCDef = InNPCDef; }
	USDQ_NPCDefinition* GetTargetNPCDef() const { return TargetNPCDef; }
	FGameplayTag GetResolvedTargetNPCTag() const;

protected:
	/** 目标 NPC 资产定义（DA驱动）。推荐优先配置，底层将自动解析主 NPCTag */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Objective")
	TObjectPtr<USDQ_NPCDefinition> TargetNPCDef;

private:
	UFUNCTION()
	void OnNPCInteracted(AActor* Instigator, FGameplayTag NPCTag);

	TWeakObjectPtr<USDQ_NarrativeSubsystem> BoundSubsystem;
};

/**
 * 当收集到一定数量的特定物品时完成的目标。
 * 默认按背包当前持有量计算（支持激活时预扫背包存量），也可配置为累计拾取模式。
 */
UCLASS(DisplayName = "Collect Item")
class SIMPLEDIALOGUE_QUEST_API UQuestObjective_CollectItem : public USDQ_QuestObjective
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FSDQ_CollectItemInventoryPreScanTest;
#endif

public:
	virtual void ActivateObjective(UObject* ContextObject) override;
	virtual void DeactivateObjective(UObject* ContextObject) override;
	virtual int32 GetMaxProgress() const override { return TargetQuantity; }

	void SetTargetItemDef(UPrimaryDataAsset* InItemDef) { TargetItemDef = InItemDef; }
	UPrimaryDataAsset* GetTargetItemDef() const { return TargetItemDef; }
	FGameplayTag GetResolvedTargetItemTag() const;
	void SetTargetQuantity(int32 InQuantity) { TargetQuantity = InQuantity; }
	int32 GetTargetQuantity() const { return TargetQuantity; }

protected:
	/** 目标物品资产定义（DA驱动）。推荐优先配置，底层将自动关联主 ItemTag */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Objective")
	TObjectPtr<UPrimaryDataAsset> TargetItemDef;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Objective", meta = (ClampMin = "1"))
	int32 TargetQuantity = 1;

	/** 物品收集计数策略：当前持有量（防丢弃刷进度）或累计拾取量 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Objective")
	ESDQ_CollectItemPolicy CollectPolicy = ESDQ_CollectItemPolicy::CurrentInventoryCount;

private:
	UFUNCTION()
	void OnItemCollected(AActor* Instigator, FGameplayTag ItemTag, int32 Quantity);

	TWeakObjectPtr<USDQ_NarrativeSubsystem> BoundSubsystem;
};

/**
 * 3A 通用叙事事件目标：监听 USDQ_NarrativeSubsystem::OnNarrativeGameplayEvent。
 * 可通用于击杀怪物、拉动机关、采集资源、使用物品、技能施放等任意游戏行为。
 */
UCLASS(DisplayName = "Gameplay Event")
class SIMPLEDIALOGUE_QUEST_API UQuestObjective_GameplayEvent : public USDQ_QuestObjective
{
	GENERATED_BODY()

public:
	virtual void ActivateObjective(UObject* ContextObject) override;
	virtual void DeactivateObjective(UObject* ContextObject) override;
	virtual int32 GetMaxProgress() const override { return RequiredCount; }

	/** 触发事件的 GameplayTag（例如：Event.Combat.Kill, Event.Craft.Sword, Event.Interact.Switch） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Objective", meta = (Categories = "Event"))
	FGameplayTag EventTag;

	/** 可选的目标标签（例如：Enemy.Goblin, Item.IronOre）。为空时匹配任意目标。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Objective", meta = (Categories = "Target,Enemy,Item,NPC,Event,Narrative"))
	FGameplayTag TargetTag;

	/** 达成目标所需的事件触发次数 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Objective", meta = (ClampMin = "1"))
	int32 RequiredCount = 1;

private:
	UFUNCTION()
	void OnGameplayEvent(AActor* Instigator, FGameplayTag InEventTag, FGameplayTag InTargetTag, int32 Count);

	TWeakObjectPtr<USDQ_NarrativeSubsystem> BoundSubsystem;
};
