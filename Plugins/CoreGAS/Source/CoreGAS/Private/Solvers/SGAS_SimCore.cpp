// Copyright Cooker. All Rights Reserved.

#include "Solvers/SGAS_SimCore.h"

namespace SGAS_SimCorePriv
{
	static uint8 ResolveRuleSlot(const FSGAS_StatId& StatId, const USGAS_StatRegistry* StatRegistry)
	{
		if (!StatId.IsValid()) return static_cast<uint8>(INDEX_NONE);
		const ESGAS_Stat Legacy = StatId.ToLegacyEnum();
		if (Legacy != ESGAS_Stat::MAX_STATS) return static_cast<uint8>(Legacy);
		uint8 Slot = static_cast<uint8>(INDEX_NONE);
		if (StatRegistry && StatRegistry->TryGetSlotIndex(StatId, Slot) && Slot < FSGAS_RuntimeStats::NumStats)
		{
			return Slot;
		}
		return static_cast<uint8>(INDEX_NONE);
	}

	static bool MatchesConditionTag(const FGameplayTag& ConditionTag, const FSGAS_TagMask& TagMask, const USGAS_TagRegistry* TagRegistry)
	{
		// 空 ConditionTag 统一语义为“无条件恒生效”
		if (!ConditionTag.IsValid()) return true;
		if (!TagRegistry) return false;
		return TagMask.HasTag(ConditionTag, TagRegistry);
	}
}

bool FSGAS_SimCore::ComputeRuleState(uint8 StatValue, const FSGAS_StatThreshold& Rule, bool bCurrentlyOn)
{
	const uint8 Threshold = bCurrentlyOn ? Rule.GetExitThreshold() : Rule.GetEnterThreshold();
	switch (Rule.Comparison)
	{
	case ESGAS_ThresholdComparison::GreaterOrEqual: return StatValue >= Threshold;
	case ESGAS_ThresholdComparison::LessOrEqual:    return StatValue <= Threshold;
	case ESGAS_ThresholdComparison::Greater:        return StatValue > Threshold;
	case ESGAS_ThresholdComparison::Less:           return StatValue < Threshold;
	}
	return false;
}

TSharedRef<FSGAS_CompiledRuleCache> FSGAS_SimCore::CompileRulesForOfflineSim(
	const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
	const USGAS_StatRegistry* StatRegistry)
{
	TSharedRef<FSGAS_CompiledRuleCache> Cache = MakeShared<FSGAS_CompiledRuleCache>();

	for (const TObjectPtr<USGAS_StatThresholdRuleSet>& RuleSet : RuleSets)
	{
		if (!RuleSet) continue;

		for (const FSGAS_StatThreshold& Rule : RuleSet->ThresholdRules)
		{
			if (!Rule.TagToApply.IsValid()) continue;
			const FSGAS_StatId ResolvedStatId = Rule.GetResolvedStatId();
			if (!ResolvedStatId.IsValid()) continue;

			bool bFoundDuplicate = false;
			if (TArray<int32>* ExistingIndices = Cache->StatIdToRuleIndices.Find(ResolvedStatId))
			{
				for (int32 ExistingIdx : *ExistingIndices)
				{
					if (Cache->FlattenedRules[ExistingIdx].TagToApply == Rule.TagToApply)
					{
						bFoundDuplicate = true;
						if (Rule.Priority >= Cache->FlattenedRules[ExistingIdx].Priority)
						{
							Cache->FlattenedRules[ExistingIdx] = Rule;
						}
						break;
					}
				}
			}

			if (!bFoundDuplicate)
			{
				const int32 NewIdx = Cache->FlattenedRules.Add(Rule);
				const ESGAS_Stat LegacyStat = ResolvedStatId.ToLegacyEnum();
				if (LegacyStat != ESGAS_Stat::MAX_STATS)
				{
					Cache->StatToRuleIndices.FindOrAdd(LegacyStat).Add(NewIdx);
				}
				Cache->StatIdToRuleIndices.FindOrAdd(ResolvedStatId).Add(NewIdx);
				Cache->TagToRuleIndices.FindOrAdd(Rule.TagToApply).Add(NewIdx);

				const uint8 Slot = SGAS_SimCorePriv::ResolveRuleSlot(ResolvedStatId, StatRegistry);
				if (Slot < FSGAS_RuntimeStats::NumStats)
				{
					Cache->SlotToRuleIndices.FindOrAdd(Slot).Add(NewIdx);
				}
			}
		}

		for (const FSGAS_RateModifierRule& RateRule : RuleSet->RateModifierRules)
		{
			const FSGAS_StatId TargetId = RateRule.GetResolvedTargetStat();
			if (!TargetId.IsValid()) continue;
			if (!FMath::IsFinite(RateRule.RateMultiplier) || RateRule.RateMultiplier < 0.0f) continue;

			Cache->FlattenedRateModifierRules.Add(RateRule);
			if (RateRule.GlobalFactorTag.IsValid())
			{
				Cache->ReferencedGlobalFactors.Add(RateRule.GlobalFactorTag);
			}
		}
	}

	// 按 Priority 降序稳定排序速率修正规则并构建 O(1) 槽位与 StatId 索引
	Cache->FlattenedRateModifierRules.StableSort([](const FSGAS_RateModifierRule& A, const FSGAS_RateModifierRule& B)
	{
		return A.Priority > B.Priority;
	});

	for (int32 RuleIdx = 0; RuleIdx < Cache->FlattenedRateModifierRules.Num(); ++RuleIdx)
	{
		const FSGAS_StatId TargetId = Cache->FlattenedRateModifierRules[RuleIdx].GetResolvedTargetStat();
		if (!TargetId.IsValid()) continue;
		Cache->StatIdToRateRuleIndices.FindOrAdd(TargetId).Add(RuleIdx);
		const uint8 Slot = SGAS_SimCorePriv::ResolveRuleSlot(TargetId, StatRegistry);
		if (Slot < FSGAS_RuntimeStats::NumStats)
		{
			Cache->SlotToRateRuleIndices.FindOrAdd(Slot).Add(RuleIdx);
		}
	}

	return Cache;
}

float FSGAS_SimCore::ComputeRateMultiplierCompiled(
	uint8 SlotIndex,
	const FSGAS_StatId& StatId,
	const FSGAS_TagMask& TagMask,
	const USGAS_TagRegistry* TagRegistry,
	const FSGAS_CompiledRuleCache& CompiledCache,
	float GlobalRateFactor)
{
	const float SafeGlobalFactor = FMath::IsFinite(GlobalRateFactor) ? FMath::Max(0.0f, GlobalRateFactor) : 1.0f;
	float Multiplier = 1.0f;

	const TArray<int32>* Indices = nullptr;
	if (SlotIndex < FSGAS_RuntimeStats::NumStats)
	{
		Indices = CompiledCache.SlotToRateRuleIndices.Find(SlotIndex);
	}
	if (!Indices && StatId.IsValid())
	{
		Indices = CompiledCache.StatIdToRateRuleIndices.Find(StatId);
	}
	if (!Indices) return Multiplier;

	for (int32 RuleIdx : *Indices)
	{
		if (!CompiledCache.FlattenedRateModifierRules.IsValidIndex(RuleIdx)) continue;
		const FSGAS_RateModifierRule& Rule = CompiledCache.FlattenedRateModifierRules[RuleIdx];
		if (!SGAS_SimCorePriv::MatchesConditionTag(Rule.ConditionTag, TagMask, TagRegistry)) continue;

		float Factor = FMath::IsFinite(Rule.RateMultiplier) ? FMath::Max(0.0f, Rule.RateMultiplier) : 1.0f;
		if (Rule.GlobalFactorTag.IsValid()) Factor *= SafeGlobalFactor;
		Multiplier *= Factor;
	}

	return FMath::IsFinite(Multiplier) ? FMath::Max(0.0f, Multiplier) : 0.0f;
}

float FSGAS_SimCore::ComputeRateMultiplier(
	ESGAS_Stat Stat,
	const FSGAS_TagMask& TagMask,
	const USGAS_TagRegistry* TagRegistry,
	const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
	float GlobalRateFactor)
{
	return ComputeRateMultiplier(FSGAS_StatId::FromLegacyEnum(Stat), TagMask, TagRegistry, RuleSets, GlobalRateFactor);
}

float FSGAS_SimCore::ComputeRateMultiplier(
	FSGAS_StatId StatId,
	const FSGAS_TagMask& TagMask,
	const USGAS_TagRegistry* TagRegistry,
	const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
	float GlobalRateFactor)
{
	if (!StatId.IsValid()) return 1.0f;
	const TSharedRef<FSGAS_CompiledRuleCache> Compiled = CompileRulesForOfflineSim(RuleSets, nullptr);
	const uint8 Slot = SGAS_SimCorePriv::ResolveRuleSlot(StatId, nullptr);
	return ComputeRateMultiplierCompiled(Slot, StatId, TagMask, TagRegistry, Compiled.Get(), GlobalRateFactor);
}

void FSGAS_SimCore::StepCompiled(
	FSGAS_SimSnapshot& InOutState,
	float DeltaSeconds,
	const USGAS_StatRegistry* StatRegistry,
	const FSGAS_CompiledRuleCache& CompiledCache,
	const USGAS_TagRegistry* TagRegistry,
	float GlobalRateFactor)
{
	if (!StatRegistry || !FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.0f) return;

	InOutState.TransitionEvents.Reset();
	InOutState.Timestamp += DeltaSeconds;

	// 1. 按物理槽位 0..31 确定性推进衰减与数值累加（统一旧枚举与自定义槽位逻辑）
	for (uint8 SlotIndex = 0; SlotIndex < FSGAS_RuntimeStats::NumStats; ++SlotIndex)
	{
		const FSGAS_StatConfig* Cfg = StatRegistry->GetConfigBySlot(SlotIndex);
		if (!Cfg || !FMath::IsFinite(Cfg->DecayPerMinute) || Cfg->DecayPerMinute == 0.0f) continue;

		FSGAS_StatId StatId = Cfg->StatId;
		if (!StatId.IsValid() && SlotIndex < FSGAS_RuntimeStats::NumLegacyStats)
		{
			StatId = FSGAS_StatId::FromLegacyEnum(static_cast<ESGAS_Stat>(SlotIndex));
		}

		const float RateMultiplier = ComputeRateMultiplierCompiled(
			SlotIndex, StatId, InOutState.TagMask, TagRegistry, CompiledCache, GlobalRateFactor);
		const float Rate = Cfg->DecayPerMinute * RateMultiplier;
		if (!FMath::IsFinite(Rate) || Rate == 0.0f) continue;

		if (!FMath::IsFinite(InOutState.Accumulators[SlotIndex])) InOutState.Accumulators[SlotIndex] = 0.0f;
		InOutState.Accumulators[SlotIndex] += (Rate / 60.0f) * DeltaSeconds;
		if (!FMath::IsFinite(InOutState.Accumulators[SlotIndex]))
		{
			InOutState.Accumulators[SlotIndex] = 0.0f;
			continue;
		}

		if (InOutState.Accumulators[SlotIndex] >= 1.0f || InOutState.Accumulators[SlotIndex] <= -1.0f)
		{
			const int32 StepAmount = FMath::TruncToInt(InOutState.Accumulators[SlotIndex]);
			InOutState.Accumulators[SlotIndex] -= static_cast<float>(StepAmount);

			const uint8 OldVal = InOutState.Stats.GetStatBySlot(SlotIndex);
			const uint8 MaxVal = Cfg->MaxValue;
			const int64 NewSigned = FMath::Clamp<int64>(static_cast<int64>(OldVal) + static_cast<int64>(StepAmount), 0, static_cast<int64>(MaxVal));
			const uint8 NewVal = static_cast<uint8>(NewSigned);

			if ((NewVal == 0 && StepAmount < 0) || (NewVal == MaxVal && StepAmount > 0))
			{
				InOutState.Accumulators[SlotIndex] = 0.0f;
			}

			if (OldVal != NewVal)
			{
				InOutState.Stats.SetStatBySlot(SlotIndex, NewVal);
				const FString StatName = Cfg->DisplayName.IsEmpty() ? FString::Printf(TEXT("Stat_%d"), SlotIndex) : Cfg->DisplayName.ToString();
				InOutState.TransitionEvents.Add(FString::Printf(TEXT("[T=%.1fs] %s 数值变迁: %d -> %d (%+d)"), InOutState.Timestamp, *StatName, OldVal, NewVal, StepAmount));
			}
		}
	}

	// 2. 评估阈值规则并驱动标签跃迁（使用逐规则 RuleStates 杜绝同 Tag 多规则迟滞串扰）
	if (!TagRegistry) return;

	const TArray<FSGAS_StatThreshold>& FlattenedRules = CompiledCache.FlattenedRules;
	const int32 RuleCount = FlattenedRules.Num();

	if (!InOutState.bRuleStatesInitialized || InOutState.RuleStates.Num() != RuleCount)
	{
		InOutState.RuleStates.Init(false, RuleCount);
		for (int32 RuleIdx = 0; RuleIdx < RuleCount; ++RuleIdx)
		{
			const FSGAS_StatThreshold& Rule = FlattenedRules[RuleIdx];
			const uint8 SlotIndex = SGAS_SimCorePriv::ResolveRuleSlot(Rule.GetResolvedStatId(), StatRegistry);
			if (SlotIndex >= FSGAS_RuntimeStats::NumStats) continue;

			const bool bWasTagSet = InOutState.TagMask.HasTagExact(Rule.TagToApply, TagRegistry);
			if (bWasTagSet && ComputeRuleState(InOutState.Stats.Stats[SlotIndex], Rule, true))
			{
				InOutState.RuleStates[RuleIdx] = true;
			}
		}
		InOutState.bRuleStatesInitialized = true;
	}

	TSet<FGameplayTag> DesiredTags;
	for (int32 RuleIdx = 0; RuleIdx < RuleCount; ++RuleIdx)
	{
		const FSGAS_StatThreshold& Rule = FlattenedRules[RuleIdx];
		const uint8 SlotIndex = SGAS_SimCorePriv::ResolveRuleSlot(Rule.GetResolvedStatId(), StatRegistry);
		if (SlotIndex >= FSGAS_RuntimeStats::NumStats) continue;

		const uint8 StatVal = InOutState.Stats.Stats[SlotIndex];
		const bool bWasOn = InOutState.RuleStates[RuleIdx];
		const bool bShouldBeOn = ComputeRuleState(StatVal, Rule, bWasOn);
		InOutState.RuleStates[RuleIdx] = bShouldBeOn;
		if (bShouldBeOn) DesiredTags.Add(Rule.TagToApply);
	}

	// 3. 对比并应用标签变更与互斥组处理
	FSGAS_TagMask NewMask = InOutState.TagMask;

	// 检查移除已失效的规则托管标签
	for (uint8 Bit = 0; Bit < FSGAS_TagMask::MaxBits; ++Bit)
	{
		if (!InOutState.TagMask.Test(Bit)) continue;
		const FGameplayTag Tag = TagRegistry->GetTagByBit(Bit);
		if (Tag.IsValid() && !DesiredTags.Contains(Tag) && CompiledCache.TagToRuleIndices.Contains(Tag))
		{
			NewMask.Clear(Bit);
			InOutState.TransitionEvents.Add(FString::Printf(TEXT("[T=%.1fs] 移除标签: %s"), InOutState.Timestamp, *Tag.ToString()));
		}
	}

	// 应用新激活的标签（包含互斥组排他处理）
	for (const FGameplayTag& Tag : DesiredTags)
	{
		const int32 Bit = TagRegistry->GetBitIndex(Tag);
		if (Bit < 0) continue;
		const uint8 BitIndex = static_cast<uint8>(Bit);

		if (!NewMask.Test(BitIndex))
		{
			if (const FSGAS_TagBinding* Binding = TagRegistry->FindBinding(Tag))
			{
				if (Binding->ExclusiveGroup != NAME_None)
				{
					const FSGAS_TagMask GroupMask = TagRegistry->GetExclusiveGroupMask(Binding->ExclusiveGroup);
					FSGAS_TagMask ConflictMask = NewMask;
					ConflictMask.Intersect(GroupMask);
					ConflictMask.Clear(BitIndex);

					uint64 ConflictBits = ConflictMask.Bits;
					while (ConflictBits != 0)
					{
						const uint8 ConflictBit = static_cast<uint8>(FMath::CountTrailingZeros64(ConflictBits));
						const FGameplayTag ConflictTag = TagRegistry->GetTagByBit(ConflictBit);
						NewMask.Clear(ConflictBit);
						if (ConflictTag.IsValid())
						{
							InOutState.TransitionEvents.Add(FString::Printf(TEXT("[T=%.1fs] 互斥替换标签: %s (被 %s 顶替)"), InOutState.Timestamp, *ConflictTag.ToString(), *Tag.ToString()));
						}
						ConflictBits &= ~(uint64(1) << ConflictBit);
					}
				}
			}

			NewMask.Set(BitIndex);
			InOutState.TransitionEvents.Add(FString::Printf(TEXT("[T=%.1fs] 激活标签: %s"), InOutState.Timestamp, *Tag.ToString()));
		}
	}

	InOutState.TagMask = NewMask;
}

void FSGAS_SimCore::Step(
	FSGAS_SimSnapshot& InOutState,
	float DeltaSeconds,
	const USGAS_StatRegistry* StatRegistry,
	const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
	const USGAS_TagRegistry* TagRegistry,
	float GlobalRateFactor)
{
	if (!StatRegistry || !FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.0f) return;
	const TSharedRef<FSGAS_CompiledRuleCache> Compiled = CompileRulesForOfflineSim(RuleSets, StatRegistry);
	StepCompiled(InOutState, DeltaSeconds, StatRegistry, Compiled.Get(), TagRegistry, GlobalRateFactor);
}

FSGAS_SimTrajectory FSGAS_SimCore::Simulate(
	const FSGAS_SimSnapshot& InitialState,
	float TotalDuration,
	float StepInterval,
	const USGAS_StatRegistry* StatRegistry,
	const TArray<TObjectPtr<USGAS_StatThresholdRuleSet>>& RuleSets,
	const USGAS_TagRegistry* TagRegistry,
	float GlobalRateFactor)
{
	FSGAS_SimTrajectory Trajectory;
	if (!FMath::IsFinite(TotalDuration) || TotalDuration <= 0.0f || !FMath::IsFinite(StepInterval)) return Trajectory;

	const double EffectiveStep = static_cast<double>(FMath::Clamp(StepInterval, 0.05f, 5.0f));
	const double TargetDuration = static_cast<double>(TotalDuration);
	const TSharedRef<FSGAS_CompiledRuleCache> Compiled = CompileRulesForOfflineSim(RuleSets, StatRegistry);

	FSGAS_SimSnapshot Current = InitialState;
	Current.Timestamp = 0.0f;
	Current.TransitionEvents.Reset();

	// 记录起始点
	Trajectory.Snapshots.Add(Current);

	double Elapsed = 0.0;
	while (Elapsed + KINDA_SMALL_NUMBER < TargetDuration && Trajectory.TotalStepCount < MaxSimulationSteps)
	{
		const double DtDouble = FMath::Min(EffectiveStep, TargetDuration - Elapsed);
		const float Dt = static_cast<float>(DtDouble);
		StepCompiled(Current, Dt, StatRegistry, Compiled.Get(), TagRegistry, GlobalRateFactor);
		Elapsed += DtDouble;
		Trajectory.Snapshots.Add(Current);
		Trajectory.TotalStepCount++;
	}

	Trajectory.TotalSimulatedSeconds = static_cast<float>(Elapsed);
	return Trajectory;
}
