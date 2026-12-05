// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "HB_BuildPanelWidgetBase.generated.h"

class UButton;
class UHB_AssetCatalogEntryViewModel;
class UHB_AssetCatalogEntryWidgetBase;
class UHB_BuildModeSubsystem;
class UHB_BuildModeViewModel;
class UImage;
class UListView;
class UProgressBar;
class UTextBlock;

/**
 * Base User Widget for the HomelandBuilder build panel.
 *
 * Holds a UHB_BuildModeViewModel and exposes BindWidget controls so a Blueprint subclass can wire
 * MVVM bindings in the editor:
 *   - ActiveAssetText      (UTextBlock)    -> ViewModel.ActiveAssetDisplayName (+ active/hovered [V] variant hint)
 *   - FailureMessageText   (UTextBlock)    -> ViewModel.FailureMessage / build success / variant hint
 *   - BudgetText           (UTextBlock)    -> built from ViewModel.BudgetRemaining / BudgetTotal / PlacedObjectCount
 *   - BudgetBar            (UProgressBar)  -> ViewModel.BudgetPercent
 *   - AssetListView        (UListView)     -> populated with ViewModel.AssetCatalogEntries
 *   - DemolishButton       (UButton)       -> ViewModel.RequestToggleDemolish
 *   - CloseSessionButton   (UButton)       -> ViewModel.RequestExitBuildSession
 *   - UndoButton           (UButton)       -> ViewModel.RequestUndo
 *   - RedoButton           (UButton)       -> ViewModel.RequestRedo
 *   - RotateCWButton       (UButton)       -> ViewModel.RequestRotateClockwise
 *
 * 操作按钮下方的键位提示（仅显示当前键，例如 "Z"）：
 *   - DemolishKeyHint      (UTextBlock)    -> DemolishAction 第一映射键
 *   - UndoKeyHint          (UTextBlock)    -> UndoAction 第一映射键（默认 Z）
 *   - RedoKeyHint          (UTextBlock)    -> RedoAction 第一映射键（默认 Y）
 *   - RotateCWKeyHint      (UTextBlock)    -> RotatePreviewAction 第一映射键
 *   - CloseSessionKeyHint  (UTextBlock)    -> ExitBuildSessionAction 第一映射键
 *
 * 顶部右侧的「相机/会话操作」纯键位提示（无对应按钮，仅文字，格式 "<标签>: <键>"）：
 *   - MoveCameraKeyHint              (UTextBlock) -> MoveCameraAction
 *   - RotateCameraCWKeyHint          (UTextBlock) -> RotateCameraCWAction
 *   - RotateCameraCCWKeyHint         (UTextBlock) -> RotateCameraCCWAction
 *   - BeginDragRotateCameraKeyHint   (UTextBlock) -> BeginDragRotateCameraAction
 *   - ZoomCameraKeyHint              (UTextBlock) -> ZoomCameraAction
 *   - ConfirmBuildKeyHint            (UTextBlock) -> ConfirmBuildAction
 *   - CancelBuildKeyHint             (UTextBlock) -> CancelBuildAction
 *   - ExitBuildSessionKeyHint        (UTextBlock) -> ExitBuildSessionAction
 *
 * This base class wires the button OnClicked dispatchers in NativeOnInitialized; concrete BPs only
 * need to design layout and place the named widgets.
 */
UCLASS(Abstract)
class HOMELANDBUILDER_API UHB_BuildPanelWidgetBase : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Returns the bound ViewModel (creates one on first access if necessary). */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	UHB_BuildModeViewModel* GetOrCreateViewModel();

	UFUNCTION(BlueprintPure, Category = "HomelandBuilder|UI")
	UHB_BuildModeViewModel* GetViewModel() const { return ViewModel; }

	/** Replaces the ViewModel reference (e.g. when an external system constructs one). */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void SetViewModel(UHB_BuildModeViewModel* InViewModel);

	/**
	 * Helper that resolves the local player's UHB_BuildModeSubsystem and calls Initialize on the ViewModel.
	 * Concrete BPs typically call this in EventConstruct or after binding the catalog data.
	 */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	bool BindToLocalPlayerSubsystem();

	/** Convenience: pushes a list of asset definitions into the ViewModel's catalog. */
	UFUNCTION(BlueprintCallable, Category = "HomelandBuilder|UI")
	void PushAssetCatalog(const TArray<UBuildingAssetDefinition*>& Assets);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	/** Blueprint hook fired once the ViewModel pointer becomes valid (or is replaced). */
	UFUNCTION(BlueprintImplementableEvent, Category = "HomelandBuilder|UI", meta = (DisplayName = "On View Model Set"))
	void K2_OnViewModelSet();

	/** Blueprint hook fired when an entry widget reports a click. Subclasses may override visuals. */
	UFUNCTION(BlueprintImplementableEvent, Category = "HomelandBuilder|UI", meta = (DisplayName = "On Catalog Entry Selected"))
	void K2_OnCatalogEntrySelected(UHB_AssetCatalogEntryViewModel* Entry);

	void HandleEntryGenerated(UUserWidget& Widget);

	void HandleEntryReleased(UUserWidget& Widget);

	UFUNCTION()
	void HandleDemolishClicked();

	UFUNCTION()
	void HandleCloseSessionClicked();

	UFUNCTION()
	void HandleUndoClicked();

	UFUNCTION()
	void HandleRedoClicked();

	UFUNCTION()
	void HandleRotateCWClicked();

	UFUNCTION()
	void HandleEntrySelected(UHB_AssetCatalogEntryViewModel* Entry);

	UFUNCTION()
	void HandleInfoMessageRequested(FGameplayTag MessageTag);

	void HandleSessionModeChanged(const FText& NewModeText);

	float SuccessFeedbackTimer = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> SessionModeText;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> ActiveAssetText;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> FailureMessageText;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> BudgetText;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UProgressBar> BudgetBar;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UListView> AssetListView;

	/** Demolish 按钮：点击切换"拆除模式"。在拆除模式下点光标命中已放置物体即可拆除。 */
	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UButton> DemolishButton;

	/** 关闭整个建造会话（俯视相机退出 + 角色解冻 + UI 收起）。是退出建造的按钮入口。 */
	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UButton> CloseSessionButton;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UButton> UndoButton;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UButton> RedoButton;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UButton> RotateCWButton;

	// ======== 操作按钮下方的键位提示文本（仅显示一个键名，例如 "Z"）。
	// C++ 在 BindToLocalPlayerSubsystem 后从 EnhancedInput 解析对应 IA 的第一映射键填进去。
	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> DemolishKeyHint;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> UndoKeyHint;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> RedoKeyHint;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> RotateCWKeyHint;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> CloseSessionKeyHint;

	// ======== 顶部右侧的相机/会话操作纯键位提示（无对应按钮）。
	// 文本格式："<标签>: <键>" 例如 "移动相机: WASD"。BP 不需要预先设置 Text，C++ 会覆盖。
	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> MoveCameraKeyHint;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> RotateCameraCWKeyHint;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> RotateCameraCCWKeyHint;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> BeginDragRotateCameraKeyHint;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> ZoomCameraKeyHint;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> ConfirmBuildKeyHint;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> CancelBuildKeyHint;

	UPROPERTY(BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> ExitBuildSessionKeyHint;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "HomelandBuilder|UI", meta = (ExposeOnSpawn = "false"))
	TObjectPtr<UHB_BuildModeViewModel> ViewModel;

private:
	void BindButtonHandlers();
	void UnbindButtonHandlers();
	void BindListViewHandlers();
	void UnbindListViewHandlers();
	void BindViewModelDelegates();
	void UnbindViewModelDelegates();
	void ResetCachedPanelTrackers();
	void SyncPanelControlsFromViewModel(float InDeltaTime);

	/** 把 ViewModel.AssetCatalogEntries 同步到 AssetListView（响应 OnAssetCatalogRebuilt）。 */
	void SyncListViewFromViewModel();
	void HandleAssetCatalogRebuilt();

	/**
	 * 从 UHB_BuildModeSubsystem 拿到各 InputAction，
	 * 用 EnhancedInputSubsystem 解析当前 IMC 中的映射键 DisplayName，
	 * 写入对应的 KeyHint TextBlock。所有 KeyHint 字段都是 BindWidget，BP 必须存在它们。
	 * 该刷新只在 IMC 已经压入后才有意义；本类仅在 BindToLocalPlayerSubsystem 之后调用一次。
	 */
	void RefreshKeyHints();

	/** 仅写入按键 DisplayName，用于操作按钮下方的精简提示。 */
	static void ApplyKeyHintText(class UTextBlock* Hint, class APlayerController* PC, const class UInputAction* Action);

	/** 写入「<标签>: <键>」格式，用于顶部右侧的相机操作提示。 */
	static void ApplyKeyHintTextWithLabel(class UTextBlock* Hint, class APlayerController* PC, const class UInputAction* Action, const FText& Label);

	bool bButtonsBound = false;
	bool bListViewBound = false;
	bool bCachedButtonStatesInitialized = false;
	FDelegateHandle CatalogRebuiltHandle;
	FDelegateHandle SessionModeChangedHandle;

	int32 CachedBudgetRemaining = INDEX_NONE;
	int32 CachedBudgetTotal = INDEX_NONE;
	int32 CachedPlacedCount = INDEX_NONE;
	float CachedBudgetPercent = -1.0f;
	bool bCachedCanUndo = false;
	bool bCachedCanRedo = false;
	FText CachedActiveAssetName;
	FText CachedSessionModeText;
};
