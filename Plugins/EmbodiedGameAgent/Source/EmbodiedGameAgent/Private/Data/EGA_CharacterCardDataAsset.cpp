// Copyright Cooker Project. All Rights Reserved.

#include "Data/EGA_CharacterCardDataAsset.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

FPrimaryAssetId UEGA_CharacterCardDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(TEXT("EGA_CharacterCard"), GetFName());
}

bool UEGA_CharacterCardDataAsset::IsCorePersonaWithinBudget(FString* OutReason) const
{
	if (CorePersona.IsEmpty())
	{
		if (OutReason) *OutReason = TEXT("CorePersona must not be empty.");
		return false;
	}

	if (CorePersona.Len() > MaxCorePersonaChars)
	{
		if (OutReason)
		{
			*OutReason = FString::Printf(
				TEXT("CorePersona length (%d) exceeds strict %d-character budget."),
				CorePersona.Len(),
				MaxCorePersonaChars);
		}
		return false;
	}

	if (OutReason) OutReason->Reset();
	return true;
}

FString UEGA_CharacterCardDataAsset::AssembleCharacterPrompt(
	const FGameplayTagContainer& ActiveStateTags,
	const FGameplayTagContainer& ActiveWorldTags) const
{
	TArray<FString> Sections;

	const FString ResolvedName = DisplayName.IsEmpty() ? NpcId.ToString() : DisplayName.ToString();
	if (!ResolvedName.IsEmpty() && ResolvedName != TEXT("None"))
	{
		Sections.Add(FString::Printf(TEXT("[NPC]: %s (%s)"), *ResolvedName, *NpcId.ToString()));
	}

	const FString ClampedCore = CorePersona.Len() > MaxCorePersonaChars
		? CorePersona.Left(MaxCorePersonaChars)
		: CorePersona;
	if (!ClampedCore.IsEmpty())
	{
		Sections.Add(FString::Printf(TEXT("[CorePersona]: %s"), *ClampedCore));
	}

	// Layer 2/3: Tag-gated persona evolution overrides sorted by descending Priority
	TArray<const FEGA_PersonaOverrideRule*> MatchedOverrides;
	for (const FEGA_PersonaOverrideRule& Rule : PersonaOverrideRules)
	{
		if (!Rule.ConditionTag.IsValid() || Rule.OverridePromptSnippet.IsEmpty()) continue;
		if (ActiveStateTags.HasTag(Rule.ConditionTag))
		{
			MatchedOverrides.Add(&Rule);
		}
	}
	MatchedOverrides.StableSort([](const FEGA_PersonaOverrideRule& A, const FEGA_PersonaOverrideRule& B)
	{
		return A.Priority > B.Priority;
	});
	for (const FEGA_PersonaOverrideRule* RulePtr : MatchedOverrides)
	{
		Sections.Add(FString::Printf(TEXT("[PersonaEvolution|%s]: %s"), *RulePtr->ConditionTag.ToString(), *RulePtr->OverridePromptSnippet));
	}

	// Layer 3/4: Macro world situation awareness
	TSet<FGameplayTag> CoveredWorldTags;
	for (const FEGA_PersonaOverrideRule& WorldRule : WorldSituationRules)
	{
		if (!WorldRule.ConditionTag.IsValid() || WorldRule.OverridePromptSnippet.IsEmpty()) continue;
		if (ActiveWorldTags.HasTag(WorldRule.ConditionTag))
		{
			Sections.Add(FString::Printf(TEXT("[WorldSituation|%s]: %s"), *WorldRule.ConditionTag.ToString(), *WorldRule.OverridePromptSnippet));
			CoveredWorldTags.Add(WorldRule.ConditionTag);
		}
	}

	for (const FGameplayTag& SubscribedTag : WorldSituationAwarenessTags)
	{
		if (!SubscribedTag.IsValid() || CoveredWorldTags.Contains(SubscribedTag)) continue;
		if (ActiveWorldTags.HasTag(SubscribedTag))
		{
			Sections.Add(FString::Printf(TEXT("[WorldSituation]: %s"), *SubscribedTag.ToString()));
		}
	}

	return FString::Join(Sections, TEXT("\n"));
}

#if WITH_EDITOR
EDataValidationResult UEGA_CharacterCardDataAsset::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (NpcId.IsNone())
	{
		Context.AddError(FText::FromString(FString::Printf(TEXT("CharacterCard '%s' has empty NpcId."), *GetName())));
		Result = EDataValidationResult::Invalid;
	}

	FString BudgetReason;
	if (!IsCorePersonaWithinBudget(&BudgetReason))
	{
		Context.AddError(FText::FromString(FString::Printf(TEXT("CharacterCard '%s': %s"), *GetName(), *BudgetReason)));
		Result = EDataValidationResult::Invalid;
	}

	return Result;
}
#endif
