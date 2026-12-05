// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "GameplayTagContainer.h"
#include "MVVMViewModelBase.h"
#include "UObject/SoftObjectPtr.h"
#include "HB_AssetCatalogEntryViewModel.generated.h"

class UBuildingAssetDefinition;
class UTexture2D;

/**
 * Per-row ViewModel for the build mode asset catalog list.
 * Wraps a single UBuildingAssetDefinition and exposes lightweight, BindableField friendly fields.
 *
 * The owning UHB_BuildModeViewModel is responsible for spawning / disposing entries when its catalog
 * changes; UHB_AssetCatalogEntryWidgetBase consumes one of these via IUserObjectListEntry.
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHB_AssetCatalogEntryViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	/** Replaces the wrapped asset definition and re-broadcasts every dependent FieldNotify. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void SetAssetDefinition(UBuildingAssetDefinition* InAssetDefinition);

	/** Updates whether this entry is currently selected in the catalog list. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void SetSelected(bool bInSelected);

	/** 设置玩家在建造背包里持有的数量（用于卡片右下角数字展示与可点击性判断）。 */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void SetQuantity(int32 InQuantity);

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	UBuildingAssetDefinition* GetAssetDefinition() const { return AssetDefinition; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	FText GetDisplayName() const { return DisplayName; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	FText GetDescription() const { return Description; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	TSoftObjectPtr<UTexture2D> GetIcon() const { return Icon; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	FGameplayTagContainer GetAssetTags() const { return AssetTags; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	bool IsSelected() const { return bSelected; }

	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	int32 GetQuantity() const { return Quantity; }

	/** 是否可点击放置（无 ItemTag 资产自由放置，有 ItemTag 则需数量 > 0）。便于 BP MVVM 直接绑定到按钮 IsEnabled。 */
	UFUNCTION(BlueprintPure, FieldNotify, Category = "HomelandBuilder|UI")
	bool IsAvailable() const;

protected:
	UPROPERTY(Transient, BlueprintReadOnly, Category = "HomelandBuilder|UI")
	TObjectPtr<UBuildingAssetDefinition> AssetDefinition;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "HomelandBuilder|UI")
	FText DisplayName;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "HomelandBuilder|UI")
	FText Description;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "HomelandBuilder|UI")
	TSoftObjectPtr<UTexture2D> Icon;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (Categories = "HomelandBuilder.Asset"))
	FGameplayTagContainer AssetTags;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "HomelandBuilder|UI")
	bool bSelected = false;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "HomelandBuilder|UI")
	int32 Quantity = 0;

private:
	void RefreshDerivedFromAsset();
};
