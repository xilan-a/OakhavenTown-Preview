// Copyright @Xilan. Showcase Level & QA Testbed 8-Zone Procedural Arena Builder.

#include "Actors/GWM_LevelArenaBuilder.h"
#include "Framework/GWM_LevelGameMode.h"
#include "Actors/GWM_LevelTestActors.h"
#include "Framework/GWM_LevelPlayerController.h"
#include "Utils/GWM_LevelFontUtils.h"
#include "Components/GWM_MapPOIComponent.h"
#include "Components/GWM_MapPlayerProxyComponent.h"
#include "Actors/GWM_MapBakeBounds.h"
#include "Types/GWM_Tags.h"
#include "Data/GWM_MapDataAsset.h"
#include "Subsystems/GWM_QuestTrackingSubsystem.h"
#include "Subsystems/GWM_MapManagerSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Components/BoxComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "GWM_Showcase"

namespace GWM_ArenaInternal
{
	static void ConfigureTextLabel(UTextRenderComponent* TextComp, float WorldSize, EHorizTextAligment HorizAlign, const FColor& Color, EVerticalTextAligment VertAlign = EVRTA_TextCenter)
	{
		FGWM_LevelFontUtils::ConfigureTextLabel(TextComp, WorldSize, HorizAlign, Color, VertAlign);
	}

	static void ApplyCachedShapeColor(
		UStaticMeshComponent* MeshComp,
		UObject* Outer,
		UMaterialInterface* BaseMat,
		TObjectPtr<UMaterialInstanceDynamic>& CachedMID,
		const FLinearColor& Color)
	{
		if (!MeshComp || !Outer) return;
		if (!IsValid(CachedMID))
		{
			UMaterialInterface* MatToUse = BaseMat ? BaseMat : MeshComp->GetMaterial(0);
			if (!MatToUse) return;
			CachedMID = UMaterialInstanceDynamic::Create(MatToUse, Outer);
			if (CachedMID) MeshComp->SetMaterial(0, CachedMID);
		}
		if (IsValid(CachedMID))
		{
			CachedMID->SetVectorParameterValue(TEXT("Color"), Color);
			CachedMID->SetVectorParameterValue(TEXT("BaseColor"), Color);
		}
	}
}

// ============================================================================
// AGWM_LevelBlockActor
// ============================================================================
AGWM_LevelBlockActor::AGWM_LevelBlockActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded()) CubeMeshAsset = CubeFinder.Object;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderFinder.Succeeded()) CylinderMeshAsset = CylinderFinder.Object;

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (MatFinder.Succeeded()) BasicShapeMaterialAsset = MatFinder.Object;

	if (UStaticMeshComponent* MeshComp = GetStaticMeshComponent())
	{
		MeshComp->SetMobility(EComponentMobility::Movable);
		MeshComp->SetCollisionProfileName(TEXT("BlockAll"));
		if (CubeMeshAsset) MeshComp->SetStaticMesh(CubeMeshAsset);
	}

	OptionalLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("OptionalLabel"));
	if (RootComponent) OptionalLabel->SetupAttachment(RootComponent);
	OptionalLabel->SetHiddenInGame(true);
	OptionalLabel->SetVisibility(false);

	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(false);
	SetNetUpdateFrequency(2.0f);
	SetMinNetUpdateFrequency(0.5f);
}

void AGWM_LevelBlockActor::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority() && !RepSetup.bHasRepSetup)
	{
		RepSetup.BlockScale = BlockScale;
		RepSetup.BlockColor = BlockColor;
		RepSetup.bUseCylinderMesh = bUseCylinderMesh;
		RepSetup.bEnableCollision = bEnableCollision;
		RepSetup.LabelString = LabelString;
		RepSetup.LabelOffset = LabelOffset;
		RepSetup.LabelRotation = LabelRotation;
		RepSetup.LabelWorldSize = LabelWorldSize;
		RepSetup.LabelColor = LabelColor;
		RepSetup.bHasRepSetup = true;
	}

	OnRep_BlockSetup();
	if (HasAuthority()) SetNetDormancy(DORM_DormantAll);
}

void AGWM_LevelBlockActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AGWM_LevelBlockActor, RepSetup, COND_InitialOnly);
}

void AGWM_LevelBlockActor::SetupBlock(const FVector& InScale, const FLinearColor& InColor, bool bInCylinder, bool bInEnableCollision)
{
	BlockScale = InScale;
	BlockColor = InColor;
	bUseCylinderMesh = bInCylinder;
	bEnableCollision = bInEnableCollision;

	RepSetup.BlockScale = InScale;
	RepSetup.BlockColor = InColor;
	RepSetup.bUseCylinderMesh = bInCylinder;
	RepSetup.bEnableCollision = bInEnableCollision;
	RepSetup.bHasRepSetup = true;

	OnRep_BlockSetup();
}

void AGWM_LevelBlockActor::SetupBlockLabel(const FString& InText, const FVector& InOffset, const FRotator& InRotation, float InWorldSize, const FColor& InColor)
{
	LabelString = InText;
	LabelOffset = InOffset;
	LabelRotation = InRotation;
	LabelWorldSize = InWorldSize;
	LabelColor = InColor;

	RepSetup.LabelString = InText;
	RepSetup.LabelOffset = InOffset;
	RepSetup.LabelRotation = InRotation;
	RepSetup.LabelWorldSize = InWorldSize;
	RepSetup.LabelColor = InColor;
	RepSetup.bHasRepSetup = true;

	OnRep_BlockSetup();
}

void AGWM_LevelBlockActor::OnRep_BlockSetup()
{
	if (RepSetup.bHasRepSetup)
	{
		BlockScale = RepSetup.BlockScale;
		BlockColor = RepSetup.BlockColor;
		bUseCylinderMesh = RepSetup.bUseCylinderMesh;
		bEnableCollision = RepSetup.bEnableCollision;
		LabelString = RepSetup.LabelString;
		LabelOffset = RepSetup.LabelOffset;
		LabelRotation = RepSetup.LabelRotation;
		LabelWorldSize = RepSetup.LabelWorldSize;
		LabelColor = RepSetup.LabelColor;
	}

	if (UStaticMeshComponent* MeshComp = GetStaticMeshComponent())
	{
		MeshComp->SetMobility(EComponentMobility::Movable);
		UStaticMesh* TargetMesh = bUseCylinderMesh ? CylinderMeshAsset.Get() : CubeMeshAsset.Get();
		if (TargetMesh && MeshComp->GetStaticMesh() != TargetMesh) MeshComp->SetStaticMesh(TargetMesh);
		MeshComp->SetWorldScale3D(BlockScale);
		if (bEnableCollision)
		{
			MeshComp->SetCollisionProfileName(TEXT("BlockAll"));
		}
		else
		{
			MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}

		GWM_ArenaInternal::ApplyCachedShapeColor(MeshComp, this, BasicShapeMaterialAsset, CachedBlockMID, BlockColor);
	}

	if (OptionalLabel)
	{
		if (LabelString.IsEmpty())
		{
			OptionalLabel->SetHiddenInGame(true);
			OptionalLabel->SetVisibility(false);
		}
		else
		{
			OptionalLabel->SetHiddenInGame(false);
			OptionalLabel->SetVisibility(true);
			const FVector SafeScale(
				FMath::Max(FMath::Abs(BlockScale.X), 0.01f),
				FMath::Max(FMath::Abs(BlockScale.Y), 0.01f),
				FMath::Max(FMath::Abs(BlockScale.Z), 0.01f));
			OptionalLabel->SetWorldScale3D(FVector::OneVector);
			OptionalLabel->SetRelativeLocation(FVector(LabelOffset.X / SafeScale.X, LabelOffset.Y / SafeScale.Y, LabelOffset.Z / SafeScale.Z));
			OptionalLabel->SetRelativeRotation(LabelRotation);
			OptionalLabel->SetText(FText::FromString(LabelString));
			GWM_ArenaInternal::ConfigureTextLabel(OptionalLabel, LabelWorldSize, EHorizTextAligment::EHTA_Center, LabelColor);
			FGWM_LevelFontUtils::ApplyChineseFont(OptionalLabel, LabelWorldSize, EHorizTextAligment::EHTA_Center, LabelColor);
		}
	}
}

// ============================================================================
// AGWM_LevelPOIActor
// ============================================================================
AGWM_LevelPOIActor::AGWM_LevelPOIActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded()) CubeMeshAsset = CubeFinder.Object;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderFinder.Succeeded()) CylinderMeshAsset = CylinderFinder.Object;

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (MatFinder.Succeeded()) BasicShapeMaterialAsset = MatFinder.Object;

	MeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComp"));
	MeshComp->SetupAttachment(RootComponent);
	MeshComp->SetCollisionProfileName(TEXT("NoCollision"));
	MeshComp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	if (CubeMeshAsset) MeshComp->SetStaticMesh(CubeMeshAsset);

	NameLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("NameLabel"));
	NameLabel->SetupAttachment(RootComponent);
	NameLabel->SetRelativeLocation(FVector(0.0f, 0.0f, 130.0f));
	GWM_ArenaInternal::ConfigureTextLabel(NameLabel, 22.0f, EHorizTextAligment::EHTA_Center, FColor(255, 230, 120, 255));

	POIComponent = CreateDefaultSubobject<UGWM_MapPOIComponent>(TEXT("POIComponent"));

	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(2.0f);
	SetMinNetUpdateFrequency(0.5f);
}

void AGWM_LevelPOIActor::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority() && !RepSetup.bHasRepSetup)
	{
		RepSetup.POIType = POIType;
		RepSetup.RegionTag = RegionTag;
		RepSetup.POIName = POIName;
		RepSetup.DisplayPriority = DisplayPriority;
		RepSetup.bCanFastTravel = bCanFastTravel;
		RepSetup.bShowWhenUnrevealed = bShowWhenUnrevealed;
		RepSetup.ArrivalRadius = ArrivalRadius;
		RepSetup.VisualScale = VisualScale;
		RepSetup.VisualColor = VisualColor;
		RepSetup.bUseCylinderMesh = bUseCylinderMesh;
		RepSetup.StablePOIId = StablePOIId;
		RepSetup.MinVisibleZoom = MinVisibleZoom;
		RepSetup.MaxVisibleZoom = MaxVisibleZoom;
		RepSetup.bHasRepSetup = true;
	}

	if (!bAppliedInitialSetup) ApplySetupToVisualsAndPOI();
	if (HasAuthority()) SetNetDormancy(DORM_DormantAll);
}

void AGWM_LevelPOIActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AGWM_LevelPOIActor, RepSetup, COND_InitialOnly);
}

void AGWM_LevelPOIActor::SetupPOI(
	const FGameplayTag& InPOIType,
	const FText& InName,
	const FGameplayTag& InRegionTag,
	int32 InDisplayPriority,
	bool bInCanFastTravel,
	bool bInShowWhenUnrevealed,
	float InArrivalRadius,
	float InMinVisibleZoom,
	float InMaxVisibleZoom,
	const FGuid& InStablePOIId)
{
	POIType = InPOIType;
	POIName = InName;
	RegionTag = InRegionTag;
	DisplayPriority = InDisplayPriority;
	bCanFastTravel = bInCanFastTravel;
	bShowWhenUnrevealed = bInShowWhenUnrevealed;
	ArrivalRadius = InArrivalRadius;
	MinVisibleZoom = InMinVisibleZoom;
	MaxVisibleZoom = InMaxVisibleZoom;

	if (InStablePOIId.IsValid())
	{
		StablePOIId = InStablePOIId;
	}
	else if (!StablePOIId.IsValid())
	{
		const FVector Loc = GetActorLocation();
		const uint32 HashA = FCrc::StrCrc32(*InName.ToString());
		const uint32 HashB = FCrc::StrCrc32(*InPOIType.ToString());
		const uint32 HashC = FCrc::StrCrc32(*FString::Printf(TEXT("%.0f_%.0f_%.0f"), Loc.X, Loc.Y, Loc.Z));
		const uint32 HashD = FCrc::StrCrc32(*InRegionTag.ToString()) ^ static_cast<uint32>(InDisplayPriority + 0x5A170001);
		StablePOIId = FGuid(HashA ? HashA : 0x10000001, HashB ? HashB : 0x20000002, HashC ? HashC : 0x30000003, HashD ? HashD : 0x40000004);
	}

	RepSetup.POIType = POIType;
	RepSetup.POIName = POIName;
	RepSetup.RegionTag = RegionTag;
	RepSetup.DisplayPriority = DisplayPriority;
	RepSetup.bCanFastTravel = bCanFastTravel;
	RepSetup.bShowWhenUnrevealed = bShowWhenUnrevealed;
	RepSetup.ArrivalRadius = ArrivalRadius;
	RepSetup.MinVisibleZoom = MinVisibleZoom;
	RepSetup.MaxVisibleZoom = MaxVisibleZoom;
	RepSetup.StablePOIId = StablePOIId;
	RepSetup.VisualScale = VisualScale;
	RepSetup.VisualColor = VisualColor;
	RepSetup.bUseCylinderMesh = bUseCylinderMesh;
	RepSetup.bHasRepSetup = true;

	ApplySetupToVisualsAndPOI();
}

void AGWM_LevelPOIActor::ApplySetupToVisualsAndPOI()
{
	bAppliedInitialSetup = true;

	if (NameLabel)
	{
		if (!POIName.IsEmpty()) NameLabel->SetText(POIName);
		FGWM_LevelFontUtils::ApplyChineseFont(NameLabel);
	}

	if (MeshComp)
	{
		UStaticMesh* TargetMesh = bUseCylinderMesh ? CylinderMeshAsset.Get() : CubeMeshAsset.Get();
		if (TargetMesh && MeshComp->GetStaticMesh() != TargetMesh) MeshComp->SetStaticMesh(TargetMesh);
		MeshComp->SetRelativeScale3D(VisualScale);
		SetVisualColor(VisualColor);
	}

	if (POIComponent)
	{
		if (StablePOIId.IsValid()) POIComponent->StablePOIId = StablePOIId;
		POIComponent->POIType = POIType;
		POIComponent->LocationName = POIName;
		POIComponent->RegionTag = RegionTag;
		POIComponent->DisplayPriority = DisplayPriority;
		POIComponent->bCanFastTravel = bCanFastTravel;
		POIComponent->bShowWhenUnrevealed = bShowWhenUnrevealed;
		POIComponent->ArrivalRadius = ArrivalRadius;
		POIComponent->MinVisibleZoom = MinVisibleZoom;
		POIComponent->MaxVisibleZoom = MaxVisibleZoom;

		if (UWorld* World = GetWorld())
		{
			if (World->IsGameWorld())
			{
				POIComponent->RefreshRegistration();
			}
			else
			{
				POIComponent->UpdateCachedLocation();
			}
		}
	}
}

void AGWM_LevelPOIActor::OnRep_Setup()
{
	if (RepSetup.bHasRepSetup)
	{
		POIType = RepSetup.POIType;
		RegionTag = RepSetup.RegionTag;
		POIName = RepSetup.POIName;
		DisplayPriority = RepSetup.DisplayPriority;
		bCanFastTravel = RepSetup.bCanFastTravel;
		bShowWhenUnrevealed = RepSetup.bShowWhenUnrevealed;
		ArrivalRadius = RepSetup.ArrivalRadius;
		VisualScale = RepSetup.VisualScale;
		VisualColor = RepSetup.VisualColor;
		bUseCylinderMesh = RepSetup.bUseCylinderMesh;
		StablePOIId = RepSetup.StablePOIId;
		MinVisibleZoom = RepSetup.MinVisibleZoom;
		MaxVisibleZoom = RepSetup.MaxVisibleZoom;
	}

	ApplySetupToVisualsAndPOI();
}

void AGWM_LevelPOIActor::SetZoomRange(float InMinVisibleZoom, float InMaxVisibleZoom)
{
	MinVisibleZoom = InMinVisibleZoom;
	MaxVisibleZoom = InMaxVisibleZoom;
	RepSetup.MinVisibleZoom = InMinVisibleZoom;
	RepSetup.MaxVisibleZoom = InMaxVisibleZoom;
	if (POIComponent)
	{
		POIComponent->MinVisibleZoom = InMinVisibleZoom;
		POIComponent->MaxVisibleZoom = InMaxVisibleZoom;
	}
}

void AGWM_LevelPOIActor::SetVisualMesh(UStaticMesh* InMesh, const FVector& InScale, const FLinearColor& InColor)
{
	VisualScale = InScale;
	VisualColor = InColor;
	if (InMesh) bUseCylinderMesh = InMesh->GetName().Contains(TEXT("Cylinder"));

	RepSetup.VisualScale = VisualScale;
	RepSetup.VisualColor = VisualColor;
	RepSetup.bUseCylinderMesh = bUseCylinderMesh;

	if (!MeshComp) return;
	UStaticMesh* MeshToApply = InMesh ? InMesh : (bUseCylinderMesh ? CylinderMeshAsset.Get() : CubeMeshAsset.Get());
	if (MeshToApply && MeshComp->GetStaticMesh() != MeshToApply) MeshComp->SetStaticMesh(MeshToApply);
	MeshComp->SetRelativeScale3D(InScale);
	SetVisualColor(InColor);
}

void AGWM_LevelPOIActor::SetVisualColor(const FLinearColor& InColor)
{
	VisualColor = InColor;
	RepSetup.VisualColor = InColor;
	if (!MeshComp) return;

	GWM_ArenaInternal::ApplyCachedShapeColor(MeshComp, this, BasicShapeMaterialAsset, CachedVisualMID, InColor);
}

// ============================================================================
// AGWM_LevelRegionUnlockVolume
// ============================================================================
AGWM_LevelRegionUnlockVolume::AGWM_LevelRegionUnlockVolume()
{
	SetHidden(false);
	SetActorHiddenInGame(false);
	if (UPrimitiveComponent* CollisionPrim = GetCollisionComponent())
	{
		CollisionPrim->SetHiddenInGame(true);
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylMeshFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (MatFinder.Succeeded()) BasicShapeMaterialAsset = MatFinder.Object;

	BorderIndicatorMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BorderIndicatorMesh"));
	if (RootComponent) BorderIndicatorMesh->SetupAttachment(RootComponent);
	BorderIndicatorMesh->SetCollisionProfileName(TEXT("NoCollision"));
	BorderIndicatorMesh->SetHiddenInGame(false);
	BorderIndicatorMesh->SetVisibility(true);
	if (CylMeshFinder.Succeeded()) BorderIndicatorMesh->SetStaticMesh(CylMeshFinder.Object);

	VolumeLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("VolumeLabel"));
	if (RootComponent) VolumeLabel->SetupAttachment(RootComponent);
	VolumeLabel->SetRelativeLocation(FVector(0.0f, 0.0f, 150.0f));
	VolumeLabel->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
	VolumeLabel->SetHiddenInGame(false);
	VolumeLabel->SetVisibility(true);
	GWM_ArenaInternal::ConfigureTextLabel(VolumeLabel, 24.0f, EHorizTextAligment::EHTA_Center, FColor(80, 220, 255, 255));

	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(2.0f);
	SetMinNetUpdateFrequency(0.5f);
}

void AGWM_LevelRegionUnlockVolume::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority() && !RepSetup.bHasRepSetup)
	{
		RepSetup.VolumeExtent = VolumeExtent;
		RepSetup.BorderColor = BorderColor;
		RepSetup.LabelString = LabelString;
		RepSetup.bHasRepSetup = true;
	}

	SetHidden(false);
	SetActorHiddenInGame(false);
	OnRep_VolumeSetup();
	if (HasAuthority()) SetNetDormancy(DORM_DormantAll);
}

void AGWM_LevelRegionUnlockVolume::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AGWM_LevelRegionUnlockVolume, RepSetup, COND_InitialOnly);
}

void AGWM_LevelRegionUnlockVolume::SetupVolumeVisuals(const FVector& InExtent, const FLinearColor& InBorderColor, const FString& InLabel)
{
	VolumeExtent = InExtent;
	BorderColor = InBorderColor;
	LabelString = InLabel;

	RepSetup.VolumeExtent = InExtent;
	RepSetup.BorderColor = InBorderColor;
	RepSetup.LabelString = InLabel;
	RepSetup.bHasRepSetup = true;

	OnRep_VolumeSetup();
}

void AGWM_LevelRegionUnlockVolume::SetVolumeExtent(const FVector& InExtent)
{
	VolumeExtent = InExtent;
	RepSetup.VolumeExtent = InExtent;
	RepSetup.bHasRepSetup = true;
	OnRep_VolumeSetup();
}

void AGWM_LevelRegionUnlockVolume::SetBorderColor(const FLinearColor& InColor)
{
	BorderColor = InColor;
	RepSetup.BorderColor = InColor;
	RepSetup.bHasRepSetup = true;
	OnRep_VolumeSetup();
}

void AGWM_LevelRegionUnlockVolume::SetVolumeLabelText(const FString& InLabel)
{
	LabelString = InLabel;
	RepSetup.LabelString = InLabel;
	RepSetup.bHasRepSetup = true;
	OnRep_VolumeSetup();
}

void AGWM_LevelRegionUnlockVolume::OnRep_VolumeSetup()
{
	if (RepSetup.bHasRepSetup)
	{
		VolumeExtent = RepSetup.VolumeExtent;
		BorderColor = RepSetup.BorderColor;
		LabelString = RepSetup.LabelString;
	}

	SetHidden(false);
	SetActorHiddenInGame(false);
	if (UBoxComponent* Box = Cast<UBoxComponent>(GetCollisionComponent()))
	{
		Box->SetBoxExtent(VolumeExtent);
		Box->SetHiddenInGame(true);
	}

	if (BorderIndicatorMesh)
	{
		BorderIndicatorMesh->SetHiddenInGame(false);
		BorderIndicatorMesh->SetVisibility(true);
		BorderIndicatorMesh->SetRelativeScale3D(FVector(VolumeExtent.X * 0.02f, VolumeExtent.Y * 0.02f, 0.12f));
		const float MinAboveFloorRelZ = 6.0f - GetActorLocation().Z;
		const float RelZ = FMath::Max(-VolumeExtent.Z + 6.0f, MinAboveFloorRelZ);
		BorderIndicatorMesh->SetRelativeLocation(FVector(0.0f, 0.0f, RelZ));

		GWM_ArenaInternal::ApplyCachedShapeColor(BorderIndicatorMesh, this, BasicShapeMaterialAsset, CachedBorderMID, BorderColor);
	}

	if (VolumeLabel)
	{
		if (LabelString.IsEmpty())
		{
			VolumeLabel->SetHiddenInGame(true);
			VolumeLabel->SetVisibility(false);
		}
		else
		{
			VolumeLabel->SetHiddenInGame(false);
			VolumeLabel->SetVisibility(true);
			VolumeLabel->SetRelativeLocation(FVector(0.0f, 0.0f, 150.0f));
			VolumeLabel->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
			VolumeLabel->SetText(FText::FromString(LabelString));
			const FColor TextCol = BorderColor.ToFColor(true);
			GWM_ArenaInternal::ConfigureTextLabel(VolumeLabel, 24.0f, EHorizTextAligment::EHTA_Center, TextCol);
			FGWM_LevelFontUtils::ApplyChineseFont(VolumeLabel, 24.0f, EHorizTextAligment::EHTA_Center, TextCol);
		}
	}
}

// ============================================================================
// AGWM_LevelZone3DummyPawn
// ============================================================================
AGWM_LevelZone3DummyPawn::AGWM_LevelZone3DummyPawn(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylMeshFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (MatFinder.Succeeded()) BasicShapeMaterialAsset = MatFinder.Object;

	MeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComp"));
	MeshComp->SetupAttachment(RootComponent);
	MeshComp->SetCollisionProfileName(TEXT("BlockAll"));
	MeshComp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	if (CylMeshFinder.Succeeded()) MeshComp->SetStaticMesh(CylMeshFinder.Object);
	MeshComp->SetRelativeLocation(FVector::ZeroVector);
	MeshComp->SetRelativeScale3D(FVector(0.9f, 0.9f, 1.8f));

	NameLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("NameLabel"));
	NameLabel->SetupAttachment(RootComponent);
	NameLabel->SetRelativeLocation(FVector(0.0f, 0.0f, 130.0f));
	NameLabel->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
	GWM_ArenaInternal::ConfigureTextLabel(NameLabel, 24.0f, EHorizTextAligment::EHTA_Center, FColor(255, 195, 90, 255));
	NameLabel->SetText(LOCTEXT("Zone3DummyLabel", "非玩家 AI 假人 (AI Dummy - 不触发解锁)"));

	AutoPossessAI = EAutoPossessAI::Disabled;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(2.0f);
	SetMinNetUpdateFrequency(0.5f);
	Tags.AddUnique(FName(TEXT("DummyPawn_NonPlayer")));
}

void AGWM_LevelZone3DummyPawn::BeginPlay()
{
	Super::BeginPlay();

	if (NameLabel)
	{
		FGWM_LevelFontUtils::ApplyChineseFont(NameLabel, 24.0f, EHorizTextAligment::EHTA_Center, FColor(255, 195, 90, 255));
	}

	if (MeshComp)
	{
		const FLinearColor DummyOrange(0.95f, 0.45f, 0.15f, 1.0f);
		GWM_ArenaInternal::ApplyCachedShapeColor(MeshComp, this, BasicShapeMaterialAsset, CachedBodyMID, DummyOrange);
	}

	if (HasAuthority()) SetNetDormancy(DORM_DormantAll);
}

// ============================================================================
// AGWM_LevelRemoteBotPawn
// ============================================================================
AGWM_LevelRemoteBotPawn::AGWM_LevelRemoteBotPawn(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylMeshFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (MatFinder.Succeeded()) BasicShapeMaterialAsset = MatFinder.Object;

	MeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComp"));
	MeshComp->SetupAttachment(RootComponent);
	MeshComp->SetCollisionProfileName(TEXT("NoCollision"));
	MeshComp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	if (CylMeshFinder.Succeeded()) MeshComp->SetStaticMesh(CylMeshFinder.Object);
	MeshComp->SetRelativeLocation(FVector(0.0f, 0.0f, 90.0f));
	MeshComp->SetRelativeScale3D(FVector(0.8f, 0.8f, 1.8f));

	BotStatusText = LOCTEXT("RemoteBotDefaultStatus", "模拟远端队友机器人 (Remote Bot)").ToString();

	NameLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("NameLabel"));
	NameLabel->SetupAttachment(RootComponent);
	NameLabel->SetRelativeLocation(FVector(0.0f, 0.0f, 210.0f));
	GWM_ArenaInternal::ConfigureTextLabel(NameLabel, 22.0f, EHorizTextAligment::EHTA_Center, FColor(100, 200, 255, 255));
	NameLabel->SetText(FText::FromString(BotStatusText));

	// 构造期即声明为模拟队友代理，确保在 BeginPlay 注册前就避免被误识别为本地真实玩家
	PlayerProxyComponent = CreateDefaultSubobject<UGWM_MapPlayerProxyComponent>(TEXT("PlayerProxyComponent"));
	PlayerProxyComponent->PositionUpdateInterval = 0.05f;
	PlayerProxyComponent->bIsSimulatedBotProxy = true;
	PlayerProxyComponent->POIType = GWM_Tags::Map::POI::OtherPlayer.GetTag();

	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetReplicatingMovement(true);
	SetNetUpdateFrequency(60.0f);
	SetMinNetUpdateFrequency(30.0f);
}

void AGWM_LevelRemoteBotPawn::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AGWM_LevelRemoteBotPawn, RepVisuals);
}

void AGWM_LevelRemoteBotPawn::OnRep_BotVisuals()
{
	if (RepVisuals.bHasRepVisuals)
	{
		BotVisualColor = RepVisuals.BotVisualColor;
		BotStatusText = RepVisuals.BotStatusText;
	}

	if (NameLabel)
	{
		if (!BotStatusText.IsEmpty()) NameLabel->SetText(FText::FromString(BotStatusText));
		const FColor LabelCol = BotVisualColor.ToFColor(true);
		GWM_ArenaInternal::ConfigureTextLabel(NameLabel, 22.0f, EHorizTextAligment::EHTA_Center, LabelCol);
		FGWM_LevelFontUtils::ApplyChineseFont(NameLabel, 22.0f, EHorizTextAligment::EHTA_Center, LabelCol);
	}

	if (MeshComp)
	{
		GWM_ArenaInternal::ApplyCachedShapeColor(MeshComp, this, BasicShapeMaterialAsset, CachedBodyMID, BotVisualColor);
	}
}

void AGWM_LevelRemoteBotPawn::BeginPlay()
{
	// 在 Super::BeginPlay() 触发组件注册前确保模拟 Bot 身份与唯一 PersistentPlayerId 就绪
	if (PlayerProxyComponent)
	{
		PlayerProxyComponent->bIsSimulatedBotProxy = true;
		PlayerProxyComponent->POIType = GWM_Tags::Map::POI::OtherPlayer.GetTag();
		if (HasAuthority() && PlayerProxyComponent->PersistentPlayerId.IsNone())
		{
			PlayerProxyComponent->PersistentPlayerId = BotPersistentId.IsNone() ? GetFName() : BotPersistentId;
		}
	}

	Super::BeginPlay();

	if (HasAuthority() && !RepVisuals.bHasRepVisuals)
	{
		RepVisuals.BotVisualColor = BotVisualColor;
		RepVisuals.BotStatusText = BotStatusText;
		RepVisuals.bHasRepVisuals = true;
	}
	OnRep_BotVisuals();

	if (!PlayerProxyComponent || !HasAuthority()) return;

	const FName BotOwnerId = PlayerProxyComponent->GetResolvedPlayerPersistentId();
	const FGuid Marker1Id(0xBEA70001, 0, 0, 1);
	const FGuid Marker2Id(0xBEA70002, 0, 0, 2);

	FGWM_CustomMarker Marker1;
	Marker1.MarkerID = Marker1Id;
	Marker1.Normalized2D = FVector2D(0.25f, 0.45f);
	Marker1.IconTag = GWM_Tags::Map::POI::Shop.GetTag();
	Marker1.OwnerPersistentId = BotOwnerId;

	FGWM_CustomMarker Marker2;
	Marker2.MarkerID = Marker2Id;
	Marker2.Normalized2D = FVector2D(0.28f, 0.45f);
	Marker2.IconTag = GWM_Tags::Map::POI::Chest.GetTag();
	Marker2.OwnerPersistentId = BotOwnerId;

	PlayerProxyComponent->CustomMarkers.Add(Marker1);
	PlayerProxyComponent->CustomMarkers.Add(Marker2);
	PlayerProxyComponent->OnRep_CustomMarkers();
}

void AGWM_LevelRemoteBotPawn::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HasAuthority() && IsValid(SavedBeaconActor))
	{
		SavedBeaconActor->Destroy();
		SavedBeaconActor = nullptr;
	}

	Super::EndPlay(EndPlayReason);
}

void AGWM_LevelRemoteBotPawn::PostNetReceiveLocationAndRotation()
{
	if (HasAuthority())
	{
		Super::PostNetReceiveLocationAndRotation();
		return;
	}

	const FVector PrevLoc = bHasReceivedNetTransform ? SmoothedClientLocation : GetActorLocation();
	const FRotator PrevRot = bHasReceivedNetTransform ? SmoothedClientRotation : GetActorRotation();

	Super::PostNetReceiveLocationAndRotation();

	const FVector NewNetLoc = GetActorLocation();
	const FRotator NewNetRot = GetActorRotation();
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const double DeltaNet = Now - LastNetReceiveTime;
	const bool bTeleportSnap = !bHasReceivedNetTransform || FVector::DistSquared(PrevLoc, NewNetLoc) > FMath::Square(350.0f);

	if (!bTeleportSnap && LastNetReceiveTime > 0.0 && DeltaNet > KINDA_SMALL_NUMBER && DeltaNet < 0.5)
	{
		NetEstimatedVelocity = ((NewNetLoc - NetTargetLocation) / static_cast<float>(DeltaNet)).GetClampedToMaxSize(1800.0f);
	}
	else
	{
		// 瞬移拉回或首包时清零外推速度，防止下一帧发生过冲抖动
		NetEstimatedVelocity = FVector::ZeroVector;
	}

	NetTargetLocation = NewNetLoc;
	NetTargetRotation = NewNetRot;
	LastNetReceiveTime = Now;

	if (bTeleportSnap)
	{
		bHasReceivedNetTransform = true;
		SmoothedClientLocation = NewNetLoc;
		SmoothedClientRotation = NewNetRot;
	}
	else
	{
		SmoothedClientLocation = PrevLoc;
		SmoothedClientRotation = PrevRot;
		SetActorLocationAndRotation(SmoothedClientLocation, SmoothedClientRotation, false, nullptr, ETeleportType::TeleportPhysics);
	}
}

void AGWM_LevelRemoteBotPawn::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!HasAuthority())
	{
		if (!bHasReceivedNetTransform) return;

		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : LastNetReceiveTime;
		const float ExtrapSeconds = FMath::Clamp(static_cast<float>(Now - LastNetReceiveTime), 0.0f, 0.12f);
		const FVector PredictedTarget = NetTargetLocation + NetEstimatedVelocity * ExtrapSeconds;

		SmoothedClientLocation = FMath::VInterpTo(SmoothedClientLocation, PredictedTarget, DeltaTime, 20.0f);
		SmoothedClientRotation = FMath::RInterpTo(SmoothedClientRotation, NetTargetRotation, DeltaTime, 16.0f);
		SetActorLocationAndRotation(SmoothedClientLocation, SmoothedClientRotation, false, nullptr, ETeleportType::TeleportPhysics);
		return;
	}

	RunningTime += DeltaTime * MovementFrequency;

	const float OffsetX = FMath::Sin(RunningTime) * AmplitudeX;
	const float OffsetY = FMath::Sin(RunningTime * 2.0f) * 0.5f * AmplitudeY;
	const FVector NewLocation = CenterLocation + FVector(OffsetX, OffsetY, 0.0f);

	const FVector ForwardDir = (NewLocation - GetActorLocation()).GetSafeNormal2D();
	SetActorLocation(NewLocation);

	if (!ForwardDir.IsNearlyZero()) SetActorRotation(ForwardDir.Rotation());
}

void AGWM_LevelRemoteBotPawn::SaveSnapshot()
{
	if (!HasAuthority()) return;

	bHasSavedSnapshot = true;
	SavedRunningTime = RunningTime;
	SavedLocation = GetActorLocation();
	SavedRotation = GetActorRotation();

	BotVisualColor = FLinearColor(0.15f, 0.95f, 0.55f, 1.0f);
	BotStatusText = LOCTEXT("RemoteBotSnapshotSavedStatus", "模拟远端队友 [已记录存档快照 / Snapshot Saved]").ToString();
	RepVisuals.BotVisualColor = BotVisualColor;
	RepVisuals.BotStatusText = BotStatusText;
	RepVisuals.bHasRepVisuals = true;
	OnRep_BotVisuals();

	if (UWorld* World = GetWorld())
	{
		// 销毁旧信标并采用 SpawnActorDeferred 重建新信标，确保 COND_InitialOnly 的文字与坐标对全客户端/JIP 完全一致
		if (IsValid(SavedBeaconActor))
		{
			SavedBeaconActor->Destroy();
			SavedBeaconActor = nullptr;
		}

		const FVector BeaconLoc(SavedLocation.X, SavedLocation.Y, 8.0f);
		const FTransform BeaconTransform(FRotator::ZeroRotator, BeaconLoc);
		SavedBeaconActor = World->SpawnActorDeferred<AGWM_LevelBlockActor>(
			AGWM_LevelBlockActor::StaticClass(),
			BeaconTransform,
			nullptr,
			nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (SavedBeaconActor)
		{
			SavedBeaconActor->SetReplicatingMovement(false);
			SavedBeaconActor->Tags.AddUnique(FName(TEXT("GWM_ArenaSpawned")));
			SavedBeaconActor->Tags.AddUnique(FName(TEXT("GWM_BotSnapshotBeacon")));
			SavedBeaconActor->SetupBlock(FVector(1.8f, 1.8f, 0.14f), FLinearColor(1.0f, 0.82f, 0.12f, 1.0f), true, false);
			SavedBeaconActor->SetupBlockLabel(
				FText::Format(
					LOCTEXT("SavedBeaconLabelFmt", "★ 存档记录点 (X:{0}, Y:{1})\n读档后假人将瞬移回此信标"),
					FText::AsNumber(FMath::RoundToInt(SavedLocation.X)),
					FText::AsNumber(FMath::RoundToInt(SavedLocation.Y))).ToString(),
				FVector(0.0f, 0.0f, 165.0f),
				FRotator(0.0f, 90.0f, 0.0f),
				22.0f,
				FColor(255, 225, 80, 255));
			SavedBeaconActor->FinishSpawning(BeaconTransform);
		}
	}

	ForceNetUpdate();
}

void AGWM_LevelRemoteBotPawn::ApplyDirtyOffset()
{
	if (!HasAuthority()) return;

	RunningTime += PI * 0.75f;
	const float OffsetX = FMath::Sin(RunningTime) * AmplitudeX;
	const float OffsetY = FMath::Sin(RunningTime * 2.0f) * 0.5f * AmplitudeY;
	const FVector NewLocation = CenterLocation + FVector(OffsetX, OffsetY, 0.0f);
	const FVector TangentDir(FMath::Cos(RunningTime) * AmplitudeX, FMath::Cos(RunningTime * 2.0f) * AmplitudeY, 0.0f);
	const FRotator NewRotation = TangentDir.IsNearlyZero() ? GetActorRotation() : TangentDir.GetSafeNormal2D().Rotation();

	SetActorLocationAndRotation(NewLocation, NewRotation, false, nullptr, ETeleportType::ResetPhysics);

	BotVisualColor = FLinearColor(1.0f, 0.32f, 0.12f, 1.0f);
	BotStatusText = LOCTEXT("RemoteBotDirtyStatus", "模拟远端队友 [脏状态: 位置与迷雾已污染偏移]").ToString();
	RepVisuals.BotVisualColor = BotVisualColor;
	RepVisuals.BotStatusText = BotStatusText;
	RepVisuals.bHasRepVisuals = true;
	OnRep_BotVisuals();
	ForceNetUpdate();
}

bool AGWM_LevelRemoteBotPawn::RestoreSnapshot()
{
	if (!HasAuthority()) return false;

	if (!bHasSavedSnapshot)
	{
		SavedRunningTime = 0.0f;
		SavedLocation = CenterLocation;
		SavedRotation = FRotator::ZeroRotator;
	}

	RunningTime = SavedRunningTime;
	SetActorLocationAndRotation(SavedLocation, SavedRotation, false, nullptr, ETeleportType::ResetPhysics);

	BotVisualColor = FLinearColor(0.10f, 0.75f, 0.95f, 1.0f);
	BotStatusText = bHasSavedSnapshot
		? LOCTEXT("RemoteBotRestoredBeaconStatus", "模拟远端队友 [已读档还原至金色信标!]").ToString()
		: LOCTEXT("RemoteBotRestoredOriginStatus", "模拟远端队友 [已读档还原至初始起点]").ToString();
	RepVisuals.BotVisualColor = BotVisualColor;
	RepVisuals.BotStatusText = BotStatusText;
	RepVisuals.bHasRepVisuals = true;
	OnRep_BotVisuals();
	ForceNetUpdate();
	return true;
}

// ============================================================================
// AGWM_LevelSignboard
// ============================================================================
AGWM_LevelSignboard::AGWM_LevelSignboard(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (MatFinder.Succeeded()) BasicShapeMaterialAsset = MatFinder.Object;

	BaseMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BaseMesh"));
	BaseMesh->SetupAttachment(RootComponent);
	if (CubeFinder.Succeeded()) BaseMesh->SetStaticMesh(CubeFinder.Object);
	BaseMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 10.0f));
	BaseMesh->SetRelativeScale3D(FVector(0.8f, 3.8f, 0.2f));
	BaseMesh->SetCollisionProfileName(TEXT("BlockAll"));
	BaseMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

	PillarMeshLeft = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PillarMeshLeft"));
	PillarMeshLeft->SetupAttachment(RootComponent);
	if (CylFinder.Succeeded()) PillarMeshLeft->SetStaticMesh(CylFinder.Object);
	PillarMeshLeft->SetRelativeLocation(FVector(0.0f, -150.0f, 110.0f));
	PillarMeshLeft->SetRelativeScale3D(FVector(0.3f, 0.3f, 2.0f));
	PillarMeshLeft->SetCollisionProfileName(TEXT("BlockAll"));
	PillarMeshLeft->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

	PillarMeshRight = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PillarMeshRight"));
	PillarMeshRight->SetupAttachment(RootComponent);
	if (CylFinder.Succeeded()) PillarMeshRight->SetStaticMesh(CylFinder.Object);
	PillarMeshRight->SetRelativeLocation(FVector(0.0f, 150.0f, 110.0f));
	PillarMeshRight->SetRelativeScale3D(FVector(0.3f, 0.3f, 2.0f));
	PillarMeshRight->SetCollisionProfileName(TEXT("BlockAll"));
	PillarMeshRight->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

	BackboardMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BackboardMesh"));
	BackboardMesh->SetupAttachment(RootComponent);
	if (CubeFinder.Succeeded()) BackboardMesh->SetStaticMesh(CubeFinder.Object);
	BackboardMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 210.0f));
	BackboardMesh->SetRelativeScale3D(FVector(0.16f, 3.6f, 2.2f));
	BackboardMesh->SetCollisionProfileName(TEXT("BlockAll"));
	BackboardMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

	FrameMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FrameMesh"));
	FrameMesh->SetupAttachment(RootComponent);
	if (CubeFinder.Succeeded()) FrameMesh->SetStaticMesh(CubeFinder.Object);
	FrameMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 210.0f));
	FrameMesh->SetRelativeScale3D(FVector(0.12f, 3.7f, 2.3f));
	FrameMesh->SetCollisionProfileName(TEXT("BlockAll"));
	FrameMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

	TitleLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleLabel"));
	TitleLabel->SetupAttachment(RootComponent);
	TitleLabel->SetRelativeLocation(FVector(12.0f, 0.0f, 280.0f));
	TitleLabel->SetRelativeRotation(FRotator::ZeroRotator);
	FGWM_LevelFontUtils::ConfigureTextLabel(TitleLabel, 26.0f, EHorizTextAligment::EHTA_Center, FColor(255, 215, 0, 255));

	SubtitleLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("SubtitleLabel"));
	SubtitleLabel->SetupAttachment(RootComponent);
	SubtitleLabel->SetRelativeLocation(FVector(12.0f, 0.0f, 250.0f));
	SubtitleLabel->SetRelativeRotation(FRotator::ZeroRotator);
	FGWM_LevelFontUtils::ConfigureTextLabel(SubtitleLabel, 16.0f, EHorizTextAligment::EHTA_Center, FColor(240, 220, 120, 255));

	StepsLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StepsLabel"));
	StepsLabel->SetupAttachment(RootComponent);
	StepsLabel->SetRelativeLocation(FVector(12.0f, 0.0f, 215.0f));
	StepsLabel->SetRelativeRotation(FRotator::ZeroRotator);
	FGWM_LevelFontUtils::ConfigureTextLabel(StepsLabel, 13.0f, EHorizTextAligment::EHTA_Center, FColor(220, 240, 255, 255), EVRTA_TextTop);

	ResultsLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ResultsLabel"));
	ResultsLabel->SetupAttachment(RootComponent);
	ResultsLabel->SetRelativeLocation(FVector(12.0f, 0.0f, 135.0f));
	ResultsLabel->SetRelativeRotation(FRotator::ZeroRotator);
	FGWM_LevelFontUtils::ConfigureTextLabel(ResultsLabel, 13.0f, EHorizTextAligment::EHTA_Center, FColor(100, 255, 140, 255), EVRTA_TextTop);

	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(2.0f);
	SetMinNetUpdateFrequency(0.5f);
}

void AGWM_LevelSignboard::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority() && !RepSetup.bHasRepSetup)
	{
		RepSetup.TitleText = TitleText;
		RepSetup.SubtitleText = SubtitleText;
		RepSetup.StepsText = StepsText;
		RepSetup.ResultsText = ResultsText;
		RepSetup.AccentColor = AccentColor;
		RepSetup.bHasRepSetup = true;
	}

	OnRep_Setup();
	if (HasAuthority()) SetNetDormancy(DORM_DormantAll);
}

void AGWM_LevelSignboard::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AGWM_LevelSignboard, RepSetup, COND_InitialOnly);
}

void AGWM_LevelSignboard::OnRep_Setup()
{
	if (RepSetup.bHasRepSetup)
	{
		TitleText = RepSetup.TitleText;
		SubtitleText = RepSetup.SubtitleText;
		StepsText = RepSetup.StepsText;
		ResultsText = RepSetup.ResultsText;
		AccentColor = RepSetup.AccentColor;
	}

	const bool bHasCustomText = !TitleText.IsEmpty() || !SubtitleText.IsEmpty();
	if (bHasCustomText)
	{
		if (BackboardMesh)
		{
			BackboardMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 235.0f));
			BackboardMesh->SetRelativeScale3D(FVector(0.16f, 5.4f, 3.2f));
		}
		if (FrameMesh)
		{
			FrameMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 235.0f));
			FrameMesh->SetRelativeScale3D(FVector(0.12f, 5.55f, 3.35f));
		}
		if (TitleLabel) TitleLabel->SetRelativeLocation(FVector(12.0f, 0.0f, 350.0f));
		if (SubtitleLabel) SubtitleLabel->SetRelativeLocation(FVector(12.0f, 0.0f, 302.0f));
		if (StepsLabel) StepsLabel->SetRelativeLocation(FVector(12.0f, 0.0f, 255.0f));
		if (ResultsLabel) ResultsLabel->SetRelativeLocation(FVector(12.0f, 0.0f, 155.0f));
	}

	if (TitleLabel)
	{
		if (!TitleText.IsEmpty()) TitleLabel->SetText(TitleText);
		FGWM_LevelFontUtils::ApplyChineseFont(TitleLabel, 32.0f, EHorizTextAligment::EHTA_Center, FColor(255, 215, 0, 255));
	}
	if (SubtitleLabel)
	{
		if (!SubtitleText.IsEmpty()) SubtitleLabel->SetText(SubtitleText);
		FGWM_LevelFontUtils::ApplyChineseFont(SubtitleLabel, 21.0f, EHorizTextAligment::EHTA_Center, FColor(240, 220, 120, 255));
	}
	if (StepsLabel)
	{
		if (!StepsText.IsEmpty()) StepsLabel->SetText(StepsText);
		FGWM_LevelFontUtils::ApplyChineseFont(StepsLabel, 18.0f, EHorizTextAligment::EHTA_Center, FColor(220, 240, 255, 255), EVRTA_TextTop);
	}
	if (ResultsLabel)
	{
		if (!ResultsText.IsEmpty()) ResultsLabel->SetText(ResultsText);
		FGWM_LevelFontUtils::ApplyChineseFont(ResultsLabel, 18.0f, EHorizTextAligment::EHTA_Center, FColor(100, 255, 140, 255), EVRTA_TextTop);
	}

	if (!BasicShapeMaterialAsset) return;

	GWM_ArenaInternal::ApplyCachedShapeColor(FrameMesh, this, BasicShapeMaterialAsset, CachedFrameMID, AccentColor);
	GWM_ArenaInternal::ApplyCachedShapeColor(BackboardMesh, this, BasicShapeMaterialAsset, CachedBackboardMID, FLinearColor(0.02f, 0.03f, 0.05f, 1.0f));

	const FLinearColor PillarColor(0.08f, 0.10f, 0.14f, 1.0f);
	if (!IsValid(CachedSupportMID))
	{
		CachedSupportMID = UMaterialInstanceDynamic::Create(BasicShapeMaterialAsset, this);
	}
	if (IsValid(CachedSupportMID))
	{
		CachedSupportMID->SetVectorParameterValue(TEXT("Color"), PillarColor);
		CachedSupportMID->SetVectorParameterValue(TEXT("BaseColor"), PillarColor);
		for (UStaticMeshComponent* SupportMesh : { BaseMesh.Get(), PillarMeshLeft.Get(), PillarMeshRight.Get() })
		{
			if (SupportMesh) SupportMesh->SetMaterial(0, CachedSupportMID);
		}
	}
}

void AGWM_LevelSignboard::SetupSignboard(
	const FText& InTitle,
	const FText& InSubtitle,
	const FText& InSteps,
	const FText& InResults,
	const FLinearColor& InAccentColor)
{
	TitleText = InTitle;
	SubtitleText = InSubtitle;
	StepsText = InSteps;
	ResultsText = InResults;
	AccentColor = InAccentColor;

	RepSetup.TitleText = InTitle;
	RepSetup.SubtitleText = InSubtitle;
	RepSetup.StepsText = InSteps;
	RepSetup.ResultsText = InResults;
	RepSetup.AccentColor = InAccentColor;
	RepSetup.bHasRepSetup = true;

	OnRep_Setup();
}

// ============================================================================
// AGWM_LevelArenaBuilder
// ============================================================================
AGWM_LevelArenaBuilder::AGWM_LevelArenaBuilder(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded()) CubeMesh = CubeFinder.Object;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderFinder.Succeeded()) CylinderMesh = CylinderFinder.Object;

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (MatFinder.Succeeded()) BasicShapeMat = MatFinder.Object;

	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(2.0f);
	SetMinNetUpdateFrequency(0.5f);
}

void AGWM_LevelArenaBuilder::BeginPlay()
{
	Super::BeginPlay();

	UWorld* World = GetWorld();

	if (HasAuthority())
	{
		ResolveExistingArenaActors();
		if (bAutoBuildOnBeginPlay && SpawnedArenaActors.Num() == 0)
		{
			// BuildShowcaseArena() 内部 BuildGlobalEnvironment() 已单次执行 EnsureArenaLighting()
			BuildShowcaseArena();
		}
		else
		{
			if (bSpawnDirectionalLighting) EnsureArenaLighting();
			if (SpawnedArenaActors.Num() > 0)
			{
				RestorePreSavedArenaVisuals();
				AGWM_LevelGameMode::EnsureRuntimeQuestSources(World);
			}
		}
		SetNetDormancy(DORM_DormantAll);
		return;
	}

	if (bSpawnDirectionalLighting) EnsureArenaLighting();

	// 客户端仅清理本构建器产生的非复制预置幽灵实体，绝不误删场景内无关 AStaticMeshActor
	if (bAutoBuildOnBeginPlay && World)
	{
		TArray<AActor*> StartupGhosts;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Candidate = *It;
			if (!IsValid(Candidate) || Candidate == this) continue;
			if (!Candidate->IsNetStartupActor() || Candidate->GetIsReplicated()) continue;

			if (Candidate->ActorHasTag(FName(TEXT("GWM_ArenaSpawned")))) StartupGhosts.Add(Candidate);
		}
		for (AActor* Ghost : StartupGhosts)
		{
			if (IsValid(Ghost)) Ghost->Destroy();
		}
	}

	ResolveExistingArenaActors();
	if (SpawnedArenaActors.Num() > 0)
	{
		RestorePreSavedArenaVisuals();
		AGWM_LevelGameMode::EnsureRuntimeQuestSources(World);
	}
}

void AGWM_LevelArenaBuilder::LoadSharedMeshesAndMaterials()
{
	// 资源已在构造期由 ConstructorHelpers 强引用预加载，此处仅作保底兜底
}

void AGWM_LevelArenaBuilder::RegisterSpawnedActor(AActor* Actor, const FName& Subfolder)
{
	if (!Actor) return;

	Actor->Tags.AddUnique(FName(TEXT("GWM_ArenaSpawned")));
	Actor->Tags.AddUnique(FName(TEXT("GWM_ArenaActor")));
	SpawnedArenaActors.Add(Actor);

#if WITH_EDITOR
	Actor->SetIsSpatiallyLoaded(false);
	if (!Subfolder.IsNone())
	{
		Actor->SetFolderPath(FName(FString::Printf(TEXT("GWM_Arena/%s"), *Subfolder.ToString())));
	}
	else
	{
		Actor->SetFolderPath(FName(TEXT("GWM_Arena")));
	}
#endif
}

void AGWM_LevelArenaBuilder::ResolveExistingArenaActors()
{
	SpawnedArenaActors.Empty();
	UWorld* World = GetWorld();
	if (!World) return;

	TArray<AActor*> FoundActors;
	UGameplayStatics::GetAllActorsWithTag(World, FName(TEXT("GWM_ArenaSpawned")), FoundActors);

	for (AActor* Actor : FoundActors)
	{
		if (Actor && Actor != this) SpawnedArenaActors.Add(Actor);
	}
}

void AGWM_LevelArenaBuilder::RestorePreSavedArenaVisuals()
{
	if (!BasicShapeMat) return;

	for (AActor* Actor : SpawnedArenaActors)
	{
		if (!IsValid(Actor)) continue;

		for (const FName& Tag : Actor->Tags)
		{
			const FString TagStr = Tag.ToString();
			if (TagStr.StartsWith(TEXT("GWM_Color:")))
			{
				TArray<FString> Parts;
				TagStr.Mid(10).ParseIntoArray(Parts, TEXT(","));
				if (Parts.Num() >= 3)
				{
					FLinearColor RestoredColor(
						FCString::Atof(*Parts[0]),
						FCString::Atof(*Parts[1]),
						FCString::Atof(*Parts[2]),
						Parts.Num() >= 4 ? FCString::Atof(*Parts[3]) : 1.0f);
					if (RestoredColor.GetMax() < 0.35f)
					{
						RestoredColor.R = FMath::Clamp(RestoredColor.R * 3.2f + 0.14f, 0.0f, 1.0f);
						RestoredColor.G = FMath::Clamp(RestoredColor.G * 3.2f + 0.18f, 0.0f, 1.0f);
						RestoredColor.B = FMath::Clamp(RestoredColor.B * 3.2f + 0.24f, 0.0f, 1.0f);
					}
					if (UStaticMeshComponent* MeshComp = Actor->FindComponentByClass<UStaticMeshComponent>())
					{
						if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BasicShapeMat, Actor))
						{
							MID->SetVectorParameterValue(TEXT("Color"), RestoredColor);
							MID->SetVectorParameterValue(TEXT("BaseColor"), RestoredColor);
							MeshComp->SetMaterial(0, MID);
						}
					}
				}
				break;
			}
		}

		if (Actor->IsA<AStaticMeshActor>() || Actor->ActorHasTag(FName(TEXT("DummyPawn_NonPlayer"))))
		{
			TInlineComponentArray<UTextRenderComponent*> TextComps(Actor);
			for (UTextRenderComponent* TextComp : TextComps)
			{
				if (TextComp) FGWM_LevelFontUtils::ApplyChineseFont(TextComp);
			}
		}
	}
}

void AGWM_LevelArenaBuilder::ClearShowcaseArena()
{
	UWorld* World = GetWorld();
	if (!World) return;

	for (AActor* Actor : SpawnedArenaActors)
	{
		if (IsValid(Actor) && Actor != this) Actor->Destroy();
	}
	SpawnedArenaActors.Empty();

	// 严格仅销毁带 GWM_ArenaSpawned 标记的构建器产物，绝不误删关卡设计师放置的普通静态网格体
	TArray<AActor*> TaggedActors;
	UGameplayStatics::GetAllActorsWithTag(World, FName(TEXT("GWM_ArenaSpawned")), TaggedActors);
	for (AActor* Actor : TaggedActors)
	{
		if (IsValid(Actor) && Actor != this) Actor->Destroy();
	}
}

void AGWM_LevelArenaBuilder::BuildShowcaseArena()
{
	UWorld* World = GetWorld();
	if (!World) return;
	if (World->IsGameWorld() && !HasAuthority()) return;

	ClearShowcaseArena();
	LoadSharedMeshesAndMaterials();

	BuildGlobalEnvironment();
	BuildZone0_CommandHub();
	BuildZone1_POIElevation();
	BuildZone2_ClusteringStress();
	BuildZone3_FogOfWar();
	BuildZone4_QuestAndConcave();
	BuildZone5_TrackingAndFSM();
	BuildZone6_FastTravelAndWP();
	BuildZone7_MultiplayerAndSave();

#if WITH_EDITOR
	MarkPackageDirty();
#endif
}

AActor* AGWM_LevelArenaBuilder::SpawnStaticBlock(
	const FVector& Location,
	const FVector& Scale,
	const FLinearColor& Color,
	const FName& Tag,
	const FName& Subfolder,
	const FRotator& Rotation,
	bool bCylinder)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	const FTransform SpawnTransform(Rotation, Location);
	AGWM_LevelBlockActor* BlockActor = World->SpawnActorDeferred<AGWM_LevelBlockActor>(
		AGWM_LevelBlockActor::StaticClass(),
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!BlockActor) return nullptr;

	const bool bEnableCol = (Tag != FName(TEXT("GlobalBoundsPlate")));
	BlockActor->SetupBlock(Scale, Color, bCylinder, bEnableCol);
	BlockActor->Tags.AddUnique(FName(*FString::Printf(TEXT("GWM_Color:%.3f,%.3f,%.3f,%.3f"), Color.R, Color.G, Color.B, Color.A)));
	if (!Tag.IsNone()) BlockActor->Tags.AddUnique(Tag);
	BlockActor->FinishSpawning(SpawnTransform);

	RegisterSpawnedActor(BlockActor, Subfolder);
	return BlockActor;
}

AGWM_LevelBlockActor* AGWM_LevelArenaBuilder::SpawnLabeledBlock(
	const FVector& Location,
	const FVector& Scale,
	const FLinearColor& Color,
	const FString& LabelText,
	const FVector& LabelOffset,
	const FRotator& LabelRotation,
	float LabelWorldSize,
	const FColor& LabelColor,
	const FName& Tag,
	const FName& Subfolder,
	const FRotator& Rotation,
	bool bCylinder)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	const FTransform SpawnTransform(Rotation, Location);
	AGWM_LevelBlockActor* BlockActor = World->SpawnActorDeferred<AGWM_LevelBlockActor>(
		AGWM_LevelBlockActor::StaticClass(),
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!BlockActor) return nullptr;

	const bool bEnableCol = (Tag != FName(TEXT("GlobalBoundsPlate")));
	BlockActor->SetupBlock(Scale, Color, bCylinder, bEnableCol);
	BlockActor->SetupBlockLabel(LabelText, LabelOffset, LabelRotation, LabelWorldSize, LabelColor);
	BlockActor->Tags.AddUnique(FName(*FString::Printf(TEXT("GWM_Color:%.3f,%.3f,%.3f,%.3f"), Color.R, Color.G, Color.B, Color.A)));
	if (!Tag.IsNone()) BlockActor->Tags.AddUnique(Tag);
	BlockActor->FinishSpawning(SpawnTransform);

	RegisterSpawnedActor(BlockActor, Subfolder);
	return BlockActor;
}

AGWM_LevelSignboard* AGWM_LevelArenaBuilder::SpawnSignboard(
	const FVector& Location,
	const FRotator& Rotation,
	const FText& Title,
	const FText& Subtitle,
	const FText& Steps,
	const FText& Results,
	const FLinearColor& AccentColor,
	const FName& Subfolder)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	const FTransform SpawnTransform(Rotation, Location);
	AGWM_LevelSignboard* Signboard = World->SpawnActorDeferred<AGWM_LevelSignboard>(
		AGWM_LevelSignboard::StaticClass(),
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Signboard) return nullptr;

	Signboard->SetupSignboard(Title, Subtitle, Steps, Results, AccentColor);
	Signboard->FinishSpawning(SpawnTransform);

	RegisterSpawnedActor(Signboard, Subfolder);
	return Signboard;
}

AGWM_LevelInteractPedestal* AGWM_LevelArenaBuilder::SpawnPedestal(
	const FVector& Location,
	const FText& Title,
	const FText& Instructions,
	float Yaw,
	const FName& Subfolder,
	EGWM_PedestalActionType ActionType)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	const FTransform SpawnTransform(FRotator(0.0f, Yaw, 0.0f), Location);
	AGWM_LevelInteractPedestal* Pedestal = World->SpawnActorDeferred<AGWM_LevelInteractPedestal>(
		AGWM_LevelInteractPedestal::StaticClass(),
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Pedestal) return nullptr;

	const FLinearColor SlatePedestal(0.1f, 0.12f, 0.16f, 1.0f);
	Pedestal->SetupPedestal(ActionType, Title, Instructions, SlatePedestal, true, FVector(1.0f, 1.0f, 0.9f));
	Pedestal->FinishSpawning(SpawnTransform);

	RegisterSpawnedActor(Pedestal, Subfolder);
	return Pedestal;
}

AGWM_LevelTeleportPillar* AGWM_LevelArenaBuilder::SpawnTeleportPillar(
	const FVector& Location,
	const FVector& DestLocation,
	float DestYaw,
	const FText& DisplayName,
	const FName& Subfolder)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	const FTransform SpawnTransform(FRotator(0.0f, DestYaw, 0.0f), Location);
	AGWM_LevelTeleportPillar* Pillar = World->SpawnActorDeferred<AGWM_LevelTeleportPillar>(
		AGWM_LevelTeleportPillar::StaticClass(),
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Pillar) return nullptr;

	const FLinearColor CyanGlow(0.1f, 0.6f, 1.0f, 1.0f);
	Pillar->SetupPillar(DestLocation, DestYaw, DisplayName, CyanGlow, FVector(1.2f, 1.2f, 2.5f));
	Pillar->FinishSpawning(SpawnTransform);

	RegisterSpawnedActor(Pillar, Subfolder);
	return Pillar;
}

AGWM_LevelPOIActor* AGWM_LevelArenaBuilder::SpawnPOIActor(
	const FVector& Location,
	const FGameplayTag& POIType,
	const FText& LocationName,
	const FGameplayTag& RegionTag,
	int32 DisplayPriority,
	bool bCanFastTravel,
	bool bShowWhenUnrevealed,
	float ArrivalRadius,
	const FLinearColor& Color,
	const FName& Subfolder,
	const FVector& Scale,
	bool bCylinder,
	const FGuid& InStablePOIId,
	float MinVisibleZoom,
	float MaxVisibleZoom)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	const FTransform SpawnTransform(FRotator::ZeroRotator, Location);
	AGWM_LevelPOIActor* POIActor = World->SpawnActorDeferred<AGWM_LevelPOIActor>(
		AGWM_LevelPOIActor::StaticClass(),
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!POIActor) return nullptr;

	POIActor->SetupPOI(POIType, LocationName, RegionTag, DisplayPriority, bCanFastTravel, bShowWhenUnrevealed, ArrivalRadius, MinVisibleZoom, MaxVisibleZoom, InStablePOIId);
	POIActor->bUseCylinderMesh = bCylinder;
	UStaticMesh* MeshToUse = bCylinder ? CylinderMesh.Get() : CubeMesh.Get();
	POIActor->SetVisualMesh(MeshToUse, Scale, Color);
	POIActor->FinishSpawning(SpawnTransform);

	RegisterSpawnedActor(POIActor, Subfolder);
	return POIActor;
}

AGWM_LevelRegionUnlockVolume* AGWM_LevelArenaBuilder::SpawnUnlockVolume(
	const FVector& Location,
	const FVector& Extent,
	const FGameplayTag& RegionTag,
	bool bOnlyPlayerCanUnlock,
	bool bDestroyOnUnlock,
	const FLinearColor& BorderColor,
	const FName& Subfolder)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	const FTransform SpawnTransform(FRotator::ZeroRotator, Location);
	AGWM_LevelRegionUnlockVolume* Volume = World->SpawnActorDeferred<AGWM_LevelRegionUnlockVolume>(
		AGWM_LevelRegionUnlockVolume::StaticClass(),
		SpawnTransform,
		nullptr,
		nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Volume) return nullptr;

	Volume->SetupRegionConfig(RegionTag, bOnlyPlayerCanUnlock, bDestroyOnUnlock);
	const FString LabelText = FText::Format(
		LOCTEXT("UnlockVolumeLabelFmt", "战争迷雾解锁光圈 [{0}]\n(仅玩家踏入可触发解锁)"),
		FText::FromString(RegionTag.ToString())).ToString();
	Volume->SetupVolumeVisuals(Extent, BorderColor, LabelText);
	Volume->FinishSpawning(SpawnTransform);

	RegisterSpawnedActor(Volume, Subfolder);
	return Volume;
}

void AGWM_LevelArenaBuilder::EnsureArenaLighting()
{
	UWorld* World = GetWorld();
	if (!World) return;
	if (IsRunningDedicatedServer() || World->IsNetMode(NM_DedicatedServer)) return;

	auto ActivateAndProtectEnvActor = [](AActor* EnvActor)
	{
		if (!IsValid(EnvActor)) return;
		EnvActor->Tags.AddUnique(FName(TEXT("UDSC_KeepEnvironment")));
		EnvActor->Tags.AddUnique(FName(TEXT("GWM_Keep")));
		EnvActor->Tags.Remove(FName(TEXT("GWM_ArenaSpawned")));
		EnvActor->SetActorHiddenInGame(false);
		EnvActor->SetActorTickEnabled(true);

		TInlineComponentArray<USceneComponent*> SceneComps(EnvActor);
		for (USceneComponent* SceneComp : SceneComps)
		{
			if (!SceneComp) continue;
			SceneComp->SetVisibility(true, true);
			SceneComp->SetHiddenInGame(false, true);
			SceneComp->SetComponentTickEnabled(true);
			SceneComp->MarkRenderStateDirty();
		}
#if WITH_EDITOR
		EnvActor->SetIsSpatiallyLoaded(false);
#endif
	};

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ADirectionalLight* FoundSun = nullptr;
	ADirectionalLight* FoundFill = nullptr;
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (!IsValid(*It)) continue;
		if (It->ActorHasTag(FName(TEXT("GWM_FillLight"))))
		{
			FoundFill = *It;
		}
		else if (!FoundSun)
		{
			FoundSun = *It;
		}
	}
	if (!FoundSun)
	{
		FoundSun = World->SpawnActor<ADirectionalLight>(
			ADirectionalLight::StaticClass(),
			FVector(0.0f, 0.0f, 1200.0f),
			FRotator(-50.0f, -35.0f, 0.0f),
			SpawnParams);
	}
	if (FoundSun)
	{
		ActivateAndProtectEnvActor(FoundSun);
		if (UDirectionalLightComponent* LightComp = Cast<UDirectionalLightComponent>(FoundSun->GetLightComponent()))
		{
			LightComp->SetMobility(EComponentMobility::Movable);
			LightComp->SetIntensity(FMath::Max(LightComp->Intensity, 12.0f));
			LightComp->SetLightColor(FLinearColor(1.0f, 0.98f, 0.94f));
			LightComp->SetAtmosphereSunLight(true);
			LightComp->SetAtmosphereSunLightIndex(0);
			LightComp->MarkRenderStateDirty();
		}
		FoundSun->SetActorRotation(FRotator(-45.0f, -35.0f, 0.0f));
	}

	if (!FoundFill)
	{
		FoundFill = World->SpawnActor<ADirectionalLight>(
			ADirectionalLight::StaticClass(),
			FVector(0.0f, 0.0f, 1100.0f),
			FRotator(-55.0f, 145.0f, 0.0f),
			SpawnParams);
		if (FoundFill) FoundFill->Tags.AddUnique(FName(TEXT("GWM_FillLight")));
	}
	if (FoundFill)
	{
		ActivateAndProtectEnvActor(FoundFill);
		if (UDirectionalLightComponent* FillComp = Cast<UDirectionalLightComponent>(FoundFill->GetLightComponent()))
		{
			FillComp->SetMobility(EComponentMobility::Movable);
			FillComp->SetIntensity(4.5f);
			FillComp->SetLightColor(FLinearColor(0.85f, 0.92f, 1.0f));
			FillComp->SetCastShadows(false);
			FillComp->SetAtmosphereSunLight(false);
			FillComp->MarkRenderStateDirty();
		}
		FoundFill->SetActorRotation(FRotator(-55.0f, 145.0f, 0.0f));
	}

	ASkyAtmosphere* FoundAtmos = nullptr;
	for (TActorIterator<ASkyAtmosphere> It(World); It; ++It)
	{
		if (IsValid(*It)) { FoundAtmos = *It; break; }
	}
	if (!FoundAtmos)
	{
		FoundAtmos = World->SpawnActor<ASkyAtmosphere>(
			ASkyAtmosphere::StaticClass(),
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			SpawnParams);
	}
	if (FoundAtmos) ActivateAndProtectEnvActor(FoundAtmos);

	ASkyLight* FoundSkyLight = nullptr;
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		if (IsValid(*It)) { FoundSkyLight = *It; break; }
	}
	if (!FoundSkyLight)
	{
		FoundSkyLight = World->SpawnActor<ASkyLight>(
			ASkyLight::StaticClass(),
			FVector(0.0f, 0.0f, 600.0f),
			FRotator::ZeroRotator,
			SpawnParams);
	}
	if (FoundSkyLight)
	{
		ActivateAndProtectEnvActor(FoundSkyLight);
		if (USkyLightComponent* SkyComp = FoundSkyLight->GetLightComponent())
		{
			SkyComp->SetMobility(EComponentMobility::Movable);
			SkyComp->SetIntensity(FMath::Max(SkyComp->Intensity, 4.0f));
			SkyComp->bLowerHemisphereIsBlack = false;
			SkyComp->LowerHemisphereColor = FLinearColor(0.32f, 0.36f, 0.44f, 1.0f);
			SkyComp->SetRealTimeCapture(true);
			SkyComp->RecaptureSky();
			SkyComp->MarkRenderStateDirty();
		}
	}

	AExponentialHeightFog* FoundFog = nullptr;
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		if (IsValid(*It)) { FoundFog = *It; break; }
	}
	if (!FoundFog)
	{
		FoundFog = World->SpawnActor<AExponentialHeightFog>(
			AExponentialHeightFog::StaticClass(),
			FVector(0.0f, 0.0f, -200.0f),
			FRotator::ZeroRotator,
			SpawnParams);
	}
	if (FoundFog) ActivateAndProtectEnvActor(FoundFog);

	APostProcessVolume* FoundPPV = nullptr;
	for (TActorIterator<APostProcessVolume> It(World); It; ++It)
	{
		if (IsValid(*It)) { FoundPPV = *It; break; }
	}
	if (!FoundPPV)
	{
		FoundPPV = World->SpawnActor<APostProcessVolume>(
			APostProcessVolume::StaticClass(),
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			SpawnParams);
	}
	if (FoundPPV)
	{
		ActivateAndProtectEnvActor(FoundPPV);
		FoundPPV->bEnabled = true;
		FoundPPV->bUnbound = true;
		FoundPPV->Priority = 100.0f;
		FoundPPV->BlendWeight = 1.0f;
		FoundPPV->Settings.bOverride_AutoExposureMethod = true;
		FoundPPV->Settings.AutoExposureMethod = EAutoExposureMethod::AEM_Histogram;
		FoundPPV->Settings.bOverride_AutoExposureMinBrightness = true;
		FoundPPV->Settings.AutoExposureMinBrightness = -2.0f;
		FoundPPV->Settings.bOverride_AutoExposureMaxBrightness = true;
		FoundPPV->Settings.AutoExposureMaxBrightness = 1.0f;
		FoundPPV->Settings.bOverride_AutoExposureBias = true;
		FoundPPV->Settings.AutoExposureBias = 1.5f;
	}
}

void AGWM_LevelArenaBuilder::BuildGlobalEnvironment()
{
	if (bSpawnDirectionalLighting) EnsureArenaLighting();

	// 1. 全局包围体基座轮廓线 (240m x 240m 范围外围轻量标线，降至 Z = -120，Location.Z = -145, Scale.Z = 0.5)
	const FLinearColor BoundaryColor(0.22f, 0.27f, 0.35f, 1.0f);
	SpawnStaticBlock(FVector(0.0f, 0.0f, -145.0f), FVector(240.0f, 240.0f, 0.5f), BoundaryColor, FName(TEXT("GlobalBoundsPlate")), FName(TEXT("Geometry")));

	// 2. 连接中央大厅与各展区的平整步道 (顶面 Z = -2.0f，Location.Z = -52.0f, Scale.Z = 1.0f，彻底消除穿插)
	const FLinearColor WalkwayColor(0.32f, 0.38f, 0.46f, 1.0f);
	SpawnStaticBlock(FVector(2500.0f, 0.0f, -52.0f), FVector(10.0f, 6.0f, 1.0f), WalkwayColor, FName(TEXT("Walkway_N")), FName(TEXT("Geometry")));
	SpawnStaticBlock(FVector(-2500.0f, 0.0f, -52.0f), FVector(10.0f, 6.0f, 1.0f), WalkwayColor, FName(TEXT("Walkway_S")), FName(TEXT("Geometry")));
	SpawnStaticBlock(FVector(0.0f, 2250.0f, -52.0f), FVector(6.0f, 5.0f, 1.0f), WalkwayColor, FName(TEXT("Walkway_E")), FName(TEXT("Geometry")));
	SpawnStaticBlock(FVector(0.0f, -2500.0f, -52.0f), FVector(6.0f, 10.0f, 1.0f), WalkwayColor, FName(TEXT("Walkway_W")), FName(TEXT("Geometry")));
	SpawnStaticBlock(FVector(2800.0f, 2800.0f, -52.0f), FVector(16.0f, 6.0f, 1.0f), WalkwayColor, FName(TEXT("Walkway_NE")), FName(TEXT("Geometry")), FRotator(0.0f, 45.0f, 0.0f));
	SpawnStaticBlock(FVector(-2800.0f, 2800.0f, -52.0f), FVector(16.0f, 6.0f, 1.0f), WalkwayColor, FName(TEXT("Walkway_NW")), FName(TEXT("Geometry")), FRotator(0.0f, -45.0f, 0.0f));
	SpawnStaticBlock(FVector(2800.0f, -2800.0f, -52.0f), FVector(16.0f, 6.0f, 1.0f), WalkwayColor, FName(TEXT("Walkway_SE")), FName(TEXT("Geometry")), FRotator(0.0f, -45.0f, 0.0f));
}

void AGWM_LevelArenaBuilder::BuildZone0_CommandHub()
{
	const FName Subfolder(TEXT("0_CommandHub"));

	// 1. 40m x 40m 浅蓝灰网格地面
	const FLinearColor HubFloorColor(0.30f, 0.36f, 0.44f, 1.0f);
	SpawnStaticBlock(FVector(0.0f, 0.0f, -50.0f), FVector(40.0f, 40.0f, 1.0f), HubFloorColor, FName(TEXT("HubFloor")), Subfolder);

	// 2. 四大主方位发光地标看板（FinishSpawning 前一次性注入标签，确保 COND_InitialOnly 完整复制）
	auto SpawnCardinalSign = [this, &Subfolder](const FVector& Loc, const FString& Text)
	{
		SpawnLabeledBlock(
			Loc,
			FVector(1.8f, 1.8f, 0.1f),
			FLinearColor(0.15f, 0.2f, 0.28f, 1.0f),
			Text,
			FVector(0.0f, 0.0f, 12.0f),
			FRotator(90.0f, 0.0f, 0.0f),
			32.0f,
			FColor(255, 230, 100, 255),
			NAME_None,
			Subfolder);
	};

	SpawnCardinalSign(FVector(1800.0f, 0.0f, 0.0f), TEXT("N (+X, V=0)"));
	SpawnCardinalSign(FVector(0.0f, 1800.0f, 0.0f), TEXT("E (+Y, U=1)"));
	SpawnCardinalSign(FVector(-1800.0f, 0.0f, 0.0f), TEXT("S (-X, V=1)"));
	SpawnCardinalSign(FVector(0.0f, -1800.0f, 0.0f), TEXT("W (-Y, U=0)"));

	// 3. APlayerStart 出生点 (面向正北 +X)
	UWorld* World = GetWorld();
	if (World)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		APlayerStart* Start = World->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), FVector(0.0f, 0.0f, 120.0f), FRotator::ZeroRotator, SpawnParams);
		if (Start) RegisterSpawnedActor(Start, Subfolder);
	}

#if WITH_EDITOR
	// 4. AGWM_MapBakeBounds 仅在编辑器非游戏世界构建时生成（用于离线烘焙，避免游戏运行时创建冗余烘焙包围盒）
	if (World && !World->IsGameWorld())
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AGWM_MapBakeBounds* BakeBounds = World->SpawnActor<AGWM_MapBakeBounds>(AGWM_MapBakeBounds::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		if (BakeBounds)
		{
			if (BakeBounds->BoundsBox)
			{
				BakeBounds->BoundsBox->SetBoxExtent(FVector(12000.0f, 12000.0f, 5000.0f));
			}
			BakeBounds->TileGridX = 2;
			BakeBounds->TileGridY = 2;
			RegisterSpawnedActor(BakeBounds, Subfolder);
		}
	}
#endif

	// 5. 中央主控台
	SpawnPedestal(
		FVector(350.0f, 0.0f, 0.0f),
		LOCTEXT("Zone0CentralConsoleTitle", "中央主控台 (Central Console)"),
		LOCTEXT("Zone0CentralConsoleDesc", "[按 F 键打开控制中心 / Tab]"),
		0.0f,
		Subfolder,
		EGWM_PedestalActionType::OpenControlCenter);

	// 6. 7 座快捷传送门柱 (呈半圆弧排列在 Radius = 1200cm，落点统一设在各展区指示牌正前方约 420cm 处，直面看板与展品)
	SpawnTeleportPillar(FVector(1200.0f, 0.0f, 0.0f), FVector(3120.0f, -310.0f, 120.0f), 0.0f, LOCTEXT("PillarZone1", "展区 1: 高程与 POI"), Subfolder);
	SpawnTeleportPillar(FVector(848.5f, 848.5f, 0.0f), FVector(5150.0f, 5150.0f, 120.0f), 45.0f, LOCTEXT("PillarZone2", "展区 2: 空间哈希聚类"), Subfolder);
	SpawnTeleportPillar(FVector(0.0f, 1200.0f, 0.0f), FVector(0.0f, 3880.0f, 120.0f), 90.0f, LOCTEXT("PillarZone3", "展区 3: 战争迷雾"), Subfolder);
	SpawnTeleportPillar(FVector(-848.5f, 848.5f, 0.0f), FVector(-5300.0f, 5300.0f, 120.0f), 135.0f, LOCTEXT("PillarZone4", "展区 4: KCD2 任务"), Subfolder);
	SpawnTeleportPillar(FVector(-1200.0f, 0.0f, 0.0f), FVector(-3680.0f, 0.0f, 120.0f), 180.0f, LOCTEXT("PillarZone5", "展区 5: 3D 边缘追踪"), Subfolder);
	SpawnTeleportPillar(FVector(848.5f, -848.5f, 0.0f), FVector(4400.0f, -4400.0f, 120.0f), 315.0f, LOCTEXT("PillarZone6", "展区 6: 快速传送"), Subfolder);
	SpawnTeleportPillar(FVector(0.0f, -1200.0f, 0.0f), FVector(0.0f, -2880.0f, 120.0f), 270.0f, LOCTEXT("PillarZone7", "展区 7: 联机与存档"), Subfolder);

	// 7. 3D 说明看板 (置于出生点左前方视野内，朝向原点 (0,0,0))
	const FVector Zone0SignLoc(580.0f, -450.0f, 0.0f);
	const FRotator Zone0SignRot(0.0f, (FVector::ZeroVector - Zone0SignLoc).Rotation().Yaw, 0.0f);
	SpawnSignboard(
		Zone0SignLoc,
		Zone0SignRot,
		LOCTEXT("Zone0SignTitle", "【展区 0：中央枢纽与方位校准台 / Zone 0: Central Hub】"),
		LOCTEXT("Zone0SignSub", "坐标标定 | 罗盘视锥对齐 | 控制台快捷入口"),
		LOCTEXT("Zone0SignSteps", "1. 转动鼠标观察顶部【水平罗盘条】与右上角【小地图视锥】是否与地面 N/E/S/W 对齐。\n2. 按 [Tab 键] 呼出控制中心，切换 Camera-Up 与 North-Up 模式。\n3. 按 [M 键] 开关全屏大地图；踩上传送柱可直达各展区。"),
		LOCTEXT("Zone0SignResults", "• 面向 +X 时罗盘指 N，玩家视锥精准跟随视角。\n• 切换视角朝上模式时底图平滑旋转，无任何跳变卡顿。"),
		FLinearColor(0.2f, 0.8f, 1.0f, 1.0f),
		Subfolder);
}

void AGWM_LevelArenaBuilder::BuildZone1_POIElevation()
{
	const FName Subfolder(TEXT("1_ElevationPOIs"));

	// 地板 (60m x 50m，森绿色调)
	const FLinearColor Zone1FloorColor(0.16f, 0.28f, 0.20f, 1.0f);
	SpawnStaticBlock(FVector(6000.0f, 0.0f, -50.0f), FVector(60.0f, 50.0f, 1.0f), Zone1FloorColor, FName(TEXT("Zone1Floor")), Subfolder);

	// 1. 基准平地 POI
	SpawnPOIActor(
		FVector(4000.0f, -1200.0f, 0.0f),
		GWM_Tags::Map::POI::Town,
		LOCTEXT("Zone1FlatTown", "平地城镇 (Flat Town, 0m)"),
		FGameplayTag(),
		0,
		false,
		true,
		500.0f,
		FLinearColor(0.2f, 0.7f, 1.0f, 1.0f),
		Subfolder);

	// 2. 高程临界点测试台 (柱高 +220cm <= 250cm 阈值，验证不误触发箭头)
	SpawnStaticBlock(FVector(4000.0f, 0.0f, 110.0f), FVector(1.5f, 1.5f, 2.2f), FLinearColor(0.4f, 0.45f, 0.35f, 1.0f), NAME_None, Subfolder, FRotator::ZeroRotator, true);
	SpawnPOIActor(
		FVector(4000.0f, 0.0f, 220.0f),
		GWM_Tags::Map::POI::Shop,
		LOCTEXT("Zone1ThresholdShop", "临界商铺 (+2.2m <= 2.5m [无箭头])"),
		FGameplayTag(),
		0,
		false,
		true,
		500.0f,
		FLinearColor(0.3f, 0.9f, 0.4f, 1.0f),
		Subfolder);

	// 3. 高空瞭望塔 POI (高台 +600cm > 250cm 阈值，验证 ▲ 箭头与走上后翻转)
	SpawnStaticBlock(FVector(4000.0f, 1200.0f, 300.0f), FVector(5.0f, 5.0f, 6.0f), FLinearColor(0.3f, 0.35f, 0.4f, 1.0f), NAME_None, Subfolder);
	SpawnStaticBlock(FVector(4000.0f, 263.0f, 290.0f), FVector(15.0f, 3.0f, 0.2f), FLinearColor(0.25f, 0.3f, 0.35f, 1.0f), FName(TEXT("HighTowerRamp")), Subfolder, FRotator(23.6f, 90.0f, 0.0f));
	SpawnPOIActor(
		FVector(4000.0f, 1200.0f, 600.0f),
		GWM_Tags::Map::POI::Chest,
		LOCTEXT("Zone1HighTowerChest", "高塔宝箱 (+6m > 2.5m [▲])"),
		FGameplayTag(),
		0,
		false,
		true,
		500.0f,
		FLinearColor(1.0f, 0.7f, 0.1f, 1.0f),
		Subfolder);

	// 4. 地下下沉可视深坑 POI (陷坑 -400cm < -250cm 阈值，验证 ▼ 箭头)
	SpawnStaticBlock(FVector(5200.0f, 2650.0f, -50.0f), FVector(10.0f, 3.0f, 1.0f), Zone1FloorColor, FName(TEXT("PitApron")), Subfolder);
	SpawnStaticBlock(FVector(5200.0f, 2800.0f, -410.0f), FVector(6.0f, 6.0f, 0.2f), FLinearColor(0.12f, 0.08f, 0.08f, 1.0f), FName(TEXT("PitBottom")), Subfolder);
	SpawnStaticBlock(FVector(5200.0f, 3100.0f, -200.0f), FVector(6.0f, 0.2f, 4.0f), FLinearColor(0.2f, 0.2f, 0.2f, 1.0f), NAME_None, Subfolder);
	SpawnStaticBlock(FVector(5200.0f, 2500.0f, -200.0f), FVector(6.0f, 0.2f, 4.0f), FLinearColor(0.2f, 0.2f, 0.2f, 1.0f), NAME_None, Subfolder);
	SpawnStaticBlock(FVector(5500.0f, 2800.0f, -200.0f), FVector(0.2f, 6.0f, 4.0f), FLinearColor(0.2f, 0.2f, 0.2f, 1.0f), NAME_None, Subfolder);
	SpawnStaticBlock(FVector(4900.0f, 2800.0f, -200.0f), FVector(0.2f, 6.0f, 4.0f), FLinearColor(0.2f, 0.2f, 0.2f, 1.0f), NAME_None, Subfolder);

	const FLinearColor LowWallColor(0.35f, 0.38f, 0.35f, 1.0f);
	SpawnStaticBlock(FVector(5200.0f, 3100.0f, 40.0f), FVector(6.4f, 0.3f, 0.8f), LowWallColor, NAME_None, Subfolder);
	SpawnStaticBlock(FVector(5500.0f, 2800.0f, 40.0f), FVector(0.3f, 6.0f, 0.8f), LowWallColor, NAME_None, Subfolder);
	SpawnStaticBlock(FVector(4900.0f, 2800.0f, 40.0f), FVector(0.3f, 6.0f, 0.8f), LowWallColor, NAME_None, Subfolder);
	SpawnStaticBlock(FVector(4980.0f, 2500.0f, 40.0f), FVector(1.6f, 0.3f, 0.8f), LowWallColor, NAME_None, Subfolder);
	SpawnStaticBlock(FVector(5420.0f, 2500.0f, 40.0f), FVector(1.6f, 0.3f, 0.8f), LowWallColor, NAME_None, Subfolder);

	SpawnPOIActor(
		FVector(5200.0f, 2800.0f, -400.0f),
		GWM_Tags::Map::POI::Dungeon,
		LOCTEXT("Zone1PitDungeon", "地牢深坑 (-4m < -2.5m [▼])"),
		FGameplayTag(),
		0,
		false,
		true,
		500.0f,
		FLinearColor(0.9f, 0.2f, 0.2f, 1.0f),
		Subfolder);

	// 5. 动态往返巡逻商人 (400 cm/s 匀速在 Y: -1500 ~ +1500 往返)
	if (UWorld* World = GetWorld())
	{
		const FTransform MerchantTransform(FRotator::ZeroRotator, FVector(6000.0f, -1500.0f, 0.0f));
		AGWM_LevelPatrolMerchant* Merchant = World->SpawnActorDeferred<AGWM_LevelPatrolMerchant>(
			AGWM_LevelPatrolMerchant::StaticClass(),
			MerchantTransform,
			nullptr,
			nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Merchant)
		{
			Merchant->SetWaypoints({ FVector(6000.0f, -1500.0f, 0.0f), FVector(6000.0f, 1500.0f, 0.0f) });
			Merchant->MoveSpeed = 400.0f;
			Merchant->FinishSpawning(MerchantTransform);
			RegisterSpawnedActor(Merchant, Subfolder);
		}
	}

	// 6. 语义缩放测试对 (FinishSpawning 前传入缩放范围，确保 COND_InitialOnly 同步到客户端)
	SpawnPOIActor(
		FVector(7500.0f, -800.0f, 0.0f),
		GWM_Tags::Map::POI::Town,
		LOCTEXT("Zone1MacroPOI", "宏观地标 (Macro <= 1.8x)"),
		FGameplayTag(),
		0,
		false,
		true,
		500.0f,
		FLinearColor(0.4f, 0.8f, 1.0f, 1.0f),
		Subfolder,
		FVector(1.0f, 1.0f, 1.0f),
		false,
		FGuid(),
		0.0f,
		1.8f);

	SpawnPOIActor(
		FVector(7500.0f, 800.0f, 0.0f),
		GWM_Tags::Map::POI::Shop,
		LOCTEXT("Zone1MicroPOI", "微观商铺 (Micro >= 2.5x)"),
		FGameplayTag(),
		0,
		false,
		true,
		500.0f,
		FLinearColor(0.2f, 1.0f, 0.6f, 1.0f),
		Subfolder,
		FVector(1.0f, 1.0f, 1.0f),
		false,
		FGuid(),
		2.5f,
		0.0f);

	// 7. 展区看板
	const FVector Zone1SignLoc(3550.0f, -350.0f, 50.0f);
	const FRotator Zone1SignRot(0.0f, (FVector::ZeroVector - Zone1SignLoc).Rotation().Yaw, 0.0f);
	SpawnSignboard(
		Zone1SignLoc,
		Zone1SignRot,
		LOCTEXT("Zone1SignTitle", "【展区 1：高程差箭头(▲/▼)、动态巡逻与语义缩放 / Zone 1: POI Elevation】"),
		LOCTEXT("Zone1SignSub", "250cm 临界阈值 | 400cm/s 巡逻商人 | 宏观/微观缩放过滤"),
		LOCTEXT("Zone1SignSteps", "1. 在地面观察小地图与罗盘：+6m 高塔显示 ▲，-4m 深坑显示 ▼，+2.2m 商铺无箭头。\n2. 沿右侧缓坡走上 +6m 高塔后，高塔箭头消失，地面所有 POI 翻转显示 ▼。\n3. 打开大地图缩放：低于 1.8x 显示宏观地标，高于 2.5x 显示微观商铺。"),
		LOCTEXT("Zone1SignResults", "• 高程差仅在 |DeltaZ| > 250cm 时触发箭头，精准无抖动。\n• 巡逻商人在小地图/大地图上丝滑同步位移。"),
		FLinearColor(0.2f, 0.9f, 0.3f, 1.0f),
		Subfolder);
}

void AGWM_LevelArenaBuilder::BuildZone2_ClusteringStress()
{
	const FName Subfolder(TEXT("2_Clustering"));

	// 地板 (70m x 70m，橙金色调)
	const FLinearColor Zone2FloorColor(0.32f, 0.24f, 0.14f, 1.0f);
	SpawnStaticBlock(FVector(6500.0f, 6500.0f, -50.0f), FVector(70.0f, 70.0f, 1.0f), Zone2FloorColor, FName(TEXT("Zone2Floor")), Subfolder);

	const float StepsX[4] = { 6125.0f, 6375.0f, 6625.0f, 6875.0f };
	const float StepsY[4] = { 6125.0f, 6375.0f, 6625.0f, 6875.0f };

	for (int32 i = 0; i < 4; ++i)
	{
		for (int32 j = 0; j < 4; ++j)
		{
			const FVector Loc(StepsX[i], StepsY[j], 0.0f);
			if (i == 2 && j == 2)
			{
				SpawnPOIActor(
					Loc,
					GWM_Tags::Map::POI::Dungeon,
					LOCTEXT("Zone2BossDungeon", "首领地牢 (Priority 100)"),
					FGameplayTag(),
					100,
					true,
					true,
					500.0f,
					FLinearColor(1.0f, 0.15f, 0.15f, 1.0f),
					Subfolder,
					FVector(1.4f, 1.4f, 1.4f));
			}
			else
			{
				SpawnPOIActor(
					Loc,
					GWM_Tags::Map::POI::Chest,
					LOCTEXT("Zone2NormalChest", "普通物资箱 (Chest)"),
					FGameplayTag(),
					1,
					false,
					true,
					500.0f,
					FLinearColor(1.0f, 0.6f, 0.1f, 1.0f),
					Subfolder,
					FVector(0.8f, 0.8f, 0.8f));
			}
		}
	}

	// 聚类豁免信标移至 4x4 矩阵外侧 (5550, 6500, 0)，避免与首领地牢图标重叠遮挡
	SpawnPOIActor(
		FVector(5550.0f, 6500.0f, 0.0f),
		GWM_Tags::Map::POI::QuestTracking,
		LOCTEXT("Zone2NeverClusterBeacon", "聚类豁免信标 (Never Cluster)"),
		FGameplayTag(),
		50,
		false,
		true,
		500.0f,
		FLinearColor(1.0f, 0.9f, 0.1f, 1.0f),
		Subfolder,
		FVector(1.2f, 1.2f, 2.5f),
		true);

	const FVector Zone2SignLoc(5450.0f, 5450.0f, 50.0f);
	const FRotator Zone2SignRot(0.0f, (FVector::ZeroVector - Zone2SignLoc).Rotation().Yaw, 0.0f);
	SpawnSignboard(
		Zone2SignLoc,
		Zone2SignRot,
		LOCTEXT("Zone2SignTitle", "【展区 2：空间哈希聚类、优先级选举与豁免压力区 / Zone 2: Clustering】"),
		LOCTEXT("Zone2SignSub", "16 点密集聚类 (x16) | Priority 100 代表选举 | bNeverCluster 独立渲染"),
		LOCTEXT("Zone2SignSteps", "1. 按 [M] 打开大地图拉远至 1.0x~1.4x，观察密集矩阵合并为【首领地牢 (Priority 100) [x16]】聚合圈。\n2. 观察聚合圈代表属性直接选用 Priority 100 的首领地牢，且任务信标在旁独立渲染。\n3. 左键单击聚合圈或滚轮放大 (>=1.5x)，聚类解散，首领地牢与 15 座物资箱全部清晰展开。"),
		LOCTEXT("Zone2SignResults", "• 聚类中心代表严格由最大 DisplayPriority 选举产生。\n• 放大时自动解除聚类，无任何图标遮挡或丢失。"),
		FLinearColor(1.0f, 0.65f, 0.1f, 1.0f),
		Subfolder);
}

void AGWM_LevelArenaBuilder::BuildZone3_FogOfWar()
{
	const FName Subfolder(TEXT("3_FogOfWar"));

	const FLinearColor Zone3FloorColor(0.22f, 0.16f, 0.32f, 1.0f);
	SpawnStaticBlock(FVector(0.0f, 6500.0f, -50.0f), FVector(50.0f, 70.0f, 1.0f), Zone3FloorColor, FName(TEXT("Zone3Floor")), Subfolder);

	SpawnUnlockVolume(
		FVector(0.0f, 5000.0f, 100.0f),
		FVector(400.0f, 400.0f, 200.0f),
		GWM_Tags::Map::Region::SnowMountain.GetTag(),
		true,
		false,
		FLinearColor(0.2f, 0.7f, 1.0f, 1.0f),
		Subfolder);

	SpawnUnlockVolume(
		FVector(-1200.0f, 5000.0f, 100.0f),
		FVector(400.0f, 400.0f, 200.0f),
		GWM_Tags::Map::Region::Ruins.GetTag(),
		true,
		false,
		FLinearColor(0.8f, 0.3f, 0.9f, 1.0f),
		Subfolder);

	if (UWorld* World = GetWorld())
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AGWM_LevelZone3DummyPawn* DummyPawn = World->SpawnActor<AGWM_LevelZone3DummyPawn>(
			AGWM_LevelZone3DummyPawn::StaticClass(),
			FVector(0.0f, 5000.0f, 90.0f),
			FRotator::ZeroRotator,
			SpawnParams);
		if (DummyPawn)
		{
			DummyPawn->Tags.AddUnique(FName(TEXT("GWM_Color:0.950,0.450,0.150,1.000")));
			DummyPawn->Tags.AddUnique(FName(TEXT("DummyPawn_NonPlayer")));
			RegisterSpawnedActor(DummyPawn, Subfolder);
		}
	}

	SpawnPOIActor(
		FVector(1500.0f, 7500.0f, 0.0f),
		GWM_Tags::Map::POI::Chest,
		LOCTEXT("Zone3HiddenChest", "迷雾隐藏宝箱 (Hidden In Fog)"),
		GWM_Tags::Map::Region::SnowMountain.GetTag(),
		0,
		true,
		false,
		500.0f,
		FLinearColor(0.9f, 0.4f, 0.1f, 1.0f),
		Subfolder,
		FVector(1.0f, 1.0f, 1.0f),
		false,
		FGuid(0xC8E50001, 0, 0, 1));

	SpawnPOIActor(
		FVector(2000.0f, 7500.0f, 0.0f),
		GWM_Tags::Map::POI::Town,
		LOCTEXT("Zone3RevealedTown", "迷雾常显主城 (Revealed In Fog)"),
		GWM_Tags::Map::Region::SnowMountain.GetTag(),
		0,
		true,
		true,
		500.0f,
		FLinearColor(0.2f, 0.8f, 1.0f, 1.0f),
		Subfolder);

	const FVector Zone3SignLoc(0.0f, 4300.0f, 50.0f);
	const FRotator Zone3SignRot(0.0f, (FVector::ZeroVector - Zone3SignLoc).Rotation().Yaw, 0.0f);
	SpawnSignboard(
		Zone3SignLoc,
		Zone3SignRot,
		LOCTEXT("Zone3SignTitle", "【展区 3：战争迷雾、非玩家过滤与解锁消散动画 / Zone 3: Fog of War】"),
		LOCTEXT("Zone3SignSub", "AGWM_RegionUnlockVolume | bOnlyPlayerCanUnlock | 隐藏/常显 POI 过滤"),
		LOCTEXT("Zone3SignSteps", "1. 踏入光圈前按 [M] 查看大地图东北区：暗黑迷雾遮罩覆盖，仅显示常显主城，隐藏宝箱不可见。\n2. 观察前方蓝色光圈内的橙色 AI 假人，验证它站在触发区绝不触发误解锁。\n3. 玩家踏入蓝色/紫色光圈瞬间，对应区域迷雾平滑消散，隐藏宝箱浮现且允许传送。"),
		LOCTEXT("Zone3SignResults", "• 非玩家 Actor 严格被过滤，绝不触发跨端误解锁。\n• 迷雾消散后隐藏 POI 立即加入图层与快捷传送路由。"),
		FLinearColor(0.8f, 0.3f, 1.0f, 1.0f),
		Subfolder);
}

void AGWM_LevelArenaBuilder::BuildZone4_QuestAndConcave()
{
	const FName Subfolder(TEXT("4_Quests"));

	// 地板 (70m x 70m，琥珀金褐色调)
	const FLinearColor Zone4FloorColor(0.30f, 0.25f, 0.16f, 1.0f);
	SpawnStaticBlock(FVector(-6500.0f, 6500.0f, -50.0f), FVector(70.0f, 70.0f, 1.0f), Zone4FloorColor, FName(TEXT("Zone4Floor")), Subfolder);

	// 1. 凹多边形 6 顶点金光标柱 (FinishSpawning 前配置标签确保 COND_InitialOnly 完整复制)
	const FVector Vertices[6] = {
		FVector(-4000.0f, 4000.0f, 0.0f),
		FVector(-4000.0f, 7000.0f, 0.0f),
		FVector(-5500.0f, 7000.0f, 0.0f),
		FVector(-5500.0f, 5500.0f, 0.0f),
		FVector(-7000.0f, 5500.0f, 0.0f),
		FVector(-7000.0f, 4000.0f, 0.0f)
	};

	const FLinearColor GoldPillar(1.0f, 0.85f, 0.2f, 1.0f);
	for (int32 i = 0; i < 6; ++i)
	{
		SpawnLabeledBlock(
			Vertices[i] + FVector(0.0f, 0.0f, 150.0f),
			FVector(0.4f, 0.4f, 3.0f),
			GoldPillar,
			FString::Printf(TEXT("V%d"), i),
			FVector(0.0f, 0.0f, 175.0f),
			FRotator(0.0f, -90.0f, 0.0f),
			26.0f,
			FColor(255, 230, 100, 255),
			NAME_None,
			Subfolder,
			FRotator::ZeroRotator,
			true);
	}

	// 2. 5 通道动态 NPC 解析靶标
	const FGameplayTag DummyTags[5] = {
		GWM_Tags::Map::POI::Town,
		GWM_Tags::Map::POI::Dungeon,
		GWM_Tags::Map::POI::Shop,
		GWM_Tags::Map::POI::Chest,
		GWM_Tags::Map::POI::Merchant
	};

	UWorld* World = GetWorld();
	UGWM_QuestTrackingSubsystem* QuestSub = World ? World->GetSubsystem<UGWM_QuestTrackingSubsystem>() : nullptr;

	if (World)
	{
		auto SpawnDummyChannel = [this, World, &Subfolder, QuestSub](const FVector& Loc, int32 ChannelIndex, const FGameplayTag& Tag, const FText& LabelText)
		{
			const FTransform SpawnTransform(FRotator::ZeroRotator, Loc);
			AGWM_LevelTargetDummy* Dummy = World->SpawnActorDeferred<AGWM_LevelTargetDummy>(
				AGWM_LevelTargetDummy::StaticClass(),
				SpawnTransform,
				nullptr,
				nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (!Dummy) return;

			Dummy->SetupDummy(
				Tag,
				(ChannelIndex == 4) ? Tag : FGameplayTag(),
				LabelText.ToString(),
				ChannelIndex == 1,
				ChannelIndex == 2,
				ChannelIndex == 3,
				ChannelIndex == 4,
				ChannelIndex == 5,
				FVector(1.0f, 1.0f, 2.0f));
			if (ChannelIndex == 5) Dummy->Tags.AddUnique(Tag.GetTagName());
			Dummy->bTargetActive = true;
			Dummy->FinishSpawning(SpawnTransform);

			if (QuestSub) QuestSub->RegisterTrackableActor(Tag, Dummy);
			RegisterSpawnedActor(Dummy, Subfolder);
		};

		SpawnDummyChannel(FVector(-6500.0f, 5200.0f, 0.0f), 1, DummyTags[0], LOCTEXT("Zone4DummyA", "靶标 A: 接口通道 1 (Town)"));
		SpawnDummyChannel(FVector(-6500.0f, 5700.0f, 0.0f), 2, DummyTags[1], LOCTEXT("Zone4DummyB", "靶标 B: TagAsset 通道 2 (Dungeon)"));
		SpawnDummyChannel(FVector(-6500.0f, 6200.0f, 0.0f), 3, DummyTags[2], LOCTEXT("Zone4DummyC", "靶标 C: 反射函数通道 3 (Shop)"));
		SpawnDummyChannel(FVector(-6500.0f, 6700.0f, 0.0f), 4, DummyTags[3], LOCTEXT("Zone4DummyD", "靶标 D: 反射属性通道 4 (Chest)"));
		SpawnDummyChannel(FVector(-6500.0f, 7200.0f, 0.0f), 5, DummyTags[4], LOCTEXT("Zone4DummyE", "靶标 E: ActorTag 通道 5 (Merchant)"));
	}

	// 2.1 向 UGWM_QuestTrackingSubsystem 注入 6 顶点凹多边形搜索区域与 5 通道动态 NPC 追踪任务
	AGWM_LevelGameMode::EnsureRuntimeQuestSources(World);

	// 3. 延迟刷怪测试终端
	SpawnPedestal(
		FVector(-5900.0f, 6400.0f, 0.0f),
		LOCTEXT("Zone4LateBossPedestalTitle", "延迟刷怪测试终端 (Late Boss Pedestal)"),
		LOCTEXT("Zone4LateBossPedestalDesc", "[按 F 键触发 5s 负缓存与 2s 延迟刷怪]"),
		180.0f,
		Subfolder,
		EGWM_PedestalActionType::TriggerLateBossSpawn);

	// 4. 展区看板
	const FVector Zone4SignLoc(-5600.0f, 5600.0f, 50.0f);
	const FRotator Zone4SignRot(0.0f, (FVector::ZeroVector - Zone4SignLoc).Rotation().Yaw, 0.0f);
	SpawnSignboard(
		Zone4SignLoc,
		Zone4SignRot,
		LOCTEXT("Zone4SignTitle", "【展区 4：KCD2 任务系统、凹多边形耳切法与 5 通道动态解析 / Zone 4: Quests】"),
		LOCTEXT("Zone4SignSub", "8 色调色盘 | 耳切法凹多边形三角剖分 | 5 种 NPC 解析通道 | 5s 负缓存"),
		LOCTEXT("Zone4SignSteps", "1. 打开大地图检查 6 根金柱标出的 L 型凹多边形半透明色块填充，无破面越界。\n2. 观察后方 5 座动态解析靶标均正常挂载任务图标；对靶标 A~E 按 [F] 模拟生死切换。\n3. 与延迟刷怪终端交互，验证先发任务 -> 2秒后刷出 NPC 自动无感绑定。"),
		LOCTEXT("Zone4SignResults", "• 耳切法严密支撑凹多边形绘制，防止三角扇破面越界。\n• 靶标或首领失活(死亡)时任务点与小地图图标立即消失。"),
		FLinearColor(1.0f, 0.8f, 0.2f, 1.0f),
		Subfolder);
}

void AGWM_LevelArenaBuilder::BuildZone5_TrackingAndFSM()
{
	const FName Subfolder(TEXT("5_Tracking3D"));

	// 地板 (70m x 50m，青蓝色调)
	const FLinearColor Zone5FloorColor(0.16f, 0.24f, 0.32f, 1.0f);
	SpawnStaticBlock(FVector(-6500.0f, 0.0f, -50.0f), FVector(70.0f, 50.0f, 1.0f), Zone5FloorColor, FName(TEXT("Zone5Floor")), Subfolder);

	// 1. 状态机五连交互台 (X = -4500, Y: -1600 ~ +1600, 间距 800cm)
	SpawnPedestal(FVector(-4500.0f, -1600.0f, 0.0f), LOCTEXT("Zone5FSM1Title", "FSM 1: 未解析目标 (Unresolved)"), LOCTEXT("Zone5FSM1Desc", "[按 F 追踪不存在 GUID]"), 180.0f, Subfolder, EGWM_PedestalActionType::FSM_Unresolved);
	SpawnPedestal(FVector(-4500.0f, -800.0f, 0.0f), LOCTEXT("Zone5FSM2Title", "FSM 2: 迷雾隐藏目标 (Hidden)"), LOCTEXT("Zone5FSM2Desc", "[按 F 追踪黑雾区隐藏点]"), 180.0f, Subfolder, EGWM_PedestalActionType::FSM_Hidden);
	SpawnPedestal(FVector(-4500.0f, 0.0f, 0.0f), LOCTEXT("Zone5FSM3Title", "FSM 3: 活跃信标 45m (Active)"), LOCTEXT("Zone5FSM3Desc", "[按 F 追踪前方冲天光柱]"), 180.0f, Subfolder, EGWM_PedestalActionType::FSM_Active45m);
	SpawnPedestal(FVector(-4500.0f, 800.0f, 0.0f), LOCTEXT("Zone5FSM4Title", "FSM 4: 1.5km 超远空天母舰 (1.5 km)"), LOCTEXT("Zone5FSM4Desc", "[按 F 验证 km 格式化换算]"), 180.0f, Subfolder, EGWM_PedestalActionType::FSM_Far1500m);
	SpawnPedestal(FVector(-4500.0f, 1600.0f, 0.0f), LOCTEXT("Zone5FSM5Title", "FSM 5: 完成当前目标 (Completed)"), LOCTEXT("Zone5FSM5Desc", "[按 F 完成并清除追踪]"), 180.0f, Subfolder, EGWM_PedestalActionType::FSM_Complete);

	// 2. 到达判定冲天光柱与 500cm 绿色圆环靶心 (位于 -9000, 0, 0)
	SpawnStaticBlock(FVector(-9000.0f, 0.0f, 2.0f), FVector(10.0f, 10.0f, 0.04f), FLinearColor(0.1f, 1.0f, 0.3f, 0.8f), FName(TEXT("ArrivalRing")), Subfolder, FRotator::ZeroRotator, true);
	SpawnStaticBlock(FVector(-9000.0f, 0.0f, 1500.0f), FVector(0.5f, 0.5f, 30.0f), FLinearColor(0.2f, 0.8f, 1.0f, 1.0f), FName(TEXT("SkyBeam")), Subfolder, FRotator::ZeroRotator, true);

	SpawnPOIActor(
		FVector(-9000.0f, 0.0f, 0.0f),
		GWM_Tags::Map::POI::QuestTracking,
		LOCTEXT("Zone5ActiveBeacon", "活跃信标目标 (Active Beacon 45m)"),
		FGameplayTag(),
		100,
		false,
		true,
		500.0f,
		FLinearColor(0.2f, 1.0f, 0.5f, 1.0f),
		Subfolder,
		FVector(1.0f, 1.0f, 1.0f),
		false,
		FGuid(0xBEAC0045, 0, 0, 1));

	// 3. 展区看板
	const FVector Zone5SignLoc(-4100.0f, 0.0f, 50.0f);
	const FRotator Zone5SignRot(0.0f, (FVector::ZeroVector - Zone5SignLoc).Rotation().Yaw, 0.0f);
	SpawnSignboard(
		Zone5SignLoc,
		Zone5SignRot,
		LOCTEXT("Zone5SignTitle", "【展区 5：3D 屏幕边缘 Ray-Box 导航与 6 态状态机 / Zone 5: Tracking & FSM】"),
		LOCTEXT("Zone5SignSub", "屏幕四边安全边距裁剪 | 180° 相机反向防乱跳 | 500cm 光环到达判定"),
		LOCTEXT("Zone5SignSteps", "1. 对 1~5 号交互台按 [F]，观察左上角 FSM 状态变迁 (Invalid/Unresolved/Hidden/Active/Reached/Completed)。\n2. 锁定 45m 信标后 360° 转动鼠标(尤其是完全背对信标)，观察屏幕边缘箭头平滑吸附。\n3. 跑进信标脚下半径 5m 绿色光环内，状态由 Active 变为 Reached。"),
		LOCTEXT("Zone5SignResults", "• 背对目标时射线平滑投射至屏幕边缘，绝不出现屏幕中央闪烁与左右反向。\n• 超过 1000m 时距离文本自动格式化为 km (如 1.5 km)。"),
		FLinearColor(0.2f, 0.8f, 1.0f, 1.0f),
		Subfolder);
}

void AGWM_LevelArenaBuilder::BuildZone6_FastTravelAndWP()
{
	const FName Subfolder(TEXT("6_FastTravel"));

	// 地板 (60m x 42m，钢青色调；南侧 Y < -7200 留出虚空区域供延时流式高台测试 MOVE_None 悬停冻结)
	const FLinearColor Zone6FloorColor(0.18f, 0.22f, 0.28f, 1.0f);
	SpawnStaticBlock(FVector(6000.0f, -5100.0f, -50.0f), FVector(60.0f, 42.0f, 1.0f), Zone6FloorColor, FName(TEXT("Zone6Floor")), Subfolder);

	// 1. 标准传送圣殿
	SpawnPOIActor(
		FVector(5000.0f, -5000.0f, 0.0f),
		GWM_Tags::Map::POI::Town,
		LOCTEXT("Zone6StandardFT", "标准传送圣殿 (FT Standard)"),
		FGameplayTag(),
		0,
		true,
		true,
		500.0f,
		FLinearColor(0.2f, 0.7f, 1.0f, 1.0f),
		Subfolder);

	// 2. 矮屋顶防穿透传送点
	SpawnPOIActor(
		FVector(6500.0f, -5000.0f, 0.0f),
		GWM_Tags::Map::POI::Shop,
		LOCTEXT("Zone6UnderRoofFT", "矮屋顶传送点 (Under Roof)"),
		FGameplayTag(),
		0,
		true,
		true,
		500.0f,
		FLinearColor(0.4f, 0.9f, 0.5f, 1.0f),
		Subfolder);

	// 屋顶与 4 根支柱
	SpawnStaticBlock(FVector(6500.0f, -5000.0f, 400.0f), FVector(10.0f, 10.0f, 0.4f), FLinearColor(0.25f, 0.25f, 0.3f, 1.0f), FName(TEXT("LowRoofMesh")), Subfolder);
	SpawnStaticBlock(FVector(6100.0f, -5400.0f, 200.0f), FVector(0.3f, 0.3f, 4.0f), FLinearColor(0.2f, 0.2f, 0.25f, 1.0f), NAME_None, Subfolder, FRotator::ZeroRotator, true);
	SpawnStaticBlock(FVector(6900.0f, -5400.0f, 200.0f), FVector(0.3f, 0.3f, 4.0f), FLinearColor(0.2f, 0.2f, 0.25f, 1.0f), NAME_None, Subfolder, FRotator::ZeroRotator, true);
	SpawnStaticBlock(FVector(6100.0f, -4600.0f, 200.0f), FVector(0.3f, 0.3f, 4.0f), FLinearColor(0.2f, 0.2f, 0.25f, 1.0f), NAME_None, Subfolder, FRotator::ZeroRotator, true);
	SpawnStaticBlock(FVector(6900.0f, -4600.0f, 200.0f), FVector(0.3f, 0.3f, 4.0f), FLinearColor(0.2f, 0.2f, 0.25f, 1.0f), NAME_None, Subfolder, FRotator::ZeroRotator, true);

	// 3. 离线烘焙 POI 切换终端与运行时对应圣殿 Actor
	SpawnPedestal(
		FVector(5600.0f, -5800.0f, 0.0f),
		LOCTEXT("Zone6BakedToggleTitle", "离线烘焙 POI 切换台 (Baked POI Toggle)"),
		LOCTEXT("Zone6BakedToggleDesc", "[按 F 键销毁/重建运行时圣殿 Actor]"),
		315.0f,
		Subfolder,
		EGWM_PedestalActionType::ToggleBakedPOIActor);

	SpawnPOIActor(
		FVector(8000.0f, -5500.0f, 0.0f),
		GWM_Tags::Map::POI::Town,
		LOCTEXT("Zone6AncientShrine", "远古圣殿 (Ancient Shrine)"),
		GWM_Tags::Map::Region::MainIsland,
		0,
		true,
		true,
		500.0f,
		FLinearColor(0.2f, 0.7f, 1.0f, 1.0f),
		Subfolder,
		FVector(1.0f, 1.0f, 1.0f),
		false,
		FGuid(0xBA5E0001, 0, 0, 1));

	// 3.5 延时流式地板手动切换控制台
	if (AGWM_LevelInteractPedestal* LatentPedestal = SpawnPedestal(
		FVector(6200.0f, -6400.0f, 0.0f),
		LOCTEXT("Zone6LatentFloorTitle", "延时流式地板控制台 (Latent Floor Toggle)"),
		LOCTEXT("Zone6LatentFloorDesc", "[按 F 手动切换远端高台地板加载/卸载]"),
		315.0f,
		Subfolder,
		EGWM_PedestalActionType::ToggleBakedPOIActor))
	{
		LatentPedestal->Tags.AddUnique(FName(TEXT("LatentFloorPedestal")));
	}

	// 4. 延时流式地板高台模拟 (+1400cm 地板, +1500cm 目标点)
	if (UWorld* World = GetWorld())
	{
		const FTransform FloorTransform(FRotator::ZeroRotator, FVector(8000.0f, -8000.0f, 1400.0f));
		AGWM_LevelLatentFloor* Floor = World->SpawnActorDeferred<AGWM_LevelLatentFloor>(
			AGWM_LevelLatentFloor::StaticClass(),
			FloorTransform,
			nullptr,
			nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Floor)
		{
			Floor->bFloorCollisionActive = false;
			Floor->FinishSpawning(FloorTransform);
			RegisterSpawnedActor(Floor, Subfolder);
		}
	}

	SpawnPOIActor(
		FVector(8000.0f, -8000.0f, 1500.0f),
		GWM_Tags::Map::POI::Dungeon,
		LOCTEXT("Zone6LatentFloorPOI", "延时流式高台目标 (Latent Floor +15m)"),
		FGameplayTag(),
		10,
		true,
		true,
		500.0f,
		FLinearColor(0.8f, 0.2f, 0.3f, 1.0f),
		Subfolder);

	// 5. 展区看板
	const FVector Zone6SignLoc(4700.0f, -4700.0f, 50.0f);
	const FRotator Zone6SignRot(0.0f, (FVector::ZeroVector - Zone6SignLoc).Rotation().Yaw, 0.0f);
	SpawnSignboard(
		Zone6SignLoc,
		Zone6SignRot,
		LOCTEXT("Zone6SignTitle", "【展区 6：快速传送、离线烘焙 POI 与 WP 延时地形保护 / Zone 6: Fast Travel】"),
		LOCTEXT("Zone6SignSub", "1.0s 防刷冷却 | 矮屋顶向下 Sweep 防穿 | MOVE_None 悬停与贴地恢复"),
		LOCTEXT("Zone6SignSteps", "1. 在大地图上双击传送至【矮屋顶传送点】，验证精准落在屋内地面而非屋顶上。\n2. 与烘焙切换台交互销毁 Actor (模拟 WP 卸载)，大地图上离线烘焙图标依然存在且可传。\n3. 双击传送至【延时高台 (+15m)】，角色触发 MOVE_None 空中悬停，地板加载后自动贴地恢复。"),
		LOCTEXT("Zone6SignResults", "• 胶囊体向下扫描防卡死，绝不落在障碍物顶端或 POI 自身网格上。\n• 远端地形未加载时悬停保护，严防坠入虚空。"),
		FLinearColor(0.4f, 0.7f, 1.0f, 1.0f),
		Subfolder);
}

void AGWM_LevelArenaBuilder::BuildZone7_MultiplayerAndSave()
{
	const FName Subfolder(TEXT("7_Multiplayer"));

	// 地板 (50m x 70m，深青炭灰调)
	const FLinearColor Zone7FloorColor(0.16f, 0.26f, 0.26f, 1.0f);
	SpawnStaticBlock(FVector(0.0f, -6500.0f, -50.0f), FVector(50.0f, 70.0f, 1.0f), Zone7FloorColor, FName(TEXT("Zone7Floor")), Subfolder);

	// 1. 模拟远端队友机器人
	if (UWorld* World = GetWorld())
	{
		const FTransform BotTransform(FRotator::ZeroRotator, FVector(0.0f, -6500.0f, 100.0f));
		AGWM_LevelRemoteBotPawn* BotPawn = World->SpawnActorDeferred<AGWM_LevelRemoteBotPawn>(
			AGWM_LevelRemoteBotPawn::StaticClass(),
			BotTransform,
			nullptr,
			nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (BotPawn)
		{
			BotPawn->CenterLocation = FVector(0.0f, -6500.0f, 100.0f);
			BotPawn->FinishSpawning(BotTransform);
			RegisterSpawnedActor(BotPawn, Subfolder);
		}
	}

	// 2. 自定义标记 2D 水平距离测试高柱 (柱高 8m，验证 Dist2D 水平到达判定)
	SpawnStaticBlock(FVector(-1500.0f, -8000.0f, 400.0f), FVector(3.0f, 3.0f, 8.0f), FLinearColor(0.3f, 0.4f, 0.45f, 1.0f), NAME_None, Subfolder);
	SpawnPOIActor(
		FVector(-1500.0f, -8000.0f, 800.0f),
		GWM_Tags::Map::POI::Chest,
		LOCTEXT("Zone7High2DPoint", "8m 高台 2D 距离测试点"),
		FGameplayTag(),
		0,
		false,
		true,
		500.0f,
		FLinearColor(0.2f, 0.8f, 0.9f, 1.0f),
		Subfolder);

	// 3. 3 座存档/读档控制台
	SpawnPedestal(FVector(-450.0f, -3900.0f, 0.0f), LOCTEXT("Zone7SaveTitle", "存档台 A: 保存迷雾+假人位置 (Save Slot)"), LOCTEXT("Zone7SaveDesc", "[按 F 在假人脚下立金色信标并保存进度]"), 270.0f, Subfolder, EGWM_PedestalActionType::SaveSlot);
	SpawnPedestal(FVector(0.0f, -3900.0f, 0.0f), LOCTEXT("Zone7DirtyTitle", "存档台 B: 污染迷雾+瞬移假人 (Dirty State)"), LOCTEXT("Zone7DirtyDesc", "[按 F 污染解锁雪山并将假人瞬移变红]"), 270.0f, Subfolder, EGWM_PedestalActionType::DirtyState);
	SpawnPedestal(FVector(450.0f, -3900.0f, 0.0f), LOCTEXT("Zone7LoadTitle", "存档台 C: 读档拉回假人+还原迷雾 (Load Slot)"), LOCTEXT("Zone7LoadDesc", "[按 F 假人瞬移回金色信标且静默还原迷雾]"), 270.0f, Subfolder, EGWM_PedestalActionType::LoadSlot);

	// 4. 展区看板
	const FVector Zone7SignLoc(0.0f, -3300.0f, 50.0f);
	const FRotator Zone7SignRot(0.0f, (FVector::ZeroVector - Zone7SignLoc).Rotation().Yaw, 0.0f);
	SpawnSignboard(
		Zone7SignLoc,
		Zone7SignRot,
		LOCTEXT("Zone7SignTitle", "【展区 7：联机队友插值、自定义标记归属与存档同步 / Zone 7: Multiplayer & Save】"),
		LOCTEXT("Zone7SignSub", "60FPS 队友平滑位移 | 右键他人标记半透明弱化/恢复 | 存档信标瞬移还原"),
		LOCTEXT("Zone7SignSteps", "1. 观察前方 8 字形巡航队友假人，在双端小地图与大地图上 60FPS 丝滑同步位移。\n2. 大地图右键他人标记切换低透明度弱化/恢复显示；右键自己标记执行服务端删除。\n3. 依次对 A(立金色存档信标) -> B(假人瞬移变红+污染雪山迷雾) -> C(假人瞬移回金色信标+静默还原迷雾) 按 [F]！"),
		LOCTEXT("Zone7SignResults", "• 他人标记支持本地半透明弱化与二次右键恢复，绝不越权删除。\n• 读档瞬间假人精准复位至金色存档信标，且迷雾通过 Epoch 静默还原。"),
		FLinearColor(0.2f, 0.9f, 0.8f, 1.0f),
		Subfolder);
}

#undef LOCTEXT_NAMESPACE
