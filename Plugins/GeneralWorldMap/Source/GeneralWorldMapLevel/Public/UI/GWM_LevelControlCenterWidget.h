// Copyright @Xilan. Showcase Level & QA Testbed Full-Screen Control Center Widget.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GWM_LevelControlCenterWidget.generated.h"

class UTextBlock;
class USlider;
class UCheckBox;
class UButton;
class UWidgetSwitcher;
class UVerticalBox;
class UHorizontalBox;
class UBorder;
class UScrollBox;
class UGWM_MapPlayerProxyComponent;

/**
 * 全屏收敛式设置与 QA 控制台 UI 控件。
 * 纯 C++ 动态组装 WidgetTree，由 Tab 键呼出与收起。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API UGWM_LevelControlCenterWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UGWM_LevelControlCenterWidget(const FObjectInitializer& ObjectInitializer);

	/** 切换显示/隐藏状态并配置输入模式与鼠标光标 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|QA")
	void ToggleControlCenter();

	/** 将玩家传送到指定世界坐标 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|QA")
	void TeleportPlayerTo(const FVector& TargetLocation, float TargetYaw = 0.0f);

	/** 设置底部状态栏文本 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|QA")
	void SetStatusText(const FText& InText);

	/** 角色移动速度倍率调节回调（立即更新并提交，供测试与外部调用） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|QA")
	void HandleWalkSpeedMultiplierChanged(float NewValue);

	/** 按 WorldContext 查询当前世界本地 AGWM_LevelPlayerController 持有的控制中心实例（多 PIE 严格隔离） */
	UFUNCTION(BlueprintPure, Category = "MapSystem|QA", meta = (WorldContext = "WorldContextObject"))
	static UGWM_LevelControlCenterWidget* FindForLocalPlayer(const UObject* WorldContextObject);

#if WITH_DEV_AUTOMATION_TESTS
	friend class FGWM_LevelControlCenterSpeedSliderTest;
	friend class FGWM_LevelReviewerSelfCheckTest;
	friend class FGWM_LevelZone1_ElevationThresholdTest;
	friend class FGWM_LevelControlCenterPaletteSyncTest;
#endif

	// --- 实例级参数查询（多 PIE 客户端隔离，互不覆盖） ---
	float GetZoomSpeed() const { return InstanceZoomSpeed; }
	float GetPanSpeed() const { return InstancePanSpeed; }
	bool GetBoundsClamping() const { return bInstanceBoundsClamping; }
	bool GetCameraUpMode() const { return bInstanceCameraUpMode; }
	float GetClusterThreshold() const { return InstanceClusterThreshold; }
	bool GetSemanticZoom() const { return bInstanceSemanticZoom; }
	float GetElevationThreshold() const { return InstanceElevationThreshold; }
	float GetFogFadeSpeed() const { return InstanceFogFadeSpeed; }
	float GetLockedFogAmount() const { return InstanceLockedFogAmount; }
	int32 GetQuestPaletteIndex() const { return InstanceQuestPaletteIndex; }
	int32 GetQuestStageOverride() const { return InstanceQuestStageOverride; }
	float GetFastTravelCooldown() const { return InstanceFastTravelCooldown; }
	bool GetCollisionSweep() const { return bInstanceCollisionSweep; }
	bool GetWPHoverFreeze() const { return bInstanceWPHoverFreeze; }
	float GetWalkSpeedMultiplier() const { return InstanceWalkSpeedMultiplier; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual TSharedRef<SWidget> RebuildWidget() override;

	// --- 快速瞬移点击回调 ---
	UFUNCTION() void HandleTeleportHub();
	UFUNCTION() void HandleTeleportZone1();
	UFUNCTION() void HandleTeleportZone2();
	UFUNCTION() void HandleTeleportZone3();
	UFUNCTION() void HandleTeleportZone4();
	UFUNCTION() void HandleTeleportZone5();
	UFUNCTION() void HandleTeleportZone6();
	UFUNCTION() void HandleTeleportZone7();
	UFUNCTION() void HandleTeleportZone8();

	// --- 页面切换回调 ---
	UFUNCTION() void HandleSwitchTab(int32 TabIndex);
	UFUNCTION() void HandleTab0Clicked() { HandleSwitchTab(0); }
	UFUNCTION() void HandleTab1Clicked() { HandleSwitchTab(1); }
	UFUNCTION() void HandleTab2Clicked() { HandleSwitchTab(2); }
	UFUNCTION() void HandleTab3Clicked() { HandleSwitchTab(3); }
	UFUNCTION() void HandleTab4Clicked() { HandleSwitchTab(4); }
	UFUNCTION() void HandleCloseClicked() { ToggleControlCenter(); }

	// --- Tab 0: Map 参数回调 ---
	UFUNCTION() void HandleZoomSpeedChanged(float NewValue);
	UFUNCTION() void HandlePanSpeedChanged(float NewValue);
	UFUNCTION() void HandleBoundsClampingChanged(bool bIsChecked);
	UFUNCTION() void HandleCameraUpModeChanged(bool bIsChecked);
	UFUNCTION() void HandleOpenWorldMapClicked();

	// --- Tab 1: POI 参数回调 ---
	UFUNCTION() void HandleClusterThresholdChanged(float NewValue);
	UFUNCTION() void HandleSemanticZoomChanged(bool bIsChecked);
	UFUNCTION() void HandleElevationThresholdChanged(float NewValue);

	// --- Tab 2: Fog 参数回调 ---
	UFUNCTION() void HandleFogFadeSpeedChanged(float NewValue);
	UFUNCTION() void HandleLockedFogAmountChanged(float NewValue);
	UFUNCTION() void HandleUnlockSnowMountain();
	UFUNCTION() void HandleUnlockRuins();
	UFUNCTION() void HandleUnlockAllFog();
	UFUNCTION() void HandleResetAllFog();

	// --- Tab 3: Quest 参数回调 ---
	UFUNCTION() void HandleQuestPaletteIndexChanged(float NewValue);
	UFUNCTION() void HandleQuestStageOverrideChanged(float NewValue);
	UFUNCTION() void HandleTriggerDynamicLookup();

	// --- Tab 4: Fast Travel & QA 压力测试回调 ---
	UFUNCTION() void HandleFastTravelCooldownChanged(float NewValue);
	UFUNCTION() void HandleFastTravelCooldownPreview(float NewValue);
	UFUNCTION() void HandleFastTravelCooldownCommit();
	UFUNCTION() void HandleWalkSpeedMultiplierPreview(float NewValue);
	UFUNCTION() void HandleWalkSpeedMultiplierCommit();
	UFUNCTION() void HandleCollisionSweepChanged(bool bIsChecked);
	UFUNCTION() void HandleWPHoverFreezeChanged(bool bIsChecked);
	UFUNCTION() void HandleSpawn50ClusterDummies();
	UFUNCTION() void HandleTriggerConcaveTriangulation();
	UFUNCTION() void HandleTriggerDynamicNPCSpawn();
	UFUNCTION() void HandleSimulate60FPSTeammateBot();
	UFUNCTION() void HandleRunCustomMarkerAntiCheatCheck();

protected:
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TelemetryText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY(Transient)
	TObjectPtr<UWidgetSwitcher> TabSwitcher;

	UPROPERTY(Transient)
	TObjectPtr<UCheckBox> CameraUpCheckBox;

	// 动态显示数值的 TextBlock 缓存
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TextZoomSpeedVal;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TextPanSpeedVal;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TextClusterThresholdVal;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TextElevationThresholdVal;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TextFogFadeSpeedVal;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TextLockedFogAmountVal;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TextQuestPaletteVal;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TextQuestStageVal;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TextFastTravelCooldownVal;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> TextWalkSpeedMultiplierVal;

	// UI 构建辅助方法
	UButton* CreateStyledButton(class UWidgetTree* InTree, const FText& ButtonText, FLinearColor BgColor);
	USlider* CreateSliderRow(class UWidgetTree* InTree, UVerticalBox* ParentBox, const FText& Label, float MinVal, float MaxVal, float DefaultVal, TObjectPtr<UTextBlock>& OutValText, const FText& InitialValueText = FText());
	UCheckBox* CreateCheckBoxRow(class UWidgetTree* InTree, UVerticalBox* ParentBox, const FText& Label, bool bDefaultChecked);

	static FText FormatQuestPaletteText(int32 SlotIndex);
	static FText FormatQuestStageText(int32 StageOverride);

	APlayerController* ResolveLocalPlayerController() const;

protected:
	// --- 实例级参数存储（每个 PIE 客户端独立维护） ---
	float InstanceZoomSpeed = 10.0f;
	float InstancePanSpeed = 10.0f;
	bool bInstanceBoundsClamping = true;
	bool bInstanceCameraUpMode = false;
	float InstanceClusterThreshold = 30.0f;
	bool bInstanceSemanticZoom = true;
	float InstanceElevationThreshold = 250.0f;
	float InstanceFogFadeSpeed = 2.0f;
	float InstanceLockedFogAmount = 0.90f;
	int32 InstanceQuestPaletteIndex = 0;
	int32 InstanceQuestStageOverride = 0;
	float InstanceFastTravelCooldown = 1.0f;
	bool bInstanceCollisionSweep = true;
	bool bInstanceWPHoverFreeze = true;
	float InstanceWalkSpeedMultiplier = 1.0f;

private:
	static constexpr float TelemetryUpdateInterval = 0.2f;
	float TelemetryUpdateAccumulator = 0.2f;
	FString LastTelemetryString;
};
