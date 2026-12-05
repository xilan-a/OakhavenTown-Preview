// Copyright Epic Games, Inc. All Rights Reserved.

#include "Data/HB_AssetDefinitions.h"

#include "UObject/AssetRegistryTagsContext.h"

const FPrimaryAssetType UBuildingAssetDefinition::PrimaryAssetType("BuildingAssetDefinition");
const FName UBuildingAssetDefinition::InventoryItemTagAssetRegistryTag(
	TEXT("HB_InventoryItemTag"));

void UBuildingAssetDefinition::GetAssetRegistryTags(
	FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);
	const FName TagName = InventoryItemTag.GetTagName();
	Context.AddTag(FAssetRegistryTag(
		InventoryItemTagAssetRegistryTag,
		TagName.IsNone() ? FString() : TagName.ToString(),
		FAssetRegistryTag::TT_Alphabetical));
}

FPrimaryAssetId UBuildingAssetDefinition::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(PrimaryAssetType, GetFName());
}

const FBuildVariantDefinition* UBuildingAssetDefinition::FindMatchingVariant(int32 InVariantBits) const
{
	for (const FBuildVariantDefinition& Variant : Variants)
	{
		if (Variant.VariantBits == InVariantBits)
		{
			return &Variant;
		}
	}
	return nullptr;
}

#if WITH_EDITOR
void UBuildingAssetDefinition::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	CachedFootprintSize = FVector::ZeroVector;
}
#endif

