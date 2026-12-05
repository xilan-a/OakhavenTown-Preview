// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/HB_DemoSoilActors.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/HB_SnapProviderComponent.h"
#include "Components/HB_SnapSocketMarkerComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Types/HB_Tags.h"
#include "UObject/ConstructorHelpers.h"
#include "Utils/HB_DemoTags.h"

namespace
{
	UStaticMeshComponent* ConfigureDecorativeSoilPart(
		UStaticMeshComponent* Comp,
		USceneComponent* Parent,
		UStaticMesh* Mesh,
		const FVector& LocalPos,
		const FVector& LocalScale)
	{
		if (!Comp) return nullptr;
		if (Parent) Comp->SetupAttachment(Parent);
		if (Mesh) Comp->SetStaticMesh(Mesh);
		Comp->SetRelativeLocation(LocalPos);
		Comp->SetRelativeScale3D(LocalScale);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCollisionProfileName(TEXT("NoCollision"));
		Comp->SetGenerateOverlapEvents(false);
		Comp->SetCanEverAffectNavigation(false);
		return Comp;
	}

	UHB_SnapSocketMarkerComponent* InitPlanterMarker(
		UHB_SnapSocketMarkerComponent* Marker,
		USceneComponent* Parent,
		const FVector& LocalPos,
		int32 Order)
	{
		if (!Marker) return nullptr;
		if (Parent) Marker->SetupAttachment(Parent);
		Marker->SetRelativeLocation(LocalPos);
		Marker->CategoryTag = HB_Tags::Surface::Soil.GetTag();
		Marker->OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
		Marker->SurfaceNormal = EHB_AttachDirection::Up;
		Marker->SocketOrder = Order;
		return Marker;
	}

	UHB_SnapSocketMarkerComponent* InitPedestalMarker(
		UHB_SnapSocketMarkerComponent* Marker,
		USceneComponent* Parent,
		const FVector& LocalPos,
		int32 Priority,
		bool bConstrainYaw,
		int32 Order)
	{
		if (!Marker) return nullptr;
		if (Parent) Marker->SetupAttachment(Parent);
		Marker->SetRelativeLocation(LocalPos);
		Marker->CategoryTag = HB_Tags::Surface::Table.GetTag();
		Marker->OccupancyPolicy = EHB_SnapOccupancyPolicy::SingleExclusive;
		Marker->SurfaceNormal = EHB_AttachDirection::Up;
		Marker->Priority = Priority;
		Marker->bConstrainYaw = bConstrainYaw;
		Marker->SocketOrder = Order;
		return Marker;
	}
}

AHB_DemoPlanterBoxActor::AHB_DemoPlanterBoxActor()
{
	SoilVisualPreset = EHBF_SoilVisualPreset::PlanterBox;

	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"), LOAD_Quiet | LOAD_NoWarn);
	UStaticMesh* CubeMesh = CubeFinder.Succeeded() ? CubeFinder.Get() : nullptr;

	if (RootMeshComponent)
	{
		RootMeshComponent->SetRelativeScale3D(FVector(1.2f, 1.2f, 0.2f));
		RootMeshComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 10.0f));
	}
	if (SoilBorderMesh)
	{
		SoilBorderMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 7.0f));
		SoilBorderMesh->SetRelativeScale3D(FVector(1.28f, 1.28f, 0.16f));
	}
	if (FertilizerMarkerMesh)
	{
		FertilizerMarkerMesh->SetRelativeLocation(FVector(46.0f, -46.0f, 21.0f));
	}
	if (SoilStatusText)
	{
		SoilStatusText->SetRelativeLocation(FVector(0.0f, 52.0f, 22.5f));
	}

	PlanterPad0 = ConfigureDecorativeSoilPart(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlanterPad_0")), SceneRoot, CubeMesh, FVector(-30.0f, -30.0f, 21.0f), FVector(0.42f, 0.42f, 0.04f));
	PlanterPad1 = ConfigureDecorativeSoilPart(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlanterPad_1")), SceneRoot, CubeMesh, FVector(30.0f, -30.0f, 21.0f), FVector(0.42f, 0.42f, 0.04f));
	PlanterPad2 = ConfigureDecorativeSoilPart(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlanterPad_2")), SceneRoot, CubeMesh, FVector(-30.0f, 30.0f, 21.0f), FVector(0.42f, 0.42f, 0.04f));
	PlanterPad3 = ConfigureDecorativeSoilPart(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlanterPad_3")), SceneRoot, CubeMesh, FVector(30.0f, 30.0f, 21.0f), FVector(0.42f, 0.42f, 0.04f));

	Marker0 = InitPlanterMarker(CreateDefaultSubobject<UHB_SnapSocketMarkerComponent>(TEXT("Marker_0")), GetRootComponent(), FVector(-30.0f, -30.0f, 20.0f), 0);
	Marker1 = InitPlanterMarker(CreateDefaultSubobject<UHB_SnapSocketMarkerComponent>(TEXT("Marker_1")), GetRootComponent(), FVector(30.0f, -30.0f, 20.0f), 10);
	Marker2 = InitPlanterMarker(CreateDefaultSubobject<UHB_SnapSocketMarkerComponent>(TEXT("Marker_2")), GetRootComponent(), FVector(-30.0f, 30.0f, 20.0f), 20);
	Marker3 = InitPlanterMarker(CreateDefaultSubobject<UHB_SnapSocketMarkerComponent>(TEXT("Marker_3")), GetRootComponent(), FVector(30.0f, 30.0f, 20.0f), 30);

	if (SnapProvider)
	{
		SnapProvider->Sockets.Empty();
		if (Marker0) SnapProvider->Sockets.Add(Marker0->ToSnapSocket());
		if (Marker1) SnapProvider->Sockets.Add(Marker1->ToSnapSocket());
		if (Marker2) SnapProvider->Sockets.Add(Marker2->ToSnapSocket());
		if (Marker3) SnapProvider->Sockets.Add(Marker3->ToSnapSocket());
	}
}

void AHB_DemoPlanterBoxActor::ApplySoilVisuals()
{
	Super::ApplySoilVisuals();

	const FLinearColor PadColor = bIsWatered
		? FLinearColor(0.09f, 0.05f, 0.03f, 1.0f)
		: FLinearColor(0.54f, 0.38f, 0.23f, 1.0f);
	EnsureBasicColorMID(PlanterPad0, PlanterPadMID0, PadColor);
	EnsureBasicColorMID(PlanterPad1, PlanterPadMID1, PadColor);
	EnsureBasicColorMID(PlanterPad2, PlanterPadMID2, PadColor);
	EnsureBasicColorMID(PlanterPad3, PlanterPadMID3, PadColor);
}

AHB_DemoGoldenSoilActor::AHB_DemoGoldenSoilActor()
{
	WateringCanTag = HB_DemoTags::Tools::GoldenWateringCan.GetTag();
	SoilVisualPreset = EHBF_SoilVisualPreset::Golden;

	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), LOAD_Quiet | LOAD_NoWarn);
	UStaticMesh* CylinderMesh = CylinderFinder.Succeeded() ? CylinderFinder.Get() : nullptr;

	CornerPost0 = ConfigureDecorativeSoilPart(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CornerPost_0")), SceneRoot, CylinderMesh, FVector(-48.0f, -48.0f, 14.0f), FVector(0.10f, 0.10f, 0.28f));
	CornerPost1 = ConfigureDecorativeSoilPart(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CornerPost_1")), SceneRoot, CylinderMesh, FVector(48.0f, -48.0f, 14.0f), FVector(0.10f, 0.10f, 0.28f));
	CornerPost2 = ConfigureDecorativeSoilPart(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CornerPost_2")), SceneRoot, CylinderMesh, FVector(-48.0f, 48.0f, 14.0f), FVector(0.10f, 0.10f, 0.28f));
	CornerPost3 = ConfigureDecorativeSoilPart(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CornerPost_3")), SceneRoot, CylinderMesh, FVector(48.0f, 48.0f, 14.0f), FVector(0.10f, 0.10f, 0.28f));
}

void AHB_DemoGoldenSoilActor::ApplySoilVisuals()
{
	Super::ApplySoilVisuals();

	const FLinearColor GoldColor(0.95f, 0.72f, 0.12f, 1.0f);
	EnsureBasicColorMID(CornerPost0, CornerPostMID0, GoldColor);
	EnsureBasicColorMID(CornerPost1, CornerPostMID1, GoldColor);
	EnsureBasicColorMID(CornerPost2, CornerPostMID2, GoldColor);
	EnsureBasicColorMID(CornerPost3, CornerPostMID3, GoldColor);
}

AHB_DemoGreenhouseSoilActor::AHB_DemoGreenhouseSoilActor()
{
	bIsOutdoor = false;
	SoilVisualPreset = EHBF_SoilVisualPreset::Greenhouse;

	static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"), LOAD_Quiet | LOAD_NoWarn);
	UStaticMesh* CubeMesh = CubeFinder.Succeeded() ? CubeFinder.Get() : nullptr;

	FramePost0 = ConfigureDecorativeSoilPart(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FramePost_0")), SceneRoot, CubeMesh, FVector(-48.0f, -48.0f, 17.0f), FVector(0.08f, 0.08f, 0.34f));
	FramePost1 = ConfigureDecorativeSoilPart(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FramePost_1")), SceneRoot, CubeMesh, FVector(48.0f, -48.0f, 17.0f), FVector(0.08f, 0.08f, 0.34f));
	FramePost2 = ConfigureDecorativeSoilPart(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FramePost_2")), SceneRoot, CubeMesh, FVector(-48.0f, 48.0f, 17.0f), FVector(0.08f, 0.08f, 0.34f));
	FramePost3 = ConfigureDecorativeSoilPart(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FramePost_3")), SceneRoot, CubeMesh, FVector(48.0f, 48.0f, 17.0f), FVector(0.08f, 0.08f, 0.34f));
}

void AHB_DemoGreenhouseSoilActor::ApplySoilVisuals()
{
	Super::ApplySoilVisuals();

	const FLinearColor GreenhouseTeal(0.12f, 0.68f, 0.58f, 1.0f);
	EnsureBasicColorMID(FramePost0, FramePostMID0, GreenhouseTeal);
	EnsureBasicColorMID(FramePost1, FramePostMID1, GreenhouseTeal);
	EnsureBasicColorMID(FramePost2, FramePostMID2, GreenhouseTeal);
	EnsureBasicColorMID(FramePost3, FramePostMID3, GreenhouseTeal);
}

AHB_DemoWildSoilActor::AHB_DemoWildSoilActor()
{
	SoilVisualPreset = EHBF_SoilVisualPreset::Wild;
	bWildSpawnPreferred = true;
	Tags.AddUnique(FName(TEXT("WildSpawn")));
}

AHB_DemoPedestalTableActor::AHB_DemoPedestalTableActor()
{
	Marker0 = InitPedestalMarker(CreateDefaultSubobject<UHB_SnapSocketMarkerComponent>(TEXT("Marker_0")), GetRootComponent(), FVector(-40.0f, 0.0f, 80.0f), 30, true, 0);
	Marker1 = InitPedestalMarker(CreateDefaultSubobject<UHB_SnapSocketMarkerComponent>(TEXT("Marker_1")), GetRootComponent(), FVector(40.0f, 0.0f, 80.0f), 20, false, 10);
	Marker2 = InitPedestalMarker(CreateDefaultSubobject<UHB_SnapSocketMarkerComponent>(TEXT("Marker_2")), GetRootComponent(), FVector(0.0f, -40.0f, 80.0f), 10, true, 20);
	Marker3 = InitPedestalMarker(CreateDefaultSubobject<UHB_SnapSocketMarkerComponent>(TEXT("Marker_3")), GetRootComponent(), FVector(0.0f, 40.0f, 80.0f), 0, false, 30);

	if (SnapProvider)
	{
		SnapProvider->Sockets.Empty();
		if (Marker0) SnapProvider->Sockets.Add(Marker0->ToSnapSocket());
		if (Marker1) SnapProvider->Sockets.Add(Marker1->ToSnapSocket());
		if (Marker2) SnapProvider->Sockets.Add(Marker2->ToSnapSocket());
		if (Marker3) SnapProvider->Sockets.Add(Marker3->ToSnapSocket());
	}
}
