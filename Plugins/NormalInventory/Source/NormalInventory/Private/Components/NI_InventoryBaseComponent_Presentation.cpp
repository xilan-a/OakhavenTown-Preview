// Copyright @Xilan

#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_InventoryBaseComponentInternal.h"
#include "Actors/NI_PortableContainerActor.h"
#include "Blueprint/UserWidget.h"
#include "Data/NI_InventoryItem.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Solvers/NI_InventoryIconLoader.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Types/NI_ItemFragment.h"
#include "UI/NI_HoverItem.h"
#include "UI/NI_InventoryBaseWidget.h"
#include "UI/NI_InventoryGrid.h"
#include "UI/NI_SpatialInventoryWidget.h"

using namespace NI_InventoryInternal;

APlayerController* UNI_InventoryBaseComponent::ResolveLocalViewingController() const
{
	if (LocalViewingController.IsValid() && LocalViewingController->IsLocalController()) return LocalViewingController.Get();
	if (APlayerController* OwnerPC = ResolvePlayerControllerOwner(); IsValid(OwnerPC) && OwnerPC->IsLocalController()) return OwnerPC;
	return nullptr;
}

void UNI_InventoryBaseComponent::EnsureInventoryMenuForViewer(
	APlayerController* ViewerController)
{
	if (!IsValid(ViewerController) || !ViewerController->IsLocalController()) return;
	if (GetNetMode() == NM_DedicatedServer) return;

	LocalViewingController = ViewerController;
	if (IsValid(InventoryMenu)) return;

	TSubclassOf<UNI_InventoryBaseWidget> ResolvedMenuClass = InventoryMenuClass;
	if (!ResolvedMenuClass)
	{
		// P2-12: 统一从 UNI_DeveloperSettings 解析回退控件类，彻底消除硬编码 LoadClass 路径
		const FNI_FeatureConfig& Config = UNI_DeveloperSettings::GetActiveConfig();
		TSoftClassPtr<UUserWidget> FallbackSoftClass;
		if (bIsShopInventory)
		{
			FallbackSoftClass = Config.DefaultShopInventoryMenuClass;
		}
		else if (bAllowExternalInteraction)
		{
			FallbackSoftClass = Config.DefaultChestInventoryMenuClass;
		}
		if (FallbackSoftClass.IsNull())
		{
			FallbackSoftClass = Config.DefaultSpatialInventoryMenuClass;
		}
		if (!FallbackSoftClass.IsNull())
		{
			if (UClass* LoadedClass = FallbackSoftClass.LoadSynchronous();
				IsValid(LoadedClass) && LoadedClass->IsChildOf(UNI_InventoryBaseWidget::StaticClass()))
			{
				ResolvedMenuClass = LoadedClass;
			}
		}
	}

	if (!ResolvedMenuClass) return;

	InventoryMenu = CreateWidget<UNI_InventoryBaseWidget>(ViewerController, ResolvedMenuClass);
	if (!IsValid(InventoryMenu)) return;

	InventoryMenu->SetDisplayedInventoryComponent(this);
	UNI_InventoryBaseComponent* ViewerInventory = UNI_InventoryStatics::ResolveAutoResolveTargetFor(ViewerController);
	InventoryMenu->SetInteractionControllerInventory(IsValid(ViewerInventory) ? ViewerInventory : this);
	InventoryMenu->AddToViewport(10);
	InventoryMenu->SetVisibility(ESlateVisibility::Hidden);
	BindHotbarGridCallbacks();
}

void UNI_InventoryBaseComponent::ConstructInventory()
{
	if (GetNetMode() == NM_DedicatedServer) return;

	APlayerController* LocalPC = ResolveLocalViewingController();
	if (!IsValid(LocalPC)) return;

	EnsureInventoryMenuForViewer(LocalPC);
}

void UNI_InventoryBaseComponent::OpenInventoryMenu()
{
	APlayerController* ViewerController = ResolveLocalViewingController();
	if (!IsValid(ViewerController)) return;

	EnsureInventoryMenuForViewer(ViewerController);
	if (!IsValid(InventoryMenu)) return;

	InventoryMenu->SetDisplayedInventoryComponent(this);
	UNI_InventoryBaseComponent* ViewerInventory = UNI_InventoryStatics::ResolveAutoResolveTargetFor(ViewerController);
	InventoryMenu->SetInteractionControllerInventory(IsValid(ViewerInventory) ? ViewerInventory : this);

	bInventoryMenuOpen = true;
	InventoryMenu->SetVisibility(InventoryMenu->GetOpenVisibility());

	SetInteractionPromptSuppressedForInventoryMenu(
		ViewerController,
		FName(*FString::Printf(TEXT("NIInventoryMenu_%s"), *GetPathName())),
		true);

	FInputModeGameAndUI InputMode;
	InputMode.SetWidgetToFocus(InventoryMenu->TakeWidget());
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	ViewerController->SetInputMode(InputMode);
	ViewerController->SetShowMouseCursor(true);

	OnInventoryMenuToggled.Broadcast(true);
}

void UNI_InventoryBaseComponent::CloseInventoryMenu()
{
	const bool bWasOpen = bInventoryMenuOpen;
	bInventoryMenuOpen = false;
	ClearLocalDrag(true);

	if (IsValid(InventoryMenu))
	{
		InventoryMenu->SetVisibility(ESlateVisibility::Hidden);
	}

	APlayerController* ViewerController = ResolveLocalViewingController();
	if (IsValid(ViewerController))
	{
		SetInteractionPromptSuppressedForInventoryMenu(
			ViewerController,
			FName(*FString::Printf(TEXT("NIInventoryMenu_%s"), *GetPathName())),
			false);

		UNI_InventoryBaseComponent* ViewerInventory = UNI_InventoryStatics::ResolveAutoResolveTargetFor(ViewerController);
		UNI_InventoryBaseComponent* InteractionTargetInventory = IsValid(ViewerInventory)
			? ViewerInventory->GetActiveInteractionTargetInventory()
			: GetActiveInteractionTargetInventory();

		// P0-04: 精准定位真正仍开启的同级菜单组件，杜绝 ViewerInventory == nullptr 空指针崩溃与焦点错指
		UNI_InventoryBaseComponent* OpenSibling = nullptr;
		if (IsValid(ViewerInventory) && ViewerInventory != this && ViewerInventory->IsMenuOpen())
		{
			OpenSibling = ViewerInventory;
		}
		else if (IsValid(InteractionTargetInventory) && InteractionTargetInventory != this && InteractionTargetInventory->IsMenuOpen())
		{
			OpenSibling = InteractionTargetInventory;
		}

		if (IsValid(OpenSibling) && IsValid(OpenSibling->GetInventoryMenu()))
		{
			FInputModeGameAndUI InputMode;
			InputMode.SetWidgetToFocus(OpenSibling->GetInventoryMenu()->TakeWidget());
			InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			ViewerController->SetInputMode(InputMode);
			ViewerController->SetShowMouseCursor(true);
		}
		else
		{
			FInputModeGameOnly InputMode;
			ViewerController->SetInputMode(InputMode);
			ViewerController->SetShowMouseCursor(false);
		}
	}

	if (bWasOpen)
	{
		OnInventoryMenuToggled.Broadcast(false);
	}
}

void UNI_InventoryBaseComponent::ResetCachedInventoryMenuForModeChange()
{
	if (bInventoryMenuOpen) CloseInventoryMenu();

	if (BoundHotbarGrid.IsValid())
	{
		BoundHotbarGrid->OnGridSlotUpdated.RemoveDynamic(
			this, &UNI_InventoryBaseComponent::HandleHotbarGridSlotUpdated);
		BoundHotbarGrid.Reset();
	}

	if (IsValid(InventoryMenu))
	{
		InventoryMenu->RemoveFromParent();
		InventoryMenu = nullptr;
	}
}

void UNI_InventoryBaseComponent::OpenInventoryMenuForViewer(
	APlayerController* ViewerController)
{
	if (!IsValid(ViewerController)) return;

	LocalViewingController = ViewerController;
	OpenInventoryMenu();
}

void UNI_InventoryBaseComponent::CloseInventoryMenuForViewer()
{
	CloseInventoryMenu();
	if (bAllowExternalInteraction || !IsValid(ResolvePlayerControllerOwner()))
	{
		LocalViewingController.Reset();
	}
	if (HasActiveInventoryInteraction() || IsValid(ActivePortableContainerActor))
	{
		EndInventoryInteraction();
	}
}

void UNI_InventoryBaseComponent::ToggleInventoryMenu()
{
	if (bInventoryMenuOpen)
	{
		CloseInventoryMenuForViewer();
	}
	else
	{
		OpenInventoryMenu();
	}
}

void UNI_InventoryBaseComponent::SetSelectedHotbarIndex(int32 NewIndex)
{
	const int32 EffectiveSlotCount = ResolveHotbarSlotCount();
	if (EffectiveSlotCount <= 0) return;

	const int32 ClampedIndex = FMath::Clamp(NewIndex, 0, EffectiveSlotCount - 1);
	if (SelectedHotbarIndex == ClampedIndex) return;

	SelectedHotbarIndex = ClampedIndex;
	if (HasInventoryAuthority())
	{
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, SelectedHotbarIndex, this);
		ForceInventoryReplicationUpdate(this);
	}
	else
	{
		Server_SetSelectedHotbarIndex(ClampedIndex);
	}

	BroadcastSelectedHotbarItemChanged();
}

void UNI_InventoryBaseComponent::CycleSelectedHotbarIndex(int32 Direction)
{
	if (Direction == 0) return;

	const int32 EffectiveSlotCount = ResolveHotbarSlotCount();
	if (EffectiveSlotCount <= 0) return;

	const int32 Step = (Direction > 0) ? 1 : -1;
	const int32 NextIndex = (SelectedHotbarIndex + Step + EffectiveSlotCount) % EffectiveSlotCount;
	SetSelectedHotbarIndex(NextIndex);
}

bool UNI_InventoryBaseComponent::Server_SetSelectedHotbarIndex_Validate(int32 NewIndex)
{
	return NewIndex >= 0 && NewIndex < 64;
}

void UNI_InventoryBaseComponent::Server_SetSelectedHotbarIndex_Implementation(int32 NewIndex)
{
	if (!ValidatePlayerOwnedServerRpcCaller()) return;
	if (!CheckServerRpcRateLimit(false)) return;

	const int32 EffectiveSlotCount = ResolveHotbarSlotCount();
	if (EffectiveSlotCount <= 0) return;

	const int32 ClampedIndex = FMath::Clamp(NewIndex, 0, EffectiveSlotCount - 1);
	if (SelectedHotbarIndex == ClampedIndex) return;

	SelectedHotbarIndex = ClampedIndex;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, SelectedHotbarIndex, this);
	ForceInventoryReplicationUpdate(this);
	BroadcastSelectedHotbarItemChanged();
}

UNI_InventoryItem* UNI_InventoryBaseComponent::GetSelectedHotbarItem() const
{
	const int32 EffectiveSlotCount = ResolveHotbarSlotCount();
	if (SelectedHotbarIndex < 0 || SelectedHotbarIndex >= EffectiveSlotCount) return nullptr;

	// P2-31: 统一通过 GetEffectiveSlotState 读取快捷栏物品，使客户端预测视图与组件口径一致
	UNI_InventoryItem* EffectiveItem = nullptr;
	int32 EffectiveStack = 0;
	if (GetEffectiveSlotState(SelectedHotbarIndex, EffectiveItem, EffectiveStack)) return EffectiveItem;
	return nullptr;
}

int32 UNI_InventoryBaseComponent::GetHotbarSlotCount() const
{
	return ResolveHotbarSlotCount();
}

int32 UNI_InventoryBaseComponent::GetMaxHotbarSlotCount() const
{
	return FMath::Clamp(MaxHotbarSlotCount, 1, 9);
}

void UNI_InventoryBaseComponent::SetHotbarSlotCount(int32 NewSlotCount)
{
	if (!HasInventoryAuthority()) return;

	SetHotbarSlotCountInternal(NewSlotCount);
}

void UNI_InventoryBaseComponent::AddHotbarSlots(int32 Delta)
{
	if (!HasInventoryAuthority() || Delta == 0) return;

	SetHotbarSlotCountInternal(HotbarSlotCount + Delta);
}

void UNI_InventoryBaseComponent::SetHotbarSlotCountInternal(int32 NewSlotCount)
{
	const int32 ClampedCount = ClampHotbarSlotCount(NewSlotCount);
	if (HotbarSlotCount == ClampedCount) return;

	HotbarSlotCount = ClampedCount;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, HotbarSlotCount, this);

	if (SelectedHotbarIndex >= HotbarSlotCount)
	{
		SelectedHotbarIndex = FMath::Max(0, HotbarSlotCount - 1);
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, SelectedHotbarIndex, this);
	}

	IncrementServerRevision();
	ForceInventoryReplicationUpdate(this);
	BroadcastHotbarSlotCountChanged();
	BroadcastSelectedHotbarItemChanged();
}

void UNI_InventoryBaseComponent::HandleHotbarGridSlotUpdated(int32 SlotIndex)
{
	if (SlotIndex == SelectedHotbarIndex)
	{
		BroadcastSelectedHotbarItemChanged();
	}
}

FGameplayTag UNI_InventoryBaseComponent::ResolveSelectedHotbarItemTag() const
{
	const UNI_InventoryItem* SelectedItem = GetSelectedHotbarItem();
	return IsValid(SelectedItem) ? SelectedItem->GetItemTypeTag() : FGameplayTag::EmptyTag;
}

UNI_InventoryGrid* UNI_InventoryBaseComponent::ResolveHotbarGrid() const
{
	if (const UNI_SpatialInventoryWidget* SpatialMenu = Cast<UNI_SpatialInventoryWidget>(InventoryMenu)) return SpatialMenu->GetHotbarSourceGrid();
	return nullptr;
}

int32 UNI_InventoryBaseComponent::ResolveHotbarSlotCount() const
{
	// P2-09: 快捷栏槽位数上限始终钳制不超过当前有效背包槽位数
	return FMath::Clamp(HotbarSlotCount, 1, FMath::Min(GetMaxHotbarSlotCount(), GetInventorySlotCount()));
}

int32 UNI_InventoryBaseComponent::ClampHotbarSlotCount(int32 DesiredSlotCount) const
{
	return FMath::Clamp(DesiredSlotCount, 1, FMath::Min(GetMaxHotbarSlotCount(), GetInventorySlotCount()));
}

void UNI_InventoryBaseComponent::BindHotbarGridCallbacks()
{
	UNI_InventoryGrid* NewGrid = ResolveHotbarGrid();
	if (BoundHotbarGrid.Get() == NewGrid) return;

	if (BoundHotbarGrid.IsValid())
	{
		BoundHotbarGrid->OnGridSlotUpdated.RemoveDynamic(
			this, &UNI_InventoryBaseComponent::HandleHotbarGridSlotUpdated);
	}

	BoundHotbarGrid = NewGrid;
	if (BoundHotbarGrid.IsValid())
	{
		BoundHotbarGrid->OnGridSlotUpdated.AddUniqueDynamic(
			this, &UNI_InventoryBaseComponent::HandleHotbarGridSlotUpdated);
	}
}

void UNI_InventoryBaseComponent::BroadcastSelectedHotbarItemChanged()
{
	OnSelectedHotbarItemChanged.Broadcast(SelectedHotbarIndex, GetSelectedHotbarItem());
}

void UNI_InventoryBaseComponent::BroadcastHotbarSlotCountChanged()
{
	OnHotbarSlotCountChanged.Broadcast(ResolveHotbarSlotCount());
}

void UNI_InventoryBaseComponent::BroadcastInventorySlotCountChanged()
{
	OnInventorySlotCountChanged.Broadcast(GetInventorySlotCount());
}

void UNI_InventoryBaseComponent::BroadcastItemAdded(UNI_InventoryItem* Item)
{
	// P1-09: 移除 NM_DedicatedServer 屏蔽，保证专用服务器业务监听者同样收到物品事件
	if (bSuppressItemChangeEvents || !IsValid(Item)) return;

	OnItemAdded.Broadcast(Item);
}

void UNI_InventoryBaseComponent::BroadcastItemRemoved(UNI_InventoryItem* Item)
{
	if (bSuppressItemChangeEvents || !IsValid(Item)) return;

	OnItemRemoved.Broadcast(Item);
}

void UNI_InventoryBaseComponent::BroadcastStackChanged(UNI_InventoryItem* Item)
{
	if (bSuppressItemChangeEvents || !IsValid(Item)) return;

	OnStackChange.Broadcast(Item);
}

void UNI_InventoryBaseComponent::BroadcastInventoryViewChanged()
{
	// P2-08: 批量事件抑制或事务批处理期间合并视图刷新，杜绝整理与跨容器事务中间态刷新风暴
	if (bSuppressItemChangeEvents) return;
	if (TransactionDepth > 0)
	{
		bTransactionViewChanged = true;
		return;
	}

	OnInventoryViewChanged.Broadcast();
}

void UNI_InventoryBaseComponent::NotifyItemPickedUp(
	UNI_InventoryItem* Item, FGameplayTag PickupTag, int32 PickedQuantity)
{
	if (PickedQuantity <= 0) return;

	const FGameplayTag ResolvedTag = PickupTag.IsValid()
		? PickupTag
		: (IsValid(Item) ? Item->GetItemTypeTag() : FGameplayTag::EmptyTag);

	// P1-09: 兼容 ListenServer 远端客户端与 DedicatedServer —— 远端玩家走 Client RPC，本地玩家直接广播
	if (HasInventoryAuthority())
	{
		APlayerController* OwnerPC = ResolvePlayerControllerOwner();
		if (IsValid(OwnerPC) && !OwnerPC->IsLocalController())
		{
			if (ResolvedTag.IsValid())
			{
				Client_NotifyItemPickedUp(ResolvedTag, PickedQuantity);
			}
			return;
		}
		if (GetNetMode() == NM_DedicatedServer && IsValid(OwnerPC))
		{
			if (ResolvedTag.IsValid())
			{
				Client_NotifyItemPickedUp(ResolvedTag, PickedQuantity);
			}
			return;
		}
	}

	OnItemPickedUp.Broadcast(Item, PickedQuantity);
}

void UNI_InventoryBaseComponent::Client_NotifyItemPickedUp_Implementation(
	FGameplayTag ItemTag, int32 PickedQuantity)
{
	if (PickedQuantity <= 0) return;

	UNI_InventoryItem* MatchedItem = nullptr;
	if (StorageMode == ENI_InventoryStorageMode::Itemized && ItemTag.IsValid())
	{
		MatchedItem = InventoryList.FindFirstItemByType(ItemTag);
	}
	OnItemPickedUp.Broadcast(MatchedItem, PickedQuantity);
}

void UNI_InventoryBaseComponent::NotifyNoRoom()
{
	// P1-09: 区分本地控制器与远端客户端，确保 ListenServer 远端客户端也能收到满包提示
	if (HasInventoryAuthority())
	{
		APlayerController* OwnerPC = ResolvePlayerControllerOwner();
		if (IsValid(OwnerPC) && (!OwnerPC->IsLocalController() || GetNetMode() == NM_DedicatedServer))
		{
			Client_NoRoomInInventory();
			return;
		}
	}

	NoRoomInInventory.Broadcast();
}

void UNI_InventoryBaseComponent::Client_NoRoomInInventory_Implementation()
{
	NoRoomInInventory.Broadcast();
}

bool UNI_InventoryBaseComponent::BeginLocalDrag(
	UNI_InventoryBaseComponent* SourceInventory, UNI_InventoryItem* Item,
	int32 SourceSlotIndex, int32 StackCount,
	TSubclassOf<UNI_HoverItem> HoverWidgetClass, float TileSize)
{
	if (!IsValid(SourceInventory) || !IsValid(Item) || StackCount <= 0) return false;
	if (!SourceInventory->IsSlotIndexActive(SourceSlotIndex)) return false;

	ResetLocalDragInternal(true, false);

	LocalDragState.SourceInventory = SourceInventory;
	LocalDragState.Item = Item;
	LocalDragState.SourceSlotIndex = SourceSlotIndex;
	LocalDragState.StackCount = StackCount;
	LocalDragState.bStartedFromMouseDown = false;
	LocalDragState.bCommitPending = false;

	if (HoverWidgetClass)
	{
		if (APlayerController* LocalPC = ResolveLocalViewingController(); IsValid(LocalPC))
		{
			LocalDragHoverWidget = CreateWidget<UNI_HoverItem>(LocalPC, HoverWidgetClass);
			if (IsValid(LocalDragHoverWidget))
			{
				const float ResolvedSize = TileSize > 0.0f ? TileSize : 64.0f;
				const bool bStackable = Item->IsStackable();
				LocalDragHoverWidget->SetInventoryItem(Item);
				LocalDragHoverWidget->SetPreviousGridIndex(SourceSlotIndex);
				LocalDragHoverWidget->SetIsStackable(bStackable);
				LocalDragHoverWidget->UpdateStackCount(bStackable ? StackCount : 0);
				LocalDragHoverWidget->SetDesiredIconSize(ResolvedSize);

				const FNI_ImageFragment* ImageFrag = Item->GetItemManifest().GetFragment<FNI_ImageFragment>();
				NI_InventoryIconLoader::ApplyIconBrushAsync(
					LocalDragHoverWidget.Get(), ImageFrag, FVector2D(ResolvedSize, ResolvedSize));

				LocalDragHoverWidget->ApplyGhostVisualStyle();
				LocalDragHoverWidget->AddToViewport(200);
				LocalDragHoverWidget->SetAlignmentInViewport(FVector2D(0.5f, 0.5f));
				LocalDragHoverWidget->SetDesiredSizeInViewport(FVector2D(ResolvedSize, ResolvedSize));
				LocalDragHoverWidget->UpdateCursorPosition();
			}
		}
	}

	OnLocalDragStateChanged.Broadcast(true);
	return true;
}

bool UNI_InventoryBaseComponent::BeginLocalDragFromEquipment(
	const FGameplayTag& EquipmentSlotTag,
	const FNI_ItemManifest& EquippedManifest,
	TSubclassOf<UNI_HoverItem> HoverWidgetClass, float TileSize)
{
	if (!EquipmentSlotTag.IsValid() || !EquippedManifest.GetItemTypeTag().IsValid()) return false;

	ResetLocalDragInternal(true, false);

	LocalDragState.SourceInventory = this;
	LocalDragState.SourceSlotIndex = INDEX_NONE;
	LocalDragState.StackCount = FMath::Max(1, EquippedManifest.GetTotalStackCount());
	LocalDragState.SourceEquipmentSlotTag = EquipmentSlotTag;
	LocalDragState.SourceEquipmentManifest = EquippedManifest;
	LocalDragState.bStartedFromMouseDown = false;
	LocalDragState.bCommitPending = false;

	if (HoverWidgetClass)
	{
		if (APlayerController* LocalPC = ResolveLocalViewingController(); IsValid(LocalPC))
		{
			LocalDragHoverWidget = CreateWidget<UNI_HoverItem>(LocalPC, HoverWidgetClass);
			if (IsValid(LocalDragHoverWidget))
			{
				const float ResolvedSize = TileSize > 0.0f ? TileSize : 64.0f;
				LocalDragHoverWidget->SetInventoryItem(nullptr);
				LocalDragHoverWidget->SetPreviousGridIndex(INDEX_NONE);
				LocalDragHoverWidget->SetIsStackable(false);
				LocalDragHoverWidget->UpdateStackCount(0);
				LocalDragHoverWidget->SetDesiredIconSize(ResolvedSize);

				const FNI_ImageFragment* ImageFrag = EquippedManifest.GetFragment<FNI_ImageFragment>();
				NI_InventoryIconLoader::ApplyIconBrushAsync(
					LocalDragHoverWidget.Get(), ImageFrag, FVector2D(ResolvedSize, ResolvedSize));

				LocalDragHoverWidget->ApplyGhostVisualStyle();
				LocalDragHoverWidget->AddToViewport(200);
				LocalDragHoverWidget->SetAlignmentInViewport(FVector2D(0.5f, 0.5f));
				LocalDragHoverWidget->SetDesiredSizeInViewport(FVector2D(ResolvedSize, ResolvedSize));
				LocalDragHoverWidget->UpdateCursorPosition();
			}
		}
	}

	OnLocalDragStateChanged.Broadcast(true);
	return true;
}

void UNI_InventoryBaseComponent::SetLocalDragStartScreenPosition(const FVector2D& ScreenPosition)
{
	if (!HasLocalDragItem()) return;
	LocalDragState.DragStartScreenPosition = ScreenPosition;
	LocalDragState.bStartedFromMouseDown = true;
}

bool UNI_InventoryBaseComponent::ShouldCommitLocalDragOnMouseUp(
	const FVector2D& CurrentScreenPosition,
	const UNI_InventoryBaseComponent* TargetInventory, int32 TargetSlotIndex,
	const FGameplayTag& TargetEquipmentSlotTag) const
{
	if (!HasLocalDragItem() || !LocalDragState.bStartedFromMouseDown) return false;

	if (IsLocalDragFromEquipment())
	{
		const bool bSameEquipmentSlot = TargetEquipmentSlotTag.IsValid() &&
			LocalDragState.SourceEquipmentSlotTag.MatchesTagExact(TargetEquipmentSlotTag);
		if (bSameEquipmentSlot) return false;

		if (IsValid(TargetInventory) && TargetSlotIndex != INDEX_NONE) return true;
		if (TargetEquipmentSlotTag.IsValid()) return true;
		return FVector2D::DistSquared(CurrentScreenPosition, LocalDragState.DragStartScreenPosition) >= FMath::Square(12.0f);
	}

	if (TargetEquipmentSlotTag.IsValid()) return true;

	const bool bSameSourceSlot = (TargetInventory == LocalDragState.SourceInventory.Get()) &&
		(TargetSlotIndex == LocalDragState.SourceSlotIndex);
	if (bSameSourceSlot) return false;

	if (IsValid(TargetInventory) && TargetSlotIndex != INDEX_NONE) return true;

	return FVector2D::DistSquared(CurrentScreenPosition, LocalDragState.DragStartScreenPosition) >= FMath::Square(12.0f);
}

void UNI_InventoryBaseComponent::ClearLocalDrag(bool bForce)
{
	ResetLocalDragInternal(bForce, true);
}

void UNI_InventoryBaseComponent::ResetLocalDragInternal(bool bForce, bool bBroadcastDragState)
{
	if (!bForce && LocalDragState.bCommitPending) return;

	const bool bHadDrag = HasLocalDragItem() || IsValid(LocalDragHoverWidget);
	LocalDragState = FNI_LocalDragState();

	if (IsValid(LocalDragHoverWidget))
	{
		LocalDragHoverWidget->RemoveFromParent();
		LocalDragHoverWidget = nullptr;
	}

	if (bBroadcastDragState && bHadDrag)
	{
		OnLocalDragStateChanged.Broadcast(false);
	}
}

bool UNI_InventoryBaseComponent::HasLocalDragItem() const
{
	if (IsLocalDragFromEquipment()) return true;
	return LocalDragState.SourceInventory.IsValid() &&
		LocalDragState.Item.IsValid() &&
		LocalDragState.SourceSlotIndex != INDEX_NONE &&
		LocalDragState.StackCount > 0;
}

bool UNI_InventoryBaseComponent::IsLocalDragFromEquipment() const
{
	return LocalDragState.SourceEquipmentSlotTag.IsValid() &&
		LocalDragState.SourceEquipmentManifest.GetItemTypeTag().IsValid();
}

FGameplayTag UNI_InventoryBaseComponent::GetLocalDragSourceEquipmentSlotTag() const
{
	return LocalDragState.SourceEquipmentSlotTag;
}

const FNI_ItemManifest& UNI_InventoryBaseComponent::GetLocalDragSourceEquipmentManifest() const
{
	return LocalDragState.SourceEquipmentManifest;
}

UNI_InventoryItem* UNI_InventoryBaseComponent::GetLocalDragItem() const
{
	return LocalDragState.Item.Get();
}

UNI_InventoryBaseComponent* UNI_InventoryBaseComponent::GetLocalDragSourceInventory() const
{
	return LocalDragState.SourceInventory.Get();
}

int32 UNI_InventoryBaseComponent::GetLocalDragSourceSlotIndex() const
{
	return LocalDragState.SourceSlotIndex;
}

int32 UNI_InventoryBaseComponent::GetLocalDragStackCount() const
{
	return LocalDragState.StackCount;
}

UNI_HoverItem* UNI_InventoryBaseComponent::GetLocalDragHoverWidget() const
{
	return LocalDragHoverWidget;
}

bool UNI_InventoryBaseComponent::CommitLocalDragToInventory(
	UNI_InventoryBaseComponent* TargetInventory, int32 TargetSlotIndex)
{
	if (!HasLocalDragItem() || !IsValid(TargetInventory)) return false;

	if (IsLocalDragFromEquipment())
	{
		if (TargetInventory->IsShopInventory())
		{
			ClearLocalDrag(true);
			return false;
		}

		FNI_InventoryCommand UnequipCmd;
		UnequipCmd.CommandType = ENI_InventoryCommandType::Unequip;
		UnequipCmd.SourceSide = ENI_InventoryInteractionSide::Player;
		UnequipCmd.TargetSide = ResolveInteractionSide(TargetInventory);
		UnequipCmd.SourceInventoryId = GetResolvedInventoryPersistentId();
		UnequipCmd.TargetInventoryId = TargetInventory->GetResolvedInventoryPersistentId();
		UnequipCmd.TargetInventory = TargetInventory;
		UnequipCmd.TargetSlotIndex = TargetSlotIndex;
		UnequipCmd.EquipmentSlotTag = LocalDragState.SourceEquipmentSlotTag;
		UnequipCmd.TargetInstanceId = LocalDragState.SourceEquipmentManifest.GetInstanceId();
		UnequipCmd.Quantity = 1;

		LocalDragState.bCommitPending = true;
		const bool bSubmitted = SubmitInventoryCommand(UnequipCmd);
		LocalDragState.bCommitPending = false;
		ClearLocalDrag(true);
		return bSubmitted;
	}

	UNI_InventoryBaseComponent* SourceInventory = LocalDragState.SourceInventory.Get();
	UNI_InventoryItem* DraggedItem = LocalDragState.Item.Get();
	const int32 SourceSlotIndex = LocalDragState.SourceSlotIndex;
	const int32 DragStackCount = LocalDragState.StackCount;
	if (!IsValid(SourceInventory) || !IsValid(DraggedItem))
	{
		ClearLocalDrag(true);
		return false;
	}

	if (SourceInventory == TargetInventory && SourceSlotIndex == TargetSlotIndex)
	{
		ClearLocalDrag(true);
		return true;
	}

	if (SourceInventory->IsShopInventory() && TargetInventory->IsShopInventory())
	{
		ClearLocalDrag(true);
		return false;
	}

	FNI_InventoryCommand Command;
	if (SourceInventory->IsShopInventory())
	{
		Command.CommandType = ENI_InventoryCommandType::Buy;
	}
	else if (TargetInventory->IsShopInventory())
	{
		Command.CommandType = ENI_InventoryCommandType::Sell;
	}
	else
	{
		UNI_InventoryItem* EffectiveSource = nullptr;
		int32 EffectiveSourceCount = 0;
		SourceInventory->GetEffectiveSlotState(SourceSlotIndex, EffectiveSource, EffectiveSourceCount);
		const bool bIsPartial = (DragStackCount < EffectiveSourceCount);
		Command.CommandType = bIsPartial ? ENI_InventoryCommandType::Split : ENI_InventoryCommandType::Move;
	}

	Command.SourceSide = ResolveInteractionSide(SourceInventory);
	Command.TargetSide = ResolveInteractionSide(TargetInventory);
	Command.SourceInventoryId = SourceInventory->GetResolvedInventoryPersistentId();
	Command.TargetInventoryId = TargetInventory->GetResolvedInventoryPersistentId();
	Command.TargetInventory = TargetInventory;
	Command.SourceSlotIndex = SourceSlotIndex;
	Command.TargetSlotIndex = TargetSlotIndex;
	Command.Quantity = DragStackCount;
	Command.TargetInstanceId = DraggedItem->GetItemInstanceId();

	LocalDragState.bCommitPending = true;
	const bool bSubmitted = SubmitInventoryCommand(Command);
	LocalDragState.bCommitPending = false;
	ClearLocalDrag(true);
	return bSubmitted;
}

bool UNI_InventoryBaseComponent::CommitLocalDragToEquipment(
	const FGameplayTag& TargetEquipmentSlotTag)
{
	if (!HasLocalDragItem() || !TargetEquipmentSlotTag.IsValid()) return false;

	if (IsLocalDragFromEquipment())
	{
		const bool bSameSlot = LocalDragState.SourceEquipmentSlotTag.MatchesTagExact(TargetEquipmentSlotTag);
		ClearLocalDrag(true);
		return bSameSlot;
	}

	UNI_InventoryBaseComponent* SourceInventory = LocalDragState.SourceInventory.Get();
	if (!IsValid(SourceInventory)) SourceInventory = this;
	if (SourceInventory->IsShopInventory())
	{
		ClearLocalDrag(true);
		return false;
	}

	UNI_InventoryItem* DragItem = LocalDragState.Item.Get();
	if (!IsValid(DragItem))
	{
		ClearLocalDrag(true);
		return false;
	}

	FNI_InventoryCommand EquipCmd;
	EquipCmd.CommandType = ENI_InventoryCommandType::Equip;
	EquipCmd.SourceSide = (SourceInventory == this)
		? ENI_InventoryInteractionSide::Player
		: ENI_InventoryInteractionSide::Target;
	EquipCmd.TargetSide = ENI_InventoryInteractionSide::Player;
	EquipCmd.TargetInstanceId = DragItem->GetItemInstanceId();
	EquipCmd.SourceSlotIndex = LocalDragState.SourceSlotIndex;
	EquipCmd.EquipmentSlotTag = TargetEquipmentSlotTag;
	EquipCmd.SourceInventoryId = SourceInventory->GetResolvedInventoryPersistentId();
	EquipCmd.TargetInventoryId = GetResolvedInventoryPersistentId();
	EquipCmd.TargetInventory = this;
	EquipCmd.Quantity = 1;

	LocalDragState.bCommitPending = true;
	const bool bSubmitted = SubmitInventoryCommand(EquipCmd);
	LocalDragState.bCommitPending = false;
	if (bSubmitted)
	{
		ClearLocalDrag(true);
	}
	return bSubmitted;
}

bool UNI_InventoryBaseComponent::DropLocalDragToWorld()
{
	if (!HasLocalDragItem()) return false;
	if (IsLocalDragFromEquipment())
	{
		ClearLocalDrag(true);
		return false;
	}

	UNI_InventoryBaseComponent* SourceInventory = LocalDragState.SourceInventory.Get();
	const int32 SourceSlotIndex = LocalDragState.SourceSlotIndex;
	const int32 DragStackCount = LocalDragState.StackCount;
	if (!IsValid(SourceInventory) || SourceInventory->IsShopInventory()) return false;

	LocalDragState.bCommitPending = true;
	const bool bSubmitted = RequestDropItemFromInventory(SourceInventory, SourceSlotIndex, DragStackCount);
	LocalDragState.bCommitPending = false;
	if (bSubmitted)
	{
		ClearLocalDrag(true);
	}
	return bSubmitted;
}
