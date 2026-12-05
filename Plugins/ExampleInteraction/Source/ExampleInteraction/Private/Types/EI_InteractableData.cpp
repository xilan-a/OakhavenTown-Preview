// Copyright Vinipi Studios 2024. All rights reserved.

#include "Types/EI_InteractableData.h"

namespace
{
	FORCEINLINE void SanitizeWindowBoundsInternal(
		float InWindowStart,
		float InWindowEnd,
		float InSweetSpotStart,
		float InSweetSpotEnd,
		float& OutWindowStart,
		float& OutWindowEnd,
		float& OutSweetSpotStart,
		float& OutSweetSpotEnd)
	{
		OutWindowStart = FMath::Clamp(InWindowStart, 0.f, 1.f);
		OutWindowEnd = FMath::Clamp(FMath::Max(OutWindowStart, InWindowEnd), 0.f, 1.f);
		OutSweetSpotStart = FMath::Clamp(InSweetSpotStart, OutWindowStart, OutWindowEnd);
		OutSweetSpotEnd = FMath::Clamp(FMath::Max(OutSweetSpotStart, InSweetSpotEnd), OutWindowStart, OutWindowEnd);
	}
}

void FEI_RuntimeQTEParams::GetSanitizedTimedWindowBounds(
	float& OutWindowStart,
	float& OutWindowEnd,
	float& OutSweetSpotStart,
	float& OutSweetSpotEnd) const
{
	SanitizeWindowBoundsInternal(
		TimedWindowStart,
		TimedWindowEnd,
		TimedSweetSpotStart,
		TimedSweetSpotEnd,
		OutWindowStart,
		OutWindowEnd,
		OutSweetSpotStart,
		OutSweetSpotEnd);
}

bool FEI_InteractionOption::operator==(const FEI_InteractionOption& Other) const
{
	return OptionTag == Other.OptionTag
		&& DisplayText.EqualTo(Other.DisplayText)
		&& InteractionKey == Other.InteractionKey
		&& InteractionType == Other.InteractionType
		&& FMath::IsNearlyEqual(InteractionDuration, Other.InteractionDuration)
		&& FMath::IsNearlyEqual(MashIncrement, Other.MashIncrement);
}

FEI_InteractableData::FEI_InteractableData()
{
}

void FEI_InteractableData::GetSanitizedTimedWindowBounds(
	float& OutWindowStart,
	float& OutWindowEnd,
	float& OutSweetSpotStart,
	float& OutSweetSpotEnd) const
{
	SanitizeWindowBoundsInternal(
		TimedWindowStart,
		TimedWindowEnd,
		TimedSweetSpotStart,
		TimedSweetSpotEnd,
		OutWindowStart,
		OutWindowEnd,
		OutSweetSpotStart,
		OutSweetSpotEnd);
}

bool FEI_InteractableData::operator==(const FEI_InteractableData& Other) const
{
	return DisplayText.EqualTo(Other.DisplayText)
		&& TooltipText.EqualTo(Other.TooltipText)
		&& OverrideWidgetClass == Other.OverrideWidgetClass
		&& InteractionKey == Other.InteractionKey
		&& ReplicatedKeyFlags == Other.ReplicatedKeyFlags
		&& InteractionType == Other.InteractionType
		&& FMath::IsNearlyEqual(InteractionDuration, Other.InteractionDuration)
		&& FMath::IsNearlyEqual(PressInteractionThreshold, Other.PressInteractionThreshold)
		&& FMath::IsNearlyEqual(DelayBetweenInteraction, Other.DelayBetweenInteraction)
		&& FMath::IsNearlyEqual(AligningPhaseDuration, Other.AligningPhaseDuration)
		&& FMath::IsNearlyEqual(StartingPhaseDuration, Other.StartingPhaseDuration)
		&& FMath::IsNearlyEqual(CompletionPhaseDuration, Other.CompletionPhaseDuration)
		&& FMath::IsNearlyEqual(AbortPhaseDuration, Other.AbortPhaseDuration)
		&& InteractorMontage == Other.InteractorMontage
		&& MontagePlayMode == Other.MontagePlayMode
		&& InteractorMontageSection == Other.InteractorMontageSection
		&& FMath::IsNearlyEqual(InteractorMontagePlayRate, Other.InteractorMontagePlayRate)
		&& InteractableMontage == Other.InteractableMontage
		&& bEnableAnimationScrubbing == Other.bEnableAnimationScrubbing
		&& FMath::IsNearlyEqual(ScrubStartTime, Other.ScrubStartTime)
		&& FMath::IsNearlyEqual(ScrubEndTime, Other.ScrubEndTime)
		&& FMath::IsNearlyEqual(DecayRate, Other.DecayRate)
		&& FMath::IsNearlyEqual(MashIncrement, Other.MashIncrement)
		&& FMath::IsNearlyEqual(MaxMashFrequency, Other.MaxMashFrequency)
		&& FMath::IsNearlyEqual(TimedWindowStart, Other.TimedWindowStart)
		&& FMath::IsNearlyEqual(TimedWindowEnd, Other.TimedWindowEnd)
		&& FMath::IsNearlyEqual(TimedSweetSpotStart, Other.TimedSweetSpotStart)
		&& FMath::IsNearlyEqual(TimedSweetSpotEnd, Other.TimedSweetSpotEnd)
		&& RequiredInteractorTags == Other.RequiredInteractorTags
		&& BlockedInteractorTags == Other.BlockedInteractorTags
		&& InteractionOptions == Other.InteractionOptions;
}
