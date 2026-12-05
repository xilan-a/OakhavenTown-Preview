// Copyright Epic Games, Inc. All Rights Reserved.

#include "Actors/HB_DemoSignboardActor.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"
#include "Framework/Application/SlateApplication.h"

AHB_DemoSignboardActor::AHB_DemoSignboardActor()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	RootComponent = SceneRoot;

	BaseMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BaseMeshComponent"));
	BaseMeshComponent->SetupAttachment(RootComponent);
	BaseMeshComponent->SetRelativeLocation(FVector(12.0f, 0.0f, 125.0f));
	BaseMeshComponent->SetRelativeScale3D(FVector(0.18f, 3.8f, 2.2f));
	BaseMeshComponent->SetCollisionProfileName(TEXT("BlockAll"));
	BaseMeshComponent->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);

	TitleTextComponent = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleTextComponent"));
	TitleTextComponent->SetupAttachment(RootComponent);
	TitleTextComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 180.0f));
	TitleTextComponent->SetRelativeRotation(FRotator(0.0f, 180.0f, 0.0f));
	TitleTextComponent->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	TitleTextComponent->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	TitleTextComponent->SetWorldSize(28.0f);
	TitleTextComponent->SetTextRenderColor(FColor(255, 215, 0));

	StepsTextComponent = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StepsTextComponent"));
	StepsTextComponent->SetupAttachment(RootComponent);
	StepsTextComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 135.0f));
	StepsTextComponent->SetRelativeRotation(FRotator(0.0f, 180.0f, 0.0f));
	StepsTextComponent->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	StepsTextComponent->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextTop);
	StepsTextComponent->SetWorldSize(12.0f);
	StepsTextComponent->SetTextRenderColor(FColor(230, 240, 255));

	ResultsTextComponent = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ResultsTextComponent"));
	ResultsTextComponent->SetupAttachment(RootComponent);
	ResultsTextComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 75.0f));
	ResultsTextComponent->SetRelativeRotation(FRotator(0.0f, 180.0f, 0.0f));
	ResultsTextComponent->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	ResultsTextComponent->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextTop);
	ResultsTextComponent->SetWorldSize(12.0f);
	ResultsTextComponent->SetTextRenderColor(FColor(120, 255, 140));

	ProximityTrigger = CreateDefaultSubobject<USphereComponent>(TEXT("ProximityTrigger"));
	ProximityTrigger->SetupAttachment(RootComponent);
	ProximityTrigger->SetSphereRadius(ProximityRadius);
	ProximityTrigger->SetCollisionProfileName(TEXT("Trigger"));
}

void AHB_DemoSignboardActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (BaseMeshComponent && !BaseMeshComponent->GetStaticMesh())
	{
		if (UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
		{
			BaseMeshComponent->SetStaticMesh(CubeMesh);
		}
	}
	if (BaseMeshComponent && !BaseMeshComponent->GetMaterial(0))
	{
		if (UMaterialInterface* BoardMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/HomelandBuilder/Art/Materials/MI_HB_Solid_Blue.MI_HB_Solid_Blue")))
		{
			BaseMeshComponent->SetMaterial(0, BoardMat);
		}
	}
	RefreshVisualDisplay();
}

void AHB_DemoSignboardActor::BeginPlay()
{
	Super::BeginPlay();

	RefreshVisualDisplay();

	if (ProximityTrigger)
	{
		ProximityTrigger->OnComponentBeginOverlap.AddUniqueDynamic(this, &AHB_DemoSignboardActor::OnProximityBeginOverlap);
		ProximityTrigger->OnComponentEndOverlap.AddUniqueDynamic(this, &AHB_DemoSignboardActor::OnProximityEndOverlap);
	}
}

void AHB_DemoSignboardActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ProximityTrigger)
	{
		ProximityTrigger->OnComponentBeginOverlap.RemoveDynamic(this, &AHB_DemoSignboardActor::OnProximityBeginOverlap);
		ProximityTrigger->OnComponentEndOverlap.RemoveDynamic(this, &AHB_DemoSignboardActor::OnProximityEndOverlap);
	}
	ToggleHUDDetailCard(false);
	Super::EndPlay(EndPlayReason);
}

void AHB_DemoSignboardActor::RefreshVisualDisplay()
{
	if (!TitleTextComponent || !StepsTextComponent || !ResultsTextComponent) return;

	const FString RawTitle = ZoneTitle.ToString();
	FString AsciiTitle = TEXT("[HOMELAND BUILDER QA ZONE]");
	FString AsciiSteps = TEXT("1. Walk Close or Press [F] for Full Chinese Guide\n2. Press [Tab] to Open QA Control Center");
	FString AsciiResults = TEXT("Expected: Full Interactive Verification");

	if (RawTitle.Contains(TEXT("0")))
	{
		AsciiTitle = TEXT("[ZONE 0: CENTRAL HUB & PICKUP]");
		AsciiSteps = TEXT("1. Press [Tab] for QA Control Center\n2. Aim at Crates & Press [F] to Pickup");
		AsciiResults = TEXT("Expected: Inventory & Capacity Limit Verified");
	}
	else if (RawTitle.Contains(TEXT("1")))
	{
		AsciiTitle = TEXT("[ZONE 1: VALIDATION, SLOPE & BUDGET]");
		AsciiSteps = TEXT("1. Press [F] on BuildStation or Press [B]\n2. Test Red/Green Ghost & Slope Pillars");
		AsciiResults = TEXT("Expected: Bounds, Collision & Budget Verified");
	}
	else if (RawTitle.Contains(TEXT("2")))
	{
		AsciiTitle = TEXT("[ZONE 2: 3D SNAP, CASCADE & CUTAWAY]");
		AsciiSteps = TEXT("1. Enter Build Mode [B] Inside House\n2. Demolish [X] Table to Test Cascade");
		AsciiResults = TEXT("Expected: Roof/Wall Cutaway & Socket Cascade");
	}
	else if (RawTitle.Contains(TEXT("3")))
	{
		AsciiTitle = TEXT("[ZONE 3: FARMING, WATERING & POTS]");
		AsciiSteps = TEXT("1. Equip Seed/Water/Fertilizer in [Tab]\n2. Press [F] on Soils & AdvanceDay Barrel");
		AsciiResults = TEXT("Expected: Plant, Water, Fertilize & Harvest");
	}
	else if (RawTitle.Contains(TEXT("4")))
	{
		AsciiTitle = TEXT("[ZONE 4: GREENHOUSE, TREES & SPREAD]");
		AsciiSteps = TEXT("1. Plant Outdoors vs Indoors (Greenhouse)\n2. Test Rain, Winter, Apple Tree & Pumpkin");
		AsciiResults = TEXT("Expected: Indoor Protection, Regrow & Wild Spawn");
	}
	else if (RawTitle.Contains(TEXT("5")))
	{
		AsciiTitle = TEXT("[ZONE 5: TEMPLATES & CONSTRUCTION]");
		AsciiSteps = TEXT("1. Press [F] on Template Parcel\n2. Place Order, Advance Day or Cancel");
		AsciiResults = TEXT("Expected: Resource Cost, Progress & Refund");
	}
	else if (RawTitle.Contains(TEXT("6")))
	{
		AsciiTitle = TEXT("[ZONE 6: SAVE/LOAD, ANTI-CHEAT & STRESS]");
		AsciiSteps = TEXT("1. Toggle Energy Beacon [F] & SaveAll\n2. Run Anti-Cheat & Corrupt Save Tests");
		AsciiResults = TEXT("Expected: Full State Restore & RPC Protection");
	}

	TitleTextComponent->SetText(FText::FromString(AsciiTitle));
	StepsTextComponent->SetText(FText::FromString(AsciiSteps));
	ResultsTextComponent->SetText(FText::FromString(AsciiResults));

	if (ProximityTrigger)
	{
		ProximityTrigger->SetSphereRadius(FMath::Max(450.0f, ProximityRadius));
	}
}

bool AHB_DemoSignboardActor::CanInteractWithTarget(APlayerController* PC, const FGameplayTag& HeldItemTag, FText& OutPromptText) const
{
	OutPromptText = NSLOCTEXT("HB_Demo", "SignboardPrompt", "查看展区详细说明");
	return true;
}

void AHB_DemoSignboardActor::ExecuteInteraction(APlayerController* PC, const FGameplayTag& HeldItemTag)
{
	ToggleHUDDetailCard(!bDetailWidgetVisible);
}

void AHB_DemoSignboardActor::NotifyHoverStateChanged(APlayerController* PC, bool bIsHovering, const FGameplayTag& HeldItemTag)
{
	// Optional visual feedback on hover
}

void AHB_DemoSignboardActor::ToggleHUDDetailCard(bool bShow)
{
	bDetailWidgetVisible = bShow;

	if (IsRunningDedicatedServer() || !FSlateApplication::IsInitialized()) return;

	UGameViewportClient* ViewportClient = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!ViewportClient && GEngine) ViewportClient = GEngine->GameViewport.Get();

	if (bShow)
	{
		if (!ViewportClient || HUDDetailWidget.IsValid()) return;

		FString StepsText;
		for (int32 i = 0; i < ExecutionSteps.Num(); ++i)
		{
			StepsText += FString::Printf(TEXT("%d. %s\n"), i + 1, *ExecutionSteps[i].ToString());
		}
		StepsText.TrimEndInline();

		FString ResultsText;
		for (int32 i = 0; i < ExpectedResults.Num(); ++i)
		{
			ResultsText += FString::Printf(TEXT("✔ %s\n"), *ExpectedResults[i].ToString());
		}
		ResultsText.TrimEndInline();

		HUDDetailWidget = SNew(SOverlay)
			+ SOverlay::Slot()
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Top)
			.Padding(FMargin(0.0f, 64.0f, 28.0f, 0.0f))
			[
				SNew(SBorder)
				.BorderImage(FCoreStyle::Get().GetBrush("ToolPanel.GroupBorder"))
				.BorderBackgroundColor(FLinearColor(0.015f, 0.02f, 0.04f, 0.94f))
				.Padding(FMargin(24.0f, 20.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 10.0f)
					[
						SNew(STextBlock)
						.Text(ZoneTitle)
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 22))
						.WrapTextAt(640.0f)
						.ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.1f, 1.0f))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 6.0f)
					[
						SNew(STextBlock)
						.Text(NSLOCTEXT("HB_Demo", "StepsHeader", "【执行步骤】"))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 17))
						.ColorAndOpacity(FLinearColor(0.65f, 0.85f, 1.0f, 1.0f))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 12.0f)
					[
						SNew(STextBlock)
						.Text(FText::FromString(StepsText))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
						.WrapTextAt(640.0f)
						.LineHeightPercentage(1.25f)
						.ColorAndOpacity(FLinearColor(0.94f, 0.97f, 1.0f, 1.0f))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.0f, 0.0f, 0.0f, 6.0f)
					[
						SNew(STextBlock)
						.Text(NSLOCTEXT("HB_Demo", "ResultsHeader", "【预期结果】"))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 17))
						.ColorAndOpacity(FLinearColor(0.5f, 1.0f, 0.62f, 1.0f))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Text(FText::FromString(ResultsText))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 15))
						.WrapTextAt(640.0f)
						.LineHeightPercentage(1.25f)
						.ColorAndOpacity(FLinearColor(0.86f, 1.0f, 0.90f, 1.0f))
					]
				]
			];

		BoundViewportClient = ViewportClient;
		ViewportClient->AddViewportWidgetContent(HUDDetailWidget.ToSharedRef(), 40);
	}
	else
	{
		if (!HUDDetailWidget.IsValid()) return;

		if (UGameViewportClient* CachedViewport = BoundViewportClient.Get())
		{
			CachedViewport->RemoveViewportWidgetContent(HUDDetailWidget.ToSharedRef());
		}
		else if (ViewportClient)
		{
			ViewportClient->RemoveViewportWidgetContent(HUDDetailWidget.ToSharedRef());
		}
		BoundViewportClient.Reset();
		HUDDetailWidget.Reset();
	}
}

void AHB_DemoSignboardActor::OnProximityBeginOverlap(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (!OtherActor || !OtherActor->IsA<APawn>()) return;
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsLocallyControlled()) return;

	ToggleHUDDetailCard(true);
}

void AHB_DemoSignboardActor::OnProximityEndOverlap(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	if (!OtherActor || !OtherActor->IsA<APawn>()) return;
	APawn* Pawn = Cast<APawn>(OtherActor);
	if (!Pawn || !Pawn->IsLocallyControlled()) return;

	ToggleHUDDetailCard(false);
}
