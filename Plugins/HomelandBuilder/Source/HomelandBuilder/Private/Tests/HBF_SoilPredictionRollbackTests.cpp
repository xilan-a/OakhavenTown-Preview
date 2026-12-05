// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Actors/HBF_SoilActor.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Engine/World.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Types/HB_Tags.h"

namespace
{
	UWorld* CreatePureSoilTestWorld()
	{
		return UWorld::CreateWorld(EWorldType::Game, false);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_SoilMultiSocketInteractionAndFertilizerRetentionTest,
	"HomelandBuilderFarming.Soil.MultiSocketInteractionAndFertilizerRetention",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_SoilMultiSocketInteractionAndFertilizerRetentionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = CreatePureSoilTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>();
	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("FarmSub"), FarmSub) || !TestNotNull(TEXT("SnapReg"), SnapReg))
	{
		World->DestroyWorld(false);
		return false;
	}

	// 1. 验证读档/重新放置时肥料数据不被清零冲掉
	const FGuid SoilId = FGuid::NewGuid();
	FHBF_SoilData PreexistingData;
	PreexistingData.bIsWatered = false;
	PreexistingData.ActiveFertilizerTag = HB_Tags::Surface::Soil;
	PreexistingData.FertilizerDaysRemaining = 5;
	FarmSub->SetSoilData(SoilId, PreexistingData);

	AHBF_SoilActor* SoilActor = World->SpawnActor<AHBF_SoilActor>();
	SoilActor->SetPlacedObjectId(SoilId);
	SoilActor->OnPlacedFromLayout_Implementation(SoilId, 1, TArray<uint8>());

	FHBF_SoilData PostLayoutData;
	TestTrue(TEXT("GetSoilData 应成功"), FarmSub->GetSoilData(SoilId, PostLayoutData));
	TestTrue(TEXT("水合状态按 Variant 更新为 true"), PostLayoutData.bIsWatered);
	TestEqual(TEXT("原有肥料 Tag 必须被完整保留"), PostLayoutData.ActiveFertilizerTag, FGameplayTag(HB_Tags::Surface::Soil));
	TestEqual(TEXT("原有肥料剩余天数必须被完整保留"), PostLayoutData.FertilizerDaysRemaining, 5);

	// 2. 验证多槽位种植箱通过 UHBF_FarmingSubsystem::DetermineSoilInteraction 统一裁决
	FHB_SnapSocket S1;
	S1.CategoryTag = HB_Tags::Surface::Soil;
	S1.SurfaceNormal = EHB_AttachDirection::Up;
	FHB_SnapSocket S2;
	S2.CategoryTag = HB_Tags::Surface::Soil;
	S2.SurfaceNormal = EHB_AttachDirection::Up;
	SnapReg->RegisterProvider(SoilId, FTransform::Identity, { S1, S2 });

	UHBF_PlantAssetDefinition* PlantDef = NewObject<UHBF_PlantAssetDefinition>(World);
	PlantDef->SeedItemTag = HB_Tags::Surface::Soil;
	FarmSub->RegisterPlantDefinition(PlantDef);

	auto EvaluateSoilAction = [&](const FGameplayTag& HeldTag) -> EHBF_SoilInteractionAction
	{
		FPlacedObjectId OutPlantId;
		UHBF_PlantAssetDefinition* OutPlantDef = nullptr;
		FHB_SnapSocketHandle OutSocket;
		FTransform OutTransform;
		FGameplayTag OutFertTag;
		int32 OutFertDays = 0;
		FText OutDisplay;
		return UHBF_FarmingSubsystem::DetermineSoilInteraction(
			World, SoilId, HeldTag, nullptr,
			OutPlantId, OutPlantDef, OutSocket, OutTransform,
			OutFertTag, OutFertDays, OutDisplay);
	};

	TestEqual(TEXT("空槽位时应提示种植"), EvaluateSoilAction(HB_Tags::Surface::Soil), EHBF_SoilInteractionAction::Plant);

	const FPlacedObjectId Plant1Id(FGuid::NewGuid());
	SnapReg->OccupySocket({ SoilId, 0 }, Plant1Id);
	TestEqual(TEXT("多槽位部分占用时依然允许种植"), EvaluateSoilAction(HB_Tags::Surface::Soil), EHBF_SoilInteractionAction::Plant);

	const FPlacedObjectId Plant2Id(FGuid::NewGuid());
	SnapReg->OccupySocket({ SoilId, 1 }, Plant2Id);
	TestEqual(TEXT("满载时不再提示种植"), EvaluateSoilAction(HB_Tags::Surface::Soil), EHBF_SoilInteractionAction::None);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_SoilActorRetainsWateringCanTagOnLayoutTest,
	"HomelandBuilderFarming.Soil.SoilActorRetainsWateringCanTagOnLayout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_SoilActorRetainsWateringCanTagOnLayoutTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UWorld* World = CreatePureSoilTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!TestNotNull(TEXT("FarmSub"), FarmSub))
	{
		World->DestroyWorld(false);
		return false;
	}

	AHBF_SoilActor* SoilActor = World->SpawnActor<AHBF_SoilActor>();
	if (!TestNotNull(TEXT("SoilActor"), SoilActor))
	{
		World->DestroyWorld(false);
		return false;
	}

	const FGameplayTag CustomWaterTag = HB_Tags::Socket::Utility;
	SoilActor->SetWateringCanTag(CustomWaterTag);

	const FGuid NewSoilId = FGuid::NewGuid();
	SoilActor->SetPlacedObjectId(NewSoilId);
	SoilActor->OnPlacedFromLayout_Implementation(NewSoilId, 0, TArray<uint8>());

	FHBF_SoilData RegisteredData;
	TestTrue(TEXT("SoilData 应该被成功写入 FarmingSubsystem"), FarmSub->GetSoilData(NewSoilId, RegisteredData));
	TestEqual(TEXT("SoilActor 保持 WateringCanTag"), SoilActor->GetWateringCanTag(), CustomWaterTag);

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
