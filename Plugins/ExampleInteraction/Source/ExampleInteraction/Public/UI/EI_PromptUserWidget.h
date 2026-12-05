// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/EI_InteractableData.h"
#include "Ports/EI_InteractionIndicatorInterface.h"
#include "EI_PromptUserWidget.generated.h"

class UCommonActionWidget;
class UProgressBar;
class UTextBlock;
class UWidget;
class UEI_InteractableComponent;

/**
 * 3A 工业级交互提示 UI C++ 基类，消除字符串硬编码 FindWidget 查找开销。
 * 遵循项目铁律：Widget 变量必须使用 BindWidget，永远不要使用 BindWidgetOptional。
 */
UCLASS(BlueprintType, Blueprintable)
class EXAMPLEINTERACTION_API UEI_PromptUserWidget : public UUserWidget, public IEI_InteractionIndicatorInterface
{
	GENERATED_BODY()

public:
	UEI_PromptUserWidget(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(BlueprintReadOnly, Category = "Interaction|UI", meta = (BindWidget))
	TObjectPtr<UWidget> Background;

	UPROPERTY(BlueprintReadOnly, Category = "Interaction|UI", meta = (BindWidget))
	TObjectPtr<UWidget> KeyPanel;

	UPROPERTY(BlueprintReadOnly, Category = "Interaction|UI", meta = (BindWidget))
	TObjectPtr<UWidget> Hint;

	UPROPERTY(BlueprintReadOnly, Category = "Interaction|UI", meta = (BindWidget))
	TObjectPtr<UCommonActionWidget> Shortcut;

	UPROPERTY(BlueprintReadOnly, Category = "Interaction|UI", meta = (BindWidget))
	TObjectPtr<UProgressBar> ProgressBar;

	UPROPERTY(BlueprintReadOnly, Category = "Interaction|UI", meta = (BindWidget))
	TObjectPtr<UWidget> TextBorder;

	UPROPERTY(BlueprintReadOnly, Category = "Interaction|UI", meta = (BindWidget))
	TObjectPtr<UTextBlock> DisplayText;

	UPROPERTY(BlueprintReadOnly, Category = "Interaction|UI", meta = (BindWidget))
	TObjectPtr<UTextBlock> Tooltip;

	/** 当 Shortcut 无平台图标且 EnhancedInput 未解析到按键显示名时使用的可配置兜底按键文案 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Interaction|UI",
		meta = (ToolTip = "Configurable fallback hint text shown when Shortcut has no valid platform icon and no mapped key display name can be resolved."))
	FText DefaultFallbackHintText;

	//~ Begin IEI_InteractionIndicatorInterface
	virtual void InitializeReferences_Implementation(UEI_InteractableComponent* InteractableComponent) override;
	virtual void UpdateLockState_Implementation(bool bIsLocked, const FText& DenyReason) override;
	virtual void UpdateTimedWindowParameters_Implementation(float WindowStart, float WindowEnd, float SweetSpotStart, float SweetSpotEnd) override;
	virtual void UpdateInteractionOptions_Implementation(const TArray<FEI_InteractionOption>& Options) override;
	//~ End IEI_InteractionIndicatorInterface

	UFUNCTION(BlueprintCallable, Category = "Interaction|UI")
	virtual void SetInteractionProgress(float InPercent);

	UFUNCTION(BlueprintCallable, Category = "Interaction|UI")
	virtual void SetInteractionMode(EEI_InteractionType InteractionType);

	UFUNCTION(BlueprintCallable, Category = "Interaction|UI")
	virtual void RefreshKeyDisplay(UEI_InteractableComponent* InteractableComponent);

	UFUNCTION(BlueprintCallable, Category = "Interaction|UI")
	virtual void RefreshTextDisplay(UEI_InteractableComponent* InteractableComponent);

protected:
	virtual void NativeDestruct() override;

	UPROPERTY(Transient)
	TWeakObjectPtr<UEI_InteractableComponent> BoundInteractableComponent;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Interaction|UI")
	bool bIsCurrentlyLocked = false;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Interaction|UI")
	FText CachedDenyReason;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Interaction|UI")
	float CachedTimedWindowStart = 0.f;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Interaction|UI")
	float CachedTimedWindowEnd = 0.f;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Interaction|UI")
	float CachedTimedSweetSpotStart = 0.f;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Interaction|UI")
	float CachedTimedSweetSpotEnd = 0.f;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "Interaction|UI")
	TArray<FEI_InteractionOption> CachedInteractionOptions;

	UFUNCTION()
	virtual void HandlePercentageUpdated(float Percentage, UEI_InteractableComponent* Interactable);

	UFUNCTION()
	virtual void HandleWidgetInfoUpdated(UEI_InteractableComponent* Interactable);
};

using UEI_InteractionPromptWidget = UEI_PromptUserWidget;
