// Copyright @Xilan. Production Pure-C++ Default Runtime Widgets for GeneralWorldMap.

#pragma once

#include "CoreMinimal.h"
#include "UI/GWM_MapTileWidget.h"
#include "UI/GWM_MiniMapWidget.h"
#include "UI/GWM_WorldMapWidget.h"
#include "UI/GWM_LegendWidget.h"
#include "UI/GWM_MarkerMenuWidget.h"
#include "UI/GWM_MarkerMenuItemWidget.h"
#include "UI/GWM_TrackingIndicatorWidget.h"
#include "GWM_DefaultRuntimeWidgets.generated.h"

class UBorder;
class UTextBlock;
class UTexture2D;

/**
 * 生产运行时默认地图切片控件（纯 C++ 零蓝图依赖，支持战争迷雾平滑淡出）。
 */
UCLASS(BlueprintType, Blueprintable)
class GENERALWORLDMAP_API UGWM_DefaultMapTileWidget : public UGWM_MapTileWidget
{
	GENERATED_BODY()

public:
	UGWM_DefaultMapTileWidget(const FObjectInitializer& ObjectInitializer);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};

/**
 * 生产运行时默认小地图控件（纯 C++ 零蓝图依赖，支持黑曜石鎏金外框、裁剪、视锥扇形与程序化矢量箭头）。
 */
UCLASS(BlueprintType, Blueprintable)
class GENERALWORLDMAP_API UGWM_DefaultMiniMapWidget : public UGWM_MiniMapWidget
{
	GENERATED_BODY()

public:
	UGWM_DefaultMiniMapWidget(const FObjectInitializer& ObjectInitializer);

protected:
	virtual void NativeConstruct() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void EnsureFallbackBrushes();

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FallbackPlayerArrowTexture;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FallbackPinTexture;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FallbackQuestDiamondTexture;
};

/**
 * 生产运行时默认图例条目控件（紧凑单行图标 + 名称，支持左键点击过滤）。
 */
UCLASS(BlueprintType, Blueprintable)
class GENERALWORLDMAP_API UGWM_DefaultLegendWidget : public UGWM_LegendWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void EnsureFallbackIconBrush();

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FallbackPinTexture;
};

/**
 * 生产运行时默认自定义标记菜单条目控件。
 */
UCLASS(BlueprintType, Blueprintable)
class GENERALWORLDMAP_API UGWM_DefaultMarkerMenuItemWidget : public UGWM_MarkerMenuItemWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FallbackPinTexture;
};

/**
 * 生产运行时默认自定义标记菜单弹窗控件。
 */
UCLASS(BlueprintType, Blueprintable)
class GENERALWORLDMAP_API UGWM_DefaultMarkerMenuWidget : public UGWM_MarkerMenuWidget
{
	GENERATED_BODY()

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};

/**
 * 生产运行时默认全屏大地图控件（源自 GWM 演示关卡新版 UI 架构，统一黑曜石 + 鎏金主题）。
 * 含深色全屏防刺眼底板、RetainerBox 地图画布、紧凑左上角图例筛选面板、顶部操作指引条、
 * 底部缩放条与操作反馈 Toast，支持 Esc / M 回调关闭。
 */
UCLASS(BlueprintType, Blueprintable)
class GENERALWORLDMAP_API UGWM_DefaultWorldMapWidget : public UGWM_WorldMapWidget
{
	GENERATED_BODY()

public:
	UGWM_DefaultWorldMapWidget(const FObjectInitializer& ObjectInitializer);

	/** 在全屏大地图底部显示操作或快速传送状态反馈提示，并在 4 秒后自动隐藏。 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|UI")
	void ShowMapToast(const FString& Message, bool bIsSuccess = true);

	/** 立即隐藏大地图底部反馈提示。 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|UI")
	void HideMapToast();

	/** 当用户在地图内按下关闭键（如 Esc）时广播，交由 PlayerController 统一关闭并恢复输入栈。 */
	FSimpleMulticastDelegate OnRequestClose;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "MapSystem|UI")
	TObjectPtr<UBorder> MapToastBorder;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "MapSystem|UI")
	TObjectPtr<UTextBlock> MapToastText;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
	void EnsureFallbackBrushes();

	FTimerHandle MapToastTimerHandle;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FallbackPlayerArrowTexture;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FallbackPinTexture;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FallbackClusterTexture;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FallbackQuestDiamondTexture;
};

/**
 * 生产运行时默认 3D 屏幕边缘追踪指示器控件（含程序化方向箭头与高对比度距离/名称胶囊标签）。
 */
UCLASS(BlueprintType, Blueprintable)
class GENERALWORLDMAP_API UGWM_DefaultTrackingIndicatorWidget : public UGWM_TrackingIndicatorWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

private:
	void EnsureDirectionalArrowBrush();

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> DirectionalArrowTexture;
};
