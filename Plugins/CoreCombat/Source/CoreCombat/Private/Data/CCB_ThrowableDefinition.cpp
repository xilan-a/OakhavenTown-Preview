// Copyright Cooker Game. All Rights Reserved.

#include "Data/CCB_ThrowableDefinition.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"

EDataValidationResult UCCB_ThrowableDefinition::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (FuseTimeSeconds < 0.0f || MaxCookingTimeSeconds < 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidThrowableFuse", "FuseTimeSeconds and MaxCookingTimeSeconds must be non-negative."));
		Result = EDataValidationResult::Invalid;
	}
	if (OverhandSpeed < 0.0f || UnderhandSpeed < 0.0f || DropSpeed < 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidThrowableSpeed", "Throw speeds must be non-negative."));
		Result = EDataValidationResult::Invalid;
	}
	if (VelocityInheritanceScale < 0.0f || VelocityInheritanceScale > 1.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidVelocityInheritance", "VelocityInheritanceScale must be in [0.0, 1.0]."));
		Result = EDataValidationResult::Invalid;
	}
	if (Bounciness < 0.0f || Bounciness > 1.0f || Friction < 0.0f || GravityScale < 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidThrowablePhysics", "Bounciness must be in [0,1] and Friction/GravityScale must be non-negative."));
		Result = EDataValidationResult::Invalid;
	}
	if (MaxActivePerOwner < 1 || LifespanSeconds <= 0.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidThrowableLimits", "MaxActivePerOwner must be >= 1 and LifespanSeconds must be > 0."));
		Result = EDataValidationResult::Invalid;
	}
	for (int32 i = 0; i < EffectModules.Num(); ++i)
	{
		const FCCB_ThrowableEffectConfig& Eff = EffectModules[i];
		if (Eff.InnerRadius < 0.0f || Eff.OuterRadius < Eff.InnerRadius)
		{
			Context.AddError(FText::Format(NSLOCTEXT("CoreCombat", "InvalidThrowableEffectRadius", "EffectModules[{0}]: OuterRadius must be >= InnerRadius >= 0."), FText::AsNumber(i)));
			Result = EDataValidationResult::Invalid;
		}
	}

	if (Context.GetNumErrors() > 0) return EDataValidationResult::Invalid;
	return (Result == EDataValidationResult::NotValidated) ? EDataValidationResult::Valid : Result;
}
#endif
