// Copyright @Xilan

#include "UI/NI_HotbarWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Data/NI_InventoryItem.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Types/NI_ItemFragment.h"
#include "Types/NI_ItemManifest.h"
#include "UI/NI_InventoryGrid.h"
#include "UI/NI_InventorySlot.h"
#include "UI/NI_SlottedItems.h"
#include "Solvers/NI_InventoryIconLoader.h"

void UNI_HotbarWidget::NativeOnInitialized() {
  Super::NativeOnInitialized();

  SetVisibility(ESlateVisibility::HitTestInvisible);
  if (WidgetTree && IsValid(HotbarGridPanel) && WidgetTree->RootWidget == HotbarGridPanel) {
    UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("CanvasPanel_HotbarRoot"));
    UBorder* BgBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Border_HotbarBg"));
    if (IsValid(RootCanvas) && IsValid(BgBorder)) {
      RootCanvas->SetVisibility(ESlateVisibility::HitTestInvisible);
      BgBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
      BgBorder->SetPadding(FMargin(8.0f, 6.0f, 8.0f, 6.0f));
      BgBorder->SetBrushColor(FLinearColor(0.04f, 0.05f, 0.07f, 0.82f));
      WidgetTree->RootWidget = RootCanvas;
      if (UCanvasPanelSlot* CanvasSlot = RootCanvas->AddChildToCanvas(BgBorder)) {
        CanvasSlot->SetAnchors(FAnchors(0.5f, 1.0f, 0.5f, 1.0f));
        CanvasSlot->SetAlignment(FVector2D(0.5f, 1.0f));
        CanvasSlot->SetPosition(FVector2D(0.0f, -24.0f));
        CanvasSlot->SetAutoSize(true);
      }
      BgBorder->SetContent(HotbarGridPanel);
    }
  }
  if (WidgetTree && IsValid(WidgetTree->RootWidget)) {
    WidgetTree->RootWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
  }

  if (HotbarSlots.IsEmpty()) {
    ConstructHotbarSlots();
  }

  ApplyHotbarGridSizing();
  SetHotbarSlotCount(HotbarSlotCount);
  SetSelectedIndex(0);
}

void UNI_HotbarWidget::NativeConstruct() {
  Super::NativeConstruct();

  SetVisibility(ESlateVisibility::HitTestInvisible);
  BindDelegates();
  ApplyHotbarGridSizing();
  RefreshAllSlots();
  UpdateSelectionHighlight();
}

void UNI_HotbarWidget::NativeDestruct() {
  UnbindDelegates();
  Super::NativeDestruct();
}

void UNI_HotbarWidget::BindDelegates() {
  if (InventoryComponent.IsValid()) {
    InventoryComponent->OnInventoryViewChanged.AddUniqueDynamic(
        this, &UNI_HotbarWidget::HandleInventoryViewChanged);
    InventoryComponent->OnSelectedHotbarItemChanged.AddUniqueDynamic(
        this, &UNI_HotbarWidget::HandleSelectedHotbarItemChanged);
    InventoryComponent->OnHotbarSlotCountChanged.AddUniqueDynamic(
        this, &UNI_HotbarWidget::HandleHotbarSlotCountChanged);
    // Deduplicate: when bound to InventoryComponent, OnInventoryViewChanged drives updates directly.
    if (SourceGrid.IsValid()) {
      SourceGrid->OnGridSlotUpdated.RemoveDynamic(
          this, &UNI_HotbarWidget::OnGridSlotUpdated);
    }
  } else if (SourceGrid.IsValid()) {
    SourceGrid->OnGridSlotUpdated.AddUniqueDynamic(
        this, &UNI_HotbarWidget::OnGridSlotUpdated);
  }
  bDelegatesBound = true;
}

void UNI_HotbarWidget::UnbindDelegates() {
  if (InventoryComponent.IsValid()) {
    InventoryComponent->OnInventoryViewChanged.RemoveDynamic(
        this, &UNI_HotbarWidget::HandleInventoryViewChanged);
    InventoryComponent->OnSelectedHotbarItemChanged.RemoveDynamic(
        this, &UNI_HotbarWidget::HandleSelectedHotbarItemChanged);
    InventoryComponent->OnHotbarSlotCountChanged.RemoveDynamic(
        this, &UNI_HotbarWidget::HandleHotbarSlotCountChanged);
  }

  if (SourceGrid.IsValid()) {
    SourceGrid->OnGridSlotUpdated.RemoveDynamic(
        this, &UNI_HotbarWidget::OnGridSlotUpdated);
  }

  bDelegatesBound = false;
}

void UNI_HotbarWidget::SetInventoryComponent(UNI_InventoryBaseComponent *InInventoryComponent) {
  if (InventoryComponent.Get() == InInventoryComponent && bDelegatesBound) {
    RefreshAllSlots();
    return;
  }

  UnbindDelegates();
  InventoryComponent = InInventoryComponent;
  BindDelegates();

  if (InventoryComponent.IsValid()) {
    HotbarSlotCount = ClampHotbarSlotCount(InventoryComponent->GetHotbarSlotCount());
    SelectedIndex = FMath::Clamp(InventoryComponent->GetSelectedHotbarIndex(), 0, FMath::Max(0, HotbarSlotCount - 1));
    LastSelectedItem = GetSelectedItem();
  }

  RefreshAllSlots();
  UpdateSelectionHighlight();
}

void UNI_HotbarWidget::SetSourceGrid(UNI_InventoryGrid *InGrid) {
  if (InGrid && InGrid->GetInventoryComponent()) {
    SetInventoryComponent(InGrid->GetInventoryComponent());
  }

  if (SourceGrid.Get() == InGrid && bDelegatesBound) {
    RefreshAllSlots();
    return;
  }

  UnbindDelegates();
  SourceGrid = InGrid;
  BindDelegates();
  RefreshAllSlots();
}

void UNI_HotbarWidget::HandleInventoryViewChanged() {
  RefreshAllSlots();
}

void UNI_HotbarWidget::HandleSelectedHotbarItemChanged(int32 NewIndex, UNI_InventoryItem *NewItem) {
  if (NewIndex < 0 || NewIndex >= HotbarSlotCount) return;

  UNI_InventoryItem *EffectiveItem = NewItem;
  if (InventoryComponent.IsValid()) {
    UNI_InventoryItem *PredictedItem = nullptr;
    int32 PredictedCount = 0;
    if (InventoryComponent->GetEffectiveSlotState(NewIndex, PredictedItem, PredictedCount)) {
      EffectiveItem = PredictedItem;
    } else if (InventoryComponent->IsSlotPredictionPending(NewIndex)) {
      EffectiveItem = nullptr;
    }
  }

  const bool bIndexChanged = (SelectedIndex != NewIndex);
  const bool bItemChanged = (LastSelectedItem.Get() != EffectiveItem);
  if (bIndexChanged || bItemChanged) {
    SelectedIndex = NewIndex;
    LastSelectedItem = EffectiveItem;
    UpdateSelectionHighlight();
    OnSelectedItemChanged.Broadcast(EffectiveItem);
  }
}

void UNI_HotbarWidget::HandleHotbarSlotCountChanged(int32 NewSlotCount) {
  SetHotbarSlotCount(NewSlotCount);
}

TSubclassOf<UNI_InventorySlot> UNI_HotbarWidget::ResolveGridSlotClass() {
  if (GridSlotClass && GridSlotClass != UNI_InventorySlot::StaticClass()) return GridSlotClass;

  const TSoftClassPtr<UUserWidget> &DefaultSoftClass =
      UNI_DeveloperSettings::GetActiveConfig().DefaultInventorySlotClass;
  if (UClass *LoadedClass = DefaultSoftClass.LoadSynchronous();
      LoadedClass && LoadedClass->IsChildOf(UNI_InventorySlot::StaticClass())) {
    GridSlotClass = LoadedClass;
  }
  return GridSlotClass;
}

TSubclassOf<UNI_SlottedItems> UNI_HotbarWidget::ResolveSlottedItemClass() {
  if (SlottedItemClass && SlottedItemClass != UNI_SlottedItems::StaticClass()) return SlottedItemClass;

  const TSoftClassPtr<UUserWidget> &DefaultSoftClass =
      UNI_DeveloperSettings::GetActiveConfig().DefaultSlottedItemClass;
  if (UClass *LoadedClass = DefaultSoftClass.LoadSynchronous();
      LoadedClass && LoadedClass->IsChildOf(UNI_SlottedItems::StaticClass())) {
    SlottedItemClass = LoadedClass;
  }
  return SlottedItemClass;
}

void UNI_HotbarWidget::ConstructHotbarSlots() {
  if (!IsValid(HotbarGridPanel)) return;
  if (!ResolveGridSlotClass()) return;

  ApplyHotbarGridSizing();
  HotbarSlots.Reserve(MaxHotbarSlotCount);

  for (int32 Index = 0; Index < MaxHotbarSlotCount; ++Index) {
    UNI_InventorySlot *InventorySlot =
        CreateWidget<UNI_InventorySlot>(this, GridSlotClass);
    if (!IsValid(InventorySlot)) continue;

    if (UUniformGridSlot *PanelSlot =
            HotbarGridPanel->AddChildToUniformGrid(InventorySlot, 0, Index)) {
      PanelSlot->SetHorizontalAlignment(HAlign_Center);
      PanelSlot->SetVerticalAlignment(VAlign_Center);
    }

    InventorySlot->SetVisibility(ESlateVisibility::HitTestInvisible);
    InventorySlot->SetTileIndex(Index);
    InventorySlot->SetDesiredSlotSize(ResolveHotbarSlotSize(InventorySlot));
    HotbarSlots.Add(InventorySlot);
  }
}

void UNI_HotbarWidget::RefreshAllSlots() {
  ApplyHotbarGridSizing();

  for (int32 Index = 0; Index < HotbarSlots.Num(); ++Index) {
    RefreshSlotDisplay(Index);
  }

  UpdateSlotVisibility();
}

void UNI_HotbarWidget::OnGridSlotUpdated(int32 SlotIndex) {
  if (SlotIndex < 0 || SlotIndex >= HotbarSlots.Num()) return;

  RefreshSlotDisplay(SlotIndex);
}

void UNI_HotbarWidget::RefreshSlotDisplay(int32 HotbarIndex) {
  if (!HotbarSlots.IsValidIndex(HotbarIndex)) return;

  UNI_InventorySlot *HotbarSlot = HotbarSlots[HotbarIndex];
  if (!IsValid(HotbarSlot)) return;

  const float HotbarSlotSize = ResolveHotbarSlotSize(HotbarSlot);
  HotbarSlot->SetDesiredSlotSize(HotbarSlotSize);

  UNI_SlottedItems *ExistingSlottedItem = HotbarSlottedItems.FindRef(HotbarIndex);

  if (HotbarIndex >= HotbarSlotCount) {
    HotbarSlot->SetInventoryItem(nullptr);
    HotbarSlot->SetAvailable(true);
    HotbarSlot->SetStackCount(0);
    HotbarSlot->SetUpperLeftIndex(INDEX_NONE);
    HotbarSlot->SetUnoccupiedTexture();
    if (IsValid(ExistingSlottedItem)) {
      ExistingSlottedItem->SetInventoryItem(nullptr);
      ExistingSlottedItem->SetVisibility(ESlateVisibility::Collapsed);
    }
    return;
  }

  UNI_InventoryItem *Item = nullptr;
  int32 ItemQuantity = 0;

  if (InventoryComponent.IsValid()) {
    if (!InventoryComponent->GetEffectiveSlotState(HotbarIndex, Item, ItemQuantity)) {
      Item = nullptr;
      ItemQuantity = 0;
    }
  } else if (SourceGrid.IsValid()) {
    const TArray<TObjectPtr<UNI_InventorySlot>> &GridSlots =
        SourceGrid->GetGridSlots();
    if (GridSlots.IsValidIndex(HotbarIndex) && IsValid(GridSlots[HotbarIndex])) {
      Item = GridSlots[HotbarIndex]->GetInventoryItem();
      ItemQuantity = GridSlots[HotbarIndex]->GetStackCount();
    }
  }

  if (!IsValid(Item)) {
    HotbarSlot->SetInventoryItem(nullptr);
    HotbarSlot->SetAvailable(true);
    HotbarSlot->SetStackCount(0);
    HotbarSlot->SetUpperLeftIndex(INDEX_NONE);
    if (HotbarIndex == SelectedIndex) {
      HotbarSlot->SetSelectedTexture();
    } else {
      HotbarSlot->SetUnoccupiedTexture();
    }
    if (IsValid(ExistingSlottedItem)) {
      ExistingSlottedItem->SetInventoryItem(nullptr);
      ExistingSlottedItem->SetVisibility(ESlateVisibility::Collapsed);
    }
    return;
  }

  const bool bSameItem =
      IsValid(ExistingSlottedItem) && ExistingSlottedItem->GetInventoryItem() == Item;
  const bool bSameCount = (HotbarSlot->GetStackCount() == ItemQuantity);

  HotbarSlot->SetInventoryItem(Item);
  HotbarSlot->SetAvailable(false);
  HotbarSlot->SetUpperLeftIndex(HotbarIndex);
  HotbarSlot->SetStackCount(ItemQuantity);

  if (HotbarIndex == SelectedIndex) {
    HotbarSlot->SetSelectedTexture();
  } else {
    HotbarSlot->SetOccupiedTexture();
  }

  UNI_SlottedItems *SlottedItemToUse = ExistingSlottedItem;
  if (!IsValid(SlottedItemToUse)) {
    if (!ResolveSlottedItemClass()) return;
    SlottedItemToUse =
        CreateWidget<UNI_SlottedItems>(GetOwningPlayer(), SlottedItemClass);
    if (!IsValid(SlottedItemToUse)) return;

    HotbarSlottedItems.Add(HotbarIndex, SlottedItemToUse);

    if (UUniformGridSlot *PanelSlot = HotbarGridPanel->AddChildToUniformGrid(
            SlottedItemToUse, 0, HotbarIndex)) {
      PanelSlot->SetHorizontalAlignment(HAlign_Center);
      PanelSlot->SetVerticalAlignment(VAlign_Center);
    }
  }

  if (!bSameItem) {
    SlottedItemToUse->SetInventoryItem(Item);
    SlottedItemToUse->SetGridIndex(HotbarIndex);
    SlottedItemToUse->SetItemDescriptionHoverEnabled(false);
  }
  SlottedItemToUse->SetDesiredIconSize(HotbarSlotSize);

  if (!bSameItem) {
    // 图标缺失时仍要创建槽位 widget，否则该物品会从快捷栏整个消失。
    const FNI_ImageFragment *ImageFragment =
        Item->GetItemManifest().GetFragment<FNI_ImageFragment>();
    NI_InventoryIconLoader::ApplyIconBrushAsync(
        SlottedItemToUse, ImageFragment, FVector2D(HotbarSlotSize, HotbarSlotSize));
  }

  const bool bStackable = Item->IsStackable();
  SlottedItemToUse->SetIsStackable(bStackable);
  if (!bSameItem || !bSameCount || !bStackable) {
    SlottedItemToUse->UpdateStackCount(bStackable ? ItemQuantity : 0);
  }
  SlottedItemToUse->RefreshDurability();
  if (SlottedItemToUse->GetVisibility() != ESlateVisibility::HitTestInvisible) {
    SlottedItemToUse->SetVisibility(ESlateVisibility::HitTestInvisible);
  }
}

UNI_InventoryItem *UNI_HotbarWidget::GetSelectedItem() const {
  if (SelectedIndex < 0 || SelectedIndex >= HotbarSlotCount) return nullptr;

  if (InventoryComponent.IsValid()) {
    UNI_InventoryItem *EffectiveItem = nullptr;
    int32 EffectiveCount = 0;
    return InventoryComponent->GetEffectiveSlotState(SelectedIndex, EffectiveItem, EffectiveCount)
        ? EffectiveItem
        : nullptr;
  }

  if (SourceGrid.IsValid()) {
    const TArray<TObjectPtr<UNI_InventorySlot>> &GridSlots =
        SourceGrid->GetGridSlots();
    if (GridSlots.IsValidIndex(SelectedIndex) && IsValid(GridSlots[SelectedIndex])) return GridSlots[SelectedIndex]->GetInventoryItem();
  }

  return nullptr;
}

void UNI_HotbarWidget::SetSelectedIndex(int32 NewIndex) {
  if (NewIndex < 0 || NewIndex >= HotbarSlotCount) return;

  if (InventoryComponent.IsValid()) {
    const bool bWasDifferentIndex = (SelectedIndex != NewIndex);
    InventoryComponent->SetSelectedHotbarIndex(NewIndex);
    // When bound to InventoryComponent, HandleSelectedHotbarItemChanged broadcasts once.
    // Only sync/broadcast here if the component already held NewIndex and skipped broadcasting.
    if (SelectedIndex != NewIndex) {
      SelectedIndex = NewIndex;
      UNI_InventoryItem *CurrentItem = GetSelectedItem();
      const bool bItemChanged = (LastSelectedItem.Get() != CurrentItem);
      LastSelectedItem = CurrentItem;
      UpdateSelectionHighlight();
      if (bWasDifferentIndex || bItemChanged) {
        OnSelectedItemChanged.Broadcast(CurrentItem);
      }
    }
    return;
  }

  const bool bIndexChanged = (SelectedIndex != NewIndex);
  SelectedIndex = NewIndex;
  UNI_InventoryItem *CurrentItem = GetSelectedItem();
  const bool bItemChanged = (LastSelectedItem.Get() != CurrentItem);
  LastSelectedItem = CurrentItem;
  UpdateSelectionHighlight();
  if (bIndexChanged || bItemChanged) {
    OnSelectedItemChanged.Broadcast(CurrentItem);
  }
}

void UNI_HotbarWidget::SetHotbarSlotCount(int32 NewSlotCount) {
  HotbarSlotCount = ClampHotbarSlotCount(NewSlotCount);
  SelectedIndex = FMath::Clamp(SelectedIndex, 0, HotbarSlotCount - 1);
  RefreshAllSlots();
  UpdateSelectionHighlight();
  UNI_InventoryItem *CurrentItem = GetSelectedItem();
  LastSelectedItem = CurrentItem;
  OnSelectedItemChanged.Broadcast(CurrentItem);
}

void UNI_HotbarWidget::UpdateSelectionHighlight() {
  for (int32 Index = 0; Index < HotbarSlots.Num(); ++Index) {
    UNI_InventorySlot *InventorySlot = HotbarSlots[Index];
    if (!IsValid(InventorySlot)) continue;

    if (Index >= HotbarSlotCount) {
      InventorySlot->SetVisibility(ESlateVisibility::Collapsed);
      continue;
    }

    InventorySlot->SetVisibility(ESlateVisibility::HitTestInvisible);

    if (Index == SelectedIndex) {
      InventorySlot->SetSelectedTexture();
      continue;
    }

    if (InventorySlot->IsAvailable()) {
      InventorySlot->SetUnoccupiedTexture();
    } else {
      InventorySlot->SetOccupiedTexture();
    }
  }
}

void UNI_HotbarWidget::UpdateSlotVisibility() {
  for (int32 Index = 0; Index < HotbarSlots.Num(); ++Index) {
    const ESlateVisibility SlotVisibility =
        Index < HotbarSlotCount ? ESlateVisibility::HitTestInvisible
                                : ESlateVisibility::Collapsed;

    if (HotbarSlots.IsValidIndex(Index) && IsValid(HotbarSlots[Index])) {
      HotbarSlots[Index]->SetVisibility(SlotVisibility);
    }
  }

  for (auto& Pair : HotbarSlottedItems) {
    if (IsValid(Pair.Value)) {
      const bool bHasValidItem = IsValid(Pair.Value->GetInventoryItem());
      Pair.Value->SetVisibility(
          (Pair.Key < HotbarSlotCount && bHasValidItem)
              ? ESlateVisibility::HitTestInvisible
              : ESlateVisibility::Collapsed);
    }
  }
}

int32 UNI_HotbarWidget::ClampHotbarSlotCount(int32 DesiredSlotCount) const {
  return FMath::Clamp(DesiredSlotCount, 1, FMath::Clamp(MaxHotbarSlotCount, 1, 9));
}

void UNI_HotbarWidget::ApplyHotbarGridSizing() const {
  if (!IsValid(HotbarGridPanel)) return;

  const float SlotSize = ResolveHotbarSlotSize(nullptr);
  HotbarGridPanel->SetVisibility(ESlateVisibility::HitTestInvisible);
  HotbarGridPanel->SetSlotPadding(FMargin(SlotPadding));
  HotbarGridPanel->SetMinDesiredSlotWidth(SlotSize);
  HotbarGridPanel->SetMinDesiredSlotHeight(SlotSize);

  UWidget* RootWidget = WidgetTree ? WidgetTree->RootWidget.Get() : nullptr;
  if (IsValid(RootWidget)) {
    RootWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
  }

  UWidget* LayoutTarget = HotbarGridPanel;
  while (IsValid(LayoutTarget->GetParent()) && LayoutTarget->GetParent() != RootWidget) {
    LayoutTarget->GetParent()->SetVisibility(ESlateVisibility::HitTestInvisible);
    if (UBorder* WrapperBorder = Cast<UBorder>(LayoutTarget->GetParent())) {
      WrapperBorder->SetPadding(FMargin(8.0f, 6.0f, 8.0f, 6.0f));
      WrapperBorder->SetBrushColor(FLinearColor(0.04f, 0.05f, 0.07f, 0.82f));
    }
    LayoutTarget = LayoutTarget->GetParent();
  }

  if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(LayoutTarget->Slot)) {
    CanvasSlot->SetAnchors(FAnchors(0.5f, 1.0f, 0.5f, 1.0f));
    CanvasSlot->SetAlignment(FVector2D(0.5f, 1.0f));
    CanvasSlot->SetPosition(FVector2D(0.0f, -24.0f));
    CanvasSlot->SetAutoSize(true);
  } else if (UOverlaySlot* OverlaySlot = Cast<UOverlaySlot>(LayoutTarget->Slot)) {
    OverlaySlot->SetHorizontalAlignment(HAlign_Center);
    OverlaySlot->SetVerticalAlignment(VAlign_Bottom);
    OverlaySlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 24.0f));
  }
}

float UNI_HotbarWidget::ResolveHotbarSlotSize(
    const UNI_InventorySlot *HotbarSlot) const {
  const float ClampedDefault = FMath::Clamp(DefaultHotbarSlotSize, 40.0f, 96.0f);
  return ClampedDefault;
}
