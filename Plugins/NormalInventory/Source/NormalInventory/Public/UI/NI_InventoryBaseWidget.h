// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/SlateWrapperTypes.h"
#include "Types/NI_InventoryData.h"
#include "NI_InventoryBaseWidget.generated.h"

class UNI_InventoryBaseComponent;
class UNI_InventoryItem;
class UNI_HoverItem;
class UImage;
class UTextBlock;
class UWidget;

UCLASS()
class NORMALINVENTORY_API UNI_InventoryBaseWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	virtual void SetDisplayedInventoryComponent(
		UNI_InventoryBaseComponent* InInventory);
	virtual void SetInteractionControllerInventory(
		UNI_InventoryBaseComponent* InInventory);
	UNI_InventoryBaseComponent* GetDisplayedInventoryComponent() const
	{
		return DisplayedInventoryComponent.Get();
	}
	UNI_InventoryBaseComponent* GetInteractionControllerInventory() const
	{
		return InteractionControllerInventory.Get();
	}

	virtual void OnItemHovered(UNI_InventoryItem* Item) {}
	virtual void OnItemUnHovered() {}
	virtual bool HasHoverItem() const { return false; }
	virtual bool AllowsItemContextMenu() const { return true; }
	virtual ESlateVisibility GetOpenVisibility() const;
	virtual UWidget* GetInventoryPanelWidget() const;
	virtual UWidget* GetEquipmentPanelWidget() const { return nullptr; }

	/** 库存事务失败/拒绝反馈钩子（服务端拒绝或预测回滚时触发，蓝图可覆写以播放提示/音效）。 */
	UFUNCTION(BlueprintNativeEvent, Category = "Inventory|Feedback")
	void OnInventoryTransactionFailed(const FNI_InventoryTransactionResult& Result);
	virtual void OnInventoryTransactionFailed_Implementation(const FNI_InventoryTransactionResult& Result);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual void ApplyInventoryHitTestPolicy();
	bool HasActiveLocalDrag() const;
	bool IsInventoryMenuOpenForHitTest() const;
	void RefreshMoneyDisplay();

	UPROPERTY(Transient)
	TWeakObjectPtr<UNI_InventoryBaseComponent> DisplayedInventoryComponent;

	UPROPERTY(Transient)
	TWeakObjectPtr<UNI_InventoryBaseComponent> InteractionControllerInventory;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> MoneyDisplayWidget;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> MoneyIcon;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> MoneyText;

private:
	UFUNCTION()
	void HandleDisplayedInventoryMoneyChanged(int32 OldMoney, int32 NewMoney);

	UFUNCTION()
	void HandleMoneyDisplayMenuToggled(bool bIsOpen);

	UFUNCTION()
	void HandleInventoryTransactionCompleted(const FNI_InventoryTransactionResult& Result);

	bool ShouldShowMoneyDisplay() const;
	void ConfigureMoneyDisplayStyle() const;
	void BindBaseDelegates();
	void UnbindBaseDelegates();
	void UnbindDisplayedMoneyDelegates(UNI_InventoryBaseComponent* Inventory);
	void UnbindInteractionMoneyDelegates(UNI_InventoryBaseComponent* Inventory);
	void RefreshLocalDragBinding();
	void UnbindLocalDragDelegate();
	void HandleLocalDragStateChanged(bool bHasDragItem);

	TWeakObjectPtr<UNI_InventoryBaseComponent> BoundDragControllerInventory;
	FDelegateHandle LocalDragStateChangedHandle;
	bool bBaseDelegatesBound = false;
	int32 LastDisplayedMoney = INDEX_NONE;
};
