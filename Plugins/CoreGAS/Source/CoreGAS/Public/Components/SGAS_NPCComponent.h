// Copyright Cooker. All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "Types/SGAS_StatTypes.h"
#include "Types/SGAS_TagTypes.h"
#include "Types/SGAS_ThresholdTypes.h"
#include "Ports/CGAS_AttributeSourceInterface.h"
#include "SGAS_NPCComponent.generated.h"

class USGAS_StatRegistry;
class USGAS_TagRegistry;
class USGAS_StatThresholdRuleSet;
class UCGAS_CharacterClassInfo;
class UCGAS_AbilitySystemComponent;
struct FSGAS_CompiledRuleCache;
struct FStreamableHandle;

/**
 * 轻量级 NPC Pawn 的确定性初始化复制快照 (仅同步软资产路径与 4 字节随机种子)
 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_ReplicatedPawnInitData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SimGAS|Init")
	TSoftObjectPtr<UCGAS_CharacterClassInfo> ClassInfo;

	UPROPERTY(BlueprintReadOnly, Category = "SimGAS|Init")
	int32 RandomSeed = 0;
};

/**
 * Blueprint-facing multicast delegate fired locally whenever a stat changes.
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSGAS_OnStatChanged, ESGAS_Stat,
                                               Stat, uint8, OldValue, uint8,
                                               NewValue);

/** Native (C++ only) twin of FSGAS_OnStatChanged. Supports AddLambda / AddRaw. */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FSGAS_OnStatChangedNative,
                                       ESGAS_Stat /*Stat*/, uint8 /*OldValue*/,
                                       uint8 /*NewValue*/);

/**
 * Blueprint-facing multicast delegate fired locally whenever a GameplayTag is
 * added or removed from the SimGAS bitmap.
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSGAS_OnTagChanged, FGameplayTag,
                                             Tag, bool, bAdded);

/** Native (C++ only) twin of FSGAS_OnTagChanged. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FSGAS_OnTagChangedNative,
                                     FGameplayTag /*Tag*/, bool /*bAdded*/);

/** 属性事件冲击 (Event Impulse - WP3.4) 动态委托 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FSGAS_OnSimImpulseApplied,
                                              FSGAS_StatId, StatId,
                                              int32, Delta,
                                              uint8, NewValue,
                                              FName, SourceName);

/** 原生 C++ 冲击委托 */
DECLARE_MULTICAST_DELEGATE_FourParams(FSGAS_OnSimImpulseAppliedNative,
                                      FSGAS_StatId /*StatId*/,
                                      int32 /*Delta*/,
                                      uint8 /*NewValue*/,
                                      FName /*SourceName*/);

/** 属性变化事件 (FSGAS_StatId 适配) 动态委托 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSGAS_OnSimStatChanged,
                                             FSGAS_StatId, StatId,
                                             uint8, NewValue);

/** 原生 C++ 属性变化委托 */
DECLARE_MULTICAST_DELEGATE_TwoParams(FSGAS_OnSimStatChangedNative,
                                     FSGAS_StatId /*StatId*/,
                                     uint8 /*NewValue*/);

/**
 * Lightweight per-NPC simulation component.
 *
 * Replaces the (UAttributeSet + UAbilitySystemComponent) duo for the bulk of
 * the 200+ NPCs. Holds a 32-byte FSGAS_RuntimeStats block + 8-byte FSGAS_TagMask
 * plus a designer-authored USGAS_StatRegistry for clamp/decay/UI metadata, driven
 * ticklessly by USGAS_SimulationSubsystem with Push-Model replication.
 */
UCLASS(ClassGroup = (SimGAS), meta = (BlueprintSpawnableComponent))
class COREGAS_API USGAS_NPCComponent : public UActorComponent, public ICGAS_AttributeSource
{
	GENERATED_BODY()

	friend class USGAS_SimulationSubsystem;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FSGAS_NPCComponentDecayAccumulatorPreservedTest;
	friend class FSGAS_CustomStatRuleCacheAndEvaluationTest;
	friend class FSGAS_CustomStatMultiRuleCollisionTest;
	friend class FSGAS_NPCComponentSlotOutOfBoundsDefenseTest;
#endif

public:
	USGAS_NPCComponent();

	// ---- ICGAS_AttributeSource 接口实现 (WP2.3) ----
	virtual bool GetAttributeValue(FGameplayTag AttrId, float& OutValue) const override;
	virtual bool GetAttributeNormalized(FGameplayTag AttrId, float& OutNormalized) const override;
	virtual bool HasStateTag(FGameplayTag Tag) const override;
	virtual FCGAS_OnAttributeChangedNative& GetOnAttributeChangedNative() override { return AttributeChangedNative; }
	virtual FCGAS_OnStateTagChangedNative& GetOnStateTagChangedNative() override { return StateTagChangedNative; }

	/**
	 * Unified designer-facing definition. When configured on a level-placed NPC,
	 * BeginPlay on the server automatically runs UCGAS_CharacterInitializer::InitializeCharacterWithSeed
	 * if ReplicatedInitData.ClassInfo is still unset.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|通用",
		meta = (DisplayName = "角色定义",
			ToolTip = "推荐入口：双击 CharacterClassInfo 在 Character Workbench 中统一编辑 NPC 初始属性与标签。"))
	TObjectPtr<UCGAS_CharacterClassInfo> CharacterClassInfo;

	/**
	 * Designer asset that drives default values, max clamps, decay rates and
	 * tag bindings for SimGAS stats. Replicated via Push Model (COND_None).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated,
		Category = "SimGAS|通用",
		meta = (DisplayName = "属性注册表",
			ToolTip = "提供 default/max/decay/tag 元数据的 DataAsset"))
	TObjectPtr<USGAS_StatRegistry> StatRegistry;

	// ---- Read API ----

	/** Raw byte value for the stat. */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性")
	uint8 GetStat(ESGAS_Stat Stat) const { return RuntimeStats.GetStat(Stat); }

	/** Read stat byte by raw slot index (0..31). */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性")
	uint8 GetStatBySlot(uint8 SlotIndex) const { return RuntimeStats.GetStatBySlot(SlotIndex); }

	/** Const access to underlying packed runtime stats block. */
	const FSGAS_RuntimeStats& GetRuntimeStats() const { return RuntimeStats; }

	/** 基于 FSGAS_StatId 的属性读取接口 (C++ 支持重载，BP 提供 GetStatById) */
	uint8 GetStat(FSGAS_StatId StatId) const;
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性", meta = (DisplayName = "获取属性数值 (StatId)"))
	uint8 GetStatById(FSGAS_StatId StatId) const { return GetStat(StatId); }

	/** Normalized 0..1 representation (clamped against Registry::GetMaxValue). */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性")
	float GetStatNormalized(ESGAS_Stat Stat) const;

	float GetStatNormalized(FSGAS_StatId StatId) const;
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性", meta = (DisplayName = "获取归一化属性 (StatId)"))
	float GetStatNormalizedById(FSGAS_StatId StatId) const { return GetStatNormalized(StatId); }

	/** Resolve Registry::GetMaxValue safely (fallback to 255 when no registry). */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性")
	uint8 ResolveMaxValue(ESGAS_Stat Stat) const;

	uint8 ResolveMaxValue(FSGAS_StatId StatId) const;
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|属性", meta = (DisplayName = "解析属性最大值 (StatId)"))
	uint8 ResolveMaxValueById(FSGAS_StatId StatId) const { return ResolveMaxValue(StatId); }

	/** 获取当前活跃的标签掩码 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|标签")
	const FSGAS_TagMask& GetTagMask() const { return TagMask; }

	// ---- Write API ----

	/** Sets the raw byte value, clamped to [0, Registry::MaxValue]. Broadcasts on change. */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|属性")
	void SetStat(ESGAS_Stat Stat, uint8 NewValue);

	void SetStat(FSGAS_StatId StatId, uint8 NewValue);
	UFUNCTION(BlueprintCallable, Category = "SimGAS|属性", meta = (DisplayName = "设置属性数值 (StatId)"))
	void SetStatById(FSGAS_StatId StatId, uint8 NewValue) { SetStat(StatId, NewValue); }

	/** Adds a signed delta, clamped to [0, Registry::MaxValue]. Returns the resulting clamped value. */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|属性")
	uint8 AddStat(ESGAS_Stat Stat, int32 Delta);

	uint8 AddStat(FSGAS_StatId StatId, int32 Delta);
	UFUNCTION(BlueprintCallable, Category = "SimGAS|属性", meta = (DisplayName = "增减属性数值 (StatId)"))
	uint8 AddStatById(FSGAS_StatId StatId, int32 Delta) { return AddStat(StatId, Delta); }

	// ---- 事件冲击 (Event Impulse - WP3.4) ----

	/**
	 * 向指定属性施加即时数值冲击 (如排队过久 -20 心情).
	 * 服务端权威执行，支持饱和钳制 (0..MaxValue)、边界清余量并触发广播与规则评估.
	 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|属性",
		meta = (DisplayName = "施加属性冲击 (ApplySimImpulse)", AutoCreateRefTerm = "Source"))
	uint8 ApplySimImpulse(FSGAS_StatId StatId, int32 Delta, const FSGAS_TagSource& Source);

	uint8 ApplySimImpulse(FSGAS_StatId StatId, int32 Delta) { return ApplySimImpulse(StatId, Delta, FSGAS_TagSource::DefaultSource); }

	UFUNCTION(BlueprintCallable, Category = "SimGAS|属性",
		meta = (DisplayName = "施加属性冲击 (通过Tag)"))
	uint8 ApplySimImpulseByTag(UPARAM(meta = (Categories = "Sim.Stat")) FGameplayTag StatTag, int32 Delta,
		FName SourceName = NAME_None);

	UFUNCTION(BlueprintCallable, Category = "SimGAS|属性",
		meta = (DisplayName = "施加属性冲击 (枚举兼容)"))
	uint8 ApplySimImpulseByEnum(ESGAS_Stat Stat, int32 Delta, FName SourceName = NAME_None);

	/** 计算指定属性当前生效的衰减倍率 (融合所有匹配的 RateModifierRules 与环境因子) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|规则",
		meta = (DisplayName = "计算衰减倍率 (枚举兼容)"))
	float ComputeRateMultiplierByEnum(ESGAS_Stat Stat) const;

	float ComputeRateMultiplier(ESGAS_Stat Stat) const;

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|规则")
	float ComputeRateMultiplier(FSGAS_StatId StatId) const;

	/** 获取当前已展平的全部速率修正规则 */
	const TArray<FSGAS_RateModifierRule>& GetFlattenedRateModifierRules() const;

	/** 属性冲击发生时广播的动态委托 */
	UPROPERTY(BlueprintAssignable, Category = "SimGAS|事件",
		meta = (DisplayName = "属性冲击事件"))
	FSGAS_OnSimImpulseApplied OnSimImpulseApplied;

	/** 原生 C++ 冲击委托 */
	FSGAS_OnSimImpulseAppliedNative OnSimImpulseAppliedNative;

	/** Re-applies Registry default values to every stat (server-only). */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|属性")
	void InitializeFromRegistry();

	/**
	 * 由角色初始化管线 (UCGAS_CharacterInitializer) 调用的纯数据注入接口 (服务端权威)。
	 * 注入前会清理旧 InitialTagSource / InitialTags / ThresholdRuleSets 防止重复累加与残留。
	 */
	void InitializeFromSimProfileData(USGAS_StatRegistry* InStatRegistry,
		const TMap<FSGAS_StatId, uint8>& InInitialStats,
		const FGameplayTagContainer& InInitialTags,
		const TArray<USGAS_StatThresholdRuleSet*>& InThresholdRuleSets,
		bool bInAutoSimulate);

	// ---- Events ----

	UPROPERTY(BlueprintAssignable, Category = "SimGAS|事件",
		meta = (DisplayName = "属性变化事件"))
	FSGAS_OnStatChanged OnStatChanged;

	/** C++-only twin (for services / tests). Fires alongside OnStatChanged. */
	FSGAS_OnStatChangedNative OnStatChangedNative;

	UPROPERTY(BlueprintAssignable, Category = "SimGAS|事件",
		meta = (DisplayName = "属性变化事件 (StatId)"))
	FSGAS_OnSimStatChanged OnSimStatChanged;

	/** C++-only twin for FSGAS_StatId changes. */
	FSGAS_OnSimStatChangedNative OnSimStatChangedNative;

	/**
	 * Drives stat decay/regen using the registry's DecayPerMinute. Server-only;
	 * called from USGAS_SimulationSubsystem.
	 */
	void ApplyDecay(float DeltaSeconds);

	/**
	 * 基于 SimTime 的推进模拟接口。
	 * 计算与 LastSimTime 的时间差，推进属性衰减与规则评估；若存在脏规则则即使 ElapsedSeconds <= 0 亦安全补评。
	 */
	void AdvanceSimulation(double CurrentSimTime);

	UFUNCTION(BlueprintCallable, Category = "SimGAS|时间")
	double GetLastSimTime() const { return LastSimTime; }

	UFUNCTION(BlueprintCallable, Category = "SimGAS|时间")
	void SetLastSimTime(double InTime) { LastSimTime = InTime; }

	/** 记录组件上次被模拟推进的时钟时间戳 (SimTime，初始负值表示未初始化) */
	UPROPERTY(VisibleAnywhere, Category = "SimGAS|时间", meta = (DisplayName = "上次模拟时间 (SimTime)"))
	double LastSimTime = -1.0;

	/** Toggle for the simulation subsystem; lets designers freeze a specific NPC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|通用",
		meta = (DisplayName = "自动模拟",
			ToolTip = "false 时, 此 NPC 在 SimulationSubsystem tick 中不参与衰减"))
	bool bAutoSimulate = true;

	UFUNCTION()
	void OnRep_IsPromotedToFullGAS();

	/** 是否已动态晋升为 FullGAS 战斗实体 */
	UPROPERTY(ReplicatedUsing = OnRep_IsPromotedToFullGAS, VisibleInstanceOnly, BlueprintReadOnly, Category = "SimGAS|状态",
		meta = (DisplayName = "已晋升为 FullGAS"))
	bool bIsPromotedToFullGAS = false;

	UFUNCTION(BlueprintCallable, Category = "SimGAS|状态")
	bool IsPromotedToFullGAS() const { return bIsPromotedToFullGAS; }

	/** 服务端权威：设置晋升状态；晋升时主动失效事件堆并清空客户端外推快照 */
	void SetPromotedToFullGAS(bool bInPromoted);

	/** O(1) 惰性失效当前组件在最小堆中的所有待唤醒事件（递增 ScheduleGeneration 并置 ScheduledWakeSimTime = -1.0） */
	void InvalidateScheduledEvents();

	/** 客户端动态复制的 ASC 晚于 OnRep_IsPromotedToFullGAS 到达时调用，重绑 PromotedAttributeSource 代理委托 */
	void NotifyPromotedASCReady(UCGAS_AbilitySystemComponent* PromotedASC);

	/** 批处理更新标志：为 true 时 CommitSlotStatChange 与 ApplyTagBitChange 跳过冗余的重调度与刷新 */
	bool bIsBatchUpdating = false;

	bool IsBatchUpdating() const { return bIsBatchUpdating; }
	void SetBatchUpdating(bool bInBatch) { bIsBatchUpdating = bInBatch; }

	struct FScopedBatchUpdate
	{
		bool& Flag;
		bool bPreviousValue;
		explicit FScopedBatchUpdate(bool& InFlag) : Flag(InFlag), bPreviousValue(InFlag) { Flag = true; }
		~FScopedBatchUpdate() { Flag = bPreviousValue; }
	};

	/** 读档状态恢复标志：为 true 时 ApplyTagBitChange 抑制中间零散广播，由 RestoreState 完毕后统一原子广播 */
	bool bIsRestoringState = false;

	bool IsRestoringState() const { return bIsRestoringState; }

	// ---- WP5 系列：LOD、惰性求值与客户端外推 ----

	/** 获取当前模拟 LOD 级别 (WP5.3) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|LOD")
	ESGAS_SimLOD GetSimLOD() const { return CurrentLOD; }

	/** 设置当前模拟 LOD 级别 (服务端权威；由 SimulationSubsystem 动态调度或外部指定) */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|LOD")
	void SetSimLOD(ESGAS_SimLOD InLOD);

	/** 刷新并同步所有属性的惰性求值锚点 (WP5.2) */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|求值")
	void RefreshAllAnchors(double CurrentSimTime);

	/** 获取指定属性的惰性求值锚点 (WP5.2) */
	const FSGAS_StatAnchor& GetStatAnchor(ESGAS_Stat Stat) const;
	const FSGAS_StatAnchor& GetStatAnchor(FSGAS_StatId StatId) const;
	const FSGAS_StatAnchor& GetStatAnchorBySlot(uint8 SlotIndex) const;

	/** 预测下一次跨越阈值触发状态改变的最早 SimTime 时钟时间戳 (WP5.1) */
	double ComputeNextThresholdEventTime(double InCurrentSimTime, ESGAS_Stat& OutStat) const;

	/** 获取客户端外推属性快照列表 (WP5.6) */
	const TArray<FSGAS_ExtrapolatedStat>& GetExtrapolatedStats() const { return ExtrapolatedStats; }

	/** 按变化/偏差阈值增量同步服务端外推数据到客户端 (WP5.6) */
	void SyncExtrapolatedStats(double CurrentSimTime);

	/** 注册切片桶索引 (INDEX_NONE 为未分配) */
	int32 RegisteredBucketIndex = INDEX_NONE;

	/** 记录当前组件在最小堆中的预测唤醒时间 (-1.0 表示未排期或已出堆) */
	double ScheduledWakeSimTime = -1.0;

	/** 阈值事件调度代数令牌，递增以实现最小堆过期事件的 O(1) 惰性失效 */
	uint32 ScheduleGeneration = 0;

	// ---- Save / Load ----

	/** Stable identifier used by SaveGame to round-trip this NPC across save slots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame,
		Category = "SimGAS|存档",
		meta = (DisplayName = "存档标识",
			ToolTip = "用于存档 / 加载的稳定标识 (如 Mary / Elder_John). NAME_None=不参与存档"))
	FName SimNPCIdentifier;

	/**
	 * Server-only atomic restore: clears DecayAccumulator, aligns LastSimTime to current SimTime,
	 * restores stats + tag bitmap + rule states, then broadcasts diffs atomically after full restoration.
	 */
	void RestoreState(const FSGAS_RuntimeStats& NewStats, const FSGAS_TagMask& NewTagMask);

	// ---- Tag bitmap ----

	/** Designer asset that maps Sim.* tags to bit indices (0..63). Replicated via Push Model (COND_None). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated,
		Category = "SimGAS|标签",
		meta = (DisplayName = "标签注册表",
			ToolTip = "Sim.* 标签到 0..63 bit 的映射 DataAsset"))
	TObjectPtr<USGAS_TagRegistry> TagRegistry;

	/** Designer-prepared starter tags applied at BeginPlay (server side). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|标签",
		meta = (DisplayName = "初始标签",
			ToolTip = "BeginPlay (服务端) 时烘焙到 TagMask 的标签集合",
			Categories = "Sim"))
	FGameplayTagContainer InitialTags;

	/**
	 * Stat -> Tag threshold rule sets. Replicated via Push Model (COND_None) so runtime
	 * ReinitializeNPC / SpawnTestPack mutations stay consistent for debug/HUD inspection,
	 * while actual threshold evaluation remains strictly server-authoritative.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated,
		Category = "SimGAS|阈值",
		meta = (DisplayName = "阈值规则集",
			ToolTip = "每条规则集是一个 DataAsset (例如 DA_SGAS_Personality_*); 多个规则集取并集生效（服务端权威评估）"))
	TArray<TObjectPtr<USGAS_StatThresholdRuleSet>> ThresholdRuleSets;

	/** Rebuilds CompiledRules index from ThresholdRuleSets + StatRegistry and resets RuleStates. */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|阈值")
	void BuildThresholdIndex();

	/** Re-evaluate every rule against current RuntimeStats (server-only). */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|阈值")
	void EvaluateAllThresholds();

	/** 层级父标签 O(1) 匹配：若 NPC 拥有 Tag 自身或其任一已注册子孙标签返回 true */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|标签")
	bool HasTag(UPARAM(meta = (Categories = "Sim")) FGameplayTag Tag) const;

	/** 精确叶子位 O(1) 匹配：仅当 Tag 本身对应的位为 1 时返回 true */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|标签")
	bool HasTagExact(UPARAM(meta = (Categories = "Sim")) FGameplayTag Tag) const;

	/** 互斥组处理策略：Override（覆盖同组其他标签）或 Reject（已有同组激活标签时拒绝加入） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "SimGAS|标签",
		meta = (DisplayName = "互斥组策略 (Exclusive Group Policy)"))
	ESGAS_ExclusiveGroupPolicy ExclusiveGroupPolicy = ESGAS_ExclusiveGroupPolicy::Override;

	void SetExclusiveGroupPolicy(ESGAS_ExclusiveGroupPolicy InPolicy) { ExclusiveGroupPolicy = InPolicy; }
	ESGAS_ExclusiveGroupPolicy GetExclusiveGroupPolicy() const { return ExclusiveGroupPolicy; }

	/**
	 * 服务端权威：向特定来源注册添加标签。
	 * 仅在总引用计数从 0 -> 1 时翻转位图并广播；自动执行互斥组冲突处理。
	 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|标签")
	bool AddSimTag(UPARAM(meta = (Categories = "Sim")) FGameplayTag Tag, const FSGAS_TagSource& Source);

	bool AddSimTag(FGameplayTag Tag) { return AddSimTag(Tag, FSGAS_TagSource::DefaultSource); }

	/**
	 * 服务端权威：从特定来源注销移除标签。
	 * 仅在总引用计数从 1 -> 0 时清除位图并广播。
	 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|标签")
	bool RemoveSimTag(UPARAM(meta = (Categories = "Sim")) FGameplayTag Tag, const FSGAS_TagSource& Source);

	bool RemoveSimTag(FGameplayTag Tag) { return RemoveSimTag(Tag, FSGAS_TagSource::DefaultSource); }

	/** 获取指定标签当前的来源总引用计数 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|标签")
	int32 GetSimTagSourceCount(UPARAM(meta = (Categories = "Sim")) FGameplayTag Tag) const;

	/** 获取特定来源对指定标签的引用计数 */
	int32 GetSimTagSourceCountFor(FGameplayTag Tag, const FSGAS_TagSource& Source) const;

	/** 清空指定标签的所有来源引用并关闭位图 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|标签")
	void ClearSimTagAllSources(UPARAM(meta = (Categories = "Sim")) FGameplayTag Tag);

	/** 移除指定来源添加的所有标签引用 */
	void RemoveAllTagsFromSource(const FSGAS_TagSource& Source);

	/** Server-only: sets the tag's bit and replicates (uses DefaultSource). */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|标签")
	void AddTag(UPARAM(meta = (Categories = "Sim")) FGameplayTag Tag);

	/** Server-only: clears the tag's bit and replicates (uses DefaultSource). */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|标签")
	void RemoveTag(UPARAM(meta = (Categories = "Sim")) FGameplayTag Tag);

	/** Reads the current bitmap and writes every set bit's tag into Out. */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|标签")
	void GetOwnedTagsContainer(UPARAM(meta = (Categories = "Sim")) FGameplayTagContainer& Out) const;

	/** 获取当前激活的 Sim 标签掩码 (供 Debugger 与 SimulationSubsystem 查询) */
	FSGAS_TagMask GetActiveSimTags() const { return TagMask; }

	/** WP1.4 标准 Sim 标签变动动态委托 */
	UPROPERTY(BlueprintAssignable, Category = "SimGAS|事件",
		meta = (DisplayName = "Sim 标签变化事件 (OnSimTagChanged)"))
	FSGAS_OnTagChanged OnSimTagChanged;

	/** WP1.4 标准 Sim 标签变动原生 C++ 委托 */
	FSGAS_OnTagChangedNative OnSimTagChangedNative;

	/** 向后兼容旧标签变化委托 */
	UPROPERTY(BlueprintAssignable, Category = "SimGAS|事件",
		meta = (DisplayName = "标签变化事件"))
	FSGAS_OnTagChanged OnTagChanged;

	/** C++-only twin. Fires alongside OnTagChanged. */
	FSGAS_OnTagChangedNative OnTagChangedNative;

protected:
	virtual void OnRegister() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Resolves project defaults for StatRegistry / TagRegistry when unassigned. */
	void ResolveDesignerConfiguration();

	/** Unified 0..31 single-channel server stat writer (clamps, marks dirty, broadcasts, evaluates thresholds, updates anchor & schedules). */
	void CommitSlotStatChange(uint8 SlotIndex, uint8 NewValue, bool bResetAccumulator);

	/** Internal mutation — forwards legacy enum write to CommitSlotStatChange. */
	void ApplyStatChange(ESGAS_Stat Stat, uint8 NewValue);

	/** Emits per-stat OnStatChanged / OnSimStatChanged events for every byte that differs between Old and current. */
	void BroadcastStatDiffs(const FSGAS_RuntimeStats& OldStats);

	UFUNCTION()
	void OnRep_RuntimeStats(const FSGAS_RuntimeStats& OldRuntimeStats);

	UFUNCTION()
	void OnRep_TagMask(const FSGAS_TagMask& OldTagMask);

	UFUNCTION()
	void OnRep_SimTimeScale();

	/** Internal mutation — flips a bit, marks dirty, fires OnTagChanged on diff. */
	void ApplyTagBitChange(uint8 BitIndex, bool bSet);

	/** Emits per-tag OnTagChanged events for every bit that differs between Old and current. */
	void BroadcastTagDiffs(const FSGAS_TagMask& OldMask);

	UPROPERTY(VisibleAnywhere, ReplicatedUsing = OnRep_RuntimeStats,
		Category = "SimGAS|调试", meta = (DisplayName = "运行时属性"))
	FSGAS_RuntimeStats RuntimeStats;

	UPROPERTY(VisibleAnywhere, ReplicatedUsing = OnRep_TagMask,
		Category = "SimGAS|调试", meta = (DisplayName = "标签掩码"))
	FSGAS_TagMask TagMask;

	UFUNCTION()
	void OnRep_ExtrapolatedStats();

	/** 客户端外推属性快照表 (WP5.6 Push-Model 网络复制，仅在速率变化/跳变/偏差超阈值时推送) */
	UPROPERTY(VisibleInstanceOnly, ReplicatedUsing = OnRep_ExtrapolatedStats, Transient, Category = "SimGAS|网络",
		meta = (DisplayName = "客户端外推属性表"))
	TArray<FSGAS_ExtrapolatedStat> ExtrapolatedStats;

	/** 服务端推送至客户端的有效 SimTime 速率（0 表示暂停，>0 表示 TimeDilation），仅变动时标脏 */
	UPROPERTY(ReplicatedUsing = OnRep_SimTimeScale, Transient)
	float ReplicatedSimTimeScale = 1.0f;

	/** 属性惰性求值锚点数组 (WP5.2) */
	FSGAS_StatAnchor StatAnchors[FSGAS_RuntimeStats::NumStats];

	/** 当前模拟分级 (WP5.3) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "SimGAS|LOD", meta = (DisplayName = "当前模拟LOD"))
	ESGAS_SimLOD CurrentLOD = ESGAS_SimLOD::LOD0_Near;

	/** 服务端维护的各标签多来源引用计数表 (不网络复制) */
	TMap<FGameplayTag, FSGAS_TagSources> TagSourceMap;

	/** Human-readable snapshot of all RuntimeStats for the Details panel. */
	UPROPERTY(VisibleAnywhere, Transient, Category = "SimGAS|调试",
		meta = (DisplayName = "调试 - 属性值", MultiLine = "true"))
	FString DebugStatsDisplay;

	/** Button to manually trigger a string rebuild if UI appears out-of-sync */
	UFUNCTION(CallInEditor, Category = "SimGAS|调试")
	void ForceUpdateDebugStats();

	/** Per-stat fractional decay carry. Server-only, transient. */
	float DecayAccumulator[FSGAS_RuntimeStats::NumStats] = {};

	// ---- Threshold evaluation (server-only, transient) ------------------------

	/** 共享的不可变编译规则缓存 (WP5.7) */
	TSharedPtr<const FSGAS_CompiledRuleCache> CompiledRules;

	/** Parallel to FlattenedRules: latched ON/OFF state per rule (server-only). */
	TBitArray<> RuleStates;

	/** 标记规则在重建后尚未完成首次全量评估（防止 ElapsedSeconds <= 0 漏评死循环） */
	bool bThresholdEvaluationDirty = false;

	const TArray<FSGAS_StatThreshold>& GetFlattenedRules() const;

	/** 解析 StatId 对应的物理槽位索引 (0..31，优先旧枚举映射，次选 StatRegistry) */
	uint8 ResolveSlotForStatId(const FSGAS_StatId& StatId) const;

	/** 评估针对特定槽位 (0..31) 的所有阈值规则 */
	void EvaluateThresholdsForSlot(uint8 SlotIndex);

	/** Evaluate every threshold rule keyed to Stat against the current RuntimeStats value. */
	void EvaluateThresholdsForStat(ESGAS_Stat Stat);
	void EvaluateThresholdsForStat(FSGAS_StatId StatId);

	/** 检查是否存在未与当前 RuntimeStats 对齐的规则状态 */
	bool HasPendingThresholdMismatch() const;

	/** 刷新单个槽位的锚点参数 */
	void UpdateSingleStatAnchor(uint8 SlotIndex, double CurrentSimTime);

	/** 内部外推同步：bForceSync 为 false 时仅在速率变化、集合变更或外推误差超阈值时标脏推送 */
	void SyncExtrapolatedStatsInternal(double CurrentSimTime, bool bForceSync);

	/** 时钟回退时重置本地时钟、清零余量并重建锚点（由 SimulationSubsystem 调用） */
	void ResetSimulationClock(double NewSimTime);

	/** 服务端推送 SimTimeScale 至客户端（仅数值变动时标脏） */
	void SetReplicatedSimTimeScale(float InTimeScale);

	/** 缓存晋升后的 FullGAS 属性源，消除高频门面查询产生的堆内存分配与组件遍历 */
	mutable TWeakObjectPtr<UObject> CachedPromotedSource;
	class ICGAS_AttributeSource* ResolvePromotedAttributeSource() const;

	/** 统一解绑并按需重绑晋升态属性源代理委托（幂等） */
	void RebindPromotedAttributeSourceDelegates(UCGAS_AbilitySystemComponent* ExplicitASC = nullptr);

	/** Syncs DebugStatsDisplay from RuntimeStats raw bytes. Non-shipping only. */
	void UpdateDebugStats();

	/** Returns the new ON/OFF state of the rule given the current stat value and latched state. */
	static bool ComputeRuleState(uint8 StatValue, const FSGAS_StatThreshold& Rule, bool bCurrentlyOn);

	/** 在外部直接修改属性或标签前，先将历史累积衰减结清并推进 LastSimTime */
	void SettlePendingDecayBeforeExternalChange();

	/** 广播属性变动委托并处理常见别名标签分发 */
	void BroadcastAttributeChanged(const FGameplayTag& StatTag, float NewValue);

	FCGAS_OnAttributeChangedNative AttributeChangedNative;
	FCGAS_OnStateTagChangedNative StateTagChangedNative;
	FDelegateHandle PromotedAttributeChangedHandle;
	FDelegateHandle PromotedStateTagChangedHandle;

public:
	/** 服务端设置并同步角色 ClassInfo 与确定性随机种子 */
	void SetReplicatedPawnInitData(UCGAS_CharacterClassInfo* InClassInfo, int32 InSeed);

	/** 获取当前 Pawn 的初始化复制快照 (含 ClassInfo 与 RandomSeed) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|Init")
	const FSGAS_ReplicatedPawnInitData& GetReplicatedPawnInitData() const { return ReplicatedInitData; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|Init")
	int32 GetRandomSeed() const { return ReplicatedInitData.RandomSeed; }

	/** 获取确定性解析后的角色显示姓名 (缓存读取，随 ReplicatedInitData 自动失效) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|Persona")
	FText GetResolvedCharacterName() const;

	/** 获取确定性解析后的角色年龄 (岁) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|Persona")
	int32 GetResolvedAge() const;

	/** 获取确定性解析后的角色身高 (cm) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|Persona")
	float GetResolvedHeightCm() const;

	/** 获取确定性解析后的角色体重 (kg) */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|Persona")
	float GetResolvedWeightKg() const;

	/** 获取确定性解析后的角色性格与特质标签集合 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|Persona")
	FGameplayTagContainer GetResolvedPersonalityTags() const;

	/** 客户端收到 (ClassInfo, RandomSeed) 后确定性还原随机 Mesh、体型缩放、挂件与移动参数 */
	UFUNCTION()
	void OnRep_PawnInitData();

private:
	struct FSGAS_CachedPersonaData
	{
		TSoftObjectPtr<UCGAS_CharacterClassInfo> SourceClassInfo;
		int32 SourceSeed = 0;
		FText DisplayName;
		int32 Age = 0;
		float HeightCm = 0.0f;
		float WeightKg = 0.0f;
		FGameplayTagContainer PersonalityTags;
		bool bValid = false;
	};

	const FSGAS_CachedPersonaData& GetOrResolvePersonaCache() const;
	void ApplyPawnInitClassInfo(UCGAS_CharacterClassInfo* LoadedClassInfo);

	UPROPERTY(ReplicatedUsing = OnRep_PawnInitData, Transient)
	FSGAS_ReplicatedPawnInitData ReplicatedInitData;

	mutable FSGAS_CachedPersonaData CachedPersona;
	TSharedPtr<FStreamableHandle> PawnInitLoadHandle;
	bool bIsInitializingFromClassInfo = false;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FSGAS_NPCComponentBasicTest;
	friend class FSGAS_NPCComponentClassInfoTest;
	friend class FSGAS_NPCComponentInitFromRegistryTest;
	friend class FSGAS_NPCComponentOnRepTest;
	friend class FSGAS_NPCComponentTagBasicTest;
	friend class FSGAS_NPCComponentTagOnRepTest;
	friend class FSGAS_NPCComponentTagSourceCountingTest;
	friend class FSGAS_NPCComponentExclusiveGroupTest;
	friend class FSGAS_NPCComponentOnSimTagChangedTest;
	friend class FSGAS_SaveGameRoundtripTest;
	friend class FSGAS_SaveGameIdentifierFilterTest;
	friend class FSGAS_SaveGameRestoreStateTest;
	friend class FSGAS_ThresholdBasicTest;
	friend class FSGAS_ThresholdHysteresisTest;
	friend class FSGAS_ThresholdMultiRuleSetTest;
	friend class FSGAS_ThresholdSameTagUnionTest;
	friend class FSGAS_ThresholdDataValidationTest;
	friend class FSGAS_ThresholdAntiJitterTest;
	friend class FSGAS_NPCComponentSubByteDecayPrecisionTest;
	friend class FSGAS_NPCComponentSaturationOverflowTest;
	friend class FSGAS_SimulationTimeSlicingTest;
	friend class FSGAS_SimulationTimeDilationAndPauseTest;
	friend class FSGAS_SimulationMidwayRegisterTest;
	friend class FSGAS_RateModifierTest;
	friend class FSGAS_EventImpulseTest;
	friend class FSGAS_GlobalFactorTest;
	friend class FSGAS_RuleCycleValidationTest;
	friend class FSGAS_NPCComponentExternalStatMutationTest;
	friend class FSGAS_SaveGameRestoreHysteresisDeadBandTest;
	friend class FSGAS_NPCComponentCustomStatImpulseAndInitTest;
	friend class FSGAS_SaveGameRestoreDeduplicatedBroadcastTest;
#endif
};
