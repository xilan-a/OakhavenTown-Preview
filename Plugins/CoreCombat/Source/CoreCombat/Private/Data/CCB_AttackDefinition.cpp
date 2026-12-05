#include "Data/CCB_AttackDefinition.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#include "Modules/CCB_AttackModules.h"

bool UCCB_AttackDefinition::IsDefinitionValid(FText& OutFailureReason) const
{
	if (!AttackTag.IsValid())
	{
		OutFailureReason = NSLOCTEXT("CoreCombat", "AttackMissingTag",
			"Attack definition requires a valid CoreCombat.Attack tag.");
		return false;
	}

	if (!TargetingModule)
	{
		OutFailureReason = NSLOCTEXT("CoreCombat", "AttackMissingTargeting",
			"Attack definition requires exactly one targeting module.");
		return false;
	}

	OutFailureReason = FText::GetEmpty();
	return true;
}

#if WITH_EDITOR
EDataValidationResult UCCB_AttackDefinition::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = CombineDataValidationResults(Super::IsDataValid(Context), EDataValidationResult::Valid);

	if (!AttackTag.IsValid())
	{
		Context.AddError(FText::FromString(TEXT("AttackDefinition has an invalid or empty AttackTag.")));
		Result = EDataValidationResult::Invalid;
	}

	if (!TargetingModule)
	{
		Context.AddError(FText::FromString(TEXT("AttackDefinition requires exactly one TargetingModule, but none is assigned.")));
		Result = EDataValidationResult::Invalid;
	}

	auto CheckArray = [&Context, &Result](const auto& Array, const TCHAR* ArrayName)
	{
		for (int32 Index = 0; Index < Array.Num(); ++Index)
		{
			if (!Array[Index])
			{
				Context.AddError(FText::Format(
					FText::FromString(TEXT("AttackDefinition {0} contains a null entry at index {1}.")),
					FText::FromString(ArrayName),
					FText::AsNumber(Index)));
				Result = EDataValidationResult::Invalid;
			}
		}
	};

	CheckArray(ValidationModules, TEXT("ValidationModules"));
	CheckArray(CostModules, TEXT("CostModules"));
	CheckArray(EffectModules, TEXT("EffectModules"));
	CheckArray(PresentationModules, TEXT("PresentationModules"));
	CheckArray(ImpactPresentationModules, TEXT("ImpactPresentationModules"));

	if (BaseDamage < 0.0f)
	{
		Context.AddError(FText::FromString(TEXT("BaseDamage cannot be negative.")));
		Result = EDataValidationResult::Invalid;
	}

	if (PoiseDamage < 0.0f)
	{
		Context.AddError(FText::FromString(TEXT("PoiseDamage cannot be negative.")));
		Result = EDataValidationResult::Invalid;
	}

	if (CooldownSeconds < 0.0f)
	{
		Context.AddError(FText::FromString(TEXT("CooldownSeconds cannot be negative.")));
		Result = EDataValidationResult::Invalid;
	}

	return Result;
}
#endif
