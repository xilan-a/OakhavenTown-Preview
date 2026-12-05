#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/HB_AssetDefinitions.h"
#include "Engine/World.h"
#include "Actors/HB_GhostPreviewActor.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_GhostPreviewFootprintExtentTest, "HomelandBuilder.Preview.GhostFootprintUsesAssetFootprintSize", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_GhostPreviewFootprintExtentTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("TestWorld"), TestWorld);
	if (!TestWorld)
	{
		return false;
	}

	AHB_GhostPreviewActor* PreviewActor = TestWorld->SpawnActor<AHB_GhostPreviewActor>();
	TestNotNull(TEXT("PreviewActor"), PreviewActor);
	if (!PreviewActor)
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UBuildingAssetDefinition* AssetDefinition = NewObject<UBuildingAssetDefinition>();
	TestNotNull(TEXT("AssetDefinition"), AssetDefinition);
	AssetDefinition->FootprintSize = FVector(240.f, 120.f, 80.f);

	PreviewActor->SetPreviewAsset(AssetDefinition);

	const FVector ResolvedFootprintSize = PreviewActor->GetResolvedFootprintSize();
	const FVector FootprintPreviewExtent = PreviewActor->GetFootprintPreviewExtent();
	TestTrue(TEXT("Resolved footprint size should come from asset FootprintSize"), ResolvedFootprintSize.Equals(FVector(240.f, 120.f, 80.f)));
	TestTrue(TEXT("Footprint preview extent should be half of XY footprint size"), FMath::IsNearlyEqual(FootprintPreviewExtent.X, 120.0));
	TestTrue(TEXT("Footprint preview extent should be half of Y footprint size"), FMath::IsNearlyEqual(FootprintPreviewExtent.Y, 60.0));
	TestTrue(TEXT("Footprint preview extent should have visible height"), FootprintPreviewExtent.Z > 0.0);

	TestWorld->DestroyWorld(false);
	return true;
}

#endif
