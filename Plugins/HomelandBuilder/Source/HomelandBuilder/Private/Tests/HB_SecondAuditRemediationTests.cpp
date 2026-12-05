// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/HB_AssetDefinitions.h"
#include "Types/HB_LayoutTypes.h"
#include "Types/HB_Tags.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Actors/HBF_AdvanceDayConsole.h"
#include "Data/HBF_FarmingRegistry.h"
#include "Settings/HBF_FarmingSettings.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Actors/HBF_PlantActor.h"
#include "Components/StaticMeshComponent.h"
#include "Actors/HB_PlacedBuildingElements.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Actors/HBF_SoilActor.h"
#include "Settings/HB_BuildModeSettings.h"
#include "Subsystems/HB_BuildAuthorityService.h"
#include "Subsystems/HB_BuildModeSubsystem.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Components/HB_BuildRequestComponent.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Types/HB_SnapTypes.h"
#include "Modules/HB_Rule_RequireSnap.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Actors/HB_PickupActor.h"
#include "Components/HB_SnapSocketMarkerComponent.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Actors/HB_PlacedActorBase.h"
#include "Components/HB_BuildReplicationComponent.h"

// =====================================================================================================
// 2.5: SharedMultiple 插槽不被误判为占用
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_SharedMultipleSnapCandidatesTest,
	"HomelandBuilder.Audit2.Snap.SharedMultipleCandidatesNotOccupied",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_SharedMultipleSnapCandidatesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	UHB_SnapRegistry* Registry = World ? World->GetSubsystem<UHB_SnapRegistry>() : nullptr;
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	const FGuid ProviderId = FGuid::NewGuid();
	FHB_SnapSocket SharedSocket;
	SharedSocket.SocketId = FName(TEXT("Floor_Center"));
	SharedSocket.LocalOffset = FVector(0.f, 0.f, 20.f);
	SharedSocket.CategoryTag = HB_Tags::Surface::Floor;
	SharedSocket.OccupancyPolicy = EHB_SnapOccupancyPolicy::SharedMultiple;

	Registry->RegisterProvider(ProviderId, FTransform::Identity, { SharedSocket });

	const FPlacedObjectId Attacher1(FGuid::NewGuid());
	const FPlacedObjectId Attacher2(FGuid::NewGuid());

	const bool bOcc1 = Registry->OccupySocket(FHB_SnapSocketHandle(ProviderId, 0), Attacher1);
	TestTrue(TEXT("First occupy succeeds"), bOcc1);

	FHB_SnapQuery Query;
	Query.QueryLocation = FVector::ZeroVector;
	Query.RequiredCategoryTag = HB_Tags::Surface::Floor;
	Query.RequiredDirection = EHB_AttachDirection::Down;
	Query.bRequireFree = true;

	TArray<FHB_SnapCandidate> Candidates;
	Registry->QuerySnapCandidates(Query, Candidates);

	TestEqual(TEXT("SharedMultiple socket returns candidate despite existing occupant"), Candidates.Num(), 1);
	if (Candidates.Num() > 0)
	{
		TestFalse(TEXT("SharedMultiple candidate bIsOccupied must be false"), Candidates[0].bIsOccupied);
		TestTrue(TEXT("SharedMultiple candidate bIsValid must be true"), Candidates[0].bIsValid);
	}

	const FGuid SingleProvId = FGuid::NewGuid();
	FHB_SnapSocket ExclusiveSocket;
	ExclusiveSocket.SocketId = FName(TEXT("Ceiling_Lamp"));
	ExclusiveSocket.CategoryTag = HB_Tags::Surface::Ceiling;
	ExclusiveSocket.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
	Registry->RegisterProvider(SingleProvId, FTransform::Identity, { ExclusiveSocket });
	Registry->OccupySocket(FHB_SnapSocketHandle(SingleProvId, 0), Attacher1);

	FHB_SnapQuery ExclusiveQuery;
	ExclusiveQuery.QueryLocation = FVector::ZeroVector;
	ExclusiveQuery.RequiredCategoryTag = HB_Tags::Surface::Ceiling;
	ExclusiveQuery.RequiredDirection = EHB_AttachDirection::Down;
	ExclusiveQuery.bRequireFree = true;

	TArray<FHB_SnapCandidate> ExCandidates;
	Registry->QuerySnapCandidates(ExclusiveQuery, ExCandidates);
	const FHB_SnapCandidate* FoundEx = ExCandidates.FindByPredicate([&](const FHB_SnapCandidate& C)
	{
		return C.Handle.ProviderId == SingleProvId;
	});
	TestNotNull(TEXT("SingleExclusive occupied socket candidate exists"), FoundEx);
	if (FoundEx)
	{
		TestTrue(TEXT("SingleExclusive candidate bIsOccupied is true"), FoundEx->bIsOccupied);
		TestFalse(TEXT("SingleExclusive candidate bIsValid is false when bRequireFree"), FoundEx->bIsValid);
	}

	World->DestroyWorld(false);
	return true;
}

// =====================================================================================================
// 2.1: 客户端 Move 插槽占用更新与回滚
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_MoveSocketOccupancyAndRollbackTest,
	"HomelandBuilder.Audit2.Snap.MoveSocketOccupancyAndRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_MoveSocketOccupancyAndRollbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	if (!TestNotNull(TEXT("LocalPlayer"), LocalPlayer))
	{
		World->DestroyWorld(false);
		return false;
	}

	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("SnapReg"), SnapReg))
	{
		World->DestroyWorld(false);
		return false;
	}

	const FGuid ProvA = FGuid::NewGuid();
	const FGuid ProvB = FGuid::NewGuid();
	const FPlacedObjectId MovedItem(FGuid::NewGuid());

	FHB_SnapSocket SockA;
	SockA.SocketId = FName(TEXT("SlotA"));
	SockA.LocalOffset = FVector::ZeroVector;
	SockA.CategoryTag = HB_Tags::Surface::Floor;
	SockA.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;

	FHB_SnapSocket SockB;
	SockB.SocketId = FName(TEXT("SlotB"));
	SockB.LocalOffset = FVector::ZeroVector;
	SockB.CategoryTag = HB_Tags::Surface::Floor;
	SockB.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;

	const FTransform TransA(FVector(0.f, 0.f, 0.f));
	const FTransform TransB(FVector(500.f, 0.f, 0.f));

	SnapReg->RegisterProvider(ProvA, TransA, { SockA });
	SnapReg->RegisterProvider(ProvB, TransB, { SockB });

	SnapReg->OccupySocket(FHB_SnapSocketHandle(ProvA, 0), MovedItem);
	TestTrue(TEXT("Provider A initially occupied"), SnapReg->IsSocketOccupied(FHB_SnapSocketHandle(ProvA, 0)));
	TestFalse(TEXT("Provider B initially free"), SnapReg->IsSocketOccupied(FHB_SnapSocketHandle(ProvB, 0)));

	UBuildingAssetDefinition* AssetDef = NewObject<UBuildingAssetDefinition>();
	UHB_Rule_RequireSnap* SnapRule = NewObject<UHB_Rule_RequireSnap>();
	SnapRule->RequiredSocketCategoryTag = HB_Tags::Surface::Floor;
	SnapRule->AttachDirection = EHB_AttachDirection::Down;
	SnapRule->SearchDistance = 100.f;
	AssetDef->PlacementRules.Add(SnapRule);
	Subsystem->ActiveAssetDefinition = AssetDef;

	const FPrimaryAssetId AssetId = AssetDef->GetPrimaryAssetId();

	// Perform move: TransA -> TransB
	Subsystem->UpdateSnapAttachmentForMovedObject(SnapReg, MovedItem, AssetId, TransB);

	TestFalse(TEXT("Provider A released after move"), SnapReg->IsSocketOccupied(FHB_SnapSocketHandle(ProvA, 0)));
	TestTrue(TEXT("Provider B occupied after move"), SnapReg->IsSocketOccupied(FHB_SnapSocketHandle(ProvB, 0)));
	TArray<FPlacedObjectId> BAttachments;
	SnapReg->GetAttachmentsOfProvider(ProvB, BAttachments);
	TestTrue(TEXT("Provider B attachment matches MovedItem"), BAttachments.Contains(MovedItem));

	// Perform rollback: TransB -> TransA
	Subsystem->UpdateSnapAttachmentForMovedObject(SnapReg, MovedItem, AssetId, TransA);

	TestTrue(TEXT("Provider A re-occupied after rollback"), SnapReg->IsSocketOccupied(FHB_SnapSocketHandle(ProvA, 0)));
	TestFalse(TEXT("Provider B released after rollback"), SnapReg->IsSocketOccupied(FHB_SnapSocketHandle(ProvB, 0)));
	TArray<FPlacedObjectId> AAttachments;
	SnapReg->GetAttachmentsOfProvider(ProvA, AAttachments);
	TestTrue(TEXT("Provider A attachment restored to MovedItem"), AAttachments.Contains(MovedItem));

	World->DestroyWorld(false);
	return true;
}

// =====================================================================================================
// 2.2(2): 高亮与预览 VisualTransform 正确结合 RootMesh 相对偏移
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_VisualTransformMatchesRootMeshTest,
	"HomelandBuilder.Audit2.BuildMode.VisualTransformMatchesRootMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_VisualTransformMatchesRootMeshTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	if (!TestNotNull(TEXT("LocalPlayer"), LocalPlayer)) return false;
	UHB_BuildModeSubsystem* Subsystem = NewObject<UHB_BuildModeSubsystem>(LocalPlayer);
	if (!TestNotNull(TEXT("Subsystem"), Subsystem)) return false;

	UBuildingAssetDefinition* AssetDef = NewObject<UBuildingAssetDefinition>();
	AssetDef->RenderMode = EHB_RenderMode::Actor;
	AssetDef->ActorClass = AHBF_SoilActor::StaticClass();
	Subsystem->ActiveAssetDefinition = AssetDef;

	FPlacedObjectRecord Record;
	Record.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Record.Transform.Location = FVector(100.f, 200.f, 50.f);
	Record.Transform.Scale3D = FVector::OneVector;
	Record.AssetId = AssetDef->GetPrimaryAssetId();

	const FTransform VisualTransform = Subsystem->GetPlacedObjectVisualTransform(Record);

	TestEqual(TEXT("VisualTransform X matches base"), VisualTransform.GetLocation().X, 100.0);
	TestEqual(TEXT("VisualTransform Y matches base"), VisualTransform.GetLocation().Y, 200.0);
	TestEqual(TEXT("VisualTransform Z incorporates root mesh offset (50 + 10 = 60)"), VisualTransform.GetLocation().Z, 60.0);

	return true;
}

// =====================================================================================================
// 2.2(1): 拆除与拾起空地悬停兜底距离与配置
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_DemolishAndEditHoverDistanceClampTest,
	"HomelandBuilder.Audit2.BuildMode.DemolishAndEditHoverDistanceClamp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_DemolishAndEditHoverDistanceClampTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const UHB_BuildModeSettings* Settings = GetDefault<UHB_BuildModeSettings>();
	if (Settings)
	{
		TestTrue(TEXT("DemolishMaxDistance default is bounded > 0cm"), Settings->DemolishMaxDistance > 0.f);
		TestTrue(TEXT("EditHoverMaxDistance default is bounded > 0cm"), Settings->EditHoverMaxDistance > 0.f);
	}

	FBuildLayoutState Layout;
	FPlacedObjectRecord PlacedObj;
	PlacedObj.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	PlacedObj.Transform.Location = FVector(1000.f, 1000.f, 0.f);
	Layout.PlacedObjects.Add(PlacedObj);

	FPlacedObjectId ResultGuid;
	const bool bFoundFar = UHB_BuildModeSubsystem::FindClosestPlacedObjectInLayout(
		Layout, FVector(0.f, 0.f, 0.f), 50.f, ResultGuid);
	TestFalse(TEXT("Query at origin with 50cm limit rejects far object"), bFoundFar);

	const bool bFoundClose = UHB_BuildModeSubsystem::FindClosestPlacedObjectInLayout(
		Layout, FVector(1020.f, 1000.f, 0.f), 50.f, ResultGuid);
	TestTrue(TEXT("Query close to object within 50cm limit finds object"), bFoundClose);
	TestTrue(TEXT("Found object matches PlacedObj"), ResultGuid == PlacedObj.ObjectId);

	return true;
}

// =====================================================================================================
// 2.3: 推进天数 Clamp 与控制台距离反作弊校验
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_AdvanceDayClampAndDistanceTest,
	"HomelandBuilder.Audit2.Farming.AdvanceDayClampAndDistance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_AdvanceDayClampAndDistanceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!TestNotNull(TEXT("FarmSub"), FarmSub))
	{
		World->DestroyWorld(false);
		return false;
	}

	FActorSpawnParameters SpawnParams;
	AHBF_AdvanceDayConsole* Console = World->SpawnActor<AHBF_AdvanceDayConsole>(FVector(1000.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Console spawned"), Console);

	APawn* FarPawn = World->SpawnActor<APawn>(APawn::StaticClass(), FVector(0.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	if (FarPawn)
	{
		USceneComponent* PawnRoot = NewObject<USceneComponent>(FarPawn, TEXT("PawnRoot"));
		FarPawn->SetRootComponent(PawnRoot);
		PawnRoot->RegisterComponent();
		PawnRoot->SetWorldLocation(FVector(0.f, 0.f, 0.f));
	}

	APlayerController* PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FVector(0.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	if (PC && FarPawn) PC->Possess(FarPawn);

	UHB_BuildRequestComponent* ReqComp = UHB_BuildRequestComponent::GetOrCreate(PC);
	TestNotNull(TEXT("ReqComp"), ReqComp);

	const int32 InitialVersion = FarmSub->GetLastProcessedTimeVersion().DayIndex;

	// Test 1: Pawn > 500cm away -> Server_RequestAdvanceDay rejected
	AddExpectedError(TEXT("Server_RequestAdvanceDay rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	ReqComp->Server_RequestAdvanceDay_Implementation(1);
	TestEqual(TEXT("Day not advanced when caller pawn > 500cm away"), FarmSub->GetLastProcessedTimeVersion().DayIndex, InitialVersion);

	// Move pawn to (1050, 0, 0) (within 50cm of console)
	if (FarPawn) FarPawn->SetActorLocation(FVector(1050.f, 0.f, 0.f));

	// Test 2: Wire-level _Validate bounds check ([1, 30])
	TestFalse(TEXT("_Validate rejects 0 days"), ReqComp->Server_RequestAdvanceDay_Validate(0));
	TestFalse(TEXT("_Validate rejects negative days"), ReqComp->Server_RequestAdvanceDay_Validate(-10));
	TestFalse(TEXT("_Validate rejects days > 30"), ReqComp->Server_RequestAdvanceDay_Validate(100));
	TestTrue(TEXT("_Validate accepts valid range [1, 30]"),
		ReqComp->Server_RequestAdvanceDay_Validate(1) && ReqComp->Server_RequestAdvanceDay_Validate(30));

	// Test 3: In-range request advances by console's authoritative DaysToAdvancePerInteract, ignoring client-supplied Days
	const int32 ConsoleDays = Console ? Console->GetDaysToAdvancePerInteract() : 1;
	ReqComp->Server_RequestAdvanceDay_Implementation(100);
	TestEqual(TEXT("In-range request uses console authoritative days instead of client Days"),
		FarmSub->GetLastProcessedTimeVersion().DayIndex, InitialVersion + ConsoleDays);

	// Test 4: Immediate repeat call at the same server timestamp is blocked by dedicated cooldown
	AddExpectedError(TEXT("Server_RequestAdvanceDay rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	ReqComp->Server_RequestAdvanceDay_Implementation(1);
	TestEqual(TEXT("Immediate repeat blocked by AdvanceDay cooldown"),
		FarmSub->GetLastProcessedTimeVersion().DayIndex, InitialVersion + ConsoleDays);

	// Test 5: After cooldown clears, subsequent in-range advance succeeds
	ReqComp->bHasAdvancedDay = false;
	ReqComp->Server_RequestAdvanceDay_Implementation(1);
	TestEqual(TEXT("Advance succeeds after cooldown clears"),
		FarmSub->GetLastProcessedTimeVersion().DayIndex, InitialVersion + ConsoleDays * 2);

	World->DestroyWorld(false);
	return true;
}

// =====================================================================================================
// 2.4(1): 重复施肥判定拦截
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_FertilizerDuplicateSuppressionTest,
	"HomelandBuilder.Audit2.Farming.FertilizerDuplicateSuppression",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_FertilizerDuplicateSuppressionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	TSharedPtr<IHB_InventoryAdapter> SavedAdapter = FHB_BridgeRegistry::GetInventoryAdapter();
	FHB_BridgeRegistry::UnregisterInventoryAdapter();

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	UHBF_FarmingSubsystem* FarmSub = World ? World->GetSubsystem<UHBF_FarmingSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("FarmSub"), FarmSub))
	{
		if (SavedAdapter.IsValid()) FHB_BridgeRegistry::RegisterInventoryAdapter(SavedAdapter);
		if (World) World->DestroyWorld(false);
		return false;
	}

	UHBF_FarmingRegistry* Registry = NewObject<UHBF_FarmingRegistry>(World);
	FHBF_FertilizerEffect FertEffect;
	FertEffect.BonusGrowthDaysPerDay = 1;
	Registry->FertilizerEffects.Add(HB_Tags::Surface::Soil, FertEffect);
	FarmSub->SetFarmingRegistry(Registry);

	APlayerController* PC = World->SpawnActor<APlayerController>();

	const FGuid SoilId = FGuid::NewGuid();
	FHBF_SoilData SoilData;
	SoilData.bIsWatered = true;
	SoilData.ActiveFertilizerTag = HB_Tags::Surface::Soil;
	SoilData.FertilizerDaysRemaining = 3;
	FarmSub->SetSoilData(SoilId, SoilData);

	FPlacedObjectId OutTargetPlantId;
	UHBF_PlantAssetDefinition* OutPlantDef = nullptr;
	FHB_SnapSocketHandle OutFreeSocket;
	FTransform OutTransform;
	FGameplayTag OutFertTag;
	int32 OutFertDuration = 0;
	FText OutDisplayText;

	const EHBF_SoilInteractionAction Action = UHBF_FarmingSubsystem::DetermineSoilInteraction(
		World, SoilId, HB_Tags::Surface::Soil, PC,
		OutTargetPlantId, OutPlantDef, OutFreeSocket, OutTransform,
		OutFertTag, OutFertDuration, OutDisplayText);

	TestEqual(TEXT("Duplicate fertilization suppressed when duration remaining >= item duration"),
		Action, EHBF_SoilInteractionAction::None);

	SoilData.FertilizerDaysRemaining = 1;
	FarmSub->SetSoilData(SoilId, SoilData);

	const EHBF_SoilInteractionAction ActionCanReapply = UHBF_FarmingSubsystem::DetermineSoilInteraction(
		World, SoilId, HB_Tags::Surface::Soil, PC,
		OutTargetPlantId, OutPlantDef, OutFreeSocket, OutTransform,
		OutFertTag, OutFertDuration, OutDisplayText);

	TestEqual(TEXT("Fertilization allowed when remaining days < item duration"),
		ActionCanReapply, EHBF_SoilInteractionAction::Fertilize);

	if (SavedAdapter.IsValid())
	{
		FHB_BridgeRegistry::RegisterInventoryAdapter(SavedAdapter);
	}
	World->DestroyWorld(false);
	return true;
}

// =====================================================================================================
// 2.4(2): 水壶 Tag 组件覆盖与 SoilData 缓存
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_WateringCanTagOverrideTest,
	"HomelandBuilder.Audit2.Farming.WateringCanTagOverride",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_WateringCanTagOverrideTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	UHBF_FarmingSubsystem* FarmSub = World ? World->GetSubsystem<UHBF_FarmingSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("FarmSub"), FarmSub))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	const FGuid SoilId = FGuid::NewGuid();
	FHBF_SoilData SoilData;
	SoilData.bIsWatered = false;
	FarmSub->SetSoilData(SoilId, SoilData);

	FPlacedObjectId OutTargetPlantId;
	UHBF_PlantAssetDefinition* OutPlantDef = nullptr;
	FHB_SnapSocketHandle OutFreeSocket;
	FTransform OutTransform;
	FGameplayTag OutFertTag;
	int32 OutFertDuration = 0;
	FText OutDisplayText;

	// 1. Override tag passed directly
	const FGameplayTag OverrideTag = HB_Tags::Socket::Utility;
	const EHBF_SoilInteractionAction ActionOverride = UHBF_FarmingSubsystem::DetermineSoilInteraction(
		World, SoilId, OverrideTag, nullptr,
		OutTargetPlantId, OutPlantDef, OutFreeSocket, OutTransform,
		OutFertTag, OutFertDuration, OutDisplayText,
		OverrideTag);

	TestEqual(TEXT("Watering can override tag returns Water action"), ActionOverride, EHBF_SoilInteractionAction::Water);

	// 2. SoilData.WateringCanTag used when no override passed
	SoilData.WateringCanTag = HB_Tags::Socket::Floor;
	FarmSub->SetSoilData(SoilId, SoilData);

	const EHBF_SoilInteractionAction ActionSoilTag = UHBF_FarmingSubsystem::DetermineSoilInteraction(
		World, SoilId, HB_Tags::Socket::Floor, nullptr,
		OutTargetPlantId, OutPlantDef, OutFreeSocket, OutTransform,
		OutFertTag, OutFertDuration, OutDisplayText);

	TestEqual(TEXT("SoilData.WateringCanTag returns Water action"), ActionSoilTag, EHBF_SoilInteractionAction::Water);

	World->DestroyWorld(false);
	return true;
}

// =====================================================================================================
// 2.4(3): FindMatchingVariant OOP 多态变体检索
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_FindMatchingVariantOOPTest,
	"HomelandBuilder.Audit2.Asset.FindMatchingVariantOOP",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_FindMatchingVariantOOPTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UBuildingAssetDefinition* BuildingDef = NewObject<UBuildingAssetDefinition>();
	FBuildVariantDefinition VarA;
	VarA.VariantId = FName(TEXT("Red"));
	VarA.VariantBits = 0x01;
	FBuildVariantDefinition VarB;
	VarB.VariantId = FName(TEXT("Blue"));
	VarB.VariantBits = 0x02;
	BuildingDef->Variants.Add(VarA);
	BuildingDef->Variants.Add(VarB);

	const FBuildVariantDefinition* FoundA = BuildingDef->FindMatchingVariant(0x01);
	TestNotNull(TEXT("Base def finds VarA exact match"), FoundA);
	if (FoundA) TestEqual(TEXT("VarA ID matches"), FoundA->VariantId, FName(TEXT("Red")));

	const FBuildVariantDefinition* FoundMissing = BuildingDef->FindMatchingVariant(0x04);
	TestNull(TEXT("Base def returns null for missing variant bits"), FoundMissing);

	UHBF_PlantAssetDefinition* PlantDef = NewObject<UHBF_PlantAssetDefinition>();
	PlantDef->DeadVariantBits = 4;

	FBuildVariantDefinition Stage1;
	Stage1.VariantId = FName(TEXT("Stage1"));
	Stage1.VariantBits = 0x01;

	FBuildVariantDefinition Stage2;
	Stage2.VariantId = FName(TEXT("Stage2"));
	Stage2.VariantBits = 0x02;

	FBuildVariantDefinition DeadVar;
	DeadVar.VariantId = FName(TEXT("Dead"));
	DeadVar.VariantBits = 4;

	PlantDef->Variants.Add(Stage1);
	PlantDef->Variants.Add(Stage2);
	PlantDef->Variants.Add(DeadVar);

	// Dead flag set (packed with Dead flag)
	const int32 DeadBits = HBF_CropVariantFlags::Pack(2, false, /*bDead=*/true);
	const FBuildVariantDefinition* DeadResult = PlantDef->FindMatchingVariant(DeadBits);
	TestNotNull(TEXT("Dead variant found when dead bit is set"), DeadResult);
	if (DeadResult) TestEqual(TEXT("Dead variant ID matches"), DeadResult->VariantId, FName(TEXT("Dead")));

	// Stage bit match
	const FBuildVariantDefinition* Stage2Result = PlantDef->FindMatchingVariant(0x02);
	TestNotNull(TEXT("Stage2 variant found"), Stage2Result);
	if (Stage2Result) TestEqual(TEXT("Stage2 ID matches"), Stage2Result->VariantId, FName(TEXT("Stage2")));

	// 0 bits falls back to first variant
	const FBuildVariantDefinition* FallbackResult = PlantDef->FindMatchingVariant(0x00);
	TestNotNull(TEXT("0 bits falls back to first variant"), FallbackResult);
	if (FallbackResult) TestEqual(TEXT("Fallback ID matches Stage1"), FallbackResult->VariantId, FName(TEXT("Stage1")));

	return true;
}

// =====================================================================================================
// 2.6: FindPlantDefinitionByClass 动态反查作物定义
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_DynamicCropClassResolutionTest,
	"HomelandBuilder.Audit2.Asset.DynamicCropClassResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_DynamicCropClassResolutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	UHBF_FarmingSubsystem* FarmSub = World ? World->GetSubsystem<UHBF_FarmingSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("FarmSub"), FarmSub))
	{
		if (World) World->DestroyWorld(false);
		return false;
	}

	UHBF_PlantAssetDefinition* TempDef = NewObject<UHBF_PlantAssetDefinition>(World, TEXT("DA_TempPlantForClassLookup"));
	TempDef->ActorClass = AHBF_PlantActor::StaticClass();
	FarmSub->RegisterPlantDefinition(TempDef);

	UHBF_PlantAssetDefinition* Resolved = FarmSub->FindPlantDefinitionByClass(AHBF_PlantActor::StaticClass());
	TestNotNull(TEXT("Resolved registered plant definition by actor class"), Resolved);
	if (Resolved)
	{
		TestEqual(TEXT("Resolved actor class matches queried class"), Resolved->ActorClass.Get(), AHBF_PlantActor::StaticClass());
	}

	UHBF_PlantAssetDefinition* Unregistered = FarmSub->FindPlantDefinitionByClass(AActor::StaticClass());
	TestNull(TEXT("Unregistered actor class returns nullptr"), Unregistered);

	World->DestroyWorld(false);
	return true;
}

// =====================================================================================================
// 2.6: PlacedElements Lazy Mesh Initialization on OnConstruction
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_PlacedElementsLazyMeshOnConstructionTest,
	"HomelandBuilder.Audit2.Asset.PlacedElementsLazyMeshOnConstruction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_PlacedElementsLazyMeshOnConstructionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 1. PlacedFloor lazy mesh in OnConstruction
	AHB_PlacedFloor* Floor = World->SpawnActor<AHB_PlacedFloor>(AHB_PlacedFloor::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("Floor spawned"), Floor);
	if (Floor && Floor->GetRootMeshComponent())
	{
		TestTrue(TEXT("Floor RootMesh initialized in OnConstruction"), Floor->GetRootMeshComponent()->GetStaticMesh() != nullptr);
	}

	// 2. PlacedWall lazy mesh in OnConstruction
	AHB_PlacedWall* Wall = World->SpawnActor<AHB_PlacedWall>(AHB_PlacedWall::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("Wall spawned"), Wall);
	if (Wall && Wall->GetRootMeshComponent())
	{
		TestTrue(TEXT("Wall RootMesh initialized in OnConstruction"), Wall->GetRootMeshComponent()->GetStaticMesh() != nullptr);
	}

	// 3. PlacedCeiling lazy mesh in OnConstruction
	AHB_PlacedCeiling* Ceiling = World->SpawnActor<AHB_PlacedCeiling>(AHB_PlacedCeiling::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("Ceiling spawned"), Ceiling);
	if (Ceiling && Ceiling->GetRootMeshComponent())
	{
		TestTrue(TEXT("Ceiling RootMesh initialized in OnConstruction"), Ceiling->GetRootMeshComponent()->GetStaticMesh() != nullptr);
	}

	// 4. PlacedCeilingDecor lazy mesh in OnConstruction
	AHB_PlacedCeilingDecor* Decor = World->SpawnActor<AHB_PlacedCeilingDecor>(AHB_PlacedCeilingDecor::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("CeilingDecor spawned"), Decor);
	if (Decor && Decor->GetRootMeshComponent())
	{
		TestTrue(TEXT("CeilingDecor RootMesh initialized in OnConstruction"), Decor->GetRootMeshComponent()->GetStaticMesh() != nullptr);
	}

	// 5. HBF_SoilActor lazy mesh in OnConstruction
	AHBF_SoilActor* Soil = World->SpawnActor<AHBF_SoilActor>(AHBF_SoilActor::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("Soil spawned"), Soil);
	if (Soil && Soil->GetRootMeshComponent())
	{
		TestTrue(TEXT("Soil RootMesh initialized in OnConstruction"), Soil->GetRootMeshComponent()->GetStaticMesh() != nullptr);
	}

	// 6. HBF_PlantActor lazy mesh in OnConstruction
	AHBF_PlantActor* Plant = World->SpawnActor<AHBF_PlantActor>(AHBF_PlantActor::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("Plant spawned"), Plant);
	if (Plant && Plant->GetRootMeshComponent())
	{
		TestTrue(TEXT("Plant RootMesh initialized in OnConstruction"), Plant->GetRootMeshComponent()->GetStaticMesh() != nullptr);
	}

	World->DestroyWorld(false);
	return true;
}

// =====================================================================================================
// AHB_PickupActor 网络复制、交互提示与服务端权威距离测试
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_PickupActorReplicationAndDistanceTest,
	"HomelandBuilder.Audit2.Pickup.ReplicationAndAuthorityDistance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_PickupActorReplicationAndDistanceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AHB_PickupActor* Pickup = World->SpawnActor<AHB_PickupActor>(AHB_PickupActor::StaticClass(), FTransform(FVector(100.f, 0.f, 50.f)), SpawnParams);
	if (!TestNotNull(TEXT("Pickup spawned"), Pickup))
	{
		World->DestroyWorld(false);
		return false;
	}

	// 1. 网络复制属性与移动复制验证
	TestTrue(TEXT("Pickup actor bReplicates must be true"), Pickup->GetIsReplicated());
	TestTrue(TEXT("Pickup actor replicates movement"), Pickup->IsReplicatingMovement());

	Pickup->ItemDisplayName = FText::FromString(TEXT("优质西红柿"));
	Pickup->ItemTag = FGameplayTag::RequestGameplayTag(FName("GameItems.Crop.Tomato"), false);
	Pickup->Quantity = 3;
	Pickup->bIsSeed = false;

	// 2. 交互提示文案正确性
	APlayerController* PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass());
	TestNotNull(TEXT("PlayerController"), PC);

	FText OutPrompt;
	TestTrue(TEXT("CanInteractWithTarget returns true"), Pickup->CanInteractWithTarget(PC, FGameplayTag::EmptyTag, OutPrompt));
	TestTrue(TEXT("Prompt contains ItemDisplayName"), OutPrompt.ToString().Contains(TEXT("优质西红柿")));

	// 种子类物品交互文案测试
	Pickup->bIsSeed = true;
	Pickup->ItemDisplayName = FText::FromString(TEXT("小麦种子"));
	Pickup->CanInteractWithTarget(PC, FGameplayTag::EmptyTag, OutPrompt);
	TestTrue(TEXT("Seed prompt contains 拾取并装备"), OutPrompt.ToString().Contains(TEXT("拾取并装备")));

	// 3. 服务端权威距离校验（超出 500cm 应被拒绝，Actor 不销毁）
	APawn* FarPawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform(FVector(2000.f, 0.f, 0.f)), SpawnParams);
	PC->Possess(FarPawn);

	Pickup->ServerExecutePickup(PC);
	TestFalse(TEXT("Pickup not destroyed when pawn is too far (>500cm)"), Pickup->IsActorBeingDestroyed());

	// 4. 处于 500cm 范围内但背包发放失败时（如无背包或背包已满），物品不得被销毁（防吞物品安全机制）
	FarPawn->SetActorLocation(FVector(150.f, 0.f, 50.f));
	AddExpectedError(TEXT("GrantItem failed"), EAutomationExpectedErrorFlags::Contains, 1);
	Pickup->ServerExecutePickup(PC);
	TestFalse(TEXT("Pickup not destroyed when GrantItem fails"), Pickup->IsActorBeingDestroyed());

	// 5. 切换为有效发放的 Mock 适配器后，执行拾取并成功销毁
	TSharedPtr<IHB_InventoryAdapter> SavedAdapter = FHB_BridgeRegistry::GetInventoryAdapter();
	class FHB_TestPickupMockInventoryAdapter : public IHB_InventoryAdapter
	{
	public:
		virtual bool HasItem(APlayerController* InPC, const FGameplayTag& InItemTag, int32 InQuantity = 1) const override { return true; }
		virtual bool ConsumeItem(APlayerController* InPC, const FGameplayTag& InItemTag, int32 InQuantity = 1) override { return true; }
		virtual bool GrantItem(APlayerController* InPC, const FGameplayTag& InItemTag, int32 InQuantity = 1) override { return true; }
		virtual bool CanAddItems(APlayerController* InPC, const TMap<FGameplayTag, int32>& InItems) const override { return true; }
		virtual bool AddItems(APlayerController* InPC, const TMap<FGameplayTag, int32>& InItems) override { return true; }
		virtual bool CanAffordBuildingPlacement(APlayerController* InPC, const FPrimaryAssetId& InAssetId, const FGameplayTag& InItemTag) const override { return true; }
		virtual void OnBuildingPlacementCommitted(APlayerController* InPC, const FPrimaryAssetId& InAssetId, const FGameplayTag& InItemTag) override {}
		virtual void OnBuildingRemovalCommitted(APlayerController* InPC, const FPrimaryAssetId& InAssetId, const FGameplayTag& InItemTag) override {}
		virtual TArray<FHB_InventoryBackpackEntry> EnumerateOwnedBuildingAssets(APlayerController* InPC) const override { return {}; }
		virtual bool HasTemplateResources(APlayerController* InPC, const TArray<FHB_InventoryResourceRequirement>& InRequirements, int32 InMoney) const override { return true; }
		virtual bool ConsumeTemplateResources(APlayerController* InPC, const TArray<FHB_InventoryResourceRequirement>& InRequirements, int32 InMoney) override { return true; }
		virtual bool RefundTemplateResources(APlayerController* InPC, const TArray<FHB_InventoryResourceRequirement>& InRequirements, int32 InMoney, float InRefundRatio) override { return true; }
		virtual int32 GetPlayerMoney(APlayerController* InPC) const override { return 99999; }
		virtual bool CanAffordBuildingPlacementCount(APlayerController* InPC, const FPrimaryAssetId& InAssetId, const FGameplayTag& InItemTag, int32 InQuantity = 1) const override { return true; }
		virtual bool ResolveFertilizerItem(APlayerController* InPC, const FGameplayTag& InHeldItemTag, FGameplayTag& OutFertilizerTypeTag, int32& OutDurationDays) const override { return true; }
		virtual FDelegateHandle BindOnInventoryChanged(APlayerController* InPC, const FSimpleDelegate& InCallback) override { return {}; }
		virtual void UnbindOnInventoryChanged(APlayerController* InPC, FDelegateHandle InHandle) override {}
		virtual FDelegateHandle BindOnMoneyChanged(APlayerController* InPC, const FSimpleDelegate& InCallback) override { return {}; }
		virtual void UnbindOnMoneyChanged(APlayerController* InPC, FDelegateHandle InHandle) override {}
	};
	FHB_BridgeRegistry::RegisterInventoryAdapter(MakeShared<FHB_TestPickupMockInventoryAdapter>());

	Pickup->ServerExecutePickup(PC);
	TestTrue(TEXT("Pickup destroyed when pawn is within 500cm and GrantItem succeeds"), Pickup->IsActorBeingDestroyed());

	FHB_BridgeRegistry::RegisterInventoryAdapter(SavedAdapter);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_PickupPartialGrantTest,
	"HomelandBuilder.Audit2.Pickup.PartialPickupAndQuantityReduction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_PickupPartialGrantTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AHB_PickupActor* Pickup = World->SpawnActor<AHB_PickupActor>(AHB_PickupActor::StaticClass(), FTransform(FVector(100.f, 0.f, 50.f)), SpawnParams);
	if (!TestNotNull(TEXT("Pickup spawned"), Pickup))
	{
		World->DestroyWorld(false);
		return false;
	}

	Pickup->ItemDisplayName = FText::FromString(TEXT("优质土豆"));
	Pickup->ItemTag = FGameplayTag::RequestGameplayTag(FName("GameItems.Crop.Tomato"), false);
	Pickup->Quantity = 5;

	APlayerController* PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass());
	TestNotNull(TEXT("PlayerController"), PC);

	APawn* Pawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform(FVector(150.f, 0.f, 50.f)), SpawnParams);
	PC->Possess(Pawn);

	TSharedPtr<IHB_InventoryAdapter> SavedAdapter = FHB_BridgeRegistry::GetInventoryAdapter();

	class FHB_TestPartialMockInventoryAdapter : public IHB_InventoryAdapter
	{
	public:
		int32 MaxGrantAllowed = 2;

		virtual bool HasItem(APlayerController* InPC, const FGameplayTag& InItemTag, int32 InQuantity = 1) const override { return true; }
		virtual bool ConsumeItem(APlayerController* InPC, const FGameplayTag& InItemTag, int32 InQuantity = 1) override { return true; }
		virtual bool GrantItem(APlayerController* InPC, const FGameplayTag& InItemTag, int32 InQuantity = 1) override { return InQuantity <= MaxGrantAllowed; }
		virtual int32 GrantItemCount(APlayerController* InPC, const FGameplayTag& InItemTag, int32 InQuantity = 1) override { return FMath::Clamp(InQuantity, 0, MaxGrantAllowed); }
		virtual bool CanAddItems(APlayerController* InPC, const TMap<FGameplayTag, int32>& InItems) const override { return true; }
		virtual bool AddItems(APlayerController* InPC, const TMap<FGameplayTag, int32>& InItems) override { return true; }
		virtual bool CanAffordBuildingPlacement(APlayerController* InPC, const FPrimaryAssetId& InAssetId, const FGameplayTag& InItemTag) const override { return true; }
		virtual void OnBuildingPlacementCommitted(APlayerController* InPC, const FPrimaryAssetId& InAssetId, const FGameplayTag& InItemTag) override {}
		virtual void OnBuildingRemovalCommitted(APlayerController* InPC, const FPrimaryAssetId& InAssetId, const FGameplayTag& InItemTag) override {}
		virtual TArray<FHB_InventoryBackpackEntry> EnumerateOwnedBuildingAssets(APlayerController* InPC) const override { return {}; }
		virtual bool HasTemplateResources(APlayerController* InPC, const TArray<FHB_InventoryResourceRequirement>& InRequirements, int32 InMoney) const override { return true; }
		virtual bool ConsumeTemplateResources(APlayerController* InPC, const TArray<FHB_InventoryResourceRequirement>& InRequirements, int32 InMoney) override { return true; }
		virtual bool RefundTemplateResources(APlayerController* InPC, const TArray<FHB_InventoryResourceRequirement>& InRequirements, int32 InMoney, float InRefundRatio) override { return true; }
		virtual int32 GetPlayerMoney(APlayerController* InPC) const override { return 99999; }
		virtual bool CanAffordBuildingPlacementCount(APlayerController* InPC, const FPrimaryAssetId& InAssetId, const FGameplayTag& InItemTag, int32 InQuantity = 1) const override { return true; }
		virtual bool ResolveFertilizerItem(APlayerController* InPC, const FGameplayTag& InHeldItemTag, FGameplayTag& OutFertilizerTypeTag, int32& OutDurationDays) const override { return true; }
		virtual FDelegateHandle BindOnInventoryChanged(APlayerController* InPC, const FSimpleDelegate& InCallback) override { return {}; }
		virtual void UnbindOnInventoryChanged(APlayerController* InPC, FDelegateHandle InHandle) override {}
		virtual FDelegateHandle BindOnMoneyChanged(APlayerController* InPC, const FSimpleDelegate& InCallback) override { return {}; }
		virtual void UnbindOnMoneyChanged(APlayerController* InPC, FDelegateHandle InHandle) override {}
	};

	TSharedPtr<FHB_TestPartialMockInventoryAdapter> PartialAdapter = MakeShared<FHB_TestPartialMockInventoryAdapter>();
	FHB_BridgeRegistry::RegisterInventoryAdapter(PartialAdapter);

	// 1. 尝试拾取 5 个，背包只容纳 2 个 -> 应当部分拾取，剩余 3 个，Actor 不销毁
	Pickup->ServerExecutePickup(PC);
	TestFalse(TEXT("Pickup actor not destroyed on partial grant"), Pickup->IsActorBeingDestroyed());
	TestEqual(TEXT("Pickup remaining quantity is 3"), Pickup->Quantity, 3);

	// 2. 扩充背包容量允许放下剩余 3 个 -> 拾取完毕，Actor 销毁
	PartialAdapter->MaxGrantAllowed = 10;
	Pickup->ServerExecutePickup(PC);
	TestTrue(TEXT("Pickup actor destroyed once remaining quantity is fully granted"), Pickup->IsActorBeingDestroyed());
	TestEqual(TEXT("Pickup final quantity is 0"), Pickup->Quantity, 0);

	FHB_BridgeRegistry::RegisterInventoryAdapter(SavedAdapter);
	World->DestroyWorld(false);
	return true;
}

// =====================================================================================================
// 2.7: Move 成功后同步更新 FPlacedObjectItem::AttachedSocketHandle
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_MoveUpdatesAttachedSocketHandleTest,
	"HomelandBuilder.Audit2.Snap.MoveUpdatesAttachedSocketHandle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_MoveUpdatesAttachedSocketHandleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AParcelRuntimeActor* ParcelActor = World->SpawnActor<AParcelRuntimeActor>(AParcelRuntimeActor::StaticClass(), FTransform::Identity, SpawnParams);
	if (!TestNotNull(TEXT("ParcelActor"), ParcelActor))
	{
		World->DestroyWorld(false);
		return false;
	}

	UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent();
	if (!TestNotNull(TEXT("RepComp"), RepComp))
	{
		World->DestroyWorld(false);
		return false;
	}

	const FPlacedObjectId ItemId(FGuid::NewGuid());
	const FGuid ProviderA = FGuid::NewGuid();
	const FGuid ProviderB = FGuid::NewGuid();
	const FHB_SnapSocketHandle InitialSocket(ProviderA, 0);
	const FHB_SnapSocketHandle TargetSocket(ProviderB, 1);

	FPlacedObjectRecord InitialRecord;
	InitialRecord.ObjectId = ItemId;
	InitialRecord.AssetId = FPrimaryAssetId(FPrimaryAssetType(TEXT("BuildingAsset")), FName(TEXT("TestWall")));
	InitialRecord.ParcelId = ParcelActor->GetParcelDefinition().ParcelId;
	InitialRecord.Transform.Location = FVector(0.f, 0.f, 0.f);
	InitialRecord.AttachedSocketHandle = InitialSocket;

	TestTrue(TEXT("Initial item added"), RepComp->ServerAddItem(InitialRecord));

	FPlacedObjectRecord QueriedRecord;
	TestTrue(TEXT("FindRecord succeeds"), RepComp->FindRecord(ItemId, QueriedRecord));
	TestEqual(TEXT("Initial socket handle matches"), QueriedRecord.AttachedSocketHandle, InitialSocket);

	// 移动到新插槽
	const FTransform NewTransform(FRotator::ZeroRotator, FVector(100.f, 0.f, 0.f), FVector::OneVector);
	TestTrue(TEXT("ServerUpdateTransform with target socket succeeds"),
		RepComp->ServerUpdateTransform(ItemId, NewTransform, nullptr, &TargetSocket));

	TestTrue(TEXT("FindRecord after move succeeds"), RepComp->FindRecord(ItemId, QueriedRecord));
	TestEqual(TEXT("Socket handle updated to TargetSocket"), QueriedRecord.AttachedSocketHandle, TargetSocket);
	TestEqual(TEXT("Location updated"), QueriedRecord.Transform.Location, FVector(100.f, 0.f, 0.f));

	// 移动到自由地面（脱离插槽）
	const FHB_SnapSocketHandle EmptySocket;
	TestTrue(TEXT("ServerUpdateTransform with empty socket succeeds"),
		RepComp->ServerUpdateTransform(ItemId, FTransform::Identity, nullptr, &EmptySocket));

	TestTrue(TEXT("FindRecord after free move succeeds"), RepComp->FindRecord(ItemId, QueriedRecord));
	TestFalse(TEXT("Socket handle cleared after moving to free ground"), QueriedRecord.AttachedSocketHandle.IsValid());

	World->DestroyWorld(false);
	return true;
}

// =====================================================================================================
// 2.8: UHB_SnapSocketMarkerComponent 属性透传至 FHB_SnapSocket
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_MarkerComponentPropertyPassthroughTest,
	"HomelandBuilder.Audit2.Snap.MarkerComponentPropertyPassthrough",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_MarkerComponentPropertyPassthroughTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	AActor* TestActor = World->SpawnActor<AActor>(AActor::StaticClass());
	if (!TestNotNull(TEXT("TestActor"), TestActor))
	{
		World->DestroyWorld(false);
		return false;
	}

	UHB_SnapSocketMarkerComponent* Marker = NewObject<UHB_SnapSocketMarkerComponent>(TestActor, TEXT("SocketMarker"));
	Marker->RegisterComponent();

	Marker->SocketId = FName(TEXT("TestMarkerSocket"));
	Marker->SetRelativeLocation(FVector(10.f, 20.f, 30.f));
	Marker->SetRelativeRotation(FRotator(0.f, 90.f, 0.f));
	Marker->SurfaceNormal = EHB_AttachDirection::Down;
	Marker->CategoryTag = HB_Tags::Surface::Floor;
	Marker->Priority = 100;
	Marker->OccupancyPolicy = EHB_SnapOccupancyPolicy::SharedMultiple;
	Marker->MaxChainDepth = 15;
	Marker->bConstrainYaw = true;

	const FHB_SnapSocket Socket = Marker->ToSnapSocket();
	TestEqual(TEXT("SocketId matches"), Socket.SocketId, FName(TEXT("TestMarkerSocket")));
	TestEqual(TEXT("LocalOffset matches"), Socket.LocalOffset, FVector(10.f, 20.f, 30.f));
	TestEqual(TEXT("LocalRotation matches"), Socket.LocalRotation, FRotator(0.f, 90.f, 0.f));
	TestEqual(TEXT("SurfaceNormal matches"), Socket.SurfaceNormal, EHB_AttachDirection::Down);
	TestTrue(TEXT("CategoryTag matches"), Socket.CategoryTag == HB_Tags::Surface::Floor.GetTag());
	TestEqual(TEXT("Priority matches"), Socket.Priority, 100);
	TestEqual(TEXT("OccupancyPolicy matches"), Socket.OccupancyPolicy, EHB_SnapOccupancyPolicy::SharedMultiple);
	TestEqual(TEXT("MaxChainDepth matches"), Socket.MaxChainDepth, 15);
	TestTrue(TEXT("bConstrainYaw matches"), Socket.bConstrainYaw);

	World->DestroyWorld(false);
	return true;
}

// =====================================================================================================
// 2.9: 展厅无地皮土壤 AdvanceDay 干燥逻辑
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_Audit2_ShowroomSoilDryingTest,
	"HomelandBuilder.Audit2.Farming.ShowroomSoilDryingWithoutParcel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_Audit2_ShowroomSoilDryingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!TestNotNull(TEXT("FarmSub"), FarmSub))
	{
		World->DestroyWorld(false);
		return false;
	}

	const FGuid ShowroomSoilId = FGuid::NewGuid();

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AHB_PlacedActorBase* PlacedActor = World->SpawnActor<AHB_PlacedActorBase>(AHB_PlacedActorBase::StaticClass(), FTransform::Identity, SpawnParams);
	if (TestNotNull(TEXT("Showroom PlacedActor spawned"), PlacedActor))
	{
		PlacedActor->SetPlacedObjectId(ShowroomSoilId);
	}

	FHBF_SoilData SoilData;
	SoilData.OwningObjectId = FPlacedObjectId(ShowroomSoilId);
	SoilData.OwningParcel = FParcelId(); // 无 Parcel（展厅土壤）
	SoilData.bIsWatered = true;
	SoilData.DryVariantBits = 42;
	FarmSub->SetSoilData(ShowroomSoilId, SoilData);

	FarmSub->AdvanceDayWithSeason(1, EHBF_Season::Spring);

	FHBF_SoilData UpdatedSoil;
	TestTrue(TEXT("GetSoilData succeeds"), FarmSub->GetSoilData(ShowroomSoilId, UpdatedSoil));
	TestFalse(TEXT("Showroom soil dried after advance day"), UpdatedSoil.bIsWatered);
	if (PlacedActor)
	{
		TestEqual(TEXT("Showroom soil actor variant updated via fallback"), PlacedActor->GetCachedVariantBits(), 42);
	}

	World->DestroyWorld(false);
	return true;
}

// =====================================================================================================
// 2.10: AHB_PickupActor 全额拾取销毁与数量验证
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit2_PickupFullGrantAndQuantityTest,
	"HomelandBuilder.Audit2.Pickup.FullPickupLogAndDestroy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit2_PickupFullGrantAndQuantityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AHB_PickupActor* Pickup = World->SpawnActor<AHB_PickupActor>(AHB_PickupActor::StaticClass(), FTransform(FVector(100.f, 0.f, 50.f)), SpawnParams);
	if (!TestNotNull(TEXT("Pickup spawned"), Pickup))
	{
		World->DestroyWorld(false);
		return false;
	}

	Pickup->ItemDisplayName = FText::FromString(TEXT("优质土豆"));
	Pickup->ItemTag = FGameplayTag::RequestGameplayTag(FName("GameItems.Crop.Tomato"), false);
	Pickup->Quantity = 3;

	APlayerController* PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass());
	APawn* Pawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform(FVector(150.f, 0.f, 50.f)), SpawnParams);
	PC->Possess(Pawn);

	TSharedPtr<IHB_InventoryAdapter> SavedAdapter = FHB_BridgeRegistry::GetInventoryAdapter();

	class FHB_TestFullGrantMockAdapter : public IHB_InventoryAdapter
	{
	public:
		virtual bool HasItem(APlayerController* InPC, const FGameplayTag& InItemTag, int32 InQuantity = 1) const override { return true; }
		virtual bool ConsumeItem(APlayerController* InPC, const FGameplayTag& InItemTag, int32 InQuantity = 1) override { return true; }
		virtual bool GrantItem(APlayerController* InPC, const FGameplayTag& InItemTag, int32 InQuantity = 1) override { return true; }
		virtual int32 GrantItemCount(APlayerController* InPC, const FGameplayTag& InItemTag, int32 InQuantity = 1) override { return InQuantity; }
		virtual bool CanAddItems(APlayerController* InPC, const TMap<FGameplayTag, int32>& InItems) const override { return true; }
		virtual bool AddItems(APlayerController* InPC, const TMap<FGameplayTag, int32>& InItems) override { return true; }
		virtual bool CanAffordBuildingPlacement(APlayerController* InPC, const FPrimaryAssetId& InAssetId, const FGameplayTag& InItemTag) const override { return true; }
		virtual void OnBuildingPlacementCommitted(APlayerController* InPC, const FPrimaryAssetId& InAssetId, const FGameplayTag& InItemTag) override {}
		virtual void OnBuildingRemovalCommitted(APlayerController* InPC, const FPrimaryAssetId& InAssetId, const FGameplayTag& InItemTag) override {}
		virtual TArray<FHB_InventoryBackpackEntry> EnumerateOwnedBuildingAssets(APlayerController* InPC) const override { return {}; }
		virtual bool HasTemplateResources(APlayerController* InPC, const TArray<FHB_InventoryResourceRequirement>& InRequirements, int32 InMoney) const override { return true; }
		virtual bool ConsumeTemplateResources(APlayerController* InPC, const TArray<FHB_InventoryResourceRequirement>& InRequirements, int32 InMoney) override { return true; }
		virtual bool RefundTemplateResources(APlayerController* InPC, const TArray<FHB_InventoryResourceRequirement>& InRequirements, int32 InMoney, float InRefundRatio) override { return true; }
		virtual int32 GetPlayerMoney(APlayerController* InPC) const override { return 99999; }
		virtual bool CanAffordBuildingPlacementCount(APlayerController* InPC, const FPrimaryAssetId& InAssetId, const FGameplayTag& InItemTag, int32 InQuantity = 1) const override { return true; }
		virtual bool ResolveFertilizerItem(APlayerController* InPC, const FGameplayTag& InHeldItemTag, FGameplayTag& OutFertilizerTypeTag, int32& OutDurationDays) const override { return true; }
		virtual FDelegateHandle BindOnInventoryChanged(APlayerController* InPC, const FSimpleDelegate& InCallback) override { return {}; }
		virtual void UnbindOnInventoryChanged(APlayerController* InPC, FDelegateHandle InHandle) override {}
		virtual FDelegateHandle BindOnMoneyChanged(APlayerController* InPC, const FSimpleDelegate& InCallback) override { return {}; }
		virtual void UnbindOnMoneyChanged(APlayerController* InPC, FDelegateHandle InHandle) override {}
	};

	FHB_BridgeRegistry::RegisterInventoryAdapter(MakeShared<FHB_TestFullGrantMockAdapter>());

	// 1. 验证空道具/非法数量边界防护：不应可交互，且 ServerExecutePickup 不应误销毁 Actor
	AHB_PickupActor* EmptyPickup = World->SpawnActor<AHB_PickupActor>(AHB_PickupActor::StaticClass(), FTransform(FVector(100.f, 0.f, 50.f)), SpawnParams);
	EmptyPickup->Quantity = 0;
	FText UnusedPrompt;
	TestFalse(TEXT("Cannot interact with zero quantity pickup"), EmptyPickup->CanInteractWithTarget(PC, FGameplayTag(), UnusedPrompt));
	EmptyPickup->ServerExecutePickup(PC);
	TestFalse(TEXT("Empty pickup not destroyed by ServerExecutePickup"), EmptyPickup->IsActorBeingDestroyed());
	EmptyPickup->Destroy();

	// 2. 正常全额拾取：可交互，拾取后数量归零且 Actor 销毁
	TestTrue(TEXT("Can interact with valid pickup"), Pickup->CanInteractWithTarget(PC, FGameplayTag(), UnusedPrompt));
	Pickup->ServerExecutePickup(PC);
	TestTrue(TEXT("Pickup actor destroyed on full grant"), Pickup->IsActorBeingDestroyed());
	TestEqual(TEXT("Pickup final quantity is 0 on full grant"), Pickup->Quantity, 0);

	FHB_BridgeRegistry::RegisterInventoryAdapter(SavedAdapter);
	World->DestroyWorld(false);
	return true;
}

// =====================================================================================================
// Audit 3: ExternalBuildEditLock / Parcel Editable Guard / AdvanceDay Pawn Guard / BuildMode Block / Snap SurfaceNormal Fallback
// =====================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_Audit3_ExternalLockAdvanceDayAndSnapFallbackTest,
	"HomelandBuilder.Audit3.Authority.ExternalLockAdvanceDayAndSnapFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_Audit3_ExternalLockAdvanceDayAndSnapFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHB_BuildAuthorityService* Authority = World->GetSubsystem<UHB_BuildAuthorityService>();
	UHB_ParcelRegistry* ParcelRegistry = World->GetSubsystem<UHB_ParcelRegistry>();
	UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>();
	UHB_SnapRegistry* SnapRegistry = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("Authority"), Authority) ||
		!TestNotNull(TEXT("ParcelRegistry"), ParcelRegistry) ||
		!TestNotNull(TEXT("FarmSub"), FarmSub) ||
		!TestNotNull(TEXT("SnapRegistry"), SnapRegistry))
	{
		World->DestroyWorld(false);
		return false;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AParcelRuntimeActor* ParcelActor = World->SpawnActor<AParcelRuntimeActor>(AParcelRuntimeActor::StaticClass(), FTransform::Identity, SpawnParams);
	APlayerController* PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("ParcelActor"), ParcelActor);
	TestNotNull(TEXT("PlayerController"), PC);
	if (!ParcelActor || !PC)
	{
		World->DestroyWorld(false);
		return false;
	}

	const FParcelId ParcelId(FGuid::NewGuid());
	FParcelDefinition Def;
	Def.ParcelId = ParcelId;
	Def.OwnerId = NAME_None;
	ParcelActor->SetParcelDefinition(Def);
	FParcelRuntimeState RuntimeState = ParcelActor->GetRuntimeState();
	RuntimeState.bEditable = true;
	ParcelActor->SetRuntimeState(RuntimeState);
	ParcelRegistry->RegisterParcel(ParcelActor);

	// 1. CanPlayerModifyParcel checks ExternalBuildEditLock and ParcelActor->IsParcelEditable()
	TestTrue(TEXT("CanPlayerModifyParcel allowed initially"), Authority->CanPlayerModifyParcel(ParcelId, PC));

	Authority->SetExternalBuildEditLock(FName(TEXT("RestaurantService")), true);
	TestTrue(TEXT("IsExternalBuildEditLocked is true"), Authority->IsExternalBuildEditLocked());
	TestFalse(TEXT("GetExternalBuildEditLockReasonText is non-empty"), Authority->GetExternalBuildEditLockReasonText().IsEmpty());
	TestFalse(TEXT("CanPlayerModifyParcel blocked while externally locked"), Authority->CanPlayerModifyParcel(ParcelId, PC));

	Authority->SetExternalBuildEditLock(FName(TEXT("RestaurantService")), false);
	TestFalse(TEXT("IsExternalBuildEditLocked cleared"), Authority->IsExternalBuildEditLocked());
	TestTrue(TEXT("CanPlayerModifyParcel allowed after unlock"), Authority->CanPlayerModifyParcel(ParcelId, PC));

	RuntimeState.bEditable = false;
	ParcelActor->SetRuntimeState(RuntimeState);
	TestFalse(TEXT("CanPlayerModifyParcel blocked when parcel IsParcelEditable is false"), Authority->CanPlayerModifyParcel(ParcelId, PC));

	// 2. Server_RequestAdvanceDay rejects OwningPawn == nullptr AND rejects while externally locked
	AHBF_AdvanceDayConsole* Console = World->SpawnActor<AHBF_AdvanceDayConsole>(FVector(100.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("AdvanceDayConsole"), Console);
	UHB_BuildRequestComponent* ReqComp = UHB_BuildRequestComponent::GetOrCreate(PC);
	TestNotNull(TEXT("BuildRequestComponent"), ReqComp);

	const int32 BaseDayIndex = FarmSub->GetLastProcessedTimeVersion().DayIndex;
	AddExpectedError(TEXT("Server_RequestAdvanceDay rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	ReqComp->Server_RequestAdvanceDay_Implementation(1);
	TestEqual(TEXT("AdvanceDay rejected when OwningPawn == nullptr"), FarmSub->GetLastProcessedTimeVersion().DayIndex, BaseDayIndex);

	APawn* NearPawn = World->SpawnActor<APawn>(APawn::StaticClass(), FVector(100.f, 0.f, 0.f), FRotator::ZeroRotator, SpawnParams);
	if (NearPawn)
	{
		USceneComponent* Root = NewObject<USceneComponent>(NearPawn, TEXT("NearPawnRoot"));
		NearPawn->SetRootComponent(Root);
		Root->RegisterComponent();
		Root->SetWorldLocation(FVector(100.f, 0.f, 0.f));
		PC->Possess(NearPawn);
	}

	Authority->SetExternalBuildEditLock(FName(TEXT("RestaurantService")), true);
	AddExpectedError(TEXT("Server_RequestAdvanceDay rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	ReqComp->Server_RequestAdvanceDay_Implementation(1);
	TestEqual(TEXT("AdvanceDay rejected when externally locked"), FarmSub->GetLastProcessedTimeVersion().DayIndex, BaseDayIndex);

	Authority->SetExternalBuildEditLock(FName(TEXT("RestaurantService")), false);
	ReqComp->Server_RequestAdvanceDay_Implementation(1);
	TestEqual(TEXT("AdvanceDay succeeds when pawn in range and unlocked"), FarmSub->GetLastProcessedTimeVersion().DayIndex, BaseDayIndex + 1);

	// 3. BuildModeSubsystem block reason tracking
	ULocalPlayer* TestLocalPlayer = NewObject<ULocalPlayer>(GEngine);
	TestNotNull(TEXT("LocalPlayer allocated for BuildModeSubsystem"), TestLocalPlayer);
	if (!TestLocalPlayer)
	{
		World->DestroyWorld(false);
		return false;
	}
	UHB_BuildModeSubsystem* BuildSub = NewObject<UHB_BuildModeSubsystem>(TestLocalPlayer);
	TestFalse(TEXT("BuildMode initially unblocked"), BuildSub->IsBuildModeBlocked());
	BuildSub->SetBuildModeBlockedReason(FName(TEXT("MandatoryVote")), true);
	TestTrue(TEXT("BuildMode blocked while reason active"), BuildSub->IsBuildModeBlocked());
	BuildSub->SetBuildModeBlockedReason(FName(TEXT("MandatoryVote")), false);
	TestFalse(TEXT("BuildMode unblocked after reason cleared"), BuildSub->IsBuildModeBlocked());

	// 4. SnapRegistry QuerySnapCandidatesPure uncached SurfaceNormal fallback
	TMap<FGuid, FHB_SnapProviderEntry> UncachedProviders;
	const FGuid ProviderId = FGuid::NewGuid();
	FHB_SnapProviderEntry Entry;
	Entry.OwnerTransform = FTransform::Identity;
	FHB_SnapSocket WallSocket;
	WallSocket.SocketId = FName(TEXT("WallNorth"));
	WallSocket.CategoryTag = HB_Tags::Surface::Wall;
	WallSocket.SurfaceNormal = EHB_AttachDirection::North;
	Entry.SocketLocalDefs.Add(WallSocket);
	UncachedProviders.Add(ProviderId, Entry);

	FHB_SnapQuery Query;
	Query.QueryLocation = FVector(10.f, 0.f, 0.f);
	Query.MaxSearchDistance = 200.f;
	Query.RequiredDirection = EHB_AttachDirection::South;
	TArray<FHB_SnapCandidate> Candidates;
	SnapRegistry->QuerySnapCandidatesPure(Query, UncachedProviders, Candidates);
	TestEqual(TEXT("Uncached SurfaceNormal candidate found"), Candidates.Num(), 1);
	if (Candidates.Num() == 1)
	{
		TestNearlyEqual(TEXT("SurfaceNormal=North matches RequiredDirection=South (0 deg deviation)"), Candidates[0].AngleDeviation, 0.0f, 0.1f);
	}

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
