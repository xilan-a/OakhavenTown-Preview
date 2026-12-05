// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Data/GWM_MapDataAsset.h"
#include "GWM_LegendWidget.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FGWM_OnLegendFilterToggled, FGameplayTag, POITag, bool, bVisible);

/**
 * World Map Legend Item Widget (支持可点击交互式过滤)
 */
UCLASS()
class GENERALWORLDMAP_API UGWM_LegendWidget : public UUserWidget
{
	GENERATED_BODY()
	
public:
	// 初始化图例项
	UFUNCTION(BlueprintCallable, Category = "MapSystem|UI")
	void InitLegendItem(const FGWM_POIIconConfig& Config, UPARAM(meta = (Categories = "Map.POI")) const FGameplayTag& POITag);

	UPROPERTY(BlueprintAssignable, Category = "MapSystem|UI")
	FGWM_OnLegendFilterToggled OnLegendFilterToggled;

	UFUNCTION(BlueprintCallable, Category = "MapSystem|UI")
	void ToggleFilter();

	/** 由外部（如大地图代码调用 SetPOITypeFiltered / ClearPOIFilters）同步过滤透明态，不触发反向广播 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|UI")
	void SetFilteredOut(bool bInFilteredOut);

	UFUNCTION(BlueprintPure, Category = "MapSystem|UI")
	bool IsFilteredOut() const { return bIsFilteredOut; }

	UFUNCTION(BlueprintPure, Category = "MapSystem|UI", meta = (Categories = "Map.POI"))
	FGameplayTag GetAssociatedPOITag() const { return AssociatedPOITag; }

protected:
	virtual void NativeConstruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	void ApplyLegendVisuals();

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|UI")
	TObjectPtr<class UImage> IconImage;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|UI")
	TObjectPtr<class UTextBlock> NameText;

	UPROPERTY(Transient, meta = (Categories = "Map.POI"))
	FGameplayTag AssociatedPOITag;

	UPROPERTY(Transient)
	FGWM_POIIconConfig CachedConfig;
	bool bHasCachedConfig = false;
	bool bIsFilteredOut = false;
};
