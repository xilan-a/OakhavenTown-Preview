// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Types/HB_Tags.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "Data/HBF_FarmingRegistry.h"
#include "Settings/HBF_FarmingSettings.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Actors/HBF_PlantActor.h"
#include "Actors/HBF_SoilActor.h"
#include "Components/StaticMeshComponent.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Modules/HB_PlacementRule.h"
#include "Solvers/HB_PlacementValidation.h"
#include "Modules/HB_Rule_RequireSnap.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Settings/HB_BuildModeSettings.h"
#include "Components/HB_BuildRequestComponent.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Types/HB_SnapTypes.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace HBF_TestUtils
{
	static UWorld* CreateStandaloneTestWorld(UGameInstance*& OutGameInstance)
	{
		OutGameInstance = NewObject<UGameInstance>(GEngine);
		if (!OutGameInstance)
		{
			return nullptr;
		}
		OutGameInstance->InitializeStandalone(TEXT("HBFHarvestTransactionWorld"));
		return OutGameInstance->GetWorld();
	}

	static void DestroyStandaloneTestWorld(UGameInstance* GameInstance)
	{
		if (GameInstance)
		{
			GameInstance->Shutdown();
		}
	}

	static UWorld* CreateTestWorld()
	{
		return UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false);
	}

	static UHBF_PlantAssetDefinition* MakePlantDef(UObject* Outer, FName Name, int32 GrowthDaysPerStage, int32 NumStages, bool bRequiresWater)
	{
		UHBF_PlantAssetDefinition* PlantDef = NewObject<UHBF_PlantAssetDefinition>(Outer, Name);
		if (PlantDef)
		{
			PlantDef->GrowthDaysPerStage = GrowthDaysPerStage;
			PlantDef->NumGrowthStages = NumStages;
			PlantDef->bRequiresWater = bRequiresWater;
		}
		return PlantDef;
	}

	/**
	 * 建一套「1 株作物 + 1 块地」的最小环境：注册 registry、写好 SoilData 与 PlantData。
	 * 返回 Soil(Provider) 与 Plant 的 id，测试再按需要改它们的字段。
	 */
	struct FSinglePlantFixture
	{
		UHBF_FarmingSubsystem* Subsystem = nullptr;
		UHBF_FarmingRegistry* Registry = nullptr;
		FGuid SoilId;
		FPlacedObjectId PlantId;
	};

	static FSinglePlantFixture MakeSinglePlantFixture(
		UWorld* World, UHBF_PlantAssetDefinition* PlantDef, bool bStartWatered)
	{
		FSinglePlantFixture Fixture;
		Fixture.Subsystem = World->GetSubsystem<UHBF_FarmingSubsystem>();
		if (!Fixture.Subsystem)
		{
			return Fixture;
		}

		Fixture.Registry = NewObject<UHBF_FarmingRegistry>(World);
		Fixture.Registry->Plants.Add(PlantDef);
		Fixture.Subsystem->SetFarmingRegistry(Fixture.Registry);

		Fixture.SoilId = FGuid::NewGuid();
		FHBF_SoilData SoilData;
		SoilData.bIsWatered = bStartWatered;
		Fixture.Subsystem->SetSoilData(Fixture.SoilId, SoilData);

		Fixture.PlantId = FPlacedObjectId(FGuid::NewGuid());
		FHBF_PlantInstanceData Plant;
		Plant.AssetId = PlantDef->GetPrimaryAssetId();
		Plant.OwningObjectId = Fixture.PlantId;
		Plant.OwningProviderId = Fixture.SoilId;
		Fixture.Subsystem->SetPlantData(Fixture.PlantId, Plant);

		return Fixture;
	}

	/** 把地浇上水（AdvanceDay 每天都会把它重置为干）。 */
	static void WaterSoil(UHBF_FarmingSubsystem* Subsystem, const FGuid& SoilId)
	{
		FHBF_SoilData SoilData;
		Subsystem->GetSoilData(SoilId, SoilData);
		SoilData.bIsWatered = true;
		Subsystem->SetSoilData(SoilId, SoilData);
	}

	/** 连续推进 N 天，每天先浇水（模拟玩家勤劳浇水）。 */
	static void AdvanceWateredDays(
		UHBF_FarmingSubsystem* Subsystem, const FGuid& SoilId, int32 NumDays, EHBF_Season Season)
	{
		for (int32 Day = 0; Day < NumDays; ++Day)
		{
			WaterSoil(Subsystem, SoilId);
			Subsystem->AdvanceDayWithSeason(1, Season);
		}
	}

	static FGuid RegisterSoilLikeProvider(UHB_SnapRegistry* Registry, const FVector& OwnerLocation)
	{
		FHB_SnapSocket Socket;
		Socket.LocalOffset = FVector(0, 0, 30); // 模拟 Soil 顶面
		Socket.LocalRotation = FRotator::ZeroRotator;
		Socket.CategoryTag = HB_Tags::Surface::Soil;
		const FGuid ProviderId = FGuid::NewGuid();
		Registry->RegisterProvider(ProviderId, FTransform(FRotator::ZeroRotator, OwnerLocation), { Socket });
		return ProviderId;
	}
}



IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_PlantDefinitionDefaultRequireSnapTest,
	"HomelandBuilderFarming.Rule.PlantDefinitionDefaultRequireSnap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_PlantDefinitionDefaultRequireSnapTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World))
	{
		return false;
	}
	UHB_SnapRegistry* Registry = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("SnapRegistry"), Registry))
	{
		World->DestroyWorld(false);
		return false;
	}

	UHBF_PlantAssetDefinition* PlantDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_PlantTest"), 2, 3, true);
	TestTrue(TEXT("PlantDef has rules"), PlantDef->PlacementRules.Num() > 0);

	// 默认 PlantAssetDefinition 构造器应注入 RequireSnap (Surface.Soil/Down)
	UHB_Rule_RequireSnap* RequireSnap = nullptr;
	for (UBuildPlacementRuleBase* Rule : PlantDef->PlacementRules)
	{
		if (UHB_Rule_RequireSnap* RS = Cast<UHB_Rule_RequireSnap>(Rule))
		{
			RequireSnap = RS;
			break;
		}
	}
	TestNotNull(TEXT("default RequireSnap rule present"), RequireSnap);
	if (RequireSnap)
	{
		TestTrue(TEXT("default tag = Surface.Soil"), RequireSnap->RequiredSocketCategoryTag.MatchesTagExact(HB_Tags::Surface::Soil));
		TestEqual(TEXT("default direction Down"), (uint8)RequireSnap->AttachDirection, (uint8)EHB_AttachDirection::Down);
	}

	// 注册 Soil-like Provider，评估 Rule → 命中且输出 ResolvedSnapTransform
	const FGuid SoilProviderId = HBF_TestUtils::RegisterSoilLikeProvider(Registry, FVector::ZeroVector);
	(void)SoilProviderId;

	if (RequireSnap)
	{
		FBuildPlacementContext Context;
		Context.World = World;
		FBuildPlacementRequest Request;
		Request.RequestedTransform.Location = FVector(0, 0, 35); // 略高于 socket
		const FBuildResult R = RequireSnap->Evaluate(Context, Request, PlantDef);
		TestTrue(TEXT("Plant on Soil hit"), R.bSuccess);
		TestTrue(TEXT("ResolvedSnapTransform valid"), R.bResolvedSnapTransformValid);
	}

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_PlantPlacementValidationOverSoilProviderTest,
	"HomelandBuilderFarming.Placement.PlantPlacementOverSoilProvider",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_PlantPlacementValidationOverSoilProviderTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;
	UHB_SnapRegistry* Registry = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("Registry"), Registry))
	{
		World->DestroyWorld(false);
		return false;
	}

	UHBF_PlantAssetDefinition* PlantDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_PlantPlacementTest"), 1, 3, true);
	PlantDef->FootprintSize = FVector(10, 10, 10);

	FBuildPlacementQuery Query;
	Query.AssetDefinition = PlantDef;
	Query.World = World;
	Query.PlacementContext.World = World;
	Query.PlacementRequest.AssetId = PlantDef->GetPrimaryAssetId();
	Query.PlacementRequest.RequestedTransform.Scale3D = FVector::OneVector;

	// 无 Provider → reject
	Query.PreviewTransform = FTransform(FRotator::ZeroRotator, FVector(500, 0, 75), FVector::OneVector);
	Query.PlacementRequest.RequestedTransform.Location = Query.PreviewTransform.GetLocation();
	Query.PlacementRequest.RequestedTransform.Rotation = Query.PreviewTransform.Rotator();
	{
		const FBuildPlacementValidationResult OffSoil = UHB_PlacementValidationLibrary::ValidatePlacement(Query);
		TestFalse(TEXT("Plant placement without provider should be rejected"), OffSoil.IsAllowed());
	}

	// 注册 Provider in 0,0,0 顶面 30 → query 在 (0,0,35) 应通过
	HBF_TestUtils::RegisterSoilLikeProvider(Registry, FVector::ZeroVector);
	Query.PreviewTransform = FTransform(FRotator::ZeroRotator, FVector(0, 0, 35), FVector::OneVector);
	Query.PlacementRequest.RequestedTransform.Location = Query.PreviewTransform.GetLocation();
	Query.PlacementRequest.RequestedTransform.Rotation = Query.PreviewTransform.Rotator();
	{
		const FBuildPlacementValidationResult OnSoil = UHB_PlacementValidationLibrary::ValidatePlacement(Query);
		TestTrue(TEXT("Plant placement over Soil provider should be allowed"), OnSoil.IsAllowed());
		TestTrue(TEXT("ResolvedSnapTransform should be propagated to validation result"), OnSoil.bResolvedSnapTransformValid);
		TestEqual(TEXT("Resolved Z = 30"), OnSoil.ResolvedSnapTransform.GetLocation().Z, 30.0, 1e-3);
	}

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_FarmingSubsystemAdvanceDayTest,
	"HomelandBuilderFarming.DayTick.AdvanceDayAccumulatesDaysGrownAndResetsWater",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_FarmingSubsystemAdvanceDayTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_FarmingSubsystem* FarmSubsystem = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!TestNotNull(TEXT("FarmSubsystem"), FarmSubsystem))
	{
		World->DestroyWorld(false);
		return false;
	}

	UHBF_PlantAssetDefinition* PlantDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_PlantTest"), 2, 3, true);
	UHBF_FarmingRegistry* Registry = NewObject<UHBF_FarmingRegistry>(World);
	Registry->Plants.Add(PlantDef);
	FarmSubsystem->SetFarmingRegistry(Registry);

	// 1 个 Plant + 对应 Soil（用 OwningProviderId 关联）。
	const FGuid SoilProviderId = FGuid::NewGuid();
	{
		FHBF_SoilData SoilData;
		SoilData.bIsWatered = true;
		FarmSubsystem->SetSoilData(SoilProviderId, SoilData);
	}

	const FPlacedObjectId PlantObjId(FGuid::NewGuid());
	FHBF_PlantInstanceData Plant;
	Plant.AssetId = PlantDef->GetPrimaryAssetId();
	Plant.OwningObjectId = PlantObjId;
	Plant.OwningProviderId = SoilProviderId;
	FarmSubsystem->SetPlantData(PlantObjId, Plant);

	int32 BroadcastedDays = 0;
	const FDelegateHandle DayHandle = FarmSubsystem->OnDayAdvancedNative.AddLambda(
		[&BroadcastedDays](int32 Days) { BroadcastedDays += Days; });
	FarmSubsystem->AdvanceDay(1);
	TestEqual(TEXT("Broadcasted days"), BroadcastedDays, 1);

	{
		FHBF_PlantInstanceData OutP;
		FarmSubsystem->GetPlantData(PlantObjId, OutP);
		TestEqual(TEXT("DaysGrown after 1 day"), OutP.DaysGrown, 1);
		FHBF_SoilData OutS;
		FarmSubsystem->GetSoilData(SoilProviderId, OutS);
		TestFalse(TEXT("Watered reset"), OutS.bIsWatered);
	}

	// 未浇水 → 不增长
	FarmSubsystem->AdvanceDay(1);
	{
		FHBF_PlantInstanceData OutP;
		FarmSubsystem->GetPlantData(PlantObjId, OutP);
		TestEqual(TEXT("DaysGrown stays 1 without water"), OutP.DaysGrown, 1);
	}

	// 浇水 + AdvanceDay → 增长
	{
		FHBF_SoilData S;
		S.bIsWatered = true;
		FarmSubsystem->SetSoilData(SoilProviderId, S);
	}
	FarmSubsystem->AdvanceDay(1);
	{
		FHBF_PlantInstanceData OutP;
		FarmSubsystem->GetPlantData(PlantObjId, OutP);
		TestEqual(TEXT("DaysGrown=2 after re-water"), OutP.DaysGrown, 2);
	}

	FarmSubsystem->OnDayAdvancedNative.Remove(DayHandle);

	FarmSubsystem->ResetFarmingState();
	TestEqual(TEXT("Plants empty after reset"), FarmSubsystem->GetPlantTable().Num(), 0);
	TestEqual(TEXT("Soils empty after reset"), FarmSubsystem->GetSoilTable().Num(), 0);

	World->DestroyWorld(false);
	return true;
}

// ===========================================================================
// 作物类型系统（CropCategory / 季节 / 再生 / 果树 / 肥料 / 缺水）
// ===========================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_CropBasicMaturesAndStopsTest,
	"HomelandBuilderFarming.CropType.BasicMaturesAndStopsAccumulating",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_CropBasicMaturesAndStopsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	// 2 天/阶段 × 3 阶段 → 成熟需要 4 个有效生长日。
	UHBF_PlantAssetDefinition* PlantDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_BasicCrop"), 2, 3, true);
	PlantDef->CropCategory = EHBF_CropCategory::Basic;

	HBF_TestUtils::FSinglePlantFixture Fixture = HBF_TestUtils::MakeSinglePlantFixture(World, PlantDef, false);
	if (!TestNotNull(TEXT("Subsystem"), Fixture.Subsystem))
	{
		World->DestroyWorld(false);
		return false;
	}

	TestEqual(TEXT("Days to mature"), PlantDef->GetDaysToMature(), 4);
	TestFalse(TEXT("Not harvestable at day 0"), Fixture.Subsystem->IsPlantReadyToHarvest(Fixture.PlantId));

	HBF_TestUtils::AdvanceWateredDays(Fixture.Subsystem, Fixture.SoilId, 4, EHBF_Season::Spring);
	TestTrue(TEXT("Harvestable once mature"), Fixture.Subsystem->IsPlantReadyToHarvest(Fixture.PlantId));

	// 成熟后继续推进不应该让 DaysGrown 无限膨胀。
	HBF_TestUtils::AdvanceWateredDays(Fixture.Subsystem, Fixture.SoilId, 10, EHBF_Season::Spring);
	FHBF_PlantInstanceData OutPlant;
	Fixture.Subsystem->GetPlantData(Fixture.PlantId, OutPlant);
	TestEqual(TEXT("DaysGrown clamped at maturity"), OutPlant.DaysGrown, 4);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_CropRegrowableSingleRegrowClockTest,
	"HomelandBuilderFarming.CropType.RegrowableUsesSingleRegrowClock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_CropRegrowableSingleRegrowClockTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	// 5 阶段 × 1 天 → 成熟 4 天；收获后退回阶段 3 → 再生 1 天。
	UHBF_PlantAssetDefinition* PlantDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_RegrowCrop"), 1, 5, true);
	PlantDef->CropCategory = EHBF_CropCategory::Regrowable;
	PlantDef->RegrowStage = 3;

	HBF_TestUtils::FSinglePlantFixture Fixture = HBF_TestUtils::MakeSinglePlantFixture(World, PlantDef, false);
	if (!TestNotNull(TEXT("Subsystem"), Fixture.Subsystem))
	{
		World->DestroyWorld(false);
		return false;
	}

	TestEqual(TEXT("Regrow days derived from RegrowStage"), PlantDef->GetRegrowDaysToMature(), 1);

	HBF_TestUtils::AdvanceWateredDays(Fixture.Subsystem, Fixture.SoilId, 4, EHBF_Season::Spring);
	TestTrue(TEXT("First harvest available at maturity"), Fixture.Subsystem->IsPlantReadyToHarvest(Fixture.PlantId));

	// 模拟一次收获（不走库存路径，只复制 TryHarvestPlant 对再生作物做的状态改动）。
	{
		FHBF_PlantInstanceData Plant;
		Fixture.Subsystem->GetPlantData(Fixture.PlantId, Plant);
		Plant.HarvestCount = 1;
		Plant.DaysSinceLastHarvest = 0;
		Plant.DaysGrown = PlantDef->RegrowStage * PlantDef->GrowthDaysPerStage;
		Fixture.Subsystem->SetPlantData(Fixture.PlantId, Plant);
	}
	TestFalse(TEXT("Not harvestable immediately after harvest"),
		Fixture.Subsystem->IsPlantReadyToHarvest(Fixture.PlantId));

	// 关键回归：再生只需要 GetRegrowDaysToMature() 天，不应该是「先长回成熟 + 再等再生天数」。
	HBF_TestUtils::AdvanceWateredDays(Fixture.Subsystem, Fixture.SoilId, 1, EHBF_Season::Spring);
	TestTrue(TEXT("Harvestable again after exactly RegrowDays"),
		Fixture.Subsystem->IsPlantReadyToHarvest(Fixture.PlantId));

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_CropRegrowableRespectsMaxHarvestCountTest,
	"HomelandBuilderFarming.CropType.RegrowableRespectsMaxHarvestCount",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_CropRegrowableRespectsMaxHarvestCountTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_PlantAssetDefinition* PlantDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_LimitedRegrow"), 1, 2, false);
	PlantDef->CropCategory = EHBF_CropCategory::Regrowable;
	PlantDef->MaxHarvestCount = 2;

	HBF_TestUtils::FSinglePlantFixture Fixture = HBF_TestUtils::MakeSinglePlantFixture(World, PlantDef, false);
	if (!TestNotNull(TEXT("Subsystem"), Fixture.Subsystem))
	{
		World->DestroyWorld(false);
		return false;
	}

	FHBF_PlantInstanceData Plant;
	Fixture.Subsystem->GetPlantData(Fixture.PlantId, Plant);
	Plant.DaysGrown = PlantDef->GetDaysToMature();
	Plant.HarvestCount = 2; // 已经达到上限
	Plant.DaysSinceLastHarvest = 999;
	Fixture.Subsystem->SetPlantData(Fixture.PlantId, Plant);

	TestFalse(TEXT("Exhausted plant is no longer harvestable"),
		Fixture.Subsystem->IsPlantReadyToHarvest(Fixture.PlantId));

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_CropFruitTreeSeasonAndIntervalTest,
	"HomelandBuilderFarming.CropType.FruitTreeSeasonAndInterval",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_CropFruitTreeSeasonAndIntervalTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_PlantAssetDefinition* PlantDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_AppleTree"), 1, 3, false);
	PlantDef->CropCategory = EHBF_CropCategory::FruitTree;
	PlantDef->FruitProductionIntervalDays = 3;
	PlantDef->OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::Unaffected; // 树不会因为过季而死
	// 只在秋天产果。
	PlantDef->FruitSeasons = 1 << static_cast<uint8>(EHBF_Season::Autumn);

	HBF_TestUtils::FSinglePlantFixture Fixture = HBF_TestUtils::MakeSinglePlantFixture(World, PlantDef, false);
	if (!TestNotNull(TEXT("Subsystem"), Fixture.Subsystem))
	{
		World->DestroyWorld(false);
		return false;
	}

	// 长到成熟（不需要浇水）。
	Fixture.Subsystem->AdvanceDayWithSeason(2, EHBF_Season::Spring);
	FHBF_PlantInstanceData Plant;
	Fixture.Subsystem->GetPlantData(Fixture.PlantId, Plant);
	TestEqual(TEXT("Tree matured"), Plant.DaysGrown, PlantDef->GetDaysToMature());

	// 非产果季：即使推进很多天也不该攒出产果进度。
	Fixture.Subsystem->AdvanceDayWithSeason(10, EHBF_Season::Spring);
	Fixture.Subsystem->GetPlantData(Fixture.PlantId, Plant);
	TestEqual(TEXT("No fruit timer progress out of fruiting season"), Plant.DaysSinceLastHarvest, 0);
	TestFalse(TEXT("Not harvestable out of fruiting season"),
		Fixture.Subsystem->IsPlantReadyToHarvest(Fixture.PlantId));

	// 产果季但还没到间隔。
	Fixture.Subsystem->AdvanceDayWithSeason(2, EHBF_Season::Autumn);
	TestFalse(TEXT("Not harvestable before the production interval elapses"),
		Fixture.Subsystem->IsPlantReadyToHarvest(Fixture.PlantId));

	// 到达间隔。
	Fixture.Subsystem->AdvanceDayWithSeason(1, EHBF_Season::Autumn);
	TestTrue(TEXT("Harvestable once the production interval elapses"),
		Fixture.Subsystem->IsPlantReadyToHarvest(Fixture.PlantId));

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_CropOutOfSeasonBehaviorTest,
	"HomelandBuilderFarming.CropType.OutOfSeasonBehavior",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_CropOutOfSeasonBehaviorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_FarmingSubsystem* Subsystem = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		World->DestroyWorld(false);
		return false;
	}

	const int32 SpringOnly = 1 << static_cast<uint8>(EHBF_Season::Spring);

	UHBF_PlantAssetDefinition* DieDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_SeasonDie"), 1, 3, false);
	DieDef->GrowSeasons = SpringOnly;
	DieDef->OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::Die;

	UHBF_PlantAssetDefinition* StopDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_SeasonStop"), 1, 3, false);
	StopDef->GrowSeasons = SpringOnly;
	StopDef->OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::StopGrowing;

	UHBF_PlantAssetDefinition* GreenhouseDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_SeasonUnaffected"), 1, 3, false);
	GreenhouseDef->GrowSeasons = SpringOnly;
	GreenhouseDef->OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::Unaffected;

	UHBF_FarmingRegistry* Registry = NewObject<UHBF_FarmingRegistry>(World);
	Subsystem->SetFarmingRegistry(Registry);
	// 三个定义都没有种子 Tag，直接登记进 AssetId 索引。
	Subsystem->RegisterPlantDefinition(DieDef);
	Subsystem->RegisterPlantDefinition(StopDef);
	Subsystem->RegisterPlantDefinition(GreenhouseDef);

	auto AddPlant = [Subsystem](UHBF_PlantAssetDefinition* Def)
	{
		const FPlacedObjectId Id(FGuid::NewGuid());
		FHBF_PlantInstanceData Plant;
		Plant.AssetId = Def->GetPrimaryAssetId();
		Plant.OwningObjectId = Id;
		Subsystem->SetPlantData(Id, Plant);
		return Id;
	};

	const FPlacedObjectId DieId = AddPlant(DieDef);
	const FPlacedObjectId StopId = AddPlant(StopDef);
	const FPlacedObjectId GreenhouseId = AddPlant(GreenhouseDef);

	Subsystem->AdvanceDayWithSeason(1, EHBF_Season::Winter);

	FHBF_PlantInstanceData Out;
	Subsystem->GetPlantData(DieId, Out);
	TestTrue(TEXT("Die crop withers out of season"), Out.bIsDead);

	Subsystem->GetPlantData(StopId, Out);
	TestFalse(TEXT("StopGrowing crop survives out of season"), Out.bIsDead);
	TestEqual(TEXT("StopGrowing crop makes no progress out of season"), Out.DaysGrown, 0);

	Subsystem->GetPlantData(GreenhouseId, Out);
	TestFalse(TEXT("Unaffected crop survives out of season"), Out.bIsDead);
	TestEqual(TEXT("Unaffected crop keeps growing out of season"), Out.DaysGrown, 1);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_CropDroughtDeathTest,
	"HomelandBuilderFarming.CropType.DroughtKillsAfterMaxDaysWithoutWater",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_CropDroughtDeathTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_PlantAssetDefinition* PlantDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_ThirstyCrop"), 1, 3, true);
	PlantDef->MaxDaysWithoutWater = 3;

	HBF_TestUtils::FSinglePlantFixture Fixture = HBF_TestUtils::MakeSinglePlantFixture(World, PlantDef, false);
	if (!TestNotNull(TEXT("Subsystem"), Fixture.Subsystem))
	{
		World->DestroyWorld(false);
		return false;
	}

	Fixture.Subsystem->AdvanceDayWithSeason(2, EHBF_Season::Spring); // 缺水 2 天
	FHBF_PlantInstanceData Out;
	Fixture.Subsystem->GetPlantData(Fixture.PlantId, Out);
	TestFalse(TEXT("Alive after 2 dry days"), Out.bIsDead);
	TestEqual(TEXT("Dry day counter"), Out.DaysWithoutWater, 2);

	// 浇一次水应该把干旱计数清零。
	HBF_TestUtils::AdvanceWateredDays(Fixture.Subsystem, Fixture.SoilId, 1, EHBF_Season::Spring);
	Fixture.Subsystem->GetPlantData(Fixture.PlantId, Out);
	TestEqual(TEXT("Watering resets the dry day counter"), Out.DaysWithoutWater, 0);

	Fixture.Subsystem->AdvanceDayWithSeason(3, EHBF_Season::Spring);
	Fixture.Subsystem->GetPlantData(Fixture.PlantId, Out);
	TestTrue(TEXT("Dies once MaxDaysWithoutWater is reached"), Out.bIsDead);

	// 默认值 0 = 永不因缺水枯死（向后兼容）。
	UHBF_PlantAssetDefinition* ToughDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_ToughCrop"), 1, 3, true);
	TestEqual(TEXT("MaxDaysWithoutWater defaults to disabled"), ToughDef->MaxDaysWithoutWater, 0);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_FertilizerAcceleratesGrowthTest,
	"HomelandBuilderFarming.Fertilizer.BonusGrowthDaysApply",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_FertilizerAcceleratesGrowthTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_PlantAssetDefinition* PlantDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_FertilizedCrop"), 1, 5, true);
	HBF_TestUtils::FSinglePlantFixture Fixture = HBF_TestUtils::MakeSinglePlantFixture(World, PlantDef, false);
	if (!TestNotNull(TEXT("Subsystem"), Fixture.Subsystem))
	{
		World->DestroyWorld(false);
		return false;
	}

	// 用一个原生已注册的 Tag 当肥料 Tag —— 具体是哪个 Tag 对本测试无所谓，
	// 只要 SoilData 与 FertilizerEffects 里用的是同一个即可。
	const FGameplayTag FertilizerTag = HB_Tags::Surface::Soil;

	FHBF_FertilizerEffect Effect;
	Effect.BonusGrowthDaysPerDay = 1; // 一天当两天
	Fixture.Registry->FertilizerEffects.Add(FertilizerTag, Effect);

	FHBF_SoilData SoilData;
	Fixture.Subsystem->GetSoilData(Fixture.SoilId, SoilData);
	SoilData.ActiveFertilizerTag = FertilizerTag;
	SoilData.FertilizerDaysRemaining = 5;
	SoilData.bIsWatered = true;
	Fixture.Subsystem->SetSoilData(Fixture.SoilId, SoilData);

	Fixture.Subsystem->AdvanceDayWithSeason(1, EHBF_Season::Spring);

	FHBF_PlantInstanceData Out;
	Fixture.Subsystem->GetPlantData(Fixture.PlantId, Out);
	TestEqual(TEXT("Fertilized day counts double"), Out.DaysGrown, 2);

	// 肥料天数应该同步递减。
	Fixture.Subsystem->GetSoilData(Fixture.SoilId, SoilData);
	TestEqual(TEXT("Fertilizer days decremented"), SoilData.FertilizerDaysRemaining, 4);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_AutoWaterOnlyOutdoorSoilTest,
	"HomelandBuilderFarming.Weather.AutoWaterOnlyAffectsOutdoorSoil",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_AutoWaterOnlyOutdoorSoilTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_FarmingSubsystem* Subsystem = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		World->DestroyWorld(false);
		return false;
	}

	const FGuid OutdoorSoil = FGuid::NewGuid();
	const FGuid GreenhouseSoil = FGuid::NewGuid();
	{
		FHBF_SoilData Outdoor;
		Outdoor.bIsOutdoor = true;
		Subsystem->SetSoilData(OutdoorSoil, Outdoor);

		FHBF_SoilData Indoor;
		Indoor.bIsOutdoor = false;
		Subsystem->SetSoilData(GreenhouseSoil, Indoor);
	}

	Subsystem->AutoWaterAllSoil();

	FHBF_SoilData Out;
	Subsystem->GetSoilData(OutdoorSoil, Out);
	TestTrue(TEXT("Rain waters outdoor soil"), Out.bIsWatered);

	Subsystem->GetSoilData(GreenhouseSoil, Out);
	TestFalse(TEXT("Rain does not reach indoor soil"), Out.bIsWatered);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_SpreadingStemIsNotHarvestableTest,
	"HomelandBuilderFarming.CropType.SpreadingStemIsNotHarvestable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_SpreadingStemIsNotHarvestableTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_PlantAssetDefinition* StemDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_PumpkinStem"), 1, 2, true);
	StemDef->CropCategory = EHBF_CropCategory::Spreading;
	StemDef->SpreadIntervalDays = 2;

	HBF_TestUtils::FSinglePlantFixture Fixture = HBF_TestUtils::MakeSinglePlantFixture(World, StemDef, false);
	if (!TestNotNull(TEXT("Subsystem"), Fixture.Subsystem))
	{
		World->DestroyWorld(false);
		return false;
	}

	// 长到成熟后再攒够产果间隔。
	HBF_TestUtils::AdvanceWateredDays(Fixture.Subsystem, Fixture.SoilId, 4, EHBF_Season::Spring);

	FHBF_PlantInstanceData Out;
	Fixture.Subsystem->GetPlantData(Fixture.PlantId, Out);
	TestEqual(TEXT("Stem matured"), Out.DaysGrown, StemDef->GetDaysToMature());
	TestTrue(TEXT("Stem accumulated spread timer"), Out.DaysSinceLastHarvest >= StemDef->SpreadIntervalDays);

	// 梗本身永远不可收获 —— 玩家收的是它产出的果实对象。
	TestFalse(TEXT("Stem itself is never harvestable"),
		Fixture.Subsystem->IsPlantReadyToHarvest(Fixture.PlantId));

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_DeadPlantIsNotHarvestableButClearableTest,
	"HomelandBuilderFarming.CropType.DeadPlantIsNotHarvestable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_DeadPlantIsNotHarvestableButClearableTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_PlantAssetDefinition* PlantDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_DeadCrop"), 1, 2, false);
	HBF_TestUtils::FSinglePlantFixture Fixture = HBF_TestUtils::MakeSinglePlantFixture(World, PlantDef, false);
	if (!TestNotNull(TEXT("Subsystem"), Fixture.Subsystem))
	{
		World->DestroyWorld(false);
		return false;
	}

	FHBF_PlantInstanceData Plant;
	Fixture.Subsystem->GetPlantData(Fixture.PlantId, Plant);
	Plant.DaysGrown = PlantDef->GetDaysToMature();
	Plant.bIsDead = true;
	Fixture.Subsystem->SetPlantData(Fixture.PlantId, Plant);

	TestTrue(TEXT("Dead plant reports dead"), Fixture.Subsystem->IsPlantDead(Fixture.PlantId));
	TestFalse(TEXT("Dead plant is not harvestable even when mature"),
		Fixture.Subsystem->IsPlantReadyToHarvest(Fixture.PlantId));

	// 没有 parcel / authority service 时清除应当安全失败，而不是崩溃。
	TestFalse(TEXT("Clearing without a valid parcel fails cleanly"),
		Fixture.Subsystem->TryClearDeadPlant(Fixture.PlantId, nullptr));

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_SnapRegistryQueryFreeSocketsTest,
	"HomelandBuilderFarming.Snap.QueryFreeSocketsSkipsOccupied",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_SnapRegistryQueryFreeSocketsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;
	UHB_SnapRegistry* Registry = World->GetSubsystem<UHB_SnapRegistry>();
	if (!TestNotNull(TEXT("SnapRegistry"), Registry))
	{
		World->DestroyWorld(false);
		return false;
	}

	const FGuid NearProvider = HBF_TestUtils::RegisterSoilLikeProvider(Registry, FVector(0, 0, 0));
	const FGuid MidProvider = HBF_TestUtils::RegisterSoilLikeProvider(Registry, FVector(100, 0, 0));
	HBF_TestUtils::RegisterSoilLikeProvider(Registry, FVector(5000, 0, 0)); // 半径外

	TArray<FHB_SnapSocketHandle> Free;
	Registry->QueryFreeSockets(HB_Tags::Surface::Soil, EHB_AttachDirection::Down, FVector::ZeroVector, 500.f, Free);
	TestEqual(TEXT("Only sockets inside the radius are returned"), Free.Num(), 2);
	if (Free.Num() == 2)
	{
		TestEqual(TEXT("Results are sorted nearest-first"), Free[0].ProviderId, NearProvider);
	}

	// 占用最近的那个 → 只剩一个候选。
	FHB_SnapSocketHandle NearHandle;
	NearHandle.ProviderId = NearProvider;
	NearHandle.SocketIndex = 0;
	Registry->OccupySocket(NearHandle, FPlacedObjectId(FGuid::NewGuid()));

	Registry->QueryFreeSockets(HB_Tags::Surface::Soil, EHB_AttachDirection::Down, FVector::ZeroVector, 500.f, Free);
	TestEqual(TEXT("Occupied sockets are skipped"), Free.Num(), 1);
	if (Free.Num() == 1)
	{
		TestEqual(TEXT("Remaining candidate is the mid provider"), Free[0].ProviderId, MidProvider);
	}

	// 半径 <= 0 表示不限距离。
	Registry->QueryFreeSockets(HB_Tags::Surface::Soil, EHB_AttachDirection::Down, FVector::ZeroVector, -1.f, Free);
	TestEqual(TEXT("Unbounded query reaches the far provider"), Free.Num(), 2);

	World->DestroyWorld(false);
	return true;
}

// ===========================================================================
// 策划配置易用性：注册表自动派生种子 Tag、一键生成阶段变体、资产校验
// ===========================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_RegistryDerivesSeedTagFromPlantsArrayTest,
	"HomelandBuilderFarming.Authoring.RegistryDerivesSeedTagFromPlantsArray",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_RegistryDerivesSeedTagFromPlantsArrayTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_FarmingSubsystem* Subsystem = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		World->DestroyWorld(false);
		return false;
	}

	// 策划的操作只有一步：把作物拖进 Plants 数组。种子 Tag 写在作物资产自己身上。
	const FGameplayTag SeedTag = HB_Tags::Surface::Soil; // 借用一个已注册的原生 Tag 当种子 Tag
	UHBF_PlantAssetDefinition* PlantDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_AuthoringCrop"), 1, 3, true);
	PlantDef->SeedItemTag = SeedTag;

	UHBF_FarmingRegistry* Registry = NewObject<UHBF_FarmingRegistry>(World);
	Registry->Plants.Add(PlantDef);
	// 故意不往 SeedToPlantMap 里填任何东西。
	Subsystem->SetFarmingRegistry(Registry);

	TestEqual(TEXT("Seed tag lookup works without any legacy map entry"),
		Subsystem->GetPlantDefinitionBySeedTag(SeedTag), PlantDef);
	TestEqual(TEXT("AssetId lookup also works"),
		Subsystem->GetPlantDefinitionByAssetId(PlantDef->GetPrimaryAssetId()), PlantDef);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_RegistryIndexesSpreadFruitAndWildPlantsTest,
	"HomelandBuilderFarming.Authoring.RegistryIndexesSpreadFruitAndWildPlants",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_RegistryIndexesSpreadFruitAndWildPlantsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_FarmingSubsystem* Subsystem = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		World->DestroyWorld(false);
		return false;
	}

	// 蔓延果实没有种子 Tag、也不在 Plants 里，但梗引用了它 —— 索引应该顺着引用把它一起收进来，
	// 否则 AdvanceDay 反查不到果实的配置。
	UHBF_PlantAssetDefinition* FruitDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_AuthoringFruit"), 1, 1, false);
	UHBF_PlantAssetDefinition* StemDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_AuthoringStem"), 1, 2, true);
	StemDef->CropCategory = EHBF_CropCategory::Spreading;
	StemDef->SpreadFruitDefinition = FruitDef;

	UHBF_FarmingRegistry* Registry = NewObject<UHBF_FarmingRegistry>(World);
	Registry->Plants.Add(StemDef);
	Subsystem->SetFarmingRegistry(Registry);

	TestEqual(TEXT("Stem is indexed"),
		Subsystem->GetPlantDefinitionByAssetId(StemDef->GetPrimaryAssetId()), StemDef);
	TestEqual(TEXT("Spread fruit is indexed via the stem reference"),
		Subsystem->GetPlantDefinitionByAssetId(FruitDef->GetPrimaryAssetId()), FruitDef);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_PlantAndSoilCollisionAndVisualCDOTest,
	"HomelandBuilderFarming.UX.PlantAndSoilCDO",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_PlantAndSoilCollisionAndVisualCDOTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const AHBF_PlantActor* PlantCDO = GetDefault<AHBF_PlantActor>();
	const AHBF_SoilActor* SoilCDO = GetDefault<AHBF_SoilActor>();
	if (!TestNotNull(TEXT("Plant CDO"), PlantCDO) || !TestNotNull(TEXT("Soil CDO"), SoilCDO)) return false;

	const UStaticMeshComponent* PlantMesh = PlantCDO->GetRootMeshComponent();
	const UStaticMeshComponent* SoilMesh = SoilCDO->GetRootMeshComponent();
	if (!TestNotNull(TEXT("Plant root mesh component"), PlantMesh) || !TestNotNull(TEXT("Soil root mesh component"), SoilMesh)) return false;

	TestNotNull(TEXT("Plant CDO has default StaticMesh"), PlantMesh->GetStaticMesh().Get());
	TestEqual(TEXT("Plant blocks Visibility for inspect & demolish"),
		PlantMesh->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
	TestEqual(TEXT("Plant ignores Pawn collision"),
		PlantMesh->GetCollisionResponseToChannel(ECC_Pawn), ECR_Ignore);
	TestEqual(TEXT("Plant ignores Camera collision"),
		PlantMesh->GetCollisionResponseToChannel(ECC_Camera), ECR_Ignore);

	TestNotNull(TEXT("Soil CDO has default StaticMesh"), SoilMesh->GetStaticMesh().Get());
	TestEqual(TEXT("Soil blocks Visibility"),
		SoilMesh->GetCollisionResponseToChannel(ECC_Visibility), ECR_Block);
	TestEqual(TEXT("Soil ignores Pawn collision"),
		SoilMesh->GetCollisionResponseToChannel(ECC_Pawn), ECR_Ignore);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_SoilRuntimeStateEncodeDecodeTest,
	"HomelandBuilderFarming.UX.SoilRuntimeStateRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_SoilRuntimeStateEncodeDecodeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FHBF_SoilData InSoil;
	InSoil.bIsWatered = true;
	InSoil.bIsOutdoor = false;
	InSoil.ActiveFertilizerTag = HB_Tags::Surface::Soil;
	InSoil.FertilizerDaysRemaining = 4;

	const TArray<uint8> Encoded = UHBF_FarmingSubsystem::EncodeSoilRuntimeState(InSoil, /*bWildPreferred=*/true);
	TestTrue(TEXT("Encoded buffer is non-empty"), Encoded.Num() >= 8);

	bool bDecodedWatered = false;
	bool bDecodedOutdoor = true;
	bool bDecodedWild = false;
	FGameplayTag DecodedFertTag;
	int32 DecodedFertDays = 0;
	TestTrue(TEXT("DecodeSoilRuntimeState succeeds"),
		UHBF_FarmingSubsystem::DecodeSoilRuntimeState(
			Encoded, bDecodedWatered, bDecodedOutdoor, bDecodedWild, DecodedFertTag, DecodedFertDays));

	TestEqual(TEXT("Watered flag round-trips"), bDecodedWatered, true);
	TestEqual(TEXT("Outdoor flag round-trips"), bDecodedOutdoor, false);
	TestEqual(TEXT("Wild preferred flag round-trips"), bDecodedWild, true);
	TestTrue(TEXT("Fertilizer tag round-trips"), DecodedFertTag.MatchesTagExact(HB_Tags::Surface::Soil));
	TestEqual(TEXT("Fertilizer days round-trips"), DecodedFertDays, 4);

	const TArray<uint8> BadBytes = { 0x01, 0x02, 0x03 };
	TestFalse(TEXT("Malformed bytes fail decode cleanly"),
		UHBF_FarmingSubsystem::DecodeSoilRuntimeState(
			BadBytes, bDecodedWatered, bDecodedOutdoor, bDecodedWild, DecodedFertTag, DecodedFertDays));

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;
	AHBF_SoilActor* SoilActor = World->SpawnActor<AHBF_SoilActor>();
	if (TestNotNull(TEXT("SoilActor"), SoilActor))
	{
		SoilActor->ApplySavedRuntimeState(Encoded);
		TestTrue(TEXT("SoilActor watered updated from RuntimeState"), SoilActor->GetIsWatered());
		TestFalse(TEXT("SoilActor outdoor updated from RuntimeState"), SoilActor->GetIsOutdoor());
		TestTrue(TEXT("SoilActor wild preferred updated from RuntimeState"), SoilActor->IsWildSpawnPreferred());

		const TArray<uint8> ReCaptured = SoilActor->CaptureRuntimeStateForSave_Implementation();
		bool bReWatered = false;
		bool bReOutdoor = true;
		bool bReWild = false;
		FGameplayTag ReFertTag;
		int32 ReFertDays = 0;
		TestTrue(TEXT("Re-captured RuntimeState decodes cleanly"),
			UHBF_FarmingSubsystem::DecodeSoilRuntimeState(
				ReCaptured, bReWatered, bReOutdoor, bReWild, ReFertTag, ReFertDays));
		TestTrue(TEXT("Re-captured watered preserved"), bReWatered);
		TestFalse(TEXT("Re-captured outdoor preserved"), bReOutdoor);
		TestTrue(TEXT("Re-captured wild preferred preserved"), bReWild);
		TestEqual(TEXT("Re-captured fertilizer days preserved"), ReFertDays, 4);
	}

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_InspectFeedbackAndWildScopingTest,
	"HomelandBuilderFarming.UX.InspectAndWildScoping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_InspectFeedbackAndWildScopingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = nullptr;
	UWorld* World = HBF_TestUtils::CreateStandaloneTestWorld(GameInstance);
	if (!TestNotNull(TEXT("Standalone world"), World)) return false;

	UHBF_PlantAssetDefinition* PlantDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_InspectCrop"), 1, 3, true);
	PlantDef->DisplayName = FText::FromString(TEXT("TestInspectCrop"));
	HBF_TestUtils::FSinglePlantFixture Fixture = HBF_TestUtils::MakeSinglePlantFixture(World, PlantDef, true);
	if (!TestNotNull(TEXT("Subsystem"), Fixture.Subsystem))
	{
		HBF_TestUtils::DestroyStandaloneTestWorld(GameInstance);
		return false;
	}

	FText PlantTitle;
	FText PlantBody;
	TestTrue(TEXT("BuildPlantInspectFeedback succeeds"),
		UHBF_FarmingSubsystem::BuildPlantInspectFeedback(World, Fixture.PlantId, PlantTitle, PlantBody));
	TestFalse(TEXT("Plant inspect title non-empty"), PlantTitle.IsEmpty());
	TestFalse(TEXT("Plant inspect body non-empty"), PlantBody.IsEmpty());

	FText SoilTitle;
	FText SoilBody;
	TestTrue(TEXT("BuildSoilInspectFeedback succeeds"),
		UHBF_FarmingSubsystem::BuildSoilInspectFeedback(World, Fixture.SoilId, SoilTitle, SoilBody));
	TestFalse(TEXT("Soil inspect title non-empty"), SoilTitle.IsEmpty());
	TestFalse(TEXT("Soil inspect body non-empty"), SoilBody.IsEmpty());

	const FGuid WildSoilId = FGuid::NewGuid();
	FHBF_SoilData WildSoilData;
	Fixture.Subsystem->SetSoilData(WildSoilId, WildSoilData);
	TestFalse(TEXT("HasAnyWildPreferredSoil initially false"), Fixture.Subsystem->HasAnyWildPreferredSoil());

	Fixture.Subsystem->SetSoilWildSpawnPreferred(WildSoilId, true);
	TestTrue(TEXT("Wild soil marked preferred"), Fixture.Subsystem->IsSoilWildSpawnPreferred(WildSoilId));
	TestFalse(TEXT("Normal farmland soil not wild-preferred"), Fixture.Subsystem->IsSoilWildSpawnPreferred(Fixture.SoilId));
	TestTrue(TEXT("HasAnyWildPreferredSoil becomes true"), Fixture.Subsystem->HasAnyWildPreferredSoil());

	Fixture.Subsystem->RemoveSoilData(WildSoilId);
	TestFalse(TEXT("Removing soil clears wild preferred entry"), Fixture.Subsystem->HasAnyWildPreferredSoil());

	HBF_TestUtils::DestroyStandaloneTestWorld(GameInstance);
	return true;
}

#if WITH_EDITOR

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_GenerateGrowthStageVariantsTest,
	"HomelandBuilderFarming.Authoring.GenerateGrowthStageVariants",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_GenerateGrowthStageVariantsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_PlantAssetDefinition* PlantDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_VariantGen"), 2, 4, true);
	PlantDef->DeadVariantBits = 4;

	// 预先手配阶段 2 的变体（带一个自定义名字），生成器不能覆盖它。
	FBuildVariantDefinition Existing;
	Existing.VariantBits = 2;
	Existing.VariantId = FName(TEXT("HandAuthored"));
	PlantDef->Variants.Add(Existing);

	PlantDef->GenerateGrowthStageVariants();

	// 阶段 0~3 + 枯萎 4 = 5 条
	TestEqual(TEXT("One variant per stage plus the withered one"), PlantDef->Variants.Num(), 5);
	for (int32 Stage = 0; Stage < 4; ++Stage)
	{
		const bool bHas = PlantDef->Variants.ContainsByPredicate(
			[Stage](const FBuildVariantDefinition& V) { return V.VariantBits == Stage; });
		TestTrue(*FString::Printf(TEXT("Stage %d variant exists"), Stage), bHas);
	}
	const bool bHasDead = PlantDef->Variants.ContainsByPredicate(
		[](const FBuildVariantDefinition& V) { return V.VariantBits == 4; });
	TestTrue(TEXT("Withered variant exists"), bHasDead);

	// 手配的那条必须原样保留。
	const FBuildVariantDefinition* Stage2 = PlantDef->Variants.FindByPredicate(
		[](const FBuildVariantDefinition& V) { return V.VariantBits == 2; });
	if (TestNotNull(TEXT("Stage 2 variant"), Stage2))
	{
		TestEqual(TEXT("Hand-authored variant is preserved"), Stage2->VariantId, FName(TEXT("HandAuthored")));
	}

	// 变体按阶段升序排列，面板里读起来和生长顺序一致。
	for (int32 Index = 1; Index < PlantDef->Variants.Num(); ++Index)
	{
		TestTrue(TEXT("Variants sorted by VariantBits"),
			PlantDef->Variants[Index - 1].VariantBits < PlantDef->Variants[Index].VariantBits);
	}

	// 再点一次应当是幂等的。
	const int32 CountBefore = PlantDef->Variants.Num();
	PlantDef->GenerateGrowthStageVariants();
	TestEqual(TEXT("Running the tool twice changes nothing"), PlantDef->Variants.Num(), CountBefore);

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_GenericPlantActorTest,
	"HomelandBuilderFarming.Authoring.GenericPlantActor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_GenericPlantActorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const AHBF_PlantActor* PlantCDO = GetDefault<AHBF_PlantActor>();
	if (!TestNotNull(TEXT("Generic plant CDO"), PlantCDO))
	{
		return false;
	}

	TestNotNull(TEXT("Generic plant owns an interactable component"),
		PlantCDO->GetPlantInteractableComponent());
	TestFalse(TEXT("Generic plant does not tick"),
		PlantCDO->PrimaryActorTick.bCanEverTick);
	TestFalse(TEXT("Generic plant is not replicated"),
		PlantCDO->GetIsReplicated());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_PlantInteractionRequestAuthorityTest,
	"HomelandBuilderFarming.Network.PlantInteractionUsesStableObjectId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_PlantInteractionRequestAuthorityTest::RunTest(
	const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GameInstance = nullptr;
	UWorld* World = HBF_TestUtils::CreateStandaloneTestWorld(GameInstance);
	if (!TestNotNull(TEXT("Standalone world"), World))
	{
		return false;
	}

	UHBF_FarmingSubsystem* FarmSubsystem =
		World->GetSubsystem<UHBF_FarmingSubsystem>();
	AParcelRuntimeActor* Parcel = World->SpawnActor<AParcelRuntimeActor>();
	APlayerController* PlayerController =
		World->SpawnActor<APlayerController>();
	APawn* Pawn = World->SpawnActor<ADefaultPawn>();
	if (!TestNotNull(TEXT("Farming subsystem"), FarmSubsystem)
		|| !TestNotNull(TEXT("Parcel"), Parcel)
		|| !TestNotNull(TEXT("PlayerController"), PlayerController)
		|| !TestNotNull(TEXT("Pawn"), Pawn))
	{
		HBF_TestUtils::DestroyStandaloneTestWorld(GameInstance);
		return false;
	}
	PlayerController->Possess(Pawn);

	const FParcelId ParcelId(FGuid::NewGuid());
	FParcelDefinition ParcelDefinition;
	ParcelDefinition.ParcelId = ParcelId;
	Parcel->SetParcelDefinition(ParcelDefinition);
	UHB_ParcelRegistry::Get(World)->RegisterParcel(Parcel);

	UHBF_PlantAssetDefinition* PlantDefinition =
		HBF_TestUtils::MakePlantDef(
			World, TEXT("DA_PlantInteractionRequest"), 1, 2, false);
	const FPlacedObjectId PlantId(FGuid::NewGuid());
	FPlacedObjectRecord Record;
	Record.ParcelId = ParcelId;
	Record.ObjectId = PlantId;
	Record.AssetId = PlantDefinition->GetPrimaryAssetId();
	Record.Transform.Location = FVector(2000.0f, 0.0f, 0.0f);
	FBuildLayoutState Layout;
	Layout.ParcelId = ParcelId;
	Layout.PlacedObjects.Add(Record);
	Parcel->SetLayoutState(Layout);

	FHBF_PlantInstanceData PlantData;
	PlantData.bIsDead = true;
	PlantData.AssetId = Record.AssetId;
	PlantData.OwningObjectId = PlantId;
	PlantData.OwningParcel = ParcelId;
	FarmSubsystem->SetPlantData(PlantId, PlantData);

	UHB_BuildRequestComponent* RequestComponent =
		NewObject<UHB_BuildRequestComponent>(PlayerController);
	RequestComponent->RegisterComponent();

	UHBF_FarmingSettings* FarmingSettings =
		GetMutableDefault<UHBF_FarmingSettings>();
	UHB_BuildModeSettings* BuildSettings =
		GetMutableDefault<UHB_BuildModeSettings>();
	const float PreviousDistance = FarmingSettings->PlantInteractionMaxDistance;
	const int32 PreviousRate = BuildSettings->MaxServerRequestsPerSecond;
	FarmingSettings->PlantInteractionMaxDistance = 500.0f;
	BuildSettings->MaxServerRequestsPerSecond = 20;

	RequestComponent->Server_RequestPlantInteraction_Implementation(PlantId);
	FPlacedObjectRecord RemainingRecord;
	TestTrue(TEXT("Out-of-range request is rejected"),
		Parcel->GetBuildReplicationComponent()->FindRecord(
			PlantId, RemainingRecord));

	TestTrue(TEXT("Test pawn can move into interaction range"),
		Pawn->SetActorLocation(Record.Transform.Location));
	RequestComponent->Server_RequestPlantInteraction_Implementation(PlantId);
	TestFalse(TEXT("In-range stable-id request removes dead plant"),
		Parcel->GetBuildReplicationComponent()->FindRecord(
			PlantId, RemainingRecord));

	FarmingSettings->PlantInteractionMaxDistance = PreviousDistance;
	BuildSettings->MaxServerRequestsPerSecond = PreviousRate;
	HBF_TestUtils::DestroyStandaloneTestWorld(GameInstance);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_PlantDefinitionValidationCatchesCommonMistakesTest,
	"HomelandBuilderFarming.Authoring.ValidationCatchesCommonMistakes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_PlantDefinitionValidationCatchesCommonMistakesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	// ---- 配得好的作物：不该报错 ----
	{
		UHBF_PlantAssetDefinition* GoodDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_GoodCrop"), 1, 3, true);
		GoodDef->SeedItemTag = HB_Tags::Surface::Soil;
		GoodDef->RenderMode = EHB_RenderMode::ISM; // 避免触发 ActorClass 缺失的 Error
		FHBF_HarvestYield Yield;
		Yield.ItemTag = HB_Tags::Surface::Table;
		Yield.MinCount = 1;
		Yield.MaxCount = 2;
		Yield.DropChance = 1.f;
		GoodDef->HarvestYields.Add(Yield);
		GoodDef->GenerateGrowthStageVariants();

		FDataValidationContext Context;
		const EDataValidationResult Result = GoodDef->IsDataValid(Context);
		TestNotEqual(TEXT("A well-formed crop has no validation errors"),
			Result, EDataValidationResult::Invalid);
	}

	// ---- 枯萎变体与生长阶段撞车 → Error ----
	{
		UHBF_PlantAssetDefinition* BadDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_DeadBitsCollide"), 1, 3, true);
		BadDef->RenderMode = EHB_RenderMode::ISM;
		BadDef->DeadVariantBits = 1; // 与阶段 1 撞车
		BadDef->GenerateGrowthStageVariants();

		FDataValidationContext Context;
		const EDataValidationResult Result = BadDef->IsDataValid(Context);
		TestEqual(TEXT("Dead variant bits colliding with a growth stage is an error"),
			Result, EDataValidationResult::Invalid);
	}

	// ---- 蔓延作物没配果实 → Error ----
	{
		UHBF_PlantAssetDefinition* StemDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_StemNoFruit"), 1, 2, true);
		StemDef->RenderMode = EHB_RenderMode::ISM;
		StemDef->CropCategory = EHBF_CropCategory::Spreading;
		StemDef->GenerateGrowthStageVariants();

		FDataValidationContext Context;
		const EDataValidationResult Result = StemDef->IsDataValid(Context);
		TestEqual(TEXT("Spreading crop without a fruit asset is an error"),
			Result, EDataValidationResult::Invalid);
	}

	// ---- 作物填了建造背包 Tag → Error（会导致种一次扣两份） ----
	{
		UHBF_PlantAssetDefinition* BadDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_InventoryTag"), 1, 2, true);
		BadDef->RenderMode = EHB_RenderMode::ISM;
		BadDef->InventoryItemTag = HB_Tags::Surface::Soil;
		BadDef->GenerateGrowthStageVariants();

		FDataValidationContext Context;
		const EDataValidationResult Result = BadDef->IsDataValid(Context);
		TestEqual(TEXT("InventoryItemTag on a crop is an error"),
			Result, EDataValidationResult::Invalid);
	}

	// ---- 缺阶段变体 → 只是 Warning，不阻断 ----
	{
		UHBF_PlantAssetDefinition* WarnDef = HBF_TestUtils::MakePlantDef(World, TEXT("DA_MissingVariants"), 1, 4, true);
		WarnDef->RenderMode = EHB_RenderMode::ISM;
		WarnDef->SeedItemTag = HB_Tags::Surface::Soil;

		FDataValidationContext Context;
		const EDataValidationResult Result = WarnDef->IsDataValid(Context);
		TestNotEqual(TEXT("Missing stage variants only warns"), Result, EDataValidationResult::Invalid);
		TestTrue(TEXT("Missing stage variants produces a warning"), Context.GetNumWarnings() > 0);
	}

	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHBF_RegistryValidationCatchesDuplicateSeedTagTest,
	"HomelandBuilderFarming.Authoring.RegistryValidationCatchesDuplicateSeedTag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHBF_RegistryValidationCatchesDuplicateSeedTagTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = HBF_TestUtils::CreateTestWorld();
	if (!TestNotNull(TEXT("World"), World)) return false;

	UHBF_PlantAssetDefinition* CropA = HBF_TestUtils::MakePlantDef(World, TEXT("DA_DupSeedA"), 1, 2, true);
	UHBF_PlantAssetDefinition* CropB = HBF_TestUtils::MakePlantDef(World, TEXT("DA_DupSeedB"), 1, 2, true);
	CropA->SeedItemTag = HB_Tags::Surface::Soil;
	CropB->SeedItemTag = HB_Tags::Surface::Soil; // 两种作物抢同一个种子

	UHBF_FarmingRegistry* Registry = NewObject<UHBF_FarmingRegistry>(World);
	Registry->Plants.Add(CropA);
	Registry->Plants.Add(CropB);

	{
		FDataValidationContext Context;
		const EDataValidationResult Result = Registry->IsDataValid(Context);
		TestEqual(TEXT("Two crops claiming the same seed tag is an error"),
			Result, EDataValidationResult::Invalid);
	}

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_EDITOR

#endif // WITH_DEV_AUTOMATION_TESTS
