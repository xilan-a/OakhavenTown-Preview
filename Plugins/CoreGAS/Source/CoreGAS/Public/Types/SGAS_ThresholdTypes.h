// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/CGAS_Tags.h"
#include "Types/SGAS_StatTypes.h"
#include "SGAS_ThresholdTypes.generated.h"

/**
 * Comparison operator used when a stat byte value is tested against a threshold
 * value to decide whether the bound tag should be applied.
 */
UENUM(BlueprintType)
enum class ESGAS_ThresholdComparison : uint8
{
	GreaterOrEqual UMETA(DisplayName = ">="),
	LessOrEqual    UMETA(DisplayName = "<="),
	Greater        UMETA(DisplayName = ">"),
	Less           UMETA(DisplayName = "<"),
};

/**
 * Single stat-to-tag threshold rule.
 *
 * "When ${StatId} ${Comparison} ${EnterThreshold}, add ${TagToApply}; exit when leaving ${ExitThreshold}."
 *
 * Hysteresis (optional): once the rule fires (tag applied), the *exit*
 * condition uses ExitThreshold to prevent edge-flicker near the boundary.
 *
 *   GTE Enter=220, Exit=210 -> enter when stat >= 220, exit when stat <  210
 *   LE  Enter=30,  Exit=40  -> enter when stat <= 30,  exit when stat >  40
 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_StatThreshold
{
	GENERATED_BODY()

	/** 监视的目标属性标识 (FSGAS_StatId，支持 0..31 全部槽位，推荐首选字段) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|阈值规则",
		meta = (DisplayName = "监视的属性 (StatId)", ToolTip = "评估这个属性的当前值是否满足下方比较条件"))
	FSGAS_StatId StatId;

	/** Which stat slot is being watched (旧枚举兼容 0..12，默认为 MAX_STATS 以优先消费 StatId). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|阈值规则",
		meta = (DisplayName = "监视的属性 (旧枚举兼容)", ToolTip = "仅旧资产兼容使用；新建规则请配置上方 StatId"))
	ESGAS_Stat Stat = ESGAS_Stat::MAX_STATS;

	/** Comparison operator. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|阈值规则",
		meta = (DisplayName = "比较运算符", ToolTip = ">= / <= / > / <"))
	ESGAS_ThresholdComparison Comparison = ESGAS_ThresholdComparison::GreaterOrEqual;

	/** 进入阈值：满足此条件时激活规则并挂载标签 (0..255) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|阈值规则",
		meta = (DisplayName = "进入阈值", ToolTip = "属性值满足比较条件时激活规则并挂上标签 (0-255)", ClampMin = "0", ClampMax = "255"))
	uint8 EnterThreshold = 200;

	/** 退出阈值：已激活状态下，脱离此边界时解除规则并移除标签 (迟滞防抖) (0..255) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|阈值规则",
		meta = (DisplayName = "退出阈值", ToolTip = "已激活状态下脱离此边界才移除标签 (0-255). 对于>=/>应<=EnterThreshold; 对于<=/<应>=EnterThreshold", ClampMin = "0", ClampMax = "255"))
	uint8 ExitThreshold = 200;

	/**
	 * Tag flipped on/off as the rule's evaluation changes. Restricted to the
	 * Sim.* namespace so designers can only pick well-known tags. The tag
	 * MUST be present in the NPC's USGAS_TagRegistry, otherwise AddTag/RemoveTag
	 * are silent no-ops.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|阈值规则",
		meta = (DisplayName = "应用标签", ToolTip = "条件满足时挂上 / 否则移除. 必须存在于 NPC 的 TagRegistry 否则静默无效", Categories = "Sim"))
	FGameplayTag TagToApply;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|Rule",
		meta = (DisplayName = "Priority", ToolTip = "When multiple rules apply the same Tag to the same Stat, higher priority wins. Default is 0."))
	int32 Priority = 0;

	FSGAS_StatThreshold() = default;

	FSGAS_StatThreshold(FSGAS_StatId InStatId, ESGAS_ThresholdComparison InCmp, uint8 InEnter, uint8 InExit, const FGameplayTag& InTag, int32 InPriority = 0)
		: StatId(InStatId), Stat(InStatId.ToLegacyEnum()), Comparison(InCmp), EnterThreshold(InEnter), ExitThreshold(InExit), TagToApply(InTag), Priority(InPriority)
	{
	}

	FSGAS_StatThreshold(ESGAS_Stat InStat, ESGAS_ThresholdComparison InCmp, uint8 InEnter, uint8 InExit, const FGameplayTag& InTag, int32 InPriority = 0)
		: StatId(FSGAS_StatId::FromLegacyEnum(InStat)), Stat(InStat), Comparison(InCmp), EnterThreshold(InEnter), ExitThreshold(InExit), TagToApply(InTag), Priority(InPriority)
	{
	}

	/** 获取解析后的目标 StatId (优先 StatId，次选兼容旧枚举) */
	FORCEINLINE FSGAS_StatId GetResolvedStatId() const
	{
		if (StatId.IsValid()) return StatId;
		if (Stat != ESGAS_Stat::MAX_STATS) return FSGAS_StatId::FromLegacyEnum(Stat);
		return FSGAS_StatId();
	}

	/** 获取生效的进入阈值 */
	FORCEINLINE uint8 GetEnterThreshold() const
	{
		return EnterThreshold;
	}

	/** 获取生效的退出阈值 */
	FORCEINLINE uint8 GetExitThreshold() const
	{
		return ExitThreshold;
	}

	/** 校验规则合法性（目标属性有效性、方向一致性、uint8 永假边界与有效标签） */
	bool IsValidRule(FString* OutError = nullptr) const
	{
		const FSGAS_StatId ResolvedStat = GetResolvedStatId();
		if (!ResolvedStat.IsValid())
		{
			if (OutError) *OutError = TEXT("StatId / Stat is invalid or unconfigured.");
			return false;
		}

		if (!TagToApply.IsValid())
		{
			if (OutError) *OutError = TEXT("TagToApply is invalid or empty.");
			return false;
		}

		const uint8 EffEnter = GetEnterThreshold();
		const uint8 EffExit = GetExitThreshold();

		switch (Comparison)
		{
		case ESGAS_ThresholdComparison::Greater:
			if (EffEnter == 255)
			{
				if (OutError) *OutError = TEXT("Greater (>) comparison with EnterThreshold == 255 is impossible for uint8 stats.");
				return false;
			}
			[[fallthrough]];
		case ESGAS_ThresholdComparison::GreaterOrEqual:
			if (EffExit > EffEnter)
			{
				if (OutError) *OutError = FString::Printf(TEXT("ExitThreshold (%d) cannot be greater than EnterThreshold (%d) for Greater/GreaterOrEqual comparison."), EffExit, EffEnter);
				return false;
			}
			break;
		case ESGAS_ThresholdComparison::Less:
			if (EffEnter == 0)
			{
				if (OutError) *OutError = TEXT("Less (<) comparison with EnterThreshold == 0 is impossible for uint8 stats.");
				return false;
			}
			[[fallthrough]];
		case ESGAS_ThresholdComparison::LessOrEqual:
			if (EffExit < EffEnter)
			{
				if (OutError) *OutError = FString::Printf(TEXT("ExitThreshold (%d) cannot be less than EnterThreshold (%d) for Less/LessOrEqual comparison."), EffExit, EffEnter);
				return false;
			}
			break;
		}

		return true;
	}
};

/**
 * 速率修正规则 (Rate Modifier Rule - WP3.4)
 * 当 NPC 拥有 ConditionTag 条件（或 ConditionTag 留空表示无条件恒生效）时，
 * 修改目标 Stat 的衰减倍率 (RateMultiplier)。
 * 可选关联全局环境因子标签 (GlobalFactorTag)，实现环境温度、客流拥挤度等全局影响。
 */
USTRUCT(BlueprintType)
struct COREGAS_API FSGAS_RateModifierRule
{
	GENERATED_BODY()

	/** 目标属性：衰减速率将被修正的属性 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|速率修正",
		meta = (DisplayName = "目标属性 (Target Stat)"))
	FSGAS_StatId TargetStat;

	/** 兼容旧枚举 (如果 TargetStat 未配置) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|速率修正",
		meta = (DisplayName = "目标属性 (旧枚举兼容)"))
	ESGAS_Stat TargetStatEnum = ESGAS_Stat::MAX_STATS;

	/** 触发标签条件：当 NPC 拥有此标签时生效；留空表示无条件恒生效（常与 GlobalFactorTag 配合） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|速率修正",
		meta = (DisplayName = "触发条件标签 (Condition Tag)", Categories = "Sim"))
	FGameplayTag ConditionTag;

	/** 速率倍率：满足条件时的基础修正倍率 (例如 1.5 表示加速 50%, 0.5 表示减速 50%, 0.0 表示暂停衰减) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|速率修正",
		meta = (DisplayName = "衰减倍率 (Rate Multiplier)", ClampMin = "0.0", UIMin = "0.0"))
	float RateMultiplier = 1.0f;

	/** 可选的环境因子标签：若指定，则额外乘以 SimulationSubsystem 中该环境因子的当前数值 (如 Sim.Factor.Temperature) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|速率修正",
		meta = (DisplayName = "关联环境因子标签 (Global Factor Tag)", Categories = "Sim.Factor,Environment"))
	FGameplayTag GlobalFactorTag;

	/** 优先级：同属性多条规则按 Priority 降序稳定求值 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SimGAS|速率修正",
		meta = (DisplayName = "优先级 (Priority)"))
	int32 Priority = 0;

	FSGAS_RateModifierRule() = default;

	FSGAS_RateModifierRule(FSGAS_StatId InTargetStat, const FGameplayTag& InConditionTag, float InMultiplier, const FGameplayTag& InFactorTag = FGameplayTag(), int32 InPriority = 0)
		: TargetStat(InTargetStat), ConditionTag(InConditionTag), RateMultiplier(InMultiplier), GlobalFactorTag(InFactorTag), Priority(InPriority)
	{
		TargetStatEnum = InTargetStat.ToLegacyEnum();
	}

	FSGAS_RateModifierRule(ESGAS_Stat InStat, const FGameplayTag& InConditionTag, float InMultiplier, const FGameplayTag& InFactorTag = FGameplayTag(), int32 InPriority = 0)
		: TargetStat(FSGAS_StatId::FromLegacyEnum(InStat)), TargetStatEnum(InStat), ConditionTag(InConditionTag), RateMultiplier(InMultiplier), GlobalFactorTag(InFactorTag), Priority(InPriority)
	{
	}

	/** 获取解析后的目标 StatId */
	FORCEINLINE FSGAS_StatId GetResolvedTargetStat() const
	{
		if (TargetStat.IsValid()) return TargetStat;
		if (TargetStatEnum != ESGAS_Stat::MAX_STATS) return FSGAS_StatId::FromLegacyEnum(TargetStatEnum);
		return FSGAS_StatId();
	}

	/** 校验单条规则合法性 */
	bool IsValidRule(FString* OutError = nullptr) const
	{
		const FSGAS_StatId ResolvedStat = GetResolvedTargetStat();
		if (!ResolvedStat.IsValid())
		{
			if (OutError) *OutError = TEXT("TargetStat is invalid or unconfigured.");
			return false;
		}

		if (!FMath::IsFinite(RateMultiplier) || RateMultiplier < 0.0f)
		{
			if (OutError) *OutError = FString::Printf(TEXT("RateMultiplier (%.2f) must be finite and non-negative."), RateMultiplier);
			return false;
		}

		const FGameplayTag SimRoot = CGAS_Tags::Sim::Root.GetTag();
		if (ConditionTag.IsValid() && SimRoot.IsValid() && (!ConditionTag.MatchesTag(SimRoot) || ConditionTag == SimRoot))
		{
			if (OutError) *OutError = FString::Printf(TEXT("ConditionTag [%s] must belong to 'Sim.*' namespace."), *ConditionTag.ToString());
			return false;
		}

		return true;
	}
};

/**
 * 跨 NPC 实例共享的不可变编译规则缓存 (WP5.7 / Section 4.1 内存优化)
 * 避免数千个 NPC 实例在堆内存中独立分配并复制 FlattenedRules 与索引映射。
 */
struct COREGAS_API FSGAS_CompiledRuleCache
{
	TArray<FSGAS_StatThreshold> FlattenedRules;
	TArray<FSGAS_RateModifierRule> FlattenedRateModifierRules;
	TMap<uint8, TArray<int32>> SlotToRuleIndices;
	TMap<ESGAS_Stat, TArray<int32>> StatToRuleIndices;
	TMap<FSGAS_StatId, TArray<int32>> StatIdToRuleIndices;
	TMap<FGameplayTag, TArray<int32>> TagToRuleIndices;
	TMap<uint8, TArray<int32>> SlotToRateRuleIndices;
	TMap<FSGAS_StatId, TArray<int32>> StatIdToRateRuleIndices;
	TSet<FGameplayTag> ReferencedGlobalFactors;
};
