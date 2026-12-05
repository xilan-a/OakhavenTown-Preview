// Copyright Cooker. All Rights Reserved.

#include "Modules/CGAS_BackendProfile.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Data/SGAS_StatRegistry.h"
#include "Data/SGAS_StatThresholdRuleSet.h"
#include "AssetRegistry/AssetBundleData.h"

const FName UCGAS_BackendProfile::Bundle_Server(TEXT("Server"));
const FName UCGAS_BackendProfile::Bundle_Client(TEXT("Client"));
const FName UCGAS_BackendProfile::Bundle_Sim(TEXT("Sim"));

#if WITH_EDITORONLY_DATA
void UCGAS_FullProfile::UpdateAssetBundleData(FAssetBundleData& BundleData) const
{
	for (const TSoftClassPtr<UAttributeSet>& AttrSet : AttributeSets)
	{
		if (!AttrSet.IsNull())
		{
			BundleData.AddBundleAsset(Bundle_Server, AttrSet.ToSoftObjectPath().GetAssetPath());
			BundleData.AddBundleAsset(Bundle_Client, AttrSet.ToSoftObjectPath().GetAssetPath());
		}
	}

	if (!DefaultAttributes.IsNull()) BundleData.AddBundleAsset(Bundle_Server, DefaultAttributes.ToSoftObjectPath().GetAssetPath());

	for (const FCGAS_GrantedAbility& Ability : DefaultAbilities)
	{
		if (!Ability.AbilityClass.IsNull())
		{
			const FTopLevelAssetPath AbilityPath = Ability.AbilityClass.ToSoftObjectPath().GetAssetPath();
			BundleData.AddBundleAsset(Bundle_Server, AbilityPath);
			BundleData.AddBundleAsset(Bundle_Client, AbilityPath);
		}
	}

	for (const FCGAS_WeightedAbilityEntry& Entry : RandomAbilityPool)
	{
		if (!Entry.Ability.AbilityClass.IsNull())
		{
			const FTopLevelAssetPath AbilityPath = Entry.Ability.AbilityClass.ToSoftObjectPath().GetAssetPath();
			BundleData.AddBundleAsset(Bundle_Server, AbilityPath);
			BundleData.AddBundleAsset(Bundle_Client, AbilityPath);
		}
	}
}

void UCGAS_SimProfile::UpdateAssetBundleData(FAssetBundleData& BundleData) const
{
	if (!StatRegistryOverride.IsNull()) BundleData.AddBundleAsset(Bundle_Sim, StatRegistryOverride.ToSoftObjectPath().GetAssetPath());

	for (const TSoftObjectPtr<USGAS_StatThresholdRuleSet>& RuleSet : ThresholdRuleSets)
	{
		if (!RuleSet.IsNull()) BundleData.AddBundleAsset(Bundle_Sim, RuleSet.ToSoftObjectPath().GetAssetPath());
	}

	if (bSupportsPromotionToFullGAS && PromotionFullProfile)
	{
		PromotionFullProfile->UpdateAssetBundleData(BundleData);
	}
}
#endif

void UCGAS_FullProfile::GetAssetPathsForBundles(TArray<FSoftObjectPath>& OutPaths, const TArray<FName>& Bundles) const
{
	const bool bIncludeAll = Bundles.Num() == 0;
	const bool bServer = bIncludeAll || Bundles.Contains(Bundle_Server);
	const bool bClient = bIncludeAll || Bundles.Contains(Bundle_Client);

	if (bServer || bClient)
	{
		for (const TSoftClassPtr<UAttributeSet>& AttrSet : AttributeSets)
		{
			if (!AttrSet.IsNull()) OutPaths.AddUnique(AttrSet.ToSoftObjectPath());
		}
		for (const FCGAS_GrantedAbility& Ability : DefaultAbilities)
		{
			if (!Ability.AbilityClass.IsNull()) OutPaths.AddUnique(Ability.AbilityClass.ToSoftObjectPath());
		}
		for (const FCGAS_WeightedAbilityEntry& Entry : RandomAbilityPool)
		{
			if (!Entry.Ability.AbilityClass.IsNull()) OutPaths.AddUnique(Entry.Ability.AbilityClass.ToSoftObjectPath());
		}
	}

	if (bServer)
	{
		if (!DefaultAttributes.IsNull()) OutPaths.AddUnique(DefaultAttributes.ToSoftObjectPath());
	}
}

void UCGAS_SimProfile::GetAssetPathsForBundles(TArray<FSoftObjectPath>& OutPaths, const TArray<FName>& Bundles) const
{
	const bool bIncludeAll = Bundles.Num() == 0;
	const bool bSim = bIncludeAll || Bundles.Contains(Bundle_Sim);

	if (bSim)
	{
		if (!StatRegistryOverride.IsNull()) OutPaths.AddUnique(StatRegistryOverride.ToSoftObjectPath());
		for (const TSoftObjectPtr<USGAS_StatThresholdRuleSet>& RuleSet : ThresholdRuleSets)
		{
			if (!RuleSet.IsNull()) OutPaths.AddUnique(RuleSet.ToSoftObjectPath());
		}
	}

	if (bSupportsPromotionToFullGAS && PromotionFullProfile)
	{
		PromotionFullProfile->GetAssetPathsForBundles(OutPaths, Bundles);
	}
}

USGAS_StatRegistry* UCGAS_SimProfile::ResolveStatRegistry() const
{
	if (!StatRegistryOverride.IsNull()) return StatRegistryOverride.LoadSynchronous();

	const UCGAS_DeveloperSettings* Settings = GetDefault<UCGAS_DeveloperSettings>();
	return Settings ? Settings->LoadDefaultSimStatRegistry() : nullptr;
}
