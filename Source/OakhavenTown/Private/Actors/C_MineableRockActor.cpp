// Copyright @Cooker Dev

#include "Actors/C_MineableRockActor.h"

#include "Animation/AnimMontage.h"
#include "DrawDebugHelpers.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/NI_InventoryItem.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Framework/C_PlayerController.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Interaction/CB_InteractionMotionComponent.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "OakhavenTownModule.h"
#include "Ports/CB_PlayerBridgeInterface.h"
#include "SmartObjectComponent.h"
#include "SmartObjectSubsystem.h"
#include "Subsystems/C_MineableRockSubsystem.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "TimerManager.h"
#include "Types/C_OakhavenTags.h"
#include "Types/EGA_Tags.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	APlayerController* ResolveMinerPC(AActor* InstigatorActor)
	{
		if (!IsValid(InstigatorActor)) return nullptr;
		if (APlayerController* PC = Cast<APlayerController>(InstigatorActor)) return PC;
		if (const APawn* Pawn = Cast<APawn>(InstigatorActor)) return Cast<APlayerController>(Pawn->GetController());
		if (const APlayerState* PS = Cast<APlayerState>(InstigatorActor)) return Cast<APlayerController>(PS->GetOwningController());
		return nullptr;
	}

	UNI_InventoryBaseComponent* ResolveMinerInventory(const AActor* InstigatorActor)
	{
		if (!IsValid(InstigatorActor)) return nullptr;
		if (UNI_InventoryBaseComponent* DirectInv = InstigatorActor->FindComponentByClass<UNI_InventoryBaseComponent>()) return DirectInv;
		if (const APawn* Pawn = Cast<APawn>(InstigatorActor))
		{
			if (const AController* Ctrl = Pawn->GetController())
			{
				if (UNI_InventoryBaseComponent* CtrlInv = Ctrl->FindComponentByClass<UNI_InventoryBaseComponent>()) return CtrlInv;
			}
			if (const APlayerState* PS = Pawn->GetPlayerState())
			{
				if (UNI_InventoryBaseComponent* PSInv = PS->FindComponentByClass<UNI_InventoryBaseComponent>()) return PSInv;
			}
		}
		return nullptr;
	}

	FC_SurvivalDropEntry MakeRockDrop(const FGameplayTag& InTag, int32 InMin, int32 InMax, float InChance = 1.0f)
	{
		FC_SurvivalDropEntry Entry;
		Entry.ItemTag = InTag;
		Entry.MinCount = FMath::Max(1, InMin);
		Entry.MaxCount = FMath::Max(Entry.MinCount, InMax);
		Entry.DropChance = FMath::Clamp(InChance, 0.0f, 1.0f);
		return Entry;
	}

	FText GetRockTypeDisplayName(EC_RockResourceType InType)
	{
		switch (InType)
		{
		case EC_RockResourceType::CopperOre:    return NSLOCTEXT("OakhavenTown", "RockTypeCopper", "铜矿脉");
		case EC_RockResourceType::IronOre:      return NSLOCTEXT("OakhavenTown", "RockTypeIron", "铁矿脉");
		case EC_RockResourceType::Coal:         return NSLOCTEXT("OakhavenTown", "RockTypeCoal", "煤矿石");
		case EC_RockResourceType::MagicCrystal: return NSLOCTEXT("OakhavenTown", "RockTypeCrystal", "魔法水晶矿");
		case EC_RockResourceType::Stone:
		default:                                return NSLOCTEXT("OakhavenTown", "RockTypeStone", "岩石矿");
		}
	}

	const TCHAR* GetDefaultRockMeshPath(EC_RockResourceType InType)
	{
		switch (InType)
		{
		case EC_RockResourceType::CopperOre:
			return TEXT("/Game/0_Cooker/OakhavenTown/Meshes/FabPacks/GLB_AOM_Ores/stylized_copper_ore_game_ready/StaticMeshes/SM_AOM_CopperOre.SM_AOM_CopperOre");
		case EC_RockResourceType::IronOre:
			return TEXT("/Game/0_Cooker/OakhavenTown/Meshes/FabPacks/GLB_AOM_Ores/stylized_silver_ore_game_ready/StaticMeshes/SM_AOM_SilverOre.SM_AOM_SilverOre");
		case EC_RockResourceType::Coal:
			return TEXT("/Game/DEMO_MiningPack/StaticMeshes/SM_DEMOCoal1.SM_DEMOCoal1");
		case EC_RockResourceType::MagicCrystal:
			return TEXT("/Game/StylizedCrystal/Mesh/SM_Crystals1.SM_Crystals1");
		case EC_RockResourceType::Stone:
		default:
			return TEXT("/Game/StylizedIsland/Mesh/Props/Rocks/SM_Rock_02.SM_Rock_02");
		}
	}
}

AC_MineableRockActor::AC_MineableRockActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;
	SetNetCullDistanceSquared(FMath::Square(9000.0f));

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	RockPivot = CreateDefaultSubobject<USceneComponent>(TEXT("RockPivot"));
	RockPivot->SetupAttachment(SceneRoot);

	RockMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RockMesh"));
	RockMesh->SetupAttachment(RockPivot);
	RockMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	RockMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	RockMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	RockMesh->SetCanEverAffectNavigation(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultRockFinder(
		TEXT("/Game/StylizedIsland/Mesh/Props/Rocks/SM_Rock_02.SM_Rock_02"));
	if (DefaultRockFinder.Succeeded())
	{
		RockMesh->SetStaticMesh(DefaultRockFinder.Object);
	}

	RubbleMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RubbleMesh"));
	RubbleMesh->SetupAttachment(SceneRoot);
	RubbleMesh->SetVisibility(false, true);
	RubbleMesh->SetHiddenInGame(true);
	RubbleMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RubbleMesh->SetCanEverAffectNavigation(false);
	RubbleMesh->SetRelativeScale3D(FVector(0.55f, 0.55f, 0.22f));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> RubbleStoneFinder(
		TEXT("/Game/DEMO_MiningPack/StaticMeshes/SM_DEMOStone1.SM_DEMOStone1"));
	if (RubbleStoneFinder.Succeeded())
	{
		RubbleMesh->SetStaticMesh(RubbleStoneFinder.Object);
		RubbleMesh->SetRelativeScale3D(FVector(0.75f, 0.75f, 0.35f));
	}
	else if (DefaultRockFinder.Succeeded())
	{
		RubbleMesh->SetStaticMesh(DefaultRockFinder.Object);
	}

	CrystalGlowLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("CrystalGlowLight"));
	CrystalGlowLight->SetupAttachment(SceneRoot);
	CrystalGlowLight->SetRelativeLocation(FVector(0.0f, 0.0f, 85.0f));
	CrystalGlowLight->SetLightColor(FLinearColor(0.24f, 0.78f, 1.0f));
	CrystalGlowLight->SetIntensity(2200.0f);
	CrystalGlowLight->SetAttenuationRadius(380.0f);
	CrystalGlowLight->SetCastShadows(false);
	CrystalGlowLight->SetVisibility(false);

	InteractionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractionSphere"));
	InteractionSphere->SetupAttachment(SceneRoot);
	InteractionSphere->SetRelativeLocation(FVector(0.0f, 0.0f, 65.0f));
	InteractionSphere->SetSphereRadius(155.0f);
	InteractionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionSphere->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	InteractionSphere->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	InteractionSphere->SetCanEverAffectNavigation(false);

	MineInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("MineInteractable"));
	MineInteractable->SetupAttachment(SceneRoot);
	MineInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, 115.0f));
	MineInteractable->InteractableData.DisplayText = NSLOCTEXT("OakhavenTown", "MineRockPrompt", "采集岩石矿");
	MineInteractable->InteractableData.TooltipText = NSLOCTEXT("OakhavenTown", "MineRockTip", "需要快捷栏手持采矿镐才可开采");
	MineInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	MineInteractable->ActionTag = OakhavenTags::Action_MineRock;

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	SmartObjectAffordance = CreateDefaultSubobject<UEGA_SmartObjectAffordanceComponent>(TEXT("SmartObjectAffordance"));
	SmartObjectAffordance->ObjectId = TEXT("MineableRock");
	SmartObjectAffordance->DisplayName = NSLOCTEXT("OakhavenTown", "MineRockSOName", "可采集矿石");
	SmartObjectAffordance->InteractableTag = OakhavenTags::Interactable_MineRock;
	SmartObjectAffordance->SupportedActions = { TEXT("mine"), TEXT("harvest"), TEXT("gather"), TEXT("use"), TEXT("work") };
	SmartObjectAffordance->TargetPosture = EEGA_NPCPosture::Standing;
	SmartObjectAffordance->bRequireSmartObjectSlotClaim = true;
	SmartObjectAffordance->bAutoRegisterSmartObjectOnBeginPlay = true;
	SmartObjectAffordance->SlotApproachOffset = FVector(130.0f, 0.0f, 0.0f);
	SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, 180.0f, 0.0f);
	SmartObjectAffordance->DefaultUseDurationSeconds = 4.5f;

	RequiredToolTag = OakhavenTags::Item_Pickaxe;
	ApplyDefaultDropTableAndStats(EC_RockResourceType::Stone);
	CurrentHealth = MaxHealth;
}

void AC_MineableRockActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AC_MineableRockActor, ResourceType);
	DOREPLIFETIME(AC_MineableRockActor, RockStableHash);
	DOREPLIFETIME(AC_MineableRockActor, bManagedByRockSubsystem);
	DOREPLIFETIME(AC_MineableRockActor, SourceRockMesh);
	DOREPLIFETIME(AC_MineableRockActor, SourceRockScale);
	DOREPLIFETIME(AC_MineableRockActor, SourceOverrideMaterials);
	DOREPLIFETIME(AC_MineableRockActor, RockState);
	DOREPLIFETIME(AC_MineableRockActor, CurrentHealth);
	DOREPLIFETIME(AC_MineableRockActor, bRestoreSourceOnDestroy);
}

void AC_MineableRockActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	if (DropTable.IsEmpty())
	{
		ApplyDefaultDropTableAndStats(ResourceType);
	}
	if (IsValid(RockMesh) && IsValid(SourceRockMesh))
	{
		RockMesh->SetStaticMesh(SourceRockMesh);
		RockMesh->SetRelativeScale3D(SourceRockScale);
		RockMesh->EmptyOverrideMaterials();
		for (int32 MatIdx = 0; MatIdx < SourceOverrideMaterials.Num(); ++MatIdx)
		{
			if (IsValid(SourceOverrideMaterials[MatIdx]))
			{
				RockMesh->SetMaterial(MatIdx, SourceOverrideMaterials[MatIdx]);
			}
		}
	}
	FitInteractionComponentsToMeshBounds();
	if (IsValid(CrystalGlowLight))
	{
		CrystalGlowLight->SetVisibility(ResourceType == EC_RockResourceType::MagicCrystal && RockState != EC_MineableRockState::Depleted);
	}
	UpdateInteractablePromptText();
}

void AC_MineableRockActor::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(MineInteractable))
	{
		MineInteractable->OnInteract.AddDynamic(this, &AC_MineableRockActor::HandleInteractableUsed);
	}
	if (IsValid(SmartObjectAffordance))
	{
		AffordanceStateHandle = SmartObjectAffordance->OnAffordanceStateChanged.AddUObject(
			this, &AC_MineableRockActor::HandleAffordanceStateChanged);
	}

	if (DropTable.IsEmpty())
	{
		ApplyDefaultDropTableAndStats(ResourceType);
	}
	if (HasAuthority() && CurrentHealth <= 0.0f && RockState != EC_MineableRockState::Depleted)
	{
		CurrentHealth = MaxHealth;
	}

	if (HasAuthority() && !bManagedByRockSubsystem)
	{
		if (UUDSC_ControlSubsystem* UDSCSub = UUDSC_ControlSubsystem::Get(this))
		{
			DayAdvancedHandle = UDSCSub->OnDayAdvancedNative.AddUObject(
				this, &AC_MineableRockActor::HandleGlobalDayAdvanced);
		}
	}

	OnRep_RockVisualConfig();
	RefreshVisualState();
	UpdateInteractablePromptText();
}

void AC_MineableRockActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AffordanceStateHandle.IsValid() && IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->OnAffordanceStateChanged.Remove(AffordanceStateHandle);
		AffordanceStateHandle.Reset();
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(NPCMineTimerHandle);
		World->GetTimerManager().ClearTimer(PendingMineImpactTimerHandle);
		if (DayAdvancedHandle.IsValid())
		{
			if (UUDSC_ControlSubsystem* UDSCSub = UUDSC_ControlSubsystem::Get(World))
			{
				UDSCSub->OnDayAdvancedNative.Remove(DayAdvancedHandle);
			}
			DayAdvancedHandle.Reset();
		}
	}

	const bool bShouldRestoreSource = bRestoreSourceOnDestroy || (RockState != EC_MineableRockState::Depleted);
	if (bManagedByRockSubsystem && bLocalSourceHidden && RockStableHash != 0 && bShouldRestoreSource
		&& EndPlayReason != EEndPlayReason::EndPlayInEditor && EndPlayReason != EEndPlayReason::Quit)
	{
		if (UC_MineableRockSubsystem* RockSub = UC_MineableRockSubsystem::Get(this))
		{
			RockSub->SetLocalSourceRockHidden(RockStableHash, false);
		}
		bLocalSourceHidden = false;
	}

	Super::EndPlay(EndPlayReason);
}

void AC_MineableRockActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bPlayingHitShake && IsValid(RockPivot))
	{
		HitShakeElapsed += DeltaSeconds;
		const float Norm = FMath::Clamp(HitShakeElapsed / FMath::Max(0.05f, HitShakeDuration), 0.0f, 1.0f);
		const float Damp = 1.0f - Norm;
		const float OffsetCm = FMath::Sin(Norm * PI * 4.0f) * 7.5f * Damp;
		RockPivot->SetRelativeLocation(HitShakeOffsetDir * OffsetCm);

		if (Norm >= 1.0f)
		{
			RockPivot->SetRelativeLocation(FVector::ZeroVector);
			bPlayingHitShake = false;
			SetActorTickEnabled(false);
		}
		return;
	}

	SetActorTickEnabled(false);
}

float AC_MineableRockActor::TakeDamage(
	float DamageAmount,
	FDamageEvent const& DamageEvent,
	AController* EventInstigator,
	AActor* DamageCauser)
{
	if (!HasAuthority() || RockState == EC_MineableRockState::Depleted || DamageAmount <= 0.0f) return 0.0f;

	AActor* InstigatorActor = IsValid(EventInstigator) && IsValid(EventInstigator->GetPawn())
		? Cast<AActor>(EventInstigator->GetPawn())
		: DamageCauser;

	if (bRequirePickaxeTool && !DoesMinerHoldPickaxe(InstigatorActor))
	{
		ApplyMineHit(InstigatorActor, MineDamagePerHit);
		return 0.0f;
	}

	const float BaseDamage = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	const float NormalizedHit = FMath::Clamp(FMath::Max(BaseDamage, DamageAmount) * 0.04f, MineDamagePerHit, MaxHealth);
	return ApplyMineHit(InstigatorActor, NormalizedHit) ? NormalizedHit : 0.0f;
}

TArray<FSoftObjectPath> AC_MineableRockActor::GetNativeStoneRockMeshPaths()
{
	return {
		FSoftObjectPath(TEXT("/Game/StylizedIsland/Mesh/Props/Rocks/SM_Rock_01.SM_Rock_01")),
		FSoftObjectPath(TEXT("/Game/StylizedIsland/Mesh/Props/Rocks/SM_Rock_02.SM_Rock_02")),
		FSoftObjectPath(TEXT("/Game/StylizedIsland/Mesh/Props/Rocks/SM_Rock_03.SM_Rock_03")),
		FSoftObjectPath(TEXT("/Game/StylizedIsland/Mesh/Props/Rocks/SM_Rock_04.SM_Rock_04")),
		FSoftObjectPath(TEXT("/Game/StylizedIsland/Mesh/Props/Rock_Cluster/SM_Rock_Cluster_01.SM_Rock_Cluster_01")),
		FSoftObjectPath(TEXT("/Game/StylizedIsland/Mesh/Props/Rock_Cluster/SM_Rock_Cluster_02.SM_Rock_Cluster_02"))
	};
}

void AC_MineableRockActor::ConfigureForResourceType(EC_RockResourceType InResourceType, bool bApplyDefaultMesh)
{
	ResourceType = InResourceType;
	ApplyDefaultDropTableAndStats(InResourceType);
	CurrentHealth = MaxHealth;
	RockState = EC_MineableRockState::Intact;

	if (bApplyDefaultMesh)
	{
		ApplyDefaultMeshForResourceType(InResourceType);
	}

	if (IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->DisplayName = GetRockTypeDisplayName(InResourceType);
	}

	FitInteractionComponentsToMeshBounds();
	RefreshVisualState();
	UpdateInteractablePromptText();
}

void AC_MineableRockActor::ApplyCustomMeshVisual(
	UStaticMesh* InMesh,
	const FVector& InScale,
	const TArray<UMaterialInterface*>& InOverrideMaterials)
{
	SourceRockMesh = InMesh;
	SourceRockScale = InScale.IsNearlyZero() ? FVector::OneVector : InScale;
	SourceOverrideMaterials.Reset(InOverrideMaterials.Num());
	for (UMaterialInterface* Mat : InOverrideMaterials)
	{
		SourceOverrideMaterials.Add(Mat);
	}

	OnRep_RockVisualConfig();
	if (HasAuthority()) ForceNetUpdate();
}

void AC_MineableRockActor::InitializeFromWorldRockEntry(
	uint32 InRockStableHash,
	UStaticMesh* InRockMesh,
	const FVector& InMeshScale,
	EC_RockResourceType InResourceType,
	bool bStartDepleted,
	const TArray<UMaterialInterface*>& InOverrideMaterials)
{
	RockStableHash = InRockStableHash;
	bManagedByRockSubsystem = true;
	SourceRockMesh = InRockMesh;
	SourceRockScale = InMeshScale.IsNearlyZero() ? FVector::OneVector : InMeshScale;
	SourceOverrideMaterials.Reset(InOverrideMaterials.Num());
	for (UMaterialInterface* Mat : InOverrideMaterials)
	{
		SourceOverrideMaterials.Add(Mat);
	}
	ResourceType = InResourceType;

	ApplyDefaultDropTableAndStats(InResourceType);
	CurrentHealth = bStartDepleted ? 0.0f : MaxHealth;
	RockState = bStartDepleted ? EC_MineableRockState::Depleted : EC_MineableRockState::Intact;

	if (IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->DisplayName = GetRockTypeDisplayName(InResourceType);
	}

	OnRep_RockVisualConfig();
	RefreshVisualState();
	UpdateInteractablePromptText();
	if (HasAuthority()) ForceNetUpdate();
}

void AC_MineableRockActor::PrepareSourceRestoreForDestroy()
{
	bRestoreSourceOnDestroy = true;
	if (HasAuthority())
	{
		Multicast_RestoreLocalSourceRock();
	}
}

void AC_MineableRockActor::ApplyDefaultDropTableAndStats(EC_RockResourceType InType)
{
	DropTable.Reset();

	switch (InType)
	{
	case EC_RockResourceType::CopperOre:
		MaxHealth = 5.0f;
		DropTable.Add(MakeRockDrop(OakhavenTags::Item_CopperOre, 2, 3, 1.0f));
		DropTable.Add(MakeRockDrop(OakhavenTags::Item_Stone, 1, 2, 1.0f));
		break;
	case EC_RockResourceType::IronOre:
		MaxHealth = 6.0f;
		DropTable.Add(MakeRockDrop(OakhavenTags::Item_IronOre, 2, 3, 1.0f));
		DropTable.Add(MakeRockDrop(OakhavenTags::Item_Stone, 1, 2, 1.0f));
		DropTable.Add(MakeRockDrop(OakhavenTags::Item_Flint, 1, 1, 0.35f));
		break;
	case EC_RockResourceType::Coal:
		MaxHealth = 4.0f;
		DropTable.Add(MakeRockDrop(OakhavenTags::Item_Coal, 2, 4, 1.0f));
		DropTable.Add(MakeRockDrop(OakhavenTags::Item_Stone, 1, 2, 0.85f));
		break;
	case EC_RockResourceType::MagicCrystal:
		MaxHealth = 6.0f;
		DropTable.Add(MakeRockDrop(OakhavenTags::Item_MagicCrystal, 2, 3, 1.0f));
		DropTable.Add(MakeRockDrop(OakhavenTags::Item_Stone, 1, 2, 0.75f));
		break;
	case EC_RockResourceType::Stone:
	default:
		MaxHealth = 4.0f;
		DropTable.Add(MakeRockDrop(OakhavenTags::Item_Stone, 2, 4, 1.0f));
		DropTable.Add(MakeRockDrop(OakhavenTags::Item_Flint, 1, 1, 0.40f));
		break;
	}
}

void AC_MineableRockActor::ApplyDefaultMeshForResourceType(EC_RockResourceType InType)
{
	if (!IsValid(RockMesh)) return;
	UStaticMesh* LoadedMesh = LoadObject<UStaticMesh>(nullptr, GetDefaultRockMeshPath(InType));
	if (!IsValid(LoadedMesh))
	{
		const TCHAR* FallbackPath = (InType == EC_RockResourceType::MagicCrystal)
			? TEXT("/Game/StylizedIsland/Mesh/Props/SM_Crystals/SM_Stylized_Crystals_Mesh/SM_Stylized_Crystal_01_CrystalA.SM_Stylized_Crystal_01_CrystalA")
			: TEXT("/Game/StylizedIsland/Mesh/Props/Rocks/SM_Rock_02.SM_Rock_02");
		LoadedMesh = LoadObject<UStaticMesh>(nullptr, FallbackPath);
	}
	if (IsValid(LoadedMesh))
	{
		SourceRockMesh = LoadedMesh;
		RockMesh->SetStaticMesh(LoadedMesh);
	}
}

void AC_MineableRockActor::FitInteractionComponentsToMeshBounds()
{
	if (!IsValid(RockMesh)) return;
	const UStaticMesh* ActiveMesh = RockMesh->GetStaticMesh();
	if (!IsValid(ActiveMesh)) return;

	const FBoxSphereBounds LocalBounds = ActiveMesh->GetBounds();
	const FVector RelScale = RockMesh->GetRelativeScale3D();
	const FVector AbsScale = RelScale.GetAbs();
	const FVector ScaledCenter = LocalBounds.Origin * RelScale;
	const FVector ScaledExtent = LocalBounds.BoxExtent * AbsScale;
	const float RadiusXY = FMath::Max(ScaledExtent.X, ScaledExtent.Y);

	if (IsValid(InteractionSphere))
	{
		InteractionSphere->SetRelativeLocation(ScaledCenter);
		InteractionSphere->SetSphereRadius(FMath::Clamp(RadiusXY + 95.0f, 155.0f, 950.0f));
	}

	if (IsValid(MineInteractable))
	{
		const float PromptZ = FMath::Clamp(ScaledCenter.Z + ScaledExtent.Z + 45.0f, 95.0f, 320.0f);
		MineInteractable->SetRelativeLocation(FVector(ScaledCenter.X, ScaledCenter.Y, PromptZ));
	}

	if (IsValid(CrystalGlowLight))
	{
		const float GlowZ = ScaledCenter.Z + FMath::Min(ScaledExtent.Z, 120.0f);
		CrystalGlowLight->SetRelativeLocation(FVector(ScaledCenter.X, ScaledCenter.Y, GlowZ));
	}

	if (IsValid(RubbleMesh))
	{
		const float RubbleXY = FMath::Clamp(RadiusXY / 120.0f, 0.75f, 2.2f);
		RubbleMesh->SetRelativeLocation(FVector(ScaledCenter.X, ScaledCenter.Y, 0.0f));
		RubbleMesh->SetRelativeScale3D(FVector(RubbleXY, RubbleXY, FMath::Clamp(RubbleXY * 0.45f, 0.30f, 0.85f)));
	}

	if (IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->SlotApproachOffset = FVector(FMath::Clamp(RadiusXY + 90.0f, 130.0f, 650.0f), 0.0f, 0.0f);
	}
}

bool AC_MineableRockActor::ApplyMineHit(AActor* InstigatorActor, float Damage)
{
	if (!HasAuthority() || RockState == EC_MineableRockState::Depleted) return false;

	const bool bHasPickaxe = DoesMinerHoldPickaxe(InstigatorActor);
	if (bRequirePickaxeTool && !bHasPickaxe)
	{
		if (APlayerController* PC = ResolveMinerPC(InstigatorActor))
		{
			if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
			{
				BridgePC->ReceiveBridgeInfoMessage(NSLOCTEXT("OakhavenTown", "NeedPickaxeToMine", "需要快捷栏手持采矿镐才能开采矿石"));
			}
		}
		return false;
	}

	const float FinalDamage = FMath::Max(0.1f, Damage) * (bHasPickaxe ? PickaxeDamageMultiplier : 1.0f);
	CurrentHealth = FMath::Max(0.0f, CurrentHealth - FinalDamage);

	const FVector HitFrom = IsValid(InstigatorActor)
		? InstigatorActor->GetActorLocation()
		: (GetActorLocation() - GetActorForwardVector() * 120.0f);

	if (CurrentHealth > KINDA_SMALL_NUMBER)
	{
		if (CurrentHealth <= MaxHealth * 0.55f)
		{
			RockState = EC_MineableRockState::Cracked;
		}
		RefreshVisualState();
		UpdateInteractablePromptText();
		Multicast_PlayMineHitFeedback(HitFrom);
		ForceNetUpdate();
		return true;
	}

	RockState = EC_MineableRockState::Depleted;
	DaysSinceDepleted = 0;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(NPCMineTimerHandle);
	}
	CurrentStationOccupant.Reset();

	GrantMineDropsToActor(InstigatorActor);
	OnRockDepleted.Broadcast(this, InstigatorActor, ResourceType);

	if (bManagedByRockSubsystem && RockStableHash != 0)
	{
		if (UC_MineableRockSubsystem* RockSub = UC_MineableRockSubsystem::Get(this))
		{
			RockSub->NotifyRockDepleted(RockStableHash);
		}
	}

	RefreshVisualState();
	UpdateInteractablePromptText();
	ForceNetUpdate();
	return true;
}

void AC_MineableRockActor::RegrowRockAuthoritative()
{
	if (!HasAuthority()) return;

	CurrentHealth = MaxHealth;
	RockState = EC_MineableRockState::Intact;
	DaysSinceDepleted = 0;

	RefreshVisualState();
	UpdateInteractablePromptText();
	ForceNetUpdate();
}

void AC_MineableRockActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AddTag(IsValid(SmartObjectAffordance) && SmartObjectAffordance->InteractableTag.IsValid()
		? SmartObjectAffordance->InteractableTag
		: OakhavenTags::Interactable_MineRock);
}

bool AC_MineableRockActor::OccupyStation(AActor* WorkerActor)
{
	if (!HasAuthority() || !IsValid(WorkerActor) || RockState == EC_MineableRockState::Depleted) return false;
	if (CurrentStationOccupant.IsValid() && CurrentStationOccupant.Get() != WorkerActor) return false;

	CurrentStationOccupant = WorkerActor;
	StartOrStopNPCMineTimer();
	return true;
}

void AC_MineableRockActor::VacateStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor) || CurrentStationOccupant.Get() == WorkerActor)
	{
		CurrentStationOccupant.Reset();
		StartOrStopNPCMineTimer();
	}
}

bool AC_MineableRockActor::BeginWorkPostureAtStation(AActor* WorkerActor)
{
	return OccupyStation(WorkerActor);
}

void AC_MineableRockActor::EndWorkPostureAtStation(AActor* WorkerActor)
{
	VacateStation(WorkerActor);
}

FGameplayTag AC_MineableRockActor::GetStationSkillTag() const
{
	return EGA_Tags::Skill_UniversalEmbodied;
}

FTransform AC_MineableRockActor::GetStationWorkTransform() const
{
	const FVector Offset = IsValid(SmartObjectAffordance) ? SmartObjectAffordance->SlotApproachOffset : FVector(130.0f, 0.0f, 0.0f);
	const FVector WorldPos = GetActorTransform().TransformPosition(Offset);
	const FRotator FacingRot = (GetActorLocation() - WorldPos).Rotation();
	return FTransform(FRotator(0.0f, FacingRot.Yaw, 0.0f), WorldPos);
}

FName AC_MineableRockActor::GetStationAnchorId() const
{
	return IsValid(SmartObjectAffordance) ? SmartObjectAffordance->ObjectId : GetFName();
}

FGameplayTag AC_MineableRockActor::GetInteractablePortTag() const
{
	return IsValid(SmartObjectAffordance) ? SmartObjectAffordance->InteractableTag : OakhavenTags::Interactable_MineRock;
}

FName AC_MineableRockActor::GetInteractablePortId() const
{
	return GetStationAnchorId();
}

void AC_MineableRockActor::ComputeRockMineApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const
{
	const FVector RockLoc = GetActorLocation();
	FVector CenterWorld = RockLoc;
	float BoundsRadiusXY = 55.0f;

	if (IsValid(RockMesh))
	{
		const FBoxSphereBounds WorldBounds = RockMesh->Bounds;
		CenterWorld = WorldBounds.Origin;
		BoundsRadiusXY = FMath::Clamp(FMath::Max(WorldBounds.BoxExtent.X, WorldBounds.BoxExtent.Y), 30.0f, 360.0f);
	}

	FVector AwayDir = IsValid(InstigatorActor)
		? (InstigatorActor->GetActorLocation() - CenterWorld).GetSafeNormal2D()
		: GetActorForwardVector().GetSafeNormal2D();
	if (AwayDir.IsNearlyZero()) AwayDir = FVector::ForwardVector;

	// 在矿石腰部与胸口高度水平射线直击 RockMesh 外表面，自适应大小矿脉（零穿腿、零隔空砸空气）
	FVector SurfacePoint = FVector(CenterWorld.X, CenterWorld.Y, RockLoc.Z) + AwayDir * FMath::Clamp(BoundsRadiusXY * 0.72f, 30.0f, 260.0f);
	if (IsValid(RockMesh))
	{
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(RockMineSurfaceTrace), true, InstigatorActor);
		const float Heights[2] = { RockLoc.Z + 55.0f, RockLoc.Z + 95.0f };
		float BestProj = -FLT_MAX;
		for (float TraceZ : Heights)
		{
			const FVector TraceEnd(CenterWorld.X, CenterWorld.Y, TraceZ);
			const FVector TraceStart = TraceEnd + AwayDir * (BoundsRadiusXY + 140.0f);
			FHitResult Hit;
			if (RockMesh->LineTraceComponent(Hit, TraceStart, TraceEnd, QueryParams) && Hit.bBlockingHit)
			{
				const float Proj = FVector::DotProduct(Hit.ImpactPoint - CenterWorld, AwayDir);
				if (Proj > BestProj)
				{
					BestProj = Proj;
					SurfacePoint = Hit.ImpactPoint;
				}
			}
		}
	}

	// 距岩石外表面 104cm 挥镐落点：镐尖精准砸中岩石表面且前倾下挥全程头胸 0 穿模、100% 自由解锁
	OutStandLoc = FVector(SurfacePoint.X, SurfacePoint.Y, RockLoc.Z) + AwayDir * 104.0f;
	OutFaceRot = FRotator(0.0f, (-AwayDir).Rotation().Yaw, 0.0f);
}

FVector AC_MineableRockActor::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	if (IsValid(RequestingActor))
	{
		FVector StandLoc;
		FRotator FaceRot;
		ComputeRockMineApproachTransform(RequestingActor, StandLoc, FaceRot);
		return StandLoc;
	}
	return GetStationWorkTransform().GetLocation();
}

bool AC_MineableRockActor::CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const
{
	if (RockState == EC_MineableRockState::Depleted)
	{
		OutBlockedReason = TEXT("Rock_Depleted");
		return false;
	}
	if (bRequirePickaxeTool && IsValid(RequestingActor) && !DoesMinerHoldPickaxe(RequestingActor))
	{
		OutBlockedReason = TEXT("Rock_NeedPickaxe");
		return false;
	}
	if (IsValid(SmartObjectAffordance))
	{
		return SmartObjectAffordance->CanActorUseSmartObject(RequestingActor, ItemOrParamId, OutBlockedReason);
	}
	return true;
}

bool AC_MineableRockActor::ExecutePortInteraction(
	AActor* RequestingActor,
	FName ItemOrParamId,
	const FString& ExtraArgsJson,
	FString& OutFailureReason)
{
	if (!HasAuthority())
	{
		OutFailureReason = TEXT("NoAuthority");
		return false;
	}
	if (RockState == EC_MineableRockState::Depleted)
	{
		OutFailureReason = TEXT("Rock_Depleted");
		return false;
	}
	if (!ApplyMineHit(RequestingActor, MineDamagePerHit))
	{
		OutFailureReason = TEXT("Rock_Mine_Rejected");
		return false;
	}
	return true;
}

void AC_MineableRockActor::OnRep_RockVisualConfig()
{
	if (IsValid(RockMesh) && IsValid(SourceRockMesh))
	{
		RockMesh->SetStaticMesh(SourceRockMesh);
		RockMesh->SetRelativeScale3D(SourceRockScale.IsNearlyZero() ? FVector::OneVector : SourceRockScale);
		RockMesh->EmptyOverrideMaterials();
		for (int32 MatIdx = 0; MatIdx < SourceOverrideMaterials.Num(); ++MatIdx)
		{
			if (IsValid(SourceOverrideMaterials[MatIdx]))
			{
				RockMesh->SetMaterial(MatIdx, SourceOverrideMaterials[MatIdx]);
			}
		}
	}

	FitInteractionComponentsToMeshBounds();

	if (bManagedByRockSubsystem && RockStableHash != 0 && !bLocalSourceHidden)
	{
		if (UC_MineableRockSubsystem* RockSub = UC_MineableRockSubsystem::Get(this))
		{
			bLocalSourceHidden = RockSub->SetLocalSourceRockHidden(RockStableHash, true);
		}
	}

	RefreshVisualState();
	UpdateInteractablePromptText();
}

void AC_MineableRockActor::Multicast_RestoreLocalSourceRock_Implementation()
{
	bRestoreSourceOnDestroy = true;
	if (bManagedByRockSubsystem && bLocalSourceHidden && RockStableHash != 0)
	{
		if (UC_MineableRockSubsystem* RockSub = UC_MineableRockSubsystem::Get(this))
		{
			RockSub->SetLocalSourceRockHidden(RockStableHash, false);
		}
		bLocalSourceHidden = false;
	}
}

void AC_MineableRockActor::OnRep_RockState()
{
	RefreshVisualState();
	UpdateInteractablePromptText();
}

void AC_MineableRockActor::OnRep_Health()
{
	UpdateInteractablePromptText();
}

void AC_MineableRockActor::HandleInteractableUsed(
	UEI_InteractorComponent* Interactor,
	UEI_InteractableComponent* Interactable,
	bool bIsLocal)
{
	if (bIsLocal || !HasAuthority() || !IsValid(Interactor) || RockState == EC_MineableRockState::Depleted) return;
	AActor* InteractorOwner = Interactor->GetOwner();
	const bool bHasPickaxe = DoesMinerHoldPickaxe(InteractorOwner);
	if (bRequirePickaxeTool && !bHasPickaxe)
	{
		if (APlayerController* PC = ResolveMinerPC(InteractorOwner))
		{
			if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
			{
				BridgePC->ReceiveBridgeInfoMessage(NSLOCTEXT("OakhavenTown", "NeedPickaxeToMine", "需要快捷栏手持采矿镐才能开采矿石"));
			}
		}
		return;
	}

	const TCHAR* MontagePath = bHasPickaxe
		? TEXT("/Game/0_Cooker/Animations/Montages/Gathering/AM_C_Gather_PickaxeMine.AM_C_Gather_PickaxeMine")
		: TEXT("/Game/0_Cooker/Animations/Montages/Gathering/AM_C_Gather_ForageBush.AM_C_Gather_ForageBush");
	const TSoftObjectPtr<UAnimMontage> MineMontage((FSoftObjectPath(MontagePath)));

	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(InteractorOwner);
		IsValid(MotionComp) && IsValid(MineInteractable))
	{
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(PendingMineImpactTimerHandle);

		FVector StandLoc;
		FRotator FaceRot;
		ComputeRockMineApproachTransform(InteractorOwner, StandLoc, FaceRot);

		FCB_InteractionWalkApproachParams WalkParams;
		WalkParams.TargetLocation = StandLoc;
		WalkParams.TargetRotation = FaceRot;
		WalkParams.TargetActor = this;
		WalkParams.WatchMontage = MineMontage;
		WalkParams.ActionLockDuration = 1.15f;
		WalkParams.ArrivalPosToleranceCm = 8.0f;
		WalkParams.ArrivalYawToleranceDeg = 10.0f;
		WalkParams.MaxApproachSeconds = 2.0f;
		WalkParams.bAllowPlayerCancel = true;
		WalkParams.LockReason = TEXT("MineRock");

		TWeakObjectPtr<AActor> WeakInstigator(InteractorOwner);
		MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(this, [this, WeakInstigator, MineMontage](bool bArrived)
		{
			if (!bArrived || !HasAuthority() || RockState == EC_MineableRockState::Depleted) return;
			AActor* Actor = WeakInstigator.Get();
			if (!IsValid(Actor) || !IsValid(MineInteractable)) return;

			MineInteractable->TriggerOneShotInteractionMontage(Actor, MineMontage);

			// 对齐 AM_C_Gather_PickaxeMine 镐尖砸中矿石帧（~0.38s）再触发岩石震动与采集结算
			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().ClearTimer(PendingMineImpactTimerHandle);
				World->GetTimerManager().SetTimer(PendingMineImpactTimerHandle, FTimerDelegate::CreateWeakLambda(this, [this, WeakInstigator]()
				{
					if (HasAuthority() && RockState != EC_MineableRockState::Depleted)
					{
						ApplyMineHit(WeakInstigator.Get(), MineDamagePerHit);
					}
				}), 0.38f, false);
			}
			else
			{
				ApplyMineHit(Actor, MineDamagePerHit);
			}
		}));
		return;
	}

	if (ApplyMineHit(InteractorOwner, MineDamagePerHit) && IsValid(MineInteractable))
	{
		MineInteractable->TriggerOneShotInteractionMontage(InteractorOwner, MineMontage);
	}
}

void AC_MineableRockActor::HandleAffordanceStateChanged()
{
	if (!HasAuthority()) return;
	StartOrStopNPCMineTimer();
}

void AC_MineableRockActor::Multicast_PlayMineHitFeedback_Implementation(FVector HitOriginWorld)
{
	if (RockState == EC_MineableRockState::Depleted) return;

	FVector AwayDir = (GetActorLocation() - HitOriginWorld).GetSafeNormal2D();
	if (AwayDir.IsNearlyZero()) AwayDir = FVector::ForwardVector;

	HitShakeOffsetDir = GetActorTransform().InverseTransformVectorNoScale(AwayDir);
	HitShakeElapsed = 0.0f;
	bPlayingHitShake = true;
	SetActorTickEnabled(true);
}

void AC_MineableRockActor::RefreshVisualState()
{
	const bool bDepleted = (RockState == EC_MineableRockState::Depleted);
	const bool bCracked = (RockState == EC_MineableRockState::Cracked);

	if (IsValid(RockMesh))
	{
		RockMesh->SetVisibility(!bDepleted, true);
		RockMesh->SetHiddenInGame(bDepleted);
		RockMesh->SetCollisionEnabled(bDepleted ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
	}

	if (IsValid(RockPivot))
	{
		RockPivot->SetRelativeScale3D(bCracked ? FVector(0.94f, 0.94f, 0.90f) : FVector::OneVector);
	}

	if (IsValid(RubbleMesh))
	{
		RubbleMesh->SetVisibility(bDepleted, true);
		RubbleMesh->SetHiddenInGame(!bDepleted);
	}

	if (IsValid(CrystalGlowLight))
	{
		CrystalGlowLight->SetVisibility(!bDepleted && ResourceType == EC_RockResourceType::MagicCrystal);
	}

	if (IsValid(InteractionSphere))
	{
		InteractionSphere->SetCollisionEnabled(bDepleted ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryOnly);
	}

	if (IsValid(MineInteractable))
	{
		MineInteractable->SetComponentTickEnabled(!bDepleted);
	}

	if (bDepleted && HasAuthority())
	{
		if (IsValid(SmartObjectComponent))
		{
			if (USmartObjectSubsystem* SOSub = USmartObjectSubsystem::GetCurrent(GetWorld()))
			{
				SOSub->UnregisterSmartObject(SmartObjectComponent);
			}
		}
	}
}

void AC_MineableRockActor::UpdateInteractablePromptText()
{
	if (!IsValid(MineInteractable)) return;

	const FText RockLabel = GetRockTypeDisplayName(ResourceType);
	const int32 HitsRemaining = FMath::CeilToInt(FMath::Max(0.0f, CurrentHealth));

	FText Display;
	FText Tooltip;
	if (RockState == EC_MineableRockState::Depleted)
	{
		Display = FText::Format(NSLOCTEXT("OakhavenTown", "RockDepletedPrompt", "{0}（已采空）"), RockLabel);
		Tooltip = NSLOCTEXT("OakhavenTown", "RockDepletedTip", "矿脉已枯竭，数日后将自然再生");
	}
	else if (CurrentHealth < MaxHealth - KINDA_SMALL_NUMBER)
	{
		Display = FText::Format(NSLOCTEXT("OakhavenTown", "MineRockProgress", "开采{0}（剩余 {1}）"), RockLabel, FText::AsNumber(HitsRemaining));
		Tooltip = bRequirePickaxeTool
			? NSLOCTEXT("OakhavenTown", "MineRockRequirePickaxeProgressTip", "需要快捷栏手持采矿镐才可开采")
			: NSLOCTEXT("OakhavenTown", "MineRockProgressTip", "继续开采获取矿石与石材（快捷栏手持矿镐效率翻倍）");
	}
	else
	{
		Display = FText::Format(NSLOCTEXT("OakhavenTown", "MineRockReady", "开采{0}"), RockLabel);
		Tooltip = bRequirePickaxeTool
			? NSLOCTEXT("OakhavenTown", "MineRockRequirePickaxeReadyTip", "需要快捷栏手持采矿镐才可开采")
			: NSLOCTEXT("OakhavenTown", "MineRockReadyTip", "开采获取石材与矿产（快捷栏手持矿镐效率翻倍）");
	}

	if (HasAuthority())
	{
		MineInteractable->SetDisplayText(Display);
		MineInteractable->SetTooltipText(Tooltip);
	}
	else
	{
		MineInteractable->InteractableData.DisplayText = Display;
		MineInteractable->InteractableData.TooltipText = Tooltip;
		MineInteractable->RefreshInteractableData();
	}
}

bool AC_MineableRockActor::DoesMinerHoldPickaxe(const AActor* InstigatorActor) const
{
	if (!RequiredToolTag.IsValid() || !IsValid(InstigatorActor)) return false;

	const AActor* PawnActor = InstigatorActor;
	if (const AController* Ctrl = Cast<AController>(InstigatorActor))
	{
		PawnActor = Ctrl->GetPawn();
	}
	else if (const APlayerState* PS = Cast<APlayerState>(InstigatorActor))
	{
		PawnActor = PS->GetPawn();
	}

	const UNI_HeldItemVisualComponent* HeldVisual = IsValid(PawnActor)
		? PawnActor->FindComponentByClass<UNI_HeldItemVisualComponent>()
		: nullptr;
	if (IsValid(HeldVisual) && HeldVisual->GetHeldItemTag().MatchesTag(RequiredToolTag)) return true;

	APlayerController* PC = ResolveMinerPC(const_cast<AActor*>(InstigatorActor));
	if (const AC_PlayerController* CookerPC = Cast<AC_PlayerController>(PC))
	{
		if (const UNI_InventoryItem* SelectedItem = CookerPC->GetSelectedHotbarItem())
		{
			if (SelectedItem->GetItemTypeTag().MatchesTag(RequiredToolTag)) return true;
		}
		return false;
	}

	// 玩家严格依据快捷栏手持判定；仅对非玩家 NPC 保留背包兜底
	if (IsValid(PC) || IsValid(HeldVisual)) return false;

	const UNI_InventoryBaseComponent* Inv = ResolveMinerInventory(InstigatorActor);
	if (!IsValid(Inv)) return false;
	return Inv->HasItemByTag(RequiredToolTag, 1, ENI_InventoryTagMatch::IncludeChildren);
}

void AC_MineableRockActor::GrantMineDropsToActor(AActor* InstigatorActor)
{
	if (!HasAuthority()) return;

	UNI_InventoryBaseComponent* Inv = ResolveMinerInventory(InstigatorActor);
	TArray<FString> GrantedParts;

	for (const FC_SurvivalDropEntry& Entry : DropTable)
	{
		if (!Entry.ItemTag.IsValid()) continue;
		if (Entry.DropChance < 1.0f && FMath::FRand() > Entry.DropChance) continue;

		const int32 Count = FMath::RandRange(FMath::Max(1, Entry.MinCount), FMath::Max(Entry.MinCount, Entry.MaxCount));
		if (IsValid(Inv))
		{
			const FNI_InventoryOperationResult AddRes = Inv->TryAddItemByTag(Entry.ItemTag, Count);
			if (AddRes.bSuccess)
			{
				GrantedParts.Add(FString::Printf(TEXT("%s ×%d"), *OakhavenTags::GetItemDisplayName(Entry.ItemTag).ToString(), Count));
			}
		}
		else
		{
			GrantedParts.Add(FString::Printf(TEXT("%s ×%d"), *OakhavenTags::GetItemDisplayName(Entry.ItemTag).ToString(), Count));
		}
	}

	if (APlayerController* PC = ResolveMinerPC(InstigatorActor))
	{
		if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
		{
			const FString Summary = GrantedParts.IsEmpty()
				? OakhavenTags::GetItemDisplayName(OakhavenTags::Item_Stone).ToString()
				: FString::Join(GrantedParts, TEXT("、"));
			const FText Msg = FText::Format(
				NSLOCTEXT("OakhavenTown", "RockMinedReward", "采矿完成（{0}）：获得 {1}"),
				GetRockTypeDisplayName(ResourceType),
				FText::FromString(Summary));
			BridgePC->ReceiveBridgeInfoMessage(Msg);
		}
	}
}

void AC_MineableRockActor::StartOrStopNPCMineTimer()
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !IsValid(World)) return;

	AActor* ActiveNPC = CurrentStationOccupant.Get();
	if (!IsValid(ActiveNPC) && IsValid(SmartObjectAffordance))
	{
		ActiveNPC = SmartObjectAffordance->GetCurrentOccupantActor();
	}

	const bool bShouldRun = (RockState != EC_MineableRockState::Depleted) && IsValid(ActiveNPC);
	if (bShouldRun)
	{
		if (!World->GetTimerManager().IsTimerActive(NPCMineTimerHandle))
		{
			World->GetTimerManager().SetTimer(
				NPCMineTimerHandle,
				this,
				&AC_MineableRockActor::HandleNPCMineTimerTick,
				FMath::Max(0.25f, NPCMineIntervalSeconds),
				true);
		}
	}
	else
	{
		World->GetTimerManager().ClearTimer(NPCMineTimerHandle);
	}
}

void AC_MineableRockActor::HandleNPCMineTimerTick()
{
	if (!HasAuthority() || RockState == EC_MineableRockState::Depleted)
	{
		StartOrStopNPCMineTimer();
		return;
	}

	AActor* Worker = CurrentStationOccupant.Get();
	if (!IsValid(Worker) && IsValid(SmartObjectAffordance))
	{
		Worker = SmartObjectAffordance->GetCurrentOccupantActor();
	}
	if (!IsValid(Worker))
	{
		StartOrStopNPCMineTimer();
		return;
	}

	ApplyMineHit(Worker, MineDamagePerHit);
}

void AC_MineableRockActor::HandleGlobalDayAdvanced(int32 NewDay, FName Reason, bool bIsNaturalRollover)
{
	if (!HasAuthority() || bManagedByRockSubsystem || RockState != EC_MineableRockState::Depleted) return;

	++DaysSinceDepleted;
	if (DaysSinceDepleted >= FMath::Max(1, RegrowAfterDays))
	{
		RegrowRockAuthoritative();
	}
}
