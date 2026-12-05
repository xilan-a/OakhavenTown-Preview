// Copyright Vinipi Studios 2024. All rights reserved.

#include "Workbench/AssetDefinition_EI_InteractionKey.h"
#include "Data/EI_InteractionKey.h"

#define LOCTEXT_NAMESPACE "AssetDefinition_EI_InteractionKey"

FText UAssetDefinition_EI_InteractionKey::GetAssetDisplayName() const
{
	return LOCTEXT("DisplayName", "EI Interaction Key");
}

FLinearColor UAssetDefinition_EI_InteractionKey::GetAssetColor() const
{
	return FLinearColor(FColor(255, 111, 0));
}

TSoftClassPtr<UObject> UAssetDefinition_EI_InteractionKey::GetAssetClass() const
{
	return UEI_InteractionKey::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_EI_InteractionKey::GetAssetCategories() const
{
	static const FAssetCategoryPath Categories[] =
	{
		EAssetCategoryPaths::Misc,
		FAssetCategoryPath(LOCTEXT("ExampleInteractionCategory", "Example Interaction Plugin"))
	};
	return Categories;
}

#undef LOCTEXT_NAMESPACE
