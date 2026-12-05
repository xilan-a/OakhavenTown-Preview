// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "GameplayTagContainer.h"
#include "CGAS_SaveGame.generated.h"

class APlayerController;
class UAbilitySystemComponent;
class USGAS_NPCComponent;

/**
 * 单条持久化 GameplayEffect 结构 (记录类路径、等级、堆叠层数、剩余时间与 SetByCaller 参数)
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_PersistentEffectEntry
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (DisplayName = "效果类路径"))
	FString EffectClassPath;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (DisplayName = "效果等级"))
	float EffectLevel = 1.0f;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (DisplayName = "堆叠层数"))
	int32 StackCount = 1;

	/** 剩余持续时间（秒）；< 0 表示 Infinite 永久效果，> 0 表示 HasDuration 剩余时长 */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (DisplayName = "剩余持续时间 (-1=永久)"))
	float RemainingDuration = -1.0f;

	/** 该持久化 GE 携带的 SetByCaller 数值参数表 */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (Categories = "SetByCaller,Attribute,CoreGAS,Sim", DisplayName = "SetByCaller 参数表"))
	TMap<FGameplayTag, float> SetByCallerMagnitudes;
};

/**
 * 跨后端通用属性与状态快照结构 (WP3.3)
 * 可被项目的全局存档系统 (如 UC_SaveGame) 直接嵌入。
 *
 * 核心设计原则：
 * 1. FullGAS: 仅持久化 BaseValue 而非 CurrentValue，避免将临时 Buff 烘焙进持久化存档；
 * 2. SimGAS: 持久化 Tag 名列表而非底层位掩码 (TagMask)，彻底消除位索引变更对存档的破坏，并在读取时平滑降级已废弃的 Tag。
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_AttributeSnapshot
{
	GENERATED_BODY()

	// ---------- 1. FullGAS 核心属性 BaseValues (持久化基础值) ----------

	/** 基础属性值映射表 (Tag -> BaseValue) */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (Categories = "Attribute,Sim.Stat", DisplayName = "基础属性值表", ToolTip = "Attribute Tag -> BaseValue, 避免临时 Buff 污染持久化数值"))
	TMap<FGameplayTag, float> BaseAttributeValues;

	// ---------- 2. 持久化 GameplayEffect 列表 ----------

	/** 需要跨会话持久化的 GameplayEffect 结构列表 (记录类路径、等级与堆叠层数) [P0-3 Fix] */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (DisplayName = "持久化效果列表"))
	TArray<FCGAS_PersistentEffectEntry> PersistentEffects;

	// ---------- 3. SimGAS 状态快照 (与位索引解耦) ----------

	/** SimGAS 属性字典 (Tag -> 0..255) */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (Categories = "Sim.Stat", DisplayName = "Sim 属性字典 (Tag -> 0..255)"))
	TMap<FGameplayTag, uint8> SimStatValues;

	/** SimGAS 激活状态标签列表 (存 Tag 名而非 uint64 mask，位顺序变更不影响还原) */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (Categories = "Sim", DisplayName = "Sim 激活标签列表"))
	TArray<FGameplayTag> SimStateTags;

	/** NPC 上次模拟推进的时钟时间戳 */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (DisplayName = "上次模拟时间戳"))
	double LastSimTime = 0.0;
};

/**
 * 存档条目角色类型（区分玩家与轻量 SimGAS NPC，避免单条目兜底错套）
 */
UENUM(BlueprintType)
enum class ECGAS_SaveEntryType : uint8
{
	/** 兼容旧版未标记条目 */
	Unknown UMETA(DisplayName = "未知/兼容旧版"),
	/** 玩家 FullGAS 条目 */
	Player  UMETA(DisplayName = "玩家 (Player)"),
	/** SimGAS NPC 条目 */
	SimNPC  UMETA(DisplayName = "SimGAS NPC")
};

/**
 * 单个角色 (玩家或特殊 NPC) 的持久化存储条目
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_SaveEntry
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (DisplayName = "角色/玩家唯一标识"))
	FString Identifier;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (DisplayName = "条目类型"))
	ECGAS_SaveEntryType EntryType = ECGAS_SaveEntryType::Unknown;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (DisplayName = "属性快照"))
	FCGAS_AttributeSnapshot Snapshot;
};

/**
 * CoreGAS 通用持久化存储资产 (USaveGame)
 * 提供单体捕获/应用与全局批量存取接口，完全解耦对具体角色派生类的直接依赖。
 */
UCLASS(BlueprintType)
class COREGAS_API UCGAS_SaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 LatestSaveVersion = 3;

	/** 校验当前存档对象的 SaveVersion 是否处于受支持范围 [1, LatestSaveVersion] */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|存档")
	bool IsSaveVersionValid() const { return SaveVersion >= 1 && SaveVersion <= LatestSaveVersion; }

	UCGAS_SaveGame();

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (DisplayName = "存档版本号", ToolTip = "存档结构变更时递增"))
	int32 SaveVersion = LatestSaveVersion;

	/** 世界整体模拟时钟时间戳 (SimTime) [P0-2 Fix] */
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (DisplayName = "世界模拟时钟 (SimTime)"))
	double SavedWorldSimTime = 0.0;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "CoreGAS|存档",
		meta = (DisplayName = "角色存档条目表"))
	TArray<FCGAS_SaveEntry> Entries;

	// ==================== 单目标操作 ====================

	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档")
	void ResetEntries();

	/** 从 PlayerController 捕获属性快照并写入条目 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档")
	bool CaptureFromPlayerController(APlayerController* PlayerController);

	/** 将条目中的属性快照应用到 PlayerController */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档")
	bool ApplyToPlayerController(APlayerController* PlayerController, bool bAllowSingleEntryFallback = false) const;

	/** 从 SimGAS NPCComponent 捕获属性与标签快照 */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档")
	bool CaptureFromNPCComponent(USGAS_NPCComponent* Component);

	/** 将属性快照应用还原到 SimGAS NPCComponent (自动基于当前 TagRegistry 重建位图) */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档")
	bool ApplyToNPCComponent(USGAS_NPCComponent* Component) const;

	// ==================== 全局批量操作 ====================

	/** 遍历场景所有 PlayerController 捕获快照 (权威端执行) */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档",
		meta = (WorldContext = "WorldContextObject"))
	int32 CaptureFromWorld(const UObject* WorldContextObject);

	/** 遍历场景所有 PlayerController 应用还原快照 (权威端执行) */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档",
		meta = (WorldContext = "WorldContextObject"))
	int32 ApplyToWorld(const UObject* WorldContextObject, bool bAllowSingleEntryFallback = false) const;

	// ==================== 查询辅助 ====================

	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档")
	bool FindEntry(const FString& Identifier, FCGAS_SaveEntry& OutEntry) const;

	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档")
	bool RemoveEntry(const FString& Identifier);

	// ==================== 磁盘 I/O 辅助 ====================

	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档")
	bool SaveToSlot(const FString& SlotName, int32 UserIndex = 0);

	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档")
	static UCGAS_SaveGame* LoadFromSlot(const FString& SlotName, int32 UserIndex = 0, bool bCreateIfMissing = true);

	// ==================== 静态底层存取函数 ====================

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "CoreGAS|存档")
	static FString ResolvePlayerSaveID(const APlayerController* PlayerController);

	/** 从 ASC 捕获基础属性 BaseValue (绝不烘焙临时 Buff) */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档")
	static bool CaptureFromASC(UAbilitySystemComponent* ASC, FCGAS_AttributeSnapshot& OutSnapshot);

	/** 将快照还原写入 ASC 的 BaseValue (权威端执行，先写上限后写当前值) */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档")
	static bool ApplyToASC(UAbilitySystemComponent* ASC, const FCGAS_AttributeSnapshot& Snapshot);

	/** 从 ASC 捕获带有 CoreGAS.Persistence.SaveEffect 标签的持久 GE（支持 Infinite 与 HasDuration，跳过 PendingRemove） */
	static void CapturePersistentEffectsFromASC(const UAbilitySystemComponent* ASC, TArray<FCGAS_PersistentEffectEntry>& OutEffects);

	/** 将持久 GE 快照安全恢复至 ASC（拒绝 Instant GE，校验等级/层数/剩余时长与 SetByCaller 参数） */
	static void ApplyPersistentEffectsToASC(UAbilitySystemComponent* ASC, const TArray<FCGAS_PersistentEffectEntry>& InEffects, bool bClearExistingSaveEffects = true);

	/** 从 SimGAS NPCComponent 捕获快照 (纯 Tag 名列表，不存 mask) */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档")
	static bool CaptureFromSimComponent(const USGAS_NPCComponent* Component, FCGAS_AttributeSnapshot& OutSnapshot);

	/** 将快照还原到 SimGAS NPCComponent (按当前 TagRegistry 重建 mask，忽略并降级废弃 Tag) */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|存档")
	static bool ApplyToSimComponent(USGAS_NPCComponent* Component, const FCGAS_AttributeSnapshot& Snapshot);

private:
	int32 FindEntryIndex(const FString& Identifier) const;
};
