// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/HB_LayoutTypes.h"
#include "Engine/World.h"
#include "Subsystems/HB_LayoutPresentationSubsystem.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "SaveGame/HB_BuildSaveData.h"
#include "SaveGame/HB_SaveRecovery.h"
#include "SaveGame/HB_SaveRecoveryTypes.h"
#include "Tests/HB_TestScaffolding.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SaveGameCorruptedRecordSanitizationTest,
	"HomelandBuilder.SaveGame.Recovery.SanitizeCorruptedRecords",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SaveGameCorruptedRecordSanitizationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FParcelId ParcelId(FGuid::NewGuid());
	FHB_ParcelSaveEntry Entry;
	Entry.ParcelId = ParcelId;

	const FPlacedObjectId ValidObjId(FGuid::NewGuid());
	const FPrimaryAssetId ValidAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_ValidItem")));

	// Record 1: 完全有效
	FPlacedObjectRecord Rec1;
	Rec1.ParcelId = ParcelId;
	Rec1.ObjectId = ValidObjId;
	Rec1.AssetId = ValidAssetId;
	Rec1.Transform.Location = FVector(100.f, 100.f, 0.f);
	Rec1.Transform.Scale3D = FVector::OneVector;
	Entry.PlacedObjects.Add(Rec1);

	// Record 2: NaN 坐标
	FPlacedObjectRecord Rec2;
	Rec2.ParcelId = ParcelId;
	Rec2.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Rec2.AssetId = ValidAssetId;
	Rec2.Transform.Location = FVector(NAN, 0.f, 0.f);
	Rec2.Transform.Scale3D = FVector::OneVector;
	Entry.PlacedObjects.Add(Rec2);

	// Record 3: 缺少 AssetId（坏数据，必须被跳过剔除）
	FPlacedObjectRecord Rec3;
	Rec3.ParcelId = ParcelId;
	Rec3.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Rec3.AssetId = FPrimaryAssetId(); // Invalid
	Entry.PlacedObjects.Add(Rec3);

	// Record 4: 重复的 ObjectId（与 Rec1 冲突，必须重新生成唯一 ID）
	FPlacedObjectRecord Rec4;
	Rec4.ParcelId = ParcelId;
	Rec4.ObjectId = ValidObjId;
	Rec4.AssetId = ValidAssetId;
	Rec4.Transform.Location = FVector(200.f, 200.f, 0.f);
	Rec4.Transform.Scale3D = FVector::OneVector;
	Entry.PlacedObjects.Add(Rec4);

	// Record 5: 损坏的 Scale3D (0, 0, 0)
	FPlacedObjectRecord Rec5;
	Rec5.ParcelId = ParcelId;
	Rec5.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Rec5.AssetId = ValidAssetId;
	Rec5.Transform.Location = FVector(300.f, 300.f, 0.f);
	Rec5.Transform.Scale3D = FVector::ZeroVector;
	Entry.PlacedObjects.Add(Rec5);

	// Record 6: 极端越界坐标（必须被跳过丢弃）
	FPlacedObjectRecord Rec6;
	Rec6.ParcelId = ParcelId;
	Rec6.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	Rec6.AssetId = ValidAssetId;
	Rec6.Transform.Location = FVector(99999999.f, 0.f, 0.f);
	Rec6.Transform.Scale3D = FVector::OneVector;
	Entry.PlacedObjects.Add(Rec6);

	FHB_CorruptionReport Report;
	const bool bResult = FHB_SaveRecovery::SanitizeParcelSaveEntry(Entry, Report);

	TestTrue(TEXT("Sanitize should succeed without blocking parcel"), bResult);
	TestTrue(TEXT("Report has corruption detected"), Report.HasCorruption());
	TestEqual(TEXT("Total inspected count"), Report.TotalRecordsInspected, 6);
	TestEqual(TEXT("Dropped invalid asset count"), Report.UnresolvedAssetIdsDropped, 1);
	TestEqual(TEXT("Skipped corrupted records (missing asset + out-of-bounds)"), Report.CorruptedRecordsSkipped, 2);
	TestEqual(TEXT("Repaired duplicate ObjectId count"), Report.DuplicateObjectIdsRepaired, 1);
	TestTrue(TEXT("Repaired invalid transform count >= 2"), Report.InvalidTransformsRepaired >= 2);
	TestEqual(TEXT("Remaining valid records in entry"), Entry.PlacedObjects.Num(), 4);

	// 验证清洗后的记录全具备合法非 NaN 且未越界坐标，且 ID 唯一
	TSet<FGuid> UniqueIds;
	for (const FPlacedObjectRecord& Cleaned : Entry.PlacedObjects)
	{
		TestTrue(TEXT("AssetId valid"), Cleaned.AssetId.IsValid());
		TestFalse(TEXT("Location not NaN"), Cleaned.Transform.Location.ContainsNaN());
		TestTrue(TEXT("Location within valid coordinate bounds"),
			FMath::Abs(Cleaned.Transform.Location.X) <= 1000000.0 &&
			FMath::Abs(Cleaned.Transform.Location.Y) <= 1000000.0 &&
			FMath::Abs(Cleaned.Transform.Location.Z) <= 1000000.0);
		TestFalse(TEXT("Scale3D not NaN"), Cleaned.Transform.Scale3D.ContainsNaN());
		TestFalse(TEXT("Scale3D not nearly zero"), Cleaned.Transform.Scale3D.IsNearlyZero());
		TestFalse(TEXT("ObjectId must be unique"), UniqueIds.Contains(Cleaned.ObjectId.Value));
		UniqueIds.Add(Cleaned.ObjectId.Value);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_SaveGameTwoStagePresentationRebuildTest,
	"HomelandBuilder.SaveGame.Recovery.TwoStagePresentationRebuild",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_SaveGameTwoStagePresentationRebuildTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld(NM_Standalone);
	if (!TestNotNull(TEXT("World"), World)) return false;

	const FGuid ParcelGuid = FGuid::NewGuid();
	AParcelRuntimeActor* Parcel = FHB_TestScaffolding::CreateTestParcel(World, ParcelGuid, 1000);
	if (!TestNotNull(TEXT("Parcel"), Parcel))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	UHB_LayoutPresentationSubsystem* Presentation = World->GetSubsystem<UHB_LayoutPresentationSubsystem>();
	if (!TestNotNull(TEXT("Presentation"), Presentation))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	// 阶段 1：向 Parcel 恢复权威布局快照
	FBuildLayoutState LayoutState;
	LayoutState.ParcelId = FParcelId(ParcelGuid);

	FPlacedObjectRecord R1;
	R1.ParcelId = LayoutState.ParcelId;
	R1.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	R1.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_Item1")));
	LayoutState.AddPlacedObject(R1);

	FPlacedObjectRecord R2;
	R2.ParcelId = LayoutState.ParcelId;
	R2.ObjectId = FPlacedObjectId(FGuid::NewGuid());
	R2.AssetId = FPrimaryAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("DA_Item2")));
	LayoutState.AddPlacedObject(R2);

	Parcel->SetLayoutState(LayoutState);

	// 阶段 2：表现协调层两阶段重建
	const bool bRebuildSuccess = FHB_SaveRecovery::RebuildPresentationForParcel(Parcel, Presentation);
	TestTrue(TEXT("Rebuild presentation for parcel should succeed"), bRebuildSuccess);
	TestEqual(TEXT("Presentation tracked objects matches layout count"), Presentation->GetTrackedObjectCount(), 2);

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
