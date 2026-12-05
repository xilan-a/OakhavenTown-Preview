// Copyright @Xilan

#pragma once

#include "Blueprint/UserWidget.h"
#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "NI_EquipmentSlotWidget.generated.h"

class UImage;
class UProgressBar;
class UTextBlock;
class UNI_HoverItem;
class UNI_InventoryBaseComponent;
struct FNI_ItemManifest;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEquipmentSlotClicked, const FGameplayTag&, SlotTag);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEquipmentSlotHovered, const FGameplayTag&, SlotTag);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnEquipmentSlotUnhovered, const FGameplayTag&, SlotTag);

DECLARE_MULTICAST_DELEGATE_OneParam(FOnEquipmentSlotHoveredNative, const FGameplayTag&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnEquipmentSlotUnhoveredNative, const FGameplayTag&);

/**
 * 装备槽 UI 控件。
 * 承载特定装备插槽（如 Equipment.Slot.MainHand、OffHand）的显示与拖放穿脱交互。
 */
UCLASS(Blueprintable)
class NORMALINVENTORY_API UNI_EquipmentSlotWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& InMouseEvent) override;

	UFUNCTION(BlueprintCallable, Category = "Inventory|Equipment")
	void SetInventoryComponent(UNI_InventoryBaseComponent* InInventoryComponent);

	UFUNCTION(BlueprintPure, Category = "Inventory|Equipment")
	UNI_InventoryBaseComponent* GetInventoryComponent() const { return InventoryComponent.Get(); }

	UFUNCTION(BlueprintCallable, Category = "Inventory|Equipment")
	void SetEquipmentSlotTag(const FGameplayTag& InSlotTag);

	UFUNCTION(BlueprintPure, Category = "Inventory|Equipment")
	FGameplayTag GetEquipmentSlotTag() const { return EquipmentSlotTag; }

	UFUNCTION(BlueprintCallable, Category = "Inventory|Equipment")
	void RefreshSlotDisplay();

	void SetImageBrush(const FSlateBrush& Brush);

	UPROPERTY(BlueprintAssignable, Category = "Inventory|Equipment")
	FOnEquipmentSlotClicked OnEquipmentSlotClicked;

	UPROPERTY(BlueprintAssignable, Category = "Inventory|Equipment")
	FOnEquipmentSlotHovered OnEquipmentSlotHovered;

	UPROPERTY(BlueprintAssignable, Category = "Inventory|Equipment")
	FOnEquipmentSlotUnhovered OnEquipmentSlotUnhovered;

	FOnEquipmentSlotHoveredNative OnEquipmentSlotHoveredNative;
	FOnEquipmentSlotUnhoveredNative OnEquipmentSlotUnhoveredNative;

protected:
	UFUNCTION()
	void HandleInventoryViewChanged();

	void BindDelegates();
	void UnbindDelegates();
	void HandleLocalDragStateChanged(bool bHasDragItem);
	void ResolveOptionalWidgets();
	bool ResolveEquippedManifest(FNI_ItemManifest& OutManifest) const;
	TSubclassOf<UNI_HoverItem> ResolveHoverItemClass() const;
	bool SubmitUnequipToInventory();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Equipment",
		meta = (Categories = "Equipment.Slot", ToolTip = "该控件绑定的装备插槽标签。"))
	FGameplayTag EquipmentSlotTag;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> Image_Slot;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UImage> Image_ItemIcon;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Inventory|Equipment")
	TObjectPtr<UProgressBar> ProgressBar_Durability;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Inventory|Equipment")
	TObjectPtr<UTextBlock> Text_AmmoCount;

	UPROPERTY(EditAnywhere, Category = "Inventory|Equipment",
		meta = (ToolTip = "插槽未装备时的默认底图笔刷。"))
	FSlateBrush EmptySlotBrush;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Equipment")
	TWeakObjectPtr<UNI_InventoryBaseComponent> InventoryComponent;

	FDelegateHandle LocalDragStateChangedHandle;
	bool bDelegatesBound = false;
};
