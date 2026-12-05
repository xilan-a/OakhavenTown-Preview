// Copyright Cooker. All Rights Reserved.

#include "Data/SGAS_StatThresholdRuleSet.h"
#include "Types/CGAS_Tags.h"
#include "GameplayTagsManager.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

void USGAS_StatThresholdRuleSet::PostLoad()
{
	Super::PostLoad();

	// 兼容旧资产 (SchemaVersion < 2)：旧版 FSGAS_StatThreshold::Stat 默认为 ESGAS_Stat::Hunger，
	// 改为 MAX_STATS 后，delta 序列化未落盘的旧 Hunger 规则会加载为 MAX_STATS + 空 StatId，此处无损回填。
	if (SchemaVersion < 2)
	{
		for (FSGAS_StatThreshold& Rule : ThresholdRules)
		{
			if (!Rule.StatId.IsValid())
			{
				if (Rule.Stat == ESGAS_Stat::MAX_STATS && Rule.TagToApply.IsValid())
				{
					Rule.Stat = ESGAS_Stat::Hunger;
				}
				if (Rule.Stat != ESGAS_Stat::MAX_STATS)
				{
					Rule.StatId = FSGAS_StatId::FromLegacyEnum(Rule.Stat);
				}
			}
			else
			{
				Rule.Stat = Rule.StatId.ToLegacyEnum();
			}
		}
		SchemaVersion = 2;
	}
}

#if WITH_EDITOR
EDataValidationResult USGAS_StatThresholdRuleSet::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = CombineDataValidationResults(Super::IsDataValid(Context), EDataValidationResult::Valid);

	const FGameplayTag SimRoot = CGAS_Tags::Sim::Root.GetTag();
	const FGameplayTag SimFactorRoot = UGameplayTagsManager::Get().RequestGameplayTagDirectParent(CGAS_Tags::Sim::Factor::Temperature.GetTag());

	// 1. 校验阈值规则
	for (int32 Index = 0; Index < ThresholdRules.Num(); ++Index)
	{
		const FSGAS_StatThreshold& Rule = ThresholdRules[Index];
		FString RuleError;
		if (!Rule.IsValidRule(&RuleError))
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("RuleSet [%s] ThresholdRule [%d] 校验失败: %s"), *GetName(), Index, *RuleError)));
			Result = EDataValidationResult::Invalid;
		}

		// 检查 Tag 命名空间必须属于 Sim.*
		if (Rule.TagToApply.IsValid() && SimRoot.IsValid() && (!Rule.TagToApply.MatchesTag(SimRoot) || Rule.TagToApply == SimRoot))
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("RuleSet [%s] ThresholdRule [%d] Tag [%s] 不归属于 'Sim.*' 命名空间。"), *GetName(), Index, *Rule.TagToApply.ToString())));
			Result = EDataValidationResult::Invalid;
		}
	}

	// 2. 校验速率修正规则 (WP3.4)
	for (int32 Index = 0; Index < RateModifierRules.Num(); ++Index)
	{
		const FSGAS_RateModifierRule& RateRule = RateModifierRules[Index];
		FString RuleError;
		if (!RateRule.IsValidRule(&RuleError))
		{
			Context.AddError(FText::FromString(FString::Printf(TEXT("RuleSet [%s] RateModifierRule [%d] 校验失败: %s"), *GetName(), Index, *RuleError)));
			Result = EDataValidationResult::Invalid;
		}

		if (RateRule.GlobalFactorTag.IsValid() && SimFactorRoot.IsValid() &&
			(!RateRule.GlobalFactorTag.MatchesTag(SimFactorRoot) || RateRule.GlobalFactorTag == SimFactorRoot))
		{
			Context.AddWarning(FText::FromString(FString::Printf(TEXT("RuleSet [%s] RateModifierRule [%d] 环境因子标签 [%s] 建议使用 'Sim.Factor.*' 命名空间。"),
				*GetName(), Index, *RateRule.GlobalFactorTag.ToString())));
		}
	}

	// 3. 循环依赖检测 (Cycle Detection)
	TMap<FString, TArray<FString>> AdjacencyList;

	for (const FSGAS_StatThreshold& TRule : ThresholdRules)
	{
		if (!TRule.TagToApply.IsValid()) continue;
		const FSGAS_StatId StatId = TRule.GetResolvedStatId();
		if (!StatId.IsValid()) continue;
		const FString StatNode = FString::Printf(TEXT("Stat:%s"), *StatId.ToString());
		const FString TagNode = FString::Printf(TEXT("Tag:%s"), *TRule.TagToApply.ToString());
		AdjacencyList.FindOrAdd(StatNode).AddUnique(TagNode);
	}

	for (const FSGAS_RateModifierRule& RRule : RateModifierRules)
	{
		const FSGAS_StatId TargetStatId = RRule.GetResolvedTargetStat();
		if (!RRule.ConditionTag.IsValid() || !TargetStatId.IsValid()) continue;
		const FString TagNode = FString::Printf(TEXT("Tag:%s"), *RRule.ConditionTag.ToString());
		const FString StatNode = FString::Printf(TEXT("Stat:%s"), *TargetStatId.ToString());
		AdjacencyList.FindOrAdd(TagNode).AddUnique(StatNode);
	}

	// DFS 查找有向环 (0=未访问, 1=访问中, 2=已完成)
	TMap<FString, int32> VisitState;
	TArray<FString> CurrentPath;
	bool bHasCycle = false;
	FString CycleDescription;

	TFunction<bool(const FString&)> DfsVisit = [&](const FString& Node) -> bool
	{
		VisitState.Add(Node, 1);
		CurrentPath.Add(Node);

		if (const TArray<FString>* Neighbors = AdjacencyList.Find(Node))
		{
			for (const FString& Next : *Neighbors)
			{
				const int32 State = VisitState.FindRef(Next);
				if (State == 1)
				{
					const int32 CycleStart = CurrentPath.IndexOfByKey(Next);
					TArray<FString> CycleSlice;
					for (int32 i = CycleStart; i < CurrentPath.Num(); ++i) CycleSlice.Add(CurrentPath[i]);
					CycleSlice.Add(Next);
					CycleDescription = FString::Join(CycleSlice, TEXT(" -> "));
					return true;
				}
				if (State == 0 && DfsVisit(Next)) return true;
			}
		}

		CurrentPath.Pop();
		VisitState.Add(Node, 2);
		return false;
	};

	for (const TPair<FString, TArray<FString>>& Pair : AdjacencyList)
	{
		if (VisitState.FindRef(Pair.Key) == 0 && DfsVisit(Pair.Key))
		{
			bHasCycle = true;
			break;
		}
	}

	if (bHasCycle)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("CoreGAS", "RuleCycleDetected", "RuleSet [{0}] 检测到循环依赖链: {1}。"),
			FText::FromString(GetName()),
			FText::FromString(CycleDescription)));
		Result = EDataValidationResult::Invalid;
	}

	return Result;
}
#endif
