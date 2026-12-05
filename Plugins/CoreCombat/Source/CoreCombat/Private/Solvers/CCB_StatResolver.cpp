// Copyright @Xilan

#include "Solvers/CCB_StatResolver.h"

namespace
{
	bool IsSourceIdGreater(const FGuid& A, const FGuid& B)
	{
		if (A.A != B.A) return A.A > B.A;
		if (A.B != B.B) return A.B > B.B;
		if (A.C != B.C) return A.C > B.C;
		return A.D > B.D;
	}

	void AccumulateModifiersForKey(
		ECCB_StatKey Key,
		const FCCB_StatMetadata* Meta,
		const TArray<FCCB_StatModifier>& Modifiers,
		const FGameplayTagContainer* ActiveStateTags,
		FCCB_StaticStatAccumulator& InOutAcc)
	{
		for (const FCCB_StatModifier& Mod : Modifiers)
		{
			if (Mod.Key != Key) continue;
			if (!FMath::IsFinite(Mod.Value)) continue;
			if (Meta && !Meta->IsOpAllowed(Mod.Op)) continue;
			if (Mod.ConditionTag.IsValid())
			{
				if (!ActiveStateTags) continue;
				if (!ActiveStateTags->HasTag(Mod.ConditionTag)) continue;
			}

			switch (Mod.Op)
			{
			case ECCB_StatModifierOp::Add:
				InOutAcc.SumAdd += Mod.Value;
				break;
			case ECCB_StatModifierOp::AddPct:
				InOutAcc.SumAddPct += Mod.Value;
				break;
			case ECCB_StatModifierOp::Mul:
				InOutAcc.ProdMul *= Mod.Value;
				break;
			case ECCB_StatModifierOp::Override:
				if (!InOutAcc.bHasOverride
					|| Mod.Priority > InOutAcc.OverridePriority
					|| (Mod.Priority == InOutAcc.OverridePriority && IsSourceIdGreater(Mod.SourceId, InOutAcc.OverrideSourceId)))
				{
					InOutAcc.OverridePriority = Mod.Priority;
					InOutAcc.OverrideValue = Mod.Value;
					InOutAcc.OverrideSourceId = Mod.SourceId;
					InOutAcc.bHasOverride = true;
				}
				break;
			default:
				break;
			}
		}
	}

	float FinalizeStatAccumulator(const FCCB_StaticStatAccumulator& Acc, const FCCB_StatMetadata* Meta)
	{
		const float SafeBase = FMath::IsFinite(Acc.BaseValue) ? Acc.BaseValue : (Meta ? Meta->DefaultValue : 0.0f);
		float Result = Acc.bHasOverride
			? Acc.OverrideValue
			: (SafeBase + Acc.SumAdd) * (1.0f + Acc.SumAddPct) * Acc.ProdMul;

		if (!FMath::IsFinite(Result)) Result = SafeBase;

		if (Meta)
		{
			if (Meta->ValueType == ECCB_StatValueType::Integer)
			{
				Result = FMath::RoundToFloat(Result);
			}
			Result = FMath::Clamp(Result, Meta->MinValue, Meta->MaxValue);
		}
		return Result;
	}
}

void FCCB_StatResolver::ResolveStaticLayer(
	const FCCB_DenseStatArray& BaseValues,
	const TArray<FCCB_StatModifier>& InModifiers,
	FCCB_DenseStatArray& OutResolvedStats,
	TArray<FCCB_StatModifier>& OutConditionalModifiers)
{
	OutConditionalModifiers.Reset();
	TArray<FCCB_StatModifier> StaticModifiers;
	StaticModifiers.Reserve(InModifiers.Num());

	TMap<ECCB_StatKey, int32> ConditionalCountsPerKey;

	for (const FCCB_StatModifier& Mod : InModifiers)
	{
		if (Mod.Key == ECCB_StatKey::Invalid || static_cast<uint8>(Mod.Key) >= CCB_STAT_KEY_COUNT) continue;
		if (!FMath::IsFinite(Mod.Value)) continue;

		if (Mod.ConditionTag.IsValid())
		{
			const FCCB_StatMetadata* Meta = FCCB_StatRegistry::GetMetadata(Mod.Key);
			if (Meta && !Meta->bAllowConditionalModifiers) continue;

			int32& KeyCount = ConditionalCountsPerKey.FindOrAdd(Mod.Key);
			if (KeyCount < CCB_MAX_CONDITIONAL_MODIFIERS_PER_KEY && OutConditionalModifiers.Num() < CCB_MAX_CONDITIONAL_MODIFIERS_TOTAL)
			{
				OutConditionalModifiers.Add(Mod);
				++KeyCount;
			}
			continue;
		}

		StaticModifiers.Add(Mod);
	}

	if (OutResolvedStats.Values.Num() != CCB_STAT_KEY_COUNT)
	{
		OutResolvedStats.Values.Init(0.0f, CCB_STAT_KEY_COUNT);
	}
	OutResolvedStats.StaticLayerCache.SetNum(CCB_STAT_KEY_COUNT);

	for (int32 Index = 0; Index < CCB_STAT_KEY_COUNT; ++Index)
	{
		const ECCB_StatKey Key = static_cast<ECCB_StatKey>(Index);
		const FCCB_StatMetadata* Meta = FCCB_StatRegistry::GetMetadata(Key);
		const float RawBase = BaseValues.Get(Key);

		FCCB_StaticStatAccumulator Acc;
		Acc.BaseValue = FMath::IsFinite(RawBase) ? RawBase : (Meta ? Meta->DefaultValue : 0.0f);
		AccumulateModifiersForKey(Key, Meta, StaticModifiers, nullptr, Acc);

		OutResolvedStats.StaticLayerCache[Index] = Acc;
		OutResolvedStats.Values[Index] = FinalizeStatAccumulator(Acc, Meta);
	}
	OutResolvedStats.bHasStaticLayerCache = true;
}

void FCCB_StatResolver::EvaluateConditionalLayer(
	const FCCB_DenseStatArray& InStaticStats,
	const TArray<FCCB_StatModifier>& InConditionalModifiers,
	const FGameplayTagContainer& ActiveStateTags,
	FCCB_DenseStatArray& OutFinalStats)
{
	OutFinalStats = InStaticStats;
	if (InConditionalModifiers.IsEmpty()) return;

	TMap<ECCB_StatKey, TArray<FCCB_StatModifier>> ActiveModsPerKey;

	for (const FCCB_StatModifier& Mod : InConditionalModifiers)
	{
		if (Mod.Key == ECCB_StatKey::Invalid || static_cast<uint8>(Mod.Key) >= CCB_STAT_KEY_COUNT) continue;
		if (!FMath::IsFinite(Mod.Value)) continue;
		if (ActiveStateTags.HasTag(Mod.ConditionTag))
		{
			ActiveModsPerKey.FindOrAdd(Mod.Key).Add(Mod);
		}
	}

	const bool bUseUnclampedStaticCache = InStaticStats.bHasStaticLayerCache
		&& InStaticStats.StaticLayerCache.Num() == CCB_STAT_KEY_COUNT;

	for (const auto& Pair : ActiveModsPerKey)
	{
		const ECCB_StatKey Key = Pair.Key;
		const int32 Index = static_cast<int32>(Key);
		const FCCB_StatMetadata* Meta = FCCB_StatRegistry::GetMetadata(Key);

		float FinalVal = 0.0f;
		if (bUseUnclampedStaticCache && OutFinalStats.Values.IsValidIndex(Index))
		{
			FCCB_StaticStatAccumulator CombinedAcc = InStaticStats.StaticLayerCache[Index];
			AccumulateModifiersForKey(Key, Meta, Pair.Value, &ActiveStateTags, CombinedAcc);
			FinalVal = FinalizeStatAccumulator(CombinedAcc, Meta);
			OutFinalStats.Values[Index] = FinalVal;
		}
		else
		{
			const float StaticVal = InStaticStats.Get(Key);
			FinalVal = ResolveSingleStat(Key, StaticVal, Pair.Value, &ActiveStateTags);
			OutFinalStats.Set(Key, FinalVal);
		}
	}
}

float FCCB_StatResolver::ResolveSingleStat(
	ECCB_StatKey Key,
	float BaseValue,
	const TArray<FCCB_StatModifier>& Modifiers,
	const FGameplayTagContainer* ActiveStateTags)
{
	const FCCB_StatMetadata* Meta = FCCB_StatRegistry::GetMetadata(Key);

	FCCB_StaticStatAccumulator Acc;
	Acc.BaseValue = FMath::IsFinite(BaseValue) ? BaseValue : (Meta ? Meta->DefaultValue : 0.0f);
	AccumulateModifiersForKey(Key, Meta, Modifiers, ActiveStateTags, Acc);
	return FinalizeStatAccumulator(Acc, Meta);
}

FCCB_ResolvedStatsSnapshot FCCB_StatResolver::CreateSnapshot(
	int32 Revision,
	const FCCB_DenseStatArray& FinalStats)
{
	FCCB_ResolvedStatsSnapshot Snapshot;
	Snapshot.Revision = Revision;
	Snapshot.Values = FinalStats.Values;
	return Snapshot;
}

FString FCCB_StatResolver::DumpStats(
	const FCCB_DenseStatArray& BaseValues,
	const TArray<FCCB_StatModifier>& Modifiers,
	const FCCB_DenseStatArray& FinalStats)
{
	FString Output = TEXT("=== CCB Stat Dump ===\n");
	for (int32 Index = 0; Index < CCB_STAT_KEY_COUNT; ++Index)
	{
		const ECCB_StatKey Key = static_cast<ECCB_StatKey>(Index);
		const FGameplayTag Tag = FCCB_StatRegistry::StatKeyToTag(Key);
		const float BaseVal = BaseValues.Get(Key);
		const float FinalVal = FinalStats.Get(Key);

		Output += FString::Printf(TEXT("[%02d] %s: Base=%.2f -> Final=%.2f\n"),
			Index, *Tag.ToString(), BaseVal, FinalVal);

		for (const FCCB_StatModifier& Mod : Modifiers)
		{
			if (Mod.Key == Key)
			{
				Output += FString::Printf(TEXT("    - Mod Op=%d Val=%.2f Priority=%d Cond=%s Src=%s\n"),
					static_cast<uint8>(Mod.Op), Mod.Value, Mod.Priority,
					*Mod.ConditionTag.ToString(), *Mod.SourceId.ToString());
			}
		}
	}
	return Output;
}
