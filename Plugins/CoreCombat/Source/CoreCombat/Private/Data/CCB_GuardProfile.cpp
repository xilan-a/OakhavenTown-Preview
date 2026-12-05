// Copyright Epic Games, Inc. All Rights Reserved.

#include "Data/CCB_GuardProfile.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"

EDataValidationResult UCCB_GuardProfile::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (HalfAngleDegrees < 1.0f || HalfAngleDegrees > 180.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidGuardHalfAngle", "HalfAngleDegrees must be in [1.0, 180.0]."));
		Result = EDataValidationResult::Invalid;
	}
	if (DamageMitigationRatio < 0.0f || DamageMitigationRatio > 1.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidGuardMitigation", "DamageMitigationRatio must be in [0.0, 1.0]."));
		Result = EDataValidationResult::Invalid;
	}
	if (ParryMitigationRatio < 0.0f || ParryMitigationRatio > 1.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidParryMitigation", "ParryMitigationRatio must be in [0.0, 1.0]."));
		Result = EDataValidationResult::Invalid;
	}
	if (ParryWindowDurationSeconds < 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidParryWindow", "ParryWindowDurationSeconds must be non-negative."));
		Result = EDataValidationResult::Invalid;
	}
	if (StaminaCostPerDamage < 0.0f || ParryLatencyGraceCapSeconds < 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidGuardCosts", "StaminaCostPerDamage and ParryLatencyGraceCapSeconds must be non-negative."));
		Result = EDataValidationResult::Invalid;
	}

	if (Context.GetNumErrors() > 0) return EDataValidationResult::Invalid;
	return (Result == EDataValidationResult::NotValidated) ? EDataValidationResult::Valid : Result;
}
#endif
