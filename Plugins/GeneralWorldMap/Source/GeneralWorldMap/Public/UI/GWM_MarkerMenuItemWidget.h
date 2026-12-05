// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "Data/GWM_MapDataAsset.h"
#include "GWM_MarkerMenuItemWidget.generated.h"

class UButton;
class UImage;
class UGWM_MarkerMenuWidget;

/**
 * 动态生成的标记菜单项
 */
UCLASS()
class GENERALWORLDMAP_API UGWM_MarkerMenuItemWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void InitMenuItem(UGWM_MarkerMenuWidget* InParentMenu, const FGameplayTag& InMarkerTag, const FGWM_POIIconConfig& IconConfig);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|UI")
	TObjectPtr<UButton> MarkerButton;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|UI")
	TObjectPtr<UImage> MarkerImage;

private:
	UFUNCTION()
	void OnButtonClicked();

	UPROPERTY(Transient)
	TWeakObjectPtr<UGWM_MarkerMenuWidget> ParentMenu;

	UPROPERTY(Transient, meta = (Categories = "Map.POI"))
	FGameplayTag MarkerTag;

	UPROPERTY(Transient)
	FGWM_POIIconConfig CachedIconConfig;
	bool bHasCachedIconConfig = false;
};
