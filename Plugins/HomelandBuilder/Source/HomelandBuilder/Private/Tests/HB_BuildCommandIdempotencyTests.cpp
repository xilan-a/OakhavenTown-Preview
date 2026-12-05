// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/HB_LayoutTypes.h"
#include "Data/HB_AssetDefinitions.h"
#include "Engine/World.h"
#include "Types/HB_BuildCommandTypes.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Subsystems/HB_BuildAuthorityService.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Tests/HB_TestScaffolding.h"

namespace
{
	void SetupClosedBoundaryForIdempotencyTest(AParcelRuntimeActor* Parcel)
	{
		if (!Parcel) return;
		FParcelDefinition ParcelDef = Parcel->GetParcelDefinition();
		ParcelDef.Boundary.bClosed = true;
		ParcelDef.Boundary.Points.Reset();
		ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(-20000.f, -20000.f), 0.f));
		ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(20000.f, -20000.f), 0.f));
		ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(20000.f, 20000.f), 0.f));
		ParcelDef.Boundary.Points.Add(FParcelBoundaryPoint(FVector2D(-20000.f, 20000.f), 0.f));
		Parcel->SetParcelDefinition(ParcelDef);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildCommandPlacementIdempotencyTest,
	"HomelandBuilder.Command.Idempotency.PlacementCachedAndNoDuplicate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildCommandPlacementIdempotencyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld(NM_ListenServer);
	if (!TestNotNull(TEXT("World"), World)) return false;

	const FGuid ParcelGuid = FGuid::NewGuid();
	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World, ParcelGuid, 1000);
	if (!TestNotNull(TEXT("Parcel"), Parcel))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}
	SetupClosedBoundaryForIdempotencyTest(Parcel);

	UBuildingAssetDefinition* TableDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Table.DA_HB_Table"));
	if (!TestNotNull(TEXT("DA_HB_Table"), TableDef))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	UHB_BuildAuthorityService* Authority = World->GetSubsystem<UHB_BuildAuthorityService>();
	if (!TestNotNull(TEXT("Authority"), Authority))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	const FHB_BuildCommandId CmdId = FHB_BuildCommandId::NewCommandId(FGuid::NewGuid(), 1);
	const FPlacedObjectId ObjectId(FGuid::NewGuid());
	const FHB_PreviewObjectId PreviewId = FHB_PreviewObjectId::NewPreviewId();

	FHB_BuildCommandContext Context;
	Context.CommandId = CmdId;
	Context.CommandType = EHB_BuildCommandType::System;
	Context.ParcelId = FParcelId(ParcelGuid);
	Context.ObjectId = ObjectId;
	Context.PreviewId = PreviewId;
	Context.AssetId = TableDef->GetPrimaryAssetId();
	Context.RequestedTransform.Location = FVector(100.f, 200.f, 0.f);

	// 第一次提交命令
	FHB_BuildCommandResult FirstResult = Authority->ExecuteBuildCommand(Context, nullptr);
	TestTrue(TEXT("First execution should succeed"), FirstResult.BuildResult.bSuccess);
	TestFalse(TEXT("First execution should not be from cache"), FirstResult.bFromCache);
	TestEqual(TEXT("Server revision after first placement"), FirstResult.ServerRevision, 1);

	const UHB_BuildReplicationComponent* Rep = Parcel->GetBuildReplicationComponent();
	TestNotNull(TEXT("RepComp"), Rep);
	TestEqual(TEXT("Parcel should contain 1 object"), Parcel->GetLayoutState().PlacedObjects.Num(), 1);

	// 第二次提交相同 CommandId 命令（网络重试模拟）
	FHB_BuildCommandResult RetryResult = Authority->ExecuteBuildCommand(Context, nullptr);
	TestTrue(TEXT("Retry execution should succeed"), RetryResult.BuildResult.bSuccess);
	TestTrue(TEXT("Retry execution must be served from cache"), RetryResult.bFromCache);
	TestEqual(TEXT("Retry server revision must match initial"), RetryResult.ServerRevision, 1);
	TestEqual(TEXT("Parcel object count must not increase"), Parcel->GetLayoutState().PlacedObjects.Num(), 1);
	TestEqual(TEXT("Final ObjectId must match"), RetryResult.FinalObjectId.Value, ObjectId.Value);
	TestEqual(TEXT("PreviewId must match"), RetryResult.PreviewId.Value, PreviewId.Value);

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildCommandRemovalIdempotencyTest,
	"HomelandBuilder.Command.Idempotency.RemovalCachedAndIdempotent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildCommandRemovalIdempotencyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld(NM_ListenServer);
	if (!TestNotNull(TEXT("World"), World)) return false;

	const FGuid ParcelGuid = FGuid::NewGuid();
	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World, ParcelGuid, 1000);
	if (!TestNotNull(TEXT("Parcel"), Parcel))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	UHB_BuildAuthorityService* Authority = World->GetSubsystem<UHB_BuildAuthorityService>();
	if (!TestNotNull(TEXT("Authority"), Authority))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	const FPlacedObjectId ObjectId(FGuid::NewGuid());
	UHB_BuildReplicationComponent* Rep = Parcel->GetBuildReplicationComponent();

	FPlacedObjectRecord InitRecord;
	InitRecord.ParcelId = FParcelId(ParcelGuid);
	InitRecord.ObjectId = ObjectId;
	InitRecord.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_TestChair")));
	InitRecord.Transform.Location = FVector(0.f, 0.f, 0.f);
	Rep->ServerAddItem(InitRecord);
	TestEqual(TEXT("Init object count"), Parcel->GetLayoutState().PlacedObjects.Num(), 1);

	const FHB_BuildCommandId RemoveCmdId = FHB_BuildCommandId::NewCommandId(FGuid::NewGuid(), 2);

	FHB_BuildCommandContext RemoveContext;
	RemoveContext.CommandId = RemoveCmdId;
	RemoveContext.CommandType = EHB_BuildCommandType::Remove;
	RemoveContext.ParcelId = FParcelId(ParcelGuid);
	RemoveContext.ObjectId = ObjectId;
	RemoveContext.AssetId = InitRecord.AssetId;
	RemoveContext.ClientRevision = Rep->GetLayoutRevision();

	// 第一次移除
	FHB_BuildCommandResult FirstRemove = Authority->ExecuteBuildCommand(RemoveContext, nullptr);
	TestTrue(TEXT("First removal should succeed"), FirstRemove.BuildResult.bSuccess);
	TestFalse(TEXT("First removal not from cache"), FirstRemove.bFromCache);
	TestEqual(TEXT("Object count after removal"), Parcel->GetLayoutState().PlacedObjects.Num(), 0);

	// 重复提交相同 CommandId 的移除命令
	FHB_BuildCommandResult RetryRemove = Authority->ExecuteBuildCommand(RemoveContext, nullptr);
	TestTrue(TEXT("Retry removal must succeed via cache"), RetryRemove.BuildResult.bSuccess);
	TestTrue(TEXT("Retry removal served from cache"), RetryRemove.bFromCache);
	TestEqual(TEXT("Object count remains 0"), Parcel->GetLayoutState().PlacedObjects.Num(), 0);

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildCommandRevisionConflictTest,
	"HomelandBuilder.Command.Idempotency.RevisionConflictRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildCommandRevisionConflictTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld(NM_ListenServer);
	if (!TestNotNull(TEXT("World"), World)) return false;

	const FGuid ParcelGuid = FGuid::NewGuid();
	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World, ParcelGuid, 1000);
	if (!TestNotNull(TEXT("Parcel"), Parcel))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	UHB_BuildAuthorityService* Authority = World->GetSubsystem<UHB_BuildAuthorityService>();
	if (!TestNotNull(TEXT("Authority"), Authority))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	// 提交一个过期的 Revision 命令 (ClientRevision = 42, 实际为 0)
	FBuildAuthorityRemovalRequest StaleReq;
	StaleReq.ParcelId = FParcelId(ParcelGuid);
	StaleReq.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	StaleReq.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_TestChair")));
	StaleReq.ClientRevision = 42;

	int32 OutServerRev = 0;
	FBuildResult Result = Authority->TryApplyRemoval(StaleReq, nullptr, OutServerRev);
	TestFalse(TEXT("Stale revision request must be rejected"), Result.bSuccess);
	TestEqual(TEXT("ValidationResult should be InvalidRevision"), Result.ValidationResult, EBuildValidationResult::InvalidRevision);

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_BuildCommandPreviewIdSeparationAndAuditTest,
	"HomelandBuilder.Command.Idempotency.PreviewIdSeparationAndAudit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_BuildCommandPreviewIdSeparationAndAuditTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld(NM_ListenServer);
	if (!TestNotNull(TEXT("World"), World)) return false;

	const FGuid ParcelGuid = FGuid::NewGuid();
	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World, ParcelGuid, 1000);
	if (!TestNotNull(TEXT("Parcel"), Parcel))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}
	SetupClosedBoundaryForIdempotencyTest(Parcel);

	UBuildingAssetDefinition* TableDef = LoadObject<UBuildingAssetDefinition>(nullptr, TEXT("/HomelandBuilder/Data/Buildings/DA_HB_Table.DA_HB_Table"));
	if (!TestNotNull(TEXT("DA_HB_Table"), TableDef))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	UHB_BuildAuthorityService* Authority = World->GetSubsystem<UHB_BuildAuthorityService>();
	if (!TestNotNull(TEXT("Authority"), Authority))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	Authority->ClearCommandResultCache();
	TestEqual(TEXT("Audit trail initially empty"), Authority->GetCommandAuditTrail().Num(), 0);

	const FHB_BuildCommandId CmdId = FHB_BuildCommandId::NewCommandId(FGuid::NewGuid(), 99);
	const FPlacedObjectId AuthorityObjectId(FGuid::NewGuid());
	const FHB_PreviewObjectId ClientPreviewId = FHB_PreviewObjectId::NewPreviewId();

	// 验证 PreviewId 与 ObjectId 独立性
	TestTrue(TEXT("PreviewId is valid"), ClientPreviewId.IsValid());
	TestTrue(TEXT("AuthorityObjectId is valid"), AuthorityObjectId.IsValid());
	TestNotEqual(TEXT("PreviewId and ObjectId must not collide"), ClientPreviewId.Value, AuthorityObjectId.Value);

	FHB_BuildCommandContext Context;
	Context.CommandId = CmdId;
	Context.CommandType = EHB_BuildCommandType::System;
	Context.ParcelId = FParcelId(ParcelGuid);
	Context.ObjectId = AuthorityObjectId;
	Context.PreviewId = ClientPreviewId;
	Context.AssetId = TableDef->GetPrimaryAssetId();
	Context.RequestedTransform.Location = FVector(50.f, 50.f, 0.f);

	FHB_BuildCommandResult CmdResult = Authority->ExecuteBuildCommand(Context, nullptr);
	TestTrue(TEXT("Placement should succeed"), CmdResult.BuildResult.bSuccess);
	TestEqual(TEXT("PreviewId echoed in result"), CmdResult.PreviewId.Value, ClientPreviewId.Value);
	TestEqual(TEXT("FinalObjectId matches authority"), CmdResult.FinalObjectId.Value, AuthorityObjectId.Value);

	// 检查审计流水
	const TArray<FHB_CommandAuditRecord>& Audit = Authority->GetCommandAuditTrail();
	TestEqual(TEXT("Audit record count"), Audit.Num(), 1);
	if (Audit.Num() > 0)
	{
		TestEqual(TEXT("Audit CommandGuid"), Audit[0].CommandId.CommandGuid, CmdId.CommandGuid);
		TestEqual(TEXT("Audit CommandType"), Audit[0].CommandType, EHB_BuildCommandType::System);
		TestTrue(TEXT("Audit Success flag"), Audit[0].bSuccess);
	}

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
