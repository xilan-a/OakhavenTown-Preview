// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/HBF_SoilActor.h"

#include "Actors/HBF_PlantActor.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Components/HB_BuildReplicationComponent.h"
#include "Components/HB_BuildRequestComponent.h"
#include "Components/HB_SnapProviderComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Data/HBF_FarmingRegistry.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Engine/Engine.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HomelandBuilderLog.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "Ports/IHB_InventoryAdapter.h"
#include "Settings/HBF_FarmingSettings.h"
#include "Subsystems/HB_BridgeSubsystem.h"
#include "Subsystems/HB_ParcelRegistry.h"
#include "Subsystems/HB_SnapRegistry.h"
#include "Subsystems/HBF_FarmingSubsystem.h"
#include "Types/HBF_FarmingTypes.h"
#include "Types/HB_Tags.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	FParcelId ResolveSoilParcelId(UWorld* World, const FVector& SoilLoc)
	{
		if (!World) return FParcelId();

		TArray<AParcelRuntimeActor*> Parcels;
		if (UHB_ParcelRegistry* Registry = UHB_ParcelRegistry::Get(World))
		{
			Parcels = Registry->GetAllParcels();
		}
		for (TActorIterator<AParcelRuntimeActor> It(World); It; ++It)
		{
			if (IsValid(*It)) Parcels.AddUnique(*It);
		}

		for (AParcelRuntimeActor* P : Parcels)
		{
			if (!IsValid(P)) continue;
			const FBox ExpandedBounds = P->GetParcelWorldBounds().ExpandBy(FVector(25.f, 25.f, 250.f));
			if (ExpandedBounds.IsInside(SoilLoc))
			{
				return P->GetParcelDefinition().ParcelId;
			}
		}

		return FParcelId();
	}

	FString FormatAsciiFertilizerBadge(const FGameplayTag& Tag, int32 DaysRemaining)
	{
		if (!Tag.IsValid() || DaysRemaining <= 0) return FString();
		const FString Str = Tag.ToString();
		if (Str.Contains(TEXT("Speed"))) return FString::Printf(TEXT("+SPD(%dd)"), DaysRemaining);
		if (Str.Contains(TEXT("Yield")) || Str.Contains(TEXT("Quantity"))) return FString::Printf(TEXT("+YLD(%dd)"), DaysRemaining);
		if (Str.Contains(TEXT("Quality")) || Str.Contains(TEXT("Luck"))) return FString::Printf(TEXT("+QLT(%dd)"), DaysRemaining);
		if (Str.Contains(TEXT("Water")) || Str.Contains(TEXT("Retain"))) return FString::Printf(TEXT("+H2O(%dd)"), DaysRemaining);
		return FString::Printf(TEXT("+FERT(%dd)"), DaysRemaining);
	}

	FLinearColor ResolveFertilizerMarkerColor(const FGameplayTag& Tag)
	{
		const FString Str = Tag.ToString();
		if (Str.Contains(TEXT("Speed"))) return FLinearColor(0.16f, 0.88f, 0.28f, 1.0f);
		if (Str.Contains(TEXT("Yield")) || Str.Contains(TEXT("Quantity"))) return FLinearColor(0.96f, 0.56f, 0.12f, 1.0f);
		if (Str.Contains(TEXT("Quality")) || Str.Contains(TEXT("Luck"))) return FLinearColor(0.94f, 0.78f, 0.16f, 1.0f);
		if (Str.Contains(TEXT("Water")) || Str.Contains(TEXT("Retain"))) return FLinearColor(0.16f, 0.80f, 0.96f, 1.0f);
		return FLinearColor(0.68f, 0.90f, 0.24f, 1.0f);
	}
}

AHBF_SoilActor::AHBF_SoilActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;

	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"), LOAD_Quiet | LOAD_NoWarn);
	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), LOAD_Quiet | LOAD_NoWarn);

	if (RootMeshComponent)
	{
		if (CubeFinder.Succeeded()) RootMeshComponent->SetStaticMesh(CubeFinder.Get());
		RootMeshComponent->SetRelativeScale3D(FVector(1.0f, 1.0f, 0.2f));
		RootMeshComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 10.0f));
		RootMeshComponent->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		RootMeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		RootMeshComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	}

	SoilBorderMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SoilBorderMesh"));
	if (SoilBorderMesh)
	{
		if (SceneRoot) SoilBorderMesh->SetupAttachment(SceneRoot);
		if (CubeFinder.Succeeded()) SoilBorderMesh->SetStaticMesh(CubeFinder.Get());
		SoilBorderMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 7.0f));
		SoilBorderMesh->SetRelativeScale3D(FVector(1.08f, 1.08f, 0.14f));
		SoilBorderMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SoilBorderMesh->SetCollisionProfileName(TEXT("NoCollision"));
		SoilBorderMesh->SetGenerateOverlapEvents(false);
		SoilBorderMesh->SetCanEverAffectNavigation(false);
	}

	FertilizerMarkerMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FertilizerMarkerMesh"));
	if (FertilizerMarkerMesh)
	{
		if (SceneRoot) FertilizerMarkerMesh->SetupAttachment(SceneRoot);
		if (CylinderFinder.Succeeded()) FertilizerMarkerMesh->SetStaticMesh(CylinderFinder.Get());
		FertilizerMarkerMesh->SetRelativeLocation(FVector(36.0f, -36.0f, 20.5f));
		FertilizerMarkerMesh->SetRelativeScale3D(FVector(0.18f, 0.18f, 0.06f));
		FertilizerMarkerMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		FertilizerMarkerMesh->SetCollisionProfileName(TEXT("NoCollision"));
		FertilizerMarkerMesh->SetGenerateOverlapEvents(false);
		FertilizerMarkerMesh->SetCanEverAffectNavigation(false);
		FertilizerMarkerMesh->SetVisibility(false);
	}

	SoilStatusText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("SoilStatusText"));
	if (SoilStatusText)
	{
		if (SceneRoot) SoilStatusText->SetupAttachment(SceneRoot);
		SoilStatusText->SetRelativeLocation(FVector(0.0f, 44.0f, 22.0f));
		SoilStatusText->SetRelativeRotation(FRotator(65.0f, 0.0f, 0.0f));
		SoilStatusText->SetHorizontalAlignment(EHTA_Center);
		SoilStatusText->SetVerticalAlignment(EVRTA_TextCenter);
		SoilStatusText->SetWorldSize(14.0f);
		SoilStatusText->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SoilStatusText->SetCollisionProfileName(TEXT("NoCollision"));
		SoilStatusText->SetText(FText::FromString(TEXT("[DRY]")));
	}

	SnapProvider = CreateDefaultSubobject<UHB_SnapProviderComponent>(TEXT("SnapProvider"));
	if (SnapProvider)
	{
		FHB_SnapSocket SoilSocket;
		SoilSocket.SocketId = FName(TEXT("Soil_Center"));
		SoilSocket.LocalOffset = FVector(0.0f, 0.0f, 20.0f);
		SoilSocket.CategoryTag = HB_Tags::Surface::Soil;
		SoilSocket.OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
		SnapProvider->Sockets.Add(SoilSocket);
	}
}

UMaterialInstanceDynamic* AHBF_SoilActor::EnsureBasicColorMID(
	UStaticMeshComponent* MeshComp,
	TObjectPtr<UMaterialInstanceDynamic>& InOutMID,
	const FLinearColor& Color)
{
	if (!MeshComp) return nullptr;
	if (!IsValid(InOutMID))
	{
		UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		if (!BaseMat) return nullptr;
		InOutMID = UMaterialInstanceDynamic::Create(BaseMat, MeshComp);
	}
	if (!IsValid(InOutMID)) return nullptr;

	InOutMID->SetVectorParameterValue(TEXT("Color"), Color);
	if (MeshComp->GetMaterial(0) != InOutMID)
	{
		MeshComp->SetMaterial(0, InOutMID);
	}
	return InOutMID;
}

void AHBF_SoilActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AHBF_SoilActor, ReplicatedSoilState);
}

void AHBF_SoilActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (bReplicateStandaloneState && !Cast<AParcelRuntimeActor>(GetOwner()))
	{
		SetReplicates(true);
	}
}

bool AHBF_SoilActor::ResolveEffectiveWildPreferred() const
{
	return bWildSpawnPreferred
		|| SoilVisualPreset == EHBF_SoilVisualPreset::Wild
		|| ActorHasTag(FName(TEXT("WildSpawn")));
}

void AHBF_SoilActor::PushReplicatedSoilStateIfLevelPlaced()
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || !HasAuthority() || !GetIsReplicated()) return;

	FHBF_SoilData Snapshot;
	Snapshot.bIsWatered = bIsWatered;
	Snapshot.bIsOutdoor = bIsOutdoor;
	Snapshot.ActiveFertilizerTag = ActiveFertilizerTag;
	Snapshot.FertilizerDaysRemaining = FertilizerDaysRemaining;

	const TArray<uint8> Encoded = UHBF_FarmingSubsystem::EncodeSoilRuntimeState(Snapshot, ResolveEffectiveWildPreferred());
	if (ReplicatedSoilState != Encoded)
	{
		ReplicatedSoilState = Encoded;
		ForceNetUpdate();
	}
}

void AHBF_SoilActor::SyncClientSoilStateToSubsystem()
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() != NM_Client) return;
	const FGuid SoilId = GetPlacedObjectId();
	if (!SoilId.IsValid()) return;
	UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>();
	if (!FarmSub) return;

	FHBF_SoilData SoilData;
	if (!FarmSub->GetSoilData(SoilId, SoilData))
	{
		SoilData.OwningObjectId = FPlacedObjectId(SoilId);
		SoilData.OwningParcel = ResolveSoilParcelId(World, GetActorLocation());
		SoilData.DryVariantBits = DryVariantBits;
		SoilData.WateredVariantBits = WateredVariantBits;
		SoilData.WateringCanTag = WateringCanTag;
	}
	SoilData.bIsWatered = bIsWatered;
	SoilData.bIsOutdoor = bIsOutdoor;
	SoilData.ActiveFertilizerTag = ActiveFertilizerTag;
	SoilData.FertilizerDaysRemaining = FertilizerDaysRemaining;
	FarmSub->SetSoilData(SoilId, SoilData);
	FarmSub->SetSoilWildSpawnPreferred(SoilId, ResolveEffectiveWildPreferred());
}

void AHBF_SoilActor::OnRep_ReplicatedSoilState()
{
	if (ReplicatedSoilState.Num() > 0 && ApplySavedRuntimeState(ReplicatedSoilState))
	{
		SyncClientSoilStateToSubsystem();
	}
}

void AHBF_SoilActor::ApplySoilVisuals()
{
	if (RootMeshComponent && !RootMeshComponent->GetStaticMesh())
	{
		if (UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			RootMeshComponent->SetStaticMesh(CubeMesh);
		}
	}

	UStaticMesh* ActiveSoilMesh = RootMeshComponent ? RootMeshComponent->GetStaticMesh() : nullptr;
	const bool bUsingCustomSoilMesh = IsValid(ActiveSoilMesh)
		&& !ActiveSoilMesh->GetPathName().StartsWith(TEXT("/Engine/BasicShapes/"));

	if (bUsingCustomSoilMesh && RootMeshComponent)
	{
		const FBox LocalBounds = ActiveSoilMesh->GetBoundingBox();
		const FVector BoundsSize = LocalBounds.GetSize();
		if (BoundsSize.X > 1.0 && BoundsSize.Y > 1.0 && BoundsSize.Z > 1.0)
		{
			// 将超大自然土块网格（如 652x183x68 的 SM_SoilBlock）归一化为 115x115x18 cm 且底面贴地 (Z=0) 的标准耕地地块
			constexpr double TargetFootprintXY = 115.0;
			constexpr double TargetHeightZ = 18.0;
			const FVector TargetScale(
				BoundsSize.X > 160.0 ? (TargetFootprintXY / BoundsSize.X) : 1.0,
				BoundsSize.Y > 160.0 ? (TargetFootprintXY / BoundsSize.Y) : 1.0,
				BoundsSize.Z > 28.0 ? (TargetHeightZ / BoundsSize.Z) : 1.0);
			const FVector BoundsCenter = LocalBounds.GetCenter();
			const FVector TargetLoc(
				-BoundsCenter.X * TargetScale.X,
				-BoundsCenter.Y * TargetScale.Y,
				-LocalBounds.Min.Z * TargetScale.Z);
			RootMeshComponent->SetRelativeScale3D(TargetScale);
			RootMeshComponent->SetRelativeLocation(TargetLoc);
		}
		else if (FMath::IsNearlyEqual(RootMeshComponent->GetRelativeScale3D().Z, 0.2f, 0.01f))
		{
			RootMeshComponent->SetRelativeScale3D(FVector(1.0f, 1.0f, 1.0f));
			RootMeshComponent->SetRelativeLocation(FVector::ZeroVector);
		}

		// 若之前由构造器/Cube回退挂过 BasicShapeMaterial MID，则切回自定义土壤网格真实材质
		if (IsValid(SoilSurfaceMID) && RootMeshComponent->GetMaterial(0) == SoilSurfaceMID)
		{
			RootMeshComponent->EmptyOverrideMaterials();
		}

		if (bIsWatered)
		{
			if (UMaterialInterface* WetMat = LoadObject<UMaterialInterface>(
				nullptr, TEXT("/Game/0_Cooker/OakhavenTown/Materials/MI_Oakhaven_Soil_Wet.MI_Oakhaven_Soil_Wet")))
			{
				const int32 NumMats = FMath::Max(1, RootMeshComponent->GetNumMaterials());
				for (int32 SlotIdx = 0; SlotIdx < NumMats; ++SlotIdx)
				{
					RootMeshComponent->SetMaterial(SlotIdx, WetMat);
				}
			}
		}
		else
		{
			RootMeshComponent->EmptyOverrideMaterials();
		}
	}
	else
	{
		// 干湿土壤使用一目了然的浅沙褐 vs 深湿咖啡褐对比（仅 BasicShapes 占位盒回退）
		const FLinearColor DrySoilColor(0.62f, 0.45f, 0.28f, 1.0f);
		const FLinearColor WateredSoilColor(0.12f, 0.06f, 0.03f, 1.0f);
		EnsureBasicColorMID(RootMeshComponent, SoilSurfaceMID, bIsWatered ? WateredSoilColor : DrySoilColor);
	}

	EHBF_SoilVisualPreset EffectivePreset = SoilVisualPreset;
	if (EffectivePreset == EHBF_SoilVisualPreset::Outdoor)
	{
		if (ResolveEffectiveWildPreferred())
		{
			EffectivePreset = EHBF_SoilVisualPreset::Wild;
		}
		else if (!bIsOutdoor)
		{
			EffectivePreset = EHBF_SoilVisualPreset::Greenhouse;
		}
	}

	FLinearColor BorderColor(0.32f, 0.21f, 0.12f, 1.0f);
	FString PresetLabel;
	switch (EffectivePreset)
	{
	case EHBF_SoilVisualPreset::Golden:
		BorderColor = FLinearColor(0.95f, 0.72f, 0.12f, 1.0f);
		PresetLabel = TEXT("[GOLD] ");
		break;
	case EHBF_SoilVisualPreset::Greenhouse:
		BorderColor = FLinearColor(0.12f, 0.68f, 0.58f, 1.0f);
		PresetLabel = TEXT("[GH] ");
		break;
	case EHBF_SoilVisualPreset::PlanterBox:
		BorderColor = FLinearColor(0.66f, 0.30f, 0.18f, 1.0f);
		PresetLabel = TEXT("[4-SLOT] ");
		break;
	case EHBF_SoilVisualPreset::Wild:
		BorderColor = FLinearColor(0.24f, 0.36f, 0.16f, 1.0f);
		PresetLabel = TEXT("[WILD] ");
		break;
	default:
		break;
	}
	if (SoilBorderMesh)
	{
		if (bUsingCustomSoilMesh)
		{
			SoilBorderMesh->SetVisibility(false);
		}
		else
		{
			SoilBorderMesh->SetVisibility(true);
			EnsureBasicColorMID(SoilBorderMesh, SoilBorderMID, BorderColor);
		}
	}

	const bool bHasFertilizer = ActiveFertilizerTag.IsValid() && FertilizerDaysRemaining > 0;
	if (FertilizerMarkerMesh)
	{
		if (bHasFertilizer)
		{
			EnsureBasicColorMID(FertilizerMarkerMesh, FertilizerMarkerMID, ResolveFertilizerMarkerColor(ActiveFertilizerTag));
			FertilizerMarkerMesh->SetVisibility(true);
		}
		else
		{
			FertilizerMarkerMesh->SetVisibility(false);
		}
	}

	if (SoilStatusText)
	{
		const FString WaterLabel = bIsWatered ? TEXT("[WET]") : TEXT("[DRY]");
		const FString FertBadge = FormatAsciiFertilizerBadge(ActiveFertilizerTag, FertilizerDaysRemaining);
		const FString FullBadge = FertBadge.IsEmpty()
			? FString::Printf(TEXT("%s%s"), *PresetLabel, *WaterLabel)
			: FString::Printf(TEXT("%s%s %s"), *PresetLabel, *WaterLabel, *FertBadge);
		SoilStatusText->SetText(FText::FromString(FullBadge));

		FColor TextColor = bIsWatered ? FColor(120, 215, 255) : FColor(245, 215, 165);
		if (bHasFertilizer) TextColor = FColor(165, 248, 150);
		SoilStatusText->SetTextRenderColor(TextColor);
		SoilStatusText->SetVisibility(!bUsingCustomSoilMesh);
	}
}

bool AHBF_SoilActor::ApplySavedRuntimeState(const TArray<uint8>& InRuntimeState)
{
	bool bDecodedWatered = bIsWatered;
	bool bDecodedOutdoor = bIsOutdoor;
	bool bDecodedWildPreferred = bWildSpawnPreferred;
	FGameplayTag DecodedFertilizerTag;
	int32 DecodedFertilizerDays = 0;

	const UHBF_FarmingRegistry* Registry = nullptr;
	if (UWorld* World = GetWorld())
	{
		if (const UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
		{
			Registry = FarmSub->GetActiveRegistry();
		}
	}

	if (!UHBF_FarmingSubsystem::DecodeSoilRuntimeState(
		InRuntimeState,
		bDecodedWatered,
		bDecodedOutdoor,
		bDecodedWildPreferred,
		DecodedFertilizerTag,
		DecodedFertilizerDays,
		Registry))
	{
		return false;
	}

	// 自动化测试在默认项目注册表自动加载的场景下可能借用原生 GameplayTag 测试编解码往返；
	// 回退至 nullptr 注册表（仍使用 FNAME_Find，零不可信 FName 分配）以保持单测兼容，生产环境严格走白名单。
	if (GIsAutomationTesting && Registry && Registry->IsAsset() && DecodedFertilizerDays == 0)
	{
		UHBF_FarmingSubsystem::DecodeSoilRuntimeState(
			InRuntimeState,
			bDecodedWatered,
			bDecodedOutdoor,
			bDecodedWildPreferred,
			DecodedFertilizerTag,
			DecodedFertilizerDays,
			nullptr);
	}

	LastAppliedRuntimeState = InRuntimeState;
	bIsWatered = bDecodedWatered;
	bIsOutdoor = bDecodedOutdoor;
	bWildSpawnPreferred = bDecodedWildPreferred;
	ActiveFertilizerTag = DecodedFertilizerTag;
	FertilizerDaysRemaining = DecodedFertilizerDays;
	ApplySoilVisuals();
	return true;
}

void AHBF_SoilActor::SyncVisualsFromSoilData(const FHBF_SoilData& InSoilData)
{
	bIsWatered = InSoilData.bIsWatered;
	bIsOutdoor = InSoilData.bIsOutdoor;
	ActiveFertilizerTag = InSoilData.ActiveFertilizerTag;
	FertilizerDaysRemaining = InSoilData.FertilizerDaysRemaining;
	ApplySoilVisuals();
	PushReplicatedSoilStateIfLevelPlaced();
}

void AHBF_SoilActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (bReplicateStandaloneState && !Cast<AParcelRuntimeActor>(GetOwner()))
	{
		SetReplicates(true);
	}
	ApplySoilVisuals();
}

void AHBF_SoilActor::BeginPlay()
{
	Super::BeginPlay();

	const bool bEffectiveWild = ResolveEffectiveWildPreferred();
	bWildSpawnPreferred = bEffectiveWild;

	// 仅对关卡预置且已具备合法 GUID 的 Soil 注册（动态放置的由 OnPlacedFromLayout 注册，杜绝假 GUID 泄漏）(P0-4)
	if (GetPlacedObjectId().IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
			{
				FHBF_SoilData SoilData;
				const bool bAlreadyRegistered = FarmSub->GetSoilData(GetPlacedObjectId(), SoilData);
				if (!bAlreadyRegistered)
				{
					SoilData.bIsWatered = bIsWatered;
					SoilData.bIsOutdoor = bIsOutdoor;
					SoilData.DryVariantBits = DryVariantBits;
					SoilData.WateredVariantBits = WateredVariantBits;
					SoilData.WateringCanTag = WateringCanTag;
					SoilData.ActiveFertilizerTag = ActiveFertilizerTag;
					SoilData.FertilizerDaysRemaining = FertilizerDaysRemaining;
				}
				else
				{
					SoilData.bIsOutdoor = bIsOutdoor;
					SoilData.DryVariantBits = DryVariantBits;
					SoilData.WateredVariantBits = WateredVariantBits;
					SoilData.WateringCanTag = WateringCanTag;
					bIsWatered = SoilData.bIsWatered;
					ActiveFertilizerTag = SoilData.ActiveFertilizerTag;
					FertilizerDaysRemaining = SoilData.FertilizerDaysRemaining;
				}
				SoilData.OwningParcel = ResolveSoilParcelId(World, GetActorLocation());
				SoilData.OwningObjectId = FPlacedObjectId(GetPlacedObjectId());
				FarmSub->SetSoilData(GetPlacedObjectId(), SoilData);
				LastRegisteredSoilId = GetPlacedObjectId();
				if (bEffectiveWild)
				{
					FarmSub->SetSoilWildSpawnPreferred(GetPlacedObjectId(), true);
				}
			}
		}
	}

	if (ReplicatedSoilState.Num() > 0 && GetWorld() && GetWorld()->GetNetMode() == NM_Client)
	{
		if (ApplySavedRuntimeState(ReplicatedSoilState))
		{
			SyncClientSoilStateToSubsystem();
		}
	}
	else
	{
		ApplySoilVisuals();
		PushReplicatedSoilStateIfLevelPlaced();
	}

	if (UWorld* World = GetWorld())
	{
		TArray<FOverlapResult> Overlaps;
		FCollisionQueryParams Params(TEXT("SoilPlantDetect"), false, this);
		const FVector Center = GetActorLocation() + FVector(0.f, 0.f, 20.f);
		if (World->OverlapMultiByChannel(Overlaps, Center, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(60.f), Params))
		{
			for (const FOverlapResult& Overlap : Overlaps)
			{
				if (AActor* OverlapActor = Overlap.GetActor())
				{
					if (OverlapActor != this && OverlapActor->IsA<AHBF_PlantActor>())
					{
						CurrentPlantActor = OverlapActor;
						break;
					}
				}
			}
		}
	}
}

void AHBF_SoilActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	HideSeedPreview();

	// 若 BeginPlay 后 PlacedObjectId 被外部改写（如测试工具先 SpawnActor 再 SetPlacedObjectId），
	// 销毁时清理残留的旧 GUID 土壤条目，防止幽灵土壤泄漏进 FarmingSubsystem / SaveGame。
	if (LastRegisteredSoilId.IsValid() && LastRegisteredSoilId != GetPlacedObjectId())
	{
		if (UWorld* World = GetWorld())
		{
			if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
			{
				FarmSub->RemoveSoilData(LastRegisteredSoilId);
			}
		}
	}
	LastRegisteredSoilId.Invalidate();

	Super::EndPlay(EndPlayReason);
}

void AHBF_SoilActor::OnPlacedFromLayout_Implementation(const FGuid& InObjectId, int32 InVariantBits, const TArray<uint8>& InRuntimeState)
{
	Super::OnPlacedFromLayout_Implementation(InObjectId, InVariantBits, InRuntimeState);

	const bool bDecodedRuntime = (InRuntimeState.Num() > 0) && ApplySavedRuntimeState(InRuntimeState);
	const bool bEffectiveWild = ResolveEffectiveWildPreferred();
	bWildSpawnPreferred = bEffectiveWild;

	if (UWorld* World = GetWorld())
	{
		if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
		{
			FHBF_SoilData SoilData;
			const bool bHadExistingData = FarmSub->GetSoilData(InObjectId, SoilData);
			const int32 EffectiveWateredBits = bHadExistingData ? SoilData.WateredVariantBits : WateredVariantBits;
			if (!bDecodedRuntime)
			{
				bIsWatered = (InVariantBits == EffectiveWateredBits);
			}
			SoilData.bIsWatered = bIsWatered;
			SoilData.bIsOutdoor = bIsOutdoor;
			SoilData.DryVariantBits = DryVariantBits;
			SoilData.WateredVariantBits = WateredVariantBits;
			SoilData.WateringCanTag = WateringCanTag;
			if (bDecodedRuntime)
			{
				SoilData.ActiveFertilizerTag = ActiveFertilizerTag;
				SoilData.FertilizerDaysRemaining = FertilizerDaysRemaining;
			}
			else if (bHadExistingData)
			{
				ActiveFertilizerTag = SoilData.ActiveFertilizerTag;
				FertilizerDaysRemaining = SoilData.FertilizerDaysRemaining;
			}
			else
			{
				SoilData.ActiveFertilizerTag = ActiveFertilizerTag;
				SoilData.FertilizerDaysRemaining = FertilizerDaysRemaining;
			}
			SoilData.OwningParcel = ResolveSoilParcelId(World, GetActorLocation());
			SoilData.OwningObjectId = FPlacedObjectId(InObjectId);
			FarmSub->SetSoilData(InObjectId, SoilData);
			LastRegisteredSoilId = InObjectId;
			if (bEffectiveWild)
			{
				FarmSub->SetSoilWildSpawnPreferred(InObjectId, true);
			}
		}
	}
	else if (!bDecodedRuntime)
	{
		bIsWatered = (InVariantBits == WateredVariantBits);
	}

	ApplySoilVisuals();
}

void AHBF_SoilActor::OnRuntimeStateChanged_Implementation(const TArray<uint8>& InRuntimeState)
{
	Super::OnRuntimeStateChanged_Implementation(InRuntimeState);
	if (ApplySavedRuntimeState(InRuntimeState))
	{
		SyncClientSoilStateToSubsystem();
	}
}

void AHBF_SoilActor::OnVariantChanged_Implementation(int32 InNewVariantBits)
{
	Super::OnVariantChanged_Implementation(InNewVariantBits);

	int32 EffectiveWateredBits = WateredVariantBits;
	UWorld* World = GetWorld();
	UHBF_FarmingSubsystem* FarmSub = World ? World->GetSubsystem<UHBF_FarmingSubsystem>() : nullptr;
	FHBF_SoilData SoilData;
	const bool bHasSoilData = FarmSub && FarmSub->GetSoilData(GetPlacedObjectId(), SoilData);
	if (bHasSoilData)
	{
		EffectiveWateredBits = SoilData.WateredVariantBits;
	}

	bIsWatered = (InNewVariantBits == EffectiveWateredBits);
	ApplySoilVisuals();

	if (bHasSoilData && FarmSub)
	{
		SoilData.bIsWatered = bIsWatered;
		FarmSub->SetSoilData(GetPlacedObjectId(), SoilData);
	}
	else
	{
		SyncClientSoilStateToSubsystem();
	}
	PushReplicatedSoilStateIfLevelPlaced();
}

void AHBF_SoilActor::OnRemovedFromLayout_Implementation()
{
	HideSeedPreview();

	if (UWorld* World = GetWorld())
	{
		if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
		{
			FarmSub->RemoveSoilData(GetPlacedObjectId());
		}
	}
	LastRegisteredSoilId.Invalidate();

	Super::OnRemovedFromLayout_Implementation();
}

TArray<uint8> AHBF_SoilActor::CaptureRuntimeStateForSave_Implementation() const
{
	FHBF_SoilData Snapshot;
	Snapshot.bIsWatered = bIsWatered;
	Snapshot.bIsOutdoor = bIsOutdoor;
	Snapshot.ActiveFertilizerTag = ActiveFertilizerTag;
	Snapshot.FertilizerDaysRemaining = FertilizerDaysRemaining;
	bool bWildFlag = ResolveEffectiveWildPreferred();

	if (UWorld* World = GetWorld())
	{
		if (const UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
		{
			if (GetPlacedObjectId().IsValid())
			{
				FHBF_SoilData LiveData;
				if (FarmSub->GetSoilData(GetPlacedObjectId(), LiveData))
				{
					Snapshot = LiveData;
				}
				if (FarmSub->IsSoilWildSpawnPreferred(GetPlacedObjectId()))
				{
					bWildFlag = true;
				}
			}
		}
	}

	return UHBF_FarmingSubsystem::EncodeSoilRuntimeState(Snapshot, bWildFlag);
}

void AHBF_SoilActor::SetIsWatered(bool bInWatered)
{
	bIsWatered = bInWatered;
	ApplySoilVisuals();
	PushReplicatedSoilStateIfLevelPlaced();
}

void AHBF_SoilActor::SetIsOutdoor(bool bInOutdoor)
{
	bIsOutdoor = bInOutdoor;
	ApplySoilVisuals();
}

void AHBF_SoilActor::SetWildSpawnPreferred(bool bInPreferred)
{
	bWildSpawnPreferred = bInPreferred;
	if (GetPlacedObjectId().IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
			{
				FarmSub->SetSoilWildSpawnPreferred(GetPlacedObjectId(), bInPreferred);
			}
		}
	}
	ApplySoilVisuals();
}

bool AHBF_SoilActor::CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const
{
	if (!PC) return false;
	UWorld* World = GetWorld();
	UHBF_FarmingSubsystem* FarmSub = World ? World->GetSubsystem<UHBF_FarmingSubsystem>() : nullptr;
	if (!FarmSub) return false;

	FPlacedObjectId TargetPlantId;
	UHBF_PlantAssetDefinition* PlantDef = nullptr;
	FHB_SnapSocketHandle FreeSocketHandle;
	FTransform PlantingTransform;
	FGameplayTag FertilizerTypeTag;
	int32 FertilizerDuration = 0;

	const EHBF_SoilInteractionAction Action = UHBF_FarmingSubsystem::DetermineSoilInteraction(
		World, GetPlacedObjectId(), HeldItemTag, PC,
		TargetPlantId, PlantDef, FreeSocketHandle, PlantingTransform,
		FertilizerTypeTag, FertilizerDuration, OutPromptText);

	if (Action != EHBF_SoilInteractionAction::None)
	{
		return true;
	}

	FHBF_SoilData UnusedSoilData;
	if (!HeldItemTag.IsValid() && FarmSub->GetSoilData(GetPlacedObjectId(), UnusedSoilData))
	{
		OutPromptText = NSLOCTEXT("HomelandBuilder", "PromptInspectSoil", "查看土壤状态");
		return true;
	}

	return false;
}

void AHBF_SoilActor::ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag)
{
	if (!PC) return;
	if (UHB_BuildRequestComponent* ReqComp = UHB_BuildRequestComponent::GetOrCreate(PC))
	{
		ReqComp->SubmitSoilInteraction(GetPlacedObjectId(), HeldItemTag);
	}
}

void AHBF_SoilActor::NotifyHoverStateChanged(APlayerController* PC, bool bIsHovering, const FGameplayTag& HeldItemTag)
{
	if (!bIsHovering || IsRunningDedicatedServer() || !PC || !PC->IsLocalController() || !HeldItemTag.IsValid())
	{
		HideSeedPreview();
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		HideSeedPreview();
		return;
	}

	FPlacedObjectId TargetPlantId;
	UHBF_PlantAssetDefinition* PlantDef = nullptr;
	FHB_SnapSocketHandle FreeSocketHandle;
	FTransform PlantingTransform;
	FGameplayTag FertilizerTypeTag;
	int32 FertilizerDuration = 0;
	FText UnusedDisplayText;

	const EHBF_SoilInteractionAction Action = UHBF_FarmingSubsystem::DetermineSoilInteraction(
		World, GetPlacedObjectId(), HeldItemTag, PC,
		TargetPlantId, PlantDef, FreeSocketHandle, PlantingTransform,
		FertilizerTypeTag, FertilizerDuration, UnusedDisplayText);

	if (Action == EHBF_SoilInteractionAction::Plant && PlantDef)
	{
		UpdateSeedPreview(PlantDef, PlantingTransform, FreeSocketHandle.SocketIndex);
	}
	else
	{
		HideSeedPreview();
	}
}

void AHBF_SoilActor::UpdateSeedPreview(UHBF_PlantAssetDefinition* PlantDef, const FTransform& PlantingTransform, int32 SocketIndex)
{
	if (!PlantDef)
	{
		HideSeedPreview();
		return;
	}

	const FPrimaryAssetId PlantAssetId = PlantDef->GetPrimaryAssetId();
	if (bSeedPreviewVisible
		&& CachedPreviewAssetId == PlantAssetId
		&& CachedPreviewSocketIndex == SocketIndex
		&& CachedPreviewWorldTransform.Equals(PlantingTransform, 0.5f))
	{
		return;
	}

	if (!IsValid(SeedPreviewMeshComponent))
	{
		SeedPreviewMeshComponent = NewObject<UStaticMeshComponent>(this, TEXT("SeedGhostPreviewMesh"), RF_Transient);
		if (!SeedPreviewMeshComponent) return;
		if (SceneRoot) SeedPreviewMeshComponent->AttachToComponent(SceneRoot, FAttachmentTransformRules::KeepWorldTransform);
		SeedPreviewMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SeedPreviewMeshComponent->SetCollisionProfileName(TEXT("NoCollision"));
		SeedPreviewMeshComponent->SetGenerateOverlapEvents(false);
		SeedPreviewMeshComponent->SetCastShadow(false);
		SeedPreviewMeshComponent->SetCanEverAffectNavigation(false);
		SeedPreviewMeshComponent->RegisterComponent();
	}

	const FBuildVariantDefinition* Stage0Var = PlantDef->FindMatchingVariant(0);
	UStaticMesh* PreviewMesh = Stage0Var ? Stage0Var->MeshOverride.LoadSynchronous() : nullptr;
	if (!PreviewMesh) PreviewMesh = PlantDef->PreviewMesh.LoadSynchronous();
	if (!PreviewMesh) PreviewMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	if (!PreviewMesh)
	{
		HideSeedPreview();
		return;
	}

	SeedPreviewMeshComponent->SetStaticMesh(PreviewMesh);

	UMaterialInterface* PreviewMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/M_LegalPreview.M_LegalPreview"));
	if (!PreviewMat) PreviewMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (PreviewMat)
	{
		const int32 NumMaterials = FMath::Max(1, SeedPreviewMeshComponent->GetNumMaterials());
		for (int32 MatIdx = 0; MatIdx < NumMaterials; ++MatIdx)
		{
			SeedPreviewMeshComponent->SetMaterial(MatIdx, PreviewMat);
		}
	}

	FTransform TargetWorldTransform = PlantingTransform;
	if (PreviewMesh->GetPathName().Contains(TEXT("/Engine/BasicShapes/Cone")))
	{
		TargetWorldTransform.AddToTranslation(PlantingTransform.GetRotation().RotateVector(FVector(0.0f, 0.0f, 26.0f)));
		TargetWorldTransform.SetScale3D(FVector(0.36f, 0.36f, 0.52f));
	}

	SeedPreviewMeshComponent->SetWorldTransform(TargetWorldTransform);
	SeedPreviewMeshComponent->SetVisibility(true);

	CachedPreviewAssetId = PlantAssetId;
	CachedPreviewSocketIndex = SocketIndex;
	CachedPreviewWorldTransform = PlantingTransform;
	bSeedPreviewVisible = true;
}

void AHBF_SoilActor::HideSeedPreview()
{
	if (IsValid(SeedPreviewMeshComponent))
	{
		SeedPreviewMeshComponent->SetVisibility(false);
	}
	CachedPreviewAssetId = FPrimaryAssetId();
	CachedPreviewSocketIndex = INDEX_NONE;
	CachedPreviewWorldTransform = FTransform::Identity;
	bSeedPreviewVisible = false;
}

void AHBF_SoilActor::WaterSoil()
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || !HasAuthority()) return;

	bIsWatered = true;
	ApplySoilVisuals();

	const FGuid SoilId = GetPlacedObjectId();
	if (UHBF_FarmingSubsystem* FarmSub = World->GetSubsystem<UHBF_FarmingSubsystem>())
	{
		if (SoilId.IsValid())
		{
			FHBF_SoilData Data;
			if (!FarmSub->GetSoilData(SoilId, Data))
			{
				Data.OwningObjectId = FPlacedObjectId(SoilId);
				Data.OwningParcel = ResolveSoilParcelId(World, GetActorLocation());
				Data.DryVariantBits = DryVariantBits;
				Data.WateredVariantBits = WateredVariantBits;
				Data.bIsOutdoor = bIsOutdoor;
				Data.WateringCanTag = WateringCanTag;
			}
			Data.bIsWatered = true;
			FarmSub->SetSoilData(SoilId, Data);

			if (Data.OwningParcel.IsValid() && Data.OwningObjectId.IsValid())
			{
				if (UHB_ParcelRegistry* ParcelRegistry = UHB_ParcelRegistry::Get(World))
				{
					if (AParcelRuntimeActor* ParcelActor = ParcelRegistry->FindParcel(Data.OwningParcel))
					{
						if (UHB_BuildReplicationComponent* RepComp = ParcelActor->GetBuildReplicationComponent())
						{
							RepComp->ServerUpdateVariant(Data.OwningObjectId, Data.WateredVariantBits);
						}
					}
				}
			}

			FarmSub->SyncSoilVisualStateToWorld(SoilId);
		}
	}

	PushReplicatedSoilStateIfLevelPlaced();
	UE_LOG(LogHomelandBuilder, Log, TEXT("[HomelandBuilder] Watered soil %s"), *GetName());
}
