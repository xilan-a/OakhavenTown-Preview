// Copyright Cooker Game. All Rights Reserved.

#include "Workbench/CCB_AssetDefinitions.h"

#include "Data/CCB_AmmoTypeDefinition.h"
#include "Data/CCB_AttachmentDefinition.h"
#include "Data/CCB_AttackDefinition.h"
#include "Data/CCB_BallisticMaterialTable.h"
#include "Data/CCB_CombatRuleSet.h"
#include "Data/CCB_FeelProfile.h"
#include "Data/CCB_GuardProfile.h"
#include "Data/CCB_HitboxProfile.h"
#include "Data/CCB_HitReactionProfile.h"
#include "Data/CCB_HitZoneProfile.h"
#include "Data/CCB_ShotgunTypes.h"
#include "Data/CCB_StatCatalog.h"
#include "Data/CCB_ThrowableDefinition.h"
#include "Data/CCB_WeaponArchetype.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Settings/CCB_ConfigDataAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CCB_AssetDefinitions)

#define LOCTEXT_NAMESPACE "CCB_AssetDefinitions"

namespace CCB_AssetCategoryHelper
{
	TConstArrayView<FAssetCategoryPath> GetCombatCategories()
	{
		static const FAssetCategoryPath Categories[] = {
			EAssetCategoryPaths::Misc,
			FAssetCategoryPath(LOCTEXT("CoreCombatMainCategory", "CoreCombat"))
		};
		return Categories;
	}
}

#define IMPLEMENT_CCB_ASSET_DEFINITION(DefClass, TargetClass, DisplayLiteral, R, G, B) \
	FText DefClass::GetAssetDisplayName() const { return LOCTEXT(#DefClass "_Name", DisplayLiteral); } \
	FLinearColor DefClass::GetAssetColor() const { return FLinearColor(FColor(R, G, B)); } \
	TSoftClassPtr<UObject> DefClass::GetAssetClass() const { return TargetClass::StaticClass(); } \
	TConstArrayView<FAssetCategoryPath> DefClass::GetAssetCategories() const { return CCB_AssetCategoryHelper::GetCombatCategories(); }

IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_WeaponDefinition, UCCB_WeaponDefinition, "CCB Weapon Definition", 214, 78, 52)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_WeaponArchetype, UCCB_WeaponArchetype, "CCB Weapon Archetype", 198, 92, 54)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_AttackDefinition, UCCB_AttackDefinition, "CCB Attack Definition", 224, 108, 48)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_AmmoTypeDefinition, UCCB_AmmoTypeDefinition, "CCB Ammo Type Definition", 216, 158, 52)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_AttachmentDefinition, UCCB_AttachmentDefinition, "CCB Attachment Definition", 82, 152, 198)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_ThrowableDefinition, UCCB_ThrowableDefinition, "CCB Throwable Definition", 196, 128, 62)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_GuardProfile, UCCB_GuardProfile, "CCB Guard Profile", 88, 134, 188)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_HitZoneProfile, UCCB_HitZoneProfile, "CCB Hit Zone Profile", 176, 86, 128)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_HitboxProfile, UCCB_HitboxProfile, "CCB Hitbox Profile", 158, 86, 146)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_HitReactionProfile, UCCB_HitReactionProfile, "CCB Hit Reaction Profile", 184, 96, 96)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_FeelProfile, UCCB_FeelProfile, "CCB Feel Profile", 136, 104, 198)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_CombatRuleSet, UCCB_CombatRuleSet, "CCB Combat Rule Set", 168, 64, 64)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_BallisticMaterialTable, UCCB_BallisticMaterialTable, "CCB Ballistic Material Table", 118, 142, 156)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_ShotgunPatternAsset, UCCB_ShotgunPatternAsset, "CCB Shotgun Pattern Asset", 204, 134, 74)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_StatCatalog, UCCB_StatCatalog, "CCB Stat Catalog", 94, 168, 136)
IMPLEMENT_CCB_ASSET_DEFINITION(UAssetDefinition_CCB_ConfigDataAsset, UCCB_ConfigDataAsset, "CCB Config Preset", 72, 164, 168)

#undef IMPLEMENT_CCB_ASSET_DEFINITION
#undef LOCTEXT_NAMESPACE
