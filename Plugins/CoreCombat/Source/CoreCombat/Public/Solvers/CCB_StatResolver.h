// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Types/CCB_StatTypes.h"
#include "CCB_StatResolver.generated.h"

constexpr int32 CCB_MAX_CONDITIONAL_MODIFIERS_PER_KEY = 4;
constexpr int32 CCB_MAX_CONDITIONAL_MODIFIERS_TOTAL = 16;

/**
 * Replicated authoritative stats snapshot sent to the owning client.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ResolvedStatsSnapshot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	int32 Revision = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Stat")
	TArray<float> Values;

	FCCB_ResolvedStatsSnapshot()
	{
		Values.Init(0.0f, CCB_STAT_KEY_COUNT);
	}

	float GetStat(ECCB_StatKey Key) const
	{
		const int32 Index = static_cast<int32>(Key);
		if (Values.IsValidIndex(Index)) return Values[Index];
		return 0.0f;
	}

	float GetStatByTag(const FGameplayTag& Tag) const
	{
		const ECCB_StatKey Key = FCCB_StatRegistry::TagToStatKey(Tag);
		return GetStat(Key);
	}
};

/**
 * High-performance deterministic stat resolution pipeline with two-layer evaluation (Static + Conditional).
 */
class CORECOMBAT_API FCCB_StatResolver
{
public:
	/**
	 * Resolves unconditional static modifiers onto base stats and extracts conditional modifiers.
	 */
	static void ResolveStaticLayer(
		const FCCB_DenseStatArray& BaseValues,
		const TArray<FCCB_StatModifier>& InModifiers,
		FCCB_DenseStatArray& OutResolvedStats,
		TArray<FCCB_StatModifier>& OutConditionalModifiers);

	/**
	 * Evaluates conditional modifiers matching current active state tags onto static stats.
	 */
	static void EvaluateConditionalLayer(
		const FCCB_DenseStatArray& InStaticStats,
		const TArray<FCCB_StatModifier>& InConditionalModifiers,
		const FGameplayTagContainer& ActiveStateTags,
		FCCB_DenseStatArray& OutFinalStats);

	/**
	 * Resolves a single stat key directly for fast lookup or unit testing.
	 */
	static float ResolveSingleStat(
		ECCB_StatKey Key,
		float BaseValue,
		const TArray<FCCB_StatModifier>& Modifiers,
		const FGameplayTagContainer* ActiveStateTags = nullptr);

	/**
	 * Creates a replicated snapshot from dense stats.
	 */
	static FCCB_ResolvedStatsSnapshot CreateSnapshot(
		int32 Revision,
		const FCCB_DenseStatArray& FinalStats);

	/**
	 * Formats detailed debug trace string for ccb.stat.dump inspection.
	 */
	static FString DumpStats(
		const FCCB_DenseStatArray& BaseValues,
		const TArray<FCCB_StatModifier>& Modifiers,
		const FCCB_DenseStatArray& FinalStats);
};
