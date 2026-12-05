// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "Styling/SlateBrush.h"
#include "Fonts/SlateFontInfo.h"
#include "Types/GWM_MapData.h"
#include "GWM_CompassBarWidget.generated.h"

class UGWM_MapManagerSubsystem;
class UGWM_TrackingSubsystem;
class UGWM_QuestTrackingSubsystem;
class UGWM_MapDataAsset;

/**
 * 3A 级水平罗盘条控件 (Skyrim / KCD2 / Elden Ring 风格 Compass Bar)
 * 纯 Slate NativePaint 批量绘制，零 Widget 实例化开销
 */
UCLASS()
class GENERALWORLDMAP_API UGWM_CompassBarWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UGWM_CompassBarWidget(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintCallable, Category = "Compass|POI")
	void SetElevationThreshold(float InThreshold) { ElevationThreshold = InThreshold; }

	UFUNCTION(BlueprintPure, Category = "Compass|POI")
	float GetElevationThreshold() const { return ElevationThreshold; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	UFUNCTION()
	void HandleMapDataAssetChanged(UGWM_MapDataAsset* NewDataAsset);

	void SyncBrushesFromDataAsset(const UGWM_MapDataAsset* DataAsset);

	// --- 罗盘条基础外观与视角配置 ---

	/** 罗盘水平视角开角 (度数，如 180° 表示屏幕两侧分别对应当前朝向左右各 90°) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|View", meta = (ClampMin = "60.0", ClampMax = "360.0"))
	float CompassFOV = 180.0f;

	/** 罗盘主刻度线间隔 (度数，默认每 15° 一个刻度) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|View", meta = (ClampMin = "5.0", ClampMax = "45.0"))
	float TickIntervalDegrees = 15.0f;

	/** 罗盘刻度线高度 (小刻度与大刻度) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|Style")
	float MinorTickHeight = 6.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|Style")
	float MajorTickHeight = 12.0f;

	/** 罗盘基准线厚度 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|Style")
	float BaseLineThickness = 1.5f;

	/** 罗盘线条与主刻度颜色 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|Style")
	FLinearColor CompassLineColor = FLinearColor(0.76f, 0.59f, 0.28f, 0.80f);

	/** 基准方向文字字体 (N / NE / E / SE / S / SW / W / NW) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|Style")
	FSlateFontInfo CardinalFont;

	/** 主基准方向文字颜色 (正北/正东/正南/正西) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|Style")
	FLinearColor CardinalTextColor = FLinearColor(0.94f, 0.80f, 0.46f, 1.0f);

	/** 次级基准方向文字颜色 (东北/东南/西南/西北) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|Style")
	FLinearColor SubCardinalTextColor = FLinearColor(0.76f, 0.75f, 0.72f, 0.85f);

	// --- POI 与追踪元素配置 ---

	/** 默认 POI 图标 Brush */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|POI")
	FSlateBrush DefaultPOIBrush;

	/** 高程差判定阈值 (厘米，高于此值绘制上升箭头，低于负值绘制下降箭头) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|POI")
	float ElevationThreshold = 250.0f;

	/** 默认 POI 图标尺寸 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|POI")
	FVector2D POIIconSize = FVector2D(20.0f, 20.0f);

	/** 罗盘检测 POI 的最大感知距离 (厘米，超出则不显示) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|POI")
	float MaxPOIDistance = 20000.0f;

	/** 远距离 POI 尺寸衰减最小值 (0.5 - 1.0) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|POI", meta = (ClampMin = "0.3", ClampMax = "1.0"))
	float MinPOIScale = 0.65f;

	/** 远距离 POI 透明度衰减最小值 (0.2 - 1.0) */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|POI", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float MinPOIAlpha = 0.4f;

	/** 任务 POI 图标 Brush */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|Quest")
	FSlateBrush QuestPOIBrush;

	/** 任务 POI 图标尺寸 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|Quest")
	FVector2D QuestPOIIconSize = FVector2D(24.0f, 24.0f);

	/** 任务编号字体 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|Quest")
	FSlateFontInfo QuestNumberFont;

	/** 任务编号文字颜色 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|Quest")
	FLinearColor QuestNumberTextColor = FLinearColor::White;

	/** 当前主追踪目标的脉冲光环颜色 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|Tracking")
	FLinearColor PrimaryTrackingRingColor = FLinearColor(0.94f, 0.80f, 0.46f, 0.95f);

	/** 朝向平滑插值速度 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "Compass|Smoothing")
	float YawInterpSpeed = 15.0f;

private:
	void EnsureFallbackIconBrushes();

	float CurrentCameraYaw = 0.0f;
	float SmoothedYaw = 0.0f;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FallbackPOITexture = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> FallbackQuestTexture = nullptr;

	FVector2D MeasureCachedText(const FString& Text, const FSlateFontInfo& Font) const;
	mutable TMap<FGWM_TextMeasureKey, FVector2D> TextSizeCache;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FGWM_CompassBarWidgetTest;
	friend class FGWM_WidgetNativePaintSafetyTest;
#endif
};
