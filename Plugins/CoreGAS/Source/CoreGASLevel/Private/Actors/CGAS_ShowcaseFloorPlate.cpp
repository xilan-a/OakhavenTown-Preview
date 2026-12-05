// Copyright Cooker. All Rights Reserved.
// [Physical Isolation Showcase Module]

#include "Actors/CGAS_ShowcaseFloorPlate.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

ACGAS_ShowcaseFloorPlate::ACGAS_ShowcaseFloorPlate()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	RootScene->SetMobility(EComponentMobility::Static);
	SetRootComponent(RootScene);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMeshObj(TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* CubeMesh = CubeMeshObj.Succeeded() ? CubeMeshObj.Object : nullptr;

	FloorMeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FloorMeshComp"));
	FloorMeshComp->SetupAttachment(RootScene);
	if (CubeMesh) FloorMeshComp->SetStaticMesh(CubeMesh);
	FloorMeshComp->SetRelativeLocation(FVector::ZeroVector);
	FloorMeshComp->SetRelativeScale3D(FloorScale);
	FloorMeshComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	FloorMeshComp->SetCollisionResponseToAllChannels(ECR_Block);
	FloorMeshComp->SetMobility(EComponentMobility::Static);

	RimGlowComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RimGlowComp"));
	RimGlowComp->SetupAttachment(RootScene);
	if (CubeMesh) RimGlowComp->SetStaticMesh(CubeMesh);
	RimGlowComp->SetRelativeLocation(FVector(0.f, 0.f, 1.f));
	RimGlowComp->SetRelativeScale3D(FloorScale + RimScaleDelta);
	RimGlowComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RimGlowComp->SetMobility(EComponentMobility::Static);
}

void ACGAS_ShowcaseFloorPlate::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshAppearance();
}

void ACGAS_ShowcaseFloorPlate::BeginPlay()
{
	Super::BeginPlay();
	RefreshAppearance();
}

void ACGAS_ShowcaseFloorPlate::ConfigurePlate(
	const FVector& InScale,
	const FLinearColor& InFloorColor,
	bool bInHasRimGlow,
	const FLinearColor& InRimColor)
{
	FloorScale = InScale;
	FloorColor = InFloorColor;
	bHasRimGlow = bInHasRimGlow;
	RimColor = InRimColor;
	RefreshAppearance();
}

void ACGAS_ShowcaseFloorPlate::RefreshAppearance()
{
	if (!FloorMeshComp) return;

	FloorMeshComp->SetRelativeScale3D(FloorScale);
	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (BaseMat)
	{
		if (!CachedFloorMID)
		{
			CachedFloorMID = UMaterialInstanceDynamic::Create(BaseMat, this);
			if (CachedFloorMID) FloorMeshComp->SetMaterial(0, CachedFloorMID);
		}
		if (CachedFloorMID) CachedFloorMID->SetVectorParameterValue(TEXT("Color"), FloorColor);
	}

	if (!RimGlowComp) return;

	if (bHasRimGlow)
	{
		RimGlowComp->SetVisibility(true);
		RimGlowComp->SetRelativeScale3D(FloorScale + RimScaleDelta);
		if (BaseMat)
		{
			if (!CachedRimMID)
			{
				CachedRimMID = UMaterialInstanceDynamic::Create(BaseMat, this);
				if (CachedRimMID) RimGlowComp->SetMaterial(0, CachedRimMID);
			}
			if (CachedRimMID) CachedRimMID->SetVectorParameterValue(TEXT("Color"), RimColor);
		}
	}
	else
	{
		RimGlowComp->SetVisibility(false);
	}
}
