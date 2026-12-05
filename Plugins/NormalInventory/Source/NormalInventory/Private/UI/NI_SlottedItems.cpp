// Copyright @Xilan

#include "UI/NI_SlottedItems.h"

#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Fonts/SlateFontInfo.h"
#include "Types/NI_ItemFragment.h"
#include "Solvers/NI_WidgetUtils.h"
#include "Styling/CoreStyle.h"
#include "UI/NI_InventoryBaseWidget.h"

void UNI_SlottedItems::NativeOnInitialized() {
  Super::NativeOnInitialized();

  if (IsValid(Text_StackCount)) {
    const FSlateFontInfo FontInfo = Text_StackCount->GetFont();
    BaseStackFontSize = FMath::Max(1, FontInfo.Size);
    BaseStackOutlineSize = FontInfo.OutlineSettings.OutlineSize;
    AppliedStackFontSize = FontInfo.Size;
  }
}

void UNI_SlottedItems::NativeConstruct() {
  Super::NativeConstruct();

  BindInventoryItemManifestChanged();
  ApplyIconBrush();
  UpdateStackTextScale();
  RefreshDurability();
}

void UNI_SlottedItems::NativeDestruct() {
  UnbindInventoryItemManifestChanged();
  Super::NativeDestruct();
}

// 原来的 NativeTick 每帧 GetCachedGeometry + UpdateStackTextScale，对大背包来说是
// per-widget-per-frame 开销。SlottedItems 的图标尺寸只在 SetDesiredIconSize /
// UpdateStackCount 时变化，这两处已经显式触发一次缩放，所以 Tick 可以完全去掉。
// 若未来要支持 viewport resize 自动跟随，改成 SetPaintSpaceGeometry 钩子或在 Grid
// 的 EnsureGridLayoutSizing 里统一下发 SetDesiredIconSize 即可。

void UNI_SlottedItems::UpdateStackCount(int32 StackCount) {
  CurrentStackCount = StackCount;
  if (!Text_StackCount) return;

  if (StackCount > 0) {
    Text_StackCount->SetVisibility(ESlateVisibility::HitTestInvisible);
    Text_StackCount->SetText(FText::AsNumber(StackCount));
    UpdateStackTextScale();
    return;
  }

  if (!bIsStackable && InventoryBase.IsValid()) {
    const FNI_MagazineFragment *MagFrag =
        InventoryBase->GetItemManifest().GetFragment<FNI_MagazineFragment>();
    if (MagFrag && MagFrag->GetMagazineCapacity() > 0) {
      Text_StackCount->SetVisibility(ESlateVisibility::HitTestInvisible);
      Text_StackCount->SetText(FText::FromString(FString::Printf(
          TEXT("%d/%d"), MagFrag->GetRoundsInMagazine(), MagFrag->GetMagazineCapacity())));
      UpdateStackTextScale();
      return;
    }
  }

  Text_StackCount->SetVisibility(ESlateVisibility::Collapsed);
}

void UNI_SlottedItems::SetInventoryItem(UNI_InventoryItem *Item) {
  if (InventoryBase.Get() != Item) {
    UnbindInventoryItemManifestChanged();
    InventoryBase = Item;
  }

  BindInventoryItemManifestChanged();
  RefreshDurability();
  if (CurrentStackCount <= 0) {
    UpdateStackCount(CurrentStackCount);
  }
}

void UNI_SlottedItems::BindInventoryItemManifestChanged() {
  if (ItemManifestChangedHandle.IsValid()) return;

  if (UNI_InventoryItem *Item = InventoryBase.Get()) {
    ItemManifestChangedHandle = Item->OnItemManifestChanged.AddUObject(
        this, &ThisClass::HandleInventoryItemManifestChanged);
  }
}

void UNI_SlottedItems::UnbindInventoryItemManifestChanged() {
  if (UNI_InventoryItem *Item = InventoryBase.Get();
      Item && ItemManifestChangedHandle.IsValid()) {
    Item->OnItemManifestChanged.Remove(ItemManifestChangedHandle);
  }
  ItemManifestChangedHandle.Reset();
}

void UNI_SlottedItems::HandleInventoryItemManifestChanged(
    UNI_InventoryItem *ChangedItem) {
  if (ChangedItem == InventoryBase.Get()) {
    RefreshDurability();
    if (CurrentStackCount <= 0) {
      UpdateStackCount(CurrentStackCount);
    }
  }
}

FNI_DurabilityDisplayState UNI_SlottedItems::ResolveDurabilityDisplayState(
    const FNI_DurabilityFragment *Durability, bool bHideWhenFull,
    const FLinearColor &DepletedColor, const FLinearColor &FullColor) {
  FNI_DurabilityDisplayState State;
  if (!Durability || Durability->GetMaxDurability() <= KINDA_SMALL_NUMBER) return State;

  State.Percent = FMath::Clamp(
      Durability->GetCurrentDurability() / Durability->GetMaxDurability(),
      0.0f, 1.0f);
  State.FillColor = FLinearColor::LerpUsingHSV(
      DepletedColor, FullColor, State.Percent);
  State.bShouldDisplay =
      !bHideWhenFull || State.Percent < 1.0f - KINDA_SMALL_NUMBER;
  return State;
}

void UNI_SlottedItems::RefreshDurability() {
  if (!Progress_Durability) return;

  const FNI_DurabilityFragment *Durability = InventoryBase.IsValid()
      ? InventoryBase->GetItemManifest().GetFragment<FNI_DurabilityFragment>()
      : nullptr;
  const FNI_DurabilityDisplayState State = ResolveDurabilityDisplayState(
      Durability, bHideDurabilityWhenFull, DepletedDurabilityColor,
      FullDurabilityColor);

  Progress_Durability->SetIsMarquee(false);
  Progress_Durability->SetPercent(State.Percent);
  Progress_Durability->SetFillColorAndOpacity(State.FillColor);
  Progress_Durability->SetVisibility(State.bShouldDisplay
      ? ESlateVisibility::HitTestInvisible
      : ESlateVisibility::Collapsed);
}

void UNI_SlottedItems::SetDesiredIconSize(float InSize) {
  const float ClampedSize = FMath::Max(1.0f, InSize);
  if (FMath::IsNearlyEqual(DesiredIconSize, ClampedSize, 0.01f) &&
      FMath::IsNearlyEqual(LastAppliedIconSize, ClampedSize, 0.01f)) return;

  DesiredIconSize = ClampedSize;
  ApplyIconBrush();
  UpdateStackTextScale();
}

void UNI_SlottedItems::ApplyIconBrush() {
  if (!Image_Icon) return;

  const FVector2D IconSize(DesiredIconSize, DesiredIconSize);
  Image_Icon->SetDesiredSizeOverride(IconSize);
  LastAppliedIconSize = DesiredIconSize;

  if (!bHasIconBrush) {
    Image_Icon->InvalidateLayoutAndVolatility();
    return;
  }

  FSlateBrush SizedBrush = CurrentIconBrush;
  SizedBrush.ImageSize = IconSize;
  Image_Icon->SetBrush(SizedBrush);
  Image_Icon->InvalidateLayoutAndVolatility();
}

void UNI_SlottedItems::UpdateStackTextScale() {
  if (!Text_StackCount) return;

  FVector2D AnchorSize = GetCachedGeometry().GetLocalSize();
  if (Image_Icon) {
    const FVector2D IconSize = Image_Icon->GetCachedGeometry().GetLocalSize();
    if (!IconSize.IsNearlyZero()) {
      AnchorSize = IconSize;
    }
  }

  float ReferenceSize = FMath::Min(AnchorSize.X, AnchorSize.Y);
  if (ReferenceSize <= KINDA_SMALL_NUMBER) {
    ReferenceSize = DesiredIconSize;
    if (ReferenceSize <= KINDA_SMALL_NUMBER) return;
  }

  bool bShowingMagazineRatio = false;
  if (CurrentStackCount <= 0 && !bIsStackable && InventoryBase.IsValid()) {
    const FNI_MagazineFragment *MagFrag =
        InventoryBase->GetItemManifest().GetFragment<FNI_MagazineFragment>();
    bShowingMagazineRatio = (MagFrag && MagFrag->GetMagazineCapacity() > 0);
  }

  const int32 DesiredFontSize = bShowingMagazineRatio
      ? FMath::Clamp(FMath::RoundToInt(ReferenceSize * 0.17f), 8, 12)
      : UNI_WidgetUtils::ComputeStackTextFontSize(
            CurrentStackCount, ReferenceSize, BaseStackFontSize);

  if (DesiredFontSize == AppliedStackFontSize &&
      FMath::IsNearlyEqual(ReferenceSize, LastFontAnchorSize, 0.5f)) return;

  FSlateFontInfo FontInfo = Text_StackCount->GetFont();
  if (!FontInfo.HasValidFont()) FontInfo = FCoreStyle::GetDefaultFontStyle("Bold", DesiredFontSize);
  FontInfo.Size = DesiredFontSize;
  FontInfo.OutlineSettings.OutlineSize =
      FMath::Max(BaseStackOutlineSize, FMath::Max(1, DesiredFontSize / 12));
  Text_StackCount->SetFont(FontInfo);

  AppliedStackFontSize = DesiredFontSize;
  LastFontAnchorSize = ReferenceSize;
}

FReply
UNI_SlottedItems::NativeOnMouseButtonDown(const FGeometry &MyGeometry,
                                          const FPointerEvent &MouseEvent) {
  OnSlottedItemClicked.Broadcast(GridIndex, MouseEvent);
  return FReply::Handled();
}

FReply
UNI_SlottedItems::NativeOnMouseButtonUp(const FGeometry &MyGeometry,
                                        const FPointerEvent &MouseEvent) {
  OnSlottedItemMouseUp.Broadcast(GridIndex, MouseEvent);
  return FReply::Handled();
}

void UNI_SlottedItems::NativeOnMouseEnter(const FGeometry &MyGeometry,
                                          const FPointerEvent &MouseEvent) {
  Super::NativeOnMouseEnter(MyGeometry, MouseEvent);

  if (!bItemDescriptionHoverEnabled) return;

  if (OwningInventoryWidget.IsValid() &&
      !OwningInventoryWidget->HasHoverItem()) {
    OwningInventoryWidget->OnItemHovered(GetInventoryItem());
  }
}

void UNI_SlottedItems::NativeOnMouseLeave(const FPointerEvent &MouseEvent) {
  Super::NativeOnMouseLeave(MouseEvent);

  if (!bItemDescriptionHoverEnabled) return;

  if (OwningInventoryWidget.IsValid()) {
    OwningInventoryWidget->OnItemUnHovered();
  }
}
