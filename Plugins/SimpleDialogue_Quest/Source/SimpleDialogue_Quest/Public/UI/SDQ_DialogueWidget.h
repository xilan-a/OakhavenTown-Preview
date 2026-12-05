// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Data/SDQ_DialogueAsset.h"
#include "SDQ_DialogueWidget.generated.h"

class UTextBlock;
class UVerticalBox;
class UHorizontalBox;
class UScrollBox;
class UBorder;
class UButton;
class UEditableTextBox;
class UDataTable;
class URichTextBlock;
class URichTextBlockDecorator;
class USDQ_DialogueOptionWidget;
class USDQ_DialogueComponent;

DECLARE_MULTICAST_DELEGATE_OneParam(FSDQ_OnExternalOptionSelectedNative, int32 /*OptionIndex*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FSDQ_OnExternalFreeTextSubmittedNative, const FString& /*SubmittedText*/);

UENUM(BlueprintType)
enum class ESDQ_DialogueUIState : uint8
{
	Typing,
	Delaying,
	WaitingForInput,
	ShowingOptions
};

UCLASS()
class SIMPLEDIALOGUE_QUEST_API USDQ_DialogueWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Dialogue|UI")
	virtual void InitializeDialogue(USDQ_DialogueComponent* InOwningComponent);

	UFUNCTION(BlueprintCallable, Category = "Dialogue|UI")
	virtual void PlayNode(const FSDQ_DialogueNode& Node);

	UFUNCTION(BlueprintCallable, Category = "Dialogue|UI")
	virtual void ApplyDialogueLayoutPolicy();

	UFUNCTION(BlueprintPure, Category = "Dialogue|UI")
	ESDQ_DialogueUIState GetCurrentState() const { return CurrentState; }

	UFUNCTION(BlueprintPure, Category = "Dialogue|UI")
	bool IsShowingOptions() const { return CurrentState == ESDQ_DialogueUIState::ShowingOptions; }

	UVerticalBox* GetOptionsContainer() const { return OptionsContainer.Get(); }
	UFUNCTION(BlueprintPure, Category = "Dialogue|UI")
	UScrollBox* GetOptionsScrollBox() const;

	// Interface for playing audio when a node starts. Blueprint can override this.
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Dialogue|UI")
	void PlayDialogueAudio(const FSDQ_DialogueNode& Node);

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Dialogue|UI")
	void NotifyDialoguePaused();

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Dialogue|UI")
	void NotifyDialogueResumed(const FText& ResumeText);

	// --- Generic External Session Mode (e.g., AI/Agent or Custom Dialogue Providers via SDQ UI) ---

	/** Enters external dialogue presentation mode, reusing SDQ's RichText box, Option widgets, and styling. */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|UI|External")
	void BeginExternalDialogueSession(const FText& SpeakerName, const FText& SpeakerSubtitle, bool bEnableFreeTextInput = true);

	/** Exits external dialogue presentation mode and hides injected session controls. */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|UI|External")
	void EndExternalDialogueSession();

	UFUNCTION(BlueprintPure, Category = "Dialogue|UI|External")
	bool IsExternalDialogueSessionActive() const { return bExternalSessionActive; }

	UFUNCTION(BlueprintCallable, Category = "Dialogue|UI|External")
	void SetExternalHeaderInfo(const FText& SpeakerName, const FText& SpeakerSubtitle, FLinearColor AccentColor = FLinearColor(0.94f, 0.80f, 0.46f, 1.0f));

	UFUNCTION(BlueprintCallable, Category = "Dialogue|UI|External")
	void SetExternalStatusLine(const FText& StatusMessage, FLinearColor StatusColor = FLinearColor(0.70f, 0.76f, 0.82f, 0.95f));

	UFUNCTION(BlueprintCallable, Category = "Dialogue|UI|External")
	void SetExternalFooterFeedback(const FText& FeedbackMessage, FLinearColor FeedbackColor = FLinearColor(0.70f, 0.76f, 0.82f, 0.95f));

	UFUNCTION(BlueprintCallable, Category = "Dialogue|UI|External")
	void PresentExternalDialogueText(const FText& RichBodyText, bool bUseTypewriter = false);

	UFUNCTION(BlueprintCallable, Category = "Dialogue|UI|External")
	void SetExternalOptions(const TArray<FText>& OptionLabels);

	UFUNCTION(BlueprintCallable, Category = "Dialogue|UI|External")
	void SetExternalFreeTextHint(const FText& HintText);

	UFUNCTION(BlueprintCallable, Category = "Dialogue|UI|External")
	void FocusExternalFreeTextInput();

	/** Scrolls the active external/non-blocking dialogue scroll box by mouse wheel delta (+up / -down). */
	UFUNCTION(BlueprintCallable, Category = "Dialogue|UI|External")
	bool ScrollExternalDialogueByWheelDelta(float WheelDelta);

	/** Returns the current external dialogue scroll offset (live ScrollBox offset when arranged, else cached desired offset). */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Dialogue|UI|External")
	float GetExternalDialogueScrollOffset() const;

	/** Returns the external dialogue scroll box (if constructed). */
	UScrollBox* GetExternalDialogueScrollBox() const { return ExternalDialogueScrollBox.Get(); }

	FSDQ_OnExternalOptionSelectedNative OnExternalOptionSelected;
	FSDQ_OnExternalFreeTextSubmittedNative OnExternalFreeTextSubmitted;
	FSimpleMulticastDelegate OnExternalCloseRequested;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	UPROPERTY(BlueprintReadOnly, Category = "Dialogue|UI", meta = (BindWidget))
	TObjectPtr<URichTextBlock> DialogueText;

	UPROPERTY(BlueprintReadOnly, Category = "Dialogue|UI", meta = (BindWidget))
	TObjectPtr<UVerticalBox> OptionsContainer;

	// Widget to show when there are no options (e.g. a blinking down arrow)
	UPROPERTY(BlueprintReadOnly, Category = "Dialogue|UI", meta = (BindWidget))
	TObjectPtr<UWidget> DownArrowIndicator;

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|UI", meta = (ToolTip = "选项条目控件。阻塞和非阻塞对话都会用它生成可选择项。"))
	TSubclassOf<USDQ_DialogueOptionWidget> OptionWidgetClass;

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|UI|RichText", meta = (ToolTip = "RichText 样式表。留空时默认复用 /SimpleDialogue_Quest/UI/Dialogue/DT_DialogueTextStyles。"))
	TObjectPtr<UDataTable> RichTextStyleSet;

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|UI|RichText", meta = (ToolTip = "RichText 装饰器列表，例如图片、图标或自定义标签解析器。"))
	TArray<TSubclassOf<URichTextBlockDecorator>> RichTextDecoratorClasses;

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|UI", meta = (ClampMin = "0.001", ToolTip = "打字机速度，单位是秒/字符。非阻塞模式建议保持较快，避免选项出现太慢。"))
	float TypewriterSpeed = 0.05f; // Seconds per character

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|UI", meta = (ToolTip = "文字播完后延迟多久显示选项。非阻塞模式建议很短，例如 0.05 秒。"))
	float OptionsDelay = 0.2f;

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|UI|Layout", meta = (ToolTip = "Fallback native dialogue panel outer padding inside the full-screen overlay."))
	FMargin NativeDialoguePanelPadding = FMargin(0.f);

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|UI|Layout", meta = (ToolTip = "Fallback native dialogue panel content padding."))
	FMargin NativeDialogueContentPadding = FMargin(32.f, 24.f, 32.f, 20.f);

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|UI|Layout", meta = (ClampMin = "0.0", ToolTip = "Minimum desired width applied to dialogue rich text to avoid narrow BP slots squeezing text."))
	float DialogueTextMinDesiredWidth = 640.f;

	UPROPERTY(EditDefaultsOnly, Category = "Dialogue|UI|Layout", meta = (ClampMin = "1.0", ToolTip = "Fixed fallback dialogue panel height in Slate units."))
	float DialoguePanelHeight = 280.f;

	UFUNCTION()
	void HandleOptionSelected(int32 OptionIndex);

	UPROPERTY(Transient)
	TObjectPtr<USDQ_DialogueComponent> OwningComponent;

	virtual void EnsureNativeLayout();
	virtual void OnDisplayedDialogueTextChanged(const FText& DisplayedText);
	void SetDisplayedDialogueText(const FText& DisplayedText);
	FText FormatDialogueText(const FText& RawText, const FSDQ_DialogueNode& NodeContext) const;
	void ApplyRichTextStyleTo(URichTextBlock* RichTextBlock) const;
	void ClearDialogueTimers();

private:
	struct FSDQ_TypewriterStep
	{
		int32 EndCharIndex = 0;
		int32 OpenTagCount = 0;
	};

	FSDQ_DialogueNode CurrentNode;
	ESDQ_DialogueUIState CurrentState = ESDQ_DialogueUIState::WaitingForInput;

	FString FullTextString;
	int32 CurrentVisibleIndex = -1;
	FTimerHandle TypewriterTimerHandle;
	FTimerHandle OptionsDelayTimerHandle;
	FTimerHandle AutoContinueTimerHandle;

	/** Pre-computed RichText-aware cut points with active open-tag stack depth. */
	TArray<FSDQ_TypewriterStep> TypewriterSteps;

	void BuildVisibleCharBreaks();
	FText BuildTypewriterSliceText(int32 StepIndex) const;
	void AdvanceTypewriter();
	void ShowAllText();
	void OnTypewriterFinished();
	void ShowOptions();
	void AutoContinueDialogue();

	void EnsureExternalSessionControls();
	void SubmitExternalInputBoxText();

	UFUNCTION()
	void HandleExternalInputCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	UFUNCTION()
	void HandleExternalSendClicked();

	UFUNCTION()
	void HandleExternalCloseClicked();

	bool bExternalSessionActive = false;
	bool bExternalFreeTextEnabled = false;
	float SavedPanelHeightBeforeExternal = 0.0f;
	float CachedExternalScrollOffset = 0.0f;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> ExternalHeaderBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ExternalSpeakerNameText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ExternalSpeakerSubtitleText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ExternalStatusLineText;

	UPROPERTY(Transient)
	TObjectPtr<UButton> ExternalCloseButton;

	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> ExternalDialogueScrollBox;

	UPROPERTY(Transient)
	TObjectPtr<UHorizontalBox> ExternalInputRow;

	UPROPERTY(Transient)
	TObjectPtr<UEditableTextBox> ExternalInputBox;

	UPROPERTY(Transient)
	TObjectPtr<UButton> ExternalSendButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ExternalFooterFeedbackText;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FSDQ_DialogueWidgetScrollBoxTest;
#endif
};
