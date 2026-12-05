// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "GameplayTagContainer.h"
#include "Types/SGAS_StatTypes.h"
#include "Types/SGAS_ThresholdTypes.h"
#include "Ports/SGAS_TimeProvider.h"
#include "SGAS_SimulationSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSGAS_OnGlobalFactorChanged, FGameplayTag, FactorTag, float, NewValue);
DECLARE_MULTICAST_DELEGATE_TwoParams(FSGAS_OnGlobalFactorChangedNative, FGameplayTag, float);

class USGAS_NPCComponent;
class USGAS_StatRegistry;
class USGAS_StatThresholdRuleSet;
struct FSGAS_CompiledRuleCache;

/**
 * 集中式 SimGAS 模拟驱动子系统 (WP1.6 / WP5.x：时间切片、最小堆事件驱动、SimLOD 与共享规则缓存)
 */
UCLASS()
class COREGAS_API USGAS_SimulationSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FSGAS_SimulationSubsystemMultiSliceAccumulationTest;
	friend class FSGAS_SimulationSubsystemCachedCountAndMetricsTest;
#endif

public:
	/** 默认全量模拟周期（秒），即每个 NPC 平均每隔多久被处理一次 */
	static constexpr float DefaultSimulationInterval = 1.0f;

	/** 时间切片桶数量 (K 桶) */
	static constexpr int32 DefaultNumBuckets = 10;

	/** 单帧最大追帧切片数上限，防止卡顿螺旋 */
	static constexpr int32 MaxSlicesPerFrame = 8;

	/** LOD 升降级滞回带宽度（厘米），防止 NPC 在边界来回穿行抖动 */
	static constexpr double LODHysteresisBandCm = 200.0;

	// UTickableWorldSubsystem & FTickableGameObject interface
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** 注册 NPC 组件到当前最短切片桶中（支持在迭代遍历期间延迟排队） */
	void RegisterComponent(USGAS_NPCComponent* Component);

	/** 安全注销组件（支持在迭代遍历中延迟排队） */
	void UnregisterComponent(USGAS_NPCComponent* Component);

	/** 按照时间切片模式推进单个桶的模拟 (由 Ticker 驱动或测试调用) */
	void TickSimulationSliced(float DeltaSeconds);

	/** 一次性全量推进所有桶的模拟 (保持向后兼容现有测试) */
	void TickSimulation(float DeltaSeconds);

	/** 当前注册的有效组件总数 */
	int32 GetRegisteredComponentCount() const;

	// ---- SimTime & 时钟管理 ----

	/** 获取当前 SimTime（秒） */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|时间")
	double GetCurrentSimTime() const { return CurrentSimTime; }

	/** 设置当前 SimTime（若发生时钟回退，自动重置所有注册组件时钟/锚点并重建事件堆） */
	void SetCurrentSimTime(double InSimTime);

	/** 客户端双向同步服务端时钟与倍速/暂停状态（由 OnRep_ExtrapolatedStats / OnRep_SimTimeScale 调用） */
	void SyncClientClockState(double ServerSimTime, float InReplicatedTimeScale);

	/** 设置时间膨胀倍速 (TimeDilation, 例如 1.0, 2.0, 0.5) */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|时间")
	void SetTimeDilation(float InDilation);

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|时间")
	float GetTimeDilation() const { return TimeDilation; }

	/** 设置是否暂停模拟 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|时间")
	void SetPaused(bool bInPaused);

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|时间")
	bool IsPaused() const { return bIsPaused; }

	/** 注入外部时钟源 (例如游戏昼夜、营业时间) */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|时间")
	void SetCustomTimeProvider(const TScriptInterface<ISGAS_TimeProvider>& InProvider);

	UFUNCTION(BlueprintCallable, Category = "SimGAS|时间")
	void ClearCustomTimeProvider();

	// ---- 环境因素输入 (Global Environmental Factors - WP3.4) ----

	/** 服务端权威：设置全局环境因子数值 (例如 Sim.Factor.Temperature=1.5) */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|环境")
	void SetGlobalFactor(UPARAM(meta = (Categories = "Sim.Factor,Environment")) FGameplayTag FactorTag, float Value);

	/** 获取全局环境因子数值，若未设置则返回 DefaultValue */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|环境")
	float GetGlobalFactor(UPARAM(meta = (Categories = "Sim.Factor,Environment")) FGameplayTag FactorTag, float DefaultValue = 1.0f) const;

	/** 服务端权威：清除指定的全局环境因子 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|环境")
	void ClearGlobalFactor(UPARAM(meta = (Categories = "Sim.Factor,Environment")) FGameplayTag FactorTag);

	/** 获取全部已注册的环境因子映射表 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|环境")
	const TMap<FGameplayTag, float>& GetAllGlobalFactors() const { return GlobalFactors; }

	/** 全局环境因子变更事件 (动态委托) */
	UPROPERTY(BlueprintAssignable, Category = "SimGAS|环境")
	FSGAS_OnGlobalFactorChanged OnGlobalFactorChanged;

	/** 全局环境因子变更事件 (原生 C++ 委托) */
	FSGAS_OnGlobalFactorChangedNative OnGlobalFactorChangedNative;

	// ---- 性能统计 ----
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|调试")
	float GetLastFrameSimulationTimeMs() const { return LastFrameSimulationTimeMs; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|调试")
	int32 GetLastFrameProcessedCount() const { return LastFrameProcessedCount; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|调试")
	int32 GetCurrentBucketIndex() const { return CurrentBucketIndex; }

	/** 获取所有当前已注册的有效 NPC 组件快照 */
	void GetAllRegisteredComponents(TArray<USGAS_NPCComponent*>& OutComponents) const;

	// ---- 事件驱动调度 (WP5.1) 与 模拟 LOD (WP5.3) ----

	/** 注册或重新计划某个 NPC 的下一次阈值事件到最小堆中 (WP5.1) */
	void ScheduleThresholdEvent(USGAS_NPCComponent* Component);

	/** 处理到期的事件堆顶 (推进到期 NPC 的模拟并触发阈值事件) (WP5.1) */
	void ProcessScheduledEvents();

	/** 获取当前最小堆中挂起的事件数量 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|调度")
	int32 GetScheduledEventCount() const { return ScheduledEvents.Num(); }

	/** 动态更新所有已注册组件的视距 LOD 层级 (WP5.3) */
	void UpdateSimulationLODs();

	/** 显式覆盖 LOD0 与 LOD1 的距离阈值 (单位: 厘米) */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|LOD")
	void SetLODDistances(float InLOD0MaxDistance, float InLOD1MaxDistance);

	/** 清除显式距离覆盖，恢复实时读取 UCGAS_DeveloperSettings::GetActiveConfig() */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|LOD")
	void ClearLODDistanceOverride() { bHasExplicitLODDistanceOverride = false; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|LOD")
	float GetLOD0MaxDistance() const;

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "SimGAS|LOD")
	float GetLOD1MaxDistance() const;

	/** 获取或编译规则共享缓存 (WP5.7，纳入可选 StatRegistry 以完整索引 13..31 自定义槽位) */
	TSharedPtr<const FSGAS_CompiledRuleCache> GetOrCompileRuleCache(
		const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
		const USGAS_StatRegistry* StatRegistry = nullptr);

	/** 纯编译规则缓存静态工具（供子系统与无 World 离线组件共享单一实现） */
	static TSharedRef<FSGAS_CompiledRuleCache> CompileRuleCache(
		const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
		const USGAS_StatRegistry* StatRegistry = nullptr);

	/** 清空跨实例共享规则缓存 (RuleCacheMap)，用于编辑器热改或运行时资产刷新 */
	UFUNCTION(BlueprintCallable, Category = "SimGAS|规则")
	void InvalidateAllRuleCaches();

	/** 万人压测 Actor 集合引用 (以 Subsystem 成员管理，替代静态变量) */
	TArray<TWeakObjectPtr<AActor>>& GetSpawnedBenchmarkCrowd() { return SpawnedBenchmarkCrowd; }

#if !UE_BUILD_SHIPPING
	static void SpawnTestPack(const TArray<FString>& Args, UWorld* World);

	/** 控制台调试命令：Dump NPC 状态信息 */
	static void ConsoleCmd_Dump(const TArray<FString>& Args, UWorld* World);

	/** 控制台调试命令：动态修改指定 NPC 的属性数值 (服务端权威) */
	static void ConsoleCmd_SetStat(const TArray<FString>& Args, UWorld* World);

	/** 控制台调试命令：调节 SimTime 时钟倍率或暂停 (服务端权威) */
	static void ConsoleCmd_TimeScale(const TArray<FString>& Args, UWorld* World);
#endif

private:
	struct FScopedIterationGuard
	{
		USGAS_SimulationSubsystem& Owner;
		explicit FScopedIterationGuard(USGAS_SimulationSubsystem& InOwner);
		~FScopedIterationGuard();
	};

	FORCEINLINE bool IsIteratingBuckets() const { return IterationDepth > 0 || bIsIterating; }
	bool IsServer() const;
	void RegisterComponentInternal(USGAS_NPCComponent* Component);
	void FlushPendingContainerOps();
	void ScheduleThresholdEventWithTime(USGAS_NPCComponent* Component, double WakeSimTime, ESGAS_Stat Stat);
	void RebalanceBuckets(int32 NewBucketCount);
	void HandleClockRewind(double NewSimTime);
	void SyncSimTimeScaleToComponents();
	void RefreshComponentsForConfigChange(const struct FCGAS_FeatureConfig& ActiveConfig);

	/** 更新 SimTime 时钟 */
	void AdvanceSimTime(float DeltaSeconds);

#if WITH_EDITOR
	void HandleEditorObjectPropertyChanged(UObject* Object, struct FPropertyChangedEvent& PropertyChangedEvent);
	FDelegateHandle ObjectPropertyChangedHandle;
#endif

	/** 时间切片累加器 (秒) */
	float SlicedAccumulator = 0.0f;

	struct FSGAS_RuleCacheKey
	{
		TArray<TWeakObjectPtr<const USGAS_StatThresholdRuleSet>> RuleSets;
		TWeakObjectPtr<const USGAS_StatRegistry> StatRegistry;

		bool operator==(const FSGAS_RuleCacheKey& Other) const
		{
			if (!StatRegistry.HasSameIndexAndSerialNumber(Other.StatRegistry)) return false;
			if (RuleSets.Num() != Other.RuleSets.Num()) return false;
			for (int32 i = 0; i < RuleSets.Num(); ++i)
			{
				if (!RuleSets[i].HasSameIndexAndSerialNumber(Other.RuleSets[i])) return false;
			}
			return true;
		}

		bool HasStaleReferences() const
		{
			if (StatRegistry.IsStale()) return true;
			for (const TWeakObjectPtr<const USGAS_StatThresholdRuleSet>& Set : RuleSets)
			{
				if (Set.IsStale()) return true;
			}
			return false;
		}

		friend uint32 GetTypeHash(const FSGAS_RuleCacheKey& Key)
		{
			uint32 Hash = GetTypeHash(Key.StatRegistry);
			for (const TWeakObjectPtr<const USGAS_StatThresholdRuleSet>& Set : Key.RuleSets)
			{
				Hash = HashCombine(Hash, GetTypeHash(Set));
			}
			return Hash;
		}
	};

	/** 跨实例共享编译规则缓存 (FSGAS_RuleCacheKey -> Cache) */
	TMap<FSGAS_RuleCacheKey, TSharedPtr<const FSGAS_CompiledRuleCache>> RuleCacheMap;

	/** 已注册组件数量的高性能 O(1) 计数器 */
	int32 CachedRegisteredCount = 0;

	/** 压测 Actor 引用表 */
	TArray<TWeakObjectPtr<AActor>> SpawnedBenchmarkCrowd;

	/** 当前 SimTime（秒） */
	double CurrentSimTime = 0.0;

	/** 时间膨胀倍率 */
	float TimeDilation = 1.0f;

	/** 是否暂停 */
	bool bIsPaused = false;

	/** 外部自定义时钟提供者 */
	UPROPERTY()
	TScriptInterface<ISGAS_TimeProvider> CustomTimeProvider;

	/** 时间切片桶数组 (K 个桶) */
	TArray<TArray<TWeakObjectPtr<USGAS_NPCComponent>>> SlicedBuckets;

	/** 当前正在处理的桶索引 */
	int32 CurrentBucketIndex = 0;

	/** 统计性能数据 */
	float LastFrameSimulationTimeMs = 0.0f;
	int32 LastFrameProcessedCount = 0;

	/** 防重入/嵌套安全遍历守卫与延迟容器操作队列 */
	int32 IterationDepth = 0;
	bool bIsIterating = false;
	TArray<TWeakObjectPtr<USGAS_NPCComponent>> PendingRegisters;
	TArray<TWeakObjectPtr<USGAS_NPCComponent>> PendingUnregisters;

	/** 全局环境因子表 (Tag -> Value) */
	UPROPERTY(Transient, meta = (Categories = "Sim.Factor,Environment"))
	TMap<FGameplayTag, float> GlobalFactors;

	struct FSGAS_ScheduledThresholdEvent
	{
		TWeakObjectPtr<USGAS_NPCComponent> Component;
		double WakeSimTime = 0.0;
		ESGAS_Stat Stat = ESGAS_Stat::MAX_STATS;
		uint32 Generation = 0;

		bool operator<(const FSGAS_ScheduledThresholdEvent& Other) const
		{
			// UE TArray::HeapPush/HeapPop/Heapify uses TLess<> (min-heap):
			// smaller WakeSimTime must compare less so the earliest event sits at Heap[0].
			return WakeSimTime < Other.WakeSimTime;
		}
	};

	/** 事件驱动最小堆 (WP5.1) */
	TArray<FSGAS_ScheduledThresholdEvent> ScheduledEvents;

	/** LOD 距离阈值 (厘米, WP5.3) */
	float LOD0_MaxDistance = 2000.0f;
	float LOD1_MaxDistance = 6000.0f;
	bool bHasExplicitLODDistanceOverride = false;

	/** 运行期配置热切换边缘检测缓存 */
	bool bLastEnableSimLOD = true;
	bool bLastEnableSimGAS = true;
	float LastGlobalDecayScale = 1.0f;

	/** LOD 周期性刷新定时器 */
	float LODCheckTimer = 0.0f;
	float LODCheckInterval = 1.0f;

	/** LOD1 降频轮询计数器 */
	int32 LOD1CycleCounter = 0;
};
