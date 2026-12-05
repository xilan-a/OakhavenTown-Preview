// Copyright @Xilan

#include "Data/CCB_StatCatalog.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

UCCB_StatCatalog::UCCB_StatCatalog()
{
	ResetToDefaultCatalog();
}

void UCCB_StatCatalog::ResetToDefaultCatalog()
{
	Stats = FCCB_StatRegistry::GetDefaultCatalog();
}

bool UCCB_StatCatalog::FindStatMetadata(ECCB_StatKey Key, FCCB_StatMetadata& OutMeta) const
{
	for (const FCCB_StatMetadata& Meta : Stats)
	{
		if (Meta.Key == Key)
		{
			OutMeta = Meta;
			return true;
		}
	}
	return false;
}

bool UCCB_StatCatalog::FindStatMetadataByTag(FGameplayTag Tag, FCCB_StatMetadata& OutMeta) const
{
	const ECCB_StatKey Key = FCCB_StatRegistry::TagToStatKey(Tag);
	if (Key == ECCB_StatKey::Invalid) return false;
	return FindStatMetadata(Key, OutMeta);
}

uint8 UCCB_StatCatalog::GetDenseIndex(FGameplayTag Tag) const
{
	const ECCB_StatKey Key = FCCB_StatRegistry::TagToStatKey(Tag);
	return static_cast<uint8>(Key);
}

#if WITH_EDITOR
EDataValidationResult UCCB_StatCatalog::IsDataValid(class FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	TSet<FGameplayTag> SeenTags;
	TSet<ECCB_StatKey> SeenKeys;

	for (int32 i = 0; i < Stats.Num(); ++i)
	{
		const FCCB_StatMetadata& Meta = Stats[i];

		if (!Meta.StatTag.IsValid())
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("CoreCombat", "InvalidStatTag", "Stat entry {0} has an invalid GameplayTag."),
				FText::AsNumber(i)));
			Result = EDataValidationResult::Invalid;
		}
		else if (SeenTags.Contains(Meta.StatTag))
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("CoreCombat", "DuplicateStatTag", "Duplicate StatTag found: {0}"),
				FText::FromName(Meta.StatTag.GetTagName())));
			Result = EDataValidationResult::Invalid;
		}
		SeenTags.Add(Meta.StatTag);

		if (Meta.Key == ECCB_StatKey::Invalid || static_cast<uint8>(Meta.Key) >= static_cast<uint8>(ECCB_StatKey::Count))
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("CoreCombat", "InvalidStatKey", "Stat entry {0} ({1}) has an invalid or out-of-range Key."),
				FText::AsNumber(i), FText::FromName(Meta.StatTag.GetTagName())));
			Result = EDataValidationResult::Invalid;
		}
		else if (SeenKeys.Contains(Meta.Key))
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("CoreCombat", "DuplicateStatKey", "Duplicate Key {0} found on StatTag: {1}"),
				FText::AsNumber(static_cast<int32>(Meta.Key)), FText::FromName(Meta.StatTag.GetTagName())));
			Result = EDataValidationResult::Invalid;
		}
		SeenKeys.Add(Meta.Key);

		if (!FMath::IsFinite(Meta.MinValue) || !FMath::IsFinite(Meta.MaxValue) || !FMath::IsFinite(Meta.DefaultValue))
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("CoreCombat", "NonFiniteStatValues", "Stat {0} contains non-finite MinValue/MaxValue/DefaultValue."),
				FText::FromName(Meta.StatTag.GetTagName())));
			Result = EDataValidationResult::Invalid;
		}

		if (Meta.MinValue > Meta.MaxValue)
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("CoreCombat", "InvertedRange", "Stat {0} has inverted range: Min ({1}) > Max ({2})"),
				FText::FromName(Meta.StatTag.GetTagName()),
				FText::AsNumber(Meta.MinValue),
				FText::AsNumber(Meta.MaxValue)));
			Result = EDataValidationResult::Invalid;
		}

		if (Meta.DefaultValue < Meta.MinValue || Meta.DefaultValue > Meta.MaxValue)
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("CoreCombat", "DefaultOutOfRange", "Stat {0} DefaultValue ({1}) is outside [Min: {2}, Max: {3}]"),
				FText::FromName(Meta.StatTag.GetTagName()),
				FText::AsNumber(Meta.DefaultValue),
				FText::AsNumber(Meta.MinValue),
				FText::AsNumber(Meta.MaxValue)));
			Result = EDataValidationResult::Invalid;
		}

		if (Meta.AllowedOpsMask == 0)
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("CoreCombat", "NoAllowedOps", "Stat {0} has AllowedOpsMask = 0 (no operations permitted)."),
				FText::FromName(Meta.StatTag.GetTagName())));
			Result = EDataValidationResult::Invalid;
		}
	}

	const int32 ExpectedCount = static_cast<int32>(ECCB_StatKey::Count);
	if (Stats.Num() < ExpectedCount)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("CoreCombat", "IncompleteCatalog", "StatCatalog only contains {0} stats, expected {1}."),
			FText::AsNumber(Stats.Num()),
			FText::AsNumber(ExpectedCount)));
	}

	if (Context.GetNumErrors() > 0)
	{
		Result = EDataValidationResult::Invalid;
	}
	else if (Result == EDataValidationResult::NotValidated)
	{
		Result = EDataValidationResult::Valid;
	}

	return Result;
}
#endif
