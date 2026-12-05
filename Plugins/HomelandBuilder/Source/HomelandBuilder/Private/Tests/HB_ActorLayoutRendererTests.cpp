// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/HB_AssetDefinitions.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Types/HB_ReplicationTypes.h"
#include "Components/HB_ActorLayoutRendererComponent.h"
#include "Actors/HB_PlacedActorBase.h"

namespace
{
	UHB_ActorLayoutRendererComponent* CreateRendererInWorld(UWorld* TestWorld)
	{
		AActor* OwnerActor = TestWorld->SpawnActor<AActor>(AActor::StaticClass());
		if (!OwnerActor)
		{
			return nullptr;
		}
		UHB_ActorLayoutRendererComponent* Renderer = NewObject<UHB_ActorLayoutRendererComponent>(OwnerActor);
		if (!Renderer)
		{
			return nullptr;
		}
		Renderer->RegisterComponent();
		return Renderer;
	}

	FPlacedObjectItem MakeItem(const FGuid& InstanceId, int32 VariantBits, const TArray<uint8>& RuntimeState)
	{
		FPlacedObjectItem Item;
		Item.InstanceId = InstanceId;
		Item.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_TestActorAsset")));
		Item.Location = FVector(150.f, 250.f, 30.f);
		Item.Rotation = FRotator(0.f, 90.f, 0.f);
		Item.Scale3D = FVector::OneVector;
		Item.VariantBits = static_cast<uint32>(VariantBits);
		Item.Revision = 1;
		Item.RuntimeState = RuntimeState;
		return Item;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_ActorRendererSpawnAndUpdateTest,
	"HomelandBuilder.Rendering.ActorRendererSpawnAndUpdateAndDespawn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_ActorRendererSpawnAndUpdateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld))
	{
		return false;
	}

	UHB_ActorLayoutRendererComponent* Renderer = CreateRendererInWorld(TestWorld);
	if (!TestNotNull(TEXT("Renderer"), Renderer))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UBuildingAssetDefinition* Definition = NewObject<UBuildingAssetDefinition>();
	Definition->RenderMode = EHB_RenderMode::Actor;
	Definition->ActorClass = TSoftClassPtr<AActor>(AHB_PlacedActorBase::StaticClass());

	const FGuid InstanceId = FGuid::NewGuid();
	const int32 InitialVariant = 7;
	const TArray<uint8> InitialState = { 1, 2, 3 };

	const FPlacedObjectItem Item = MakeItem(InstanceId, InitialVariant, InitialState);

	// Spawn
	Renderer->TestSpawnActorForItemWithDefinition(Definition, Item);
	AActor* Spawned = Renderer->FindSpawnedActor(InstanceId);
	TestNotNull(TEXT("Spawned actor exists after Add"), Spawned);
	TestEqual(TEXT("Renderer count after Add"), Renderer->GetSpawnedActorCount(), 1);

	AHB_PlacedActorBase* PlacedBase = Cast<AHB_PlacedActorBase>(Spawned);
	if (!TestNotNull(TEXT("Spawned actor is AHB_PlacedActorBase"), PlacedBase))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	TestTrue(TEXT("Initial ObjectId injected"), PlacedBase->GetPlacedObjectId() == InstanceId);
	TestEqual(TEXT("Initial VariantBits injected"), PlacedBase->GetCachedVariantBits(), InitialVariant);
	TestEqual(TEXT("Initial RuntimeState size"), PlacedBase->GetCachedRuntimeState().Num(), InitialState.Num());
	if (PlacedBase->GetCachedRuntimeState().Num() == InitialState.Num())
	{
		for (int32 Index = 0; Index < InitialState.Num(); ++Index)
		{
			TestEqual(TEXT("Initial RuntimeState byte"), PlacedBase->GetCachedRuntimeState()[Index], InitialState[Index]);
		}
	}

	// Update with new variant + state
	const int32 NewVariant = 13;
	const TArray<uint8> NewState = { 9, 8, 7, 6 };
	FPlacedObjectItem ChangedItem = MakeItem(InstanceId, NewVariant, NewState);
	ChangedItem.Location = FVector(900.f, 800.f, 70.f);

	Renderer->TestUpdateActorForItem(ChangedItem, /*bForceNotifyVariant*/ true, /*bForceNotifyRuntimeState*/ true);
	TestEqual(TEXT("Updated VariantBits"), PlacedBase->GetCachedVariantBits(), NewVariant);
	TestEqual(TEXT("Updated RuntimeState size"), PlacedBase->GetCachedRuntimeState().Num(), NewState.Num());
	TestTrue(TEXT("Updated transform applied to Actor"),
		Spawned->GetActorLocation().Equals(FVector(900.f, 800.f, 70.f), KINDA_SMALL_NUMBER));

	// Despawn
	Renderer->TestDespawnActor(InstanceId);
	TestNull(TEXT("Spawned actor lookup is null after Despawn"), Renderer->FindSpawnedActor(InstanceId));
	TestEqual(TEXT("Renderer count after Despawn"), Renderer->GetSpawnedActorCount(), 0);

	TestWorld->DestroyWorld(false);
	return true;
}

// 注：ApplyVariantOverridesToActor 的"应用变体 MeshOverride / MaterialOverride 到 RootMeshComponent"
// 行为依赖 TSoftObjectPtr<UStaticMesh>::LoadSynchronous 走磁盘解析，对纯 transient 内存 Mesh
// 在 nullrhi 自动化环境里无法可靠回环。该路径已在 manual editor 中验证；如需自动覆盖，
// 应当先在 /HomelandBuilder/Test 下落盘一对持久 StaticMesh 资产再加测试。

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_ActorRendererIgnoresIsmModeTest,
	"HomelandBuilder.Rendering.ActorRendererIgnoresIsmModeDefinitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_ActorRendererIgnoresIsmModeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld))
	{
		return false;
	}

	UHB_ActorLayoutRendererComponent* Renderer = CreateRendererInWorld(TestWorld);
	if (!TestNotNull(TEXT("Renderer"), Renderer))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UBuildingAssetDefinition* IsmDefinition = NewObject<UBuildingAssetDefinition>();
	IsmDefinition->RenderMode = EHB_RenderMode::ISM;
	IsmDefinition->ActorClass = TSoftClassPtr<AActor>(AHB_PlacedActorBase::StaticClass());

	const FPlacedObjectItem Item = MakeItem(FGuid::NewGuid(), 0, {});
	Renderer->TestSpawnActorForItemWithDefinition(IsmDefinition, Item);

	TestEqual(TEXT("ISM-mode definition must not spawn an actor"), Renderer->GetSpawnedActorCount(), 0);

	TestWorld->DestroyWorld(false);
	return true;
}

#endif
