// Copyright @Xilan

#pragma once

#include "Blueprint/UserWidget.h"
#include "Ports/HBT_TemplatePanelInterface.h"
#include "UObject/SoftObjectPtr.h"
#include "HBT_TemplatePanelWidgetBase.generated.h"

class APlayerController;
class AHBT_TemplateParcelActor;
class UButton;
class UHBT_TemplateCatalogViewModel;
class UHBT_TemplateEntryViewModel;
class UListView;
class UTextBlock;
class UUserWidget;
class UInputMappingContext;
class UInputAction;
class UEnhancedInputComponent;

/**
 * 主面板基类。Blueprint 子类必须提供：
 *   - TemplateListView (UListView，EntryWidgetClass 设置为 HBT_TemplateEntryWidgetBase 的 BP)
 *   - ParcelTitleText (UTextBlock)
 *   - StatusText (UTextBlock)               // 显示 LastResultMessage
 *   - DaysText (UTextBlock)                 // 显示 DaysRemaining/DaysTotal
 *   - MoneyText (UTextBlock)                // 显示玩家持有金钱
 *   - CancelOrderButton (UButton)
 *   - CloseButton (UButton)
 *
 * 用法：在交互组件 OnTemplatePanelOpenRequestedNative 触发时，
 *   - HUD/PC 创建本 Widget 实例 -> InitializePanel(PC, Parcel) -> AddToViewport。
 */
UCLASS(Abstract)
class HOMELANDBUILDER_API UHBT_TemplatePanelWidgetBase : public UUserWidget, public IHBT_TemplatePanelInterface
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void InitializePanel(APlayerController* InPlayerController, AHBT_TemplateParcelActor* InParcel);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Template|UI")
	void DeinitializePanel();

	//~ Begin IHBT_TemplatePanelInterface
	virtual void InitializeTemplatePanel_Implementation(APlayerController* InPlayerController, AHBT_TemplateParcelActor* InParcel) override
	{
		InitializePanel(InPlayerController, InParcel);
	}
	virtual void DeinitializeTemplatePanel_Implementation() override
	{
		DeinitializePanel();
	}
	//~ End IHBT_TemplatePanelInterface

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template|UI")
	UHBT_TemplateCatalogViewModel* GetCatalogViewModel() const { return CatalogViewModel; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	UFUNCTION(BlueprintImplementableEvent, Category="HomelandBuilder|Template|UI",
		meta=(DisplayName="On Catalog View Model Initialized"))
	void K2_OnCatalogViewModelInitialized();

	UFUNCTION()
	void HandleEntrySelected(UHBT_TemplateEntryViewModel* Entry);

	UFUNCTION()
	void HandleCancelOrderClicked();

	UFUNCTION()
	void HandleRepairOrderClicked();

	UFUNCTION()
	void HandleCloseClicked();

	void HandleCatalogRebuilt();

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Template|UI", meta=(BindWidget, AllowPrivateAccess="true"))
	TObjectPtr<UListView> TemplateListView;

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Template|UI", meta=(BindWidget, AllowPrivateAccess="true"))
	TObjectPtr<UTextBlock> ParcelTitleText;

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Template|UI", meta=(BindWidget, AllowPrivateAccess="true"))
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Template|UI", meta=(BindWidget, AllowPrivateAccess="true"))
	TObjectPtr<UTextBlock> DaysText;

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Template|UI", meta=(BindWidget, AllowPrivateAccess="true"))
	TObjectPtr<UTextBlock> MoneyText;

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Template|UI", meta=(BindWidget, AllowPrivateAccess="true"))
	TObjectPtr<UButton> CancelOrderButton;

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Template|UI", meta=(BindWidget, AllowPrivateAccess="true"))
	TObjectPtr<UButton> RepairOrderButton;

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Template|UI", meta=(BindWidget, AllowPrivateAccess="true"))
	TObjectPtr<UButton> CloseButton;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Template|Input",
		meta=(ToolTip="打开面板时要移除的 Gameplay IMC（例如普通的移动、跳跃等）。"))
	TSoftObjectPtr<UInputMappingContext> GameplayMappingContext;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Template|Input",
		meta=(ToolTip="打开面板时要压入的面板专属 IMC。"))
	TSoftObjectPtr<UInputMappingContext> PanelMappingContext;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Template|Input",
		meta=(ToolTip="退出面板的输入动作（可以复用 IA_BuildMode）。"))
	TSoftObjectPtr<UInputAction> ClosePanelAction;

	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|Template|UI")
	TObjectPtr<UHBT_TemplateCatalogViewModel> CatalogViewModel;

private:
	void SetupInputContexts(APlayerController* PC);
	void RestoreInputContexts();
	void SetInteractionPromptSuppressedForPanel(bool bSuppressed);

	TWeakObjectPtr<APlayerController> CachedPC;
	TWeakObjectPtr<UEnhancedInputComponent> BoundEnhancedInputComponent;
	uint32 CloseActionBindingHandle = 0;
	bool bInputContextsApplied = false;
	bool bInteractionPromptSuppressed = false;
	bool bSavedShowMouseCursor = false;
	bool bRemovedGameplayIMC = false;
	bool bAddedPanelIMC = false;
	void RefreshListView();
	void RefreshPanelWidgets();
	void BindListViewHandlers();
	void UnbindListViewHandlers();

	void HandleEntryGenerated(UUserWidget& Widget);
	void HandleEntryReleased(UUserWidget& Widget);

	FDelegateHandle CatalogRebuiltHandle;
	FDelegateHandle PanelStateChangedHandle;
	bool bListViewBound = false;
};
