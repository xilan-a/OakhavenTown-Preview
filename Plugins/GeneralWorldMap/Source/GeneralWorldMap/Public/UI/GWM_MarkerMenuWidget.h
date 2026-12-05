// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "GWM_MarkerMenuWidget.generated.h"

class UPanelWidget;
class UGWM_MarkerMenuItemWidget;

/**
 * 自定义标记菜单，用于在大地图上点击时弹出，选择要放置的标记类型
 */
UCLASS(Abstract, Blueprintable)
class GENERALWORLDMAP_API UGWM_MarkerMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// 用于在创建后初始化并保存UV
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Menu")
	void InitMenu(const FVector2D& InTargetUV);

	// 供 MenuItem 调用的通用的处理函数，向服务器发送创建标记请求
	void ExecuteAddMarker(FGameplayTag MarkerTag);

	DECLARE_MULTICAST_DELEGATE(FGWM_OnMarkerMenuClosed);
	FGWM_OnMarkerMenuClosed OnMenuClosed;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	// 绑定的 UI 容器，用于放置动态生成的标记项 (例如 WrapBox, HorizontalBox)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|UI")
	TObjectPtr<UPanelWidget> MenuContainer;

	// 菜单项的蓝图类
	UPROPERTY(EditDefaultsOnly, Category = "MapSystem|Menu")
	TSubclassOf<UGWM_MarkerMenuItemWidget> MenuItemClass;

private:
	void NotifyMenuClosed();

	// 缓存从外部传入的UV位置
	FVector2D TargetUV = FVector2D::ZeroVector;
	bool bHasBroadcastMenuClosed = false;
};
