// Copyright @Xilan

#pragma once

#include "MVVMViewModelBase.h"
#include "UObject/PrimaryAssetId.h"
#include "UObject/SoftObjectPtr.h"
#include "HBT_TemplateEntryViewModel.generated.h"

class UHBT_TemplateAssetDefinition;
class UTexture2D;

/**
 * Per-row ViewModel for the HBT Template catalog list.
 * 包装一个 UHBT_TemplateAssetDefinition，并暴露轻量的 BindableField。
 *
 * 数量/库存语义不同于 HB BuildBackpack——HBT 模板是按"地皮 + 钱"购买的，没有"持有数量"概念，
 * 这里 IsAffordable / IsAlreadyOccupied 用于 UI 高亮与可点击判断。
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHBT_TemplateEntryViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void SetTemplateDefinition(UHBT_TemplateAssetDefinition* InDefinition);

	/** 根据当前激活的 UHB_DeveloperSettings::TemplateConstruction 配置刷新有效价格、材料与工期。 */
	void RefreshFromActiveConfig(const UObject* WorldContextObject = nullptr);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void SetSelected(bool bInSelected);

	/** UI 状态：玩家钱够不够 + 物品够不够。每帧或事件由 CatalogVM 同步。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void SetAffordable(bool bInAffordable);

	/** UI 状态：当前地皮是否已经被占（None != 时为 true）。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void SetParcelOccupied(bool bInOccupied);

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	UHBT_TemplateAssetDefinition* GetTemplateDefinition() const { return Definition; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	FPrimaryAssetId GetTemplateAssetId() const { return TemplateAssetId; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	FText GetDisplayName() const { return DisplayName; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	FText GetDescription() const { return Description; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	TSoftObjectPtr<UTexture2D> GetIcon() const { return Icon; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	UTexture2D* GetIconTexture() const;

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	int32 GetPriceMoney() const { return PriceMoney; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	int32 GetDaysToBuild() const { return DaysToBuild; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	FText GetResourcesText() const { return ResourcesText; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	FText GetPriceText() const { return PriceText; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	FText GetDaysText() const { return DaysText; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	bool IsSelected() const { return bSelected; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	bool IsAffordable() const { return bAffordable; }

	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	bool IsParcelOccupied() const { return bParcelOccupied; }

	/** 卡片可点击的便捷字段（钱够 + 地皮空 + 资产有效）。 */
	UFUNCTION(BlueprintPure, FieldNotify, Category="HomelandBuilder|Template|UI")
	bool CanPlaceOrder() const { return bAffordable && !bParcelOccupied && Definition != nullptr; }

	static FText FormatResourceItemDisplayName(const struct FGameplayTag& ItemTag);
	static FText FormatResourcesList(const TArray<struct FHBT_ResourceRequirement>& Resources, float Ratio = 1.0f);
	static FText FormatCostSummary(int32 Money, const TArray<struct FHBT_ResourceRequirement>& Resources, float Ratio = 1.0f, bool bFreeLabelWhenZero = true);

protected:
	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	TObjectPtr<UHBT_TemplateAssetDefinition> Definition;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	FPrimaryAssetId TemplateAssetId;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	FText DisplayName;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	FText Description;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	TSoftObjectPtr<UTexture2D> Icon;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	int32 PriceMoney = 0;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	int32 DaysToBuild = 0;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	FText ResourcesText;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	FText PriceText;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	FText DaysText;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	bool bSelected = false;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	bool bAffordable = false;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	bool bParcelOccupied = false;

private:
	void RefreshDerived(const UObject* WorldContextObject = nullptr);
};
