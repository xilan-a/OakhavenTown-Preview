// Copyright (c) 2026 Cooker. All Rights Reserved.

#include "Actors/UDSC_LevelTestActors.h"
#include "Framework/UDSC_LevelCharacter.h"
#include "Utils/UDSC_LevelFontUtils.h"
#include "Framework/UDSC_LevelGameMode.h"
#include "Framework/UDSC_LevelPlayerController.h"
#include "UI/UDSC_LevelRuntimeWidgets.h"
#include "Components/BoxComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Components/UDSC_WeatherSensorComponent.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Subsystems/UDSC_HeatSourceSubsystem.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

namespace UDSCLevelActorVisuals
{
	static UMaterialInstanceDynamic* ApplyTintedBasicMaterial(UStaticMeshComponent* MeshComp, const FLinearColor& Color)
	{
		if (!MeshComp) return nullptr;

		// Reuse existing MaterialInstanceDynamic in-place to avoid allocating new MIDs on repeated ticks/refreshes.
		if (UMaterialInstanceDynamic* ExistingMID = Cast<UMaterialInstanceDynamic>(MeshComp->GetMaterial(0)))
		{
			ExistingMID->SetVectorParameterValue(TEXT("Color"), Color);
			ExistingMID->SetVectorParameterValue(TEXT("BaseColor"), Color);
			return ExistingMID;
		}

		static TWeakObjectPtr<UMaterialInterface> CachedBasicMat;
		if (!CachedBasicMat.IsValid())
		{
			CachedBasicMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		}
		UMaterialInterface* BaseMat = CachedBasicMat.Get();
		if (!BaseMat) BaseMat = MeshComp->GetMaterial(0);
		if (!BaseMat) return nullptr;

		UMaterialInstanceDynamic* MID = MeshComp->CreateAndSetMaterialInstanceDynamicFromMaterial(0, BaseMat);
		if (MID)
		{
			MID->SetVectorParameterValue(TEXT("Color"), Color);
			MID->SetVectorParameterValue(TEXT("BaseColor"), Color);
		}
		return MID;
	}

	static void SetMIDColor(UMaterialInstanceDynamic* MID, const FLinearColor& Color)
	{
		if (!MID) return;
		MID->SetVectorParameterValue(TEXT("Color"), Color);
		MID->SetVectorParameterValue(TEXT("BaseColor"), Color);
	}

	static bool ResolveLocalUseChinese(const UObject* WorldContext, bool bFallback = true)
	{
		if (!WorldContext) return bFallback;
		UWorld* World = WorldContext->GetWorld();
		if (!World) return bFallback;

		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (const AUDSC_LevelPlayerController* LocalPC = Cast<AUDSC_LevelPlayerController>(It->Get()))
			{
				if (LocalPC->IsLocalController()) return LocalPC->IsUsingChinese();
			}
		}
		return bFallback;
	}

	static FString LocalizeWeatherPresetName(const FName& WeatherId, bool bUseChinese)
	{
		return FUDSC_LevelFontUtils::LocalizeWeatherPresetName(WeatherId, bUseChinese);
	}

	static FString LocalizeSeasonName(const FName& SeasonId, bool bUseChinese)
	{
		return FUDSC_LevelFontUtils::LocalizeSeasonName(SeasonId, bUseChinese);
	}
}

// ============================================================================
// AUDSC_LevelInteractPedestal
// ============================================================================

AUDSC_LevelInteractPedestal::AUDSC_LevelInteractPedestal()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	BaseMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BaseMesh"));
	BaseMesh->SetupAttachment(SceneRoot);
	BaseMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 55.0f));
	BaseMesh->SetRelativeScale3D(FVector(0.95f, 0.95f, 1.1f));
	BaseMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	BaseMesh->SetCollisionResponseToAllChannels(ECR_Block);
	if (CylinderFinder.Succeeded()) BaseMesh->SetStaticMesh(CylinderFinder.Object);

	OrbMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("OrbMesh"));
	OrbMesh->SetupAttachment(SceneRoot);
	OrbMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 140.0f));
	OrbMesh->SetRelativeScale3D(FVector(0.58f, 0.58f, 0.58f));
	OrbMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	OrbMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	OrbMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	if (SphereFinder.Succeeded()) OrbMesh->SetStaticMesh(SphereFinder.Object);

	InteractSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractSphere"));
	InteractSphere->SetupAttachment(SceneRoot);
	InteractSphere->SetRelativeLocation(FVector(0.0f, 0.0f, 100.0f));
	InteractSphere->InitSphereRadius(145.0f);
	InteractSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractSphere->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	InteractSphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	TitleTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleTextComp"));
	TitleTextComp->SetupAttachment(SceneRoot);
	TitleTextComp->SetRelativeLocation(FVector(0.0f, 0.0f, 218.0f));
	TitleTextComp->SetHorizontalAlignment(EHTA_Center);
	TitleTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	TitleTextComp->SetWorldSize(22.0f);
	TitleTextComp->SetTextRenderColor(FColor(255, 245, 190, 255));

	DescTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("DescTextComp"));
	DescTextComp->SetupAttachment(SceneRoot);
	DescTextComp->SetRelativeLocation(FVector(0.0f, 0.0f, 180.0f));
	DescTextComp->SetHorizontalAlignment(EHTA_Center);
	DescTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	DescTextComp->SetWorldSize(15.5f);
	DescTextComp->SetTextRenderColor(FColor(200, 235, 255, 255));
}

void AUDSC_LevelInteractPedestal::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyVisualStyle();
}

void AUDSC_LevelInteractPedestal::BeginPlay()
{
	Super::BeginPlay();
	if (IsRunningDedicatedServer()) SetActorTickEnabled(false);
	bCachedUseChinese = UDSCLevelActorVisuals::ResolveLocalUseChinese(this, bCachedUseChinese);
	ApplyVisualStyle();
	FUDSC_LevelFontUtils::SetupChinese3DText(TitleTextComp, this);
	FUDSC_LevelFontUtils::SetupChinese3DText(DescTextComp, this);
}

void AUDSC_LevelInteractPedestal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	PulsePhase += DeltaSeconds * 2.6f;
	FlashBoost = FMath::Max(0.0f, FlashBoost - DeltaSeconds * 3.0f);

	if (OrbMesh)
	{
		const float BobZ = 140.0f + FMath::Sin(PulsePhase) * 6.0f;
		OrbMesh->SetRelativeLocation(FVector(0.0f, 0.0f, BobZ));
		const float ScaleFactor = 0.58f + FlashBoost * 0.18f;
		OrbMesh->SetRelativeScale3D(FVector(ScaleFactor));
	}
}

void AUDSC_LevelInteractPedestal::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUDSC_LevelInteractPedestal, ActionType);
	DOREPLIFETIME(AUDSC_LevelInteractPedestal, TitleZh);
	DOREPLIFETIME(AUDSC_LevelInteractPedestal, TitleEn);
	DOREPLIFETIME(AUDSC_LevelInteractPedestal, DescZh);
	DOREPLIFETIME(AUDSC_LevelInteractPedestal, DescEn);
	DOREPLIFETIME(AUDSC_LevelInteractPedestal, OrbColor);
	DOREPLIFETIME(AUDSC_LevelInteractPedestal, InteractCount);
}

void AUDSC_LevelInteractPedestal::ConfigurePedestal(
	EUDSC_PedestalActionType InAction,
	const FString& InTitleZh,
	const FString& InTitleEn,
	const FString& InDescZh,
	const FString& InDescEn,
	const FLinearColor& InColor)
{
	ActionType = InAction;
	TitleZh = InTitleZh;
	TitleEn = InTitleEn;
	DescZh = InDescZh;
	DescEn = InDescEn;
	OrbColor = InColor;
	ApplyVisualStyle();
}

void AUDSC_LevelInteractPedestal::Interact(AUDSC_LevelPlayerController* InteractingPC)
{
	if (!InteractingPC) return;
	FlashBoost = 1.0f;
	InteractingPC->ExecutePedestalAction(ActionType, this);
}

void AUDSC_LevelInteractPedestal::RefreshDisplayLanguage(bool bUseChinese)
{
	bCachedUseChinese = bUseChinese;
	ApplyVisualStyle();
}

FString AUDSC_LevelInteractPedestal::GetPromptText(bool bUseChinese) const
{
	const FString& Title = bUseChinese ? TitleZh : TitleEn;
	const FString& Desc = bUseChinese ? DescZh : DescEn;
	return bUseChinese
		? FString::Printf(TEXT("按 [F/E] %s — %s (已触发 %d 次)"), *Title, *Desc, InteractCount)
		: FString::Printf(TEXT("Press [F/E] %s — %s (Triggered %d)"), *Title, *Desc, InteractCount);
}

void AUDSC_LevelInteractPedestal::OnRep_PedestalConfig()
{
	ApplyVisualStyle();
}

void AUDSC_LevelInteractPedestal::OnRep_InteractCount()
{
	FlashBoost = 1.0f;
	ApplyVisualStyle();
}

void AUDSC_LevelInteractPedestal::ApplyVisualStyle()
{
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(BaseMesh, FLinearColor(0.12f, 0.14f, 0.18f, 1.0f));
	OrbMID = UDSCLevelActorVisuals::ApplyTintedBasicMaterial(OrbMesh, OrbColor);

	if (TitleTextComp)
	{
		const FString& ActiveTitle = bCachedUseChinese ? TitleZh : TitleEn;
		TitleTextComp->SetText(FText::FromString(ActiveTitle));
	}
	if (DescTextComp)
	{
		const FString& ActiveDesc = bCachedUseChinese ? DescZh : DescEn;
		const FString FullDesc = InteractCount > 0
			? (bCachedUseChinese
				? FString::Printf(TEXT("[F/E] %s (已触发 %d 次)"), *ActiveDesc, InteractCount)
				: FString::Printf(TEXT("[F/E] %s (#%d)"), *ActiveDesc, InteractCount))
			: FString::Printf(TEXT("[F/E] %s"), *ActiveDesc);
		DescTextComp->SetText(FText::FromString(FullDesc));
	}
}

// ============================================================================
// AUDSC_LevelTeleportPillar
// ============================================================================

AUDSC_LevelTeleportPillar::AUDSC_LevelTeleportPillar()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));

	PadMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PadMesh"));
	PadMesh->SetupAttachment(SceneRoot);
	PadMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 10.0f));
	PadMesh->SetRelativeScale3D(FVector(1.8f, 1.8f, 0.2f));
	PadMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	PadMesh->SetCollisionResponseToAllChannels(ECR_Block);
	if (CylinderFinder.Succeeded()) PadMesh->SetStaticMesh(CylinderFinder.Object);

	PillarMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PillarMesh"));
	PillarMesh->SetupAttachment(SceneRoot);
	PillarMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 145.0f));
	PillarMesh->SetRelativeScale3D(FVector(0.45f, 0.45f, 2.7f));
	PillarMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	PillarMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	PillarMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	if (CylinderFinder.Succeeded()) PillarMesh->SetStaticMesh(CylinderFinder.Object);

	OverlapSphere = CreateDefaultSubobject<USphereComponent>(TEXT("OverlapSphere"));
	OverlapSphere->SetupAttachment(SceneRoot);
	OverlapSphere->SetRelativeLocation(FVector(0.0f, 0.0f, 95.0f));
	OverlapSphere->InitSphereRadius(110.0f);
	OverlapSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	OverlapSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	OverlapSphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	LabelTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("LabelTextComp"));
	LabelTextComp->SetupAttachment(SceneRoot);
	LabelTextComp->SetRelativeLocation(FVector(0.0f, 0.0f, 305.0f));
	LabelTextComp->SetHorizontalAlignment(EHTA_Center);
	LabelTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	LabelTextComp->SetWorldSize(24.0f);
	LabelTextComp->SetTextRenderColor(FColor(140, 245, 255, 255));
}

void AUDSC_LevelTeleportPillar::BeginPlay()
{
	Super::BeginPlay();
	bCachedUseChinese = UDSCLevelActorVisuals::ResolveLocalUseChinese(this, bCachedUseChinese);
	if (OverlapSphere)
	{
		OverlapSphere->OnComponentBeginOverlap.RemoveAll(this);
		OverlapSphere->OnComponentBeginOverlap.AddDynamic(this, &AUDSC_LevelTeleportPillar::HandleOverlapBegin);
	}
	OnRep_PillarConfig();
	FUDSC_LevelFontUtils::SetupChinese3DText(LabelTextComp, this);
}

void AUDSC_LevelTeleportPillar::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (OverlapSphere) OverlapSphere->OnComponentBeginOverlap.RemoveAll(this);
	Super::EndPlay(EndPlayReason);
}

void AUDSC_LevelTeleportPillar::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUDSC_LevelTeleportPillar, TargetZoneIndex);
	DOREPLIFETIME(AUDSC_LevelTeleportPillar, TargetLocation);
	DOREPLIFETIME(AUDSC_LevelTeleportPillar, TargetRotation);
	DOREPLIFETIME(AUDSC_LevelTeleportPillar, TitleZh);
	DOREPLIFETIME(AUDSC_LevelTeleportPillar, TitleEn);
	DOREPLIFETIME(AUDSC_LevelTeleportPillar, BeamColor);
}

void AUDSC_LevelTeleportPillar::ConfigureTeleportPillar(
	int32 InTargetZoneIndex,
	const FVector& InTargetLocation,
	const FRotator& InTargetRotation,
	const FString& InTitleZh,
	const FString& InTitleEn,
	const FLinearColor& InColor)
{
	TargetZoneIndex = InTargetZoneIndex;
	TargetLocation = InTargetLocation;
	TargetRotation = InTargetRotation;
	TitleZh = InTitleZh;
	TitleEn = InTitleEn;
	BeamColor = InColor;
	OnRep_PillarConfig();
}

void AUDSC_LevelTeleportPillar::Interact(AUDSC_LevelPlayerController* InteractingPC)
{
	if (!InteractingPC) return;
	if (TargetZoneIndex >= 0 && TargetZoneIndex <= 8)
	{
		InteractingPC->TeleportToZoneByIndex(TargetZoneIndex);
		return;
	}
	const FString& ActiveTitle = InteractingPC->IsUsingChinese() ? TitleZh : TitleEn;
	InteractingPC->TeleportPlayer(TargetLocation, TargetRotation, ActiveTitle);
}

void AUDSC_LevelTeleportPillar::RefreshDisplayLanguage(bool bUseChinese)
{
	bCachedUseChinese = bUseChinese;
	OnRep_PillarConfig();
}

FString AUDSC_LevelTeleportPillar::GetPromptText(bool bUseChinese) const
{
	const FString& Title = bUseChinese ? TitleZh : TitleEn;
	return bUseChinese
		? FString::Printf(TEXT("按 [F/E] 或步入传送柱 → %s"), *Title)
		: FString::Printf(TEXT("Press [F/E] or Step Into Pillar → %s"), *Title);
}

void AUDSC_LevelTeleportPillar::OnRep_PillarConfig()
{
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(PadMesh, FLinearColor(0.08f, 0.11f, 0.16f, 1.0f));
	PillarMID = UDSCLevelActorVisuals::ApplyTintedBasicMaterial(PillarMesh, BeamColor);

	if (LabelTextComp)
	{
		const FString& ActiveTitle = bCachedUseChinese ? TitleZh : TitleEn;
		LabelTextComp->SetText(FText::FromString(FString::Printf(TEXT(">> %s <<"), *ActiveTitle)));
	}
}

void AUDSC_LevelTeleportPillar::HandleOverlapBegin(
	UPrimitiveComponent* OverlappedComponent,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex,
	bool bFromSweep,
	const FHitResult& SweepResult)
{
	if (!HasAuthority()) return;

	APawn* OverlappingPawn = Cast<APawn>(OtherActor);
	if (!OverlappingPawn) return;

	AUDSC_LevelPlayerController* PC = Cast<AUDSC_LevelPlayerController>(OverlappingPawn->GetController());
	if (!PC) return;

	if (!PC->CanTriggerOverlapTeleport(1.0)) return;

	Interact(PC);
}

// ============================================================================
// AUDSC_LevelSignboard
// ============================================================================

AUDSC_LevelSignboard::AUDSC_LevelSignboard()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));

	BackingMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BackingMesh"));
	BackingMesh->SetupAttachment(SceneRoot);
	BackingMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 240.0f));
	BackingMesh->SetRelativeScale3D(FVector(0.18f, 6.8f, 3.8f));
	BackingMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	if (CubeFinder.Succeeded()) BackingMesh->SetStaticMesh(CubeFinder.Object);

	HeaderBarMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeaderBarMesh"));
	HeaderBarMesh->SetupAttachment(SceneRoot);
	HeaderBarMesh->SetRelativeLocation(FVector(10.0f, 0.0f, 396.0f));
	HeaderBarMesh->SetRelativeScale3D(FVector(0.08f, 6.8f, 0.54f));
	HeaderBarMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CubeFinder.Succeeded()) HeaderBarMesh->SetStaticMesh(CubeFinder.Object);

	HeaderTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("HeaderTextComp"));
	HeaderTextComp->SetupAttachment(SceneRoot);
	HeaderTextComp->SetRelativeLocation(FVector(18.0f, 0.0f, 396.0f));
	HeaderTextComp->SetHorizontalAlignment(EHTA_Center);
	HeaderTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	HeaderTextComp->SetWorldSize(27.0f);
	HeaderTextComp->SetTextRenderColor(FColor::White);

	BodyTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("BodyTextComp"));
	BodyTextComp->SetupAttachment(SceneRoot);
	BodyTextComp->SetRelativeLocation(FVector(18.0f, 0.0f, 218.0f));
	BodyTextComp->SetHorizontalAlignment(EHTA_Center);
	BodyTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	BodyTextComp->SetWorldSize(18.5f);
	BodyTextComp->SetTextRenderColor(FColor(225, 240, 255, 255));
}

void AUDSC_LevelSignboard::BeginPlay()
{
	Super::BeginPlay();
	bCachedUseChinese = UDSCLevelActorVisuals::ResolveLocalUseChinese(this, bCachedUseChinese);
	OnRep_SignConfig();
	FUDSC_LevelFontUtils::SetupChinese3DText(HeaderTextComp, this, /*bBillboardToCamera=*/false);
	FUDSC_LevelFontUtils::SetupChinese3DText(BodyTextComp, this, /*bBillboardToCamera=*/false);
}

void AUDSC_LevelSignboard::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUDSC_LevelSignboard, ZoneIndex);
	DOREPLIFETIME(AUDSC_LevelSignboard, TitleZh);
	DOREPLIFETIME(AUDSC_LevelSignboard, TitleEn);
	DOREPLIFETIME(AUDSC_LevelSignboard, BodyZh);
	DOREPLIFETIME(AUDSC_LevelSignboard, BodyEn);
	DOREPLIFETIME(AUDSC_LevelSignboard, AccentColor);
}

void AUDSC_LevelSignboard::ConfigureSignboard(
	int32 InZoneIndex,
	const FString& InTitleZh,
	const FString& InTitleEn,
	const FString& InBodyZh,
	const FString& InBodyEn,
	const FLinearColor& InAccentColor)
{
	ZoneIndex = InZoneIndex;
	TitleZh = InTitleZh;
	TitleEn = InTitleEn;
	BodyZh = InBodyZh;
	BodyEn = InBodyEn;
	AccentColor = InAccentColor;
	OnRep_SignConfig();
}

void AUDSC_LevelSignboard::RefreshDisplayLanguage(bool bUseChinese)
{
	bCachedUseChinese = bUseChinese;
	OnRep_SignConfig();
}

void AUDSC_LevelSignboard::OnRep_SignConfig()
{
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(BackingMesh, FLinearColor(0.05f, 0.07f, 0.11f, 1.0f));
	HeaderMID = UDSCLevelActorVisuals::ApplyTintedBasicMaterial(HeaderBarMesh, AccentColor);

	if (HeaderTextComp) HeaderTextComp->SetText(FText::FromString(bCachedUseChinese ? TitleZh : TitleEn));
	if (BodyTextComp) BodyTextComp->SetText(FText::FromString(bCachedUseChinese ? BodyZh : BodyEn));
}

// ============================================================================
// AUDSC_LevelCalendarForecastActor
// ============================================================================

AUDSC_LevelCalendarForecastActor::AUDSC_LevelCalendarForecastActor()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	ForecastWidgetClass = UUDSC_LevelCalendarForecastWidget::StaticClass();

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded() && BoardMeshComponent)
	{
		BoardMeshComponent->SetStaticMesh(CubeFinder.Object);
		BoardMeshComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 165.0f));
		BoardMeshComponent->SetRelativeScale3D(FVector(0.22f, 4.6f, 2.4f));
		BoardMeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		BoardMeshComponent->SetCollisionResponseToAllChannels(ECR_Block);
	}

	StandFrameMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StandFrameMesh"));
	StandFrameMesh->SetupAttachment(RootComponent);
	StandFrameMesh->SetRelativeLocation(FVector(-6.0f, 0.0f, 80.0f));
	StandFrameMesh->SetRelativeScale3D(FVector(0.35f, 0.45f, 1.6f));
	StandFrameMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CubeFinder.Succeeded()) StandFrameMesh->SetStaticMesh(CubeFinder.Object);

	BoardHeaderTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("BoardHeaderTextComp"));
	BoardHeaderTextComp->SetupAttachment(RootComponent);
	BoardHeaderTextComp->SetRelativeLocation(FVector(16.0f, 0.0f, 250.0f));
	BoardHeaderTextComp->SetHorizontalAlignment(EHTA_Center);
	BoardHeaderTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	BoardHeaderTextComp->SetWorldSize(22.0f);
	BoardHeaderTextComp->SetTextRenderColor(FColor(255, 225, 110, 255));
	BoardHeaderTextComp->SetText(FText::FromString(TEXT("3D 日历与双日气象预报公告栏 [按 F 或 C 打开]")));

	BoardLiveTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("BoardLiveTextComp"));
	BoardLiveTextComp->SetupAttachment(RootComponent);
	BoardLiveTextComp->SetRelativeLocation(FVector(16.0f, 0.0f, 155.0f));
	BoardLiveTextComp->SetHorizontalAlignment(EHTA_Center);
	BoardLiveTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	BoardLiveTextComp->SetWorldSize(17.5f);
	BoardLiveTextComp->SetTextRenderColor(FColor(215, 245, 255, 255));
	BoardLiveTextComp->SetText(FText::FromString(TEXT("气象预报加载中...")));
}

void AUDSC_LevelCalendarForecastActor::BeginPlay()
{
	Super::BeginPlay();
	if (IsRunningDedicatedServer()) SetActorTickEnabled(false);
	bCachedUseChinese = UDSCLevelActorVisuals::ResolveLocalUseChinese(this, bCachedUseChinese);
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(BoardMeshComponent, FLinearColor(0.08f, 0.14f, 0.22f, 1.0f));
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(StandFrameMesh, FLinearColor(0.22f, 0.18f, 0.12f, 1.0f));
	RefreshBoardSummary(bCachedUseChinese);
	FUDSC_LevelFontUtils::SetupChinese3DText(BoardHeaderTextComp, this, /*bBillboardToCamera=*/false);
	FUDSC_LevelFontUtils::SetupChinese3DText(BoardLiveTextComp, this, /*bBillboardToCamera=*/false);
}

void AUDSC_LevelCalendarForecastActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	RefreshAccumulator += DeltaSeconds;
	if (RefreshAccumulator >= 0.5f)
	{
		RefreshAccumulator = 0.0f;
		RefreshBoardSummary(bCachedUseChinese);
	}
}

void AUDSC_LevelCalendarForecastActor::RefreshBoardSummary(bool bUseChinese)
{
	bCachedUseChinese = bUseChinese;
	if (BoardHeaderTextComp)
	{
		BoardHeaderTextComp->SetText(FText::FromString(
			bUseChinese
				? TEXT("3D 日历与双日天气预报栏 [按 F/E 或 C 打开交互 UI]")
				: TEXT("3D Calendar & Dual-Day Weather Forecast Board [Press F/E or C]")));
	}

	if (!BoardLiveTextComp) return;
	AUDSC_LevelGameState* LevelGS = AUDSC_LevelGameState::Get(this);
	if (!LevelGS || !LevelGS->GetTimeWeatherComponent()) return;

	UUDSC_TimeWeatherComponent* TW = LevelGS->GetTimeWeatherComponent();
	const FUDSC_CalendarDate TodayDate = TW->GetCurrentDate();
	FUDSC_CalendarDate NextDate = TodayDate;
	TW->GetNextScheduledDate(NextDate);

	FUDSC_WeatherForecastSummary TodayForecast;
	FUDSC_WeatherForecastSummary NextForecast;
	const bool bHasToday = TW->BuildWeatherForecastForDate(TodayDate, true, TodayForecast);
	const bool bHasNext = TW->BuildWeatherForecastForDate(NextDate, false, NextForecast);

	const FString TodayWeatherText = UDSCLevelActorVisuals::LocalizeWeatherPresetName(TodayForecast.PrimaryWeatherPresetId, bUseChinese);
	const FString NextWeatherText = UDSCLevelActorVisuals::LocalizeWeatherPresetName(NextForecast.PrimaryWeatherPresetId, bUseChinese);

	const FString TodayLine = bHasToday
		? (bUseChinese
			? FString::Printf(TEXT("今日 %s: %s (%.1f~%.1f°C | 降水倾向 %.0f%%)%s"),
				*TodayForecast.Date.ToDateString(),
				*TodayWeatherText,
				TodayForecast.MinTemperatureCelsius,
				TodayForecast.MaxTemperatureCelsius,
				TodayForecast.PrecipitationTendency * 100.0f,
				!TodayForecast.Date.EventId.IsNone() ? *FString::Printf(TEXT(" [事件:%s]"), *TodayForecast.Date.EventId.ToString()) : TEXT(""))
			: FString::Printf(TEXT("Today %s: %s (%.1f~%.1fC, RainTendency %.0f%%)%s"),
				*TodayForecast.Date.ToDateString(),
				*TodayWeatherText,
				TodayForecast.MinTemperatureCelsius,
				TodayForecast.MaxTemperatureCelsius,
				TodayForecast.PrecipitationTendency * 100.0f,
				!TodayForecast.Date.EventId.IsNone() ? *FString::Printf(TEXT(" [EVENT:%s]"), *TodayForecast.Date.EventId.ToString()) : TEXT("")))
		: (bUseChinese ? TEXT("今日预报: 暂无数据") : TEXT("Today: N/A"));

	const FString NextLine = bHasNext
		? (bUseChinese
			? FString::Printf(TEXT("次日 %s: %s (%.1f~%.1f°C | 降水倾向 %.0f%%)%s"),
				*NextForecast.Date.ToDateString(),
				*NextWeatherText,
				NextForecast.MinTemperatureCelsius,
				NextForecast.MaxTemperatureCelsius,
				NextForecast.PrecipitationTendency * 100.0f,
				!NextForecast.Date.EventId.IsNone() ? *FString::Printf(TEXT(" [事件:%s]"), *NextForecast.Date.EventId.ToString()) : TEXT(""))
			: FString::Printf(TEXT("Next  %s: %s (%.1f~%.1fC, RainTendency %.0f%%)%s"),
				*NextForecast.Date.ToDateString(),
				*NextWeatherText,
				NextForecast.MinTemperatureCelsius,
				NextForecast.MaxTemperatureCelsius,
				NextForecast.PrecipitationTendency * 100.0f,
				!NextForecast.Date.EventId.IsNone() ? *FString::Printf(TEXT(" [EVENT:%s]"), *NextForecast.Date.EventId.ToString()) : TEXT("")))
		: (bUseChinese ? TEXT("次日排期: 暂无数据") : TEXT("Next: N/A"));

	BoardLiveTextComp->SetText(FText::FromString(FString::Printf(TEXT("%s\n%s"), *TodayLine, *NextLine)));
}

FString AUDSC_LevelCalendarForecastActor::GetPromptText(bool bUseChinese) const
{
	return bUseChinese
		? TEXT("按 [F/E] 打开双日气象预报与月历视图")
		: TEXT("Press [F/E] Open Dual-Day Weather Forecast & Monthly Calendar");
}

// ============================================================================
// AUDSC_LevelClockEventTower
// ============================================================================

AUDSC_LevelClockEventTower::AUDSC_LevelClockEventTower()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	TowerColumnMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TowerColumnMesh"));
	TowerColumnMesh->SetupAttachment(SceneRoot);
	TowerColumnMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 160.0f));
	TowerColumnMesh->SetRelativeScale3D(FVector(0.85f, 0.85f, 3.2f));
	TowerColumnMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	if (CylinderFinder.Succeeded()) TowerColumnMesh->SetStaticMesh(CylinderFinder.Object);

	HourOrbMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HourOrbMesh"));
	HourOrbMesh->SetupAttachment(SceneRoot);
	HourOrbMesh->SetRelativeLocation(FVector(0.0f, -40.0f, 345.0f));
	HourOrbMesh->SetRelativeScale3D(FVector(0.6f, 0.6f, 0.6f));
	HourOrbMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (SphereFinder.Succeeded()) HourOrbMesh->SetStaticMesh(SphereFinder.Object);

	DeadlineOrbMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DeadlineOrbMesh"));
	DeadlineOrbMesh->SetupAttachment(SceneRoot);
	DeadlineOrbMesh->SetRelativeLocation(FVector(0.0f, 40.0f, 345.0f));
	DeadlineOrbMesh->SetRelativeScale3D(FVector(0.6f, 0.6f, 0.6f));
	DeadlineOrbMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (SphereFinder.Succeeded()) DeadlineOrbMesh->SetStaticMesh(SphereFinder.Object);

	TelemetryTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TelemetryTextComp"));
	TelemetryTextComp->SetupAttachment(SceneRoot);
	TelemetryTextComp->SetRelativeLocation(FVector(0.0f, 0.0f, 415.0f));
	TelemetryTextComp->SetHorizontalAlignment(EHTA_Center);
	TelemetryTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	TelemetryTextComp->SetWorldSize(19.5f);
	TelemetryTextComp->SetTextRenderColor(FColor(180, 245, 255, 255));
	TelemetryTextComp->SetText(FText::FromString(TEXT("[时钟事件监控塔]\n等待事件广播...")));
}

void AUDSC_LevelClockEventTower::BeginPlay()
{
	Super::BeginPlay();
	bCachedUseChinese = UDSCLevelActorVisuals::ResolveLocalUseChinese(this, bCachedUseChinese);
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(TowerColumnMesh, FLinearColor(0.11f, 0.14f, 0.20f, 1.0f));
	HourOrbMID = UDSCLevelActorVisuals::ApplyTintedBasicMaterial(HourOrbMesh, FLinearColor(0.20f, 0.80f, 1.0f, 1.0f));
	DeadlineOrbMID = UDSCLevelActorVisuals::ApplyTintedBasicMaterial(DeadlineOrbMesh, FLinearColor(1.0f, 0.25f, 0.20f, 1.0f));

	if (HasAuthority())
	{
		if (UWorld* World = GetWorld())
		{
			for (TActorIterator<AGameStateBase> It(World); It; ++It)
			{
				if (UUDSC_TimeWeatherComponent* TW = It->FindComponentByClass<UUDSC_TimeWeatherComponent>())
				{
					BindToTimeWeatherComponent(TW);
					break;
				}
			}
		}
	}
	else
	{
		SetActorTickEnabled(false);
	}
	RefreshTowerDisplay();
	FUDSC_LevelFontUtils::SetupChinese3DText(TelemetryTextComp, this);
}

void AUDSC_LevelClockEventTower::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UUDSC_TimeWeatherComponent* TW = BoundComp.Get())
	{
		TW->OnHourChangedNative.RemoveAll(this);
		TW->OnClockStopTimeReachedNative.RemoveAll(this);
		TW->OnDayAdvancedNative.RemoveAll(this);
	}
	BoundComp.Reset();
	Super::EndPlay(EndPlayReason);
}

void AUDSC_LevelClockEventTower::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUDSC_LevelClockEventTower, ObservedHourChangeCount);
	DOREPLIFETIME(AUDSC_LevelClockEventTower, LastObservedHour);
	DOREPLIFETIME(AUDSC_LevelClockEventTower, ObservedDeadlineCount);
	DOREPLIFETIME(AUDSC_LevelClockEventTower, ObservedDayAdvanceCount);
	DOREPLIFETIME(AUDSC_LevelClockEventTower, LastObservedSeasonId);
	DOREPLIFETIME(AUDSC_LevelClockEventTower, bLastObservedDayRainy);
}

void AUDSC_LevelClockEventTower::OnRep_ClockTelemetry()
{
	RefreshTowerDisplay();
}

void AUDSC_LevelClockEventTower::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	RefreshTimer += DeltaSeconds;
	if (RefreshTimer >= 0.5f)
	{
		RefreshTimer = 0.0f;
		if (HasAuthority() && !BoundComp.IsValid())
		{
			if (AUDSC_LevelGameState* GS = AUDSC_LevelGameState::Get(this))
			{
				BindToTimeWeatherComponent(GS->GetTimeWeatherComponent());
			}
		}
		RefreshTowerDisplay();
	}
}

void AUDSC_LevelClockEventTower::BindToTimeWeatherComponent(UUDSC_TimeWeatherComponent* InComp)
{
	if (!HasAuthority() || !InComp || BoundComp == InComp) return;
	BoundComp = InComp;

	InComp->OnHourChangedNative.RemoveAll(this);
	InComp->OnClockStopTimeReachedNative.RemoveAll(this);
	InComp->OnDayAdvancedNative.RemoveAll(this);

	InComp->OnHourChangedNative.AddUObject(this, &AUDSC_LevelClockEventTower::HandleHourChanged);
	InComp->OnClockStopTimeReachedNative.AddUObject(this, &AUDSC_LevelClockEventTower::HandleClockStopReached);
	InComp->OnDayAdvancedNative.AddUObject(this, &AUDSC_LevelClockEventTower::HandleDayAdvanced);
	SetActorTickEnabled(false);
}

void AUDSC_LevelClockEventTower::HandleHourChanged(int32 NewHour, const FUDSC_TimeWeatherState& State)
{
	++ObservedHourChangeCount;
	LastObservedHour = NewHour;
	UDSCLevelActorVisuals::SetMIDColor(HourOrbMID, FLinearColor(0.15f, 0.85f, 1.0f, 1.0f));
	RefreshTowerDisplay();
}

void AUDSC_LevelClockEventTower::HandleClockStopReached(const FUDSC_TimeWeatherState& State)
{
	++ObservedDeadlineCount;
	UDSCLevelActorVisuals::SetMIDColor(DeadlineOrbMID, FLinearColor(1.0f, 0.22f, 0.18f, 1.0f));
	RefreshTowerDisplay();
}

void AUDSC_LevelClockEventTower::HandleDayAdvanced(int32 DaysAdvanced, FName SeasonId, bool bIsRainyWeather)
{
	ObservedDayAdvanceCount += DaysAdvanced;
	LastObservedSeasonId = SeasonId;
	bLastObservedDayRainy = bIsRainyWeather;
	RefreshTowerDisplay();
}

void AUDSC_LevelClockEventTower::RefreshDisplayLanguage(bool bUseChinese)
{
	bCachedUseChinese = bUseChinese;
	RefreshTowerDisplay();
}

void AUDSC_LevelClockEventTower::RefreshTowerDisplay()
{
	if (!TelemetryTextComp) return;
	const FString Text = bCachedUseChinese
		? FString::Printf(
			TEXT("[时钟事件监控塔]\n整点变更事件: %d 次 (最近=%02d:00)\n截止停表事件: %d 次 | 跨日推进事件: %d 次"),
			ObservedHourChangeCount, FMath::Max(0, LastObservedHour), ObservedDeadlineCount, ObservedDayAdvanceCount)
		: FString::Printf(
			TEXT("[Clock Event Tower]\nHour Changed: %d (Last=%02d:00)\nClock Stop Reached: %d | Day Advanced: %d"),
			ObservedHourChangeCount, FMath::Max(0, LastObservedHour), ObservedDeadlineCount, ObservedDayAdvanceCount);
	TelemetryTextComp->SetText(FText::FromString(Text));
}

// ============================================================================
// AUDSC_LevelShelterPavilion
// ============================================================================

AUDSC_LevelShelterPavilion::AUDSC_LevelShelterPavilion()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));

	RoofMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RoofMesh"));
	RoofMesh->SetupAttachment(SceneRoot);
	RoofMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 340.0f));
	RoofMesh->SetRelativeScale3D(FVector(5.2f, 5.2f, 0.35f));
	RoofMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	RoofMesh->SetCollisionResponseToAllChannels(ECR_Block);
	if (CubeFinder.Succeeded()) RoofMesh->SetStaticMesh(CubeFinder.Object);

	const FVector PillarOffsets[4] = {
		FVector(-220.0f, -220.0f, 170.0f),
		FVector( 220.0f, -220.0f, 170.0f),
		FVector(-220.0f,  220.0f, 170.0f),
		FVector( 220.0f,  220.0f, 170.0f)
	};
	TObjectPtr<UStaticMeshComponent>* PillarSlots[4] = { &PillarNW, &PillarNE, &PillarSW, &PillarSE };
	const TCHAR* PillarNames[4] = { TEXT("PillarNW"), TEXT("PillarNE"), TEXT("PillarSW"), TEXT("PillarSE") };

	for (int32 Index = 0; Index < 4; ++Index)
	{
		UStaticMeshComponent* Comp = CreateDefaultSubobject<UStaticMeshComponent>(PillarNames[Index]);
		Comp->SetupAttachment(SceneRoot);
		Comp->SetRelativeLocation(PillarOffsets[Index]);
		Comp->SetRelativeScale3D(FVector(0.32f, 0.32f, 3.4f));
		Comp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		if (CubeFinder.Succeeded()) Comp->SetStaticMesh(CubeFinder.Object);
		*PillarSlots[Index] = Comp;
	}

	ShelterZoneBox = CreateDefaultSubobject<UBoxComponent>(TEXT("ShelterZoneBox"));
	ShelterZoneBox->SetupAttachment(SceneRoot);
	ShelterZoneBox->SetRelativeLocation(FVector(0.0f, 0.0f, 165.0f));
	ShelterZoneBox->SetBoxExtent(FVector(230.0f, 230.0f, 155.0f));
	ShelterZoneBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	ShelterZoneBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	ShelterZoneBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	PavilionLabelTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("PavilionLabelTextComp"));
	PavilionLabelTextComp->SetupAttachment(SceneRoot);
	PavilionLabelTextComp->SetRelativeLocation(FVector(0.0f, 0.0f, 405.0f));
	PavilionLabelTextComp->SetHorizontalAlignment(EHTA_Center);
	PavilionLabelTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	PavilionLabelTextComp->SetWorldSize(22.0f);
	PavilionLabelTextComp->SetTextRenderColor(FColor(145, 255, 185, 255));
	PavilionLabelTextComp->SetText(FText::FromString(TEXT("展区 5: 遮挡检测亭")));
}

void AUDSC_LevelShelterPavilion::ConfigurePavilion(const FString& InTitleZh, const FString& InTitleEn, const FLinearColor& InColor)
{
	TitleZh = InTitleZh;
	TitleEn = InTitleEn;
	RoofColor = InColor;
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(RoofMesh, RoofColor);
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(PillarNW, FLinearColor(0.18f, 0.22f, 0.28f, 1.0f));
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(PillarNE, FLinearColor(0.18f, 0.22f, 0.28f, 1.0f));
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(PillarSW, FLinearColor(0.18f, 0.22f, 0.28f, 1.0f));
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(PillarSE, FLinearColor(0.18f, 0.22f, 0.28f, 1.0f));
	RefreshDisplayLanguage(bCachedUseChinese);
}

void AUDSC_LevelShelterPavilion::RefreshDisplayLanguage(bool bUseChinese)
{
	bCachedUseChinese = bUseChinese;
	bPendingImmediateRefresh = true;
	if (PavilionLabelTextComp)
	{
		PavilionLabelTextComp->SetText(FText::FromString(bUseChinese ? TitleZh : TitleEn));
	}
}

void AUDSC_LevelShelterPavilion::BeginPlay()
{
	Super::BeginPlay();
	if (IsRunningDedicatedServer()) SetActorTickEnabled(false);
	bPendingImmediateRefresh = true;
	bCachedUseChinese = UDSCLevelActorVisuals::ResolveLocalUseChinese(this, bCachedUseChinese);
	ConfigurePavilion(TitleZh, TitleEn, RoofColor);
	FUDSC_LevelFontUtils::SetupChinese3DText(PavilionLabelTextComp, this);
}

void AUDSC_LevelShelterPavilion::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUDSC_LevelShelterPavilion, TitleZh);
	DOREPLIFETIME(AUDSC_LevelShelterPavilion, TitleEn);
	DOREPLIFETIME(AUDSC_LevelShelterPavilion, RoofColor);
}

void AUDSC_LevelShelterPavilion::OnRep_PavilionConfig()
{
	ConfigurePavilion(TitleZh, TitleEn, RoofColor);
}

void AUDSC_LevelShelterPavilion::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (IsRunningDedicatedServer() || !PavilionLabelTextComp) return;

	LabelRefreshAccumulator += DeltaSeconds;
	if (!bPendingImmediateRefresh && LabelRefreshAccumulator < 0.2f) return;
	LabelRefreshAccumulator = 0.0f;
	bPendingImmediateRefresh = false;

	UWorld* World = GetWorld();
	if (!World) return;

	float OutdoorTempC = 20.0f;
	float OutdoorRainRate = 0.0f;
	if (AUDSC_LevelGameState* LevelGS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = LevelGS->GetTimeWeatherComponent())
		{
			const FUDSC_TimeWeatherState& St = TW->GetState();
			OutdoorTempC = St.CurrentTemperatureCelsius;
			const FName WeatherId = St.WeatherPresetId;
			if (WeatherId == FName(TEXT("Rain_Thunderstorm"))) OutdoorRainRate = 1.0f;
			else if (WeatherId == FName(TEXT("Rain"))) OutdoorRainRate = 0.78f;
			else if (WeatherId == FName(TEXT("Rain_Light"))) OutdoorRainRate = 0.45f;
		}
	}

	AUDSC_LevelCharacter* BestCharacter = nullptr;
	bool bFoundLocalCharacter = false;
	float BestDistSq = TNumericLimits<float>::Max();
	int32 ShelteredPlayerCount = 0;

	for (TActorIterator<AUDSC_LevelCharacter> It(World); It; ++It)
	{
		AUDSC_LevelCharacter* Candidate = *It;
		if (!IsValid(Candidate)) continue;

		const FVector LocalPos = GetActorTransform().InverseTransformPosition(Candidate->GetActorLocation());
		if (FMath::Abs(LocalPos.X) <= 250.0f && FMath::Abs(LocalPos.Y) <= 250.0f && LocalPos.Z >= -50.0f && LocalPos.Z <= 390.0f)
		{
			++ShelteredPlayerCount;
		}

		if (Candidate->IsLocallyControlled())
		{
			BestCharacter = Candidate;
			bFoundLocalCharacter = true;
			continue;
		}

		if (!bFoundLocalCharacter)
		{
			const float DistSq = FVector::DistSquared(Candidate->GetActorLocation(), GetActorLocation());
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				BestCharacter = Candidate;
			}
		}
	}

	const FString& Header = bCachedUseChinese ? TitleZh : TitleEn;
	if (!BestCharacter || !BestCharacter->GetWeatherSensorComponent())
	{
		PavilionLabelTextComp->SetText(FText::FromString(
			bCachedUseChinese
				? FString::Printf(TEXT("%s\n户外基准: %.1f°C | 户外降雨率=%.2f | 亭内人数=%d"), *Header, OutdoorTempC, OutdoorRainRate, ShelteredPlayerCount)
				: FString::Printf(TEXT("%s\nOutdoor: %.1fC | RainRate=%.2f | Sheltered=%d"), *Header, OutdoorTempC, OutdoorRainRate, ShelteredPlayerCount)));
		return;
	}

	UUDSC_WeatherSensorComponent* Sensor = BestCharacter->GetWeatherSensorComponent();
	FUDSC_LocalWeatherSample Sample;
	Sensor->SampleLocalWeather(Sample, false);
	const FUDSC_ThermalSnapshot& Thermal = Sensor->GetThermalSnapshot();

	float LocalHeatDelta = Thermal.LocalHeatDeltaCelsius;
	if (FMath::IsNearlyZero(LocalHeatDelta))
	{
		if (UUDSC_HeatSourceSubsystem* HeatSub = World->GetSubsystem<UUDSC_HeatSourceSubsystem>())
		{
			LocalHeatDelta = HeatSub->GetTemperatureDeltaAtLocation(BestCharacter->GetActorLocation());
		}
	}
	const float EffectiveTemp = !FMath::IsNearlyZero(Thermal.EffectiveTemperatureCelsius - 20.0f) || Thermal.AmbientTemperatureCelsius != 20.0f
		? Thermal.EffectiveTemperatureCelsius
		: UUDSC_WeatherSensorComponent::CalculateEffectiveTemperatureCelsius(
			Sample.TemperatureCelsius, Sample.Wetness, Sample.WindExposure, 6.0f, 4.0f, LocalHeatDelta);

	if (bCachedUseChinese)
	{
		PavilionLabelTextComp->SetText(FText::FromString(FString::Printf(
			TEXT("%s (亭内玩家:%d)\n户外环境: %.1f°C (淋雨=%.2f)  对比  角色实时传感: 遮蔽度=%.2f | 淋雨=%.2f\n湿润=%.2f | 热源加成=+%.1f°C | 角色体感温度=%.1f°C"),
			*Header, ShelteredPlayerCount, OutdoorTempC, OutdoorRainRate,
			Sample.InteriorAlpha, Sample.DirectRainHit, Sample.Wetness, LocalHeatDelta, EffectiveTemp)));
	}
	else
	{
		PavilionLabelTextComp->SetText(FText::FromString(FString::Printf(
			TEXT("%s (In Pavilion:%d)\nOutdoor: %.1fC (Rain=%.2f)  vs  Player Sensor: InteriorAlpha=%.2f | DirectRain=%.2f\nWetness=%.2f | LocalHeat=+%.1fC | EffectiveTemp=%.1fC"),
			*Header, ShelteredPlayerCount, OutdoorTempC, OutdoorRainRate,
			Sample.InteriorAlpha, Sample.DirectRainHit, Sample.Wetness, LocalHeatDelta, EffectiveTemp)));
	}
}

// ============================================================================
// AUDSC_LevelCropPlotActor
// ============================================================================

AUDSC_LevelCropPlotActor::AUDSC_LevelCropPlotActor()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeFinder(TEXT("/Engine/BasicShapes/Cone.Cone"));

	SoilBedMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SoilBedMesh"));
	SoilBedMesh->SetupAttachment(SceneRoot);
	SoilBedMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 20.0f));
	SoilBedMesh->SetRelativeScale3D(FVector(2.8f, 2.2f, 0.4f));
	SoilBedMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	if (CubeFinder.Succeeded()) SoilBedMesh->SetStaticMesh(CubeFinder.Object);

	const FVector SproutOffsets[4] = {
		FVector(-65.0f, -45.0f, 52.0f),
		FVector(65.0f, -45.0f, 52.0f),
		FVector(-65.0f, 45.0f, 52.0f),
		FVector(65.0f, 45.0f, 52.0f)
	};

	for (int32 i = 0; i < 4; ++i)
	{
		const FName CompName(*FString::Printf(TEXT("CropSproutMesh_%d"), i));
		UStaticMeshComponent* Sprout = CreateDefaultSubobject<UStaticMeshComponent>(CompName);
		Sprout->SetupAttachment(SceneRoot);
		Sprout->SetRelativeLocation(SproutOffsets[i]);
		Sprout->SetRelativeScale3D(FVector(0.32f, 0.32f, 0.45f));
		Sprout->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		if (ConeFinder.Succeeded()) Sprout->SetStaticMesh(ConeFinder.Object);
		CropSproutMeshes.Add(Sprout);
	}

	PlotInfoTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("PlotInfoTextComp"));
	PlotInfoTextComp->SetupAttachment(SceneRoot);
	PlotInfoTextComp->SetRelativeLocation(FVector(0.0f, 0.0f, 165.0f));
	PlotInfoTextComp->SetHorizontalAlignment(EHTA_Center);
	PlotInfoTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	PlotInfoTextComp->SetWorldSize(20.0f);
	PlotInfoTextComp->SetTextRenderColor(FColor(145, 255, 160, 255));
}

void AUDSC_LevelCropPlotActor::BeginPlay()
{
	Super::BeginPlay();
	bCachedUseChinese = UDSCLevelActorVisuals::ResolveLocalUseChinese(this, bCachedUseChinese);
	SoilMID = UDSCLevelActorVisuals::ApplyTintedBasicMaterial(SoilBedMesh, FLinearColor(0.34f, 0.22f, 0.11f, 1.0f));
	SproutMIDs.Reset();
	for (UStaticMeshComponent* Sprout : CropSproutMeshes)
	{
		SproutMIDs.Add(UDSCLevelActorVisuals::ApplyTintedBasicMaterial(Sprout, FLinearColor(0.22f, 0.65f, 0.20f, 1.0f)));
	}
	EnsureBoundToTimeWeather();
	if (!HasAuthority() || BoundComp.IsValid()) SetActorTickEnabled(false);
	UpdatePlotVisuals();
	FUDSC_LevelFontUtils::SetupChinese3DText(PlotInfoTextComp, this);
}

void AUDSC_LevelCropPlotActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UUDSC_TimeWeatherComponent* TW = BoundComp.Get())
	{
		TW->OnDayAdvancedNative.RemoveAll(this);
	}
	BoundComp.Reset();
	Super::EndPlay(EndPlayReason);
}

void AUDSC_LevelCropPlotActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (HasAuthority() && !BoundComp.IsValid()) EnsureBoundToTimeWeather();
	if (!HasAuthority() || BoundComp.IsValid()) SetActorTickEnabled(false);
}

void AUDSC_LevelCropPlotActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUDSC_LevelCropPlotActor, TotalDaysObserved);
	DOREPLIFETIME(AUDSC_LevelCropPlotActor, RainyWateredDaysCount);
	DOREPLIFETIME(AUDSC_LevelCropPlotActor, CropGrowthStage);
	DOREPLIFETIME(AUDSC_LevelCropPlotActor, bIsSoilWatered);
	DOREPLIFETIME(AUDSC_LevelCropPlotActor, LastObservedSeasonId);
}

void AUDSC_LevelCropPlotActor::OnRep_CropState()
{
	UpdatePlotVisuals();
}

void AUDSC_LevelCropPlotActor::EnsureBoundToTimeWeather()
{
	if (!HasAuthority() || BoundComp.IsValid()) return;
	UWorld* World = GetWorld();
	if (!World) return;
	AGameStateBase* GS = World->GetGameState();
	if (!GS) return;
	if (UUDSC_TimeWeatherComponent* Comp = GS->FindComponentByClass<UUDSC_TimeWeatherComponent>())
	{
		Comp->OnDayAdvancedNative.RemoveAll(this);
		Comp->OnDayAdvancedNative.AddUObject(this, &AUDSC_LevelCropPlotActor::HandleDayAdvanced);
		BoundComp = Comp;
		SetActorTickEnabled(false);
	}
}

void AUDSC_LevelCropPlotActor::HandleDayAdvanced(int32 DaysAdvanced, FName SeasonId, bool bIsRainyWeather)
{
	TotalDaysObserved += FMath::Max(1, DaysAdvanced);
	LastObservedSeasonId = SeasonId;
	bIsSoilWatered = bIsRainyWeather;
	if (bIsRainyWeather)
	{
		RainyWateredDaysCount += FMath::Max(1, DaysAdvanced);
		CropGrowthStage = FMath::Min(CropGrowthStage + 1, 5);
	}
	UpdatePlotVisuals();
}

void AUDSC_LevelCropPlotActor::RefreshDisplayLanguage(bool bUseChinese)
{
	bCachedUseChinese = bUseChinese;
	UpdatePlotVisuals();
}

void AUDSC_LevelCropPlotActor::UpdatePlotVisuals()
{
	const FLinearColor SoilColor = bIsSoilWatered
		? FLinearColor(0.12f, 0.08f, 0.04f, 1.0f)
		: FLinearColor(0.36f, 0.24f, 0.12f, 1.0f);
	if (SoilMID)
	{
		SoilMID->SetVectorParameterValue(TEXT("Color"), SoilColor);
		SoilMID->SetVectorParameterValue(TEXT("BaseColor"), SoilColor);
	}
	else
	{
		SoilMID = UDSCLevelActorVisuals::ApplyTintedBasicMaterial(SoilBedMesh, SoilColor);
	}

	const float StageScaleZ = 0.40f + static_cast<float>(CropGrowthStage) * 0.22f;
	const float StageScaleXY = 0.28f + static_cast<float>(CropGrowthStage) * 0.08f;
	const FLinearColor SproutColor = bIsSoilWatered
		? FLinearColor(0.12f, 0.92f, 0.28f, 1.0f)
		: FLinearColor(0.45f, 0.68f, 0.22f, 1.0f);

	for (int32 i = 0; i < CropSproutMeshes.Num(); ++i)
	{
		if (CropSproutMeshes[i])
		{
			CropSproutMeshes[i]->SetRelativeScale3D(FVector(StageScaleXY, StageScaleXY, StageScaleZ));
		}
		if (SproutMIDs.IsValidIndex(i) && SproutMIDs[i])
		{
			SproutMIDs[i]->SetVectorParameterValue(TEXT("Color"), SproutColor);
			SproutMIDs[i]->SetVectorParameterValue(TEXT("BaseColor"), SproutColor);
		}
	}

	if (PlotInfoTextComp)
	{
		const FString Header = bCachedUseChinese
			? TEXT("[展区 5 农田跨日浇灌试验床]")
			: TEXT("[Zone 5 Crop Plot (OnDayAdvanced Auto-Water)]");
		const FString WaterState = bIsSoilWatered
			? (bCachedUseChinese ? TEXT("湿润已浇灌 (降雨判定: 是)") : TEXT("WATERED (Rainy=TRUE)"))
			: (bCachedUseChinese ? TEXT("干燥待浇水 (降雨判定: 否)") : TEXT("DRY (Rainy=FALSE)"));
		const FString SeasonText = UDSCLevelActorVisuals::LocalizeSeasonName(LastObservedSeasonId, bCachedUseChinese);
		const FString Body = bCachedUseChinese
			? FString::Printf(
				TEXT("%s\n状态=%s | 生长阶段=%d/5\n雨天浇灌=%d 天 / 总观测=%d 天 | 季节=%s"),
				*Header, *WaterState, CropGrowthStage, RainyWateredDaysCount, TotalDaysObserved, *SeasonText)
			: FString::Printf(
				TEXT("%s\nState=%s | Stage=%d/5\nRainyDays=%d / TotalDays=%d | Season=%s"),
				*Header, *WaterState, CropGrowthStage, RainyWateredDaysCount, TotalDaysObserved, *SeasonText);
		PlotInfoTextComp->SetText(FText::FromString(Body));
	}
}

// ============================================================================
// AUDSC_LevelThermalPadActor
// ============================================================================

AUDSC_LevelThermalPadActor::AUDSC_LevelThermalPadActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));

	PadBaseMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PadBaseMesh"));
	PadBaseMesh->SetupAttachment(SceneRoot);
	PadBaseMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 8.0f));
	PadBaseMesh->SetRelativeScale3D(FVector(2.1f, 2.1f, 0.14f));
	PadBaseMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	if (CylinderFinder.Succeeded()) PadBaseMesh->SetStaticMesh(CylinderFinder.Object);

	PadGlowMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PadGlowMesh"));
	PadGlowMesh->SetupAttachment(SceneRoot);
	PadGlowMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 18.0f));
	PadGlowMesh->SetRelativeScale3D(FVector(1.65f, 1.65f, 0.06f));
	PadGlowMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CylinderFinder.Succeeded()) PadGlowMesh->SetStaticMesh(CylinderFinder.Object);

	TriggerBox = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerBox"));
	TriggerBox->SetupAttachment(SceneRoot);
	TriggerBox->SetRelativeLocation(FVector(0.0f, 0.0f, 95.0f));
	TriggerBox->InitBoxExtent(FVector(100.0f, 100.0f, 95.0f));
	TriggerBox->SetCollisionProfileName(TEXT("Trigger"));

	PadLabelTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("PadLabelTextComp"));
	PadLabelTextComp->SetupAttachment(SceneRoot);
	PadLabelTextComp->SetRelativeLocation(FVector(0.0f, 0.0f, 150.0f));
	PadLabelTextComp->SetHorizontalAlignment(EHTA_Center);
	PadLabelTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	PadLabelTextComp->SetWorldSize(19.0f);
}

void AUDSC_LevelThermalPadActor::BeginPlay()
{
	Super::BeginPlay();
	bCachedUseChinese = UDSCLevelActorVisuals::ResolveLocalUseChinese(this, bCachedUseChinese);
	if (TriggerBox)
	{
		TriggerBox->OnComponentBeginOverlap.RemoveAll(this);
		TriggerBox->OnComponentEndOverlap.RemoveAll(this);
		TriggerBox->OnComponentBeginOverlap.AddDynamic(this, &AUDSC_LevelThermalPadActor::OnPadBeginOverlap);
		TriggerBox->OnComponentEndOverlap.AddDynamic(this, &AUDSC_LevelThermalPadActor::OnPadEndOverlap);
	}
	ConfigureThermalPad(bIsFrostPad, bIsFrostPad ? TargetFrostAlpha : TargetHeatAlpha);
	FUDSC_LevelFontUtils::SetupChinese3DText(PadLabelTextComp, this);
}

void AUDSC_LevelThermalPadActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (TriggerBox)
	{
		TriggerBox->OnComponentBeginOverlap.RemoveAll(this);
		TriggerBox->OnComponentEndOverlap.RemoveAll(this);
	}
	Super::EndPlay(EndPlayReason);
}

void AUDSC_LevelThermalPadActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUDSC_LevelThermalPadActor, bIsFrostPad);
	DOREPLIFETIME(AUDSC_LevelThermalPadActor, TargetFrostAlpha);
	DOREPLIFETIME(AUDSC_LevelThermalPadActor, TargetHeatAlpha);
}

void AUDSC_LevelThermalPadActor::OnRep_ThermalPadConfig()
{
	ConfigureThermalPad(bIsFrostPad, bIsFrostPad ? TargetFrostAlpha : TargetHeatAlpha);
}

void AUDSC_LevelThermalPadActor::ConfigureThermalPad(bool bInIsFrostPad, float InAlpha)
{
	bIsFrostPad = bInIsFrostPad;
	const float ClampedAlpha = FMath::Clamp(InAlpha, 0.0f, 1.0f);
	TargetFrostAlpha = bIsFrostPad ? ClampedAlpha : 0.0f;
	TargetHeatAlpha = bIsFrostPad ? 0.0f : ClampedAlpha;

	const FLinearColor BaseColor = bIsFrostPad
		? FLinearColor(0.08f, 0.32f, 0.68f, 1.0f)
		: FLinearColor(0.68f, 0.24f, 0.06f, 1.0f);
	const FLinearColor GlowColor = bIsFrostPad
		? FLinearColor(0.32f, 0.85f, 1.0f, 1.0f)
		: FLinearColor(1.0f, 0.52f, 0.14f, 1.0f);

	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(PadBaseMesh, BaseColor);
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(PadGlowMesh, GlowColor);
	if (PadLabelTextComp)
	{
		PadLabelTextComp->SetTextRenderColor(GlowColor.ToFColor(true));
	}
	RefreshDisplayLanguage(bCachedUseChinese);
}

void AUDSC_LevelThermalPadActor::RefreshDisplayLanguage(bool bUseChinese)
{
	bCachedUseChinese = bUseChinese;
	if (!PadLabelTextComp) return;
	if (bIsFrostPad)
	{
		PadLabelTextComp->SetText(FText::FromString(
			bUseChinese
				? FString::Printf(TEXT("[寒霜踏板]\n踏上触发寒霜强度=%.2f\n离开自动清除镜头冷热反馈"), TargetFrostAlpha)
				: FString::Printf(TEXT("[Blue Frost Step-Pad]\nStep on: FrostAlpha=%.2f\nStep off: ClearThermal"), TargetFrostAlpha)));
	}
	else
	{
		PadLabelTextComp->SetText(FText::FromString(
			bUseChinese
				? FString::Printf(TEXT("[热浪踏板]\n踏上触发热浪强度=%.2f\n离开自动清除镜头冷热反馈"), TargetHeatAlpha)
				: FString::Printf(TEXT("[Orange Heat Step-Pad]\nStep on: HeatAlpha=%.2f\nStep off: ClearThermal"), TargetHeatAlpha)));
	}
}

void AUDSC_LevelThermalPadActor::ApplyThermalPadToCharacter(AUDSC_LevelCharacter* InChar, bool bEntering)
{
	if (!InChar) return;
	if (!InChar->GetWeatherSensorComponent()) return;

	if (bEntering)
	{
		InChar->SetManualScreenThermalFeedback(TargetFrostAlpha, TargetHeatAlpha);
		if (AUDSC_LevelPlayerController* PC = Cast<AUDSC_LevelPlayerController>(InChar->GetController()))
		{
			if (PC->IsLocalController() && PC->GetHUDWidget())
			{
				const bool bZh = PC->IsUsingChinese();
				PC->GetHUDWidget()->ShowActionToast(
					bZh
						? (bIsFrostPad
							? FString::Printf(TEXT("已触发寒霜踏板: 寒霜强度=%.2f"), TargetFrostAlpha)
							: FString::Printf(TEXT("已触发热浪踏板: 热浪强度=%.2f"), TargetHeatAlpha))
						: (bIsFrostPad
							? FString::Printf(TEXT("Frost Pad Activated: FrostAlpha=%.2f"), TargetFrostAlpha)
							: FString::Printf(TEXT("Heat Pad Activated: HeatAlpha=%.2f"), TargetHeatAlpha)));
			}
		}
	}
	else
	{
		InChar->ClearManualScreenThermalFeedback();
	}
}

void AUDSC_LevelThermalPadActor::OnPadBeginOverlap(
	UPrimitiveComponent* OverlappedComp,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex,
	bool bFromSweep,
	const FHitResult& SweepResult)
{
	if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(OtherActor))
	{
		if (Char->IsLocallyControlled() || !Char->GetController()) ApplyThermalPadToCharacter(Char, true);
	}
}

void AUDSC_LevelThermalPadActor::OnPadEndOverlap(
	UPrimitiveComponent* OverlappedComp,
	AActor* OtherActor,
	UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex)
{
	if (AUDSC_LevelCharacter* Char = Cast<AUDSC_LevelCharacter>(OtherActor))
	{
		if (Char->IsLocallyControlled() || !Char->GetController()) ApplyThermalPadToCharacter(Char, false);
	}
}

// ============================================================================
// AUDSC_LevelMockEnvironmentActor
// ============================================================================

AUDSC_LevelMockEnvironmentActor::AUDSC_LevelMockEnvironmentActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	Tags.Add(FName(TEXT("UDSC_KeepEnvironment")));
	Tags.Add(FName(TEXT("UDSC.MockTelemetry")));

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));

	OrbMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("OrbMesh"));
	OrbMesh->SetupAttachment(SceneRoot);
	OrbMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 125.0f));
	OrbMesh->SetRelativeScale3D(FVector(1.35f, 1.35f, 1.35f));
	OrbMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	if (SphereFinder.Succeeded()) OrbMesh->SetStaticMesh(SphereFinder.Object);

	OrbLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("OrbLight"));
	OrbLight->SetupAttachment(OrbMesh);
	OrbLight->SetIntensity(3500.0f);
	OrbLight->SetAttenuationRadius(520.0f);

	InfoTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("InfoTextComp"));
	InfoTextComp->SetupAttachment(SceneRoot);
	InfoTextComp->SetRelativeLocation(FVector(0.0f, 0.0f, 240.0f));
	InfoTextComp->SetHorizontalAlignment(EHTA_Center);
	InfoTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	InfoTextComp->SetWorldSize(19.0f);
	InfoTextComp->SetTextRenderColor(FColor(255, 235, 150, 255));
}

void AUDSC_LevelMockEnvironmentActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, bIsSkyActor);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, bIsActiveSkyDriver);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, TimeOfDay);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, CloudCoverage);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, CloudSpeed);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, Rain);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, Snow);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, WindIntensity);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, WindDirection);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, MaterialWetness);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, MaxMaterialWetness);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, MaxMaterialSnowCoverage);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, DaytimeLightningFlashIntensity);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, bCloudCoverageManualOverride);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, RefreshCallCount);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, LightningStrikeCallCount);
	DOREPLIFETIME(AUDSC_LevelMockEnvironmentActor, ResumeTransitionCallCount);
}

void AUDSC_LevelMockEnvironmentActor::OnRep_MockTelemetry()
{
	const FLinearColor Color = bIsActiveSkyDriver
		? FLinearColor(0.98f, 0.72f, 0.18f, 1.0f)
		: FLinearColor(0.24f, 0.76f, 0.98f, 1.0f);
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(OrbMesh, Color);
	if (OrbLight) OrbLight->SetLightColor(Color);
	RefreshReadout(bCachedUseChinese);
}

void AUDSC_LevelMockEnvironmentActor::ConfigureMockRole(bool bInIsSkyActor, bool bExposeUDSTags)
{
	bIsSkyActor = bInIsSkyActor;
	SetActiveAsReflectionDriver(bExposeUDSTags);
}

void AUDSC_LevelMockEnvironmentActor::SetActiveAsReflectionDriver(bool bInActiveDriver)
{
	bIsActiveSkyDriver = bInActiveDriver;
	Tags.Reset();
	Tags.Add(FName(TEXT("UDSC_KeepEnvironment")));
	Tags.Add(FName(TEXT("UDSC.MockTelemetry")));
	if (bIsActiveSkyDriver)
	{
		Tags.Add(FName(TEXT("Ultra_Dynamic_Sky")));
		Tags.Add(FName(TEXT("UltraDynamicSky")));
		Tags.Add(FName(TEXT("Ultra_Dynamic_Weather")));
		Tags.Add(FName(TEXT("UltraDynamicWeather")));
	}
	SetActorTickEnabled(bIsActiveSkyDriver);
	OnRep_MockTelemetry();
}

void AUDSC_LevelMockEnvironmentActor::RefreshReadout(bool bUseChinese)
{
	bCachedUseChinese = bUseChinese;
	if (!InfoTextComp) return;

	const TCHAR* ModeBadge = bIsActiveSkyDriver
		? (bUseChinese ? TEXT("当前驱动靶") : TEXT("ACTIVE REFLECTION DRIVER"))
		: (bUseChinese ? TEXT("只读遥测靶 (真实系统激活中)") : TEXT("PASSIVE INSPECTOR (Real UDS Active)"));

	InfoTextComp->SetText(FText::FromString(
		bUseChinese
			? FString::Printf(
				TEXT("[展区 4 · 27字段反射遥测靶 | %s]\n天空: 时刻=%.1f | 云量=%.2f | 云速=%.2f | 体积雾=%s\n气象: 风力=%.2f | 最大湿润=%.2f | 雷击=%d | 过渡续播=%d | 刷新调用=%d"),
				ModeBadge, TimeOfDay, CloudCoverage, CloudSpeed,
				bUseVolumetricFog ? TEXT("开启") : TEXT("关闭"),
				WindIntensity, MaxMaterialWetness,
				LightningStrikeCallCount, ResumeTransitionCallCount, RefreshCallCount)
			: FString::Printf(
				TEXT("[Zone 4 Mock Sky/Weather Telemetry | %s]\nSky: Time=%.1f | CloudCov=%.2f | CloudSpeed=%.2f | VolFog=%s\nUDW: Wind=%.2f | MaxWet=%.2f | Strikes=%d | Resumes=%d | Calls=%d"),
				ModeBadge, TimeOfDay, CloudCoverage, CloudSpeed,
				bUseVolumetricFog ? TEXT("ON") : TEXT("OFF"),
				WindIntensity, MaxMaterialWetness,
				LightningStrikeCallCount, ResumeTransitionCallCount, RefreshCallCount)));
}

void AUDSC_LevelMockEnvironmentActor::BeginPlay()
{
	Super::BeginPlay();
	bCachedUseChinese = UDSCLevelActorVisuals::ResolveLocalUseChinese(this, bCachedUseChinese);
	SetActorTickEnabled(bIsActiveSkyDriver);
	OnRep_MockTelemetry();
	FUDSC_LevelFontUtils::SetupChinese3DText(InfoTextComp, this);
	if (!HasAuthority())
	{
		if (AUDSC_LevelGameState* LevelGS = AUDSC_LevelGameState::Get(this))
		{
			LevelGS->RefreshSkyEnvironmentRig();
		}
	}
}

void AUDSC_LevelMockEnvironmentActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bIsActiveSkyDriver || !bAnimateTimeOfDay || bDisableAllRuntimeUpdating || bUseSystemTime) return;
	if (DeltaSeconds <= 0.0f || TimeSpeed <= KINDA_SMALL_NUMBER) return;

	double RatePerSecond = 0.0;
	if (bSimulateRealSun)
	{
		RatePerSecond = (static_cast<double>(TimeSpeed) * 100.0 / 3600.0) * static_cast<double>(SimulationSpeed);
	}
	else
	{
		const double DaySpan = FMath::Clamp(static_cast<double>(DuskTime - DawnTime), 1.0, 2399.0);
		const double NightSpan = 2400.0 - DaySpan;
		const bool bIsDay = (TimeOfDay > DawnTime) && (TimeOfDay < DuskTime);
		const double ActiveSpan = bIsDay ? DaySpan : NightSpan;
		const double ActiveMinutes = FMath::Max(0.0001, static_cast<double>(bIsDay ? DayLength : NightLength));
		RatePerSecond = ((static_cast<double>(TimeSpeed) / 60.0) * ActiveSpan) / ActiveMinutes;
	}

	const double Wrapped = FMath::Fmod(static_cast<double>(TimeOfDay) + RatePerSecond * static_cast<double>(DeltaSeconds), 2400.0);
	TimeOfDay = static_cast<float>(Wrapped < 0.0 ? Wrapped + 2400.0 : Wrapped);
	SunWorldRotation = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(TimeOfDay, Latitude, Longitude);
}

// ============================================================================
// AUDSC_LevelFallbackSkyActor
// ============================================================================

AUDSC_LevelFallbackSkyActor::AUDSC_LevelFallbackSkyActor()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;

	Tags.Add(FName(TEXT("UDSC.FallbackSky")));
	Tags.Add(FName(TEXT("UDSC_KeepEnvironment")));

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	SkyAtmosphereComp = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("SkyAtmosphereComp"));
	SkyAtmosphereComp->SetupAttachment(SceneRoot);
	SkyAtmosphereComp->SetMobility(EComponentMobility::Movable);

	SunLightComp = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("SunLightComp"));
	SunLightComp->SetupAttachment(SceneRoot);
	SunLightComp->SetMobility(EComponentMobility::Movable);
	SunLightComp->SetAtmosphereSunLight(true);
	SunLightComp->SetAtmosphereSunLightIndex(0);
	SunLightComp->SetIntensity(8.5f);
	SunLightComp->SetLightColor(FLinearColor(1.0f, 0.96f, 0.88f, 1.0f));
	SunLightComp->SetCastShadows(true);
	SunLightComp->SetRelativeRotation(FRotator(-42.0f, 135.0f, 0.0f));

	SkyLightComp = CreateDefaultSubobject<USkyLightComponent>(TEXT("SkyLightComp"));
	SkyLightComp->SetupAttachment(SceneRoot);
	SkyLightComp->SetMobility(EComponentMobility::Movable);
	SkyLightComp->bRealTimeCapture = true;
	SkyLightComp->SetIntensity(1.25f);
	SkyLightComp->bLowerHemisphereIsBlack = false;
	SkyLightComp->LowerHemisphereColor = FLinearColor(0.06f, 0.08f, 0.12f, 1.0f);

	HeightFogComp = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("HeightFogComp"));
	HeightFogComp->SetupAttachment(SceneRoot);
	HeightFogComp->SetMobility(EComponentMobility::Movable);
	HeightFogComp->SetFogDensity(0.014f);
	HeightFogComp->SetFogHeightFalloff(0.18f);
	HeightFogComp->SetFogInscatteringColor(FLinearColor(0.32f, 0.48f, 0.72f, 1.0f));
	HeightFogComp->SetVolumetricFog(true);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	SunOrbVisualMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SunOrbVisualMesh"));
	SunOrbVisualMesh->SetupAttachment(SceneRoot);
	SunOrbVisualMesh->SetMobility(EComponentMobility::Movable);
	SunOrbVisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SunOrbVisualMesh->SetCastShadow(false);
	SunOrbVisualMesh->SetRelativeScale3D(FVector(5.5f, 5.5f, 5.5f));
	if (SphereFinder.Succeeded()) SunOrbVisualMesh->SetStaticMesh(SphereFinder.Object);
}

void AUDSC_LevelFallbackSkyActor::BeginPlay()
{
	Super::BeginPlay();
	SunOrbMID = UDSCLevelActorVisuals::ApplyTintedBasicMaterial(SunOrbVisualMesh, FLinearColor(2.5f, 1.95f, 0.85f, 1.0f));
	SetFallbackSkyEnabled(bFallbackSkyEnabled);
	if (IsRunningDedicatedServer()) SetActorTickEnabled(false);
	if (bFallbackSkyEnabled) SyncSkyToCurrentTimeAndWeather(0.0f, true);
}

void AUDSC_LevelFallbackSkyActor::SetFallbackSkyEnabled(bool bEnabled)
{
	bFallbackSkyEnabled = bEnabled;
	SetActorHiddenInGame(!bEnabled);
	SetActorTickEnabled(bEnabled && !IsRunningDedicatedServer());

	if (SkyAtmosphereComp) SkyAtmosphereComp->SetVisibility(bEnabled, true);
	if (SunLightComp) SunLightComp->SetVisibility(bEnabled, true);
	if (SkyLightComp) SkyLightComp->SetVisibility(bEnabled, true);
	if (HeightFogComp) HeightFogComp->SetVisibility(bEnabled, true);
	if (SunOrbVisualMesh) SunOrbVisualMesh->SetVisibility(bEnabled, true);

	if (bEnabled) SyncSkyToCurrentTimeAndWeather(0.0f, true);
}

void AUDSC_LevelFallbackSkyActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bFallbackSkyEnabled) return;
	SyncSkyToCurrentTimeAndWeather(DeltaSeconds, false);
}

void AUDSC_LevelFallbackSkyActor::SyncSkyToCurrentTimeAndWeather(float DeltaSeconds, bool bSnapImmediate)
{
	float UDSScaleTime = LocalVisualTimeOfDay;
	EUDSC_WeatherFamily WeatherFamily = EUDSC_WeatherFamily::Clear;

	if (AUDSC_LevelGameState* LevelGS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = LevelGS->GetTimeWeatherComponent())
		{
			const FUDSC_TimeWeatherState& St = TW->GetState();
			WeatherFamily = St.WeatherFamily;

			const float AuthTargetUDSTime = TW->HasAuthority()
				? TW->CalculateContinuousUDSTimeOfDay()
				: UUDSC_TimeWeatherComponent::TimeOfDayToUDSScale(St.TimeOfDay);
			const bool bShouldAnimate = TW->ShouldAnimateUDSTimeOfDay();
			const bool bJumpDetected = !bLocalVisualTimeInitialized
				|| bSnapImmediate
				|| (LastObservedTimeJumpSerial != St.TimeJumpSerial)
				|| (!bShouldAnimate && St.bClockStopReached);

			if (bJumpDetected)
			{
				LocalVisualTimeOfDay = AuthTargetUDSTime;
				bLocalVisualTimeInitialized = true;
				LastObservedTimeJumpSerial = St.TimeJumpSerial;
			}
			else if (bShouldAnimate && DeltaSeconds > 0.0f)
			{
				const float RatePerSec = (2400.0f * FMath::Max(0.0f, St.TimeSpeed)) / FMath::Max(1.0f, St.FullDayRealSeconds);
				const float Wrapped = FMath::Fmod(LocalVisualTimeOfDay + RatePerSec * DeltaSeconds, 2400.0f);
				LocalVisualTimeOfDay = Wrapped < 0.0f ? Wrapped + 2400.0f : Wrapped;

				// Correct on both Server and Clients if severe drift (> 60 UDS units) occurs
				if (UUDSC_TimeWeatherComponent::CalculateUDSCircularDifference(LocalVisualTimeOfDay, AuthTargetUDSTime) > 60.0f)
				{
					LocalVisualTimeOfDay = AuthTargetUDSTime;
				}
			}

			UDSScaleTime = LocalVisualTimeOfDay;
		}
	}

	const FRotator SolarRot = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(UDSScaleTime);
	const FVector SunDir = SolarRot.Vector();
	const float SolarSinElev = FMath::Clamp(static_cast<float>(SunDir.Z), -1.0f, 1.0f);

	// At deep night, pivot directional light to gentle overhead moonlight so the arena is never pitch-black;
	// during day, shine directional light FROM the sun TOWARD the ground (-SunDir).
	const bool bIsNight = (SolarSinElev < -0.02f);
	const FRotator TargetLightRot = bIsNight
		? FRotator(-42.0f, SolarRot.Yaw + 180.0f, 0.0f)
		: (-SunDir).Rotation();

	if (SunLightComp)
	{
		const FRotator CurrRot = SunLightComp->GetComponentRotation();
		const FRotator NewRot = (bSnapImmediate || DeltaSeconds <= 0.0f)
			? TargetLightRot
			: FMath::RInterpTo(CurrRot, TargetLightRot, DeltaSeconds, 18.0f);
		SunLightComp->SetWorldRotation(NewRot);
	}

	float WeatherLightScale = 1.0f;
	float TargetFogDensity = 0.012f;
	FLinearColor FogTint(0.34f, 0.50f, 0.74f, 1.0f);
	FLinearColor WeatherLightTint(1.0f, 0.96f, 0.88f, 1.0f);

	switch (WeatherFamily)
	{
	case EUDSC_WeatherFamily::Cloudy:
		WeatherLightScale = 0.72f;
		TargetFogDensity = 0.022f;
		FogTint = FLinearColor(0.36f, 0.42f, 0.50f, 1.0f);
		WeatherLightTint = FLinearColor(0.86f, 0.90f, 0.96f, 1.0f);
		break;
	case EUDSC_WeatherFamily::Fog:
		WeatherLightScale = 0.55f;
		TargetFogDensity = 0.055f;
		FogTint = FLinearColor(0.48f, 0.52f, 0.58f, 1.0f);
		WeatherLightTint = FLinearColor(0.84f, 0.88f, 0.92f, 1.0f);
		break;
	case EUDSC_WeatherFamily::Rain:
		WeatherLightScale = 0.48f;
		TargetFogDensity = 0.036f;
		FogTint = FLinearColor(0.22f, 0.30f, 0.42f, 1.0f);
		WeatherLightTint = FLinearColor(0.72f, 0.82f, 0.95f, 1.0f);
		break;
	case EUDSC_WeatherFamily::Storm:
		WeatherLightScale = 0.36f;
		TargetFogDensity = 0.048f;
		FogTint = FLinearColor(0.16f, 0.22f, 0.34f, 1.0f);
		WeatherLightTint = FLinearColor(0.62f, 0.72f, 0.92f, 1.0f);
		break;
	case EUDSC_WeatherFamily::Snow:
		WeatherLightScale = 0.66f;
		TargetFogDensity = 0.042f;
		FogTint = FLinearColor(0.55f, 0.64f, 0.76f, 1.0f);
		WeatherLightTint = FLinearColor(0.85f, 0.93f, 1.0f, 1.0f);
		break;
	case EUDSC_WeatherFamily::Dust:
		WeatherLightScale = 0.58f;
		TargetFogDensity = 0.050f;
		FogTint = FLinearColor(0.62f, 0.46f, 0.28f, 1.0f);
		WeatherLightTint = FLinearColor(1.0f, 0.82f, 0.58f, 1.0f);
		break;
	case EUDSC_WeatherFamily::Clear:
	default:
		break;
	}

	const float DayAlpha = FMath::GetMappedRangeValueClamped(FVector2D(-0.08f, 0.25f), FVector2D(0.0f, 1.0f), SolarSinElev);
	const float GoldenHourAlpha = 1.0f - FMath::Abs(FMath::GetMappedRangeValueClamped(FVector2D(-0.04f, 0.28f), FVector2D(-1.0f, 1.0f), SolarSinElev));

	const FLinearColor NoonColor = WeatherLightTint;
	const FLinearColor SunsetColor(1.0f, 0.56f, 0.26f, 1.0f);
	const FLinearColor MoonlightColor(0.45f, 0.60f, 0.92f, 1.0f);

	const FLinearColor DayLightColor = FMath::Lerp(NoonColor, SunsetColor, GoldenHourAlpha * 0.65f);
	const FLinearColor FinalLightColor = FMath::Lerp(MoonlightColor, DayLightColor, DayAlpha);
	const float FinalSunIntensity = FMath::Lerp(1.15f, 9.2f, DayAlpha) * WeatherLightScale;
	const float FinalSkyIntensity = FMath::Lerp(0.65f, 1.35f, DayAlpha) * FMath::Lerp(0.75f, 1.0f, WeatherLightScale);

	if (SunLightComp)
	{
		SunLightComp->SetIntensity(FinalSunIntensity);
		SunLightComp->SetLightColor(FinalLightColor);
	}
	if (SkyLightComp)
	{
		SkyLightComp->SetIntensity(FinalSkyIntensity);
		SkyLightComp->SetLightColor(FMath::Lerp(FLinearColor(0.42f, 0.54f, 0.82f, 1.0f), FLinearColor::White, DayAlpha));
	}
	if (HeightFogComp)
	{
		HeightFogComp->SetFogDensity(TargetFogDensity);
		HeightFogComp->SetFogInscatteringColor(FogTint * FMath::Lerp(0.28f, 1.0f, DayAlpha));
	}
	if (SunOrbVisualMesh)
	{
		const FVector OrbDir = SunDir;
		SunOrbVisualMesh->SetRelativeLocation(OrbDir * 8500.0f + FVector(0.0f, 0.0f, 600.0f));
		SunOrbVisualMesh->SetVisibility(bFallbackSkyEnabled && SolarSinElev > -0.06f);
		UDSCLevelActorVisuals::SetMIDColor(SunOrbMID, FMath::Lerp(SunsetColor, FLinearColor(1.0f, 0.92f, 0.55f, 1.0f), DayAlpha));
	}
}

// ============================================================================
// AUDSC_LevelBedExhibitActor
// ============================================================================

AUDSC_LevelBedExhibitActor::AUDSC_LevelBedExhibitActor()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	Tags.Add(FName(TEXT("UDSC_KeepEnvironment")));

	WakeLocOffset = FVector(0.0f, 138.0f, 98.0f);
	WakeRotOffset = FRotator(0.0f, -90.0f, 0.0f);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));

	if (RootMeshComponent)
	{
		if (CubeFinder.Succeeded()) RootMeshComponent->SetStaticMesh(CubeFinder.Object);
		RootMeshComponent->SetRelativeLocation(FVector(0.0f, 0.0f, 22.0f));
		RootMeshComponent->SetRelativeScale3D(FVector(2.25f, 1.32f, 0.36f));
		RootMeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		RootMeshComponent->SetCollisionResponseToAllChannels(ECR_Block);
	}

	HeadboardMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("HeadboardMesh"));
	HeadboardMesh->SetupAttachment(SceneRoot);
	HeadboardMesh->SetRelativeLocation(FVector(-106.0f, 0.0f, 62.0f));
	HeadboardMesh->SetRelativeScale3D(FVector(0.14f, 1.34f, 0.85f));
	HeadboardMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	HeadboardMesh->SetCollisionResponseToAllChannels(ECR_Block);
	if (CubeFinder.Succeeded()) HeadboardMesh->SetStaticMesh(CubeFinder.Object);

	MattressMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MattressMesh"));
	MattressMesh->SetupAttachment(SceneRoot);
	MattressMesh->SetRelativeLocation(FVector(4.0f, 0.0f, 46.0f));
	MattressMesh->SetRelativeScale3D(FVector(2.05f, 1.18f, 0.22f));
	MattressMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	MattressMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	MattressMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	if (CubeFinder.Succeeded()) MattressMesh->SetStaticMesh(CubeFinder.Object);

	PillowMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PillowMesh"));
	PillowMesh->SetupAttachment(SceneRoot);
	PillowMesh->SetRelativeLocation(FVector(-72.0f, 0.0f, 62.0f));
	PillowMesh->SetRelativeScale3D(FVector(0.42f, 0.88f, 0.14f));
	PillowMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CubeFinder.Succeeded()) PillowMesh->SetStaticMesh(CubeFinder.Object);

	BedStatusTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("BedStatusTextComp"));
	BedStatusTextComp->SetupAttachment(SceneRoot);
	BedStatusTextComp->SetRelativeLocation(FVector(0.0f, 0.0f, 152.0f));
	BedStatusTextComp->SetHorizontalAlignment(EHTA_Center);
	BedStatusTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	BedStatusTextComp->SetWorldSize(19.0f);
	BedStatusTextComp->SetTextRenderColor(FColor(185, 245, 255, 255));
}

void AUDSC_LevelBedExhibitActor::BeginPlay()
{
	Super::BeginPlay();
	if (IsRunningDedicatedServer()) SetActorTickEnabled(false);
	bCachedUseChinese = UDSCLevelActorVisuals::ResolveLocalUseChinese(this, bCachedUseChinese);
	OnRep_BedConfig();
	FUDSC_LevelFontUtils::SetupChinese3DText(BedStatusTextComp, this);
}

void AUDSC_LevelBedExhibitActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	StatusRefreshAccumulator += DeltaSeconds;
	if (StatusRefreshAccumulator >= 0.35f)
	{
		StatusRefreshAccumulator = 0.0f;
		RefreshBedStatusDisplay();
	}
}

void AUDSC_LevelBedExhibitActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUDSC_LevelBedExhibitActor, BedIndex);
	DOREPLIFETIME(AUDSC_LevelBedExhibitActor, ReplicatedBedGuid);
}

void AUDSC_LevelBedExhibitActor::ConfigureBedExhibit(int32 InBedIndex, const FGuid& InBedGuid)
{
	BedIndex = InBedIndex;
	ReplicatedBedGuid = InBedGuid.IsValid() ? InBedGuid : FGuid::NewGuid();
	SetPlacedObjectId(ReplicatedBedGuid);
	OnRep_BedConfig();
}

void AUDSC_LevelBedExhibitActor::OnRep_BedConfig()
{
	if (ReplicatedBedGuid.IsValid()) SetPlacedObjectId(ReplicatedBedGuid);

	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(RootMeshComponent, FLinearColor(0.28f, 0.17f, 0.09f, 1.0f));
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(HeadboardMesh, FLinearColor(0.24f, 0.14f, 0.07f, 1.0f));
	const FLinearColor BlanketColor = (BedIndex % 2 == 1)
		? FLinearColor(0.18f, 0.52f, 0.86f, 1.0f)
		: FLinearColor(0.22f, 0.72f, 0.56f, 1.0f);
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(MattressMesh, BlanketColor);
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(PillowMesh, FLinearColor(0.92f, 0.94f, 0.98f, 1.0f));
	RefreshBedStatusDisplay();
}

void AUDSC_LevelBedExhibitActor::RefreshDisplayLanguage(bool bUseChinese)
{
	bCachedUseChinese = bUseChinese;
	RefreshBedStatusDisplay();
}

FString AUDSC_LevelBedExhibitActor::GetPromptText(bool bUseChinese, bool bViewerIsSleeping) const
{
	int32 SleepingCount = 0;
	int32 ActiveCount = 1;
	if (AUDSC_LevelGameState* LevelGS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = LevelGS->GetTimeWeatherComponent())
		{
			SleepingCount = TW->GetPlayersWaitingForSleepCount();
			ActiveCount = FMath::Max(1, TW->GetActivePlayerCount());
		}
	}

	if (bViewerIsSleeping)
	{
		return bUseChinese
			? FString::Printf(TEXT("按 [F/E] 或 [Space] 起床取消就寝 (当前就寝人数 %d/%d)"), SleepingCount, ActiveCount)
			: FString::Printf(TEXT("Press [F/E] or [Space] Leave Bed (Sleeping %d/%d)"), SleepingCount, ActiveCount);
	}
	return bUseChinese
		? FString::Printf(TEXT("按 [F/E] 上床入睡 [床位 #%d] | 当前就寝人数 %d/%d"), BedIndex, SleepingCount, ActiveCount)
		: FString::Printf(TEXT("Press [F/E] Enter Bed #%d | Sleeping %d/%d"), BedIndex, SleepingCount, ActiveCount);
}

void AUDSC_LevelBedExhibitActor::RefreshBedStatusDisplay()
{
	if (!BedStatusTextComp) return;

	int32 SleepingCount = 0;
	int32 ActiveCount = 1;
	if (AUDSC_LevelGameState* LevelGS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = LevelGS->GetTimeWeatherComponent())
		{
			SleepingCount = TW->GetPlayersWaitingForSleepCount();
			ActiveCount = FMath::Max(1, TW->GetActivePlayerCount());
		}
	}

	const FString StatusStr = bCachedUseChinese
		? FString::Printf(TEXT("[床位 #%d | 多人睡眠测试床]\n[F/E] 上床入睡 / 起床 | 当前就寝人数 %d/%d\n(单人入睡即推进次日；双人需全员入睡共识)"), BedIndex, SleepingCount, ActiveCount)
		: FString::Printf(TEXT("[Bed #%d | AUDSC_BedActor]\n[F/E] Sleep / Leave | Sleeping %d/%d\n(Advances day once all active players sleep)"), BedIndex, SleepingCount, ActiveCount);
	BedStatusTextComp->SetText(FText::FromString(StatusStr));
}

// ============================================================================
// UUDSC_LevelHeatSourceComponent & AUDSC_LevelFireBrazierActor
// ============================================================================

UUDSC_LevelHeatSourceComponent::UUDSC_LevelHeatSourceComponent()
{
	bHeatSourceRequestedEnabled = true;
	bAffectedByRain = true;
	bCanBeExtinguishedByRain = true;
	PeakTemperatureDeltaCelsius = 18.0f;
	EffectiveRadiusCm = 520.0f;
	RainExtinguishExposureThreshold = 0.25f;
	SecondsToExtinguishAtFullRain = 3.5f;
	RainEvaluationPeriodSeconds = 0.5f;
}

void UUDSC_LevelHeatSourceComponent::ConfigureBrazierHeat(
	float InPeakTemperatureDeltaCelsius,
	float InEffectiveRadiusCm,
	float InSecondsToExtinguishAtFullRain,
	float InRainEvaluationPeriodSeconds,
	bool bInAffectedByRain)
{
	PeakTemperatureDeltaCelsius = FMath::Max(0.0f, InPeakTemperatureDeltaCelsius);
	EffectiveRadiusCm = FMath::Max(50.0f, InEffectiveRadiusCm);
	SecondsToExtinguishAtFullRain = FMath::Max(0.25f, InSecondsToExtinguishAtFullRain);
	RainEvaluationPeriodSeconds = FMath::Max(0.25f, InRainEvaluationPeriodSeconds);
	bAffectedByRain = bInAffectedByRain;
	bCanBeExtinguishedByRain = true;

	if (HasBegunPlay() && GetOwner() && GetOwner()->HasAuthority())
	{
		SetHeatSourceEnabled(bHeatSourceRequestedEnabled);
	}
}

AUDSC_LevelFireBrazierActor::AUDSC_LevelFireBrazierActor()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	bAlwaysRelevant = true;
	Tags.Add(FName(TEXT("UDSC_KeepEnvironment")));

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeFinder(TEXT("/Engine/BasicShapes/Cone.Cone"));

	BasinMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BasinMesh"));
	BasinMesh->SetupAttachment(SceneRoot);
	BasinMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 34.0f));
	BasinMesh->SetRelativeScale3D(FVector(1.05f, 1.05f, 0.68f));
	BasinMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	BasinMesh->SetCollisionResponseToAllChannels(ECR_Block);
	if (CylinderFinder.Succeeded()) BasinMesh->SetStaticMesh(CylinderFinder.Object);

	EmberBedMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("EmberBedMesh"));
	EmberBedMesh->SetupAttachment(SceneRoot);
	EmberBedMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 68.0f));
	EmberBedMesh->SetRelativeScale3D(FVector(0.86f, 0.86f, 0.08f));
	EmberBedMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CylinderFinder.Succeeded()) EmberBedMesh->SetStaticMesh(CylinderFinder.Object);

	FlameMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FlameMesh"));
	FlameMesh->SetupAttachment(SceneRoot);
	FlameMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 108.0f));
	FlameMesh->SetRelativeScale3D(FVector(0.62f, 0.62f, 0.95f));
	FlameMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FlameMesh->SetCastShadow(false);
	if (ConeFinder.Succeeded()) FlameMesh->SetStaticMesh(ConeFinder.Object);

	FirePointLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("FirePointLight"));
	FirePointLight->SetupAttachment(SceneRoot);
	FirePointLight->SetRelativeLocation(FVector(0.0f, 0.0f, 135.0f));
	FirePointLight->SetMobility(EComponentMobility::Movable);
	FirePointLight->SetIntensity(4500.0f);
	FirePointLight->SetAttenuationRadius(560.0f);
	FirePointLight->SetLightColor(FLinearColor(1.0f, 0.52f, 0.14f, 1.0f));

	HeatSourceComp = CreateDefaultSubobject<UUDSC_LevelHeatSourceComponent>(TEXT("HeatSourceComp"));
	HeatSourceComp->SetupAttachment(SceneRoot);
	HeatSourceComp->SetRelativeLocation(FVector(0.0f, 0.0f, 80.0f));

	WeatherSensorComp = CreateDefaultSubobject<UUDSC_WeatherSensorComponent>(TEXT("WeatherSensorComp"));
	WeatherSensorComp->SetSampleThrottleInterval(0.05f);
	WeatherStatusComp = CreateDefaultSubobject<UUDSC_LevelWeatherStatusComponent>(TEXT("Actor_Weather_Status"));
	WeatherStatusComp->SetActive(true);
	WeatherSensorComp->SetSensorTarget(WeatherStatusComp);

	BrazierStatusTextComp = CreateDefaultSubobject<UTextRenderComponent>(TEXT("BrazierStatusTextComp"));
	BrazierStatusTextComp->SetupAttachment(SceneRoot);
	BrazierStatusTextComp->SetRelativeLocation(FVector(0.0f, 0.0f, 205.0f));
	BrazierStatusTextComp->SetHorizontalAlignment(EHTA_Center);
	BrazierStatusTextComp->SetVerticalAlignment(EVRTA_TextCenter);
	BrazierStatusTextComp->SetWorldSize(18.0f);
	BrazierStatusTextComp->SetTextRenderColor(FColor(255, 215, 135, 255));
}

void AUDSC_LevelFireBrazierActor::BeginPlay()
{
	Super::BeginPlay();
	bCachedUseChinese = UDSCLevelActorVisuals::ResolveLocalUseChinese(this, bCachedUseChinese);

	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(BasinMesh, FLinearColor(0.14f, 0.13f, 0.15f, 1.0f));
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(EmberBedMesh, FLinearColor(0.45f, 0.14f, 0.04f, 1.0f));
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(FlameMesh, FLinearColor(1.0f, 0.48f, 0.08f, 1.0f));

	if (HeatSourceComp)
	{
		HeatSourceComp->OnHeatSourceStateChanged.RemoveAll(this);
		HeatSourceComp->OnHeatSourceStateChanged.AddDynamic(this, &AUDSC_LevelFireBrazierActor::HandleHeatSourceStateChanged);
		if (HasAuthority())
		{
			HeatSourceComp->ConfigureBrazierHeat(18.0f, 520.0f, 3.5f, 0.5f, true);
			HeatSourceComp->SetHeatSourceEnabled(true);
		}
	}

	UpdateLiveRainExposureStatus();
	if (!IsRunningDedicatedServer()) RefreshFlameVisualsAndReadout();
	FUDSC_LevelFontUtils::SetupChinese3DText(BrazierStatusTextComp, this);
}

void AUDSC_LevelFireBrazierActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HeatSourceComp) HeatSourceComp->OnHeatSourceStateChanged.RemoveAll(this);
	Super::EndPlay(EndPlayReason);
}

void AUDSC_LevelFireBrazierActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const bool bDedicatedServer = IsRunningDedicatedServer();
	if (!bDedicatedServer)
	{
		FlameFlickerPhase += DeltaSeconds * 7.5f;
		if (FlameMesh && HeatSourceComp && HeatSourceComp->IsProducingHeat())
		{
			const float Mult = FMath::Max(0.25f, HeatSourceComp->GetHeatOutputMultiplier());
			const float Pulse = 1.0f + FMath::Sin(FlameFlickerPhase) * 0.07f;
			FlameMesh->SetRelativeScale3D(FVector(0.62f * Mult * Pulse, 0.62f * Mult * Pulse, 0.95f * Mult * Pulse));
			if (FirePointLight) FirePointLight->SetIntensity(4500.0f * Mult * Pulse);
		}
	}

	SensorRefreshAccumulator += DeltaSeconds;
	if (SensorRefreshAccumulator >= 0.2f)
	{
		SensorRefreshAccumulator = 0.0f;
		UpdateLiveRainExposureStatus();
		if (!bDedicatedServer) RefreshFlameVisualsAndReadout();
	}
}

void AUDSC_LevelFireBrazierActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AUDSC_LevelFireBrazierActor, bIsShelteredExhibit);
}

void AUDSC_LevelFireBrazierActor::ConfigureBrazier(bool bInIsShelteredExhibit)
{
	bIsShelteredExhibit = bInIsShelteredExhibit;
	OnRep_BrazierConfig();
}

void AUDSC_LevelFireBrazierActor::OnRep_BrazierConfig()
{
	RefreshFlameVisualsAndReadout();
}

void AUDSC_LevelFireBrazierActor::RelightBrazier()
{
	if (!HasAuthority() || !HeatSourceComp) return;
	UpdateLiveRainExposureStatus();
	HeatSourceComp->SetHeatSourceEnabled(true);
	RefreshFlameVisualsAndReadout();
}

void AUDSC_LevelFireBrazierActor::RefreshDisplayLanguage(bool bUseChinese)
{
	bCachedUseChinese = bUseChinese;
	RefreshFlameVisualsAndReadout();
}

void AUDSC_LevelFireBrazierActor::UpdateLiveRainExposureStatus()
{
	if (!WeatherStatusComp) return;
	WeatherStatusComp->SetActive(true);
	if (WeatherSensorComp) WeatherSensorComp->SetSensorTarget(WeatherStatusComp);

	UWorld* World = GetWorld();
	if (!World) return;

	bool bUnderRoof = false;
	const FVector Loc = GetActorLocation();
	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(UDSCBrazierRoofTrace), false, this);
	FHitResult Hit;
	if (World->LineTraceSingleByChannel(
		Hit,
		Loc + FVector(0.0f, 0.0f, 65.0f),
		Loc + FVector(0.0f, 0.0f, 1600.0f),
		ECC_Visibility,
		TraceParams))
	{
		if (Hit.GetActor() && Hit.GetActor() != this) bUnderRoof = true;
	}

	if (!bUnderRoof)
	{
		for (TActorIterator<AUDSC_LevelShelterPavilion> It(World); It; ++It)
		{
			AUDSC_LevelShelterPavilion* Pavilion = *It;
			if (!Pavilion) continue;
			const FVector LocalPos = Pavilion->GetActorTransform().InverseTransformPosition(Loc);
			if (FMath::Abs(LocalPos.X) <= 250.0f && FMath::Abs(LocalPos.Y) <= 250.0f && LocalPos.Z >= -50.0f && LocalPos.Z <= 390.0f)
			{
				bUnderRoof = true;
				break;
			}
		}
	}

	const float ShelterAlpha = bUnderRoof ? 1.0f : 0.0f;
	float BaseTemp = 20.0f;
	float OutdoorRain = 0.0f;
	float OutdoorWind = 0.2f;

	if (AUDSC_LevelGameState* LevelGS = AUDSC_LevelGameState::Get(this))
	{
		if (UUDSC_TimeWeatherComponent* TW = LevelGS->GetTimeWeatherComponent())
		{
			const FUDSC_TimeWeatherState& St = TW->GetState();
			BaseTemp = St.CurrentTemperatureCelsius;
			const FName WeatherId = St.WeatherPresetId;
			if (WeatherId == FName(TEXT("Rain_Thunderstorm"))) { OutdoorRain = 1.0f; OutdoorWind = 1.35f; }
			else if (WeatherId == FName(TEXT("Rain"))) { OutdoorRain = 0.78f; OutdoorWind = 0.85f; }
			else if (WeatherId == FName(TEXT("Rain_Light"))) { OutdoorRain = 0.45f; OutdoorWind = 0.50f; }
			else if (WeatherId == FName(TEXT("Snow"))) { OutdoorRain = 0.0f; OutdoorWind = 0.75f; }
		}
	}

	WeatherStatusComp->PlayerOcclusion = ShelterAlpha;
	WeatherStatusComp->TemperatureC = BaseTemp;
	WeatherStatusComp->HitByRain = OutdoorRain * (1.0f - ShelterAlpha);
	WeatherStatusComp->Wet = WeatherStatusComp->HitByRain;
	WeatherStatusComp->Wind = OutdoorWind * (1.0f - ShelterAlpha * 0.8f);
}

void AUDSC_LevelFireBrazierActor::HandleHeatSourceStateChanged(bool bIsProducingHeat, bool bExtinguishedByRain, float HeatOutputMultiplier)
{
	(void)bIsProducingHeat;
	(void)bExtinguishedByRain;
	(void)HeatOutputMultiplier;
	RefreshFlameVisualsAndReadout();
}

void AUDSC_LevelFireBrazierActor::RefreshFlameVisualsAndReadout()
{
	const bool bProducing = HeatSourceComp && HeatSourceComp->IsProducingHeat();
	const bool bExtinguished = HeatSourceComp && HeatSourceComp->IsExtinguishedByRain();
	const float HeatMult = HeatSourceComp ? HeatSourceComp->GetHeatOutputMultiplier() : 0.0f;
	const float RainHit = WeatherStatusComp ? WeatherStatusComp->HitByRain : 0.0f;

	if (FlameMesh) FlameMesh->SetHiddenInGame(!bProducing);
	if (FirePointLight) FirePointLight->SetVisibility(bProducing, true);
	UDSCLevelActorVisuals::ApplyTintedBasicMaterial(
		EmberBedMesh,
		bProducing ? FLinearColor(0.85f, 0.26f, 0.05f, 1.0f) : FLinearColor(0.10f, 0.10f, 0.12f, 1.0f));

	if (!BrazierStatusTextComp) return;
	BrazierStatusTextComp->SetTextRenderColor(bProducing ? FColor(255, 210, 120, 255) : FColor(155, 205, 255, 255));

	const FString Title = bIsShelteredExhibit
		? (bCachedUseChinese ? TEXT("[亭内受庇护火盆]") : TEXT("[Sheltered Fire Brazier]"))
		: (bCachedUseChinese ? TEXT("[露天淋雨火盆]") : TEXT("[Outdoor Fire Brazier]"));
	const FString StateBadge = bProducing
		? (bCachedUseChinese
			? FString::Printf(TEXT("燃烧供暖中 (+%.1f°C | 输出 %.0f%%)"), 18.0f * HeatMult, HeatMult * 100.0f)
			: FString::Printf(TEXT("BURNING (+%.1fC | %.0f%%)"), 18.0f * HeatMult, HeatMult * 100.0f))
		: (bExtinguished
			? (bCachedUseChinese ? TEXT("已被暴雨浇灭! (点击旁侧底座重燃)") : TEXT("EXTINGUISHED BY RAIN!"))
			: (bCachedUseChinese ? TEXT("已关闭") : TEXT("OFF")));

	BrazierStatusTextComp->SetText(FText::FromString(
		bCachedUseChinese
			? FString::Printf(TEXT("%s\n%s | 淋雨率=%.2f"), *Title, *StateBadge, RainHit)
			: FString::Printf(TEXT("%s\n%s | RainHit=%.2f"), *Title, *StateBadge, RainHit)));
}

