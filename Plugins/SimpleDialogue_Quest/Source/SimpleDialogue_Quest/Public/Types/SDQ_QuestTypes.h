// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "StructUtils/InstancedStruct.h"
#include "Types/SDQ_NarrativeTypes.h"
#include "Types/SDQ_QuestState.h"
#include "Data/SDQ_NPCDefinition.h"
#include "SDQ_QuestTypes.generated.h"

class USDQ_QuestAsset;
class USDQ_QuestObjective;
class USDQ_WorldQuestComponent;
class USDQ_PlayerQuestComponent;
class UWorld;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FSDQOnDialogueMemoryChanged,
	FGuid,
	DialogueGuid);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FSDQOnNarrativeFlagChanged,
	FGameplayTag,
	FlagTag,
	bool,
	bValue);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FSDQOnNarrativeIntChanged,
	FGameplayTag,
	IntTag,
	int32,
	NewValue);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(
	FSDQOnQuestRewardDeliveryFailed,
	USDQ_QuestAsset*,
	QuestAsset,
	FGameplayTag,
	ItemTag,
	int32,
	Quantity,
	AActor*,
	TargetActor);

/** 世界任务阶段进入动作的执行目标策略 */
UENUM(BlueprintType)
enum class ESDQ_WorldQuestActionTargetPolicy : uint8
{
	TriggeringPlayer	UMETA(DisplayName = "触发玩家 (Triggering Player)"),
	AllConnectedPlayers	UMETA(DisplayName = "所有在线玩家 (All Connected Players)"),
	WorldOnly			UMETA(DisplayName = "仅世界上下文 (World Context Only)")
};

/**
 * Evaluates a quest condition list using the canonical transition semantics.
 * An empty list is an unconditional match; an invalid entry is a failed match.
 */
SIMPLEDIALOGUE_QUEST_API bool SDQ_AreQuestConditionsSatisfied(
	const TArray<FInstancedStruct>& Conditions,
	UObject* ContextObject);

/** Returns the non-negative remaining duration for a deadline (zero also means no deadline). */
SIMPLEDIALOGUE_QUEST_API float SDQ_ComputeQuestRemainingTimeSeconds(
	double DeadlineServerTime,
	double CurrentServerTime);

/** Replicated key-value pair for NPC relationships (TMap cannot be replicated). */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_RelationshipEntry
{
	GENERATED_BODY()

	FSDQ_RelationshipEntry() : Value(0) {}
	FSDQ_RelationshipEntry(FGameplayTag InTag, int32 InValue) : NPCTag(InTag), Value(InValue) {}

	UPROPERTY(BlueprintReadOnly, Category = "Relationship", meta = (Categories = "NPC"))
	FGameplayTag NPCTag;

	UPROPERTY(BlueprintReadOnly, Category = "Relationship")
	int32 Value;
};

/** Replicated key-value pair for Narrative Blackboard integer variables. */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_NarrativeIntEntry
{
	GENERATED_BODY()

	FSDQ_NarrativeIntEntry() : Value(0) {}
	FSDQ_NarrativeIntEntry(FGameplayTag InTag, int32 InValue) : IntTag(InTag), Value(InValue) {}

	UPROPERTY(BlueprintReadOnly, Category = "Narrative|Blackboard", meta = (Categories = "Narrative,Story,Blackboard,Counter"))
	FGameplayTag IntTag;

	UPROPERTY(BlueprintReadOnly, Category = "Narrative|Blackboard")
	int32 Value = 0;
};

USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_CompletedQuest
{
	GENERATED_BODY()

	FSDQ_CompletedQuest() : State(ESDQ_QuestState::Succeeded) {}
	FSDQ_CompletedQuest(TSoftObjectPtr<USDQ_QuestAsset> InAsset, ESDQ_QuestState InState, const TArray<FGameplayTag>& InCompletedStages = TArray<FGameplayTag>())
		: QuestAsset(InAsset), State(InState), CompletedStages(InCompletedStages) {}

	UPROPERTY(BlueprintReadOnly, SaveGame)
	TSoftObjectPtr<USDQ_QuestAsset> QuestAsset;

	UPROPERTY(BlueprintReadOnly, SaveGame)
	FGuid QuestGuid;

	UPROPERTY(BlueprintReadOnly, SaveGame)
	ESDQ_QuestState State;

	UPROPERTY(BlueprintReadOnly, SaveGame, meta = (Categories = "Quest.Main,Quest.Side,Quest.Stage"))
	TArray<FGameplayTag> CompletedStages;

	UPROPERTY(BlueprintReadOnly, SaveGame)
	TArray<FGuid> CompletedStageGuids;

	/** 缓存已加载任务资产的硬引用。在运行时填充。 */
	UPROPERTY(NotReplicated, Transient)
	TObjectPtr<USDQ_QuestAsset> CachedQuestAsset;

	/** 非阻塞读取已常驻内存的任务资产（不触发同步磁盘加载或全局遍历）。 */
	USDQ_QuestAsset* TryGetLoadedQuestAsset(const UWorld* World = nullptr) const;

	/** 返回加载的任务资产，如果有缓存则使用缓存。 */
	USDQ_QuestAsset* GetQuestAsset() const;
};

USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_QuestTransition
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid TransitionGuid;

	/** 如果条件满足，将要过渡到的阶段。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flow", meta = (Categories = "Quest.Main,Quest.Side,Quest.Stage"))
	FGameplayTag TargetStageTag;

	UPROPERTY()
	FGuid TargetStageGuid;

	/** 必须全部为真才能进行此过渡的条件。复用对话条件（Dialogue Conditions）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Conditions", meta = (BaseStruct = "/Script/SimpleDialogue_Quest.SDQ_DialogueConditionBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> Conditions;

	/** 是否必须要求当前阶段的所有非可选目标全部完成才触发此过渡？默认为 true，方便策划零配置目标完成自动流转。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Conditions")
	bool bRequireAllStageObjectivesComplete = true;
};

USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_QuestStageDef
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid StageGuid;

	/** 到达此阶段时任务应该处于什么状态？（Active 表示任务继续） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flow")
	ESDQ_QuestState QuestStateIfReachingThisStage = ESDQ_QuestState::Active;

	/** 是否允许在前面阶段尚未完成时，若玩家直接触发了本阶段的目标，自动跨阶段顺向跳步至本阶段（默认关闭，需显式 opt-in） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest|Stage")
	bool bAllowOutOfOrderSkipToStage = false;

	/** 当到达此阶段时，要追加到任务日志的文本。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Narrative")
	FText StageJournalAddendum;

	/** 当此阶段完成时，要追加（或替换）的文本。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Narrative")
	FText StageCompletedJournalAddendum;

	/** 如果为 true，完成文本将替换开始文本。如果为 false，则追加。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Narrative")
	bool bReplaceStartTextWithCompletedText = true;

	/** 此阶段的简短 UI 指示（例如：“找到铁匠”）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Narrative")
	FText ShortDirective;

	/** 进入此阶段时立即执行的动作（例如：给予物品、开始新任务）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Actions", meta = (BaseStruct = "/Script/SimpleDialogue_Quest.SDQ_DialogueActionBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> OnEnterActions;

	/** 世界任务执行 OnEnterActions 时的目标策略（多人模式避免误发给首个 PlayerController）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Actions")
	ESDQ_WorldQuestActionTargetPolicy WorldActionTargetPolicy = ESDQ_WorldQuestActionTargetPolicy::TriggeringPlayer;

	/** 此阶段中要追踪的目标列表。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Instanced, Category = "Objectives")
	TArray<TObjectPtr<USDQ_QuestObjective>> Objectives;

	/** 满足条件时，从此阶段可能采取的路线/过渡。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Transitions")
	TArray<FSDQ_QuestTransition> Transitions;

	/** 如果所有条件都满足，任务将立即失败的条件。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Transitions", meta = (BaseStruct = "/Script/SimpleDialogue_Quest.SDQ_DialogueConditionBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> FailureConditions;

	/** 可选的时间限制（秒）。0 表示无限制。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Modifiers", meta = (ClampMin = "0.0", Units = "s"))
	float TimeLimit = 0.0f;

	/** 超时后要进入的阶段。未设置时任务直接失败。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Modifiers", meta = (Categories = "Quest.Main,Quest.Side,Quest.Stage", EditCondition = "TimeLimit > 0.0"))
	FGameplayTag TimeoutStageTag;

	UPROPERTY()
	FGuid TimeoutStageGuid;

	/** 如果为 true，QuestPOILocations 将被视为搜索区域的顶点并连线成多边形，而非多个离散的目标点。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MapTracking")
	bool bIsSearchArea = false;

	/** 该阶段在世界中的目标位置列表。用于地图系统追踪 POI 渲染。
	 *  一个阶段可能有多个目标位置（如搜索多个地点）。 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MapTracking")
	TArray<FVector> QuestPOILocations;

	/** 该阶段关注的目标 NPC 资产定义（DA驱动，如需要寻找、复命或交互的 NPC） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Narrative")
	TObjectPtr<USDQ_NPCDefinition> StageTargetNPC;

	/** 地图追踪目标 NPC 列表（DA驱动）。推荐优先配置，底层将自动解析并同步到地图追踪系统 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MapTracking")
	TArray<TObjectPtr<USDQ_NPCDefinition>> QuestPOINPCs;

	TArray<FGameplayTag> GetResolvedPOINPCTags() const
	{
		TArray<FGameplayTag> Result;
		for (const TObjectPtr<USDQ_NPCDefinition>& NPC : QuestPOINPCs)
		{
			if (NPC && NPC->NPCTag.IsValid()) Result.AddUnique(NPC->NPCTag);
		}
		return Result;
	}

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	int32 NodePosX = 0;

	UPROPERTY()
	int32 NodePosY = 0;

	/** Editor-only: graph node is shown in its compact form. Not present in packaged builds. */
	UPROPERTY()
	bool bEditorCollapsed = false;
#endif
};

/**
 * An individual active quest tracked via FastArraySerializer.
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_QuestStateEntry : public FFastArraySerializerItem
{
	GENERATED_BODY()

	FSDQ_QuestStateEntry()
	{}

	UPROPERTY(SaveGame)
	TSoftObjectPtr<USDQ_QuestAsset> QuestAsset;

	UPROPERTY(SaveGame)
	FGuid QuestGuid;

	UPROPERTY(SaveGame, meta = (Categories = "Quest.Main,Quest.Side,Quest.Stage"))
	FGameplayTag CurrentStageTag;

	UPROPERTY(SaveGame)
	FGuid CurrentStageGuid;

	/** The sequence of stages completed to reach the current point */
	UPROPERTY(SaveGame, meta = (Categories = "Quest.Main,Quest.Side,Quest.Stage"))
	TArray<FGameplayTag> CompletedStages;

	UPROPERTY(SaveGame)
	TArray<FGuid> CompletedStageGuids;

	UPROPERTY(SaveGame)
	TArray<int32> ObjectiveProgresses;

	/** Authority world time at which the current stage expires; zero means no limit. */
	UPROPERTY()
	double StageDeadlineServerTime = 0.0;

	/** Serialized remaining time; offline time intentionally does not consume the deadline. */
	UPROPERTY(SaveGame, NotReplicated)
	float SavedRemainingTimeSeconds = 0.0f;

	/** Distinguishes an explicit saved deadline (even at 0s) from a stage without prior deadline data. */
	UPROPERTY(SaveGame, NotReplicated)
	bool bHasSavedDeadline = false;

	/** Cached hard reference to the loaded quest asset. Populated at runtime to avoid LoadSynchronous() hitches. */
	UPROPERTY(NotReplicated, Transient)
	TObjectPtr<USDQ_QuestAsset> CachedQuestAsset;

	/** 非阻塞读取已常驻内存的任务资产（不触发同步磁盘加载或全局遍历）。 */
	USDQ_QuestAsset* TryGetLoadedQuestAsset(const UWorld* World = nullptr) const;

	/** Returns the loaded quest asset, using the cache when available. */
	USDQ_QuestAsset* GetQuestAsset() const;

	/** Instanced objectives for the current stage (Not replicated directly, created dynamically on authority/client) */
	UPROPERTY(NotReplicated, Transient)
	TArray<TObjectPtr<USDQ_QuestObjective>> ActiveObjectives;

	UPROPERTY(NotReplicated, Transient, meta = (Categories = "Quest.Main,Quest.Side,Quest.Stage"))
	FGameplayTag LastSyncedStageTag;

	// Callbacks for FastArraySerializer
	void PreReplicatedRemove(const struct FSDQ_QuestStateArray& InArraySerializer);
	void PostReplicatedAdd(const struct FSDQ_QuestStateArray& InArraySerializer);
	void PostReplicatedChange(const struct FSDQ_QuestStateArray& InArraySerializer);
};

/**
 * The array tracking active quests (world or personal), optimized for delta network replication.
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUEST_API FSDQ_QuestStateArray : public FFastArraySerializer
{
	GENERATED_BODY()

	FSDQ_QuestStateArray()
		: OwningComponent(nullptr)
		, OwningPlayerComponent(nullptr)
	{}

	UPROPERTY()
	TArray<FSDQ_QuestStateEntry> Items;

	UPROPERTY(NotReplicated, Transient)
	TObjectPtr<USDQ_WorldQuestComponent> OwningComponent;

	UPROPERTY(NotReplicated, Transient)
	TObjectPtr<USDQ_PlayerQuestComponent> OwningPlayerComponent;

	int32 Num() const { return Items.Num(); }
	bool IsEmpty() const { return Items.IsEmpty(); }
	bool IsValidIndex(int32 Index) const { return Items.IsValidIndex(Index); }
	FSDQ_QuestStateEntry& operator[](int32 Index) { return Items[Index]; }
	const FSDQ_QuestStateEntry& operator[](int32 Index) const { return Items[Index]; }
	int32 Add(const FSDQ_QuestStateEntry& Item) { return Items.Add(Item); }
	int32 Add(FSDQ_QuestStateEntry&& Item) { return Items.Add(MoveTemp(Item)); }
	FSDQ_QuestStateEntry& AddDefaulted_GetRef() { return Items.AddDefaulted_GetRef(); }
	void Reset(int32 NewSize = 0) { Items.Reset(NewSize); }

	auto begin() { return Items.begin(); }
	auto end() { return Items.end(); }
	auto begin() const { return Items.begin(); }
	auto end() const { return Items.end(); }
	operator const TArray<FSDQ_QuestStateEntry>&() const { return Items; }

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FSDQ_QuestStateEntry, FSDQ_QuestStateArray>(Items, DeltaParms, *this);
	}
};

template<>
struct TStructOpsTypeTraits<FSDQ_QuestStateArray> : public TStructOpsTypeTraitsBase2<FSDQ_QuestStateArray>
{
	enum
	{
		WithNetDeltaSerializer = true,
	};
};
