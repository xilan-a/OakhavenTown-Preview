// Copyright Epic Games, Inc. All Rights Reserved.

#include "Workbench/HB_AssetDefinitionsEditor.h"

#include "Data/HB_AssetDefinitions.h"
#include "Data/HBF_FarmingRegistry.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Data/HBT_TemplateAssetDefinition.h"
#include "Settings/HB_ConfigDataAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HB_AssetDefinitionsEditor)

#define LOCTEXT_NAMESPACE "HB_AssetDefinitionsEditor"

namespace HB_AssetCategoryHelper
{
	TConstArrayView<FAssetCategoryPath> GetBuildingCategories()
	{
		static const FAssetCategoryPath Categories[] = {
			EAssetCategoryPaths::Misc,
			FAssetCategoryPath(LOCTEXT("HomelandBuilderCategory", "HomelandBuilder"))
		};
		return Categories;
	}
}

#define IMPLEMENT_HB_ASSET_DEFINITION(DefClass, TargetClass, DisplayLiteral, R, G, B) \
	FText DefClass::GetAssetDisplayName() const { return LOCTEXT(#DefClass "_Name", DisplayLiteral); } \
	FLinearColor DefClass::GetAssetColor() const { return FLinearColor(FColor(R, G, B)); } \
	TSoftClassPtr<UObject> DefClass::GetAssetClass() const { return TargetClass::StaticClass(); } \
	TConstArrayView<FAssetCategoryPath> DefClass::GetAssetCategories() const { return HB_AssetCategoryHelper::GetBuildingCategories(); }

IMPLEMENT_HB_ASSET_DEFINITION(UAssetDefinition_HB_BuildingAsset, UBuildingAssetDefinition, "HB Building Asset Definition", 198, 138, 68)
IMPLEMENT_HB_ASSET_DEFINITION(UAssetDefinition_HBF_PlantAsset, UHBF_PlantAssetDefinition, "HBF Plant Asset Definition", 88, 178, 92)
IMPLEMENT_HB_ASSET_DEFINITION(UAssetDefinition_HBT_TemplateAsset, UHBT_TemplateAssetDefinition, "HBT Template Asset Definition", 164, 118, 192)
IMPLEMENT_HB_ASSET_DEFINITION(UAssetDefinition_HBF_FarmingRegistry, UHBF_FarmingRegistry, "HBF Farming Registry", 64, 158, 118)
IMPLEMENT_HB_ASSET_DEFINITION(UAssetDefinition_HB_ConfigDataAsset, UHB_ConfigDataAsset, "HB Config Preset", 76, 154, 168)

#undef IMPLEMENT_HB_ASSET_DEFINITION
#undef LOCTEXT_NAMESPACE
