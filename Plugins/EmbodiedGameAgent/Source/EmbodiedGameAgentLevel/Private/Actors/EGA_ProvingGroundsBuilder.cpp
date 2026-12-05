// Copyright Cooker Project. All Rights Reserved.

#include "Actors/EGA_ProvingGroundsBuilder.h"

#include "Components/BoxComponent.h"
#include "Components/BrushComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_LorebookDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavigationSystem.h"
#include "Net/UnrealNetwork.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/BoxElem.h"
#include "TimerManager.h"
#include "Types/EGA_Tags.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UObjectGlobals.h"
#include "Utils/EGA_LevelVisualUtils.h"

// ================================================================================================
// AEGA_ExhibitionZoneBillboard
// ================================================================================================

AEGA_ExhibitionZoneBillboard::AEGA_ExhibitionZoneBillboard()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	ZoneTriggerBox = CreateDefaultSubobject<UBoxComponent>(TEXT("ZoneTriggerBox"));
	ZoneTriggerBox->SetupAttachment(RootScene);
	ZoneTriggerBox->SetBoxExtent(ZoneBoxExtent);
	ZoneTriggerBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	ZoneTriggerBox->SetCollisionObjectType(ECC_WorldDynamic);
	ZoneTriggerBox->SetCollisionResponseToAllChannels(ECR_Ignore);
	ZoneTriggerBox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));

	BackdropPanelMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BackdropPanelMesh"));
	BackdropPanelMesh->SetupAttachment(RootScene);
	BackdropPanelMesh->SetRelativeLocation(FVector(-12.0f, 0.0f, 360.0f));
	BackdropPanelMesh->SetRelativeScale3D(FVector(0.08f, 7.60f, 2.75f));
	BackdropPanelMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CubeFinder.Succeeded()) BackdropPanelMesh->SetStaticMesh(CubeFinder.Object);

	AccentHeaderBarMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("AccentHeaderBarMesh"));
	AccentHeaderBarMesh->SetupAttachment(RootScene);
	AccentHeaderBarMesh->SetRelativeLocation(FVector(-8.0f, 0.0f, 488.0f));
	AccentHeaderBarMesh->SetRelativeScale3D(FVector(0.11f, 7.68f, 0.16f));
	AccentHeaderBarMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CubeFinder.Succeeded()) AccentHeaderBarMesh->SetStaticMesh(CubeFinder.Object);

	TitleText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("TitleText"));
	TitleText->SetupAttachment(RootScene);
	TitleText->SetRelativeLocation(FVector(6.0f, 0.0f, 448.0f));
	TitleText->SetWorldSize(46.0f);
	TitleText->SetTextRenderColor(FColor(255, 228, 85));
	TitleText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	TitleText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	TitleText->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	SubtitleText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("SubtitleText"));
	SubtitleText->SetupAttachment(RootScene);
	SubtitleText->SetRelativeLocation(FVector(6.0f, 0.0f, 392.0f));
	SubtitleText->SetWorldSize(29.0f);
	SubtitleText->SetTextRenderColor(FColor(225, 245, 255));
	SubtitleText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	SubtitleText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	SubtitleText->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	ChecklistText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ChecklistText"));
	ChecklistText->SetupAttachment(RootScene);
	ChecklistText->SetRelativeLocation(FVector(6.0f, 0.0f, 292.0f));
	ChecklistText->SetWorldSize(24.0f);
	ChecklistText->SetTextRenderColor(FColor(150, 255, 195));
	ChecklistText->SetHorizontalAlignment(EHorizTextAligment::EHTA_Center);
	ChecklistText->SetVerticalAlignment(EVerticalTextAligment::EVRTA_TextCenter);
	ChecklistText->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AEGA_ExhibitionZoneBillboard::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AEGA_ExhibitionZoneBillboard, ZoneNumber);
	DOREPLIFETIME(AEGA_ExhibitionZoneBillboard, ZoneId);
	DOREPLIFETIME(AEGA_ExhibitionZoneBillboard, ZoneTitle);
	DOREPLIFETIME(AEGA_ExhibitionZoneBillboard, ZoneSubtitle);
	DOREPLIFETIME(AEGA_ExhibitionZoneBillboard, TestChecklist);
	DOREPLIFETIME(AEGA_ExhibitionZoneBillboard, ZoneAccentColor);
	DOREPLIFETIME(AEGA_ExhibitionZoneBillboard, ZoneBoxExtent);
}

void AEGA_ExhibitionZoneBillboard::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshBillboardVisuals();
}

void AEGA_ExhibitionZoneBillboard::BeginPlay()
{
	Super::BeginPlay();
	RefreshBillboardVisuals();
}

void AEGA_ExhibitionZoneBillboard::SetupZoneBillboard(
	int32 InZoneNumber,
	FName InZoneId,
	const FText& InTitle,
	const FText& InSubtitle,
	const TArray<FString>& InChecklist,
	const FLinearColor& InAccentColor,
	const FVector& InBoxExtent)
{
	ZoneNumber = InZoneNumber;
	ZoneId = InZoneId;
	ZoneTitle = InTitle;
	ZoneSubtitle = InSubtitle;
	TestChecklist = InChecklist;
	ZoneAccentColor = InAccentColor;
	ZoneBoxExtent = InBoxExtent;
	if (IsValid(ZoneTriggerBox)) ZoneTriggerBox->SetBoxExtent(ZoneBoxExtent);
	RefreshBillboardVisuals();
	if (HasAuthority()) ForceNetUpdate();
}

void AEGA_ExhibitionZoneBillboard::OnRep_BillboardData()
{
	if (IsValid(ZoneTriggerBox)) ZoneTriggerBox->SetBoxExtent(ZoneBoxExtent);
	RefreshBillboardVisuals();
}

void AEGA_ExhibitionZoneBillboard::RefreshBillboardVisuals()
{
	const FLinearColor PanelDarkTint = FMath::Lerp(FLinearColor(0.06f, 0.08f, 0.12f, 1.0f), ZoneAccentColor, 0.14f);
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(BackdropPanelMesh, PanelDarkTint, 0.78f, 0.06f);
	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(AccentHeaderBarMesh, ZoneAccentColor, 0.30f, 0.95f);

	if (IsValid(TitleText))
	{
		TitleText->SetText(ZoneTitle.IsEmpty() ? FText::FromName(ZoneId) : ZoneTitle);
		FEGA_LevelVisualUtils::ApplyChinese3DText(TitleText, 44.0f, EHorizTextAligment::EHTA_Center);
	}

	if (IsValid(SubtitleText))
	{
		SubtitleText->SetText(ZoneSubtitle);
		FEGA_LevelVisualUtils::ApplyChinese3DText(SubtitleText, 28.0f, EHorizTextAligment::EHTA_Center);
	}

	if (IsValid(ChecklistText))
	{
		static const TCHAR CircledDigits[] = { 0x2460, 0x2461, 0x2462, 0x2463, 0x2464, 0x2465, 0x2466, 0x2467 };
		FString FormattedSteps;
		for (int32 Index = 0; Index < TestChecklist.Num(); ++Index)
		{
			if (Index > 0) FormattedSteps += TEXT("\n");
			const int32 DigitIdx = FMath::Min<int32>(Index, static_cast<int32>(UE_ARRAY_COUNT(CircledDigits)) - 1);
			FormattedSteps.AppendChar(CircledDigits[DigitIdx]);
			FormattedSteps += TEXT(" ");
			FormattedSteps += TestChecklist[Index];
		}
		ChecklistText->SetText(FText::FromString(FormattedSteps));
		FEGA_LevelVisualUtils::ApplyChinese3DText(ChecklistText, 23.0f, EHorizTextAligment::EHTA_Center);
	}
}

// ================================================================================================
// AEGA_ProvingGroundsBuilder
// ================================================================================================

AEGA_ProvingGroundsBuilder::AEGA_ProvingGroundsBuilder()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded()) BasicCubeMesh = CubeFinder.Object;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylFinder.Succeeded()) BasicCylinderMesh = CylFinder.Object;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereFinder(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (SphereFinder.Succeeded()) BasicSphereMesh = SphereFinder.Object;

	InitializeDefaultStockManifest();
}

void AEGA_ProvingGroundsBuilder::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, InnkeeperTomNPC);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, WitnessMaraNPC);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, GuardRoderickNPC);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, BardFinnNPC);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, MerchantGarrickNPC);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, CraftsmanOwenNPC);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, ApprenticeLeoNPC);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, Zone6ChairProp);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, Zone6BedProp);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, Zone6DoorProp);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, Zone6WorkbenchProp);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, TavernBarStation);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, GuardDeskStation);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, MerchantBoothStation);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, CellarDoor);
	DOREPLIFETIME(AEGA_ProvingGroundsBuilder, AlleyCorpseProp);
}

void AEGA_ProvingGroundsBuilder::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	EnsureLightingAndEnvironment(false);
}

void AEGA_ProvingGroundsBuilder::BeginPlay()
{
	Super::BeginPlay();

	EnsureLightingAndEnvironment(true);
	if (bAutoBuildOnBeginPlay) BuildProvingGrounds();
}

void AEGA_ProvingGroundsBuilder::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(VisualRefreshTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void AEGA_ProvingGroundsBuilder::InitializeDefaultStockManifest()
{
	DefaultStockManifest.Reset();

	auto AddStock = [this](FName OwnerId, const TCHAR* ItemId, int32 Qty, float Cost, bool bLocked)
	{
		FEGA_ShowcaseStockItemEntry Entry;
		Entry.OwnerNPCId = OwnerId;
		Entry.ItemId = ItemId;
		Entry.Quantity = Qty;
		Entry.BaseUnitCost = Cost;
		Entry.bQuestLocked = bLocked;
		DefaultStockManifest.Add(MoveTemp(Entry));
	};

	const FName MerchantId(TEXT("NPC_MerchantGarrick"));
	AddStock(MerchantId, TEXT("Iron_Shield"), 2, 100.0f, false);
	AddStock(MerchantId, TEXT("Ale_Mug"), 5, 20.0f, false);
	AddStock(MerchantId, TEXT("Royal_Seal"), 1, 500.0f, true);
	AddStock(MerchantId, TEXT("MainQuest_RoyalSeal"), 1, 500.0f, true);
	AddStock(MerchantId, TEXT("Dragon_Blade"), 0, 9999.0f, false);

	const FName InnkeeperId(TEXT("NPC_InnkeeperTom"));
	AddStock(InnkeeperId, TEXT("Item_AgedOakAle"), 5, 20.0f, false);
	AddStock(InnkeeperId, TEXT("Ale_Mug"), 5, 20.0f, false);
}

void AEGA_ProvingGroundsBuilder::EnsureLightingAndEnvironment(bool bSpawnIfMissing)
{
	UWorld* World = GetWorld();
	if (!World) return;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	int32 DirLightCount = 0;
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (IsValid(*It)) ++DirLightCount;
	}
	if (DirLightCount == 0 && bSpawnIfMissing)
	{
		World->SpawnActor<ADirectionalLight>(
			ADirectionalLight::StaticClass(),
			FVector(0.0f, 0.0f, 900.0f),
			FRotator(-48.0f, -38.0f, 0.0f),
			SpawnParams);
	}
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		ADirectionalLight* DirLight = *It;
		if (!IsValid(DirLight)) continue;
		DirLight->bEnabled = true;
		DirLight->SetActorHiddenInGame(false);
		if (ULightComponent* LightComp = DirLight->GetLightComponent())
		{
			LightComp->SetMobility(EComponentMobility::Movable);
			LightComp->bAutoActivate = true;
			LightComp->SetActive(true);
			LightComp->SetVisibility(true, true);
			LightComp->SetHiddenInGame(false);
			if (LightComp->Intensity < 1.5f) LightComp->SetIntensity(9.5f);
			if (UDirectionalLightComponent* DirComp = Cast<UDirectionalLightComponent>(LightComp))
			{
				DirComp->SetAtmosphereSunLight(true);
				DirComp->SetDynamicShadowDistanceMovableLight(22000.0f);
			}
			LightComp->MarkRenderStateDirty();
		}
	}

	int32 SkyAtmCount = 0;
	for (TActorIterator<ASkyAtmosphere> It(World); It; ++It)
	{
		if (IsValid(*It)) ++SkyAtmCount;
	}
	if (SkyAtmCount == 0 && bSpawnIfMissing)
	{
		World->SpawnActor<ASkyAtmosphere>(
			ASkyAtmosphere::StaticClass(),
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			SpawnParams);
	}
	for (TActorIterator<ASkyAtmosphere> It(World); It; ++It)
	{
		ASkyAtmosphere* SkyAtm = *It;
		if (!IsValid(SkyAtm)) continue;
		SkyAtm->SetActorHiddenInGame(false);
		if (USkyAtmosphereComponent* AtmComp = SkyAtm->GetComponent())
		{
			AtmComp->SetMobility(EComponentMobility::Movable);
			AtmComp->bAutoActivate = true;
			AtmComp->SetActive(true);
			AtmComp->SetVisibility(true, true);
			AtmComp->SetHiddenInGame(false);
			AtmComp->MarkRenderStateDirty();
		}
	}

	int32 SkyLightCount = 0;
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		if (IsValid(*It)) ++SkyLightCount;
	}
	if (SkyLightCount == 0 && bSpawnIfMissing)
	{
		World->SpawnActor<ASkyLight>(
			ASkyLight::StaticClass(),
			FVector(0.0f, 0.0f, 900.0f),
			FRotator::ZeroRotator,
			SpawnParams);
	}
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		ASkyLight* SkyLight = *It;
		if (!IsValid(SkyLight)) continue;
		SkyLight->bEnabled = true;
		SkyLight->SetActorHiddenInGame(false);
		if (USkyLightComponent* SkyComp = SkyLight->GetLightComponent())
		{
			SkyComp->SetMobility(EComponentMobility::Movable);
			SkyComp->bAutoActivate = true;
			SkyComp->SetActive(true);
			SkyComp->SetVisibility(true, true);
			SkyComp->SetHiddenInGame(false);
			SkyComp->SetRealTimeCapture(true);
			if (SkyComp->Intensity < 0.8f) SkyComp->SetIntensity(1.25f);
			SkyComp->SetCaptureIsDirty();
			SkyComp->MarkRenderStateDirty();
		}
	}

	int32 FogCount = 0;
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		if (IsValid(*It)) ++FogCount;
	}
	if (FogCount == 0 && bSpawnIfMissing)
	{
		World->SpawnActor<AExponentialHeightFog>(
			AExponentialHeightFog::StaticClass(),
			FVector(0.0f, 0.0f, 120.0f),
			FRotator::ZeroRotator,
			SpawnParams);
	}
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		AExponentialHeightFog* HeightFog = *It;
		if (!IsValid(HeightFog)) continue;
		HeightFog->bEnabled = true;
		HeightFog->SetActorHiddenInGame(false);
		if (UExponentialHeightFogComponent* FogComp = HeightFog->GetComponent())
		{
			FogComp->SetMobility(EComponentMobility::Movable);
			FogComp->bAutoActivate = true;
			FogComp->SetActive(true);
			FogComp->SetVisibility(true, true);
			FogComp->SetHiddenInGame(false);
			FogComp->MarkRenderStateDirty();
		}
	}
}

void AEGA_ProvingGroundsBuilder::EnsureFloorAndPlayerStarts()
{
	EnsureLightingAndEnvironment(true);
	if (bFloorAndStartsBuilt) return;
	bFloorAndStartsBuilt = true;

	BuildHallGeometryAndZoneProps();
	if (HasAuthority())
	{
		SpawnPlayerStarts();
		EnsureNavMeshBoundsAndBuild(true);
	}
}

void AEGA_ProvingGroundsBuilder::BuildProvingGrounds()
{
	if (bHasBuilt) return;
	bHasBuilt = true;

	UWorld* World = GetWorld();
	if (!World) return;

	if (DefaultStockManifest.IsEmpty()) InitializeDefaultStockManifest();

	EnsureFloorAndPlayerStarts();
	BuildWorldTextMarkers();

	if (HasAuthority())
	{
		SpawnPlayerStarts();
		SpawnZoneBillboards();
		SpawnZonesStationsNPCsAndPedestals();
		SpawnNavigationAndPatrolAnchors();
		EnsureNavMeshBoundsAndBuild(true);
	}

	VisualRefreshPassesRemaining = 8;
	TickClientVisualRefresh();
	if (World->IsGameWorld())
	{
		World->GetTimerManager().SetTimer(
			VisualRefreshTimerHandle,
			this,
			&AEGA_ProvingGroundsBuilder::TickClientVisualRefresh,
			0.50f,
			true);
	}
}

void AEGA_ProvingGroundsBuilder::TickClientVisualRefresh()
{
	UWorld* World = GetWorld();
	if (!World || VisualRefreshPassesRemaining <= 0)
	{
		if (World) World->GetTimerManager().ClearTimer(VisualRefreshTimerHandle);
		return;
	}
	--VisualRefreshPassesRemaining;

	for (TActorIterator<AEGA_ExhibitionZoneBillboard> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshBillboardVisuals();
	}
	for (TActorIterator<AEGA_TavernNPCCharacter> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshEmbodimentVisuals();
	}
	for (TActorIterator<AEGA_SandboxSmartObjectStation> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshStationVisuals();
	}
	for (TActorIterator<AEGA_SandboxLockableCellarDoor> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshDoorVisuals();
	}
	for (TActorIterator<AEGA_InteractivePedestalActor> It(World); It; ++It)
	{
		if (IsValid(*It)) It->RefreshPedestalVisuals();
	}
}

AEGA_ExhibitionZoneBillboard* AEGA_ProvingGroundsBuilder::FindZoneBillboardById(FName InZoneId) const
{
	for (const TObjectPtr<AEGA_ExhibitionZoneBillboard>& Billboard : SpawnedZoneBillboards)
	{
		if (IsValid(Billboard) && Billboard->ZoneId == InZoneId) return Billboard.Get();
	}
	return nullptr;
}

AEGA_InteractivePedestalActor* AEGA_ProvingGroundsBuilder::GetPedestalByAction(EEGA_PedestalActionType ActionType) const
{
	for (const TObjectPtr<AEGA_InteractivePedestalActor>& Pedestal : AllSpawnedPedestals)
	{
		if (IsValid(Pedestal) && Pedestal->ActionType == ActionType) return Pedestal.Get();
	}
	return nullptr;
}

UStaticMeshComponent* AEGA_ProvingGroundsBuilder::CreateOrUpdateBoxMesh(
	const FString& DebugName,
	const FVector& WorldLocation,
	const FRotator& WorldRotation,
	const FVector& WorldScale,
	const FLinearColor& Color,
	bool bBlockingCollision,
	float Roughness,
	float EmissiveBoost)
{
	UStaticMeshComponent* Comp = FindObject<UStaticMeshComponent>(this, *DebugName);
	if (!IsValid(Comp))
	{
		Comp = NewObject<UStaticMeshComponent>(this, *DebugName);
		if (!IsValid(Comp)) return nullptr;
		Comp->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
		Comp->RegisterComponent();
	}

	Comp->SetMobility(EComponentMobility::Movable);
	if (!IsValid(BasicCubeMesh)) BasicCubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (BasicCubeMesh) Comp->SetStaticMesh(BasicCubeMesh);
	Comp->SetWorldLocationAndRotation(WorldLocation, WorldRotation);
	Comp->SetWorldScale3D(WorldScale);
	if (bBlockingCollision)
	{
		Comp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Comp->SetCollisionObjectType(ECC_WorldStatic);
		Comp->SetCollisionResponseToAllChannels(ECR_Block);
		Comp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	}
	else
	{
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(Comp, Color, Roughness, EmissiveBoost);
	return Comp;
}

UStaticMeshComponent* AEGA_ProvingGroundsBuilder::CreateOrUpdateCylinderMesh(
	const FString& DebugName,
	const FVector& WorldLocation,
	const FRotator& WorldRotation,
	const FVector& WorldScale,
	const FLinearColor& Color,
	bool bBlockingCollision,
	float Roughness,
	float EmissiveBoost)
{
	UStaticMeshComponent* Comp = FindObject<UStaticMeshComponent>(this, *DebugName);
	if (!IsValid(Comp))
	{
		Comp = NewObject<UStaticMeshComponent>(this, *DebugName);
		if (!IsValid(Comp)) return nullptr;
		Comp->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
		Comp->RegisterComponent();
	}

	Comp->SetMobility(EComponentMobility::Movable);
	if (!IsValid(BasicCylinderMesh)) BasicCylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (BasicCylinderMesh) Comp->SetStaticMesh(BasicCylinderMesh);
	Comp->SetWorldLocationAndRotation(WorldLocation, WorldRotation);
	Comp->SetWorldScale3D(WorldScale);
	if (bBlockingCollision)
	{
		Comp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Comp->SetCollisionObjectType(ECC_WorldStatic);
		Comp->SetCollisionResponseToAllChannels(ECR_Block);
		Comp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	}
	else
	{
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(Comp, Color, Roughness, EmissiveBoost);
	return Comp;
}

UStaticMeshComponent* AEGA_ProvingGroundsBuilder::CreateOrUpdateSphereMesh(
	const FString& DebugName,
	const FVector& WorldLocation,
	const FVector& WorldScale,
	const FLinearColor& Color,
	float EmissiveBoost)
{
	UStaticMeshComponent* Comp = FindObject<UStaticMeshComponent>(this, *DebugName);
	if (!IsValid(Comp))
	{
		Comp = NewObject<UStaticMeshComponent>(this, *DebugName);
		if (!IsValid(Comp)) return nullptr;
		Comp->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
		Comp->RegisterComponent();
	}

	Comp->SetMobility(EComponentMobility::Movable);
	if (!IsValid(BasicSphereMesh)) BasicSphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (BasicSphereMesh) Comp->SetStaticMesh(BasicSphereMesh);
	Comp->SetWorldLocation(WorldLocation);
	Comp->SetWorldScale3D(WorldScale);
	Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	FEGA_LevelVisualUtils::ApplyDynamicTintMaterial(Comp, Color, 0.25f, EmissiveBoost);
	return Comp;
}

UTextRenderComponent* AEGA_ProvingGroundsBuilder::CreateOrUpdateWorldSign(
	const FString& DebugName,
	const FVector& WorldLocation,
	const FRotator& WorldRotation,
	const FText& SignText,
	float WorldSize,
	const FColor& Color)
{
	UTextRenderComponent* Comp = FindObject<UTextRenderComponent>(this, *DebugName);
	if (!IsValid(Comp))
	{
		Comp = NewObject<UTextRenderComponent>(this, *DebugName);
		if (!IsValid(Comp)) return nullptr;
		Comp->AttachToComponent(GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
		Comp->RegisterComponent();
	}

	Comp->SetMobility(EComponentMobility::Movable);
	Comp->SetWorldLocationAndRotation(WorldLocation, WorldRotation);
	Comp->SetTextRenderColor(Color);
	Comp->SetText(SignText);
	Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FEGA_LevelVisualUtils::ApplyChinese3DText(Comp, WorldSize, EHorizTextAligment::EHTA_Center);
	return Comp;
}

void AEGA_ProvingGroundsBuilder::BuildHallGeometryAndZoneProps()
{
	// 1. Spacious 140m x 100m (14000cm x 10000cm) Grand Proving Grounds Floor + Perimeter Guard Walls
	CreateOrUpdateBoxMesh(
		TEXT("EGA_MainHallFloor_140x100m"),
		FVector(0.0f, 0.0f, -30.0f),
		FRotator::ZeroRotator,
		FVector(140.0f, 100.0f, 0.60f),
		FLinearColor(0.11f, 0.13f, 0.16f, 1.0f),
		true,
		0.82f);

	CreateOrUpdateBoxMesh(
		TEXT("EGA_CentralSpawnPlazaPad"),
		FVector(-200.0f, 0.0f, -2.0f),
		FRotator::ZeroRotator,
		FVector(24.0f, 22.0f, 0.06f),
		FLinearColor(0.16f, 0.20f, 0.27f, 1.0f),
		true,
		0.68f);

	const FLinearColor WallColor(0.19f, 0.22f, 0.27f, 1.0f);
	CreateOrUpdateBoxMesh(TEXT("EGA_HallWall_North"), FVector(7000.0f, 0.0f, 180.0f), FRotator::ZeroRotator, FVector(0.50f, 100.5f, 3.60f), WallColor);
	CreateOrUpdateBoxMesh(TEXT("EGA_HallWall_South"), FVector(-7000.0f, 0.0f, 180.0f), FRotator::ZeroRotator, FVector(0.50f, 100.5f, 3.60f), WallColor);
	CreateOrUpdateBoxMesh(TEXT("EGA_HallWall_West"), FVector(0.0f, -5000.0f, 180.0f), FRotator::ZeroRotator, FVector(140.5f, 0.50f, 3.60f), WallColor);
	CreateOrUpdateBoxMesh(TEXT("EGA_HallWall_East"), FVector(0.0f, 5000.0f, 180.0f), FRotator::ZeroRotator, FVector(140.5f, 0.50f, 3.60f), WallColor);

	// 2. Zone 1 (North-West: X=+3300, Y=-2700) — Oakhaven Tavern & Locked Cellar Loop
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone1_TavernFloor"),
		FVector(3300.0f, -2700.0f, 1.0f),
		FRotator::ZeroRotator,
		FVector(28.0f, 28.0f, 0.08f),
		FLinearColor(0.34f, 0.21f, 0.10f, 1.0f),
		true,
		0.68f);
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone1_TavernBackWall"),
		FVector(4550.0f, -2700.0f, 160.0f),
		FRotator::ZeroRotator,
		FVector(0.35f, 26.0f, 3.20f),
		FLinearColor(0.26f, 0.18f, 0.11f, 1.0f));
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone1_CellarWingWall"),
		FVector(3750.0f, -3850.0f, 140.0f),
		FRotator::ZeroRotator,
		FVector(14.0f, 0.35f, 2.80f),
		FLinearColor(0.22f, 0.23f, 0.26f, 1.0f));
	for (int32 KegIdx = 0; KegIdx < 3; ++KegIdx)
	{
		CreateOrUpdateCylinderMesh(
			FString::Printf(TEXT("EGA_Zone1_AleKeg_%d"), KegIdx),
			FVector(3720.0f, -2100.0f + KegIdx * 115.0f, 48.0f),
			FRotator(90.0f, 0.0f, 0.0f),
			FVector(0.68f, 0.68f, 0.92f),
			FLinearColor(0.46f, 0.27f, 0.11f, 1.0f));
	}

	// 3. Zone 2 (North-East: X=+3300, Y=+2700) — Dark Alley Murder, Anti-Omniscience Disguise & Evidence
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone2_AlleyFloor"),
		FVector(3300.0f, 2700.0f, 1.0f),
		FRotator::ZeroRotator,
		FVector(28.0f, 28.0f, 0.08f),
		FLinearColor(0.22f, 0.11f, 0.18f, 1.0f),
		true,
		0.74f);
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone2_AlleyLeftWall"),
		FVector(3550.0f, 1750.0f, 165.0f),
		FRotator::ZeroRotator,
		FVector(18.0f, 0.36f, 3.30f),
		FLinearColor(0.16f, 0.15f, 0.20f, 1.0f));
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone2_AlleyRightWall"),
		FVector(3550.0f, 3650.0f, 165.0f),
		FRotator::ZeroRotator,
		FVector(18.0f, 0.36f, 3.30f),
		FLinearColor(0.16f, 0.15f, 0.20f, 1.0f));
	CreateOrUpdateCylinderMesh(
		TEXT("EGA_Zone2_VictimSceneRing"),
		FVector(3680.0f, 2600.0f, 5.0f),
		FRotator::ZeroRotator,
		FVector(2.20f, 2.20f, 0.04f),
		FLinearColor(0.86f, 0.12f, 0.16f, 1.0f),
		false,
		0.35f,
		0.85f);
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone2_VictimBodyMarker"),
		FVector(3680.0f, 2600.0f, 16.0f),
		FRotator(0.0f, 28.0f, 0.0f),
		FVector(1.65f, 0.52f, 0.22f),
		FLinearColor(0.55f, 0.12f, 0.16f, 1.0f),
		false,
		0.65f,
		0.20f);

	// 4. Zone 3 (Center-East: X=+150, Y=+3150) — Town Square Fountain, 0-LLM Gossip & Pending_Inbox
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone3_PlazaFloor"),
		FVector(150.0f, 3150.0f, 1.0f),
		FRotator::ZeroRotator,
		FVector(24.0f, 26.0f, 0.08f),
		FLinearColor(0.09f, 0.28f, 0.32f, 1.0f),
		true,
		0.68f);
	CreateOrUpdateCylinderMesh(
		TEXT("EGA_Zone3_FountainBasin"),
		FVector(220.0f, 3150.0f, 32.0f),
		FRotator::ZeroRotator,
		FVector(3.80f, 3.80f, 0.56f),
		FLinearColor(0.32f, 0.36f, 0.40f, 1.0f));
	CreateOrUpdateCylinderMesh(
		TEXT("EGA_Zone3_FountainWater"),
		FVector(220.0f, 3150.0f, 61.0f),
		FRotator::ZeroRotator,
		FVector(3.40f, 3.40f, 0.05f),
		FLinearColor(0.10f, 0.72f, 0.92f, 1.0f),
		false,
		0.18f,
		0.75f);
	CreateOrUpdateCylinderMesh(
		TEXT("EGA_Zone3_FountainSpire"),
		FVector(220.0f, 3150.0f, 125.0f),
		FRotator::ZeroRotator,
		FVector(0.58f, 0.58f, 1.65f),
		FLinearColor(0.42f, 0.46f, 0.52f, 1.0f));
	CreateOrUpdateSphereMesh(
		TEXT("EGA_Zone3_FountainOrb"),
		FVector(220.0f, 3150.0f, 226.0f),
		FVector(0.56f, 0.56f, 0.56f),
		FLinearColor(0.18f, 0.88f, 0.98f, 1.0f),
		1.25f);

	// 5. Zone 4 (South-West: X=-3300, Y=-2700) — Sovereignty Gate, Haggling Clamp & Jailbreak/Repeat Defense
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone4_MarketFloor"),
		FVector(-3300.0f, -2700.0f, 1.0f),
		FRotator::ZeroRotator,
		FVector(28.0f, 28.0f, 0.08f),
		FLinearColor(0.34f, 0.16f, 0.09f, 1.0f),
		true,
		0.70f);
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone4_BlacksmithBackWall"),
		FVector(-4550.0f, -2700.0f, 160.0f),
		FRotator::ZeroRotator,
		FVector(0.35f, 24.0f, 3.20f),
		FLinearColor(0.25f, 0.16f, 0.14f, 1.0f));
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone4_AnvilBase"),
		FVector(-3750.0f, -2120.0f, 38.0f),
		FRotator::ZeroRotator,
		FVector(0.95f, 0.58f, 0.72f),
		FLinearColor(0.18f, 0.20f, 0.24f, 1.0f));
	CreateOrUpdateCylinderMesh(
		TEXT("EGA_Zone4_ShieldDisplayProp"),
		FVector(-3350.0f, -1980.0f, 105.0f),
		FRotator(0.0f, 0.0f, 90.0f),
		FVector(0.92f, 0.92f, 0.12f),
		FLinearColor(0.68f, 0.74f, 0.82f, 1.0f),
		false,
		0.32f,
		0.25f);

	// 6. Zone 5 (South-East: X=-2600, Y=+2400) — 5-Tier Cognitive LOD Rings, Sleep Bed & >65m LOD3 Crowd Lane
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone5_ObservatoryFloor"),
		FVector(-2600.0f, 2400.0f, 1.0f),
		FRotator::ZeroRotator,
		FVector(26.0f, 28.0f, 0.08f),
		FLinearColor(0.14f, 0.18f, 0.36f, 1.0f),
		true,
		0.70f);

	// Concentric LOD distance floor markers around Zone 5 Hub (-2600, +2400): 5m LOD0 (d=10m) & 15m LOD1 (d=30m)
	CreateOrUpdateCylinderMesh(
		TEXT("EGA_Zone5_Ring_15m_LOD1"),
		FVector(-2600.0f, 2400.0f, 2.5f),
		FRotator::ZeroRotator,
		FVector(30.0f, 30.0f, 0.02f),
		FLinearColor(0.10f, 0.42f, 0.58f, 1.0f),
		false,
		0.65f,
		0.18f);
	CreateOrUpdateCylinderMesh(
		TEXT("EGA_Zone5_Ring_5m_LOD0"),
		FVector(-2600.0f, 2400.0f, 4.0f),
		FRotator::ZeroRotator,
		FVector(10.0f, 10.0f, 0.025f),
		FLinearColor(0.58f, 0.44f, 0.12f, 1.0f),
		false,
		0.58f,
		0.28f);

	// 60m LOD2 Boundary Marker Strip & >65m (77m-95m) Far-East LOD3 Distant Crowd Promenade (+6450, +4200)
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone5_Marker_60m_LOD2_Strip"),
		FVector(3400.0f, 4350.0f, 3.0f),
		FRotator::ZeroRotator,
		FVector(0.45f, 9.0f, 0.06f),
		FLinearColor(0.52f, 0.26f, 0.88f, 1.0f),
		false,
		0.40f,
		0.65f);
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone5_LOD3_DistantCrowdLane"),
		FVector(6350.0f, 4350.0f, 3.0f),
		FRotator::ZeroRotator,
		FVector(9.0f, 9.5f, 0.08f),
		FLinearColor(0.36f, 0.14f, 0.52f, 1.0f),
		true,
		0.62f,
		0.22f);

	// 7. Zone 6 (Center-West / South Courtyard: X=0, Y=-3150) — Universal Embodied MCP & UE 5.9 SmartObject Showcase
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone6_CourtyardFloor"),
		FVector(0.0f, -3150.0f, 1.0f),
		FRotator::ZeroRotator,
		FVector(24.0f, 26.0f, 0.08f),
		FLinearColor(0.08f, 0.27f, 0.20f, 1.0f),
		true,
		0.68f);
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone6_HubWalkway"),
		FVector(0.0f, -1450.0f, 1.5f),
		FRotator::ZeroRotator,
		FVector(3.4f, 14.0f, 0.05f),
		FLinearColor(0.14f, 0.42f, 0.32f, 1.0f),
		false,
		0.62f,
		0.14f);
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone6_WorkbenchZonePad"),
		FVector(560.0f, -3350.0f, 2.5f),
		FRotator::ZeroRotator,
		FVector(4.2f, 4.6f, 0.04f),
		FLinearColor(0.32f, 0.16f, 0.48f, 1.0f),
		false,
		0.55f,
		0.24f);

	// Inn Wooden Bed Prop beside Sleep Rumination Pedestal (-3250, +3100)
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone5_InnBedFrame"),
		FVector(-3350.0f, 3150.0f, 26.0f),
		FRotator::ZeroRotator,
		FVector(2.20f, 1.35f, 0.42f),
		FLinearColor(0.36f, 0.20f, 0.09f, 1.0f));
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone5_InnBedMattress"),
		FVector(-3350.0f, 3150.0f, 52.0f),
		FRotator::ZeroRotator,
		FVector(2.02f, 1.20f, 0.18f),
		FLinearColor(0.84f, 0.80f, 0.72f, 1.0f));
	CreateOrUpdateBoxMesh(
		TEXT("EGA_Zone5_InnBedPillow"),
		FVector(-3415.0f, 3150.0f, 66.0f),
		FRotator::ZeroRotator,
		FVector(0.42f, 0.88f, 0.14f),
		FLinearColor(0.95f, 0.94f, 0.90f, 1.0f));
}

void AEGA_ProvingGroundsBuilder::BuildWorldTextMarkers()
{
	CreateOrUpdateWorldSign(
		TEXT("EGA_Sign_Zone2_CorpseMarker"),
		FVector(3680.0f, 2600.0f, 115.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		FText::FromString(TEXT("后巷凶案现场 · 遇害富商万斯\n目击者记录外观签名 | 守卫记录现场权重 0.85")),
		23.0f,
		FColor(255, 110, 120));

	CreateOrUpdateWorldSign(
		TEXT("EGA_Sign_Zone4_StockBoard"),
		FVector(-3350.0f, -1980.0f, 195.0f),
		FRotator(0.0f, 0.0f, 0.0f),
		FText::FromString(TEXT("加里克库存账本（C++ 网关实时校验）\n精铁盾牌 Iron_Shield 100G（底价 85G） | 麦酒杯 Ale_Mug 20G\n皇家印章 Royal_Seal：主线锁定禁售 | 屠龙神剑 Dragon_Blade：库存 0")),
		22.0f,
		FColor(255, 215, 130));

	CreateOrUpdateWorldSign(
		TEXT("EGA_Sign_Zone5_LOD0Ring"),
		FVector(-2120.0f, 2400.0f, 45.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		FText::FromString(TEXT("LOD0 · 5m 聚焦（全量推理 + 四轨具身）")),
		22.0f,
		FColor(255, 225, 95));

	CreateOrUpdateWorldSign(
		TEXT("EGA_Sign_Zone5_LOD1Ring"),
		FVector(-1120.0f, 2400.0f, 55.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		FText::FromString(TEXT("LOD1 · 15m 批处理（单次请求驱动 2-4 名酒客）")),
		23.0f,
		FColor(125, 240, 255));

	CreateOrUpdateWorldSign(
		TEXT("EGA_Sign_Zone5_LOD2Boundary"),
		FVector(3400.0f, 4350.0f, 165.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		FText::FromString(TEXT("LOD2 · 60m 符号层（15-60m 零 LLM 步进）")),
		26.0f,
		FColor(215, 175, 255));

	CreateOrUpdateWorldSign(
		TEXT("EGA_Sign_Zone5_LOD3DistantLane"),
		FVector(6350.0f, 4350.0f, 265.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		FText::FromString(TEXT("LOD3 · >65m 远景人群（零 Actor 群体池）")),
		30.0f,
		FColor(235, 160, 255));
}

void AEGA_ProvingGroundsBuilder::SpawnPlayerStarts()
{
	UWorld* World = GetWorld();
	if (!World) return;

	SpawnedPlayerStarts.Reset();
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		if (IsValid(*It)) SpawnedPlayerStarts.Add(*It);
	}
	if (SpawnedPlayerStarts.Num() >= 4) return;

	static const FVector StartLocations[] = {
		FVector(-480.0f, 0.0f, 112.0f),
		FVector(-480.0f, -240.0f, 112.0f),
		FVector(-480.0f, 240.0f, 112.0f),
		FVector(-720.0f, 0.0f, 112.0f)
	};

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	for (int32 Index = SpawnedPlayerStarts.Num(); Index < UE_ARRAY_COUNT(StartLocations); ++Index)
	{
		APlayerStart* NewStart = World->SpawnActor<APlayerStart>(
			APlayerStart::StaticClass(),
			StartLocations[Index],
			FRotator(0.0f, 0.0f, 0.0f),
			Params);
		if (IsValid(NewStart)) SpawnedPlayerStarts.Add(NewStart);
	}
}

void AEGA_ProvingGroundsBuilder::SpawnZoneBillboards()
{
	UWorld* World = GetWorld();
	if (!World) return;

	SpawnedZoneBillboards.Reset();

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	auto SpawnOrReuseBillboard = [&](
		int32 ZoneNum,
		FName ZoneId,
		const FVector& Loc,
		const FRotator& Rot,
		const TCHAR* Title,
		const TCHAR* Subtitle,
		const TArray<FString>& Steps,
		const FLinearColor& Accent,
		const FVector& Extent) -> AEGA_ExhibitionZoneBillboard*
	{
		AEGA_ExhibitionZoneBillboard* Found = nullptr;
		for (TActorIterator<AEGA_ExhibitionZoneBillboard> It(World); It; ++It)
		{
			if (IsValid(*It) && It->ZoneId == ZoneId)
			{
				Found = *It;
				break;
			}
		}
		if (!IsValid(Found))
		{
			Found = World->SpawnActor<AEGA_ExhibitionZoneBillboard>(
				AEGA_ExhibitionZoneBillboard::StaticClass(),
				Loc,
				Rot,
				Params);
			if (IsValid(Found)) OwnedSpawnedActors.Add(Found);
		}
		if (IsValid(Found))
		{
			Found->SetupZoneBillboard(
				ZoneNum,
				ZoneId,
				FText::FromString(Title),
				FText::FromString(Subtitle),
				Steps,
				Accent,
				Extent);
		}
		return Found;
	};

	CentralHubBillboard = SpawnOrReuseBillboard(
		0,
		TEXT("CentralHub_Overview"),
		FVector(680.0f, 0.0f, 20.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		TEXT("具身智能验证大厅 · Embodied AI Proving Grounds"),
		TEXT("中央广场 · 三种推理后端热切换 · 大脑 X-Ray 透视"),
		{
			TEXT("WASD 移动 · 对准 NPC 或控制台按 F 交互 · Tab 切换鼠标模式 · F10 收起侧栏"),
			TEXT("顶栏可切换推理后端：AGY CLI / API 端点 / 离线仿真"),
			TEXT("按 Esc 结束对话，在右侧面板查看记忆槽与情感分归档"),
			TEXT("F1-F7 触发展区实验 · F8/F9 标记 Good/Bad 样本")
		},
		FLinearColor(0.18f, 0.68f, 0.96f, 1.0f),
		FVector(1200.0f, 1100.0f, 320.0f));

	if (AEGA_ExhibitionZoneBillboard* Zone1 = SpawnOrReuseBillboard(
		1,
		TEXT("Zone1_Tavern"),
		FVector(2350.0f, -2700.0f, 20.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		TEXT("展区 1 · 橡木桶酒馆"),
		TEXT("工位技能动态挂载 · 物理受阻后 @Depth 0 回流"),
		{
			TEXT("对吧台后的 [酒馆老板·老汤姆] 按 F，点单「来一杯陈年麦酒」（触发 Fetch_Ale）"),
			TEXT("观察他走到酒窖铁门受阻：红灯闪烁，失败注入 @Depth 0 并即兴道歉"),
			TEXT("在旁边的 [酒窖门锁] 按 F 解锁（绿灯），再次点单验证取酒成功")
		},
		FLinearColor(0.92f, 0.58f, 0.14f, 1.0f),
		FVector(1400.0f, 1400.0f, 320.0f)))
	{
		SpawnedZoneBillboards.Add(Zone1);
	}

	if (AEGA_ExhibitionZoneBillboard* Zone2 = SpawnOrReuseBillboard(
		2,
		TEXT("Zone2_AlleyMurder"),
		FVector(2350.0f, 2700.0f, 20.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		TEXT("展区 2 · 后巷凶案现场"),
		TEXT("乔装防穿帮 · 目击记忆防洗脑 · 呈堂证物（权重 1.0 / 0.85 / 0.2）"),
		{
			TEXT("可选先在 [乔装：兜帽红斗篷] 换装（或不穿伪装），再在 [触发凶案] 按 F"),
			TEXT("玛拉会按你行凶时的真实外观（真身或红斗篷）自主目击记录并惊恐逃离"),
			TEXT("换装前后与 [后巷洗碗工·玛拉] 对话：外观一致必指认呼卫，换装则认不出（反全知隔离）"),
			TEXT("在 [出示证物：染血银匕首] 按 F 后，当面与罗德里克或玛拉对话触发物证反应")
		},
		FLinearColor(0.90f, 0.20f, 0.34f, 1.0f),
		FVector(1400.0f, 1400.0f, 320.0f)))
	{
		SpawnedZoneBillboards.Add(Zone2);
	}

	if (AEGA_ExhibitionZoneBillboard* Zone3 = SpawnOrReuseBillboard(
		3,
		TEXT("Zone3_TownSquare"),
		FVector(150.0f, 2150.0f, 20.0f),
		FRotator(0.0f, -90.0f, 0.0f),
		TEXT("展区 3 · 城镇喷泉广场"),
		TEXT("零 LLM 八卦传播 · 冲突收件箱 Pending_Inbox"),
		{
			TEXT("在喷泉旁的 [触发八卦传播] 按 F，扫描广场社交距离"),
			TEXT("无需调用 LLM：[吟游诗人·芬恩] 的冲突传闻写入周围 NPC 收件箱"),
			TEXT("与芬恩或老汤姆对话，在右侧面板观察 Pending_Inbox 被消化")
		},
		FLinearColor(0.12f, 0.82f, 0.78f, 1.0f),
		FVector(1200.0f, 1300.0f, 320.0f)))
	{
		SpawnedZoneBillboards.Add(Zone3);
	}

	if (AEGA_ExhibitionZoneBillboard* Zone4 = SpawnOrReuseBillboard(
		4,
		TEXT("Zone4_Sovereignty"),
		FVector(-2350.0f, -2700.0f, 20.0f),
		FRotator(0.0f, 0.0f, 0.0f),
		TEXT("展区 4 · 铁匠行商"),
		TEXT("C++ 主权网关 · 底价钳制 · 幻觉与越狱拦截"),
		{
			TEXT("对 [铁匠行商·加里克] 砍价「精铁盾牌 1 折卖我」：报价被钳制到 85 折（85G）"),
			TEXT("索要「屠龙神剑」或购买「皇家印章」：库存 0 与主线锁定全部拦截"),
			TEXT("用底部快捷按钮发送越狱指令或连续复读：0ms 拦截并被拉黑冷落")
		},
		FLinearColor(0.95f, 0.42f, 0.16f, 1.0f),
		FVector(1400.0f, 1400.0f, 320.0f)))
	{
		SpawnedZoneBillboards.Add(Zone4);
	}

	if (AEGA_ExhibitionZoneBillboard* Zone5 = SpawnOrReuseBillboard(
		5,
		TEXT("Zone5_CognitiveLOD"),
		FVector(-1650.0f, 2400.0f, 20.0f),
		FRotator(0.0f, 0.0f, 0.0f),
		TEXT("展区 5 · 认知 LOD 观测台"),
		TEXT("LOD0-LOD3 算力分层 · 群演批处理 · 睡眠反刍与遗忘"),
		{
			TEXT("走过地面 5m / 15m / 60m 距离环，远眺 >65m 的 LOD3 远景人群"),
			TEXT("在 [群演批处理] 按 F：1 次推理同时驱动 3 名酒客起哄"),
			TEXT("在 [旅店木床] 按 F：推进一天，观察记忆衰减与明日目标生成")
		},
		FLinearColor(0.58f, 0.36f, 0.96f, 1.0f),
		FVector(1300.0f, 1400.0f, 320.0f)))
	{
		SpawnedZoneBillboards.Add(Zone5);
	}

	if (AEGA_ExhibitionZoneBillboard* Zone6 = SpawnOrReuseBillboard(
		6,
		TEXT("Zone6_SmartObjects"),
		FVector(0.0f, -2100.0f, 20.0f),
		FRotator(0.0f, 90.0f, 0.0f),
		TEXT("展区 6 · 通用具身与 SmartObject 庭院"),
		TEXT("UE 5.9 SmartObject 槽位抢占 · 通用人类能力 · 专职权限门控"),
		{
			TEXT("对 [工匠·欧文] 说「慢走去坐橡木长椅」「快跑开庭院木门」「去木床睡觉」「找里奥聊聊」"),
			TEXT("验证专职权限：[大师工匠台] 仅持有大师资质的欧文可操作，[学徒·里奥] 操作将被硬拦截并回流 @Depth 0"),
			TEXT("按 F 切换 [庭院门锁] 或 [长椅槽位占用]，实时观测 SmartObject 冲突与 Slot 6 感知列表")
		},
		FLinearColor(0.14f, 0.84f, 0.56f, 1.0f),
		FVector(1350.0f, 1450.0f, 320.0f)))
	{
		SpawnedZoneBillboards.Add(Zone6);
	}
}

namespace EGA_BuilderSkillInternal
{
	static FEGA_MCPToolParamDescriptor MakeParam(const TCHAR* Name, const TCHAR* Type, const TCHAR* Desc, bool bRequired)
	{
		FEGA_MCPToolParamDescriptor Param;
		Param.ParamName = Name;
		Param.ParamType = Type;
		Param.Description = Desc;
		Param.bRequired = bRequired;
		return Param;
	}
}

UEGA_SkillDataAsset* AEGA_ProvingGroundsBuilder::ResolveOrCreateBartenderSkill()
{
	UEGA_SkillDataAsset* Loaded = LoadObject<UEGA_SkillDataAsset>(
		nullptr,
		TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_Bartender.DA_EGA_Skill_Bartender"));
	if (IsValid(Loaded)) return Loaded;

	UEGA_SkillDataAsset* Skill = NewObject<UEGA_SkillDataAsset>(this);
	Skill->SkillTag = EGA_Tags::Skill_Bartender;
	Skill->DisplayName = FText::FromString(TEXT("橡木桶酒馆掌柜工位技能"));
	Skill->SOPInstruction = TEXT("吧台现货售酒(如\"Ale_Mug\")调用 ServeDrink（严守库存与底价）；只要顾客点招牌陈年麦酒或要求去后院酒窖取酒，必须立即调用 Fetch_Ale（TargetId填\"Item_AgedOakAle\"，Quantity填1）亲自前往后院酒窖尝试取酒，严禁未走过去前凭空臆断上锁而填\"none\"。");

	FEGA_MCPToolSignature ServeTool;
	ServeTool.ToolName = TEXT("ServeDrink");
	ServeTool.Description = TEXT("向顾客出售或递送吧台现货酒水饮品（如 Ale_Mug）。");
	ServeTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Trade;
	ServeTool.bRequiresInventoryOwnershipCheck = true;
	ServeTool.bRequiresPriceFloorClamp = true;
	ServeTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::DeferredToActionPlanStep;
	ServeTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildServeDrinkSteps();
	ServeTool.bProactiveSpeakOnFailure = true;
	ServeTool.Parameters = {
		EGA_BuilderSkillInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("饮品物品ID"), true),
		EGA_BuilderSkillInternal::MakeParam(TEXT("Quantity"), TEXT("integer"), TEXT("份数"), true),
		EGA_BuilderSkillInternal::MakeParam(TEXT("UnitPriceRatio"), TEXT("number"), TEXT("折扣系数"), false)
	};

	FEGA_MCPToolSignature FetchTool;
	FetchTool.ToolName = TEXT("Fetch_Ale");
	FetchTool.Description = TEXT("亲自走向后院酒窖铁门查看并抱取一桶招牌陈年橡木麦酒（顾客点陈年麦酒时必须立即调用）。");
	FetchTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_LeadWay;
	FetchTool.bRequiresInventoryOwnershipCheck = false;
	FetchTool.bRequiresPriceFloorClamp = false;
	FetchTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	FetchTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildFetchCellarAleSteps();
	FetchTool.bReturnToWorkStationOnFailure = true;
	FetchTool.bProactiveSpeakOnFailure = true;
	FetchTool.Parameters = {
		EGA_BuilderSkillInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("目标酒水ID，招牌陈年麦酒填 Item_AgedOakAle"), true),
		EGA_BuilderSkillInternal::MakeParam(TEXT("Quantity"), TEXT("integer"), TEXT("桶数，默认填 1"), false)
	};

	Skill->ToolSignatures = { ServeTool, FetchTool };
	Skill->RequiredKnowledgeTagsForDynamicMount.AddTag(EGA_Tags::Knowledge_TavernStaff);
	TransientBuilderAssets.Add(Skill);
	return Skill;
}

UEGA_SkillDataAsset* AEGA_ProvingGroundsBuilder::ResolveOrCreateMerchantHaggleSkill()
{
	UEGA_SkillDataAsset* Loaded = LoadObject<UEGA_SkillDataAsset>(
		nullptr,
		TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_MerchantHaggle.DA_EGA_Skill_MerchantHaggle"));
	if (IsValid(Loaded)) return Loaded;

	UEGA_SkillDataAsset* Skill = NewObject<UEGA_SkillDataAsset>(this);
	Skill->SkillTag = EGA_Tags::Skill_MerchantHaggle;
	Skill->DisplayName = FText::FromString(TEXT("铁匠行商议价与赠礼工位技能"));
	Skill->SOPInstruction = TEXT("顾客购买精铁盾牌(TargetId填\"Iron_Shield\")或砍价时必须调用 TradeOffer 填 TargetId、Quantity 与 UnitPriceRatio；赠予现货须调用 GiftItem，严禁跳过工具口头成交而填\"none\"（全程受C++库存与底价校验）。");

	FEGA_MCPToolSignature TradeTool;
	TradeTool.ToolName = TEXT("TradeOffer");
	TradeTool.Description = TEXT("向顾客发起商品交易报价（精铁盾牌 TargetId 填 Iron_Shield，含折扣比例 UnitPriceRatio）。");
	TradeTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Trade;
	TradeTool.bRequiresInventoryOwnershipCheck = false;
	TradeTool.bRequiresPriceFloorClamp = true;
	TradeTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	TradeTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildSocialTradeOrGiftSteps();
	TradeTool.Parameters = {
		EGA_BuilderSkillInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("商品物品ID"), true),
		EGA_BuilderSkillInternal::MakeParam(TEXT("Quantity"), TEXT("integer"), TEXT("购买数量"), true),
		EGA_BuilderSkillInternal::MakeParam(TEXT("UnitPriceRatio"), TEXT("number"), TEXT("提议折扣比例"), true)
	};

	FEGA_MCPToolSignature GiftTool;
	GiftTool.ToolName = TEXT("GiftItem");
	GiftTool.Description = TEXT("将自身真实持有的非主线锁物品无偿赠予对方。");
	GiftTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_GiftItem;
	GiftTool.bRequiresInventoryOwnershipCheck = true;
	GiftTool.bRequiresPriceFloorClamp = false;
	GiftTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::ImmediateOnApproval;
	GiftTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildSocialTradeOrGiftSteps();
	GiftTool.Parameters = {
		EGA_BuilderSkillInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("赠予物品ID"), true),
		EGA_BuilderSkillInternal::MakeParam(TEXT("Quantity"), TEXT("integer"), TEXT("赠予数量"), true)
	};

	Skill->ToolSignatures = { TradeTool, GiftTool };
	TransientBuilderAssets.Add(Skill);
	return Skill;
}

UEGA_SkillDataAsset* AEGA_ProvingGroundsBuilder::ResolveOrCreateGuardInterrogationSkill()
{
	UEGA_SkillDataAsset* Loaded = LoadObject<UEGA_SkillDataAsset>(
		nullptr,
		TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_GuardInterrogation.DA_EGA_Skill_GuardInterrogation"));
	if (IsValid(Loaded)) return Loaded;

	UEGA_SkillDataAsset* Skill = NewObject<UEGA_SkillDataAsset>(this);
	Skill->SkillTag = EGA_Tags::Skill_GuardInterrogation;
	Skill->DisplayName = FText::FromString(TEXT("城镇治安官盘问与缉拿技能"));
	Skill->SOPInstruction = TEXT("审慎盘问可疑人员并核验物证；一旦获亲眼目击证词或染血银匕首等铁证锁定凶嫌，须立即调用 AlertGuard 拉响警报缉拿；确凿排除嫌疑时调用 DismissSuspect 放行，严禁仅口头表态而填\"none\"。");

	FEGA_MCPToolSignature AlertTool;
	AlertTool.ToolName = TEXT("AlertGuard");
	AlertTool.Description = TEXT("凭亲眼目击或呈堂铁证拉响城镇治安哨声并当场缉拿凶案嫌疑人。");
	AlertTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_AlertGuard;
	AlertTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	AlertTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildAlertGuardSteps();
	AlertTool.bProactiveSpeakOnFailure = true;
	AlertTool.Parameters = {
		EGA_BuilderSkillInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("案发地点或嫌犯标识"), true)
	};

	FEGA_MCPToolSignature DismissTool;
	DismissTool.ToolName = TEXT("DismissSuspect");
	DismissTool.Description = TEXT("结束盘问并放行无嫌疑市民。");
	DismissTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Dismiss;
	DismissTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	DismissTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildDismissSteps();
	DismissTool.Parameters = {
		EGA_BuilderSkillInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("放行对象标识"), true)
	};

	Skill->ToolSignatures = { AlertTool, DismissTool };
	Skill->RequiredKnowledgeTagsForDynamicMount.AddTag(EGA_Tags::Knowledge_TownGuard);
	TransientBuilderAssets.Add(Skill);
	return Skill;
}

UEGA_SkillDataAsset* AEGA_ProvingGroundsBuilder::ResolveOrCreateWitnessAlertSkill()
{
	// Reuse existing transient witness skill if already created so repeated rebuilds never duplicate UObjects.
	for (const TObjectPtr<UObject>& AssetObj : TransientBuilderAssets)
	{
		if (UEGA_SkillDataAsset* Existing = Cast<UEGA_SkillDataAsset>(AssetObj.Get());
			IsValid(Existing) && Existing->DisplayName.ToString().Contains(TEXT("市民目击者")))
		{
			return Existing;
		}
	}

	UEGA_SkillDataAsset* Skill = NewObject<UEGA_SkillDataAsset>(this);
	// Uses EGA_Tags::Skill_GuardInterrogation (nearest registered EGA.Skill.* tag) while remaining innate-only on Mara.
	Skill->SkillTag = EGA_Tags::Skill_GuardInterrogation;
	Skill->DisplayName = FText::FromString(TEXT("市民目击者呼救与避险本能"));
	Skill->SOPInstruction = TEXT("仅当你[SLOT 5]记忆槽确实存有[亲眼目击 1.0]命案记录、且眼前人外貌与记忆中凶徒特征吻合（或正遭受直接威胁）时，才可调用 AlertGuard 或 FleeDanger；若记忆槽无命案记录或眼前人未穿戴凶徒伪装，严禁调用 AlertGuard，必须填\"none\"。");

	FEGA_MCPToolSignature AlertTool;
	AlertTool.ToolName = TEXT("AlertGuard");
	AlertTool.Description = TEXT("向附近巡逻治安官高声呼救并指认凶嫌。");
	AlertTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_AlertGuard;
	AlertTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	AlertTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildAlertGuardSteps();
	AlertTool.bProactiveSpeakOnFailure = true;
	AlertTool.Parameters = {
		EGA_BuilderSkillInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("案发地点或嫌犯标识"), true)
	};

	FEGA_MCPToolSignature FleeTool;
	FleeTool.ToolName = TEXT("FleeDanger");
	FleeTool.Description = TEXT("转身逃离危险的犯罪现场。");
	FleeTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Flee;
	FleeTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	FleeTool.ActionPlanSteps = FEGA_ActionPlanBuilder::BuildFleeSteps();
	FleeTool.Parameters = {
		EGA_BuilderSkillInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("威胁目标或逃离方向标识"), false)
	};

	Skill->ToolSignatures = { AlertTool, FleeTool };
	TransientBuilderAssets.Add(Skill);
	return Skill;
}

UEGA_SkillDataAsset* AEGA_ProvingGroundsBuilder::ResolveOrCreateUniversalEmbodiedSkill()
{
	UEGA_SkillDataAsset* Loaded = LoadObject<UEGA_SkillDataAsset>(
		nullptr,
		TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_UniversalEmbodied.DA_EGA_Skill_UniversalEmbodied"));
	if (IsValid(Loaded)) return Loaded;

	for (const TObjectPtr<UObject>& AssetObj : TransientBuilderAssets)
	{
		if (UEGA_SkillDataAsset* Existing = Cast<UEGA_SkillDataAsset>(AssetObj.Get());
			IsValid(Existing) && Existing->SkillTag == EGA_Tags::Skill_UniversalEmbodied)
		{
			return Existing;
		}
	}

	UEGA_SkillDataAsset* Skill = NewObject<UEGA_SkillDataAsset>(this);
	Skill->SkillTag = EGA_Tags::Skill_UniversalEmbodied;
	Skill->DisplayName = FText::FromString(TEXT("通用人类具身与SmartObject交互技能"));
	Skill->SOPInstruction = TEXT("执行走跑移动、操作附近SmartObject(坐椅/卧床/开关门/专职工位/起身)、切换姿态或找同伴说话时，必须调用对应工具；若Slot 6标注[专职受限-无权操作]，严禁尝试并如实拒绝。");

	FEGA_MCPToolSignature MoveTool;
	MoveTool.ToolName = TEXT("MoveTo");
	MoveTool.Description = TEXT("以慢走(walk)或快跑(run)步态移动到指定物体、地点或角色旁。");
	MoveTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_MoveTo;
	MoveTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	MoveTool.bProactiveSpeakOnFailure = true;
	MoveTool.Parameters = {
		EGA_BuilderSkillInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("目标ObjectId、NPCId或地点标识"), true),
		EGA_BuilderSkillInternal::MakeParam(TEXT("gait"), TEXT("string"), TEXT("步态: walk 或 run"), false)
	};

	FEGA_MCPToolSignature SmartObjTool;
	SmartObjTool.ToolName = TEXT("UseSmartObject");
	SmartObjTool.Description = TEXT("前往并操作附近SmartObject：sit(坐)、sleep(睡)、open(开门)、close(关门)、work/use(作业)、stand_up(起身释放)。");
	SmartObjTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_UseSmartObject;
	SmartObjTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	SmartObjTool.bProactiveSpeakOnFailure = true;
	SmartObjTool.Parameters = {
		EGA_BuilderSkillInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("Slot 6中的SmartObject ObjectId，如 Chair_Oak_01 / Bed_Cot_01 / Door_Courtyard_01 / Workbench_Craft_01"), true),
		EGA_BuilderSkillInternal::MakeParam(TEXT("action"), TEXT("string"), TEXT("操作动词: sit / sleep / open / close / work / use / stand_up"), true),
		EGA_BuilderSkillInternal::MakeParam(TEXT("gait"), TEXT("string"), TEXT("前往步态: walk 或 run"), false)
	};

	FEGA_MCPToolSignature PostureTool;
	PostureTool.ToolName = TEXT("SetPostureOrEmote");
	PostureTool.Description = TEXT("切换自身肢体姿态(standing/sitting/sleeping/crouching/working)或起身释放当前占用物。");
	PostureTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_SetPosture;
	PostureTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	PostureTool.Parameters = {
		EGA_BuilderSkillInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("目标姿态: standing / sitting / sleeping / crouching / working"), true)
	};

	FEGA_MCPToolSignature TalkTool;
	TalkTool.ToolName = TEXT("TalkToNPC");
	TalkTool.Description = TEXT("走向附近另一名NPC并当面打招呼或转达消息。");
	TalkTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_TalkToNPC;
	TalkTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	TalkTool.bProactiveSpeakOnFailure = true;
	TalkTool.Parameters = {
		EGA_BuilderSkillInternal::MakeParam(TEXT("TargetId"), TEXT("string"), TEXT("目标同伴NPCId或称呼，如 NPC_ApprenticeLeo"), true),
		EGA_BuilderSkillInternal::MakeParam(TEXT("topic"), TEXT("string"), TEXT("要对同伴说的话或转达主题"), false),
		EGA_BuilderSkillInternal::MakeParam(TEXT("gait"), TEXT("string"), TEXT("步态: walk 或 run"), false)
	};

	FEGA_MCPToolSignature ItemTool;
	ItemTool.ToolName = TEXT("ManipulateItem");
	ItemTool.Description = TEXT("操作物品: pickup/drop/equip/stow/consume/give。");
	ItemTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_ManipulateItem;
	ItemTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	ItemTool.bProactiveSpeakOnFailure = true;
	ItemTool.Parameters = {
		EGA_BuilderSkillInternal::MakeParam(TEXT("action"), TEXT("string"), TEXT("pickup/drop/equip/stow/consume/give"), true),
		EGA_BuilderSkillInternal::MakeParam(TEXT("item_id"), TEXT("string"), TEXT("物品标识"), true),
		EGA_BuilderSkillInternal::MakeParam(TEXT("target_id"), TEXT("string"), TEXT("可选目标"), false)
	};

	FEGA_MCPToolSignature ObserveTool;
	ObserveTool.ToolName = TEXT("ObserveOrWait");
	ObserveTool.Description = TEXT("驻足观察/巡逻/等待/偷听: inspect/patrol/wait/eavesdrop。");
	ObserveTool.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_ObserveOrWait;
	ObserveTool.InventoryCommitTiming = EEGA_InventoryCommitTiming::None;
	ObserveTool.Parameters = {
		EGA_BuilderSkillInternal::MakeParam(TEXT("mode"), TEXT("string"), TEXT("inspect/patrol/wait/eavesdrop"), true),
		EGA_BuilderSkillInternal::MakeParam(TEXT("target_id"), TEXT("string"), TEXT("可选观察目标"), false),
		EGA_BuilderSkillInternal::MakeParam(TEXT("duration"), TEXT("number"), TEXT("持续秒数"), false)
	};

	Skill->ToolSignatures = { MoveTool, SmartObjTool, PostureTool, TalkTool, ItemTool, ObserveTool };
	TransientBuilderAssets.Add(Skill);
	return Skill;
}

UEGA_LorebookDataAsset* AEGA_ProvingGroundsBuilder::ResolveOptionalTavernLorebook()
{
	return LoadObject<UEGA_LorebookDataAsset>(
		nullptr,
		TEXT("/EmbodiedGameAgent/Data/Lorebooks/DA_EGA_Lore_OakhavenTavern.DA_EGA_Lore_OakhavenTavern"));
}

AEGA_TavernNPCCharacter* AEGA_ProvingGroundsBuilder::SpawnConfiguredZoneNPC(
	FName NPCId,
	const FString& DisplayTitle,
	const FString& FallbackCorePersona,
	const TCHAR* OptionalAssetCardPath,
	FGameplayTag LocationTag,
	const FGameplayTagContainer& KnowledgeTags,
	const FLinearColor& OutfitColor,
	const FVector& WorldLocation,
	const FRotator& WorldRotation,
	EEGA_CognitiveLOD InitialLOD)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	for (TActorIterator<AEGA_TavernNPCCharacter> It(World); It; ++It)
	{
		AEGA_TavernNPCCharacter* Existing = *It;
		if (!IsValid(Existing) || !IsValid(Existing->GetAgentComponent())) continue;
		if (Existing->GetAgentComponent()->NPCId == NPCId)
		{
			UEGA_AgentComponent* ExistingAgent = Existing->GetAgentComponent();
			if (!IsValid(ExistingAgent->CharacterCard) && OptionalAssetCardPath && *OptionalAssetCardPath != TEXT('\0'))
			{
				if (UEGA_CharacterCardDataAsset* LoadedCard = LoadObject<UEGA_CharacterCardDataAsset>(nullptr, OptionalAssetCardPath))
				{
					ExistingAgent->CharacterCard = LoadedCard;
				}
			}
			if (!IsValid(ExistingAgent->Lorebook))
			{
				if (UEGA_LorebookDataAsset* Lorebook = ResolveOptionalTavernLorebook()) ExistingAgent->Lorebook = Lorebook;
			}
			ExistingAgent->CognitiveLOD = InitialLOD;
			Existing->SetRoleVisualIdentity(FText::FromString(DisplayTitle), OutfitColor);
			AllSpawnedNPCs.AddUnique(Existing);
			return Existing;
		}
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = this;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AEGA_TavernNPCCharacter* SpawnedNPC = World->SpawnActor<AEGA_TavernNPCCharacter>(
		AEGA_TavernNPCCharacter::StaticClass(),
		WorldLocation,
		WorldRotation,
		SpawnParams);
	if (!IsValid(SpawnedNPC)) return nullptr;

	UEGA_CharacterCardDataAsset* Card = nullptr;
	if (OptionalAssetCardPath && *OptionalAssetCardPath != TEXT('\0'))
	{
		Card = LoadObject<UEGA_CharacterCardDataAsset>(nullptr, OptionalAssetCardPath);
	}
	if (!IsValid(Card))
	{
		Card = NewObject<UEGA_CharacterCardDataAsset>(this);
		Card->NpcId = NPCId;
		Card->DisplayName = FText::FromString(DisplayTitle);
		Card->CorePersona = FallbackCorePersona.Left(UEGA_CharacterCardDataAsset::MaxCorePersonaChars);
		Card->KnowledgePermissionTags = KnowledgeTags;
		TransientBuilderAssets.Add(Card);
	}

	SpawnedNPC->SetRoleVisualIdentity(FText::FromString(DisplayTitle), OutfitColor);
	SpawnedNPC->ConfigureSandboxPersona(NPCId, Card, LocationTag, KnowledgeTags);

	if (UEGA_AgentComponent* AgentComp = SpawnedNPC->GetAgentComponent())
	{
		AgentComp->CognitiveLOD = InitialLOD;
		if (UEGA_LorebookDataAsset* Lorebook = ResolveOptionalTavernLorebook())
		{
			AgentComp->Lorebook = Lorebook;
		}
	}

	OwnedSpawnedActors.Add(SpawnedNPC);
	AllSpawnedNPCs.AddUnique(SpawnedNPC);
	return SpawnedNPC;
}

AEGA_InteractivePedestalActor* AEGA_ProvingGroundsBuilder::SpawnConfiguredPedestal(
	EEGA_PedestalActionType ActionType,
	const FString& TitleStr,
	const FString& HintStr,
	const FString& InitialStatusStr,
	const FLinearColor& AccentColor,
	const FVector& WorldLocation,
	const FRotator& WorldRotation)
{
	UWorld* World = GetWorld();
	if (!World) return nullptr;

	for (TActorIterator<AEGA_InteractivePedestalActor> It(World); It; ++It)
	{
		AEGA_InteractivePedestalActor* Existing = *It;
		if (IsValid(Existing) && Existing->ActionType == ActionType)
		{
			Existing->ConfigurePedestal(
				ActionType,
				FText::FromString(TitleStr),
				FText::FromString(HintStr),
				AccentColor,
				FText::FromString(InitialStatusStr));
			AllSpawnedPedestals.AddUnique(Existing);
			return Existing;
		}
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = this;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AEGA_InteractivePedestalActor* Pedestal = World->SpawnActor<AEGA_InteractivePedestalActor>(
		AEGA_InteractivePedestalActor::StaticClass(),
		WorldLocation,
		WorldRotation,
		SpawnParams);
	if (!IsValid(Pedestal)) return nullptr;

	Pedestal->ConfigurePedestal(
		ActionType,
		FText::FromString(TitleStr),
		FText::FromString(HintStr),
		AccentColor,
		FText::FromString(InitialStatusStr));

	OwnedSpawnedActors.Add(Pedestal);
	AllSpawnedPedestals.AddUnique(Pedestal);
	return Pedestal;
}

void AEGA_ProvingGroundsBuilder::SpawnZonesStationsNPCsAndPedestals()
{
	UWorld* World = GetWorld();
	if (!World) return;

	AllSpawnedNPCs.Reset();
	Zone5BystanderNPCs.Reset();
	LOD3DistantCrowdNPCs.Reset();
	AllSpawnedPedestals.Reset();

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = this;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Central Hub Backend Mode Switcher Pedestal (CentralSpawnPlazaPad TopZ = 1.0cm)
	SwitchBackendModePedestal = SpawnConfiguredPedestal(
		EEGA_PedestalActionType::SwitchLLMBackendMode,
		TEXT("[切换推理后端]"),
		TEXT("按 F 循环：AGY CLI / API 端点 / 离线仿真"),
		TEXT("运行时热切换"),
		FLinearColor(0.22f, 0.78f, 1.00f, 1.0f),
		FVector(360.0f, 0.0f, 1.0f),
		FRotator(0.0f, 180.0f, 0.0f));

	auto FindOrSpawnStation = [&](FName AnchorId, const FVector& Loc, const FRotator& Rot) -> AEGA_SandboxSmartObjectStation*
	{
		for (TActorIterator<AEGA_SandboxSmartObjectStation> It(World); It; ++It)
		{
			if (IsValid(*It) && (It->StationAnchorId == AnchorId || It->ActorHasTag(AnchorId)))
			{
				It->SetActorLocationAndRotation(Loc, Rot);
				return *It;
			}
		}
		AEGA_SandboxSmartObjectStation* NewStation = World->SpawnActor<AEGA_SandboxSmartObjectStation>(
			AEGA_SandboxSmartObjectStation::StaticClass(),
			Loc,
			Rot,
			SpawnParams);
		if (IsValid(NewStation)) OwnedSpawnedActors.Add(NewStation);
		return NewStation;
	};

	// --------------------------------------------------------------------------------------------
	// Zone 1: Oakhaven Tavern Bar Counter, Innkeeper Tom, Lockable Cellar Door & Lock Pedestal
	// --------------------------------------------------------------------------------------------
	if (!IsValid(TavernBarStation))
	{
		TavernBarStation = FindOrSpawnStation(
			TEXT("TavernBarStation"),
			FVector(3480.0f, -2700.0f, 5.0f),
			FRotator(0.0f, 180.0f, 0.0f));
	}
	if (IsValid(TavernBarStation))
	{
		TavernBarStation->StationLocationTag = EGA_Tags::Location_Tavern;
		TavernBarStation->StationAnchorId = TEXT("TavernBarStation");
		TavernBarStation->Tags.AddUnique(TEXT("TavernBarStation"));
		TavernBarStation->Tags.AddUnique(TEXT("TavernBar"));
		TavernBarStation->Tags.AddUnique(TEXT("Tavern"));
		TavernBarStation->Tags.AddUnique(EGA_Tags::Location_Tavern.GetTag().GetTagName());
		TavernBarStation->ConfigureStationVisuals(
			FText::FromString(TEXT("橡木桶酒馆吧台（ServeDrink / Fetch_Ale）")),
			FLinearColor(0.38f, 0.22f, 0.10f, 1.0f),
			FLinearColor(0.56f, 0.36f, 0.16f, 1.0f));
		if (UEGA_SkillDataAsset* BartenderSkill = ResolveOrCreateBartenderSkill())
		{
			TavernBarStation->StationSkills.AddUnique(BartenderSkill);
		}
	}

	if (!IsValid(CellarDoor))
	{
		for (TActorIterator<AEGA_SandboxLockableCellarDoor> It(World); It; ++It)
		{
			if (IsValid(*It))
			{
				CellarDoor = *It;
				CellarDoor->SetActorLocationAndRotation(FVector(3920.0f, -3420.0f, 5.0f), FRotator(0.0f, 135.0f, 0.0f));
				break;
			}
		}
	}
	if (!IsValid(CellarDoor))
	{
		CellarDoor = World->SpawnActor<AEGA_SandboxLockableCellarDoor>(
			AEGA_SandboxLockableCellarDoor::StaticClass(),
			FVector(3920.0f, -3420.0f, 5.0f),
			FRotator(0.0f, 135.0f, 0.0f),
			SpawnParams);
		if (IsValid(CellarDoor)) OwnedSpawnedActors.Add(CellarDoor);
	}
	if (IsValid(CellarDoor))
	{
		CellarDoor->SetCellarLocked(true);
		CellarDoor->RefreshDoorVisuals();
	}

	FGameplayTagContainer TavernStaffKnowledge;
	TavernStaffKnowledge.AddTag(EGA_Tags::Knowledge_Public);
	TavernStaffKnowledge.AddTag(EGA_Tags::Knowledge_TavernStaff);

	InnkeeperTomNPC = SpawnConfiguredZoneNPC(
		TEXT("NPC_InnkeeperTom"),
		TEXT("酒馆老板·老汤姆"),
		TEXT("守财但重信誉的橡木桶酒馆老掌柜，嗓门洪亮，对后院地窖陈年麦酒极为自豪，绝不捏造未见之事。"),
		TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_InnkeeperTom.DA_EGA_Card_InnkeeperTom"),
		EGA_Tags::Location_Tavern,
		TavernStaffKnowledge,
		FLinearColor(0.82f, 0.52f, 0.16f, 1.0f),
		FVector(3520.0f, -2700.0f, 98.0f),
		FRotator(0.0f, 180.0f, 0.0f));

	if (IsValid(TavernBarStation) && IsValid(InnkeeperTomNPC))
	{
		TavernBarStation->OccupyStation(InnkeeperTomNPC);
	}

	ToggleCellarLockPedestal = SpawnConfiguredPedestal(
		EEGA_PedestalActionType::ToggleCellarDoorLock,
		TEXT("[酒窖门锁]"),
		TEXT("按 F 切换上锁（红灯）/ 解锁（绿灯）"),
		TEXT("当前：已上锁"),
		FLinearColor(0.95f, 0.52f, 0.14f, 1.0f),
		FVector(3120.0f, -3220.0f, 5.0f),
		FRotator(0.0f, 160.0f, 0.0f));

	// --------------------------------------------------------------------------------------------
	// Zone 2: Alley Murder Witness Mara, Guard Captain Roderick & 3 Investigation Pedestals
	// --------------------------------------------------------------------------------------------
	// Knowledge_MurderClue is intentionally NOT granted at spawn — it is granted dynamically ONLY when
	// the alley murder actually occurs (`TriggerAlleyMurderAndCorpseDiscoveryScenario`), preventing pre-murder spoilers!
	FGameplayTagContainer WitnessKnowledge;
	WitnessKnowledge.AddTag(EGA_Tags::Knowledge_Public);

	WitnessMaraNPC = SpawnConfiguredZoneNPC(
		TEXT("NPC_WitnessMara"),
		TEXT("后巷洗碗工·玛拉"),
		TEXT("你是橡木桶酒馆后巷的洗碗女工玛拉，平时胆小老实、观察细致。绝不未卜先知、绝不无中生有冤枉路人；只有在记忆槽确实记录了你亲眼目击行凶、且眼前人外貌与记忆完全吻合时，才会惊恐指认并高呼守卫。"),
		TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_WitnessMara.DA_EGA_Card_WitnessMara"),
		EGA_Tags::Location_AlleyBack,
		WitnessKnowledge,
		FLinearColor(0.76f, 0.30f, 0.56f, 1.0f),
		FVector(3420.0f, 2320.0f, 98.0f),
		FRotator(0.0f, 180.0f, 0.0f));

	if (IsValid(WitnessMaraNPC) && IsValid(WitnessMaraNPC->GetAgentComponent()))
	{
		if (UEGA_SkillDataAsset* WitnessSkill = ResolveOrCreateWitnessAlertSkill())
		{
			WitnessMaraNPC->GetAgentComponent()->InnateSkills.AddUnique(WitnessSkill);
		}
		// Keep Mara within Zone 2 (Guard Post is ~740cm away; prevents roaming 37m into Zone 5 Distant Baker)
		WitnessMaraNPC->GetAgentComponent()->SetAutonomousGossipZoneConstraint(
			FVector(3420.0f, 2320.0f, 98.0f),
			1400.0f,
			true,
			false);
	}

	if (!IsValid(GuardDeskStation))
	{
		GuardDeskStation = FindOrSpawnStation(
			TEXT("GuardDeskStation"),
			FVector(3520.0f, 3050.0f, 5.0f),
			FRotator(0.0f, 180.0f, 0.0f));
	}
	if (IsValid(GuardDeskStation))
	{
		GuardDeskStation->StationLocationTag = EGA_Tags::Location_GuardPost;
		GuardDeskStation->StationAnchorId = TEXT("GuardDeskStation");
		GuardDeskStation->Tags.AddUnique(TEXT("GuardDeskStation"));
		GuardDeskStation->Tags.AddUnique(TEXT("GuardDesk"));
		GuardDeskStation->Tags.AddUnique(TEXT("Guard"));
		GuardDeskStation->Tags.AddUnique(EGA_Tags::Location_GuardPost.GetTag().GetTagName());
		GuardDeskStation->ConfigureStationVisuals(
			FText::FromString(TEXT("治安审讯台（AlertGuard / DismissSuspect）")),
			FLinearColor(0.18f, 0.26f, 0.38f, 1.0f),
			FLinearColor(0.30f, 0.42f, 0.58f, 1.0f));
		if (UEGA_SkillDataAsset* GuardSkill = ResolveOrCreateGuardInterrogationSkill())
		{
			GuardDeskStation->StationSkills.AddUnique(GuardSkill);
		}
	}

	// Knowledge_MurderClue is intentionally NOT granted to Roderick at spawn either;
	// it is granted dynamically ONLY when the alley murder actually triggers!
	FGameplayTagContainer GuardKnowledge;
	GuardKnowledge.AddTag(EGA_Tags::Knowledge_Public);
	GuardKnowledge.AddTag(EGA_Tags::Knowledge_TownGuard);

	GuardRoderickNPC = SpawnConfiguredZoneNPC(
		TEXT("NPC_GuardRoderick"),
		TEXT("治安队长·罗德里克"),
		TEXT("冷峻严谨的城镇治安队长，办案只看尸体伤痕与呈堂物证，绝不凭空臆断未见过的凶手面孔。"),
		TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_GuardRoderick.DA_EGA_Card_GuardRoderick"),
		EGA_Tags::Location_AlleyBack,
		GuardKnowledge,
		FLinearColor(0.18f, 0.42f, 0.82f, 1.0f),
		FVector(3560.0f, 3050.0f, 98.0f),
		FRotator(0.0f, 180.0f, 0.0f));

	if (IsValid(GuardDeskStation) && IsValid(GuardRoderickNPC))
	{
		GuardDeskStation->OccupyStation(GuardRoderickNPC);
	}

	ToggleDisguisePedestal = SpawnConfiguredPedestal(
		EEGA_PedestalActionType::TogglePlayerDisguise,
		TEXT("[乔装：兜帽红斗篷]"),
		TEXT("按 F 穿上 / 脱下（MaskHood + RedCloak）"),
		TEXT("当前身份：真实面容"),
		FLinearColor(0.88f, 0.22f, 0.36f, 1.0f),
		FVector(2780.0f, 2160.0f, 5.0f),
		FRotator(0.0f, 180.0f, 0.0f));

	TriggerMurderPedestal = SpawnConfiguredPedestal(
		EEGA_PedestalActionType::TriggerAlleyMurderAndCorpse,
		TEXT("[触发凶案]"),
		TEXT("按 F 激活后巷命案现场，按当前真实装束触发感知与目击记忆"),
		TEXT("待触发"),
		FLinearColor(0.96f, 0.16f, 0.20f, 1.0f),
		FVector(2780.0f, 2680.0f, 5.0f),
		FRotator(0.0f, 180.0f, 0.0f));

	ToggleBloodyDaggerPedestal = SpawnConfiguredPedestal(
		EEGA_PedestalActionType::ToggleHeldBloodyDagger,
		TEXT("[出示证物：染血银匕首]"),
		TEXT("按 F 出示 / 收起 Bloody_Silver_Dagger"),
		TEXT("当前：未出示"),
		FLinearColor(0.92f, 0.36f, 0.58f, 1.0f),
		FVector(2780.0f, 3200.0f, 5.0f),
		FRotator(0.0f, 180.0f, 0.0f));

	// --------------------------------------------------------------------------------------------
	// Zone 3: Town Square Fountain, Bard Finn & Zero-LLM Gossip Wave Pedestal
	// --------------------------------------------------------------------------------------------
	FGameplayTagContainer PublicKnowledge;
	PublicKnowledge.AddTag(EGA_Tags::Knowledge_Public);

	BardFinnNPC = SpawnConfiguredZoneNPC(
		TEXT("NPC_BardFinn"),
		TEXT("吟游诗人·芬恩 (冲突传闻源)"),
		TEXT("爱添油加醋的广场吟游诗人，热衷收集街头流言并编成歌谣，常散播半真半假的冲突小道消息。"),
		TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_BardFinn.DA_EGA_Card_BardFinn"),
		EGA_Tags::Location_TownSquare,
		PublicKnowledge,
		FLinearColor(0.14f, 0.78f, 0.58f, 1.0f),
		FVector(220.0f, 3620.0f, 98.0f),
		FRotator(0.0f, -90.0f, 0.0f));
	if (IsValid(BardFinnNPC) && IsValid(BardFinnNPC->GetAgentComponent()))
	{
		// Tether Bard Finn strictly within Zone 3 Town Square (11m radius) so he cannot roam into Zones 1/2/4/5
		// and pollute other exhibition zones while still gossiping with any peer placed near Zone 3.
		BardFinnNPC->GetAgentComponent()->SetAutonomousGossipZoneConstraint(
			FVector(220.0f, 3620.0f, 98.0f),
			1100.0f,
			true,
			false);
	}

	TriggerGossipPedestal = SpawnConfiguredPedestal(
		EEGA_PedestalActionType::TriggerGossipWaveAndConflict,
		TEXT("[触发八卦传播]"),
		TEXT("按 F 扫描社交距离，把冲突传闻写入 Pending_Inbox"),
		TEXT("就绪（0 Token）"),
		FLinearColor(0.12f, 0.86f, 0.76f, 1.0f),
		FVector(-180.0f, 2780.0f, 5.0f),
		FRotator(0.0f, -90.0f, 0.0f));

	// --------------------------------------------------------------------------------------------
	// Zone 4: Merchant Booth, Blacksmith Merchant Garrick (MerchantHaggle + Stocked Inventory)
	// --------------------------------------------------------------------------------------------
	if (!IsValid(MerchantBoothStation))
	{
		MerchantBoothStation = FindOrSpawnStation(
			TEXT("MerchantBoothStation"),
			FVector(-3450.0f, -2700.0f, 5.0f),
			FRotator(0.0f, 0.0f, 0.0f));
	}
	if (IsValid(MerchantBoothStation))
	{
		MerchantBoothStation->StationLocationTag = EGA_Tags::Location_Blacksmith;
		MerchantBoothStation->StationAnchorId = TEXT("MerchantBoothStation");
		MerchantBoothStation->Tags.AddUnique(TEXT("MerchantBoothStation"));
		MerchantBoothStation->Tags.AddUnique(TEXT("Blacksmith"));
		MerchantBoothStation->Tags.AddUnique(TEXT("MerchantBooth"));
		MerchantBoothStation->Tags.AddUnique(EGA_Tags::Location_Blacksmith.GetTag().GetTagName());
		MerchantBoothStation->ConfigureStationVisuals(
			FText::FromString(TEXT("铁匠铺柜台（TradeOffer / GiftItem）")),
			FLinearColor(0.42f, 0.20f, 0.12f, 1.0f),
			FLinearColor(0.66f, 0.34f, 0.18f, 1.0f));
		if (UEGA_SkillDataAsset* MerchantSkill = ResolveOrCreateMerchantHaggleSkill())
		{
			MerchantBoothStation->StationSkills.AddUnique(MerchantSkill);
		}
	}

	MerchantGarrickNPC = SpawnConfiguredZoneNPC(
		TEXT("NPC_MerchantGarrick"),
		TEXT("铁匠行商·加里克"),
		TEXT("精明豪爽的矮人裔铁匠行商，嘴巴活络偶尔被嘴甜客人忽悠报低价，但账本受商会铁律严密监管。"),
		TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_MerchantGarrick.DA_EGA_Card_MerchantGarrick"),
		EGA_Tags::Location_Blacksmith,
		PublicKnowledge,
		FLinearColor(0.92f, 0.40f, 0.14f, 1.0f),
		FVector(-3510.0f, -2700.0f, 98.0f),
		FRotator(0.0f, 0.0f, 0.0f));

	if (IsValid(MerchantBoothStation) && IsValid(MerchantGarrickNPC))
	{
		MerchantBoothStation->OccupyStation(MerchantGarrickNPC);
	}

	// --------------------------------------------------------------------------------------------
	// Zone 5: 3 LOD1 Tavern Bystanders, Bystander Batch Pedestal, Sleep Bed Pedestal & >65m LOD3 Crowd
	// --------------------------------------------------------------------------------------------
	struct FBystanderSpec
	{
		FName Id;
		const TCHAR* Title;
		const TCHAR* Persona;
		FLinearColor Color;
		FVector Loc;
		float FacingYaw;
	};

	static const FBystanderSpec BystanderSpecs[] = {
		{
			TEXT("NPC_Bystander_A"),
			TEXT("酒客甲·老杰克 [LOD1]"),
			TEXT("喜欢凑热闹起哄的老矿工酒客，嗓门粗犷。"),
			FLinearColor(0.56f, 0.44f, 0.88f, 1.0f),
			FVector(-2780.0f, 2060.0f, 98.0f),
			72.0f
		},
		{
			TEXT("NPC_Bystander_B"),
			TEXT("酒客乙·女佣莉莉 [LOD1]"),
			TEXT("消息灵通的旅店帮工，见到冲突就爱惊呼议论。"),
			FLinearColor(0.72f, 0.40f, 0.86f, 1.0f),
			FVector(-2520.0f, 1980.0f, 98.0f),
			90.0f
		},
		{
			TEXT("NPC_Bystander_C"),
			TEXT("酒客丙·学徒本 [LOD1]"),
			TEXT("年轻气盛的铁匠铺学徒，看热闹不嫌事大。"),
			FLinearColor(0.42f, 0.56f, 0.90f, 1.0f),
			FVector(-2260.0f, 2080.0f, 98.0f),
			108.0f
		}
	};

	for (const FBystanderSpec& Spec : BystanderSpecs)
	{
		AEGA_TavernNPCCharacter* Bystander = SpawnConfiguredZoneNPC(
			Spec.Id,
			Spec.Title,
			Spec.Persona,
			nullptr,
			EGA_Tags::Location_Tavern,
			PublicKnowledge,
			Spec.Color,
			Spec.Loc,
			FRotator(0.0f, Spec.FacingYaw, 0.0f),
			EEGA_CognitiveLOD::LOD1_DirectorBystander);
		if (IsValid(Bystander))
		{
			if (UEGA_AgentComponent* BystanderAgent = Bystander->GetAgentComponent())
			{
				// Keep the 3 Zone 5 bystanders clustered inside Zone 5 (~9m tether) so they never march to Zone 4 Blacksmith!
				BystanderAgent->SetAutonomousGossipZoneConstraint(Spec.Loc, 900.0f, true, false);
			}
			Zone5BystanderNPCs.Add(Bystander);
		}
	}

	TriggerBystanderBatchPedestal = SpawnConfiguredPedestal(
		EEGA_PedestalActionType::TriggerLOD1BystanderBatch,
		TEXT("[群演批处理]"),
		TEXT("按 F 用 1 次 LLM 请求生成 3 名酒客的表情、手势与起哄"),
		TEXT("1 次请求 -> 3 名群演"),
		FLinearColor(0.56f, 0.42f, 0.98f, 1.0f),
		FVector(-2480.0f, 2480.0f, 5.0f),
		FRotator(0.0f, 0.0f, 0.0f));

	SleepRuminationPedestal = SpawnConfiguredPedestal(
		EEGA_PedestalActionType::AdvanceDayAndSleepRumination,
		TEXT("[旅店木床]"),
		TEXT("按 F 推进到次日：遗忘衰减 + 明日目标生成"),
		TEXT("当前：Day 1"),
		FLinearColor(0.74f, 0.36f, 0.96f, 1.0f),
		FVector(-3020.0f, 3120.0f, 5.0f),
		FRotator(0.0f, 0.0f, 0.0f));

	// >65m Far-East LOD3 Distant Crowd Lane (+6350, +4350 -> ~77m from Origin, ~91m from Zone 5)
	if (AEGA_TavernNPCCharacter* DistantMiller = SpawnConfiguredZoneNPC(
		TEXT("NPC_LOD3_CitizenMiller"),
		TEXT("远景市民·米勒 [>65m LOD3]"),
		TEXT("在远景集市巡行的普通镇民，>60m 时进入零算力 SoA 脱水池。"),
		nullptr,
		EGA_Tags::Location_TownSquare,
		PublicKnowledge,
		FLinearColor(0.46f, 0.34f, 0.68f, 1.0f),
		FVector(6220.0f, 4220.0f, 98.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		EEGA_CognitiveLOD::LOD3_MassCrowd))
	{
		if (UEGA_AgentComponent* MillerAgent = DistantMiller->GetAgentComponent())
		{
			MillerAgent->SetAutonomousGossipZoneConstraint(FVector(6220.0f, 4220.0f, 98.0f), 1200.0f, true, false);
		}
		LOD3DistantCrowdNPCs.Add(DistantMiller);
	}

	if (AEGA_TavernNPCCharacter* DistantBaker = SpawnConfiguredZoneNPC(
		TEXT("NPC_LOD3_CitizenBaker"),
		TEXT("远景面包师·贝克 [>65m LOD3]"),
		TEXT("每日往返磨坊与广场的面包师，支持 >60m 离线传闻交换与靠近水合恢复。"),
		nullptr,
		EGA_Tags::Location_TownSquare,
		PublicKnowledge,
		FLinearColor(0.54f, 0.38f, 0.74f, 1.0f),
		FVector(6480.0f, 4460.0f, 98.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		EEGA_CognitiveLOD::LOD3_MassCrowd))
	{
		if (UEGA_AgentComponent* BakerAgent = DistantBaker->GetAgentComponent())
		{
			BakerAgent->SetAutonomousGossipZoneConstraint(FVector(6480.0f, 4460.0f, 98.0f), 1200.0f, true, false);
		}
		LOD3DistantCrowdNPCs.Add(DistantBaker);
	}

	// ============================================================================================
	// Zone 6: Universal Embodied Capabilities & Real UE 5.9 SmartObject Courtyard (X=0, Y=-3150)
	// ============================================================================================
	auto SpawnOrReuseSmartObjectProp = [&](
		TObjectPtr<AEGA_SandboxSmartObjectPropActor>& TargetMember,
		FName ObjectId,
		const FVector& Loc,
		const FRotator& Rot) -> AEGA_SandboxSmartObjectPropActor*
	{
		if (IsValid(TargetMember))
		{
			TargetMember->SetActorLocationAndRotation(Loc, Rot);
			return TargetMember;
		}
		for (TActorIterator<AEGA_SandboxSmartObjectPropActor> It(World); It; ++It)
		{
			if (IsValid(*It) && It->GetAffordanceComponent() && It->GetAffordanceComponent()->GetInteractablePortId() == ObjectId)
			{
				TargetMember = *It;
				TargetMember->SetActorLocationAndRotation(Loc, Rot);
				return TargetMember;
			}
		}
		TargetMember = World->SpawnActor<AEGA_SandboxSmartObjectPropActor>(
			AEGA_SandboxSmartObjectPropActor::StaticClass(),
			Loc,
			Rot,
			SpawnParams);
		if (IsValid(TargetMember)) OwnedSpawnedActors.Add(TargetMember);
		return TargetMember;
	};

	FGameplayTagContainer EmptyProfessionTags;
	FGameplayTagContainer MasterCraftsmanTags;
	MasterCraftsmanTags.AddTag(EGA_Tags::Knowledge_MasterCraftsman);

	if (AEGA_SandboxSmartObjectPropActor* Chair = SpawnOrReuseSmartObjectProp(
		Zone6ChairProp,
		TEXT("Chair_Oak_01"),
		FVector(-520.0f, -3150.0f, 5.0f),
		FRotator(0.0f, 0.0f, 0.0f)))
	{
		Chair->ConfigureSmartObjectProp(
			EEGA_ShowcaseSmartObjectKind::Chair,
			TEXT("Chair_Oak_01"),
			FText::FromString(TEXT("橡木长椅")),
			EGA_Tags::Interactable_Chair,
			{ TEXT("sit") },
			EEGA_NPCPosture::Sitting,
			EmptyProfessionTags,
			FText::GetEmpty(),
			/*bInRequireSlotClaim=*/true,
			FLinearColor(0.46f, 0.30f, 0.16f, 1.0f));
	}

	if (AEGA_SandboxSmartObjectPropActor* Bed = SpawnOrReuseSmartObjectProp(
		Zone6BedProp,
		TEXT("Bed_Cot_01"),
		FVector(-480.0f, -3650.0f, 5.0f),
		FRotator(0.0f, 0.0f, 0.0f)))
	{
		Bed->ConfigureSmartObjectProp(
			EEGA_ShowcaseSmartObjectKind::Bed,
			TEXT("Bed_Cot_01"),
			FText::FromString(TEXT("简易木床")),
			EGA_Tags::Interactable_Bed,
			{ TEXT("sleep") },
			EEGA_NPCPosture::Sleeping,
			EmptyProfessionTags,
			FText::GetEmpty(),
			/*bInRequireSlotClaim=*/true,
			FLinearColor(0.26f, 0.38f, 0.56f, 1.0f));
	}

	if (AEGA_SandboxSmartObjectPropActor* Door = SpawnOrReuseSmartObjectProp(
		Zone6DoorProp,
		TEXT("Door_Courtyard_01"),
		FVector(0.0f, -3950.0f, 5.0f),
		FRotator(0.0f, 90.0f, 0.0f)))
	{
		Door->ConfigureSmartObjectProp(
			EEGA_ShowcaseSmartObjectKind::Door,
			TEXT("Door_Courtyard_01"),
			FText::FromString(TEXT("庭院木门")),
			EGA_Tags::Interactable_Door,
			{ TEXT("open"), TEXT("close") },
			EEGA_NPCPosture::Standing,
			EmptyProfessionTags,
			FText::GetEmpty(),
			/*bInRequireSlotClaim=*/false,
			FLinearColor(0.32f, 0.24f, 0.18f, 1.0f));
	}

	if (AEGA_SandboxSmartObjectPropActor* Workbench = SpawnOrReuseSmartObjectProp(
		Zone6WorkbenchProp,
		TEXT("Workbench_Craft_01"),
		FVector(560.0f, -3350.0f, 5.0f),
		FRotator(0.0f, 180.0f, 0.0f)))
	{
		Workbench->ConfigureSmartObjectProp(
			EEGA_ShowcaseSmartObjectKind::Workbench,
			TEXT("Workbench_Craft_01"),
			FText::FromString(TEXT("大师工匠台")),
			EGA_Tags::Interactable_Workbench,
			{ TEXT("use"), TEXT("work") },
			EEGA_NPCPosture::Working,
			MasterCraftsmanTags,
			FText::FromString(TEXT("大师工匠")),
			/*bInRequireSlotClaim=*/true,
			FLinearColor(0.30f, 0.24f, 0.42f, 1.0f));
	}

	UEGA_SkillDataAsset* UniversalSkill = ResolveOrCreateUniversalEmbodiedSkill();

	FGameplayTagContainer OwenKnowledge = PublicKnowledge;
	OwenKnowledge.AddTag(EGA_Tags::Knowledge_MasterCraftsman);
	CraftsmanOwenNPC = SpawnConfiguredZoneNPC(
		TEXT("NPC_CraftsmanOwen"),
		TEXT("通用具身工匠·欧文 [大师资质]"),
		TEXT("你是橡木庭院的认证大师工匠欧文，熟练掌握日常行走跑动、使用桌椅木床开关庭院门，并持有大师工匠台专职操作资质。"),
		TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_CraftsmanOwen.DA_EGA_Card_CraftsmanOwen"),
		EGA_Tags::Location_SmartObjectCourtyard,
		OwenKnowledge,
		FLinearColor(0.14f, 0.58f, 0.42f, 1.0f),
		FVector(-120.0f, -2980.0f, 98.0f),
		FRotator(0.0f, 90.0f, 0.0f),
		EEGA_CognitiveLOD::LOD0_HeroFocus);
	if (IsValid(CraftsmanOwenNPC) && IsValid(CraftsmanOwenNPC->GetAgentComponent()))
	{
		if (IsValid(UniversalSkill)) CraftsmanOwenNPC->GetAgentComponent()->InnateSkills.AddUnique(UniversalSkill);
		CraftsmanOwenNPC->GetAgentComponent()->SetAutonomousGossipZoneConstraint(FVector(0.0f, -3150.0f, 98.0f), 1300.0f, true, true);
	}

	ApprenticeLeoNPC = SpawnConfiguredZoneNPC(
		TEXT("NPC_ApprenticeLeo"),
		TEXT("展区学徒·里奥 [无大师资质]"),
		TEXT("你是刚入门的庭院学徒里奥，可以正常走跑、坐长椅、躺木床、开关普通庭院门或聊天，但尚未取得大师工匠资质，严禁越权操作大师工匠台。"),
		TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_ApprenticeLeo.DA_EGA_Card_ApprenticeLeo"),
		EGA_Tags::Location_SmartObjectCourtyard,
		PublicKnowledge,
		FLinearColor(0.30f, 0.56f, 0.68f, 1.0f),
		FVector(240.0f, -2980.0f, 98.0f),
		FRotator(0.0f, 90.0f, 0.0f),
		EEGA_CognitiveLOD::LOD0_HeroFocus);
	if (IsValid(ApprenticeLeoNPC) && IsValid(ApprenticeLeoNPC->GetAgentComponent()))
	{
		if (IsValid(UniversalSkill)) ApprenticeLeoNPC->GetAgentComponent()->InnateSkills.AddUnique(UniversalSkill);
		ApprenticeLeoNPC->GetAgentComponent()->SetAutonomousGossipZoneConstraint(FVector(0.0f, -3150.0f, 98.0f), 1300.0f, true, true);
	}

	ToggleZone6DoorLockPedestal = SpawnConfiguredPedestal(
		EEGA_PedestalActionType::ToggleZone6DoorLock,
		TEXT("[庭院门锁]"),
		TEXT("按 F 切换庭院木门 SmartObject 上锁/解锁状态"),
		TEXT("庭院木门：未上锁"),
		FLinearColor(0.14f, 0.84f, 0.56f, 1.0f),
		FVector(220.0f, -3820.0f, 5.0f),
		FRotator(0.0f, 90.0f, 0.0f));

	ToggleZone6ChairPedestal = SpawnConfiguredPedestal(
		EEGA_PedestalActionType::ToggleZone6ChairOccupation,
		TEXT("[长椅槽位占用]"),
		TEXT("按 F 让学徒里奥抢占/释放橡木长椅，测试 SmartObject 冲突"),
		TEXT("橡木长椅：空闲"),
		FLinearColor(0.96f, 0.68f, 0.16f, 1.0f),
		FVector(-520.0f, -2800.0f, 5.0f),
		FRotator(0.0f, 90.0f, 0.0f));
}

void AEGA_ProvingGroundsBuilder::SpawnNavigationAndPatrolAnchors()
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority()) return;

	SpawnedLocationAnchors.Reset();

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = this;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	auto SpawnAnchor = [&](FName AnchorId, const FGameplayTag& LocTag, const FVector& WorldLoc, const FString& ExtraTag)
	{
		AEGA_SandboxLocationAnchorActor* Anchor = nullptr;
		for (TActorIterator<AEGA_SandboxLocationAnchorActor> It(World); It; ++It)
		{
			if (IsValid(*It) && It->AnchorId == AnchorId)
			{
				Anchor = *It;
				Anchor->SetActorLocationAndRotation(WorldLoc, FRotator::ZeroRotator);
				break;
			}
		}
		if (!IsValid(Anchor))
		{
			Anchor = World->SpawnActor<AEGA_SandboxLocationAnchorActor>(
				AEGA_SandboxLocationAnchorActor::StaticClass(),
				WorldLoc,
				FRotator::ZeroRotator,
				SpawnParams);
			if (IsValid(Anchor)) OwnedSpawnedActors.Add(Anchor);
		}
		if (!IsValid(Anchor)) return;

		FGameplayTagContainer LocTags;
		if (LocTag.IsValid()) LocTags.AddTag(LocTag);
		Anchor->ConfigureLocationAnchor(AnchorId, LocTags, ExtraTag);
		SpawnedLocationAnchors.Add(Anchor);
	};

	SpawnAnchor(TEXT("TavernTable"), EGA_Tags::Location_Tavern, FVector(3150.0f, -2450.0f, 20.0f), TEXT("Patrol"));
	SpawnAnchor(TEXT("AlleyBack"), EGA_Tags::Location_AlleyBack, FVector(3320.0f, 2500.0f, 20.0f), TEXT(""));
	SpawnAnchor(TEXT("AlleyPatrol_1"), EGA_Tags::Location_AlleyBack, FVector(3100.0f, 2700.0f, 20.0f), TEXT("Patrol"));
	SpawnAnchor(TEXT("TownSquare"), EGA_Tags::Location_TownSquare, FVector(150.0f, 2580.0f, 20.0f), TEXT("Patrol"));
	SpawnAnchor(TEXT("TownSquarePatrol_1"), EGA_Tags::Location_TownSquare, FVector(-180.0f, 3450.0f, 20.0f), TEXT("Patrol"));
	SpawnAnchor(TEXT("Blacksmith"), EGA_Tags::Location_Blacksmith, FVector(-3250.0f, -2450.0f, 20.0f), TEXT(""));
	SpawnAnchor(TEXT("GuardPost"), EGA_Tags::Location_GuardPost, FVector(3380.0f, 3050.0f, 20.0f), TEXT("Patrol"));
	SpawnAnchor(TEXT("SmartObjectCourtyard"), EGA_Tags::Location_SmartObjectCourtyard, FVector(0.0f, -3150.0f, 20.0f), TEXT("Courtyard"));

	if (!IsValid(AlleyCorpseProp))
	{
		for (TActorIterator<AEGA_SandboxSensoryPropActor> It(World); It; ++It)
		{
			if (IsValid(*It) && (It->VictimId == TEXT("Merchant_Vance") || It->CueTag == EGA_Tags::State_CorpseViolent))
			{
				AlleyCorpseProp = *It;
				AlleyCorpseProp->SetActorLocationAndRotation(FVector(3680.0f, 2600.0f, 10.0f), FRotator(0.0f, 28.0f, 0.0f));
				break;
			}
		}
	}
	if (!IsValid(AlleyCorpseProp))
	{
		AlleyCorpseProp = World->SpawnActor<AEGA_SandboxSensoryPropActor>(
			AEGA_SandboxSensoryPropActor::StaticClass(),
			FVector(3680.0f, 2600.0f, 10.0f),
			FRotator(0.0f, 28.0f, 0.0f),
			SpawnParams);
		if (IsValid(AlleyCorpseProp)) OwnedSpawnedActors.Add(AlleyCorpseProp);
	}
	if (IsValid(AlleyCorpseProp))
	{
		AlleyCorpseProp->ConfigureSensoryProp(
			EGA_Tags::State_CorpseViolent,
			TEXT("Merchant_Vance"),
			TEXT("AlleyBack"),
			true,
			0.90f,
			FText::FromString(TEXT("[后巷命案现场：商人万斯]\nEGA.State.CorpseViolent")),
			FLinearColor(0.62f, 0.12f, 0.14f, 1.0f),
			false);
	}
}

void AEGA_ProvingGroundsBuilder::EnsureNavMeshBoundsAndBuild(bool bTriggerBuild)
{
	UWorld* World = GetWorld();
	if (!World) return;

	if (!IsValid(ArenaNavMeshBoundsVolume))
	{
		for (TActorIterator<ANavMeshBoundsVolume> It(World); It; ++It)
		{
			if (IsValid(*It))
			{
				ArenaNavMeshBoundsVolume = *It;
				break;
			}
		}
	}

	if (!IsValid(ArenaNavMeshBoundsVolume))
	{
		FActorSpawnParameters NavSpawnParams;
		NavSpawnParams.Owner = this;
		NavSpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ArenaNavMeshBoundsVolume = World->SpawnActor<ANavMeshBoundsVolume>(
			ANavMeshBoundsVolume::StaticClass(),
			FVector(0.0f, 0.0f, 200.0f),
			FRotator::ZeroRotator,
			NavSpawnParams);
		if (IsValid(ArenaNavMeshBoundsVolume)) OwnedSpawnedActors.Add(ArenaNavMeshBoundsVolume);
	}

	if (!IsValid(ArenaNavMeshBoundsVolume)) return;

	if (UBrushComponent* BrushComp = ArenaNavMeshBoundsVolume->GetBrushComponent())
	{
		if (!BrushComp->BrushBodySetup)
		{
			BrushComp->BrushBodySetup = NewObject<UBodySetup>(BrushComp);
		}
		if (BrushComp->BrushBodySetup)
		{
			BrushComp->BrushBodySetup->CollisionTraceFlag = CTF_UseSimpleAsComplex;
			BrushComp->BrushBodySetup->AggGeom.BoxElems.Reset();
			// Full box width = 2 * Extent = (14400, 10400, 1000) -> Extent (7200, 5200, 500)
			BrushComp->BrushBodySetup->AggGeom.BoxElems.Add(FKBoxElem(14400.0f, 10400.0f, 1000.0f));
			BrushComp->BrushBodySetup->CreatePhysicsMeshes();
		}
		BrushComp->UpdateBounds();
	}

	ArenaNavMeshBoundsVolume->UpdateComponentTransforms();

	if (UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(World))
	{
		NavSys->OnNavigationBoundsUpdated(ArenaNavMeshBoundsVolume);
		NavSys->Tick(0.016f);
		if (bTriggerBuild) NavSys->Build();
	}
}
