// Copyright @Xilan


#include "UI/NI_InventoryGrid.h"
#include "UI/NI_InventorySlot.h"
#include "Solvers/NI_WidgetUtils.h"
#include "UI/NI_SlottedItems.h"
#include "Components/CanvasPanel.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/CanvasPanelSlot.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Data/NI_InventoryItem.h"
#include "Components/NI_ItemComponent.h"
#include "Types/NI_ItemManifest.h"
#include "Types/NI_ItemFragment.h"
#include "Types/NI_GameplayTags.h"
#include "UI/NI_HoverItem.h"
#include "UI/NI_ItemPopUp.h"
#include "UI/NI_InventoryBaseWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/BorderSlot.h"
#include "Components/ContentWidget.h"
#include "Components/PanelWidget.h"
#include "Components/PanelSlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/SlateWrapperTypes.h"
#include "Components/UniformGridSlot.h"
#include "Components/OverlaySlot.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBoxSlot.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Solvers/NI_InventoryIconLoader.h"

void UNI_InventoryGrid::BindDelegates()
{
	if (InventoryComponent.IsValid())
	{
		InventoryComponent->OnInventoryViewChanged.AddUniqueDynamic(
			this, &UNI_InventoryGrid::HandleInventoryViewChanged);
		InventoryComponent->OnInventoryMenuToggled.AddUniqueDynamic(
			this, &UNI_InventoryGrid::OnInventoryMenuToggled);
	}
	RefreshLocalDragBinding();
	RefreshBuyerMoneyBinding();
	RefreshTransactionFeedbackBinding();
	bDelegatesBound = true;
}

void UNI_InventoryGrid::UnbindDelegates()
{
	UnbindLocalDragDelegate();
	UnbindBuyerMoneyDelegate();
	UnbindTransactionFeedbackDelegate();
	if (InventoryComponent.IsValid())
	{
		InventoryComponent->OnInventoryViewChanged.RemoveDynamic(
			this, &UNI_InventoryGrid::HandleInventoryViewChanged);
		InventoryComponent->OnInventoryMenuToggled.RemoveDynamic(
			this, &UNI_InventoryGrid::OnInventoryMenuToggled);
	}
	bDelegatesBound = false;
}

void UNI_InventoryGrid::SetDisplayedInventoryComponent(
	UNI_InventoryBaseComponent* InInventory)
{
	if (InventoryComponent.Get() == InInventory && bDelegatesBound)
	{
		RefreshLocalDragBinding();
		RefreshBuyerMoneyBinding();
		RefreshTransactionFeedbackBinding();
		RefreshInventoryView();
		return;
	}

	UnbindDelegates();
	InventoryComponent = InInventory;
	BindDelegates();
	RefreshInventoryView();
}

void UNI_InventoryGrid::SetInteractionControllerInventory(
	UNI_InventoryBaseComponent* InInventory)
{
	InteractionControllerInventory = InInventory;
	RefreshLocalDragBinding();
	RefreshBuyerMoneyBinding();
	RefreshTransactionFeedbackBinding();
	RefreshSlotFilterVisuals();
}

void UNI_InventoryGrid::SetInventoryOwnerWidget(
	UNI_InventoryBaseWidget* InWidget)
{
	OwningInventoryWidget = InWidget;
}

bool UNI_InventoryGrid::HasHoverItem() const
{
	return HasActiveDrag();
}

bool UNI_InventoryGrid::HasActiveDrag() const
{
	if (const UNI_InventoryBaseComponent* DragController = GetDragControllerInventory()) return DragController->HasLocalDragItem();
	return false;
}

UNI_HoverItem* UNI_InventoryGrid::GetActiveHoverItem() const
{
	if (const UNI_InventoryBaseComponent* DragController = GetDragControllerInventory()) return DragController->GetLocalDragHoverWidget();
	return nullptr;
}

UNI_InventoryBaseComponent* UNI_InventoryGrid::GetDragControllerInventory() const
{
	if (InteractionControllerInventory.IsValid()) return InteractionControllerInventory.Get();
	if (UNI_InventoryBaseComponent* PCInv = UNI_InventoryStatics::GetInventoryComponent(GetOwningPlayer())) return PCInv;
	return InventoryComponent.Get();
}

int32 UNI_InventoryGrid::GetEffectiveSlotCount() const
{
	if (InventoryComponent.IsValid()) return FMath::Min(InventoryComponent->GetInventorySlotCount(), GridSlots.Num());
	return GridSlots.Num();
}

void UNI_InventoryGrid::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	EnsureScrollBoxWrapper();
	ConstructGridSlot();

	if (!InventoryComponent.IsValid())
	{
		SetDisplayedInventoryComponent(
			UNI_InventoryStatics::GetInventoryComponent(GetOwningPlayer()));
	}
	else
	{
		SetDisplayedInventoryComponent(InventoryComponent.Get());
	}

	if (!InteractionControllerInventory.IsValid())
	{
		InteractionControllerInventory =
			UNI_InventoryStatics::GetInventoryComponent(GetOwningPlayer());
	}

	BindDelegates();
	RefreshInventoryView();
}

void UNI_InventoryGrid::NativePreConstruct()
{
	Super::NativePreConstruct();
	// PreConstruct 时强制刷一次，避免设计器/预览视图使用陈旧布局。
	InvalidateCachedLayout();
	ApplyGridLayoutSizing();
}

void UNI_InventoryGrid::NativeConstruct()
{
	Super::NativeConstruct();
	BindDelegates();
	RefreshInventoryView();
}

void UNI_InventoryGrid::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// 原来每帧都跑完整 ApplyGridLayoutSizing（改 Slate brush、slot padding、canvas/overlay sizing、
	// 每个 slot/item 的 desired size 等），背包格子多时 CPU 开销明显；改成按输入变化触发。
	EnsureGridLayoutSizing();

	// UpdateTileParameters 仅在有活跃拖拽时才需要（负责把鼠标位置映射成 tile index）；
	// 没有拖拽时直接 skip，避免每帧 GetMousePositionOnViewport + widget geometry 读取。
	if (!HasActiveDrag()) return;

	UWidget* BoundaryWidget = GetGridBoundaryWidget();
	if (!IsValid(UniformGridPanel) || !IsValid(BoundaryWidget)) return;

	const FVector2D GridPosition = UNI_WidgetUtils::GetWidgetPosition(UniformGridPanel);
	const FVector2D BoundaryPosition = UNI_WidgetUtils::GetWidgetPosition(BoundaryWidget);
	const FVector2D MousePosition = UWidgetLayoutLibrary::GetMousePositionOnViewport(GetOwningPlayer());

	if (CurrentExitedGrid(BoundaryPosition, UNI_WidgetUtils::GetWidgetSize(BoundaryWidget), MousePosition)) return;

	UpdateTileParameters(GridPosition, MousePosition);
}

void UNI_InventoryGrid::NativeDestruct()
{
	UnbindDelegates();
	CloseItemPopUp();
	Super::NativeDestruct();
}

void UNI_InventoryGrid::OnInventoryTransactionFeedback_Implementation(
	const FNI_InventoryTransactionResult& Result)
{
	(void)Result;
}

void UNI_InventoryGrid::EnsureGridLayoutSizing()
{
	// 如果结构性输入没变就什么都不做；Slate 开销为零。
	if (!IsValid(UniformGridPanel)) return;

	const int32 DesiredColumns = GetLayoutColumnCount();
	const float DesiredTileSize = GetResolvedTileSize();
	const int32 DesiredSlotCount = GetEffectiveSlotCount();
	const float DesiredSlotPadding = SlotPadding;

	if (DesiredColumns == LastAppliedColumns &&
		FMath::IsNearlyEqual(DesiredTileSize, LastAppliedTileSize) &&
		DesiredSlotCount == LastAppliedSlotCount &&
		FMath::IsNearlyEqual(DesiredSlotPadding, LastAppliedSlotPadding)) return;

	ApplyGridLayoutSizing();

	LastAppliedColumns = DesiredColumns;
	LastAppliedTileSize = DesiredTileSize;
	LastAppliedSlotCount = DesiredSlotCount;
	LastAppliedSlotPadding = DesiredSlotPadding;
}

void UNI_InventoryGrid::InvalidateCachedLayout()
{
	LastAppliedColumns = INDEX_NONE;
	LastAppliedTileSize = -1.f;
	LastAppliedSlotCount = INDEX_NONE;
	LastAppliedSlotPadding = -1.f;
}

void UNI_InventoryGrid::UpdateTileParameters(const FVector2D& CanvasPosition, const FVector2D& MousePosition)
{
	if (!bMouseWithGrid || TileSize <= 0.0f || Columns <= 0) return;

	const float CellSize = FMath::Max(TileSize + GetSlotInnerExtraSize() + SlotPadding * 2.0f, 1.0f);

	// Calculate hovered coordinates; reject scrollbar/out-of-bounds coordinates to avoid row wrap-around.
	const FIntPoint Coordinates{
		static_cast<int32>(FMath::FloorToInt((MousePosition.X - CanvasPosition.X) / CellSize)),
		static_cast<int32>(FMath::FloorToInt((MousePosition.Y - CanvasPosition.Y) / CellSize))
	};

	if (Coordinates.X < 0 || Coordinates.X >= Columns || Coordinates.Y < 0)
	{
		if (LastHighLightedIndex != INDEX_NONE)
		{
			UnHighLightSlots(LastHighLightedIndex);
			LastHighLightedIndex = INDEX_NONE;
		}
		LastTileParams = TileParams;
		TileParams.TileCoordinats = Coordinates;
		TileParams.TileIndex = INDEX_NONE;
		return;
	}

	const int32 NewTileIndex = UNI_WidgetUtils::GetIndexFromPosition(Coordinates, Columns);
	if (NewTileIndex < 0 || NewTileIndex >= GetEffectiveSlotCount())
	{
		if (LastHighLightedIndex != INDEX_NONE)
		{
			UnHighLightSlots(LastHighLightedIndex);
			LastHighLightedIndex = INDEX_NONE;
		}
		LastTileParams = TileParams;
		TileParams.TileCoordinats = Coordinates;
		TileParams.TileIndex = INDEX_NONE;
		return;
	}

	if (TileParams.TileIndex == NewTileIndex && LastHighLightedIndex == NewTileIndex) return;

	LastTileParams = TileParams;
	TileParams.TileCoordinats = Coordinates;
	TileParams.TileIndex = NewTileIndex;

	OnTileParametersUpdated(TileParams);
}

void UNI_InventoryGrid::AddItem(UNI_InventoryItem* Item)
{
	RefreshInventoryView();
}

void UNI_InventoryGrid::SetOwningCanvas(UCanvasPanel* InCanvasPanel)
{
	OwningCanvasPanel = InCanvasPanel;
}

void UNI_InventoryGrid::HandleInventoryViewChanged()
{
	RefreshInventoryView();
}

void UNI_InventoryGrid::ClearRenderedItems()
{
	for (TPair<int32, TObjectPtr<UNI_SlottedItems>>& Pair : SlottedItems)
	{
		if (IsValid(Pair.Value))
		{
			Pair.Value->RemoveFromParent();
		}
	}
	SlottedItems.Reset();

	for (UNI_InventorySlot* GridSlot : GridSlots)
	{
		if (!IsValid(GridSlot)) continue;

		GridSlot->SetInventoryItem(nullptr);
		GridSlot->SetUpperLeftIndex(INDEX_NONE);
		GridSlot->SetStackCount(0);
		GridSlot->SetAvailable(true);
		GridSlot->SetItemPopUp(nullptr);
		GridSlot->SetPredictionPendingVisual(false);
		GridSlot->SetUnoccupiedTexture();
	}
}

void UNI_InventoryGrid::UpdateSlotVisibility()
{
	const int32 ActiveSlotCount = GetEffectiveSlotCount();
	for (int32 SlotIndex = 0; SlotIndex < GridSlots.Num(); ++SlotIndex)
	{
		const ESlateVisibility SlotVisibility =
			SlotIndex < ActiveSlotCount ? ESlateVisibility::Visible
										: ESlateVisibility::Collapsed;
		if (IsValid(GridSlots[SlotIndex]))
		{
			GridSlots[SlotIndex]->SetVisibility(SlotVisibility);
		}
	}
}

bool UNI_InventoryGrid::IsSlotItemDimmed(int32 SlotIndex, const UNI_InventoryItem* Item) const
{
	if (!IsValid(Item)) return false;
	if (!MatchesCategory(Item) || ShouldHideForShopInteraction(Item)) return true;

	if (InventoryComponent.IsValid() && InventoryComponent->IsShopInventory())
	{
		UNI_InventoryBaseComponent* BuyerInv = GetDragControllerInventory();
		if (IsValid(BuyerInv) && BuyerInv != InventoryComponent.Get())
		{
			ENI_InventoryTransactionFailureReason ShopReason = ENI_InventoryTransactionFailureReason::None;
			int32 ShopUnitPrice = 0;
			if (!BuyerInv->CanBuyerPurchaseFromShopSlot(InventoryComponent.Get(), SlotIndex, 1, ShopReason, ShopUnitPrice)) return true;
		}
	}
	return false;
}

bool UNI_InventoryGrid::IsSlotDimmed(int32 SlotIndex) const
{
	if (!GridSlots.IsValidIndex(SlotIndex) || !IsValid(GridSlots[SlotIndex])) return false;
	return IsSlotItemDimmed(SlotIndex, GridSlots[SlotIndex]->GetInventoryItem());
}

void UNI_InventoryGrid::RefreshInventoryView()
{
	if (!IsVisible()) return;

	NormalizeGridSlotPaintOrder();
	Columns = GetLayoutColumnCount();
	EnsureGridSlotCapacity(InventoryComponent.IsValid()
		? FMath::Max(Rows * Columns, InventoryComponent->GetInventorySlotCount())
		: Rows * Columns);
	UpdateSlotVisibility();

	// 没有库存：把所有已渲染的 widget 清掉并重置 GridSlot 视觉。
	if (!InventoryComponent.IsValid())
	{
		CloseItemPopUp();
		const bool bHadRendered = SlottedItems.Num() > 0;
		ClearRenderedItems();
		if (bHadRendered)
		{
			for (int32 SlotIndex = 0; SlotIndex < GridSlots.Num(); ++SlotIndex)
			{
				OnGridSlotUpdated.Broadcast(SlotIndex);
			}
		}
		return;
	}

	const int32 ActiveSlotCount = GetEffectiveSlotCount();
	const float CurrentTileSize = GetResolvedTileSize();

	// 仅在弹窗绑定槽位的物品失效或变更时关闭弹窗，避免无关槽位刷新（如火把耐久消耗）打断拆分滑块。
	if (IsValid(ItemPopUp))
	{
		UNI_InventoryItem* PopUpCurrentItem = nullptr;
		int32 PopUpCurrentCount = 0;
		const bool bPopUpSlotValid =
			PopUpGridIndex != INDEX_NONE &&
			PopUpGridIndex < ActiveSlotCount &&
			InventoryComponent->GetEffectiveSlotState(PopUpGridIndex, PopUpCurrentItem, PopUpCurrentCount) &&
			IsValid(PopUpCurrentItem) &&
			PopUpCurrentItem == PopUpTargetItem.Get();
		if (!bPopUpSlotValid)
		{
			CloseItemPopUp();
		}
		else if (PopUpCurrentItem->IsStackable())
		{
			const int32 NewSliderMax = PopUpCurrentCount - 1;
			if (NewSliderMax <= 0)
			{
				ItemPopUp->CollapseSplitButton();
			}
			else
			{
				const int32 ClampedSplit = FMath::Clamp(ItemPopUp->GetSplitAmount(), 1, NewSliderMax);
				ItemPopUp->SetSliderParams(static_cast<float>(NewSliderMax), static_cast<float>(ClampedSplit));
			}
		}
	}

	// 1) 计算目标状态：每个 slot 期望放哪个 item（或空）。
	// 引入单网格过滤暗化模式（Dimmed Non-Matching Items）：
	// 对非目标分类的物品保留在真实物理槽位中并标记为 Dimmed（灰显/半透明且不可视为假空格），
	// 杜绝分类页签切换时的“假空槽”盲目交换（Blind Swap）安全隐患。
	TMap<int32, UNI_InventoryItem*> DesiredBySlot;
	TMap<int32, int32> DesiredStackCountBySlot;
	TSet<int32> DimmedSlots;
	TSet<int32> PredictionPendingSlots;

	for (int32 SlotIndex = 0; SlotIndex < ActiveSlotCount; ++SlotIndex)
	{
		if (!GridSlots.IsValidIndex(SlotIndex)) continue;

		if (InventoryComponent->IsSlotPredictionPending(SlotIndex))
		{
			PredictionPendingSlots.Add(SlotIndex);
		}

		UNI_InventoryItem* Item = nullptr;
		int32 StackCount = 0;
		if (InventoryComponent->GetEffectiveSlotState(SlotIndex, Item, StackCount))
		{
			if (IsValid(Item))
			{
				DesiredBySlot.Add(SlotIndex, Item);
				DesiredStackCountBySlot.Add(SlotIndex, StackCount);
				if (IsSlotItemDimmed(SlotIndex, Item)) DimmedSlots.Add(SlotIndex);
			}
		}
	}

	// 2) 确定要检查的 slot 集合：现有渲染 + 目标期望 + 旧的激活范围（避免收缩 ActiveSlotCount 时残留）。
	TSet<int32> SlotsToCheck;
	SlotsToCheck.Reserve(SlottedItems.Num() + DesiredBySlot.Num());
	for (const TPair<int32, TObjectPtr<UNI_SlottedItems>>& Pair : SlottedItems)
	{
		SlotsToCheck.Add(Pair.Key);
	}
	for (const TPair<int32, UNI_InventoryItem*>& Pair : DesiredBySlot)
	{
		SlotsToCheck.Add(Pair.Key);
	}

	// 3) 逐 slot diff：命中相同 item 则复用 widget，只在数量变化时调 UpdateStackCount；
	// item 不同则销毁旧 widget 再新建；目标为空则清理旧 widget 并重置 GridSlot。
	for (int32 SlotIndex : SlotsToCheck)
	{
		UNI_InventoryItem* DesiredItem = DesiredBySlot.FindRef(SlotIndex);
		UNI_SlottedItems* ExistingWidget = nullptr;
		bool bHasMapEntry = false;
		if (const TObjectPtr<UNI_SlottedItems>* ExistingPtr =
			SlottedItems.Find(SlotIndex))
		{
			bHasMapEntry = true;
			ExistingWidget = IsValid(ExistingPtr->Get()) ? ExistingPtr->Get() : nullptr;
		}

		UNI_InventorySlot* GridSlot =
			GridSlots.IsValidIndex(SlotIndex) ? GridSlots[SlotIndex] : nullptr;

		// 目标空：清掉 widget 和 GridSlot 状态，仅在实际发生变化时广播。
		if (!IsValid(DesiredItem))
		{
			bool bChanged = false;
			if (IsValid(ExistingWidget))
			{
				ExistingWidget->RemoveFromParent();
				bChanged = true;
			}
			if (bHasMapEntry)
			{
				SlottedItems.Remove(SlotIndex);
			}
			if (IsValid(GridSlot) && GridSlot->GetInventoryItem() != nullptr)
			{
				GridSlot->SetInventoryItem(nullptr);
				GridSlot->SetUpperLeftIndex(INDEX_NONE);
				GridSlot->SetStackCount(0);
				GridSlot->SetAvailable(true);
				GridSlot->SetItemPopUp(nullptr);
				GridSlot->SetUnoccupiedTexture();
				bChanged = true;
			}
			if (bChanged)
			{
				OnGridSlotUpdated.Broadcast(SlotIndex);
			}
			continue;
		}

		const bool bStackable = DesiredItem->IsStackable();
		const int32 Count = bStackable ? (DesiredStackCountBySlot.Contains(SlotIndex) ? DesiredStackCountBySlot[SlotIndex] : DesiredItem->GetTotalStackCount()) : 0;
		const bool bIsDimmed = DimmedSlots.Contains(SlotIndex);
		const bool bIsPending = PredictionPendingSlots.Contains(SlotIndex);
		const float DesiredOpacity = bIsDimmed ? 0.35f : (bIsPending ? 0.65f : 1.0f);

		UNI_InventoryItem* ExistingItem =
			IsValid(ExistingWidget) ? ExistingWidget->GetInventoryItem() : nullptr;

		if (IsValid(ExistingWidget) && ExistingItem == DesiredItem && IsValid(GridSlot))
		{
			ExistingWidget->SetDesiredIconSize(CurrentTileSize);
			ExistingWidget->RefreshDurability();
			if (!FMath::IsNearlyEqual(ExistingWidget->GetRenderOpacity(), DesiredOpacity, 0.001f))
			{
				ExistingWidget->SetRenderOpacity(DesiredOpacity);
			}
			GridSlot->SetDesiredSlotSize(CurrentTileSize);
			// 同 item：尽量复用，只改真正变化的部分。
			bool bChanged = false;
			if (bStackable && GridSlot->GetStackCount() != Count)
			{
				GridSlot->SetStackCount(Count);
				ExistingWidget->UpdateStackCount(Count);
				bChanged = true;
			}
			if (GridSlot->GetUpperLeftIndex() != SlotIndex)
			{
				GridSlot->SetUpperLeftIndex(SlotIndex);
				bChanged = true;
			}
			if (bIsDimmed)
			{
				GridSlot->SetGrayedOutTexture();
				GridSlot->SetAvailable(false);
			}
			else if (GridSlot->IsAvailable())
			{
				GridSlot->SetOccupiedTexture();
				GridSlot->SetAvailable(false);
				bChanged = true;
			}
			if (bChanged)
			{
				OnGridSlotUpdated.Broadcast(SlotIndex);
			}
			continue;
		}

		// item 不同或 slot 无 widget：销毁旧 widget（若有），重新生成。
		if (IsValid(ExistingWidget))
		{
			ExistingWidget->RemoveFromParent();
		}
		if (bHasMapEntry)
		{
			SlottedItems.Remove(SlotIndex);
		}
		AddItemAtIndex(DesiredItem, SlotIndex, Count, bStackable);
		UpdateGridSlot(DesiredItem, SlotIndex, Count, bStackable);
		if (const TObjectPtr<UNI_SlottedItems>* NewlyCreated = SlottedItems.Find(SlotIndex))
		{
			if (IsValid(NewlyCreated->Get()))
			{
				NewlyCreated->Get()->SetRenderOpacity(DesiredOpacity);
			}
		}
		if (bIsDimmed && IsValid(GridSlot))
		{
			GridSlot->SetGrayedOutTexture();
		}
		// UpdateGridSlot 已经 broadcast 一次，不需要再 broadcast。
	}

	// 4) 贴图状态权威重建：对所有激活槽位全量校正（而非仅 SlotsToCheck），
	// 彻底消除拖放到其他格子后原拾取位残留 Selected/Occupied 高亮的问题。
	UNI_InventoryBaseComponent* DragController = GetDragControllerInventory();
	const bool bDragActive = HasActiveDrag();
	const bool bDragSourceIsThisGrid = bDragActive &&
		IsValid(DragController) &&
		!DragController->IsLocalDragFromEquipment() &&
		DragController->GetLocalDragSourceInventory() == InventoryComponent.Get();
	const int32 DragSourceSlot = bDragSourceIsThisGrid
		? DragController->GetLocalDragSourceSlotIndex()
		: INDEX_NONE;

	for (int32 SlotIndex = 0; SlotIndex < ActiveSlotCount && SlotIndex < GridSlots.Num(); ++SlotIndex)
	{
		UNI_InventorySlot* GridSlot = GridSlots[SlotIndex];
		if (!IsValid(GridSlot)) continue;

		GridSlot->SetPredictionPendingVisual(PredictionPendingSlots.Contains(SlotIndex));

		if (bDragSourceIsThisGrid && SlotIndex == DragSourceSlot)
		{
			GridSlot->SetSelectedTexture();
			if (const TObjectPtr<UNI_SlottedItems>* SourceWidget = SlottedItems.Find(SlotIndex);
				SourceWidget && IsValid(SourceWidget->Get()))
			{
				SourceWidget->Get()->SetRenderOpacity(0.45f);
			}
		}
		else if (DesiredBySlot.FindRef(SlotIndex))
		{
			if (DimmedSlots.Contains(SlotIndex)) GridSlot->SetGrayedOutTexture();
			else GridSlot->SetOccupiedTexture();
		}
		else if (!bDragActive || SlotIndex != LastHighLightedIndex)
		{
			GridSlot->SetUnoccupiedTexture();
		}
	}

	RefreshSlotFilterVisuals();
}

TSubclassOf<UNI_InventorySlot> UNI_InventoryGrid::ResolveGridSlotClass()
{
	if (GridSlotClass && GridSlotClass != UNI_InventorySlot::StaticClass()) return GridSlotClass;

	const TSoftClassPtr<UUserWidget>& DefaultSoftClass =
		UNI_DeveloperSettings::GetActiveConfig().DefaultInventorySlotClass;
	if (UClass* LoadedClass = DefaultSoftClass.LoadSynchronous();
		LoadedClass && LoadedClass->IsChildOf(UNI_InventorySlot::StaticClass()))
	{
		GridSlotClass = LoadedClass;
	}
	return GridSlotClass;
}

TSubclassOf<UNI_SlottedItems> UNI_InventoryGrid::ResolveSlottedItemClass()
{
	if (SlottedItemClass && SlottedItemClass != UNI_SlottedItems::StaticClass()) return SlottedItemClass;

	const TSoftClassPtr<UUserWidget>& DefaultSoftClass =
		UNI_DeveloperSettings::GetActiveConfig().DefaultSlottedItemClass;
	if (UClass* LoadedClass = DefaultSoftClass.LoadSynchronous();
		LoadedClass && LoadedClass->IsChildOf(UNI_SlottedItems::StaticClass()))
	{
		SlottedItemClass = LoadedClass;
	}
	return SlottedItemClass;
}

TSubclassOf<UNI_HoverItem> UNI_InventoryGrid::ResolveHoverItemClass()
{
	if (HoverItemClass && HoverItemClass != UNI_HoverItem::StaticClass()) return HoverItemClass;

	const TSoftClassPtr<UUserWidget>& DefaultSoftClass =
		UNI_DeveloperSettings::GetActiveConfig().DefaultHoverItemClass;
	if (UClass* LoadedClass = DefaultSoftClass.LoadSynchronous();
		LoadedClass && LoadedClass->IsChildOf(UNI_HoverItem::StaticClass()))
	{
		HoverItemClass = LoadedClass;
	}
	return HoverItemClass;
}

TSubclassOf<UNI_ItemPopUp> UNI_InventoryGrid::ResolveItemPopUpClass()
{
	if (ItemPopUpClass && ItemPopUpClass != UNI_ItemPopUp::StaticClass()) return ItemPopUpClass;

	const TSoftClassPtr<UUserWidget>& DefaultSoftClass =
		UNI_DeveloperSettings::GetActiveConfig().DefaultItemPopUpClass;
	if (UClass* LoadedClass = DefaultSoftClass.LoadSynchronous();
		LoadedClass && LoadedClass->IsChildOf(UNI_ItemPopUp::StaticClass()))
	{
		ItemPopUpClass = LoadedClass;
	}
	return ItemPopUpClass;
}

void UNI_InventoryGrid::AddItemAtIndex(UNI_InventoryItem* Item, const int32& Index, const int32& AmountToFill, bool retFlag)
{
	if (!IsValid(Item) || !IsValid(UniformGridPanel)) return;
	if (!ResolveSlottedItemClass()) return;

	// 图标缺失时仍必须创建槽位 widget，否则该物品在网格中既不可见也不可点击。
	const FNI_ImageFragment* ImageFragment = Item->GetItemManifest().GetFragment<FNI_ImageFragment>();

	UNI_SlottedItems* SlottedItem = CreateWidget<UNI_SlottedItems>(GetOwningPlayer(), SlottedItemClass);
	if (!IsValid(SlottedItem)) return;
	SlottedItem->SetInventoryItem(Item);
	SlottedItem->SetGridIndex(Index);
	SlottedItem->SetItemDescriptionHoverEnabled(true);
	SlottedItem->SetOwningInventoryWidget(OwningInventoryWidget.Get());
	const float ResolvedTileSize = GetResolvedTileSize();
	SlottedItem->SetDesiredIconSize(ResolvedTileSize);

	NI_InventoryIconLoader::ApplyIconBrushAsync(SlottedItem, ImageFragment,
		FVector2D(ResolvedTileSize, ResolvedTileSize));
	SlottedItem->SetIsStackable(retFlag);
	SlottedItem->UpdateStackCount(retFlag ? AmountToFill : 0);
	SlottedItem->OnSlottedItemClicked.AddDynamic(this, &UNI_InventoryGrid::OnSlottedItemClicked);
	SlottedItem->OnSlottedItemMouseUp.AddDynamic(this, &UNI_InventoryGrid::OnSlottedItemMouseUp);
	SlottedItems.Add(Index, SlottedItem);

	auto USlot = UniformGridPanel->AddChildToUniformGrid(SlottedItem, Index / Columns, Index % Columns);
	if (IsValid(USlot))
	{
		USlot->SetHorizontalAlignment(HAlign_Fill);
		USlot->SetVerticalAlignment(VAlign_Fill);
	}
}

void UNI_InventoryGrid::UpdateGridSlot(UNI_InventoryItem* Item, const int32& Index, const int32& AmountToFill, bool retFlag)
{
	if (!GridSlots.IsValidIndex(Index) || !IsValid(GridSlots[Index])) return;
	if (retFlag)
		GridSlots[Index]->SetStackCount(AmountToFill);

	UNI_InventorySlot* GridSlot = GridSlots[Index];
	GridSlot->SetOccupiedTexture();
	GridSlot->SetUpperLeftIndex(Index);
	GridSlot->SetInventoryItem(Item);
	GridSlot->SetAvailable(false);

	OnGridSlotUpdated.Broadcast(Index);
}

void UNI_InventoryGrid::Pickup(UNI_InventoryItem* ClickedInventoryItem, const int32 GridIndex)
{
	if (!GridSlots.IsValidIndex(GridIndex) || !IsValid(GridSlots[GridIndex])) return;

	if (InventoryComponent.IsValid() && InventoryComponent->IsShopInventory())
	{
		UNI_InventoryBaseComponent* BuyerInv = GetDragControllerInventory();
		if (IsValid(BuyerInv) && BuyerInv != InventoryComponent.Get())
		{
			const int32 ShopSlot = GridSlots[GridIndex]->GetUpperLeftIndex() != INDEX_NONE
				? GridSlots[GridIndex]->GetUpperLeftIndex()
				: GridIndex;
			ENI_InventoryTransactionFailureReason FailureReason = ENI_InventoryTransactionFailureReason::None;
			int32 UnitPrice = 0;
			if (!BuyerInv->CanBuyerPurchaseFromShopSlot(InventoryComponent.Get(), ShopSlot, 1, FailureReason, UnitPrice))
			{
				BuyerInv->NotifyRejectedShopPreview(ENI_InventoryTransactionType::Buy, FailureReason, ClickedInventoryItem, 1, UnitPrice);
				return;
			}
		}
	}

	AssignHoverItem(ClickedInventoryItem, GridIndex,
		GridSlots[GridIndex]->GetUpperLeftIndex());
	RefreshInventoryView();
}

void UNI_InventoryGrid::AssignHoverItem(UNI_InventoryItem* InventoryItem)
{
	AssignHoverItem(InventoryItem, InventoryItem ? InventoryItem->GetSlotIndex() : INDEX_NONE, INDEX_NONE);
}

void UNI_InventoryGrid::AssignHoverItem(UNI_InventoryItem* InventoryItem, const int32 GridIndex, const int32 PreviousGridIndex)
{
	if (!InventoryComponent.IsValid()) return;

	if (OwningInventoryWidget.IsValid())
	{
		OwningInventoryWidget->OnItemUnHovered();
	}
	CloseItemPopUp();

	int32 SourceSlot = GridIndex;
	int32 SourceCount = 1;

	UNI_InventoryItem* EffectiveItem = nullptr;
	int32 EffectiveCount = 0;
	if (GridIndex != INDEX_NONE && InventoryComponent->GetEffectiveSlotState(GridIndex, EffectiveItem, EffectiveCount) && EffectiveCount > 0)
	{
		SourceCount = EffectiveCount;
		if (EffectiveItem) InventoryItem = EffectiveItem;
	}
	else if (InventoryItem)
	{
		SourceSlot = (GridIndex != INDEX_NONE) ? GridIndex : InventoryItem->GetSlotIndex();
		SourceCount = InventoryItem->IsStackable() ? InventoryItem->GetTotalStackCount() : 1;
	}

	if (InventoryComponent->IsShopInventory())
	{
		SourceCount = 1;
	}

	const float ResolvedTileSize = GetResolvedTileSize();
	TSubclassOf<UNI_HoverItem> ResolvedHoverClass = ResolveHoverItemClass();
	if (UNI_InventoryBaseComponent* DragController = GetDragControllerInventory())
	{
		DragController->BeginLocalDrag(InventoryComponent.Get(), InventoryItem,
			SourceSlot, SourceCount, ResolvedHoverClass, ResolvedTileSize);
		HoverItem = DragController->GetLocalDragHoverWidget();
	}

	if (UNI_HoverItem* ActiveHoverItem = GetActiveHoverItem())
	{
		ActiveHoverItem->SetPreviousGridIndex(PreviousGridIndex);
	}
	RefreshSlotFilterVisuals();
}

void UNI_InventoryGrid::OnTileParametersUpdated(const FNI_TileParameters& TileParameters)
{
	if (!HasActiveDrag()) return;

	ItemDropIndex = TileParameters.TileIndex;
	CurrentQueryResult = CheckHoverPosition(TileParameters.TileCoordinats);

	if (CurrentQueryResult.bFilterRejected)
	{
		UnHighLightSlots(ItemDropIndex);
		if (GridSlots.IsValidIndex(ItemDropIndex)) ChangeHoverType(ItemDropIndex, ENI_GridSlotState::GrayedOut);
		return;
	}

	if (CurrentQueryResult.bHasSpace)
	{
		HighLightSlots(ItemDropIndex);
		return;
	}

	UnHighLightSlots(ItemDropIndex);

	if (GridSlots.IsValidIndex(ItemDropIndex)) ChangeHoverType(ItemDropIndex, ENI_GridSlotState::Occupied);
}

FNI_SpaceQueryResult UNI_InventoryGrid::CheckHoverPosition(const FIntPoint& Position)
{
	FNI_SpaceQueryResult Result;

	int32 HoverIndex = UNI_WidgetUtils::GetIndexFromPosition(Position, Columns);
	if (!GridSlots.IsValidIndex(HoverIndex) || !IsValid(GridSlots[HoverIndex])) return Result;

	UNI_InventorySlot* GridSlot = GridSlots[HoverIndex];

	// 特性 5：槽位准入过滤检查（并禁止同商店内部格子之间的拖拽落点高亮）
	if (HasActiveDrag() && InventoryComponent.IsValid())
	{
		if (UNI_InventoryBaseComponent* DragController = GetDragControllerInventory())
		{
			if (InventoryComponent->IsShopInventory() && DragController->GetLocalDragSourceInventory() == InventoryComponent.Get())
			{
				Result.bHasSpace = false;
				Result.bFilterRejected = true;
				Result.ValidItem = GridSlot->GetInventoryItem();
				Result.UpperLeftIndex = HoverIndex;
				return Result;
			}

			if (DragController->IsLocalDragFromEquipment())
			{
				if (!InventoryComponent->CanAcceptDraggedManifestAtSlot(
					DragController->GetLocalDragSourceInventory(),
					DragController->GetLocalDragSourceEquipmentManifest(),
					HoverIndex))
				{
					Result.bHasSpace = false;
					Result.bFilterRejected = true;
					Result.ValidItem = GridSlot->GetInventoryItem();
					Result.UpperLeftIndex = HoverIndex;
					return Result;
				}
			}
			else if (UNI_InventoryItem* DraggedItem = DragController->GetLocalDragItem())
			{
				UNI_InventoryBaseComponent* SourceInv = DragController->GetLocalDragSourceInventory();
				if (!InventoryComponent->CanAcceptDraggedItemAtSlot(SourceInv, DraggedItem, HoverIndex))
				{
					Result.bHasSpace = false;
					Result.bFilterRejected = true;
					Result.ValidItem = GridSlot->GetInventoryItem();
					Result.UpperLeftIndex = HoverIndex;
					return Result;
				}
			}
		}
	}

	Result.bHasSpace = true;
	if (IsValid(GridSlot->GetInventoryItem()))
	{
		Result.bHasSpace = false;
		Result.ValidItem = GridSlot->GetInventoryItem();
		Result.UpperLeftIndex = GridSlot->GetUpperLeftIndex();
	}

	return Result;
}

void UNI_InventoryGrid::HighLightSlots(const int32 Index)
{
	if (LastHighLightedIndex != INDEX_NONE)
	{
		UnHighLightSlots(LastHighLightedIndex);
	}
	if (GridSlots.IsValidIndex(Index) && IsValid(GridSlots[Index]))
	{
		GridSlots[Index]->SetOccupiedTexture();
		LastHighLightedIndex = Index;
	}
}

void UNI_InventoryGrid::UnHighLightSlots(const int32 Index)
{
	if (!GridSlots.IsValidIndex(Index) || !IsValid(GridSlots[Index])) return;

	const bool bIsDragSource = HasActiveDrag() &&
		GetDragControllerInventory() &&
		GetDragControllerInventory()->GetLocalDragSourceInventory() == InventoryComponent.Get() &&
		Index == GetDragControllerInventory()->GetLocalDragSourceSlotIndex();

	if (bIsDragSource)
	{
		GridSlots[Index]->SetSelectedTexture();
	}
	else if (GridSlots[Index]->IsAvailable())
	{
		GridSlots[Index]->SetUnoccupiedTexture();
	}
	else if (IsSlotDimmed(Index))
	{
		GridSlots[Index]->SetGrayedOutTexture();
	}
	else
	{
		GridSlots[Index]->SetOccupiedTexture();
	}
}

FNI_SlotAvailabilityResult UNI_InventoryGrid::HasRoomForItem(UNI_ItemComponent* ItemComponent)
{
	if (!IsValid(ItemComponent)) return FNI_SlotAvailabilityResult();
	return HasRoomForItem(ItemComponent->GetItemManifest());
}

FNI_SlotAvailabilityResult UNI_InventoryGrid::HasRoomForItem(const FNI_ItemManifest& ItemManifest, const int32 StackCountOverride)
{
	FNI_SlotAvailabilityResult Result;

	const FNI_StackableFragment* StackableFragment = ItemManifest.GetFragment<FNI_StackableFragment>();
	Result.bStackable = StackableFragment != nullptr;

	const int32 MaxStackSize = StackableFragment ? StackableFragment->GetMaxStackSize() : 1;
	int32 AmountToFill = StackableFragment ? StackableFragment->GetStackCount() : 1;
	if (StackCountOverride != -1 && Result.bStackable)
		AmountToFill = StackCountOverride;

	TSet<int32> CheckedIndices;
	for (const auto& GridSlot : GridSlots)
	{
		if (AmountToFill == 0) break;
		if (!IsValid(GridSlot)) continue;

		if (CheckedIndices.Contains(GridSlot->GetTileIndex())) continue;
		if (GridSlot->GetTileIndex() >= GetEffectiveSlotCount()) continue;

		if (!GridSlots.IsValidIndex(GridSlot->GetTileIndex())) continue;

		TSet<int32> TentativelyClaimed;
		if (!HasRoomAtIndex(GridSlot, CheckedIndices, TentativelyClaimed, ItemManifest.GetItemTypeTag(), MaxStackSize, &ItemManifest)) continue;

		int32 CurrentSlotStackCount = GridSlot->GetStackCount();
		if (const int32 UpperLeftIndex = GridSlot->GetUpperLeftIndex();
			GridSlots.IsValidIndex(UpperLeftIndex) && IsValid(GridSlots[UpperLeftIndex]))
		{
			CurrentSlotStackCount = GridSlots[UpperLeftIndex]->GetStackCount();
		}
		int32 RoomInSlot = MaxStackSize - CurrentSlotStackCount;
		RoomInSlot = Result.bStackable ? FMath::Min(RoomInSlot, AmountToFill) : 1;
		if (RoomInSlot == 0) continue;

		CheckedIndices.Append(TentativelyClaimed);

		Result.TotalRoomToFill += RoomInSlot;
		Result.SlotAvailabilities.Emplace(
			FNI_SlotAvailability{ IsValid(GridSlot->GetInventoryItem()) ? GridSlot->GetUpperLeftIndex() : GridSlot->GetTileIndex(),
			Result.bStackable ? RoomInSlot : 0,IsValid(GridSlot->GetInventoryItem()) }
		);

		AmountToFill -= RoomInSlot;
		Result.Remainder = AmountToFill;

		if (AmountToFill == 0) return Result;
	}
	return Result;
}

bool UNI_InventoryGrid::HasRoomAtIndex(const UNI_InventorySlot* GridSlot, const TSet<int32>& CheckedIndices,
	TSet<int32>& OutTentativelyClaimed, const FGameplayTag& ItemType, const int32 MaxStackSize, const FNI_ItemManifest* Manifest) const
{
	if (!IsValid(GridSlot)) return false;
	if (CheckSlotConstraints(GridSlot, CheckedIndices, OutTentativelyClaimed, ItemType, MaxStackSize, Manifest))
	{
		OutTentativelyClaimed.Add(GridSlot->GetTileIndex());
		return true;
	}
	return false;
}

bool UNI_InventoryGrid::CheckSlotConstraints(const UNI_InventorySlot* GridSlot, const TSet<int32>& CheckedIndices,
	TSet<int32>& OutTentativelyClaimed, const FGameplayTag& ItemType, const int32 MaxStackSize, const FNI_ItemManifest* Manifest) const
{
	if (!IsValid(GridSlot)) return false;
	if (CheckedIndices.Contains(GridSlot->GetTileIndex())) return false;
	if (GridSlot->GetTileIndex() >= GetEffectiveSlotCount()) return false;
	if (InventoryComponent.IsValid())
	{
		if (Manifest)
		{
			if (!InventoryComponent->CanSlotAcceptManifest(GridSlot->GetTileIndex(), *Manifest)) return false;
		}
		else if (!InventoryComponent->CanSlotAcceptTag(GridSlot->GetTileIndex(), ItemType)) return false;
	}
	if (!IsValid(GridSlot->GetInventoryItem()))
	{
		OutTentativelyClaimed.Add(GridSlot->GetTileIndex());
		return true;
	}

	const UNI_InventoryItem* SubItem = GridSlot->GetInventoryItem();
	if (!SubItem->IsStackable()) return false;

	if (Manifest)
	{
		if (Manifest->RequiresSingleInstanceStack() || SubItem->GetItemManifest().RequiresSingleInstanceStack()) return false;
		if (!SubItem->GetItemManifest().IsStackCompatibleWith(*Manifest)) return false;
	}
	else if (!SubItem->GetItemManifest().GetItemTypeTag().MatchesTagExact(ItemType)) return false;

	if (GridSlot->GetStackCount() >= MaxStackSize) return false;

	return true;
}

void UNI_InventoryGrid::ConstructGridSlot()
{
	Columns = GetLayoutColumnCount();
	GridSlots.Reserve(FMath::Max(0, Rows * Columns));

	// 设置统一的 SlotPadding
	if (IsValid(UniformGridPanel))
	{
		UniformGridPanel->SetSlotPadding(FMargin(SlotPadding));

		// 将面板对齐方式设为左上方或自动尺寸，避免被父容器拉伸为非正方形
		if (UOverlaySlot* OverlaySlot = Cast<UOverlaySlot>(UniformGridPanel->Slot))
		{
			OverlaySlot->SetHorizontalAlignment(HAlign_Left);
			OverlaySlot->SetVerticalAlignment(VAlign_Top);
		}
		else if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(UniformGridPanel->Slot))
		{
			CanvasSlot->SetAutoSize(true);
		}
	}

	EnsureGridSlotCapacity(Rows * Columns);
	ApplyGridLayoutSizing();
}

int32 UNI_InventoryGrid::GetLayoutColumnCount() const
{
	return FMath::Max(1, FixedColumnCount);
}

int32 UNI_InventoryGrid::GetEffectiveContentRowCount() const
{
	const int32 LayoutColumns = GetLayoutColumnCount();
	const int32 EffectiveCount = InventoryComponent.IsValid()
		? FMath::Max(Rows * LayoutColumns, InventoryComponent->GetInventorySlotCount())
		: FMath::Max(1, GridSlots.Num());
	return FMath::Max(
		FMath::Max(1, Rows),
		FMath::CeilToInt(static_cast<float>(EffectiveCount) / LayoutColumns));
}

float UNI_InventoryGrid::GetSlotInnerExtraSize() const
{
	if (GridSlots.Num() > 0 && IsValid(GridSlots[0]) && GridSlots[0]->GetClass() != UNI_InventorySlot::StaticClass()) return 4.0f;
	return 0.0f;
}

float UNI_InventoryGrid::GetVerticalScrollbarReservation() const
{
	return (IsValid(RuntimeScrollBox) && GetEffectiveContentRowCount() > FMath::Max(1, Rows)) ? 14.0f : 0.0f;
}

float UNI_InventoryGrid::GetResolvedTileSize() const
{
	const int32 LayoutColumns = GetLayoutColumnCount();
	const FVector2D AvailableSize = GetAvailableGridViewportSize();
	const float MinSize = FMath::Max(1.0f, MinAutoTileSize);
	const float MaxSize = FMath::Max(MinSize, MaxAutoTileSize);
	const float ExtraPerCell = GetSlotInnerExtraSize() + SlotPadding * 2.0f;
	const float PreferredTile = FMath::Clamp(FMath::Max(TileSize, 92.0f), MinSize, MaxSize);

	if (AvailableSize.X > 1.0f)
	{
		const float ScrollReserve = GetVerticalScrollbarReservation();
		const float WidthTile = (AvailableSize.X - ScrollReserve) / LayoutColumns - ExtraPerCell;
		float DesiredTileSize = FMath::Min(PreferredTile, WidthTile);
		if (AvailableSize.Y > 1.0f && Rows > 0)
		{
			const float HeightTile = AvailableSize.Y / Rows - ExtraPerCell;
			DesiredTileSize = FMath::Min(DesiredTileSize, HeightTile);
		}
		return FMath::Clamp(DesiredTileSize, MinSize, MaxSize);
	}

	return PreferredTile;
}

float UNI_InventoryGrid::GetCurrentTileSize() const
{
	return FMath::Max(GetResolvedTileSize(), 1.0f);
}

FVector2D UNI_InventoryGrid::GetAvailableGridViewportSize() const
{
	FVector2D AvailableSize = GetParent()
		? GetParent()->GetCachedGeometry().GetLocalSize()
		: GetCachedGeometry().GetLocalSize();
	if (AvailableSize.X <= 1.0f || AvailableSize.Y <= 1.0f)
	{
		AvailableSize = GetCachedGeometry().GetLocalSize();
	}
	if (AvailableSize.X <= 1.0f || AvailableSize.Y <= 1.0f) return FVector2D::ZeroVector;

	const FMargin GridPadding = GetAccumulatedGridPadding();
	AvailableSize.X = FMath::Max(1.0f,
		AvailableSize.X - GridPadding.Left - GridPadding.Right);
	AvailableSize.Y = FMath::Max(1.0f,
		AvailableSize.Y - GridPadding.Top - GridPadding.Bottom);
	return AvailableSize;
}

FVector2D UNI_InventoryGrid::GetVisibleGridSize(float InTileSize) const
{
	const FVector2D ContentSize = GetContentGridSize(InTileSize);
	const float ScrollReserve = GetVerticalScrollbarReservation();
	const float CellSpan = InTileSize + GetSlotInnerExtraSize() + SlotPadding * 2.0f;
	const int32 FallbackRows = FMath::Max(1, Rows);
	const float TargetVisibleX = ContentSize.X + ScrollReserve;
	const float TargetVisibleY = FMath::Min(ContentSize.Y, FallbackRows * CellSpan);

	const FVector2D AvailableSize = GetAvailableGridViewportSize();
	if (AvailableSize.X <= 1.0f || AvailableSize.Y <= 1.0f) return FVector2D(TargetVisibleX, TargetVisibleY);

	return FVector2D(
		FMath::Min(TargetVisibleX, AvailableSize.X),
		FMath::Min(TargetVisibleY, AvailableSize.Y));
}

FVector2D UNI_InventoryGrid::GetContentGridSize(float InTileSize) const
{
	const int32 LayoutColumns = GetLayoutColumnCount();
	const int32 ContentRows = GetEffectiveContentRowCount();
	const float CellSpan = InTileSize + GetSlotInnerExtraSize() + SlotPadding * 2.0f;
	return FVector2D(LayoutColumns * CellSpan, ContentRows * CellSpan);
}

FVector2D UNI_InventoryGrid::GetDesiredGridFrameSize() const
{
	const float ResolvedTile = GetResolvedTileSize();
	const float ScrollReserve = GetVerticalScrollbarReservation();
	const float CellSpan = ResolvedTile + GetSlotInnerExtraSize() + SlotPadding * 2.0f;
	const int32 LayoutColumns = GetLayoutColumnCount();
	const int32 VisibleRows = FMath::Max(1, Rows);
	const FVector2D DesiredViewport(LayoutColumns * CellSpan + ScrollReserve, VisibleRows * CellSpan);
	return GetGridFrameSize(ResolvedTile, DesiredViewport);
}

FMargin UNI_InventoryGrid::GetAccumulatedGridPadding() const
{
	FMargin Result(0.0f);

	auto AddPadding = [&Result](const FMargin& InnerPadding)
	{
		Result.Left += InnerPadding.Left;
		Result.Top += InnerPadding.Top;
		Result.Right += InnerPadding.Right;
		Result.Bottom += InnerPadding.Bottom;
	};

	const UWidget* Widget = IsValid(RuntimeScrollBox)
		? Cast<UWidget>(RuntimeScrollBox.Get())
		: Cast<UWidget>(UniformGridPanel.Get());

	while (IsValid(Widget))
	{
		if (const UPanelSlot* PanelSlot = Widget->Slot)
		{
			if (const UOverlaySlot* OverlaySlot = Cast<UOverlaySlot>(PanelSlot))
			{
				AddPadding(OverlaySlot->GetPadding());
			}
			else if (const UVerticalBoxSlot* VerticalBoxSlot =
				Cast<UVerticalBoxSlot>(PanelSlot))
			{
				AddPadding(VerticalBoxSlot->GetPadding());
			}
			else if (const UHorizontalBoxSlot* HorizontalBoxSlot =
				Cast<UHorizontalBoxSlot>(PanelSlot))
			{
				AddPadding(HorizontalBoxSlot->GetPadding());
			}
			else if (const UScrollBoxSlot* ScrollBoxSlot =
				Cast<UScrollBoxSlot>(PanelSlot))
			{
				AddPadding(ScrollBoxSlot->GetPadding());
			}
		}

		Widget = Widget->GetParent();
	}

	return Result;
}

FVector2D UNI_InventoryGrid::GetGridFrameSize(
	float InTileSize, const FVector2D& ViewportSize) const
{
	const FMargin CurrentPadding = GetAccumulatedGridPadding();
	return FVector2D(
		ViewportSize.X + CurrentPadding.Left + CurrentPadding.Right,
		ViewportSize.Y + CurrentPadding.Top + CurrentPadding.Bottom);
}

void UNI_InventoryGrid::ApplyRootSizeBoxSizing(
	const FVector2D& FrameSize) const
{
	if (!WidgetTree || !IsValid(WidgetTree->RootWidget)) return;

	if (USizeBox* RootSizeBox = Cast<USizeBox>(WidgetTree->RootWidget))
	{
		RootSizeBox->SetWidthOverride(FrameSize.X);
		RootSizeBox->SetHeightOverride(FrameSize.Y);
		RootSizeBox->SetMinDesiredWidth(FrameSize.X);
		RootSizeBox->SetMinDesiredHeight(FrameSize.Y);
	}
}

void UNI_InventoryGrid::ApplyPanelSlotSizing(
	UWidget* Widget, const FVector2D& Size) const
{
	if (!IsValid(Widget)) return;

	if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Widget->Slot))
	{
		CanvasSlot->SetSize(Size);
		CanvasSlot->SetAutoSize(false);
		return;
	}

	if (UOverlaySlot* OverlaySlot = Cast<UOverlaySlot>(Widget->Slot))
	{
		OverlaySlot->SetHorizontalAlignment(HAlign_Fill);
		OverlaySlot->SetVerticalAlignment(VAlign_Fill);
	}
	else if (UScrollBoxSlot* ScrollBoxSlot =
		Cast<UScrollBoxSlot>(Widget->Slot))
	{
		ScrollBoxSlot->SetHorizontalAlignment(HAlign_Left);
		ScrollBoxSlot->SetVerticalAlignment(VAlign_Top);
	}
	else if (UVerticalBoxSlot* VerticalBoxSlot =
		Cast<UVerticalBoxSlot>(Widget->Slot))
	{
		FSlateChildSize AutoSize;
		AutoSize.SizeRule = ESlateSizeRule::Fill;
		AutoSize.Value = 1.0f;
		VerticalBoxSlot->SetSize(AutoSize);
		VerticalBoxSlot->SetHorizontalAlignment(HAlign_Fill);
		VerticalBoxSlot->SetVerticalAlignment(VAlign_Fill);
	}
	else if (UHorizontalBoxSlot* HorizontalBoxSlot =
		Cast<UHorizontalBoxSlot>(Widget->Slot))
	{
		FSlateChildSize AutoSize;
		AutoSize.SizeRule = ESlateSizeRule::Fill;
		AutoSize.Value = 1.0f;
		HorizontalBoxSlot->SetSize(AutoSize);
		HorizontalBoxSlot->SetHorizontalAlignment(HAlign_Fill);
		HorizontalBoxSlot->SetVerticalAlignment(VAlign_Fill);
	}
}

void UNI_InventoryGrid::ApplyGridLayoutSizing()
{
	if (!IsValid(UniformGridPanel)) return;

	Columns = GetLayoutColumnCount();
	const float ResolvedTileSize = GetResolvedTileSize();
	TileSize = ResolvedTileSize;
	const FVector2D ViewportGridSize = GetVisibleGridSize(ResolvedTileSize);
	const FVector2D ContentGridSize = GetContentGridSize(ResolvedTileSize);
	const FVector2D FrameSize =
		GetGridFrameSize(ResolvedTileSize, ViewportGridSize);

	if (IsValid(Image_GridSlot))
	{
		FSlateBrush BackgroundBrush = Image_GridSlot->GetBrush();
		BackgroundBrush.ImageSize = FrameSize;
		Image_GridSlot->SetBrush(BackgroundBrush);
		if (UOverlaySlot* BgOverlaySlot = Cast<UOverlaySlot>(Image_GridSlot->Slot))
		{
			BgOverlaySlot->SetHorizontalAlignment(HAlign_Center);
			BgOverlaySlot->SetVerticalAlignment(VAlign_Top);
		}
	}

	UniformGridPanel->SetSlotPadding(FMargin(SlotPadding));
	UniformGridPanel->SetMinDesiredSlotWidth(ResolvedTileSize);
	UniformGridPanel->SetMinDesiredSlotHeight(ResolvedTileSize);
	ApplyPanelSlotSizing(UniformGridPanel, ContentGridSize);

	for (UNI_InventorySlot* GridSlot : GridSlots)
	{
		if (IsValid(GridSlot))
		{
			GridSlot->SetDesiredSlotSize(ResolvedTileSize);
		}
	}

	for (const TPair<int32, TObjectPtr<UNI_SlottedItems>>& Pair : SlottedItems)
	{
		if (IsValid(Pair.Value))
		{
			Pair.Value->SetDesiredIconSize(ResolvedTileSize);
		}
	}

	if (UScrollBoxSlot* ScrollBoxSlot = Cast<UScrollBoxSlot>(UniformGridPanel->Slot))
	{
		ScrollBoxSlot->SetHorizontalAlignment(HAlign_Left);
		ScrollBoxSlot->SetVerticalAlignment(VAlign_Top);
	}

	if (UOverlaySlot* OverlaySlot = Cast<UOverlaySlot>(UniformGridPanel->Slot))
	{
		OverlaySlot->SetHorizontalAlignment(HAlign_Left);
		OverlaySlot->SetVerticalAlignment(VAlign_Top);
	}

	if (!IsValid(RuntimeScrollBox))
	{
		if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(UniformGridPanel->Slot))
		{
			CanvasSlot->SetSize(ContentGridSize);
			CanvasSlot->SetAutoSize(false);
		}
		ApplyRootSizeBoxSizing(FrameSize);
		return;
	}

	RuntimeScrollBox->SetOrientation(Orient_Vertical);
	RuntimeScrollBox->SetAllowOverscroll(false);
	RuntimeScrollBox->SetAlwaysShowScrollbar(false);
	RuntimeScrollBox->SetScrollBarVisibility(
		ContentGridSize.Y > ViewportGridSize.Y + 0.5f
			? ESlateVisibility::Visible
			: ESlateVisibility::Collapsed);

	if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(RuntimeScrollBox->Slot))
	{
		CanvasSlot->SetSize(ViewportGridSize);
		CanvasSlot->SetAutoSize(false);
	}
	else if (UOverlaySlot* OverlaySlot = Cast<UOverlaySlot>(RuntimeScrollBox->Slot))
	{
		OverlaySlot->SetHorizontalAlignment(HAlign_Left);
		OverlaySlot->SetVerticalAlignment(VAlign_Top);
	}

	ApplyPanelSlotSizing(RuntimeScrollBox, ViewportGridSize);
	ApplyRootSizeBoxSizing(FrameSize);
}

void UNI_InventoryGrid::EnsureScrollBoxWrapper()
{
	if (!IsValid(UniformGridPanel) || IsValid(RuntimeScrollBox)) return;

	if (UScrollBox* ExistingScrollBox =
		Cast<UScrollBox>(UniformGridPanel->GetParent()))
	{
		RuntimeScrollBox = ExistingScrollBox;
		ApplyGridLayoutSizing();
		return;
	}

	UPanelWidget* Parent = UniformGridPanel->GetParent();
	if (!IsValid(Parent) || !WidgetTree) return;

	UScrollBox* NewScrollBox = WidgetTree->ConstructWidget<UScrollBox>(
		UScrollBox::StaticClass(), FName(TEXT("RuntimeInventoryScrollBox")));
	if (!IsValid(NewScrollBox)) return;

	NewScrollBox->SetVisibility(ESlateVisibility::Visible);

	if (UCanvasPanel* CanvasParent = Cast<UCanvasPanel>(Parent))
	{
		UCanvasPanelSlot* OldCanvasSlot = Cast<UCanvasPanelSlot>(UniformGridPanel->Slot);
		const FAnchors Anchors = OldCanvasSlot
			? OldCanvasSlot->GetAnchors()
			: FAnchors();
		const FVector2D Alignment = OldCanvasSlot
			? OldCanvasSlot->GetAlignment()
			: FVector2D::ZeroVector;
		const FVector2D Position = OldCanvasSlot
			? OldCanvasSlot->GetPosition()
			: FVector2D::ZeroVector;
		FVector2D Size = OldCanvasSlot
			? OldCanvasSlot->GetSize()
			: FVector2D::ZeroVector;
		const bool bAutoSize = OldCanvasSlot ? OldCanvasSlot->GetAutoSize() : true;
		const int32 ZOrder = OldCanvasSlot ? OldCanvasSlot->GetZOrder() : 0;

		if (Size.X <= 0.0f || Size.Y <= 0.0f || bAutoSize)
		{
			const float FallbackTileSize = TileSize > 0.0f ? TileSize : 64.0f;
			Size = GetVisibleGridSize(FallbackTileSize);
		}

		if (!CanvasParent->RemoveChild(UniformGridPanel)) return;

		UCanvasPanelSlot* NewCanvasSlot =
			Cast<UCanvasPanelSlot>(CanvasParent->AddChild(NewScrollBox));
		if (IsValid(NewCanvasSlot))
		{
			NewCanvasSlot->SetAnchors(Anchors);
			NewCanvasSlot->SetAlignment(Alignment);
			NewCanvasSlot->SetPosition(Position);
			NewCanvasSlot->SetSize(Size);
			NewCanvasSlot->SetAutoSize(false);
			NewCanvasSlot->SetZOrder(ZOrder);
		}
	}
	else
	{
		const int32 OriginalChildIndex = Parent->GetChildIndex(UniformGridPanel);
		const UPanelSlot* OldSlot = UniformGridPanel->Slot;

		FMargin SavedPadding(0.0f);
		EHorizontalAlignment SavedHAlign = HAlign_Fill;
		EVerticalAlignment SavedVAlign = VAlign_Fill;
		FSlateChildSize SavedChildSize(ESlateSizeRule::Automatic);
		bool bHasPadding = false;
		bool bHasAlign = false;
		bool bHasChildSize = false;

		if (const UOverlaySlot* OldOverlay = Cast<UOverlaySlot>(OldSlot))
		{
			SavedPadding = OldOverlay->GetPadding();
			SavedHAlign = OldOverlay->GetHorizontalAlignment();
			SavedVAlign = OldOverlay->GetVerticalAlignment();
			bHasPadding = bHasAlign = true;
		}
		else if (const UVerticalBoxSlot* OldVBox = Cast<UVerticalBoxSlot>(OldSlot))
		{
			SavedPadding = OldVBox->GetPadding();
			SavedHAlign = OldVBox->GetHorizontalAlignment();
			SavedVAlign = OldVBox->GetVerticalAlignment();
			SavedChildSize = OldVBox->GetSize();
			bHasPadding = bHasAlign = bHasChildSize = true;
		}
		else if (const UHorizontalBoxSlot* OldHBox = Cast<UHorizontalBoxSlot>(OldSlot))
		{
			SavedPadding = OldHBox->GetPadding();
			SavedHAlign = OldHBox->GetHorizontalAlignment();
			SavedVAlign = OldHBox->GetVerticalAlignment();
			SavedChildSize = OldHBox->GetSize();
			bHasPadding = bHasAlign = bHasChildSize = true;
		}
		else if (const USizeBoxSlot* OldSizeSlot = Cast<USizeBoxSlot>(OldSlot))
		{
			SavedPadding = OldSizeSlot->GetPadding();
			SavedHAlign = OldSizeSlot->GetHorizontalAlignment();
			SavedVAlign = OldSizeSlot->GetVerticalAlignment();
			bHasPadding = bHasAlign = true;
		}
		else if (const UBorderSlot* OldBorderSlot = Cast<UBorderSlot>(OldSlot))
		{
			SavedPadding = OldBorderSlot->GetPadding();
			SavedHAlign = OldBorderSlot->GetHorizontalAlignment();
			SavedVAlign = OldBorderSlot->GetVerticalAlignment();
			bHasPadding = bHasAlign = true;
		}

		UPanelSlot* NewSlot = nullptr;
		if (UContentWidget* ContentParent = Cast<UContentWidget>(Parent))
		{
			NewSlot = ContentParent->SetContent(NewScrollBox);
		}
		else
		{
			if (!Parent->RemoveChild(UniformGridPanel)) return;

			if (OriginalChildIndex >= 0 && OriginalChildIndex < Parent->GetChildrenCount() && !Parent->GetCachedWidget().IsValid())
			{
				NewSlot = Parent->InsertChildAt(OriginalChildIndex, NewScrollBox);
			}
			else if (OriginalChildIndex >= 0 && OriginalChildIndex < Parent->GetChildrenCount())
			{
				NewSlot = Parent->AddChild(NewScrollBox);
				Parent->ShiftChild(OriginalChildIndex, NewScrollBox);
			}
			else
			{
				NewSlot = Parent->AddChild(NewScrollBox);
			}
		}

		if (UOverlaySlot* NewOverlay = Cast<UOverlaySlot>(NewSlot))
		{
			if (bHasPadding) NewOverlay->SetPadding(SavedPadding);
			if (bHasAlign)
			{
				NewOverlay->SetHorizontalAlignment(SavedHAlign);
				NewOverlay->SetVerticalAlignment(SavedVAlign);
			}
		}
		else if (UVerticalBoxSlot* NewVBox = Cast<UVerticalBoxSlot>(NewSlot))
		{
			if (bHasPadding) NewVBox->SetPadding(SavedPadding);
			if (bHasAlign)
			{
				NewVBox->SetHorizontalAlignment(SavedHAlign);
				NewVBox->SetVerticalAlignment(SavedVAlign);
			}
			if (bHasChildSize) NewVBox->SetSize(SavedChildSize);
		}
		else if (UHorizontalBoxSlot* NewHBox = Cast<UHorizontalBoxSlot>(NewSlot))
		{
			if (bHasPadding) NewHBox->SetPadding(SavedPadding);
			if (bHasAlign)
			{
				NewHBox->SetHorizontalAlignment(SavedHAlign);
				NewHBox->SetVerticalAlignment(SavedVAlign);
			}
			if (bHasChildSize) NewHBox->SetSize(SavedChildSize);
		}
		else if (USizeBoxSlot* NewSizeSlot = Cast<USizeBoxSlot>(NewSlot))
		{
			if (bHasPadding) NewSizeSlot->SetPadding(SavedPadding);
			if (bHasAlign)
			{
				NewSizeSlot->SetHorizontalAlignment(SavedHAlign);
				NewSizeSlot->SetVerticalAlignment(SavedVAlign);
			}
		}
		else if (UBorderSlot* NewBorderSlot = Cast<UBorderSlot>(NewSlot))
		{
			if (bHasPadding) NewBorderSlot->SetPadding(SavedPadding);
			if (bHasAlign)
			{
				NewBorderSlot->SetHorizontalAlignment(SavedHAlign);
				NewBorderSlot->SetVerticalAlignment(SavedVAlign);
			}
		}
	}

	NewScrollBox->AddChild(UniformGridPanel);
	RuntimeScrollBox = NewScrollBox;
	ApplyGridLayoutSizing();
}

void UNI_InventoryGrid::EnsureGridSlotCapacity(int32 RequiredSlotCount)
{
	Columns = GetLayoutColumnCount();
	ResolveGridSlotClass();
	if (!IsValid(UniformGridPanel) || !GridSlotClass || Columns <= 0) return;

	RequiredSlotCount = FMath::Max(0, RequiredSlotCount);
	while (GridSlots.Num() < RequiredSlotCount)
	{
		const int32 SlotIndex = GridSlots.Num();
		const int32 Row = SlotIndex / Columns;
		const int32 Column = SlotIndex % Columns;

		UNI_InventorySlot* GridSlot =
			CreateWidget<UNI_InventorySlot>(this, GridSlotClass);
		if (!IsValid(GridSlot)) return;

		GridSlot->SetDesiredSlotSize(GetResolvedTileSize());

		// GridSlot 必须始终绘制在 SlottedItem 之下：UniformGridPanel 同一格子内按子级
		// 顺序绘制，容量增长时若把新 GridSlot 追加到已有 SlottedItem 之后，其状态画笔
		// （Occupied 近乎不透明）会盖住物品图标。这里插到第一个 SlottedItem 之前。
		int32 InsertIndex = UniformGridPanel->GetChildrenCount();
		for (int32 ChildIndex = 0; ChildIndex < UniformGridPanel->GetChildrenCount(); ++ChildIndex)
		{
			if (Cast<UNI_SlottedItems>(UniformGridPanel->GetChildAt(ChildIndex)) != nullptr)
			{
				InsertIndex = ChildIndex;
				break;
			}
		}

		UUniformGridSlot* UniformGridSlot =
			Cast<UUniformGridSlot>(UniformGridPanel->InsertChildAt(InsertIndex, GridSlot));
		if (IsValid(UniformGridSlot))
		{
			UniformGridSlot->SetRow(Row);
			UniformGridSlot->SetColumn(Column);
			UniformGridSlot->SetHorizontalAlignment(HAlign_Fill);
			UniformGridSlot->SetVerticalAlignment(VAlign_Fill);
		}

		GridSlot->SetTileIndex(SlotIndex);
		GridSlot->OnGridSlotClicked.AddDynamic(
			this, &UNI_InventoryGrid::OnGridSlotClicked);
		GridSlot->OnGridSlotMouseUp.AddDynamic(
			this, &UNI_InventoryGrid::OnGridSlotMouseUp);
		GridSlot->OnGridSlotHovered.AddDynamic(
			this, &UNI_InventoryGrid::OnGridSlotHovered);
		GridSlot->OnGridSlotUnhovered.AddDynamic(
			this, &UNI_InventoryGrid::OnGridSlotUnhovered);
		GridSlots.Add(GridSlot);
	}

	ApplyGridLayoutSizing();
}

void UNI_InventoryGrid::NormalizeGridSlotPaintOrder()
{
	if (!IsValid(UniformGridPanel)) return;

	// 自愈：一旦发现 GridSlot 出现在任何 SlottedItem 之后（历史会话或其他代码路径
	// 追加导致），把这类 GridSlot 逐个移回所有 SlottedItem 之前，保证物品图标可见。
	while (true)
	{
		const int32 ChildCount = UniformGridPanel->GetChildrenCount();
		int32 FirstItemIndex = INDEX_NONE;
		int32 OutOfOrderSlotIndex = INDEX_NONE;
		for (int32 Index = 0; Index < ChildCount; ++Index)
		{
			UWidget* Child = UniformGridPanel->GetChildAt(Index);
			if (Cast<UNI_SlottedItems>(Child) != nullptr)
			{
				if (FirstItemIndex == INDEX_NONE)
				{
					FirstItemIndex = Index;
				}
			}
			else if (FirstItemIndex != INDEX_NONE &&
					 Cast<UNI_InventorySlot>(Child) != nullptr)
			{
				OutOfOrderSlotIndex = Index;
			}
		}

		if (OutOfOrderSlotIndex == INDEX_NONE)
		{
			break;
		}

		UWidget* OutOfOrderChild = UniformGridPanel->GetChildAt(OutOfOrderSlotIndex);
		UNI_InventorySlot* OutOfOrderSlot = Cast<UNI_InventorySlot>(OutOfOrderChild);
		UUniformGridSlot* OldSlot = OutOfOrderSlot
			? Cast<UUniformGridSlot>(OutOfOrderSlot->Slot)
			: nullptr;
		const int32 Row = OldSlot ? OldSlot->GetRow() : 0;
		const int32 Column = OldSlot ? OldSlot->GetColumn() : 0;

		UniformGridPanel->RemoveChildAt(OutOfOrderSlotIndex);
		UUniformGridSlot* NewSlot = Cast<UUniformGridSlot>(
			UniformGridPanel->InsertChildAt(FirstItemIndex, OutOfOrderChild));
		if (IsValid(NewSlot))
		{
			NewSlot->SetRow(Row);
			NewSlot->SetColumn(Column);
			NewSlot->SetHorizontalAlignment(HAlign_Fill);
			NewSlot->SetVerticalAlignment(VAlign_Fill);
		}
	}
}

UWidget* UNI_InventoryGrid::GetGridBoundaryWidget() const
{
	return IsValid(RuntimeScrollBox)
		? Cast<UWidget>(RuntimeScrollBox.Get())
		: Cast<UWidget>(UniformGridPanel.Get());
}

void UNI_InventoryGrid::SetGridPanelVisibility(ESlateVisibility NewVisibility)
{
	if (IsValid(RuntimeScrollBox))
	{
		RuntimeScrollBox->SetVisibility(NewVisibility);
		if (IsValid(UniformGridPanel) &&
			UniformGridPanel->GetVisibility() != ESlateVisibility::Visible)
		{
			UniformGridPanel->SetVisibility(ESlateVisibility::Visible);
		}
		return;
	}

	if (IsValid(UniformGridPanel))
	{
		UniformGridPanel->SetVisibility(NewVisibility);
	}
}

FNI_SlotAvailabilityResult UNI_InventoryGrid::HasRoomForItem(UNI_InventoryItem* Item, const int32 StackCountOverride)
{
	if (!IsValid(Item)) return FNI_SlotAvailabilityResult();
	return HasRoomForItem(Item->GetItemManifest(), StackCountOverride);
}

bool UNI_InventoryGrid::CurrentExitedGrid(const FVector2D& BoundaryPos, const FVector2D& BoundarySize, const FVector2D& Location)
{
	bLastMouseWithGrid = bMouseWithGrid;
	bMouseWithGrid = UNI_WidgetUtils::IsWithinBounds(BoundaryPos, BoundarySize, Location);
	if (!bMouseWithGrid && bLastMouseWithGrid)
	{
		UnHighLightSlots(LastHighLightedIndex);
		LastHighLightedIndex = INDEX_NONE;
		return true;
	}
	return false;
}

void UNI_InventoryGrid::PutDownOnIndex(const int32 Index)
{
	if (LastHighLightedIndex != INDEX_NONE)
	{
		UnHighLightSlots(LastHighLightedIndex);
		LastHighLightedIndex = INDEX_NONE;
	}
	if (UNI_InventoryBaseComponent* DragController = GetDragControllerInventory())
	{
		DragController->CommitLocalDragToInventory(InventoryComponent.Get(), Index);
	}
	RefreshInventoryView();
}

void UNI_InventoryGrid::ClearHoverItem()
{
	if (LastHighLightedIndex != INDEX_NONE)
	{
		UnHighLightSlots(LastHighLightedIndex);
		LastHighLightedIndex = INDEX_NONE;
	}
	if (UNI_InventoryBaseComponent* DragController = GetDragControllerInventory())
	{
		DragController->ClearLocalDrag(true);
	}
	HoverItem = nullptr;
	RefreshInventoryView();
}

void UNI_InventoryGrid::OnHide()
{
	ClearHoverItem();
}

void UNI_InventoryGrid::ChangeHoverType(const int32 Index, const ENI_GridSlotState& State)
{
	UnHighLightSlots(LastHighLightedIndex);
	if (GridSlots.IsValidIndex(Index) && IsValid(GridSlots[Index]))
	{
		UNI_InventorySlot* GridSlot = GridSlots[Index];
		switch (State)
		{
		case ENI_GridSlotState::Occupied:
			GridSlot->SetOccupiedTexture();
			break;
		case ENI_GridSlotState::Unoccupied:
			GridSlot->SetUnoccupiedTexture();
			break;
		case ENI_GridSlotState::Selected:
			GridSlot->SetSelectedTexture();
			break;
		case ENI_GridSlotState::GrayedOut:
			GridSlot->SetGrayedOutTexture();
			break;
		};
		LastHighLightedIndex = Index;
	}
}

bool UNI_InventoryGrid::IsSameStackable(const UNI_InventoryItem* ClickedInventoryItem) const
{
	if (!IsValid(ClickedInventoryItem) || !IsValid(HoverItem)) return false;
	const bool bIsSameItem = ClickedInventoryItem == HoverItem->GetInventoryItem();
	const bool bIsStackable = ClickedInventoryItem->IsStackable();
	const bool bIsSameType = ClickedInventoryItem->GetItemManifest().GetItemTypeTag().MatchesTagExact(HoverItem->GetItemType());
	return bIsSameItem && bIsStackable && bIsSameType;
}

void UNI_InventoryGrid::CreateItemPopUp(const int32 GridIndex)
{
	if (InventoryComponent.IsValid() && InventoryComponent->IsShopInventory()) return;
	if (OwningInventoryWidget.IsValid() && !OwningInventoryWidget->AllowsItemContextMenu()) return;

	ResolveItemPopUpClass();
	if (!GridSlots.IsValidIndex(GridIndex) || !IsValid(GridSlots[GridIndex]) || !ItemPopUpClass) return;

	CloseItemPopUp();

	UNI_InventoryItem* ClickedInventoryItem = GridSlots[GridIndex]->GetInventoryItem();
	if (!IsValid(ClickedInventoryItem)) return;

	ItemPopUp = CreateWidget<UNI_ItemPopUp>(GetOwningPlayer(), ItemPopUpClass);
	if (!IsValid(ItemPopUp)) return;

	PopUpGridIndex = GridIndex;
	PopUpTargetItem = ClickedInventoryItem;
	ItemPopUp->OnPopUpDestructed.AddUniqueDynamic(this, &UNI_InventoryGrid::HandleItemPopUpDestructed);
	GridSlots[GridIndex]->SetItemPopUp(ItemPopUp);

	if (OwningCanvasPanel.IsValid())
	{
		OwningCanvasPanel->AddChild(ItemPopUp);
	}
	else
	{
		CloseItemPopUp();
		return;
	}

	UCanvasPanelSlot* CanvasSlot = UWidgetLayoutLibrary::SlotAsCanvasSlot(ItemPopUp);
	if (!IsValid(CanvasSlot))
	{
		CloseItemPopUp();
		return;
	}

	const int32 SliderMax = GridSlots[GridIndex]->GetStackCount() - 1;
	if (ClickedInventoryItem->IsStackable() && SliderMax > 0)
	{
		ItemPopUp->ShowSplitButton();
		ItemPopUp->SetSliderParams(static_cast<float>(SliderMax), static_cast<float>(FMath::Max(1, GridSlots[GridIndex]->GetStackCount() / 2)));
		ItemPopUp->OnSplit.BindDynamic(this, &UNI_InventoryGrid::OnPopUpMenuSplit);
	}
	else
	{
		ItemPopUp->CollapseSplitButton();
	}

	ItemPopUp->OnDrop.BindDynamic(this, &UNI_InventoryGrid::OnPopUpMenuDrop);
	const FNI_ConsumableFragment* ConsumableFrag = ClickedInventoryItem->GetItemManifest().GetFragment<FNI_ConsumableFragment>();
	const bool bCanConsumeItem =
		ConsumableFrag != nullptr &&
		UNI_DeveloperSettings::GetActiveConfig().ItemStateAndEquipment.bEnableItemConsumption &&
		ConsumableFrag->CanConsume(GetOwningPlayer());
	if (bCanConsumeItem)
	{
		ItemPopUp->ShowConsumeButton();
		ItemPopUp->OnConsume.BindDynamic(this, &UNI_InventoryGrid::OnPopUpMenuConsume);
	}
	else
	{
		ItemPopUp->CollapseConsumeButton();
	}

	const bool bCanOpenContainer =
		InventoryComponent.IsValid() &&
		!InventoryComponent->IsShopInventory() &&
		ClickedInventoryItem->GetItemManifest().GetFragment<FNI_ContainerFragment>() != nullptr;
	if (bCanOpenContainer)
	{
		ItemPopUp->ShowOpenButton();
		ItemPopUp->OnOpen.BindDynamic(this, &UNI_InventoryGrid::OnPopUpMenuOpen);
	}
	else
	{
		ItemPopUp->CollapseOpenButton();
	}

	ItemPopUp->ForceLayoutPrepass();
	const FVector2D MousePosition = UWidgetLayoutLibrary::GetMousePositionOnViewport(GetOwningPlayer());
	const FVector2D CanvasViewportPos = UNI_WidgetUtils::GetWidgetPosition(OwningCanvasPanel.Get());
	const FVector2D LocalMousePos = MousePosition - CanvasViewportPos;
	const FVector2D CanvasSize = UNI_WidgetUtils::GetWidgetSize(OwningCanvasPanel.Get());
	const FVector2D PopUpSize = ItemPopUp->GetBoxSize();
	const FVector2D ClampedPosition = UNI_WidgetUtils::GetClampedWidgetPosition(CanvasSize, PopUpSize, LocalMousePos - ItemPopUpOffset);
	CanvasSlot->SetPosition(ClampedPosition);
	CanvasSlot->SetSize(PopUpSize);
	CanvasSlot->SetZOrder(10);
	ItemPopUp->SetVisibility(ESlateVisibility::Visible);
}

void UNI_InventoryGrid::CloseItemPopUp()
{
	if (IsValid(ItemPopUp))
	{
		ItemPopUp->OnPopUpDestructed.RemoveDynamic(this, &UNI_InventoryGrid::HandleItemPopUpDestructed);
		ItemPopUp->RemoveFromParent();
	}

	for (UNI_InventorySlot* GridSlot : GridSlots)
	{
		if (IsValid(GridSlot))
		{
			GridSlot->SetItemPopUp(nullptr);
		}
	}

	ItemPopUp = nullptr;
	PopUpGridIndex = INDEX_NONE;
	PopUpTargetItem.Reset();
}

void UNI_InventoryGrid::HandleItemPopUpDestructed(UUserWidget* Menu)
{
	if (Menu != ItemPopUp) return;
	ItemPopUp = nullptr;
	PopUpGridIndex = INDEX_NONE;
	PopUpTargetItem.Reset();
}

void UNI_InventoryGrid::DropItem()
{
	if (UNI_InventoryBaseComponent* DragController = GetDragControllerInventory())
	{
		DragController->DropLocalDragToWorld();
	}
	RefreshInventoryView();
}

void UNI_InventoryGrid::PutHoverItemBack()
{
	ClearHoverItem();
}

void UNI_InventoryGrid::OnSlottedItemClicked(int32 GridIndex, const FPointerEvent& MouseEvent)
{
	if (!GridSlots.IsValidIndex(GridIndex) || !IsValid(GridSlots[GridIndex])) return;
	UNI_InventoryItem* ClickedInventoryItem = GridSlots[GridIndex]->GetInventoryItem();
	if (!IsValid(ClickedInventoryItem)) return;

	if (MouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		if (HasActiveDrag())
		{
			ClearHoverItem();
			return;
		}

		if (InventoryComponent.IsValid() && InventoryComponent->IsShopInventory()) return;
		if (OwningInventoryWidget.IsValid() && !OwningInventoryWidget->AllowsItemContextMenu()) return;

		if (OwningInventoryWidget.IsValid())
		{
			OwningInventoryWidget->OnItemUnHovered();
		}
		CreateItemPopUp(GridIndex);
		return;
	}

	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) return;
	CloseItemPopUp();

	if (!HasActiveDrag())
	{
		if (MouseEvent.IsShiftDown())
		{
			if (InventoryComponent.IsValid() && InventoryComponent->IsShopInventory())
			{
				UNI_InventoryBaseComponent* BuyerInv = GetDragControllerInventory();
				if (IsValid(BuyerInv) && BuyerInv != InventoryComponent.Get())
				{
					const int32 ShopSlot = GridSlots[GridIndex]->GetUpperLeftIndex() != INDEX_NONE
						? GridSlots[GridIndex]->GetUpperLeftIndex()
						: GridIndex;
					ENI_InventoryTransactionFailureReason FailureReason = ENI_InventoryTransactionFailureReason::None;
					int32 UnitPrice = 0;
					if (!BuyerInv->CanBuyerPurchaseFromShopSlot(InventoryComponent.Get(), ShopSlot, 1, FailureReason, UnitPrice))
					{
						BuyerInv->NotifyRejectedShopPreview(ENI_InventoryTransactionType::Buy, FailureReason, ClickedInventoryItem, 1, UnitPrice);
						return;
					}
				}
			}

			if (OwningInventoryWidget.IsValid())
			{
				OwningInventoryWidget->OnItemUnHovered();
			}
			if (UNI_InventoryBaseComponent* DragController =
					GetDragControllerInventory())
			{
				const int32 UpperLeftIndex =
					GridSlots[GridIndex]->GetUpperLeftIndex();
				DragController->RequestQuickTransferItem(
					InventoryComponent.Get(), UpperLeftIndex);
				RefreshInventoryView();
			}
			return;
		}

		Pickup(ClickedInventoryItem, GridIndex);
		if (UNI_InventoryBaseComponent* DragController = GetDragControllerInventory())
		{
			DragController->SetLocalDragStartScreenPosition(MouseEvent.GetScreenSpacePosition());
		}
		return;
	}

	if (UNI_InventoryBaseComponent* DragController = GetDragControllerInventory())
	{
		const bool bSameShopGrid = InventoryComponent.IsValid() &&
			InventoryComponent->IsShopInventory() &&
			DragController->GetLocalDragSourceInventory() == InventoryComponent.Get();
		if (bSameShopGrid ||
			(!DragController->IsLocalDragFromEquipment() &&
			 DragController->GetLocalDragSourceInventory() == InventoryComponent &&
			 DragController->GetLocalDragSourceSlotIndex() == GridIndex))
		{
			ClearHoverItem();
			return;
		}

		DragController->CommitLocalDragToInventory(InventoryComponent.Get(),
			GridIndex);
		RefreshInventoryView();
	}
}

void UNI_InventoryGrid::OnSlottedItemMouseUp(int32 GridIndex, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) return;
	if (!HasActiveDrag()) return;
	if (!GridSlots.IsValidIndex(GridIndex) || !IsValid(GridSlots[GridIndex])) return;

	if (UNI_InventoryBaseComponent* DragController = GetDragControllerInventory())
	{
		if (!DragController->ShouldCommitLocalDragOnMouseUp(
			MouseEvent.GetScreenSpacePosition(), InventoryComponent.Get(), GridIndex))
		{
			return;
		}

		const bool bSameShopGrid = InventoryComponent.IsValid() &&
			InventoryComponent->IsShopInventory() &&
			DragController->GetLocalDragSourceInventory() == InventoryComponent.Get();
		if (bSameShopGrid)
		{
			ClearHoverItem();
			return;
		}

		PutDownOnIndex(GridIndex);
	}
}

void UNI_InventoryGrid::OnGridSlotClicked(int32 GridIndex, const FPointerEvent& MouseEvent)
{
	CloseItemPopUp();
	if (!HasActiveDrag()) return;
	if (!GridSlots.IsValidIndex(GridIndex) || !IsValid(GridSlots[GridIndex])) return;
	if (MouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		ClearHoverItem();
		return;
	}
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) return;

	if (UNI_InventoryBaseComponent* DragController = GetDragControllerInventory())
	{
		const bool bSameShopGrid = InventoryComponent.IsValid() &&
			InventoryComponent->IsShopInventory() &&
			DragController->GetLocalDragSourceInventory() == InventoryComponent.Get();
		if (bSameShopGrid ||
			(!DragController->IsLocalDragFromEquipment() &&
			 DragController->GetLocalDragSourceInventory() == InventoryComponent &&
			 DragController->GetLocalDragSourceSlotIndex() == GridIndex))
		{
			ClearHoverItem();
			return;
		}
	}

	PutDownOnIndex(GridIndex);
}

void UNI_InventoryGrid::OnGridSlotMouseUp(int32 GridIndex, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton) return;
	if (!HasActiveDrag()) return;
	if (!GridSlots.IsValidIndex(GridIndex) || !IsValid(GridSlots[GridIndex])) return;

	if (UNI_InventoryBaseComponent* DragController = GetDragControllerInventory())
	{
		if (!DragController->ShouldCommitLocalDragOnMouseUp(
			MouseEvent.GetScreenSpacePosition(), InventoryComponent.Get(), GridIndex))
		{
			return;
		}

		const bool bSameShopGrid = InventoryComponent.IsValid() &&
			InventoryComponent->IsShopInventory() &&
			DragController->GetLocalDragSourceInventory() == InventoryComponent.Get();
		if (bSameShopGrid)
		{
			ClearHoverItem();
			return;
		}

		PutDownOnIndex(GridIndex);
	}
}

void UNI_InventoryGrid::OnGridSlotHovered(int32 GridIndex, const FPointerEvent& MouseEvent)
{
	if (HasActiveDrag()) return;
	if (!GridSlots.IsValidIndex(GridIndex) || !IsValid(GridSlots[GridIndex])) return;

	UNI_InventorySlot* GridSlot = GridSlots[GridIndex];
	if (GridSlot->IsAvailable())
		GridSlot->SetOccupiedTexture();
}

void UNI_InventoryGrid::OnGridSlotUnhovered(int32 GridIndex, const FPointerEvent& MouseEvent)
{
	if (HasActiveDrag()) return;
	if (!GridSlots.IsValidIndex(GridIndex) || !IsValid(GridSlots[GridIndex])) return;

	UNI_InventorySlot* GridSlot = GridSlots[GridIndex];
	if (GridSlot->IsAvailable())
		GridSlot->SetUnoccupiedTexture();
}

void UNI_InventoryGrid::OnPopUpMenuSplit(int32 SplitAmount, int32 Index)
{
	if (SplitAmount <= 0) return;
	if (!GridSlots.IsValidIndex(Index) || !IsValid(GridSlots[Index])) return;
	UNI_InventoryItem* RightClickedItem = GridSlots[Index]->GetInventoryItem();
	if (!IsValid(RightClickedItem) || !RightClickedItem->IsStackable()) return;

	const int32 UpperLeftIndex = GridSlots[Index]->GetUpperLeftIndex();
	TSubclassOf<UNI_HoverItem> ResolvedHoverClass = ResolveHoverItemClass();
	if (UNI_InventoryBaseComponent* DragController = GetDragControllerInventory())
	{
		DragController->BeginLocalDrag(InventoryComponent.Get(), RightClickedItem,
			UpperLeftIndex, SplitAmount, ResolvedHoverClass, GetResolvedTileSize());
		HoverItem = DragController->GetLocalDragHoverWidget();
		if (IsValid(HoverItem)) HoverItem->SetPreviousGridIndex(UpperLeftIndex);
	}
	RefreshInventoryView();
}

void UNI_InventoryGrid::OnPopUpMenuDrop(int32 Index)
{
	if (!GridSlots.IsValidIndex(Index) || !IsValid(GridSlots[Index])) return;
	UNI_InventoryItem* RightClickedItem = GridSlots[Index]->GetInventoryItem();
	if (!IsValid(RightClickedItem)) return;
	const int32 UpperLeftIndex = GridSlots[Index]->GetUpperLeftIndex();
	if (UNI_InventoryBaseComponent* DragController = GetDragControllerInventory())
	{
		const int32 DropCount = (RightClickedItem->IsStackable() && GridSlots.IsValidIndex(UpperLeftIndex) && IsValid(GridSlots[UpperLeftIndex]))
			? GridSlots[UpperLeftIndex]->GetStackCount()
			: 1;
		DragController->RequestDropItemFromInventory(InventoryComponent.Get(),
			UpperLeftIndex, DropCount);
	}
}

void UNI_InventoryGrid::OnPopUpMenuConsume(int32 Index)
{
	if (!GridSlots.IsValidIndex(Index) || !IsValid(GridSlots[Index])) return;
	UNI_InventoryItem* RightClickedItem = GridSlots[Index]->GetInventoryItem();
	if (!IsValid(RightClickedItem)) return;
	if (!RightClickedItem->GetItemManifest().GetFragment<FNI_ConsumableFragment>()) return;

	const int32 UpperLeftIndex = GridSlots[Index]->GetUpperLeftIndex();
	if (UNI_InventoryBaseComponent* DragController = GetDragControllerInventory())
	{
		DragController->RequestConsumeItemFromInventory(InventoryComponent.Get(),
			UpperLeftIndex);
	}
}

void UNI_InventoryGrid::OnPopUpMenuOpen(int32 Index)
{
	if (!GridSlots.IsValidIndex(Index) || !IsValid(GridSlots[Index])) return;
	UNI_InventoryItem* RightClickedItem = GridSlots[Index]->GetInventoryItem();
	if (!IsValid(RightClickedItem)) return;
	if (!RightClickedItem->GetItemManifest().GetFragment<FNI_ContainerFragment>()) return;
	if (!InventoryComponent.IsValid() || InventoryComponent->IsShopInventory()) return;

	if (UNI_InventoryBaseComponent* DragController = GetDragControllerInventory())
	{
		DragController->RequestOpenItemContainer(InventoryComponent.Get(), RightClickedItem->GetItemInstanceId());
	}
}

void UNI_InventoryGrid::RefreshLocalDragBinding()
{
	UNI_InventoryBaseComponent* DesiredController = GetDragControllerInventory();
	if (BoundDragControllerInventory.Get() == DesiredController && LocalDragStateChangedHandle.IsValid()) return;

	UnbindLocalDragDelegate();
	if (!IsValid(DesiredController)) return;

	BoundDragControllerInventory = DesiredController;
	LocalDragStateChangedHandle = DesiredController->OnLocalDragStateChanged.AddUObject(
		this, &UNI_InventoryGrid::HandleLocalDragStateChanged);
}

void UNI_InventoryGrid::UnbindLocalDragDelegate()
{
	if (BoundDragControllerInventory.IsValid() && LocalDragStateChangedHandle.IsValid())
	{
		BoundDragControllerInventory->OnLocalDragStateChanged.Remove(LocalDragStateChangedHandle);
	}
	LocalDragStateChangedHandle.Reset();
	BoundDragControllerInventory.Reset();
}

void UNI_InventoryGrid::RefreshBuyerMoneyBinding()
{
	UNI_InventoryBaseComponent* DesiredBuyer = nullptr;
	if (InventoryComponent.IsValid() && InventoryComponent->IsShopInventory())
	{
		UNI_InventoryBaseComponent* CandidateBuyer = InteractionControllerInventory.IsValid()
			? InteractionControllerInventory.Get()
			: GetDragControllerInventory();
		if (IsValid(CandidateBuyer) && CandidateBuyer != InventoryComponent.Get())
		{
			DesiredBuyer = CandidateBuyer;
		}
	}

	if (BoundBuyerMoneyInventory.Get() == DesiredBuyer) return;

	UnbindBuyerMoneyDelegate();
	if (!IsValid(DesiredBuyer)) return;

	BoundBuyerMoneyInventory = DesiredBuyer;
	DesiredBuyer->OnMoneyChanged.AddUniqueDynamic(
		this, &UNI_InventoryGrid::HandleBuyerMoneyChanged);
}

void UNI_InventoryGrid::UnbindBuyerMoneyDelegate()
{
	if (BoundBuyerMoneyInventory.IsValid())
	{
		BoundBuyerMoneyInventory->OnMoneyChanged.RemoveDynamic(
			this, &UNI_InventoryGrid::HandleBuyerMoneyChanged);
	}
	BoundBuyerMoneyInventory.Reset();
}

void UNI_InventoryGrid::HandleBuyerMoneyChanged(int32 OldMoney, int32 NewMoney)
{
	(void)OldMoney;
	(void)NewMoney;
	if (!IsVisible() || !InventoryComponent.IsValid() || !InventoryComponent->IsShopInventory()) return;
	RefreshInventoryView();
}

void UNI_InventoryGrid::RefreshTransactionFeedbackBinding()
{
	UNI_InventoryBaseComponent* DesiredController = GetDragControllerInventory();
	if (BoundTransactionControllerInventory.Get() == DesiredController) return;

	UnbindTransactionFeedbackDelegate();
	if (!IsValid(DesiredController)) return;

	BoundTransactionControllerInventory = DesiredController;
	DesiredController->OnInventoryTransactionCompleted.AddUniqueDynamic(
		this, &UNI_InventoryGrid::HandleInventoryTransactionCompleted);
}

void UNI_InventoryGrid::UnbindTransactionFeedbackDelegate()
{
	if (BoundTransactionControllerInventory.IsValid())
	{
		BoundTransactionControllerInventory->OnInventoryTransactionCompleted.RemoveDynamic(
			this, &UNI_InventoryGrid::HandleInventoryTransactionCompleted);
	}
	BoundTransactionControllerInventory.Reset();
}

void UNI_InventoryGrid::HandleInventoryTransactionCompleted(
	const FNI_InventoryTransactionResult& Result)
{
	if (Result.bSuccess || !IsVisible() || !InventoryComponent.IsValid()) return;
	OnInventoryTransactionFeedback(Result);
}

void UNI_InventoryGrid::HandleLocalDragStateChanged(bool bHasDragItem)
{
	if (!bHasDragItem)
	{
		if (LastHighLightedIndex != INDEX_NONE)
		{
			UnHighLightSlots(LastHighLightedIndex);
			LastHighLightedIndex = INDEX_NONE;
		}
		TileParams = FNI_TileParameters();
		LastTileParams = FNI_TileParameters();
		HoverItem = nullptr;
	}
	if (!IsVisible() || !InventoryComponent.IsValid()) return;
	if (!bHasDragItem)
	{
		// 拖拽结束（放回/提交/取消）后刷新整个网格视图，彻底清除源槽 Selected 高亮与半透明态
		RefreshInventoryView();
		return;
	}
	RefreshSlotFilterVisuals();
}

void UNI_InventoryGrid::OnInventoryMenuToggled(bool bIsOpen)
{
	if (!bIsOpen)
	{
		OnHide();
		SetGridPanelVisibility(ESlateVisibility::Collapsed);
	}
	else
	{
		if (!IsVisible()) return;
		SetGridPanelVisibility(ESlateVisibility::Visible);
		InvalidateCachedLayout();
		ApplyGridLayoutSizing();
		RefreshInventoryView();
		ForceLayoutPrepass();
	}
}

bool UNI_InventoryGrid::MatchesCategory(const UNI_InventoryItem* Item) const
{
   if (!IsValid(Item)) return false;
	if (ItemCategory == ENI_ItemCategory::None) return true;
	return Item->GetItemManifest().GetItemCategory() == ItemCategory;
}

bool UNI_InventoryGrid::ShouldHideForShopInteraction(
	const UNI_InventoryItem* Item) const
{
	if (!IsValid(Item)) return false;
	if (!InteractionControllerInventory.IsValid() || !InteractionControllerInventory->HasActiveInventoryInteraction()) return false;

	const UNI_InventoryBaseComponent* TargetInventory =
		InteractionControllerInventory->GetActiveInteractionTargetInventory();
	if (!IsValid(TargetInventory) || !TargetInventory->IsShopInventory()) return false;

	if (TargetInventory->IsAllowZeroPriceSale()) return false;

	return UNI_InventoryBaseComponent::IsItemNonSellable(this, Item);
}

namespace
{
	FText FormatFilterTagShortName(const FGameplayTag& Tag)
	{
		const TMap<FGameplayTag, FText>& DisplayOverrides =
			UNI_DeveloperSettings::GetActiveConfig().FilterTagDisplayNameOverrides;
		if (const FText* DirectOverride = DisplayOverrides.Find(Tag))
		{
			if (!DirectOverride->IsEmpty()) return *DirectOverride;
		}

		const FString Raw = Tag.ToString();
		FString Leaf = Raw;
		int32 LastDot = INDEX_NONE;
		if (Raw.FindLastChar(TEXT('.'), LastDot))
		{
			Leaf = Raw.Mid(LastDot + 1);
		}
		return FText::FromString(Leaf);
	}

	FText SummarizeTagContainerShort(const FGameplayTagContainer& Tags)
	{
		TArray<FString> Parts;
		for (const FGameplayTag& Tag : Tags)
		{
			Parts.Add(FormatFilterTagShortName(Tag).ToString());
			if (Parts.Num() >= 2) break;
		}
		return FText::FromString(FString::Join(Parts, TEXT("/")));
	}
}

void UNI_InventoryGrid::RefreshSlotFilterVisuals()
{
	if (!IsVisible()) return;

	const int32 ActiveSlotCount = GetEffectiveSlotCount();
	if (!InventoryComponent.IsValid())
	{
		for (UNI_InventorySlot* GridSlot : GridSlots)
		{
			if (IsValid(GridSlot)) GridSlot->SetSlotFilterVisual(false, false, FText::GetEmpty(), FText::GetEmpty(), 0);
		}
		return;
	}

	const TArray<FNI_SlotFilterRule>& Rules = InventoryComponent->GetSlotFilterRules();
	const FGameplayTagContainer& ContainerAllowed = InventoryComponent->GetContainerAllowedItemTags();
	const FGameplayTagContainer& ContainerBlocked = InventoryComponent->GetContainerBlockedItemTags();
	const bool bHasContainerAdmission = !InventoryComponent->GetItemAdmissionFilter().IsEmpty();

	UNI_InventoryBaseComponent* DragController = GetDragControllerInventory();
	const bool bEquipmentDrag = HasActiveDrag() && IsValid(DragController) && DragController->IsLocalDragFromEquipment();
	UNI_InventoryItem* DraggedItem = HasActiveDrag() && IsValid(DragController) && !bEquipmentDrag
		? DragController->GetLocalDragItem()
		: nullptr;
	UNI_InventoryBaseComponent* DragSourceInv = IsValid(DragController)
		? DragController->GetLocalDragSourceInventory()
		: nullptr;
	const bool bSameShopDrag = InventoryComponent->IsShopInventory() &&
		DragSourceInv == InventoryComponent.Get();

	for (int32 SlotIndex = 0; SlotIndex < ActiveSlotCount && SlotIndex < GridSlots.Num(); ++SlotIndex)
	{
		UNI_InventorySlot* GridSlot = GridSlots[SlotIndex];
		if (!IsValid(GridSlot)) continue;

		FGameplayTagContainer AllowedTags = ContainerAllowed;
		FGameplayTagContainer BlockedTags = ContainerBlocked;
		for (const FNI_SlotFilterRule& Rule : Rules)
		{
			if (!Rule.AppliesToSlot(SlotIndex)) continue;
			AllowedTags.AppendTags(Rule.AllowedItemTags);
			BlockedTags.AppendTags(Rule.BlockedItemTags);
		}

		const bool bHasWhitelist = !AllowedTags.IsEmpty() || bHasContainerAdmission;
		const bool bHasBlacklist = !BlockedTags.IsEmpty();
		const bool bHasRule = bHasWhitelist || bHasBlacklist;

		FText BadgeText = FText::GetEmpty();
		TArray<FString> TooltipLines;
		if (!AllowedTags.IsEmpty())
		{
			BadgeText = FText::Format(
				NSLOCTEXT("NormalInventory", "SlotFilterAllowBadge", "限:{0}"),
				SummarizeTagContainerShort(AllowedTags));
			TooltipLines.Add(FText::Format(
				NSLOCTEXT("NormalInventory", "SlotFilterAllowTooltip", "仅允许放入: {0}"),
				FText::FromString(AllowedTags.ToStringSimple())).ToString());
		}
		else if (bHasContainerAdmission)
		{
			BadgeText = NSLOCTEXT("NormalInventory", "SlotFilterDedicatedBadge", "限:专用");
			TooltipLines.Add(NSLOCTEXT("NormalInventory", "SlotFilterDedicatedTooltip", "受容器专用标签过滤规则限制").ToString());
		}

		if (!BlockedTags.IsEmpty())
		{
			const FText BlockBadge = FText::Format(
				NSLOCTEXT("NormalInventory", "SlotFilterBlockBadge", "禁:{0}"),
				SummarizeTagContainerShort(BlockedTags));
			BadgeText = BadgeText.IsEmpty()
				? BlockBadge
				: FText::Format(NSLOCTEXT("NormalInventory", "SlotFilterCombinedBadge", "{0} {1}"), BadgeText, BlockBadge);
			TooltipLines.Add(FText::Format(
				NSLOCTEXT("NormalInventory", "SlotFilterBlockTooltip", "禁止放入: {0}"),
				FText::FromString(BlockedTags.ToStringSimple())).ToString());
		}

		int32 DragMatchState = 0;
		if (bEquipmentDrag && IsValid(DragController))
		{
			const bool bAccepted = InventoryComponent->CanAcceptDraggedManifestAtSlot(
				DragSourceInv, DragController->GetLocalDragSourceEquipmentManifest(), SlotIndex);
			if (!bAccepted)
			{
				DragMatchState = -1;
			}
			else if (bHasRule)
			{
				DragMatchState = 1;
			}
		}
		else if (IsValid(DraggedItem) && !bSameShopDrag)
		{
			const bool bAccepted = InventoryComponent->CanAcceptDraggedItemAtSlot(
				DragSourceInv, DraggedItem, SlotIndex);
			if (!bAccepted)
			{
				DragMatchState = -1;
			}
			else if (bHasRule)
			{
				DragMatchState = 1;
			}
		}

		const bool bShowAsWhitelist = !AllowedTags.IsEmpty() || bHasContainerAdmission;
		GridSlot->SetSlotFilterVisual(
			bHasRule,
			bShowAsWhitelist,
			BadgeText,
			FText::FromString(FString::Join(TooltipLines, TEXT("\n"))),
			DragMatchState);
	}
}
