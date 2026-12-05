// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/SGAS_StatTypes.h"
#include "Data/SGAS_TagRegistry.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "SGAS_SimCore.generated.h"

/** 单一时间节点的模拟状态快照 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_SimSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SimGAS|Simulation")
	float Timestamp = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "SimGAS|Simulation")
	FSGAS_RuntimeStats Stats;

	UPROPERTY(BlueprintReadOnly, Category = "SimGAS|Simulation")
	FSGAS_TagMask TagMask;

	/** 记录当前时间步产生的状态或标签跃迁事件描述 */
	UPROPERTY(BlueprintReadOnly, Category = "SimGAS|Simulation")
	TArray<FString> TransitionEvents;

	/** 各属性内部亚整数衰减累加器缓存 */
	float Accumulators[FSGAS_RuntimeStats::NumStats] = {};

	/** 逐规则独立迟滞状态位图（与编译后 FlattenedRules 对齐，杜绝同 Tag 多规则迟滞串扰） */
	TBitArray<> RuleStates;

	/** RuleStates 是否已初始化 */
	bool bRuleStatesInitialized = false;

	FSGAS_SimSnapshot()
	{
		FMemory::Memzero(Accumulators, sizeof(Accumulators));
	}
};

/** 连续模拟的完整时序轨迹输出 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_SimTrajectory
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SimGAS|Simulation")
	TArray<FSGAS_SimSnapshot> Snapshots;

	UPROPERTY(BlueprintReadOnly, Category = "SimGAS|Simulation")
	float TotalSimulatedSeconds = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "SimGAS|Simulation")
	int32 TotalStepCount = 0;
};

/**
 * FSGAS_SimCore
 * 纯 C++ 无副作用、无依赖的轻量模拟推演核心。
 * 脱离 UWorld / AActor 独立运行，用于编辑器预测、快速推演与单元测试。
 */
struct COREGAS_API FSGAS_SimCore
{
public:
	/** 单次连续模拟最大步数安全上限，防止极大时长/非法步长引发 OOM 或死循环 */
	static constexpr int32 MaxSimulationSteps = 100000;

	/**
	 * 推进单一时间步长。
	 * @param InOutState 待更新的快照状态
	 * @param DeltaSeconds 步长时间（秒）
	 * @param StatRegistry 属性配置注册表（包含基准初值与衰减率）
	 * @param RuleSets 阈值与倍率规则集列表
	 * @param TagRegistry 标签位图与互斥组注册表
	 * @param GlobalRateFactor 全局外部环境倍率因子
	 */
	static void Step(
		FSGAS_SimSnapshot& InOutState,
		float DeltaSeconds,
		const USGAS_StatRegistry* StatRegistry,
		const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
		const USGAS_TagRegistry* TagRegistry,
		float GlobalRateFactor = 1.0f);

	/**
	 * 从初始状态连续推演指定时长，生成完整时序轨迹。
	 */
	static FSGAS_SimTrajectory Simulate(
		const FSGAS_SimSnapshot& InitialState,
		float TotalDuration,
		float StepInterval,
		const USGAS_StatRegistry* StatRegistry,
		const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
		const USGAS_TagRegistry* TagRegistry,
		float GlobalRateFactor = 1.0f);

	/** 计算特定属性在当前标签与规则下的综合速率倍率 (旧版枚举兼容) */
	static float ComputeRateMultiplier(
		ESGAS_Stat Stat,
		const FSGAS_TagMask& TagMask,
		const USGAS_TagRegistry* TagRegistry,
		const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
		float GlobalRateFactor = 1.0f);

	/** 计算特定 StatId 在当前标签与规则下的综合速率倍率 (支持 0..31 全部槽位) */
	static float ComputeRateMultiplier(
		FSGAS_StatId StatId,
		const FSGAS_TagMask& TagMask,
		const USGAS_TagRegistry* TagRegistry,
		const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
		float GlobalRateFactor = 1.0f);

	/** 评估单个规则条件在当前数值下是否应激活（考虑迟滞区间） */
	static bool ComputeRuleState(
		uint8 StatValue,
		const FSGAS_StatThreshold& Rule,
		bool bCurrentlyOn);

private:
	static TSharedRef<FSGAS_CompiledRuleCache> CompileRulesForOfflineSim(
		const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
		const USGAS_StatRegistry* StatRegistry);

	static float ComputeRateMultiplierCompiled(
		uint8 SlotIndex,
		const FSGAS_StatId& StatId,
		const FSGAS_TagMask& TagMask,
		const USGAS_TagRegistry* TagRegistry,
		const FSGAS_CompiledRuleCache& CompiledCache,
		float GlobalRateFactor);

	static void StepCompiled(
		FSGAS_SimSnapshot& InOutState,
		float DeltaSeconds,
		const USGAS_StatRegistry* StatRegistry,
		const FSGAS_CompiledRuleCache& CompiledCache,
		const USGAS_TagRegistry* TagRegistry,
		float GlobalRateFactor);
};
