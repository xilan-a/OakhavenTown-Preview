// Copyright @Xilan

#pragma once

#include "Blueprint/UserWidget.h"
#include "Components/Image.h"
#include "CoreMinimal.h"
#include "Data/NI_InventoryItem.h"
#include "UI/NI_InventoryBaseWidget.h"
#include "NI_SlottedItems.generated.h"

class UImage;
class UNI_InventoryItem;
class UProgressBar;
class UTextBlock;
struct FNI_DurabilityFragment;

struct NORMALINVENTORY_API FNI_DurabilityDisplayState {
  bool bShouldDisplay = false;
  float Percent = 0.0f;
  FLinearColor FillColor = FLinearColor::Transparent;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSlottedItemClicked, int32,
                                             GridIndex, const FPointerEvent &,
                                             MouseEvent);

UCLASS()
class NORMALINVENTORY_API UNI_SlottedItems : public UUserWidget {
  GENERATED_BODY()

public:
  virtual void NativeOnInitialized() override;
  virtual void NativeConstruct() override;
  virtual void NativeDestruct() override;
  virtual FReply
  NativeOnMouseButtonDown(const FGeometry &MyGeometry,
                          const FPointerEvent &MouseEvent) override;
  virtual FReply
  NativeOnMouseButtonUp(const FGeometry &MyGeometry,
                        const FPointerEvent &MouseEvent) override;
  virtual void NativeOnMouseEnter(const FGeometry &MyGeometry,
                                  const FPointerEvent &MouseEvent) override;
  virtual void NativeOnMouseLeave(const FPointerEvent &MouseEvent) override;

  void SetIsStackable(bool bStackable) { bIsStackable = bStackable; }
  bool GetIsStackable() const { return bIsStackable; }
  void SetImageBrush(const FSlateBrush &Brush) {
    if (bHasIconBrush &&
        CurrentIconBrush.GetResourceObject() == Brush.GetResourceObject() &&
        CurrentIconBrush.DrawAs == Brush.DrawAs &&
        CurrentIconBrush.TintColor == Brush.TintColor &&
        FMath::IsNearlyEqual(LastAppliedIconSize, DesiredIconSize, 0.01f)) return;
    CurrentIconBrush = Brush;
    bHasIconBrush = true;
    ApplyIconBrush();
  }
  UImage *GetImageIcon() const { return Image_Icon; }
  void SetGridIndex(int32 Index) { GridIndex = Index; }
  int32 GetGridIndex() const { return GridIndex; }
  void SetInventoryItem(UNI_InventoryItem *Item);
  UNI_InventoryItem *GetInventoryItem() const { return InventoryBase.Get(); }
  void SetOwningInventoryWidget(UNI_InventoryBaseWidget *InWidget) {
    OwningInventoryWidget = InWidget;
  }
  void UpdateStackCount(int32 StackCount);
  void RefreshDurability();
  static FNI_DurabilityDisplayState ResolveDurabilityDisplayState(
      const FNI_DurabilityFragment *Durability, bool bHideWhenFull,
      const FLinearColor &DepletedColor, const FLinearColor &FullColor);
  void SetItemDescriptionHoverEnabled(bool bEnabled) {
    bItemDescriptionHoverEnabled = bEnabled;
  }
  bool IsItemDescriptionHoverEnabled() const {
    return bItemDescriptionHoverEnabled;
  }
  void SetDesiredIconSize(float InSize);

  FSlottedItemClicked OnSlottedItemClicked;
  FSlottedItemClicked OnSlottedItemMouseUp;

private:
  void BindInventoryItemManifestChanged();
  void UnbindInventoryItemManifestChanged();
  void HandleInventoryItemManifestChanged(UNI_InventoryItem *ChangedItem);
  void ApplyIconBrush();
  void UpdateStackTextScale();

#if WITH_DEV_AUTOMATION_TESTS
  friend class FNI_ItemDurabilityLiveRefreshTest;
#endif

  UPROPERTY(meta = (BindWidget))
  TObjectPtr<UImage> Image_Icon;

  UPROPERTY(meta = (BindWidget))
  TObjectPtr<UTextBlock> Text_StackCount;

  UPROPERTY(meta = (BindWidget))
  TObjectPtr<UProgressBar> Progress_Durability;

  UPROPERTY(EditDefaultsOnly, Category = "Inventory|Durability",
            meta = (ToolTip = "Minecraft-style behavior: hide the durability bar while the item is completely undamaged."))
  bool bHideDurabilityWhenFull = true;

  UPROPERTY(EditDefaultsOnly, Category = "Inventory|Durability",
            meta = (ToolTip = "Fill color at zero durability. The bar blends through yellow toward the full-durability color."))
  FLinearColor DepletedDurabilityColor = FLinearColor(0.90f, 0.06f, 0.03f, 1.0f);

  UPROPERTY(EditDefaultsOnly, Category = "Inventory|Durability",
            meta = (ToolTip = "Fill color at full durability. The bar blends from the depleted color as durability changes."))
  FLinearColor FullDurabilityColor = FLinearColor(0.10f, 0.85f, 0.12f, 1.0f);

  int32 GridIndex = INDEX_NONE;
  int32 CurrentStackCount = 0;
  TWeakObjectPtr<UNI_InventoryItem> InventoryBase;
  FDelegateHandle ItemManifestChangedHandle;
  TWeakObjectPtr<UNI_InventoryBaseWidget> OwningInventoryWidget;
  bool bIsStackable = false;
  bool bItemDescriptionHoverEnabled = true;
  int32 BaseStackFontSize = 12;
  int32 BaseStackOutlineSize = 0;
  int32 AppliedStackFontSize = INDEX_NONE;
  float LastFontAnchorSize = 0.0f;
  float DesiredIconSize = 64.0f;
  float LastAppliedIconSize = -1.0f;
  bool bHasIconBrush = false;
  FSlateBrush CurrentIconBrush;
};
