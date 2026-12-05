// Copyright @Xilan. Showcase Level & QA Testbed Pure C++ Runtime Widgets.

#pragma once

#include "CoreMinimal.h"
#include "UI/GWM_MapTileWidget.h"
#include "UI/GWM_MiniMapWidget.h"
#include "UI/GWM_WorldMapWidget.h"
#include "UI/GWM_LegendWidget.h"
#include "UI/GWM_MarkerMenuWidget.h"
#include "UI/GWM_MarkerMenuItemWidget.h"
#include "UI/GWM_TrackingIndicatorWidget.h"
#include "GWM_LevelRuntimeWidgets.generated.h"

class UGWM_LevelControlCenterWidget;
class UGWM_CompassBarWidget;
class UCanvasPanel;
class UBorder;
class UOverlay;
class UTextBlock;
class UTexture2D;

/**
 * 演示关卡主 HUD 容器控件。
 * 统筹整合屏幕顶部水平罗盘条、右上角小地图、全屏 3D 追踪指示器以及左上角按键提示面板。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API UGWM_LevelHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UGWM_LevelHUDWidget(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(BlueprintReadOnly, Category = "HUD")
	TObjectPtr<UCanvasPanel> RootCanvas;

	UPROPERTY(BlueprintReadOnly, Category = "HUD")
	TObjectPtr<UOverlay> CompassOverlay;

	UPROPERTY(BlueprintReadOnly, Category = "HUD")
	TObjectPtr<UGWM_CompassBarWidget> CompassBarWidget;

	UPROPERTY(BlueprintReadOnly, Category = "HUD")
	TObjectPtr<class UGWM_LevelMiniMapWidget> MiniMapWidget;

	UPROPERTY(BlueprintReadOnly, Category = "HUD")
	TObjectPtr<class UGWM_LevelTrackingIndicatorWidget> TrackingIndicatorWidget;

	UPROPERTY(BlueprintReadOnly, Category = "HUD")
	TObjectPtr<UBorder> HotkeyTipBorder;

	/** 底部正中央 ActionToast 浮动提示外框 (R9) */
	UPROPERTY(BlueprintReadOnly, Category = "HUD")
	TObjectPtr<UBorder> ActionToastBorder;

	/** 底部正中央 ActionToast 浮动提示文本 (R9) */
	UPROPERTY(BlueprintReadOnly, Category = "HUD")
	TObjectPtr<UTextBlock> ActionToastText;

	/** 准星下方实时交互悬停提示外框 */
	UPROPERTY(BlueprintReadOnly, Category = "HUD")
	TObjectPtr<UBorder> InteractionPromptBorder;

	/** 准星下方实时交互悬停提示文本 */
	UPROPERTY(BlueprintReadOnly, Category = "HUD")
	TObjectPtr<UTextBlock> InteractionPromptText;

	/** 屏幕正中央微准星指示器 */
	UPROPERTY(BlueprintReadOnly, Category = "HUD")
	TObjectPtr<UTextBlock> CenterReticleText;

	/** 显示浮动提示，并在 4 秒后自动隐藏 */
	UFUNCTION(BlueprintCallable, Category = "HUD")
	void ShowActionToast(const FString& Message);

	/** 隐藏浮动提示 */
	UFUNCTION(BlueprintCallable, Category = "HUD")
	void HideActionToast();

	/** 显示实时悬停/靠近交互提示（如 "按 [F] 交互：..."） */
	UFUNCTION(BlueprintCallable, Category = "HUD")
	void ShowInteractionPrompt(const FString& PromptMessage);

	/** 隐藏实时悬停/靠近交互提示 */
	UFUNCTION(BlueprintCallable, Category = "HUD")
	void HideInteractionPrompt();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

	/** 幂等构建/补齐完整 HUD 控件树，禁止业务函数直接调用 NativeConstruct */
	void EnsureHUDWidgetTree();

private:
	FTimerHandle ToastTimerHandle;
};

/**
 * 纯 C++ 零蓝图地图切片控件
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API UGWM_LevelMapTileWidget : public UGWM_MapTileWidget
{
	GENERATED_BODY()

public:
	UGWM_LevelMapTileWidget(const FObjectInitializer& ObjectInitializer);

	void SetFadeSpeed(float InSpeed) { FogFadeSpeed = InSpeed; }
	void SetLockedFog(float InAmount) { LockedFogAmount = InAmount; }
	float GetLockedFog() const { return LockedFogAmount; }

#if WITH_DEV_AUTOMATION_TESTS
	friend class FGWM_LevelZone3_FogFadeAnimationTest;
#endif

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};

/**
 * 纯 C++ 零蓝图小地图控件
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API UGWM_LevelMiniMapWidget : public UGWM_MiniMapWidget
{
	GENERATED_BODY()

public:
	friend class UGWM_LevelControlCenterWidget;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FGWM_LevelZone1_ElevationThresholdTest;
#endif

	void SetCameraUp(bool bCameraUp) { SetCameraUpMode(bCameraUp); }
	void SetMiniMapZoomVal(float InZoom) { MiniMapZoom = InZoom; }
	void SetMiniMapIconScaleVal(float InScale) { MiniMapIconScale = InScale; }
	void SetDrawCameraFOVCone(bool bDraw) { bDrawCameraFOVCone = bDraw; }
	void SetFOVConeAngleVal(float InAngle) { FOVConeAngle = InAngle; }
	void SetEnableEdgeClamping(bool bEnable) { bEnableEdgeClamping = bEnable; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};

/**
 * 纯 C++ 零蓝图大地图控件
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API UGWM_LevelWorldMapWidget : public UGWM_WorldMapWidget
{
	GENERATED_BODY()

public:
	UGWM_LevelWorldMapWidget(const FObjectInitializer& ObjectInitializer);

	friend class UGWM_LevelControlCenterWidget;
	friend class AGWM_LevelPlayerController;
#if WITH_DEV_AUTOMATION_TESTS
	friend class FGWM_LevelZone2_SpatialClusteringStressTest;
#endif

	void SetZoomSpeed(float InSpeed) { ZoomInterpSpeed = InSpeed; }
	float GetZoomSpeed() const { return ZoomInterpSpeed; }
	void SetPanSpeed(float InSpeed) { PanInterpSpeed = InSpeed; }
	float GetPanSpeed() const { return PanInterpSpeed; }
	void SetBoundsClamping(bool bClamp) { bClampPanToViewportBounds = bClamp; }
	bool GetBoundsClamping() const { return bClampPanToViewportBounds; }
	void SetClusterDistanceThreshold(float InThreshold) { ClusterDistanceThreshold = InThreshold; }
	float GetClusterDistanceThreshold() const { return ClusterDistanceThreshold; }
	void SetSemanticZoom(bool bEnable) { SetEnableSemanticZoom(bEnable); }
	const TArray<TObjectPtr<class UGWM_MapTileWidget>>& GetTileWidgets() const { return GeneratedTileWidgets; }

	/** 在全屏大地图上显示操作或传送状态反馈提示，并在 4 秒后自动隐藏 */
	void ShowMapToast(const FString& Message, bool bIsSuccess = true);

	/** 隐藏大地图反馈提示 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|UI")
	void HideMapToast();

	UPROPERTY(Transient, BlueprintReadOnly, Category = "MapSystem|UI")
	TObjectPtr<UBorder> MapToastBorder;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "MapSystem|UI")
	TObjectPtr<UTextBlock> MapToastText;

protected:
	virtual void NativeDestruct() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	FTimerHandle MapToastTimerHandle;
};

/**
 * 纯 C++ 零蓝图图例项控件
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API UGWM_LevelLegendWidget : public UGWM_LegendWidget
{
	GENERATED_BODY()

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};

/**
 * 纯 C++ 零蓝图自定义标记菜单项控件
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API UGWM_LevelMarkerMenuItemWidget : public UGWM_MarkerMenuItemWidget
{
	GENERATED_BODY()

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};

/**
 * 纯 C++ 零蓝图自定义标记菜单控件
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API UGWM_LevelMarkerMenuWidget : public UGWM_MarkerMenuWidget
{
	GENERATED_BODY()

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};

/**
 * 纯 C++ 零蓝图 3D 屏幕边缘追踪指示器控件
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API UGWM_LevelTrackingIndicatorWidget : public UGWM_TrackingIndicatorWidget
{
	GENERATED_BODY()

public:
	void SetScreenPaddingVal(const FMargin& InPadding) { SetScreenPadding(InPadding); }
	void SetHideWhenReached(bool bHide) { bHideWhenReached = bHide; }
	void SetHideWhenUnavailable(bool bHide) { bHideWhenUnavailable = bHide; }

protected:
	virtual void NativeConstruct() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void EnsureDirectionalArrowBrush();

	/** 强引用托管方向性箭头程序化纹理，防止 GC 回收 */
	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> DirectionalArrowTexture;
};
