// Copyright @Cooker Dev

#include "Actors/C_TownSurvivalActors.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/BoxComponent.h"
#include "Components/EI_InteractableComponent.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/NI_HeldItemVisualComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/NI_InventoryItem.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/World.h"
#include "Framework/C_PlayerController.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Interaction/CB_InteractionMotionComponent.h"
#include "Net/UnrealNetwork.h"
#include "NormalInventory/CB_NIContainerInteractableComponent.h"
#include "Ports/CB_PlayerBridgeInterface.h"
#include "Solvers/NI_InventoryStatics.h"
#include "TimerManager.h"
#include "Types/C_OakhavenTags.h"
#include "UObject/ConstructorHelpers.h"

#define LOCTEXT_NAMESPACE "OakhavenSurvivalActors"

namespace OakhavenSurvivalInternal
{
	APlayerController* ResolvePlayerController(const AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (const APlayerController* PC = Cast<APlayerController>(Actor)) return const_cast<APlayerController*>(PC);
		if (const APawn* Pawn = Cast<APawn>(Actor)) return Cast<APlayerController>(Pawn->GetController());
		if (const APlayerState* PS = Cast<APlayerState>(Actor)) return PS->GetPlayerController();
		return nullptr;
	}

	UNI_InventoryBaseComponent* ResolveInventoryComponent(AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (UNI_InventoryBaseComponent* Resolved = UNI_InventoryStatics::ResolveAutoResolveTargetFor(Actor)) return Resolved;
		if (APlayerController* PC = ResolvePlayerController(Actor))
		{
			if (AC_PlayerController* CookerPC = Cast<AC_PlayerController>(PC)) return CookerPC->GetPrimaryInventoryComponent();
			return PC->FindComponentByClass<UNI_InventoryBaseComponent>();
		}
		return Actor->FindComponentByClass<UNI_InventoryBaseComponent>();
	}

	void SendInfoToast(const AActor* TargetActor, const FText& Message)
	{
		APlayerController* PC = ResolvePlayerController(TargetActor);
		if (!IsValid(PC)) return;
		if (ICB_PlayerBridgeInterface* BridgePC = Cast<ICB_PlayerBridgeInterface>(PC))
		{
			BridgePC->ReceiveBridgeInfoMessage(Message);
		}
	}

	UStaticMesh* LoadMeshSoft(const TCHAR* AssetPath)
	{
		return LoadObject<UStaticMesh>(nullptr, AssetPath);
	}

	void SetInstigatorHeldVisualSuppressed(AActor* InstigatorActor, FName Reason, bool bSuppressed)
	{
		if (!IsValid(InstigatorActor)) return;
		AActor* PawnActor = InstigatorActor;
		if (AController* Ctrl = Cast<AController>(InstigatorActor)) PawnActor = Ctrl->GetPawn();
		else if (APlayerState* PS = Cast<APlayerState>(InstigatorActor)) PawnActor = PS->GetPawn();
		if (!IsValid(PawnActor)) return;
		if (UNI_HeldItemVisualComponent* HeldVisual = PawnActor->FindComponentByClass<UNI_HeldItemVisualComponent>())
		{
			HeldVisual->SetHeldItemVisualSuppressedAuthoritative(Reason, bSuppressed);
		}
	}

	float ResolveMontageCommitDelay(
		const TSoftObjectPtr<UAnimMontage>& MontageSoft,
		float MinSeconds = 0.75f,
		float MaxSeconds = 2.2f,
		float FallbackSeconds = 1.1f)
	{
		if (MontageSoft.ToSoftObjectPath().IsValid())
		{
			if (const UAnimMontage* LoadedMontage = MontageSoft.LoadSynchronous())
			{
				const float PlayLen = LoadedMontage->GetPlayLength();
				if (PlayLen > KINDA_SMALL_NUMBER) return FMath::Clamp(PlayLen, MinSeconds, MaxSeconds);
			}
		}
		return FMath::Clamp(FallbackSeconds, MinSeconds, MaxSeconds);
	}
}

// =================================================================================================
// 1. AC_MineableOreNodeActor
// =================================================================================================

AC_MineableOreNodeActor::AC_MineableOreNodeActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;
	SetReplicateMovement(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	OreMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("OreMesh"));
	OreMesh->SetupAttachment(SceneRoot);
	OreMesh->SetCollisionProfileName(UCollisionProfile::BlockAllDynamic_ProfileName);
	OreMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	OreMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultRockMesh(
		TEXT("/Game/StylizedIsland/Mesh/Props/Rocks/SM_Rock_01.SM_Rock_01"));
	if (DefaultRockMesh.Succeeded())
	{
		OreMesh->SetStaticMesh(DefaultRockMesh.Object);
	}

	InteractionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractionSphere"));
	InteractionSphere->SetupAttachment(SceneRoot);
	InteractionSphere->InitSphereRadius(115.0f);
	InteractionSphere->SetRelativeLocation(FVector(0.0f, 0.0f, 55.0f));
	InteractionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionSphere->SetCollisionObjectType(ECC_WorldDynamic);
	InteractionSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionSphere->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	InteractionSphere->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	InteractionSphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	InteractionSphere->SetGenerateOverlapEvents(true);

	MineInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("MineInteractable"));
	MineInteractable->SetupAttachment(SceneRoot);
	MineInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, 95.0f));
	MineInteractable->InteractableData.DisplayText = LOCTEXT("MineOreDefaultPrompt", "开采矿石");
	MineInteractable->InteractableData.TooltipText = LOCTEXT("MineOreDefaultTip", "需要快捷栏手持采矿镐才可开采");
	MineInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	MineInteractable->ActionTag = OakhavenTags::Action_MineOre;

	PickaxeToolTag = OakhavenTags::Item_Pickaxe;
	CurrentHealth = MaxHealth;
	MineMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
		TEXT("/Game/0_Cooker/Animations/Montages/Gathering/AM_C_Gather_PickaxeMine.AM_C_Gather_PickaxeMine")));
}

void AC_MineableOreNodeActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AC_MineableOreNodeActor, OreType);
	DOREPLIFETIME(AC_MineableOreNodeActor, CurrentHealth);
	DOREPLIFETIME(AC_MineableOreNodeActor, bIsDepleted);
}

void AC_MineableOreNodeActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshOreVisualAndPrompt();
}

void AC_MineableOreNodeActor::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(OreMesh))
	{
		BaseMeshScale = OreMesh->GetRelativeScale3D();
	}

	if (HasAuthority() && !bIsDepleted)
	{
		CurrentHealth = MaxHealth;
	}

	if (IsValid(MineInteractable))
	{
		MineInteractable->OnInteract.AddUniqueDynamic(this, &AC_MineableOreNodeActor::HandleMineInteracted);
	}

	RefreshOreVisualAndPrompt();
}

void AC_MineableOreNodeActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RespawnTimerHandle);
		World->GetTimerManager().ClearTimer(PendingOreImpactTimerHandle);
	}

	if (IsValid(MineInteractable))
	{
		MineInteractable->OnInteract.RemoveDynamic(this, &AC_MineableOreNodeActor::HandleMineInteracted);
	}

	Super::EndPlay(EndPlayReason);
}

void AC_MineableOreNodeActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (HitShakeTimeRemaining <= 0.0f || !IsValid(OreMesh))
	{
		SetActorTickEnabled(false);
		return;
	}

	HitShakeTimeRemaining = FMath::Max(0.0f, HitShakeTimeRemaining - DeltaSeconds);
	const float Alpha = HitShakeDuration > KINDA_SMALL_NUMBER ? (HitShakeTimeRemaining / HitShakeDuration) : 0.0f;
	const float AngleDeg = FMath::Sin((1.0f - Alpha) * PI * 5.0f) * 6.5f * Alpha;
	OreMesh->SetRelativeRotation(FQuat(HitShakeAxis, FMath::DegreesToRadians(AngleDeg)));

	if (HitShakeTimeRemaining <= 0.0f)
	{
		OreMesh->SetRelativeRotation(FRotator::ZeroRotator);
		SetActorTickEnabled(false);
	}
}

float AC_MineableOreNodeActor::TakeDamage(
	float DamageAmount,
	FDamageEvent const& DamageEvent,
	AController* EventInstigator,
	AActor* DamageCauser)
{
	(void)DamageEvent;
	if (!HasAuthority() || bIsDepleted || DamageAmount <= 0.0f) return 0.0f;

	AActor* InstigatorActor = IsValid(EventInstigator) && IsValid(EventInstigator->GetPawn())
		? Cast<AActor>(EventInstigator->GetPawn())
		: DamageCauser;
	const float NormalizedDamage = FMath::Clamp(DamageAmount, 0.25f, MaxHealth);
	return ApplyMineHit(InstigatorActor, NormalizedDamage) ? NormalizedDamage : 0.0f;
}

void AC_MineableOreNodeActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AddTag(OakhavenTags::Interactable_OreNode);
}

bool AC_MineableOreNodeActor::ApplyMineHit(AActor* InstigatorActor, float Damage)
{
	if (!HasAuthority() || bIsDepleted || Damage <= 0.0f) return false;

	const bool bHasPickaxe = DoesMinerHoldPickaxe(InstigatorActor);
	if (bRequirePickaxeTool && !bHasPickaxe)
	{
		OakhavenSurvivalInternal::SendInfoToast(
			InstigatorActor,
			LOCTEXT("OreNeedPickaxeToast", "需要快捷栏手持采矿镐才能开采矿石"));
		return false;
	}

	const float Multiplier = bHasPickaxe ? PickaxeDamageMultiplier : 1.0f;
	const float EffectiveDamage = FMath::Max(0.1f, Damage * Multiplier);
	CurrentHealth = FMath::Max(0.0f, CurrentHealth - EffectiveDamage);

	const FVector HitOrigin = IsValid(InstigatorActor)
		? InstigatorActor->GetActorLocation()
		: GetActorLocation() - GetActorForwardVector() * 100.0f;
	Multicast_PlayMineHitShake(HitOrigin);

	if (CurrentHealth <= KINDA_SMALL_NUMBER)
	{
		bIsDepleted = true;
		GrantOreRewardToMiner(InstigatorActor);

		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(
				RespawnTimerHandle,
				this,
				&AC_MineableOreNodeActor::HandleRespawnOreNode,
				FMath::Max(1.0f, RespawnDelaySeconds),
				false);
		}
	}

	RefreshOreVisualAndPrompt();
	ForceNetUpdate();
	return true;
}

FGameplayTag AC_MineableOreNodeActor::ResolveOreRewardTag() const
{
	if (RewardOreItemTag.IsValid()) return RewardOreItemTag;

	switch (OreType)
	{
	case EC_OreNodeType::Copper:  return OakhavenTags::Item_Ore_Copper;
	case EC_OreNodeType::Gold:    return OakhavenTags::Item_Ore_Gold;
	case EC_OreNodeType::Crystal: return OakhavenTags::Item_Ore_Crystal;
	case EC_OreNodeType::Iron:
	default:                      return OakhavenTags::Item_Ore_Iron;
	}
}

void AC_MineableOreNodeActor::OnRep_OreNodeState()
{
	RefreshOreVisualAndPrompt();
}

void AC_MineableOreNodeActor::Multicast_PlayMineHitShake_Implementation(FVector HitFromWorldLocation)
{
	if (GetNetMode() == NM_DedicatedServer || bIsDepleted) return;

	const FVector LocalHitDir = GetActorTransform().InverseTransformVectorNoScale((GetActorLocation() - HitFromWorldLocation).GetSafeNormal2D());
	HitShakeAxis = FVector::CrossProduct(FVector::UpVector, LocalHitDir).GetSafeNormal();
	if (HitShakeAxis.IsNearlyZero()) HitShakeAxis = FVector::RightVector;

	HitShakeTimeRemaining = HitShakeDuration;
	SetActorTickEnabled(true);
}

void AC_MineableOreNodeActor::ComputeOreApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const
{
	const FVector OreLoc = GetActorLocation();
	FVector CenterWorld = OreLoc;
	float BoundsRadiusXY = 50.0f;
	if (IsValid(OreMesh))
	{
		const FBoxSphereBounds WorldBounds = OreMesh->Bounds;
		CenterWorld = WorldBounds.Origin;
		BoundsRadiusXY = FMath::Clamp(FMath::Max(WorldBounds.BoxExtent.X, WorldBounds.BoxExtent.Y), 28.0f, 320.0f);
	}

	FVector AwayDir = IsValid(InstigatorActor)
		? (InstigatorActor->GetActorLocation() - CenterWorld).GetSafeNormal2D()
		: GetActorForwardVector().GetSafeNormal2D();
	if (AwayDir.IsNearlyZero()) AwayDir = FVector::ForwardVector;

	FVector SurfacePoint = FVector(CenterWorld.X, CenterWorld.Y, OreLoc.Z) + AwayDir * FMath::Clamp(BoundsRadiusXY * 0.72f, 28.0f, 240.0f);
	if (IsValid(OreMesh))
	{
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(OreNodeSurfaceTrace), true, InstigatorActor);
		const float Heights[2] = { OreLoc.Z + 55.0f, OreLoc.Z + 90.0f };
		float BestProj = -FLT_MAX;
		for (float TraceZ : Heights)
		{
			const FVector TraceEnd(CenterWorld.X, CenterWorld.Y, TraceZ);
			const FVector TraceStart = TraceEnd + AwayDir * (BoundsRadiusXY + 140.0f);
			FHitResult Hit;
			if (OreMesh->LineTraceComponent(Hit, TraceStart, TraceEnd, QueryParams) && Hit.bBlockingHit)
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

	// 距矿石真实外表面 104cm 挥镐站位：镐尖精准砸中岩面且前倾下挥全程头胸 0 穿岩、结束后 100% 自由解锁
	OutStandLoc = FVector(SurfacePoint.X, SurfacePoint.Y, OreLoc.Z) + AwayDir * 104.0f;
	OutFaceRot = FRotator(0.0f, (-AwayDir).Rotation().Yaw, 0.0f);
}

void AC_MineableOreNodeActor::HandleMineInteracted(
	UEI_InteractorComponent* Interactor,
	UEI_InteractableComponent* Interactable,
	bool bIsLocal)
{
	(void)Interactable;
	if (bIsLocal || !HasAuthority() || !IsValid(Interactor) || bIsDepleted) return;

	AActor* InteractorOwner = Interactor->GetOwner();
	if (bRequirePickaxeTool && !DoesMinerHoldPickaxe(InteractorOwner))
	{
		OakhavenSurvivalInternal::SendInfoToast(
			InteractorOwner,
			LOCTEXT("OreNeedPickaxeToast", "需要快捷栏手持采矿镐才能开采矿石"));
		return;
	}

	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(InteractorOwner);
		IsValid(MotionComp) && IsValid(MineInteractable))
	{
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(PendingOreImpactTimerHandle);

		FVector StandLoc;
		FRotator FaceRot;
		ComputeOreApproachTransform(InteractorOwner, StandLoc, FaceRot);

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
		WalkParams.LockReason = TEXT("MineOre");

		TWeakObjectPtr<AActor> WeakInstigator(InteractorOwner);
		MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(this, [this, WeakInstigator](bool bArrived)
		{
			if (!bArrived || !HasAuthority() || bIsDepleted) return;
			AActor* Actor = WeakInstigator.Get();
			if (!IsValid(Actor) || !IsValid(MineInteractable)) return;

			MineInteractable->TriggerOneShotInteractionMontage(Actor, MineMontage);

			// 对齐 AM_C_Gather_PickaxeMine 镐尖命中帧（~0.38s）再触发矿石震动与结算
			if (UWorld* World = GetWorld())
			{
				World->GetTimerManager().ClearTimer(PendingOreImpactTimerHandle);
				World->GetTimerManager().SetTimer(PendingOreImpactTimerHandle, FTimerDelegate::CreateWeakLambda(this, [this, WeakInstigator]()
				{
					if (HasAuthority() && !bIsDepleted) ApplyMineHit(WeakInstigator.Get(), BaseMineDamage);
				}), 0.38f, false);
			}
			else
			{
				ApplyMineHit(Actor, BaseMineDamage);
			}
		}));
		return;
	}

	if (ApplyMineHit(InteractorOwner, BaseMineDamage) && IsValid(MineInteractable))
	{
		MineInteractable->TriggerOneShotInteractionMontage(InteractorOwner, MineMontage);
	}
}

void AC_MineableOreNodeActor::HandleRespawnOreNode()
{
	if (!HasAuthority()) return;

	bIsDepleted = false;
	CurrentHealth = MaxHealth;
	RefreshOreVisualAndPrompt();
	ForceNetUpdate();
}

void AC_MineableOreNodeActor::RefreshOreVisualAndPrompt()
{
	if (IsValid(OreMesh))
	{
		if (IsValid(CustomOreMesh))
		{
			OreMesh->SetStaticMesh(CustomOreMesh);
		}
		else if (OreType == EC_OreNodeType::Crystal)
		{
			if (UStaticMesh* CrystalMesh = OakhavenSurvivalInternal::LoadMeshSoft(
				TEXT("/Game/StylizedIsland/Mesh/Props/SM_Crystals/SM_Stylized_Crystals_Mesh/SM_Stylized_Crystal_01_CrystalA.SM_Stylized_Crystal_01_CrystalA")))
			{
				OreMesh->SetStaticMesh(CrystalMesh);
			}
		}

		OreMesh->SetVisibility(!bIsDepleted, true);
		OreMesh->SetCollisionEnabled(bIsDepleted ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
		OreMesh->SetRelativeScale3D(bIsDepleted ? BaseMeshScale * 0.25f : BaseMeshScale);
	}

	if (IsValid(InteractionSphere))
	{
		InteractionSphere->SetCollisionEnabled(bIsDepleted ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryOnly);
	}

	if (IsValid(MineInteractable))
	{
		const FText Display = FText::Format(
			LOCTEXT("MineOrePromptFormat", "开采{0} ({1}/{2})"),
			GetOreDisplayName(),
			FText::AsNumber(FMath::CeilToInt(CurrentHealth)),
			FText::AsNumber(FMath::CeilToInt(MaxHealth)));
		const FText Tooltip = bRequirePickaxeTool
			? LOCTEXT("MineOreRequirePickaxeTip", "需要快捷栏手持采矿镐才可开采")
			: LOCTEXT("MineOreOptionalPickaxeTip", "按 F 或挥动矿镐采集矿石");

		if (HasAuthority())
		{
			MineInteractable->SetDisplayText(Display);
			MineInteractable->SetTooltipText(Tooltip);
			MineInteractable->SetInteractionActiveAuthority(!bIsDepleted);
		}
		else
		{
			MineInteractable->InteractableData.DisplayText = Display;
			MineInteractable->InteractableData.TooltipText = Tooltip;
			MineInteractable->RefreshInteractableData();
			MineInteractable->SetInteractionActiveLocalVisual(!bIsDepleted);
		}
	}
}

void AC_MineableOreNodeActor::GrantOreRewardToMiner(AActor* InstigatorActor)
{
	if (!HasAuthority() || !IsValid(InstigatorActor) || OreYieldOnDeplete <= 0) return;

	const FGameplayTag OreTag = ResolveOreRewardTag();
	bool bAdded = false;
	if (OreTag.IsValid())
	{
		if (UNI_InventoryBaseComponent* InvComp = OakhavenSurvivalInternal::ResolveInventoryComponent(InstigatorActor))
		{
			const FNI_InventoryOperationResult Result = InvComp->TryAddItemByTag(OreTag, OreYieldOnDeplete);
			bAdded = Result.bSuccess;
		}
	}

	const FText Toast = bAdded
		? FText::Format(LOCTEXT("OreMinedSuccess", "采矿成功：获得{0} ×{1}"), GetOreDisplayName(), FText::AsNumber(OreYieldOnDeplete))
		: FText::Format(LOCTEXT("OreMinedFallback", "已开采{0}（产出 ×{1}）"), GetOreDisplayName(), FText::AsNumber(OreYieldOnDeplete));
	OakhavenSurvivalInternal::SendInfoToast(InstigatorActor, Toast);
}

bool AC_MineableOreNodeActor::DoesMinerHoldPickaxe(const AActor* InstigatorActor) const
{
	if (!IsValid(InstigatorActor) || !PickaxeToolTag.IsValid()) return false;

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
	if (IsValid(HeldVisual) && HeldVisual->GetHeldItemTag().MatchesTag(PickaxeToolTag)) return true;

	APlayerController* PC = OakhavenSurvivalInternal::ResolvePlayerController(InstigatorActor);
	if (const AC_PlayerController* CookerPC = Cast<AC_PlayerController>(PC))
	{
		if (const UNI_InventoryItem* SelectedItem = CookerPC->GetSelectedHotbarItem())
		{
			if (SelectedItem->GetItemTypeTag().MatchesTag(PickaxeToolTag)) return true;
		}
		return false;
	}

	// 玩家严格依据快捷栏手持判定；仅对非玩家 NPC 保留背包兜底
	if (IsValid(PC) || IsValid(HeldVisual)) return false;

	const UNI_InventoryBaseComponent* Inv = OakhavenSurvivalInternal::ResolveInventoryComponent(const_cast<AActor*>(InstigatorActor));
	if (!IsValid(Inv)) return false;
	return Inv->HasItemByTag(PickaxeToolTag, 1, ENI_InventoryTagMatch::IncludeChildren);
}

FText AC_MineableOreNodeActor::GetOreDisplayName() const
{
	switch (OreType)
	{
	case EC_OreNodeType::Copper:  return LOCTEXT("OreNameCopper", "铜矿石");
	case EC_OreNodeType::Gold:    return LOCTEXT("OreNameGold", "金矿石");
	case EC_OreNodeType::Crystal: return LOCTEXT("OreNameCrystal", "水晶矿石");
	case EC_OreNodeType::Iron:
	default:                      return LOCTEXT("OreNameIron", "铁矿石");
	}
}

// =================================================================================================
// 2. AC_ForageBushActor
// =================================================================================================

AC_ForageBushActor::AC_ForageBushActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicateMovement(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	BushMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BushMesh"));
	BushMesh->SetupAttachment(SceneRoot);
	BushMesh->SetRelativeScale3D(BaseBushScale);
	BushMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultBushMesh(
		TEXT("/Game/StylizedIsland/Mesh/Foliage/SM_Pink_Flower.SM_Pink_Flower"));
	if (DefaultBushMesh.Succeeded())
	{
		BushMesh->SetStaticMesh(DefaultBushMesh.Object);
	}

	InteractionSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InteractionSphere"));
	InteractionSphere->SetupAttachment(SceneRoot);
	InteractionSphere->InitSphereRadius(90.0f);
	InteractionSphere->SetRelativeLocation(FVector(0.0f, 0.0f, 45.0f));
	InteractionSphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	InteractionSphere->SetCollisionObjectType(ECC_WorldDynamic);
	InteractionSphere->SetCollisionResponseToAllChannels(ECR_Ignore);
	InteractionSphere->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	InteractionSphere->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	InteractionSphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	InteractionSphere->SetGenerateOverlapEvents(true);

	ForageInteractable = CreateDefaultSubobject<UEI_InteractableComponent>(TEXT("ForageInteractable"));
	ForageInteractable->SetupAttachment(SceneRoot);
	ForageInteractable->SetRelativeLocation(FVector(0.0f, 0.0f, 75.0f));
	ForageInteractable->InteractableData.DisplayText = LOCTEXT("ForageDefaultPrompt", "采集野生植物");
	ForageInteractable->InteractableData.TooltipText = LOCTEXT("ForageDefaultTip", "采集野生浆果或草药素材");
	ForageInteractable->InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	ForageInteractable->ActionTag = OakhavenTags::Action_ForageBush;

	ForageMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
		TEXT("/Game/0_Cooker/Animations/Montages/Gathering/AM_C_Gather_ForageBush.AM_C_Gather_ForageBush")));
}

void AC_ForageBushActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AC_ForageBushActor, BushType);
	DOREPLIFETIME(AC_ForageBushActor, bIsHarvested);
	DOREPLIFETIME(AC_ForageBushActor, bIsForagingInProgress);
}

void AC_ForageBushActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	RefreshBushVisualAndPrompt();
}

void AC_ForageBushActor::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(BushMesh))
	{
		BaseBushScale = BushMesh->GetRelativeScale3D();
	}

	if (IsValid(ForageInteractable))
	{
		ForageInteractable->OnInteract.AddUniqueDynamic(this, &AC_ForageBushActor::HandleForageInteracted);
	}

	RefreshBushVisualAndPrompt();
}

void AC_ForageBushActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RespawnTimerHandle);
		World->GetTimerManager().ClearTimer(PendingForageTimerHandle);
	}
	if (HasAuthority()) OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(PendingForageInstigator.Get(), TEXT("Forage"), false);
	PendingForageInstigator.Reset();
	bIsForagingInProgress = false;

	if (IsValid(ForageInteractable))
	{
		ForageInteractable->OnInteract.RemoveDynamic(this, &AC_ForageBushActor::HandleForageInteracted);
	}

	Super::EndPlay(EndPlayReason);
}

void AC_ForageBushActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AddTag(OakhavenTags::Interactable_ForageBush);
}

FGameplayTag AC_ForageBushActor::ResolveForageRewardTag() const
{
	if (RewardItemTag.IsValid()) return RewardItemTag;
	return BushType == EC_ForageBushType::Herb ? OakhavenTags::Item_Herb : OakhavenTags::Item_Berry;
}

void AC_ForageBushActor::OnRep_ForageState()
{
	RefreshBushVisualAndPrompt();
}

bool AC_ForageBushActor::TryForageAuthoritative(AActor* InstigatorActor)
{
	if (!HasAuthority() || bIsHarvested) return false;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingForageTimerHandle);
	}
	OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(PendingForageInstigator.Get(), TEXT("Forage"), false);
	OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(InstigatorActor, TEXT("Forage"), false);
	PendingForageInstigator.Reset();
	bIsForagingInProgress = false;

	const FGameplayTag ItemTag = ResolveForageRewardTag();
	bool bAdded = false;
	if (ItemTag.IsValid() && ForageYield > 0)
	{
		if (UNI_InventoryBaseComponent* InvComp = OakhavenSurvivalInternal::ResolveInventoryComponent(InstigatorActor))
		{
			const FNI_InventoryOperationResult Result = InvComp->TryAddItemByTag(ItemTag, ForageYield);
			bAdded = Result.bSuccess;
		}
	}

	const FText Toast = bAdded
		? FText::Format(LOCTEXT("ForageSuccessToast", "采集成功：获得{0} ×{1}"), GetForageDisplayName(), FText::AsNumber(ForageYield))
		: FText::Format(LOCTEXT("ForageFallbackToast", "已采集{0}（产出 ×{1}）"), GetForageDisplayName(), FText::AsNumber(ForageYield));
	OakhavenSurvivalInternal::SendInfoToast(InstigatorActor, Toast);

	bIsHarvested = true;
	RefreshBushVisualAndPrompt();
	ForceNetUpdate();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			RespawnTimerHandle,
			this,
			&AC_ForageBushActor::HandleRespawnBush,
			FMath::Max(1.0f, RespawnCooldownSeconds),
			false);
	}
	return true;
}

void AC_ForageBushActor::ComputeBushApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const
{
	const FVector BushLoc = GetActorLocation();
	FVector AwayDir = IsValid(InstigatorActor)
		? (InstigatorActor->GetActorLocation() - BushLoc).GetSafeNormal2D()
		: GetActorForwardVector().GetSafeNormal2D();
	if (AwayDir.IsNearlyZero()) AwayDir = FVector::ForwardVector;

	float BushRadiusXY = 26.0f;
	if (IsValid(BushMesh))
	{
		const FBoxSphereBounds WorldBounds = BushMesh->Bounds;
		BushRadiusXY = FMath::Clamp(FMath::Max(WorldBounds.BoxExtent.X, WorldBounds.BoxExtent.Y) * 0.75f, 20.0f, 44.0f);
	}

	const float StandDist = FMath::Clamp(BushRadiusXY + 28.0f, 52.0f, 66.0f);
	OutStandLoc = BushLoc + AwayDir * StandDist;
	OutFaceRot = FRotator(0.0f, (-AwayDir).Rotation().Yaw, 0.0f);
}

bool AC_ForageBushActor::BeginForageWithAnimationAuthoritative(
	AActor* InstigatorActor,
	UEI_InteractableComponent* Interactable)
{
	UWorld* World = GetWorld();
	if (!HasAuthority() || !IsValid(World) || bIsHarvested || bIsForagingInProgress) return false;

	bIsForagingInProgress = true;
	PendingForageInstigator = InstigatorActor;

	LastScheduledForageDuration = OakhavenSurvivalInternal::ResolveMontageCommitDelay(ForageMontage, 0.75f, 2.2f, 1.1f);
	UEI_InteractableComponent* TargetInteractable = IsValid(Interactable) ? Interactable : ForageInteractable.Get();

	RefreshBushVisualAndPrompt();
	ForceNetUpdate();

	auto StartBushForageAnimAndTimer = [this, WeakTargetInteractable = TWeakObjectPtr<UEI_InteractableComponent>(TargetInteractable)](AActor* Actor)
	{
		UWorld* CurWorld = GetWorld();
		if (!HasAuthority() || !IsValid(CurWorld) || bIsHarvested || !IsValid(Actor))
		{
			bIsForagingInProgress = false;
			PendingForageInstigator.Reset();
			RefreshBushVisualAndPrompt();
			ForceNetUpdate();
			return;
		}
		OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(Actor, TEXT("Forage"), true);
		if (UEI_InteractableComponent* EI = WeakTargetInteractable.Get(); IsValid(EI))
		{
			EI->TriggerOneShotInteractionMontage(Actor, ForageMontage);
		}
		CurWorld->GetTimerManager().SetTimer(
			PendingForageTimerHandle,
			this,
			&AC_ForageBushActor::HandlePendingForageComplete,
			LastScheduledForageDuration,
			false);
	};

	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(InstigatorActor))
	{
		FVector StandLoc;
		FRotator FaceRot;
		ComputeBushApproachTransform(InstigatorActor, StandLoc, FaceRot);

		FCB_InteractionWalkApproachParams WalkParams;
		WalkParams.TargetLocation = StandLoc;
		WalkParams.TargetRotation = FaceRot;
		WalkParams.TargetActor = this;
		WalkParams.WatchMontage = ForageMontage;
		WalkParams.ActionLockDuration = LastScheduledForageDuration;
		WalkParams.ArrivalPosToleranceCm = 8.0f;
		WalkParams.ArrivalYawToleranceDeg = 10.0f;
		WalkParams.MaxApproachSeconds = 2.0f;
		WalkParams.bAllowPlayerCancel = true;
		WalkParams.LockReason = TEXT("ForageBush");

		TWeakObjectPtr<AActor> WeakInstigator(InstigatorActor);
		MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(this, [this, WeakInstigator, StartBushForageAnimAndTimer](bool bArrived)
		{
			if (!bArrived || !HasAuthority())
			{
				if (HasAuthority() && bIsForagingInProgress)
				{
					bIsForagingInProgress = false;
					PendingForageInstigator.Reset();
					RefreshBushVisualAndPrompt();
					ForceNetUpdate();
				}
				return;
			}
			StartBushForageAnimAndTimer(WeakInstigator.Get());
		}));
		return true;
	}

	StartBushForageAnimAndTimer(InstigatorActor);
	return true;
}

void AC_ForageBushActor::HandlePendingForageComplete()
{
	if (!HasAuthority()) return;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingForageTimerHandle);
	}

	AActor* InstigatorActor = PendingForageInstigator.Get();
	PendingForageInstigator.Reset();
	bIsForagingInProgress = false;
	OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(InstigatorActor, TEXT("Forage"), false);

	if (bIsHarvested || !IsValid(InstigatorActor))
	{
		RefreshBushVisualAndPrompt();
		ForceNetUpdate();
		return;
	}

	TryForageAuthoritative(InstigatorActor);
}

void AC_ForageBushActor::HandleForageInteracted(
	UEI_InteractorComponent* Interactor,
	UEI_InteractableComponent* Interactable,
	bool bIsLocal)
{
	if (bIsLocal || !HasAuthority() || !IsValid(Interactor)) return;
	BeginForageWithAnimationAuthoritative(Interactor->GetOwner(), Interactable);
}

void AC_ForageBushActor::HandleRespawnBush()
{
	if (!HasAuthority()) return;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PendingForageTimerHandle);
	}
	OakhavenSurvivalInternal::SetInstigatorHeldVisualSuppressed(PendingForageInstigator.Get(), TEXT("Forage"), false);
	PendingForageInstigator.Reset();
	bIsForagingInProgress = false;
	bIsHarvested = false;
	RefreshBushVisualAndPrompt();
	ForceNetUpdate();
}

void AC_ForageBushActor::RefreshBushVisualAndPrompt()
{
	if (IsValid(BushMesh))
	{
		if (IsValid(CustomBushMesh))
		{
			BushMesh->SetStaticMesh(CustomBushMesh);
		}
		else if (BushType == EC_ForageBushType::Herb)
		{
			if (UStaticMesh* HerbMesh = OakhavenSurvivalInternal::LoadMeshSoft(
				TEXT("/Game/StylizedIsland/Mesh/Foliage/SM_Blue_Flower.SM_Blue_Flower")))
			{
				BushMesh->SetStaticMesh(HerbMesh);
			}
		}

		BushMesh->SetRelativeScale3D(bIsHarvested ? BaseBushScale * 0.45f : BaseBushScale);
	}

	const bool bCanTriggerInteract = !bIsHarvested && !bIsForagingInProgress;
	if (IsValid(InteractionSphere))
	{
		InteractionSphere->SetCollisionEnabled(bCanTriggerInteract ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
	}

	if (IsValid(ForageInteractable))
	{
		const FText Display = bIsForagingInProgress
			? FText::Format(LOCTEXT("ForageInProgressFormat", "采集中：{0}..."), GetForageDisplayName())
			: FText::Format(LOCTEXT("ForagePromptFormat", "采集{0}"), GetForageDisplayName());
		if (HasAuthority())
		{
			ForageInteractable->SetDisplayText(Display);
			ForageInteractable->SetInteractionActiveAuthority(bCanTriggerInteract);
		}
		else
		{
			ForageInteractable->InteractableData.DisplayText = Display;
			ForageInteractable->RefreshInteractableData();
			ForageInteractable->SetInteractionActiveLocalVisual(bCanTriggerInteract);
		}
	}
}

FText AC_ForageBushActor::GetForageDisplayName() const
{
	return BushType == EC_ForageBushType::Herb
		? LOCTEXT("ForageNameHerb", "野生草药")
		: LOCTEXT("ForageNameBerry", "野生浆果");
}

// =================================================================================================
// 3. AC_TownArmorySupplyActor
// =================================================================================================

namespace ArmorySupplyInternal
{
	static const AActor* ResolvePawnForApproach(const AActor* Actor)
	{
		if (!IsValid(Actor)) return nullptr;
		if (const AController* Ctrl = Cast<AController>(Actor))
		{
			if (const APawn* Pawn = Ctrl->GetPawn(); IsValid(Pawn)) return Pawn;
		}
		if (const APlayerState* PS = Cast<APlayerState>(Actor))
		{
			if (const APawn* Pawn = PS->GetPawn(); IsValid(Pawn)) return Pawn;
		}
		return Actor;
	}

	static bool IsContainerLockedByOtherInteractor(const UNI_InventoryBaseComponent* ContainerInv, const AActor* Candidate)
	{
		if (!IsValid(ContainerInv)) return false;
		const AActor* ActiveHolder = ContainerInv->GetActiveInteractorActor();
		if (!IsValid(ActiveHolder)) return false;
		if (!IsValid(Candidate)) return true;
		if (ActiveHolder == Candidate) return false;

		const APlayerController* HolderPC = OakhavenSurvivalInternal::ResolvePlayerController(ActiveHolder);
		const APlayerController* CandidatePC = OakhavenSurvivalInternal::ResolvePlayerController(Candidate);
		if (IsValid(HolderPC) && HolderPC == CandidatePC) return false;
		return true;
	}
}

AC_TownArmorySupplyActor::AC_TownArmorySupplyActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	if (IsValid(DisplayMesh))
	{
		static ConstructorHelpers::FObjectFinder<UStaticMesh> DefaultChestMesh(
			TEXT("/Game/StylizedIsland/Mesh/Props/SM_Chest/SM_Stylized_Chest_Mesh/SM_Stylized_Chest.SM_Stylized_Chest"));
		if (DefaultChestMesh.Succeeded())
		{
			DisplayMesh->SetStaticMesh(DefaultChestMesh.Object);
		}
		DisplayMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		DisplayMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		DisplayMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		DisplayMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	}

	ChestLidPivot = CreateDefaultSubobject<USceneComponent>(TEXT("ChestLidPivot"));
	if (IsValid(DisplayMesh)) ChestLidPivot->SetupAttachment(DisplayMesh);
	else ChestLidPivot->SetupAttachment(Root);

	ChestLidMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ChestLidMesh"));
	ChestLidMesh->SetupAttachment(ChestLidPivot);
	ChestLidMesh->SetVisibility(false);
	ChestLidMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ChestLidMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	ChestLidMesh->SetCanEverAffectNavigation(false);

	if (IsValid(InteractionBox))
	{
		InteractionBox->InitBoxExtent(FVector(75.0f, 75.0f, 80.0f));
		InteractionBox->SetRelativeLocation(FVector(0.0f, 0.0f, 65.0f));
		InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		InteractionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		InteractionBox->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	}

	OpenSupplyMontage = TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(
		TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_ChestSync.AM_C_Interact_ChestSync")));
}

void AC_TownArmorySupplyActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AC_TownArmorySupplyActor, bIsSupplyLidOpen);
}

void AC_TownArmorySupplyActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearSupplySyncPrerequisite();
	bSupplyCurveSyncActive = false;
	bSupplySyncObservedMontagePlaying = false;
	ActiveSupplySyncMontage.Reset();

	if (IsValid(InventoryComponent))
	{
		InventoryComponent->OnInteractionLockChanged.RemoveDynamic(this, &AC_TownArmorySupplyActor::HandleSupplyInventoryLockChanged);
	}
	Super::EndPlay(EndPlayReason);
}

UAnimMontage* AC_TownArmorySupplyActor::ResolveEffectiveSupplyMontage() const
{
	static const TCHAR* SyncChestPath = TEXT("/Game/0_Cooker/Animations/Montages/Interaction/AM_C_Interact_ChestSync.AM_C_Interact_ChestSync");
	if (bHasSplitSupplyLid)
	{
		if (UAnimMontage* SyncLoaded = LoadObject<UAnimMontage>(nullptr, SyncChestPath)) return SyncLoaded;
	}
	return OpenSupplyMontage.ToSoftObjectPath().IsValid() ? OpenSupplyMontage.LoadSynchronous() : nullptr;
}

void AC_TownArmorySupplyActor::InitializeSplitSupplyLidVisuals()
{
	bHasSplitSupplyLid = false;
	if (!IsValid(DisplayMesh) || !IsValid(ChestLidPivot) || !IsValid(ChestLidMesh)) return;

	const UStaticMesh* CurMesh = DisplayMesh->GetStaticMesh();
	if (!IsValid(CurMesh)) return;
	const FString MeshName = CurMesh->GetName();
	if (!MeshName.Contains(TEXT("Stylized_Chest"), ESearchCase::IgnoreCase)
		&& !MeshName.Contains(TEXT("SmartChest_Base"), ESearchCase::IgnoreCase))
	{
		return;
	}

	UStaticMesh* BaseMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/0_Cooker/Art/Meshes/Props/SM_C_SmartChest_Base.SM_C_SmartChest_Base"));
	UStaticMesh* LidMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/0_Cooker/Art/Meshes/Props/SM_C_SmartChest_Lid.SM_C_SmartChest_Lid"));
	if (!IsValid(BaseMesh) || !IsValid(LidMesh)) return;

	DisplayMesh->SetStaticMesh(BaseMesh);
	FVector HingeLoc(0.0f, -33.16f, 38.0f);
	if (const UStaticMeshSocket* HingeSock = BaseMesh->FindSocket(FName(TEXT("LidHinge"))))
	{
		HingeLoc = HingeSock->RelativeLocation;
	}
	ChestLidPivot->SetRelativeLocation(HingeLoc);
	ChestLidMesh->SetStaticMesh(LidMesh);
	ChestLidMesh->SetRelativeLocation(FVector::ZeroVector);
	ChestLidMesh->SetRelativeRotation(FRotator::ZeroRotator);
	ChestLidMesh->SetVisibility(true);
	ChestLidMesh->SetHiddenInGame(false);

	const FQuat ProbeQ(FVector::XAxisVector, FMath::DegreesToRadians(12.0f));
	SupplyLidLiftSign = (ProbeQ.RotateVector(FVector::YAxisVector).Z >= 0.0f) ? 1.0f : -1.0f;
	bHasSplitSupplyLid = true;

	CurrentLidAngleDeg = bIsSupplyLidOpen ? LidOpenAngleDeg : 0.0f;
	ApplySupplyLidRotation(CurrentLidAngleDeg);
}

void AC_TownArmorySupplyActor::ApplySupplyLidRotation(float AngleDeg)
{
	if (!bHasSplitSupplyLid || !IsValid(ChestLidPivot)) return;
	const float Clamped = FMath::Clamp(AngleDeg, 0.0f, 120.0f);
	ChestLidPivot->SetRelativeRotation(FQuat(FVector::XAxisVector, FMath::DegreesToRadians(SupplyLidLiftSign * Clamped)));
}

void AC_TownArmorySupplyActor::ClearSupplySyncPrerequisite()
{
	if (USkeletalMeshComponent* PrevMesh = SupplySyncVisualMesh.Get(); IsValid(PrevMesh))
	{
		RemoveTickPrerequisiteComponent(PrevMesh);
	}
	SupplySyncVisualMesh.Reset();
}

bool AC_TownArmorySupplyActor::SampleSupplySyncCurveAlpha(float& OutAlpha) const
{
	OutAlpha = 0.0f;
	USkeletalMeshComponent* VisualMesh = SupplySyncVisualMesh.Get();
	if (!IsValid(VisualMesh)) return false;
	UAnimInstance* AnimInst = VisualMesh->GetAnimInstance();
	if (!IsValid(AnimInst)) return false;

	UAnimMontage* SyncMtg = ActiveSupplySyncMontage.Get();
	const bool bPlayingTarget = IsValid(SyncMtg) ? AnimInst->Montage_IsPlaying(SyncMtg) : AnimInst->IsAnyMontagePlaying();
	if (!bPlayingTarget) return false;

	float Val = 0.0f;
	if (AnimInst->GetCurveValue(FName(TEXT("PropOpenAlpha")), Val))
	{
		OutAlpha = FMath::Clamp(Val, 0.0f, 1.0f);
		return true;
	}
	return false;
}

void AC_TownArmorySupplyActor::OnRep_SupplyLidOpen()
{
	if (!bHasSplitSupplyLid) return;
	if (!bIsSupplyLidOpen)
	{
		ClearSupplySyncPrerequisite();
		bSupplyCurveSyncActive = false;
	}
	SetActorTickEnabled(true);
}

void AC_TownArmorySupplyActor::HandleSupplyInventoryLockChanged(AActor* Interactor, bool bLocked)
{
	(void)Interactor;
	if (!HasAuthority()) return;
	if (!bLocked && bIsSupplyLidOpen)
	{
		bIsSupplyLidOpen = false;
		OnRep_SupplyLidOpen();
		ForceNetUpdate();
	}
}

void AC_TownArmorySupplyActor::Multicast_BeginSupplyLidSync_Implementation(AActor* InstigatorActor, bool bTargetOpen)
{
	if (!bHasSplitSupplyLid) return;
	ClearSupplySyncPrerequisite();
	bSupplyCurveSyncActive = false;
	bSupplySyncObservedMontagePlaying = false;
	SupplySyncElapsedSec = 0.0f;
	SupplySyncHighestAlpha = 0.0f;
	SupplySyncStartAngleDeg = CurrentLidAngleDeg;
	SupplySyncTargetAngleDeg = bTargetOpen ? LidOpenAngleDeg : 0.0f;
	ActiveSupplySyncMontage = ResolveEffectiveSupplyMontage();

	if (GetNetMode() != NM_DedicatedServer && IsValid(InstigatorActor))
	{
		if (USkeletalMeshComponent* VisualMesh = UCB_InteractionMotionComponent::ResolveVisualMeshForActor(InstigatorActor))
		{
			SupplySyncVisualMesh = VisualMesh;
			AddTickPrerequisiteComponent(VisualMesh);
			bSupplyCurveSyncActive = true;
		}
	}
	SetActorTickEnabled(true);
}

void AC_TownArmorySupplyActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bHasSplitSupplyLid || !IsValid(ChestLidPivot))
	{
		SetActorTickEnabled(false);
		return;
	}

	if (bSupplyCurveSyncActive)
	{
		SupplySyncElapsedSec += DeltaSeconds;
		float CurveAlpha = 0.0f;
		if (SampleSupplySyncCurveAlpha(CurveAlpha))
		{
			bSupplySyncObservedMontagePlaying = true;
			SupplySyncHighestAlpha = FMath::Max(SupplySyncHighestAlpha, FMath::Clamp(CurveAlpha, 0.0f, 1.0f));
			CurrentLidAngleDeg = FMath::Lerp(SupplySyncStartAngleDeg, SupplySyncTargetAngleDeg, SupplySyncHighestAlpha);
			ApplySupplyLidRotation(CurrentLidAngleDeg);
			if (SupplySyncHighestAlpha >= 0.995f)
			{
				CurrentLidAngleDeg = SupplySyncTargetAngleDeg;
				ApplySupplyLidRotation(CurrentLidAngleDeg);
				bSupplyCurveSyncActive = false;
				ClearSupplySyncPrerequisite();
				SetActorTickEnabled(false);
			}
			return;
		}

		if (!bSupplySyncObservedMontagePlaying && SupplySyncElapsedSec < 0.25f) return;

		bSupplyCurveSyncActive = false;
		ClearSupplySyncPrerequisite();
	}

	const float TargetDeg = bIsSupplyLidOpen ? LidOpenAngleDeg : 0.0f;
	CurrentLidAngleDeg = FMath::FInterpConstantTo(CurrentLidAngleDeg, TargetDeg, DeltaSeconds, FMath::Max(45.0f, LidSwingSpeedDegPerSec));
	ApplySupplyLidRotation(CurrentLidAngleDeg);
	if (FMath::IsNearlyEqual(CurrentLidAngleDeg, TargetDeg, 0.15f))
	{
		CurrentLidAngleDeg = TargetDeg;
		ApplySupplyLidRotation(CurrentLidAngleDeg);
		SetActorTickEnabled(false);
	}
}

void AC_TownArmorySupplyActor::BeginPlay()
{
	Super::BeginPlay();

	if (IsValid(DisplayMesh))
	{
		DisplayMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		DisplayMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		DisplayMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		DisplayMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	}

	if (IsValid(InteractionBox))
	{
		InteractionBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		InteractionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		InteractionBox->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
	}

	if (SupplyEntries.IsEmpty() && bAutoPopulatePresetIfEmpty && KitPreset != EC_ArmorySupplyKitPreset::Custom)
	{
		BuildPresetEntries(KitPreset, SupplyEntries);
	}
	else if (KitPreset == EC_ArmorySupplyKitPreset::SurvivalAndFarming)
	{
		// 自动补齐旧关卡序列化补给箱缺失的镰刀，确保 L_AnimQA_Studio 等场景可直接取用 DA_NI_Tool_Sickle
		const bool bHasSickle = SupplyEntries.ContainsByPredicate([](const FC_SupplyGrantEntry& E)
		{
			return E.ItemTag == OakhavenTags::Item_Sickle;
		});
		if (!bHasSickle)
		{
			FC_SupplyGrantEntry SickleEntry;
			SickleEntry.ItemTag = OakhavenTags::Item_Sickle;
			SickleEntry.Quantity = 1;
			SupplyEntries.Add(SickleEntry);
		}
	}

	if (HasAuthority() && IsValid(InventoryComponent))
	{
		InventoryComponent->SetAllowExternalInteraction(true);
		const int32 RequiredSlots = FMath::Max(ContainerSlotCount, SupplyEntries.Num());
		if (RequiredSlots > InventoryComponent->GetMaxInventorySlotCount())
		{
			InventoryComponent->SetMaxInventorySlotCount(RequiredSlots);
		}
		InventoryComponent->SetInventorySlotCount(RequiredSlots);

		if (!bInstantKitDispenser && !bContainerPopulated)
		{
			PopulateSupplyContainer();
		}
	}

	InitializeSplitSupplyLidVisuals();

	if (HasAuthority() && IsValid(InventoryComponent))
	{
		InventoryComponent->OnInteractionLockChanged.AddUniqueDynamic(this, &AC_TownArmorySupplyActor::HandleSupplyInventoryLockChanged);
	}

	if (UCB_NIContainerInteractableComponent* ContainerEI = Cast<UCB_NIContainerInteractableComponent>(InventoryInteractionComponent))
	{
		ContainerEI->OnContainerInteractIntercept.BindWeakLambda(
			this,
			[this](AActor* Interactor, UCB_NIContainerInteractableComponent* InteractableComp) -> bool
			{
				if (!HasAuthority() || !IsValid(Interactor) || !IsValid(InteractableComp)) return false;

				if (!bInstantKitDispenser)
				{
					if (!IsValid(InventoryComponent) || !InventoryComponent->SupportsExternalInteraction()) return false;
					UNI_InventoryBaseComponent* PlayerInv = OakhavenSurvivalInternal::ResolveInventoryComponent(Interactor);
					if (!IsValid(PlayerInv)) return false;
					if (PlayerInv->GetActiveInteractionTargetActor() == this) return false;
					if (ArmorySupplyInternal::IsContainerLockedByOtherInteractor(InventoryComponent, Interactor)) return false;
				}

				UAnimMontage* SyncMtg = ResolveEffectiveSupplyMontage();
				const TSoftObjectPtr<UAnimMontage> SyncSoft(SyncMtg);
				const TSoftObjectPtr<UAnimMontage>& PlaySoft = SyncSoft.ToSoftObjectPath().IsValid() ? SyncSoft : OpenSupplyMontage;

				auto CompleteSupplyInteraction = [this, PlaySoft](AActor* TargetActor, UCB_NIContainerInteractableComponent* LiveEI)
				{
					if (!HasAuthority() || !IsValid(TargetActor) || !IsValid(LiveEI)) return;
					LiveEI->TriggerOneShotInteractionMontage(TargetActor, PlaySoft);
					if (bHasSplitSupplyLid)
					{
						bIsSupplyLidOpen = true;
						Multicast_BeginSupplyLidSync(TargetActor, true);
						ForceNetUpdate();
					}
					if (bInstantKitDispenser)
					{
						DispenseKitToActor(TargetActor);
					}
					else
					{
						LiveEI->TryOpenContainerFromIntercept(TargetActor);
					}
				};

				UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(Interactor);
				if (!IsValid(MotionComp))
				{
					CompleteSupplyInteraction(Interactor, InteractableComp);
					return true;
				}
				if (MotionComp->IsInFurnitureMode()) return true;
				if (MotionComp->IsWalkingApproachActive() && MotionComp->GetActiveLockReason() == TEXT("ArmorySupply")) return true;

				FVector StandLoc;
				FRotator FaceRot;
				ComputeSupplyApproachTransform(Interactor, StandLoc, FaceRot);

				const AActor* PawnActor = ArmorySupplyInternal::ResolvePawnForApproach(Interactor);
				const FVector PawnLoc = IsValid(PawnActor) ? PawnActor->GetActorLocation() : Interactor->GetActorLocation();
				const float PawnYaw = IsValid(PawnActor) ? PawnActor->GetActorRotation().Yaw : Interactor->GetActorRotation().Yaw;
				const float DistToStand2D = FVector::Dist2D(PawnLoc, StandLoc);
				const float DistToBox2D = FVector::Dist2D(PawnLoc, GetActorLocation());
				const FVector FrontDir = (StandLoc - GetActorLocation()).GetSafeNormal2D();
				const FVector FromBoxToPawn = (PawnLoc - GetActorLocation()).GetSafeNormal2D();
				const float SideDot = (!FrontDir.IsNearlyZero() && !FromBoxToPawn.IsNearlyZero())
					? FVector::DotProduct(FromBoxToPawn, FrontDir)
					: 1.0f;
				const float ToBoxYaw = !FromBoxToPawn.IsNearlyZero() ? (-FromBoxToPawn).Rotation().Yaw : FaceRot.Yaw;
				const float YawErrToBox = FMath::Abs(FMath::FindDeltaAngleDegrees(PawnYaw, ToBoxYaw));
				const bool bCanOpenFromCurrentSpot = bInstantKitDispenser
					|| (IsValid(InventoryComponent) && InventoryComponent->CanActorInteract(Interactor));
				const bool bAlreadyInReachFront = bCanOpenFromCurrentSpot
					&& ((DistToStand2D <= 30.0f) || (DistToBox2D <= 130.0f && SideDot >= 0.45f && YawErrToBox <= 60.0f));

				if (bAlreadyInReachFront)
				{
					FCB_InteractionAlignParams AlignParams;
					AlignParams.TargetLocation = GetActorLocation();
					AlignParams.TargetRotation = FRotator(0.0f, ToBoxYaw, 0.0f);
					AlignParams.bUseTargetRotation = true;
					AlignParams.bAdjustPosition = false;
					AlignParams.AlignDuration = 0.14f;
					AlignParams.LockDuration = 0.70f;
					AlignParams.WatchMontage = PlaySoft;
					AlignParams.TargetActor = this;
					AlignParams.LockReason = TEXT("ArmorySupply");
					MotionComp->BeginInteractionAlignAndLock(AlignParams);
					CompleteSupplyInteraction(Interactor, InteractableComp);
					return true;
				}

				FCB_InteractionWalkApproachParams WalkParams;
				WalkParams.TargetLocation = StandLoc;
				WalkParams.TargetRotation = FaceRot;
				WalkParams.TargetActor = this;
				WalkParams.WatchMontage = PlaySoft;
				WalkParams.ActionLockDuration = 0.75f;
				WalkParams.ArrivalPosToleranceCm = 14.0f;
				WalkParams.ArrivalYawToleranceDeg = 16.0f;
				WalkParams.MaxApproachSeconds = 1.8f;
				WalkParams.bAllowPlayerCancel = true;
				WalkParams.LockReason = TEXT("ArmorySupply");

				TWeakObjectPtr<AActor> WeakInteractor(Interactor);
				TWeakObjectPtr<UCB_NIContainerInteractableComponent> WeakEI(InteractableComp);
				MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(
					this,
					[this, WeakInteractor, WeakEI, PlaySoft](bool bArrived)
					{
						if (!bArrived || !HasAuthority()) return;
						AActor* Actor = WeakInteractor.Get();
						UCB_NIContainerInteractableComponent* LiveEI = WeakEI.Get();
						if (!IsValid(Actor) || !IsValid(LiveEI)) return;
						LiveEI->TriggerOneShotInteractionMontage(Actor, PlaySoft);
						if (bHasSplitSupplyLid)
						{
							bIsSupplyLidOpen = true;
							Multicast_BeginSupplyLidSync(Actor, true);
							ForceNetUpdate();
						}
						if (bInstantKitDispenser)
						{
							DispenseKitToActor(Actor);
						}
						else
						{
							LiveEI->TryOpenContainerFromIntercept(Actor);
						}
					}));
				return true;
			});
	}

	RefreshSupplyPromptText();
}

void AC_TownArmorySupplyActor::ComputeSupplyApproachTransform(const AActor* InstigatorActor, FVector& OutStandLoc, FRotator& OutFaceRot) const
{
	const FVector ActorLoc = GetActorLocation();
	auto MeasureSurfaceExtentAlongDir = [this, &ActorLoc](const FVector& OutwardDir2D) -> float
	{
		float MeasuredExtent = 34.0f;
		if (!IsValid(DisplayMesh)) return MeasuredExtent;

		if (const UStaticMesh* StaticMesh = DisplayMesh->GetStaticMesh())
		{
			const FBox LocalBox = StaticMesh->GetBoundingBox();
			const FVector Scale = DisplayMesh->GetRelativeScale3D().GetAbs();
			const FVector LocalDir = DisplayMesh->GetComponentTransform().InverseTransformVectorNoScale(OutwardDir2D).GetSafeNormal2D();
			if (!LocalDir.IsNearlyZero())
			{
				const float ExtX = (LocalDir.X >= 0.0f ? FMath::Abs(LocalBox.Max.X) : FMath::Abs(LocalBox.Min.X)) * Scale.X;
				const float ExtY = (LocalDir.Y >= 0.0f ? FMath::Abs(LocalBox.Max.Y) : FMath::Abs(LocalBox.Min.Y)) * Scale.Y;
				MeasuredExtent = FMath::Clamp(FMath::Abs(LocalDir.X) * ExtX + FMath::Abs(LocalDir.Y) * ExtY, 20.0f, 80.0f);
			}
		}

		const FVector TraceEnd = ActorLoc + FVector(0.0f, 0.0f, 45.0f);
		const FVector TraceStart = TraceEnd + OutwardDir2D * 220.0f;
		FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(ArmorySupplySurfaceTrace), true);
		FHitResult Hit;
		if (DisplayMesh->LineTraceComponent(Hit, TraceStart, TraceEnd, TraceParams) && Hit.bBlockingHit)
		{
			const float DotDist = FVector::DotProduct(Hit.ImpactPoint - ActorLoc, OutwardDir2D);
			if (DotDist > 12.0f && DotDist < 120.0f) MeasuredExtent = DotDist;
		}
		return MeasuredExtent;
	};

	FVector PreferredDir = GetActorForwardVector().GetSafeNormal2D();
	if (bHasSplitSupplyLid && IsValid(DisplayMesh))
	{
		const FVector ClaspForward = DisplayMesh->GetRightVector().GetSafeNormal2D();
		if (!ClaspForward.IsNearlyZero()) PreferredDir = ClaspForward;
	}
	if (PreferredDir.IsNearlyZero()) PreferredDir = FVector::ForwardVector;

	const float ReachClearance = bHasSplitSupplyLid ? 40.0f : 46.0f;
	float StandDist = FMath::Clamp(MeasureSurfaceExtentAlongDir(PreferredDir) + ReachClearance, 62.0f, 115.0f);
	FVector CandidateLoc = ActorLoc + PreferredDir * StandDist;

	const AActor* PawnActor = ArmorySupplyInternal::ResolvePawnForApproach(InstigatorActor);
	if (IsValid(PawnActor))
	{
		if (UWorld* World = GetWorld())
		{
			FCollisionQueryParams Params(SCENE_QUERY_STAT(ArmorySupplyFrontCheck), false, this);
			Params.AddIgnoredActor(PawnActor);
			if (InstigatorActor != PawnActor) Params.AddIgnoredActor(InstigatorActor);

			const FVector TestCenter(CandidateLoc.X, CandidateLoc.Y, ActorLoc.Z + 88.0f);
			if (World->OverlapBlockingTestByChannel(TestCenter, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(28.0f, 55.0f), Params))
			{
				const FVector ToPlayer = (PawnActor->GetActorLocation() - ActorLoc).GetSafeNormal2D();
				if (!ToPlayer.IsNearlyZero())
				{
					PreferredDir = ToPlayer;
					StandDist = FMath::Clamp(MeasureSurfaceExtentAlongDir(PreferredDir) + 46.0f, 68.0f, 118.0f);
					CandidateLoc = ActorLoc + PreferredDir * StandDist;

					const FVector FallbackCenter(CandidateLoc.X, CandidateLoc.Y, ActorLoc.Z + 88.0f);
					if (World->OverlapBlockingTestByChannel(FallbackCenter, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(28.0f, 55.0f), Params))
					{
						CandidateLoc = PawnActor->GetActorLocation();
					}
				}
			}
		}
	}

	OutStandLoc = CandidateLoc;
	OutStandLoc.Z = ActorLoc.Z;
	OutFaceRot = FRotator(0.0f, (-PreferredDir).Rotation().Yaw, 0.0f);
}

void AC_TownArmorySupplyActor::OnInventoryInteracted_Implementation(AActor* Interactor)
{
	Super::OnInventoryInteracted_Implementation(Interactor);
	if (!HasAuthority() || !IsValid(Interactor)) return;

	if (const UCB_NIContainerInteractableComponent* ContainerEI = Cast<UCB_NIContainerInteractableComponent>(InventoryInteractionComponent))
	{
		if (ContainerEI->IsOpeningFromIntercept()) return;
	}

	UAnimMontage* SyncMtg = ResolveEffectiveSupplyMontage();
	const TSoftObjectPtr<UAnimMontage> SyncSoft(SyncMtg);
	const TSoftObjectPtr<UAnimMontage>& PlaySoft = SyncSoft.ToSoftObjectPath().IsValid() ? SyncSoft : OpenSupplyMontage;

	if (UCB_InteractionMotionComponent* MotionComp = UCB_InteractionMotionComponent::ResolveForActor(Interactor))
	{
		FVector StandLoc;
		FRotator FaceRot;
		ComputeSupplyApproachTransform(Interactor, StandLoc, FaceRot);

		FCB_InteractionWalkApproachParams WalkParams;
		WalkParams.TargetLocation = StandLoc;
		WalkParams.TargetRotation = FaceRot;
		WalkParams.TargetActor = this;
		WalkParams.WatchMontage = PlaySoft;
		WalkParams.ActionLockDuration = 0.75f;
		WalkParams.ArrivalPosToleranceCm = 14.0f;
		WalkParams.ArrivalYawToleranceDeg = 16.0f;
		WalkParams.MaxApproachSeconds = 1.8f;
		WalkParams.bAllowPlayerCancel = true;
		WalkParams.LockReason = TEXT("ArmorySupply");

		TWeakObjectPtr<AActor> WeakInteractor(Interactor);
		MotionComp->BeginNaturalWalkAndLock(WalkParams, FCB_OnWalkApproachFinished::CreateWeakLambda(this, [this, WeakInteractor, PlaySoft](bool bArrived)
		{
			if (!bArrived || !HasAuthority()) return;
			AActor* Actor = WeakInteractor.Get();
			if (!IsValid(Actor)) return;
			if (UEI_InteractableComponent* EI = Cast<UEI_InteractableComponent>(InventoryInteractionComponent))
			{
				EI->TriggerOneShotInteractionMontage(Actor, PlaySoft);
			}
			if (bHasSplitSupplyLid)
			{
				bIsSupplyLidOpen = true;
				Multicast_BeginSupplyLidSync(Actor, true);
				ForceNetUpdate();
			}
			if (bInstantKitDispenser)
			{
				DispenseKitToActor(Actor);
			}
		}));
		return;
	}

	if (UEI_InteractableComponent* EI = Cast<UEI_InteractableComponent>(InventoryInteractionComponent))
	{
		EI->TriggerOneShotInteractionMontage(Interactor, PlaySoft);
	}
	if (bHasSplitSupplyLid)
	{
		bIsSupplyLidOpen = true;
		Multicast_BeginSupplyLidSync(Interactor, true);
		ForceNetUpdate();
	}

	if (bInstantKitDispenser)
	{
		DispenseKitToActor(Interactor);
	}
}

void AC_TownArmorySupplyActor::GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const
{
	TagContainer.AddTag(OakhavenTags::Interactable_ArmorySupply);
}

void AC_TownArmorySupplyActor::PopulateSupplyContainer()
{
	if (!HasAuthority() || !IsValid(InventoryComponent)) return;

	if (SupplyEntries.IsEmpty() && bAutoPopulatePresetIfEmpty && KitPreset != EC_ArmorySupplyKitPreset::Custom)
	{
		BuildPresetEntries(KitPreset, SupplyEntries);
	}
	else if (KitPreset == EC_ArmorySupplyKitPreset::SurvivalAndFarming)
	{
		// 自动补齐旧关卡序列化补给箱缺失的镰刀，确保 L_AnimQA_Studio 等场景可直接取用 DA_NI_Tool_Sickle
		const bool bHasSickle = SupplyEntries.ContainsByPredicate([](const FC_SupplyGrantEntry& E)
		{
			return E.ItemTag == OakhavenTags::Item_Sickle;
		});
		if (!bHasSickle)
		{
			FC_SupplyGrantEntry SickleEntry;
			SickleEntry.ItemTag = OakhavenTags::Item_Sickle;
			SickleEntry.Quantity = 1;
			SupplyEntries.Add(SickleEntry);
		}
	}

	for (const FC_SupplyGrantEntry& Entry : SupplyEntries)
	{
		if (!Entry.ItemTag.IsValid() || Entry.Quantity <= 0) continue;
		InventoryComponent->TryAddItemByTag(Entry.ItemTag, Entry.Quantity);
	}

	bContainerPopulated = true;
}

bool AC_TownArmorySupplyActor::DispenseKitToActor(AActor* RecipientActor)
{
	if (!HasAuthority() || !IsValid(RecipientActor)) return false;

	const UWorld* World = GetWorld();
	if (!World) return false;

	const double Now = World->GetTimeSeconds();
	if (const double* LastTime = LastDispenseTimeByActor.Find(RecipientActor))
	{
		if (Now - *LastTime < DispenserCooldownSeconds)
		{
			OakhavenSurvivalInternal::SendInfoToast(RecipientActor, LOCTEXT("ArmoryCooldownToast", "补给箱正在整理中，请稍候再领取。"));
			return false;
		}
	}

	UNI_InventoryBaseComponent* PlayerInv = OakhavenSurvivalInternal::ResolveInventoryComponent(RecipientActor);
	if (!IsValid(PlayerInv)) return false;

	if (SupplyEntries.IsEmpty() && bAutoPopulatePresetIfEmpty && KitPreset != EC_ArmorySupplyKitPreset::Custom)
	{
		BuildPresetEntries(KitPreset, SupplyEntries);
	}
	else if (KitPreset == EC_ArmorySupplyKitPreset::SurvivalAndFarming)
	{
		// 自动补齐旧关卡序列化补给箱缺失的镰刀，确保 L_AnimQA_Studio 等场景可直接取用 DA_NI_Tool_Sickle
		const bool bHasSickle = SupplyEntries.ContainsByPredicate([](const FC_SupplyGrantEntry& E)
		{
			return E.ItemTag == OakhavenTags::Item_Sickle;
		});
		if (!bHasSickle)
		{
			FC_SupplyGrantEntry SickleEntry;
			SickleEntry.ItemTag = OakhavenTags::Item_Sickle;
			SickleEntry.Quantity = 1;
			SupplyEntries.Add(SickleEntry);
		}
	}

	int32 GrantedEntryCount = 0;
	for (const FC_SupplyGrantEntry& Entry : SupplyEntries)
	{
		if (!Entry.ItemTag.IsValid() || Entry.Quantity <= 0) continue;
		if (PlayerInv->TryAddItemByTag(Entry.ItemTag, Entry.Quantity).bSuccess)
		{
			++GrantedEntryCount;
		}
	}

	LastDispenseTimeByActor.Add(RecipientActor, Now);

	const FText Toast = GrantedEntryCount > 0
		? FText::Format(LOCTEXT("ArmoryDispenseSuccess", "已领取补给：{0}（共发放 {1} 项）"), ResolveDefaultDisplayText(), FText::AsNumber(GrantedEntryCount))
		: LOCTEXT("ArmoryDispenseFull", "背包已满，未能领取补给物品。");
	OakhavenSurvivalInternal::SendInfoToast(RecipientActor, Toast);
	return GrantedEntryCount > 0;
}

void AC_TownArmorySupplyActor::ConfigureSupplyPreset(EC_ArmorySupplyKitPreset InPreset, bool bInInstantDispenser)
{
	KitPreset = InPreset;
	bInstantKitDispenser = bInInstantDispenser;
	SupplyEntries.Reset();
	if (KitPreset != EC_ArmorySupplyKitPreset::Custom)
	{
		BuildPresetEntries(KitPreset, SupplyEntries);
	}
	RefreshSupplyPromptText();
}

void AC_TownArmorySupplyActor::BuildPresetEntries(EC_ArmorySupplyKitPreset Preset, TArray<FC_SupplyGrantEntry>& OutEntries) const
{
	auto AddEntry = [&OutEntries](const FGameplayTag& Tag, int32 Qty)
	{
		if (!Tag.IsValid() || Qty <= 0) return;
		FC_SupplyGrantEntry Entry;
		Entry.ItemTag = Tag;
		Entry.Quantity = Qty;
		OutEntries.Add(Entry);
	};

	switch (Preset)
	{
	case EC_ArmorySupplyKitPreset::FirearmsAndAmmo:
		AddEntry(OakhavenTags::Item_Weapon_AssaultRifle, 1);
		AddEntry(OakhavenTags::Item_Weapon_Pistol, 1);
		AddEntry(OakhavenTags::Item_Weapon_LightPistol, 1);
		AddEntry(OakhavenTags::Item_Weapon_Revolver, 1);
		AddEntry(OakhavenTags::Item_Weapon_SMG, 1);
		AddEntry(OakhavenTags::Item_Weapon_Shotgun, 1);
		AddEntry(OakhavenTags::Item_Weapon_SniperRifle, 1);
		AddEntry(OakhavenTags::Item_Weapon_HMG, 1);
		AddEntry(OakhavenTags::Item_Weapon_RocketLauncher, 1);
		AddEntry(OakhavenTags::Item_Weapon_Bow, 1);
		AddEntry(OakhavenTags::Item_Ammo_Rifle, 120);
		AddEntry(OakhavenTags::Item_Ammo_Pistol, 120);
		AddEntry(OakhavenTags::Item_Ammo_Shotgun, 48);
		AddEntry(OakhavenTags::Item_Ammo_Sniper, 30);
		AddEntry(OakhavenTags::Item_Ammo_Rocket, 8);
		AddEntry(OakhavenTags::Item_Ammo_Arrow, 40);
		break;

	case EC_ArmorySupplyKitPreset::MeleeWeapons:
		AddEntry(OakhavenTags::Item_Weapon_Dagger, 1);
		AddEntry(OakhavenTags::Item_Weapon_Longsword, 1);
		AddEntry(OakhavenTags::Item_Weapon_Greatsword, 1);
		AddEntry(OakhavenTags::Item_Weapon_BattleAxe, 1);
		AddEntry(OakhavenTags::Item_Weapon_Spear, 1);
		AddEntry(OakhavenTags::Item_Weapon_WarHammer, 1);
		AddEntry(OakhavenTags::Item_Weapon_FryingPan, 1);
		AddEntry(OakhavenTags::Item_Weapon_ThrowingKnife, 10);
		AddEntry(OakhavenTags::Item_Weapon_ThrowingPlate, 10);
		break;

	case EC_ArmorySupplyKitPreset::SurvivalAndFarming:
		AddEntry(OakhavenTags::Item_Axe, 1);
		AddEntry(OakhavenTags::Item_Pickaxe, 1);
		AddEntry(OakhavenTags::Item_Shovel, 1);
		AddEntry(OakhavenTags::Item_Hammer, 1);
		AddEntry(OakhavenTags::Item_FishingRod, 1);
		AddEntry(OakhavenTags::Item_Hoe, 1);
		AddEntry(OakhavenTags::Item_WateringCan, 1);
		AddEntry(OakhavenTags::Item_Sickle, 1);
		AddEntry(OakhavenTags::Item_Torch, 1);
		AddEntry(OakhavenTags::Item_Binoculars, 1);
		AddEntry(OakhavenTags::Item_Fertilizer_Basic, 10);
		AddEntry(OakhavenTags::Item_Fertilizer_Rich, 5);
		AddEntry(OakhavenTags::Item_Seed_Carrot, 10);
		AddEntry(OakhavenTags::Item_Seed_Tomato, 10);
		AddEntry(OakhavenTags::Item_Seed_Potato, 10);
		AddEntry(OakhavenTags::Item_Seed_Pumpkin, 10);
		break;

	case EC_ArmorySupplyKitPreset::TavernFoodAndDrinks:
		AddEntry(OakhavenTags::Item_Drink_AleMug, 5);
		AddEntry(OakhavenTags::Item_Drink_RedWine, 5);
		AddEntry(OakhavenTags::Item_Drink_HealthPotion, 5);
		AddEntry(OakhavenTags::Item_Food_Bread, 5);
		AddEntry(OakhavenTags::Item_Food_Apple, 5);
		AddEntry(OakhavenTags::Item_Food_Cheese, 5);
		AddEntry(OakhavenTags::Item_Food_HeartyStew, 5);
		AddEntry(OakhavenTags::Item_Food_RoastMeat, 5);
		break;

	case EC_ArmorySupplyKitPreset::Custom:
	default:
		break;
	}
}

void AC_TownArmorySupplyActor::RefreshSupplyPromptText()
{
	UEI_InteractableComponent* EI = Cast<UEI_InteractableComponent>(InventoryInteractionComponent);
	if (!IsValid(EI)) return;

	if (UCB_NIContainerInteractableComponent* ContainerEI = Cast<UCB_NIContainerInteractableComponent>(EI))
	{
		ContainerEI->SanitizeLegacyInteractionDefaults();
	}

	const FText Display = SupplyDisplayText.IsEmpty() ? ResolveDefaultDisplayText() : SupplyDisplayText;
	const FText Tooltip = SupplyTooltipText.IsEmpty() ? ResolveDefaultTooltipText() : SupplyTooltipText;

	EI->ActionTag = OakhavenTags::Action_ArmorySupply;
	EI->SetRelativeLocation(FVector(0.0f, 0.0f, 85.0f));
	if (HasAuthority())
	{
		EI->SetDisplayText(Display);
		EI->SetTooltipText(Tooltip);
	}
	else
	{
		EI->InteractableData.DisplayText = Display;
		EI->InteractableData.TooltipText = Tooltip;
		EI->RefreshInteractableData();
	}
}

FText AC_TownArmorySupplyActor::ResolveDefaultDisplayText() const
{
	switch (KitPreset)
	{
	case EC_ArmorySupplyKitPreset::FirearmsAndAmmo:     return LOCTEXT("ArmoryTitleFirearms", "军械枪械与弹药架");
	case EC_ArmorySupplyKitPreset::MeleeWeapons:        return LOCTEXT("ArmoryTitleMelee", "冷兵器与投掷武库");
	case EC_ArmorySupplyKitPreset::SurvivalAndFarming:  return LOCTEXT("ArmoryTitleSurvival", "生存工具与农耕补给箱");
	case EC_ArmorySupplyKitPreset::TavernFoodAndDrinks: return LOCTEXT("ArmoryTitleTavern", "酒馆饮食与药水补给箱");
	case EC_ArmorySupplyKitPreset::Custom:
	default:                                            return LOCTEXT("ArmoryTitleCustom", "城镇物资补给箱");
	}
}

FText AC_TownArmorySupplyActor::ResolveDefaultTooltipText() const
{
	return bInstantKitDispenser
		? LOCTEXT("ArmoryTipDispenser", "按 F 一键领取整套主题装备与补给")
		: LOCTEXT("ArmoryTipContainer", "按 F 打开补给容器自由拿取装备与道具");
}

#undef LOCTEXT_NAMESPACE
