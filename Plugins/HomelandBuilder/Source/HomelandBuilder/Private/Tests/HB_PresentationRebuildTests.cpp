// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/HB_AssetDefinitions.h"
#include "Types/HB_LayoutTypes.h"
#include "Engine/World.h"
#include "Subsystems/HB_LayoutPresentationSubsystem.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Tests/HB_TestScaffolding.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_PresentationTypeDeterminationTest,
	"HomelandBuilder.Presentation.TypeDetermination.ActorVsInstanced",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_PresentationTypeDeterminationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = FHB_TestScaffolding::CreateTestWorld(NM_Standalone);
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHB_LayoutPresentationSubsystem* Presentation = World->GetSubsystem<UHB_LayoutPresentationSubsystem>();
	if (!TestNotNull(TEXT("PresentationSubsystem"), Presentation))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	// 1. 空资产定义默认走 InstancedMesh
	TestEqual(TEXT("Null asset def should be InstancedMesh"),
		Presentation->DeterminePresentationType(nullptr),
		EHB_PresentationType::InstancedMesh);

	// 2. 普通静态网格资产走 InstancedMesh
	UBuildingAssetDefinition* StaticDef = NewObject<UBuildingAssetDefinition>();
	StaticDef->RenderMode = EHB_RenderMode::ISM;
	TestEqual(TEXT("Static mesh asset should be InstancedMesh"),
		Presentation->DeterminePresentationType(StaticDef),
		EHB_PresentationType::InstancedMesh);

	// 3. 与双模渲染器规则对齐：仅 RenderMode == Actor 走 Actor 模式；RenderMode == ISM 忽略残留 ActorClass 走 InstancedMesh (P1-14)
	UBuildingAssetDefinition* ActorDef = NewObject<UBuildingAssetDefinition>();
	ActorDef->RenderMode = EHB_RenderMode::Actor;
	TestEqual(TEXT("Actor mode asset should be Actor"),
		Presentation->DeterminePresentationType(ActorDef),
		EHB_PresentationType::Actor);

	UBuildingAssetDefinition* ActorClassDef = NewObject<UBuildingAssetDefinition>();
	ActorClassDef->RenderMode = EHB_RenderMode::ISM;
	ActorClassDef->ActorClass = AActor::StaticClass();
	TestEqual(TEXT("ISM mode asset ignores ActorClass and stays InstancedMesh"),
		Presentation->DeterminePresentationType(ActorClassDef),
		EHB_PresentationType::InstancedMesh);

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_PresentationRebuildBatchTest,
	"HomelandBuilder.Presentation.BatchRebuildAndTracking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_PresentationRebuildBatchTest::RunTest(const FString& Parameters)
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
	if (!TestNotNull(TEXT("PresentationSubsystem"), Presentation))
	{
		FHB_TestScaffolding::DestroyTestWorld(World);
		return false;
	}

	Presentation->RegisterParcelActor(FParcelId(ParcelGuid), Parcel);
	TestEqual(TEXT("Parcel actor should be retrieved"), Presentation->GetParcelActor(FParcelId(ParcelGuid)), Parcel);

	// 构造包含 3 个对象的布局快照
	FBuildLayoutState LayoutState;
	LayoutState.ParcelId = FParcelId(ParcelGuid);

	const FPlacedObjectId Obj1(FGuid::NewGuid());
	const FPlacedObjectId Obj2(FGuid::NewGuid());
	const FPlacedObjectId Obj3(FGuid::NewGuid());

	const FPrimaryAssetId DummyAssetId(FName(TEXT("BuildingAssetDefinition")), FName(TEXT("TestAsset")));

	FPlacedObjectRecord R1;
	R1.ParcelId = LayoutState.ParcelId;
	R1.ObjectId = Obj1;
	R1.AssetId = DummyAssetId;
	R1.Revision = 1;
	LayoutState.AddPlacedObject(R1);

	FPlacedObjectRecord R2;
	R2.ParcelId = LayoutState.ParcelId;
	R2.ObjectId = Obj2;
	R2.AssetId = DummyAssetId;
	R2.Revision = 2;
	LayoutState.AddPlacedObject(R2);

	FPlacedObjectRecord R3;
	R3.ParcelId = LayoutState.ParcelId;
	R3.ObjectId = Obj3;
	R3.AssetId = DummyAssetId;
	R3.Revision = 3;
	LayoutState.AddPlacedObject(R3);

	// 批量重建表现
	Presentation->RebuildLayoutPresentation(FParcelId(ParcelGuid), LayoutState);
	TestEqual(TEXT("Tracked object count after rebuild"), Presentation->GetTrackedObjectCount(), 3);

	// 验证句柄可查
	const FHB_PresentationHandle H1 = Presentation->FindHandle(Obj1);
	TestTrue(TEXT("Handle 1 valid"), H1.ObjectId.IsValid());
	TestEqual(TEXT("Handle 1 revision"), H1.Revision, 1);
	TestTrue(TEXT("Handle 1 default visible"), H1.bIsVisible);

	// 切换可见性
	Presentation->SetObjectVisibility(Obj1, false);
	TestFalse(TEXT("Handle 1 should be hidden"), Presentation->FindHandle(Obj1).bIsVisible);

	// 移除对象
	const bool bRemoved = Presentation->ApplyObjectRemoved(Obj2);
	TestTrue(TEXT("Object 2 removed"), bRemoved);
	TestEqual(TEXT("Tracked count after removal"), Presentation->GetTrackedObjectCount(), 2);
	TestFalse(TEXT("Handle 2 should not exist"), Presentation->FindHandle(Obj2).ObjectId.IsValid());

	// 清空
	Presentation->ResetAllPresentation();
	TestEqual(TEXT("Tracked count after reset"), Presentation->GetTrackedObjectCount(), 0);

	FHB_TestScaffolding::DestroyTestWorld(World);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
