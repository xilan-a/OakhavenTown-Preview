// Copyright @Xilan

#include "Settings/GWM_ConfigDataAsset.h"

FGWM_FeatureConfig UGWM_ConfigDataAsset::MakeDefaultPreset()
{
	return FGWM_FeatureConfig();
}

FGWM_FeatureConfig UGWM_ConfigDataAsset::MakeHardcoreExplorationPreset()
{
	FGWM_FeatureConfig Preset;
	Preset.bEnableFogOfWar = true;
	Preset.bEnableRegionUnlockVolumes = true;
	Preset.bEnableFastTravel = false;
	Preset.bAllowFastTravelToUndiscoveredOverride = false;
	Preset.GlobalPOIVisibleDistanceScale = 0.6f;
	Preset.CompassMaxPOIDistanceScale = 0.6f;
	Preset.bEnableMiniMapEdgeClamping = false;
	return Preset;
}

FGWM_FeatureConfig UGWM_ConfigDataAsset::MakeLowOverheadPreset()
{
	FGWM_FeatureConfig Preset;
	Preset.DynamicPOIUpdateIntervalScale = 2.0f;
	Preset.PlayerProxySyncIntervalScale = 2.0f;
	Preset.TrackingTickIntervalScale = 2.0f;
	Preset.QuestDynamicTargetUpdateIntervalScale = 2.0f;
	Preset.bEnableRemotePlayerInterpolation = false;
	Preset.bEnableMiniMapFOVCone = false;
	Preset.bEnableWorldMapHoverTooltip = false;
	return Preset;
}
