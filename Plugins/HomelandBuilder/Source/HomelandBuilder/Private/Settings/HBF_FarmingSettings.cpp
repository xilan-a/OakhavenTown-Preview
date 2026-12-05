// Copyright Epic Games, Inc. All Rights Reserved.

#include "Settings/HBF_FarmingSettings.h"
#include "Data/HB_AssetDefinitions.h"

UHBF_FarmingSettings::UHBF_FarmingSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("HB Farming");
	DefaultSoilAsset = TSoftObjectPtr<UBuildingAssetDefinition>(
		FSoftObjectPath(TEXT("/HomelandBuilder/Data/Buildings/DA_HBF_SoilActor.DA_HBF_SoilActor")));
}
