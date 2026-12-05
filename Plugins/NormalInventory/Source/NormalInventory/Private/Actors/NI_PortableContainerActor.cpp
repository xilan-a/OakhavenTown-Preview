// Copyright @Xilan

#include "Actors/NI_PortableContainerActor.h"

#include "Components/BoxComponent.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"

ANI_PortableContainerActor::ANI_PortableContainerActor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.DoNotCreateDefaultSubobject(TEXT("InventoryInteractionComponent")))
{
	InventoryInteractionComponent = nullptr;
	SetReplicates(true);
	SetReplicateMovement(false);
	bOnlyRelevantToOwner = true;
	bEnableExternalInventoryInteraction = true;

	SetActorEnableCollision(false);
	SetActorHiddenInGame(true);
	DisableWorldPresence();

	if (IsValid(InventoryComponent))
	{
		InventoryComponent->SetAllowExternalInteraction(true);
		InventoryComponent->SetMaxInteractionDistance(0.0f);
		InventoryComponent->SetRequireInteractionLineOfSight(false);
		InventoryComponent->SetInteractionLockTimeout(false, 0.0f);
	}
}

void ANI_PortableContainerActor::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ThisClass, BackingBagItemInstanceId);
	DOREPLIFETIME(ThisClass, ContainerGridColumns);
}

void ANI_PortableContainerActor::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	DisableWorldPresence();
	if (IsValid(InventoryInteractionComponent))
	{
		InventoryInteractionComponent->DestroyComponent();
		InventoryInteractionComponent = nullptr;
	}
}

void ANI_PortableContainerActor::BeginPlay()
{
	Super::BeginPlay();

	DisableWorldPresence();
	if (IsValid(InventoryInteractionComponent))
	{
		InventoryInteractionComponent->DestroyComponent();
		InventoryInteractionComponent = nullptr;
	}

	if (!HasAuthority()) NotifyOwnerOfPortableContainerReady();
}

void ANI_PortableContainerActor::OnRep_Owner()
{
	Super::OnRep_Owner();

	if (!HasAuthority()) NotifyOwnerOfPortableContainerReady();
}

void ANI_PortableContainerActor::OnRep_ContainerGridColumns()
{
	if (!HasAuthority()) NotifyOwnerOfPortableContainerReady();
}

void ANI_PortableContainerActor::NotifyOwnerOfPortableContainerReady()
{
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) OwnerActor = GetAttachParentActor();
	if (!IsValid(OwnerActor)) return;

	auto TryNotifyInventoryOwner = [this](AActor* CandidateActor) -> bool
	{
		if (!IsValid(CandidateActor)) return false;
		TArray<UNI_InventoryBaseComponent*> CandidateComps;
		CandidateActor->GetComponents(CandidateComps);
		for (UNI_InventoryBaseComponent* InvComp : CandidateComps)
		{
			if (!IsValid(InvComp)) continue;
			if (InvComp->GetActiveInteractionTargetActor() == this ||
				InvComp->GetActiveInteractionTargetInventory() == InventoryComponent)
			{
				InvComp->RetryPendingInteractionTargetSync();
				return true;
			}
		}
		return false;
	};

	if (TryNotifyInventoryOwner(OwnerActor)) return;
	if (APawn* OwnerPawn = Cast<APawn>(OwnerActor))
	{
		TryNotifyInventoryOwner(OwnerPawn->GetController());
	}
	else if (AController* OwnerController = Cast<AController>(OwnerActor))
	{
		TryNotifyInventoryOwner(OwnerController->GetPawn());
	}
}

void ANI_PortableContainerActor::ConfigurePortableContainer(
	AActor* InAttachTarget,
	const FNI_ItemInstanceId& InBagInstanceId,
	int32 InGridColumns)
{
	BackingBagItemInstanceId = InBagInstanceId;
	ContainerGridColumns = FMath::Max(1, InGridColumns);

	if (!IsValid(InAttachTarget)) return;

	if (IsValid(InAttachTarget->GetRootComponent()))
	{
		SetActorLocationAndRotation(InAttachTarget->GetActorLocation(), InAttachTarget->GetActorRotation());
		AttachToActor(InAttachTarget, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	}
	else
	{
		SetActorLocation(InAttachTarget->GetActorLocation());
	}
}

void ANI_PortableContainerActor::DisableWorldPresence()
{
	if (IsValid(DisplayMesh))
	{
		DisplayMesh->SetHiddenInGame(true);
		DisplayMesh->SetVisibility(false, true);
		DisplayMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		DisplayMesh->SetGenerateOverlapEvents(false);
		DisplayMesh->SetCanEverAffectNavigation(false);
	}

	if (IsValid(InteractionBox))
	{
		InteractionBox->SetHiddenInGame(true);
		InteractionBox->SetVisibility(false, true);
		InteractionBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		InteractionBox->SetCollisionResponseToAllChannels(ECR_Ignore);
		InteractionBox->SetGenerateOverlapEvents(false);
		InteractionBox->SetCanEverAffectNavigation(false);
	}

	if (IsValid(InventoryInteractionComponent))
	{
		InventoryInteractionComponent->SetComponentTickEnabled(false);
		InventoryInteractionComponent->Deactivate();
		if (USceneComponent* SceneComp = Cast<USceneComponent>(InventoryInteractionComponent))
		{
			SceneComp->SetVisibility(false, true);
			SceneComp->SetHiddenInGame(true);
		}
	}
}
