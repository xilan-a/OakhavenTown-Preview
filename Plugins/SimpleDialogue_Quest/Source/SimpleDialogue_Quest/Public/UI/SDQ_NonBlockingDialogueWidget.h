// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "UI/SDQ_DialogueWidget.h"
#include "SDQ_NonBlockingDialogueWidget.generated.h"

class UBorder;
class USDQ_NonBlockingDialogueViewModel;

UCLASS(Blueprintable)
class SIMPLEDIALOGUE_QUEST_API USDQ_NonBlockingDialogueWidget : public USDQ_DialogueWidget
{
	GENERATED_BODY()

public:
	explicit USDQ_NonBlockingDialogueWidget(const FObjectInitializer& ObjectInitializer);

	virtual void PlayNode(const FSDQ_DialogueNode& Node) override;
	virtual void ApplyDialogueLayoutPolicy() override;

protected:
	virtual void NotifyDialogueResumed_Implementation(const FText& ResumeText) override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void EnsureNativeLayout() override;
	virtual void OnDisplayedDialogueTextChanged(const FText& DisplayedText) override;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> NativeTextBorder;

	void RebuildAdaptiveSubtitleHierarchy();

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|NonBlocking|Layout", meta = (ToolTip = "非阻塞字幕面板尺寸。宽减去内边距自动驱动 RichText 自动换行宽度。"))
	FVector2D TextPanelSize = FVector2D(900.f, 44.f);

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|NonBlocking|Layout", meta = (ToolTip = "非阻塞字幕面板相对屏幕底部中心的位置。Y 为负数表示向上偏移。"))
	FVector2D TextPanelPosition = FVector2D(0.f, -64.f);

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|NonBlocking|Layout", meta = (ToolTip = "左侧选项面板尺寸。"))
	FVector2D OptionsPanelSize = FVector2D(380.f, 260.f);

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|NonBlocking|Layout", meta = (ToolTip = "左侧选项面板位置。X 为偏左中布局自屏幕左边向右偏移量。"))
	FVector2D OptionsPanelPosition = FVector2D(72.f, 0.f);

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|NonBlocking|Style", meta = (ToolTip = "底部字幕面板内边距。"))
	FMargin TextPadding = FMargin(18.f, 8.f);

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|NonBlocking|Timing", meta = (ClampMin = "0.0", Units = "s", ToolTip = "非阻塞对话重新靠近恢复时，展示恢复台词后再继续当前节点的延迟时长。"))
	float ResumeTextDisplayDuration = 1.2f;

private:
	UPROPERTY(Transient)
	TObjectPtr<USDQ_NonBlockingDialogueViewModel> DialogueViewModel;

	bool bViewModelBound = false;
	bool bHasPendingResumeText = false;
	FText PendingResumeText;
	FSDQ_DialogueNode PendingResumedNode;
	FTimerHandle ResumeTextTimerHandle;

	float ComputeSubtitleWrapWidth() const;
	void EnsureViewModelBinding();
	void HandleResumeTextFinished();
};
