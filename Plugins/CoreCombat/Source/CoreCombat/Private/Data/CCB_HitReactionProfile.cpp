// Copyright Epic Games, Inc. All Rights Reserved.

#include "Data/CCB_HitReactionProfile.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

const FCCB_DirectionalHitReactionEntry* UCCB_HitReactionProfile::FindReactionEntry(
	ECCB_HitReactionType InType,
	ECCB_HitDirectionSector InSector,
	ECCB_HitRegionGroup InRegionGroup) const
{
	if (DirectionalReactions.IsEmpty()) return nullptr;

	const FCCB_DirectionalHitReactionEntry* SectorFallback = nullptr;
	const FCCB_DirectionalHitReactionEntry* TypeFallback = nullptr;

	for (const FCCB_DirectionalHitReactionEntry& Entry : DirectionalReactions)
	{
		if (Entry.ReactionType != InType) continue;

		if (!TypeFallback) TypeFallback = &Entry;

		if (Entry.Sector == InSector)
		{
			if (!SectorFallback) SectorFallback = &Entry;

			if (Entry.RegionGroup == InRegionGroup)
			{
				return &Entry; // 完美匹配
			}
		}
	}

	if (SectorFallback) return SectorFallback;
	if (TypeFallback) return TypeFallback;

	return nullptr;
}

#if WITH_EDITOR
EDataValidationResult UCCB_HitReactionProfile::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (HeavyDamageThreshold < 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidHeavyDamageThreshold", "HeavyDamageThreshold must be non-negative."));
		Result = EDataValidationResult::Invalid;
	}
	if (FlinchTriggerThreshold < 0.0f || FlinchCooldownSeconds < 0.0f || FlinchDecayRate < 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidFlinchParams", "Flinch threshold, cooldown, and decay rate must be non-negative."));
		Result = EDataValidationResult::Invalid;
	}
	for (int32 i = 0; i < DirectionalReactions.Num(); ++i)
	{
		if (DirectionalReactions[i].DurationSeconds <= 0.0f)
		{
			Context.AddError(FText::Format(NSLOCTEXT("CoreCombat", "InvalidReactionDuration", "DirectionalReactions[{0}].DurationSeconds must be > 0."), FText::AsNumber(i)));
			Result = EDataValidationResult::Invalid;
		}
	}

	if (Context.GetNumErrors() > 0) return EDataValidationResult::Invalid;
	return (Result == EDataValidationResult::NotValidated) ? EDataValidationResult::Valid : Result;
}
#endif
