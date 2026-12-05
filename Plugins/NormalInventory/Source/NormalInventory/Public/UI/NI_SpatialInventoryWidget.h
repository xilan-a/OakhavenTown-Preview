// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/SlateEnums.h"
#include "Types/NI_InventoryCommandTypes.h"
#include "UI/NI_InventoryBaseWidget.h"
#include "Types/NI_GridType.h"
#include "NI_SpatialInventoryWidget.generated.h"

class UWidgetSwitcher;
class UNI_InventoryGrid;
class UButton;
class UComboBoxString;
class UNI_ItemComponent;
class UCanvasPanel;
class UNI_ItemDescription;
class UNI_HotbarWidget;
class UUserWidget;
class UHorizontalBox;

UCLASS()
class NORMALINVENTORY_API UNI_SpatialInventoryWidget : public UNI_InventoryBaseWidget
{
	GENERATED_BODY()

public:
	FNI_SlotAvailabilityResult HasRoomForItem(UNI_ItemComponent* ItemComponent);
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	virtual UWidget* GetInventoryPanelWidget() const override;
	virtual UWidget* GetEquipmentPanelWidget() const override;
	virtual void SetDisplayedInventoryComponent(
		UNI_InventoryBaseComponent* InInventory) override;
	virtual void SetInteractionControllerInventory(
		UNI_InventoryBaseComponent* InInventory) override;

	UFUNCTION()
	void OnInventoryMenuToggled(bool bIsOpen);

	virtual void OnItemHovered(UNI_InventoryItem* Item) override;
	virtual void OnItemUnHovered() override;
	virtual bool HasHoverItem() const override;

	UFUNCTION(BlueprintCallable, Category = "Inventory")
	UNI_InventoryGrid* GetHotbarSourceGrid() const { return Grid_All; }

	UFUNCTION(BlueprintCallable, Category = "Inventory|Sort")
	ENI_InventorySortRule GetSelectedSortRule() const;

	const TArray<TObjectPtr<class UNI_EquipmentSlotWidget>>& GetEquipmentSlotWidgets() const { return EquipmentSlotWidgets; }

protected:
	virtual void ApplyInventoryHitTestPolicy() override;

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FNI_DeepReviewFixTestAccess;
#endif

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> CanvasPanel;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UHorizontalBox> HorizontalBox_0;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidgetSwitcher> Switcher;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UUserWidget> WBP_CloseButton;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UNI_InventoryGrid> Grid_All;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UNI_InventoryGrid> Grid_Consumables;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UNI_InventoryGrid> Grid_Craftables;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_All;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_Consumables;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_Craftables;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UComboBoxString> ComboBox_SortRule;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Button_Sort;

	UPROPERTY(EditAnywhere, Category = "Inventory",
		meta = (ToolTip = "物品描述面板 Widget 类。鼠标悬停物品一段时间后会创建并显示该描述面板。"))
	TSubclassOf<UNI_ItemDescription> ItemDescriptionClass;

	UPROPERTY()
	TObjectPtr<UNI_ItemDescription> ItemDescription;

	FTimerHandle DescriptionTimer;
	TWeakObjectPtr<UNI_InventoryItem> PendingDescriptionItem;

	UPROPERTY(EditAnywhere, Category = "Inventory",
		meta = (ToolTip = "悬停后显示物品描述的延迟时间，单位秒。调小会更快显示，调大会减少误触发。"))
	float DescriptionTimerDelay = 0.5f;

	UNI_ItemDescription* GetItemDescription();

	UFUNCTION()
	void ShowAll();

	UFUNCTION()
	void ShowConsumables();

	UFUNCTION()
	void ShowCraftables();

	TWeakObjectPtr<UNI_InventoryGrid> ActiveGrid;

	UPROPERTY(Transient)
	TObjectPtr<UWidget> EquipmentPanelWidget;

	UPROPERTY(Transient)
	TArray<TObjectPtr<class UNI_EquipmentSlotWidget>> EquipmentSlotWidgets;

	UPROPERTY(Transient)
	TObjectPtr<UNI_InventoryItem> EquippedPreviewItem;

	void EnsureEquipmentSlotsPanel();
	void RefreshEquipmentSlotsBinding();
	void HandleEquipmentSlotHovered(const FGameplayTag& SlotTag);
	void HandleEquipmentSlotUnhovered(const FGameplayTag& SlotTag);

	void BindSpatialDelegates();
	void UnbindSpatialDelegates();
	TSubclassOf<UNI_ItemDescription> ResolveItemDescriptionClass();
	void ApplyInventoryBindings();
	void ApplyInventoryPanelLayout();
	void ApplyInventoryViewportLayout();
	void BindCloseButton();
	void PopulateSortRuleOptions();
	void RefreshSortControlsVisibility(bool bMenuOpen);
	void SetActiveGrid(UNI_InventoryGrid* Grid, UButton* Button);
	void DisableButton(UButton* Button);
	void SetItemDescriptionSizeAndPosition(UNI_ItemDescription* Description, UCanvasPanel* Canvas) const;
	bool HasAnyGridHoverItem() const;

	bool bSpatialDelegatesBound = false;

	UFUNCTION()
	void HandleCloseButtonClicked();

	UFUNCTION()
	void HandleSortButtonClicked();

	UFUNCTION()
	void HandleSortRuleSelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType);

	UFUNCTION()
	UWidget* HandleGenerateSortRuleWidget(FString Item);

	/** Strong GC roots for UTextBlocks returned via ComboBox_SortRule::OnGenerateWidgetEvent
	 *  so Slate STextBlock never dereferences a GC'd StrikeBrush pointer on Paint. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> GeneratedSortRuleOptionWidgets;
};

UCLASS()
class NORMALINVENTORY_API UNI_ChestInventoryWidget : public UNI_SpatialInventoryWidget
{
	GENERATED_BODY()
};

UCLASS()
class NORMALINVENTORY_API UNI_ShopInventoryWidget : public UNI_SpatialInventoryWidget
{
	GENERATED_BODY()

public:
	virtual bool AllowsItemContextMenu() const override { return false; }
};
