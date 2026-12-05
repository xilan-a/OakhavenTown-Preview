// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/HB_LayoutTypes.h"
#include "Types/HB_ParcelTypes.h"
#include "Engine/World.h"
#include "SaveGame/HB_LayoutMigration.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Tests/HB_TestScaffolding.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_ParcelLifecycleStageTest,
	"HomelandBuilder.Lifecycle.StageTransitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_ParcelLifecycleStageTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld(NM_ListenServer);
	if (!TestNotNull(TEXT("World"), World)) return false;

	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World);
	if (!TestNotNull(TEXT("Parcel"), Parcel))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	FParcelRuntimeState RuntimeState = Parcel->GetRuntimeState();
	TestEqual(TEXT("Initial stage should be Loaded"), RuntimeState.LifecycleStage, EHB_ParcelLifecycleStage::Loaded);

	// 流转至 Ready
	RuntimeState.LifecycleStage = EHB_ParcelLifecycleStage::Ready;
	Parcel->SetRuntimeState(RuntimeState);
	TestEqual(TEXT("Stage updated to Ready"), Parcel->GetRuntimeState().LifecycleStage, EHB_ParcelLifecycleStage::Ready);

	// 流转至 AuthorityReady
	RuntimeState.LifecycleStage = EHB_ParcelLifecycleStage::AuthorityReady;
	Parcel->SetRuntimeState(RuntimeState);
	TestEqual(TEXT("Stage updated to AuthorityReady"), Parcel->GetRuntimeState().LifecycleStage, EHB_ParcelLifecycleStage::AuthorityReady);

	// 流转至 PresentationReady
	RuntimeState.LifecycleStage = EHB_ParcelLifecycleStage::PresentationReady;
	Parcel->SetRuntimeState(RuntimeState);
	TestEqual(TEXT("Stage updated to PresentationReady"), Parcel->GetRuntimeState().LifecycleStage, EHB_ParcelLifecycleStage::PresentationReady);

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_LayoutMigrationBadDataTest,
	"HomelandBuilder.Migration.BadDataRepairAndDiagnostics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_LayoutMigrationBadDataTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FParcelId ParcelId(FGuid::NewGuid());
	FParcelDefinition Def;
	Def.ParcelId = ParcelId;
	Def.SchemaVersion = 1;

	FBuildLayoutState Layout;
	Layout.ParcelId = ParcelId;

	const FGuid SharedGuid = FGuid::NewGuid();

	// 记录 1：干净有效数据
	FPlacedObjectRecord Rec1;
	Rec1.ParcelId = ParcelId;
	Rec1.ObjectId = FPlacedObjectId(SharedGuid);
	Rec1.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_Chair")));
	Rec1.Transform.Location = FVector(100.f, 0.f, 0.f);
	Layout.PlacedObjects.Add(Rec1);

	// 记录 2：AssetId 无效（空）-> 应被剔除
	FPlacedObjectRecord Rec2;
	Rec2.ParcelId = ParcelId;
	Rec2.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Rec2.Transform.Location = FVector(200.f, 0.f, 0.f);
	Layout.PlacedObjects.Add(Rec2);

	// 记录 3：ObjectId 无效（全0）-> 应分配新 GUID
	FPlacedObjectRecord Rec3;
	Rec3.ParcelId = ParcelId;
	Rec3.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_Table")));
	Rec3.Transform.Location = FVector(300.f, 0.f, 0.f);
	Layout.PlacedObjects.Add(Rec3);

	// 记录 4：重复 ObjectId（与记录 1 相同）-> 应重映射
	FPlacedObjectRecord Rec4;
	Rec4.ParcelId = ParcelId;
	Rec4.ObjectId = FPlacedObjectId(SharedGuid);
	Rec4.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_Lamp")));
	Rec4.Transform.Location = FVector(400.f, 0.f, 0.f);
	Layout.PlacedObjects.Add(Rec4);

	// 记录 5：损坏 Transform (NaN 坐标) -> 应修复为 0
	FPlacedObjectRecord Rec5;
	Rec5.ParcelId = ParcelId;
	Rec5.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Rec5.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_Wall")));
	Rec5.Transform.Location = FVector(FMath::Sqrt(-1.f), 0.f, 0.f);
	Layout.PlacedObjects.Add(Rec5);

	// 记录 6：超界坐标 -> 应被裁剪
	FPlacedObjectRecord Rec6;
	Rec6.ParcelId = ParcelId;
	Rec6.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Rec6.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_Fence")));
	Rec6.Transform.Location = FVector(9999999.f, 0.f, 0.f);
	Layout.PlacedObjects.Add(Rec6);

	FHB_LayoutMigrationReport Report;
	const bool bMigrateSuccess = UHB_LayoutMigrationLibrary::MigrateLayout(Layout, Def, Report, 2);
	TestTrue(TEXT("Migration execution should return true"), bMigrateSuccess);
	TestEqual(TEXT("Total records inspected"), Report.TotalRecordsInspected, 6);
	TestEqual(TEXT("Invalid AssetId removed"), Report.InvalidAssetIdsRemoved, 1);
	TestEqual(TEXT("Invalid ObjectId fixed"), Report.InvalidObjectIdsFixed, 1);
	TestEqual(TEXT("Duplicate ObjectId remapped"), Report.DuplicateObjectIdsRemapped, 1);
	TestEqual(TEXT("Corrupted Transform fixed"), Report.CorruptedTransformsFixed, 1);
	TestEqual(TEXT("OutOfBounds coordinates clamped"), Report.OutOfBoundsTransformsClamped, 1);
	TestEqual(TEXT("Valid records retained"), Report.ValidRecordsRetained, 5);
	TestEqual(TEXT("Resulting layout records count"), Layout.PlacedObjects.Num(), 5);

	// 验证所有 ObjectId 唯一且无 NaN
	TSet<FGuid> ResultGuids;
	for (const FPlacedObjectRecord& Record : Layout.PlacedObjects)
	{
		TestTrue(TEXT("Each record must have valid GUID"), Record.ObjectId.IsValid());
		TestFalse(TEXT("No duplicate GUIDs allowed"), ResultGuids.Contains(Record.ObjectId.Value));
		ResultGuids.Add(Record.ObjectId.Value);
		TestFalse(TEXT("Location must not contain NaN"), Record.Transform.Location.ContainsNaN());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_LayoutSnapshotHashTest,
	"HomelandBuilder.Migration.SnapshotHashDeterminism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_LayoutSnapshotHashTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FParcelId ParcelId(FGuid::NewGuid());
	FBuildLayoutState LayoutA;
	LayoutA.ParcelId = ParcelId;
	LayoutA.Revision = 5;

	FPlacedObjectRecord Rec;
	Rec.ParcelId = ParcelId;
	Rec.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Rec.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_Chair")));
	Rec.Transform.Location = FVector(100.f, 200.f, 50.f);
	Rec.VariantBits = 1;
	Rec.Revision = 5;
	LayoutA.PlacedObjects.Add(Rec);

	FBuildLayoutState LayoutB = LayoutA;

	const int64 HashA1 = UHB_LayoutMigrationLibrary::ComputeLayoutSnapshotHash(LayoutA);
	const int64 HashA2 = UHB_LayoutMigrationLibrary::ComputeLayoutSnapshotHash(LayoutA);
	const int64 HashB = UHB_LayoutMigrationLibrary::ComputeLayoutSnapshotHash(LayoutB);

	TestEqual(TEXT("Same layout snapshot hash must be identical across calls"), HashA1, HashA2);
	TestEqual(TEXT("Identical layout must have matching hash"), HashA1, HashB);

	// 修改位置后哈希必须产生差异
	LayoutB.PlacedObjects[0].Transform.Location.X += 1.f;
	const int64 HashMutated = UHB_LayoutMigrationLibrary::ComputeLayoutSnapshotHash(LayoutB);
	TestNotEqual(TEXT("Mutated layout must produce distinct hash"), HashA1, HashMutated);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_RestoreOrderVerificationTest,
	"HomelandBuilder.Lifecycle.RestoreOrderVerification",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_RestoreOrderVerificationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 正确顺序
	const TArray<FName> ValidSequence = {
		FName(TEXT("Parcel")),
		FName(TEXT("BuildReplication")),
		FName(TEXT("SnapRegistry")),
		FName(TEXT("DomainState")),
		FName(TEXT("Presentation"))
	};

	FString ErrorMsg;
	TestTrue(TEXT("Valid restore sequence must pass"), UHB_LayoutMigrationLibrary::VerifyRestoreOrder(ValidSequence, ErrorMsg));
	TestTrue(TEXT("Error message should be empty on success"), ErrorMsg.IsEmpty());

	// 错误乱序：Presentation 在 BuildReplication 之前
	const TArray<FName> DisorderedSequence = {
		FName(TEXT("Parcel")),
		FName(TEXT("Presentation")),
		FName(TEXT("BuildReplication")),
		FName(TEXT("SnapRegistry")),
		FName(TEXT("DomainState"))
	};

	TestFalse(TEXT("Disordered sequence must fail"), UHB_LayoutMigrationLibrary::VerifyRestoreOrder(DisorderedSequence, ErrorMsg));
	TestFalse(TEXT("Error message should be non-empty"), ErrorMsg.IsEmpty());

	// 缺失阶段：少了 SnapRegistry
	const TArray<FName> IncompleteSequence = {
		FName(TEXT("Parcel")),
		FName(TEXT("BuildReplication")),
		FName(TEXT("DomainState")),
		FName(TEXT("Presentation"))
	};

	TestFalse(TEXT("Incomplete sequence must fail"), UHB_LayoutMigrationLibrary::VerifyRestoreOrder(IncompleteSequence, ErrorMsg));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
