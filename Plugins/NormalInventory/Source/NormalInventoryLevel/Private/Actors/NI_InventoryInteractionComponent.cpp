// Copyright @Xilan

#include "Actors/NI_InventoryInteractionComponent.h"
#include "Solvers/NI_InventoryStatics.h"

#include "Actors/NI_InventoryInteractableActor.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Types/EI_InteractableData.h"
#include "Components/EI_InteractorComponent.h"
#include "Components/MeshComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

UNI_InventoryInteractionComponent::UNI_InventoryInteractionComponent()
{
	// 业务默认：按下即触发
	InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	InteractableData.InteractionDuration = 0.f;

	// 默认显示在 Actor 头顶上方 150cm（商店/箱子通常体积较大）
	SetRelativeLocation(FVector(0.f, 0.f, 150.f));

	HoverHighlightMaterial = TSoftObjectPtr<UMaterialInterface>(
		FSoftObjectPath(TEXT("/NormalInventory/Art/Materials/M_NI_HighlightOverlay.M_NI_HighlightOverlay")));
}

void UNI_InventoryInteractionComponent::BeginPlay()
{
	Super::BeginPlay();

	OnInteract.AddUniqueDynamic(this, &UNI_InventoryInteractionComponent::HandleInteract);
	OnHoverUpdated.AddUniqueDynamic(this, &UNI_InventoryInteractionComponent::HandleHoverUpdated);

	if (GetOwner() && GetOwner()->HasAuthority())
	{
		UNI_InventoryBaseComponent* ResolvedTargetInventory = ResolveTargetInventory();
		if (bAutoConfigureShopInventory && ResolvedTargetInventory)
		{
			ResolvedTargetInventory->SetAllowExternalInteraction(bEnableExternalInventoryInteraction);
			ResolvedTargetInventory->SetShopInventoryEnabled(bMarkInventoryAsShop);

			ResolvedTargetInventory->SetShopRules(
				bCanSellToPlayers,
				bCanBuyFromPlayers,
				bHasInfiniteStock,
				bStoresPurchasedItems,
				bRequiresMoneyToBuyFromPlayers);
		}

		const FString CurrentDisplayText = GetInteractableData().DisplayText.ToString();
		if (CurrentDisplayText.IsEmpty() || CurrentDisplayText.Equals(TEXT("Placeholder Text"), ESearchCase::IgnoreCase))
		{
			const bool bIsShopTarget = (ResolvedTargetInventory && ResolvedTargetInventory->IsShopInventory()) || (bAutoConfigureShopInventory && bMarkInventoryAsShop);
			SetDisplayText(bIsShopTarget ? TEXT("Shop") : TEXT("Open"));
		}
	}
}

void UNI_InventoryInteractionComponent::HandleInteract(
	UEI_InteractorComponent* Interactor,
	UEI_InteractableComponent* Interactable,
	bool bIsLocal)
{
	if (bIsLocal) return;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	AActor* InteractorActor = IsValid(Interactor) ? Interactor->GetOwner() : nullptr;
	if (!IsValid(InteractorActor) || !IsValid(GetOwner())) return;

	UNI_InventoryBaseComponent* TargetInventory = ResolveTargetInventory();
	UNI_InventoryBaseComponent* InteractorInventory = ResolveInteractorInventory(InteractorActor);
	if (!IsValid(TargetInventory) || !IsValid(InteractorInventory)) return;

	if (!TargetInventory->SupportsExternalInteraction() || !TargetInventory->CanActorInteract(InteractorActor)) return;

	// 只有在 TargetInventory 锁占用成功后，才广播"交互成功"事件；否则箱子被别人占用、权限被拒时
	// 客户端会误以为已经打开。
	if (!InteractorInventory->TryBeginInventoryInteraction(GetOwner())) return;

	if (ANI_InventoryInteractableActor* InventoryActor = Cast<ANI_InventoryInteractableActor>(GetOwner()))
	{
		InventoryActor->OnInventoryInteracted(InteractorActor);
	}

	OnInventoryInteracted(InteractorActor);

	if ((bAutoConfigureShopInventory && bMarkInventoryAsShop) || TargetInventory->IsShopInventory())
	{
		OnShopOpenedEvent(InteractorActor);
		OnShopOpened.Broadcast(InteractorActor);
	}
}

void UNI_InventoryInteractionComponent::HandleHoverUpdated(
	bool bIsHovering,
	UEI_InteractorComponent* HoveringInteractor,
	UEI_InteractableComponent* Interactable)
{
	AActor* InteractorActor = IsValid(HoveringInteractor) ? HoveringInteractor->GetOwner() : nullptr;

	const APawn* InteractorPawn = Cast<APawn>(InteractorActor);
	const APlayerController* InteractorPC = InteractorPawn ? Cast<APlayerController>(InteractorPawn->GetController()) : Cast<APlayerController>(InteractorActor);
	const bool bIsLocal = InteractorPC ? InteractorPC->IsLocalController() : (InteractorPawn && InteractorPawn->IsLocallyControlled());
	if (!bIsLocal) return;

	if (IsValid(GetOwner()) && GetNetMode() != NM_DedicatedServer)
	{
		UMaterialInterface* OverlayToApply = nullptr;
		if (bIsHovering)
		{
			if (!IsValid(HoverHighlightMID) && !bHoverHighlightLoadAttempted && !HoverHighlightMaterial.IsNull())
			{
				bHoverHighlightLoadAttempted = true;
				if (UMaterialInterface* BaseOverlay = HoverHighlightMaterial.LoadSynchronous())
				{
					HoverHighlightMID = UMaterialInstanceDynamic::Create(BaseOverlay, this);
				}
			}
			if (IsValid(HoverHighlightMID))
			{
				const UNI_InventoryBaseComponent* TargetInv = ResolveTargetInventory();
				const bool bIsShop = (bAutoConfigureShopInventory && bMarkInventoryAsShop) || (IsValid(TargetInv) && TargetInv->IsShopInventory());
				const FLinearColor HighlightColor = bIsShop
					? FLinearColor(1.0f, 0.78f, 0.12f, 1.0f)
					: FLinearColor(0.15f, 0.85f, 1.0f, 1.0f);
				HoverHighlightMID->SetVectorParameterValue(TEXT("OutlineColor"), HighlightColor);
				OverlayToApply = HoverHighlightMID;
			}
		}

		TInlineComponentArray<UMeshComponent*> MeshComps(GetOwner());
		for (UMeshComponent* MeshComp : MeshComps)
		{
			if (IsValid(MeshComp)) MeshComp->SetOverlayMaterial(OverlayToApply);
		}
	}

	if (ANI_InventoryInteractableActor* InventoryActor = Cast<ANI_InventoryInteractableActor>(GetOwner()))
	{
		InventoryActor->OnInventoryFocused(bIsHovering, InteractorActor);
	}

	OnInventoryFocused(bIsHovering, InteractorActor);
	OnShopFocused(bIsHovering, InteractorActor);
}

UNI_InventoryBaseComponent* UNI_InventoryInteractionComponent::GetShopInventory() const
{
	return ResolveTargetInventory();
}

UNI_InventoryBaseComponent* UNI_InventoryInteractionComponent::ResolveCustomerInventory(AActor* Customer) const
{
	return ResolveInteractorInventory(Customer);
}

bool UNI_InventoryInteractionComponent::CanOpenShop(AActor* Customer) const
{
	if (!IsValid(Customer) || !IsValid(GetOwner())) return false;

	UNI_InventoryBaseComponent* ShopInventory = ResolveTargetInventory();
	UNI_InventoryBaseComponent* CustomerInventory = ResolveInteractorInventory(Customer);
	if (!IsValid(ShopInventory) || !IsValid(CustomerInventory)) return false;

	if (!ShopInventory->SupportsExternalInteraction()) return false;
	if (!ShopInventory->CanActorInteract(Customer)) return false;

	return true;
}

bool UNI_InventoryInteractionComponent::OpenShop(AActor* Customer)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return false;
	if (!CanOpenShop(Customer)) return false;

	UNI_InventoryBaseComponent* ShopInventory = ResolveTargetInventory();
	UNI_InventoryBaseComponent* CustomerInventory = ResolveInteractorInventory(Customer);
	if (!IsValid(ShopInventory) || !IsValid(CustomerInventory)) return false;

	if (!CustomerInventory->TryBeginInventoryInteraction(GetOwner())) return false;

	if (ANI_InventoryInteractableActor* InventoryActor = Cast<ANI_InventoryInteractableActor>(GetOwner()))
	{
		InventoryActor->OnInventoryInteracted(Customer);
	}

	OnInventoryInteracted(Customer);
	OnShopOpenedEvent(Customer);
	OnShopOpened.Broadcast(Customer);
	return true;
}

void UNI_InventoryInteractionComponent::OnInventoryFocused_Implementation(bool bFocused, AActor* Interactor)
{
}

void UNI_InventoryInteractionComponent::OnInventoryInteracted_Implementation(AActor* Interactor)
{
}

void UNI_InventoryInteractionComponent::OnShopOpenedEvent_Implementation(AActor* Customer)
{
}

void UNI_InventoryInteractionComponent::OnShopFocused_Implementation(bool bFocused, AActor* Customer)
{
}

UNI_InventoryBaseComponent* UNI_InventoryInteractionComponent::ResolveTargetInventory() const
{
	AActor* OwnerActor = GetOwner();
	if (!IsValid(OwnerActor)) return nullptr;

	if (!ShopInventoryComponentName.IsNone())
	{
		TArray<UNI_InventoryBaseComponent*> Components;
		OwnerActor->GetComponents<UNI_InventoryBaseComponent>(Components);
		for (UNI_InventoryBaseComponent* Comp : Components)
		{
			if (IsValid(Comp) && Comp->GetFName() == ShopInventoryComponentName) return Comp;
		}
	}

	if (UNI_InventoryBaseComponent* Resolved = UNI_InventoryStatics::ResolveAutoResolveTargetFor(OwnerActor)) return Resolved;

	TArray<UNI_InventoryBaseComponent*> FallbackComponents;
	OwnerActor->GetComponents<UNI_InventoryBaseComponent>(FallbackComponents);
	for (UNI_InventoryBaseComponent* Comp : FallbackComponents)
	{
		if (IsValid(Comp) && Comp->SupportsExternalInteraction()) return Comp;
	}
	return nullptr;
}

UNI_InventoryBaseComponent* UNI_InventoryInteractionComponent::ResolveInteractorInventory(AActor* Interactor) const
{
	if (!IsValid(Interactor)) return nullptr;
	if (UNI_InventoryBaseComponent* Resolved = UNI_InventoryStatics::ResolveAutoResolveTargetFor(Interactor)) return Resolved;
	return nullptr;
}
