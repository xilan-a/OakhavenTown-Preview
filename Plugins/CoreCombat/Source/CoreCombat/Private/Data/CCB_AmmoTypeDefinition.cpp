// Copyright @Xilan

#include "Data/CCB_AmmoTypeDefinition.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

UCCB_AmmoTypeDefinition::UCCB_AmmoTypeDefinition()
{
}

FPrimaryAssetId UCCB_AmmoTypeDefinition::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(TEXT("CCBAmmo"), GetFName());
}

#if WITH_EDITOR
EDataValidationResult UCCB_AmmoTypeDefinition::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (!AmmoTag.IsValid())
	{
		Context.AddError(FText::FromString(FString::Printf(TEXT("Ammo '%s' has an invalid AmmoTag."), *GetName())));
		Result = EDataValidationResult::Invalid;
	}

	if (OverlayStats.DamageMultiplier <= 0.0f)
	{
		Context.AddError(FText::FromString(FString::Printf(TEXT("Ammo '%s' DamageMultiplier must be greater than zero."), *GetName())));
		Result = EDataValidationResult::Invalid;
	}

	if (Context.GetNumErrors() > 0) return EDataValidationResult::Invalid;
	return (Result == EDataValidationResult::NotValidated) ? EDataValidationResult::Valid : Result;
}
#endif
