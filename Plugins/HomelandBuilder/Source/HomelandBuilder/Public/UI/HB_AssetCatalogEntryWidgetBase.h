// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Blueprint/IUserObjectListEntry.h"
#include "Blueprint/UserWidget.h"
#include "MVVMViewModelBase.h"
#include "HB_AssetCatalogEntryWidgetBase.generated.h"

class UButton;
class UHB_AssetCatalogEntryViewModel;
class UImage;
class UTextBlock;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FHB_OnAssetCatalogEntrySelectedBP,
	UHB_AssetCatalogEntryViewModel*, Entry);

/**
 * Base User Widget for a single asset catalog list row.
 *
 * Designed to be the EntryWidgetClass of a UListView in the build panel. ListView is given a
 * TArray<UHB_AssetCatalogEntryViewModel*>, and each entry widget receives its corresponding
 * ViewModel through IUserObjectListEntry::NativeOnListItemObjectSet.
 *
 * Blueprint subclasses must provide widgets named exactly:
 *   - IconImage (UImage)
 *   - DisplayNameText (UTextBlock)
 *   - QuantityText (UTextBlock)        // 显示玩家在建造背包里持有的数量
 *   - SelectButton (UButton)
 *
 * BindWidget is REQUIRED (not Optional) per project rules.
 */
UCLASS(Abstract)
class HOMELANDBUILDER_API UHB_AssetCatalogEntryWidgetBase : public UUserWidget, public IUserObjectListEntry
{
	GENERATED_BODY()

public:
	/** Returns the bound entry view model (may be null until the list view assigns it). */
	UFUNCTION(BlueprintPure, Category = "HomelandBuilder|UI")
	UHB_AssetCatalogEntryViewModel* GetEntryViewModel() const { return EntryViewModel; }

	/** Manually assigns the entry view model. Useful when not using IUserObjectListEntry. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void SetEntryViewModel(UHB_AssetCatalogEntryViewModel* InEntryViewModel);

	/** Synchronizes bound UMG controls directly from EntryViewModel (name, quantity, icon, opacity, selection). */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void RefreshFromViewModel();

	/** Fired when the user clicks the SelectButton on this entry. The owning panel listens. */
	UPROPERTY(BlueprintAssignable, Category = "HomelandBuilder|UI")
	FHB_OnAssetCatalogEntrySelectedBP OnEntrySelected;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	// IUserObjectListEntry
	virtual void NativeOnListItemObjectSet(UObject* ListItemObject) override;
	virtual void NativeOnEntryReleased() override;

	/** Blueprint hook called whenever the entry view model is assigned/replaced. */
	UFUNCTION(BlueprintImplementableEvent, Category = "HomelandBuilder|UI", meta = (DisplayName = "On Entry View Model Set"))
	void K2_OnEntryViewModelSet();

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UImage> IconImage;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> DisplayNameText;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> QuantityText;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UButton> SelectButton;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "HomelandBuilder|UI")
	TObjectPtr<UHB_AssetCatalogEntryViewModel> EntryViewModel;

private:
	UFUNCTION()
	void HandleSelectButtonClicked();

	void CacheDefaultVisualsIfNeeded();
	void CacheExtraPlaceholderTextBlocksIfNeeded();
	void BindToEntryViewModel();
	void UnbindFromEntryViewModel();
	void HandleEntryFieldValueChanged(UObject* Object, UE::FieldNotification::FFieldId FieldId);

	TArray<TWeakObjectPtr<UTextBlock>> ExtraNameTextBlocks;
	FLinearColor DefaultButtonBackgroundColor = FLinearColor::White;
	FLinearColor DefaultDisplayNameColor = FLinearColor::White;
	bool bCachedDefaultColors = false;
	bool bCachedExtraNameTextBlocks = false;
};
