// Copyright @Cooker Dev

#include "Actors/C_ChoppableTreeActor.h"

#include "Animation/AnimMontage.h"
#include "DrawDebugHelpers.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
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
#include "Net/UnrealNetwork.h"
#include "OakhavenTownModule.h"
#include "Ports/CB_PlayerBridgeInterface.h"
#include "SmartObjectComponent.h"
#include "SmartObjectSubsystem.h"
#include "Subsystems/C_ChoppableTreeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "TimerManager.h"
#include "Types/C_OakhavenTags.h"
#include "Types/EGA_Tags.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	APlayerController* ResolveTreeChopperPC(AActor* InstigatorActor)
	{
		if (!IsValid(InstigatorActor)) return nullptr;
		if (APlayerController* PC = Cast<APlayerController>(InstigatorActor)) return PC;
		if (const APawn* Pawn = Cast<APawn>(InstigatorActor)) return Cast<APlayerController>(Pawn->GetController());
		if (const APlayerState* PS = Cast<APlayerState>(InstigatorActor)) return Cast<APlayerController>(PS->GetOwningController());
		return nullptr;
	}

	UNI_InventoryBaseComponent* ResolveTreeChopperInventory(const AActor* InstigatorActor)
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

	FC_TreeDropEntry MakeTreeDrop(const FGameplayTag& InTag, int32 InMin, int32 InMax, float InChance = 1.0f)
	{
		FC_TreeDropEntry Entry;
		Entry.ItemTag = InTag;
		Entry.MinCount = FMath::Max(1, InMin);
		Entry.MaxCount = FMath::Max(Entry.MinCount, InMax);
		Entry.DropChance = FMath::Clamp(InChance, 0.0f, 1.0f);
		return Entry;
	}
}

AC_ChoppableTreeActor::AC_ChoppableTreeActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;
	SetNetCullDistanceSquared(FMath::Square(6000.0f));

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	FallPivot = CreateDefaultSubobject<USceneComponent>(TEXT("FallPivot"));
	FallPivot->SetupAttachment(SceneRoot);

	TreeMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TreeMesh"));
	TreeMesh->SetupAttachment(FallPivot);
	TreeMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
	TreeMesh->SetCanEverAffectNavigation(false);

	StumpMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StumpMesh"));
	StumpMesh->SetupAttachment(SceneRoot);
	StumpMesh->SetVisibility(false, true);
	StumpMesh->SetHiddenInGame(true);
	StumpMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	StumpMesh->SetCanEverAffectNavigation(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> StylizedStumpFinder(
		TEXT("/Game/StylizedIsland/Mesh/Props/SM_Stylized_Stump/SM_Stylized_Stump/SM_TrunkTree.SM_TrunkTree"));
	if (StylizedStumpFinder.Succeeded())
	{
		CustomStumpMesh = StylizedStumpFinder.Object;
		StumpMesh->SetStaticMesh(StylizedStumpFinder.Object);
		StumpMesh->SetRelativeLocation(FVector::ZeroVector);
		StumpMesh->SetRelativeScale3D(FVector(0.85f, 0.85f, 0.85f));
		bStumpIsNativeMesh = true;
	}
	else
	{
		static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultCylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		if (DefaultCylinderMesh.Succeeded())
		{
			StumpMesh->SetStaticMesh(DefaultCylinderMesh.Object);
			StumpMesh->SetRelativeLocation(FVector(0.0f, 0.0f, 22.0f));
			StumpMesh->SetRelativeScale3D(FVector(0.62f, 0.62f, 0.45f));
		}
	}

	InteractionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractionSphere"));
	InteractionSphere->SetupAttachment(SceneRoot);
	InteractionSphere->SetRelativeLocation(FVector(0.0f, 0.0f, 120.0f));
	InteractionSphere->SetSphereRadius(165.0f);
	InteractionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionSphere->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	InteractionSphere->SetCanEverAffectNavigation(false);

	ChopInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("ChopInteractable"));
	ChopInteractable->SetupAttachment(SceneRoot);
	ChopInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, 145.0f));
	ChopInteractable->InteractableData.DisplayText = NSLOCTEXT("OakhavenTown", "ChopTreePrompt", "砍伐树木");
	ChopInteractable->InteractableData.TooltipText = NSLOCTEXT("OakhavenTown", "ChopTreeTip", "砍伐获取木材与林产（快捷栏手持伐木斧效率翻倍）");
	ChopInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	ChopInteractable->ActionTag = OakhavenTags::Action_ChopTree;

	SmartObjectComponent = CreateDefaultSubobject<USmartObjectComponent>(TEXT("SmartObjectComponent"));
	SmartObjectComponent->SetupAttachment(SceneRoot);

	SmartObjectAffordance = CreateDefaultSubobject<UEGA_SmartObjectAffordanceComponent>(TEXT("SmartObjectAffordance"));
	SmartObjectAffordance->ObjectId = TEXT("ChoppableTree");
	SmartObjectAffordance->DisplayName = NSLOCTEXT("OakhavenTown", "TreeSmartObjectName", "可砍伐树木");
	SmartObjectAffordance->InteractableTag = EGA_Tags::Interactable_Prop;
	SmartObjectAffordance->SupportedActions = { TEXT("chop"), TEXT("harvest"), TEXT("use"), TEXT("work") };
	SmartObjectAffordance->TargetPosture = EEGA_NPCPosture::Standing;
	SmartObjectAffordance->bRequireSmartObjectSlotClaim = true;
	SmartObjectAffordance->bAutoRegisterSmartObjectOnBeginPlay = true;
	SmartObjectAffordance->SlotApproachOffset = FVector(125.0f, 0.0f, 0.0f);
	SmartObjectAffordance->SlotApproachRotation = FRotator(0.0f, 180.0f, 0.0f);
	SmartObjectAffordance->DefaultUseDurationSeconds = 4.5f;

	WoodRewardItemTag = OakhavenTags::Item_Wood;
	RequiredToolTag = OakhavenTags::Item_Axe;
	CurrentHealth = MaxHealth;
}

void AC_ChoppableTreeActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AC_ChoppableTreeActor, TreeStableHash);
	DOREPLIFETIME(AC_ChoppableTreeActor, SourceTreeMesh);
	DOREPLIFETIME(AC_ChoppableTreeActor, SourceTreeScale);
	DOREPLIFETIME(AC_ChoppableTreeActor, TreeSpecies);
	DOREPLIFETIME(AC_ChoppableTreeActor, TreeState);
	DOREPLIFETIME(AC_ChoppableTreeActor, CurrentHealth);
	DOREPLIFETIME(AC_ChoppableTreeActor, ReplicatedFallDirection);
	DOREPLIFETIME(AC_ChoppableTreeActor, bRestoreHISMOnDestroy);
}

void AC_ChoppableTreeActor::InitializeFromForestEntry(
	uint32 InTreeStableHash,
	UStaticMesh* InTreeMesh,
	const FVector& InMeshScale,
	EC_TreeSpecies InTreeSpecies,
	bool bStartAsStump)
{
	TreeStableHash = InTreeStableHash;
	SourceTreeMesh = InTreeMesh;
	SourceTreeScale = InMeshScale;
	TreeSpecies = InTreeSpecies;

	ApplySpeciesProfile();

	CurrentHealth = bStartAsStump ? 0.0f : MaxHealth;
	TreeState = bStartAsStump ? EC_ChoppableTreeState::Stump : EC_ChoppableTreeState::Standing;

	if (IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->ObjectId = FName(*FString::Printf(TEXT("Tree_%08X"), TreeStableHash));
		SmartObjectAffordance->DisplayName = GetSpeciesDisplayName();
	}

	if (bStartAsStump) SetNetCullDistanceSquared(FMath::Square(18000.0f));
	ApplyReplicatedMeshAndVisuals();
}

void AC_ChoppableTreeActor::ApplySpeciesProfile()
{
	SpeciesDropTable.Reset();
	HitShakeFruitTag = FGameplayTag();
	HitShakeFruitChance = 0.0f;

	switch (TreeSpecies)
	{
	case EC_TreeSpecies::Pine:
		MaxHealth = 4.0f;
		WoodYieldOnFell = 3;
		WoodRewardItemTag = OakhavenTags::Item_PineWood;
		SpeciesDropTable.Add(MakeTreeDrop(OakhavenTags::Item_PineWood, 3, 4, 1.0f));
		SpeciesDropTable.Add(MakeTreeDrop(OakhavenTags::Item_Resin, 1, 2, 0.55f));
		break;

	case EC_TreeSpecies::AppleFruit:
		MaxHealth = 3.0f;
		WoodYieldOnFell = 2;
		WoodRewardItemTag = OakhavenTags::Item_Wood;
		SpeciesDropTable.Add(MakeTreeDrop(OakhavenTags::Item_Wood, 2, 3, 1.0f));
		SpeciesDropTable.Add(MakeTreeDrop(OakhavenTags::Item_Crop_Apple, 2, 3, 1.0f));
		SpeciesDropTable.Add(MakeTreeDrop(OakhavenTags::Item_Seed_AppleTree, 1, 1, 0.45f));
		HitShakeFruitTag = OakhavenTags::Item_Crop_Apple;
		HitShakeFruitChance = 0.40f;
		break;

	case EC_TreeSpecies::OrangeFruit:
		MaxHealth = 3.0f;
		WoodYieldOnFell = 2;
		WoodRewardItemTag = OakhavenTags::Item_Wood;
		SpeciesDropTable.Add(MakeTreeDrop(OakhavenTags::Item_Wood, 2, 3, 1.0f));
		SpeciesDropTable.Add(MakeTreeDrop(OakhavenTags::Item_Crop_Orange, 2, 3, 1.0f));
		SpeciesDropTable.Add(MakeTreeDrop(OakhavenTags::Item_Seed_OrangeTree, 1, 1, 0.45f));
		HitShakeFruitTag = OakhavenTags::Item_Crop_Orange;
		HitShakeFruitChance = 0.40f;
		break;

	case EC_TreeSpecies::MagicWillow:
		MaxHealth = 5.0f;
		WoodYieldOnFell = 3;
		WoodRewardItemTag = OakhavenTags::Item_MagicWood;
		SpeciesDropTable.Add(MakeTreeDrop(OakhavenTags::Item_MagicWood, 3, 4, 1.0f));
		SpeciesDropTable.Add(MakeTreeDrop(OakhavenTags::Item_GlowingSap, 1, 2, 0.50f));
		break;

	case EC_TreeSpecies::Oak:
	default:
		MaxHealth = 3.0f;
		WoodYieldOnFell = 3;
		WoodRewardItemTag = OakhavenTags::Item_Wood;
		SpeciesDropTable.Add(MakeTreeDrop(OakhavenTags::Item_Wood, 3, 3, 1.0f));
		SpeciesDropTable.Add(MakeTreeDrop(OakhavenTags::Item_Fiber, 1, 2, 0.40f));
		break;
	}
}

FText AC_ChoppableTreeActor::GetSpeciesDisplayName() const
{
	switch (TreeSpecies)
	{
	case EC_TreeSpecies::Pine:        return NSLOCTEXT("OakhavenTown", "Species_Pine", "针叶松");
	case EC_TreeSpecies::AppleFruit:  return NSLOCTEXT("OakhavenTown", "Species_Apple", "苹果树");
	case EC_TreeSpecies::OrangeFruit: return NSLOCTEXT("OakhavenTown", "Species_Orange", "橙子树");
	case EC_TreeSpecies::MagicWillow: return NSLOCTEXT("OakhavenTown", "Species_MagicWillow", "荧光蓝柳");
	case EC_TreeSpecies::Oak:
	default:                          return NSLOCTEXT("OakhavenTown", "Species_Oak", "橡树");
	}
}

void AC_ChoppableTreeActor::BeginPlay()
{
	Super::BeginPlay();

	if (SpeciesDropTable.IsEmpty()) ApplySpeciesProfile();
	ApplyReplicatedMeshAndVisuals();
	NotifyLocalHISMVisibility(true);

	if (IsValid(ChopInteractable))
	{
		ChopInteractable->OnInteract.AddUniqueDynamic(this, &AC_ChoppableTreeActor::HandleInteractableUsed);
		UpdateInteractablePromptText();
	}

	if (HasAuthority() && IsValid(SmartObjectAffordance))
	{
		AffordanceStateHandle = SmartObjectAffordance->OnAffordanceStateChanged.AddUObject(
			this, &AC_ChoppableTreeActor::HandleAffordanceStateChanged);
	}

	if (TreeState != EC_ChoppableTreeState::Standing)
	{
		DisableChoppingCapabilities();
	}
}

void AC_ChoppableTreeActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(NPCChopTimerHandle);
		World->GetTimerManager().ClearTimer(FinishFallTimerHandle);
		World->GetTimerManager().ClearTimer(PendingChopImpactTimerHandle);
	}

	if (IsValid(ChopInteractable))
	{
		ChopInteractable->OnInteract.RemoveDynamic(this, &AC_ChoppableTreeActor::HandleInteractableUsed);
	}

	if (IsValid(SmartObjectAffordance) && AffordanceStateHandle.IsValid())
	{
		SmartObjectAffordance->OnAffordanceStateChanged.Remove(AffordanceStateHandle);
		AffordanceStateHandle.Reset();
	}

	if (bRestoreHISMOnDestroy && EndPlayReason != EEndPlayReason::EndPlayInEditor && EndPlayReason != EEndPlayReason::Quit)
	{
		NotifyLocalHISMVisibility(false);
	}

	Super::EndPlay(EndPlayReason);
}

void AC_ChoppableTreeActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!IsValid(FallPivot))
	{
		SetActorTickEnabled(false);
		return;
	}

	if (TreeState == EC_ChoppableTreeState::Falling)
	{
		FallElapsed += DeltaSeconds;
		const float SafeDuration = FMath::Max(0.2f, FallDurationSeconds);
		const float Alpha = FMath::Clamp(FallElapsed / SafeDuration, 0.0f, 1.0f);
		const float EasedAngle = FMath::Pow(Alpha, 2.35f) * 86.0f;

		const FVector LocalFallDir = GetActorTransform().InverseTransformVectorNoScale(ReplicatedFallDirection).GetSafeNormal2D();
		const FVector Axis = FVector::CrossProduct(FVector::UpVector, LocalFallDir.IsNearlyZero() ? FVector::ForwardVector : LocalFallDir).GetSafeNormal();
		const FQuat TiltQuat = FQuat(Axis.IsNearlyZero() ? FVector::RightVector : Axis, FMath::DegreesToRadians(EasedAngle));
		FallPivot->SetRelativeRotation(TiltQuat);

		if (Alpha >= 1.0f) SetActorTickEnabled(false);
		return;
	}

	if (HitShakeElapsed < HitShakeDuration)
	{
		HitShakeElapsed += DeltaSeconds;
		const float Norm = FMath::Clamp(HitShakeElapsed / FMath::Max(0.05f, HitShakeDuration), 0.0f, 1.0f);
		const float Decay = 1.0f - Norm;
		const float AngleDeg = FMath::Sin(Norm * PI * 5.0f) * 3.8f * Decay;
		FallPivot->SetRelativeRotation(FQuat(HitShakeAxis, FMath::DegreesToRadians(AngleDeg)));

		if (Norm >= 1.0f)
		{
			FallPivot->SetRelativeRotation(FQuat::Identity);
			SetActorTickEnabled(false);
		}
		return;
	}

	SetActorTickEnabled(false);
}

float AC_ChoppableTreeActor::TakeDamage(
	float DamageAmount,
	FDamageEvent const& DamageEvent,
	AController* EventInstigator,
	AActor* DamageCauser)
{
	const float BaseDamage = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (!HasAuthority() || TreeState != EC_ChoppableTreeState::Standing) return 0.0f;

	AActor* InstigatorActor = IsValid(EventInstigator) && IsValid(EventInstigator->GetPawn())
		? Cast<AActor>(EventInstigator->GetPawn())
		: DamageCauser;

	const float NormalizedHit = FMath::Clamp(FMath::Max(BaseDamage, DamageAmount) * 0.04f, ChopDamagePerHit, MaxHealth);
	return ApplyChopHit(InstigatorActor, NormalizedHit) ? NormalizedHit : 0.0f;
}

void AC_ChoppableTreeActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	if (IsValid(SmartObjectAffordance) && SmartObjectAffordance->InteractableTag.IsValid())
	{
		TagContainer.AddTag(SmartObjectAffordance->InteractableTag);
	}
	else
	{
		TagContainer.AddTag(EGA_Tags::Interactable_Prop);
	}
}

bool AC_ChoppableTreeActor::OccupyStation(AActor* WorkerActor)
{
	if (!HasAuthority() || !IsValid(WorkerActor) || TreeState != EC_ChoppableTreeState::Standing) return false;
	if (CurrentStationOccupant.IsValid() && CurrentStationOccupant.Get() != WorkerActor) return false;

	CurrentStationOccupant = WorkerActor;
	StartOrStopNPCChopTimer();
	return true;
}

void AC_ChoppableTreeActor::VacateStation(AActor* WorkerActor)
{
	if (!IsValid(WorkerActor) || CurrentStationOccupant.Get() == WorkerActor)
	{
		CurrentStationOccupant.Reset();
		StartOrStopNPCChopTimer();
	}
}

bool AC_ChoppableTreeActor::BeginWorkPostureAtStation(AActor* WorkerActor)
{
	return OccupyStation(WorkerActor);
}

void AC_ChoppableTreeActor::EndWorkPostureAtStation(AActor* WorkerActor)
{
	VacateStation(WorkerActor);
}

FGameplayTag AC_ChoppableTreeActor::GetStationSkillTag() const
{
	return EGA_Tags::Skill_UniversalEmbodied;
}

FTransform AC_ChoppableTreeActor::GetStationWorkTransform() const
{
	const FVector Offset = IsValid(SmartObjectAffordance) ? SmartObjectAffordance->SlotApproachOffset : FVector(125.0f, 0.0f, 0.0f);
	const FVector WorldPos = GetActorTransform().TransformPosition(Offset);
	const FRotator FacingRot = (GetActorLocation() - WorldPos).Rotation();
	return FTransform(FRotator(0.0f, FacingRot.Yaw, 0.0f), WorldPos);
}

FName AC_ChoppableTreeActor::GetStationAnchorId() const
{
	return IsValid(SmartObjectAffordance) ? SmartObjectAffordance->ObjectId : GetFName();
}

FGameplayTag AC_ChoppableTreeActor::GetInteractablePortTag() const
{
	return IsValid(SmartObjectAffordance) ? SmartObjectAffordance->InteractableTag : EGA_Tags::Interactable_Prop;
}

FName AC_ChoppableTreeActor::GetInteractablePortId() const
{
	return GetStationAnchorId();
}

void AC_ChoppableTreeActor::ComputeTreeChopApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const
{
	const FVector TreeLoc = GetActorLocation();
	FVector AwayDir = IsValid(InstigatorActor)
		? (InstigatorActor->GetActorLocation() - TreeLoc).GetSafeNormal2D()
		: GetActorForwardVector().GetSafeNormal2D();
	if (AwayDir.IsNearlyZero()) AwayDir = FVector::ForwardVector;

	// 在胸口高度（BaseZ + 90cm）水平射线直击树干网格，绕开宽树冠包围盒精确锁定真实树皮外表面
	FVector SurfacePoint = TreeLoc + AwayDir * 30.0f;
	if (IsValid(TreeMesh))
	{
		const FVector TraceEnd(TreeLoc.X, TreeLoc.Y, TreeLoc.Z + 90.0f);
		const FVector TraceStart = TraceEnd + AwayDir * 240.0f;
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(TreeTrunkSurfaceTrace), true, InstigatorActor);
		FHitResult Hit;
		if (TreeMesh->LineTraceComponent(Hit, TraceStart, TraceEnd, QueryParams) && Hit.bBlockingHit)
		{
			SurfacePoint = Hit.ImpactPoint;
		}
	}

	// 距树干表皮 88cm 挥斧站位：斧刃真实砍入树皮、前倾挥砍全程零穿入树干
	OutStandLoc = FVector(SurfacePoint.X, SurfacePoint.Y, TreeLoc.Z) + AwayDir * 88.0f;
	OutFaceRot = FRotator(0.0f, (-AwayDir).Rotation().Yaw, 0.0f);
}

FVector AC_ChoppableTreeActor::GetInteractionApproachLocation(const AActor* RequestingActor) const
{
	if (IsValid(RequestingActor))
	{
		FVector StandLoc;
		FRotator FaceRot;
		ComputeTreeChopApproachTransform(RequestingActor, StandLoc, FaceRot);
		return StandLoc;
	}
	return GetStationWorkTransform().GetLocation();
}

bool AC_ChoppableTreeActor::CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const
{
	if (TreeState != EC_ChoppableTreeState::Standing)
	{
		OutBlockedReason = TEXT("Tree_Already_Felled");
		return false;
	}
	if (IsValid(SmartObjectAffordance))
	{
		return SmartObjectAffordance->CanActorUseSmartObject(RequestingActor, ItemOrParamId, OutBlockedReason);
	}
	return true;
}

bool AC_ChoppableTreeActor::ExecutePortInteraction(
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
	if (TreeState != EC_ChoppableTreeState::Standing)
	{
		OutFailureReason = TEXT("Tree_Already_Felled");
		return false;
	}

	if (IsValid(SmartObjectAffordance))
	{
		FString Blocked;
		if (!SmartObjectAffordance->CanActorUseSmartObject(RequestingActor, ItemOrParamId, Blocked))
		{
			OutFailureReason = Blocked;
			return false;
		}
	}

	const bool bHitApplied = ApplyChopHit(RequestingActor, ChopDamagePerHit);
	if (!bHitApplied)
	{
		OutFailureReason = TEXT("Tree_Chop_Rejected");
		return false;
	}
	return true;
}

bool AC_ChoppableTreeActor::ApplyChopHit(AActor* InstigatorActor, float Damage)
{
	if (!HasAuthority() || TreeState != EC_ChoppableTreeState::Standing) return false;

	const bool bHasAxe = DoesChopperHoldAxe(InstigatorActor);
	if (bRequireAxeTool && !bHasAxe)
	{
		if (APlayerController* PC = ResolveTreeChopperPC(InstigatorActor))
		{
			if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
			{
				BridgePC->ReceiveBridgeInfoMessage(NSLOCTEXT("OakhavenTown", "NeedAxeToChop", "需要装备伐木斧才能砍伐树木"));
			}
		}
		return false;
	}

	const float FinalDamage = FMath::Max(0.1f, Damage) * (bHasAxe ? AxeDamageMultiplier : 1.0f);
	CurrentHealth = FMath::Max(0.0f, CurrentHealth - FinalDamage);

	SetNetCullDistanceSquared(FMath::Square(18000.0f));

	const FVector HitFrom = IsValid(InstigatorActor)
		? InstigatorActor->GetActorLocation()
		: (GetActorLocation() - GetActorForwardVector() * 120.0f);

	UpdateInteractablePromptText();

	if (CurrentHealth > KINDA_SMALL_NUMBER)
	{
		TryGrantShakeFruitOnHit(InstigatorActor);
		Multicast_PlayChopHitFeedback(HitFrom);
		ForceNetUpdate();
		return true;
	}

	FVector AwayDir = (GetActorLocation() - HitFrom).GetSafeNormal2D();
	if (AwayDir.IsNearlyZero()) AwayDir = GetActorForwardVector().GetSafeNormal2D();
	ReplicatedFallDirection = AwayDir;
	TreeState = EC_ChoppableTreeState::Falling;
	FallElapsed = 0.0f;

	DisableChoppingCapabilities();
	GrantWoodRewardToChopper(InstigatorActor);
	OnTreeFelled.Broadcast(this, InstigatorActor, WoodYieldOnFell);

	if (UC_ChoppableTreeSubsystem* TreeSub = UC_ChoppableTreeSubsystem::Get(this))
	{
		TreeSub->NotifyTreeFelled(TreeStableHash);
	}

	OnRep_TreeState();
	ForceNetUpdate();

	if (UWorld* World = GetWorld())
	{
		const float TotalFallWait = FMath::Max(0.25f, FallDurationSeconds + PostFallFadeDelaySeconds);
		World->GetTimerManager().SetTimer(
			FinishFallTimerHandle,
			this,
			&AC_ChoppableTreeActor::HandleFinishFallingToStump,
			TotalFallWait,
			false);
	}

	return true;
}

void AC_ChoppableTreeActor::TryGrantShakeFruitOnHit(AActor* InstigatorActor)
{
	if (!HasAuthority() || !HitShakeFruitTag.IsValid() || HitShakeFruitChance <= 0.0f) return;
	if (FMath::FRand() > HitShakeFruitChance) return;

	if (UNI_InventoryBaseComponent* InvComp = ResolveTreeChopperInventory(InstigatorActor))
	{
		const FNI_InventoryOperationResult AddResult = InvComp->TryAddItemByTag(HitShakeFruitTag, 1);
		if (AddResult.bSuccess)
		{
			if (APlayerController* PC = ResolveTreeChopperPC(InstigatorActor))
			{
				if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
				{
					const FText Msg = FText::Format(
						NSLOCTEXT("OakhavenTown", "ShakeFruitDrop", "震落果实：获得 {0} ×1"),
						OakhavenTags::GetItemDisplayName(HitShakeFruitTag));
					BridgePC->ReceiveBridgeInfoMessage(Msg);
				}
			}
		}
	}
}

void AC_ChoppableTreeActor::HandleInteractableUsed(
	UEI_InteractorComponent* Interactor,
	UEI_InteractableComponent* Interactable,
	bool bIsLocal)
{
	if (bIsLocal || !HasAuthority() || !IsValid(Interactor) || TreeState != EC_ChoppableTreeState::Standing) return;
	AActor* InteractorOwner = Interactor->GetOwner();
	const bool bHasAxe = DoesChopperHoldAxe(InteractorOwner);
	if (bRequireAxeTool && !bHasAxe)
	{
		if (APlayerController* PC = ResolveTreeChopperPC(InteractorOwner))
		{
			if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
			{
				BridgePC->ReceiveBridgeInfoMessage(NSLOCTEXT("OakhavenTown", "NeedAxeToChop", "需要装备伐木斧才能砍伐树木"));
			}
		}
		return;
	}

	const TCHAR* MontagePath = bHasAxe
		? TEXT("/Game/0_Cooker/Animations/Montages/Gathering/AM_C_Gather_AxeChop.AM_C_Gather_AxeChop")
		: TEXT("/Game/0_Cooker/Animations/Montages/Gathering/AM_C_Gather_ForageBush.AM_C_Gather_ForageBush");
	const TSoftObjectPtr<UAnimMontage> ChopMontage((FSoftObjectPath(MontagePath)));

	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(InteractorOwner);
		IsValid(MotionComp) && IsValid(ChopInteractable))
	{
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(PendingChopImpactTimerHandle);

		FVector StandLoc;
		FRotator FaceRot;
		ComputeTreeChopApproachTransform(InteractorOwner, StandLoc, FaceRot);

		FCB_InteractionWalkApproachParams WalkParams;
		WalkParams.TargetLocation = StandLoc;
		WalkParams.TargetRotation = FaceRot;
		WalkParams.TargetActor = this;
		WalkParams.WatchMontage = ChopMontage;
		WalkParams.ActionLockDuration = 1.15f;
		WalkParams.ArrivalPosToleranceCm = 8.0f;
		WalkParams.ArrivalYawToleranceDeg = 10.0f;
		WalkParams.MaxApproachSeconds = 2.0f;
		WalkParams.bAllowPlayerCancel = true;
		WalkParams.LockReason = TEXT("ChopTree");

		TWeakObjectPtr<AActor> WeakInstigator(InteractorOwner);
		MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(this, [this, WeakInstigator, ChopMontage](bool bArrived)
		{
			if (!bArrived || !HasAuthority() || TreeState != EC_ChoppableTreeState::Standing) return;
			AActor* Actor = WeakInstigator.Get();
			if (!IsValid(Actor) || !IsValid(ChopInteractable)) return;

			ChopInteractable->TriggerOneShotInteractionMontage(Actor, ChopMontage);

			// 对齐 AM_C_Gather_AxeChop 斧刃砍中树干帧（~0.38s）再触发树干震动与扣血
			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().ClearTimer(PendingChopImpactTimerHandle);
				World->GetTimerManager().SetTimer(PendingChopImpactTimerHandle, FTimerDelegate::CreateWeakLambda(this, [this, WeakInstigator]()
				{
					if (HasAuthority() && TreeState == EC_ChoppableTreeState::Standing)
					{
						ApplyChopHit(WeakInstigator.Get(), ChopDamagePerHit);
					}
				}), 0.38f, false);
			}
			else
			{
				ApplyChopHit(Actor, ChopDamagePerHit);
			}
		}));
		return;
	}

	if (ApplyChopHit(InteractorOwner, ChopDamagePerHit) && IsValid(ChopInteractable))
	{
		ChopInteractable->TriggerOneShotInteractionMontage(InteractorOwner, ChopMontage);
	}
}

void AC_ChoppableTreeActor::HandleAffordanceStateChanged()
{
	if (!HasAuthority()) return;
	StartOrStopNPCChopTimer();
}

void AC_ChoppableTreeActor::StartOrStopNPCChopTimer()
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !IsValid(World)) return;

	AActor* ActiveNPC = CurrentStationOccupant.Get();
	if (!IsValid(ActiveNPC) && IsValid(SmartObjectAffordance))
	{
		ActiveNPC = SmartObjectAffordance->GetCurrentOccupantActor();
	}

	const bool bShouldRun = (TreeState == EC_ChoppableTreeState::Standing) && IsValid(ActiveNPC);
	if (bShouldRun)
	{
		if (!World->GetTimerManager().IsTimerActive(NPCChopTimerHandle))
		{
			World->GetTimerManager().SetTimer(
				NPCChopTimerHandle,
				this,
				&AC_ChoppableTreeActor::HandleNPCChopTimerTick,
				FMath::Max(0.25f, NPCChopIntervalSeconds),
				true);
		}
	}
	else
	{
		World->GetTimerManager().ClearTimer(NPCChopTimerHandle);
	}
}

void AC_ChoppableTreeActor::HandleNPCChopTimerTick()
{
	if (!HasAuthority() || TreeState != EC_ChoppableTreeState::Standing)
	{
		StartOrStopNPCChopTimer();
		return;
	}

	AActor* ActiveNPC = CurrentStationOccupant.Get();
	if (!IsValid(ActiveNPC) && IsValid(SmartObjectAffordance))
	{
		ActiveNPC = SmartObjectAffordance->GetCurrentOccupantActor();
	}

	if (!IsValid(ActiveNPC))
	{
		StartOrStopNPCChopTimer();
		return;
	}

	const float DistSq2D = FVector::DistSquared2D(ActiveNPC->GetActorLocation(), GetActorLocation());
	if (DistSq2D > FMath::Square(280.0f)) return;

	ApplyChopHit(ActiveNPC, ChopDamagePerHit);
}

void AC_ChoppableTreeActor::HandleFinishFallingToStump()
{
	if (!HasAuthority()) return;

	TreeState = EC_ChoppableTreeState::Stump;
	OnRep_TreeState();
	ForceNetUpdate();
}

void AC_ChoppableTreeActor::OnRep_TreeBinding()
{
	ApplySpeciesProfile();
	ApplyReplicatedMeshAndVisuals();
	NotifyLocalHISMVisibility(true);
	UpdateInteractablePromptText();
}

void AC_ChoppableTreeActor::OnRep_CurrentHealth()
{
	UpdateInteractablePromptText();
}

void AC_ChoppableTreeActor::OnRep_TreeState()
{
	ApplyReplicatedMeshAndVisuals();

	if (TreeState == EC_ChoppableTreeState::Falling)
	{
		DisableChoppingCapabilities();
		FallElapsed = 0.0f;
		SetActorTickEnabled(true);
	}
	else if (TreeState == EC_ChoppableTreeState::Stump)
	{
		DisableChoppingCapabilities();
		SetActorTickEnabled(false);
	}
}

void AC_ChoppableTreeActor::Multicast_PlayChopHitFeedback_Implementation(FVector HitFromWorldLocation)
{
	if (TreeState != EC_ChoppableTreeState::Standing) return;

	const FVector LocalPushDir = GetActorTransform().InverseTransformVectorNoScale(GetActorLocation() - HitFromWorldLocation).GetSafeNormal2D();
	const FVector Axis = FVector::CrossProduct(FVector::UpVector, LocalPushDir.IsNearlyZero() ? FVector::ForwardVector : LocalPushDir).GetSafeNormal();
	HitShakeAxis = Axis.IsNearlyZero() ? FVector::RightVector : Axis;
	HitShakeElapsed = 0.0f;
	SetActorTickEnabled(true);
}

void AC_ChoppableTreeActor::ApplyReplicatedMeshAndVisuals()
{
	if (IsValid(TreeMesh) && IsValid(SourceTreeMesh))
	{
		if (TreeMesh->GetStaticMesh() != SourceTreeMesh)
		{
			TreeMesh->SetStaticMesh(SourceTreeMesh);
		}
		const FVector SafeScale = SourceTreeScale.IsNearlyZero() ? FVector::OneVector : SourceTreeScale;
		TreeMesh->SetRelativeScale3D(SafeScale);
	}

	if (IsValid(StumpMesh))
	{
		if (IsValid(CustomStumpMesh) && StumpMesh->GetStaticMesh() != CustomStumpMesh)
		{
			StumpMesh->SetStaticMesh(CustomStumpMesh);
		}
		if (!bStumpIsNativeMesh && IsValid(TreeMesh) && TreeMesh->GetMaterial(0))
		{
			StumpMesh->SetMaterial(0, TreeMesh->GetMaterial(0));
		}
		const float BaseScaleXY = FMath::Clamp(FMath::Max(SourceTreeScale.X, SourceTreeScale.Y) * (bStumpIsNativeMesh ? 0.78f : 0.55f), 0.45f, 1.45f);
		StumpMesh->SetRelativeScale3D(bStumpIsNativeMesh ? FVector(BaseScaleXY, BaseScaleXY, BaseScaleXY * 0.85f) : FVector(BaseScaleXY, BaseScaleXY, 0.45f));
	}

	const bool bShowFullTree = (TreeState != EC_ChoppableTreeState::Stump);
	if (IsValid(TreeMesh))
	{
		TreeMesh->SetHiddenInGame(!bShowFullTree);
		TreeMesh->SetVisibility(bShowFullTree, true);
		TreeMesh->SetCollisionEnabled(TreeState == EC_ChoppableTreeState::Standing
			? ECollisionEnabled::QueryAndPhysics
			: ECollisionEnabled::NoCollision);
	}

	const bool bShowStump = (TreeState != EC_ChoppableTreeState::Standing);
	if (IsValid(StumpMesh))
	{
		StumpMesh->SetHiddenInGame(!bShowStump);
		StumpMesh->SetVisibility(bShowStump, true);
		StumpMesh->SetCollisionEnabled(bShowStump
			? ECollisionEnabled::QueryAndPhysics
			: ECollisionEnabled::NoCollision);
	}
}

void AC_ChoppableTreeActor::UpdateInteractablePromptText()
{
	if (!IsValid(ChopInteractable)) return;

	const FText SpeciesText = GetSpeciesDisplayName();
	const int32 HitsRemaining = FMath::Max(1, FMath::CeilToInt(CurrentHealth / FMath::Max(0.1f, ChopDamagePerHit)));
	const int32 MaxHits = FMath::Max(1, FMath::CeilToInt(MaxHealth / FMath::Max(0.1f, ChopDamagePerHit)));
	const FText Prompt = (HitsRemaining >= MaxHits)
		? FText::Format(NSLOCTEXT("OakhavenTown", "ChopSpeciesFull", "砍伐{0}"), SpeciesText)
		: FText::Format(NSLOCTEXT("OakhavenTown", "ChopSpeciesHp", "砍伐{0} ({1}/{2})"), SpeciesText, FText::AsNumber(HitsRemaining), FText::AsNumber(MaxHits));

	if (HasAuthority())
	{
		ChopInteractable->SetDisplayText(Prompt);
	}
}

void AC_ChoppableTreeActor::DisableChoppingCapabilities()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(NPCChopTimerHandle);
	}

	CurrentStationOccupant.Reset();

	if (IsValid(InteractionSphere))
	{
		InteractionSphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	if (IsValid(ChopInteractable))
	{
		if (HasAuthority())
		{
			ChopInteractable->SetInteractionActiveAuthority(false);
		}
		else
		{
			ChopInteractable->SetInteractionActiveLocalVisual(false);
		}
	}

	if (HasAuthority() && IsValid(SmartObjectAffordance))
	{
		SmartObjectAffordance->ForceReleaseCurrentOccupant();
		SmartObjectAffordance->SetLockedAuthoritative(true);
	}

	if (IsValid(SmartObjectComponent) && SmartObjectComponent->GetRegisteredHandle().IsValid())
	{
		if (USmartObjectSubsystem* SOSubsystem = USmartObjectSubsystem::GetCurrent(GetWorld()))
		{
			SOSubsystem->UnregisterSmartObject(SmartObjectComponent);
		}
	}
}

void AC_ChoppableTreeActor::GrantWoodRewardToChopper(AActor* InstigatorActor)
{
	if (!HasAuthority() || !IsValid(InstigatorActor)) return;

	UNI_InventoryBaseComponent* InvComp = ResolveTreeChopperInventory(InstigatorActor);
	TArray<FString> RewardParts;
	bool bAnyAdded = false;

	const TArray<FC_TreeDropEntry>& Drops = SpeciesDropTable;
	if (!Drops.IsEmpty())
	{
		for (const FC_TreeDropEntry& Entry : Drops)
		{
			if (!Entry.ItemTag.IsValid() || Entry.MaxCount <= 0) continue;
			if (Entry.DropChance < 1.0f && FMath::FRand() > Entry.DropChance) continue;

			const int32 Qty = FMath::RandRange(FMath::Max(1, Entry.MinCount), FMath::Max(Entry.MinCount, Entry.MaxCount));
			if (IsValid(InvComp))
			{
				const FNI_InventoryOperationResult AddRes = InvComp->TryAddItemByTag(Entry.ItemTag, Qty);
				if (AddRes.bSuccess) bAnyAdded = true;
			}
			RewardParts.Add(FString::Printf(TEXT("%s ×%d"), *OakhavenTags::GetItemDisplayName(Entry.ItemTag).ToString(), Qty));
		}
	}
	else if (WoodRewardItemTag.IsValid() && WoodYieldOnFell > 0)
	{
		if (IsValid(InvComp))
		{
			const FNI_InventoryOperationResult AddRes = InvComp->TryAddItemByTag(WoodRewardItemTag, WoodYieldOnFell);
			bAnyAdded = AddRes.bSuccess;
		}
		RewardParts.Add(FString::Printf(TEXT("%s ×%d"), *OakhavenTags::GetItemDisplayName(WoodRewardItemTag).ToString(), WoodYieldOnFell));
	}

	const FString CombinedRewards = FString::Join(RewardParts, TEXT("、"));
	if (APlayerController* PC = ResolveTreeChopperPC(InstigatorActor))
	{
		if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
		{
			const FText Msg = bAnyAdded
				? FText::Format(NSLOCTEXT("OakhavenTown", "SpeciesWoodCollected", "伐倒{0}：获得 {1}"), GetSpeciesDisplayName(), FText::FromString(CombinedRewards))
				: FText::Format(NSLOCTEXT("OakhavenTown", "SpeciesWoodFelled", "成功砍倒{0}（产出 {1}）"), GetSpeciesDisplayName(), FText::FromString(CombinedRewards));
			BridgePC->ReceiveBridgeInfoMessage(Msg);
		}
	}
	else if (UEGA_AgentComponent* AgentComp = InstigatorActor->FindComponentByClass<UEGA_AgentComponent>())
	{
		UE_LOG(LogOakhavenTown, Log, TEXT("[ChoppableTree] EGA NPC '%s' felled %s (%08X): %s."),
			*AgentComp->ResolveEffectiveNPCId().ToString(), *GetSpeciesDisplayName().ToString(), TreeStableHash, *CombinedRewards);
	}
}

void AC_ChoppableTreeActor::NotifyLocalHISMVisibility(bool bHideHISM)
{
	if (TreeStableHash == 0 || bLocalHISMHidden == bHideHISM) return;
	if (UC_ChoppableTreeSubsystem* TreeSub = UC_ChoppableTreeSubsystem::Get(this))
	{
		if (TreeSub->SetLocalHISMInstanceHidden(TreeStableHash, bHideHISM))
		{
			bLocalHISMHidden = bHideHISM;
		}
	}
}

bool AC_ChoppableTreeActor::DoesChopperHoldAxe(const AActor* InstigatorActor) const
{
	if (!RequiredToolTag.IsValid() || !IsValid(InstigatorActor)) return false;

	const AActor* PawnActor = InstigatorActor;
	if (const AController* Ctrl = Cast<AController>(InstigatorActor))
	{
		PawnActor = Ctrl->GetPawn();
	}

	const UNI_HeldItemVisualComponent* HeldVisual = IsValid(PawnActor)
		? PawnActor->FindComponentByClass<UNI_HeldItemVisualComponent>()
		: nullptr;
	if (IsValid(HeldVisual) && HeldVisual->GetHeldItemTag().MatchesTag(RequiredToolTag)) return true;

	APlayerController* PC = ResolveTreeChopperPC(const_cast<AActor*>(InstigatorActor));
	if (const AC_PlayerController* CookerPC = Cast<AC_PlayerController>(PC))
	{
		if (const UNI_InventoryItem* SelectedItem = CookerPC->GetSelectedHotbarItem())
		{
			if (SelectedItem->GetItemTypeTag().MatchesTag(RequiredToolTag)) return true;
		}
		return false;
	}

	// 玩家严格依据快捷栏手持组件判定；仅对非玩家 NPC 保留背包兜底
	if (IsValid(PC) || IsValid(HeldVisual)) return false;

	const UNI_InventoryBaseComponent* InvComp = ResolveTreeChopperInventory(InstigatorActor);
	if (!IsValid(InvComp)) return false;
	return InvComp->HasItemByTag(RequiredToolTag, 1, ENI_InventoryTagMatch::IncludeChildren);
}
