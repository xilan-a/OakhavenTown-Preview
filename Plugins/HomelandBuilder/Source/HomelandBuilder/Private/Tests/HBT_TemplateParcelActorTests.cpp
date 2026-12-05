// Copyright @Xilan

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "Data/HBT_TemplateAssetDefinition.h"
#include "Subsystems/HBT_TemplateRegistry.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Ports/IHB_InteractionAdapter.h"
#include "Components/HBT_OrderReplicationComponent.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Components/HB_ActorLayoutRendererComponent.h"
#include "Components/HB_InstancedLayoutRendererComponent.h"
#include "Components/HBT_BuildAreaComponent.h"
#include "Actors/HBT_TemplateParcelActor.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBT_TemplateParcelActorComponentsTest,
	"HomelandBuilder.Template.ParcelActor.DefaultComponents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBT_TemplateParcelActorComponentsTest::RunTest(const FString& Parameters)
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

	UHBT_OrderReplicationComponent* OrderComp = Parcel->GetTemplateOrderReplicationComponent();
	UHBT_BuildAreaComponent* BuildAreaComp = Parcel->GetBuildAreaComponent();

	TestNotNull(TEXT("Order replication component"), OrderComp);
	TestNotNull(TEXT("Build area component"), BuildAreaComp);
	TestNotNull(TEXT("Merged parcel box component"), Parcel->GetParcelBoxComponent());
	TestTrue(TEXT("Implements IHB_InteractableTarget"), Cast<IHB_InteractableTarget>(Parcel) != nullptr);

	TestTrue(TEXT("Order component resolves owning parcel"), OrderComp && OrderComp->GetOwningParcel() == Parcel);
	TestTrue(TEXT("Build area resolves owning parcel"), BuildAreaComp && BuildAreaComp->GetOwningParcel() == Parcel);
	TestTrue(TEXT("Parcel box is attached to this actor"), Parcel->GetParcelBoxComponent()
		&& Parcel->GetParcelBoxComponent()->GetOwner() == Parcel);

	TestNotNull(TEXT("Find order replication component"), Parcel->FindComponentByClass<UHBT_OrderReplicationComponent>());
	TestNotNull(TEXT("Find build area component"), Parcel->FindComponentByClass<UHBT_BuildAreaComponent>());
	TestNull(TEXT("No regular HB build replication component"), Parcel->FindComponentByClass<UHB_BuildReplicationComponent>());
	TestNull(TEXT("No regular HB instanced layout renderer"), Parcel->FindComponentByClass<UHB_InstancedLayoutRendererComponent>());
	TestNull(TEXT("No regular HB actor layout renderer"), Parcel->FindComponentByClass<UHB_ActorLayoutRendererComponent>());

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBT_Audit2_RepairNeededScaffoldPriorityTest,
	"HomelandBuilder.Template.BuildArea.RepairNeededScaffoldPriority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBT_Audit2_RepairNeededScaffoldPriorityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("HBTBuildAreaScaffoldWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UHBT_TemplateRegistry* Registry = GameInstance->GetSubsystem<UHBT_TemplateRegistry>();
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		GameInstance->Shutdown();
		return false;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AHBT_TemplateParcelActor* Parcel = World->SpawnActor<AHBT_TemplateParcelActor>(
		AHBT_TemplateParcelActor::StaticClass(),
		FTransform::Identity,
		Params);

	if (!TestNotNull(TEXT("Template parcel actor"), Parcel))
	{
		GameInstance->Shutdown();
		return false;
	}

	UHBT_BuildAreaComponent* BuildAreaComp = Parcel->GetBuildAreaComponent();
	if (!TestNotNull(TEXT("Build area component"), BuildAreaComp))
	{
		GameInstance->Shutdown();
		return false;
	}

	const FPrimaryAssetId TemplateId(FName(TEXT("HBT_TemplateAssetDefinition")), FName(TEXT("DA_TestTemplateScaffold")));
	UHBT_TemplateAssetDefinition* TemplateDef = NewObject<UHBT_TemplateAssetDefinition>(Registry, TEXT("DA_TestTemplateScaffold"));
	Registry->AssetIdToDefinition.Add(TemplateId, TemplateDef);

	// Case 1: TemplateDef specifies construction actor -> Should prioritize TemplateDef class
	TemplateDef->ConstructionStageActorClass = AActor::StaticClass();
	BuildAreaComp->DefaultConstructionStageActorClass = AHBT_TemplateParcelActor::StaticClass();

	FHBT_TemplateOrder Order;
	Order.TemplateAssetId = TemplateId;
	Order.State = EHBT_OrderState::RepairNeeded;

	BuildAreaComp->TransitionTo(EHBT_OrderState::RepairNeeded, Order);
	TestNotNull(TEXT("CurrentStageActor spawned for RepairNeeded"), BuildAreaComp->CurrentStageActor.Get());
	if (BuildAreaComp->CurrentStageActor.IsValid())
	{
		TestEqual(TEXT("Scaffold actor class matches TemplateDef class"),
			BuildAreaComp->CurrentStageActor->GetClass(), (UClass*)AActor::StaticClass());
	}

	// Case 2: TemplateDef construction actor is null -> Should fall back to DefaultConstructionStageActorClass
	TemplateDef->ConstructionStageActorClass = nullptr;
	BuildAreaComp->TransitionTo(EHBT_OrderState::RepairNeeded, Order);
	TestNotNull(TEXT("CurrentStageActor spawned for RepairNeeded fallback"), BuildAreaComp->CurrentStageActor.Get());
	if (BuildAreaComp->CurrentStageActor.IsValid())
	{
		TestEqual(TEXT("Scaffold actor class falls back to DefaultConstructionStageActorClass"),
			BuildAreaComp->CurrentStageActor->GetClass(), (UClass*)AHBT_TemplateParcelActor::StaticClass());
	}

	GameInstance->Shutdown();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
