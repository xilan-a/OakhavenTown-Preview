// Copyright Cooker Game. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AssetDefinitionsSelfContainedTest,
	"CoreCombat.Editor.AssetDefinitions.SelfContained",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AssetDefinitionsSelfContainedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	auto VerifyAssetDefinition = [this](const auto* CDO, UClass* ExpectedClass, const TCHAR* Label)
	{
		if (!TestNotNull(Label, CDO)) return;
		TestFalse(FString::Printf(TEXT("%s DisplayName is non-empty"), Label), CDO->GetAssetDisplayName().IsEmpty());
		TestEqual(FString::Printf(TEXT("%s AssetClass matches expected"), Label), CDO->GetAssetClass().Get(), ExpectedClass);
		TestTrue(FString::Printf(TEXT("%s AssetCategories non-empty"), Label), CDO->GetAssetCategories().Num() > 0);
		TestTrue(FString::Printf(TEXT("%s AssetColor has visible alpha"), Label), CDO->GetAssetColor().A > 0.0f);
	};

	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_WeaponDefinition>(), UCCB_WeaponDefinition::StaticClass(), TEXT("WeaponDefinition"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_WeaponArchetype>(), UCCB_WeaponArchetype::StaticClass(), TEXT("WeaponArchetype"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_AttackDefinition>(), UCCB_AttackDefinition::StaticClass(), TEXT("AttackDefinition"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_AmmoTypeDefinition>(), UCCB_AmmoTypeDefinition::StaticClass(), TEXT("AmmoTypeDefinition"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_AttachmentDefinition>(), UCCB_AttachmentDefinition::StaticClass(), TEXT("AttachmentDefinition"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_ThrowableDefinition>(), UCCB_ThrowableDefinition::StaticClass(), TEXT("ThrowableDefinition"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_GuardProfile>(), UCCB_GuardProfile::StaticClass(), TEXT("GuardProfile"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_HitZoneProfile>(), UCCB_HitZoneProfile::StaticClass(), TEXT("HitZoneProfile"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_HitboxProfile>(), UCCB_HitboxProfile::StaticClass(), TEXT("HitboxProfile"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_HitReactionProfile>(), UCCB_HitReactionProfile::StaticClass(), TEXT("HitReactionProfile"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_FeelProfile>(), UCCB_FeelProfile::StaticClass(), TEXT("FeelProfile"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_CombatRuleSet>(), UCCB_CombatRuleSet::StaticClass(), TEXT("CombatRuleSet"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_BallisticMaterialTable>(), UCCB_BallisticMaterialTable::StaticClass(), TEXT("BallisticMaterialTable"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_ShotgunPatternAsset>(), UCCB_ShotgunPatternAsset::StaticClass(), TEXT("ShotgunPatternAsset"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_StatCatalog>(), UCCB_StatCatalog::StaticClass(), TEXT("StatCatalog"));
	VerifyAssetDefinition(GetDefault<UAssetDefinition_CCB_ConfigDataAsset>(), UCCB_ConfigDataAsset::StaticClass(), TEXT("ConfigDataAsset"));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
