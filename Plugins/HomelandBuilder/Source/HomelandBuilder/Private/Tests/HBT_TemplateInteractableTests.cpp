// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/HBT_TemplateParcelActor.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Ports/IHB_InteractionAdapter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBT_TemplateInteractableTargetPortIntegrationTest,
	"HomelandBuilder.Template.Interaction.TargetPortIntegration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBT_TemplateInteractableTargetPortIntegrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AHBT_TemplateParcelActor* Parcel = World->SpawnActor<AHBT_TemplateParcelActor>(
		AHBT_TemplateParcelActor::StaticClass(),
		FTransform::Identity,
		Params);

	if (!TestNotNull(TEXT("Template parcel actor"), Parcel))
	{
		World->DestroyWorld(false);
		return false;
	}

	APlayerController* PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, Params);
	IHB_InteractableTarget* InteractTarget = Cast<IHB_InteractableTarget>(Parcel);
	TestNotNull(TEXT("Parcel implements IHB_InteractableTarget"), InteractTarget);

	FText OutPrompt;
	if (InteractTarget)
	{
		TestTrue(TEXT("Template parcel allows pure port interaction"),
			InteractTarget->CanInteractWithTarget(PC, FGameplayTag::EmptyTag, OutPrompt));
		TestFalse(TEXT("Template parcel provides non-empty prompt"), OutPrompt.IsEmpty());
	}

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
