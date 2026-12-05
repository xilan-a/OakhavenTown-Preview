// Copyright @Xilan

#include "Actors/NI_PickupInteractionComponent.h"
#include "Solvers/NI_InventoryStatics.h"

#include "Actors/NI_ItemBaseActor.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_ItemComponent.h"
#include "Data/NI_InventoryItem.h"
#include "Types/NI_ItemManifest.h"
#include "Types/EI_InteractableData.h"
#include "Components/EI_InteractorComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"

UNI_PickupInteractionComponent::UNI_PickupInteractionComponent()
{
	// 业务默认：按下即触发（非长按），避免玩家点一下没反应
	InteractableData.InteractionType = EEI_InteractionType::EIT_Press;
	InteractableData.InteractionDuration = 0.f;

	// 默认显示在 Actor 头顶上方 100cm，避免被 Mesh 遮挡
	SetRelativeLocation(FVector(0.f, 0.f, 100.f));
}

void UNI_PickupInteractionComponent::BeginPlay()
{
	Super::BeginPlay();

	OnInteract.AddUniqueDynamic(this, &UNI_PickupInteractionComponent::HandleInteract);
	OnHoverUpdated.AddUniqueDynamic(this, &UNI_PickupInteractionComponent::HandleHoverUpdated);

	if (UNI_ItemComponent* ItemComponent = ResolveItemComponent())
	{
		ItemComponent->OnItemManifestChanged().RemoveAll(this);
		ItemComponent->OnItemManifestChanged().AddUObject(this, &UNI_PickupInteractionComponent::RefreshDisplayTextFromItem);
	}

	RefreshDisplayTextFromItem();
}

void UNI_PickupInteractionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UNI_ItemComponent* ItemComponent = ResolveItemComponent())
	{
		ItemComponent->OnItemManifestChanged().RemoveAll(this);
	}
	Super::EndPlay(EndPlayReason);
}

void UNI_PickupInteractionComponent::HandleInteract(
	UEI_InteractorComponent* Interactor,
	UEI_InteractableComponent* Interactable,
	bool bIsLocal)
{
	// 只有权威端（bIsLocal=false 代表由服务器 Interact RPC 路径触发）应执行真正的物品入库。
	if (bIsLocal) return;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	AActor* InteractorActor = IsValid(Interactor) ? Interactor->GetOwner() : nullptr;
	if (!IsValid(InteractorActor)) return;

	UNI_ItemComponent* ItemComponent = ResolveItemComponent();
	UNI_InventoryBaseComponent* InventoryComponent = ResolveInventoryComponent(InteractorActor);
	if (!IsValid(ItemComponent) || !IsValid(InventoryComponent)) return;

	// 拾取前记录物品定义，用于通知时定位已入库的 Item 实例。
	const FNI_ItemManifest ManifestBeforePickup = ItemComponent->GetItemManifest();
	const FGameplayTag PickupItemTag = ManifestBeforePickup.GetItemTypeTag();

	// TryAddItem 返回实际入库数量（ChangedQuantity），避免通过 CountAfter-CountBefore 推断带来的
	// "背包满也误报拾取 1" 问题。
	const FNI_InventoryOperationResult PickupResult =
		InventoryComponent->TryAddItem(ItemComponent);

	// 拾取完全失败（ChangedQuantity == 0，典型场景是背包满）不触发任何"拾取成功"回调，
	// 避免蓝图误以为拾取成功：销毁表现、推进任务、播放音效等会错发。
	if (PickupResult.ChangedQuantity <= 0) return;

	if (ANI_ItemBaseActor* ItemActor = Cast<ANI_ItemBaseActor>(GetOwner()))
	{
		ItemActor->OnItemInteracted(InteractorActor);
	}

	// 拾取交互专属通知：HUD 可仅订阅此事件得到"只在拾取交互时弹提示"的语义。
	if (PickupItemTag.IsValid())
	{
		// 查找刚刚入库的 InventoryItem：从所有 Items 里按 Tag 匹配一个（若多个则取最后一个新增）。
		UNI_InventoryItem* PickedItem = nullptr;
		for (UNI_InventoryItem* Item : InventoryComponent->GetAllInventoryItems())
		{
			if (IsValid(Item) && Item->GetItemTypeTag().MatchesTagExact(PickupItemTag))
			{
				PickedItem = Item;
			}
		}

		// 即便暂时找不到 InventoryItem（例如 Lightweight 模式下没有 Item 实例），
		// 仍调用 NotifyItemPickedUp(nullptr, Qty) 让底层走 Tag-based 的 Client RPC 通知。
		InventoryComponent->NotifyItemPickedUp(PickedItem, PickupItemTag, PickupResult.ChangedQuantity);
	}

	OnItemInteracted(InteractorActor);
}

void UNI_PickupInteractionComponent::HandleHoverUpdated(
	bool bIsHovering,
	UEI_InteractorComponent* HoveringInteractor,
	UEI_InteractableComponent* Interactable)
{
	AActor* InteractorActor = IsValid(HoveringInteractor) ? HoveringInteractor->GetOwner() : nullptr;

	const APawn* InteractorPawn = Cast<APawn>(InteractorActor);
	const APlayerController* InteractorPC = InteractorPawn ? Cast<APlayerController>(InteractorPawn->GetController()) : Cast<APlayerController>(InteractorActor);
	const bool bIsLocal = InteractorPC ? InteractorPC->IsLocalController() : (InteractorPawn && InteractorPawn->IsLocallyControlled());
	if (!bIsLocal) return;

	if (GetNetMode() != NM_DedicatedServer)
	{
		if (UNI_HighLightStaticMesh* ItemMesh = ResolveItemMesh())
		{
			const ANI_ItemBaseActor* ItemActor = Cast<ANI_ItemBaseActor>(GetOwner());
			const ENI_ItemQuality Quality = ItemActor ? ItemActor->GetHighlightQuality() : HighlightQuality;
			ItemMesh->SetOverlayMaterial(bIsHovering ? ItemMesh->GetHighlightMaterial(Quality) : nullptr);
		}
	}

	if (ANI_ItemBaseActor* ItemActor = Cast<ANI_ItemBaseActor>(GetOwner()))
	{
		ItemActor->OnItemFocused(bIsHovering, InteractorActor);
	}

	OnItemFocused(bIsHovering, InteractorActor);
}

void UNI_PickupInteractionComponent::OnItemFocused_Implementation(bool bFocused, AActor* Interactor)
{
}

void UNI_PickupInteractionComponent::OnItemInteracted_Implementation(AActor* Interactor)
{
}

UNI_ItemComponent* UNI_PickupInteractionComponent::ResolveItemComponent() const
{
	if (const AActor* Owner = GetOwner()) return Owner->FindComponentByClass<UNI_ItemComponent>();
	return nullptr;
}

UNI_HighLightStaticMesh* UNI_PickupInteractionComponent::ResolveItemMesh() const
{
	if (const ANI_ItemBaseActor* ItemActor = Cast<ANI_ItemBaseActor>(GetOwner())) return ItemActor->GetItemMesh();
	if (const AActor* Owner = GetOwner()) return Owner->FindComponentByClass<UNI_HighLightStaticMesh>();
	return nullptr;
}

UNI_InventoryBaseComponent* UNI_PickupInteractionComponent::ResolveInventoryComponent(AActor* Interactor) const
{
	if (!IsValid(Interactor)) return nullptr;
	if (UNI_InventoryBaseComponent* Resolved = UNI_InventoryStatics::ResolveAutoResolveTargetFor(Interactor)) return Resolved;
	return nullptr;
}

void UNI_PickupInteractionComponent::RefreshDisplayTextFromItem()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return; // DisplayText 通过 InteractableData 复制，客户端不应设置

	if (const UNI_ItemComponent* ItemComponent = ResolveItemComponent())
	{
		const FString& PickupMessage = ItemComponent->GetPickupMessage();
		if (!PickupMessage.IsEmpty() && PickupMessage != TEXT("Pick up something")
			&& !PickupMessage.Equals(TEXT("Placeholder Text"), ESearchCase::IgnoreCase))
		{
			SetDisplayText(PickupMessage);
			return;
		}

		const FText DisplayName = ItemComponent->GetItemManifest().GetDisplayName();
		if (!DisplayName.IsEmpty())
		{
			SetDisplayText(FString::Printf(TEXT("拾取 %s"), *DisplayName.ToString()));
			return;
		}

		if (!PickupMessage.IsEmpty() && !PickupMessage.Equals(TEXT("Placeholder Text"), ESearchCase::IgnoreCase))
		{
			SetDisplayText(PickupMessage);
		}
	}
}
