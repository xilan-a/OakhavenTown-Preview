// Copyright @Xilan

#include "Actors/SDQ_ShowcaseBoothSign.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "Utils/SDQ_ShowcaseFontUtils.h"

ASDQ_ShowcaseBoothSign::ASDQ_ShowcaseBoothSign()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));

	BoardMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BoardMesh"));
	SetRootComponent(BoardMesh);
	if (CubeFinder.Succeeded()) BoardMesh->SetStaticMesh(CubeFinder.Object);
	BoardMesh->SetWorldScale3D(FVector(0.08f, 3.8f, 2.2f));
	BoardMesh->SetCollisionProfileName(TEXT("BlockAll"));

	SignText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("SignText"));
	SignText->SetupAttachment(BoardMesh);
	SignText->SetRelativeLocation(FVector(60.f, 0.f, 0.f));
	SignText->SetRelativeRotation(FRotator(0.f, 0.f, 0.f));
	SignText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	SignText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	SignText->SetWorldSize(12.f);
	SignText->SetTextRenderColor(FColor::White);
}

void ASDQ_ShowcaseBoothSign::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyVisualConfig();
}

void ASDQ_ShowcaseBoothSign::BeginPlay()
{
	Super::BeginPlay();
	ApplyVisualConfig();
}

void ASDQ_ShowcaseBoothSign::ApplyVisualConfig()
{
	if (HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject)) return;
	UWorld* World = GetWorld();
	if (!World) return;

	const FVector CurLoc = GetActorLocation();
	if (!FMath::IsNearlyEqual(CurLoc.Z, 125.f, 1.f)) SetActorLocation(FVector(CurLoc.X, CurLoc.Y, 125.f));
	if (BoardMesh) BoardMesh->SetWorldScale3D(FVector(0.08f, 3.8f, 2.2f));
	if (SignText) SignText->SetRelativeLocation(FVector(60.f, 0.f, 0.f));

	if (World->GetNetMode() == NM_DedicatedServer) return;

	if (BoardMesh) FSDQ_ShowcaseFontUtils::ApplyMeshColor(BoardMesh, FLinearColor(0.04f, 0.06f, 0.1f));
	SetSignContent(Title, Features, Steps, QAPoints);
}

void ASDQ_ShowcaseBoothSign::SetSignContent(
	const FString& InTitle,
	const FString& InFeatures,
	const FString& InSteps,
	const FString& InQAPoints)
{
	Title = InTitle;
	Features = InFeatures;
	Steps = InSteps;
	QAPoints = InQAPoints;

	if (!SignText) return;
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	SignText->SetRelativeLocation(FVector(60.f, 0.f, 0.f));

	FString FormattedText = FString::Printf(TEXT("=== %s ===\n"), *Title);
	if (!Features.IsEmpty()) FormattedText += FString::Printf(TEXT("【演示功能】\n%s\n"), *Features);
	if (!Steps.IsEmpty()) FormattedText += FString::Printf(TEXT("【操作指引】\n%s\n"), *Steps);
	if (!QAPoints.IsEmpty()) FormattedText += FString::Printf(TEXT("【QA 极限测试】\n%s"), *QAPoints);

	FSDQ_ShowcaseFontUtils::ApplyChineseFont(
		SignText,
		16.0f,
		EHorizTextAligment::EHTA_Center,
		EVerticalTextAligment::EVRTA_TextCenter,
		FVector2D(1680.0f, 920.0f),
		0.20f,
		FVector2D(0.5f, 0.5f),
		1600.0f,
		FText::FromString(FormattedText));
}
