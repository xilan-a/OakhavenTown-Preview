// Copyright @Cooker Dev / NormalInventory

#include "Framework/NI_DemoPlayerController.h"
#include "Framework/NI_DemoCharacter.h"
#include "Framework/NI_DemoGameMode.h"
#include "UI/NI_DemoControlCenterWidget.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/ActorComponent.h"
#include "Blueprint/UserWidget.h"
#include "UI/NI_HotbarWidget.h"
#include "UI/NI_InventoryBaseWidget.h"
#include "Components/InputComponent.h"
#include "GameFramework/Pawn.h"
#include "UObject/ConstructorHelpers.h"
#include "Actors/NI_ItemBaseActor.h"
#include "Actors/NI_InventoryInteractableActor.h"
#include "Actors/NI_InventoryInteractionComponent.h"
#include "Components/NI_ItemComponent.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Engine/HitResult.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "Types/NI_GameplayTags.h"
#include "Data/NI_ItemDefinition.h"
#include "Types/NI_ItemFragment.h"
#include "Data/NI_InventoryItem.h"
#include "SaveGame/NI_SaveGame.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "EngineUtils.h"
#include "Engine/NetConnection.h"
#include "Engine/DirectionalLight.h"
#include "Components/DirectionalLightComponent.h"
#include "Engine/SkyLight.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/PointLight.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "Components/MeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Actors/NI_DemoStationSignActor.h"
#include "Components/NI_HighLightStaticMesh.h"
#include "Data/EI_InteractionKey.h"
#include "Settings/EI_InteractionSettings.h"
#include "Net/UnrealNetwork.h"

namespace
{
	FLinearColor ResolvePickupColorForTag(const FGameplayTag& ItemTag)
	{
		const FString TagStr = ItemTag.ToString();
		if (TagStr.Contains(TEXT("Potions.Red"))) return FLinearColor(0.88f, 0.12f, 0.16f, 1.0f);
		if (TagStr.Contains(TEXT("Potions.Blue"))) return FLinearColor(0.12f, 0.44f, 0.95f, 1.0f);
		if (TagStr.Contains(TEXT("Potions.Shrink"))) return FLinearColor(0.58f, 0.18f, 0.88f, 1.0f);
		if (TagStr.Contains(TEXT("Materials.Seed"))) return FLinearColor(0.18f, 0.72f, 0.24f, 1.0f);
		if (TagStr.Contains(TEXT("FireFernFruit"))) return FLinearColor(0.95f, 0.32f, 0.08f, 1.0f);
		if (TagStr.Contains(TEXT("LuminDaisy"))) return FLinearColor(0.98f, 0.84f, 0.16f, 1.0f);
		if (TagStr.Contains(TEXT("WateringCan"))) return FLinearColor(0.16f, 0.68f, 0.78f, 1.0f);
		if (TagStr.Contains(TEXT("Torch"))) return FLinearColor(0.82f, 0.46f, 0.12f, 1.0f);
		if (TagStr.Contains(TEXT("Weapons")) || TagStr.Contains(TEXT("Scorch"))) return FLinearColor(0.92f, 0.22f, 0.08f, 1.0f);
		if (TagStr.Contains(TEXT("BuyOnly"))) return FLinearColor(0.15f, 0.76f, 0.65f, 1.0f);
		if (TagStr.Contains(TEXT("SellOnlyGold"))) return FLinearColor(0.98f, 0.76f, 0.12f, 1.0f);
		if (TagStr.Contains(TEXT("Relic"))) return FLinearColor(0.65f, 0.22f, 0.92f, 1.0f);
		if (TagStr.Contains(TEXT("Container"))) return FLinearColor(0.58f, 0.38f, 0.18f, 1.0f);
		if (TagStr.Contains(TEXT("TestFurniture"))) return FLinearColor(0.48f, 0.30f, 0.16f, 1.0f);
		return FLinearColor(0.35f, 0.62f, 0.88f, 1.0f);
	}

	UMaterialInstanceDynamic* CreateSurfaceMID(UObject* Outer, UMaterialInterface* BaseMat, const FLinearColor& Color, float Roughness = 0.55f, float Metallic = 0.05f)
	{
		if (!IsValid(BaseMat) || !IsValid(Outer)) return nullptr;
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, Outer);
		if (!IsValid(MID)) return nullptr;
		MID->SetVectorParameterValue(TEXT("BaseColor"), Color);
		MID->SetVectorParameterValue(TEXT("Color"), Color);
		MID->SetVectorParameterValue(TEXT("Tint"), Color);
		MID->SetScalarParameterValue(TEXT("Roughness"), Roughness);
		MID->SetScalarParameterValue(TEXT("Metallic"), Metallic);
		return MID;
	}

	bool NeedsDemoMaterialUpgrade(const UMeshComponent* MeshComp)
	{
		if (!IsValid(MeshComp)) return false;
		UMaterialInterface* Mat0 = MeshComp->GetMaterial(0);
		if (!IsValid(Mat0)) return true;
		if (Mat0->IsA<UMaterialInstanceDynamic>()) return false;
		const FString Path = Mat0->GetPathName();
		return Path.Contains(TEXT("BasicShapeMaterial")) || Path.Contains(TEXT("WorldGridMaterial")) || Path.Contains(TEXT("DefaultMaterial"));
	}

	void StylePickupActorMesh(ANI_ItemBaseActor* PickupActor, UMaterialInterface* ColorBaseMat)
	{
		if (!IsValid(PickupActor) || !IsValid(ColorBaseMat)) return;
		UNI_HighLightStaticMesh* ItemMesh = PickupActor->GetItemMesh();
		if (!NeedsDemoMaterialUpgrade(ItemMesh)) return;

		FGameplayTag ItemTag;
		if (const UNI_ItemComponent* ItemComp = PickupActor->GetItemComponent())
		{
			ItemTag = ItemComp->GetItemManifest().GetItemTypeTag();
		}
		FLinearColor BaseColor = ResolvePickupColorForTag(ItemTag);

		// Zone A 的 6 个品质种子球体按品质赋予略微递进的色泽并保留鲜明对比，便于观察描边
		switch (PickupActor->GetHighlightQuality())
		{
		case ENI_ItemQuality::Uncommon: BaseColor = FLinearColor(0.16f, 0.78f, 0.28f, 1.0f); break;
		case ENI_ItemQuality::Rare: BaseColor = FLinearColor(0.16f, 0.48f, 0.92f, 1.0f); break;
		case ENI_ItemQuality::Epic: BaseColor = FLinearColor(0.58f, 0.20f, 0.88f, 1.0f); break;
		case ENI_ItemQuality::Legendary: BaseColor = FLinearColor(0.92f, 0.48f, 0.08f, 1.0f); break;
		case ENI_ItemQuality::Mythic: BaseColor = FLinearColor(0.88f, 0.12f, 0.16f, 1.0f); break;
		default: break;
		}

		if (UMaterialInstanceDynamic* MID = CreateSurfaceMID(PickupActor, ColorBaseMat, BaseColor, 0.32f, 0.15f))
		{
			ItemMesh->SetMaterial(0, MID);
		}
	}

	void EnsureDemoSceneMaterials(UWorld* World)
	{
		if (!IsValid(World) || World->GetNetMode() == NM_DedicatedServer) return;

		UMaterialInterface* ColorSurfaceMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/NormalInventory/Art/Materials/M_NI_ColorSurface.M_NI_ColorSurface"));
		if (!IsValid(ColorSurfaceMat))
		{
			ColorSurfaceMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		}
		UMaterialInterface* FloorTilesMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/NormalInventory/Art/Materials/MI_Bathroom_Floor_Tiles.MI_Bathroom_Floor_Tiles"));
		UMaterialInterface* WoodFloorMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/NormalInventory/Art/Materials/MI_Wood_Floor.MI_Wood_Floor"));
		UMaterialInterface* WallTileMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/NormalInventory/Art/Materials/MI_Walls_Tile.MI_Walls_Tile"));
		UMaterialInterface* WoodTableMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/NormalInventory/Art/Materials/MM_Wood_03.MM_Wood_03"));

		for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
		{
			AStaticMeshActor* SMA = *It;
			if (!IsValid(SMA)) continue;
			UStaticMeshComponent* SMC = SMA->GetStaticMeshComponent();
			if (!NeedsDemoMaterialUpgrade(SMC)) continue;

			const FString Name = SMA->GetName();
			if (Name.Contains(TEXT("Floor_Main")) && IsValid(FloorTilesMat))
			{
				SMC->SetMaterial(0, FloorTilesMat);
			}
			else if ((Name.Contains(TEXT("Corridor_Runner")) || Name.Contains(TEXT("Floor_EntrancePlaza"))) && IsValid(WoodFloorMat))
			{
				SMC->SetMaterial(0, WoodFloorMat);
			}
			else if (Name.Contains(TEXT("Wall_ZoneF_LOS")) && IsValid(ColorSurfaceMat))
			{
				if (UMaterialInstanceDynamic* MID = CreateSurfaceMID(SMA, ColorSurfaceMat, FLinearColor(0.62f, 0.26f, 0.18f, 1.0f), 0.6f, 0.05f))
				{
					SMC->SetMaterial(0, MID);
				}
			}
			else if (Name.Contains(TEXT("Wall_")) && IsValid(WallTileMat))
			{
				SMC->SetMaterial(0, WallTileMat);
			}
			else if (Name.Contains(TEXT("Table_")))
			{
				if (IsValid(WoodTableMat))
				{
					SMC->SetMaterial(0, WoodTableMat);
				}
				else if (UMaterialInstanceDynamic* MID = CreateSurfaceMID(SMA, ColorSurfaceMat, FLinearColor(0.36f, 0.22f, 0.12f, 1.0f), 0.50f, 0.05f))
				{
					SMC->SetMaterial(0, MID);
				}
			}
			else if (Name.Contains(TEXT("Carpet_Zone")) && IsValid(ColorSurfaceMat))
			{
				FLinearColor CarpetColor(0.18f, 0.24f, 0.34f, 1.0f);
				if (Name.Contains(TEXT("ZoneA"))) CarpetColor = FLinearColor(0.10f, 0.28f, 0.16f, 1.0f);
				else if (Name.Contains(TEXT("ZoneB"))) CarpetColor = FLinearColor(0.10f, 0.22f, 0.38f, 1.0f);
				else if (Name.Contains(TEXT("ZoneC"))) CarpetColor = FLinearColor(0.08f, 0.30f, 0.22f, 1.0f);
				else if (Name.Contains(TEXT("ZoneD"))) CarpetColor = FLinearColor(0.36f, 0.16f, 0.08f, 1.0f);
				else if (Name.Contains(TEXT("ZoneE"))) CarpetColor = FLinearColor(0.24f, 0.12f, 0.36f, 1.0f);
				else if (Name.Contains(TEXT("ZoneF"))) CarpetColor = FLinearColor(0.08f, 0.20f, 0.38f, 1.0f);
				else if (Name.Contains(TEXT("ZoneG"))) CarpetColor = FLinearColor(0.36f, 0.26f, 0.08f, 1.0f);
				else if (Name.Contains(TEXT("ZoneH"))) CarpetColor = FLinearColor(0.10f, 0.30f, 0.18f, 1.0f);

				if (UMaterialInstanceDynamic* MID = CreateSurfaceMID(SMA, ColorSurfaceMat, CarpetColor, 0.85f, 0.0f))
				{
					SMC->SetMaterial(0, MID);
				}
			}
		}

		for (TActorIterator<ANI_DemoStationSignActor> It(World); It; ++It)
		{
			ANI_DemoStationSignActor* SignActor = *It;
			if (!IsValid(SignActor) || !IsValid(ColorSurfaceMat)) continue;
			if (NeedsDemoMaterialUpgrade(SignActor->BaseMeshComponent))
			{
				if (UMaterialInstanceDynamic* MID = CreateSurfaceMID(SignActor, ColorSurfaceMat, FLinearColor(0.12f, 0.14f, 0.18f, 1.0f), 0.40f, 0.45f))
				{
					SignActor->BaseMeshComponent->SetMaterial(0, MID);
				}
			}
			if (NeedsDemoMaterialUpgrade(SignActor->BackingBoardMesh))
			{
				if (UMaterialInstanceDynamic* MID = CreateSurfaceMID(SignActor, ColorSurfaceMat, FLinearColor(0.05f, 0.07f, 0.10f, 1.0f), 0.35f, 0.30f))
				{
					SignActor->BackingBoardMesh->SetMaterial(0, MID);
				}
			}
		}

		for (TActorIterator<ANI_InventoryInteractableActor> It(World); It; ++It)
		{
			ANI_InventoryInteractableActor* ContainerActor = *It;
			if (!IsValid(ContainerActor) || !IsValid(ColorSurfaceMat)) continue;
			UStaticMeshComponent* DisplayMesh = ContainerActor->GetDisplayMesh();
			if (!NeedsDemoMaterialUpgrade(DisplayMesh)) continue;

			const UNI_InventoryBaseComponent* InvComp = ContainerActor->GetInventoryComponent();
			const bool bIsShop = IsValid(InvComp) && InvComp->IsShopInventory();
			const FLinearColor BoxColor = bIsShop
				? FLinearColor(0.76f, 0.54f, 0.12f, 1.0f)
				: FLinearColor(0.16f, 0.42f, 0.56f, 1.0f);
			if (UMaterialInstanceDynamic* MID = CreateSurfaceMID(ContainerActor, ColorSurfaceMat, BoxColor, 0.35f, 0.35f))
			{
				DisplayMesh->SetMaterial(0, MID);
			}
		}

		for (TActorIterator<ANI_ItemBaseActor> It(World); It; ++It)
		{
			StylePickupActorMesh(*It, ColorSurfaceMat);
		}
	}

	void EnsureDemoWorldLighting(UWorld* World)
	{
		if (!IsValid(World)) return;

		for (TActorIterator<ADirectionalLight> It(World); It; ++It)
		{
			ADirectionalLight* DirLight = *It;
			if (!IsValid(DirLight)) continue;
			DirLight->SetEnabled(true);
			DirLight->SetActorHiddenInGame(false);
			if (FMath::Abs(DirLight->GetActorRotation().Pitch) > 75.0f)
			{
				DirLight->SetActorRotation(FRotator(-48.0f, -55.0f, 0.0f));
			}
			if (UDirectionalLightComponent* DirComp = Cast<UDirectionalLightComponent>(DirLight->GetLightComponent()))
			{
				DirComp->SetMobility(EComponentMobility::Movable);
				DirComp->bAffectsWorld = true;
				DirComp->SetIntensity(10.0f);
				DirComp->SetIndirectLightingIntensity(2.0f);
				DirComp->SetAtmosphereSunLight(true);
				DirComp->SetVisibility(true);
				DirComp->SetActive(true);
				DirComp->ReregisterComponent();
			}
		}

		for (TActorIterator<ASkyAtmosphere> It(World); It; ++It)
		{
			ASkyAtmosphere* SkyAtmos = *It;
			if (!IsValid(SkyAtmos)) continue;
			SkyAtmos->SetActorHiddenInGame(false);
			if (USkyAtmosphereComponent* AtmosComp = SkyAtmos->GetComponent())
			{
				AtmosComp->SetVisibility(true);
				AtmosComp->SetActive(true);
				AtmosComp->ReregisterComponent();
			}
		}

		for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
		{
			AExponentialHeightFog* Fog = *It;
			if (!IsValid(Fog)) continue;
			Fog->SetActorHiddenInGame(false);
			if (UExponentialHeightFogComponent* FogComp = Fog->GetComponent())
			{
				FogComp->SetVisibility(true);
				FogComp->SetActive(true);
				FogComp->ReregisterComponent();
			}
		}

		for (TActorIterator<ASkyLight> It(World); It; ++It)
		{
			ASkyLight* SkyLight = *It;
			if (!IsValid(SkyLight)) continue;
			SkyLight->SetActorHiddenInGame(false);
			if (USkyLightComponent* SkyComp = SkyLight->GetLightComponent())
			{
				SkyComp->SetMobility(EComponentMobility::Movable);
				SkyComp->bAffectsWorld = true;
				SkyComp->bLowerHemisphereIsBlack = false;
				SkyComp->LowerHemisphereColor = FLinearColor(0.24f, 0.27f, 0.32f, 1.0f);
				SkyComp->SetIntensity(2.8f);
				SkyComp->SetIndirectLightingIntensity(2.0f);
				SkyComp->SetRealTimeCapture(true);
				SkyComp->SetVisibility(true);
				SkyComp->SetActive(true);
				SkyComp->ReregisterComponent();
				SkyComp->RecaptureSky();
			}
		}

		int32 ExistingPointLights = 0;
		for (TActorIterator<APointLight> It(World); It; ++It)
		{
			++ExistingPointLights;
		}
		if (ExistingPointLights == 0)
		{
			static const FVector FillLightPositions[] = {
				FVector(0.0f, 0.0f, 420.0f),
				FVector(0.0f, 1500.0f, 420.0f),
				FVector(0.0f, 3000.0f, 420.0f),
				FVector(0.0f, 4500.0f, 420.0f),
				FVector(0.0f, 6000.0f, 420.0f),
				FVector(0.0f, 7500.0f, 420.0f),
				FVector(-1350.0f, 1000.0f, 360.0f),
				FVector(1350.0f, 1000.0f, 360.0f),
				FVector(-1350.0f, 3000.0f, 360.0f),
				FVector(1350.0f, 3000.0f, 360.0f),
				FVector(-1350.0f, 5000.0f, 360.0f),
				FVector(1350.0f, 5000.0f, 360.0f),
				FVector(-1350.0f, 7000.0f, 360.0f),
				FVector(1350.0f, 7000.0f, 360.0f)
			};
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			for (const FVector& Pos : FillLightPositions)
			{
				if (APointLight* FillLight = World->SpawnActor<APointLight>(Pos, FRotator::ZeroRotator, SpawnParams))
				{
					FillLight->SetReplicates(false);
					FillLight->SetEnabled(true);
					if (UPointLightComponent* PtComp = FillLight->PointLightComponent)
					{
						PtComp->SetMobility(EComponentMobility::Movable);
						PtComp->bUseInverseSquaredFalloff = false;
						PtComp->SetLightFalloffExponent(2.0f);
						PtComp->SetIntensity(3.4f);
						PtComp->SetAttenuationRadius(2300.0f);
						PtComp->SetLightColor(FLinearColor(1.0f, 0.97f, 0.92f, 1.0f));
						PtComp->SetCastShadows(false);
						PtComp->SetVisibility(true);
						PtComp->SetActive(true);
					}
				}
			}
		}
	}
}

ANI_DemoPlayerController::ANI_DemoPlayerController()
{
	ControlCenterWidgetClass = TSoftClassPtr<UNI_DemoControlCenterWidget>(FSoftObjectPath(TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_ControlCenter.WBP_NI_Demo_ControlCenter_C")));

	MainInventory = CreateDefaultSubobject<UNI_InventoryBaseComponent>(TEXT("MainInventory"));
	MainInventory->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	MainInventory->SetAutoResolveTarget(true);
	MainInventory->SetAllowNestedContainers(true);
	MainInventory->SetPersistentInventoryId(TEXT("Demo_Player_Main"));

	if (FProperty* Prop = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("InitialSlotCount")))
	{
		*Prop->ContainerPtrToValuePtr<int32>(MainInventory) = 20;
	}
	if (FProperty* Prop = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("MinSlotCount")))
	{
		*Prop->ContainerPtrToValuePtr<int32>(MainInventory) = 5;
	}
	if (FProperty* Prop = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("MaxSlotCount")))
	{
		*Prop->ContainerPtrToValuePtr<int32>(MainInventory) = 40;
	}
	if (FProperty* Prop = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("InitialHotbarSlotCount")))
	{
		*Prop->ContainerPtrToValuePtr<int32>(MainInventory) = 5;
	}
	if (FProperty* Prop = UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("MaxHotbarSlotCount")))
	{
		*Prop->ContainerPtrToValuePtr<int32>(MainInventory) = 9;
	}

	BuildingLightweightInventory = CreateDefaultSubobject<UNI_InventoryBaseComponent>(TEXT("BuildingLightweightInventory"));
	BuildingLightweightInventory->SetStorageMode(ENI_InventoryStorageMode::Lightweight);
	BuildingLightweightInventory->SetAutoResolveTarget(false);
	BuildingLightweightInventory->SetPersistentInventoryId(TEXT("Demo_Player_Lightweight"));

	static ConstructorHelpers::FClassFinder<UNI_InventoryBaseWidget> SpatialInvFinder(TEXT("/NormalInventory/UI/WBP_SpatialInventory"));
	UClass* InvMenuClass = SpatialInvFinder.Succeeded() ? SpatialInvFinder.Class : nullptr;
	if (InvMenuClass)
	{
		if (FClassProperty* MenuProp = CastField<FClassProperty>(UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("InventoryMenuClass"))))
		{
			MenuProp->SetObjectPropertyValue_InContainer(MainInventory, InvMenuClass);
		}
	}
}

void ANI_DemoPlayerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ANI_DemoPlayerController, bIsDemoAdmin);
}

void ANI_DemoPlayerController::SetDemoAdmin(bool bInAdmin)
{
	if (!HasAuthority()) return;
	bIsDemoAdmin = bInAdmin;
	ForceNetUpdate();
}

bool ANI_DemoPlayerController::IsDemoAdminAuthorized() const
{
	if (!HasAuthority()) return false;
	if (bIsDemoAdmin) return true;
	if (const UWorld* World = GetWorld(); World && World->GetNetMode() == NM_DedicatedServer) return false;
	return IsLocalController() || Cast<UNetConnection>(Player) == nullptr;
}

void ANI_DemoPlayerController::ReceivedPlayer()
{
	Super::ReceivedPlayer();

	if (!HasAuthority()) return;

	UWorld* World = GetWorld();
	if (World && World->GetNetMode() == NM_DedicatedServer && !bIsDemoAdmin)
	{
		bool bHasExistingAdmin = false;
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			const ANI_DemoPlayerController* OtherPC = Cast<ANI_DemoPlayerController>(It->Get());
			if (IsValid(OtherPC) && OtherPC->IsDemoAdmin())
			{
				bHasExistingAdmin = true;
				break;
			}
		}
		if (!bHasExistingAdmin)
		{
			bIsDemoAdmin = true;
			ForceNetUpdate();
		}
	}

	if (!IsLocalController() && Cast<UNetConnection>(Player) != nullptr)
	{
		int32 ClientSlotIndex = 1;
		if (World)
		{
			TSet<FName> UsedMainIds;
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
			{
				const ANI_DemoPlayerController* OtherPC = Cast<ANI_DemoPlayerController>(It->Get());
				if (!IsValid(OtherPC) || OtherPC == this || !OtherPC->GetMainInventory()) continue;
				UsedMainIds.Add(OtherPC->GetMainInventory()->GetPersistentInventoryId());
			}
			while (UsedMainIds.Contains(FName(*FString::Printf(TEXT("Demo_Player_Client%d_Main"), ClientSlotIndex))))
			{
				++ClientSlotIndex;
			}
		}
		if (MainInventory)
		{
			MainInventory->SetPersistentInventoryId(FName(*FString::Printf(TEXT("Demo_Player_Client%d_Main"), ClientSlotIndex)));
		}
		if (BuildingLightweightInventory)
		{
			BuildingLightweightInventory->SetPersistentInventoryId(FName(*FString::Printf(TEXT("Demo_Player_Client%d_Lightweight"), ClientSlotIndex)));
		}
		ForceNetUpdate();
	}
}

void ANI_DemoPlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (!IsNetMode(NM_DedicatedServer) && IsLocalController())
	{
		if (UWorld* World = GetWorld())
		{
			static TSet<TWeakObjectPtr<UWorld>> InitializedDemoWorlds;
			for (auto It = InitializedDemoWorlds.CreateIterator(); It; ++It)
			{
				if (!It->IsValid()) It.RemoveCurrent();
			}
			if (!InitializedDemoWorlds.Contains(World))
			{
				InitializedDemoWorlds.Add(World);
				EnsureDemoWorldLighting(World);
				EnsureDemoSceneMaterials(World);
			}
			if (!ActorSpawnedHandle.IsValid())
			{
				ActorSpawnedHandle = World->AddOnActorSpawnedHandler(
					FOnActorSpawned::FDelegate::CreateUObject(this, &ANI_DemoPlayerController::HandleWorldActorSpawned));
			}
		}
	}

	if (UNI_ItemRegistrySubsystem* Registry = UNI_ItemRegistrySubsystem::Get(this))
	{
		static const TCHAR* const DemoAssetPaths[] = {
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_RedPotion_S.DA_Demo_RedPotion_S"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_RedPotion_L.DA_Demo_RedPotion_L"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_BluePotion_S.DA_Demo_BluePotion_S"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_BluePotion_L.DA_Demo_BluePotion_L"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_ShrinkPotion.DA_Demo_ShrinkPotion"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_Seed.DA_Demo_Seed"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_FireFernFruit.DA_Demo_FireFernFruit"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_LuminDaisy.DA_Demo_LuminDaisy"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_ScorchWeapon.DA_Demo_ScorchWeapon"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_WateringCan.DA_Demo_WateringCan"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_Torch.DA_Demo_Torch"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_QuestRelic.DA_Demo_QuestRelic"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_TestFurniture.DA_Demo_TestFurniture"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_BuyOnlyCoupon.DA_Demo_BuyOnlyCoupon"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_SellOnlyGold.DA_Demo_SellOnlyGold"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_ContainerBag.DA_Demo_ContainerBag"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_ExternalSword.DA_Demo_ExternalSword"),
			TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_NoIconItem.DA_Demo_NoIconItem")
		};
		for (const TCHAR* AssetPath : DemoAssetPaths)
		{
			if (UNI_ItemDefinition* Def = LoadObject<UNI_ItemDefinition>(nullptr, AssetPath))
			{
				Registry->RegisterItemDefinition(Def);
			}
		}
	}

	if (MainInventory)
	{
		MainInventory->OnInventoryMenuToggled.RemoveDynamic(this, &ANI_DemoPlayerController::HandleMainInventoryMenuToggled);
		MainInventory->OnInventoryMenuToggled.AddDynamic(this, &ANI_DemoPlayerController::HandleMainInventoryMenuToggled);
		if (FClassProperty* MenuProp = CastField<FClassProperty>(UNI_InventoryBaseComponent::StaticClass()->FindPropertyByName(TEXT("InventoryMenuClass"))))
		{
			UClass* CurrentClass = Cast<UClass>(MenuProp->GetObjectPropertyValue_InContainer(MainInventory));
			if (!CurrentClass)
			{
				if (UClass* FallbackMenuClass = LoadClass<UNI_InventoryBaseWidget>(nullptr, TEXT("/NormalInventory/UI/WBP_SpatialInventory.WBP_SpatialInventory_C")))
				{
					MenuProp->SetObjectPropertyValue_InContainer(MainInventory, FallbackMenuClass);
				}
			}
		}
	}

	if (HasAuthority())
	{
		if (MainInventory)
		{
			MainInventory->SetInventorySlotCount(20);
			MainInventory->SetHotbarSlotCount(5);
			MainInventory->SetMoney(500);
			MainInventory->SetAllowNestedContainers(true);
		}
		if (BuildingLightweightInventory)
		{
			BuildingLightweightInventory->SetMoney(0);
		}
	}

	if (IsLocalController() && !HotbarHUDWidget)
	{
		if (UClass* HotbarClass = LoadClass<UNI_HotbarWidget>(nullptr, TEXT("/NormalInventory/UI/Hotbar/WBP_HotbarWidget.WBP_HotbarWidget_C")))
		{
			HotbarHUDWidget = CreateWidget<UNI_HotbarWidget>(this, HotbarClass);
			if (HotbarHUDWidget)
			{
				HotbarHUDWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
				HotbarHUDWidget->SetInventoryComponent(MainInventory);
				HotbarHUDWidget->AddToViewport(0);
			}
		}
	}
}

void ANI_DemoPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ActorSpawnedHandle.IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
		}
		ActorSpawnedHandle.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

void ANI_DemoPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	if (!IsLocalController()) return;

	if (ANI_DemoCharacter* DemoChar = Cast<ANI_DemoCharacter>(GetPawn()))
	{
		float ForwardVal = 0.0f;
		if (IsInputKeyDown(EKeys::W) || IsInputKeyDown(EKeys::Up)) ForwardVal += 1.0f;
		if (IsInputKeyDown(EKeys::S) || IsInputKeyDown(EKeys::Down)) ForwardVal -= 1.0f;
		DemoChar->MoveForward(ForwardVal);

		float RightVal = 0.0f;
		if (IsInputKeyDown(EKeys::D) || IsInputKeyDown(EKeys::Right)) RightVal += 1.0f;
		if (IsInputKeyDown(EKeys::A) || IsInputKeyDown(EKeys::Left)) RightVal -= 1.0f;
		DemoChar->MoveRight(RightVal);
	}
}

UMaterialInterface* ANI_DemoPlayerController::ResolveColorSurfaceMaterial()
{
	if (!IsValid(CachedColorSurfaceMaterial))
	{
		CachedColorSurfaceMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/NormalInventory/Art/Materials/M_NI_ColorSurface.M_NI_ColorSurface"));
		if (!IsValid(CachedColorSurfaceMaterial))
		{
			CachedColorSurfaceMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		}
	}
	return CachedColorSurfaceMaterial;
}

void ANI_DemoPlayerController::ApplyDemoPickupStyling(ANI_ItemBaseActor* PickupActor)
{
	if (!IsValid(PickupActor) || IsNetMode(NM_DedicatedServer)) return;
	if (UMaterialInterface* ColorMat = ResolveColorSurfaceMaterial())
	{
		StylePickupActorMesh(PickupActor, ColorMat);
	}
}

void ANI_DemoPlayerController::HandleWorldActorSpawned(AActor* SpawnedActor)
{
	ANI_ItemBaseActor* PickupActor = Cast<ANI_ItemBaseActor>(SpawnedActor);
	if (!IsValid(PickupActor)) return;

	ApplyDemoPickupStyling(PickupActor);
	if (UNI_ItemComponent* ItemComp = PickupActor->GetItemComponent())
	{
		TWeakObjectPtr<ANI_DemoPlayerController> WeakThis(this);
		TWeakObjectPtr<ANI_ItemBaseActor> WeakPickup(PickupActor);
		ItemComp->OnItemManifestChanged().AddLambda([WeakThis, WeakPickup]()
		{
			if (WeakThis.IsValid() && WeakPickup.IsValid())
			{
				WeakThis->ApplyDemoPickupStyling(WeakPickup.Get());
			}
		});
	}
}

void ANI_DemoPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) return;

	InputComponent->BindAxisKey(EKeys::MouseX, this, &ANI_DemoPlayerController::HandleMouseTurn);
	InputComponent->BindAxisKey(EKeys::MouseY, this, &ANI_DemoPlayerController::HandleMouseLookUp);
	InputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &ANI_DemoPlayerController::HandleJumpPressed);
	InputComponent->BindKey(EKeys::SpaceBar, IE_Released, this, &ANI_DemoPlayerController::HandleJumpReleased);

	InputComponent->BindKey(EKeys::E, IE_Pressed, this, &ANI_DemoPlayerController::HandleInteractPressed);
	InputComponent->BindKey(EKeys::E, IE_Released, this, &ANI_DemoPlayerController::HandleInteractReleased);
	InputComponent->BindKey(EKeys::F, IE_Pressed, this, &ANI_DemoPlayerController::HandleInteractPressed);
	InputComponent->BindKey(EKeys::F, IE_Released, this, &ANI_DemoPlayerController::HandleInteractReleased);
	InputComponent->BindKey(EKeys::B, IE_Pressed, this, &ANI_DemoPlayerController::HandleToggleInventoryMenu);
	InputComponent->BindKey(EKeys::I, IE_Pressed, this, &ANI_DemoPlayerController::HandleToggleInventoryMenu);

	InputComponent->BindKey(EKeys::One, IE_Pressed, this, &ANI_DemoPlayerController::HandleHotbarSelect1);
	InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &ANI_DemoPlayerController::HandleHotbarSelect2);
	InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &ANI_DemoPlayerController::HandleHotbarSelect3);
	InputComponent->BindKey(EKeys::Four, IE_Pressed, this, &ANI_DemoPlayerController::HandleHotbarSelect4);
	InputComponent->BindKey(EKeys::Five, IE_Pressed, this, &ANI_DemoPlayerController::HandleHotbarSelect5);
	InputComponent->BindKey(EKeys::Six, IE_Pressed, this, &ANI_DemoPlayerController::HandleHotbarSelect6);
	InputComponent->BindKey(EKeys::Seven, IE_Pressed, this, &ANI_DemoPlayerController::HandleHotbarSelect7);
	InputComponent->BindKey(EKeys::Eight, IE_Pressed, this, &ANI_DemoPlayerController::HandleHotbarSelect8);
	InputComponent->BindKey(EKeys::Nine, IE_Pressed, this, &ANI_DemoPlayerController::HandleHotbarSelect9);

	InputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &ANI_DemoPlayerController::HandleHotbarCycleUp);
	InputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &ANI_DemoPlayerController::HandleHotbarCycleDown);
	InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &ANI_DemoPlayerController::HandleItemUse);
	InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &ANI_DemoPlayerController::HandleSecondaryUse);
	InputComponent->BindKey(EKeys::R, IE_Pressed, this, &ANI_DemoPlayerController::HandleItemReload);
	InputComponent->BindKey(EKeys::G, IE_Pressed, this, &ANI_DemoPlayerController::HandleDropSelectedHotbarItem);
	InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &ANI_DemoPlayerController::HandleEscapePressed);

	InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &ANI_DemoPlayerController::ToggleControlCenterWidget);
}

void ANI_DemoPlayerController::HandleMainInventoryMenuToggled(bool bIsOpen)
{
	if (!IsLocalController() || bIsOpen) return;
	if (ControlCenterWidget && ControlCenterWidget->IsVisible())
	{
		bShowMouseCursor = true;
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetWidgetToFocus(ControlCenterWidget->TakeWidget());
		SetInputMode(Mode);
	}
}

void ANI_DemoPlayerController::ToggleControlCenterWidget()
{
	if (!IsLocalController()) return;

	if (!ControlCenterWidget)
	{
		UClass* WidgetClassToUse = ControlCenterWidgetClass.LoadSynchronous();
		if (!WidgetClassToUse) WidgetClassToUse = LoadClass<UNI_DemoControlCenterWidget>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/UI/WBP_NI_Demo_ControlCenter.WBP_NI_Demo_ControlCenter_C"));
		if (!WidgetClassToUse) WidgetClassToUse = UNI_DemoControlCenterWidget::StaticClass();
		ControlCenterWidget = CreateWidget<UNI_DemoControlCenterWidget>(this, WidgetClassToUse);
		if (ControlCenterWidget) ControlCenterWidget->AddToViewport(100);
	}
	if (!ControlCenterWidget) return;

	if (ControlCenterWidget->IsVisible())
	{
		ControlCenterWidget->SetVisibility(ESlateVisibility::Collapsed);
		if (MainInventory && MainInventory->IsMenuOpen())
		{
			bShowMouseCursor = true;
			FInputModeGameAndUI Mode;
			Mode.SetHideCursorDuringCapture(false);
			Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			if (UNI_InventoryBaseWidget* InvWidget = MainInventory->GetInventoryMenu())
			{
				Mode.SetWidgetToFocus(InvWidget->TakeWidget());
			}
			SetInputMode(Mode);
		}
		else
		{
			bShowMouseCursor = false;
			SetInputMode(FInputModeGameOnly());
		}
	}
	else
	{
		ControlCenterWidget->SetVisibility(ESlateVisibility::Visible);
		bShowMouseCursor = true;
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetWidgetToFocus(ControlCenterWidget->TakeWidget());
		SetInputMode(Mode);
	}
}

namespace
{
	void InvokeInteractorInput(UActorComponent* Interactor, UEI_InteractionKey* InteractKey, bool bPressed)
	{
		if (!IsValid(Interactor)) return;
		UFunction* Func = Interactor->FindFunction(TEXT("InteractionInput"));
		if (!Func) return;
		struct FInteractionInputParms
		{
			UObject* Key = nullptr;
			bool bPressed = false;
		};
		FInteractionInputParms Parms{ InteractKey, bPressed };
		Interactor->ProcessEvent(Func, &Parms);
	}
}

UEI_InteractionKey* ANI_DemoPlayerController::ResolveInteractKey()
{
	if (IsValid(ResolvedInteractKey)) return ResolvedInteractKey;
	if (!DefaultInteractKey.IsNull())
	{
		ResolvedInteractKey = DefaultInteractKey.LoadSynchronous();
	}
	if (!IsValid(ResolvedInteractKey))
	{
		if (const UEI_InteractionSettings* Settings = GetDefault<UEI_InteractionSettings>())
		{
			ResolvedInteractKey = Settings->LoadDefaultInteractionKey();
		}
	}
	return ResolvedInteractKey;
}

void ANI_DemoPlayerController::HandleInteractPressed()
{
	if (ControlCenterWidget && ControlCenterWidget->IsVisible()) return;
	if (MainInventory && (MainInventory->IsMenuOpen() || MainInventory->HasActiveInventoryInteraction()))
	{
		if (ANI_DemoCharacter* DemoChar = Cast<ANI_DemoCharacter>(GetPawn()))
		{
			InvokeInteractorInput(DemoChar->GetInteractorComponent(), ResolveInteractKey(), false);
		}
		if (MainInventory->HasActiveInventoryInteraction())
		{
			UNI_InventoryBaseComponent* PairedTarget = MainInventory->GetActiveInteractionTargetInventory();
			MainInventory->EndInventoryInteraction();
			if (IsValid(PairedTarget)) PairedTarget->CloseInventoryMenuForViewer();
			MainInventory->CloseInventoryMenuForViewer();
		}
		else
		{
			MainInventory->ToggleInventoryMenu();
		}
		return;
	}

	if (!HasAuthority())
	{
		if (IsLocalController())
		{
			if (ANI_DemoCharacter* DemoChar = Cast<ANI_DemoCharacter>(GetPawn()))
			{
				InvokeInteractorInput(DemoChar->GetInteractorComponent(), ResolveInteractKey(), true);
			}
		}
	}
	else
	{
		Server_InteractInput_Implementation(true);
	}
}

void ANI_DemoPlayerController::HandleInteractReleased()
{
	if (ControlCenterWidget && ControlCenterWidget->IsVisible()) return;
	if (IsLocalController())
	{
		if (ANI_DemoCharacter* DemoChar = Cast<ANI_DemoCharacter>(GetPawn()))
		{
			InvokeInteractorInput(DemoChar->GetInteractorComponent(), ResolveInteractKey(), false);
		}
	}
}

bool ANI_DemoPlayerController::Server_InteractInput_Validate(bool bPressed)
{
	return true;
}

void ANI_DemoPlayerController::Server_InteractInput_Implementation(bool bPressed)
{
	if (!bPressed || !GetPawn() || !MainInventory) return;

	if (MainInventory->HasActiveInventoryInteraction())
	{
		MainInventory->EndInventoryInteraction();
		return;
	}

	if (ANI_DemoCharacter* DemoChar = Cast<ANI_DemoCharacter>(GetPawn()))
	{
		InvokeInteractorInput(DemoChar->GetInteractorComponent(), ResolveInteractKey(), true);
	}
}

void ANI_DemoPlayerController::HandleToggleInventoryMenu()
{
	if (!MainInventory) return;
	if (!MainInventory->IsMenuOpen() && MainInventory->HasActiveInventoryInteraction())
	{
		UNI_InventoryBaseComponent* PairedTarget = MainInventory->GetActiveInteractionTargetInventory();
		MainInventory->EndInventoryInteraction();
		if (IsValid(PairedTarget)) PairedTarget->CloseInventoryMenuForViewer();
		MainInventory->CloseInventoryMenuForViewer();
		return;
	}
	MainInventory->ToggleInventoryMenu();
}

void ANI_DemoPlayerController::HandleEscapePressed()
{
	if (ControlCenterWidget && ControlCenterWidget->IsVisible())
	{
		ToggleControlCenterWidget();
		return;
	}
	if (!MainInventory) return;
	if (MainInventory->HasActiveInventoryInteraction())
	{
		UNI_InventoryBaseComponent* PairedTarget = MainInventory->GetActiveInteractionTargetInventory();
		MainInventory->EndInventoryInteraction();
		if (IsValid(PairedTarget)) PairedTarget->CloseInventoryMenuForViewer();
		MainInventory->CloseInventoryMenuForViewer();
		return;
	}
	if (MainInventory->IsMenuOpen())
	{
		MainInventory->ToggleInventoryMenu();
	}
}

void ANI_DemoPlayerController::HandleDropSelectedHotbarItem()
{
	if (ControlCenterWidget && ControlCenterWidget->IsVisible()) return;
	if (MainInventory && MainInventory->IsMenuOpen()) return;
	if (HasAuthority())
	{
		Server_ExecuteDemoAction_Implementation(ENI_DemoControlServerAction::DropSelectedHotbarItem, FGameplayTag::EmptyTag, 0, 0.0f, TEXT(""), nullptr);
		return;
	}
	Server_ExecuteDemoAction(ENI_DemoControlServerAction::DropSelectedHotbarItem);
}

void ANI_DemoPlayerController::HandleHotbarSelect1() { if (MainInventory) MainInventory->SetSelectedHotbarIndex(0); }
void ANI_DemoPlayerController::HandleHotbarSelect2() { if (MainInventory) MainInventory->SetSelectedHotbarIndex(1); }
void ANI_DemoPlayerController::HandleHotbarSelect3() { if (MainInventory) MainInventory->SetSelectedHotbarIndex(2); }
void ANI_DemoPlayerController::HandleHotbarSelect4() { if (MainInventory) MainInventory->SetSelectedHotbarIndex(3); }
void ANI_DemoPlayerController::HandleHotbarSelect5() { if (MainInventory) MainInventory->SetSelectedHotbarIndex(4); }
void ANI_DemoPlayerController::HandleHotbarSelect6() { if (MainInventory) MainInventory->SetSelectedHotbarIndex(5); }
void ANI_DemoPlayerController::HandleHotbarSelect7() { if (MainInventory) MainInventory->SetSelectedHotbarIndex(6); }
void ANI_DemoPlayerController::HandleHotbarSelect8() { if (MainInventory) MainInventory->SetSelectedHotbarIndex(7); }
void ANI_DemoPlayerController::HandleHotbarSelect9() { if (MainInventory) MainInventory->SetSelectedHotbarIndex(8); }

void ANI_DemoPlayerController::HandleHotbarCycleUp()
{
	if (MainInventory) MainInventory->CycleSelectedHotbarIndex(-1);
}

void ANI_DemoPlayerController::HandleHotbarCycleDown()
{
	if (MainInventory) MainInventory->CycleSelectedHotbarIndex(1);
}

void ANI_DemoPlayerController::HandleItemUse()
{
	if (ControlCenterWidget && ControlCenterWidget->IsVisible()) return;
	if (MainInventory && MainInventory->IsMenuOpen()) return;

	if (HasAuthority())
	{
		Server_CommitItemUse_Implementation();
		return;
	}
	Server_CommitItemUse();
}

bool ANI_DemoPlayerController::Server_CommitItemUse_Validate()
{
	return true;
}

void ANI_DemoPlayerController::Server_CommitItemUse_Implementation()
{
	if (!GetPawn() || !MainInventory) return;

	auto TryPerformMeleeSweep = [this](const FGameplayTag& WeaponTag) -> bool
	{
		if (!WeaponTag.MatchesTag(GameItems::Weapons::Category.GetTag()) &&
			!WeaponTag.MatchesTag(GameItems::Craftables::ScorchPetalBlossom.GetTag()))
		{
			return false;
		}
		APawn* MyPawn = GetPawn();
		UWorld* World = GetWorld();
		if (!IsValid(MyPawn) || !IsValid(World)) return false;

		const FVector StartLoc = MyPawn->GetActorLocation() + MyPawn->GetActorForwardVector() * 40.0f;
		const FVector EndLoc = StartLoc + MyPawn->GetActorForwardVector() * 240.0f;
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(DemoMeleeSweep), false, MyPawn);
		TArray<FHitResult> HitResults;
		World->SweepMultiByChannel(HitResults, StartLoc, EndLoc, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(75.0f), QueryParams);

		FString HitTargetNames;
		for (const FHitResult& Hit : HitResults)
		{
			if (AActor* HitActor = Hit.GetActor(); IsValid(HitActor) && HitActor != MyPawn)
			{
				if (!HitTargetNames.IsEmpty()) HitTargetNames += TEXT(", ");
				HitTargetNames += HitActor->GetName();
			}
		}

		Client_AppendAuditLog(
			TEXT("Combat"),
			HitTargetNames.IsEmpty()
				? FString::Printf(TEXT("主手/手持武器挥击 [%s]（前方 240cm 无目标）"), *WeaponTag.ToString())
				: FString::Printf(TEXT("主手/手持武器挥击 [%s] 命中: %s"), *WeaponTag.ToString(), *HitTargetNames),
			HitTargetNames.IsEmpty() ? FLinearColor(0.85f, 0.72f, 0.35f) : FLinearColor(1.0f, 0.38f, 0.25f));
		return true;
	};

	const int32 SelectedIndex = MainInventory->GetSelectedHotbarIndex();
	UNI_InventoryItem* SelectedItem = MainInventory->GetItemAtSlot(SelectedIndex);
	if (IsValid(SelectedItem))
	{
		const FGameplayTag SelectedItemTag = SelectedItem->GetItemTypeTag();
		const FNI_ItemManifest& Manifest = SelectedItem->GetItemManifest();
		if (Manifest.GetFragment<FNI_ConsumableFragment>() != nullptr)
		{
			MainInventory->RequestConsumeItemFromInventory(MainInventory, SelectedIndex);
			return;
		}
		if (Manifest.GetFragment<FNI_ContainerFragment>() != nullptr)
		{
			const bool bOpened = MainInventory->RequestOpenItemContainer(MainInventory, SelectedItem->GetItemInstanceId());
			Client_AppendAuditLog(TEXT("Container"),
				FString::Printf(TEXT("Hotbar LMB open container [%s] -> %s"), *SelectedItemTag.ToString(), bOpened ? TEXT("OPENED") : TEXT("FAILED")),
				bOpened ? FLinearColor::Green : FLinearColor::Yellow);
			return;
		}

		const bool bHasMag = Manifest.GetFragment<FNI_MagazineFragment>() != nullptr;
		const FNI_DurabilityFragment* DurFrag = Manifest.GetFragment<FNI_DurabilityFragment>();
		const bool bHasPerUseDur = DurFrag && DurFrag->GetConsumptionMode() == ENI_DurabilityConsumptionMode::PerUse;

		if (bHasMag)
		{
			const FNI_ItemUseWithAutoReloadResult Res = MainInventory->CommitItemUseWithAutoReload(SelectedItem, bHasPerUseDur);
			const bool bOk = Res.UseResult.bSuccess || (Res.bAutoReloadAttempted && Res.ReloadResult.bSuccess);
			Client_AppendAuditLog(TEXT("ItemUse"),
				FString::Printf(TEXT("Hotbar LMB [%s] -> %s"), *SelectedItemTag.ToString(), bOk ? TEXT("SUCCESS") : TEXT("EMPTY/DEPLETED")),
				bOk ? FLinearColor::Green : FLinearColor::Yellow);
			return;
		}
		if (bHasPerUseDur)
		{
			const FNI_ItemUseResult Res = MainInventory->CommitItemUse(SelectedItem, false, true);
			Client_AppendAuditLog(TEXT("ItemUse"),
				FString::Printf(TEXT("Hotbar LMB [%s] PerUse durability -> %.0f"), *SelectedItemTag.ToString(), Res.RemainingDurability),
				Res.bSuccess ? FLinearColor::Green : FLinearColor::Yellow);
			return;
		}
		if (DurFrag && DurFrag->GetConsumptionMode() == ENI_DurabilityConsumptionMode::Manual)
		{
			TryPerformMeleeSweep(SelectedItemTag);
			const FNI_ItemUseResult Res = MainInventory->ApplyItemDurabilityLoss(SelectedItem, 10.0f);
			Client_AppendAuditLog(TEXT("ItemUse"),
				FString::Printf(TEXT("Hotbar LMB [%s] Manual durability -> %.0f"), *SelectedItemTag.ToString(), Res.RemainingDurability),
				Res.bSuccess ? FLinearColor::Green : FLinearColor::Yellow);
			return;
		}
		if (TryPerformMeleeSweep(SelectedItemTag)) return;
	}

	if (ANI_DemoCharacter* DemoChar = Cast<ANI_DemoCharacter>(GetPawn()))
	{
		FNI_ItemManifest MainManifest;
		if (DemoChar->GetEquippedItemManifest(DemoChar, Equipment::Slot::MainHand.GetTag(), MainManifest))
		{
			const bool bMainHasMag = MainManifest.GetFragment<FNI_MagazineFragment>() != nullptr;
			const FNI_DurabilityFragment* MainDur = MainManifest.GetFragment<FNI_DurabilityFragment>();
			const bool bMainPerUseDur = MainDur && MainDur->GetConsumptionMode() == ENI_DurabilityConsumptionMode::PerUse;
			if (bMainHasMag || bMainPerUseDur)
			{
				const FNI_ItemUseResult Res = MainInventory->CommitEquippedItemUse(DemoChar, Equipment::Slot::MainHand.GetTag(), bMainHasMag, bMainPerUseDur);
				if (!Res.bSuccess && Res.FailureReason == ENI_ItemStateFailureReason::EmptyMagazine && bMainHasMag)
				{
					MainInventory->ReloadEquippedItemMagazine(DemoChar, Equipment::Slot::MainHand.GetTag(), -1);
				}
			}
			else if (MainDur && MainDur->GetConsumptionMode() == ENI_DurabilityConsumptionMode::Manual)
			{
				TryPerformMeleeSweep(MainManifest.GetItemTypeTag());
				MainInventory->ApplyEquippedItemDurabilityLoss(DemoChar, Equipment::Slot::MainHand.GetTag(), 10.0f);
			}
			else
			{
				TryPerformMeleeSweep(MainManifest.GetItemTypeTag());
			}
		}
	}
}

void ANI_DemoPlayerController::HandleSecondaryUse()
{
	if (ControlCenterWidget && ControlCenterWidget->IsVisible()) return;
	if (MainInventory && MainInventory->IsMenuOpen()) return;
	Server_SecondaryUseInput();
}

bool ANI_DemoPlayerController::Server_SecondaryUseInput_Validate()
{
	return true;
}

void ANI_DemoPlayerController::Server_SecondaryUseInput_Implementation()
{
	if (ANI_DemoCharacter* DemoChar = Cast<ANI_DemoCharacter>(GetPawn()))
	{
		DemoChar->ToggleOrUseSecondaryHandAction(this);
	}
}

void ANI_DemoPlayerController::HandleItemReload()
{
	if (ControlCenterWidget && ControlCenterWidget->IsVisible()) return;
	if (MainInventory && MainInventory->IsMenuOpen()) return;

	if (HasAuthority())
	{
		Server_ReloadMagazine_Implementation();
		return;
	}
	Server_ReloadMagazine();
}

bool ANI_DemoPlayerController::Server_ReloadMagazine_Validate()
{
	return true;
}

void ANI_DemoPlayerController::Server_ReloadMagazine_Implementation()
{
	if (!GetPawn() || !MainInventory) return;

	const int32 SelectedIndex = MainInventory->GetSelectedHotbarIndex();
	UNI_InventoryItem* SelectedItem = MainInventory->GetItemAtSlot(SelectedIndex);
	if (IsValid(SelectedItem) && SelectedItem->GetItemManifest().GetFragment<FNI_MagazineFragment>() != nullptr)
	{
		const FGameplayTag SelectedItemTag = SelectedItem->GetItemTypeTag();
		const FNI_ItemReloadResult Res = MainInventory->ReloadItemMagazine(SelectedItem, -1);
		Client_AppendAuditLog(TEXT("Reload"),
			FString::Printf(TEXT("Reload [%s] -> %s (Loaded=%d)"), *SelectedItemTag.ToString(), Res.bSuccess ? TEXT("SUCCESS") : TEXT("FAILED"), Res.RoundsLoaded),
			Res.bSuccess ? FLinearColor::Green : FLinearColor::Yellow);
		return;
	}

	if (APawn* P = GetPawn())
	{
		const FNI_ItemReloadResult Res = MainInventory->ReloadEquippedItemMagazine(P, Equipment::Slot::MainHand.GetTag(), -1);
		if (Res.bSuccess || Res.FailureReason != ENI_ItemStateFailureReason::InvalidItem)
		{
			Client_AppendAuditLog(TEXT("Reload"),
				FString::Printf(TEXT("Reload MainHand -> %s (Loaded=%d)"), Res.bSuccess ? TEXT("SUCCESS") : TEXT("FAILED"), Res.RoundsLoaded),
				Res.bSuccess ? FLinearColor::Green : FLinearColor::Yellow);
		}
	}
}

void ANI_DemoPlayerController::HandleJumpPressed()
{
	if (ANI_DemoCharacter* DemoChar = Cast<ANI_DemoCharacter>(GetPawn())) DemoChar->Jump();
}

void ANI_DemoPlayerController::HandleJumpReleased()
{
	if (ANI_DemoCharacter* DemoChar = Cast<ANI_DemoCharacter>(GetPawn())) DemoChar->StopJumping();
}

void ANI_DemoPlayerController::HandleMouseTurn(float Value)
{
	if (!bShowMouseCursor && !FMath::IsNearlyZero(Value)) AddYawInput(Value * 0.6f);
}

void ANI_DemoPlayerController::HandleMouseLookUp(float Value)
{
	if (!bShowMouseCursor && !FMath::IsNearlyZero(Value)) AddPitchInput(-Value * 0.6f);
}

void ANI_DemoPlayerController::Client_AppendAuditLog_Implementation(const FString& Category, const FString& Message, FLinearColor Color)
{
	if (ControlCenterWidget) ControlCenterWidget->AddAuditLogEntry(Category, Message, Color);
}

bool ANI_DemoPlayerController::Server_TeleportPlayer_Validate(FVector TargetLocation, FRotator TargetRotation)
{
	return !TargetLocation.ContainsNaN() && !TargetRotation.ContainsNaN() && TargetLocation.GetAbsMax() <= 1000000.0;
}

void ANI_DemoPlayerController::Server_TeleportPlayer_Implementation(FVector TargetLocation, FRotator TargetRotation)
{
#if !UE_BUILD_SHIPPING
	if (TargetLocation.ContainsNaN() || TargetRotation.ContainsNaN()) return;
	if (APawn* P = GetPawn()) P->TeleportTo(TargetLocation, TargetRotation);
	SetControlRotation(TargetRotation);
#else
	(void)TargetLocation;
	(void)TargetRotation;
#endif
}

bool ANI_DemoPlayerController::Server_UpdateShopAndSecurityConfig_Validate(
	UNI_InventoryBaseComponent* TargetInv,
	bool bIsShop,
	bool bCanSell,
	bool bCanBuy,
	bool bInfinite,
	bool bStoresPurchased,
	bool bRequiresMoney,
	bool bAllowFreeBuy,
	bool bAllowZeroSell,
	bool bRequireLOS)
{
	return true;
}

void ANI_DemoPlayerController::Server_UpdateShopAndSecurityConfig_Implementation(
	UNI_InventoryBaseComponent* TargetInv,
	bool bIsShop,
	bool bCanSell,
	bool bCanBuy,
	bool bInfinite,
	bool bStoresPurchased,
	bool bRequiresMoney,
	bool bAllowFreeBuy,
	bool bAllowZeroSell,
	bool bRequireLOS)
{
#if !UE_BUILD_SHIPPING
	if (!IsDemoAdminAuthorized())
	{
		Client_AppendAuditLog(TEXT("Authority"), TEXT("Rejected: Admin authority required to update shop/security config."), FLinearColor::Yellow);
		return;
	}

	UNI_InventoryBaseComponent* Target = TargetInv ? TargetInv : (MainInventory ? MainInventory->GetActiveInteractionTargetInventory() : nullptr);
	if (!Target && GetPawn() && GetWorld())
	{
		float BestDistSq = FMath::Square(800.0f);
		for (TActorIterator<ANI_InventoryInteractableActor> It(GetWorld()); It; ++It)
		{
			ANI_InventoryInteractableActor* Cand = *It;
			if (!IsValid(Cand)) continue;
			UNI_InventoryBaseComponent* CandInv = Cand->GetInventoryComponent();
			if (!CandInv || CandInv == MainInventory || !CandInv->SupportsExternalInteraction()) continue;
			const float DistSq = FVector::DistSquared(GetPawn()->GetActorLocation(), Cand->GetActorLocation());
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				Target = CandInv;
			}
		}
	}
	if (!Target || Target == MainInventory)
	{
		Client_AppendAuditLog(TEXT("Shop"), TEXT("Skipped Shop/Security update: stand near or open an external Shop/Chest first (never mutates Player MainInventory)."), FLinearColor::Yellow);
		return;
	}

	Target->SetShopInventoryEnabled(bIsShop);
	Target->SetShopRules(bCanSell, bCanBuy, bInfinite, bStoresPurchased, bRequiresMoney);
	Target->SetAllowFreePurchase(bAllowFreeBuy);
	Target->SetAllowZeroPriceSale(bAllowZeroSell);
	Target->SetRequireInteractionLineOfSight(bRequireLOS);
	if (AActor* OwnerActor = Target->GetOwner()) OwnerActor->ForceNetUpdate();
#else
	(void)TargetInv; (void)bIsShop; (void)bCanSell; (void)bCanBuy; (void)bInfinite;
	(void)bStoresPurchased; (void)bRequiresMoney; (void)bAllowFreeBuy; (void)bAllowZeroSell; (void)bRequireLOS;
#endif
}

bool ANI_DemoPlayerController::Server_ExecuteDemoAction_Validate(
	ENI_DemoControlServerAction Action,
	FGameplayTag TagParam,
	int32 IntParam,
	float FloatParam,
	const FString& StrParam,
	UNI_InventoryBaseComponent* TargetInvParam)
{
	if (!FMath::IsFinite(FloatParam)) return false;
	if (StrParam.Len() > 1024) return false;
	if (FMath::Abs(IntParam) > 1000000) return false;
	return true;
}

void ANI_DemoPlayerController::Server_ExecuteDemoAction_Implementation(
	ENI_DemoControlServerAction Action,
	FGameplayTag TagParam,
	int32 IntParam,
	float FloatParam,
	const FString& StrParam,
	UNI_InventoryBaseComponent* TargetInvParam)
{
#if !UE_BUILD_SHIPPING
	if (!MainInventory) return;

	const bool bIsAdmin = IsDemoAdminAuthorized();
	UNI_InventoryBaseComponent* ActiveInteractionTarget = MainInventory->GetActiveInteractionTargetInventory();
	UNI_InventoryBaseComponent* TargetInv = ActiveInteractionTarget;
	if (IsValid(TargetInvParam))
	{
		if (bIsAdmin || TargetInvParam == MainInventory || TargetInvParam == BuildingLightweightInventory || TargetInvParam == ActiveInteractionTarget)
		{
			TargetInv = TargetInvParam;
		}
	}

	switch (Action)
	{
	case ENI_DemoControlServerAction::AddMoney:
		MainInventory->AddMoney(FMath::Clamp(IntParam, 0, 1000000));
		break;
	case ENI_DemoControlServerAction::SubMoney:
		MainInventory->ConsumeMoney(FMath::Clamp(IntParam, 0, 1000000));
		break;
	case ENI_DemoControlServerAction::ClearInventory:
	{
		TArray<UNI_InventoryItem*> Items = MainInventory->GetAllInventoryItems();
		for (UNI_InventoryItem* Item : Items)
		{
			if (Item) MainInventory->TryRemoveItemInstanceStack(Item, Item->GetTotalStackCount());
		}
		break;
	}
	case ENI_DemoControlServerAction::FillInventory:
	{
		UNI_ItemDefinition* SeedDef = UNI_ItemRegistrySubsystem::FindDefinition(this, GameItems::Materials::Seed.GetTag());
		const int32 TotalSlots = MainInventory->GetInventorySlotCount();
		for (int32 SlotIdx = 0; SlotIdx < TotalSlots; ++SlotIdx)
		{
			if (!MainInventory->GetItemAtSlot(SlotIdx))
			{
				FNI_ItemManifest FillManifest = SeedDef ? SeedDef->BuildManifest(99) : FNI_ItemManifest();
				if (!SeedDef)
				{
					FillManifest.SetItemTypeTag(GameItems::Materials::Seed.GetTag());
					FillManifest.EnsureValidInstanceId();
				}
				MainInventory->TryAddItemManifestAtomic(FillManifest);
			}
		}
		Client_AppendAuditLog(TEXT("Inventory"), TEXT("Filled all empty inventory slots on Server"), FLinearColor::Green);
		break;
	}
	case ENI_DemoControlServerAction::TryAddItemByTag:
		MainInventory->TryAddItemByTag(TagParam, FMath::Clamp(IntParam, 1, 999));
		break;
	case ENI_DemoControlServerAction::TryAddItemAtomic:
		if (UNI_ItemDefinition* Def = UNI_ItemRegistrySubsystem::FindDefinition(this, TagParam))
		{
			MainInventory->TryAddItemManifestAtomic(Def->BuildManifest(FMath::Clamp(IntParam, 1, 999)));
		}
		break;
	case ENI_DemoControlServerAction::SpawnPickupInWorld:
		if (UNI_ItemDefinition* Def = UNI_ItemRegistrySubsystem::FindDefinition(this, TagParam))
		{
			if (APawn* P = GetPawn())
			{
				FNI_ItemManifest Manifest = Def->BuildManifest(FMath::Clamp(IntParam, 1, 999));
				const FVector SpawnLoc = P->GetActorLocation() + P->GetActorForwardVector() * 140.f + FVector(0.f, 0.f, 20.f);
				Manifest.SpawnPickupActor(this, SpawnLoc, FRotator::ZeroRotator);
			}
		}
		break;
	case ENI_DemoControlServerAction::ApplyInscription:
	{
		UNI_InventoryItem* Item = MainInventory->GetSelectedHotbarItem();
		if (!Item)
		{
			for (UNI_InventoryItem* Candidate : MainInventory->GetAllInventoryItems())
			{
				if (!IsValid(Candidate)) continue;
				if (!Item || Candidate->GetItemTypeTag().MatchesTagExact(GameItems::Materials::Seed.GetTag()))
				{
					Item = Candidate;
					if (Candidate->GetItemTypeTag().MatchesTagExact(GameItems::Materials::Seed.GetTag())) break;
				}
			}
		}
		if (Item)
		{
			const FGameplayTag ItemTag = Item->GetItemTypeTag();
			FNI_TextFragment NewFrag;
			NewFrag.SetFragmentTag(FragmentTags::FlavorTextFragment.GetTag());
			NewFrag.SetText(FText::FromString(StrParam));
			MainInventory->SetInventoryItemFragment(Item, FragmentTags::FlavorTextFragment.GetTag(),
				TInstancedStruct<FNI_ItemFragment>::Make<FNI_TextFragment>(NewFrag), true);
			Client_AppendAuditLog(TEXT("Inscription"), FString::Printf(TEXT("Server inscribed [%s]: \"%s\""), *ItemTag.ToString(), *StrParam), FLinearColor(1.f, 0.84f, 0.f));
		}
		break;
	}
	case ENI_DemoControlServerAction::ApplyPriceOverride:
	{
		const int32 ClampedPrice = FMath::Clamp(IntParam, 0, 100000);
		UNI_InventoryItem* Item = MainInventory->GetSelectedHotbarItem();
		if (!Item)
		{
			for (UNI_InventoryItem* Candidate : MainInventory->GetAllInventoryItems())
			{
				if (!IsValid(Candidate)) continue;
				if (!Item || Candidate->GetItemTypeTag().MatchesTagExact(GameItems::Materials::Seed.GetTag()))
				{
					Item = Candidate;
					if (Candidate->GetItemTypeTag().MatchesTagExact(GameItems::Materials::Seed.GetTag())) break;
				}
			}
		}
		if (Item)
		{
			const FGameplayTag ItemTag = Item->GetItemTypeTag();
			FNI_PriceFragment BuyFrag;
			BuyFrag.SetFragmentTag(FragmentTags::BuyPriceFragment.GetTag());
			BuyFrag.SetPrice(ClampedPrice);
			BuyFrag.SetLabelText(INVTEXT("购买价格"));
			MainInventory->SetInventoryItemFragment(Item, FragmentTags::BuyPriceFragment.GetTag(),
				TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(BuyFrag), true);

			FNI_PriceFragment SellFrag;
			SellFrag.SetFragmentTag(FragmentTags::SellPriceFragment.GetTag());
			SellFrag.SetPrice(FMath::Max(1, ClampedPrice / 2));
			SellFrag.SetLabelText(INVTEXT("出售价格"));
			MainInventory->SetInventoryItemFragment(Item, FragmentTags::SellPriceFragment.GetTag(),
				TInstancedStruct<FNI_ItemFragment>::Make<FNI_PriceFragment>(SellFrag), true);
			Client_AppendAuditLog(TEXT("Price"), FString::Printf(TEXT("Server price override on [%s]: Buy=%d, Sell=%d"), *ItemTag.ToString(), ClampedPrice, FMath::Max(1, ClampedPrice / 2)), FLinearColor::Yellow);
		}
		break;
	}
	case ENI_DemoControlServerAction::SpawnIdenticalFireFernFruit:
	case ENI_DemoControlServerAction::SpawnDifferentFireFernFruit:
	{
		const bool bIdentical = (Action == ENI_DemoControlServerAction::SpawnIdenticalFireFernFruit);
		const FGameplayTag FruitTag = GameItems::Craftables::FireFernFruit.GetTag();
		UNI_ItemDefinition* FruitDef = UNI_ItemRegistrySubsystem::FindDefinition(this, FruitTag);
		if (!FruitDef) FruitDef = LoadObject<UNI_ItemDefinition>(nullptr, TEXT("/NormalInventory/NormalInventoryLevel/Data/DA_Demo_FireFernFruit.DA_Demo_FireFernFruit"));
		const float StatValues[2] = { bIdentical ? 35.0f : 15.0f, bIdentical ? 35.0f : 45.0f };
		MainInventory->BeginTransaction();
		for (int32 i = 0; i < 2; ++i)
		{
			FNI_ItemManifest M = FruitDef ? FruitDef->BuildManifest(1) : FNI_ItemManifest();
			M.SetItemTypeTag(FruitTag);
			if (!FruitDef) M.SetItemCategory(ENI_ItemCategory::Craftable);
			const FNI_ItemInstanceId NewInstanceId = FNI_ItemInstanceId::GenerateNew();
			M.SetInstanceId(NewInstanceId);
			if (!M.GetFragment<FNI_StackableFragment>())
			{
				FNI_StackableFragment StackFrag;
				StackFrag.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
				StackFrag.SetMaxStackSize(10);
				StackFrag.SetStackCount(1);
				StackFrag.SetIsRuntimeMutation(true);
				M.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackFrag));
			}

			FNI_LabeledNumberFragment DesiredStatFrag;
			if (const FNI_LabeledNumberFragment* ExistingStat = M.GetFragmentByTag<FNI_LabeledNumberFragment>(FragmentTags::PrimaryStatFragment.GetTag()))
			{
				DesiredStatFrag = *ExistingStat;
			}
			else
			{
				DesiredStatFrag.SetFragmentTag(FragmentTags::PrimaryStatFragment.GetTag());
				DesiredStatFrag.SetValueAndLabel(StatValues[i], INVTEXT("火属性威力"));
				DesiredStatFrag.SetRange(10.0f, 50.0f);
			}
			DesiredStatFrag.SetIsRuntimeMutation(true);
			DesiredStatFrag.SetRandomizeOnManifest(false);
			DesiredStatFrag.SetHasInstanceValue(true);
			DesiredStatFrag.SetValue(StatValues[i]);

			FNI_LabeledNumberFragment TempStatFrag = DesiredStatFrag;
			TempStatFrag.SetValue(-10000.0f - static_cast<float>(i));
			if (FNI_LabeledNumberFragment* Stat = M.GetMutableFragmentByTag<FNI_LabeledNumberFragment>(FragmentTags::PrimaryStatFragment.GetTag()))
			{
				*Stat = TempStatFrag;
			}
			else
			{
				M.GetFragmentsMutable().Add(TInstancedStruct<FNI_ItemFragment>::Make<FNI_LabeledNumberFragment>(TempStatFrag));
			}

			const FNI_InventoryOperationResult AddRes = MainInventory->TryAddItemManifestAtomic(M);
			if (AddRes.bSuccess)
			{
				if (UNI_InventoryItem* AddedItem = MainInventory->FindItemByInstanceId(NewInstanceId))
				{
					MainInventory->SetInventoryItemFragment(
						AddedItem,
						FragmentTags::PrimaryStatFragment.GetTag(),
						TInstancedStruct<FNI_ItemFragment>::Make<FNI_LabeledNumberFragment>(DesiredStatFrag),
						true);
				}
			}
		}
		MainInventory->EndTransaction(true);
		Client_AppendAuditLog(TEXT("Spawn"), bIdentical ? TEXT("Spawned 2 FireFernFruit with IDENTICAL stat (35.0)") : TEXT("Spawned 2 FireFernFruit with DIFFERENT stats (15.0 vs 45.0)"), FLinearColor::Green);
		break;
	}
	case ENI_DemoControlServerAction::SetInventorySlotCount:
		MainInventory->SetInventorySlotCount(FMath::Clamp(IntParam, 1, 200));
		break;
	case ENI_DemoControlServerAction::SetHotbarSlotCount:
		MainInventory->SetHotbarSlotCount(FMath::Clamp(IntParam, 1, 20));
		break;
	case ENI_DemoControlServerAction::SortLightweightInventory:
		if (BuildingLightweightInventory)
		{
			BuildingLightweightInventory->ExecuteSortInventory(static_cast<ENI_InventorySortRule>(IntParam), false);
		}
		break;
	case ENI_DemoControlServerAction::FilterSlots0to2Tools:
	{
		FNI_SlotFilterRule Rule;
		Rule.StartSlotIndex = 0;
		Rule.EndSlotIndex = 2;
		Rule.AllowedItemTags.AddTag(GameItems::Tools::Category.GetTag());
		MainInventory->AddSlotFilterRule(Rule);
		break;
	}
	case ENI_DemoControlServerAction::FilterBlacklistRedPotion:
	{
		FGameplayTagContainer Blocked;
		Blocked.AddTag(GameItems::Consumables::Potions::Red::Small.GetTag());
		MainInventory->SetContainerBlockedItemTags(Blocked);
		break;
	}
	case ENI_DemoControlServerAction::FilterAllowCraftablesOnly:
	{
		FGameplayTagContainer Allowed;
		Allowed.AddTag(GameItems::Craftables::Category.GetTag());
		MainInventory->SetContainerAllowedItemTags(Allowed);
		break;
	}
	case ENI_DemoControlServerAction::FilterClearAll:
		MainInventory->ClearSlotFilterRules();
		MainInventory->SetContainerAllowedItemTags(FGameplayTagContainer());
		MainInventory->SetContainerBlockedItemTags(FGameplayTagContainer());
		break;
	case ENI_DemoControlServerAction::CommitItemUse:
	case ENI_DemoControlServerAction::CommitItemUseAutoReload:
	case ENI_DemoControlServerAction::ReloadMagazine:
	{
		UNI_InventoryItem* Item = MainInventory->GetSelectedHotbarItem();
		if (!Item || !Item->GetItemManifest().GetFragment<FNI_MagazineFragment>())
		{
			for (UNI_InventoryItem* Candidate : MainInventory->GetAllInventoryItems())
			{
				if (IsValid(Candidate) && Candidate->GetItemManifest().GetFragment<FNI_MagazineFragment>())
				{
					Item = Candidate;
					break;
				}
			}
		}
		if (Item)
		{
			const FGameplayTag ItemTag = Item->GetItemTypeTag();
			bool bOk = false;
			int32 ReasonCode = 0;
			if (Action == ENI_DemoControlServerAction::CommitItemUse)
			{
				const FNI_ItemUseResult Res = MainInventory->CommitItemUse(Item, true, true);
				bOk = Res.bSuccess;
				ReasonCode = static_cast<int32>(Res.FailureReason);
			}
			else if (Action == ENI_DemoControlServerAction::CommitItemUseAutoReload)
			{
				const FNI_ItemUseWithAutoReloadResult Res = MainInventory->CommitItemUseWithAutoReload(Item, true);
				bOk = Res.UseResult.bSuccess || (Res.bAutoReloadAttempted && Res.ReloadResult.bSuccess);
				ReasonCode = static_cast<int32>(Res.bAutoReloadAttempted ? Res.ReloadResult.FailureReason : Res.UseResult.FailureReason);
			}
			else
			{
				const FNI_ItemReloadResult Res = MainInventory->ReloadItemMagazine(Item, -1);
				bOk = Res.bSuccess;
				ReasonCode = static_cast<int32>(Res.FailureReason);
			}
			Client_AppendAuditLog(TEXT("Weapon"), FString::Printf(TEXT("[%s] -> %s (Reason=%d)"), *ItemTag.ToString(), bOk ? TEXT("SUCCESS") : TEXT("FAILED"), ReasonCode), bOk ? FLinearColor::Green : FLinearColor::Yellow);
		}
		break;
	}
	case ENI_DemoControlServerAction::ApplyDurabilityLoss25:
	{
		UNI_InventoryItem* Item = MainInventory->GetSelectedHotbarItem();
		const FNI_DurabilityFragment* SelectedDur = Item ? Item->GetItemManifest().GetFragment<FNI_DurabilityFragment>() : nullptr;
		if (!SelectedDur || SelectedDur->GetConsumptionMode() != ENI_DurabilityConsumptionMode::Manual)
		{
			UNI_InventoryItem* FallbackAnyDur = nullptr;
			for (UNI_InventoryItem* Candidate : MainInventory->GetAllInventoryItems())
			{
				if (!IsValid(Candidate)) continue;
				if (const FNI_DurabilityFragment* DurFrag = Candidate->GetItemManifest().GetFragment<FNI_DurabilityFragment>())
				{
					if (DurFrag->GetConsumptionMode() == ENI_DurabilityConsumptionMode::Manual)
					{
						Item = Candidate;
						break;
					}
					if (!FallbackAnyDur) FallbackAnyDur = Candidate;
				}
			}
			if ((!Item || !SelectedDur) && FallbackAnyDur && (!Item || Item->GetItemManifest().GetFragment<FNI_DurabilityFragment>() == nullptr))
			{
				Item = FallbackAnyDur;
			}
		}
		if (Item)
		{
			const FGameplayTag ItemTag = Item->GetItemTypeTag();
			const FNI_ItemUseResult Res = MainInventory->ApplyItemDurabilityLoss(Item, 25.0f);
			Client_AppendAuditLog(TEXT("Durability"), FString::Printf(TEXT("ApplyItemDurabilityLoss(25) on [%s]: %s (Reason=%d)"), *ItemTag.ToString(), Res.bSuccess ? TEXT("SUCCESS") : TEXT("FAILED"), static_cast<int32>(Res.FailureReason)), Res.bSuccess ? FLinearColor::Green : FLinearColor::Yellow);
		}
		break;
	}
	case ENI_DemoControlServerAction::CommitEquippedItemUse:
		if (APawn* P = GetPawn())
			MainInventory->CommitEquippedItemUse(P, Equipment::Slot::MainHand.GetTag(), true, true);
		break;
	case ENI_DemoControlServerAction::ReloadEquippedMagazine:
		if (APawn* P = GetPawn())
			MainInventory->ReloadEquippedItemMagazine(P, Equipment::Slot::MainHand.GetTag(), -1);
		break;
	case ENI_DemoControlServerAction::ApplyEquippedDurabilityLoss25:
		if (APawn* P = GetPawn())
			MainInventory->ApplyEquippedItemDurabilityLoss(P, Equipment::Slot::MainHand.GetTag(), 25.0f);
		break;
	case ENI_DemoControlServerAction::SetSimulateOverTimeDrain:
		if (ANI_DemoCharacter* Char = Cast<ANI_DemoCharacter>(GetPawn()))
			Char->bSimulateOverTimeDurabilityDrain = (IntParam != 0);
		break;
	case ENI_DemoControlServerAction::SetAutoSyncHeldItem:
		if (ANI_DemoCharacter* Char = Cast<ANI_DemoCharacter>(GetPawn()))
		{
			if (UNI_HeldItemVisualComponent* Vis = Char->GetHeldItemVisualComponent())
			{
				if (FProperty* Prop = UNI_HeldItemVisualComponent::StaticClass()->FindPropertyByName(TEXT("bAutoSyncHeldItemWithHotbar")))
				{
					*Prop->ContainerPtrToValuePtr<bool>(Vis) = (IntParam != 0);
				}
			}
		}
		break;
	case ENI_DemoControlServerAction::SetSuppressExternalSwordMesh:
		if (ANI_DemoCharacter* Char = Cast<ANI_DemoCharacter>(GetPawn()))
		{
			if (UNI_HeldItemVisualComponent* Vis = Char->GetHeldItemVisualComponent())
			{
				const FGameplayTag SwordTag = GameItems::Weapons::ExternalSword.GetTag();
				if (IntParam != 0) Vis->AddExternallyPresentedItemTag(SwordTag);
				else Vis->RemoveExternallyPresentedItemTag(SwordTag);
			}
		}
		break;
	case ENI_DemoControlServerAction::SetEnableCustomItemUseHandler:
		if (ANI_DemoCharacter* Char = Cast<ANI_DemoCharacter>(GetPawn()))
			Char->bEnableCustomItemUseHandlerOverride = (IntParam != 0);
		break;
	case ENI_DemoControlServerAction::LightweightAddSeed50:
		if (BuildingLightweightInventory)
			BuildingLightweightInventory->TryAddItemByTag(GameItems::Materials::Seed.GetTag(), 50);
		break;
	case ENI_DemoControlServerAction::LightweightRemoveSeed20:
		if (BuildingLightweightInventory)
			BuildingLightweightInventory->TryRemoveItemByTag(GameItems::Materials::Seed.GetTag(), 20);
		break;
	case ENI_DemoControlServerAction::LightweightAddWeaponFail:
		if (BuildingLightweightInventory)
		{
			const FNI_InventoryOperationResult Res = BuildingLightweightInventory->TryAddItemByTag(GameItems::Craftables::ScorchPetalBlossom.GetTag(), 1);
			Client_AppendAuditLog(TEXT("Lightweight"), FString::Printf(TEXT("Add stateful weapon to Lightweight: %s (Reason=%d)"), Res.bSuccess ? TEXT("Unexpected Success") : TEXT("Rejected as Expected"), static_cast<int32>(Res.FailureReason)), Res.bSuccess ? FLinearColor::Red : FLinearColor::Green);
		}
		break;
	case ENI_DemoControlServerAction::TransferPotionsToChest:
		if (!TargetInv && bIsAdmin) TargetInv = MainInventory->FindInventoryComponentById(TEXT("Demo_Chest_SortTest"));
		if (!TargetInv && bIsAdmin) TargetInv = MainInventory->FindInventoryComponentById(TEXT("Demo_Chest_Filter"));
		if (TargetInv)
		{
			const FGameplayTag PotionParentTag = GameItems::Consumables::Potions::Category.GetTag();
			if (MainInventory->GetItemCountByTag(PotionParentTag, ENI_InventoryTagMatch::IncludeChildren) == 0)
			{
				MainInventory->TryAddItemByTag(GameItems::Consumables::Potions::Red::Small.GetTag(), 5);
			}
			const FNI_InventoryOperationResult Res = MainInventory->TransferItemsByTag(TargetInv, PotionParentTag, 2, ENI_InventoryTagMatch::IncludeChildren);
			Client_AppendAuditLog(TEXT("MultiInv"), FString::Printf(TEXT("TransferPotionsToChest (%s): %s (Changed=%d)"), *GetNameSafe(TargetInv->GetOwner()), Res.bSuccess ? TEXT("SUCCESS") : TEXT("FAILED"), Res.ChangedQuantity), Res.bSuccess ? FLinearColor::Green : FLinearColor::Red);
		}
		break;
	case ENI_DemoControlServerAction::TransferSeedByPersistentId:
	{
		const FName AuxId = BuildingLightweightInventory ? BuildingLightweightInventory->GetPersistentInventoryId() : NAME_None;
		UNI_InventoryBaseComponent* AuxComp = !AuxId.IsNone() ? MainInventory->FindInventoryComponentById(AuxId) : nullptr;
		if (!AuxComp) AuxComp = BuildingLightweightInventory;
		if (AuxComp)
		{
			const FGameplayTag SeedTag = GameItems::Materials::Seed.GetTag();
			if (MainInventory->GetItemCountByTag(SeedTag) < 5)
			{
				MainInventory->TryAddItemByTag(SeedTag, 10);
			}
			const FNI_InventoryOperationResult Res = MainInventory->TransferItemsByTag(AuxComp, SeedTag, 5);
			Client_AppendAuditLog(TEXT("MultiInv"), FString::Printf(TEXT("Transfer Seed via PersistentId '%s': %s (Main=%d, Aux=%d)"), *AuxId.ToString(), Res.bSuccess ? TEXT("SUCCESS") : TEXT("FAILED"), MainInventory->GetItemCountByTag(SeedTag), AuxComp->GetItemCountByTag(SeedTag)), Res.bSuccess ? FLinearColor::Green : FLinearColor::Red);
		}
		break;
	}
	case ENI_DemoControlServerAction::SetMaxInteractionDistance:
		if (!bIsAdmin)
		{
			Client_AppendAuditLog(TEXT("Authority"), TEXT("Rejected: Admin authority required to modify interaction distance."), FLinearColor::Yellow);
			break;
		}
		if (!TargetInv) TargetInv = MainInventory->FindInventoryComponentById(TEXT("Demo_Chest_SpatialSecurity"));
		if (TargetInv) TargetInv->SetMaxInteractionDistance(FMath::Clamp(FloatParam, 50.0f, 5000.0f));
		break;
	case ENI_DemoControlServerAction::SetLockTimeoutSeconds:
		if (!bIsAdmin)
		{
			Client_AppendAuditLog(TEXT("Authority"), TEXT("Rejected: Admin authority required to modify lock timeout."), FLinearColor::Yellow);
			break;
		}
		if (!TargetInv) TargetInv = MainInventory->FindInventoryComponentById(TEXT("Demo_Chest_LockTimeout"));
		if (TargetInv) TargetInv->SetInteractionLockTimeout(true, FMath::Clamp(FloatParam, 1.0f, 300.0f));
		break;
	case ENI_DemoControlServerAction::SpawnDummyAcquireLock:
		if (!bIsAdmin)
		{
			Client_AppendAuditLog(TEXT("Authority"), TEXT("Rejected: Admin authority required to spawn lock test dummy."), FLinearColor::Yellow);
			break;
		}
		if (!TargetInv) TargetInv = MainInventory->FindInventoryComponentById(TEXT("Demo_Chest_LockTimeout"));
		if (TargetInv && GetWorld())
		{
			if (ServerSpawnedDummyActor) ServerSpawnedDummyActor->Destroy();
			if (MainInventory->GetActiveInteractionTargetInventory() == TargetInv)
			{
				MainInventory->EndInventoryInteraction();
			}
			TargetInv->SetInteractionPermissions(true, true, true);
			const FVector ChestLoc = TargetInv->GetOwner() ? TargetInv->GetOwner()->GetActorLocation() : FVector::ZeroVector;
			ServerSpawnedDummyActor = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), ChestLoc + FVector(80.f, 0.f, 0.f), FRotator::ZeroRotator);
			const bool bLocked = TargetInv->TryBeginInventoryInteraction(ServerSpawnedDummyActor);
			Client_AppendAuditLog(TEXT("Lock"), FString::Printf(TEXT("Dummy %s lock acquire on %s: %s"), *GetNameSafe(ServerSpawnedDummyActor), *GetNameSafe(TargetInv->GetOwner()), bLocked ? TEXT("LOCKED") : TEXT("FAILED")), bLocked ? FLinearColor(1.f, 0.65f, 0.f) : FLinearColor::Red);
		}
		break;
	case ENI_DemoControlServerAction::DestroyDummyHoldingLock:
		if (!bIsAdmin)
		{
			Client_AppendAuditLog(TEXT("Authority"), TEXT("Rejected: Admin authority required to destroy lock test dummy."), FLinearColor::Yellow);
			break;
		}
		if (!TargetInv) TargetInv = MainInventory->FindInventoryComponentById(TEXT("Demo_Chest_LockTimeout"));
		if (ServerSpawnedDummyActor)
		{
			ServerSpawnedDummyActor->Destroy();
			ServerSpawnedDummyActor = nullptr;
			if (TargetInv) TargetInv->EndInventoryInteraction();
			Client_AppendAuditLog(TEXT("Lock"), TEXT("Destroyed dummy actor holding lock; lock released"), FLinearColor::Green);
		}
		break;
	case ENI_DemoControlServerAction::RefreshLockHeartbeat:
		if (!bIsAdmin)
		{
			Client_AppendAuditLog(TEXT("Authority"), TEXT("Rejected: Admin authority required to refresh lock test heartbeat."), FLinearColor::Yellow);
			break;
		}
		if (!TargetInv) TargetInv = MainInventory->FindInventoryComponentById(TEXT("Demo_Chest_LockTimeout"));
		if (TargetInv)
		{
			AActor* Holder = ServerSpawnedDummyActor ? ServerSpawnedDummyActor.Get() : GetPawn();
			const bool bOk = TargetInv->RefreshInteractionLockHeartbeat(Holder);
			Client_AppendAuditLog(TEXT("Lock"), FString::Printf(TEXT("RefreshInteractionLockHeartbeat: %s"), bOk ? TEXT("SUCCESS") : TEXT("FAILED")), bOk ? FLinearColor::Green : FLinearColor::Yellow);
		}
		break;
	case ENI_DemoControlServerAction::SendMaliciousShopCommand:
	{
		UNI_InventoryBaseComponent* Target = TargetInv;
		if (!Target) Target = MainInventory->FindInventoryComponentById(TEXT("Shop_InfiniteGeneral"));
		if (!Target) Target = MainInventory.Get();
		FNI_InventoryCommand MaliciousCmd;
		MaliciousCmd.CommandId = FNI_InventoryCommandId::GenerateNew();
		MaliciousCmd.CommandType = Target->IsShopInventory() ? ENI_InventoryCommandType::Drop : ENI_InventoryCommandType::Buy;
		MaliciousCmd.SourceSlotIndex = 0;
		MaliciousCmd.TargetSlotIndex = 0;
		MaliciousCmd.Quantity = 1;
		MaliciousCmd.TargetInventory = Target->IsShopInventory() ? Target : MainInventory.Get();
		MaliciousCmd.SourceInventoryId = Target->GetPersistentInventoryId();
		MaliciousCmd.TargetInventoryId = MaliciousCmd.TargetInventory->GetPersistentInventoryId();
		const FNI_InventoryTransactionResult Result = MainInventory->ExecuteInventoryCommand(MaliciousCmd);
		Client_AppendAuditLog(TEXT("Security"), FString::Printf(TEXT("Malicious shop command rejected as expected: Success=%d, Reason=%d"), Result.bSuccess, static_cast<int32>(Result.FailureReason)), Result.bSuccess ? FLinearColor::Red : FLinearColor::Green);
		break;
	}
	case ENI_DemoControlServerAction::SaveWorldInventories:
	{
		if (!bIsAdmin)
		{
			Client_AppendAuditLog(TEXT("Authority"), TEXT("Rejected: Admin authority required to save world inventories."), FLinearColor::Yellow);
			break;
		}
		const bool bSaved = UNI_SaveGame::SaveWorldInventoriesToSlot(this, TEXT("DemoSlot_01"));
		Client_AppendAuditLog(TEXT("Save"), FString::Printf(TEXT("Server SaveWorldInventoriesToSlot: %s"), bSaved ? TEXT("SUCCESS") : TEXT("FAILED")), bSaved ? FLinearColor::Green : FLinearColor::Red);
		break;
	}
	case ENI_DemoControlServerAction::LoadWorldInventories:
	{
		if (!bIsAdmin)
		{
			Client_AppendAuditLog(TEXT("Authority"), TEXT("Rejected: Admin authority required to load world inventories."), FLinearColor::Yellow);
			break;
		}
		int32 SavedInventoryCount = 0;
		int32 SavedPickedUpCount = 0;
		if (const UNI_SaveGame* SaveObj = UNI_SaveGame::LoadFromSlot(TEXT("DemoSlot_01"), 0, false))
		{
			SavedInventoryCount = SaveObj->Inventories.Num();
			SavedPickedUpCount = SaveObj->PickedUpWorldActorIds.Num();
		}
		const int32 LoadedCount = UNI_SaveGame::LoadWorldInventoriesFromSlot(this, TEXT("DemoSlot_01"));
		MainInventory->SetAllowNestedContainers(true);
		Client_AppendAuditLog(TEXT("Save"),
			FString::Printf(TEXT("LoadWorldInventoriesFromSlot: Restored %d/%d inventories, purged %d picked-up world actors, Lost&Found=%d"),
				LoadedCount, SavedInventoryCount, SavedPickedUpCount, MainInventory->GetLostAndFoundItems().Num()),
			FLinearColor::Green);
		break;
	}
	case ENI_DemoControlServerAction::InjectCorruptedSaveData:
	{
		if (!bIsAdmin)
		{
			Client_AppendAuditLog(TEXT("Authority"), TEXT("Rejected: Admin authority required to inject corrupted save test data."), FLinearColor::Yellow);
			break;
		}
		FNI_LostAndFoundEntry Entry;
		Entry.OriginalTag = GameItems::Consumables::Potions::Red::Small.GetTag();
		Entry.StackCount = 5;
		Entry.SavedSlotIndex = 99;
		Entry.FailureReasonTag = NI::LostAndFound::Reason::MissingDefinition.GetTag();
		Entry.LostTimestamp = FDateTime::UtcNow();
		MainInventory->AddLostAndFoundEntry(Entry);
		MainInventory->IncrementServerRevision();
		if (AActor* OwnerActor = MainInventory->GetOwner()) OwnerActor->ForceNetUpdate();
		Client_AppendAuditLog(TEXT("LostAndFound"), TEXT("Server injected corrupted item into Lost & Found"), FLinearColor::Yellow);
		break;
	}
	case ENI_DemoControlServerAction::ClaimLostAndFound:
	{
		const bool bClaimed = MainInventory->TryClaimLostAndFoundEntry(0);
		if (AActor* OwnerActor = MainInventory->GetOwner()) OwnerActor->ForceNetUpdate();
		Client_AppendAuditLog(TEXT("LostAndFound"), FString::Printf(TEXT("Claim Lost & Found entry 0: %s"), bClaimed ? TEXT("SUCCESS") : TEXT("FAILED")), bClaimed ? FLinearColor::Green : FLinearColor::Red);
		break;
	}
	case ENI_DemoControlServerAction::ForceIncrementServerRevision15:
		for (int32 i = 0; i < 15; ++i) MainInventory->IncrementServerRevision();
		Client_AppendAuditLog(TEXT("Revision"), FString::Printf(TEXT("ServerRevision incremented +15 -> %lld"), MainInventory->GetServerRevision()), FLinearColor(0.f, 0.9f, 0.93f));
		break;
	case ENI_DemoControlServerAction::SendDuplicateCommandId:
	{
		FNI_InventoryCommand Command;
		Command.CommandId = FNI_InventoryCommandId::GenerateNew(1);
		Command.ClientViewRevision = MainInventory->GetServerRevision();
		Command.CommandType = ENI_InventoryCommandType::Sort;
		Command.TargetInventory = MainInventory;
		Command.TargetInventoryId = MainInventory->GetPersistentInventoryId();
		Command.SourceInventoryId = MainInventory->GetPersistentInventoryId();

		const FNI_InventoryTransactionResult Result1 = MainInventory->ExecuteInventoryCommand(Command);
		const int64 RevAfter1 = MainInventory->GetServerRevision();
		const FNI_InventoryTransactionResult Result2 = MainInventory->ExecuteInventoryCommand(Command);
		const int64 RevAfter2 = MainInventory->GetServerRevision();
		const bool bIdempotent = (Result2.bSuccess == Result1.bSuccess) && (RevAfter1 == RevAfter2);
		Client_AppendAuditLog(TEXT("Idempotency"), FString::Printf(TEXT("Duplicate CommandId test: %s (Rev1=%lld, Rev2=%lld)"), bIdempotent ? TEXT("IDEMPOTENT_CACHED") : TEXT("FAILED"), RevAfter1, RevAfter2), bIdempotent ? FLinearColor::Green : FLinearColor::Red);
		break;
	}
	case ENI_DemoControlServerAction::BindSelfNestingContainerId:
	{
		if (!bIsAdmin)
		{
			Client_AppendAuditLog(TEXT("Authority"), TEXT("Rejected: Admin authority required to bind self-nesting container test ID."), FLinearColor::Yellow);
			break;
		}
		FNI_ItemInstanceId ContainerId;
		for (UNI_InventoryItem* Item : MainInventory->GetAllInventoryItems())
		{
			if (IsValid(Item) && Item->GetItemTypeTag().MatchesTag(GameItems::Container.GetTag()))
			{
				ContainerId = Item->GetItemInstanceId();
				break;
			}
		}
		if (!ContainerId.IsValid() && GetWorld())
		{
			for (TActorIterator<ANI_ItemBaseActor> It(GetWorld()); It; ++It)
			{
				if (UNI_ItemComponent* ItemComp = It->GetItemComponent())
				{
					if (ItemComp->GetItemManifest().GetItemTypeTag().MatchesTag(GameItems::Container.GetTag()))
					{
						ContainerId = ItemComp->GetItemManifest().GetInstanceId();
						break;
					}
				}
			}
		}
		if (!ContainerId.IsValid()) ContainerId = FNI_ItemInstanceId::GenerateNew();

		if (TargetInv && TargetInv != MainInventory)
		{
			TargetInv->SetContainerItemInstanceId(ContainerId);
			TargetInv->SetAllowNestedContainers(true);
		}

		if (UWorld* World = GetWorld())
		{
			for (TActorIterator<ANI_InventoryInteractableActor> It(World); It; ++It)
			{
				if (UNI_InventoryBaseComponent* ChestInv = It->GetInventoryComponent())
				{
					if (ChestInv->GetPersistentInventoryId() == TEXT("Demo_Chest_Filter"))
					{
						ChestInv->SetContainerItemInstanceId(ContainerId);
						ChestInv->SetAllowNestedContainers(true);
					}
				}
			}
		}

		Client_AppendAuditLog(TEXT("Security"), FString::Printf(TEXT("Bound ContainerInstanceId=%s to Chest_1 & TargetInv (bAllowNestedContainers=true)"), *ContainerId.ToString()), FLinearColor::Yellow);
		break;
	}
	case ENI_DemoControlServerAction::SimulatePhysicsDrift:
		if (!bIsAdmin)
		{
			Client_AppendAuditLog(TEXT("Authority"), TEXT("Rejected: Admin authority required to trigger world physics drift."), FLinearColor::Yellow);
			break;
		}
		if (UWorld* World = GetWorld())
		{
			for (TActorIterator<ANI_ItemBaseActor> It(World); It; ++It)
			{
				if (It->GetName().Contains(TEXT("Pickup_Persist_PhysicsDrift")) || It->ActorHasTag(FName(TEXT("Pickup_Persist_PhysicsDrift"))))
				{
					It->SetActorLocation(It->GetActorLocation() + FVector(0.f, 300.f, 0.f));
					It->ForceNetUpdate();
					Client_AppendAuditLog(TEXT("PhysicsDrift"), TEXT("Displaced Pickup_Persist_PhysicsDrift by +300cm on Y axis"), FLinearColor::Green);
					break;
				}
			}
		}
		break;
	case ENI_DemoControlServerAction::FilterSlots0to19BlockSeed:
	{
		FNI_SlotFilterRule Rule;
		Rule.StartSlotIndex = 0;
		Rule.EndSlotIndex = 19;
		Rule.BlockedItemTags.AddTag(GameItems::Materials::Seed.GetTag());
		MainInventory->AddSlotFilterRule(Rule);
		Client_AppendAuditLog(TEXT("Filter"), TEXT("Added SlotFilterRule: Slots 0..19 block GameItems.Materials.Seed (Slots 20+ still accept Seed)"), FLinearColor::Yellow);
		break;
	}
	case ENI_DemoControlServerAction::FilterSlots0to4BlockWeapons:
	{
		FNI_SlotFilterRule Rule;
		Rule.StartSlotIndex = 0;
		Rule.EndSlotIndex = 4;
		Rule.BlockedItemTags.AddTag(GameItems::Weapons::Category.GetTag());
		Rule.BlockedItemTags.AddTag(GameItems::Craftables::ScorchPetalBlossom.GetTag());
		MainInventory->AddSlotFilterRule(Rule);
		Client_AppendAuditLog(TEXT("Filter"), TEXT("Added SlotFilterRule: Hotbar Slots 0..4 block Weapons"), FLinearColor::Yellow);
		break;
	}
	case ENI_DemoControlServerAction::SortByPriceDescending:
	{
		UNI_InventoryBaseComponent* SortTarget = (IsValid(TargetInvParam) && (bIsAdmin || TargetInvParam == MainInventory || TargetInvParam == ActiveInteractionTarget))
			? TargetInvParam
			: MainInventory.Get();
		if (!SortTarget) break;

		const bool bIncludeHotbar = (IntParam != 0);

		auto ResolveManifestUnitPrice = [this](const FNI_ItemManifest& Manifest) -> int32
		{
			if (const FNI_PriceFragment* BuyFrag = Manifest.GetFragmentByTag<FNI_PriceFragment>(FragmentTags::BuyPriceFragment.GetTag())) return BuyFrag->GetPrice();
			for (const TInstancedStruct<FNI_ItemFragment>& FragInst : Manifest.GetFragments())
			{
				if (const FNI_PriceFragment* PriceFrag = FragInst.GetPtr<FNI_PriceFragment>()) return PriceFrag->GetPrice();
			}
			if (const UNI_ItemDefinition* Def = UNI_ItemRegistrySubsystem::FindDefinition(this, Manifest.GetItemTypeTag()))
			{
				const FNI_ItemManifest DefManifest = Def->BuildManifest(1);
				if (const FNI_PriceFragment* DefBuyFrag = DefManifest.GetFragmentByTag<FNI_PriceFragment>(FragmentTags::BuyPriceFragment.GetTag())) return DefBuyFrag->GetPrice();
				for (const TInstancedStruct<FNI_ItemFragment>& FragInst : DefManifest.GetFragments())
				{
					if (const FNI_PriceFragment* PriceFrag = FragInst.GetPtr<FNI_PriceFragment>()) return PriceFrag->GetPrice();
				}
			}
			return 0;
		};

		if (SortTarget->GetStorageMode() == ENI_InventoryStorageMode::Itemized)
		{
			const int32 ProtectedCount = (!bIncludeHotbar && SortTarget == MainInventory) ? SortTarget->GetHotbarSlotCount() : 0;
			const int32 MaxSlots = SortTarget->GetInventorySlotCount();

			struct FPriceSortEntry
			{
				UNI_InventoryItem* Item = nullptr;
				int32 Price = 0;
				int32 StackCount = 0;
				FString TagStr;
				FString InstanceIdStr;
			};

			TArray<FPriceSortEntry> SortEntries;
			for (int32 SlotIdx = ProtectedCount; SlotIdx < MaxSlots; ++SlotIdx)
			{
				UNI_InventoryItem* Item = SortTarget->GetItemAtSlot(SlotIdx);
				if (!IsValid(Item)) continue;

				FPriceSortEntry Entry;
				Entry.Item = Item;
				Entry.Price = ResolveManifestUnitPrice(Item->GetItemManifest());
				Entry.StackCount = Item->GetTotalStackCount();
				Entry.TagStr = Item->GetItemTypeTag().ToString();
				Entry.InstanceIdStr = Item->GetItemInstanceId().ToString();
				SortEntries.Add(MoveTemp(Entry));
			}

			SortEntries.Sort([](const FPriceSortEntry& A, const FPriceSortEntry& B)
			{
				if (A.Price != B.Price) return A.Price > B.Price;
				if (A.StackCount != B.StackCount) return A.StackCount > B.StackCount;
				if (A.TagStr != B.TagStr) return A.TagStr < B.TagStr;
				return A.InstanceIdStr < B.InstanceIdStr;
			});

			TSet<int32> AssignedSlots;
			TArray<TPair<UNI_InventoryItem*, int32>> PlacementPlan;
			PlacementPlan.Reserve(SortEntries.Num());
			for (const FPriceSortEntry& Entry : SortEntries)
			{
				int32 AssignedSlot = INDEX_NONE;
				for (int32 SlotIdx = ProtectedCount; SlotIdx < MaxSlots; ++SlotIdx)
				{
					if (AssignedSlots.Contains(SlotIdx)) continue;
					if (SortTarget->CanSlotAcceptManifest(SlotIdx, Entry.Item->GetItemManifest()))
					{
						AssignedSlot = SlotIdx;
						break;
					}
				}
				if (AssignedSlot == INDEX_NONE)
				{
					const int32 CurrentSlot = Entry.Item->GetSlotIndex();
					if (CurrentSlot >= ProtectedCount && !AssignedSlots.Contains(CurrentSlot)) AssignedSlot = CurrentSlot;
				}
				if (AssignedSlot != INDEX_NONE)
				{
					AssignedSlots.Add(AssignedSlot);
					PlacementPlan.Emplace(Entry.Item, AssignedSlot);
				}
			}

			auto RunSlotCmd = [SortTarget](ENI_InventoryCommandType CmdType, int32 FromSlot, int32 ToSlot, UNI_InventoryItem* MovingItem) -> bool
			{
				if (!IsValid(MovingItem)) return false;
				FNI_InventoryCommand Cmd;
				Cmd.CommandId = FNI_InventoryCommandId::GenerateNew();
				Cmd.CommandType = CmdType;
				Cmd.SourceSide = ENI_InventoryInteractionSide::Player;
				Cmd.TargetSide = ENI_InventoryInteractionSide::Player;
				Cmd.SourceSlotIndex = FromSlot;
				Cmd.TargetSlotIndex = ToSlot;
				Cmd.Quantity = MovingItem->GetTotalStackCount();
				Cmd.TargetInstanceId = MovingItem->GetItemInstanceId();
				Cmd.ClientViewRevision = SortTarget->GetServerRevision();
				Cmd.SourceInventoryId = SortTarget->GetPersistentInventoryId();
				Cmd.TargetInventoryId = SortTarget->GetPersistentInventoryId();
				Cmd.TargetInventory = SortTarget;
				return SortTarget->ExecuteInventoryCommand(Cmd).bSuccess;
			};

			SortTarget->BeginTransaction();
			for (const TPair<UNI_InventoryItem*, int32>& Step : PlacementPlan)
			{
				UNI_InventoryItem* Item = Step.Key;
				const int32 TargetSlot = Step.Value;
				if (!IsValid(Item)) continue;

				const int32 CurrentSlot = SortTarget->FindSlotByInstanceId(Item->GetItemInstanceId());
				if (CurrentSlot == INDEX_NONE || CurrentSlot == TargetSlot) continue;

				UNI_InventoryItem* Occupant = SortTarget->GetItemAtSlot(TargetSlot);
				if (!IsValid(Occupant))
				{
					RunSlotCmd(ENI_InventoryCommandType::Move, CurrentSlot, TargetSlot, Item);
				}
				else if (!RunSlotCmd(ENI_InventoryCommandType::Swap, CurrentSlot, TargetSlot, Item))
				{
					for (int32 SpareSlot = ProtectedCount; SpareSlot < MaxSlots; ++SpareSlot)
					{
						if (IsValid(SortTarget->GetItemAtSlot(SpareSlot))) continue;
						if (!SortTarget->CanSlotAcceptManifest(SpareSlot, Occupant->GetItemManifest())) continue;
						if (RunSlotCmd(ENI_InventoryCommandType::Move, TargetSlot, SpareSlot, Occupant))
						{
							RunSlotCmd(ENI_InventoryCommandType::Move, CurrentSlot, TargetSlot, Item);
						}
						break;
					}
				}
			}
			SortTarget->EndTransaction(true);

			Client_AppendAuditLog(TEXT("Sort"), FString::Printf(TEXT("Sorted [%s] by PriceDescending (IncludeHotbar=%d)"), *GetNameSafe(SortTarget->GetOwner()), bIncludeHotbar ? 1 : 0), FLinearColor::Green);
		}
		break;
	}
	case ENI_DemoControlServerAction::ResetWorldState:
		if (!bIsAdmin)
		{
			Client_AppendAuditLog(TEXT("Authority"), TEXT("Rejected: Admin authority required to reset world state."), FLinearColor::Yellow);
			break;
		}
		if (ANI_DemoGameMode* DemoGM = GetWorld() ? GetWorld()->GetAuthGameMode<ANI_DemoGameMode>() : nullptr)
		{
			DemoGM->ResetDemoWorldState(this);
			Client_AppendAuditLog(TEXT("Reset"), TEXT("Reset Player Inventory, Equipment, Aux Bag, Chest_Persistent & Zone H World Pickups to clean baseline"), FLinearColor(0.25f, 0.95f, 0.65f));
		}
		break;
	case ENI_DemoControlServerAction::SimulatePredictionRejectRollback:
	{
		if (MainInventory->GetAllInventoryItems().IsEmpty())
		{
			MainInventory->TryAddItemByTag(GameItems::Materials::Seed.GetTag(), 5);
		}
		int32 SourceSlot = INDEX_NONE;
		int32 EmptySlot = INDEX_NONE;
		const int32 TotalSlots = MainInventory->GetInventorySlotCount();
		for (int32 i = 0; i < TotalSlots; ++i)
		{
			if (SourceSlot == INDEX_NONE && MainInventory->GetItemAtSlot(i)) SourceSlot = i;
			else if (EmptySlot == INDEX_NONE && !MainInventory->GetItemAtSlot(i)) EmptySlot = i;
		}
		if (SourceSlot != INDEX_NONE && EmptySlot != INDEX_NONE)
		{
			FNI_InventoryCommand BadCmd;
			BadCmd.CommandId = FNI_InventoryCommandId::GenerateNew();
			BadCmd.CommandType = ENI_InventoryCommandType::Move;
			BadCmd.SourceSlotIndex = SourceSlot;
			BadCmd.TargetSlotIndex = EmptySlot;
			BadCmd.Quantity = 1;
			BadCmd.TargetInstanceId = FNI_ItemInstanceId::GenerateNew();
			BadCmd.ClientViewRevision = FMath::Max<int64>(0, MainInventory->GetServerRevision() - 25);
			BadCmd.SourceInventoryId = MainInventory->GetPersistentInventoryId();
			BadCmd.TargetInventoryId = MainInventory->GetPersistentInventoryId();
			BadCmd.TargetInventory = MainInventory;
			const FNI_InventoryTransactionResult RejectRes = MainInventory->ExecuteInventoryCommand(BadCmd);
			Client_AppendAuditLog(TEXT("Prediction"),
				FString::Printf(TEXT("Server rejected stale/mismatched prediction -> Rollback verified (Success=%d, FailureReason=%d)"),
					RejectRes.bSuccess ? 1 : 0, static_cast<int32>(RejectRes.FailureReason)),
				RejectRes.bSuccess ? FLinearColor::Red : FLinearColor::Green);
		}
		break;
	}
	case ENI_DemoControlServerAction::DropSelectedHotbarItem:
	{
		const int32 SelectedIdx = MainInventory->GetSelectedHotbarIndex();
		UNI_InventoryItem* SelectedItem = MainInventory->GetItemAtSlot(SelectedIdx);
		if (!IsValid(SelectedItem))
		{
			Client_AppendAuditLog(TEXT("Drop"), FString::Printf(TEXT("Hotbar slot %d is empty"), SelectedIdx), FLinearColor::Yellow);
			break;
		}
		const FGameplayTag SelectedItemTag = SelectedItem->GetItemTypeTag();
		FNI_InventoryCommand DropCmd;
		DropCmd.CommandId = FNI_InventoryCommandId::GenerateNew();
		DropCmd.CommandType = ENI_InventoryCommandType::Drop;
		DropCmd.SourceSlotIndex = SelectedIdx;
		DropCmd.Quantity = SelectedItem->GetTotalStackCount();
		DropCmd.TargetInstanceId = SelectedItem->GetItemInstanceId();
		DropCmd.ClientViewRevision = MainInventory->GetServerRevision();
		DropCmd.SourceInventoryId = MainInventory->GetPersistentInventoryId();
		const FNI_InventoryTransactionResult DropRes = MainInventory->ExecuteInventoryCommand(DropCmd);
		Client_AppendAuditLog(TEXT("Drop"),
			FString::Printf(TEXT("Drop [%s] x%d -> %s (Reason=%d)"),
				*SelectedItemTag.ToString(), DropCmd.Quantity,
				DropRes.bSuccess ? TEXT("SUCCESS") : TEXT("ATOMIC_ROLLBACK"),
				static_cast<int32>(DropRes.FailureReason)),
			DropRes.bSuccess ? FLinearColor::Green : FLinearColor::Yellow);
		break;
	}
	default:
		break;
	}
#else
	(void)Action; (void)TagParam; (void)IntParam; (void)FloatParam; (void)StrParam; (void)TargetInvParam;
#endif
}
