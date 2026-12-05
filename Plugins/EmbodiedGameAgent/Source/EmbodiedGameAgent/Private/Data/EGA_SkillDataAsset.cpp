// Copyright Cooker Project. All Rights Reserved.

#include "Data/EGA_SkillDataAsset.h"
#include "Types/EGA_Tags.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

FPrimaryAssetId UEGA_SkillDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(TEXT("EGA_Skill"), GetFName());
}

bool UEGA_SkillDataAsset::ValidateSkillContract(FString* OutError) const
{
	if (!SkillTag.IsValid())
	{
		if (OutError) *OutError = TEXT("SkillTag must be valid under EGA.Skill.*.");
		return false;
	}

	if (SOPInstruction.IsEmpty())
	{
		if (OutError) *OutError = TEXT("SOPInstruction must not be empty.");
		return false;
	}

	if (SOPInstruction.Len() > MaxSOPInstructionChars)
	{
		if (OutError)
		{
			*OutError = FString::Printf(
				TEXT("SOPInstruction length (%d) exceeds %d-character budget."),
				SOPInstruction.Len(),
				MaxSOPInstructionChars);
		}
		return false;
	}

	const int32 EffectiveMaxTools = (SkillTag == EGA_Tags::Skill_UniversalEmbodied)
		? MaxUniversalToolsPerSkill
		: MaxToolsPerSkill;
	if (ToolSignatures.Num() < MinToolsPerSkill || ToolSignatures.Num() > EffectiveMaxTools)
	{
		if (OutError)
		{
			*OutError = FString::Printf(
				TEXT("ToolSignatures count (%d) must be within [%d..%d]."),
				ToolSignatures.Num(),
				MinToolsPerSkill,
				EffectiveMaxTools);
		}
		return false;
	}

	TSet<FString> SeenToolNames;
	for (int32 Index = 0; Index < ToolSignatures.Num(); ++Index)
	{
		const FEGA_MCPToolSignature& Sig = ToolSignatures[Index];
		if (Sig.ToolName.IsEmpty())
		{
			if (OutError) *OutError = FString::Printf(TEXT("ToolSignatures[%d] has empty ToolName."), Index);
			return false;
		}

		const FString LowerName = Sig.ToolName.ToLower();
		if (SeenToolNames.Contains(LowerName))
		{
			if (OutError) *OutError = FString::Printf(TEXT("Duplicate ToolName '%s' in Skill."), *Sig.ToolName);
			return false;
		}
		SeenToolNames.Add(LowerName);

		if (!Sig.IntentEventTag.IsValid() || !Sig.IntentEventTag.MatchesTag(EGA_Tags::StateTreeEvent_Root))
		{
			if (OutError)
			{
				*OutError = FString::Printf(
					TEXT("Tool '%s' IntentEventTag ('%s') must match StateTreeEvent.EGA.*."),
					*Sig.ToolName,
					*Sig.IntentEventTag.ToString());
			}
			return false;
		}
	}

	if (OutError) OutError->Reset();
	return true;
}

FString UEGA_SkillDataAsset::FormatSkillPromptBlock() const
{
	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("[Skill|%s]: %s"), *SkillTag.ToString(), *SOPInstruction));
	for (const FEGA_MCPToolSignature& Sig : ToolSignatures)
	{
		TArray<FString> ParamTokens;
		for (const FEGA_MCPToolParamDescriptor& Param : Sig.Parameters)
		{
			ParamTokens.Add(FString::Printf(TEXT("%s:%s%s"), *Param.ParamName, *Param.ParamType, Param.bRequired ? TEXT("*") : TEXT("?")));
		}
		Lines.Add(FString::Printf(
			TEXT("  - Tool `%s`(%s) -> %s [%s]"),
			*Sig.ToolName,
			*FString::Join(ParamTokens, TEXT(", ")),
			*Sig.Description,
			*Sig.IntentEventTag.ToString()));
	}
	return FString::Join(Lines, TEXT("\n"));
}

#if WITH_EDITOR
EDataValidationResult UEGA_SkillDataAsset::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	FString ValidationError;
	if (!ValidateSkillContract(&ValidationError))
	{
		Context.AddError(FText::FromString(FString::Printf(TEXT("Skill '%s': %s"), *GetName(), *ValidationError)));
		Result = EDataValidationResult::Invalid;
	}

	return Result;
}
#endif
