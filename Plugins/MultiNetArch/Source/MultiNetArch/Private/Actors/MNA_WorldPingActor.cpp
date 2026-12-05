// Copyright Cooker Team. All Rights Reserved.

#include "Actors/MNA_WorldPingActor.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Styling/CoreStyle.h"
#include "UObject/ConstructorHelpers.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace MNA_CorePingVisuals
{
	static constexpr double CardRedrawIntervalSeconds = 0.125; // 8 Hz card refresh cap

	static APlayerController* ResolveSafeLocalPlayerController(const UWorld* World)
	{
		if (!World) return nullptr;
		if (GEngine && GEngine->GetWorldContextFromWorld(World) != nullptr)
		{
			if (APlayerController* EngineLocalPC = GEngine->GetFirstLocalPlayerController(World)) return EngineLocalPC;
		}
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (APlayerController* CandidatePC = It->Get())
			{
				if (CandidatePC->IsLocalController()) return CandidatePC;
			}
		}
		return nullptr;
	}

	static UMaterialInterface* ResolveDefaultShapeMaterial()
	{
		static TWeakObjectPtr<UMaterialInterface> CachedMat;
		if (!CachedMat.IsValid())
		{
			CachedMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
			if (!CachedMat.IsValid())
			{
				CachedMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial"));
			}
			if (!CachedMat.IsValid())
			{
				CachedMat = UMaterial::GetDefaultMaterial(MD_Surface);
			}
		}
		return CachedMat.Get();
	}

	static void ApplyMeshColorTint(UStaticMeshComponent* MeshComp, const FLinearColor& Color, UMaterialInterface* OptionalCustomMat = nullptr)
	{
		if (!MeshComp || !MeshComp->IsVisible() || MeshComp->bHiddenInGame) return;

		UMaterialInterface* BaseMat = OptionalCustomMat ? OptionalCustomMat : ResolveDefaultShapeMaterial();
		if (!BaseMat) BaseMat = MeshComp->GetMaterial(0);
		if (!BaseMat) return;

		UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(MeshComp->GetMaterial(0));
		if (!MID || MID->Parent != BaseMat)
		{
			MID = MeshComp->CreateAndSetMaterialInstanceDynamicFromMaterial(0, BaseMat);
		}
		if (MID)
		{
			MID->SetVectorParameterValue(TEXT("Color"), Color);
			MID->SetVectorParameterValue(TEXT("DiffuseColor"), Color);
			MID->SetVectorParameterValue(TEXT("BaseColor"), Color);
			MID->SetVectorParameterValue(TEXT("TintColor"), Color);
		}
	}

	static void SetShapeComponentActive(UStaticMeshComponent* MeshComp, bool bActive)
	{
		if (!MeshComp) return;
		if (MeshComp->IsVisible() != bActive) MeshComp->SetVisibility(bActive, true);
		if (MeshComp->bHiddenInGame == bActive) MeshComp->SetHiddenInGame(!bActive);
	}
}

// ============================================================================
// UMNA_WorldPingCardComponent
// ============================================================================

UMNA_WorldPingCardComponent::UMNA_WorldPingCardComponent()
{
	SetWidgetSpace(EWidgetSpace::World);
	SetWidgetClass(nullptr);
	SetTwoSided(true);
	SetDrawSize(FVector2D(680.0f, 210.0f));
	SetRelativeScale3D(FVector(1.0f, 0.30f, 0.30f));
	SetBlendMode(EWidgetBlendMode::Transparent);
	SetBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCastShadow(false);
	bReceiveHardwareInput = false;
	SetTickWhenOffscreen(false);
}

void UMNA_WorldPingCardComponent::OnRegister()
{
	Super::OnRegister();
	EnsureSlateCardBuilt();
	ApplyCachedVisuals();
}

void UMNA_WorldPingCardComponent::OnUnregister()
{
	OuterBorder.Reset();
	TopAccentBar.Reset();
	HeaderTextBlock.Reset();
	SublineTextBlock.Reset();
	StatusTextBlock.Reset();
	bHasAppliedContent = false;
	Super::OnUnregister();
}

void UMNA_WorldPingCardComponent::SetPingCardContent(
	const FString& InHeaderTitle,
	const FString& InSublineText,
	const FString& InDistanceStatus,
	const FLinearColor& InAccentColor)
{
	if (bHasAppliedContent &&
		CachedHeader == InHeaderTitle &&
		CachedSubline == InSublineText &&
		CachedStatus == InDistanceStatus &&
		CachedAccent.Equals(InAccentColor, 0.002f))
	{
		return;
	}

	CachedHeader = InHeaderTitle;
	CachedSubline = InSublineText;
	CachedStatus = InDistanceStatus;
	CachedAccent = InAccentColor;
	bHasAppliedContent = true;
	EnsureSlateCardBuilt();
	ApplyCachedVisuals();
}

void UMNA_WorldPingCardComponent::FaceViewerCamera()
{
	const UWorld* World = GetWorld();
	if (!World) return;
	APlayerController* LocalPC = MNA_CorePingVisuals::ResolveSafeLocalPlayerController(World);
	if (!LocalPC) return;

	FVector CamLoc = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	LocalPC->GetPlayerViewPoint(CamLoc, CamRot);
	const FVector ToCam = (CamLoc - GetComponentLocation()).GetSafeNormal2D();
	if (!ToCam.IsNearlyZero())
	{
		SetWorldRotation(ToCam.Rotation());
	}
}

void UMNA_WorldPingCardComponent::EnsureSlateCardBuilt()
{
	if (OuterBorder.IsValid()) return;
	if (!FSlateApplication::IsInitialized()) return;

	SAssignNew(OuterBorder, SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
		.BorderBackgroundColor(FLinearColor(0.02f, 0.04f, 0.09f, 0.94f))
		.Padding(FMargin(24.0f, 16.0f))
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 8.0f))
			[
				SNew(SBox)
				.HeightOverride(6.0f)
				[
					SAssignNew(TopAccentBar, SBorder)
					.BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
					.BorderBackgroundColor(CachedAccent)
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
			[
				SAssignNew(HeaderTextBlock, STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 22))
				.ColorAndOpacity(FLinearColor(1.0f, 0.94f, 0.42f, 1.0f))
				.Justification(ETextJustify::Center)
				.AutoWrapText(true)
				.WrapTextAt(610.0f)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
			[
				SAssignNew(SublineTextBlock, STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", 18))
				.ColorAndOpacity(FLinearColor(0.92f, 0.96f, 1.0f, 1.0f))
				.Justification(ETextJustify::Center)
				.AutoWrapText(true)
				.WrapTextAt(610.0f)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SAssignNew(StatusTextBlock, STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 20))
				.ColorAndOpacity(CachedAccent)
				.Justification(ETextJustify::Center)
				.AutoWrapText(true)
				.WrapTextAt(610.0f)
			]
		];

	SetSlateWidget(OuterBorder);
}

void UMNA_WorldPingCardComponent::ApplyCachedVisuals()
{
	if (TopAccentBar.IsValid()) TopAccentBar->SetBorderBackgroundColor(CachedAccent);
	if (HeaderTextBlock.IsValid())
	{
		HeaderTextBlock->SetText(FText::FromString(CachedHeader));
		HeaderTextBlock->SetVisibility(CachedHeader.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
	}
	if (SublineTextBlock.IsValid())
	{
		SublineTextBlock->SetText(FText::FromString(CachedSubline));
		SublineTextBlock->SetVisibility(CachedSubline.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
	}
	if (StatusTextBlock.IsValid())
	{
		StatusTextBlock->SetText(FText::FromString(CachedStatus));
		StatusTextBlock->SetColorAndOpacity(CachedAccent);
		StatusTextBlock->SetVisibility(CachedStatus.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
	}
	if (IsRegistered() && GetWorld()) RequestRedraw();
}

// ============================================================================
// AMNA_WorldPingActor
// ============================================================================

AMNA_WorldPingActor::AMNA_WorldPingActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	bReplicates = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	ShapePivot = CreateDefaultSubobject<USceneComponent>(TEXT("ShapePivot"));
	ShapePivot->SetupAttachment(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeFinder(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	auto InitMeshComp = [&](TObjectPtr<UStaticMeshComponent>& OutMesh, const TCHAR* Name, USceneComponent* Parent, UStaticMesh* DefaultMesh)
	{
		OutMesh = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		OutMesh->SetupAttachment(Parent);
		OutMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		OutMesh->SetGenerateOverlapEvents(false);
		OutMesh->SetCastShadow(false);
		if (DefaultMesh) OutMesh->SetStaticMesh(DefaultMesh);
		if (MatFinder.Succeeded()) OutMesh->SetMaterial(0, MatFinder.Object);
	};

	InitMeshComp(GroundRingMesh, TEXT("GroundRingMesh"), SceneRoot, CylinderFinder.Object);
	GroundRingMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 6.0f));
	GroundRingMesh->SetRelativeScale3D(FVector(1.45f, 1.45f, 0.06f));

	InitMeshComp(LocationConeMesh, TEXT("LocationConeMesh"), ShapePivot, ConeFinder.Object);
	LocationConeMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 175.0f));
	LocationConeMesh->SetRelativeRotation(FRotator(180.0f, 0.0f, 0.0f));
	LocationConeMesh->SetRelativeScale3D(FVector(0.95f, 0.95f, 1.55f));

	InitMeshComp(DangerBarMesh, TEXT("DangerBarMesh"), ShapePivot, CubeFinder.Object);
	DangerBarMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 212.0f));
	DangerBarMesh->SetRelativeScale3D(FVector(0.36f, 0.36f, 1.85f));

	InitMeshComp(DangerDotMesh, TEXT("DangerDotMesh"), ShapePivot, SphereFinder.Object);
	DangerDotMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 66.0f));
	DangerDotMesh->SetRelativeScale3D(FVector(0.48f, 0.48f, 0.48f));

	InitMeshComp(ItemDiamondMesh, TEXT("ItemDiamondMesh"), ShapePivot, CubeFinder.Object);
	ItemDiamondMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 168.0f));
	ItemDiamondMesh->SetRelativeRotation(FRotator(35.26f, 45.0f, 45.0f));
	ItemDiamondMesh->SetRelativeScale3D(FVector(0.84f, 0.84f, 0.84f));

	InitMeshComp(HelpCrossVerticalMesh, TEXT("HelpCrossVerticalMesh"), ShapePivot, CubeFinder.Object);
	HelpCrossVerticalMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 172.0f));
	HelpCrossVerticalMesh->SetRelativeScale3D(FVector(0.32f, 0.46f, 1.72f));

	InitMeshComp(HelpCrossHorizontalMesh, TEXT("HelpCrossHorizontalMesh"), ShapePivot, CubeFinder.Object);
	HelpCrossHorizontalMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 172.0f));
	HelpCrossHorizontalMesh->SetRelativeScale3D(FVector(0.32f, 1.72f, 0.46f));

	InitMeshComp(AckFlagPoleMesh, TEXT("AckFlagPoleMesh"), SceneRoot, CylinderFinder.Object);
	AckFlagPoleMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 142.0f));
	AckFlagPoleMesh->SetRelativeScale3D(FVector(0.14f, 0.14f, 2.80f));

	InitMeshComp(AckFlagBannerMesh, TEXT("AckFlagBannerMesh"), ShapePivot, CubeFinder.Object);
	AckFlagBannerMesh->SetRelativeLocation(FVector(0.0f, 64.0f, 226.0f));
	AckFlagBannerMesh->SetRelativeScale3D(FVector(0.12f, 1.26f, 0.68f));

	InitMeshComp(AckFlagTopSphereMesh, TEXT("AckFlagTopSphereMesh"), SceneRoot, SphereFinder.Object);
	AckFlagTopSphereMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 294.0f));
	AckFlagTopSphereMesh->SetRelativeScale3D(FVector(0.36f, 0.36f, 0.36f));

	InitMeshComp(SphereBeaconMesh, TEXT("SphereBeaconMesh"), ShapePivot, SphereFinder.Object);
	SphereBeaconMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 165.0f));
	SphereBeaconMesh->SetRelativeScale3D(FVector(0.92f, 0.92f, 0.92f));

	InitMeshComp(CustomShapeMesh, TEXT("CustomShapeMesh"), ShapePivot, SphereFinder.Object);
	CustomShapeMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 165.0f));
	CustomShapeMesh->SetRelativeScale3D(FVector::OneVector);

	PingCardComp = CreateDefaultSubobject<UMNA_WorldPingCardComponent>(TEXT("PingCardComp"));
	PingCardComp->SetupAttachment(SceneRoot);
	PingCardComp->SetRelativeLocation(FVector(0.0f, 0.0f, 368.0f));
}

void AMNA_WorldPingActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CancelPendingCustomAssetLoad();
	AttemptedNonStreamableAssetPaths.Empty();
	Super::EndPlay(EndPlayReason);
}

void AMNA_WorldPingActor::CancelPendingCustomAssetLoad()
{
	if (CustomAssetLoadHandle.IsValid())
	{
		CustomAssetLoadHandle->CancelHandle();
		CustomAssetLoadHandle.Reset();
	}
}

float AMNA_WorldPingActor::ComputePingDistanceMetersForPawn(const APawn* ViewerPawn, const FVector& PingWorldLocation)
{
	if (!ViewerPawn) return 0.0f;

	const UCapsuleComponent* CapsuleComp = nullptr;
	if (const ACharacter* ViewerChar = Cast<ACharacter>(ViewerPawn))
	{
		CapsuleComp = ViewerChar->GetCapsuleComponent();
	}
	if (!CapsuleComp)
	{
		CapsuleComp = ViewerPawn->FindComponentByClass<UCapsuleComponent>();
	}

	const FVector PawnLoc = ViewerPawn->GetActorLocation();
	const float HalfHeight = CapsuleComp ? CapsuleComp->GetScaledCapsuleHalfHeight() : 88.0f;
	const float CapsuleRadius = CapsuleComp ? CapsuleComp->GetScaledCapsuleRadius() : 38.0f;

	const FVector FeetPoint = PawnLoc - FVector(0.0f, 0.0f, HalfHeight);
	const FVector TopPoint = PawnLoc + FVector(0.0f, 0.0f, HalfHeight);
	const FVector ClosestPoint = FMath::ClosestPointOnSegment(PingWorldLocation, FeetPoint, TopPoint);
	const float RawDistCm = FVector::Dist(ClosestPoint, PingWorldLocation);

	return FMath::Max(0.0f, RawDistCm - CapsuleRadius) / 100.0f;
}

int32 AMNA_WorldPingActor::GetVisibleShapeComponentMask() const
{
	int32 Mask = 0;
	const UStaticMeshComponent* Meshes[12] = {
		GroundRingMesh,
		LocationConeMesh,
		DangerBarMesh,
		DangerDotMesh,
		ItemDiamondMesh,
		HelpCrossVerticalMesh,
		HelpCrossHorizontalMesh,
		AckFlagPoleMesh,
		AckFlagBannerMesh,
		AckFlagTopSphereMesh,
		SphereBeaconMesh,
		CustomShapeMesh
	};
	for (int32 Idx = 0; Idx < 12; ++Idx)
	{
		if (Meshes[Idx] && Meshes[Idx]->IsVisible() && !Meshes[Idx]->bHiddenInGame)
		{
			Mask |= (1 << Idx);
		}
	}
	return Mask;
}

FString AMNA_WorldPingActor::GetDisplayedHeaderText() const
{
	return PingCardComp ? PingCardComp->GetHeaderTitleText() : FString();
}

FString AMNA_WorldPingActor::GetDisplayedStatusText() const
{
	return PingCardComp ? PingCardComp->GetDistanceStatusText() : FString();
}

void AMNA_WorldPingActor::ApplyVisualStyle(const FMNA_WorldPingTypeStyle& InStyle)
{
	CachedRequestedStyle = InStyle;
	RequestedShapePreset = InStyle.ShapePreset;
	RequestedThemeColor = InStyle.ThemeColor;
	RequestedCustomMeshPath = InStyle.CustomStaticMesh.ToSoftObjectPath();
	RequestedCustomMatPath = InStyle.CustomMaterial.ToSoftObjectPath();
	RequestedMeshScale = (!InStyle.MeshScale.ContainsNaN() && !InStyle.MeshScale.IsNearlyZero()) ? InStyle.MeshScale : FVector::OneVector;
	RequestedBeaconScale = FMath::IsFinite(InStyle.BeaconScale) ? FMath::Clamp(InStyle.BeaconScale, 0.2f, 5.0f) : 1.0f;
	RequestedLabelHeightOffset = FMath::IsFinite(InStyle.LabelHeightOffset) ? FMath::Clamp(InStyle.LabelHeightOffset, 60.0f, 800.0f) : 368.0f;
	bRequestedShowGroundRing = InStyle.bShowGroundRing;

	CancelPendingCustomAssetLoad();

	UStaticMesh* LoadedCustomMesh = InStyle.CustomStaticMesh.Get();
	UMaterialInterface* LoadedCustomMat = InStyle.CustomMaterial.Get();

	TArray<FSoftObjectPath> AssetsToStream;
	if (!LoadedCustomMesh && RequestedCustomMeshPath.IsValid())
	{
		LoadedCustomMesh = FindObject<UStaticMesh>(nullptr, *RequestedCustomMeshPath.ToString());
		if (!LoadedCustomMesh) AssetsToStream.AddUnique(RequestedCustomMeshPath);
	}
	if (!LoadedCustomMat && RequestedCustomMatPath.IsValid())
	{
		LoadedCustomMat = FindObject<UMaterialInterface>(nullptr, *RequestedCustomMatPath.ToString());
		if (!LoadedCustomMat) AssetsToStream.AddUnique(RequestedCustomMatPath);
	}

	if (AssetsToStream.Num() > 0)
	{
		if (UAssetManager::IsInitialized())
		{
			CustomAssetLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
				AssetsToStream,
				FStreamableDelegate::CreateWeakLambda(this, [this]()
				{
					HandleCustomAssetsLoaded();
				}));
		}
		else
		{
			// Headless / test environment fallback without AssetManager: attempt each missing path at most once
			if (!LoadedCustomMesh && RequestedCustomMeshPath.IsValid() && !AttemptedNonStreamableAssetPaths.Contains(RequestedCustomMeshPath))
			{
				AttemptedNonStreamableAssetPaths.Add(RequestedCustomMeshPath);
				LoadedCustomMesh = Cast<UStaticMesh>(RequestedCustomMeshPath.TryLoad());
			}
			if (!LoadedCustomMat && RequestedCustomMatPath.IsValid() && !AttemptedNonStreamableAssetPaths.Contains(RequestedCustomMatPath))
			{
				AttemptedNonStreamableAssetPaths.Add(RequestedCustomMatPath);
				LoadedCustomMat = Cast<UMaterialInterface>(RequestedCustomMatPath.TryLoad());
			}
		}
	}

	ApplyResolvedVisualStyle(InStyle, LoadedCustomMesh, LoadedCustomMat);
}

void AMNA_WorldPingActor::HandleCustomAssetsLoaded()
{
	if (IsActorBeingDestroyed()) return;

	UStaticMesh* LoadedCustomMesh = CachedRequestedStyle.CustomStaticMesh.Get();
	UMaterialInterface* LoadedCustomMat = CachedRequestedStyle.CustomMaterial.Get();
	ApplyResolvedVisualStyle(CachedRequestedStyle, LoadedCustomMesh, LoadedCustomMat);
}

void AMNA_WorldPingActor::ApplyResolvedVisualStyle(
	const FMNA_WorldPingTypeStyle& InStyle,
	UStaticMesh* LoadedCustomMesh,
	UMaterialInterface* LoadedCustomMat)
{
	const float SafeBeaconScale = FMath::IsFinite(InStyle.BeaconScale) ? FMath::Clamp(InStyle.BeaconScale, 0.2f, 5.0f) : 1.0f;
	if (SceneRoot) SceneRoot->SetRelativeScale3D(FVector(SafeBeaconScale));

	if (PingCardComp)
	{
		const float SafeLabelOffset = FMath::IsFinite(InStyle.LabelHeightOffset) ? FMath::Clamp(InStyle.LabelHeightOffset, 60.0f, 800.0f) : 368.0f;
		PingCardComp->SetRelativeLocation(FVector(0.0f, 0.0f, SafeLabelOffset));
	}

	EMNA_PingVisualShape EffectiveShape = InStyle.ShapePreset;
	if (LoadedCustomMesh)
	{
		EffectiveShape = EMNA_PingVisualShape::CustomMesh;
	}
	else if (EffectiveShape == EMNA_PingVisualShape::CustomMesh)
	{
		EffectiveShape = EMNA_PingVisualShape::Sphere;
	}

	const bool bShapeChanged = (!bHasAppliedInitialStyle || AppliedShapePreset != EffectiveShape);
	AppliedShapePreset = EffectiveShape;

	if (bShapeChanged && ShapePivot)
	{
		ShapePivot->SetRelativeLocation(FVector::ZeroVector);
		ShapePivot->SetRelativeRotation(FRotator::ZeroRotator);
		ShapePivot->SetRelativeScale3D(FVector::OneVector);
	}

	MNA_CorePingVisuals::SetShapeComponentActive(GroundRingMesh, InStyle.bShowGroundRing);
	MNA_CorePingVisuals::SetShapeComponentActive(LocationConeMesh, EffectiveShape == EMNA_PingVisualShape::DownwardCone);
	MNA_CorePingVisuals::SetShapeComponentActive(DangerBarMesh, EffectiveShape == EMNA_PingVisualShape::ExclamationMark);
	MNA_CorePingVisuals::SetShapeComponentActive(DangerDotMesh, EffectiveShape == EMNA_PingVisualShape::ExclamationMark);
	MNA_CorePingVisuals::SetShapeComponentActive(ItemDiamondMesh, EffectiveShape == EMNA_PingVisualShape::RotatingDiamond);
	MNA_CorePingVisuals::SetShapeComponentActive(HelpCrossVerticalMesh, EffectiveShape == EMNA_PingVisualShape::PlusCross);
	MNA_CorePingVisuals::SetShapeComponentActive(HelpCrossHorizontalMesh, EffectiveShape == EMNA_PingVisualShape::PlusCross);
	MNA_CorePingVisuals::SetShapeComponentActive(AckFlagPoleMesh, EffectiveShape == EMNA_PingVisualShape::RallyFlag);
	MNA_CorePingVisuals::SetShapeComponentActive(AckFlagBannerMesh, EffectiveShape == EMNA_PingVisualShape::RallyFlag);
	MNA_CorePingVisuals::SetShapeComponentActive(AckFlagTopSphereMesh, EffectiveShape == EMNA_PingVisualShape::RallyFlag);
	MNA_CorePingVisuals::SetShapeComponentActive(SphereBeaconMesh, EffectiveShape == EMNA_PingVisualShape::Sphere);
	MNA_CorePingVisuals::SetShapeComponentActive(CustomShapeMesh, EffectiveShape == EMNA_PingVisualShape::CustomMesh);

	if (CustomShapeMesh && LoadedCustomMesh)
	{
		CustomShapeMesh->SetStaticMesh(LoadedCustomMesh);
		const FVector SafeMeshScale = (!InStyle.MeshScale.ContainsNaN() && !InStyle.MeshScale.IsNearlyZero())
			? InStyle.MeshScale
			: FVector::OneVector;
		CustomShapeMesh->SetRelativeScale3D(SafeMeshScale);
	}

	if (GroundRingMesh && InStyle.bShowGroundRing)
	{
		GroundRingMesh->SetRelativeScale3D(EffectiveShape == EMNA_PingVisualShape::RotatingDiamond
			? FVector(1.05f, 1.05f, 0.12f)
			: FVector(1.48f, 1.48f, 0.06f));
		MNA_CorePingVisuals::ApplyMeshColorTint(GroundRingMesh, InStyle.ThemeColor * 0.85f, LoadedCustomMat);
	}

	// Only tint the currently active visible shape component(s), reusing existing MIDs
	switch (EffectiveShape)
	{
	case EMNA_PingVisualShape::DownwardCone:
		MNA_CorePingVisuals::ApplyMeshColorTint(LocationConeMesh, InStyle.ThemeColor, LoadedCustomMat);
		break;
	case EMNA_PingVisualShape::ExclamationMark:
		MNA_CorePingVisuals::ApplyMeshColorTint(DangerBarMesh, InStyle.ThemeColor, LoadedCustomMat);
		MNA_CorePingVisuals::ApplyMeshColorTint(DangerDotMesh, InStyle.ThemeColor * 1.20f, LoadedCustomMat);
		break;
	case EMNA_PingVisualShape::RotatingDiamond:
		MNA_CorePingVisuals::ApplyMeshColorTint(ItemDiamondMesh, InStyle.ThemeColor, LoadedCustomMat);
		break;
	case EMNA_PingVisualShape::PlusCross:
		MNA_CorePingVisuals::ApplyMeshColorTint(HelpCrossVerticalMesh, InStyle.ThemeColor, LoadedCustomMat);
		MNA_CorePingVisuals::ApplyMeshColorTint(HelpCrossHorizontalMesh, InStyle.ThemeColor, LoadedCustomMat);
		break;
	case EMNA_PingVisualShape::RallyFlag:
		MNA_CorePingVisuals::ApplyMeshColorTint(AckFlagPoleMesh, FLinearColor(0.82f, 0.86f, 0.94f, 1.0f), nullptr);
		MNA_CorePingVisuals::ApplyMeshColorTint(AckFlagBannerMesh, InStyle.ThemeColor, LoadedCustomMat);
		MNA_CorePingVisuals::ApplyMeshColorTint(AckFlagTopSphereMesh, InStyle.ThemeColor * 1.18f, LoadedCustomMat);
		break;
	case EMNA_PingVisualShape::Sphere:
		MNA_CorePingVisuals::ApplyMeshColorTint(SphereBeaconMesh, InStyle.ThemeColor, LoadedCustomMat);
		break;
	case EMNA_PingVisualShape::CustomMesh:
		MNA_CorePingVisuals::ApplyMeshColorTint(CustomShapeMesh, InStyle.ThemeColor, LoadedCustomMat);
		break;
	}
}

void AMNA_WorldPingActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	AnimationElapsedSeconds += FMath::Max(0.0f, DeltaSeconds);

	switch (AppliedShapePreset)
	{
	case EMNA_PingVisualShape::DownwardCone:
		if (LocationConeMesh)
		{
			const float BobZ = 175.0f + 22.0f * FMath::Sin(AnimationElapsedSeconds * 4.2f);
			LocationConeMesh->SetRelativeLocation(FVector(0.0f, 0.0f, BobZ));
			LocationConeMesh->SetRelativeRotation(FRotator(180.0f, AnimationElapsedSeconds * 45.0f, 0.0f));
		}
		break;

	case EMNA_PingVisualShape::ExclamationMark:
		{
			const float Pulse = 1.0f + 0.18f * FMath::Sin(AnimationElapsedSeconds * 9.5f);
			if (DangerDotMesh) DangerDotMesh->SetRelativeScale3D(FVector(0.48f * Pulse));
			if (DangerBarMesh) DangerBarMesh->SetRelativeScale3D(FVector(0.36f * Pulse, 0.36f * Pulse, 1.85f));
		}
		break;

	case EMNA_PingVisualShape::RotatingDiamond:
	case EMNA_PingVisualShape::CustomMesh:
		if (ShapePivot)
		{
			ShapePivot->AddLocalRotation(FRotator(0.0f, DeltaSeconds * 92.0f, 0.0f));
			ShapePivot->SetRelativeLocation(FVector(0.0f, 0.0f, 10.0f * FMath::Sin(AnimationElapsedSeconds * 3.0f)));
		}
		break;

	case EMNA_PingVisualShape::PlusCross:
	case EMNA_PingVisualShape::Sphere:
		if (ShapePivot)
		{
			const float Breath = 1.0f + 0.08f * FMath::Sin(AnimationElapsedSeconds * 4.0f);
			ShapePivot->SetRelativeScale3D(FVector(Breath));
			ShapePivot->AddLocalRotation(FRotator(0.0f, DeltaSeconds * 42.0f, 0.0f));
		}
		break;

	case EMNA_PingVisualShape::RallyFlag:
		if (AckFlagBannerMesh)
		{
			const float WaveYaw = 10.0f * FMath::Sin(AnimationElapsedSeconds * 5.0f);
			AckFlagBannerMesh->SetRelativeRotation(FRotator(0.0f, WaveYaw, 0.0f));
		}
		break;
	}

	if (PingCardComp) PingCardComp->FaceViewerCamera();
}

void AMNA_WorldPingActor::UpdateFromPingItemAndStyle(
	const FMNA_WorldPingItem& InPingItem,
	const FMNA_WorldPingTypeStyle& InStyle,
	double CurrentWorldTime)
{
	const bool bPingIdentityChanged = (TrackedPingId != InPingItem.PingId) || (TrackedSenderStableId != InPingItem.SenderStableId);
	TrackedPingId = InPingItem.PingId;
	TrackedSenderStableId = InPingItem.SenderStableId;

	const FVector EffectiveWorldLocation = InPingItem.TargetActor.IsValid()
		? InPingItem.TargetActor->GetActorLocation()
		: FVector(InPingItem.WorldLocation);
	SetActorLocation(EffectiveWorldLocation);

	const FSoftObjectPath IncomingMeshPath = InStyle.CustomStaticMesh.ToSoftObjectPath();
	const FSoftObjectPath IncomingMatPath = InStyle.CustomMaterial.ToSoftObjectPath();
	const FVector IncomingMeshScale = (!InStyle.MeshScale.ContainsNaN() && !InStyle.MeshScale.IsNearlyZero()) ? InStyle.MeshScale : FVector::OneVector;
	const float IncomingBeaconScale = FMath::IsFinite(InStyle.BeaconScale) ? FMath::Clamp(InStyle.BeaconScale, 0.2f, 5.0f) : 1.0f;
	const float IncomingLabelOffset = FMath::IsFinite(InStyle.LabelHeightOffset) ? FMath::Clamp(InStyle.LabelHeightOffset, 60.0f, 800.0f) : 368.0f;

	const bool bNeedsStyleRefresh = !bHasAppliedInitialStyle
		|| TrackedPingType != InPingItem.PingType
		|| RequestedShapePreset != InStyle.ShapePreset
		|| !RequestedThemeColor.Equals(InStyle.ThemeColor, 0.002f)
		|| RequestedCustomMeshPath != IncomingMeshPath
		|| RequestedCustomMatPath != IncomingMatPath
		|| !RequestedMeshScale.Equals(IncomingMeshScale, 0.002f)
		|| !FMath::IsNearlyEqual(RequestedBeaconScale, IncomingBeaconScale, 0.002f)
		|| !FMath::IsNearlyEqual(RequestedLabelHeightOffset, IncomingLabelOffset, 0.01f)
		|| bRequestedShowGroundRing != InStyle.bShowGroundRing;

	if (bNeedsStyleRefresh)
	{
		TrackedPingType = InPingItem.PingType;
		ApplyVisualStyle(InStyle);
		bHasAppliedInitialStyle = true;
	}

	const double NowWall = FPlatformTime::Seconds();
	const bool bShouldRefreshCard = !bHasRefreshedCardOnce
		|| bPingIdentityChanged
		|| bNeedsStyleRefresh
		|| (LastCardRefreshWallTime < 0.0)
		|| ((NowWall - LastCardRefreshWallTime) >= MNA_CorePingVisuals::CardRedrawIntervalSeconds);
	if (!bShouldRefreshCard || !PingCardComp) return;

	bHasRefreshedCardOnce = true;
	LastCardRefreshWallTime = NowWall;

	float DistanceMeters = 0.0f;
	if (const UWorld* World = GetWorld())
	{
		if (APlayerController* LocalPC = MNA_CorePingVisuals::ResolveSafeLocalPlayerController(World))
		{
			if (const APawn* ViewerPawn = Cast<APawn>(LocalPC->GetViewTarget()))
			{
				DistanceMeters = ComputePingDistanceMetersForPawn(ViewerPawn, EffectiveWorldLocation);
			}
			else if (const APawn* ControlledPawn = LocalPC->GetPawn())
			{
				DistanceMeters = ComputePingDistanceMetersForPawn(ControlledPawn, EffectiveWorldLocation);
			}
			else
			{
				FVector CamLoc = FVector::ZeroVector;
				FRotator CamRot = FRotator::ZeroRotator;
				LocalPC->GetPlayerViewPoint(CamLoc, CamRot);
				DistanceMeters = FVector::Dist(CamLoc, EffectiveWorldLocation) / 100.0f;
			}
		}
	}

	const double ExpiresTime = (InPingItem.ExpiresServerTime > 0.0)
		? InPingItem.ExpiresServerTime
		: (InPingItem.ServerTimestamp + static_cast<double>(InPingItem.DurationSeconds));
	const float Remaining = static_cast<float>(FMath::Max(0.0, ExpiresTime - CurrentWorldTime));

	const FString SafeSender = InPingItem.SenderNickname.TrimStartAndEnd().IsEmpty() ? TEXT("玩家") : InPingItem.SenderNickname;
	const FString HeaderText = InStyle.SubtitleText.TrimStartAndEnd().IsEmpty()
		? FString::Printf(TEXT("【%s】"), *InStyle.DisplayLabel)
		: FString::Printf(TEXT("【%s】%s"), *InStyle.DisplayLabel, *InStyle.SubtitleText);
	const FString SublineText = InPingItem.TargetLabel.IsEmpty()
		? FString::Printf(TEXT("标点发起人：%s"), *SafeSender)
		: FString::Printf(TEXT("标点发起人：%s  |  目标：%s"), *SafeSender, *InPingItem.TargetLabel);

	PingCardComp->SetPingCardContent(
		HeaderText,
		SublineText,
		FString::Printf(TEXT("实时距离：%.1f m  |  剩余 %.1f 秒"), DistanceMeters, Remaining),
		InStyle.ThemeColor);
}
