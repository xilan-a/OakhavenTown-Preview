// Copyright Cooker Team. All Rights Reserved.

#include "Actors/MNA_LevelTestActors.h"
#include "Framework/MNA_LevelGameState.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Moderation/MNA_ChatModerationLibrary.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Solvers/MNA_NetDiagnosticsLibrary.h"
#include "Subsystems/MNA_IdentitySubsystem.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "Styling/CoreStyle.h"
#include "UObject/ConstructorHelpers.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace MNA_TestActorVisuals
{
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

	static UMaterialInterface* ResolveTintedBaseMaterial()
	{
		static TWeakObjectPtr<UMaterialInterface> CachedBaseMat;
		if (!CachedBaseMat.IsValid())
		{
			CachedBaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
			if (!CachedBaseMat.IsValid())
			{
				CachedBaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial"));
			}
			if (!CachedBaseMat.IsValid())
			{
				CachedBaseMat = UMaterial::GetDefaultMaterial(MD_Surface);
			}
		}
		return CachedBaseMat.Get();
	}

	static void ApplyMeshTint(UStaticMeshComponent* MeshComp, const FLinearColor& Color, bool bSkipIfHidden = false)
	{
		if (!MeshComp || IsRunningDedicatedServer()) return;
		if (bSkipIfHidden && (!MeshComp->IsVisible() || MeshComp->bHiddenInGame)) return;

		UMaterialInterface* BaseMat = ResolveTintedBaseMaterial();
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

	static void SetMeshActive(UStaticMeshComponent* MeshComp, bool bVisible)
	{
		if (!MeshComp) return;
		if (MeshComp->IsVisible() != bVisible) MeshComp->SetVisibility(bVisible, true);
		if (MeshComp->bHiddenInGame != !bVisible) MeshComp->SetHiddenInGame(!bVisible);
	}
}

// ============================================================================
// UMNA_LevelWorldWidgetComponent
// ============================================================================

UMNA_LevelWorldWidgetComponent::UMNA_LevelWorldWidgetComponent()
{
	SetWidgetSpace(EWidgetSpace::World);
	SetWidgetClass(nullptr);
	SetTwoSided(false);
	SetDrawSize(FVector2D(760.0f, 320.0f));
	SetRelativeScale3D(FVector(1.0f, 0.30f, 0.30f));
	SetBlendMode(EWidgetBlendMode::Transparent);
	SetBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.0f));
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCastShadow(false);
	bReceiveHardwareInput = false;
	SetTickWhenOffscreen(false);
}

void UMNA_LevelWorldWidgetComponent::OnRegister()
{
	Super::OnRegister();
	if (IsRunningDedicatedServer()) return;
	EnsureSlateCardBuilt();
	bHasAppliedInitialContent = false;
	ApplyCachedTextAndColors();
}

void UMNA_LevelWorldWidgetComponent::OnUnregister()
{
	OuterBorder.Reset();
	AccentBarBorder.Reset();
	TitleSlateText.Reset();
	BodySlateText.Reset();
	StatusSlateText.Reset();
	bHasAppliedInitialContent = false;
	Super::OnUnregister();
}

void UMNA_LevelWorldWidgetComponent::ConfigureCard(
	FIntPoint InDrawSize,
	float InWorldScale,
	bool bInTwoSided,
	float InWrapWidth,
	int32 InTitleFontSize,
	int32 InBodyFontSize,
	int32 InStatusFontSize,
	bool bInShowDivider,
	ETextJustify::Type InBodyJustification)
{
	SetDrawSize(FVector2D(static_cast<float>(InDrawSize.X), static_cast<float>(InDrawSize.Y)));
	SetRelativeScale3D(FVector(1.0f, InWorldScale, InWorldScale));
	SetTwoSided(bInTwoSided);
	CustomWrapWidth = InWrapWidth;
	TitleFontSize = InTitleFontSize;
	BodyFontSize = InBodyFontSize;
	StatusFontSize = InStatusFontSize;
	bShowAccentBar = bInShowDivider;
	BodyJustification = InBodyJustification;

	OuterBorder.Reset();
	AccentBarBorder.Reset();
	TitleSlateText.Reset();
	BodySlateText.Reset();
	StatusSlateText.Reset();
	bHasAppliedInitialContent = false;

	if (IsRegistered() && !IsRunningDedicatedServer())
	{
		EnsureSlateCardBuilt();
		ApplyCachedTextAndColors();
	}
}

void UMNA_LevelWorldWidgetComponent::SetCardContent(
	const FString& InTitle,
	const FString& InBody,
	const FString& InStatus,
	const FLinearColor& InAccentColor,
	const FLinearColor& InStatusColor)
{
	const bool bUnchanged = bHasAppliedInitialContent &&
		CachedTitle == InTitle &&
		CachedBody == InBody &&
		CachedStatus == InStatus &&
		CachedAccentColor.Equals(InAccentColor, 0.001f) &&
		CachedStatusColor.Equals(InStatusColor, 0.001f);
	if (bUnchanged) return;

	CachedTitle = InTitle;
	CachedBody = InBody;
	CachedStatus = InStatus;
	CachedAccentColor = InAccentColor;
	CachedStatusColor = InStatusColor;
	if (IsRunningDedicatedServer()) return;

	EnsureSlateCardBuilt();
	ApplyCachedTextAndColors();
}

void UMNA_LevelWorldWidgetComponent::SetTitleText(const FString& InTitle)
{
	if (bHasAppliedInitialContent && CachedTitle == InTitle) return;
	CachedTitle = InTitle;
	if (IsRunningDedicatedServer()) return;

	EnsureSlateCardBuilt();
	ApplyCachedTextAndColors();
}

void UMNA_LevelWorldWidgetComponent::SetBodyText(const FString& InBody)
{
	if (bHasAppliedInitialContent && CachedBody == InBody) return;
	CachedBody = InBody;
	if (IsRunningDedicatedServer()) return;

	EnsureSlateCardBuilt();
	ApplyCachedTextAndColors();
}

void UMNA_LevelWorldWidgetComponent::SetStatusText(const FString& InStatus, const FLinearColor& InStatusColor)
{
	if (bHasAppliedInitialContent && CachedStatus == InStatus && CachedStatusColor.Equals(InStatusColor, 0.001f)) return;
	CachedStatus = InStatus;
	CachedStatusColor = InStatusColor;
	if (IsRunningDedicatedServer()) return;

	EnsureSlateCardBuilt();
	ApplyCachedTextAndColors();
}

void UMNA_LevelWorldWidgetComponent::SetCardAccentColor(const FLinearColor& InAccentColor)
{
	if (bHasAppliedInitialContent && CachedAccentColor.Equals(InAccentColor, 0.001f)) return;
	CachedAccentColor = InAccentColor;
	if (IsRunningDedicatedServer()) return;

	EnsureSlateCardBuilt();
	ApplyCachedTextAndColors();
}

void UMNA_LevelWorldWidgetComponent::FaceLocalPlayerCamera()
{
	if (IsRunningDedicatedServer()) return;
	const UWorld* World = GetWorld();
	if (!World) return;

	APlayerController* LocalPC = MNA_TestActorVisuals::ResolveSafeLocalPlayerController(World);
	if (!LocalPC) return;

	FVector CamLoc;
	FRotator CamRot;
	LocalPC->GetPlayerViewPoint(CamLoc, CamRot);
	const FVector ToCam = (CamLoc - GetComponentLocation()).GetSafeNormal2D();
	if (ToCam.IsNearlyZero()) return;

	const FRotator DesiredRot = ToCam.Rotation();
	if (!GetComponentRotation().Equals(DesiredRot, 0.25f))
	{
		SetWorldRotation(DesiredRot);
	}
}

void UMNA_LevelWorldWidgetComponent::EnsureSlateCardBuilt()
{
	if (OuterBorder.IsValid() || IsRunningDedicatedServer()) return;
	if (!FSlateApplication::IsInitialized()) return;

	const float WrapAt = (CustomWrapWidth > 0.0f)
		? CustomWrapWidth
		: FMath::Max(160.0f, GetDrawSize().X - 64.0f);

	TSharedRef<SVerticalBox> CardVBox = SNew(SVerticalBox);

	if (bShowAccentBar)
	{
		CardVBox->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
			[
				SNew(SBox)
				.HeightOverride(7.0f)
				[
					SAssignNew(AccentBarBorder, SBorder)
					.BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
					.BorderBackgroundColor(CachedAccentColor)
				]
			];
	}

	if (TitleFontSize > 0)
	{
		CardVBox->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
			[
				SAssignNew(TitleSlateText, STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", TitleFontSize))
				.ColorAndOpacity(FLinearColor(1.0f, 0.92f, 0.36f, 1.0f))
				.Justification(ETextJustify::Center)
				.AutoWrapText(true)
				.WrapTextAt(WrapAt)
			];
	}

	if (BodyFontSize > 0)
	{
		CardVBox->AddSlot()
			.AutoHeight()
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 10.0f))
			[
				SAssignNew(BodySlateText, STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Regular", BodyFontSize))
				.ColorAndOpacity(FLinearColor(0.92f, 0.96f, 1.0f, 1.0f))
				.Justification(BodyJustification)
				.AutoWrapText(true)
				.WrapTextAt(WrapAt)
			];
	}

	if (StatusFontSize > 0)
	{
		CardVBox->AddSlot()
			.AutoHeight()
			[
				SAssignNew(StatusSlateText, STextBlock)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", StatusFontSize))
				.ColorAndOpacity(CachedStatusColor)
				.Justification(ETextJustify::Center)
				.AutoWrapText(true)
				.WrapTextAt(WrapAt)
			];
	}

	SAssignNew(OuterBorder, SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("GenericWhiteBox"))
		.BorderBackgroundColor(FLinearColor(0.02f, 0.04f, 0.09f, 0.94f))
		.Padding(FMargin(26.0f, 18.0f))
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Center)
		[
			CardVBox
		];

	SetSlateWidget(OuterBorder);
}

void UMNA_LevelWorldWidgetComponent::ApplyCachedTextAndColors()
{
	if (AccentBarBorder.IsValid())
	{
		AccentBarBorder->SetBorderBackgroundColor(CachedAccentColor);
	}
	if (TitleSlateText.IsValid())
	{
		TitleSlateText->SetText(FText::FromString(CachedTitle));
		TitleSlateText->SetVisibility(CachedTitle.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
	}
	if (BodySlateText.IsValid())
	{
		BodySlateText->SetText(FText::FromString(CachedBody));
		BodySlateText->SetVisibility(CachedBody.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
	}
	if (StatusSlateText.IsValid())
	{
		StatusSlateText->SetText(FText::FromString(CachedStatus));
		StatusSlateText->SetColorAndOpacity(CachedStatusColor);
		StatusSlateText->SetVisibility(CachedStatus.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible);
	}
	bHasAppliedInitialContent = true;
	if (IsRegistered() && GetWorld() && !IsRunningDedicatedServer()) RequestRedraw();
}

// ============================================================================
// AMNA_LevelTintedBlock
// ============================================================================

AMNA_LevelTintedBlock::AMNA_LevelTintedBlock()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	BoxMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BoxMesh"));
	SetRootComponent(BoxMesh);
	BoxMesh->SetMobility(EComponentMobility::Movable);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded()) BoxMesh->SetStaticMesh(CubeFinder.Object);

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (MatFinder.Succeeded()) BoxMesh->SetMaterial(0, MatFinder.Object);
}

void AMNA_LevelTintedBlock::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMNA_LevelTintedBlock, ReplicatedBlockConfig);
}

void AMNA_LevelTintedBlock::SyncRepConfigFromFields()
{
	ReplicatedBlockConfig.BoxScale3D = BoxScale3D;
	ReplicatedBlockConfig.BlockColor = BlockColor;
	ReplicatedBlockConfig.bEnableBlockCollision = bEnableBlockCollision;
}

void AMNA_LevelTintedBlock::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SyncRepConfigFromFields();
	ApplyBlockVisuals();
}

void AMNA_LevelTintedBlock::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority()) SyncRepConfigFromFields();
	ApplyBlockVisuals();
}

void AMNA_LevelTintedBlock::ConfigureBlock(const FVector& InScale3D, const FLinearColor& InColor, bool bInEnableCollision)
{
	BoxScale3D = InScale3D;
	BlockColor = InColor;
	bEnableBlockCollision = bInEnableCollision;
	SyncRepConfigFromFields();
	ApplyBlockVisuals();
}

void AMNA_LevelTintedBlock::OnRep_BlockConfig()
{
	BoxScale3D = ReplicatedBlockConfig.BoxScale3D;
	BlockColor = ReplicatedBlockConfig.BlockColor;
	bEnableBlockCollision = ReplicatedBlockConfig.bEnableBlockCollision;
	ApplyBlockVisuals();
}

void AMNA_LevelTintedBlock::ApplyBlockVisuals()
{
	if (!BoxMesh) return;
	BoxMesh->SetWorldScale3D(BoxScale3D);
	BoxMesh->SetCollisionEnabled(bEnableBlockCollision ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	MNA_TestActorVisuals::ApplyMeshTint(BoxMesh, BlockColor);
}

// ============================================================================
// AMNA_LevelWorldBanner
// ============================================================================

AMNA_LevelWorldBanner::AMNA_LevelWorldBanner()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	BannerCardComp = CreateDefaultSubobject<UMNA_LevelWorldWidgetComponent>(TEXT("BannerCardComp"));
	BannerCardComp->SetupAttachment(SceneRoot);
	BannerCardComp->ConfigureCard(FIntPoint(880, 220), 0.34f, true, 800.0f, 24, 19, 18, true, ETextJustify::Center);
	AppliedBannerWorldScale = 0.34f;
}

void AMNA_LevelWorldBanner::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMNA_LevelWorldBanner, ReplicatedBannerConfig);
}

void AMNA_LevelWorldBanner::SyncRepConfigFromFields()
{
	ReplicatedBannerConfig.BannerTitle = BannerTitle;
	ReplicatedBannerConfig.BannerSubtitle = BannerSubtitle;
	ReplicatedBannerConfig.BannerFooter = BannerFooter;
	ReplicatedBannerConfig.AccentColor = AccentColor;
	ReplicatedBannerConfig.BannerWorldScale = BannerWorldScale;
}

void AMNA_LevelWorldBanner::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SyncRepConfigFromFields();
	ApplyBannerVisuals();
}

void AMNA_LevelWorldBanner::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority()) SyncRepConfigFromFields();
	ApplyBannerVisuals();
}

void AMNA_LevelWorldBanner::ConfigureBanner(
	const FString& InTitle,
	const FString& InSubtitle,
	const FString& InFooter,
	const FLinearColor& InAccentColor,
	float InWorldScale)
{
	BannerTitle = InTitle;
	BannerSubtitle = InSubtitle;
	BannerFooter = InFooter;
	AccentColor = InAccentColor;
	BannerWorldScale = InWorldScale;
	SyncRepConfigFromFields();
	ApplyBannerVisuals();
}

void AMNA_LevelWorldBanner::OnRep_BannerConfig()
{
	BannerTitle = ReplicatedBannerConfig.BannerTitle;
	BannerSubtitle = ReplicatedBannerConfig.BannerSubtitle;
	BannerFooter = ReplicatedBannerConfig.BannerFooter;
	AccentColor = ReplicatedBannerConfig.AccentColor;
	BannerWorldScale = ReplicatedBannerConfig.BannerWorldScale;
	ApplyBannerVisuals();
}

void AMNA_LevelWorldBanner::ApplyBannerVisuals()
{
	if (!BannerCardComp) return;
	if (!FMath::IsNearlyEqual(AppliedBannerWorldScale, BannerWorldScale, 0.001f))
	{
		BannerCardComp->ConfigureCard(FIntPoint(880, 220), BannerWorldScale, true, 800.0f, 24, 19, 18, true, ETextJustify::Center);
		AppliedBannerWorldScale = BannerWorldScale;
	}
	BannerCardComp->SetCardContent(BannerTitle, BannerSubtitle, BannerFooter, AccentColor, AccentColor);
}

// ============================================================================
// AMNA_LevelSignboard
// ============================================================================

AMNA_LevelSignboard::AMNA_LevelSignboard()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	LeftPillarMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LeftPillarMesh"));
	LeftPillarMesh->SetupAttachment(SceneRoot);
	LeftPillarMesh->SetRelativeLocation(FVector(0.0f, -310.0f, 180.0f));
	LeftPillarMesh->SetRelativeScale3D(FVector(0.16f, 0.16f, 3.6f));
	if (CylinderFinder.Succeeded()) LeftPillarMesh->SetStaticMesh(CylinderFinder.Object);
	if (MatFinder.Succeeded()) LeftPillarMesh->SetMaterial(0, MatFinder.Object);

	RightPillarMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RightPillarMesh"));
	RightPillarMesh->SetupAttachment(SceneRoot);
	RightPillarMesh->SetRelativeLocation(FVector(0.0f, 310.0f, 180.0f));
	RightPillarMesh->SetRelativeScale3D(FVector(0.16f, 0.16f, 3.6f));
	if (CylinderFinder.Succeeded()) RightPillarMesh->SetStaticMesh(CylinderFinder.Object);
	if (MatFinder.Succeeded()) RightPillarMesh->SetMaterial(0, MatFinder.Object);

	BoardPanelMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BoardPanelMesh"));
	BoardPanelMesh->SetupAttachment(SceneRoot);
	BoardPanelMesh->SetRelativeLocation(FVector(6.0f, 0.0f, 225.0f));
	BoardPanelMesh->SetRelativeScale3D(FVector(0.18f, 6.8f, 3.7f));
	if (CubeFinder.Succeeded()) BoardPanelMesh->SetStaticMesh(CubeFinder.Object);
	if (MatFinder.Succeeded()) BoardPanelMesh->SetMaterial(0, MatFinder.Object);

	HeaderTrimMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeaderTrimMesh"));
	HeaderTrimMesh->SetupAttachment(SceneRoot);
	HeaderTrimMesh->SetRelativeLocation(FVector(10.0f, 0.0f, 412.0f));
	HeaderTrimMesh->SetRelativeScale3D(FVector(0.24f, 6.9f, 0.28f));
	if (CubeFinder.Succeeded()) HeaderTrimMesh->SetStaticMesh(CubeFinder.Object);
	if (MatFinder.Succeeded()) HeaderTrimMesh->SetMaterial(0, MatFinder.Object);

	SignboardCardComp = CreateDefaultSubobject<UMNA_LevelWorldWidgetComponent>(TEXT("SignboardCardComp"));
	SignboardCardComp->SetupAttachment(SceneRoot);
	SignboardCardComp->SetRelativeLocation(FVector(18.0f, 0.0f, 222.0f));
	SignboardCardComp->ConfigureCard(FIntPoint(1240, 680), 0.52f, false, 1150.0f, 26, 19, 18, true, ETextJustify::Left);
}

void AMNA_LevelSignboard::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMNA_LevelSignboard, ReplicatedSignboardConfig);
}

void AMNA_LevelSignboard::SyncRepConfigFromFields()
{
	ReplicatedSignboardConfig.ZoneIndex = ZoneIndex;
	ReplicatedSignboardConfig.SignboardTitle = SignboardTitle;
	ReplicatedSignboardConfig.StaticDescription = StaticDescription;
	ReplicatedSignboardConfig.AccentColor = AccentColor;
}

void AMNA_LevelSignboard::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SyncRepConfigFromFields();
	ApplySignboardVisuals();
}

void AMNA_LevelSignboard::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority()) SyncRepConfigFromFields();
	if (IsRunningDedicatedServer())
	{
		SetActorTickEnabled(false);
		return;
	}
	ApplySignboardVisuals();
}

void AMNA_LevelSignboard::ConfigureSignboard(
	int32 InZoneIndex,
	const FString& InTitle,
	const FString& InStaticDescription,
	const FLinearColor& InAccentColor)
{
	ZoneIndex = InZoneIndex;
	SignboardTitle = InTitle;
	StaticDescription = InStaticDescription;
	AccentColor = InAccentColor;
	SyncRepConfigFromFields();
	ApplySignboardVisuals();
}

void AMNA_LevelSignboard::OnRep_SignboardConfig()
{
	ZoneIndex = ReplicatedSignboardConfig.ZoneIndex;
	SignboardTitle = ReplicatedSignboardConfig.SignboardTitle;
	StaticDescription = ReplicatedSignboardConfig.StaticDescription;
	AccentColor = ReplicatedSignboardConfig.AccentColor;
	ApplySignboardVisuals();
}

void AMNA_LevelSignboard::ApplySignboardVisuals()
{
	if (IsRunningDedicatedServer()) return;
	if (SignboardCardComp)
	{
		SignboardCardComp->SetCardAccentColor(AccentColor);
		SignboardCardComp->SetTitleText(SignboardTitle);
		SignboardCardComp->SetBodyText(StaticDescription);
	}

	MNA_TestActorVisuals::ApplyMeshTint(LeftPillarMesh, FLinearColor(0.12f, 0.16f, 0.22f, 1.0f));
	MNA_TestActorVisuals::ApplyMeshTint(RightPillarMesh, FLinearColor(0.12f, 0.16f, 0.22f, 1.0f));
	MNA_TestActorVisuals::ApplyMeshTint(BoardPanelMesh, FLinearColor(0.03f, 0.05f, 0.09f, 1.0f));
	MNA_TestActorVisuals::ApplyMeshTint(HeaderTrimMesh, AccentColor);
	LastTelemetryStatusText.Reset();
	RefreshLiveTelemetryText();
}

void AMNA_LevelSignboard::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (IsRunningDedicatedServer()) return;

	TelemetryRefreshTimer += FMath::Max(DeltaSeconds, 0.016f);
	if (TelemetryRefreshTimer >= 0.35f)
	{
		TelemetryRefreshTimer = 0.0f;
		RefreshLiveTelemetryText();
	}
}

void AMNA_LevelSignboard::RefreshLiveTelemetryText()
{
	if (!SignboardCardComp || !GetWorld() || IsRunningDedicatedServer()) return;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(this);
	UMNA_IdentitySubsystem* IdentitySub = UMNA_IdentitySubsystem::Get(this);

	const int32 OnlinePlayers = GetWorld()->GetGameState() ? GetWorld()->GetGameState()->PlayerArray.Num() : 0;
	FString LiveText;

	switch (ZoneIndex)
	{
	case 0:
		LiveText = FString::Printf(
			TEXT("【当前联机状态】真实在线窗口数：%d 个  |  随时按 [C] 打开全屏参数设置中心，按 [L] 打开准备大厅"),
			OnlinePlayers);
		break;

	case 1:
	{
		const FString LocalGuid = IdentitySub ? IdentitySub->GetContextualLocalPermanentGuid() : FString();
		const int32 InstIdx = IdentitySub ? IdentitySub->ResolveActiveInstanceIndex() : 0;
		const FString ShortGuid = UMNA_IdentityLibrary::FormatShortStableId(LocalGuid, 8);
		LiveText = FString::Printf(
			TEXT("【本站实时状态】在线窗口：%d 个  |  本窗口短 ID：#%s (实例 #%d)  |  按住 [Tab] 对比各窗口身份与延迟"),
			OnlinePlayers,
			*ShortGuid,
			InstIdx);
		break;
	}

	case 2:
	{
		const bool bAllReady = LobbyState ? LobbyState->AreAllLobbyPlayersReady() : false;
		const int32 Countdown = LobbyState ? LobbyState->GetRemainingCountdownSeconds() : 0;
		const FString HostShort = (LobbyState && !LobbyState->GetHostStableId().IsEmpty())
			? UMNA_IdentityLibrary::FormatShortStableId(LobbyState->GetHostStableId(), 8)
			: TEXT("无");
		const int32 BanCount = LobbyState ? LobbyState->GetHostBanRecords().Num() : 0;
		const bool bRoomLocked = LobbyState ? LobbyState->GetRoomBaseSettings().bRoomLocked : false;
		LiveText = FString::Printf(
			TEXT("【本站实时状态】在线：%d 人  |  全员准备：%s  |  倒计时：%d 秒  |  房主：#%s  |  房间锁定：%s  |  拉黑人数：%d（按 [H] 打开房主管控）"),
			OnlinePlayers,
			bAllReady ? TEXT("是") : TEXT("否"),
			Countdown,
			*HostShort,
			bRoomLocked ? TEXT("已锁定") : TEXT("开放"),
			BanCount);
		break;
	}

	case 3:
	{
		const int32 GraceCount = LobbyState ? LobbyState->GetDisconnectedPawnRecords().Num() : 0;
		FString GraceDetail = TEXT("暂无断线保留角色（请让客户端窗口 2 走上黄色站台测试）");
		if (LobbyState && GraceCount > 0)
		{
			const FMNA_DisconnectedPawnRecord& Rec = LobbyState->GetDisconnectedPawnRecords()[0];
			const int32 RemainingGrace = LobbyState->GetRecordRemainingGraceSeconds(Rec);
			GraceDetail = FString::Printf(
				TEXT("%s (#%s) 原地保留中，剩余宽限 %d 秒"),
				*Rec.PlayerNickname,
				*UMNA_IdentityLibrary::FormatShortStableId(Rec.StablePlayerId, 8),
				RemainingGrace);
		}
		LiveText = FString::Printf(
			TEXT("【本站实时状态】断线原地保留角色数：%d 个  |  %s"),
			GraceCount,
			*GraceDetail);
		break;
	}

	case 4:
	{
		const int32 PingCount = LobbyState ? LobbyState->GetActiveWorldPings().Num() : 0;
		const bool bMandatoryActive = LobbyState ? LobbyState->IsMandatoryVoteActive() : false;
		const bool bWorldPaused = LobbyState ? LobbyState->IsWorldPausedByMandatoryVote() : false;
		FString VoteStatus = TEXT("无进行中投票（风车正常旋转中）");
		if (LobbyState && LobbyState->IsVoteInProgress())
		{
			const FMNA_VoteSessionState& Vote = LobbyState->GetActiveVoteSession();
			const int32 LiveVoteRem = LobbyState->GetVoteRemainingSeconds();
			VoteStatus = bMandatoryActive
				? FString::Printf(
					TEXT("【强制暂停投票中 | 世界时间暂停=%s】赞成 %d / 反对 %d / 需 %d 人"),
					bWorldPaused ? TEXT("是") : TEXT("否"),
					Vote.YesVoterIds.Num(),
					Vote.NoVoterIds.Num(),
					Vote.RequiredVoterCount)
				: FString::Printf(
					TEXT("【常规限时投票中 | 剩余 %d 秒】赞成 %d / 反对 %d（按 F8/F9 表决）"),
					LiveVoteRem,
					Vote.YesVoterIds.Num(),
					Vote.NoVoterIds.Num());
		}
		LiveText = FString::Printf(
			TEXT("【本站实时状态】活跃 3D 标点：%d/%d  |  %s"),
			PingCount,
			Config.MaxActiveWorldPings,
			*VoteStatus);
		break;
	}

	case 5:
	{
		const int32 MsgCount = ChatState ? ChatState->GetChatHistory().Num() : 0;
		LiveText = FString::Printf(
			TEXT("【本站实时状态】聊天历史：%d/%d  |  敏感词：%s  |  字符白名单：%s  |  禁外链：%s  |  防刷屏禁言：%s"),
			MsgCount,
			Config.MaxChatHistoryCapacity,
			Config.bEnableProfanityFilter ? (Config.bRejectMessagesWithSensitiveWords ? TEXT("直接拒发") : TEXT("精准打码")) : TEXT("已关"),
			Config.bEnableCharsetWhitelist ? TEXT("仅中英Emoji") : TEXT("不限"),
			Config.bBlockChatUrls ? TEXT("开启") : TEXT("关闭"),
			Config.bEnableSpamAutoMute ? TEXT("开启") : TEXT("关闭"));
		break;
	}

	case 6:
	{
		const int32 LexiconWords = UMNA_ChatModerationLibrary::GetLoadedSensitiveWordCount();
		const FString HostShort = (LobbyState && !LobbyState->GetHostStableId().IsEmpty())
			? UMNA_IdentityLibrary::FormatShortStableId(LobbyState->GetHostStableId(), 8)
			: TEXT("无");
		const int32 BanCount = LobbyState ? LobbyState->GetHostBanRecords().Num() : 0;
		const bool bRoomLocked = LobbyState ? LobbyState->GetRoomBaseSettings().bRoomLocked : false;
		LiveText = FString::Printf(
			TEXT("【后1站实时遥测】已加载词库：%d 词  |  敏感词:%s  白名单:%s  禁URL:%s  |  房主:#%s  锁房:%s  黑名单:%d"),
			LexiconWords,
			Config.bEnableProfanityFilter ? TEXT("开") : TEXT("关"),
			Config.bEnableCharsetWhitelist ? TEXT("开") : TEXT("关"),
			Config.bBlockChatUrls ? TEXT("开") : TEXT("关"),
			*HostShort,
			bRoomLocked ? TEXT("是") : TEXT("否"),
			BanCount);
		break;
	}

	case 7:
	{
		const int32 PingCount = LobbyState ? LobbyState->GetActiveWorldPings().Num() : 0;
		const float CurScale = Config.ResolveWorldPingStyle(EMNA_PingType::Location).BeaconScale;
		LiveText = FString::Printf(
			TEXT("【后2站实时遥测】活跃 3D 标点：%d/%d  |  核心实体:%s  离屏箭头:%s  V键轮盘:%s  |  当前信标缩放：%.2fx"),
			PingCount,
			Config.MaxActiveWorldPings,
			Config.bAutoSpawnWorldPingActors ? TEXT("开") : TEXT("关"),
			Config.bEnableWorldPingOffScreenIndicator ? TEXT("开") : TEXT("关"),
			Config.bEnableWorldPingRadialWheel ? TEXT("开") : TEXT("关"),
			CurScale);
		break;
	}

	case 8:
	{
		const int32 GraceCount = LobbyState ? LobbyState->GetDisconnectedPawnRecords().Num() : 0;
		FString GraceSummary = TEXT("无待重连角色");
		if (LobbyState && GraceCount > 0)
		{
			const FMNA_DisconnectedPawnRecord& Rec = LobbyState->GetDisconnectedPawnRecords()[0];
			GraceSummary = FString::Printf(
				TEXT("%s 剩余 %ds"),
				*Rec.PlayerNickname,
				LobbyState->GetRecordRemainingGraceSeconds(Rec));
		}
		LiveText = FString::Printf(
			TEXT("【后3站实时遥测】状态快照移交:%s  SaveGame自动序列化:%s  |  保留中断线角色：%d（%s）"),
			Config.bEnableReconnectGameplaySnapshot ? TEXT("开") : TEXT("关"),
			Config.bAutoSerializePlayerStateOnReconnect ? TEXT("开") : TEXT("关"),
			GraceCount,
			*GraceSummary);
		break;
	}

	case 9:
	default:
	{
		const int32 WaitingSpec = LobbyState ? LobbyState->GetWaitingSpectatorCount() : 0;
		const bool bInGamePhase = (LobbyState && LobbyState->GetLobbyPhase() == EMNA_LobbyPhase::InGame);
		const AMNA_LevelGameState* LevelGS = GetWorld()->GetGameState<AMNA_LevelGameState>();
		const EMNA_NetSimPreset ActivePreset = LevelGS
			? LevelGS->GetShowcaseNetSimPreset()
			: UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(this);
		LiveText = FString::Printf(
			TEXT("【后4站实时遥测】阶段:%s  晚加入观战:%s  待部署:%d人  |  当前弱网预设：%s"),
			bInGamePhase ? TEXT("InGame") : TEXT("Lobby"),
			Config.bHoldLateJoinersInSpectator ? TEXT("开") : TEXT("关"),
			WaitingSpec,
			*UMNA_NetDiagnosticsLibrary::GetNetSimulationPresetDisplayName(ActivePreset));
		break;
	}
	}

	if (LiveText == LastTelemetryStatusText) return;
	LastTelemetryStatusText = LiveText;
	SignboardCardComp->SetStatusText(LiveText, FLinearColor(0.40f, 1.0f, 0.68f, 1.0f));
}

// ============================================================================
// AMNA_LevelActionConsole
// ============================================================================

AMNA_LevelActionConsole::AMNA_LevelActionConsole()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	BaseStandMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BaseStandMesh"));
	BaseStandMesh->SetupAttachment(SceneRoot);
	BaseStandMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 46.0f));
	BaseStandMesh->SetRelativeScale3D(FVector(0.56f, 0.72f, 0.92f));
	if (CylinderFinder.Succeeded()) BaseStandMesh->SetStaticMesh(CylinderFinder.Object);
	if (MatFinder.Succeeded()) BaseStandMesh->SetMaterial(0, MatFinder.Object);

	ConsoleTopMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ConsoleTopMesh"));
	ConsoleTopMesh->SetupAttachment(SceneRoot);
	ConsoleTopMesh->SetRelativeLocation(FVector(6.0f, 0.0f, 98.0f));
	ConsoleTopMesh->SetRelativeRotation(FRotator(18.0f, 0.0f, 0.0f));
	ConsoleTopMesh->SetRelativeScale3D(FVector(0.68f, 0.96f, 0.14f));
	if (CubeFinder.Succeeded()) ConsoleTopMesh->SetStaticMesh(CubeFinder.Object);
	if (MatFinder.Succeeded()) ConsoleTopMesh->SetMaterial(0, MatFinder.Object);

	StatusLightMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StatusLightMesh"));
	StatusLightMesh->SetupAttachment(SceneRoot);
	StatusLightMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 122.0f));
	StatusLightMesh->SetRelativeScale3D(FVector(0.28f, 0.28f, 0.28f));
	StatusLightMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (SphereFinder.Succeeded()) StatusLightMesh->SetStaticMesh(SphereFinder.Object);
	if (MatFinder.Succeeded()) StatusLightMesh->SetMaterial(0, MatFinder.Object);

	ConsoleCardComp = CreateDefaultSubobject<UMNA_LevelWorldWidgetComponent>(TEXT("ConsoleCardComp"));
	ConsoleCardComp->SetupAttachment(SceneRoot);
	ConsoleCardComp->SetRelativeLocation(FVector(10.0f, 0.0f, 198.0f));
	ConsoleCardComp->ConfigureCard(FIntPoint(780, 290), 0.28f, false, 710.0f, 23, 18, 17, true, ETextJustify::Center);
}

void AMNA_LevelActionConsole::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMNA_LevelActionConsole, ReplicatedConsoleConfig);
	DOREPLIFETIME(AMNA_LevelActionConsole, ReplicatedExecutionState);
}

void AMNA_LevelActionConsole::SyncRepConfigFromFields()
{
	ReplicatedConsoleConfig.StationIndex = StationIndex;
	ReplicatedConsoleConfig.ActionType = ActionType;
	ReplicatedConsoleConfig.ConsoleTitle = ConsoleTitle;
	ReplicatedConsoleConfig.ConsoleDescription = ConsoleDescription;
	ReplicatedConsoleConfig.AccentColor = AccentColor;
}

void AMNA_LevelActionConsole::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SyncRepConfigFromFields();
	ApplyConsoleVisuals();
}

void AMNA_LevelActionConsole::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority()) SyncRepConfigFromFields();
	if (IsRunningDedicatedServer())
	{
		SetActorTickEnabled(false);
		return;
	}
	ApplyConsoleVisuals();
}

void AMNA_LevelActionConsole::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (IsRunningDedicatedServer()) return;

	LightPulseTime += DeltaSeconds * 2.6f;
	if (StatusLightMesh)
	{
		const float Pulse = 0.26f + 0.03f * FMath::Sin(LightPulseTime);
		StatusLightMesh->SetRelativeScale3D(FVector(Pulse));
	}
	if (ConsoleCardComp) ConsoleCardComp->FaceLocalPlayerCamera();
}

void AMNA_LevelActionConsole::ConfigureConsole(
	int32 InStationIndex,
	EMNA_LevelConsoleAction InAction,
	const FString& InPromptTitle,
	const FString& InHintDescription,
	const FLinearColor& InAccentColor)
{
	StationIndex = InStationIndex;
	ActionType = InAction;
	ConsoleTitle = InPromptTitle;
	ConsoleDescription = InHintDescription;
	AccentColor = InAccentColor;
	SyncRepConfigFromFields();
	ApplyConsoleVisuals();
}

void AMNA_LevelActionConsole::SetResultDisplay(const FString& InReport, bool bSuccess)
{
	const bool bChanged = !ReplicatedExecutionState.bHasExecutedResult ||
		ReplicatedExecutionState.LastExecutionReport != InReport ||
		ReplicatedExecutionState.bLastExecutionSucceeded != bSuccess;
	if (!bChanged) return;

	ReplicatedExecutionState.LastExecutionReport = InReport;
	ReplicatedExecutionState.bHasExecutedResult = true;
	ReplicatedExecutionState.bLastExecutionSucceeded = bSuccess;
	if (HasAuthority()) ForceNetUpdate();
	ApplyExecutionResultVisuals();
}

void AMNA_LevelActionConsole::OnRep_ConsoleConfig()
{
	StationIndex = ReplicatedConsoleConfig.StationIndex;
	ActionType = ReplicatedConsoleConfig.ActionType;
	ConsoleTitle = ReplicatedConsoleConfig.ConsoleTitle;
	ConsoleDescription = ReplicatedConsoleConfig.ConsoleDescription;
	AccentColor = ReplicatedConsoleConfig.AccentColor;
	ApplyConsoleVisuals();
}

void AMNA_LevelActionConsole::OnRep_ExecutionResult()
{
	ApplyExecutionResultVisuals();
}

void AMNA_LevelActionConsole::ApplyConsoleVisuals()
{
	if (IsRunningDedicatedServer()) return;
	if (ConsoleCardComp)
	{
		ConsoleCardComp->SetCardAccentColor(AccentColor);
		ConsoleCardComp->SetTitleText(FString::Printf(TEXT("按 [E] 键：%s"), *ConsoleTitle));
		ConsoleCardComp->SetBodyText(ConsoleDescription);
	}

	MNA_TestActorVisuals::ApplyMeshTint(BaseStandMesh, FLinearColor(0.08f, 0.11f, 0.16f, 1.0f));
	MNA_TestActorVisuals::ApplyMeshTint(ConsoleTopMesh, AccentColor);

	if (ReplicatedExecutionState.bHasExecutedResult)
	{
		ApplyExecutionResultVisuals();
	}
	else
	{
		MNA_TestActorVisuals::ApplyMeshTint(StatusLightMesh, AccentColor * 1.25f);
		if (ConsoleCardComp)
		{
			ConsoleCardComp->SetStatusText(TEXT("走近并对准控制台按 [E] 键立即操作"), FLinearColor(0.45f, 1.0f, 0.68f, 1.0f));
		}
	}
}

void AMNA_LevelActionConsole::ApplyExecutionResultVisuals()
{
	if (!ReplicatedExecutionState.bHasExecutedResult || IsRunningDedicatedServer()) return;

	if (ConsoleCardComp)
	{
		ConsoleCardComp->SetStatusText(
			ReplicatedExecutionState.LastExecutionReport,
			ReplicatedExecutionState.bLastExecutionSucceeded
				? FLinearColor(0.35f, 1.0f, 0.58f, 1.0f)
				: FLinearColor(1.0f, 0.52f, 0.32f, 1.0f));
	}
	MNA_TestActorVisuals::ApplyMeshTint(
		StatusLightMesh,
		ReplicatedExecutionState.bLastExecutionSucceeded
			? FLinearColor(0.18f, 0.95f, 0.42f, 1.0f)
			: FLinearColor(1.0f, 0.35f, 0.20f, 1.0f));
}

// ============================================================================
// AMNA_LevelTimeSpinner
// ============================================================================

AMNA_LevelTimeSpinner::AMNA_LevelTimeSpinner()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	PedestalTowerMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PedestalTowerMesh"));
	PedestalTowerMesh->SetupAttachment(SceneRoot);
	PedestalTowerMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 130.0f));
	PedestalTowerMesh->SetRelativeScale3D(FVector(0.46f, 0.46f, 2.60f));
	if (CylinderFinder.Succeeded()) PedestalTowerMesh->SetStaticMesh(CylinderFinder.Object);
	if (MatFinder.Succeeded()) PedestalTowerMesh->SetMaterial(0, MatFinder.Object);

	SpinnerHub = CreateDefaultSubobject<USceneComponent>(TEXT("SpinnerHub"));
	SpinnerHub->SetupAttachment(SceneRoot);
	SpinnerHub->SetRelativeLocation(FVector(36.0f, 0.0f, 265.0f));

	HubCoreMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HubCoreMesh"));
	HubCoreMesh->SetupAttachment(SpinnerHub);
	HubCoreMesh->SetRelativeScale3D(FVector(0.62f, 0.62f, 0.62f));
	HubCoreMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (SphereFinder.Succeeded()) HubCoreMesh->SetStaticMesh(SphereFinder.Object);
	if (MatFinder.Succeeded()) HubCoreMesh->SetMaterial(0, MatFinder.Object);

	BladeHorizontalMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BladeHorizontalMesh"));
	BladeHorizontalMesh->SetupAttachment(SpinnerHub);
	BladeHorizontalMesh->SetRelativeScale3D(FVector(0.16f, 3.40f, 0.34f));
	BladeHorizontalMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CubeFinder.Succeeded()) BladeHorizontalMesh->SetStaticMesh(CubeFinder.Object);
	if (MatFinder.Succeeded()) BladeHorizontalMesh->SetMaterial(0, MatFinder.Object);

	BladeVerticalMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BladeVerticalMesh"));
	BladeVerticalMesh->SetupAttachment(SpinnerHub);
	BladeVerticalMesh->SetRelativeScale3D(FVector(0.16f, 0.34f, 3.40f));
	BladeVerticalMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CubeFinder.Succeeded()) BladeVerticalMesh->SetStaticMesh(CubeFinder.Object);
	if (MatFinder.Succeeded()) BladeVerticalMesh->SetMaterial(0, MatFinder.Object);

	SpinnerLabelComp = CreateDefaultSubobject<UMNA_LevelWorldWidgetComponent>(TEXT("SpinnerLabelComp"));
	SpinnerLabelComp->SetupAttachment(SceneRoot);
	SpinnerLabelComp->SetRelativeLocation(FVector(42.0f, 0.0f, 475.0f));
	SpinnerLabelComp->ConfigureCard(FIntPoint(900, 190), 0.34f, true, 830.0f, 24, 18, 18, true, ETextJustify::Center);
	SpinnerLabelComp->SetCardContent(
		TEXT("【世界时间流速参照转盘（强制投票期间将完全静止）】"),
		TEXT("发起【强制暂停投票】时十字叶片立即定格静止；全员完成表决后立刻恢复旋转"),
		TEXT(""),
		FLinearColor(0.82f, 0.38f, 1.0f, 1.0f),
		FLinearColor(0.42f, 1.0f, 0.72f, 1.0f));
}

void AMNA_LevelTimeSpinner::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplySpinnerVisuals();
}

void AMNA_LevelTimeSpinner::BeginPlay()
{
	Super::BeginPlay();
	if (IsRunningDedicatedServer())
	{
		SetActorTickEnabled(false);
		return;
	}
	ApplySpinnerVisuals();
}

void AMNA_LevelTimeSpinner::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (DeltaSeconds <= 0.0f || IsRunningDedicatedServer()) return;

	const float StepDegrees = SpinDegreesPerSecond * DeltaSeconds;
	AccumulatedSpinDegrees += StepDegrees;
	if (SpinnerHub)
	{
		SpinnerHub->AddLocalRotation(FRotator(0.0f, 0.0f, StepDegrees));
	}
}

FRotator AMNA_LevelTimeSpinner::GetHubRelativeRotation() const
{
	if (!SpinnerHub) return FRotator::ZeroRotator;
	return SpinnerHub->GetRelativeRotation();
}

void AMNA_LevelTimeSpinner::ApplySpinnerVisuals()
{
	MNA_TestActorVisuals::ApplyMeshTint(PedestalTowerMesh, FLinearColor(0.10f, 0.13f, 0.20f, 1.0f));
	MNA_TestActorVisuals::ApplyMeshTint(HubCoreMesh, FLinearColor(1.0f, 0.86f, 0.22f, 1.0f));
	MNA_TestActorVisuals::ApplyMeshTint(BladeHorizontalMesh, FLinearColor(0.15f, 0.85f, 1.0f, 1.0f));
	MNA_TestActorVisuals::ApplyMeshTint(BladeVerticalMesh, FLinearColor(0.95f, 0.32f, 0.85f, 1.0f));
}

// ============================================================================
// AMNA_LevelWorldPingBeacon
// ============================================================================

AMNA_LevelWorldPingBeacon::AMNA_LevelWorldPingBeacon()
{
	PrimaryActorTick.bCanEverTick = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	ShapePivot = CreateDefaultSubobject<USceneComponent>(TEXT("ShapePivot"));
	ShapePivot->SetupAttachment(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeFinder(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	auto InitShapeMesh = [&](TObjectPtr<UStaticMeshComponent>& OutMesh, const TCHAR* SubobjName, USceneComponent* ParentComp, UStaticMesh* MeshAsset)
	{
		OutMesh = CreateDefaultSubobject<UStaticMeshComponent>(SubobjName);
		OutMesh->SetupAttachment(ParentComp);
		OutMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		OutMesh->SetGenerateOverlapEvents(false);
		OutMesh->SetCastShadow(false);
		if (MeshAsset) OutMesh->SetStaticMesh(MeshAsset);
		if (MatFinder.Succeeded()) OutMesh->SetMaterial(0, MatFinder.Object);
	};

	InitShapeMesh(GroundRingMesh, TEXT("GroundRingMesh"), SceneRoot, CylinderFinder.Object);
	GroundRingMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 6.0f));
	GroundRingMesh->SetRelativeScale3D(FVector(1.45f, 1.45f, 0.06f));

	InitShapeMesh(LocationConeMesh, TEXT("LocationConeMesh"), ShapePivot, ConeFinder.Object);
	LocationConeMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 175.0f));
	LocationConeMesh->SetRelativeRotation(FRotator(180.0f, 0.0f, 0.0f));
	LocationConeMesh->SetRelativeScale3D(FVector(0.95f, 0.95f, 1.55f));

	InitShapeMesh(DangerBarMesh, TEXT("DangerBarMesh"), ShapePivot, CubeFinder.Object);
	DangerBarMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 212.0f));
	DangerBarMesh->SetRelativeScale3D(FVector(0.36f, 0.36f, 1.85f));

	InitShapeMesh(DangerDotMesh, TEXT("DangerDotMesh"), ShapePivot, SphereFinder.Object);
	DangerDotMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 66.0f));
	DangerDotMesh->SetRelativeScale3D(FVector(0.48f, 0.48f, 0.48f));

	InitShapeMesh(ItemDiamondMesh, TEXT("ItemDiamondMesh"), ShapePivot, CubeFinder.Object);
	ItemDiamondMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 168.0f));
	ItemDiamondMesh->SetRelativeRotation(FRotator(35.26f, 45.0f, 45.0f));
	ItemDiamondMesh->SetRelativeScale3D(FVector(0.84f, 0.84f, 0.84f));

	InitShapeMesh(HelpCrossVerticalMesh, TEXT("HelpCrossVerticalMesh"), ShapePivot, CubeFinder.Object);
	HelpCrossVerticalMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 172.0f));
	HelpCrossVerticalMesh->SetRelativeScale3D(FVector(0.32f, 0.46f, 1.72f));

	InitShapeMesh(HelpCrossHorizontalMesh, TEXT("HelpCrossHorizontalMesh"), ShapePivot, CubeFinder.Object);
	HelpCrossHorizontalMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 172.0f));
	HelpCrossHorizontalMesh->SetRelativeScale3D(FVector(0.32f, 1.72f, 0.46f));

	InitShapeMesh(AckFlagPoleMesh, TEXT("AckFlagPoleMesh"), SceneRoot, CylinderFinder.Object);
	AckFlagPoleMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 142.0f));
	AckFlagPoleMesh->SetRelativeScale3D(FVector(0.14f, 0.14f, 2.80f));

	InitShapeMesh(AckFlagBannerMesh, TEXT("AckFlagBannerMesh"), ShapePivot, CubeFinder.Object);
	AckFlagBannerMesh->SetRelativeLocation(FVector(0.0f, 64.0f, 226.0f));
	AckFlagBannerMesh->SetRelativeScale3D(FVector(0.12f, 1.26f, 0.68f));

	InitShapeMesh(AckFlagTopSphereMesh, TEXT("AckFlagTopSphereMesh"), SceneRoot, SphereFinder.Object);
	AckFlagTopSphereMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 294.0f));
	AckFlagTopSphereMesh->SetRelativeScale3D(FVector(0.36f, 0.36f, 0.36f));

	PingCardComp = CreateDefaultSubobject<UMNA_LevelWorldWidgetComponent>(TEXT("PingCardComp"));
	PingCardComp->SetupAttachment(SceneRoot);
	PingCardComp->SetRelativeLocation(FVector(0.0f, 0.0f, 368.0f));
	PingCardComp->ConfigureCard(FIntPoint(680, 210), 0.30f, true, 610.0f, 22, 18, 20, true, ETextJustify::Center);

	ApplyShapePresetForPingType(EMNA_PingType::Location, GetPingThemeColor(EMNA_PingType::Location));
}

void AMNA_LevelWorldPingBeacon::BeginPlay()
{
	Super::BeginPlay();
	if (IsRunningDedicatedServer()) SetActorTickEnabled(false);
}

FString AMNA_LevelWorldPingBeacon::GetPingCardHeaderTitle(EMNA_PingType InPingType)
{
	switch (InPingType)
	{
	case EMNA_PingType::Location:    return TEXT("【1 · 位置标记】集合 / 前往此处");
	case EMNA_PingType::Danger:      return TEXT("【2 · 危险警报】小心敌情 / 危险区域！");
	case EMNA_PingType::Item:        return TEXT("【3 · 物资标记】发现重要物资 / 补给");
	case EMNA_PingType::Help:        return TEXT("【4 · 请求支援】需要队友协助！");
	case EMNA_PingType::Acknowledge: return TEXT("【5 · 收到确认】已收到 · 正在赶来");
	default:                         return TEXT("【战术标点】目标位置");
	}
}

FLinearColor AMNA_LevelWorldPingBeacon::GetPingThemeColor(EMNA_PingType InPingType)
{
	switch (InPingType)
	{
	case EMNA_PingType::Location:    return FLinearColor(0.122f, 0.839f, 1.000f, 1.0f);
	case EMNA_PingType::Danger:      return FLinearColor(1.000f, 0.141f, 0.125f, 1.0f);
	case EMNA_PingType::Item:        return FLinearColor(1.000f, 0.816f, 0.078f, 1.0f);
	case EMNA_PingType::Help:        return FLinearColor(0.157f, 0.941f, 0.376f, 1.0f);
	case EMNA_PingType::Acknowledge: return FLinearColor(0.741f, 0.322f, 1.000f, 1.0f);
	default:                         return FLinearColor(0.122f, 0.839f, 1.000f, 1.0f);
	}
}

float AMNA_LevelWorldPingBeacon::ComputePingDistanceMetersForPawn(const APawn* ViewerPawn, const FVector& PingWorldLocation)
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

int32 AMNA_LevelWorldPingBeacon::GetVisibleShapeComponentMask() const
{
	int32 Mask = 0;
	const UStaticMeshComponent* Meshes[10] = {
		GroundRingMesh,
		LocationConeMesh,
		DangerBarMesh,
		DangerDotMesh,
		ItemDiamondMesh,
		HelpCrossVerticalMesh,
		HelpCrossHorizontalMesh,
		AckFlagPoleMesh,
		AckFlagBannerMesh,
		AckFlagTopSphereMesh
	};
	for (int32 Idx = 0; Idx < 10; ++Idx)
	{
		if (Meshes[Idx] && Meshes[Idx]->IsVisible() && !Meshes[Idx]->bHiddenInGame)
		{
			Mask |= (1 << Idx);
		}
	}
	return Mask;
}

FString AMNA_LevelWorldPingBeacon::GetDisplayedCardTitle() const
{
	return PingCardComp ? PingCardComp->GetTitleText() : FString();
}

FString AMNA_LevelWorldPingBeacon::GetDisplayedCardStatus() const
{
	return PingCardComp ? PingCardComp->GetStatusText() : FString();
}

void AMNA_LevelWorldPingBeacon::ApplyShapePresetForPingType(EMNA_PingType InPingType, const FLinearColor& PingColor)
{
	if (ShapePivot)
	{
		ShapePivot->SetRelativeLocation(FVector::ZeroVector);
		ShapePivot->SetRelativeRotation(FRotator::ZeroRotator);
		ShapePivot->SetRelativeScale3D(FVector::OneVector);
	}

	MNA_TestActorVisuals::SetMeshActive(GroundRingMesh, InPingType == EMNA_PingType::Location || InPingType == EMNA_PingType::Item);
	MNA_TestActorVisuals::SetMeshActive(LocationConeMesh, InPingType == EMNA_PingType::Location);
	MNA_TestActorVisuals::SetMeshActive(DangerBarMesh, InPingType == EMNA_PingType::Danger);
	MNA_TestActorVisuals::SetMeshActive(DangerDotMesh, InPingType == EMNA_PingType::Danger);
	MNA_TestActorVisuals::SetMeshActive(ItemDiamondMesh, InPingType == EMNA_PingType::Item);
	MNA_TestActorVisuals::SetMeshActive(HelpCrossVerticalMesh, InPingType == EMNA_PingType::Help);
	MNA_TestActorVisuals::SetMeshActive(HelpCrossHorizontalMesh, InPingType == EMNA_PingType::Help);
	MNA_TestActorVisuals::SetMeshActive(AckFlagPoleMesh, InPingType == EMNA_PingType::Acknowledge);
	MNA_TestActorVisuals::SetMeshActive(AckFlagBannerMesh, InPingType == EMNA_PingType::Acknowledge);
	MNA_TestActorVisuals::SetMeshActive(AckFlagTopSphereMesh, InPingType == EMNA_PingType::Acknowledge);

	if (GroundRingMesh && GroundRingMesh->IsVisible())
	{
		GroundRingMesh->SetRelativeScale3D(InPingType == EMNA_PingType::Item
			? FVector(1.05f, 1.05f, 0.12f)
			: FVector(1.48f, 1.48f, 0.06f));
		MNA_TestActorVisuals::ApplyMeshTint(GroundRingMesh, PingColor * 0.85f, true);
	}

	MNA_TestActorVisuals::ApplyMeshTint(LocationConeMesh, PingColor, true);
	MNA_TestActorVisuals::ApplyMeshTint(DangerBarMesh, PingColor, true);
	MNA_TestActorVisuals::ApplyMeshTint(DangerDotMesh, PingColor * 1.20f, true);
	MNA_TestActorVisuals::ApplyMeshTint(ItemDiamondMesh, PingColor, true);
	MNA_TestActorVisuals::ApplyMeshTint(HelpCrossVerticalMesh, PingColor, true);
	MNA_TestActorVisuals::ApplyMeshTint(HelpCrossHorizontalMesh, PingColor, true);
	MNA_TestActorVisuals::ApplyMeshTint(AckFlagPoleMesh, FLinearColor(0.82f, 0.86f, 0.94f, 1.0f), true);
	MNA_TestActorVisuals::ApplyMeshTint(AckFlagBannerMesh, PingColor, true);
	MNA_TestActorVisuals::ApplyMeshTint(AckFlagTopSphereMesh, PingColor * 1.18f, true);
}

void AMNA_LevelWorldPingBeacon::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (IsRunningDedicatedServer()) return;

	AnimationElapsedSeconds += FMath::Max(0.0f, DeltaSeconds);

	switch (TrackedPingType)
	{
	case EMNA_PingType::Location:
		if (LocationConeMesh)
		{
			const float BobZ = 175.0f + 22.0f * FMath::Sin(AnimationElapsedSeconds * 4.2f);
			LocationConeMesh->SetRelativeLocation(FVector(0.0f, 0.0f, BobZ));
			LocationConeMesh->SetRelativeRotation(FRotator(180.0f, AnimationElapsedSeconds * 45.0f, 0.0f));
		}
		break;

	case EMNA_PingType::Danger:
		{
			const float Pulse = 1.0f + 0.18f * FMath::Sin(AnimationElapsedSeconds * 9.5f);
			if (DangerDotMesh) DangerDotMesh->SetRelativeScale3D(FVector(0.48f * Pulse));
			if (DangerBarMesh) DangerBarMesh->SetRelativeScale3D(FVector(0.36f * Pulse, 0.36f * Pulse, 1.85f));
		}
		break;

	case EMNA_PingType::Item:
		if (ShapePivot)
		{
			ShapePivot->AddLocalRotation(FRotator(0.0f, DeltaSeconds * 96.0f, 0.0f));
			ShapePivot->SetRelativeLocation(FVector(0.0f, 0.0f, 10.0f * FMath::Sin(AnimationElapsedSeconds * 3.0f)));
		}
		break;

	case EMNA_PingType::Help:
		if (ShapePivot)
		{
			const float Breath = 1.0f + 0.08f * FMath::Sin(AnimationElapsedSeconds * 4.0f);
			ShapePivot->SetRelativeScale3D(FVector(Breath));
			ShapePivot->AddLocalRotation(FRotator(0.0f, DeltaSeconds * 42.0f, 0.0f));
		}
		break;

	case EMNA_PingType::Acknowledge:
		if (AckFlagBannerMesh)
		{
			const float WaveYaw = 10.0f * FMath::Sin(AnimationElapsedSeconds * 5.0f);
			AckFlagBannerMesh->SetRelativeRotation(FRotator(0.0f, WaveYaw, 0.0f));
		}
		break;
	}

	if (PingCardComp) PingCardComp->FaceLocalPlayerCamera();
}

void AMNA_LevelWorldPingBeacon::UpdateFromPingItem(const FMNA_WorldPingItem& PingItem, double CurrentWorldTime)
{
	TrackedPingId = PingItem.PingId;
	const FVector TargetLoc(PingItem.WorldLocation);
	if (!GetActorLocation().Equals(TargetLoc, 0.5f))
	{
		SetActorLocation(TargetLoc);
	}

	const FLinearColor PingColor = GetPingThemeColor(PingItem.PingType);
	if (!bHasAppliedInitialType || TrackedPingType != PingItem.PingType)
	{
		TrackedPingType = PingItem.PingType;
		bHasAppliedInitialType = true;
		ApplyShapePresetForPingType(TrackedPingType, PingColor);
	}

	float DistanceMeters = 0.0f;
	if (const UWorld* World = GetWorld())
	{
		if (APlayerController* LocalPC = MNA_TestActorVisuals::ResolveSafeLocalPlayerController(World))
		{
			const APawn* RefPawn = LocalPC->GetPawn();
			if (!RefPawn) RefPawn = Cast<APawn>(LocalPC->GetViewTarget());
			if (RefPawn)
			{
				DistanceMeters = ComputePingDistanceMetersForPawn(RefPawn, TargetLoc);
			}
			else
			{
				FVector CamLoc = FVector::ZeroVector;
				FRotator CamRot = FRotator::ZeroRotator;
				LocalPC->GetPlayerViewPoint(CamLoc, CamRot);
				DistanceMeters = FVector::Dist(CamLoc, TargetLoc) / 100.0f;
			}
		}
	}

	const double Remaining = (PingItem.ExpiresServerTime > 0.0)
		? FMath::Max(0.0, PingItem.ExpiresServerTime - CurrentWorldTime)
		: FMath::Max(0.0, static_cast<double>(PingItem.DurationSeconds) - FMath::Max(0.0, CurrentWorldTime - PingItem.ServerTimestamp));

	if (PingCardComp)
	{
		const FString SafeSender = PingItem.SenderNickname.TrimStartAndEnd().IsEmpty() ? TEXT("玩家") : PingItem.SenderNickname;
		PingCardComp->SetCardContent(
			GetPingCardHeaderTitle(PingItem.PingType),
			FString::Printf(TEXT("标点发起人：%s"), *SafeSender),
			FString::Printf(TEXT("实时距离：%.1f m  |  剩余 %.1f 秒"), DistanceMeters, static_cast<float>(Remaining)),
			PingColor,
			PingColor);
	}
}
