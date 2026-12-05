// Copyright Cooker Project. All Rights Reserved.

#include "Workbench/AssetDefinition_OC_CodexEntryData.h"

#include "Misc/AssetCategoryPath.h"
#include "Data/OC_CodexEntryData.h"
#include "Localization/OC_EditorLoc.h"
#include "Settings/OC_ConfigDataAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_OC_CodexEntryData)

#define LOCTEXT_NAMESPACE "AssetDefinition_OC_CodexEntryData"

namespace OC_AssetCategoryHelper
{
	TConstArrayView<FAssetCategoryPath> GetCodexCategories()
	{
		static const FAssetCategoryPath Categories[] = {
			EAssetCategoryPaths::Misc,
			FAssetCategoryPath(LOCTEXT("OmniCodexCategory", "OmniCodex"))
		};
		return Categories;
	}
}

FText UAssetDefinition_OC_CodexEntryData::GetAssetDisplayName() const
{
	return FOC_EditorLoc::GetText(TEXT("Class_UOC_CodexEntryData"), LOCTEXT("CodexEntryDisplayName", "Codex Entry Data"));
}

FLinearColor UAssetDefinition_OC_CodexEntryData::GetAssetColor() const
{
	return FLinearColor(FColor(92, 168, 214));
}

TSoftClassPtr<UObject> UAssetDefinition_OC_CodexEntryData::GetAssetClass() const
{
	return UOC_CodexEntryData::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_OC_CodexEntryData::GetAssetCategories() const
{
	return OC_AssetCategoryHelper::GetCodexCategories();
}

FText UAssetDefinition_OC_ConfigDataAsset::GetAssetDisplayName() const
{
	return FOC_EditorLoc::GetText(TEXT("Class_UOC_ConfigDataAsset"), LOCTEXT("CodexConfigDisplayName", "OmniCodex Config Preset"));
}

FLinearColor UAssetDefinition_OC_ConfigDataAsset::GetAssetColor() const
{
	return FLinearColor(FColor(74, 152, 168));
}

TSoftClassPtr<UObject> UAssetDefinition_OC_ConfigDataAsset::GetAssetClass() const
{
	return UOC_ConfigDataAsset::StaticClass();
}

TConstArrayView<FAssetCategoryPath> UAssetDefinition_OC_ConfigDataAsset::GetAssetCategories() const
{
	return OC_AssetCategoryHelper::GetCodexCategories();
}

#undef LOCTEXT_NAMESPACE
