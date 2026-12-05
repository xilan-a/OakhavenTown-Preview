// Copyright @Xilan

#include "Settings/SDQ_ConfigDataAsset.h"
#include "UObject/Package.h"

USDQ_ConfigDataAsset* USDQ_ConfigDataAsset::MakeRealisticPreset(UObject* Outer)
{
	UObject* EffectiveOuter = Outer ? Outer : GetTransientPackage();
	USDQ_ConfigDataAsset* Preset = NewObject<USDQ_ConfigDataAsset>(EffectiveOuter);
	Preset->PresetDisplayName = NSLOCTEXT("SDQ_Settings", "RealisticPreset", "Realistic Narrative Preset");
	Preset->Config.bEnableOutOfOrderStageSkip = false;
	Preset->Config.bEnableCollectItemInventoryPreScan = false;
	Preset->Config.GlobalNonBlockingDistanceScale = 0.8f;
	Preset->Config.ServerDialogueRangeTolerance = 50.0f;
	Preset->Config.GlobalStageTimeLimitScale = 0.75f;
	Preset->Config.GlobalPositiveRelationshipGainScale = 0.8f;
	Preset->Config.GlobalNegativeRelationshipLossScale = 1.5f;
	Preset->Config.bEnforceDialogueContextForClientRPCs = true;
	return Preset;
}

USDQ_ConfigDataAsset* USDQ_ConfigDataAsset::MakeArcadePreset(UObject* Outer)
{
	UObject* EffectiveOuter = Outer ? Outer : GetTransientPackage();
	USDQ_ConfigDataAsset* Preset = NewObject<USDQ_ConfigDataAsset>(EffectiveOuter);
	Preset->PresetDisplayName = NSLOCTEXT("SDQ_Settings", "ArcadePreset", "Arcade Narrative Preset");
	Preset->Config.GlobalTypewriterSpeedScale = 2.0f;
	Preset->Config.GlobalOptionsDelayScale = 0.0f;
	Preset->Config.GlobalNonBlockingDistanceScale = 1.5f;
	Preset->Config.GlobalStageTimeLimitScale = 2.0f;
	Preset->Config.GlobalQuestRewardQuantityScale = 2.0f;
	Preset->Config.GlobalPositiveRelationshipGainScale = 2.0f;
	Preset->Config.GlobalNegativeRelationshipLossScale = 0.5f;
	return Preset;
}

USDQ_ConfigDataAsset* USDQ_ConfigDataAsset::MakeMinimalPerformancePreset(UObject* Outer)
{
	UObject* EffectiveOuter = Outer ? Outer : GetTransientPackage();
	USDQ_ConfigDataAsset* Preset = NewObject<USDQ_ConfigDataAsset>(EffectiveOuter);
	Preset->PresetDisplayName = NSLOCTEXT("SDQ_Settings", "MinimalPerformancePreset", "Minimal Performance Preset");
	Preset->Config.bEnableTypewriterEffect = false;
	Preset->Config.GlobalOptionsDelayScale = 0.0f;
	Preset->Config.bEnableNarrativeTokenFormatting = false;
	Preset->Config.bEnableQuestMapBridge = false;
	Preset->Config.QuestTrackerCountdownRefreshInterval = 2.5f;
	return Preset;
}
