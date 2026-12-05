// Copyright Epic Games, Inc. All Rights Reserved.

#include "Framework/HB_DemoGameMode.h"
#include "Framework/HB_DemoCharacter.h"
#include "Framework/HB_DemoPlayerController.h"
#include "Framework/HB_DemoStatefulAdapter.h"
#include "Actors/HB_BuildStationActor.h"
#include "Actors/HB_DemoSignboardActor.h"
#include "Actors/HB_DemoSoilActors.h"
#include "Actors/HB_DemoStatefulGadgetActor.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Actors/HB_PlacedActorBase.h"
#include "Actors/HB_PlacedBuildingElements.h"
#include "Actors/HBF_SoilActor.h"
#include "Actors/HBF_PlantActor.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Components/HB_SnapProviderComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/HB_AssetDefinitions.h"
#include "Data/HBF_FarmingRegistry.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Modules/HB_Rule_RequireSnap.h"
#include "Settings/HB_BuildModeSettings.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HB_BuildAssetRegistry.h"
#include "Subsystems/HB_BuildAuthorityService.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Subsystems/HBT_TemplateRegistry.h"
#include "Types/HB_Tags.h"
#include "Types/HBF_FarmingTypes.h"
#include "Utils/HB_DemoTags.h"
#include "Engine/World.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Materials/MaterialInterface.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "EngineUtils.h"

namespace
{
	FGuid MakeDeterministicPlacedGuid(const FString& ActorName)
	{
		const uint32 H1 = GetTypeHash(ActorName + TEXT("_ObjA"));
		const uint32 H2 = GetTypeHash(ActorName + TEXT("_ObjB"));
		const uint32 H3 = GetTypeHash(ActorName + TEXT("_ObjC"));
		const uint32 H4 = GetTypeHash(ActorName + TEXT("_ObjD"));
		return FGuid(H1, H2, H3, H4);
	}

	void EnsureDemoEnvironmentLighting(UWorld* World)
	{
		if (!World) return;

		auto ActivateAndProtectEnvActor = [](AActor* EnvActor)
		{
			if (!IsValid(EnvActor)) return;
			EnvActor->Tags.AddUnique(FName(TEXT("UDSC_KeepEnvironment")));
			EnvActor->Tags.AddUnique(FName(TEXT("Cooker.UDS.KeepEnvironment")));
			EnvActor->SetActorHiddenInGame(false);

			TInlineComponentArray<USceneComponent*> SceneComps(EnvActor);
			for (USceneComponent* SceneComp : SceneComps)
			{
				if (!SceneComp) continue;
				SceneComp->SetVisibility(true, true);
				SceneComp->SetHiddenInGame(false, true);
				SceneComp->MarkRenderStateDirty();
			}
		};

		for (TActorIterator<ADirectionalLight> It(World); It; ++It)
		{
			ADirectionalLight* Sun = *It;
			if (!IsValid(Sun)) continue;
			ActivateAndProtectEnvActor(Sun);
			Sun->Tags.AddUnique(FName(TEXT("UDSC_Sun")));
			if (UDirectionalLightComponent* LightComp = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
			{
				LightComp->SetMobility(EComponentMobility::Movable);
				LightComp->SetIntensity(12.0f);
				LightComp->SetAtmosphereSunLight(true);
				LightComp->SetAtmosphereSunLightIndex(0);
				LightComp->MarkRenderStateDirty();
			}
			Sun->SetActorRotation(FRotator(-45.0f, -35.0f, 0.0f));
		}

		for (TActorIterator<ASkyAtmosphere> It(World); It; ++It)
		{
			ActivateAndProtectEnvActor(*It);
		}

		for (TActorIterator<ASkyLight> It(World); It; ++It)
		{
			ASkyLight* Sky = *It;
			if (!IsValid(Sky)) continue;
			ActivateAndProtectEnvActor(Sky);
			if (USkyLightComponent* SkyComp = Sky->GetLightComponent())
			{
				SkyComp->SetMobility(EComponentMobility::Movable);
				SkyComp->SetIntensity(4.0f);
				SkyComp->bLowerHemisphereIsBlack = false;
				SkyComp->LowerHemisphereColor = FLinearColor(0.32f, 0.36f, 0.44f, 1.0f);
				SkyComp->SetRealTimeCapture(true);
				SkyComp->RecaptureSky();
				SkyComp->MarkRenderStateDirty();
			}
		}

		for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
		{
			ActivateAndProtectEnvActor(*It);
		}

		for (TActorIterator<APostProcessVolume> It(World); It; ++It)
		{
			APostProcessVolume* PPV = *It;
			if (!IsValid(PPV)) continue;
			ActivateAndProtectEnvActor(PPV);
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
		}
	}

	void UpgradeLegacyDemoAssetsAndMap(UWorld* World, const UObject* WorldContext, bool bHasAuthority)
	{
		UHB_BuildAssetRegistry* AssetReg = UHB_BuildAssetRegistry::Get(WorldContext);
		auto ResolveDemoAsset = [AssetReg](const TCHAR* AssetName) -> UBuildingAssetDefinition*
		{
			if (AssetReg)
			{
				const FPrimaryAssetId Id(UBuildingAssetDefinition::PrimaryAssetType, AssetName);
				if (UBuildingAssetDefinition* Cached = AssetReg->FindAssetDefinition(Id)) return Cached;
			}
			const FString Path = FString::Printf(
				TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Buildings/%s.%s"), AssetName, AssetName);
			return LoadObject<UBuildingAssetDefinition>(nullptr, *Path);
		};

		if (UBuildingAssetDefinition* MutableFloor = ResolveDemoAsset(TEXT("DA_Demo_Floor")))
		{
			const FGameplayTag FloorSocketTag = HB_Tags::Socket::Floor.GetTag();
			if (!MutableFloor->AllowedSocketTags.HasTagExact(FloorSocketTag))
			{
				MutableFloor->AllowedSocketTags.AddTag(FloorSocketTag);
			}
		}

		if (UBuildingAssetDefinition* MutableCeiling = ResolveDemoAsset(TEXT("DA_Demo_Ceiling")))
		{
			for (UBuildPlacementRuleBase* Rule : MutableCeiling->PlacementRules)
			{
				if (UHB_Rule_RequireSnap* SnapRule = Cast<UHB_Rule_RequireSnap>(Rule))
				{
					if (SnapRule->SearchDistance < 350.0f) SnapRule->SearchDistance = 350.0f;
				}
			}
		}

		if (UBuildingAssetDefinition* MutableWall = ResolveDemoAsset(TEXT("DA_Demo_Wall")))
		{
			const FLinearColor ExpectedTint(0.85f, 0.12f, 0.12f, 1.0f);
			if (MutableWall->Variants.IsValidIndex(1) && !MutableWall->Variants[1].Tint.Equals(ExpectedTint, KINDA_SMALL_NUMBER))
			{
				MutableWall->Variants[1].Tint = ExpectedTint;
			}
		}

		// Fix dry/wet soil material overrides only if legacy asset does not already match disk specs
		{
			static const TCHAR* SoilAssetNames[] = {
				TEXT("DA_Demo_SoilTile_Outdoor"),
				TEXT("DA_Demo_PlanterBox_4Slot"),
				TEXT("DA_Demo_SoilTile_Golden"),
				TEXT("DA_Demo_SoilTile_Greenhouse")
			};
			const TSoftObjectPtr<UMaterialInterface> BasicMat(
				FSoftObjectPath(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")));
			const FLinearColor DryTint(0.62f, 0.45f, 0.28f, 1.0f);
			const FLinearColor WetTint(0.12f, 0.06f, 0.03f, 1.0f);
			for (const TCHAR* AssetName : SoilAssetNames)
			{
				UBuildingAssetDefinition* MutableSoil = ResolveDemoAsset(AssetName);
				if (!MutableSoil) continue;
				if (MutableSoil->Variants.IsValidIndex(0))
				{
					if (MutableSoil->Variants[0].MaterialOverride.ToSoftObjectPath() != BasicMat.ToSoftObjectPath())
					{
						MutableSoil->Variants[0].MaterialOverride = BasicMat;
					}
					if (!MutableSoil->Variants[0].Tint.Equals(DryTint, KINDA_SMALL_NUMBER))
					{
						MutableSoil->Variants[0].Tint = DryTint;
					}
				}
				if (MutableSoil->Variants.IsValidIndex(1))
				{
					if (MutableSoil->Variants[1].MaterialOverride.ToSoftObjectPath() != BasicMat.ToSoftObjectPath())
					{
						MutableSoil->Variants[1].MaterialOverride = BasicMat;
					}
					if (!MutableSoil->Variants[1].Tint.Equals(WetTint, KINDA_SMALL_NUMBER))
					{
						MutableSoil->Variants[1].Tint = WetTint;
					}
				}
			}
		}

		if (!bHasAuthority || !World) return;

		for (TActorIterator<AParcelRuntimeActor> It(World); It; ++It)
		{
			AParcelRuntimeActor* Parcel = *It;
			if (!IsValid(Parcel)) continue;

			FParcelDefinition Def = Parcel->GetParcelDefinition();
			const bool bIsParcel1A = Parcel->GetName().Contains(TEXT("Parcel_1A"))
				|| Def.ParcelPersistentId == FName(TEXT("Parcel_1A_Persistent"))
				|| Def.DisplayName.ToString().Contains(TEXT("1A-"))
				|| FVector::DistSquared2D(Parcel->GetActorLocation(), FVector(-4500.0f, -3500.0f, 0.0f)) <= FMath::Square(100.0f);
			if (bIsParcel1A && Def.BudgetLimit == 30)
			{
				Def.BudgetLimit = 200;
				Parcel->SetParcelDefinition(Def);

				FParcelRuntimeState RuntimeState = Parcel->GetRuntimeState();
				RuntimeState.BudgetTotal = 200;
				RuntimeState.BudgetRemaining = 200;
				Parcel->SetRuntimeState(RuntimeState);
				Parcel->ForceNetUpdate();
			}
		}

		// Shift BuildStation_Zone1 cleanly outside Parcel_1A SE corner (-3000, -5000, 0) -> (-2840, -5040, 0)
		for (TActorIterator<AHB_BuildStationActor> It(World); It; ++It)
		{
			AHB_BuildStationActor* Station = *It;
			if (!IsValid(Station)) continue;
			const bool bIsZone1Station = Station->GetName().Contains(TEXT("BuildStation_Zone1"))
				|| FVector::DistSquared2D(Station->GetActorLocation(), FVector(-3000.0f, -5000.0f, 0.0f)) <= FMath::Square(100.0f);
			if (bIsZone1Station)
			{
				Station->SetActorLocation(FVector(-2840.0f, -5040.0f, 0.0f));
			}
		}

		// Tag Wild Mushroom soils in Zone 4 Sub-zone D before AdoptPrePlacedParcelObjects runs
		for (TActorIterator<AHBF_SoilActor> It(World); It; ++It)
		{
			AHBF_SoilActor* Soil = *It;
			if (IsValid(Soil) && Soil->GetName().Contains(TEXT("Wild")))
			{
				Soil->Tags.AddUnique(FName(TEXT("WildSpawn")));
			}
		}

		// Shift Signboards 1/3/4/6 outside parcel triggers & update Signboard 2/3/4/6 instructions
		for (TActorIterator<AHB_DemoSignboardActor> It(World); It; ++It)
		{
			AHB_DemoSignboardActor* Sign = *It;
			if (!IsValid(Sign)) continue;

			const FString SignName = Sign->GetName();
			bool bDirtyVisual = false;

			if (SignName.Contains(TEXT("Signboard_Zone1"))
				|| FVector::DistSquared2D(Sign->GetActorLocation(), FVector(-2800.0f, -4800.0f, 0.0f)) <= FMath::Square(80.0f))
			{
				Sign->SetActorLocation(FVector(-2520.0f, -4750.0f, 0.0f));
			}
			else if (SignName.Contains(TEXT("Signboard_Zone2"))
				|| Sign->ZoneTitle.ToString().Contains(TEXT("展区 2")))
			{
				auto ReplaceGWithV = [&bDirtyVisual](TArray<FText>& Lines)
				{
					for (FText& Line : Lines)
					{
						const FString Str = Line.ToString();
						if (Str.Contains(TEXT("[G]")))
						{
							Line = FText::FromString(Str.Replace(TEXT("[G]"), TEXT("[V]")));
							bDirtyVisual = true;
						}
					}
				};
				ReplaceGWithV(Sign->ExecutionSteps);
				ReplaceGWithV(Sign->ExpectedResults);
			}
			else if (SignName.Contains(TEXT("Signboard_Zone3"))
				|| Sign->ZoneTitle.ToString().Contains(TEXT("展区 3")))
			{
				Sign->SetActorLocation(FVector(-1200.0f, -1240.0f, 0.0f));
				if (Sign->ExecutionSteps.IsValidIndex(0))
				{
					Sign->ExecutionSteps[0] = FText::FromString(TEXT("统一五级交互顺位 (ClearDead > Harvest > Plant > Fertilize > Water)、播种虚影预览与作物详情观察卡片：按 [Tab] 切换手持 [基础胡萝卜种子]，准星悬停在第 1 排空耕地上；种下胡萝卜后继续悬停已种植的作物。"));
				}
				if (Sign->ExecutionSteps.IsValidIndex(2))
				{
					Sign->ExecutionSteps[2] = FText::FromString(TEXT("浇水、速效肥双倍成长与保水肥跨日留湿测试：切换手持 [普通水壶] 对准耕地按 [F] 浇水（土壤变为深色湿润泥土 VariantBits=1）；按 [Tab] 点击 [推进 +1 天 (春季)]。"));
				}
				if (Sign->ExpectedResults.IsValidIndex(0))
				{
					Sign->ExpectedResults[0] = FText::FromString(TEXT("准星悬停空耕地时自动浮现绿色 Seed Ghost 虚影与 [F] 种植提示，按 [F] 消耗 1 颗种子生成阶段 0 植株；悬停已种下作物时屏幕同步浮现作物 HUD 观察卡片（生长阶段/需水/肥料/剩余寿命），按 [F] 触发对应交互。"));
				}
				if (Sign->ExpectedResults.IsValidIndex(2))
				{
					Sign->ExpectedResults[2] = FText::FromString(TEXT("浇水土壤切换为深色湿润泥土材质；速效肥 1 天直接成熟，保水肥跨日自动保留湿润状态，未施保水肥土壤跨日自动变干。"));
				}
				bDirtyVisual = true;
			}
			else if (SignName.Contains(TEXT("Signboard_Zone4"))
				|| Sign->ZoneTitle.ToString().Contains(TEXT("展区 4")))
			{
				Sign->SetActorLocation(FVector(-200.0f, 1240.0f, 0.0f));
				if (Sign->ExecutionSteps.IsValidIndex(2))
				{
					Sign->ExecutionSteps[2] = FText::FromString(TEXT("蔓延作物 (DA_Plant_PumpkinStem) 九宫格产果与上限测试：在【子区 C 九宫格】正中心耕地种下 [南瓜蔓延藤种子]，周围 8 块地保持空置。重要：每次推进天数前均需确保中心耕地已浇水（或先施 [保水肥] 跨日留湿），共经历 2 个湿润日成熟 -> 第 3 个湿润日向周围蔓延出第 1 个大南瓜；继续保持湿润推进 1 天蔓延第 2 个；摘走其中一个再在湿润日推进 1 天。"));
				}
				if (Sign->ExecutionSteps.IsValidIndex(3))
				{
					Sign->ExecutionSteps[3] = FText::FromString(TEXT("野生作物 (WildSpawnRules) 自然生成与防刷预算/防刷种子测试：在春/秋季每次推进天数时观察【子区 D】（野生蘑菇仅刷新在子区 D 专用空地上）；先按 [B] 进入建造模式再按 [X] 切换拆除模式，拆除野生蘑菇或蔓延出的大南瓜。"));
				}
				if (Sign->ExpectedResults.IsValidIndex(2))
				{
					Sign->ExpectedResults[2] = FText::FromString(TEXT("在连续浇水/保水肥保障的 2 个湿润日后藤蔓成熟，第 3 个湿润日在周围 8 块空耕地中随机 1 块长出成熟独立大南瓜 (DA_Plant_PumpkinFruit)；再过 1 个湿润日长出第 2 个大南瓜（达到 MaxSimultaneousFruits = 2 上限）；摘走后下一个湿润日立刻补齐。"));
				}
				if (Sign->ExpectedResults.IsValidIndex(3))
				{
					Sign->ExpectedResults[3] = FText::FromString(TEXT("仅子区 D 空地上自然长出成熟野生蘑菇（最多同时存活 MaxAlive = 3 株，不会误占展区 3 花盆或子区 C 九宫格）；[B] -> [X] 拆除野生作物/蔓延果实带有 bSystemSpawned=true，绝不退还任何种子，也不会错误增加地皮预算。"));
				}
				bDirtyVisual = true;
			}
			else if (SignName.Contains(TEXT("Signboard_Zone6"))
				|| Sign->ZoneTitle.ToString().Contains(TEXT("展区 6")))
			{
				Sign->SetActorLocation(FVector(2240.0f, 3500.0f, 0.0f));
				if (Sign->ExecutionSteps.IsValidIndex(0))
				{
					Sign->ExecutionSteps[0] = FText::FromString(TEXT("三合一全状态存档与两阶段恢复 (Two-Pass Restore) 测试：按 [Tab] 在模块五点击 [💾 保存全部到 Slot_Demo]；按 [B] 进入建造模式再按 [X] 拆除场上的桌子、拔掉作物、取消模板订单；点击 [📂 从 Slot_Demo 读取并恢复全部]。"));
				}
				if (Sign->ExpectedResults.IsValidIndex(1))
				{
					Sign->ExpectedResults[1] = FText::FromString(TEXT("总控台日志窗口输出完整诊断：跳过损坏记录=2（空 AssetId 与超界坐标 99999999）、重映射重复ObjectId=1、修复非法变换=2、丢弃未解析AssetId=1、剩余合法对象=4，地皮正常加载无崩溃。"));
				}
				if (Sign->ExpectedResults.IsValidIndex(2))
				{
					Sign->ExpectedResults[2] = FText::FromString(TEXT("重放请求命中服务端缓存 (bFromCache=true)，绝不重复生成物体或二次扣除预算；连发 30 条请求约前 20 条到达权威，第 21~30 条被限流闸门拦截并返回 Too many build requests; please slow down.。"));
				}
				bDirtyVisual = true;
			}

			if (bDirtyVisual) Sign->RefreshVisualDisplay();
		}

		// Spawn non-blocking Zone 4 Greenhouse Frame around (-1000, 2500) if missing on legacy map
		{
			bool bHasGreenhouseFrame = false;
			for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
			{
				if (IsValid(*It) && It->GetName().Contains(TEXT("Greenhouse_Canopy")))
				{
					bHasGreenhouseFrame = true;
					break;
				}
			}
			if (!bHasGreenhouseFrame)
			{
				UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
				UMaterialInterface* CanopyMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/M_LegalPreview.M_LegalPreview"));
				if (CubeMesh)
				{
					struct FGreenhousePartSpec
					{
						const TCHAR* Name;
						FVector Location;
						FVector Scale;
						bool bIsCanopy;
					};
					static const FGreenhousePartSpec Parts[] = {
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
					for (const FGreenhousePartSpec& Spec : Parts)
					{
						FActorSpawnParameters SP;
						SP.Name = FName(Spec.Name);
						SP.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Requested;
						SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
						AStaticMeshActor* Part = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Spec.Location, FRotator::ZeroRotator, SP);
						if (!Part) continue;
						if (UStaticMeshComponent* SMC = Part->GetStaticMeshComponent())
						{
							SMC->SetMobility(EComponentMobility::Movable);
							SMC->SetStaticMesh(CubeMesh);
							if (Spec.bIsCanopy && CanopyMat) SMC->SetMaterial(0, CanopyMat);
							SMC->SetWorldScale3D(Spec.Scale);
							SMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
							SMC->SetCollisionProfileName(TEXT("NoCollision"));
							SMC->SetCastShadow(false);
						}
						Part->SetReplicates(false);
					}
				}
			}
		}

		for (TActorIterator<AHB_PlacedWall> It(World); It; ++It)
		{
			AHB_PlacedWall* Wall = *It;
			if (!IsValid(Wall)) continue;

			if (Wall->GetActorLocation().Equals(FVector(-4690.0f, 3500.0f, 20.0f), 5.0f)
				&& FMath::IsNearlyEqual(FMath::UnwindDegrees(Wall->GetActorRotation().Yaw), -90.0f, 2.0f))
			{
				Wall->SetActorRotation(FRotator(0.0f, 90.0f, 0.0f));
				if (UHB_SnapProviderComponent* SnapProv = Wall->FindComponentByClass<UHB_SnapProviderComponent>())
				{
					SnapProv->RefreshRegistration();
				}
			}
		}
	}
}

AHB_DemoGameMode::AHB_DemoGameMode()
{
	DefaultPawnClass = AHB_DemoCharacter::StaticClass();
	PlayerControllerClass = AHB_DemoPlayerController::StaticClass();
}

void AHB_DemoGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	EnsureDemoEnvironmentLighting(GetWorld());

	Super::InitGame(MapName, Options, ErrorMessage);

	PreviousInventoryAdapter = FHB_BridgeRegistry::GetRegisteredInventoryAdapter(this);
	PreviousInteractionAdapter = FHB_BridgeRegistry::GetRegisteredInteractionAdapter(this);

	StatefulAdapter = FHB_DemoStatefulAdapter::Create(this);
	FHB_BridgeRegistry::RegisterInventoryAdapter(StatefulAdapter, this);
	FHB_BridgeRegistry::RegisterInteractionAdapter(StatefulAdapter, this);

	if (UHB_BuildAuthorityService* Auth = UHB_BuildAuthorityService::Get(this))
	{
		Auth->SetWorldPlacementBudgetCostOverride(10);
	}

	if (UHB_BuildAssetRegistry* AssetReg = UHB_BuildAssetRegistry::Get(this))
	{
		PreviousPreferredAssetPrefix = AssetReg->GetPreferredAssetPathPrefix();
		bSavedAssetPrefix = true;
		AssetReg->SetPreferredAssetPathPrefix(TEXT("/HomelandBuilder/HomelandBuilderLevel/"));
		AssetReg->RebuildIndex();
	}
	if (UHBT_TemplateRegistry* TemplateReg = UHBT_TemplateRegistry::Get(this))
	{
		TemplateReg->RebuildIndex();
	}
}

void AHB_DemoGameMode::BeginPlay()
{
	Super::BeginPlay();

	UWorld* World = GetWorld();
	if (!World) return;

	if (UHB_BuildAuthorityService* Auth = UHB_BuildAuthorityService::Get(this))
	{
		Auth->SetWorldPlacementBudgetCostOverride(10);
	}

	EnsureDemoEnvironmentLighting(World);

	if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
	{
		if (UHBF_FarmingRegistry* DemoReg = LoadObject<UHBF_FarmingRegistry>(nullptr, TEXT("/HomelandBuilder/HomelandBuilderLevel/Data/Farming/DA_Demo_FarmingRegistry.DA_Demo_FarmingRegistry")))
		{
			FarmSub->SetFarmingRegistry(DemoReg);
		}
	}

	UpgradeLegacyDemoAssetsAndMap(World, this, HasAuthority());
	AdoptPrePlacedParcelObjects();
}

void AHB_DemoGameMode::AdoptPrePlacedParcelObjects()
{
	if (!HasAuthority()) return;
	UWorld* World = GetWorld();
	if (!World) return;

	UHB_SnapRegistry* SnapReg = World->GetSubsystem<UHB_SnapRegistry>();
	UHB_BuildAssetRegistry* AssetReg = UHB_BuildAssetRegistry::Get(this);
	UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>();
	const UHB_BuildAuthorityService* Auth = UHB_BuildAuthorityService::Get(this);
	const int32 BudgetCostPerItem = Auth ? FMath::Max(1, Auth->GetEffectiveBasePlacementBudgetCost()) : 10;

	auto ResolveAssetIdForActor = [](const AHB_PlacedActorBase* Actor) -> FPrimaryAssetId
	{
		if (!Actor) return FPrimaryAssetId();
		if (Actor->IsA<AHB_DemoPedestalTableActor>()) return FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_PedestalTable"));
		if (Actor->IsA<AHB_PlacedTable>()) return FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_Table"));
		if (Actor->IsA<AHB_PlacedTableDecor>()) return FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_TableDecor"));
		if (Actor->IsA<AHB_PlacedFloor>()) return FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_Floor"));
		if (Actor->IsA<AHB_PlacedWall>()) return FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_Wall"));
		if (Actor->IsA<AHB_PlacedWallDecor>()) return FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_WallDecor"));
		if (Actor->IsA<AHB_PlacedCeiling>()) return FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_Ceiling"));
		if (Actor->IsA<AHB_PlacedCeilingDecor>()) return FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_CeilingDecor"));
		if (Actor->IsA<AHB_DemoPlanterBoxActor>()) return FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_PlanterBox_4Slot"));
		if (Actor->IsA<AHB_DemoGoldenSoilActor>()) return FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_SoilTile_Golden"));
		if (Actor->IsA<AHB_DemoGreenhouseSoilActor>()) return FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_SoilTile_Greenhouse"));
		if (Actor->IsA<AHBF_SoilActor>()) return FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_SoilTile_Outdoor"));
		if (Actor->IsA<AHB_DemoStatefulGadgetActor>()) return FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Demo_StatefulBeacon"));
		if (Actor->IsA<AHBF_PlantActor>()) return FPrimaryAssetId(UBuildingAssetDefinition::PrimaryAssetType, TEXT("DA_Plant_Blueberry"));
		return FPrimaryAssetId();
	};

	auto IsAttachmentActor = [](const AHB_PlacedActorBase* Actor) -> bool
	{
		if (!Actor) return false;
		if (Actor->IsA<AHB_PlacedWallDecor>() || Actor->IsA<AHB_PlacedTableDecor>() || Actor->IsA<AHB_PlacedCeilingDecor>() || Actor->IsA<AHBF_PlantActor>()) return true;
		if (const AHBF_SoilActor* Soil = Cast<AHBF_SoilActor>(Actor))
		{
			return Soil->GetName().Contains(TEXT("Pot")) || Soil->GetActorLocation().Z > 25.0f;
		}
		return false;
	};

	TArray<AParcelRuntimeActor*> AllParcels;
	for (TActorIterator<AParcelRuntimeActor> It(World); It; ++It)
	{
		if (IsValid(*It) && It->GetParcelDefinition().ParcelId.IsValid()) AllParcels.Add(*It);
	}

	TMap<AParcelRuntimeActor*, TArray<AHB_PlacedActorBase*>> ActorsByParcel;
	for (TActorIterator<AHB_PlacedActorBase> It(World); It; ++It)
	{
		AHB_PlacedActorBase* Placed = *It;
		if (!IsValid(Placed)) continue;

		if (!Placed->GetPlacedObjectId().IsValid())
		{
			Placed->SetPlacedObjectId(MakeDeterministicPlacedGuid(Placed->GetName()));
		}
		if (UHB_SnapProviderComponent* SnapProv = Placed->FindComponentByClass<UHB_SnapProviderComponent>())
		{
			SnapProv->RefreshRegistration();
		}

		const FVector Loc = Placed->GetActorLocation();
		AParcelRuntimeActor* MatchedParcel = nullptr;
		for (AParcelRuntimeActor* Parcel : AllParcels)
		{
			if (Parcel->GetParcelWorldBounds().ExpandBy(FVector(50.f, 50.f, 500.f)).IsInside(Loc))
			{
				MatchedParcel = Parcel;
				break;
			}
		}
		if (MatchedParcel)
		{
			ActorsByParcel.FindOrAdd(MatchedParcel).Add(Placed);
		}
	}

	struct FCapturedSoilInit
	{
		FGuid ObjectGuid;
		FHBF_SoilData SoilData;
	};
	struct FCapturedPlantInit
	{
		FPlacedObjectId ObjectId;
		FHBF_PlantInstanceData PlantData;
	};
	TArray<FCapturedSoilInit> CapturedSoils;
	TArray<FCapturedPlantInit> CapturedPlants;

	for (TPair<AParcelRuntimeActor*, TArray<AHB_PlacedActorBase*>>& Pair : ActorsByParcel)
	{
		AParcelRuntimeActor* Parcel = Pair.Key;
		TArray<AHB_PlacedActorBase*>& Actors = Pair.Value;
		if (!Parcel || Actors.Num() == 0) continue;

		UHB_BuildReplicationComponent* RepComp = Parcel->GetBuildReplicationComponent();
		if (!RepComp || RepComp->GetItemCount() > 0) continue;

		Actors.Sort([&IsAttachmentActor](const AHB_PlacedActorBase& A, const AHB_PlacedActorBase& B)
		{
			const bool bAttachA = IsAttachmentActor(&A);
			const bool bAttachB = IsAttachmentActor(&B);
			if (bAttachA != bAttachB) return !bAttachA;
			return A.GetName() < B.GetName();
		});

		FBuildLayoutState LayoutState;
		LayoutState.ParcelId = Parcel->GetParcelDefinition().ParcelId;
		LayoutState.Revision = 1;
		const bool bParcelHasBudget = Parcel->GetRuntimeState().BudgetTotal > 0;
		int32 NonPlantObjectCount = 0;

		for (AHB_PlacedActorBase* Actor : Actors)
		{
			const FPrimaryAssetId AssetId = ResolveAssetIdForActor(Actor);
			if (!AssetId.IsValid()) continue;

			FPlacedObjectRecord Record;
			Record.ObjectId = FPlacedObjectId(Actor->GetPlacedObjectId());
			Record.ParcelId = LayoutState.ParcelId;
			Record.AssetId = AssetId;
			Record.Transform.Location = Actor->GetActorLocation();
			Record.Transform.Rotation = Actor->GetActorRotation();
			Record.Transform.Scale3D = Actor->GetActorScale3D();
			Record.Revision = 1;
			Record.RuntimeState = Actor->CaptureRuntimeStateForSave_Implementation();

			if (const AHBF_SoilActor* Soil = Cast<AHBF_SoilActor>(Actor))
			{
				Record.VariantBits = Soil->GetIsWatered() ? 1 : 0;
				if (bParcelHasBudget) Record.Flags |= HB_PlacedObjectFlags::ConsumedParcelBudget;
				++NonPlantObjectCount;

				FCapturedSoilInit SoilInit;
				SoilInit.ObjectGuid = Record.ObjectId.Value;
				SoilInit.SoilData.bIsWatered = Soil->GetIsWatered();
				SoilInit.SoilData.bIsOutdoor = Soil->GetIsOutdoor();
				SoilInit.SoilData.WateringCanTag = Soil->GetWateringCanTag();
				SoilInit.SoilData.OwningObjectId = Record.ObjectId;
				SoilInit.SoilData.OwningParcel = LayoutState.ParcelId;
				if (Soil->GetName().Contains(TEXT("Soil_Zone6_Fixture")))
				{
					SoilInit.SoilData.ActiveFertilizerTag = HB_DemoTags::Fertilizer::Speed.GetTag();
					SoilInit.SoilData.FertilizerDaysRemaining = 3;
				}
				CapturedSoils.Add(SoilInit);
			}
			else if (Actor->IsA<AHBF_PlantActor>())
			{
				Record.VariantBits = HBF_CropVariantFlags::Pack(1, false, false, EHBF_Season::Spring);
			}
			else
			{
				Record.VariantBits = Actor->GetCachedVariantBits();
				if (bParcelHasBudget) Record.Flags |= HB_PlacedObjectFlags::ConsumedParcelBudget;
				++NonPlantObjectCount;
			}

			if (SnapReg && IsAttachmentActor(Actor))
			{
				FHB_SnapSocketHandle FoundSocket;
				FTransform UnusedT;
				bool bMatchedSocket = false;

				if (AssetReg)
				{
					if (const UBuildingAssetDefinition* Def = AssetReg->FindAssetDefinition(AssetId))
					{
						for (UBuildPlacementRuleBase* Rule : Def->PlacementRules)
						{
							if (const UHB_Rule_RequireSnap* RequireSnap = Cast<UHB_Rule_RequireSnap>(Rule))
							{
								const float MinSearchDist = Actor->IsA<AHB_PlacedCeiling>() ? 350.0f : 100.0f;
								if (SnapReg->FindCompatibleFreeSocket(
									Record.Transform.Location,
									RequireSnap->AttachDirection,
									RequireSnap->RequiredSocketCategoryTag,
									FMath::Max(MinSearchDist, RequireSnap->SearchDistance),
									Record.ObjectId,
									FoundSocket,
									UnusedT))
								{
									bMatchedSocket = true;
									break;
								}
							}
						}
					}
				}

				if (!bMatchedSocket && Actor->IsA<AHBF_PlantActor>())
				{
					bMatchedSocket = SnapReg->FindCompatibleFreeSocket(
						Record.Transform.Location,
						EHB_AttachDirection::Down,
						HB_Tags::Surface::Soil,
						100.0f,
						Record.ObjectId,
						FoundSocket,
						UnusedT);
				}
				else if (!bMatchedSocket && Actor->IsA<AHBF_SoilActor>())
				{
					bMatchedSocket = SnapReg->FindCompatibleFreeSocket(
						Record.Transform.Location,
						EHB_AttachDirection::Down,
						HB_Tags::Surface::Table,
						100.0f,
						Record.ObjectId,
						FoundSocket,
						UnusedT);
				}

				if (bMatchedSocket && FoundSocket.IsValid())
				{
					Record.AttachedSocketHandle = FoundSocket;
					SnapReg->OccupySocket(FoundSocket, Record.ObjectId);
				}

				if (Actor->IsA<AHBF_PlantActor>())
				{
					FCapturedPlantInit PlantInit;
					PlantInit.ObjectId = Record.ObjectId;
					PlantInit.PlantData.DaysGrown = 1;
					PlantInit.PlantData.bIsDead = false;
					PlantInit.PlantData.bIsReadyToHarvest = false;
					PlantInit.PlantData.OwningObjectId = Record.ObjectId;
					PlantInit.PlantData.OwningParcel = LayoutState.ParcelId;
					PlantInit.PlantData.AssetId = AssetId;
					PlantInit.PlantData.OwningProviderId = FoundSocket.ProviderId;
					CapturedPlants.Add(PlantInit);
				}
			}

			LayoutState.PlacedObjects.Add(MoveTemp(Record));
		}

		// Destroy raw level-placed template copies BEFORE SetLayoutState spawns the authoritative layout actors
		for (AHB_PlacedActorBase* RawActor : Actors)
		{
			if (IsValid(RawActor)) RawActor->Destroy();
		}

		if (LayoutState.PlacedObjects.Num() > 0)
		{
			Parcel->SetLayoutState(LayoutState);

			FParcelRuntimeState RuntimeState = Parcel->GetRuntimeState();
			if (RuntimeState.BudgetTotal > 0)
			{
				RuntimeState.BudgetRemaining = FMath::Max(0, RuntimeState.BudgetTotal - (NonPlantObjectCount * BudgetCostPerItem));
			}
			RuntimeState.Revision = LayoutState.Revision;
			Parcel->SetRuntimeState(RuntimeState);

			UHB_BuildAuthorityService::RestoreSocketsAndOccupancyForLayout(World, LayoutState.PlacedObjects);
		}
	}

	if (FarmSub)
	{
		for (const FCapturedSoilInit& SoilInit : CapturedSoils)
		{
			FarmSub->SetSoilData(SoilInit.ObjectGuid, SoilInit.SoilData);
		}
		for (const FCapturedPlantInit& PlantInit : CapturedPlants)
		{
			FarmSub->SetPlantData(PlantInit.ObjectId, PlantInit.PlantData);
		}

		// Also register any standalone soil placed outside all parcels (e.g. Showroom Soil)
		for (TActorIterator<AHBF_SoilActor> It(World); It; ++It)
		{
			AHBF_SoilActor* Soil = *It;
			if (!IsValid(Soil) || !Soil->GetPlacedObjectId().IsValid()) continue;
			FHBF_SoilData ExistingData;
			if (FarmSub->GetSoilData(Soil->GetPlacedObjectId(), ExistingData) && ExistingData.OwningParcel.IsValid()) continue;

			ExistingData.bIsWatered = Soil->GetIsWatered();
			ExistingData.bIsOutdoor = Soil->GetIsOutdoor();
			ExistingData.WateringCanTag = Soil->GetWateringCanTag();
			ExistingData.OwningObjectId = FPlacedObjectId(Soil->GetPlacedObjectId());
			FarmSub->SetSoilData(Soil->GetPlacedObjectId(), ExistingData);
		}
	}
}

void AHB_DemoGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (StatefulAdapter.IsValid())
	{
		const bool bOwnsInv = (FHB_BridgeRegistry::GetRegisteredInventoryAdapter(this) == StatefulAdapter);
		const bool bOwnsInt = (FHB_BridgeRegistry::GetRegisteredInteractionAdapter(this) == StatefulAdapter);
		FHB_BridgeRegistry::UnregisterInventoryAdapterIfMatches(StatefulAdapter, this);
		FHB_BridgeRegistry::UnregisterInteractionAdapterIfMatches(StatefulAdapter, this);

		if (bOwnsInv && PreviousInventoryAdapter.IsValid())
		{
			FHB_BridgeRegistry::RegisterInventoryAdapter(PreviousInventoryAdapter, this);
		}
		if (bOwnsInt && PreviousInteractionAdapter.IsValid())
		{
			FHB_BridgeRegistry::RegisterInteractionAdapter(PreviousInteractionAdapter, this);
		}

		FHB_DemoStatefulAdapter::ClearActiveInstanceIfMatches(StatefulAdapter, this);
		StatefulAdapter.Reset();
	}

	PreviousInventoryAdapter.Reset();
	PreviousInteractionAdapter.Reset();

	if (UHB_BuildAuthorityService* Auth = UHB_BuildAuthorityService::Get(this))
	{
		Auth->SetWorldPlacementBudgetCostOverride(-1);
	}

	if (bSavedAssetPrefix)
	{
		bSavedAssetPrefix = false;
		if (UHB_BuildAssetRegistry* AssetReg = UHB_BuildAssetRegistry::Get(this))
		{
			AssetReg->SetPreferredAssetPathPrefix(PreviousPreferredAssetPrefix);
			AssetReg->RebuildIndex();
		}
	}

	Super::EndPlay(EndPlayReason);
}
