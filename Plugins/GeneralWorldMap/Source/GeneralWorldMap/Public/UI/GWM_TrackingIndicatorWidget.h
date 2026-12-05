// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/GWM_TrackingData.h"
#include "Layout/Margin.h"
#include "Styling/SlateBrush.h"
#include "GWM_TrackingIndicatorWidget.generated.h"

class UImage;
class UTextBlock;
class UGWM_TrackingSubsystem;
class UGWM_MapManagerSubsystem;
class UGWM_MapDataAsset;

/**
 * 屏幕边缘/世界追踪 HUD 引导指示器 Widget。
 * 绑定并显示当前追踪目标的距离、名称与屏幕边缘指引箭头。
 */
UCLASS()
class GENERALWORLDMAP_API UGWM_TrackingIndicatorWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	/** 设置屏幕四边安全边距（像素） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|TrackingIndicator")
	void SetScreenPadding(const FMargin& InPadding) { ScreenPadding = InPadding; }

	/** 强制刷新指示器显示与坐标 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|TrackingIndicator")
	void RefreshIndicator();

	/** 当前指示器是否被吸附在屏幕边缘 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|TrackingIndicator")
	bool IsIndicatorClamped() const { return bIsIndicatorClamped; }

protected:
	/** 响应主追踪目标变更 */
	UFUNCTION()
	void HandlePrimaryTargetChanged(const FGWM_TrackableId& NewTargetId);

	/** 响应追踪状态变更 */
	UFUNCTION()
	void HandleTrackingStateChanged(EGWM_TrackingTargetState NewState, EGWM_TrackingTargetState OldState);

	/** 响应高频快照更新 */
	UFUNCTION()
	void HandleSnapshotUpdated(const FGWM_TrackingSnapshot& Snapshot);

	/** 响应地图数据资产切换 */
	UFUNCTION()
	void HandleMapDataAssetChanged(UGWM_MapDataAsset* NewAsset);

	/** 响应全局插件配置热切换 */
	void HandleActiveConfigChanged();

	/** 指示器在屏内/屏外边缘吸附形态间切换时触发的蓝图回调 */
	UFUNCTION(BlueprintImplementableEvent, Category = "MapSystem|TrackingIndicator")
	void OnClampedStateChanged(bool bNewIsClamped);

	void ApplyPaddingFromDataAsset(const UGWM_MapDataAsset* Asset);
	void UpdateTargetTextsFromSubsystem();
	void ClearTargetTexts();
	void UpdateArrowAppearanceForClampedState(bool bClamped, float AngleDegrees);

protected:
	/** 边缘导向箭头图标（强制绑定 BindWidget） */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|TrackingIndicator")
	TObjectPtr<UImage> ArrowImage;

	/** 距离文本显示（强制绑定 BindWidget） */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|TrackingIndicator")
	TObjectPtr<UTextBlock> DistanceText;

	/** 目标名称文本显示（强制绑定 BindWidget） */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget), Category = "MapSystem|TrackingIndicator")
	TObjectPtr<UTextBlock> TargetNameText;

	/** 屏内形态可选替换 Brush（未配置时保留 ArrowImage 原 Brush） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|TrackingIndicator")
	FSlateBrush OnScreenArrowBrush;

	/** 屏外边缘吸附形态可选替换 Brush（未配置时保留 ArrowImage 原 Brush） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|TrackingIndicator")
	FSlateBrush OffScreenArrowBrush;

	/** 屏内未吸附时的箭头朝向角（默认 90° 指向正下方目标点） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|TrackingIndicator")
	float OnScreenArrowAngle = 90.0f;

	/** 屏幕边缘安全边距 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|TrackingIndicator")
	FMargin ScreenPadding = FMargin(60.0f, 60.0f, 60.0f, 60.0f);

	/** 当进入到达半径时是否自动隐藏 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|TrackingIndicator")
	bool bHideWhenReached = true;

	/** 当目标未解析或隐藏时是否隐藏 Widget */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|TrackingIndicator")
	bool bHideWhenUnavailable = true;

	/** 缓存的追踪子系统引用 */
	UPROPERTY(Transient)
	TWeakObjectPtr<UGWM_TrackingSubsystem> CachedTrackingSubsystem;

	/** 缓存的地图管理子系统引用 */
	UPROPERTY(Transient)
	TWeakObjectPtr<UGWM_MapManagerSubsystem> CachedMapSubsystem;

private:
	FDelegateHandle ActiveConfigChangedHandle;
	bool bIsIndicatorClamped = false;
	bool bHasAppliedClampedState = false;
	FText LastAppliedTargetName;
	FText LastAppliedDistanceText;
};
