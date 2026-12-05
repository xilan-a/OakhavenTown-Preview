#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/HB_ParcelRuntimeActor.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Data/HB_AssetDefinitions.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Subsystems/HB_BuildAuthorityService.h"
#include "Subsystems/HB_BuildModeSubsystem.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Types/HB_LayoutTypes.h"
#include "Types/HB_Tags.h"

namespace
{
	FParcelBoundaryPoint MakeDemolishTestBoundaryPoint(double X, double Y)
	{
		FParcelBoundaryPoint Point;
		Point.Position = FVector2D(X, Y);
		Point.Height = 0.f;
		return Point;
	}

	FPlacedObjectRecord MakeRecord(const FParcelId& ParcelId, const FVector& Location, const FPrimaryAssetId& AssetId)
	{
		FPlacedObjectRecord Record;
		Record.ParcelId = ParcelId;
		Record.ObjectId = FPlacedObjectId(FGuid::NewGuid());
		Record.AssetId = AssetId;
		Record.Transform.Location = Location;
		Record.Transform.Rotation = FRotator::ZeroRotator;
		Record.Transform.Scale3D = FVector::OneVector;
		Record.VariantBits = 0;
		return Record;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemDemolishClosestSelectionTest,
	"HomelandBuilder.BuildMode.DemolishUnderCursorPicksClosestObjectInXY",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemDemolishClosestSelectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FParcelId ParcelId(FGuid::NewGuid());
	const FPrimaryAssetId AssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_Test")));

	FBuildLayoutState Layout;
	Layout.ParcelId = ParcelId;

	const FPlacedObjectRecord NearRecord = MakeRecord(ParcelId, FVector(100.f, 0.f, 50.f), AssetId);
	const FPlacedObjectRecord FarRecord = MakeRecord(ParcelId, FVector(2000.f, 2000.f, 50.f), AssetId);
	Layout.PlacedObjects.Add(NearRecord);
	Layout.PlacedObjects.Add(FarRecord);
	Layout.Revision = 2;

	// Z 轴差异不影响选取（Demolish 仅按 XY 距离排序）。
	FPlacedObjectId Picked;
	const bool bFound = UHB_BuildModeSubsystem::FindClosestPlacedObjectInLayout(
		Layout, FVector(120.f, 10.f, 1.0e6f), /*MaxDistanceXY*/ 0.f, Picked);
	TestTrue(TEXT("Closest selection should succeed"), bFound);
	TestTrue(TEXT("Closest selection should pick the near object (XY only)"), Picked.Value == NearRecord.ObjectId.Value);

	// MaxDistanceXY <= 0 时即使距离很远也会回退到最近的那个。
	const bool bFoundFarFallback = UHB_BuildModeSubsystem::FindClosestPlacedObjectInLayout(
		Layout, FVector(5000.f, 5000.f, 0.f), /*MaxDistanceXY*/ 0.f, Picked);
	TestTrue(TEXT("With MaxDistanceXY=0 the query always returns nearest"), bFoundFarFallback);

	// 启用阈值后，距离全部超出阈值时应当拒绝选中。
	FPlacedObjectId NotPicked;
	const bool bRejected = UHB_BuildModeSubsystem::FindClosestPlacedObjectInLayout(
		Layout, FVector(5000.f, 5000.f, 0.f), /*MaxDistanceXY*/ 50.f, NotPicked);
	TestFalse(TEXT("Out-of-range queries should be rejected when MaxDistanceXY>0"), bRejected);
	TestFalse(TEXT("Rejected query should yield invalid object id"), NotPicked.IsValid());

	// 空布局应总是返回 false。
	FBuildLayoutState EmptyLayout;
	EmptyLayout.ParcelId = ParcelId;
	FPlacedObjectId Unused;
	TestFalse(TEXT("Empty layout should yield no closest object"),
		UHB_BuildModeSubsystem::FindClosestPlacedObjectInLayout(EmptyLayout, FVector::ZeroVector, 0.f, Unused));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemDemolishModeToggleTest,
	"HomelandBuilder.BuildMode.DemolishActionTogglesModeAndStopClearsIt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemDemolishModeToggleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	if (!TestNotNull(TEXT("LocalPlayer allocation"), LocalPlayer))
	{
		return false;
	}

	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	if (!TestNotNull(TEXT("Subsystem allocation"), Subsystem))
	{
		return false;
	}

	TestFalse(TEXT("Demolish mode starts inactive"), Subsystem->IsDemolishModeActive());

	Subsystem->StartBuildMode(nullptr);
	Subsystem->ToggleDemolishMode();
	TestTrue(TEXT("First toggle enables demolish mode"), Subsystem->IsDemolishModeActive());

	Subsystem->ToggleDemolishMode();
	TestFalse(TEXT("Second toggle disables demolish mode"), Subsystem->IsDemolishModeActive());

	Subsystem->ToggleDemolishMode();
	TestTrue(TEXT("Demolish mode can be enabled again"), Subsystem->IsDemolishModeActive());

	Subsystem->StopBuildMode();
	TestFalse(TEXT("StopBuildMode clears demolish mode"), Subsystem->IsDemolishModeActive());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildModeSubsystemDemolishCancelsPickupTest,
	"HomelandBuilder.BuildMode.SetDemolishModeCancelsPickupAndClearsActiveAsset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildModeSubsystemDemolishCancelsPickupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	if (!TestNotNull(TEXT("LocalPlayer allocation"), LocalPlayer)) return false;

	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	if (!TestNotNull(TEXT("Subsystem allocation"), Subsystem)) return false;

	UBuildingAssetDefinition* TableDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Table.DA_HB_Table"));
	if (!TestNotNull(TEXT("TableDef loaded"), TableDef)) return false;

	const FParcelId ParcelId(FGuid::NewGuid());
	const FPlacedObjectRecord TableRecord = MakeRecord(ParcelId, FVector(300.f, 400.f, 20.f), TableDef->GetPrimaryAssetId());

	Subsystem->PredictedLayoutState.ParcelId = ParcelId;
	Subsystem->PredictedLayoutState.AddPlacedObject(TableRecord);
	Subsystem->PredictedLayoutState.Revision = 7;
	Subsystem->bBuildSessionActive = true;
	Subsystem->EditHoveredObjectId = TableRecord.ObjectId;

	TestTrue(TEXT("Pickup succeeds before Demolish toggle"), Subsystem->TryPickupHoveredObject());
	TestTrue(TEXT("Pickup is active"), Subsystem->IsEditPickupActive());

	Subsystem->SetDemolishModeActive(true);
	TestTrue(TEXT("Demolish mode enabled"), Subsystem->IsDemolishModeActive());
	TestFalse(TEXT("Pickup cancelled on entering demolish mode"), Subsystem->IsEditPickupActive());
	TestNull(TEXT("ActiveAssetDefinition cleared on entering demolish mode"), Subsystem->GetActiveAssetDefinition());
	TestFalse(TEXT("bBuildModeActive cleared on entering demolish mode"), Subsystem->IsBuildModeActive());
	TestEqual(TEXT("Revision preserved when cancelling pickup into demolish mode"), Subsystem->PredictedLayoutState.Revision, 7);

	const FPlacedObjectRecord* Restored = Subsystem->PredictedLayoutState.Find(TableRecord.ObjectId);
	TestNotNull(TEXT("Picked-up object restored to layout on demolish toggle"), Restored);
	if (Restored)
	{
		TestEqual(TEXT("Restored object kept original location"), Restored->Transform.Location, TableRecord.Transform.Location);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildAuthorityServiceCascadeRemovalFallbackTest,
	"HomelandBuilder.Authority.CascadeRemovalClearsMultiTierChildrenAndSnapFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildAuthorityServiceCascadeRemovalFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World allocation"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AParcelRuntimeActor* ParcelActor = World->SpawnActor<AParcelRuntimeActor>(AParcelRuntimeActor::StaticClass(), FTransform::Identity, SpawnParams);
	if (!TestNotNull(TEXT("ParcelActor spawned"), ParcelActor))
	{
		World->DestroyWorld(false);
		return false;
	}

	const FParcelId ParcelId(FGuid::NewGuid());
	FParcelDefinition ParcelDef;
	ParcelDef.ParcelId = ParcelId;
	ParcelDef.OwnerId = NAME_None;
	ParcelDef.Boundary.bClosed = true;
	ParcelDef.Boundary.Points.Add(MakeDemolishTestBoundaryPoint(-1000.0, -1000.0));
	ParcelDef.Boundary.Points.Add(MakeDemolishTestBoundaryPoint(1000.0, -1000.0));
	ParcelDef.Boundary.Points.Add(MakeDemolishTestBoundaryPoint(1000.0, 1000.0));
	ParcelDef.Boundary.Points.Add(MakeDemolishTestBoundaryPoint(-1000.0, 1000.0));
	ParcelActor->SetParcelDefinition(ParcelDef);

	FParcelRuntimeState RuntimeState;
	RuntimeState.ParcelId = ParcelId;
	RuntimeState.bEditable = true;
	ParcelActor->SetRuntimeState(RuntimeState);

	UHB_ParcelRegistry* ParcelRegistry = UHB_ParcelRegistry::Get(World);
	UHB_BuildAuthorityService* AuthorityService = World->GetSubsystem<UHB_BuildAuthorityService>();
	UHB_SnapRegistry* SnapRegistry = World->GetSubsystem<UHB_SnapRegistry>();
	UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent();
	if (!TestNotNull(TEXT("ParcelRegistry"), ParcelRegistry) ||
		!TestNotNull(TEXT("AuthorityService"), AuthorityService) ||
		!TestNotNull(TEXT("SnapRegistry"), SnapRegistry) ||
		!TestNotNull(TEXT("RepComp"), RepComp))
	{
		World->DestroyWorld(false);
		return false;
	}

	ParcelRegistry->RegisterParcel(ParcelActor);

	const FPrimaryAssetId TableAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_HB_Table")));
	const FPrimaryAssetId PlanterAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_HB_Planter")));
	const FPrimaryAssetId PlantAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_HB_Plant")));

	const FPlacedObjectRecord TableRecord = MakeRecord(ParcelId, FVector(0.f, 0.f, 0.f), TableAssetId);

	FPlacedObjectRecord PlanterRecord = MakeRecord(ParcelId, FVector(0.f, 0.f, 50.f), PlanterAssetId);
	PlanterRecord.AttachedSocketHandle.ProviderId = TableRecord.ObjectId.Value;
	PlanterRecord.AttachedSocketHandle.SocketIndex = 0;

	FPlacedObjectRecord PlantRecord = MakeRecord(ParcelId, FVector(0.f, 0.f, 90.f), PlantAssetId);
	PlantRecord.AttachedSocketHandle.ProviderId = PlanterRecord.ObjectId.Value;
	PlantRecord.AttachedSocketHandle.SocketIndex = 0;

	const FPlacedObjectRecord UnrelatedRecord = MakeRecord(ParcelId, FVector(400.f, 400.f, 0.f), TableAssetId);

	TestTrue(TEXT("ServerAddItem Table"), RepComp->ServerAddItem(TableRecord));
	TestTrue(TEXT("ServerAddItem Planter"), RepComp->ServerAddItem(PlanterRecord));
	TestTrue(TEXT("ServerAddItem Plant"), RepComp->ServerAddItem(PlantRecord));
	TestTrue(TEXT("ServerAddItem Unrelated"), RepComp->ServerAddItem(UnrelatedRecord));
	TestEqual(TEXT("Initial item count is 4"), RepComp->GetItemCount(), 4);

	FHB_SnapSocket TableSocket;
	TableSocket.SocketId = FName(TEXT("TopCenter"));
	TableSocket.LocalOffset = FVector(0.f, 0.f, 50.f);
	TableSocket.SurfaceNormal = EHB_AttachDirection::Up;
	TableSocket.CategoryTag = HB_Tags::Surface::Table;
	SnapRegistry->RegisterProvider(TableRecord.ObjectId.Value, FTransform::Identity, { TableSocket });

	FHB_SnapSocket PlanterSocket;
	PlanterSocket.SocketId = FName(TEXT("SoilSlot"));
	PlanterSocket.LocalOffset = FVector(0.f, 0.f, 40.f);
	PlanterSocket.SurfaceNormal = EHB_AttachDirection::Up;
	PlanterSocket.CategoryTag = HB_Tags::Surface::Soil;
	SnapRegistry->RegisterProvider(PlanterRecord.ObjectId.Value, FTransform(FVector(0.f, 0.f, 50.f)), { PlanterSocket });

	FHB_SnapSocketHandle TableSocketHandle;
	TableSocketHandle.ProviderId = TableRecord.ObjectId.Value;
	TableSocketHandle.SocketIndex = 0;
	TestTrue(TEXT("SnapRegistry OccupySocket Planter->Table"), SnapRegistry->OccupySocket(TableSocketHandle, PlanterRecord.ObjectId));

	TArray<FPlacedObjectId> CommittedRemovedAttachments;
	AuthorityService->OnRemovalCommitted.AddLambda(
		[&CommittedRemovedAttachments](
			APlayerController* /*Instigator*/,
			const AParcelRuntimeActor* /*Parcel*/,
			const FPlacedObjectRecord& /*Removed*/,
			int32 /*ServerRev*/,
			const TArray<FPlacedObjectId>& InRemovedAttachments)
		{
			CommittedRemovedAttachments = InRemovedAttachments;
		});

	FBuildAuthorityRemovalRequest RemoveReq;
	RemoveReq.CommandId = FHB_BuildCommandId::NewCommandId();
	RemoveReq.ParcelId = ParcelId;
	RemoveReq.ObjectId = TableRecord.ObjectId;
	RemoveReq.AssetId = TableAssetId;
	RemoveReq.PreviousTransform = TableRecord.Transform;
	RemoveReq.PreviousVariantBits = TableRecord.VariantBits;
	RemoveReq.ClientRevision = RepComp->GetLayoutRevision();

	int32 OutServerRevision = 0;
	const FBuildResult RemoveRes = AuthorityService->TryApplyRemoval(RemoveReq, /*Instigator*/ nullptr, OutServerRevision);
	TestTrue(TEXT("TryApplyRemoval succeeds"), RemoveRes.bSuccess);
	TestFalse(TEXT("Table removed from RepComp"), RepComp->ContainsObject(TableRecord.ObjectId));
	TestFalse(TEXT("Tier-1 Planter cascade removed from RepComp"), RepComp->ContainsObject(PlanterRecord.ObjectId));
	TestFalse(TEXT("Tier-2 Plant cascade removed via RepComp fallback"), RepComp->ContainsObject(PlantRecord.ObjectId));
	TestTrue(TEXT("Unrelated object remains in RepComp"), RepComp->ContainsObject(UnrelatedRecord.ObjectId));
	TestEqual(TEXT("Only unrelated item remains"), RepComp->GetItemCount(), 1);
	TestEqual(TEXT("OnRemovalCommitted reports both tier-1 and tier-2 children"), CommittedRemovedAttachments.Num(), 2);
	TestTrue(TEXT("CommittedRemovedAttachments contains Planter"), CommittedRemovedAttachments.Contains(PlanterRecord.ObjectId));
	TestTrue(TEXT("CommittedRemovedAttachments contains Plant"), CommittedRemovedAttachments.Contains(PlantRecord.ObjectId));
	TestFalse(TEXT("Table provider unregistered from SnapRegistry"), SnapRegistry->IsProviderRegistered(TableRecord.ObjectId.Value));
	TestFalse(TEXT("Planter provider unregistered from SnapRegistry"), SnapRegistry->IsProviderRegistered(PlanterRecord.ObjectId.Value));

	World->DestroyWorld(false);
	return true;
}

#endif
