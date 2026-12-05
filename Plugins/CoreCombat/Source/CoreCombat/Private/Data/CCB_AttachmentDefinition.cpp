// Copyright @Xilan

#include "Data/CCB_AttachmentDefinition.h"
#include "Types/CCB_Tags.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

UCCB_AttachmentDefinition::UCCB_AttachmentDefinition()
{
}

FPrimaryAssetId UCCB_AttachmentDefinition::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(TEXT("CCBAttachment"), GetFName());
}

FName UCCB_AttachmentDefinition::ResolveSocketName(const FGameplayTag& ArchetypeTag) const
{
	if (ArchetypeTag.IsValid())
	{
		// Exact match first
		const FName* ExactSocket = ArchetypeSocketOverrides.Find(ArchetypeTag);
		if (ExactSocket && !ExactSocket->IsNone()) return *ExactSocket;

		// Hierarchical fallback: pick the deepest matching parent weapon tag (DATA-19)
		FName BestSocket = NAME_None;
		int32 BestSpecificity = -1;
		for (const TPair<FGameplayTag, FName>& Pair : ArchetypeSocketOverrides)
		{
			if (!Pair.Key.IsValid() || Pair.Value.IsNone()) continue;
			if (ArchetypeTag.MatchesTag(Pair.Key))
			{
				const int32 Specificity = Pair.Key.ToString().Len();
				if (Specificity > BestSpecificity)
				{
					BestSpecificity = Specificity;
					BestSocket = Pair.Value;
				}
			}
		}
		if (!BestSocket.IsNone()) return BestSocket;
	}
	return AttachSocketName;
}

#if WITH_EDITOR
EDataValidationResult UCCB_AttachmentDefinition::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (!SlotTag.IsValid())
	{
		Context.AddError(FText::FromString(FString::Printf(TEXT("Attachment '%s' has an invalid SlotTag."), *GetName())));
		Result = EDataValidationResult::Invalid;
	}

	if (!AttachmentTag.IsValid())
	{
		Context.AddError(FText::FromString(FString::Printf(TEXT("Attachment '%s' has an invalid AttachmentTag."), *GetName())));
		Result = EDataValidationResult::Invalid;
	}

	if (StatModifiers.Num() > 16)
	{
		Context.AddWarning(FText::FromString(FString::Printf(TEXT("Attachment '%s' has %d stat modifiers (budget is <= 16)."), *GetName(), StatModifiers.Num())));
	}

	if (AttachmentTag.IsValid() && IncompatibleAttachmentTags.HasTagExact(AttachmentTag))
	{
		Context.AddError(FText::FromString(FString::Printf(TEXT("Attachment '%s' cannot be incompatible with itself."), *GetName())));
		Result = EDataValidationResult::Invalid;
	}

	if (Context.GetNumErrors() > 0) return EDataValidationResult::Invalid;
	return (Result == EDataValidationResult::NotValidated) ? EDataValidationResult::Valid : Result;
}
#endif
