// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/NI_ItemPopUp.h"
#include "NI_InventorySlot.generated.h"

class UImage;
class UBorder;
class UTextBlock;
class UNI_InventoryItem;
struct FPointerEvent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FGridSlotEvent, int32, GridIndex, const FPointerEvent&, MouseEvent);

UENUM(BlueprintType)
enum class ENI_GridSlotState : uint8
{
	Unoccupied,
	Occupied,
	Selected,
	GrayedOut
};

UCLASS()
class NORMALINVENTORY_API UNI_InventorySlot : public UUserWidget
{
	GENERATED_BODY()
public:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeOnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& MouseEvent) override;
	virtual void NativeDestruct() override;

	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	void SetTileIndex(int32 Index) { TileIndex = Index; }
	int32 GetTileIndex() const { return TileIndex; }
	void SetUpperLeftIndex(int32 Index) { UpperLeftIndex = Index; }
	int32 GetUpperLeftIndex() const { return UpperLeftIndex; }
	int32 GetStackCount() const { return StackCount; }
	void SetStackCount(int32 Count) { StackCount = Count; }
	void SetInventoryItem(UNI_InventoryItem* InItem);
	UNI_InventoryItem* GetInventoryItem() const { return InventoryItem.Get(); }
	bool IsAvailable() const { return bAvailable; }
	void SetAvailable(bool bInAvailable) { bAvailable = bInAvailable; }
	UNI_ItemPopUp* GetItemPopUp() const { return ItemPopUp.Get(); }
	void SetItemPopUp(UNI_ItemPopUp* PopUp);
	void SetDesiredSlotSize(float InSize);

	void SetOccupiedTexture();
	void SetUnoccupiedTexture();
	void SetSelectedTexture();
	void SetGrayedOutTexture();
	ENI_GridSlotState GetGridSlotState() const { return GridSlotState; }

	/** 直接在格子上显示槽位过滤限制角标与染色（1=拖拽可放入，-1=拖拽被拒绝，0=静态显示） */
	void SetSlotFilterVisual(bool bHasRule, bool bIsWhitelist, const FText& ShortBadgeText, const FText& RuleTooltipText, int32 DragMatchState = 0);

	/** 设置客户端乐观预测待确认视觉态 */
	void SetPredictionPendingVisual(bool bPending);

	FGridSlotEvent OnGridSlotClicked;
	FGridSlotEvent OnGridSlotMouseUp;
	FGridSlotEvent OnGridSlotHovered;
	FGridSlotEvent OnGridSlotUnhovered;

private:
	void ApplyGridSlotBrush(const FSlateBrush& Brush);
	void EnsureFilterOverlayWidgets();
	void UpdateFilterTintVisual();

	int32 TileIndex{ INDEX_NONE };
	int32 UpperLeftIndex{ INDEX_NONE };
	int32 StackCount{ 0 };
	TWeakObjectPtr<UNI_InventoryItem> InventoryItem;
	TWeakObjectPtr<UNI_ItemPopUp> ItemPopUp;
	bool bAvailable{ true };
	float DesiredSlotSize{ 64.0f };
	bool bHasAppliedBrush{ false };
	ENI_GridSlotState LastAppliedBrushState = ENI_GridSlotState::Unoccupied;
	float LastAppliedBrushSize{ -1.0f };

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> Image_GridSlot;

	UPROPERTY(EditAnywhere, Category = "Inventory",
		meta = (ToolTip = "空 Slot 使用的笔刷。用于显示当前格子没有物品时的外观。"))
	FSlateBrush Brush_Unoccupied;
	UPROPERTY(EditAnywhere, Category = "Inventory",
		meta = (ToolTip = "占用 Slot 使用的笔刷。用于显示当前格子已有物品时的外观。"))
	FSlateBrush Brush_Occupied;
	UPROPERTY(EditAnywhere, Category = "Inventory",
		meta = (ToolTip = "选中 Slot 使用的笔刷。用于快捷栏或当前高亮选择状态。"))
	FSlateBrush Brush_Selected;
	UPROPERTY(EditAnywhere, Category = "Inventory",
		meta = (ToolTip = "不可用 Slot 使用的笔刷。用于灰显锁定、禁用或超出当前 SlotCount 的格子。"))
	FSlateBrush Brush_GrayedOut;

	ENI_GridSlotState GridSlotState = ENI_GridSlotState::Unoccupied;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> FilterTintBorder;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> FilterBadgeBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> FilterBadgeText;

	bool bFilterHasRule = false;
	bool bFilterIsWhitelist = false;
	int32 FilterDragMatchState = 0;
	bool bPredictionPending = false;
	FString LastFilterBadgeStr;
	FString LastFilterTooltipStr;
	bool bLastFilterHadItem = false;
	bool bHasAppliedFilterVisual = false;

	UFUNCTION()
	void OnItemPopUpDestruct(UUserWidget* Menu);
};
