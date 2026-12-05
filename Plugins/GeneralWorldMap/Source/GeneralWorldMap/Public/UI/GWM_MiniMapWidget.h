// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/GWM_MapData.h"
#include "GWM_MiniMapWidget.generated.h"

/**
 * Mini Map Base Widget
 */
UCLASS()
class GENERALWORLDMAP_API UGWM_MiniMapWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UGWM_MiniMapWidget(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintCallable, Category = "MapSystem|MiniMap")
	void SetCameraUpMode(bool bInCameraUpMode);

	UFUNCTION(BlueprintPure, Category = "MapSystem|MiniMap")
	bool IsCameraUpMode() const { return bCameraUpMode; }

	UFUNCTION(BlueprintCallable, Category = "MapSystem|MiniMap")
	void SetElevationThreshold(float InThreshold) { ElevationThreshold = InThreshold; }

	UFUNCTION(BlueprintPure, Category = "MapSystem|MiniMap")
	float GetElevationThreshold() const { return ElevationThreshold; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	UFUNCTION()
	void HandleMapDataAssetChanged(class UGWM_MapDataAsset* NewDataAsset);

	void HandleMapBoundsChanged();
	void HandleActiveConfigChanged();

	// 生成的切片类
	UPROPERTY(EditDefaultsOnly, Category = "MapSystem|Tiles")
	TSubclassOf<class UGWM_MapTileWidget> MapTileClass;

	UPROPERTY(Transient)
	TArray<TObjectPtr<class UGWM_MapTileWidget>> GeneratedTileWidgets;

	// 强制绑定的地图底图容器 (推荐使用 CanvasPanel，并设置 Clipping = Clip to Bounds)
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|MiniMap")
	TObjectPtr<class UPanelWidget> MapBackgroundWidget;

	// 强制绑定的玩家箭头图标，用于指示运动方向
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|MiniMap")
	TObjectPtr<class UWidget> PlayerArrowWidget;

	// 小地图固定的缩放比例 (决定底图放大多少倍)
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap")
	float MiniMapZoom = 2.0f;

	// 地图基础尺寸
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap")
	FVector2D BaseMapSize = FVector2D(2048.f, 2048.f);

	// 记录上一次的移动方向，避免停止移动时箭头瞬间归零
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapSystem|MiniMap")
	float LastMovementYaw = 0.0f;

	// --- 3A 进阶特性配置 (Heading-Up / FOV Cone / Edge Clamping) ---

	// 小地图双模式：false = North-Up (北向固定，玩家箭头旋转)；true = Camera-Up / Heading-Up (底图随视角旋转，玩家箭头恒定朝正上)
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap")
	bool bCameraUpMode = false;

	// 是否绘制摄像机视锥扇形 (Camera FOV Cone)
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap")
	bool bDrawCameraFOVCone = true;

	// 摄像机视锥开角 (度数)
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap", meta = (ClampMin = "10.0", ClampMax = "160.0"))
	float FOVConeAngle = 75.0f;

	// 摄像机视锥长度 (像素)
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap", meta = (ClampMin = "20.0"))
	float FOVConeLength = 110.0f;

	// 视锥扇形半透明填充/边框颜色
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap")
	FLinearColor FOVConeColor = FLinearColor(1.0f, 1.0f, 1.0f, 0.18f);

	// 是否启用超出小地图可视边界时的边缘吸附 (Radar Edge Clamping)
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap")
	bool bEnableEdgeClamping = true;

	// 边缘吸附内缩边距 (像素)
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap")
	float EdgeClampingPadding = 18.0f;

	// 当前正在追踪目标的金色脉冲光环颜色
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap|Tracking")
	FLinearColor PrimaryTrackingRingColor = FLinearColor(0.2f, 0.85f, 1.0f, 0.95f);

	/** 高程差判定阈值 (厘米，高于此值绘制上升箭头，低于负值绘制下降箭头) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap|POI")
	float ElevationThreshold = 250.0f;

	// --- POI 绘制配置 ---

	// 默认 POI 图标 Brush (当 DataAsset 中未配置特定类型时使用)
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap|POI")
	FSlateBrush DefaultPOIBrush;

	// 默认 POI 图标尺寸
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap|POI")
	FVector2D POIIconSize = FVector2D(24.f, 24.f);

	// 是否强制使用小地图本地配置的图标尺寸覆盖 DataAsset 中的尺寸
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap|POI")
	bool bOverrideDataAssetIconSize = false;

	// 小地图图标全局缩放系数 (用于对 DataAsset 配置的 POI/Marker 统一按比例缩小适配雷达，默认 0.75)
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap|POI", meta = (ClampMin = "0.1", ClampMax = "2.0"))
	float MiniMapIconScale = 0.75f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap|CustomMarker")
	FVector2D CustomMarkerIconSize = FVector2D(20.f, 20.f);

	// --- 任务追踪 POI 配置 (Quest Tracking) ---

	// 任务追踪图标 Brush
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap|QuestTracking")
	FSlateBrush QuestPOIBrush;

	// 任务追踪图标尺寸 (小地图中稍小一些)
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap|QuestTracking")
	FVector2D QuestPOIIconSize = FVector2D(28.f, 28.f);

	// 任务编号字体
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap|QuestTracking")
	FSlateFontInfo QuestNumberFont;

	// 任务编号文字颜色
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|MiniMap|QuestTracking")
	FLinearColor QuestNumberTextColor = FLinearColor::White;

private:
	void InitializeMapTiles();
	void GetTileUIPlacement(const struct FGWM_MapTileConfig& TileConfig, FVector2D& OutPosition, FVector2D& OutSize) const;
	FVector2D MeasureCachedText(const FString& Text, const FSlateFontInfo& Font) const;

	mutable TMap<FGWM_TextMeasureKey, FVector2D> QuestNumberTextSizeCache;
	FDelegateHandle MapBoundsChangedHandle;
	FDelegateHandle ActiveConfigChangedHandle;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FGWM_WidgetNativePaintSafetyTest;
#endif
};
