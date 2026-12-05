// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Data/HB_AssetDefinitions.h"
#include "Types/HB_Tags.h"
#include "Utils/HB_DemoTags.h"
#include "Actors/HB_PlacedBuildingElements.h"
#include "Actors/HB_DemoStatefulGadgetActor.h"
#include "Actors/HB_DemoSoilActors.h"
#include "Actors/HBF_SoilActor.h"
#include "Modules/HB_Rule_RequireSnap.h"
#include "Modules/HB_Rule_TerrainSlope.h"
#include "Types/HB_SnapTypes.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Actors/HBF_PlantActor.h"
#include "Data/HBF_FarmingRegistry.h"
#include "Types/HBF_FarmingTypes.h"
#include "Data/HBT_TemplateAssetDefinition.h"
#include "Types/HBT_TemplateTypes.h"
#include "Types/HBT_Tags.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "AssetRegistry/AssetRegistryModule.h"

namespace
{
	bool SaveAssetToDisk(UObject* Asset, const FString& PackagePath)
	{
		if (!Asset) return false;
		UPackage* Package = Asset->GetPackage();
		if (!Package) return false;

		const FString PackageFileName = FPackageName::LongPackageNameToFilename(PackagePath, FPackageName::GetAssetPackageExtension());
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(PackageFileName), true);

		Asset->MarkPackageDirty();
		Package->MarkPackageDirty();

		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		SaveArgs.Error = GWarn;
		SaveArgs.bWarnOfLongFilename = false;

		const bool bSaved = UPackage::SavePackage(Package, Asset, *PackageFileName, SaveArgs);
		return bSaved;
	}

	template <typename T>
	T* CreateOrResetPackageAsset(const FString& PackagePath, const FString& AssetName)
	{
		UPackage* Package = CreatePackage(*PackagePath);
		if (!Package) return nullptr;
		Package->FullyLoad();

		T* Existing = FindObject<T>(Package, *AssetName);
		if (Existing) return Existing;

		return NewObject<T>(Package, FName(*AssetName), RF_Public | RF_Standalone);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_DemoSetupAllDataAssetsTest,
	"HBTools.Demo.SetupAllDataAssets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FHB_DemoSetupAllDataAssetsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString BuildingDir = TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Buildings/");
	const FString FarmingDir = TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Farming/");
	const FString TemplateDir = TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Templates/");

	// DA_HBT_BrokenVilla intentionally soft-references non-existent BP_BrokenVilla_Missing to verify RepairNeeded error recovery.
	// The editor AssetValidator_AssetReferenceRestrictions logs an error when saving packages with broken soft references.
	AddExpectedErrorPlain(TEXT("soft references a missing package"), EAutomationExpectedErrorFlags::Contains, 1);

	// =========================================================================
	// Part A: 10 Building DataAssets
	// =========================================================================

	// 1. DA_Demo_Floor
	{
		const FString Name = TEXT("DA_Demo_Floor");
		UBuildingAssetDefinition* Asset = CreateOrResetPackageAsset<UBuildingAssetDefinition>(BuildingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_Floor"), Asset)) return false;

		Asset->DisplayName = FText::FromString(TEXT("木质地板"));
		Asset->Description = FText::FromString(TEXT("标准 4m×4m 基础地板构件，提供地面中心多重吸附槽与四向单向独占墙体插槽，受 ±15cm 贴地高度限制。"));
		Asset->PreviewMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Asset->RenderMode = EHB_RenderMode::Actor;
		Asset->ActorClass = AHB_PlacedFloor::StaticClass();
		Asset->FootprintSize = FVector(400.0, 400.0, 20.0);
		Asset->AssetTags.Reset();
		Asset->AssetTags.AddTag(HB_Tags::Socket::Floor.GetTag());
		Asset->AssetTags.AddTag(HB_Tags::Asset::Building.GetTag());
		Asset->AllowedSocketTags.Reset();
		Asset->AllowedSocketTags.AddTag(HB_Tags::Socket::Floor.GetTag());
		Asset->Variants.Empty();
		Asset->PlacementRules.Empty();
		Asset->InventoryItemTag = HB_DemoTags::Build::Floor.GetTag();
		Asset->bRefundOnDemolish = true;

		TestTrue(TEXT("Save DA_Demo_Floor"), SaveAssetToDisk(Asset, BuildingDir + Name));
	}

	// 2. DA_Demo_Wall
	{
		const FString Name = TEXT("DA_Demo_Wall");
		UBuildingAssetDefinition* Asset = CreateOrResetPackageAsset<UBuildingAssetDefinition>(BuildingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_Wall"), Asset)) return false;

		Asset->DisplayName = FText::FromString(TEXT("标准木墙"));
		Asset->Description = FText::FromString(TEXT("标准 4m×3m 承重墙构件，提供墙面前后双面多重挂载槽与墙顶天花板独占槽，支持半墙剖切与材质变体。"));
		Asset->PreviewMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Asset->RenderMode = EHB_RenderMode::Actor;
		Asset->ActorClass = AHB_PlacedWall::StaticClass();
		Asset->FootprintSize = FVector(400.0, 20.0, 300.0);
		Asset->AssetTags.Reset();
		Asset->AssetTags.AddTag(HB_Tags::Socket::Wall.GetTag());
		Asset->AssetTags.AddTag(HB_Tags::Asset::Building.GetTag());
		Asset->AllowedSocketTags.Reset();
		Asset->AllowedSocketTags.AddTag(HB_Tags::Socket::Wall.GetTag());
		Asset->InventoryItemTag = HB_DemoTags::Build::Wall.GetTag();
		Asset->bRefundOnDemolish = true;

		Asset->Variants.Empty();
		{
			FBuildVariantDefinition Var;
			Var.VariantId = FName(TEXT("Blue"));
			Var.DisplayName = FText::FromString(TEXT("蓝色漆面"));
			Var.VariantBits = 0;
			Var.MaterialOverride = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/HomelandBuilder/Art/Materials/MI_HB_Solid_Blue.MI_HB_Solid_Blue")));
			Asset->Variants.Add(Var);
		}
		{
			FBuildVariantDefinition Var;
			Var.VariantId = FName(TEXT("Red"));
			Var.DisplayName = FText::FromString(TEXT("红色漆面"));
			Var.VariantBits = 1;
			Var.Tint = FLinearColor(0.85f, 0.12f, 0.12f, 1.0f);
			Asset->Variants.Add(Var);
		}
		{
			FBuildVariantDefinition Var;
			Var.VariantId = FName(TEXT("Wood"));
			Var.DisplayName = FText::FromString(TEXT("木纹面板"));
			Var.VariantBits = 2;
			Var.MaterialOverride = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/HomelandBuilder/Art/Materials/MI_HB_Bathroom_Floor_Tiles.MI_HB_Bathroom_Floor_Tiles")));
			Asset->Variants.Add(Var);
		}

		Asset->PlacementRules.Empty();
		UHB_Rule_RequireSnap* WallSnap = NewObject<UHB_Rule_RequireSnap>(Asset);
		WallSnap->RequiredSocketCategoryTag = HB_Tags::Socket::Wall.GetTag();
		WallSnap->AttachDirection = EHB_AttachDirection::Down;
		WallSnap->SearchDistance = 100.0f;
		Asset->PlacementRules.Add(WallSnap);

		TestTrue(TEXT("Save DA_Demo_Wall"), SaveAssetToDisk(Asset, BuildingDir + Name));
	}

	// 3. DA_Demo_WallDecor
	{
		const FString Name = TEXT("DA_Demo_WallDecor");
		UBuildingAssetDefinition* Asset = CreateOrResetPackageAsset<UBuildingAssetDefinition>(BuildingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_WallDecor"), Asset)) return false;

		Asset->DisplayName = FText::FromString(TEXT("墙面挂饰"));
		Asset->Description = FText::FromString(TEXT("挂载于墙面正反面的饰品箱，多对象共享槽位挂载，随承重墙剖切级联隐藏。"));
		Asset->PreviewMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/HomelandBuilder/Art/Meshes/SM_HB_Box.SM_HB_Box")));
		Asset->RenderMode = EHB_RenderMode::Actor;
		Asset->ActorClass = AHB_PlacedWallDecor::StaticClass();
		Asset->FootprintSize = FVector(60.0, 15.0, 60.0);
		Asset->AssetTags.Reset();
		Asset->AssetTags.AddTag(HB_Tags::Asset::Decoration.GetTag());
		Asset->AllowedSocketTags.Reset();
		Asset->AllowedSocketTags.AddTag(HB_Tags::Surface::Wall.GetTag());
		Asset->Variants.Empty();
		Asset->InventoryItemTag = HB_DemoTags::Build::WallDecor.GetTag();
		Asset->bRefundOnDemolish = true;

		Asset->PlacementRules.Empty();
		UHB_Rule_RequireSnap* SnapRule = NewObject<UHB_Rule_RequireSnap>(Asset);
		SnapRule->RequiredSocketCategoryTag = HB_Tags::Surface::Wall.GetTag();
		SnapRule->AttachDirection = EHB_AttachDirection::AnyHorizontal;
		SnapRule->SearchDistance = 100.0f;
		Asset->PlacementRules.Add(SnapRule);

		TestTrue(TEXT("Save DA_Demo_WallDecor"), SaveAssetToDisk(Asset, BuildingDir + Name));
	}

	// 4. DA_Demo_Ceiling
	{
		const FString Name = TEXT("DA_Demo_Ceiling");
		UBuildingAssetDefinition* Asset = CreateOrResetPackageAsset<UBuildingAssetDefinition>(BuildingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_Ceiling"), Asset)) return false;

		Asset->DisplayName = FText::FromString(TEXT("标准天花板"));
		Asset->Description = FText::FromString(TEXT("4m×4m 楼板构件，吸附于墙顶 Ceiling 独占槽，底面提供吸顶灯挂槽，支持自动剖切透视与 [H] 强制显隐。"));
		Asset->PreviewMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Asset->RenderMode = EHB_RenderMode::Actor;
		Asset->ActorClass = AHB_PlacedCeiling::StaticClass();
		Asset->FootprintSize = FVector(400.0, 400.0, 20.0);
		Asset->AssetTags.Reset();
		Asset->AssetTags.AddTag(HB_Tags::Socket::Ceiling.GetTag());
		Asset->AssetTags.AddTag(HB_Tags::Asset::Building.GetTag());
		Asset->AllowedSocketTags.Reset();
		Asset->AllowedSocketTags.AddTag(HB_Tags::Socket::Ceiling.GetTag());
		Asset->Variants.Empty();
		Asset->InventoryItemTag = HB_DemoTags::Build::Ceiling.GetTag();
		Asset->bRefundOnDemolish = true;

		Asset->PlacementRules.Empty();
		UHB_Rule_RequireSnap* SnapRule = NewObject<UHB_Rule_RequireSnap>(Asset);
		SnapRule->RequiredSocketCategoryTag = HB_Tags::Socket::Ceiling.GetTag();
		SnapRule->AttachDirection = EHB_AttachDirection::Down;
		SnapRule->SearchDistance = 350.0f;
		Asset->PlacementRules.Add(SnapRule);

		TestTrue(TEXT("Save DA_Demo_Ceiling"), SaveAssetToDisk(Asset, BuildingDir + Name));
	}

	// 5. DA_Demo_CeilingDecor
	{
		const FString Name = TEXT("DA_Demo_CeilingDecor");
		UBuildingAssetDefinition* Asset = CreateOrResetPackageAsset<UBuildingAssetDefinition>(BuildingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_CeilingDecor"), Asset)) return false;

		Asset->DisplayName = FText::FromString(TEXT("吊灯/吸顶饰品"));
		Asset->Description = FText::FromString(TEXT("三层垂直级联吊灯（地面 -> 墙体 -> 天花板 -> 吊灯），反向法线朝下吸附 (Up 期望基座在上方)。"));
		Asset->PreviewMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cone.Cone")));
		Asset->RenderMode = EHB_RenderMode::Actor;
		Asset->ActorClass = AHB_PlacedCeilingDecor::StaticClass();
		Asset->FootprintSize = FVector(50.0, 50.0, 50.0);
		Asset->AssetTags.Reset();
		Asset->AssetTags.AddTag(HB_Tags::Asset::Decoration.GetTag());
		Asset->AllowedSocketTags.Reset();
		Asset->AllowedSocketTags.AddTag(HB_Tags::Surface::Ceiling.GetTag());
		Asset->Variants.Empty();
		Asset->InventoryItemTag = HB_DemoTags::Build::Lamp.GetTag();
		Asset->bRefundOnDemolish = true;

		Asset->PlacementRules.Empty();
		UHB_Rule_RequireSnap* SnapRule = NewObject<UHB_Rule_RequireSnap>(Asset);
		SnapRule->RequiredSocketCategoryTag = HB_Tags::Surface::Ceiling.GetTag();
		SnapRule->AttachDirection = EHB_AttachDirection::Up;
		SnapRule->SearchDistance = 100.0f;
		Asset->PlacementRules.Add(SnapRule);

		TestTrue(TEXT("Save DA_Demo_CeilingDecor"), SaveAssetToDisk(Asset, BuildingDir + Name));
	}

	// 6. DA_Demo_Table
	{
		const FString Name = TEXT("DA_Demo_Table");
		UBuildingAssetDefinition* Asset = CreateOrResetPackageAsset<UBuildingAssetDefinition>(BuildingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_Table"), Asset)) return false;

		Asset->DisplayName = FText::FromString(TEXT("简易方桌"));
		Asset->Description = FText::FromString(TEXT("1.2m×1.2m 木质餐桌，提供 3 个桌面独占摆件槽 (Surface.Table) 与 2 个就餐餐椅槽 (Surface.Seat)，支持一对多子物体级联移动/拆除/撤销。"));
		Asset->PreviewMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/HomelandBuilder/Art/Meshes/SM_HB_TableMin.SM_HB_TableMin")));
		Asset->RenderMode = EHB_RenderMode::Actor;
		Asset->ActorClass = AHB_PlacedTable::StaticClass();
		Asset->FootprintSize = FVector(120.0, 120.0, 80.0);
		Asset->AssetTags.Reset();
		Asset->AssetTags.AddTag(HB_Tags::Asset::Furniture.GetTag());
		Asset->AllowedSocketTags.Reset();
		Asset->Variants.Empty();
		Asset->PlacementRules.Empty();
		Asset->InventoryItemTag = HB_DemoTags::Build::Table.GetTag();
		Asset->bRefundOnDemolish = true;

		TestTrue(TEXT("Save DA_Demo_Table"), SaveAssetToDisk(Asset, BuildingDir + Name));
	}

	// 7. DA_Demo_TableDecor
	{
		const FString Name = TEXT("DA_Demo_TableDecor");
		UBuildingAssetDefinition* Asset = CreateOrResetPackageAsset<UBuildingAssetDefinition>(BuildingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_TableDecor"), Asset)) return false;

		Asset->DisplayName = FText::FromString(TEXT("桌面花盆"));
		Asset->Description = FText::FromString(TEXT("小型桌面绿植饰品，吸附于 Surface.Table 独占槽位。配置 bRefundOnDemolish = false 用于测试拆除不退款分支。"));
		Asset->PreviewMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/HomelandBuilder/Art/Meshes/SM_HB_FlowerPot_01.SM_HB_FlowerPot_01")));
		Asset->RenderMode = EHB_RenderMode::Actor;
		Asset->ActorClass = AHB_PlacedTableDecor::StaticClass();
		Asset->FootprintSize = FVector(30.0, 30.0, 40.0);
		Asset->AssetTags.Reset();
		Asset->AssetTags.AddTag(HB_Tags::Asset::Decoration.GetTag());
		Asset->AllowedSocketTags.Reset();
		Asset->AllowedSocketTags.AddTag(HB_Tags::Surface::Table.GetTag());
		Asset->Variants.Empty();
		Asset->InventoryItemTag = HB_DemoTags::Build::TableDecor.GetTag();
		Asset->bRefundOnDemolish = false; // CRITICAL QA BRANCH

		Asset->PlacementRules.Empty();
		UHB_Rule_RequireSnap* SnapRule = NewObject<UHB_Rule_RequireSnap>(Asset);
		SnapRule->RequiredSocketCategoryTag = HB_Tags::Surface::Table.GetTag();
		SnapRule->AttachDirection = EHB_AttachDirection::Down;
		SnapRule->SearchDistance = 80.0f;
		Asset->PlacementRules.Add(SnapRule);

		TestTrue(TEXT("Save DA_Demo_TableDecor"), SaveAssetToDisk(Asset, BuildingDir + Name));
	}

	// 8. DA_Demo_SlopePillar
	{
		const FString Name = TEXT("DA_Demo_SlopePillar");
		UBuildingAssetDefinition* Asset = CreateOrResetPackageAsset<UBuildingAssetDefinition>(BuildingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_SlopePillar"), Asset)) return false;

		Asset->DisplayName = FText::FromString(TEXT("斜坡立柱"));
		Asset->Description = FText::FromString(TEXT("高阶 HISM 实例化构件，配置 UHB_Rule_TerrainSlope 限制地面最大坡度 25° 且同地皮最小间距 250cm。"));
		Asset->PreviewMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
		Asset->RenderMode = EHB_RenderMode::ISM; // CRITICAL: pure instanced rendering
		Asset->ActorClass = nullptr;
		Asset->FootprintSize = FVector(100.0, 100.0, 200.0);
		Asset->CollisionProfileName = FName(TEXT("BlockAll"));
		Asset->AssetTags.Reset();
		Asset->AssetTags.AddTag(HB_Tags::Asset::Building.GetTag());
		Asset->AllowedSocketTags.Reset();
		Asset->InventoryItemTag = HB_DemoTags::Build::SlopePillar.GetTag();
		Asset->bRefundOnDemolish = true;

		Asset->Variants.Empty();
		{
			FBuildVariantDefinition Var;
			Var.VariantId = FName(TEXT("Default"));
			Var.DisplayName = FText::FromString(TEXT("原石立柱"));
			Var.VariantBits = 0;
			Var.MaterialOverride = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/HomelandBuilder/Art/Materials/MI_HB_Grid_WorldAligned.MI_HB_Grid_WorldAligned")));
			Asset->Variants.Add(Var);
		}
		{
			FBuildVariantDefinition Var;
			Var.VariantId = FName(TEXT("BluePillar"));
			Var.DisplayName = FText::FromString(TEXT("蓝漆立柱"));
			Var.VariantBits = 1;
			Var.MaterialOverride = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/HomelandBuilder/Art/Materials/MI_HB_Solid_Blue.MI_HB_Solid_Blue")));
			Asset->Variants.Add(Var);
		}

		Asset->PlacementRules.Empty();
		UHB_Rule_TerrainSlope* SlopeRule = NewObject<UHB_Rule_TerrainSlope>(Asset);
		SlopeRule->bCheckSlope = true;
		SlopeRule->MaxSlopeDegrees = 25.0f;
		SlopeRule->MinSpacingDistance = 250.0f;
		SlopeRule->GroundTraceChannel = ECC_WorldStatic;
		Asset->PlacementRules.Add(SlopeRule);

		TestTrue(TEXT("Save DA_Demo_SlopePillar"), SaveAssetToDisk(Asset, BuildingDir + Name));
	}

	// 9. DA_Demo_StatefulBeacon
	{
		const FString Name = TEXT("DA_Demo_StatefulBeacon");
		UBuildingAssetDefinition* Asset = CreateOrResetPackageAsset<UBuildingAssetDefinition>(BuildingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_StatefulBeacon"), Asset)) return false;

		Asset->DisplayName = FText::FromString(TEXT("状态灯塔"));
		Asset->Description = FText::FromString(TEXT("可交互状态装置，实现 IHB_InteractableTarget 与 Actor RuntimeState 字节流同步，用于测试自定义状态上报、广播与存档灾备。"));
		Asset->PreviewMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
		Asset->RenderMode = EHB_RenderMode::Actor;
		Asset->ActorClass = AHB_DemoStatefulGadgetActor::StaticClass();
		Asset->FootprintSize = FVector(80.0, 80.0, 150.0);
		Asset->AssetTags.Reset();
		Asset->AssetTags.AddTag(HB_Tags::Asset::Furniture.GetTag());
		Asset->AllowedSocketTags.Reset();
		Asset->Variants.Empty();
		Asset->PlacementRules.Empty();
		Asset->InventoryItemTag = HB_DemoTags::Build::Beacon.GetTag();
		Asset->bRefundOnDemolish = true;

		TestTrue(TEXT("Save DA_Demo_StatefulBeacon"), SaveAssetToDisk(Asset, BuildingDir + Name));
	}

	auto ConfigureSoilDryWetVariants = [](UBuildingAssetDefinition* SoilAsset)
	{
		if (!SoilAsset) return;
		const TSoftObjectPtr<UMaterialInterface> BasicMat(
			FSoftObjectPath(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")));

		SoilAsset->Variants.Empty();
		{
			FBuildVariantDefinition Var;
			Var.VariantId = FName(TEXT("Dry"));
			Var.DisplayName = FText::FromString(TEXT("干土"));
			Var.VariantBits = 0;
			Var.MaterialOverride = BasicMat;
			Var.Tint = FLinearColor(0.62f, 0.45f, 0.28f, 1.0f);
			SoilAsset->Variants.Add(Var);
		}
		{
			FBuildVariantDefinition Var;
			Var.VariantId = FName(TEXT("Wet"));
			Var.DisplayName = FText::FromString(TEXT("湿土"));
			Var.VariantBits = 1;
			Var.MaterialOverride = BasicMat;
			Var.Tint = FLinearColor(0.12f, 0.06f, 0.03f, 1.0f);
			SoilAsset->Variants.Add(Var);
		}
	};

	// 10. DA_Demo_SoilTile_Outdoor
	{
		const FString Name = TEXT("DA_Demo_SoilTile_Outdoor");
		UBuildingAssetDefinition* Asset = CreateOrResetPackageAsset<UBuildingAssetDefinition>(BuildingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_SoilTile_Outdoor"), Asset)) return false;

		Asset->DisplayName = FText::FromString(TEXT("可建造耕地"));
		Asset->Description = FText::FromString(TEXT("动态建造放置的室外耕地块，提供中心 Soil 吸附插槽供作物种植，支持干土 (VariantBits=0) 与湿土 (VariantBits=1) 材质变体切换。"));
		Asset->PreviewMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Asset->RenderMode = EHB_RenderMode::Actor;
		Asset->ActorClass = AHBF_SoilActor::StaticClass();
		Asset->FootprintSize = FVector(100.0, 100.0, 20.0);
		Asset->AssetTags.Reset();
		Asset->AssetTags.AddTag(HB_Tags::Surface::Soil.GetTag());
		Asset->AssetTags.AddTag(HB_Tags::Asset::Building.GetTag());
		Asset->AllowedSocketTags.Reset();
		Asset->PlacementRules.Empty();
		Asset->InventoryItemTag = HB_DemoTags::Build::Soil.GetTag();
		Asset->bRefundOnDemolish = true;
		ConfigureSoilDryWetVariants(Asset);

		TestTrue(TEXT("Save DA_Demo_SoilTile_Outdoor"), SaveAssetToDisk(Asset, BuildingDir + Name));
	}

	// 11. DA_Demo_PlanterBox_4Slot (Internal Demo Fixture)
	{
		const FString Name = TEXT("DA_Demo_PlanterBox_4Slot");
		UBuildingAssetDefinition* Asset = CreateOrResetPackageAsset<UBuildingAssetDefinition>(BuildingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_PlanterBox_4Slot"), Asset)) return false;

		Asset->DisplayName = FText::FromString(TEXT("四槽种植盆"));
		Asset->Description = FText::FromString(TEXT("展区 3 固定演示装置：2x2 四插槽 SingleExclusive 种植盆，支持干湿材质切换。"));
		Asset->PreviewMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Asset->RenderMode = EHB_RenderMode::Actor;
		Asset->ActorClass = AHB_DemoPlanterBoxActor::StaticClass();
		Asset->FootprintSize = FVector(120.0, 120.0, 20.0);
		Asset->AssetTags.Reset();
		Asset->AssetTags.AddTag(HB_Tags::Surface::Soil.GetTag());
		Asset->AssetTags.AddTag(HB_Tags::Asset::Building.GetTag());
		Asset->AllowedSocketTags.Reset();
		Asset->PlacementRules.Empty();
		Asset->InventoryItemTag = FGameplayTag::EmptyTag;
		Asset->bRefundOnDemolish = false;
		ConfigureSoilDryWetVariants(Asset);

		TestTrue(TEXT("Save DA_Demo_PlanterBox_4Slot"), SaveAssetToDisk(Asset, BuildingDir + Name));
	}

	// 12. DA_Demo_SoilTile_Golden (Internal Demo Fixture)
	{
		const FString Name = TEXT("DA_Demo_SoilTile_Golden");
		UBuildingAssetDefinition* Asset = CreateOrResetPackageAsset<UBuildingAssetDefinition>(BuildingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_SoilTile_Golden"), Asset)) return false;

		Asset->DisplayName = FText::FromString(TEXT("特制金水壶土壤"));
		Asset->Description = FText::FromString(TEXT("展区 3 固定演示装置：仅允许手持特制金水壶浇灌的专用土壤。"));
		Asset->PreviewMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Asset->RenderMode = EHB_RenderMode::Actor;
		Asset->ActorClass = AHB_DemoGoldenSoilActor::StaticClass();
		Asset->FootprintSize = FVector(100.0, 100.0, 20.0);
		Asset->AssetTags.Reset();
		Asset->AssetTags.AddTag(HB_Tags::Surface::Soil.GetTag());
		Asset->AssetTags.AddTag(HB_Tags::Asset::Building.GetTag());
		Asset->AllowedSocketTags.Reset();
		Asset->PlacementRules.Empty();
		Asset->InventoryItemTag = FGameplayTag::EmptyTag;
		Asset->bRefundOnDemolish = false;
		ConfigureSoilDryWetVariants(Asset);

		TestTrue(TEXT("Save DA_Demo_SoilTile_Golden"), SaveAssetToDisk(Asset, BuildingDir + Name));
	}

	// 13. DA_Demo_SoilTile_Greenhouse (Internal Demo Fixture)
	{
		const FString Name = TEXT("DA_Demo_SoilTile_Greenhouse");
		UBuildingAssetDefinition* Asset = CreateOrResetPackageAsset<UBuildingAssetDefinition>(BuildingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_SoilTile_Greenhouse"), Asset)) return false;

		Asset->DisplayName = FText::FromString(TEXT("室内温室耕地"));
		Asset->Description = FText::FromString(TEXT("展区 4 固定演示装置：bIsOutdoor=false，免疫冬季严寒枯死且不受降雨自动浇灌影响。"));
		Asset->PreviewMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
		Asset->RenderMode = EHB_RenderMode::Actor;
		Asset->ActorClass = AHB_DemoGreenhouseSoilActor::StaticClass();
		Asset->FootprintSize = FVector(100.0, 100.0, 20.0);
		Asset->AssetTags.Reset();
		Asset->AssetTags.AddTag(HB_Tags::Surface::Soil.GetTag());
		Asset->AssetTags.AddTag(HB_Tags::Asset::Building.GetTag());
		Asset->AllowedSocketTags.Reset();
		Asset->PlacementRules.Empty();
		Asset->InventoryItemTag = FGameplayTag::EmptyTag;
		Asset->bRefundOnDemolish = false;
		ConfigureSoilDryWetVariants(Asset);

		TestTrue(TEXT("Save DA_Demo_SoilTile_Greenhouse"), SaveAssetToDisk(Asset, BuildingDir + Name));
	}

	// 14. DA_Demo_PedestalTable (Internal Demo Fixture)
	{
		const FString Name = TEXT("DA_Demo_PedestalTable");
		UBuildingAssetDefinition* Asset = CreateOrResetPackageAsset<UBuildingAssetDefinition>(BuildingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_PedestalTable"), Asset)) return false;

		Asset->DisplayName = FText::FromString(TEXT("优先级与旋转约束测试台"));
		Asset->Description = FText::FromString(TEXT("展区 2 固定演示装置：内置 4 个具有不同 Priority 与 bConstrainYaw 的 Surface.Table 标记点。"));
		Asset->PreviewMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/HomelandBuilder/Art/Meshes/SM_HB_TableMin.SM_HB_TableMin")));
		Asset->RenderMode = EHB_RenderMode::Actor;
		Asset->ActorClass = AHB_DemoPedestalTableActor::StaticClass();
		Asset->FootprintSize = FVector(120.0, 120.0, 80.0);
		Asset->AssetTags.Reset();
		Asset->AssetTags.AddTag(HB_Tags::Asset::Furniture.GetTag());
		Asset->AllowedSocketTags.Reset();
		Asset->Variants.Empty();
		Asset->PlacementRules.Empty();
		Asset->InventoryItemTag = FGameplayTag::EmptyTag;
		Asset->bRefundOnDemolish = false;

		TestTrue(TEXT("Save DA_Demo_PedestalTable"), SaveAssetToDisk(Asset, BuildingDir + Name));
	}

	// =========================================================================
	// Part B: 6 Plant DataAssets
	// =========================================================================

	// 1. DA_Plant_PumpkinFruit (Created BEFORE PumpkinStem so Stem can soft-reference it)
	{
		const FString Name = TEXT("DA_Plant_PumpkinFruit");
		UHBF_PlantAssetDefinition* Crop = CreateOrResetPackageAsset<UHBF_PlantAssetDefinition>(FarmingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Plant_PumpkinFruit"), Crop)) return false;

		Crop->DisplayName = FText::FromString(TEXT("南瓜果实"));
		Crop->Description = FText::FromString(TEXT("蔓延作物果实，阶段1，不需要浇水，由南瓜藤生成。"));
		Crop->UseGenericPlantActor();
		Crop->FootprintSize = FVector(40.0, 40.0, 40.0);
		Crop->CropCategory = EHBF_CropCategory::Basic;
		Crop->NumGrowthStages = 1;
		Crop->GrowthDaysPerStage = 1;
		Crop->DeadVariantBits = -1;
		Crop->bRequiresWater = false;
		Crop->MaxDaysWithoutWater = 0;
		Crop->bCanBeFertilized = false;
		Crop->GrowSeasons = 0;
		Crop->OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::Die;
		Crop->SeedItemTag = FGameplayTag::EmptyTag;
		Crop->InventoryItemTag = FGameplayTag::EmptyTag; // CRITICAL: must remain empty!

		Crop->HarvestYields.Empty();
		{
			FHBF_HarvestYield Yield;
			Yield.ItemTag = HB_DemoTags::Crop::Pumpkin.GetTag();
			Yield.MinCount = 1;
			Yield.MaxCount = 1;
			Yield.DropChance = 1.0f;
			Crop->HarvestYields.Add(Yield);
		}

		Crop->GenerateGrowthStageVariants();
		TestTrue(TEXT("Save DA_Plant_PumpkinFruit"), SaveAssetToDisk(Crop, FarmingDir + Name));
	}

	// 2. DA_Plant_Carrot
	{
		const FString Name = TEXT("DA_Plant_Carrot");
		UHBF_PlantAssetDefinition* Crop = CreateOrResetPackageAsset<UHBF_PlantAssetDefinition>(FarmingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Plant_Carrot"), Crop)) return false;

		Crop->DisplayName = FText::FromString(TEXT("胡萝卜"));
		Crop->Description = FText::FromString(TEXT("基础作物，3阶段，缺水2天枯死，春夏秋季可种。"));
		Crop->UseGenericPlantActor();
		Crop->FootprintSize = FVector(40.0, 40.0, 40.0);
		Crop->CropCategory = EHBF_CropCategory::Basic;
		Crop->NumGrowthStages = 3;
		Crop->GrowthDaysPerStage = 1;
		Crop->DeadVariantBits = 3;
		Crop->bRequiresWater = true;
		Crop->MaxDaysWithoutWater = 2;
		Crop->bCanBeFertilized = true;
		Crop->GrowSeasons = 7; // Spring | Summer | Autumn (1 | 2 | 4)
		Crop->OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::Die;
		Crop->SeedItemTag = HB_DemoTags::Seed::Carrot.GetTag();
		Crop->InventoryItemTag = FGameplayTag::EmptyTag; // CRITICAL: must remain empty!

		Crop->HarvestYields.Empty();
		{
			FHBF_HarvestYield Yield1;
			Yield1.ItemTag = HB_DemoTags::Crop::Carrot.GetTag();
			Yield1.MinCount = 2;
			Yield1.MaxCount = 4;
			Yield1.DropChance = 1.0f;
			Crop->HarvestYields.Add(Yield1);

			FHBF_HarvestYield Yield2;
			Yield2.ItemTag = HB_DemoTags::Seed::Carrot.GetTag();
			Yield2.MinCount = 1;
			Yield2.MaxCount = 1;
			Yield2.DropChance = 0.5f;
			Crop->HarvestYields.Add(Yield2);
		}

		Crop->GenerateGrowthStageVariants();
		TestTrue(TEXT("Save DA_Plant_Carrot"), SaveAssetToDisk(Crop, FarmingDir + Name));
	}

	// 3. DA_Plant_Blueberry
	{
		const FString Name = TEXT("DA_Plant_Blueberry");
		UHBF_PlantAssetDefinition* Crop = CreateOrResetPackageAsset<UHBF_PlantAssetDefinition>(FarmingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Plant_Blueberry"), Crop)) return false;

		Crop->DisplayName = FText::FromString(TEXT("蓝莓"));
		Crop->Description = FText::FromString(TEXT("再生作物，4阶段，夏季，收获上限2次，退回阶段2。"));
		Crop->UseGenericPlantActor();
		Crop->FootprintSize = FVector(40.0, 40.0, 40.0);
		Crop->CropCategory = EHBF_CropCategory::Regrowable;
		Crop->NumGrowthStages = 4;
		Crop->GrowthDaysPerStage = 1;
		Crop->DeadVariantBits = 4;
		Crop->bRequiresWater = true;
		Crop->MaxDaysWithoutWater = 0;
		Crop->bCanBeFertilized = true;
		Crop->GrowSeasons = 2; // Summer (1 << 1)
		Crop->OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::StopGrowing;
		Crop->SeedItemTag = HB_DemoTags::Seed::Blueberry.GetTag();
		Crop->InventoryItemTag = FGameplayTag::EmptyTag; // CRITICAL: must remain empty!

		Crop->HarvestYields.Empty();
		{
			FHBF_HarvestYield Yield;
			Yield.ItemTag = HB_DemoTags::Crop::Blueberry.GetTag();
			Yield.MinCount = 3;
			Yield.MaxCount = 3;
			Yield.DropChance = 1.0f;
			Crop->HarvestYields.Add(Yield);
		}

		Crop->MaxHarvestCount = 2;
		Crop->RegrowStage = 2;
		Crop->RegrowDays = 0;
		Crop->GenerateGrowthStageVariants();
		TestTrue(TEXT("Save DA_Plant_Blueberry"), SaveAssetToDisk(Crop, FarmingDir + Name));
	}

	// 4. DA_Plant_AppleTree
	{
		const FString Name = TEXT("DA_Plant_AppleTree");
		UHBF_PlantAssetDefinition* Crop = CreateOrResetPackageAsset<UHBF_PlantAssetDefinition>(FarmingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Plant_AppleTree"), Crop)) return false;

		Crop->DisplayName = FText::FromString(TEXT("苹果树"));
		Crop->Description = FText::FromString(TEXT("果树，3阶段，全年生长，秋季每2天产果一次。"));
		Crop->UseGenericPlantActor();
		Crop->FootprintSize = FVector(40.0, 40.0, 40.0);
		Crop->CropCategory = EHBF_CropCategory::FruitTree;
		Crop->NumGrowthStages = 3;
		Crop->GrowthDaysPerStage = 1;
		Crop->DeadVariantBits = -1;
		Crop->bRequiresWater = false;
		Crop->MaxDaysWithoutWater = 0;
		Crop->bCanBeFertilized = true;
		Crop->GrowSeasons = 0; // All seasons
		Crop->OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::Unaffected;
		Crop->SeedItemTag = HB_DemoTags::Seed::AppleSapling.GetTag();
		Crop->InventoryItemTag = FGameplayTag::EmptyTag; // CRITICAL: must remain empty!

		Crop->HarvestYields.Empty();
		{
			FHBF_HarvestYield Yield;
			Yield.ItemTag = HB_DemoTags::Crop::Apple.GetTag();
			Yield.MinCount = 2;
			Yield.MaxCount = 2;
			Yield.DropChance = 1.0f;
			Crop->HarvestYields.Add(Yield);
		}

		Crop->FruitProductionIntervalDays = 2;
		Crop->FruitSeasons = 4; // Autumn (1 << 2)
		Crop->GenerateGrowthStageVariants();
		TestTrue(TEXT("Save DA_Plant_AppleTree"), SaveAssetToDisk(Crop, FarmingDir + Name));
	}

	// 5. DA_Plant_PumpkinStem
	{
		const FString Name = TEXT("DA_Plant_PumpkinStem");
		UHBF_PlantAssetDefinition* Crop = CreateOrResetPackageAsset<UHBF_PlantAssetDefinition>(FarmingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Plant_PumpkinStem"), Crop)) return false;

		Crop->DisplayName = FText::FromString(TEXT("南瓜藤"));
		Crop->Description = FText::FromString(TEXT("蔓延作物藤梗，2阶段，成熟后每隔1天在相邻Soil长出南瓜果实，上限2个。"));
		Crop->UseGenericPlantActor();
		Crop->FootprintSize = FVector(40.0, 40.0, 40.0);
		Crop->CropCategory = EHBF_CropCategory::Spreading;
		Crop->NumGrowthStages = 2;
		Crop->GrowthDaysPerStage = 1;
		Crop->DeadVariantBits = -1;
		Crop->bRequiresWater = true;
		Crop->MaxDaysWithoutWater = 0;
		Crop->bCanBeFertilized = true;
		Crop->GrowSeasons = 0;
		Crop->OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::Die;
		Crop->SeedItemTag = HB_DemoTags::Seed::Pumpkin.GetTag();
		Crop->InventoryItemTag = FGameplayTag::EmptyTag; // CRITICAL: must remain empty!

		Crop->HarvestYields.Empty();
		Crop->SpreadFruitDefinition = TSoftObjectPtr<UHBF_PlantAssetDefinition>(FSoftObjectPath(TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Farming/DA_Plant_PumpkinFruit.DA_Plant_PumpkinFruit")));
		Crop->SpreadIntervalDays = 1;
		Crop->SpreadSearchRadius = 250.0f;
		Crop->MaxSimultaneousFruits = 2;
		Crop->SpreadSurfaceCategoryTag = HB_Tags::Surface::Soil.GetTag();

		Crop->GenerateGrowthStageVariants();
		TestTrue(TEXT("Save DA_Plant_PumpkinStem"), SaveAssetToDisk(Crop, FarmingDir + Name));
	}

	// 6. DA_Plant_WildMushroom
	{
		const FString Name = TEXT("DA_Plant_WildMushroom");
		UHBF_PlantAssetDefinition* Crop = CreateOrResetPackageAsset<UHBF_PlantAssetDefinition>(FarmingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Plant_WildMushroom"), Crop)) return false;

		Crop->DisplayName = FText::FromString(TEXT("野生蘑菇"));
		Crop->Description = FText::FromString(TEXT("野生作物，2阶段，不需浇水与施肥，过季停长。"));
		Crop->UseGenericPlantActor();
		Crop->FootprintSize = FVector(40.0, 40.0, 40.0);
		Crop->CropCategory = EHBF_CropCategory::Wild;
		Crop->NumGrowthStages = 2;
		Crop->GrowthDaysPerStage = 1;
		Crop->DeadVariantBits = -1;
		Crop->bRequiresWater = false;
		Crop->MaxDaysWithoutWater = 0;
		Crop->bCanBeFertilized = false;
		Crop->GrowSeasons = 0;
		Crop->OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::StopGrowing;
		Crop->SeedItemTag = FGameplayTag::EmptyTag;
		Crop->InventoryItemTag = FGameplayTag::EmptyTag; // CRITICAL: must remain empty!

		Crop->HarvestYields.Empty();
		{
			FHBF_HarvestYield Yield;
			Yield.ItemTag = HB_DemoTags::Crop::Mushroom.GetTag();
			Yield.MinCount = 1;
			Yield.MaxCount = 2;
			Yield.DropChance = 1.0f;
			Crop->HarvestYields.Add(Yield);
		}

		Crop->GenerateGrowthStageVariants();
		TestTrue(TEXT("Save DA_Plant_WildMushroom"), SaveAssetToDisk(Crop, FarmingDir + Name));
	}

	// =========================================================================
	// Part C: 1 Farming Registry DataAsset
	// =========================================================================

	// DA_Demo_FarmingRegistry
	{
		const FString Name = TEXT("DA_Demo_FarmingRegistry");
		UHBF_FarmingRegistry* Reg = CreateOrResetPackageAsset<UHBF_FarmingRegistry>(FarmingDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_Demo_FarmingRegistry"), Reg)) return false;

		UHBF_PlantAssetDefinition* Carrot = LoadObject<UHBF_PlantAssetDefinition>(nullptr, *(FarmingDir + TEXT("DA_Plant_Carrot.DA_Plant_Carrot")));
		UHBF_PlantAssetDefinition* Blueberry = LoadObject<UHBF_PlantAssetDefinition>(nullptr, *(FarmingDir + TEXT("DA_Plant_Blueberry.DA_Plant_Blueberry")));
		UHBF_PlantAssetDefinition* AppleTree = LoadObject<UHBF_PlantAssetDefinition>(nullptr, *(FarmingDir + TEXT("DA_Plant_AppleTree.DA_Plant_AppleTree")));
		UHBF_PlantAssetDefinition* PumpkinStem = LoadObject<UHBF_PlantAssetDefinition>(nullptr, *(FarmingDir + TEXT("DA_Plant_PumpkinStem.DA_Plant_PumpkinStem")));
		UHBF_PlantAssetDefinition* PumpkinFruit = LoadObject<UHBF_PlantAssetDefinition>(nullptr, *(FarmingDir + TEXT("DA_Plant_PumpkinFruit.DA_Plant_PumpkinFruit")));
		UHBF_PlantAssetDefinition* WildMushroom = LoadObject<UHBF_PlantAssetDefinition>(nullptr, *(FarmingDir + TEXT("DA_Plant_WildMushroom.DA_Plant_WildMushroom")));

		Reg->Plants.Empty();
		if (Carrot) Reg->Plants.Add(Carrot);
		if (Blueberry) Reg->Plants.Add(Blueberry);
		if (AppleTree) Reg->Plants.Add(AppleTree);
		if (PumpkinStem) Reg->Plants.Add(PumpkinStem);
		if (PumpkinFruit) Reg->Plants.Add(PumpkinFruit);
		if (WildMushroom) Reg->Plants.Add(WildMushroom);

		Reg->FertilizerEffects.Empty();
		{
			FHBF_FertilizerEffect Eff;
			Eff.BonusGrowthDaysPerDay = 1;
			Eff.YieldMultiplier = 1.0f;
			Eff.BonusDropChance = 0.0f;
			Reg->FertilizerEffects.Add(HB_DemoTags::Fertilizer::Speed.GetTag(), Eff);
		}
		{
			FHBF_FertilizerEffect Eff;
			Eff.BonusGrowthDaysPerDay = 0;
			Eff.YieldMultiplier = 2.0f;
			Eff.BonusDropChance = 0.0f;
			Reg->FertilizerEffects.Add(HB_DemoTags::Fertilizer::Yield.GetTag(), Eff);
		}
		{
			FHBF_FertilizerEffect Eff;
			Eff.BonusGrowthDaysPerDay = 0;
			Eff.YieldMultiplier = 1.0f;
			Eff.BonusDropChance = 0.5f;
			Reg->FertilizerEffects.Add(HB_DemoTags::Fertilizer::Luck.GetTag(), Eff);
		}
		{
			FHBF_FertilizerEffect Eff;
			Eff.BonusGrowthDaysPerDay = 0;
			Eff.YieldMultiplier = 1.5f;
			Eff.BonusDropChance = 0.25f;
			Reg->FertilizerEffects.Add(HB_DemoTags::Fertilizer::Quality.GetTag(), Eff);
		}
		{
			FHBF_FertilizerEffect Eff;
			Eff.BonusGrowthDaysPerDay = 0;
			Eff.YieldMultiplier = 1.0f;
			Eff.BonusDropChance = 0.0f;
			Eff.bRetainWater = true;
			Reg->FertilizerEffects.Add(HB_DemoTags::Fertilizer::WaterRetention.GetTag(), Eff);
		}

		Reg->WildSpawnRules.Empty();
		{
			FHBF_WildSpawnRule Rule;
			Rule.PlantDefinition = TSoftObjectPtr<UHBF_PlantAssetDefinition>(FSoftObjectPath(TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Farming/DA_Plant_WildMushroom.DA_Plant_WildMushroom")));
			Rule.SurfaceCategoryTag = HB_Tags::Surface::Soil.GetTag();
			Rule.SpawnSeasons = 5; // Spring | Autumn (1 | 4)
			Rule.DailySpawnChance = 1.0f;
			Rule.MaxAlive = 3;
			Reg->WildSpawnRules.Add(Rule);
		}

		TestTrue(TEXT("Save DA_Demo_FarmingRegistry"), SaveAssetToDisk(Reg, FarmingDir + Name));
	}

	// =========================================================================
	// Part D: 3 Template DataAssets
	// =========================================================================

	// 1. DA_HBT_InstantKiosk
	{
		const FString Name = TEXT("DA_HBT_InstantKiosk");
		UHBT_TemplateAssetDefinition* Template = CreateOrResetPackageAsset<UHBT_TemplateAssetDefinition>(TemplateDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_HBT_InstantKiosk"), Template)) return false;

		Template->DisplayName = FText::FromString(TEXT("即刻商摊"));
		Template->Description = FText::FromString(TEXT("小型商业摊位，0工期即刻竣工交付。测试0天工期与Shop标签过滤。"));
		Template->TemplateTags.Reset();
		Template->TemplateTags.AddTag(HBT_Tags::TemplateType::Shop.GetTag());
		Template->TemplateTags.AddTag(HB_DemoTags::Template::Type::Shop.GetTag());
		Template->PriceMoney = 100;
		Template->Resources.Empty();
		{
			FHBT_ResourceRequirement Req;
			Req.ItemTag = HB_DemoTags::Mat::Wood.GetTag();
			Req.Count = 2;
			Template->Resources.Add(Req);
		}
		Template->RefundRatio = 0.5f;
		Template->DaysToBuild = 0;
		Template->ConstructionStageActorClass = nullptr;
		Template->CompletedActorClass = TSoftClassPtr<AActor>(FSoftObjectPath(TEXT("/HomelandBuilder/Actors/BP_HBT_CompletedBuilding.BP_HBT_CompletedBuilding_C")));
		Template->CompletedTemplateLevel = nullptr;

		TestTrue(TEXT("Save DA_HBT_InstantKiosk"), SaveAssetToDisk(Template, TemplateDir + Name));
	}

	// 2. DA_HBT_StoneWarehouse
	{
		const FString Name = TEXT("DA_HBT_StoneWarehouse");
		UHBT_TemplateAssetDefinition* Template = CreateOrResetPackageAsset<UHBT_TemplateAssetDefinition>(TemplateDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_HBT_StoneWarehouse"), Template)) return false;

		Template->DisplayName = FText::FromString(TEXT("石质仓库"));
		Template->Description = FText::FromString(TEXT("大型储备仓库，3天工期，施工脚手架与空气墙联动。测试多日施工、跨日竣工与取消50%退款。"));
		Template->TemplateTags.Reset();
		Template->TemplateTags.AddTag(HBT_Tags::TemplateType::Warehouse.GetTag());
		Template->TemplateTags.AddTag(HB_DemoTags::Template::Type::Warehouse.GetTag());
		Template->PriceMoney = 500;
		Template->Resources.Empty();
		{
			FHBT_ResourceRequirement Req;
			Req.ItemTag = HB_DemoTags::Mat::Wood.GetTag();
			Req.Count = 4;
			Template->Resources.Add(Req);
		}
		Template->RefundRatio = 0.5f;
		Template->DaysToBuild = 3;
		Template->ConstructionStageActorClass = TSoftClassPtr<AActor>(FSoftObjectPath(TEXT("/HomelandBuilder/Actors/BP_HBT_ConstructionStage.BP_HBT_ConstructionStage_C")));
		Template->CompletedActorClass = TSoftClassPtr<AActor>(FSoftObjectPath(TEXT("/HomelandBuilder/Actors/BP_HBT_CompletedBuilding.BP_HBT_CompletedBuilding_C")));
		Template->CompletedTemplateLevel = nullptr;

		TestTrue(TEXT("Save DA_HBT_StoneWarehouse"), SaveAssetToDisk(Template, TemplateDir + Name));
	}

	// 3. DA_HBT_BrokenVilla
	{
		const FString Name = TEXT("DA_HBT_BrokenVilla");
		UHBT_TemplateAssetDefinition* Template = CreateOrResetPackageAsset<UHBT_TemplateAssetDefinition>(TemplateDir + Name, Name);
		if (!TestNotNull(TEXT("Create DA_HBT_BrokenVilla"), Template)) return false;

		Template->DisplayName = FText::FromString(TEXT("破损别墅"));
		Template->Description = FText::FromString(TEXT("高级住宅模板，故意配置缺失模型以测试竣工异常自愈与需修复状态。"));
		Template->TemplateTags.Reset();
		Template->TemplateTags.AddTag(HBT_Tags::TemplateType::House.GetTag());
		Template->TemplateTags.AddTag(HB_DemoTags::Template::Type::House.GetTag());
		Template->PriceMoney = 200;
		Template->Resources.Empty();
		Template->RefundRatio = 1.0f;
		Template->DaysToBuild = 1;
		Template->ConstructionStageActorClass = TSoftClassPtr<AActor>(FSoftObjectPath(TEXT("/HomelandBuilder/Actors/BP_HBT_ConstructionStage.BP_HBT_ConstructionStage_C")));
		Template->CompletedActorClass = TSoftClassPtr<AActor>(FSoftObjectPath(TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Templates/BP_BrokenVilla_Missing.BP_BrokenVilla_Missing_C")));
		Template->CompletedTemplateLevel = nullptr;

		TestTrue(TEXT("Save DA_HBT_BrokenVilla"), SaveAssetToDisk(Template, TemplateDir + Name));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_DemoValidateAllDataAssetsTest,
	"HomelandBuilder.DemoLevel.ValidateAllDataAssets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_DemoValidateAllDataAssetsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString BuildingDir = TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Buildings/");
	const FString FarmingDir = TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Farming/");
	const FString TemplateDir = TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Templates/");

	// =========================================================================
	// Part A: 10 Building DataAssets Validation
	// =========================================================================

	// 1. DA_Demo_Floor
	{
		UBuildingAssetDefinition* Floor = LoadObject<UBuildingAssetDefinition>(nullptr, *(BuildingDir + TEXT("DA_Demo_Floor.DA_Demo_Floor")));
		TestNotNull(TEXT("Load DA_Demo_Floor"), Floor);
		if (Floor)
		{
			TestEqual(TEXT("Floor RenderMode is Actor"), Floor->RenderMode, EHB_RenderMode::Actor);
			TestEqual(TEXT("Floor ActorClass is AHB_PlacedFloor"), Floor->ActorClass.Get(), AHB_PlacedFloor::StaticClass());
			TestEqual(TEXT("Floor FootprintSize is (400, 400, 20)"), Floor->FootprintSize, FVector(400.0, 400.0, 20.0));
			TestTrue(TEXT("Floor has Socket.Floor"), Floor->AssetTags.HasTag(HB_Tags::Socket::Floor.GetTag()));
			TestTrue(TEXT("Floor has Asset.Building"), Floor->AssetTags.HasTag(HB_Tags::Asset::Building.GetTag()));
			TestTrue(TEXT("Floor AllowedSocketTags has Socket.Floor"), Floor->AllowedSocketTags.HasTag(HB_Tags::Socket::Floor.GetTag()));
			TestEqual(TEXT("Floor PlacementRules stays empty for free-place + magnetic edge snap"), Floor->PlacementRules.Num(), 0);
			TestEqual(TEXT("Floor InventoryItemTag is Build::Floor"), Floor->InventoryItemTag, HB_DemoTags::Build::Floor.GetTag());
			TestTrue(TEXT("Floor bRefundOnDemolish is true"), Floor->bRefundOnDemolish);
		}
	}

	// 2. DA_Demo_Wall
	{
		UBuildingAssetDefinition* Wall = LoadObject<UBuildingAssetDefinition>(nullptr, *(BuildingDir + TEXT("DA_Demo_Wall.DA_Demo_Wall")));
		TestNotNull(TEXT("Load DA_Demo_Wall"), Wall);
		if (Wall)
		{
			TestEqual(TEXT("Wall RenderMode is Actor"), Wall->RenderMode, EHB_RenderMode::Actor);
			TestEqual(TEXT("Wall ActorClass is AHB_PlacedWall"), Wall->ActorClass.Get(), AHB_PlacedWall::StaticClass());
			TestEqual(TEXT("Wall FootprintSize is (400, 20, 300)"), Wall->FootprintSize, FVector(400.0, 20.0, 300.0));
			TestTrue(TEXT("Wall has Socket.Wall"), Wall->AssetTags.HasTag(HB_Tags::Socket::Wall.GetTag()));
			TestTrue(TEXT("Wall AllowedSocketTags has Socket.Wall"), Wall->AllowedSocketTags.HasTag(HB_Tags::Socket::Wall.GetTag()));
			TestEqual(TEXT("Wall InventoryItemTag is Build::Wall"), Wall->InventoryItemTag, HB_DemoTags::Build::Wall.GetTag());
			TestTrue(TEXT("Wall bRefundOnDemolish is true"), Wall->bRefundOnDemolish);
			TestEqual(TEXT("Wall has 3 Variants"), Wall->Variants.Num(), 3);
			if (Wall->Variants.Num() >= 2)
			{
				TestEqual(TEXT("Wall Variant 1 is Red"), Wall->Variants[1].VariantId, FName(TEXT("Red")));
				TestTrue(TEXT("Wall Variant 1 Red Tint is (0.85, 0.12, 0.12, 1.0)"),
					Wall->Variants[1].Tint.Equals(FLinearColor(0.85f, 0.12f, 0.12f, 1.0f), 0.001f));
			}
			TestEqual(TEXT("Wall has 1 PlacementRule"), Wall->PlacementRules.Num(), 1);
			if (Wall->PlacementRules.Num() > 0)
			{
				UHB_Rule_RequireSnap* SnapRule = Cast<UHB_Rule_RequireSnap>(Wall->PlacementRules[0]);
				TestNotNull(TEXT("Wall PlacementRule is RequireSnap"), SnapRule);
				if (SnapRule)
				{
					TestEqual(TEXT("Wall RequiredSocketCategoryTag is Socket.Wall"), SnapRule->RequiredSocketCategoryTag, HB_Tags::Socket::Wall.GetTag());
					TestEqual(TEXT("Wall AttachDirection is Down"), SnapRule->AttachDirection, EHB_AttachDirection::Down);
					TestEqual(TEXT("Wall SearchDistance is 100"), SnapRule->SearchDistance, 100.0f);
				}
			}
		}
	}

	// 3. DA_Demo_WallDecor
	{
		UBuildingAssetDefinition* WallDecor = LoadObject<UBuildingAssetDefinition>(nullptr, *(BuildingDir + TEXT("DA_Demo_WallDecor.DA_Demo_WallDecor")));
		TestNotNull(TEXT("Load DA_Demo_WallDecor"), WallDecor);
		if (WallDecor)
		{
			TestEqual(TEXT("WallDecor RenderMode is Actor"), WallDecor->RenderMode, EHB_RenderMode::Actor);
			TestEqual(TEXT("WallDecor ActorClass is AHB_PlacedWallDecor"), WallDecor->ActorClass.Get(), AHB_PlacedWallDecor::StaticClass());
			TestEqual(TEXT("WallDecor FootprintSize is (60, 15, 60)"), WallDecor->FootprintSize, FVector(60.0, 15.0, 60.0));
			TestTrue(TEXT("WallDecor has Asset.Decoration"), WallDecor->AssetTags.HasTag(HB_Tags::Asset::Decoration.GetTag()));
			TestTrue(TEXT("WallDecor AllowedSocketTags has Surface.Wall"), WallDecor->AllowedSocketTags.HasTag(HB_Tags::Surface::Wall.GetTag()));
			TestEqual(TEXT("WallDecor InventoryItemTag is Build::WallDecor"), WallDecor->InventoryItemTag, HB_DemoTags::Build::WallDecor.GetTag());
			TestTrue(TEXT("WallDecor bRefundOnDemolish is true"), WallDecor->bRefundOnDemolish);
			TestEqual(TEXT("WallDecor has 1 PlacementRule"), WallDecor->PlacementRules.Num(), 1);
			if (WallDecor->PlacementRules.Num() > 0)
			{
				UHB_Rule_RequireSnap* SnapRule = Cast<UHB_Rule_RequireSnap>(WallDecor->PlacementRules[0]);
				TestNotNull(TEXT("WallDecor PlacementRule is RequireSnap"), SnapRule);
				if (SnapRule)
				{
					TestEqual(TEXT("WallDecor RequiredSocketCategoryTag is Surface.Wall"), SnapRule->RequiredSocketCategoryTag, HB_Tags::Surface::Wall.GetTag());
					TestEqual(TEXT("WallDecor AttachDirection is AnyHorizontal"), SnapRule->AttachDirection, EHB_AttachDirection::AnyHorizontal);
					TestEqual(TEXT("WallDecor SearchDistance is 100"), SnapRule->SearchDistance, 100.0f);
				}
			}
		}
	}

	// 4. DA_Demo_Ceiling
	{
		UBuildingAssetDefinition* Ceiling = LoadObject<UBuildingAssetDefinition>(nullptr, *(BuildingDir + TEXT("DA_Demo_Ceiling.DA_Demo_Ceiling")));
		TestNotNull(TEXT("Load DA_Demo_Ceiling"), Ceiling);
		if (Ceiling)
		{
			TestEqual(TEXT("Ceiling RenderMode is Actor"), Ceiling->RenderMode, EHB_RenderMode::Actor);
			TestEqual(TEXT("Ceiling ActorClass is AHB_PlacedCeiling"), Ceiling->ActorClass.Get(), AHB_PlacedCeiling::StaticClass());
			TestEqual(TEXT("Ceiling FootprintSize is (400, 400, 20)"), Ceiling->FootprintSize, FVector(400.0, 400.0, 20.0));
			TestTrue(TEXT("Ceiling has Socket.Ceiling"), Ceiling->AssetTags.HasTag(HB_Tags::Socket::Ceiling.GetTag()));
			TestTrue(TEXT("Ceiling AllowedSocketTags has Socket.Ceiling"), Ceiling->AllowedSocketTags.HasTag(HB_Tags::Socket::Ceiling.GetTag()));
			TestEqual(TEXT("Ceiling InventoryItemTag is Build::Ceiling"), Ceiling->InventoryItemTag, HB_DemoTags::Build::Ceiling.GetTag());
			TestTrue(TEXT("Ceiling bRefundOnDemolish is true"), Ceiling->bRefundOnDemolish);
			TestEqual(TEXT("Ceiling has 1 PlacementRule"), Ceiling->PlacementRules.Num(), 1);
			if (Ceiling->PlacementRules.Num() > 0)
			{
				UHB_Rule_RequireSnap* SnapRule = Cast<UHB_Rule_RequireSnap>(Ceiling->PlacementRules[0]);
				TestNotNull(TEXT("Ceiling PlacementRule is RequireSnap"), SnapRule);
				if (SnapRule)
				{
					TestEqual(TEXT("Ceiling RequiredSocketCategoryTag is Socket.Ceiling"), SnapRule->RequiredSocketCategoryTag, HB_Tags::Socket::Ceiling.GetTag());
					TestEqual(TEXT("Ceiling AttachDirection is Down"), SnapRule->AttachDirection, EHB_AttachDirection::Down);
					TestEqual(TEXT("Ceiling SearchDistance is 350"), SnapRule->SearchDistance, 350.0f);
				}
			}
		}
	}

	// 5. DA_Demo_CeilingDecor
	{
		UBuildingAssetDefinition* CeilingDecor = LoadObject<UBuildingAssetDefinition>(nullptr, *(BuildingDir + TEXT("DA_Demo_CeilingDecor.DA_Demo_CeilingDecor")));
		TestNotNull(TEXT("Load DA_Demo_CeilingDecor"), CeilingDecor);
		if (CeilingDecor)
		{
			TestEqual(TEXT("CeilingDecor RenderMode is Actor"), CeilingDecor->RenderMode, EHB_RenderMode::Actor);
			TestEqual(TEXT("CeilingDecor ActorClass is AHB_PlacedCeilingDecor"), CeilingDecor->ActorClass.Get(), AHB_PlacedCeilingDecor::StaticClass());
			TestEqual(TEXT("CeilingDecor FootprintSize is (50, 50, 50)"), CeilingDecor->FootprintSize, FVector(50.0, 50.0, 50.0));
			TestTrue(TEXT("CeilingDecor has Asset.Decoration"), CeilingDecor->AssetTags.HasTag(HB_Tags::Asset::Decoration.GetTag()));
			TestTrue(TEXT("CeilingDecor AllowedSocketTags has Surface.Ceiling"), CeilingDecor->AllowedSocketTags.HasTag(HB_Tags::Surface::Ceiling.GetTag()));
			TestEqual(TEXT("CeilingDecor InventoryItemTag is Build::Lamp"), CeilingDecor->InventoryItemTag, HB_DemoTags::Build::Lamp.GetTag());
			TestTrue(TEXT("CeilingDecor bRefundOnDemolish is true"), CeilingDecor->bRefundOnDemolish);
			TestEqual(TEXT("CeilingDecor has 1 PlacementRule"), CeilingDecor->PlacementRules.Num(), 1);
			if (CeilingDecor->PlacementRules.Num() > 0)
			{
				UHB_Rule_RequireSnap* SnapRule = Cast<UHB_Rule_RequireSnap>(CeilingDecor->PlacementRules[0]);
				TestNotNull(TEXT("CeilingDecor PlacementRule is RequireSnap"), SnapRule);
				if (SnapRule)
				{
					TestEqual(TEXT("CeilingDecor RequiredSocketCategoryTag is Surface.Ceiling"), SnapRule->RequiredSocketCategoryTag, HB_Tags::Surface::Ceiling.GetTag());
					TestEqual(TEXT("CeilingDecor AttachDirection is Up"), SnapRule->AttachDirection, EHB_AttachDirection::Up);
					TestEqual(TEXT("CeilingDecor SearchDistance is 100"), SnapRule->SearchDistance, 100.0f);
				}
			}
		}
	}

	// 6. DA_Demo_Table
	{
		UBuildingAssetDefinition* Table = LoadObject<UBuildingAssetDefinition>(nullptr, *(BuildingDir + TEXT("DA_Demo_Table.DA_Demo_Table")));
		TestNotNull(TEXT("Load DA_Demo_Table"), Table);
		if (Table)
		{
			TestEqual(TEXT("Table RenderMode is Actor"), Table->RenderMode, EHB_RenderMode::Actor);
			TestEqual(TEXT("Table ActorClass is AHB_PlacedTable"), Table->ActorClass.Get(), AHB_PlacedTable::StaticClass());
			TestEqual(TEXT("Table FootprintSize is (120, 120, 80)"), Table->FootprintSize, FVector(120.0, 120.0, 80.0));
			TestTrue(TEXT("Table has Asset.Furniture"), Table->AssetTags.HasTag(HB_Tags::Asset::Furniture.GetTag()));
			TestEqual(TEXT("Table InventoryItemTag is Build::Table"), Table->InventoryItemTag, HB_DemoTags::Build::Table.GetTag());
			TestTrue(TEXT("Table bRefundOnDemolish is true"), Table->bRefundOnDemolish);
		}
	}

	// 7. DA_Demo_TableDecor
	{
		UBuildingAssetDefinition* TableDecor = LoadObject<UBuildingAssetDefinition>(nullptr, *(BuildingDir + TEXT("DA_Demo_TableDecor.DA_Demo_TableDecor")));
		TestNotNull(TEXT("Load DA_Demo_TableDecor"), TableDecor);
		if (TableDecor)
		{
			TestEqual(TEXT("TableDecor RenderMode is Actor"), TableDecor->RenderMode, EHB_RenderMode::Actor);
			TestEqual(TEXT("TableDecor ActorClass is AHB_PlacedTableDecor"), TableDecor->ActorClass.Get(), AHB_PlacedTableDecor::StaticClass());
			TestEqual(TEXT("TableDecor FootprintSize is (30, 30, 40)"), TableDecor->FootprintSize, FVector(30.0, 30.0, 40.0));
			TestTrue(TEXT("TableDecor has Asset.Decoration"), TableDecor->AssetTags.HasTag(HB_Tags::Asset::Decoration.GetTag()));
			TestTrue(TEXT("TableDecor AllowedSocketTags has Surface.Table"), TableDecor->AllowedSocketTags.HasTag(HB_Tags::Surface::Table.GetTag()));
			TestEqual(TEXT("TableDecor InventoryItemTag is Build::TableDecor"), TableDecor->InventoryItemTag, HB_DemoTags::Build::TableDecor.GetTag());
			TestFalse(TEXT("TableDecor bRefundOnDemolish is FALSE (CRITICAL QA BRANCH)"), TableDecor->bRefundOnDemolish);
			TestEqual(TEXT("TableDecor has 1 PlacementRule"), TableDecor->PlacementRules.Num(), 1);
			if (TableDecor->PlacementRules.Num() > 0)
			{
				UHB_Rule_RequireSnap* SnapRule = Cast<UHB_Rule_RequireSnap>(TableDecor->PlacementRules[0]);
				TestNotNull(TEXT("TableDecor PlacementRule is RequireSnap"), SnapRule);
				if (SnapRule)
				{
					TestEqual(TEXT("TableDecor RequiredSocketCategoryTag is Surface.Table"), SnapRule->RequiredSocketCategoryTag, HB_Tags::Surface::Table.GetTag());
					TestEqual(TEXT("TableDecor AttachDirection is Down"), SnapRule->AttachDirection, EHB_AttachDirection::Down);
					TestEqual(TEXT("TableDecor SearchDistance is 80"), SnapRule->SearchDistance, 80.0f);
				}
			}
		}
	}

	// 8. DA_Demo_SlopePillar
	{
		UBuildingAssetDefinition* SlopePillar = LoadObject<UBuildingAssetDefinition>(nullptr, *(BuildingDir + TEXT("DA_Demo_SlopePillar.DA_Demo_SlopePillar")));
		TestNotNull(TEXT("Load DA_Demo_SlopePillar"), SlopePillar);
		if (SlopePillar)
		{
			TestEqual(TEXT("SlopePillar RenderMode is ISM (CRITICAL)"), SlopePillar->RenderMode, EHB_RenderMode::ISM);
			TestNull(TEXT("SlopePillar ActorClass is null"), SlopePillar->ActorClass.Get());
			TestEqual(TEXT("SlopePillar FootprintSize is (100, 100, 200)"), SlopePillar->FootprintSize, FVector(100.0, 100.0, 200.0));
			TestEqual(TEXT("SlopePillar CollisionProfileName is BlockAll"), SlopePillar->CollisionProfileName, FName(TEXT("BlockAll")));
			TestTrue(TEXT("SlopePillar has Asset.Building"), SlopePillar->AssetTags.HasTag(HB_Tags::Asset::Building.GetTag()));
			TestEqual(TEXT("SlopePillar InventoryItemTag is Build::SlopePillar"), SlopePillar->InventoryItemTag, HB_DemoTags::Build::SlopePillar.GetTag());
			TestTrue(TEXT("SlopePillar bRefundOnDemolish is true"), SlopePillar->bRefundOnDemolish);
			TestEqual(TEXT("SlopePillar has 2 Variants"), SlopePillar->Variants.Num(), 2);
			TestEqual(TEXT("SlopePillar has 1 PlacementRule"), SlopePillar->PlacementRules.Num(), 1);
			if (SlopePillar->PlacementRules.Num() > 0)
			{
				UHB_Rule_TerrainSlope* SlopeRule = Cast<UHB_Rule_TerrainSlope>(SlopePillar->PlacementRules[0]);
				TestNotNull(TEXT("SlopePillar PlacementRule is TerrainSlope"), SlopeRule);
				if (SlopeRule)
				{
					TestTrue(TEXT("SlopeRule bCheckSlope is true"), SlopeRule->bCheckSlope);
					TestEqual(TEXT("SlopeRule MaxSlopeDegrees is 25"), SlopeRule->MaxSlopeDegrees, 25.0f);
					TestEqual(TEXT("SlopeRule MinSpacingDistance is 250"), SlopeRule->MinSpacingDistance, 250.0f);
					TestEqual(TEXT("SlopeRule GroundTraceChannel is ECC_WorldStatic"), SlopeRule->GroundTraceChannel, ECC_WorldStatic);
				}
			}
		}
	}

	// 9. DA_Demo_StatefulBeacon
	{
		UBuildingAssetDefinition* Beacon = LoadObject<UBuildingAssetDefinition>(nullptr, *(BuildingDir + TEXT("DA_Demo_StatefulBeacon.DA_Demo_StatefulBeacon")));
		TestNotNull(TEXT("Load DA_Demo_StatefulBeacon"), Beacon);
		if (Beacon)
		{
			TestEqual(TEXT("Beacon RenderMode is Actor"), Beacon->RenderMode, EHB_RenderMode::Actor);
			TestEqual(TEXT("Beacon ActorClass is AHB_DemoStatefulGadgetActor"), Beacon->ActorClass.Get(), AHB_DemoStatefulGadgetActor::StaticClass());
			TestEqual(TEXT("Beacon FootprintSize is (80, 80, 150)"), Beacon->FootprintSize, FVector(80.0, 80.0, 150.0));
			TestTrue(TEXT("Beacon has Asset.Furniture"), Beacon->AssetTags.HasTag(HB_Tags::Asset::Furniture.GetTag()));
			TestEqual(TEXT("Beacon InventoryItemTag is Build::Beacon"), Beacon->InventoryItemTag, HB_DemoTags::Build::Beacon.GetTag());
			TestTrue(TEXT("Beacon bRefundOnDemolish is true"), Beacon->bRefundOnDemolish);
		}
	}

	// 10. DA_Demo_SoilTile_Outdoor
	{
		UBuildingAssetDefinition* SoilTile = LoadObject<UBuildingAssetDefinition>(nullptr, *(BuildingDir + TEXT("DA_Demo_SoilTile_Outdoor.DA_Demo_SoilTile_Outdoor")));
		TestNotNull(TEXT("Load DA_Demo_SoilTile_Outdoor"), SoilTile);
		if (SoilTile)
		{
			TestEqual(TEXT("SoilTile RenderMode is Actor"), SoilTile->RenderMode, EHB_RenderMode::Actor);
			TestEqual(TEXT("SoilTile ActorClass is AHBF_SoilActor"), SoilTile->ActorClass.Get(), AHBF_SoilActor::StaticClass());
			TestEqual(TEXT("SoilTile FootprintSize is (100, 100, 20)"), SoilTile->FootprintSize, FVector(100.0, 100.0, 20.0));
			TestTrue(TEXT("SoilTile has Surface.Soil"), SoilTile->AssetTags.HasTag(HB_Tags::Surface::Soil.GetTag()));
			TestTrue(TEXT("SoilTile has Asset.Building"), SoilTile->AssetTags.HasTag(HB_Tags::Asset::Building.GetTag()));
			TestEqual(TEXT("SoilTile InventoryItemTag is Build::Soil"), SoilTile->InventoryItemTag, HB_DemoTags::Build::Soil.GetTag());
			TestTrue(TEXT("SoilTile bRefundOnDemolish is true"), SoilTile->bRefundOnDemolish);
			TestEqual(TEXT("SoilTile has 2 Variants"), SoilTile->Variants.Num(), 2);
		}
	}

	// 11-14. Internal Demo Fixture Building DataAssets
	{
		UBuildingAssetDefinition* PlanterBox = LoadObject<UBuildingAssetDefinition>(nullptr, *(BuildingDir + TEXT("DA_Demo_PlanterBox_4Slot.DA_Demo_PlanterBox_4Slot")));
		TestNotNull(TEXT("Load DA_Demo_PlanterBox_4Slot"), PlanterBox);
		if (PlanterBox)
		{
			TestEqual(TEXT("PlanterBox ActorClass is AHB_DemoPlanterBoxActor"), PlanterBox->ActorClass.Get(), AHB_DemoPlanterBoxActor::StaticClass());
			TestFalse(TEXT("PlanterBox InventoryItemTag is empty"), PlanterBox->InventoryItemTag.IsValid());
			TestEqual(TEXT("PlanterBox has 2 Variants"), PlanterBox->Variants.Num(), 2);
		}

		UBuildingAssetDefinition* GoldenSoil = LoadObject<UBuildingAssetDefinition>(nullptr, *(BuildingDir + TEXT("DA_Demo_SoilTile_Golden.DA_Demo_SoilTile_Golden")));
		TestNotNull(TEXT("Load DA_Demo_SoilTile_Golden"), GoldenSoil);
		if (GoldenSoil)
		{
			TestEqual(TEXT("GoldenSoil ActorClass is AHB_DemoGoldenSoilActor"), GoldenSoil->ActorClass.Get(), AHB_DemoGoldenSoilActor::StaticClass());
			TestFalse(TEXT("GoldenSoil InventoryItemTag is empty"), GoldenSoil->InventoryItemTag.IsValid());
		}

		UBuildingAssetDefinition* GreenhouseSoil = LoadObject<UBuildingAssetDefinition>(nullptr, *(BuildingDir + TEXT("DA_Demo_SoilTile_Greenhouse.DA_Demo_SoilTile_Greenhouse")));
		TestNotNull(TEXT("Load DA_Demo_SoilTile_Greenhouse"), GreenhouseSoil);
		if (GreenhouseSoil)
		{
			TestEqual(TEXT("GreenhouseSoil ActorClass is AHB_DemoGreenhouseSoilActor"), GreenhouseSoil->ActorClass.Get(), AHB_DemoGreenhouseSoilActor::StaticClass());
			TestFalse(TEXT("GreenhouseSoil InventoryItemTag is empty"), GreenhouseSoil->InventoryItemTag.IsValid());
		}

		UBuildingAssetDefinition* PedestalTable = LoadObject<UBuildingAssetDefinition>(nullptr, *(BuildingDir + TEXT("DA_Demo_PedestalTable.DA_Demo_PedestalTable")));
		TestNotNull(TEXT("Load DA_Demo_PedestalTable"), PedestalTable);
		if (PedestalTable)
		{
			TestEqual(TEXT("PedestalTable ActorClass is AHB_DemoPedestalTableActor"), PedestalTable->ActorClass.Get(), AHB_DemoPedestalTableActor::StaticClass());
			TestFalse(TEXT("PedestalTable InventoryItemTag is empty"), PedestalTable->InventoryItemTag.IsValid());
		}
	}

	// =========================================================================
	// Part B: 6 Plant DataAssets Validation
	// =========================================================================

	// 1. DA_Plant_PumpkinFruit
	{
		UHBF_PlantAssetDefinition* Crop = LoadObject<UHBF_PlantAssetDefinition>(nullptr, *(FarmingDir + TEXT("DA_Plant_PumpkinFruit.DA_Plant_PumpkinFruit")));
		TestNotNull(TEXT("Load DA_Plant_PumpkinFruit"), Crop);
		if (Crop)
		{
			TestEqual(TEXT("PumpkinFruit CropCategory is Basic"), Crop->CropCategory, EHBF_CropCategory::Basic);
			TestEqual(TEXT("PumpkinFruit NumGrowthStages is 1"), Crop->NumGrowthStages, 1);
			TestFalse(TEXT("PumpkinFruit bRequiresWater is false"), Crop->bRequiresWater);
			TestFalse(TEXT("PumpkinFruit InventoryItemTag is not valid (CRITICAL empty)"), Crop->InventoryItemTag.IsValid());
			TestFalse(TEXT("PumpkinFruit SeedItemTag is not valid (empty)"), Crop->SeedItemTag.IsValid());
			TestEqual(TEXT("PumpkinFruit HarvestYields count is 1"), Crop->HarvestYields.Num(), 1);
		}
	}

	// 2. DA_Plant_Carrot
	{
		UHBF_PlantAssetDefinition* Crop = LoadObject<UHBF_PlantAssetDefinition>(nullptr, *(FarmingDir + TEXT("DA_Plant_Carrot.DA_Plant_Carrot")));
		TestNotNull(TEXT("Load DA_Plant_Carrot"), Crop);
		if (Crop)
		{
			TestEqual(TEXT("Carrot CropCategory is Basic"), Crop->CropCategory, EHBF_CropCategory::Basic);
			TestEqual(TEXT("Carrot NumGrowthStages is 3"), Crop->NumGrowthStages, 3);
			TestEqual(TEXT("Carrot DeadVariantBits is 3"), Crop->DeadVariantBits, 3);
			TestTrue(TEXT("Carrot bRequiresWater is true"), Crop->bRequiresWater);
			TestEqual(TEXT("Carrot MaxDaysWithoutWater is 2"), Crop->MaxDaysWithoutWater, 2);
			TestTrue(TEXT("Carrot bCanBeFertilized is true"), Crop->bCanBeFertilized);
			TestEqual(TEXT("Carrot GrowSeasons is 7"), Crop->GrowSeasons, 7);
			TestEqual(TEXT("Carrot OutOfSeasonBehavior is Die"), Crop->OutOfSeasonBehavior, EHBF_OutOfSeasonBehavior::Die);
			TestEqual(TEXT("Carrot SeedItemTag is Seed::Carrot"), Crop->SeedItemTag, HB_DemoTags::Seed::Carrot.GetTag());
			TestFalse(TEXT("Carrot InventoryItemTag is not valid (CRITICAL empty)"), Crop->InventoryItemTag.IsValid());
			TestEqual(TEXT("Carrot HarvestYields count is 2"), Crop->HarvestYields.Num(), 2);
		}
	}

	// 3. DA_Plant_Blueberry
	{
		UHBF_PlantAssetDefinition* Crop = LoadObject<UHBF_PlantAssetDefinition>(nullptr, *(FarmingDir + TEXT("DA_Plant_Blueberry.DA_Plant_Blueberry")));
		TestNotNull(TEXT("Load DA_Plant_Blueberry"), Crop);
		if (Crop)
		{
			TestEqual(TEXT("Blueberry CropCategory is Regrowable"), Crop->CropCategory, EHBF_CropCategory::Regrowable);
			TestEqual(TEXT("Blueberry NumGrowthStages is 4"), Crop->NumGrowthStages, 4);
			TestEqual(TEXT("Blueberry DeadVariantBits is 4"), Crop->DeadVariantBits, 4);
			TestTrue(TEXT("Blueberry bRequiresWater is true"), Crop->bRequiresWater);
			TestEqual(TEXT("Blueberry MaxDaysWithoutWater is 0"), Crop->MaxDaysWithoutWater, 0);
			TestTrue(TEXT("Blueberry bCanBeFertilized is true"), Crop->bCanBeFertilized);
			TestEqual(TEXT("Blueberry GrowSeasons is 2"), Crop->GrowSeasons, 2);
			TestEqual(TEXT("Blueberry OutOfSeasonBehavior is StopGrowing"), Crop->OutOfSeasonBehavior, EHBF_OutOfSeasonBehavior::StopGrowing);
			TestEqual(TEXT("Blueberry SeedItemTag is Seed::Blueberry"), Crop->SeedItemTag, HB_DemoTags::Seed::Blueberry.GetTag());
			TestFalse(TEXT("Blueberry InventoryItemTag is not valid (CRITICAL empty)"), Crop->InventoryItemTag.IsValid());
			TestEqual(TEXT("Blueberry HarvestYields count is 1"), Crop->HarvestYields.Num(), 1);
			TestEqual(TEXT("Blueberry MaxHarvestCount is 2"), Crop->MaxHarvestCount, 2);
			TestEqual(TEXT("Blueberry RegrowStage is 2"), Crop->RegrowStage, 2);
		}
	}

	// 4. DA_Plant_AppleTree
	{
		UHBF_PlantAssetDefinition* Crop = LoadObject<UHBF_PlantAssetDefinition>(nullptr, *(FarmingDir + TEXT("DA_Plant_AppleTree.DA_Plant_AppleTree")));
		TestNotNull(TEXT("Load DA_Plant_AppleTree"), Crop);
		if (Crop)
		{
			TestEqual(TEXT("AppleTree CropCategory is FruitTree"), Crop->CropCategory, EHBF_CropCategory::FruitTree);
			TestEqual(TEXT("AppleTree NumGrowthStages is 3"), Crop->NumGrowthStages, 3);
			TestFalse(TEXT("AppleTree bRequiresWater is false"), Crop->bRequiresWater);
			TestTrue(TEXT("AppleTree bCanBeFertilized is true"), Crop->bCanBeFertilized);
			TestEqual(TEXT("AppleTree GrowSeasons is 0"), Crop->GrowSeasons, 0);
			TestEqual(TEXT("AppleTree OutOfSeasonBehavior is Unaffected"), Crop->OutOfSeasonBehavior, EHBF_OutOfSeasonBehavior::Unaffected);
			TestEqual(TEXT("AppleTree SeedItemTag is Seed::AppleSapling"), Crop->SeedItemTag, HB_DemoTags::Seed::AppleSapling.GetTag());
			TestFalse(TEXT("AppleTree InventoryItemTag is not valid (CRITICAL empty)"), Crop->InventoryItemTag.IsValid());
			TestEqual(TEXT("AppleTree FruitProductionIntervalDays is 2"), Crop->FruitProductionIntervalDays, 2);
			TestEqual(TEXT("AppleTree FruitSeasons is 4"), Crop->FruitSeasons, 4);
		}
	}

	// 5. DA_Plant_PumpkinStem
	{
		UHBF_PlantAssetDefinition* Crop = LoadObject<UHBF_PlantAssetDefinition>(nullptr, *(FarmingDir + TEXT("DA_Plant_PumpkinStem.DA_Plant_PumpkinStem")));
		TestNotNull(TEXT("Load DA_Plant_PumpkinStem"), Crop);
		if (Crop)
		{
			TestEqual(TEXT("PumpkinStem CropCategory is Spreading"), Crop->CropCategory, EHBF_CropCategory::Spreading);
			TestEqual(TEXT("PumpkinStem NumGrowthStages is 2"), Crop->NumGrowthStages, 2);
			TestTrue(TEXT("PumpkinStem bRequiresWater is true"), Crop->bRequiresWater);
			TestTrue(TEXT("PumpkinStem bCanBeFertilized is true"), Crop->bCanBeFertilized);
			TestEqual(TEXT("PumpkinStem SeedItemTag is Seed::Pumpkin"), Crop->SeedItemTag, HB_DemoTags::Seed::Pumpkin.GetTag());
			TestFalse(TEXT("PumpkinStem InventoryItemTag is not valid (CRITICAL empty)"), Crop->InventoryItemTag.IsValid());
			TestEqual(TEXT("PumpkinStem SpreadIntervalDays is 1"), Crop->SpreadIntervalDays, 1);
			TestEqual(TEXT("PumpkinStem SpreadSearchRadius is 250"), Crop->SpreadSearchRadius, 250.0f);
			TestEqual(TEXT("PumpkinStem MaxSimultaneousFruits is 2"), Crop->MaxSimultaneousFruits, 2);
			TestEqual(TEXT("PumpkinStem SpreadSurfaceCategoryTag is Surface.Soil"), Crop->SpreadSurfaceCategoryTag, HB_Tags::Surface::Soil.GetTag());
			TestEqual(TEXT("PumpkinStem SpreadFruitDefinition path matches"),
				Crop->SpreadFruitDefinition.ToSoftObjectPath(),
				FSoftObjectPath(TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Farming/DA_Plant_PumpkinFruit.DA_Plant_PumpkinFruit")));
		}
	}

	// 6. DA_Plant_WildMushroom
	{
		UHBF_PlantAssetDefinition* Crop = LoadObject<UHBF_PlantAssetDefinition>(nullptr, *(FarmingDir + TEXT("DA_Plant_WildMushroom.DA_Plant_WildMushroom")));
		TestNotNull(TEXT("Load DA_Plant_WildMushroom"), Crop);
		if (Crop)
		{
			TestEqual(TEXT("WildMushroom CropCategory is Wild"), Crop->CropCategory, EHBF_CropCategory::Wild);
			TestEqual(TEXT("WildMushroom NumGrowthStages is 2"), Crop->NumGrowthStages, 2);
			TestFalse(TEXT("WildMushroom bRequiresWater is false"), Crop->bRequiresWater);
			TestFalse(TEXT("WildMushroom bCanBeFertilized is false"), Crop->bCanBeFertilized);
			TestEqual(TEXT("WildMushroom OutOfSeasonBehavior is StopGrowing"), Crop->OutOfSeasonBehavior, EHBF_OutOfSeasonBehavior::StopGrowing);
			TestFalse(TEXT("WildMushroom SeedItemTag is not valid (empty)"), Crop->SeedItemTag.IsValid());
			TestFalse(TEXT("WildMushroom InventoryItemTag is not valid (CRITICAL empty)"), Crop->InventoryItemTag.IsValid());
			TestEqual(TEXT("WildMushroom HarvestYields count is 1"), Crop->HarvestYields.Num(), 1);
		}
	}

	// =========================================================================
	// Part C: 1 Farming Registry DataAsset Validation
	// =========================================================================

	// DA_Demo_FarmingRegistry
	{
		UHBF_FarmingRegistry* Reg = LoadObject<UHBF_FarmingRegistry>(nullptr, *(FarmingDir + TEXT("DA_Demo_FarmingRegistry.DA_Demo_FarmingRegistry")));
		TestNotNull(TEXT("Load DA_Demo_FarmingRegistry"), Reg);
		if (Reg)
		{
			TestEqual(TEXT("FarmingRegistry Plants count is 6"), Reg->Plants.Num(), 6);
			TestEqual(TEXT("FarmingRegistry FertilizerEffects count is 5"), Reg->FertilizerEffects.Num(), 5);
			TestTrue(TEXT("FertilizerEffects has Speed"), Reg->FertilizerEffects.Contains(HB_DemoTags::Fertilizer::Speed.GetTag()));
			TestTrue(TEXT("FertilizerEffects has Yield"), Reg->FertilizerEffects.Contains(HB_DemoTags::Fertilizer::Yield.GetTag()));
			TestTrue(TEXT("FertilizerEffects has Luck"), Reg->FertilizerEffects.Contains(HB_DemoTags::Fertilizer::Luck.GetTag()));
			TestTrue(TEXT("FertilizerEffects has Quality"), Reg->FertilizerEffects.Contains(HB_DemoTags::Fertilizer::Quality.GetTag()));
			TestTrue(TEXT("FertilizerEffects has WaterRetention"), Reg->FertilizerEffects.Contains(HB_DemoTags::Fertilizer::WaterRetention.GetTag()));
			if (const FHBF_FertilizerEffect* WaterRetEff = Reg->FertilizerEffects.Find(HB_DemoTags::Fertilizer::WaterRetention.GetTag()))
			{
				TestTrue(TEXT("WaterRetention bRetainWater is true"), WaterRetEff->bRetainWater);
			}
			TestEqual(TEXT("FarmingRegistry WildSpawnRules count is 1"), Reg->WildSpawnRules.Num(), 1);
			if (Reg->WildSpawnRules.Num() > 0)
			{
				const FHBF_WildSpawnRule& Rule = Reg->WildSpawnRules[0];
				TestEqual(TEXT("WildSpawnRule PlantDefinition matches"),
					Rule.PlantDefinition.ToSoftObjectPath(),
					FSoftObjectPath(TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Farming/DA_Plant_WildMushroom.DA_Plant_WildMushroom")));
				TestEqual(TEXT("WildSpawnRule SurfaceCategoryTag is Surface.Soil"), Rule.SurfaceCategoryTag, HB_Tags::Surface::Soil.GetTag());
				TestEqual(TEXT("WildSpawnRule SpawnSeasons is 5"), Rule.SpawnSeasons, 5);
				TestEqual(TEXT("WildSpawnRule DailySpawnChance is 1.0"), Rule.DailySpawnChance, 1.0f);
				TestEqual(TEXT("WildSpawnRule MaxAlive is 3"), Rule.MaxAlive, 3);
			}
		}
	}

	// =========================================================================
	// Part D: 3 Template DataAssets Validation
	// =========================================================================

	// 1. DA_HBT_InstantKiosk
	{
		UHBT_TemplateAssetDefinition* Template = LoadObject<UHBT_TemplateAssetDefinition>(nullptr, *(TemplateDir + TEXT("DA_HBT_InstantKiosk.DA_HBT_InstantKiosk")));
		TestNotNull(TEXT("Load DA_HBT_InstantKiosk"), Template);
		if (Template)
		{
			TestEqual(TEXT("InstantKiosk PriceMoney is 100"), Template->PriceMoney, 100);
			TestEqual(TEXT("InstantKiosk DaysToBuild is 0"), Template->DaysToBuild, 0);
			TestEqual(TEXT("InstantKiosk RefundRatio is 0.5"), Template->RefundRatio, 0.5f);
			TestEqual(TEXT("InstantKiosk Resources count is 1"), Template->Resources.Num(), 1);
			if (Template->Resources.Num() > 0)
			{
				TestEqual(TEXT("InstantKiosk Resource Tag is Mat::Wood"), Template->Resources[0].ItemTag, HB_DemoTags::Mat::Wood.GetTag());
				TestEqual(TEXT("InstantKiosk Resource Count is 2"), Template->Resources[0].Count, 2);
			}
			TestTrue(TEXT("InstantKiosk has HBT Shop tag"), Template->TemplateTags.HasTag(HBT_Tags::TemplateType::Shop.GetTag()));
			TestTrue(TEXT("InstantKiosk has Demo Shop tag"), Template->TemplateTags.HasTag(HB_DemoTags::Template::Type::Shop.GetTag()));
			TestTrue(TEXT("InstantKiosk HasCompletedActorClass is true"), Template->HasCompletedActorClass());
		}
	}

	// 2. DA_HBT_StoneWarehouse
	{
		UHBT_TemplateAssetDefinition* Template = LoadObject<UHBT_TemplateAssetDefinition>(nullptr, *(TemplateDir + TEXT("DA_HBT_StoneWarehouse.DA_HBT_StoneWarehouse")));
		TestNotNull(TEXT("Load DA_HBT_StoneWarehouse"), Template);
		if (Template)
		{
			TestEqual(TEXT("StoneWarehouse PriceMoney is 500"), Template->PriceMoney, 500);
			TestEqual(TEXT("StoneWarehouse DaysToBuild is 3"), Template->DaysToBuild, 3);
			TestEqual(TEXT("StoneWarehouse RefundRatio is 0.5"), Template->RefundRatio, 0.5f);
			TestEqual(TEXT("StoneWarehouse Resources count is 1"), Template->Resources.Num(), 1);
			if (Template->Resources.Num() > 0)
			{
				TestEqual(TEXT("StoneWarehouse Resource Tag is Mat::Wood"), Template->Resources[0].ItemTag, HB_DemoTags::Mat::Wood.GetTag());
				TestEqual(TEXT("StoneWarehouse Resource Count is 4"), Template->Resources[0].Count, 4);
			}
			TestTrue(TEXT("StoneWarehouse has HBT Warehouse tag"), Template->TemplateTags.HasTag(HBT_Tags::TemplateType::Warehouse.GetTag()));
			TestTrue(TEXT("StoneWarehouse has Demo Warehouse tag"), Template->TemplateTags.HasTag(HB_DemoTags::Template::Type::Warehouse.GetTag()));
			TestTrue(TEXT("StoneWarehouse HasCompletedActorClass is true"), Template->HasCompletedActorClass());
			TestFalse(TEXT("StoneWarehouse ConstructionStageActorClass is not null"), Template->ConstructionStageActorClass.IsNull());
		}
	}

	// 3. DA_HBT_BrokenVilla
	{
		UHBT_TemplateAssetDefinition* Template = LoadObject<UHBT_TemplateAssetDefinition>(nullptr, *(TemplateDir + TEXT("DA_HBT_BrokenVilla.DA_HBT_BrokenVilla")));
		TestNotNull(TEXT("Load DA_HBT_BrokenVilla"), Template);
		if (Template)
		{
			TestEqual(TEXT("BrokenVilla PriceMoney is 200"), Template->PriceMoney, 200);
			TestEqual(TEXT("BrokenVilla DaysToBuild is 1"), Template->DaysToBuild, 1);
			TestEqual(TEXT("BrokenVilla RefundRatio is 1.0"), Template->RefundRatio, 1.0f);
			TestEqual(TEXT("BrokenVilla Resources empty"), Template->Resources.Num(), 0);
			TestTrue(TEXT("BrokenVilla has HBT House tag"), Template->TemplateTags.HasTag(HBT_Tags::TemplateType::House.GetTag()));
			TestTrue(TEXT("BrokenVilla has Demo House tag"), Template->TemplateTags.HasTag(HB_DemoTags::Template::Type::House.GetTag()));
			TestTrue(TEXT("BrokenVilla HasCompletedActorClass is true"), Template->HasCompletedActorClass());
			// CRITICAL: Unresolvable soft path ensures LoadSynchronous() returns nullptr, triggering RepairNeeded!
			TestNull(TEXT("BrokenVilla CompletedActorClass fails to resolve synchronously (RepairNeeded trigger)"),
				Template->CompletedActorClass.LoadSynchronous());
		}
	}

	return true;
}

#endif // WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
