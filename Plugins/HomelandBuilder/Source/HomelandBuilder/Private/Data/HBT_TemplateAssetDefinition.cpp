// Copyright @Xilan

#include "Data/HBT_TemplateAssetDefinition.h"

#include "UObject/AssetRegistryTagsContext.h"

const FName UHBT_TemplateAssetDefinition::ResourceItemTagsAssetRegistryTag(
	TEXT("HBT_ResourceItemTags"));

void UHBT_TemplateAssetDefinition::GetAssetRegistryTags(
	FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);

	TArray<FString> ItemTagNames;
	for (const FHBT_ResourceRequirement& Requirement : Resources)
	{
		const FName TagName = Requirement.ItemTag.GetTagName();
		if (!TagName.IsNone())
		{
			ItemTagNames.AddUnique(TagName.ToString());
		}
	}
	ItemTagNames.Sort();
	Context.AddTag(FAssetRegistryTag(
		ResourceItemTagsAssetRegistryTag,
		FString::Join(ItemTagNames, TEXT("|")),
		FAssetRegistryTag::TT_Alphabetical));
}
