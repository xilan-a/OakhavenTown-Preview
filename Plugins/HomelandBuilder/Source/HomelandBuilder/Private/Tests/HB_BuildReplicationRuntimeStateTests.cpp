// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/HB_LayoutTypes.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Types/HB_ReplicationTypes.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "SaveGame/HB_SaveGame.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildReplicationRuntimeStateUpdateTest,
	"HomelandBuilder.Replication.ServerUpdateRuntimeStateMutatesItemAndKeepsRevision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildReplicationRuntimeStateUpdateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld))
	{
		return false;
	}

	AParcelRuntimeActor* Parcel = TestWorld->SpawnActor<AParcelRuntimeActor>();
	if (!TestNotNull(TEXT("Parcel"), Parcel))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent();
	if (!TestNotNull(TEXT("BuildReplicationComponent"), RepComp))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	// Seed via ServerReplaceLayout (authority path: works because spawned actor has authority in standalone test world).
	const FParcelId ParcelId(FGuid::NewGuid());
	const FPlacedObjectId ObjectId(FGuid::NewGuid());

	FBuildLayoutState Initial;
	Initial.ParcelId = ParcelId;
	FPlacedObjectRecord Record;
	Record.ParcelId = ParcelId;
	Record.ObjectId = ObjectId;
	Record.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_TestActorAsset")));
	Record.Transform.Location = FVector(120.f, 0.f, 0.f);
	Record.Transform.Rotation = FRotator::ZeroRotator;
	Record.Transform.Scale3D = FVector::OneVector;
	Record.VariantBits = 3;
	Record.RuntimeState = { 1, 2 };
	Initial.PlacedObjects.Add(Record);

	RepComp->ServerReplaceLayout(Initial);
	const int32 RevisionAfterSeed = RepComp->GetLayoutRevision();
	TestEqual(TEXT("ItemCount after seed"), RepComp->GetItemCount(), 1);

	bool bChangedFired = false;
	FPlacedObjectItem CapturedItem;
	const FDelegateHandle Handle = RepComp->OnItemChanged.AddLambda(
		[&bChangedFired, &CapturedItem](UHB_BuildReplicationComponent* /*Component*/, const FPlacedObjectItem& Item)
		{
			bChangedFired = true;
			CapturedItem = Item;
		});

	const TArray<uint8> NewState = { 5, 6, 7, 8, 9 };
	const bool bUpdated = RepComp->ServerUpdateRuntimeState(ObjectId, NewState);
	TestTrue(TEXT("ServerUpdateRuntimeState succeeds for known object"), bUpdated);
	TestTrue(TEXT("OnItemChanged fired"), bChangedFired);
	TestEqual(TEXT("Captured RuntimeState size"), CapturedItem.RuntimeState.Num(), NewState.Num());

	// Layout revision must NOT have been bumped (state-only update).
	TestEqual(TEXT("Layout revision unchanged after RuntimeState update"),
		RepComp->GetLayoutRevision(), RevisionAfterSeed);

	// Snapshot exposes the new bytes via FastArray -> Record conversion.
	const FBuildLayoutState Snapshot = RepComp->BuildLayoutSnapshot();
	if (TestEqual(TEXT("Snapshot has 1 placed object"), Snapshot.PlacedObjects.Num(), 1))
	{
		TestEqual(TEXT("Snapshot RuntimeState size"), Snapshot.PlacedObjects[0].RuntimeState.Num(), NewState.Num());
		if (Snapshot.PlacedObjects[0].RuntimeState.Num() == NewState.Num())
		{
			for (int32 Index = 0; Index < NewState.Num(); ++Index)
			{
				TestEqual(TEXT("Snapshot RuntimeState byte"),
					Snapshot.PlacedObjects[0].RuntimeState[Index], NewState[Index]);
			}
		}
	}

	// Update for an unknown object id returns false.
	const FPlacedObjectId UnknownId(FGuid::NewGuid());
	const bool bRejected = RepComp->ServerUpdateRuntimeState(UnknownId, NewState);
	TestFalse(TEXT("ServerUpdateRuntimeState rejects unknown ObjectId"), bRejected);

	RepComp->OnItemChanged.Remove(Handle);
	TestWorld->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SaveGameCaptureFromWorldClearsStaleParcelsTest,
	"HomelandBuilder.SaveGame.CaptureFromWorldClearsStaleParcels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SaveGameCaptureFromWorldClearsStaleParcelsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("TestWorld"), TestWorld))
	{
		return false;
	}

	UHB_SaveGame* Save = NewObject<UHB_SaveGame>(GEngine);
	if (!TestNotNull(TEXT("SaveGame"), Save))
	{
		TestWorld->DestroyWorld(false);
		return false;
	}

	FHB_ParcelSaveEntry StaleEntry;
	StaleEntry.ParcelId = FParcelId(FGuid::NewGuid());
	Save->Parcels.Add(StaleEntry);

	const int32 CapturedCount = Save->CaptureFromWorld(TestWorld);
	TestEqual(TEXT("No parcels captured"), CapturedCount, 0);
	TestEqual(TEXT("Stale parcels cleared"), Save->Parcels.Num(), 0);

	TestWorld->DestroyWorld(false);
	return true;
}

#endif
