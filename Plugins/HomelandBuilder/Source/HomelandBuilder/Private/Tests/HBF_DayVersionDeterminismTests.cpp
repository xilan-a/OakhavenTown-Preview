// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/HB_Tags.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Data/HBF_PlantAssetDefinition.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_DayVersionIdempotencyTest,
	"HomelandBuilderFarming.DayVersion.IdempotentAdvancement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_DayVersionIdempotencyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("HBF_DayVersionTestWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UHBF_FarmingSubsystem* Subsystem = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!TestNotNull(TEXT("FarmingSubsystem"), Subsystem))
	{
		GameInstance->Shutdown();
		return false;
	}

	const FHBF_TimeVersion Day1Version{1, EHBF_Season::Spring, 0};

	// 第一次推进：应当成功
	const bool bFirstAdvance = Subsystem->AdvanceDayWithVersion(Day1Version);
	TestTrue(TEXT("First advance for Day 1 should succeed"), bFirstAdvance);
	TestEqual(TEXT("Last processed time version day"), Subsystem->GetLastProcessedTimeVersion().DayIndex, 1);

	// 重复传入同一时间版本：必须幂等跳过（无副作用）
	const bool bDuplicateAdvance = Subsystem->AdvanceDayWithVersion(Day1Version);
	TestFalse(TEXT("Duplicate advance for Day 1 must be skipped as idempotent"), bDuplicateAdvance);
	TestEqual(TEXT("Last processed time version remains 1"), Subsystem->GetLastProcessedTimeVersion().DayIndex, 1);

	// 传入新的一天：应当成功
	const FHBF_TimeVersion Day2Version{2, EHBF_Season::Spring, 0};
	const bool bSecondAdvance = Subsystem->AdvanceDayWithVersion(Day2Version);
	TestTrue(TEXT("Advance for Day 2 should succeed"), bSecondAdvance);
	TestEqual(TEXT("Last processed time version updated to 2"), Subsystem->GetLastProcessedTimeVersion().DayIndex, 2);

	GameInstance->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_DeterministicHarvestYieldTest,
	"HomelandBuilderFarming.Harvest.DeterministicYieldCalculation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_DeterministicHarvestYieldTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UHBF_PlantAssetDefinition* PlantDef = NewObject<UHBF_PlantAssetDefinition>();

	FHBF_HarvestYield Yield1;
	Yield1.ItemTag = HB_Tags::Asset::Building;
	Yield1.DropChance = 1.0f;
	Yield1.MinCount = 2;
	Yield1.MaxCount = 5;
	PlantDef->HarvestYields.Add(Yield1);

	FHBF_HarvestYield Yield2;
	Yield2.ItemTag = HB_Tags::Asset::Furniture;
	Yield2.DropChance = 0.5f;
	Yield2.MinCount = 1;
	Yield2.MaxCount = 1;
	PlantDef->HarvestYields.Add(Yield2);

	const int64 WorldSeed = 987654321;
	const FPlacedObjectId PlantId(FGuid::NewGuid());
	const int32 DayIndex = 7;
	const int32 HarvestCount = 1;

	// 独立计算两次
	const TArray<FHBF_HarvestDropResult> Result1 = UHBF_FarmingSubsystem::CalculateDeterministicYield(
		WorldSeed, PlantId, DayIndex, HarvestCount, PlantDef);

	const TArray<FHBF_HarvestDropResult> Result2 = UHBF_FarmingSubsystem::CalculateDeterministicYield(
		WorldSeed, PlantId, DayIndex, HarvestCount, PlantDef);

	TestEqual(TEXT("Drop count must be deterministically identical"), Result1.Num(), Result2.Num());
	for (int32 Index = 0; Index < Result1.Num(); ++Index)
	{
		TestEqual(TEXT("Drop item tag matches"), Result1[Index].ItemTag, Result2[Index].ItemTag);
		TestEqual(TEXT("Drop quantity matches"), Result1[Index].Quantity, Result2[Index].Quantity);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_ParcelIndexingBatchTest,
	"HomelandBuilderFarming.Indexing.ParcelBatching",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_ParcelIndexingBatchTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;
	GameInstance->InitializeStandalone(TEXT("HBF_IndexingTestWorld"));
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	UHBF_FarmingSubsystem* Subsystem = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!TestNotNull(TEXT("FarmingSubsystem"), Subsystem))
	{
		GameInstance->Shutdown();
		return false;
	}

	const FParcelId Parcel1(FGuid::NewGuid());
	const FParcelId Parcel2(FGuid::NewGuid());

	const FPlacedObjectId Plant1(FGuid::NewGuid());
	const FPlacedObjectId Plant2(FGuid::NewGuid());
	const FPlacedObjectId Plant3(FGuid::NewGuid());

	FHBF_PlantInstanceData Data1;
	Data1.OwningParcel = Parcel1;
	Subsystem->SetPlantData(Plant1, Data1);

	FHBF_PlantInstanceData Data2;
	Data2.OwningParcel = Parcel1;
	Subsystem->SetPlantData(Plant2, Data2);

	FHBF_PlantInstanceData Data3;
	Data3.OwningParcel = Parcel2;
	Subsystem->SetPlantData(Plant3, Data3);

	// 验证按地皮索引
	const TArray<FPlacedObjectId> Parcel1Plants = Subsystem->GetPlantsForParcel(Parcel1);
	TestEqual(TEXT("Parcel 1 should have 2 plants"), Parcel1Plants.Num(), 2);

	const TArray<FPlacedObjectId> Parcel2Plants = Subsystem->GetPlantsForParcel(Parcel2);
	TestEqual(TEXT("Parcel 2 should have 1 plant"), Parcel2Plants.Num(), 1);

	// 移除 Plant1
	Subsystem->RemovePlantData(Plant1);
	const TArray<FPlacedObjectId> Parcel1PlantsAfterRemove = Subsystem->GetPlantsForParcel(Parcel1);
	TestEqual(TEXT("Parcel 1 should have 1 plant after removal"), Parcel1PlantsAfterRemove.Num(), 1);
	TestEqual(TEXT("Remaining plant is Plant2"), Parcel1PlantsAfterRemove[0].Value, Plant2.Value);

	GameInstance->Shutdown();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
