// Copyright @Xilan

#pragma once

#include "Blueprint/UserWidget.h"
#include "CoreMinimal.h"
#include "NI_HotbarWidget.generated.h"

class UNI_InventorySlot;
class UNI_InventoryGrid;
class UNI_InventoryItem;
class UNI_InventoryBaseComponent;
class UNI_SlottedItems;
class UUniformGridPanel;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSelectedItemChanged,
                                            UNI_InventoryItem *, Item);

UCLASS(Blueprintable)
class NORMALINVENTORY_API UNI_HotbarWidget : public UUserWidget {
  GENERATED_BODY()

public:
  virtual void NativeOnInitialized() override;
  virtual void NativeConstruct() override;
  virtual void NativeDestruct() override;

  UFUNCTION(BlueprintCallable, Category = "Inventory|Hotbar")
  void SetInventoryComponent(UNI_InventoryBaseComponent *InInventoryComponent);

  UFUNCTION(BlueprintPure, Category = "Inventory|Hotbar")
  UNI_InventoryBaseComponent *GetInventoryComponent() const { return InventoryComponent.Get(); }

  void SetSourceGrid(UNI_InventoryGrid *InGrid);

  UFUNCTION(BlueprintCallable, Category = "Inventory|Hotbar")
  UNI_InventoryItem *GetSelectedItem() const;

  UFUNCTION(BlueprintCallable, Category = "Inventory|Hotbar")
  int32 GetSelectedIndex() const { return SelectedIndex; }

  UFUNCTION(BlueprintCallable, Category = "Inventory|Hotbar")
  void SetSelectedIndex(int32 NewIndex);

  UFUNCTION(BlueprintCallable, Category = "Inventory|Hotbar")
  void SetHotbarSlotCount(int32 NewSlotCount);

  UFUNCTION(BlueprintPure, Category = "Inventory|Hotbar")
  int32 GetHotbarSlotCount() const { return HotbarSlotCount; }

  UPROPERTY(BlueprintAssignable, Category = "Inventory|Hotbar")
  FOnSelectedItemChanged OnSelectedItemChanged;

private:
  UFUNCTION()
  void OnGridSlotUpdated(int32 SlotIndex);

  UFUNCTION()
  void HandleInventoryViewChanged();

  UFUNCTION()
  void HandleSelectedHotbarItemChanged(int32 NewIndex, UNI_InventoryItem *NewItem);

  UFUNCTION()
  void HandleHotbarSlotCountChanged(int32 NewSlotCount);

  void BindDelegates();
  void UnbindDelegates();
  TSubclassOf<UNI_InventorySlot> ResolveGridSlotClass();
  TSubclassOf<UNI_SlottedItems> ResolveSlottedItemClass();
  void ConstructHotbarSlots();
  void RefreshAllSlots();
  void RefreshSlotDisplay(int32 HotbarIndex);
  void UpdateSelectionHighlight();
  void UpdateSlotVisibility();
  int32 ClampHotbarSlotCount(int32 DesiredSlotCount) const;
  float ResolveHotbarSlotSize(const UNI_InventorySlot *HotbarSlot) const;
  void ApplyHotbarGridSizing() const;

  UPROPERTY(meta = (BindWidget))
  TObjectPtr<UUniformGridPanel> HotbarGridPanel;

  UPROPERTY(EditAnywhere, Category = "Inventory|Hotbar",
            meta = (ToolTip = "快捷栏格子 Widget 类。用于构建每个快捷栏 Slot。"))
  TSubclassOf<UNI_InventorySlot> GridSlotClass;

  UPROPERTY(EditAnywhere, Category = "Inventory|Hotbar",
            meta = (ToolTip = "快捷栏物品显示 Widget 类。用于显示绑定到快捷栏 Slot 的物品。"))
  TSubclassOf<UNI_SlottedItems> SlottedItemClass;

  UPROPERTY(EditAnywhere, Category = "Inventory|Hotbar",
            meta = (ClampMin = "1", ClampMax = "9",
                    ToolTip = "快捷栏最大 Slot 数量。通常限制在 1 到 9，便于键盘数字键选择。"))
  int32 MaxHotbarSlotCount = 9;

  UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Inventory|Hotbar",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "运行时当前快捷栏 Slot 数量。由 Inventory 组件同步给 UI。"))
  int32 HotbarSlotCount = 9;

  UPROPERTY(EditAnywhere, Category = "Inventory|Hotbar",
            meta = (ToolTip = "快捷栏 Slot 之间的间距。"))
  float SlotPadding = 5.0f;

  UPROPERTY(EditAnywhere, Category = "Inventory|Hotbar",
            meta = (ClampMin = "1",
                    ToolTip = "Fallback hotbar slot size used before cached geometry is available."))
  float DefaultHotbarSlotSize = 72.0f;

  UPROPERTY()
  TArray<TObjectPtr<UNI_InventorySlot>> HotbarSlots;

  UPROPERTY()
  TMap<int32, TObjectPtr<UNI_SlottedItems>> HotbarSlottedItems;

  TWeakObjectPtr<UNI_InventoryGrid> SourceGrid;
  TWeakObjectPtr<UNI_InventoryBaseComponent> InventoryComponent;

  int32 SelectedIndex = 0;
  TWeakObjectPtr<UNI_InventoryItem> LastSelectedItem;
  bool bDelegatesBound = false;
#if WITH_DEV_AUTOMATION_TESTS
  friend class FNI_DeepReviewHardeningTestAccess;
#endif
};
