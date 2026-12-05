// Copyright @Xilan

#pragma once

#include "Blueprint/UserWidget.h"
#include "Components/UniformGridPanel.h"
#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/NI_GridType.h"
#include "Types/NI_InventoryData.h"
#include "NI_InventoryGrid.generated.h"

class UNI_InventorySlot;
class UCanvasPanel;
class UImage;
class UNI_InventoryBaseComponent;
struct FNI_ItemManifest;
class UNI_SlottedItems;
class UNI_ItemComponent;
class UNI_InventoryItem;
class UNI_HoverItem;
class UNI_InventoryBaseWidget;
class UScrollBox;
class UWidget;
enum class ENI_GridSlotState : uint8;
class UNI_ItemPopUp;
class UNI_SpatialInventoryWidget;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnGridSlotUpdated, int32,
                                            SlotIndex);

UCLASS(Blueprintable)
class NORMALINVENTORY_API UNI_InventoryGrid : public UUserWidget {
  GENERATED_BODY()

  friend class UNI_SpatialInventoryWidget;

public:
  void SetDisplayedInventoryComponent(UNI_InventoryBaseComponent *InInventory);
  void SetInteractionControllerInventory(
      UNI_InventoryBaseComponent *InInventory);
  void SetInventoryOwnerWidget(UNI_InventoryBaseWidget *InWidget);
  void RefreshInventoryView();
  UNI_InventoryBaseComponent* GetInventoryComponent() const { return InventoryComponent.Get(); }

  void AssignHoverItem(UNI_InventoryItem *InventoryItem);

  FNI_SlotAvailabilityResult HasRoomForItem(UNI_ItemComponent *ItemComponent);
  FNI_SlotAvailabilityResult
  HasRoomForItem(const FNI_ItemManifest &ItemManifest,
                 const int32 StackCountOverride = -1);
  void UpdateTileParameters(const FVector2D &CanvasPosition,
                            const FVector2D &MousePosition);

  virtual void NativeOnInitialized() override;
  virtual void NativePreConstruct() override;
  virtual void NativeConstruct() override;
  virtual void NativeTick(const FGeometry &MyGeometry,
                          float InDeltaTime) override;
  virtual void NativeDestruct() override;

  /** 网格事务失败/拒绝反馈钩子（服务端拒绝或乐观预测回滚时触发，蓝图可覆写）。 */
  UFUNCTION(BlueprintNativeEvent, Category = "Inventory|Feedback")
  void OnInventoryTransactionFeedback(const FNI_InventoryTransactionResult &Result);
  virtual void OnInventoryTransactionFeedback_Implementation(
      const FNI_InventoryTransactionResult &Result);

  UFUNCTION()
  void AddItem(UNI_InventoryItem *Item);
  void SetOwningCanvas(UCanvasPanel *CanvasPanel);

  void DropItem();
  void ClearHoverItem();
  void PutHoverItemBack();

  void OnHide();

  bool HasHoverItem() const;

  /** Hotbar 通过此委托同步显示 */
  UPROPERTY()
  FOnGridSlotUpdated OnGridSlotUpdated;

  /** 供 HotbarWidget 读取 GridSlots 数据 */
  const TArray<TObjectPtr<UNI_InventorySlot>> &GetGridSlots() const {
    return GridSlots;
  }
  int32 GetColumns() const { return Columns; }
  int32 GetRows() const { return Rows; }
  float GetCurrentTileSize() const;
  FVector2D GetDesiredGridFrameSize() const;

private:
	void ConstructGridSlot();
	void EnsureScrollBoxWrapper();
	void EnsureGridSlotCapacity(int32 RequiredSlotCount);
	/** 把误排在 SlottedItem 之后的 GridSlot 移回其下，防止状态画笔盖住物品图标 */
	void NormalizeGridSlotPaintOrder();
  void ApplyGridLayoutSizing();
  void RefreshSlotFilterVisuals();
  /**
   * 包装 ApplyGridLayoutSizing，只在结构性输入（列数 / tile size / 激活 slot 数 / padding）
   * 真的变化时才掉进去。原来 NativeTick 每帧调用 ApplyGridLayoutSizing 会导致 Slate
   * brush / slot / canvas 每帧重写，背包格子多时是性能瓶颈。
   */
  void EnsureGridLayoutSizing();
  /** 清掉缓存的布局输入，强制下一次 EnsureGridLayoutSizing 重新 apply（用于设计器刷新等）。 */
  void InvalidateCachedLayout();
  int32 GetLayoutColumnCount() const;
  int32 GetEffectiveContentRowCount() const;
  float GetSlotInnerExtraSize() const;
  float GetVerticalScrollbarReservation() const;
  float GetResolvedTileSize() const;
  FVector2D GetAvailableGridViewportSize() const;
  FVector2D GetVisibleGridSize(float InTileSize) const;
  FVector2D GetContentGridSize(float InTileSize) const;
  FMargin GetAccumulatedGridPadding() const;
  FVector2D GetGridFrameSize(float InTileSize,
                             const FVector2D &ViewportSize) const;
  void ApplyRootSizeBoxSizing(const FVector2D &FrameSize) const;
  void ApplyPanelSlotSizing(UWidget *Widget, const FVector2D &Size) const;
  void ClearRenderedItems();
  void UpdateSlotVisibility();
  UWidget *GetGridBoundaryWidget() const;
  void SetGridPanelVisibility(ESlateVisibility NewVisibility);
  bool HasActiveDrag() const;
  UNI_HoverItem *GetActiveHoverItem() const;
  UNI_InventoryBaseComponent *GetDragControllerInventory() const;
  int32 GetEffectiveSlotCount() const;

  FNI_SlotAvailabilityResult
  HasRoomForItem(UNI_InventoryItem *Item, const int32 StackCountOverride = -1);

  bool CurrentExitedGrid(const FVector2D &BoundaryPos,
                         const FVector2D &BoundarySize,
                         const FVector2D &Location);

  void AddItemAtIndex(UNI_InventoryItem *Item, const int32 &Index,
                      const int32 &AmountToFill, bool retFlag);
  void UpdateGridSlot(UNI_InventoryItem *Item, const int32 &Index,
                      const int32 &AmountToFill, bool retFlag);
  void Pickup(UNI_InventoryItem *ClickedInentoryItem, const int32 GridIndex);

  void AssignHoverItem(UNI_InventoryItem *InventoryItem, const int32 GridIndex,
                       const int32 PreviousGridIndex);
  void OnTileParametersUpdated(const FNI_TileParameters &TileParams);
  FNI_SpaceQueryResult CheckHoverPosition(const FIntPoint &Position);

  void HighLightSlots(const int32 Index);
  void UnHighLightSlots(const int32 Index);

  void PutDownOnIndex(const int32 Index);
  void ChangeHoverType(const int32 Index, const ENI_GridSlotState &State);

  bool IsSameStackable(const UNI_InventoryItem *ClickedInventoryItem) const;

  void CreateItemPopUp(const int32 GridIndex);
  void CloseItemPopUp();
  void BindDelegates();
  void UnbindDelegates();
  void RefreshLocalDragBinding();
  void UnbindLocalDragDelegate();
  void RefreshBuyerMoneyBinding();
  void UnbindBuyerMoneyDelegate();
  void RefreshTransactionFeedbackBinding();
  void UnbindTransactionFeedbackDelegate();
  void HandleLocalDragStateChanged(bool bHasDragItem);
  bool IsSlotDimmed(int32 SlotIndex) const;
  bool IsSlotItemDimmed(int32 SlotIndex, const UNI_InventoryItem *Item) const;
  TSubclassOf<UNI_InventorySlot> ResolveGridSlotClass();
  TSubclassOf<UNI_SlottedItems> ResolveSlottedItemClass();
  TSubclassOf<UNI_HoverItem> ResolveHoverItemClass();
  TSubclassOf<UNI_ItemPopUp> ResolveItemPopUpClass();

  UFUNCTION()
  void HandleInventoryViewChanged();

  UFUNCTION()
  void HandleBuyerMoneyChanged(int32 OldMoney, int32 NewMoney);

  UFUNCTION()
  void HandleInventoryTransactionCompleted(
      const FNI_InventoryTransactionResult &Result);

  UFUNCTION()
  void HandleItemPopUpDestructed(UUserWidget *Menu);

  UFUNCTION()
  void OnSlottedItemClicked(int32 GridIndex, const FPointerEvent &MouseEvent);
  UFUNCTION()
  void OnSlottedItemMouseUp(int32 GridIndex, const FPointerEvent &MouseEvent);
  UFUNCTION()
  void OnGridSlotClicked(int32 GridIndex, const FPointerEvent &MouseEvent);
  UFUNCTION()
  void OnGridSlotMouseUp(int32 GridIndex, const FPointerEvent &MouseEvent);
  UFUNCTION()
  void OnGridSlotHovered(int32 GridIndex, const FPointerEvent &MouseEvent);
  UFUNCTION()
  void OnGridSlotUnhovered(int32 GridIndex, const FPointerEvent &MouseEvent);

  UFUNCTION()
  void OnPopUpMenuSplit(int32 SplitAmount, int32 Index);
  UFUNCTION()
  void OnPopUpMenuDrop(int32 Index);
  UFUNCTION()
  void OnPopUpMenuConsume(int32 Index);
  UFUNCTION()
  void OnPopUpMenuOpen(int32 Index);
  UFUNCTION()
  void OnInventoryMenuToggled(bool bIsOpen);

  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ToolTip = "右键菜单 Widget 类。用于拆分、丢弃、消耗等物品操作弹窗。"))
  TSubclassOf<UNI_ItemPopUp> ItemPopUpClass;
  UPROPERTY()
  TObjectPtr<UNI_ItemPopUp> ItemPopUp;

  TWeakObjectPtr<UNI_InventoryBaseComponent> InventoryComponent;
  TWeakObjectPtr<UNI_InventoryBaseComponent> InteractionControllerInventory;
  TWeakObjectPtr<UNI_InventoryBaseComponent> BoundDragControllerInventory;
  TWeakObjectPtr<UNI_InventoryBaseComponent> BoundBuyerMoneyInventory;
  TWeakObjectPtr<UNI_InventoryBaseComponent> BoundTransactionControllerInventory;
  FDelegateHandle LocalDragStateChangedHandle;
  TWeakObjectPtr<UNI_InventoryBaseWidget> OwningInventoryWidget;
  TWeakObjectPtr<UCanvasPanel> OwningCanvasPanel;
  bool bDelegatesBound = false;
  int32 PopUpGridIndex{INDEX_NONE};
  TWeakObjectPtr<UNI_InventoryItem> PopUpTargetItem;

  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ToolTip = "已放入 Slot 的物品 Widget 类。用于显示物品图标、数量和拖拽交互。"))
  TSubclassOf<UNI_SlottedItems> SlottedItemClass;
  UPROPERTY(Transient)
  TMap<int32, TObjectPtr<UNI_SlottedItems>> SlottedItems;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "该 Grid 显示的物品分类。None 表示不过滤；Consumable/Craftable 只显示对应分类。"))
  ENI_ItemCategory ItemCategory = ENI_ItemCategory::None;

  UPROPERTY()
  TArray<TObjectPtr<UNI_InventorySlot>> GridSlots;
  UPROPERTY(meta = (BindWidget))
  TObjectPtr<UUniformGridPanel> UniformGridPanel;

  UPROPERTY(Transient)
  TObjectPtr<UScrollBox> RuntimeScrollBox;

  UPROPERTY(meta = (BindWidget))
  TObjectPtr<UImage> Image_GridSlot;

  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ToolTip = "Slot 之间的间距，单位为 Slate/UMG 像素。"))
  float SlotPadding = 2.0f;
  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ClampMin = "1",
                    ToolTip = "每行固定显示的 Slot 数。默认 6 列，用于背包、箱子和商店在半屏面板中保持一致布局。"))
  int32 FixedColumnCount = 6;
  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ClampMin = "1",
                    ToolTip = "自适应 Slot 尺寸的最小值，防止窗口较小时格子过小。"))
  float MinAutoTileSize = 56.0f;
  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ClampMin = "1",
                    ToolTip = "自适应 Slot 尺寸的最大值，防止超宽分辨率下格子过大。"))
  float MaxAutoTileSize = 116.0f;
  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ToolTip = "库存格子 Widget 类。用于构建网格中的每一个 Slot。"))
  TSubclassOf<UNI_InventorySlot> GridSlotClass;
  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ToolTip = "拖拽物品时跟随鼠标的 HoverItem Widget 类。"))
  TSubclassOf<UNI_HoverItem> HoverItemClass;
  UPROPERTY()
  TObjectPtr<UNI_HoverItem> HoverItem;
  UPROPERTY()
  TObjectPtr<UNI_SlottedItems> ClickedSlottedItem;
  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ToolTip = "网格行数。和 Columns、TileSize 共同决定 UI 网格布局。"))
  int32 Rows = 4;
  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ToolTip = "网格列数。和 Rows、TileSize 共同决定 UI 网格布局。"))
  int32 Columns = 6;
  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ToolTip = "单个 Slot 的尺寸。用于鼠标命中、拖拽定位和网格显示。"))
  float TileSize = 64.0f;
  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ToolTip = "右键菜单相对鼠标位置的偏移。用于避免菜单遮挡当前 Slot。"))
  FVector2D ItemPopUpOffset = FVector2D::ZeroVector;

  FNI_TileParameters TileParams;
  FNI_TileParameters LastTileParams;

  int32 ItemDropIndex{INDEX_NONE};
  FNI_SpaceQueryResult CurrentQueryResult;
  int32 LastHighLightedIndex{INDEX_NONE};

  bool bMouseWithGrid{false};
  bool bLastMouseWithGrid{false};

  // EnsureGridLayoutSizing 的输入缓存；不变化时跳过 Slate 重排。
  int32 LastAppliedColumns{INDEX_NONE};
  float LastAppliedTileSize{-1.f};
  int32 LastAppliedSlotCount{INDEX_NONE};
  float LastAppliedSlotPadding{-1.f};

  bool MatchesCategory(const UNI_InventoryItem *Item) const;
  bool ShouldHideForShopInteraction(const UNI_InventoryItem *Item) const;
  bool HasRoomAtIndex(const UNI_InventorySlot *GridSlot,
                      const TSet<int32> &CheckedIndices,
                      TSet<int32> &OutTentativelyClaimed,
                      const FGameplayTag &ItemType,
                      const int32 MaxStackSize,
                      const FNI_ItemManifest* Manifest = nullptr) const;
  bool CheckSlotConstraints(const UNI_InventorySlot *GridSlot,
                            const TSet<int32> &CheckedIndices,
                            TSet<int32> &OutTentativelyClaimed,
                            const FGameplayTag &ItemType,
                            const int32 MaxStackSize,
                            const FNI_ItemManifest* Manifest = nullptr) const;

#if WITH_DEV_AUTOMATION_TESTS
  friend class FNI_DeepReviewFixTestAccess;
  friend class FNI_AAAInventoryGridHiddenTabToggleTest;
  friend class FNI_DeepReviewHardeningTestAccess;
#endif
};
