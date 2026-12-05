// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Workbench/HB_AssetDefinitionsEditor.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_AssetDefinitionsSelfContainedTest,
	"HomelandBuilder.Editor.AssetDefinitions.SelfContained",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FHB_AssetDefinitionsSelfContainedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TestNotNull(TEXT("Building AssetDefinition CDO"), GetDefault<UAssetDefinition_HB_BuildingAsset>());
	TestNotNull(TEXT("Plant AssetDefinition CDO"), GetDefault<UAssetDefinition_HBF_PlantAsset>());
	TestNotNull(TEXT("Template AssetDefinition CDO"), GetDefault<UAssetDefinition_HBT_TemplateAsset>());
	TestNotNull(TEXT("FarmingRegistry AssetDefinition CDO"), GetDefault<UAssetDefinition_HBF_FarmingRegistry>());
	TestNotNull(TEXT("HBConfig AssetDefinition CDO"), GetDefault<UAssetDefinition_HB_ConfigDataAsset>());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
