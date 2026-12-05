#include "Data/CCB_HitboxProfile.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

bool UCCB_HitboxProfile::ResolveRegion(FName BoneName, FGameplayTag& OutRegionTag,
	float& OutDamageMultiplier) const
{
	for (const FCCB_HitRegionRule& Rule : RegionRules)
	{
		if (!Rule.BoneName.IsNone() && Rule.BoneName == BoneName)
		{
			OutRegionTag = Rule.HitRegionTag;
			OutDamageMultiplier = Rule.DamageMultiplier;
			return true;
		}
	}

	OutRegionTag = DefaultRegionTag;
	OutDamageMultiplier = DefaultMultiplier;
	return DefaultRegionTag.IsValid();
}

#if WITH_EDITOR
EDataValidationResult UCCB_HitboxProfile::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (DefaultMultiplier < 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidHitboxDefaultMult", "DefaultMultiplier must be non-negative."));
		Result = EDataValidationResult::Invalid;
	}

	for (int32 i = 0; i < RegionRules.Num(); ++i)
	{
		const FCCB_HitRegionRule& Rule = RegionRules[i];
		if (Rule.BoneName.IsNone())
		{
			Context.AddError(FText::Format(NSLOCTEXT("CoreCombat", "EmptyHitboxRuleBone", "RegionRules[{0}] has NAME_None BoneName."), FText::AsNumber(i)));
			Result = EDataValidationResult::Invalid;
		}
		if (!Rule.HitRegionTag.IsValid())
		{
			Context.AddError(FText::Format(NSLOCTEXT("CoreCombat", "InvalidHitboxRuleTag", "RegionRules[{0}] has an invalid HitRegionTag."), FText::AsNumber(i)));
			Result = EDataValidationResult::Invalid;
		}
		if (Rule.DamageMultiplier < 0.0f)
		{
			Context.AddError(FText::Format(NSLOCTEXT("CoreCombat", "NegativeHitboxRuleMult", "RegionRules[{0}] DamageMultiplier must be non-negative."), FText::AsNumber(i)));
			Result = EDataValidationResult::Invalid;
		}
	}

	if (Context.GetNumErrors() > 0) return EDataValidationResult::Invalid;
	return (Result == EDataValidationResult::NotValidated) ? EDataValidationResult::Valid : Result;
}
#endif
