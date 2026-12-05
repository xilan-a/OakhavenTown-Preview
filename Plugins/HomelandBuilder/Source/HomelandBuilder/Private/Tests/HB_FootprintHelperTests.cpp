// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/HB_AssetDefinitions.h"
#include "Solvers/HB_FootprintHelper.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_FootprintHelper_FallbackToFootprintSize,
	"HomelandBuilder.Footprint.FallbackToFootprintSize",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_FootprintHelper_FallbackToFootprintSize::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UBuildingAssetDefinition* AssetDef = NewObject<UBuildingAssetDefinition>(GetTransientPackage(), TEXT("DA_FootprintTest"));
	AssetDef->RenderMode = EHB_RenderMode::ISM; // 不会走 BoxComponent CDO 路径
	AssetDef->FootprintSize = FVector(240.f, 120.f, 80.f);

	const FVector Resolved = HB_FootprintHelper::ResolveFootprintSize(AssetDef);
	TestEqual(TEXT("BoxComponent absent -> returns FootprintSize"), Resolved, FVector(240.f, 120.f, 80.f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_FootprintHelper_FallbackToDefault,
	"HomelandBuilder.Footprint.FallbackToDefault",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_FootprintHelper_FallbackToDefault::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UBuildingAssetDefinition* AssetDef = NewObject<UBuildingAssetDefinition>(GetTransientPackage(), TEXT("DA_FootprintTest2"));
	AssetDef->RenderMode = EHB_RenderMode::ISM;
	AssetDef->FootprintSize = FVector::ZeroVector;
	// PreviewMesh 默认 nullptr -> 走最后的 (100,100,100) 兜底；helper 会打 Warning 日志。
	AddExpectedError(TEXT("has no Footprint BoxComponent / FootprintSize / PreviewMesh"),
		EAutomationExpectedErrorFlags::Contains, 1);

	const FVector Resolved = HB_FootprintHelper::ResolveFootprintSize(AssetDef);
	TestEqual(TEXT("All sources absent -> 100^3 default"), Resolved, FVector(100.f, 100.f, 100.f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_FootprintHelper_HandlesNullDefinition,
	"HomelandBuilder.Footprint.HandlesNullDefinition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_FootprintHelper_HandlesNullDefinition::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FVector Resolved = HB_FootprintHelper::ResolveFootprintSize(nullptr);
	TestEqual(TEXT("Null definition -> 100^3 default"), Resolved, FVector(100.f, 100.f, 100.f));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
