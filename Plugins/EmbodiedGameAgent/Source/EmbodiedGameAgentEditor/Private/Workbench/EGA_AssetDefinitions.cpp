// Copyright Cooker Project. All Rights Reserved.

#include "Workbench/EGA_AssetDefinitions.h"

#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_LorebookDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Settings/EGA_ConfigDataAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EGA_AssetDefinitions)

#define LOCTEXT_NAMESPACE "EGA_AssetDefinitions"

namespace EGA_AssetCategoryHelper
{
	TConstArrayView<FAssetCategoryPath> GetEGACategories()
	{
		static const FAssetCategoryPath Categories[] = {
			EAssetCategoryPaths::Misc,
			FAssetCategoryPath(LOCTEXT("EmbodiedGameAgentMainCategory", "Embodied Game Agent"))
		};
		return Categories;
	}
}

#define IMPLEMENT_EGA_ASSET_DEFINITION(DefClass, TargetClass, DisplayLiteral, R, G, B) \
	FText DefClass::GetAssetDisplayName() const { return LOCTEXT(#DefClass "_Name", DisplayLiteral); } \
	FLinearColor DefClass::GetAssetColor() const { return FLinearColor(FColor(R, G, B)); } \
	TSoftClassPtr<UObject> DefClass::GetAssetClass() const { return TargetClass::StaticClass(); } \
	TConstArrayView<FAssetCategoryPath> DefClass::GetAssetCategories() const { return EGA_AssetCategoryHelper::GetEGACategories(); }

IMPLEMENT_EGA_ASSET_DEFINITION(UAssetDefinition_EGA_ConfigDataAsset, UEGA_ConfigDataAsset, "EGA Config Preset", 64, 168, 184)
IMPLEMENT_EGA_ASSET_DEFINITION(UAssetDefinition_EGA_CharacterCardDataAsset, UEGA_CharacterCardDataAsset, "EGA Character Card", 218, 122, 62)
IMPLEMENT_EGA_ASSET_DEFINITION(UAssetDefinition_EGA_LorebookDataAsset, UEGA_LorebookDataAsset, "EGA Lorebook", 124, 98, 204)
IMPLEMENT_EGA_ASSET_DEFINITION(UAssetDefinition_EGA_SkillDataAsset, UEGA_SkillDataAsset, "EGA Skill", 82, 178, 118)

#undef IMPLEMENT_EGA_ASSET_DEFINITION
#undef LOCTEXT_NAMESPACE
