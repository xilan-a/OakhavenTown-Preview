// Copyright @Xilan

#include "Actors/SDQ_ShowcaseLocationZone.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "Utils/SDQ_ShowcaseFontUtils.h"

ASDQ_ShowcaseLocationZone::ASDQ_ShowcaseLocationZone()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;

	if (CollisionBox)
	{
		CollisionBox->SetBoxExtent(FVector(200.f, 200.f, 150.f));
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));

	FloorMarkerMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FloorMarkerMesh"));
	FloorMarkerMesh->SetupAttachment(RootComponent);
	if (CubeFinder.Succeeded()) FloorMarkerMesh->SetStaticMesh(CubeFinder.Object);
	FloorMarkerMesh->SetRelativeLocation(FVector(0.f, 0.f, -145.f));
	FloorMarkerMesh->SetWorldScale3D(FVector(4.0f, 4.0f, 0.05f));
	FloorMarkerMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	auto CreatePillar = [&](const TCHAR* Name, const FVector& RelLoc) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* P = CreateDefaultSubobject<UStaticMeshComponent>(FName(Name));
		P->SetupAttachment(RootComponent);
		if (CubeFinder.Succeeded()) P->SetStaticMesh(CubeFinder.Object);
		P->SetRelativeLocation(RelLoc);
		P->SetWorldScale3D(FVector(0.15f, 0.15f, 2.0f));
		P->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return P;
	};

	Pillar0 = CreatePillar(TEXT("Pillar0"), FVector(-195.f, -195.f, -50.f));
	Pillar1 = CreatePillar(TEXT("Pillar1"), FVector(+195.f, -195.f, -50.f));
	Pillar2 = CreatePillar(TEXT("Pillar2"), FVector(-195.f, +195.f, -50.f));
	Pillar3 = CreatePillar(TEXT("Pillar3"), FVector(+195.f, +195.f, -50.f));

	ZoneTitleText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ZoneTitleText"));
	ZoneTitleText->SetupAttachment(RootComponent);
	ZoneTitleText->SetRelativeLocation(FVector(0.f, 0.f, 5.f));
	ZoneTitleText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	ZoneTitleText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	ZoneTitleText->SetWorldSize(18.f);
	ZoneTitleText->SetTextRenderColor(FColor::Cyan);
}

void ASDQ_ShowcaseLocationZone::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASDQ_ShowcaseLocationZone, ZoneName);
	DOREPLIFETIME(ASDQ_ShowcaseLocationZone, bIsWorldConsumable);
	DOREPLIFETIME(ASDQ_ShowcaseLocationZone, ReplicatedLocationTag);
	DOREPLIFETIME(ASDQ_ShowcaseLocationZone, bReplicatedDestroyOnOverlap);
}

void ASDQ_ShowcaseLocationZone::ConfigureZone(FGameplayTag InLocationTag, const FText& InZoneName, bool bInDestroyOnOverlap, bool bInWorldConsumable)
{
	SetLocationTag(InLocationTag);
	SetDestroyOnOverlap(bInDestroyOnOverlap);
	ZoneName = InZoneName;
	bIsWorldConsumable = bInWorldConsumable;
	ReplicatedLocationTag = InLocationTag;
	bReplicatedDestroyOnOverlap = bInDestroyOnOverlap;

	ApplyVisualConfig();
	if (HasAuthority()) ForceNetUpdate();
}

void ASDQ_ShowcaseLocationZone::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ReplicatedLocationTag = GetLocationTag();
	bReplicatedDestroyOnOverlap = ShouldDestroyOnOverlap();
	ApplyVisualConfig();
}

void ASDQ_ShowcaseLocationZone::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority())
	{
		ReplicatedLocationTag = GetLocationTag();
		bReplicatedDestroyOnOverlap = ShouldDestroyOnOverlap();
	}
	else if (ReplicatedLocationTag.IsValid())
	{
		SetLocationTag(ReplicatedLocationTag);
		SetDestroyOnOverlap(bReplicatedDestroyOnOverlap);
	}

	if (GetNetMode() == NM_DedicatedServer) SetActorTickEnabled(false);

	ApplyVisualConfig();
}

void ASDQ_ShowcaseLocationZone::OnRep_ZoneConfig()
{
	if (ReplicatedLocationTag.IsValid()) SetLocationTag(ReplicatedLocationTag);
	SetDestroyOnOverlap(bReplicatedDestroyOnOverlap);
	ApplyVisualConfig();
}

void ASDQ_ShowcaseLocationZone::ApplyVisualConfig()
{
	if (HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)) return;
	UWorld* World = GetWorld();
	if (!World) return;

	if (HasAuthority() || !World->IsGameWorld())
	{
		const FVector CurLoc = GetActorLocation();
		if (!FMath::IsNearlyEqual(CurLoc.Z, 150.f, 1.f)) SetActorLocation(FVector(CurLoc.X, CurLoc.Y, 150.f));
	}

	if (World->GetNetMode() == NM_DedicatedServer) return;

	const FLinearColor ZoneColor = bIsWorldConsumable ? FLinearColor(1.0f, 0.5f, 0.0f) : FLinearColor(0.1f, 0.5f, 1.0f);
	SetZoneColor(ZoneColor);
	RefreshZoneText();
}

void ASDQ_ShowcaseLocationZone::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GetNetMode() == NM_DedicatedServer) return;

	if (APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0))
	{
		if (PC->PlayerCameraManager)
		{
			const FVector CamLoc = PC->PlayerCameraManager->GetCameraLocation();
			if (ZoneWidgetComp)
			{
				const FVector TextLoc = ZoneWidgetComp->GetComponentLocation();
				const FRotator TargetRot = (CamLoc - TextLoc).Rotation();
				ZoneWidgetComp->SetWorldRotation(FRotator(0.f, TargetRot.Yaw, 0.f));
			}
			else if (ZoneTitleText)
			{
				const FVector TextLoc = ZoneTitleText->GetComponentLocation();
				const FRotator TargetRot = (CamLoc - TextLoc).Rotation();
				ZoneTitleText->SetWorldRotation(FRotator(0.f, TargetRot.Yaw, 0.f));
			}
		}
	}
}

void ASDQ_ShowcaseLocationZone::SetZoneColor(const FLinearColor& NewColor)
{
	if (FloorMarkerMesh) FSDQ_ShowcaseFontUtils::ApplyMeshColor(FloorMarkerMesh, NewColor);
}

void ASDQ_ShowcaseLocationZone::RefreshZoneText()
{
	if (!ZoneTitleText) return;
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	ZoneTitleText->SetRelativeLocation(FVector(0.f, 0.f, 5.f));

	const FString TitleStr = FString::Printf(TEXT("【%s】\nTag: %s | 消耗后销毁: %s"),
		*ZoneName.ToString(),
		*LocationTag.ToString(),
		bDestroyOnOverlap ? TEXT("True (世界任务触发消除)") : TEXT("False (个人任务永久保留)"));

	ZoneWidgetComp = FSDQ_ShowcaseFontUtils::ApplyChineseFont(
		ZoneTitleText,
		18.0f,
		EHorizTextAligment::EHTA_Center,
		EVerticalTextAligment::EVRTA_TextCenter,
		FVector2D(1100.0f, 300.0f),
		0.20f,
		FVector2D(0.5f, 0.5f),
		1040.0f,
		FText::FromString(TitleStr));
}
