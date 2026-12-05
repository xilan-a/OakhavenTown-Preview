// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Actors/NI_ItemBaseActor.h"
#include "Components/NI_ItemComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Data/NI_ItemDefinition.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNI_DataDrivenPickupVisualTest,
	"NormalInventory.Authoring.DataDrivenPickupVisual",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNI_DataDrivenPickupVisualTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("Game instance"), GameInstance))
	{
		return false;
	}

	GameInstance->InitializeStandalone(TEXT("NIDataDrivenPickupWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UNI_ItemDefinition* Definition = NewObject<UNI_ItemDefinition>(World);
	UStaticMesh* ExpectedMesh = NewObject<UStaticMesh>(World);
	if (!TestNotNull(TEXT("Definition"), Definition)
		|| !TestNotNull(TEXT("Expected mesh"), ExpectedMesh))
	{
		GameInstance->Shutdown();
		return false;
	}

	FNI_ItemDefinitionEditorDefaults Defaults;
	Defaults.WorldStaticMesh = ExpectedMesh;
	Definition->ApplyEditorDefaults(Defaults);

	ANI_ItemBaseActor* Pickup = World->SpawnActor<ANI_ItemBaseActor>();
	if (!TestNotNull(TEXT("Generic pickup actor"), Pickup))
	{
		GameInstance->Shutdown();
		return false;
	}

	Pickup->DispatchBeginPlay();
	Pickup->GetItemComponent()->InitItemManifest(Definition->BuildManifest());
	TestTrue(TEXT("Generic pickup resolves WorldStaticMesh from ItemDefinition"),
		Pickup->GetItemMesh()->GetStaticMesh() == ExpectedMesh);

	Pickup->Destroy();
	GameInstance->Shutdown();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
