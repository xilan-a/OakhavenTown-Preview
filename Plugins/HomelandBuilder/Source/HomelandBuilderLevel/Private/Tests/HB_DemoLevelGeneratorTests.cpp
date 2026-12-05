// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "TimerManager.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/PlayerStart.h"
#include "Engine/DirectionalLight.h"
#include "Components/DirectionalLightComponent.h"
#include "Engine/SkyLight.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "UObject/Package.h"
#include "UObject/Linker.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Components/BoxComponent.h"
#include "Components/TextRenderComponent.h"

#include "Framework/HB_DemoGameMode.h"
#include "Framework/HB_DemoPlayerController.h"
#include "Framework/HB_DemoCharacter.h"
#include "Framework/HB_DemoStatefulAdapter.h"
#include "UI/HB_DemoControlCenterWidget.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SNullWidget.h"
#include "Actors/HB_DemoSignboardActor.h"
#include "Actors/HB_DemoStatefulGadgetActor.h"
#include "Actors/HB_DemoSoilActors.h"
#include "Utils/HB_DemoTags.h"
#include "Types/HB_Tags.h"
#include "Actors/HB_PickupActor.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Actors/HB_BuildStationActor.h"
#include "Components/HB_SnapSocketMarkerComponent.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Components/HB_ActorLayoutRendererComponent.h"
#include "Actors/HB_PlacedBuildingElements.h"
#include "Data/HB_AssetDefinitions.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Subsystems/HB_BuildAuthorityService.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "SaveGame/HB_SaveGame.h"
#include "SaveGame/HB_SaveRecovery.h"
#include "SaveGame/HBF_SaveGame.h"
#include "SaveGame/HBT_SaveGame.h"

#include "Actors/HBF_SoilActor.h"
#include "Actors/HBF_AdvanceDayConsole.h"
#include "Actors/HBF_PlantActor.h"
#include "Types/HBF_FarmingTypes.h"
#include "Subsystems/HBF_FarmingSubsystem.h"

#include "Actors/HBT_TemplateParcelActor.h"
#include "Components/HBT_BuildAreaComponent.h"
#include "Components/HBT_OrderReplicationComponent.h"
#include "Data/HBT_TemplateAssetDefinition.h"
#include "Subsystems/HBT_TemplateAuthorityService.h"
#include "Types/HBT_Tags.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"

namespace HB_DemoLevelGenerator
{
	const FString MapPackagePath = TEXT("/HomelandBuilder/HomelandBuilderLevel/L_HomelandBuilder_QA");

	FString GetMapDiskFilename()
	{
		return FPackageName::LongPackageNameToFilename(MapPackagePath, FPackageName::GetMapPackageExtension());
	}

	FActorSpawnParameters MakeNamedSpawnParams(UWorld* World, const FString& InActorName)
	{
		FActorSpawnParameters SpawnParams;
		if (World && World->PersistentLevel && !InActorName.IsEmpty())
		{
			const FName DesiredName(*InActorName);
			if (UObject* StaleObj = StaticFindObjectFast(UObject::StaticClass(), World->PersistentLevel, DesiredName))
			{
				if (!IsValid(StaleObj) && !StaleObj->IsA<AActor>())
				{
					StaleObj->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_AllowPackageLinkerMismatch);
				}
			}
			SpawnParams.Name = DesiredName;
			SpawnParams.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Requested;
		}
		if (World) SpawnParams.OverrideLevel = World->PersistentLevel;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return SpawnParams;
	}

	AStaticMeshActor* SpawnStaticMeshActor(
		UWorld* World,
		const FString& InActorName,
		const FVector& InLocation,
		const FVector& InScale,
		UStaticMesh* InMesh,
		UMaterialInterface* InMaterial = nullptr,
		const FRotator& InRotation = FRotator::ZeroRotator)
	{
		if (!World) return nullptr;
		const FActorSpawnParameters SpawnParams = MakeNamedSpawnParams(World, InActorName);

		AStaticMeshActor* SMA = World->SpawnActor<AStaticMeshActor>(
			AStaticMeshActor::StaticClass(), InLocation, InRotation, SpawnParams);
		if (!SMA) return nullptr;

		if (UStaticMeshComponent* SMC = SMA->GetStaticMeshComponent())
		{
			if (InMesh) SMC->SetStaticMesh(InMesh);
			if (InMaterial) SMC->SetMaterial(0, InMaterial);
			SMC->SetWorldScale3D(InScale);
			SMC->SetCollisionProfileName(TEXT("BlockAll"));
			SMC->SetMobility(EComponentMobility::Static);
		}
		SMA->SetReplicates(false);
		SMA->MarkPackageDirty();
		return SMA;
	}

	AHB_PickupActor* SpawnPickup(
		UWorld* World,
		const FString& InActorName,
		const FVector& InLocation,
		const FText& InDisplayName,
		const FGameplayTag& InTag,
		int32 InQuantity,
		bool bInIsSeed)
	{
		if (!World) return nullptr;
		const FActorSpawnParameters SpawnParams = MakeNamedSpawnParams(World, InActorName);

		AHB_PickupActor* Pickup = World->SpawnActor<AHB_PickupActor>(
			AHB_PickupActor::StaticClass(), InLocation, FRotator::ZeroRotator, SpawnParams);
		if (!Pickup) return nullptr;

		Pickup->ItemDisplayName = InDisplayName;
		Pickup->ItemTag = InTag;
		Pickup->Quantity = InQuantity;
		Pickup->bIsSeed = bInIsSeed;
		Pickup->MarkPackageDirty();
		return Pickup;
	}

	static FParcelId MakeDeterministicParcelId(const FString& SeedName)
	{
		const uint32 H1 = GetTypeHash(SeedName);
		const uint32 H2 = GetTypeHash(SeedName + TEXT("_B"));
		const uint32 H3 = GetTypeHash(SeedName + TEXT("_C"));
		const uint32 H4 = GetTypeHash(SeedName + TEXT("_D"));
		return FParcelId(FGuid(H1, H2, H3, H4));
	}

	template <typename T>
	T* SpawnPlacedActor(
		UWorld* World,
		const FString& InActorName,
		const FVector& InLocation,
		const FRotator& InRotation = FRotator::ZeroRotator,
		bool bInNetLoadOnClient = false)
	{
		if (!World) return nullptr;
		const FActorSpawnParameters SpawnParams = MakeNamedSpawnParams(World, InActorName);

		T* PlacedActor = World->SpawnActor<T>(T::StaticClass(), InLocation, InRotation, SpawnParams);
		if (PlacedActor)
		{
			PlacedActor->SetPlacedObjectId(MakeDeterministicParcelId(InActorName + TEXT("_Placed")).Value);
			PlacedActor->bNetLoadOnClient = bInNetLoadOnClient;
			PlacedActor->MarkPackageDirty();
		}
		return PlacedActor;
	}

	AParcelRuntimeActor* SpawnParcel(
		UWorld* World,
		const FString& InActorName,
		const FVector& InLocation,
		const FName& InParcelId,
		const FName& InPersistentId,
		const FText& InDisplayName,
		int32 InBudgetLimit,
		const TArray<FVector2D>& InBoundary2D,
		bool bInClosed = true)
	{
		if (!World) return nullptr;
		const FActorSpawnParameters SpawnParams = MakeNamedSpawnParams(World, InActorName);

		AParcelRuntimeActor* Parcel = World->SpawnActor<AParcelRuntimeActor>(
			AParcelRuntimeActor::StaticClass(), InLocation, FRotator::ZeroRotator, SpawnParams);
		if (!Parcel) return nullptr;

		const FParcelId GeneratedParcelId = MakeDeterministicParcelId(InActorName);
		FParcelDefinition Def;
		Def.ParcelId = GeneratedParcelId;
		Def.ParcelPersistentId = InPersistentId;
		Def.DisplayName = InDisplayName;
		Def.BudgetLimit = InBudgetLimit;
		Def.Boundary.bClosed = bInClosed;
		for (const FVector2D& Point2D : InBoundary2D)
		{
			FParcelBoundaryPoint P;
			P.Position = Point2D;
			P.Height = 0.0f;
			Def.Boundary.Points.Add(P);
		}

		FParcelRuntimeState State;
		State.ParcelId = GeneratedParcelId;
		State.BudgetTotal = InBudgetLimit;
		State.BudgetRemaining = InBudgetLimit;
		State.bEditable = true;

		Parcel->SetParcelDefinition(Def);
		Parcel->SetRuntimeState(State);
		Parcel->RefreshParcelVisualization();
		Parcel->MarkPackageDirty();
		return Parcel;
	}

	AHBT_TemplateParcelActor* SpawnTemplateParcel(
		UWorld* World,
		const FString& InActorName,
		const FVector& InLocation,
		const FName& InParcelId,
		const FName& InPersistentId,
		const FText& InDisplayName,
		const FGameplayTagContainer& InAllowedTags,
		const FVector& InBoxExtent,
		const TArray<FVector2D>& InBoundary2D,
		bool bInUseAirWall = true)
	{
		if (!World) return nullptr;
		const FActorSpawnParameters SpawnParams = MakeNamedSpawnParams(World, InActorName);

		AHBT_TemplateParcelActor* TemplateParcel = World->SpawnActor<AHBT_TemplateParcelActor>(
			AHBT_TemplateParcelActor::StaticClass(), InLocation, FRotator::ZeroRotator, SpawnParams);
		if (!TemplateParcel) return nullptr;

		const FParcelId GeneratedParcelId = MakeDeterministicParcelId(InActorName);
		FParcelDefinition Def;
		Def.ParcelId = GeneratedParcelId;
		Def.ParcelPersistentId = InPersistentId;
		Def.DisplayName = InDisplayName;
		Def.AllowedTemplateTags = InAllowedTags;
		Def.Boundary.bClosed = true;
		for (const FVector2D& Point2D : InBoundary2D)
		{
			FParcelBoundaryPoint P;
			P.Position = Point2D;
			P.Height = 0.0f;
			Def.Boundary.Points.Add(P);
		}

		TemplateParcel->SetParcelDefinition(Def);
		TemplateParcel->SetFallbackParcelBoxExtent(InBoxExtent);
		if (UHBT_BuildAreaComponent* Area = TemplateParcel->GetBuildAreaComponent())
		{
			Area->SetUseAirWallBlocker(bInUseAirWall);
			Area->SetDefaultConstructionStageActorClass(
				TSoftClassPtr<AActor>(FSoftObjectPath(TEXT("/HomelandBuilder/Actors/BP_HBT_ConstructionStage.BP_HBT_ConstructionStage_C"))));
		}
		TemplateParcel->RefreshParcelVisualization();
		TemplateParcel->MarkPackageDirty();
		return TemplateParcel;
	}

	AHB_DemoSignboardActor* SpawnSignboard(
		UWorld* World,
		const FString& InActorName,
		const FVector& InLocation,
		const FRotator& InRotation,
		const FText& InZoneTitle,
		const TArray<FText>& InSteps,
		const TArray<FText>& InResults)
	{
		if (!World) return nullptr;
		const FActorSpawnParameters SpawnParams = MakeNamedSpawnParams(World, InActorName);

		AHB_DemoSignboardActor* Sign = World->SpawnActor<AHB_DemoSignboardActor>(
			AHB_DemoSignboardActor::StaticClass(), InLocation, InRotation, SpawnParams);
		if (!Sign) return nullptr;

		Sign->ZoneTitle = InZoneTitle;
		Sign->ExecutionSteps = InSteps;
		Sign->ExpectedResults = InResults;
		Sign->RefreshVisualDisplay();
		Sign->MarkPackageDirty();
		return Sign;
	}

	void PopulateDemoWorldActors(UWorld* World)
	{
		if (!World) return;

		// 1. WorldSettings -> DefaultGameMode = AHB_DemoGameMode
		if (AWorldSettings* WS = World->GetWorldSettings())
		{
			WS->DefaultGameMode = AHB_DemoGameMode::StaticClass();
			WS->MarkPackageDirty();
		}

		// 2. Foundation: 160m x 120m Ground Plane (Strict Top Z = 0.0f)
		UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		UMaterialInterface* GridMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/MI_HB_Grid_WorldAligned.MI_HB_Grid_WorldAligned"));
		if (!GridMat) GridMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		SpawnStaticMeshActor(World, TEXT("Foundation_Ground"), FVector(0.0f, 0.0f, -50.0f), FVector(160.0f, 120.0f, 1.0f), CubeMesh, GridMat);

		// 3. Lighting Rig & PostProcessVolume
		FActorSpawnParameters EnvParams;
		EnvParams.OverrideLevel = World->PersistentLevel;
		EnvParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		ADirectionalLight* SunLight = World->SpawnActor<ADirectionalLight>(
			ADirectionalLight::StaticClass(), FVector(0.0f, 0.0f, 2500.0f), FRotator(-45.0f, -35.0f, 0.0f), EnvParams);
		if (SunLight && SunLight->GetComponent())
		{
			SunLight->Tags.AddUnique(FName(TEXT("UDSC_KeepEnvironment")));
			SunLight->Tags.AddUnique(FName(TEXT("Cooker.UDS.KeepEnvironment")));
			SunLight->Tags.AddUnique(FName(TEXT("UDSC_Sun")));
			SunLight->GetComponent()->SetMobility(EComponentMobility::Movable);
			SunLight->GetComponent()->SetIntensity(12.0f);
			SunLight->GetComponent()->SetAtmosphereSunLight(true);
			SunLight->GetComponent()->CastShadows = true;
			SunLight->SetActorRotation(FRotator(-45.0f, -35.0f, 0.0f));
			SunLight->MarkPackageDirty();
		}

		ASkyLight* SkyLight = World->SpawnActor<ASkyLight>(
			ASkyLight::StaticClass(), FVector(0.0f, 0.0f, 2600.0f), FRotator::ZeroRotator, EnvParams);
		if (SkyLight && SkyLight->GetLightComponent())
		{
			SkyLight->Tags.AddUnique(FName(TEXT("UDSC_KeepEnvironment")));
			SkyLight->Tags.AddUnique(FName(TEXT("Cooker.UDS.KeepEnvironment")));
			SkyLight->GetLightComponent()->SetMobility(EComponentMobility::Movable);
			SkyLight->GetLightComponent()->SetIntensity(4.0f);
			SkyLight->GetLightComponent()->bLowerHemisphereIsBlack = false;
			SkyLight->GetLightComponent()->LowerHemisphereColor = FLinearColor(0.32f, 0.36f, 0.44f, 1.0f);
			SkyLight->GetLightComponent()->bRealTimeCapture = true;
			SkyLight->MarkPackageDirty();
		}

		ASkyAtmosphere* SkyAtm = World->SpawnActor<ASkyAtmosphere>(
			ASkyAtmosphere::StaticClass(), FVector(0.0f, 0.0f, 2700.0f), FRotator::ZeroRotator, EnvParams);
		if (SkyAtm)
		{
			SkyAtm->Tags.AddUnique(FName(TEXT("UDSC_KeepEnvironment")));
			SkyAtm->Tags.AddUnique(FName(TEXT("Cooker.UDS.KeepEnvironment")));
			SkyAtm->MarkPackageDirty();
		}

		AExponentialHeightFog* Fog = World->SpawnActor<AExponentialHeightFog>(
			AExponentialHeightFog::StaticClass(), FVector(0.0f, 0.0f, 2800.0f), FRotator::ZeroRotator, EnvParams);
		if (Fog)
		{
			Fog->Tags.AddUnique(FName(TEXT("UDSC_KeepEnvironment")));
			Fog->Tags.AddUnique(FName(TEXT("Cooker.UDS.KeepEnvironment")));
			Fog->MarkPackageDirty();
		}

		APostProcessVolume* PPV = World->SpawnActor<APostProcessVolume>(
			APostProcessVolume::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, EnvParams);
		if (PPV)
		{
			PPV->Tags.AddUnique(FName(TEXT("UDSC_KeepEnvironment")));
			PPV->Tags.AddUnique(FName(TEXT("Cooker.UDS.KeepEnvironment")));
			PPV->bEnabled = true;
			PPV->bUnbound = true;
			PPV->Priority = 100.0f;
			PPV->BlendWeight = 1.0f;
			PPV->Settings.bOverride_AutoExposureMethod = true;
			PPV->Settings.AutoExposureMethod = EAutoExposureMethod::AEM_Histogram;
			PPV->Settings.bOverride_AutoExposureMinBrightness = true;
			PPV->Settings.AutoExposureMinBrightness = -2.0f;
			PPV->Settings.bOverride_AutoExposureMaxBrightness = true;
			PPV->Settings.AutoExposureMaxBrightness = 1.0f;
			PPV->Settings.bOverride_AutoExposureBias = true;
			PPV->Settings.AutoExposureBias = 1.5f;
			PPV->MarkPackageDirty();
		}

		// =========================================================================
		// Zone 0: Central Hub & Pickup Lab (X: [-2000, 2000], Y: [-1000, 1000], Z=0)
		// =========================================================================
		{
			// PlayerStart at (0, -250, 100, Yaw=90) — safely above Z=0 ground facing Signboard_Zone0 & Beacon
			const FActorSpawnParameters PSP = MakeNamedSpawnParams(World, TEXT("PlayerStart_Zone0"));
			APlayerStart* PS = World->SpawnActor<APlayerStart>(
				APlayerStart::StaticClass(), FVector(0.0f, -250.0f, 100.0f), FRotator(0.0f, 90.0f, 0.0f), PSP);
			if (PS) PS->MarkPackageDirty();

			// Hidden host parcel Parcel_0A so Gadget_Zone0_Beacon syncs RuntimeState via authoritative parcel replication
			TArray<FVector2D> Boundary0A = {
				FVector2D(-350.0f, -350.0f),
				FVector2D(350.0f, -350.0f),
				FVector2D(350.0f, 350.0f),
				FVector2D(-350.0f, 350.0f)
			};
			AParcelRuntimeActor* Parcel0A = SpawnParcel(World, TEXT("Parcel_0A"), FVector(250.0f, 0.0f, 0.0f),
				FName(TEXT("Parcel_0A")), FName(TEXT("Parcel_0A_Persistent")),
				FText::FromString(TEXT("0A-中央大厅信标宿主地皮")), 0, Boundary0A, true);
			if (Parcel0A)
			{
				Parcel0A->SetParcelVisualFlags(false, false);
				Parcel0A->MarkPackageDirty();
			}

			// Signboard at (0, 250, 0, Yaw=90) — text faces -Y towards PlayerStart_Zone0
			TArray<FText> Z0_Steps = {
				FText::FromString(TEXT("随时随地按下 [Tab] 或 [F1] 键打开全屏总控台 UI（按 [Tab]/[F1]/[Esc] 关闭），切换手持物品、模拟背包已满与容量限制、推进季节/天气、注入坏存档。")),
				FText::FromString(TEXT("使用 WASD 移动角色，准星瞄准右侧能量灯塔 (AHB_DemoStatefulGadgetActor) 或地面拾取物，屏幕中央自动浮现 [F] 交互提示。")),
				FText::FromString(TEXT("对准能量灯塔按 [F]，观察灯塔顶部计数器递增与光照强弱变化（验证 Actor 模式 RuntimeState 字节流权威同步与存档捕获）。")),
				FText::FromString(TEXT("走向拾取测试台，对比不同物品交互提示文案：普通建材提示 [F] 拾取，种子提示 [F] 拾取并装备，空道具 (Quantity=0) 抑制交互。")),
				FText::FromString(TEXT("在总控台开启 [模拟背包已满] 或 [模拟仅剩 2 格容量]，拾取 10 堆叠成捆胡萝卜验证零吞物品与部分拾取 (Partial Pickup) 机制。"))
			};
			TArray<FText> Z0_Results = {
				FText::FromString(TEXT("全屏总控台流畅打开/关闭，鼠标光标与移动锁定无缝切换，所有快捷调试指令生效。")),
				FText::FromString(TEXT("准星悬停在可交互对象 500cm 范围内时，中央准确显示 [F] <交互动作> 提示，离开后自动隐藏。")),
				FText::FromString(TEXT("能量灯塔按 [F] 计数递增，灯光与文字实时同步，CaptureRuntimeStateForSave 捕获对应字节流。")),
				FText::FromString(TEXT("拾取物文案严格符合规格，bIsSeed 正确触发 [拾取并装备] 专属文案，Quantity=0 彻底隐藏提示。")),
				FText::FromString(TEXT("背包已满时拾取被拒且场景物体完好保留；容量受限时精确拾取 2 个，场景残留 8 个，绝对不吞道具。"))
			};
			SpawnSignboard(World, TEXT("Signboard_Zone0"), FVector(0.0f, 250.0f, 0.0f), FRotator(0.0f, 90.0f, 0.0f),
				FText::FromString(TEXT("【展区 0：中央总控大厅与地面拾取测试区】\nZone 0: Central Hub & Pickup Lab")),
				Z0_Steps, Z0_Results);

			// Stateful Beacon Gadget at (250, 0, 0, Yaw=0) hosted inside Parcel_0A
			AHB_DemoStatefulGadgetActor* Gadget = SpawnPlacedActor<AHB_DemoStatefulGadgetActor>(
				World, TEXT("Gadget_Zone0_Beacon"), FVector(250.0f, 0.0f, 0.0f));
			if (Gadget)
			{
				Gadget->SetCounter(0);
				Gadget->SetExplicitParcelId(MakeDeterministicParcelId(TEXT("Parcel_0A")));
				Gadget->MarkPackageDirty();
			}

			// Pickup Lab Table & 4 Pickups
			SpawnStaticMeshActor(World, TEXT("Table_Zone0_PickupLab"), FVector(-500.0f, -400.0f, 40.0f), FVector(1.0f, 5.0f, 0.8f), CubeMesh);
			SpawnPickup(World, TEXT("Pickup_FloorPack"), FVector(-500.0f, -550.0f, 90.0f), FText::FromString(TEXT("木质地板包")), HB_DemoTags::Build::Floor.GetTag(), 5, false);
			SpawnPickup(World, TEXT("Pickup_CarrotSeed"), FVector(-500.0f, -450.0f, 90.0f), FText::FromString(TEXT("优质胡萝卜种子")), HB_DemoTags::Seed::Carrot.GetTag(), 5, true);
			SpawnPickup(World, TEXT("Pickup_PotatoStack"), FVector(-500.0f, -350.0f, 90.0f), FText::FromString(TEXT("成捆胡萝卜")), HB_DemoTags::Crop::Carrot.GetTag(), 10, false);
			SpawnPickup(World, TEXT("Pickup_EmptyBox"), FVector(-500.0f, -250.0f, 90.0f), FText::FromString(TEXT("空箱子(Quantity=0)")), HB_DemoTags::Crop::Carrot.GetTag(), 0, false);
		}

		// =========================================================================
		// Zone 1: Placement Validation & Rules Torture Lab (X: [-6500, -2500], Y: [-6000, -1000], Z=0)
		// =========================================================================
		{
			// Parcel 1A: 6-point L-shaped concave polygon at (-4500, -3500, 0), BudgetLimit = 200
			TArray<FVector2D> Boundary1A = {
				FVector2D(-1500.0f, -1500.0f),
				FVector2D(1500.0f, -1500.0f),
				FVector2D(1500.0f, 0.0f),
				FVector2D(0.0f, 0.0f),
				FVector2D(0.0f, 1500.0f),
				FVector2D(-1500.0f, 1500.0f)
			};
			AParcelRuntimeActor* Parcel1A = SpawnParcel(World, TEXT("Parcel_1A"), FVector(-4500.0f, -3500.0f, 0.0f),
				FName(TEXT("Parcel_1A")), FName(TEXT("Parcel_1A_Persistent")),
				FText::FromString(TEXT("1A-L型边界与规则测试地皮")), 200, Boundary1A, true);

			if (Parcel1A)
			{
				FParcelDefinition Def = Parcel1A->GetParcelDefinition();
				FParcelSocketDefinition Slot;
				Slot.SocketName = FName(TEXT("ParcelFloorSlot"));
				Slot.SocketTag = HB_Tags::Socket::Floor.GetTag();
				Slot.LocalTransform.Location = FVector(-1000.0f, -1000.0f, 0.0f);
				Slot.LocalTransform.Rotation = FRotator::ZeroRotator;
				Slot.LocalTransform.Scale3D = FVector::OneVector;
				Def.Sockets.Add(Slot);
				Parcel1A->SetParcelDefinition(Def);

				FParcelRuntimeState RuntimeState = Parcel1A->GetRuntimeState();
				RuntimeState.BudgetTotal = 200;
				RuntimeState.BudgetRemaining = 200;
				Parcel1A->SetRuntimeState(RuntimeState);
			}

			// BuildStation at (-2840, -5040, 0, Yaw=180) — cleanly outside Parcel_1A SE corner (-3000, -5000)
			const FActorSpawnParameters BSP1 = MakeNamedSpawnParams(World, TEXT("BuildStation_Zone1"));
			AHB_BuildStationActor* Station1 = World->SpawnActor<AHB_BuildStationActor>(
				AHB_BuildStationActor::StaticClass(), FVector(-2840.0f, -5040.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f), BSP1);
			if (Station1)
			{
				Station1->SetTargetParcel(Parcel1A);
				Station1->MarkPackageDirty();
			}

			// Slopes (all cleanly inside Parcel_1A south wing Y=-4500) & High platform (strictly +50cm top surface)
			SpawnStaticMeshActor(World, TEXT("Slope_15Deg"), FVector(-5300.0f, -4500.0f, 25.0f), FVector(3.0f, 3.0f, 0.2f), CubeMesh, nullptr, FRotator(15.0f, 0.0f, 0.0f));
			SpawnStaticMeshActor(World, TEXT("Slope_24Deg"), FVector(-4700.0f, -4500.0f, 35.0f), FVector(3.0f, 3.0f, 0.2f), CubeMesh, nullptr, FRotator(24.0f, 0.0f, 0.0f));
			SpawnStaticMeshActor(World, TEXT("Slope_40Deg"), FVector(-3900.0f, -4500.0f, 55.0f), FVector(3.0f, 3.0f, 0.2f), CubeMesh, nullptr, FRotator(40.0f, 0.0f, 0.0f));
			SpawnStaticMeshActor(World, TEXT("Platform_50cm"), FVector(-5200.0f, -2800.0f, 25.0f), FVector(4.0f, 4.0f, 0.5f), CubeMesh);

			// Signboard Zone 1
			TArray<FText> Z1_Steps = {
				FText::FromString(TEXT("进入建造会话：对准建造台按 [F]，摄像机平滑切入 RTS 俯视视角，测试 WASD 平移、Q/E 90° 步进旋转、鼠标中键/右键自由拖拽旋转、滚轮缩放，以及相机 Pivot 在地皮边界 Padding=500cm 处的 Clamp 限制。")),
				FText::FromString(TEXT("Coarse 阶段 — L 型凹多边形边界测试：选中 DA_Demo_Table，将鼠标移入 L 型地皮的右上角缺口区域 (X > -4500, Y > -3500) 或边缘跨界处。")),
				FText::FromString(TEXT("Coarse 阶段 — 地板绝对标高限制 (HeightOutOfBounds) 测试：选中 DA_Demo_Floor，移到平地 (Z=0) 为绿色可放置；移到北侧 50cm 高台上。")),
				FText::FromString(TEXT("Rules 阶段 — 地形坡度 (UHB_Rule_TerrainSlope) 测试：选中 DA_Demo_SlopePillar（最大允许坡度 25°，最小间距 250cm），移到 15° 缓坡和 24° 临界坡上；再移到 40° 陡坡上。")),
				FText::FromString(TEXT("Rules 阶段 — 最小同地皮间距 (SpacingTooClose) 测试：在刚放下的 DA_Demo_SlopePillar 旁边 250cm 范围内再试放一根。")),
				FText::FromString(TEXT("Fine 阶段 — 物理防穿插与支撑面自动豁免测试：将 DA_Demo_Table 放在平地上；再将第二张桌子重叠放在第一张桌子上。")),
				FText::FromString(TEXT("地皮预算 (BudgetExceeded)、所有权 (OwnershipDenied) 与封场 (bEditable=false) 测试：地皮默认容量 200 点（可自由摆放 20 个构件）；按 [Tab] 在总控台点击 [预算: 仅剩2点(拦截测试)]，或将地皮设为 bEditable = false、切换 OwnerId = OtherPlayer 后尝试放置/拆除。"))
			};
			TArray<FText> Z1_Results = {
				FText::FromString(TEXT("RTS 俯视摄像机平滑切入，支持完整平移旋转缩放与边界 Clamp 限制。")),
				FText::FromString(TEXT("即使在包围盒 AABB 矩形内，但在 L 型多边形缺口外，Ghost 预览框变红，底部提示：无法建造：超出地皮范围 (OutOfBounds)。")),
				FText::FromString(TEXT("平地 Z=0 绿色合法；高台上 Ghost 变红，拒绝放置（地板偏离地皮基准面超过 ±15cm 触发 HeightOutOfBounds）。")),
				FText::FromString(TEXT("15° 与 24° 坡绿色合法并以 HISM 渲染；40° 陡坡红色拒绝，提示：地面坡度 40° 超过最大允许坡度 25° (SlopeExceeded)。")),
				FText::FromString(TEXT("Ghost 变红，提示：与相邻物体间距 XX 厘米小于最小要求 250 厘米 (SpacingTooClose)。")),
				FText::FromString(TEXT("平地地面支撑体自动豁免；重叠放置触发红色拒绝 (CollisionBlocked)。")),
				FText::FromString(TEXT("预算不足时拒绝放置并提示地皮建造容量不足 (BudgetExceeded)，[Tab] 恢复为 100/200/0(无上限) 后立即可继续建造；封场或非所有者放置/拆除被服务端权威拒绝并触发客户端预测自动回滚。"))
			};
			SpawnSignboard(World, TEXT("Signboard_Zone1"), FVector(-2520.0f, -4750.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f),
				FText::FromString(TEXT("【展区 1：Coarse / Medium / Rules / Fine 四层校验极限测试】")),
				Z1_Steps, Z1_Results);
		}

		// =========================================================================
		// Zone 2: Snap Graph, Cascade, Cutaway & RenderMode Lab (X: [-6500, -2500], Y: [1000, 6000], Z=0)
		// =========================================================================
		{
			// Parcel 2A at (-4500, 3500, 0), BudgetLimit = 1000
			TArray<FVector2D> Boundary2A = {
				FVector2D(-1800.0f, -1800.0f),
				FVector2D(1800.0f, -1800.0f),
				FVector2D(1800.0f, 1800.0f),
				FVector2D(-1800.0f, 1800.0f)
			};
			AParcelRuntimeActor* Parcel2A = SpawnParcel(World, TEXT("Parcel_2A"), FVector(-4500.0f, 3500.0f, 0.0f),
				FName(TEXT("Parcel_2A")), FName(TEXT("Parcel_2A_Persistent")),
				FText::FromString(TEXT("2A-吸附级联剖切实验地皮")), 1000, Boundary2A, true);

			// BuildStation at (-3000, 2000, 0, Yaw=135)
			const FActorSpawnParameters BSP2 = MakeNamedSpawnParams(World, TEXT("BuildStation_Zone2"));
			AHB_BuildStationActor* Station2 = World->SpawnActor<AHB_BuildStationActor>(
				AHB_BuildStationActor::StaticClass(), FVector(-3000.0f, 2000.0f, 0.0f), FRotator(0.0f, 135.0f, 0.0f), BSP2);
			if (Station2)
			{
				Station2->SetTargetParcel(Parcel2A);
				Station2->MarkPackageDirty();
			}

			// Pre-placed house structure
			SpawnPlacedActor<AHB_PlacedFloor>(World, TEXT("House_Floor"), FVector(-4500.0f, 3500.0f, 0.0f));
			SpawnPlacedActor<AHB_PlacedWall>(World, TEXT("House_Wall_North"), FVector(-4500.0f, 3690.0f, 20.0f), FRotator(0.0f, 0.0f, 0.0f));
			SpawnPlacedActor<AHB_PlacedWall>(World, TEXT("House_Wall_West"), FVector(-4690.0f, 3500.0f, 20.0f), FRotator(0.0f, 90.0f, 0.0f));
			SpawnPlacedActor<AHB_PlacedWall>(World, TEXT("House_Wall_South"), FVector(-4500.0f, 3310.0f, 20.0f), FRotator(0.0f, 180.0f, 0.0f));
			SpawnPlacedActor<AHB_PlacedCeiling>(World, TEXT("House_Ceiling"), FVector(-4500.0f, 3500.0f, 320.0f));
			SpawnPlacedActor<AHB_PlacedCeilingDecor>(World, TEXT("House_CeilingDecor"), FVector(-4500.0f, 3500.0f, 310.0f), FRotator(180.0f, 0.0f, 0.0f));
			SpawnPlacedActor<AHB_PlacedWallDecor>(World, TEXT("House_WallDecor_West"), FVector(-4675.0f, 3500.0f, 170.0f), FRotator(0.0f, 0.0f, 0.0f));
			SpawnPlacedActor<AHB_PlacedWallDecor>(World, TEXT("House_WallDecor_North"), FVector(-4500.0f, 3675.0f, 170.0f), FRotator(0.0f, -90.0f, 0.0f));

			// Furniture: Table + 3 Decors
			SpawnPlacedActor<AHB_PlacedTable>(World, TEXT("House_Table"), FVector(-4500.0f, 3500.0f, 20.0f));
			SpawnPlacedActor<AHB_PlacedTableDecor>(World, TEXT("House_TableDecor_Center"), FVector(-4500.0f, 3500.0f, 69.0f));
			SpawnPlacedActor<AHB_PlacedTableDecor>(World, TEXT("House_TableDecor_Left"), FVector(-4530.0f, 3500.0f, 69.0f));
			SpawnPlacedActor<AHB_PlacedTableDecor>(World, TEXT("House_TableDecor_Right"), FVector(-4470.0f, 3500.0f, 69.0f));

			// Pedestal Actor with 4 constructor-built UHB_SnapSocketMarkerComponents (Priority 30/20/10/0 & bConstrainYaw)
			SpawnPlacedActor<AHB_DemoPedestalTableActor>(World, TEXT("Pedestal_Zone2"), FVector(-4000.0f, 3500.0f, 0.0f));

			// Signboard Zone 2
			TArray<FText> Z2_Steps = {
				FText::FromString(TEXT("四层垂直吸附链搭建 (Floor -> Wall -> Ceiling -> CeilingDecor)：在空地上放 DA_Demo_Floor -> 选 DA_Demo_Wall 靠近地板边缘自动吸附四向墙槽 -> 选 DA_Demo_Ceiling 靠近墙顶（注意：选中天花板资产时，已有天花板不会剖切隐藏）吸附到 Z=300 -> 选 DA_Demo_CeilingDecor 吸附到天花板底面中心！")),
				FText::FromString(TEXT("独占插槽 (SingleExclusive) vs 共享插槽 (SharedMultiple) 测试：尝试在同一面墙顶放第 2 块天花板，或在桌子同一个中心槽放第 2 个花盆；再尝试在同一面墙上挂多个 DA_Demo_WallDecor。")),
				FText::FromString(TEXT("插槽旋转自由度 (bConstrainYaw) 防叠加旋转测试：选中吸附物吸附到 bConstrainYaw = false 的槽位上，按 [R] 键旋转 90°/135°。")),
				FText::FromString(TEXT("拾起式级联移动 (Pickup & Move + 零 RPC 取消) 测试：在建造会话中按右键清空手中选中的资产，进入 选择/编辑模式 (Mode: Select)。鼠标悬停在桌子上（显示蓝色描边），左键点击拾起桌子 -> 桌子与桌上的 3 个花盆同时变身为半透明 Ghost 随鼠标移动！按 [右键] 取消；再次左键拾起桌子，平移到新位置左键放下。")),
				FText::FromString(TEXT("级联拆除 (Demolish) 与多层级联撤销/重做 (Undo / Redo) 测试：按 [X] 进入拆除模式（显示红色描边），点击承载了 墙 -> 天花板 -> 吊灯 的底层墙体（或点击放了 3 个花盆的桌子）；按 [Z] 撤销；按 [Y] 重做。")),
				FText::FromString(TEXT("室内半墙与天花板自动剖切 (Cutaway) 及 [H] 键切换测试：在未选中墙/天花板资产时旋转相机 (Q/E)；按下 [H] 键。")),
				FText::FromString(TEXT("变体切换 ([V] 键) 与 Actor RuntimeState 同步测试：选中 DA_Demo_Wall 按 [V] 键循环切换蓝/红/木纹变体后放置；放置 DA_Demo_StatefulBeacon，退出建造模式后走近按 [F] 交互。"))
			};
			TArray<FText> Z2_Results = {
				FText::FromString(TEXT("四层吸附精准贴合，法线与相对高度自动正确解析。")),
				FText::FromString(TEXT("同一墙顶放第 2 块天花板或桌子同槽放第 2 花盆拒绝（独占已满）；同一墙面挂多个 DA_Demo_WallDecor 允许（墙面为 SharedMultiple）。")),
				FText::FromString(TEXT("构件世界 Yaw 精确等于请求角度（不会与插槽自身 Yaw 错误累加）。")),
				FText::FromString(TEXT("拾起桌子时，桌子与 3 个花盆同时变身为半透明 Ghost 随动；右键取消时瞬间还原回原位（0 网络请求）；新位置放下时原子级联移动，且各自 ObjectId 保持恒定。")),
				FText::FromString(TEXT("父构件与所有子孙构件一次性级联拆除；按 [Z] 撤销时，服务端通过 FSnapRegistrationGuard 递进预注册父构件插槽，父构件与所有子孙构件在单次请求中完美恢复原位；按 [Y] 重做再次拆除。")),
				FText::FromString(TEXT("挡在相机前方的墙壁与天花板自动隐藏并忽略射线，鼠标可直接穿透点选室内的桌子和花盆；按下 [H] 键强制关闭剖切，天花板与前景外墙立即完整显现。")),
				FText::FromString(TEXT("按 [V] 键实时预览并保存变体材质；走近灯塔按 [F] 交互，灯塔计数递增并同步修改 RuntimeState 字节流。"))
			};
			SpawnSignboard(World, TEXT("Signboard_Zone2"), FVector(-2800.0f, 2200.0f, 0.0f), FRotator(0.0f, 180.0f, 0.0f),
				FText::FromString(TEXT("【展区 2：吸附图谱、无限层级联移动/拆除/撤销、半墙剖切与 RuntimeState 测试】")),
				Z2_Steps, Z2_Results);
		}

		// =========================================================================
		// Zone 3: Farming Core, Fertilizers & Planter Box Lab (X: [-2000, 2000], Y: [-6000, -1000], Z=0)
		// =========================================================================
		{
			// Parcel 3A at (0, -3500, 0), BudgetLimit = 500
			TArray<FVector2D> Boundary3A = {
				FVector2D(-1800.0f, -1800.0f),
				FVector2D(1800.0f, -1800.0f),
				FVector2D(1800.0f, 1800.0f),
				FVector2D(-1800.0f, 1800.0f)
			};
			SpawnParcel(World, TEXT("Parcel_3A"), FVector(0.0f, -3500.0f, 0.0f),
				FName(TEXT("Parcel_3A")), FName(TEXT("Parcel_3A_Persistent")),
				FText::FromString(TEXT("3A-农耕基础与花盆实验地皮")), 500, Boundary3A, true);

			// Row 1: 4 standard outdoor soils
			SpawnPlacedActor<AHBF_SoilActor>(World, TEXT("Soil_Zone3_1"), FVector(-600.0f, -3000.0f, 0.0f));
			SpawnPlacedActor<AHBF_SoilActor>(World, TEXT("Soil_Zone3_2"), FVector(-450.0f, -3000.0f, 0.0f));
			SpawnPlacedActor<AHBF_SoilActor>(World, TEXT("Soil_Zone3_3"), FVector(-300.0f, -3000.0f, 0.0f));
			SpawnPlacedActor<AHBF_SoilActor>(World, TEXT("Soil_Zone3_4"), FVector(-150.0f, -3000.0f, 0.0f));

			// Row 2: 2 multi-socket 4-slot planter box actors (strictly 4 SingleExclusive Surface.Soil sockets)
			SpawnPlacedActor<AHB_DemoPlanterBoxActor>(World, TEXT("Planter_Zone3_1"), FVector(200.0f, -3000.0f, 0.0f));
			SpawnPlacedActor<AHB_DemoPlanterBoxActor>(World, TEXT("Planter_Zone3_2"), FVector(500.0f, -3000.0f, 0.0f));

			// Row 3: Golden watering can soil (WateringCanTag = GoldenWateringCan)
			SpawnPlacedActor<AHB_DemoGoldenSoilActor>(World, TEXT("Soil_Zone3_GoldenCan"), FVector(800.0f, -3000.0f, 0.0f));

			// Showroom standalone soil (strictly outside Parcel_3A [-1800, 1800], bNetLoadOnClient = true)
			SpawnPlacedActor<AHBF_SoilActor>(World, TEXT("Soil_Zone3_Showroom"), FVector(1950.0f, -3000.0f, 0.0f), FRotator::ZeroRotator, true);

			// Signboard Zone 3 (Yaw=-90 faces +Y towards Zone 0 approach; shifted outside Parcel_3A north edge Y=-1700)
			TArray<FText> Z3_Steps = {
				FText::FromString(TEXT("统一五级交互顺位 (ClearDead > Harvest > Plant > Fertilize > Water)、播种虚影预览与作物详情观察卡片：按 [Tab] 切换手持 [基础胡萝卜种子]，准星悬停在第 1 排空耕地上；种下胡萝卜后继续悬停已种植的作物。")),
				FText::FromString(TEXT("肥料施加与“防重复施肥吞道具”测试：切换手持 [速效肥 / 品质肥 / 保水肥]，对准刚种下的耕地按 [F] -> 提示 [F] 施肥，消耗 1 个肥料；关键测试：施肥后立刻再次对准同一块地。")),
				FText::FromString(TEXT("浇水、速效肥双倍成长与保水肥跨日留湿测试：切换手持 [普通水壶] 对准耕地按 [F] 浇水（土壤变为深色湿润泥土 VariantBits=1）；按 [Tab] 点击 [推进 +1 天 (春季)]。")),
				FText::FromString(TEXT("增产肥 (YieldMultiplier)、幸运肥 (BonusDropChance)、品质肥与背包满防吞测试：在总控台开启 “模拟背包已满”，对准成熟胡萝卜按 [F] 收获；关闭“模拟背包已满”，再次按 [F]。")),
				FText::FromString(TEXT("连续缺水枯死 (MaxDaysWithoutWater = 2) 与拔除顺位测试：种下一颗胡萝卜，不浇水，在总控台连续点击 2 次 [推进 +1 天]。")),
				FText::FromString(TEXT("再生作物 (DA_Plant_Blueberry) 单一再生时钟与 MaxHarvestCount = 2 测试：种下蓝莓，浇水推进 3 天至成熟 -> 按 [F] 第 1 次收获（回退到阶段 2） -> 浇水推进 1 天即再次成熟 -> 按 [F] 第 2 次收获。")),
				FText::FromString(TEXT("四槽位种植箱 (Multi-Socket Planter) 测试：手持种子对准第 2 排的四槽种植箱连续按 4 次 [F] -> 依次占满 4 个槽位；第 5 次时再次对准。")),
				FText::FromString(TEXT("水壶 Tag 专属覆盖测试：手持 [普通水壶] 对准第 3 排金水壶专属耕地；切换 [特制金水壶] 对准。"))
			};
			TArray<FText> Z3_Results = {
				FText::FromString(TEXT("准星悬停空耕地时自动浮现绿色 Seed Ghost 虚影与 [F] 种植提示，按 [F] 消耗 1 颗种子生成阶段 0 植株；悬停已种下作物时屏幕同步浮现作物 HUD 观察卡片（生长阶段/需水/肥料/剩余寿命），按 [F] 触发对应交互。")),
				FText::FromString(TEXT("首次提示 [F] 施肥并成功消耗；立刻再次对准时，由于同种肥料剩余天数 3 >= 3，系统自动拦截重复施肥，防止误触吞道具！")),
				FText::FromString(TEXT("浇水土壤切换为深色湿润泥土材质；速效肥 1 天直接成熟，保水肥跨日自动保留湿润状态，未施保水肥土壤跨日自动变干。")),
				FText::FromString(TEXT("背包已满时收获被拒绝，胡萝卜完好保留在土里；背包有空位时收获成功，植株消失并掉落相应产物。")),
				FText::FromString(TEXT("胡萝卜变为低矮枯萎外观 (bIsDead = true)；无论手持水壶、肥料或种子，交互提示强制覆盖为最高顺位 [F] 拔除枯萎作物；按 [F] 拔除后槽位释放。")),
				FText::FromString(TEXT("第 1 次收获回退到阶段 2；再过 1 天再次成熟；第 2 次收获达到最大次数 2，此后不再结果。")),
				FText::FromString(TEXT("连续按 4 次 [F] 依次占满 4 个槽位；第 5 次时不再提示种植，自动顺延到 [F] 浇水（一次浇水整箱 4 株共享湿润状态）。")),
				FText::FromString(TEXT("普通水壶无法对金水壶耕地浇水；特制金水壶正确显示 [F] 浇水并成功浇水。"))
			};
			SpawnSignboard(World, TEXT("Signboard_Zone3"), FVector(-1200.0f, -1240.0f, 0.0f), FRotator(0.0f, -90.0f, 0.0f),
				FText::FromString(TEXT("【展区 3：农耕五级交互顺位、肥料加成、缺水枯死与多槽位种植箱测试】")),
				Z3_Steps, Z3_Results);
		}

		// =========================================================================
		// Zone 4: Seasons, Greenhouse, FruitTree, Spreading & Wild Lab (X: [-2000, 2000], Y: [1000, 6000], Z=0)
		// =========================================================================
		{
			// Parcel 4A at (0, 3500, 0), BudgetLimit = 0 (unlimited)
			TArray<FVector2D> Boundary4A = {
				FVector2D(-1800.0f, -1800.0f),
				FVector2D(1800.0f, -1800.0f),
				FVector2D(1800.0f, 1800.0f),
				FVector2D(-1800.0f, 1800.0f)
			};
			SpawnParcel(World, TEXT("Parcel_4A"), FVector(0.0f, 3500.0f, 0.0f),
				FName(TEXT("Parcel_4A")), FName(TEXT("Parcel_4A_Persistent")),
				FText::FromString(TEXT("4A-高阶农业综合实验地皮")), 0, Boundary4A, true);

			// Sub-zone A: Greenhouse (4 Soils with constructor bIsOutdoor = false) + Non-blocking Greenhouse Frame
			SpawnPlacedActor<AHB_DemoGreenhouseSoilActor>(World, TEXT("Soil_Zone4_GH1"), FVector(-1100.0f, 2400.0f, 0.0f));
			SpawnPlacedActor<AHB_DemoGreenhouseSoilActor>(World, TEXT("Soil_Zone4_GH2"), FVector(-900.0f, 2400.0f, 0.0f));
			SpawnPlacedActor<AHB_DemoGreenhouseSoilActor>(World, TEXT("Soil_Zone4_GH3"), FVector(-1100.0f, 2600.0f, 0.0f));
			SpawnPlacedActor<AHB_DemoGreenhouseSoilActor>(World, TEXT("Soil_Zone4_GH4"), FVector(-900.0f, 2600.0f, 0.0f));

			{
				UMaterialInterface* CanopyMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/M_LegalPreview.M_LegalPreview"));
				struct FGreenhousePartSpec
				{
					const TCHAR* Name;
					FVector Location;
					FVector Scale;
					bool bIsCanopy;
				};
				static const FGreenhousePartSpec GreenhouseParts[] = {
					{ TEXT("Greenhouse_Pillar_SW"), FVector(-1250.0f, 2250.0f, 140.0f), FVector(0.15f, 0.15f, 2.8f), false },
					{ TEXT("Greenhouse_Pillar_SE"), FVector(-750.0f,  2250.0f, 140.0f), FVector(0.15f, 0.15f, 2.8f), false },
					{ TEXT("Greenhouse_Pillar_NW"), FVector(-1250.0f, 2750.0f, 140.0f), FVector(0.15f, 0.15f, 2.8f), false },
					{ TEXT("Greenhouse_Pillar_NE"), FVector(-750.0f,  2750.0f, 140.0f), FVector(0.15f, 0.15f, 2.8f), false },
					{ TEXT("Greenhouse_Beam_South"), FVector(-1000.0f, 2250.0f, 285.0f), FVector(5.15f, 0.12f, 0.15f), false },
					{ TEXT("Greenhouse_Beam_North"), FVector(-1000.0f, 2750.0f, 285.0f), FVector(5.15f, 0.12f, 0.15f), false },
					{ TEXT("Greenhouse_Beam_West"),  FVector(-1250.0f, 2500.0f, 285.0f), FVector(0.12f, 5.15f, 0.15f), false },
					{ TEXT("Greenhouse_Beam_East"),  FVector(-750.0f,  2500.0f, 285.0f), FVector(0.12f, 5.15f, 0.15f), false },
					{ TEXT("Greenhouse_Canopy"),     FVector(-1000.0f, 2500.0f, 295.0f), FVector(5.0f,  5.0f,  0.05f), true }
				};
				for (const FGreenhousePartSpec& Spec : GreenhouseParts)
				{
					AStaticMeshActor* Part = SpawnStaticMeshActor(
						World, Spec.Name, Spec.Location, Spec.Scale, CubeMesh, Spec.bIsCanopy ? CanopyMat : nullptr);
					if (UStaticMeshComponent* SMC = Part ? Part->GetStaticMeshComponent() : nullptr)
					{
						SMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
						SMC->SetCollisionProfileName(TEXT("NoCollision"));
						SMC->SetCastShadow(false);
					}
				}
			}

			// Sub-zone B: Outdoor Fruit Tree & Seasonal Lab (4 Soils with bIsOutdoor = true)
			SpawnPlacedActor<AHBF_SoilActor>(World, TEXT("Soil_Zone4_Fruit1"), FVector(-425.0f, 2500.0f, 0.0f));
			SpawnPlacedActor<AHBF_SoilActor>(World, TEXT("Soil_Zone4_Fruit2"), FVector(-275.0f, 2500.0f, 0.0f));
			SpawnPlacedActor<AHBF_SoilActor>(World, TEXT("Soil_Zone4_Fruit3"), FVector(-125.0f, 2500.0f, 0.0f));
			SpawnPlacedActor<AHBF_SoilActor>(World, TEXT("Soil_Zone4_Fruit4"), FVector(25.0f, 2500.0f, 0.0f));

			// Sub-zone C: 3x3 Spreading Grid (9 Soils, 100cm spacing, centered at (600, 2500, 0))
			for (int32 XIdx = -1; XIdx <= 1; ++XIdx)
			{
				for (int32 YIdx = -1; YIdx <= 1; ++YIdx)
				{
					const FVector GridLoc(600.0f + XIdx * 100.0f, 2500.0f + YIdx * 100.0f, 0.0f);
					const FString GridName = FString::Printf(TEXT("Soil_Zone4_Grid_%d_%d"), XIdx + 1, YIdx + 1);
					SpawnPlacedActor<AHBF_SoilActor>(World, GridName, GridLoc);
				}
			}

			// Sub-zone D: Wild Mushroom Spawn (5 Idle Soils marked with WildSpawn tag)
			for (int32 WildIdx = 1; WildIdx <= 5; ++WildIdx)
			{
				const FVector WildLoc(1200.0f, 2050.0f + WildIdx * 150.0f, 0.0f);
				if (AHBF_SoilActor* WildSoil = SpawnPlacedActor<AHBF_SoilActor>(World, FString::Printf(TEXT("Soil_Zone4_Wild%d"), WildIdx), WildLoc))
				{
					WildSoil->Tags.AddUnique(FName(TEXT("WildSpawn")));
				}
			}

			// AdvanceDay Console at (0, 1500, 0)
			const FActorSpawnParameters ConsParams = MakeNamedSpawnParams(World, TEXT("AdvanceDayConsole_Zone4"));
			AHBF_AdvanceDayConsole* Console = World->SpawnActor<AHBF_AdvanceDayConsole>(
				AHBF_AdvanceDayConsole::StaticClass(), FVector(0.0f, 1500.0f, 0.0f), FRotator::ZeroRotator, ConsParams);
			if (Console) Console->MarkPackageDirty();

			// Signboard Zone 4 (shifted south to Y=1240 so trigger stays strictly outside Parcel_4A Y>=1700)
			TArray<FText> Z4_Steps = {
				FText::FromString(TEXT("室内温室 (bIsOutdoor = false) vs 室外过季与降雨对比测试：在【子区 A 温室】和【子区 B 室外】各种下一颗胡萝卜（冬季过季必死 Die）和一颗蓝莓（仅夏季长，过季停长 StopGrowing）。降雨测试：按 [Tab] 点击 [🌧️ 触发全图降雨]；换季测试：给温室内手动浇水后，在总控台选择 [❄️ 冬 (Winter)] 并点击 [推进 +1 天]。")),
				FText::FromString(TEXT("果树 (DA_Plant_AppleTree) 免浇水、产果季节与天数溢出测试：在子区 B 种下 [苹果树苗]（2天成熟，每2天产果，仅秋季结果），施上 [速效肥 (+1 Day/Day)]。选择 [🍂 秋 (Autumn)]，不浇水，点击 [推进 +2 天]；收获苹果后，将季节切为 [🌸 春] 推进 5 天；再切回 [🍂 秋] 推进 2 天。")),
				FText::FromString(TEXT("蔓延作物 (DA_Plant_PumpkinStem) 九宫格产果与上限测试：在【子区 C 九宫格】正中心耕地种下 [南瓜蔓延藤种子]，周围 8 块地保持空置。重要：每次推进天数前均需确保中心耕地已浇水（或先施 [保水肥] 跨日留湿），共经历 2 个湿润日成熟 -> 第 3 个湿润日向周围蔓延出第 1 个大南瓜；继续保持湿润推进 1 天蔓延第 2 个；摘走其中一个再在湿润日推进 1 天。")),
				FText::FromString(TEXT("野生作物 (WildSpawnRules) 自然生成与防刷预算/防刷种子测试：在春/秋季每次推进天数时观察【子区 D】（野生蘑菇仅刷新在子区 D 专用空地上）；先按 [B] 进入建造模式再按 [X] 切换拆除模式，拆除野生蘑菇或蔓延出的大南瓜。")),
				FText::FromString(TEXT("物理控制台 AHBF_AdvanceDayConsole 距离防作弊测试：走到控制台 5 米内按 [F]；站在 6 米外通过总控台模拟调用 Server_RequestAdvanceDay。"))
			};
			TArray<FText> Z4_Results = {
				FText::FromString(TEXT("降雨时室外耕地全部自动变湿，而温室内的耕地保持干燥；冬日推进后室外的胡萝卜当场过季枯死、室外蓝莓停长，而温室内的胡萝卜和蓝莓无视寒冬正常生长。")),
				FText::FromString(TEXT("果树免浇水正常生长；2天×每日2点生长=4点有效天数，前2点成熟，多余2点自动溢出累加进 DaysSinceLastHarvest 当场挂果可收获；春季产果计时停滞，切回秋季2天后再次挂果。")),
				FText::FromString(TEXT("在连续浇水/保水肥保障的 2 个湿润日后藤蔓成熟，第 3 个湿润日在周围 8 块空耕地中随机 1 块长出成熟独立大南瓜 (DA_Plant_PumpkinFruit)；再过 1 个湿润日长出第 2 个大南瓜（达到 MaxSimultaneousFruits = 2 上限）；摘走后下一个湿润日立刻补齐。")),
				FText::FromString(TEXT("仅子区 D 空地上自然长出成熟野生蘑菇（最多同时存活 MaxAlive = 3 株，不会误占展区 3 花盆或子区 C 九宫格）；[B] -> [X] 拆除野生作物/蔓延果实带有 bSystemSpawned=true，绝不退还任何种子，也不会错误增加地皮预算。")),
				FText::FromString(TEXT("近距离交互正常推进 1 天；远距离调用被服务端触发 >500cm 防作弊拦截拒绝。"))
			};
			SpawnSignboard(World, TEXT("Signboard_Zone4"), FVector(-200.0f, 1240.0f, 0.0f), FRotator(0.0f, 90.0f, 0.0f),
				FText::FromString(TEXT("【展区 4：季节生死、室内温室、果树跨日溢出、藤蔓蔓延与野生生成测试】")),
				Z4_Steps, Z4_Results);
		}

		// =========================================================================
		// Zone 5: HBT Template Construction System Lab (X: [2500, 6500], Y: [-6000, -1000], Z=0)
		// =========================================================================
		{
			// 5A: Shop Parcel at (3500, -4500, 0), Extent (600, 600, 300)
			FGameplayTagContainer ShopTags;
			ShopTags.AddTag(HBT_Tags::TemplateType::Shop.GetTag());
			TArray<FVector2D> Boundary5A = {
				FVector2D(-600.0f, -600.0f),
				FVector2D(600.0f, -600.0f),
				FVector2D(600.0f, 600.0f),
				FVector2D(-600.0f, 600.0f)
			};
			SpawnTemplateParcel(World, TEXT("Parcel_5A"), FVector(3500.0f, -4500.0f, 0.0f),
				FName(TEXT("Parcel_5A")), FName(TEXT("Parcel_5A_Persistent")),
				FText::FromString(TEXT("5A-商业摊位地皮(仅限Shop)")), ShopTags, FVector(600.0f, 600.0f, 300.0f), Boundary5A, true);

			// 5B: Warehouse Parcel at (5000, -4500, 0), Extent (800, 800, 300), Tag Empty
			FGameplayTagContainer AllTags;
			TArray<FVector2D> Boundary5B = {
				FVector2D(-800.0f, -800.0f),
				FVector2D(800.0f, -800.0f),
				FVector2D(800.0f, 800.0f),
				FVector2D(-800.0f, 800.0f)
			};
			SpawnTemplateParcel(World, TEXT("Parcel_5B"), FVector(5000.0f, -4500.0f, 0.0f),
				FName(TEXT("Parcel_5B")), FName(TEXT("Parcel_5B_Persistent")),
				FText::FromString(TEXT("5B-石质仓库工地(3天工期)")), AllTags, FVector(800.0f, 800.0f, 300.0f), Boundary5B, true);

			// 5C: Repair Parcel at (4200, -2200, 0), Extent (600, 600, 300)
			FGameplayTagContainer HouseTags;
			HouseTags.AddTag(HBT_Tags::TemplateType::House.GetTag());
			TArray<FVector2D> Boundary5C = {
				FVector2D(-600.0f, -600.0f),
				FVector2D(600.0f, -600.0f),
				FVector2D(600.0f, 600.0f),
				FVector2D(-600.0f, 600.0f)
			};
			SpawnTemplateParcel(World, TEXT("Parcel_5C"), FVector(4200.0f, -2200.0f, 0.0f),
				FName(TEXT("Parcel_5C")), FName(TEXT("Parcel_5C_Persistent")),
				FText::FromString(TEXT("5C-损坏模板修复测试地皮")), HouseTags, FVector(600.0f, 600.0f, 300.0f), Boundary5C, true);

			// Signboard Zone 5
			TArray<FText> Z5_Steps = {
				FText::FromString(TEXT("空气墙阻挡 (AirWall Blocker) 与候选过滤 (GetCandidatesForParcel) 测试：尝试走进未完工的 5A / 5B 紫色线框区域；对准 5A 地皮按 [F] 打开模板面板，点击下单 DA_HBT_InstantKiosk（100金币 + 2木材）。")),
				FText::FromString(TEXT("多日施工 (Building) 与 HBF 跨日事件自动联动测试：对准 5B 地皮按 [F]，选择 DA_HBT_StoneWarehouse（500金币 + 4木材，工期3天）点击下单；按 [Tab] 在总控台点击 1 次 [推进 +1 天]。")),
				FText::FromString(TEXT("取消订单半额退款 (RefundRatio = 0.5) 与背包满事务保护测试：按 [Tab] 勾选“模拟背包已满”，打开 5B 面板点击 [取消订单]；取消勾选“模拟背包已满”，再次点击 [取消订单]；重新下单并连续推进 3 天。")),
				FText::FromString(TEXT("竣工异常自愈 (RepairNeeded -> TryRepairOrder) 测试：对准 5C 地皮下单 DA_HBT_BrokenVilla（工期1天，故意未配完成态模型）并推进 1 天；打开 5C 面板点击 [修复订单]。"))
			};
			TArray<FText> Z5_Results = {
				FText::FromString(TEXT("未完工时角色被 ParcelBoxComponent 空气墙阻挡无法进入；5A 面板仅显示商店模板（仓库与住宅被 Tag 过滤）；下单后因 DaysToBuild=0 当场竣工，空气墙解除，角色可自由进入。")),
				FText::FromString(TEXT("面板切换到施工中 (0/3)，地面生成脚手架且空气墙继续阻挡；推进1天后 UHBT_TemplateSubsystem 自动响应跨日广播，进度推进至 1/3（剩余2天）。")),
				FText::FromString(TEXT("背包满时取消被事务拒绝，订单维持 Building 且金币不退；正常取消后订单清空，脚手架消失，精确退还 250 金币 + 2 木材；重新下单推进3天后脚手架销毁，安全生成竣工实体，空气墙关闭。")),
				FText::FromString(TEXT("系统检测完成态资产缺失，自动转入 [需修复 (RepairNeeded)] 状态并保留脚手架；面板显示专属 [修复订单] 按钮，点击后恢复为 Completed 且不二次扣费。"))
			};
			SpawnSignboard(World, TEXT("Signboard_Zone5"), FVector(2700.0f, -3500.0f, 0.0f), FRotator(0.0f, 0.0f, 0.0f),
				FText::FromString(TEXT("【展区 5：HBT 模板建造、空气墙阻挡、跨日联动竣工、退款防吞与异常修复测试】")),
				Z5_Steps, Z5_Results);
		}

		// =========================================================================
		// Zone 6: Save/Load, Disaster Recovery & Network Stress Lab (X: [2500, 6500], Y: [1000, 6000], Z=0)
		// =========================================================================
		{
			// Parcel 6A at (4500, 3500, 0), BudgetLimit = 5000
			TArray<FVector2D> Boundary6A = {
				FVector2D(-1800.0f, -1800.0f),
				FVector2D(1800.0f, -1800.0f),
				FVector2D(1800.0f, 1800.0f),
				FVector2D(-1800.0f, 1800.0f)
			};
			SpawnParcel(World, TEXT("Parcel_6A"), FVector(4500.0f, 3500.0f, 0.0f),
				FName(TEXT("Parcel_6A")), FName(TEXT("Parcel_6A_Persistent")),
				FText::FromString(TEXT("6A-全系统存档灾备与并发压测地皮")), 5000, Boundary6A, true);

			// Pre-placed Fixture 1: Wet fertilized soil with Stage 1 plant
			AHBF_SoilActor* Soil6A = SpawnPlacedActor<AHBF_SoilActor>(World, TEXT("Soil_Zone6_Fixture"), FVector(4000.0f, 3000.0f, 0.0f));
			if (Soil6A)
			{
				Soil6A->SetIsWatered(true);
				Soil6A->SetIsOutdoor(true);
			}
			AHBF_PlantActor* Plant6A = SpawnPlacedActor<AHBF_PlantActor>(World, TEXT("Plant_Zone6_Blueberry"), FVector(4000.0f, 3000.0f, 20.0f));
			if (Plant6A)
			{
				Plant6A->OnVariantChanged_Implementation(HBF_CropVariantFlags::Pack(1, false, false));
			}

			// Pre-placed Fixture 2: Cascade table + decor
			SpawnPlacedActor<AHB_PlacedTable>(World, TEXT("Table_Zone6_Fixture"), FVector(4400.0f, 3500.0f, 0.0f));
			SpawnPlacedActor<AHB_PlacedTableDecor>(World, TEXT("Decor_Zone6_Fixture"), FVector(4400.0f, 3500.0f, 49.0f));

			// Pre-placed Fixture 3: Stateful Beacon Gadget with Counter = 5
			AHB_DemoStatefulGadgetActor* Gadget6 = SpawnPlacedActor<AHB_DemoStatefulGadgetActor>(
				World, TEXT("Gadget_Zone6_Beacon"), FVector(4800.0f, 4000.0f, 0.0f));
			if (Gadget6)
			{
				Gadget6->SetCounter(5);
				Gadget6->SetExplicitParcelId(MakeDeterministicParcelId(TEXT("Parcel_6A")));
				Gadget6->MarkPackageDirty();
			}

			// Signboard Zone 6 (Yaw=0 faces -X towards Zone 0 approach; shifted west to X=2240 outside Parcel_6A X>=2700)
			TArray<FText> Z6_Steps = {
				FText::FromString(TEXT("三合一全状态存档与两阶段恢复 (Two-Pass Restore) 测试：按 [Tab] 在模块五点击 [💾 保存全部到 Slot_Demo]；按 [B] 进入建造模式再按 [X] 拆除场上的桌子、拔掉作物、取消模板订单；点击 [📂 从 Slot_Demo 读取并恢复全部]。")),
				FText::FromString(TEXT("坏数据注入与灾备清洗 (SanitizeParcelSaveEntry & MigrateLayout) 测试：点击总控台的 [💥 注入 5 类坏数据并清洗恢复]。")),
				FText::FromString(TEXT("命令幂等缓存 (FHB_BuildCommandId) 与服务端每秒限流 (MaxServerRequestsPerSecond) 测试：在总控台点击 [🔁 测试相同 CommandId 重放]；点击 [连发 30 条放置 RPC]。"))
			};
			TArray<FText> Z6_Results = {
				FText::FromString(TEXT("建筑布局经 Two-Pass 恢复精准还原，桌上花盆依然能被识别为子附件随动；农耕系统完整恢复作物阶段1、肥料剩余3天与随机种子，且关卡配置字段不被脏覆盖；能量灯塔 RuntimeState 计数器精确恢复为 5。")),
				FText::FromString(TEXT("总控台日志窗口输出完整诊断：跳过损坏记录=2（空 AssetId 与超界坐标 99999999）、重映射重复ObjectId=1、修复非法变换=2、丢弃未解析AssetId=1、剩余合法对象=4，地皮正常加载无崩溃。")),
				FText::FromString(TEXT("重放请求命中服务端缓存 (bFromCache=true)，绝不重复生成物体或二次扣除预算；连发 30 条请求约前 20 条到达权威，第 21~30 条被限流闸门拦截并返回 Too many build requests; please slow down.。"))
			};
			SpawnSignboard(World, TEXT("Signboard_Zone6"), FVector(2240.0f, 3500.0f, 0.0f), FRotator(0.0f, 0.0f, 0.0f),
				FText::FromString(TEXT("【展区 6：全系统存档恢复顺序、坏数据清洗、命令幂等与服务端限流压测】")),
				Z6_Steps, Z6_Results);
		}
	}

	bool GenerateHomelandBuilderDemoMap(FAutomationTestBase* TestRunner, bool bForceOverwrite)
	{
		const FString MapFileName = GetMapDiskFilename();
		if (!bForceOverwrite && FPaths::FileExists(MapFileName))
		{
			if (TestRunner) TestRunner->TestTrue(TEXT("L_HomelandBuilder_QA already exists on disk (skip)"), true);
			return true;
		}

		IFileManager::Get().MakeDirectory(*FPaths::GetPath(MapFileName), true);

		if (UPackage* ExistingPkg = FindPackage(nullptr, *MapPackagePath))
		{
			ResetLoaders(ExistingPkg);
			if (UWorld* ExistingWorld = UWorld::FindWorldInPackage(ExistingPkg))
			{
				ExistingWorld->CleanupWorld();
				ExistingWorld->ClearFlags(RF_Public | RF_Standalone);
				ExistingWorld->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_AllowPackageLinkerMismatch);
			}
			const FName EvictedPkgName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), FName(TEXT("/Temp/Evicted_L_HomelandBuilder_QA")));
			ExistingPkg->Rename(*EvictedPkgName.ToString(), nullptr, REN_DontCreateRedirectors | REN_NonTransactional | REN_AllowPackageLinkerMismatch);
		}

		if (FPaths::FileExists(MapFileName))
		{
			IFileManager::Get().Delete(*MapFileName, false, true, true);
		}

		UPackage* MapPkg = CreatePackage(*MapPackagePath);
		if (!MapPkg) return false;

		UWorld* World = UWorld::CreateWorld(EWorldType::None, false, TEXT("L_HomelandBuilder_QA"), MapPkg, false);
		if (!World) return false;

		World->SetFlags(RF_Public | RF_Standalone);
		if (World->PersistentLevel)
		{
			World->PersistentLevel->ClearFlags(RF_Public | RF_Standalone);
			World->PersistentLevel->SetFlags(RF_Transactional);
		}

		PopulateDemoWorldActors(World);

		// Serialize & Save Package to Disk
		MapPkg->MarkPackageDirty();
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;
		SaveArgs.Error = GWarn;
		SaveArgs.bWarnOfLongFilename = false;

		const bool bSaved = UPackage::SavePackage(MapPkg, World, *MapFileName, SaveArgs);
		if (TestRunner)
		{
			TestRunner->TestTrue(TEXT("L_HomelandBuilder_QA saved successfully"), bSaved);
			TestRunner->TestTrue(TEXT("L_HomelandBuilder_QA exists on disk"), FPaths::FileExists(MapFileName));
		}

		return bSaved && FPaths::FileExists(MapFileName);
	}
}

// ============================================================================
// Test 1: SetupMap (Generate and serialize L_HomelandBuilder_QA.umap to disk)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_DemoLevelSetupMapTest,
	"HBTools.Demo.SetupMap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FHB_DemoLevelSetupMapTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const bool bSuccess = HB_DemoLevelGenerator::GenerateHomelandBuilderDemoMap(this, true);
	TestTrue(TEXT("GenerateHomelandBuilderDemoMap succeeded"), bSuccess);
	return bSuccess;
}

// ============================================================================
// Test 2: ValidateMap (Load L_HomelandBuilder_QA.umap and verify specs)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_DemoLevelValidateMapTest,
	"HomelandBuilder.DemoLevel.ValidateMap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_DemoLevelValidateMapTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString MapDiskFilename = HB_DemoLevelGenerator::GetMapDiskFilename();
	TestTrue(TEXT("L_HomelandBuilder_QA.umap must exist on disk"), FPaths::FileExists(MapDiskFilename));
	if (!FPaths::FileExists(MapDiskFilename))
	{
		AddError(TEXT("Map file does not exist on disk! Run HBTools.Demo.SetupMap first."));
		return false;
	}

	UPackage* MapPkg = FindPackage(nullptr, *HB_DemoLevelGenerator::MapPackagePath);
	UWorld* World = MapPkg ? UWorld::FindWorldInPackage(MapPkg) : nullptr;
	if (!World)
	{
		MapPkg = LoadPackage(nullptr, *HB_DemoLevelGenerator::MapPackagePath, LOAD_None);
		TestNotNull(TEXT("LoadPackage L_HomelandBuilder_QA"), MapPkg);
		if (!MapPkg) return false;

		World = UWorld::FindWorldInPackage(MapPkg);
		if (!World)
		{
			World = FindObject<UWorld>(MapPkg, TEXT("L_HomelandBuilder_QA"));
		}
	}

	TestNotNull(TEXT("UWorld found in package"), World);
	if (!World) return false;

	// 1. WorldSettings
	AWorldSettings* WS = World->GetWorldSettings();
	TestNotNull(TEXT("WorldSettings exists"), WS);
	if (WS)
	{
		TestEqual(TEXT("WorldSettings DefaultGameMode is AHB_DemoGameMode"),
			WS->DefaultGameMode.Get(),
			AHB_DemoGameMode::StaticClass());
	}

	// 2. Foundation Ground Plane (160m x 120m, Top surface strictly Z = 0.0f)
	bool bFoundFoundation = false;
	bool bFoundPlatform50cm = false;
	bool bFoundPlayerStart = false;
	int32 TotalParcels = 0;
	int32 TotalTemplateParcels = 0;
	int32 TotalSignboards = 0;
	int32 TotalSoils = 0;
	int32 TotalPickups = 0;
	int32 TotalGadgets = 0;

	for (AActor* Actor : World->PersistentLevel->Actors)
	{
		if (!Actor) continue;

		if (Actor->IsA<APlayerStart>())
		{
			bFoundPlayerStart = true;
			TestTrue(TEXT("PlayerStart Z >= 90.0f so capsule never clips ground"), Actor->GetActorLocation().Z >= 90.0f);
		}

		if (AStaticMeshActor* SMA = Cast<AStaticMeshActor>(Actor))
		{
			if (Actor->GetName().Contains(TEXT("Foundation")))
			{
				bFoundFoundation = true;
				const FVector Loc = Actor->GetActorLocation();
				const FVector Scale = Actor->GetActorScale3D();
				TestEqual(TEXT("Foundation Loc Z is -50.0"), Loc.Z, -50.0);
				TestEqual(TEXT("Foundation Scale X is 160.0"), Scale.X, 160.0);
				TestEqual(TEXT("Foundation Scale Y is 120.0"), Scale.Y, 120.0);
				TestEqual(TEXT("Foundation Scale Z is 1.0"), Scale.Z, 1.0);
				const float TopZ = Loc.Z + (100.0f * Scale.Z * 0.5f);
				TestEqual(TEXT("Foundation Top Surface strict Z is 0.0f"), TopZ, 0.0f);
			}
			else if (Actor->GetName().Contains(TEXT("Platform_50cm")))
			{
				bFoundPlatform50cm = true;
				const FVector Loc = Actor->GetActorLocation();
				const FVector Scale = Actor->GetActorScale3D();
				const float TopZ = Loc.Z + (100.0f * Scale.Z * 0.5f);
				TestEqual(TEXT("Platform_50cm Top Surface strict Z is 50.0f"), TopZ, 50.0f);
			}
		}

		if (AParcelRuntimeActor* Parcel = Cast<AParcelRuntimeActor>(Actor))
		{
			++TotalParcels;
			TestEqual(TEXT("Parcel Location Z must be strictly 0.0f"), Parcel->GetActorLocation().Z, 0.0);
			TestTrue(TEXT("Parcel boundary must be closed"), Parcel->GetParcelDefinition().Boundary.bClosed);
			TestTrue(TEXT("Parcel boundary must have at least 3 points"), Parcel->GetParcelDefinition().Boundary.Points.Num() >= 3);
			if (Actor->GetName().Contains(TEXT("Parcel_1A")))
			{
				TestEqual(TEXT("Parcel_1A BudgetLimit is 200"), Parcel->GetParcelDefinition().BudgetLimit, 200);
				TestEqual(TEXT("Parcel_1A BudgetRemaining is 200"), Parcel->GetRuntimeState().BudgetRemaining, 200);
			}
		}

		if (AHB_PlacedWall* Wall = Cast<AHB_PlacedWall>(Actor))
		{
			if (Wall->GetName().Contains(TEXT("House_Wall_West")))
			{
				TestTrue(TEXT("House_Wall_West Yaw is +90 deg"), FMath::IsNearlyEqual(Wall->GetActorRotation().Yaw, 90.0f, 0.1f));
			}
		}

		if (AHBT_TemplateParcelActor* TParcel = Cast<AHBT_TemplateParcelActor>(Actor))
		{
			++TotalTemplateParcels;
			TestEqual(TEXT("TemplateParcel Location Z must be strictly 0.0f"), TParcel->GetActorLocation().Z, 0.0);
			TestTrue(TEXT("TemplateParcel boundary must be closed"), TParcel->GetParcelDefinition().Boundary.bClosed);
		}

		if (AHB_DemoSignboardActor* Sign = Cast<AHB_DemoSignboardActor>(Actor))
		{
			++TotalSignboards;
			TestFalse(TEXT("Signboard title must not be empty"), Sign->ZoneTitle.IsEmpty());
			TestTrue(TEXT("Signboard steps count > 0"), Sign->ExecutionSteps.Num() > 0);
			TestTrue(TEXT("Signboard results count > 0"), Sign->ExpectedResults.Num() > 0);
		}

		if (Cast<AHBF_SoilActor>(Actor))
		{
			++TotalSoils;
		}

		if (Cast<AHB_PickupActor>(Actor))
		{
			++TotalPickups;
		}

		if (Cast<AHB_DemoStatefulGadgetActor>(Actor))
		{
			++TotalGadgets;
		}
	}

	TestTrue(TEXT("Main Foundation exists"), bFoundFoundation);
	TestTrue(TEXT("PlayerStart_Zone0 exists"), bFoundPlayerStart);
	TestTrue(TEXT("Platform_50cm exists"), bFoundPlatform50cm);
	TestEqual(TEXT("AParcelRuntimeActor count (0A, 1A, 2A, 3A, 4A, 6A) is 6"), TotalParcels, 6);
	TestEqual(TEXT("AHBT_TemplateParcelActor count (5A, 5B, 5C) is 3"), TotalTemplateParcels, 3);
	TestEqual(TEXT("Signboard count (Zones 0 through 6) is 7"), TotalSignboards, 7);
	TestTrue(TEXT("Soil count >= 20"), TotalSoils >= 20);
	TestEqual(TEXT("Pickup actor count is 4"), TotalPickups, 4);
	TestEqual(TEXT("Stateful Gadget count is 2 (Zone 0 + Zone 6)"), TotalGadgets, 2);

	return true;
}

// ============================================================================
// Test 3: EndToEndPlaytest (Full runtime simulation across Zones 0-6)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHB_DemoLevelEndToEndPlaytest,
	"HomelandBuilder.DemoLevel.EndToEndPlaytest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHB_DemoLevelEndToEndPlaytest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UGameInstance* GI = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("Created Standalone GameInstance"), GI)) return false;
	GI->AddToRoot();
	GI->InitializeStandalone(TEXT("HBDemoEndToEndPlaytestWorld"));

	UWorld* World = GI->GetWorld();
	if (!TestNotNull(TEXT("Standalone Game UWorld initialized"), World))
	{
		GI->Shutdown();
		GI->RemoveFromRoot();
		return false;
	}

	HB_DemoLevelGenerator::PopulateDemoWorldActors(World);
	World->SetGameMode(FURL());
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();

	FActorSpawnParameters PCSpawn;
	PCSpawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AHB_DemoPlayerController* PC = World->SpawnActor<AHB_DemoPlayerController>(
		AHB_DemoPlayerController::StaticClass(), FVector(0.0f, -250.0f, 100.0f), FRotator(0.0f, 90.0f, 0.0f), PCSpawn);
	AHB_DemoCharacter* Hero = World->SpawnActor<AHB_DemoCharacter>(
		AHB_DemoCharacter::StaticClass(), FVector(0.0f, -250.0f, 100.0f), FRotator(0.0f, 90.0f, 0.0f), PCSpawn);
	if (PC) PC->SetAsLocalPlayerController();
	if (PC && Hero) PC->Possess(Hero);

	auto MoveHeroNear = [&](AActor* TargetActor)
	{
		if (Hero && TargetActor)
		{
			Hero->SetActorLocation(TargetActor->GetActorLocation() + FVector(0.0f, -100.0f, 90.0f), false, nullptr, ETeleportType::TeleportPhysics);
		}
		World->TimeSeconds += 0.25;
	};

	TSharedPtr<FHB_DemoStatefulAdapter> Adapter = FHB_DemoStatefulAdapter::Get(World);
	UHB_ParcelRegistry* ParcelReg = UHB_ParcelRegistry::Get(World);
	UHB_BuildAuthorityService* BuildAuth = UHB_BuildAuthorityService::Get(World);
	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>();
	UHBT_TemplateAuthorityService* TplAuth = UHBT_TemplateAuthorityService::Get(World);

	if (!TestNotNull(TEXT("Demo PC"), PC) ||
		!TestNotNull(TEXT("Demo Hero"), Hero) ||
		!TestNotNull(TEXT("Demo StatefulAdapter"), Adapter.Get()) ||
		!TestNotNull(TEXT("ParcelRegistry"), ParcelReg) ||
		!TestNotNull(TEXT("BuildAuthorityService"), BuildAuth) ||
		!TestNotNull(TEXT("SnapRegistry"), SnapReg) ||
		!TestNotNull(TEXT("FarmingSubsystem"), FarmSub) ||
		!TestNotNull(TEXT("TemplateAuthorityService"), TplAuth))
	{
		GI->Shutdown();
		GI->RemoveFromRoot();
		return false;
	}

	Adapter->GiveAllBuildingMaterialsAndSeeds(50, PC);
	Adapter->SetPlayerMoney(2000, PC);

	// Verify Character walk speed upgrade & Control Center Slate widget construction
	if (UCharacterMovementComponent* HeroCMC = Hero->GetCharacterMovement())
	{
		TestEqual(TEXT("DemoCharacter default walk speed upgraded to 1000 cm/s"), HeroCMC->MaxWalkSpeed, 1000.0f);
	}
	if (FSlateApplication::IsInitialized())
	{
		UHB_DemoControlCenterWidget* TestCtrlWidget = CreateWidget<UHB_DemoControlCenterWidget>(World);
		if (TestNotNull(TEXT("DemoControlCenterWidget created via CreateWidget"), TestCtrlWidget))
		{
			TSharedRef<SWidget> BuiltSlate = TestCtrlWidget->TakeWidget();
			TestTrue(TEXT("DemoControlCenterWidget TakeWidget produces valid Slate widget"), BuiltSlate != SNullWidget::NullWidget);
			TestCtrlWidget->ReleaseSlateResources(true);
		}
	}

	// -------------------------------------------------------------------------
	// Zone 0: Pickups (Empty, Normal, Full Reject, Partial Pickup) & Beacon
	// -------------------------------------------------------------------------
	{
		AHB_PickupActor* EmptyBox = nullptr;
		AHB_PickupActor* FloorPack = nullptr;
		AHB_PickupActor* CarrotStack = nullptr;
		for (TActorIterator<AHB_PickupActor> It(World); It; ++It)
		{
			if (It->GetName().Contains(TEXT("Pickup_EmptyBox"))) EmptyBox = *It;
			else if (It->GetName().Contains(TEXT("Pickup_FloorPack"))) FloorPack = *It;
			else if (It->GetName().Contains(TEXT("Pickup_PotatoStack"))) CarrotStack = *It;
		}

		// Verify character-forward interaction trace (independent of camera rotation)
		if (FloorPack && Hero->IsLocallyControlled())
		{
			const FVector TargetPos = FloorPack->GetActorLocation(); // (-500, -550, 90) on Table_Zone0_PickupLab
			Hero->SetActorLocationAndRotation(
				FVector(TargetPos.X + 160.0f, TargetPos.Y, 96.0f),
				FRotator(0.0f, 180.0f, 0.0f), // Character stands on Z=0 ground facing -X toward tabletop FloorPack
				false, nullptr, ETeleportType::TeleportPhysics);
			PC->SetControlRotation(FRotator(0.0f, 0.0f, 0.0f)); // Camera faces opposite (+X) while Character faces target (-X)
			Hero->Tick(0.016f);
			TestEqual(TEXT("Interaction ray originates from character forward even when camera faces opposite"),
				Hero->GetCurrentTargetActor(), static_cast<AActor*>(FloorPack));

			Hero->SetActorRotation(FRotator(0.0f, 0.0f, 0.0f)); // Character turns back (+X) while Camera faces target (-X)
			PC->SetControlRotation(FRotator(0.0f, 180.0f, 0.0f));
			Hero->Tick(0.016f);
			TestTrue(TEXT("Interaction ray ignores target behind character even when camera faces it"),
				Hero->GetCurrentTargetActor() != FloorPack);
		}

		FText Prompt;
		if (TestNotNull(TEXT("Zone0 EmptyBox"), EmptyBox))
		{
			TestFalse(TEXT("Zone0 EmptyBox suppresses interaction when Quantity=0"),
				EmptyBox->CanInteractWithTarget(PC, FGameplayTag(), Prompt));
		}

		if (TestNotNull(TEXT("Zone0 FloorPack"), FloorPack))
		{
			MoveHeroNear(FloorPack);
			const int32 BeforeFloor = Adapter->GetItemCount(HB_DemoTags::Build::Floor, PC);
			FloorPack->ExecuteInteraction(PC, FGameplayTag());
			TestEqual(TEXT("Zone0 FloorPack granted +5 Build::Floor"),
				Adapter->GetItemCount(HB_DemoTags::Build::Floor, PC), BeforeFloor + 5);
		}

		if (TestNotNull(TEXT("Zone0 CarrotStack"), CarrotStack))
		{
			MoveHeroNear(CarrotStack);
			Adapter->SetSimulateInventoryFull(true, PC);
			CarrotStack->ExecuteInteraction(PC, FGameplayTag());
			TestEqual(TEXT("Zone0 Full inventory rejects pickup without losing items"), CarrotStack->Quantity, 10);

			Adapter->SetSimulateInventoryFull(false, PC);
			Adapter->ClearAllItems(PC);
			Adapter->GrantItem(PC, HB_DemoTags::Crop::Carrot, 1);
			Adapter->SetSimulateRestrictedCapacity(true, 2, PC);
			MoveHeroNear(CarrotStack);
			CarrotStack->ExecuteInteraction(PC, FGameplayTag());
			TestEqual(TEXT("Zone0 Restricted capacity partially grants 2 leaving 8"), CarrotStack->Quantity, 8);

			Adapter->SetSimulateRestrictedCapacity(false, 2, PC);
			Adapter->GiveAllBuildingMaterialsAndSeeds(50, PC);
		}

		const FParcelId ParcelId0A = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Parcel_0A"));
		AParcelRuntimeActor* Parcel0A = ParcelReg->FindParcel(ParcelId0A);
		if (TestNotNull(TEXT("Zone0 Parcel_0A"), Parcel0A))
		{
			TestFalse(TEXT("Zone0 Parcel_0A hides boundary wireframe"), Parcel0A->ShouldShowBoundary());
			UHB_ActorLayoutRendererComponent* Renderer0A = Parcel0A->GetActorLayoutRenderer();
			const FGuid BeaconId0 = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Gadget_Zone0_Beacon_Placed")).Value;
			AHB_DemoStatefulGadgetActor* Beacon0 = Renderer0A ? Cast<AHB_DemoStatefulGadgetActor>(Renderer0A->FindSpawnedActor(BeaconId0)) : nullptr;
			if (TestNotNull(TEXT("Zone0 Spawned Beacon"), Beacon0))
			{
				TestEqual(TEXT("Zone0 Beacon initial counter is 0"), (int32)Beacon0->GetCounter(), 0);
				MoveHeroNear(Beacon0);
				Beacon0->ExecuteInteraction(PC, FGameplayTag());
				TestEqual(TEXT("Zone0 Beacon counter incremented to 1 via authoritative RuntimeState"), (int32)Beacon0->GetCounter(), 1);
			}
		}
	}

	// -------------------------------------------------------------------------
	// Zone 1: L-Cutout OutOfBounds, +50cm HeightOutOfBounds, 40deg Slope, Spacing & Budget
	// -------------------------------------------------------------------------
	{
		const FParcelId ParcelId1A = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Parcel_1A"));
		AParcelRuntimeActor* Parcel1A = ParcelReg->FindParcel(ParcelId1A);
		if (TestNotNull(TEXT("Zone1 Parcel_1A"), Parcel1A))
		{
			TestEqual(TEXT("Zone1 Parcel_1A BudgetTotal is 200"), Parcel1A->GetRuntimeState().BudgetTotal, 200);
			TestEqual(TEXT("Zone1 Parcel_1A BudgetRemaining is 200"), Parcel1A->GetRuntimeState().BudgetRemaining, 200);

			auto MakePlaceReq = [&](const TCHAR* AssetName, const FVector& Loc)
			{
				FBuildAuthorityPlacementRequest Req;
				Req.CommandId = FHB_BuildCommandId(FGuid::NewGuid());
				Req.ParcelId = ParcelId1A;
				Req.ObjectId = FPlacedObjectId(FGuid::NewGuid());
				Req.AssetId = FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, AssetName);
				Req.RequestedTransform.Location = Loc;
				Req.RequestedTransform.Rotation = FRotator::ZeroRotator;
				Req.RequestedTransform.Scale3D = FVector::OneVector;
				Req.ClientRevision = Parcel1A->GetBuildReplicationComponent()->GetLayoutRevision();
				return Req;
			};

			int32 OutRev = 0;
			const FBuildResult ResCutout = BuildAuth->TryApplyPlacement(MakePlaceReq(TEXT("DA_Demo_Table"), FVector(-3700.0f, -2700.0f, 0.0f)), PC, OutRev);
			TestFalse(TEXT("Zone1 L-cutout rejected"), ResCutout.bSuccess);
			TestEqual(TEXT("Zone1 L-cutout reason is OutOfBounds"), ResCutout.ValidationResult, EBuildValidationResult::OutOfBounds);

			const FBuildResult ResHeight = BuildAuth->TryApplyPlacement(MakePlaceReq(TEXT("DA_Demo_Floor"), FVector(-5200.0f, -2800.0f, 50.0f)), PC, OutRev);
			TestFalse(TEXT("Zone1 +50cm platform floor rejected"), ResHeight.bSuccess);
			TestEqual(TEXT("Zone1 +50cm platform reason is HeightOutOfBounds"), ResHeight.ValidationResult, EBuildValidationResult::HeightOutOfBounds);

			const FBuildResult ResSteep = BuildAuth->TryApplyPlacement(MakePlaceReq(TEXT("DA_Demo_SlopePillar"), FVector(-3900.0f, -4500.0f, 65.0f)), PC, OutRev);
			TestFalse(TEXT("Zone1 40-deg slope pillar rejected"), ResSteep.bSuccess);
			TestEqual(TEXT("Zone1 40-deg slope reason is RuleRejected"), ResSteep.ValidationResult, EBuildValidationResult::RuleRejected);

			const FBuildResult ResPillar1 = BuildAuth->TryApplyPlacement(MakePlaceReq(TEXT("DA_Demo_SlopePillar"), FVector(-5600.0f, -4500.0f, 0.0f)), PC, OutRev);
			TestTrue(TEXT("Zone1 flat SlopePillar #1 succeeded"), ResPillar1.bSuccess);
			TestEqual(TEXT("Zone1 BudgetRemaining after #1 is 190"), Parcel1A->GetRuntimeState().BudgetRemaining, 190);

			const FBuildResult ResSpacing = BuildAuth->TryApplyPlacement(MakePlaceReq(TEXT("DA_Demo_SlopePillar"), FVector(-5500.0f, -4500.0f, 0.0f)), PC, OutRev);
			TestFalse(TEXT("Zone1 <250cm spacing rejected"), ResSpacing.bSuccess);
			TestEqual(TEXT("Zone1 <250cm spacing reason is RuleRejected"), ResSpacing.ValidationResult, EBuildValidationResult::RuleRejected);

			const FBuildResult ResPillar2 = BuildAuth->TryApplyPlacement(MakePlaceReq(TEXT("DA_Demo_SlopePillar"), FVector(-5600.0f, -4100.0f, 0.0f)), PC, OutRev);
			const FBuildResult ResPillar3 = BuildAuth->TryApplyPlacement(MakePlaceReq(TEXT("DA_Demo_SlopePillar"), FVector(-5600.0f, -3700.0f, 0.0f)), PC, OutRev);
			TestTrue(TEXT("Zone1 placements #2 & #3 succeeded"), ResPillar2.bSuccess && ResPillar3.bSuccess);
			TestEqual(TEXT("Zone1 BudgetRemaining after 3 items is 170"), Parcel1A->GetRuntimeState().BudgetRemaining, 170);

			// Dynamically cap Parcel_1A budget to 30 via authoritative Server_SetParcelBudget RPC (30 used -> 0 remaining)
			PC->Server_SetParcelBudget(Parcel1A, 30);
			TestEqual(TEXT("Zone1 Server_SetParcelBudget(30) updates BudgetTotal to 30"), Parcel1A->GetRuntimeState().BudgetTotal, 30);
			TestEqual(TEXT("Zone1 Server_SetParcelBudget(30) deducts 30 used leaving 0 remaining"), Parcel1A->GetRuntimeState().BudgetRemaining, 0);

			const FBuildResult ResOverBudget = BuildAuth->TryApplyPlacement(MakePlaceReq(TEXT("DA_Demo_SlopePillar"), FVector(-5600.0f, -3200.0f, 0.0f)), PC, OutRev);
			TestFalse(TEXT("Zone1 4th placement rejected when budget is 0"), ResOverBudget.bSuccess);
			TestEqual(TEXT("Zone1 4th placement reason is BudgetExceeded"), ResOverBudget.ValidationResult, EBuildValidationResult::BudgetExceeded);

			// Raise budget back to 200 via authoritative RPC and confirm 4th placement now succeeds
			PC->Server_SetParcelBudget(Parcel1A, 200);
			TestEqual(TEXT("Zone1 Server_SetParcelBudget(200) restores BudgetRemaining to 170"), Parcel1A->GetRuntimeState().BudgetRemaining, 170);
			const FBuildResult ResPillar4 = BuildAuth->TryApplyPlacement(MakePlaceReq(TEXT("DA_Demo_SlopePillar"), FVector(-5600.0f, -3200.0f, 0.0f)), PC, OutRev);
			TestTrue(TEXT("Zone1 4th placement succeeded after raising budget to 200"), ResPillar4.bSuccess);
			TestEqual(TEXT("Zone1 BudgetRemaining after #4 is 160"), Parcel1A->GetRuntimeState().BudgetRemaining, 160);
		}
	}

	// -------------------------------------------------------------------------
	// Zone 2: Adopted House + Pedestal 4-Markers + Cascade Removal
	// -------------------------------------------------------------------------
	{
		const FParcelId ParcelId2A = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Parcel_2A"));
		AParcelRuntimeActor* Parcel2A = ParcelReg->FindParcel(ParcelId2A);
		if (TestNotNull(TEXT("Zone2 Parcel_2A"), Parcel2A))
		{
			const FGuid TableId = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("House_Table_Placed")).Value;
			TArray<FPlacedObjectId> TableChildren;
			SnapReg->GetAttachmentsOfProvider(TableId, TableChildren);
			TestEqual(TEXT("Zone2 House_Table has 3 attached TableDecor children via Two-Pass adoption"), TableChildren.Num(), 3);

			const int32 ItemsBefore = Parcel2A->GetBuildReplicationComponent()->GetItems().Num();
			const FBuildResult RemRes = BuildAuth->TryRemovePlacedObject(ParcelId2A, FPlacedObjectId(TableId), PC, true);
			TestTrue(TEXT("Zone2 Cascade removal of House_Table succeeded"), RemRes.bSuccess);
			TestEqual(TEXT("Zone2 Cascade removal removed Table + 3 Decors (4 objects total)"),
				Parcel2A->GetBuildReplicationComponent()->GetItems().Num(), ItemsBefore - 4);
		}
	}

	auto InteractSoilHolding = [&](AHBF_SoilActor* Soil, const FGameplayTag& HeldTag)
	{
		if (!Soil) return;
		Adapter->SetHeldItemTag(HeldTag, PC);
		MoveHeroNear(Soil);
		Soil->ExecuteInteraction(PC, HeldTag);
	};

	// -------------------------------------------------------------------------
	// Zone 3: 4-Slot Planter, Golden Can, Speed & WaterRetention Fertilizers, Dead Plant Priority
	// -------------------------------------------------------------------------
	{
		const FParcelId ParcelId3A = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Parcel_3A"));
		AParcelRuntimeActor* Parcel3A = ParcelReg->FindParcel(ParcelId3A);
		UHB_ActorLayoutRendererComponent* Renderer3A = Parcel3A ? Parcel3A->GetActorLayoutRenderer() : nullptr;
		if (TestNotNull(TEXT("Zone3 Renderer3A"), Renderer3A))
		{
			// 4-Slot Planter Box
			const FGuid Planter1Id = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Planter_Zone3_1_Placed")).Value;
			AHB_DemoPlanterBoxActor* Planter1 = Cast<AHB_DemoPlanterBoxActor>(Renderer3A->FindSpawnedActor(Planter1Id));
			if (TestNotNull(TEXT("Zone3 Planter_Zone3_1"), Planter1))
			{
				for (int32 SlotIdx = 0; SlotIdx < 4; ++SlotIdx)
				{
					InteractSoilHolding(Planter1, HB_DemoTags::Seed::Carrot.GetTag());
				}
				TArray<FPlacedObjectId> PlanterPlants;
				SnapReg->GetAttachmentsOfProvider(Planter1Id, PlanterPlants);
				TestEqual(TEXT("Zone3 4-slot planter holds 4 plants after 4 interactions"), PlanterPlants.Num(), 4);

				FText FifthPrompt;
				Adapter->SetHeldItemTag(HB_DemoTags::Seed::Carrot.GetTag(), PC);
				TestFalse(TEXT("Zone3 4-slot planter rejects 5th seed (no phantom 5th center socket)"),
					Planter1->CanInteractWithTarget(PC, HB_DemoTags::Seed::Carrot.GetTag(), FifthPrompt));
				Adapter->SetHeldItemTag(HB_DemoTags::Tools::WateringCan.GetTag(), PC);
				TestTrue(TEXT("Zone3 4-slot planter falls through to Water when holding WateringCan"),
					Planter1->CanInteractWithTarget(PC, HB_DemoTags::Tools::WateringCan.GetTag(), FifthPrompt));
			}

			// Golden Watering Can Soil
			const FGuid GoldSoilId = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Soil_Zone3_GoldenCan_Placed")).Value;
			AHB_DemoGoldenSoilActor* GoldSoil = Cast<AHB_DemoGoldenSoilActor>(Renderer3A->FindSpawnedActor(GoldSoilId));
			if (TestNotNull(TEXT("Zone3 Soil_Zone3_GoldenCan"), GoldSoil))
			{
				FText WaterPrompt;
				Adapter->SetHeldItemTag(HB_DemoTags::Tools::WateringCan.GetTag(), PC);
				TestFalse(TEXT("Zone3 Normal WateringCan rejected on GoldenSoil"),
					GoldSoil->CanInteractWithTarget(PC, HB_DemoTags::Tools::WateringCan.GetTag(), WaterPrompt));
				Adapter->SetHeldItemTag(HB_DemoTags::Tools::GoldenWateringCan.GetTag(), PC);
				TestTrue(TEXT("Zone3 GoldenWateringCan accepted on GoldenSoil"),
					GoldSoil->CanInteractWithTarget(PC, HB_DemoTags::Tools::GoldenWateringCan.GetTag(), WaterPrompt));
				InteractSoilHolding(GoldSoil, HB_DemoTags::Tools::GoldenWateringCan.GetTag());
				FHBF_SoilData GoldData;
				TestTrue(TEXT("Zone3 GoldenSoil watered in FarmingSubsystem"), FarmSub->GetSoilData(GoldSoilId, GoldData) && GoldData.bIsWatered);
			}

			// Speed Fertilizer + WaterRetention Fertilizer + Unwatered Wilting
			const FGuid Soil1Id = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Soil_Zone3_1_Placed")).Value;
			const FGuid Soil2Id = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Soil_Zone3_2_Placed")).Value;
			const FGuid Soil3Id = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Soil_Zone3_3_Placed")).Value;
			AHBF_SoilActor* Soil1 = Cast<AHBF_SoilActor>(Renderer3A->FindSpawnedActor(Soil1Id));
			AHBF_SoilActor* Soil2 = Cast<AHBF_SoilActor>(Renderer3A->FindSpawnedActor(Soil2Id));
			AHBF_SoilActor* Soil3 = Cast<AHBF_SoilActor>(Renderer3A->FindSpawnedActor(Soil3Id));
			if (TestNotNull(TEXT("Zone3 Soil1"), Soil1) && TestNotNull(TEXT("Zone3 Soil2"), Soil2) && TestNotNull(TEXT("Zone3 Soil3"), Soil3))
			{
				InteractSoilHolding(Soil1, HB_DemoTags::Seed::Carrot.GetTag());
				InteractSoilHolding(Soil1, HB_DemoTags::Fertilizer::Item::Speed.GetTag());
				InteractSoilHolding(Soil1, HB_DemoTags::Tools::WateringCan.GetTag());

				InteractSoilHolding(Soil2, HB_DemoTags::Fertilizer::Item::WaterRetention.GetTag());
				InteractSoilHolding(Soil2, HB_DemoTags::Tools::WateringCan.GetTag());

				InteractSoilHolding(Soil3, HB_DemoTags::Seed::Carrot.GetTag()); // left unwatered

				FarmSub->AdvanceDayWithSeason(1, EHBF_Season::Spring);

				const FPlacedObjectId Plant1Id = FarmSub->FindPlantOnProvider(Soil1Id);
				TestTrue(TEXT("Zone3 Speed-fertilized carrot matures in 1 day"), FarmSub->IsPlantReadyToHarvest(Plant1Id));

				FHBF_SoilData Soil1After, Soil2After;
				FarmSub->GetSoilData(Soil1Id, Soil1After);
				FarmSub->GetSoilData(Soil2Id, Soil2After);
				TestFalse(TEXT("Zone3 Normal soil dried overnight"), Soil1After.bIsWatered);
				TestTrue(TEXT("Zone3 WaterRetention-fertilized soil stayed watered overnight"), Soil2After.bIsWatered);

				FarmSub->AdvanceDayWithSeason(1, EHBF_Season::Spring);
				const FPlacedObjectId Plant3Id = FarmSub->FindPlantOnProvider(Soil3Id);
				TestTrue(TEXT("Zone3 Unwatered carrot died after 2 dry days"), FarmSub->IsPlantDead(Plant3Id));

				FPlacedObjectId TargetDeadId;
				UHBF_PlantAssetDefinition* DummyDef = nullptr;
				FHB_SnapSocketHandle DummySocket;
				FTransform DummyXf;
				FGameplayTag DummyFert;
				int32 DummyDur = 0;
				FText DeadPrompt;
				const EHBF_SoilInteractionAction PriorityAction = UHBF_FarmingSubsystem::DetermineSoilInteraction(
					World, Soil3Id, HB_DemoTags::Tools::WateringCan.GetTag(), PC,
					TargetDeadId, DummyDef, DummySocket, DummyXf, DummyFert, DummyDur, DeadPrompt);
				TestEqual(TEXT("Zone3 Dead plant forces ClearDead priority even while holding WateringCan"),
					PriorityAction, EHBF_SoilInteractionAction::ClearDead);
			}
		}
	}

	// -------------------------------------------------------------------------
	// Zone 4: Greenhouse Indoor Protection vs Rain & Winter + AppleTree Overflow
	// -------------------------------------------------------------------------
	{
		const FParcelId ParcelId4A = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Parcel_4A"));
		AParcelRuntimeActor* Parcel4A = ParcelReg->FindParcel(ParcelId4A);
		UHB_ActorLayoutRendererComponent* Renderer4A = Parcel4A ? Parcel4A->GetActorLayoutRenderer() : nullptr;
		if (TestNotNull(TEXT("Zone4 Renderer4A"), Renderer4A))
		{
			const FGuid GH1Id = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Soil_Zone4_GH1_Placed")).Value;
			const FGuid Out1Id = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Soil_Zone4_Fruit1_Placed")).Value;
			const FGuid Out2Id = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Soil_Zone4_Fruit2_Placed")).Value;
			AHBF_SoilActor* GH1 = Cast<AHBF_SoilActor>(Renderer4A->FindSpawnedActor(GH1Id));
			AHBF_SoilActor* Out1 = Cast<AHBF_SoilActor>(Renderer4A->FindSpawnedActor(Out1Id));
			AHBF_SoilActor* Out2 = Cast<AHBF_SoilActor>(Renderer4A->FindSpawnedActor(Out2Id));

			if (TestNotNull(TEXT("Zone4 GH1"), GH1) && TestNotNull(TEXT("Zone4 Out1"), Out1) && TestNotNull(TEXT("Zone4 Out2"), Out2))
			{
				FarmSub->AutoWaterAllSoil();
				FHBF_SoilData GH1Rain, Out1Rain;
				FarmSub->GetSoilData(GH1Id, GH1Rain);
				FarmSub->GetSoilData(Out1Id, Out1Rain);
				TestFalse(TEXT("Zone4 Indoor greenhouse soil stays dry during AutoWaterAllSoil rain"), GH1Rain.bIsWatered);
				TestTrue(TEXT("Zone4 Outdoor soil becomes wet during AutoWaterAllSoil rain"), Out1Rain.bIsWatered);

				auto ClearAnyWildPlantOnSoil = [&](const FGuid& SoilProviderId)
				{
					TArray<FPlacedObjectId> ExistingPlants;
					SnapReg->GetAttachmentsOfProvider(SoilProviderId, ExistingPlants);
					const FPlacedObjectId TrackedPlant = FarmSub->FindPlantOnProvider(SoilProviderId);
					if (TrackedPlant.IsValid()) ExistingPlants.AddUnique(TrackedPlant);
					for (const FPlacedObjectId& ExistingId : ExistingPlants)
					{
						if (!ExistingId.IsValid()) continue;
						BuildAuth->TryRemovePlacedObject(ParcelId4A, ExistingId, PC, false, nullptr, nullptr, true);
					}
				};

				ClearAnyWildPlantOnSoil(GH1Id);
				ClearAnyWildPlantOnSoil(Out1Id);
				InteractSoilHolding(GH1, HB_DemoTags::Seed::Carrot.GetTag());
				InteractSoilHolding(GH1, HB_DemoTags::Tools::WateringCan.GetTag());
				InteractSoilHolding(Out1, HB_DemoTags::Seed::Carrot.GetTag());

				FarmSub->AdvanceDayWithSeason(1, EHBF_Season::Winter);
				const FPlacedObjectId IndoorCarrot = FarmSub->FindPlantOnProvider(GH1Id);
				const FPlacedObjectId OutdoorCarrot = FarmSub->FindPlantOnProvider(Out1Id);
				TestFalse(TEXT("Zone4 Indoor greenhouse carrot survives Winter"), FarmSub->IsPlantDead(IndoorCarrot));
				TestTrue(TEXT("Zone4 Outdoor carrot dies in Winter"), FarmSub->IsPlantDead(OutdoorCarrot));

				// AppleTree with Speed fertilizer + 2 Autumn days -> matures & overflows to immediate fruit!
				ClearAnyWildPlantOnSoil(Out2Id);
				InteractSoilHolding(Out2, HB_DemoTags::Seed::AppleSapling.GetTag());
				InteractSoilHolding(Out2, HB_DemoTags::Fertilizer::Item::Speed.GetTag());
				FarmSub->AdvanceDayWithSeason(2, EHBF_Season::Autumn);
				const FPlacedObjectId AppleTreeId = FarmSub->FindPlantOnProvider(Out2Id);
				TestTrue(TEXT("Zone4 AppleTree with Speed fertilizer overflows to immediate Autumn fruit in 2 days"),
					FarmSub->IsPlantReadyToHarvest(AppleTreeId));
			}
		}
	}

	// -------------------------------------------------------------------------
	// Zone 5: InstantKiosk (0d), StoneWarehouse (3d + Cancel Refund + Full Guard), BrokenVilla Repair
	// -------------------------------------------------------------------------
	{
		Adapter->SetPlayerMoney(2000, PC);
		Adapter->GiveAllBuildingMaterialsAndSeeds(50, PC);

		UHBT_TemplateAssetDefinition* KioskDef = LoadObject<UHBT_TemplateAssetDefinition>(nullptr,
			TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Templates/DA_HBT_InstantKiosk.DA_HBT_InstantKiosk"));
		UHBT_TemplateAssetDefinition* WarehouseDef = LoadObject<UHBT_TemplateAssetDefinition>(nullptr,
			TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Templates/DA_HBT_StoneWarehouse.DA_HBT_StoneWarehouse"));
		UHBT_TemplateAssetDefinition* BrokenVillaDef = LoadObject<UHBT_TemplateAssetDefinition>(nullptr,
			TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Templates/DA_HBT_BrokenVilla.DA_HBT_BrokenVilla"));

		if (TestNotNull(TEXT("Zone5 Templates loaded"), KioskDef) && WarehouseDef && BrokenVillaDef)
		{
			const FParcelId ParcelId5A = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Parcel_5A"));
			const FParcelId ParcelId5B = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Parcel_5B"));
			const FParcelId ParcelId5C = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Parcel_5C"));

			auto FlushNextTickTimers = [World]()
			{
				++GFrameCounter;
				World->GetTimerManager().Tick(0.033f);
				++GFrameCounter;
				World->GetTimerManager().Tick(0.033f);
			};

			Hero->SetActorLocation(FVector(3500.0f, -4000.0f, 100.0f));
			const FHBT_TemplateResult Res5A = TplAuth->TryPlaceOrder(ParcelId5A, KioskDef->GetPrimaryAssetId(), PC);
			FlushNextTickTimers();
			TestTrue(TEXT("Zone5 5A InstantKiosk order succeeded"), Res5A.bSuccess);

			Hero->SetActorLocation(FVector(5000.0f, -4000.0f, 100.0f));
			const int32 MoneyBefore5B = Adapter->GetPlayerMoney(PC);
			const int32 WoodBefore5B = Adapter->GetItemCount(HB_DemoTags::Mat::Wood, PC);
			const FHBT_TemplateResult Res5B = TplAuth->TryPlaceOrder(ParcelId5B, WarehouseDef->GetPrimaryAssetId(), PC);
			TestTrue(TEXT("Zone5 5B StoneWarehouse order succeeded"), Res5B.bSuccess);
			TestEqual(TEXT("Zone5 5B deducted 500 money"), Adapter->GetPlayerMoney(PC), MoneyBefore5B - 500);
			TestEqual(TEXT("Zone5 5B deducted 4 Mat::Wood"), Adapter->GetItemCount(HB_DemoTags::Mat::Wood, PC), WoodBefore5B - 4);

			FarmSub->AdvanceDayWithSeason(1, EHBF_Season::Spring);

			Adapter->SetSimulateInventoryFull(true, PC);
			const FHBT_TemplateResult CancelFullRes = TplAuth->TryCancelOrder(ParcelId5B, PC);
			TestFalse(TEXT("Zone5 5B Cancel rejected when inventory is full"), CancelFullRes.bSuccess);
			Adapter->SetSimulateInventoryFull(false, PC);

			const FHBT_TemplateResult CancelOkRes = TplAuth->TryCancelOrder(ParcelId5B, PC);
			TestTrue(TEXT("Zone5 5B Cancel succeeded when inventory has space"), CancelOkRes.bSuccess);
			TestEqual(TEXT("Zone5 5B refunded 250 money (50%)"), Adapter->GetPlayerMoney(PC), MoneyBefore5B - 250);
			TestEqual(TEXT("Zone5 5B refunded 2 Mat::Wood (50%)"), Adapter->GetItemCount(HB_DemoTags::Mat::Wood, PC), WoodBefore5B - 2);

			// 5C BrokenVilla -> 1 day -> RepairNeeded -> TryRepairOrder -> Completed with fallback!
			Hero->SetActorLocation(FVector(4200.0f, -2000.0f, 100.0f));
			const FHBT_TemplateResult Res5C = TplAuth->TryPlaceOrder(ParcelId5C, BrokenVillaDef->GetPrimaryAssetId(), PC);
			TestTrue(TEXT("Zone5 5C BrokenVilla order succeeded"), Res5C.bSuccess);

			FarmSub->AdvanceDayWithSeason(1, EHBF_Season::Spring);
			FlushNextTickTimers();

			AHBT_TemplateParcelActor* Parcel5CActor = nullptr;
			for (TActorIterator<AHBT_TemplateParcelActor> It(World); It; ++It)
			{
				if (It->GetParcelDefinition().ParcelId == ParcelId5C) { Parcel5CActor = *It; break; }
			}
			UHBT_OrderReplicationComponent* OrderComp5C = Parcel5CActor ? Parcel5CActor->FindComponentByClass<UHBT_OrderReplicationComponent>() : nullptr;
			if (TestNotNull(TEXT("Zone5 5C OrderComp"), OrderComp5C))
			{
				TestEqual(TEXT("Zone5 5C missing mesh entered RepairNeeded"), OrderComp5C->GetOrder().State, EHBT_OrderState::RepairNeeded);
				const int32 MoneyBeforeRepair = Adapter->GetPlayerMoney(PC);
				const FHBT_TemplateResult RepairRes = TplAuth->TryRepairOrder(ParcelId5C, PC);
				FlushNextTickTimers();
				TestTrue(TEXT("Zone5 5C TryRepairOrder succeeded"), RepairRes.bSuccess);
				TestEqual(TEXT("Zone5 5C transitioned cleanly to Completed (no infinite RepairNeeded loop)"),
					OrderComp5C->GetOrder().State, EHBT_OrderState::Completed);
				TestEqual(TEXT("Zone5 5C Repair did not double-charge money"), Adapter->GetPlayerMoney(PC), MoneyBeforeRepair);
			}
		}
	}

	// -------------------------------------------------------------------------
	// Zone 6: Save/Load Two-Pass Restore, Corruption Sanitization & CommandId Idempotency
	// -------------------------------------------------------------------------
	{
		const FParcelId ParcelId6A = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Parcel_6A"));
		AParcelRuntimeActor* Parcel6A = ParcelReg->FindParcel(ParcelId6A);
		if (TestNotNull(TEXT("Zone6 Parcel_6A"), Parcel6A))
		{
			const FString TestSlot = TEXT("Slot_Demo_EndToEndAutoTest");
			TestTrue(TEXT("Zone6 SaveWorldHomelandToSlot"), UHB_SaveGame::SaveWorldHomelandToSlot(World, TestSlot + TEXT("_HB")));
			TestTrue(TEXT("Zone6 SaveWorldFarmingToSlot"), UHBF_SaveGame::SaveWorldFarmingToSlot(World, TestSlot + TEXT("_HBF")));
			TestTrue(TEXT("Zone6 SaveWorldTemplatesToSlot"), UHBT_SaveGame::SaveWorldTemplatesToSlot(World, TestSlot + TEXT("_HBT")));

			const FGuid Table6Id = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Table_Zone6_Fixture_Placed")).Value;
			const int32 ItemsBeforeDemolish = Parcel6A->GetBuildReplicationComponent()->GetItems().Num();
			BuildAuth->TryRemovePlacedObject(ParcelId6A, FPlacedObjectId(Table6Id), PC, false, nullptr, nullptr, true);
			TestTrue(TEXT("Zone6 Demolished Table_Zone6_Fixture + Decor"), Parcel6A->GetBuildReplicationComponent()->GetItems().Num() < ItemsBeforeDemolish);

			TestTrue(TEXT("Zone6 LoadWorldHomelandFromSlot"), UHB_SaveGame::LoadWorldHomelandFromSlot(World, TestSlot + TEXT("_HB")) > 0);
			TestTrue(TEXT("Zone6 LoadWorldFarmingFromSlot"), UHBF_SaveGame::LoadWorldFarmingFromSlot(World, TestSlot + TEXT("_HBF")) > 0);
			TestTrue(TEXT("Zone6 LoadWorldTemplatesFromSlot"), UHBT_SaveGame::LoadWorldTemplatesFromSlot(World, TestSlot + TEXT("_HBT")) > 0);
			TestEqual(TEXT("Zone6 Two-Pass restore recovered full object count"),
				Parcel6A->GetBuildReplicationComponent()->GetItems().Num(), ItemsBeforeDemolish);

			TArray<FPlacedObjectId> RestoredTableChildren;
			SnapReg->GetAttachmentsOfProvider(Table6Id, RestoredTableChildren);
			TestEqual(TEXT("Zone6 Two-Pass restore recovered Table -> Decor attachment"), RestoredTableChildren.Num(), 1);

			const FGuid Beacon6Id = HB_DemoLevelGenerator::MakeDeterministicParcelId(TEXT("Gadget_Zone6_Beacon_Placed")).Value;
			AHB_DemoStatefulGadgetActor* Beacon6 = Parcel6A->GetActorLayoutRenderer()
				? Cast<AHB_DemoStatefulGadgetActor>(Parcel6A->GetActorLayoutRenderer()->FindSpawnedActor(Beacon6Id))
				: nullptr;
			if (TestNotNull(TEXT("Zone6 Restored Beacon6"), Beacon6))
			{
				TestEqual(TEXT("Zone6 Beacon6 restored Counter == 5"), (int32)Beacon6->GetCounter(), 5);
			}

			UGameplayStatics::DeleteGameInSlot(TestSlot + TEXT("_HB"), 0);
			UGameplayStatics::DeleteGameInSlot(TestSlot + TEXT("_HBF"), 0);
			UGameplayStatics::DeleteGameInSlot(TestSlot + TEXT("_HBT"), 0);
			UGameplayStatics::DeleteGameInSlot(TestSlot, 0);

			// CommandId Replay Idempotency
			FBuildAuthorityPlacementRequest ReplayReq;
			ReplayReq.CommandId = FHB_BuildCommandId(FGuid::NewGuid());
			ReplayReq.ParcelId = ParcelId6A;
			ReplayReq.ObjectId = FPlacedObjectId(FGuid::NewGuid());
			ReplayReq.AssetId = FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_Floor"));
			ReplayReq.RequestedTransform.Location = FVector(5200.0f, 3000.0f, 0.0f);
			ReplayReq.RequestedTransform.Rotation = FRotator::ZeroRotator;
			ReplayReq.RequestedTransform.Scale3D = FVector::OneVector;
			ReplayReq.ClientRevision = Parcel6A->GetBuildReplicationComponent()->GetLayoutRevision();

			int32 Rev1 = 0;
			int32 Rev2 = 0;
			const FBuildResult Rep1 = BuildAuth->TryApplyPlacement(ReplayReq, PC, Rev1);
			const FBuildResult Rep2 = BuildAuth->TryApplyPlacement(ReplayReq, PC, Rev2);
			TestTrue(TEXT("Zone6 CommandId 1st placement succeeded"), Rep1.bSuccess);
			TestTrue(TEXT("Zone6 CommandId 2nd replay hit cache and succeeded"), Rep2.bSuccess);
			TestEqual(TEXT("Zone6 CommandId replay returned identical ServerRevision"), Rev1, Rev2);
		}
	}

	GI->Shutdown();
	GI->RemoveFromRoot();
	return true;
}

#endif // WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
