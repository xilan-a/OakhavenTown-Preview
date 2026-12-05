// Copyright Epic Games, Inc. All Rights Reserved.

#include "Settings/HB_ConfigDataAsset.h"
#include "UObject/Package.h"

UHB_ConfigDataAsset* UHB_ConfigDataAsset::MakeRealisticPreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UHB_ConfigDataAsset* Preset = NewObject<UHB_ConfigDataAsset>(ResolvedOuter);
	Preset->PresetDisplayName = FText::FromString(TEXT("Realistic Survival Preset"));
	Preset->Config = FHB_FeatureConfig();
	return Preset;
}

UHB_ConfigDataAsset* UHB_ConfigDataAsset::MakeCreativeSandboxPreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UHB_ConfigDataAsset* Preset = NewObject<UHB_ConfigDataAsset>(ResolvedOuter);
	Preset->PresetDisplayName = FText::FromString(TEXT("Creative Sandbox Preset"));

	FHB_FeatureConfig& Cfg = Preset->Config;
	Cfg.BuildPlacement.bEnablePlacementBudget = false;
	Cfg.BuildPlacement.GlobalPlacementBudgetCostScale = 0.0f;
	Cfg.NetworkAndSecurity.bRequireParcelOwnership = false;
	Cfg.NetworkAndSecurity.bEnableServerRateLimiting = false;
	Cfg.Farming.bEnableSeasonalRestrictions = false;
	Cfg.Farming.bEnableDroughtWither = false;
	Cfg.Farming.GlobalHarvestYieldScale = 2.0f;
	Cfg.Farming.GlobalGrowthSpeedScale = 2.0f;
	Cfg.TemplateConstruction.bEnableTemplateResourceCost = false;
	Cfg.TemplateConstruction.GlobalTemplateCostScale = 0.0f;
	Cfg.TemplateConstruction.GlobalTemplateBuildDaysScale = 0.0f;
	Cfg.TemplateConstruction.GlobalTemplateRefundRatioScale = 1.0f;
	return Preset;
}

UHB_ConfigDataAsset* UHB_ConfigDataAsset::MakeMinimalPerformancePreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UHB_ConfigDataAsset* Preset = NewObject<UHB_ConfigDataAsset>(ResolvedOuter);
	Preset->PresetDisplayName = FText::FromString(TEXT("Minimal Performance Preset"));

	FHB_FeatureConfig& Cfg = Preset->Config;
	Cfg.BuildPlacement.bEnablePlacementCollisionCheck = false;
	Cfg.BuildEditing.bEnableUndoRedo = false;
	Cfg.SessionAndPresentation.bEnableCeilingCutaway = false;
	Cfg.Farming.bEnableCropSpreading = false;
	Cfg.Farming.bEnableWildCropSpawn = false;
	return Preset;
}
