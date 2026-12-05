// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameplayTagContainer.h"
#include "Types/MNA_ChatTypes.h"
#include "MNA_ChatWidget.generated.h"

class UScrollBox;
class UEditableTextBox;
class UButton;
class UBorder;
class UTextBlock;
class UMNA_ChatMessageEntryWidget;
class UMNA_ChatStateComponent;

/**
 * Main Public & Multi-Channel Chat Widget.
 * Uses strict BindWidget for MessageScrollBox, ChatInputBox, SendButton, and BackgroundBorder.
 */
UCLASS(Abstract)
class MULTINETARCH_API UMNA_ChatWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Activate chat input box and lock keyboard focus */
	UFUNCTION(BlueprintCallable, Category = "MNA|Chat|UI")
	void OpenChatInput();

	/** Deactivate chat input box and restore game focus */
	UFUNCTION(BlueprintCallable, Category = "MNA|Chat|UI")
	void CloseChatInput();

	UFUNCTION(BlueprintPure, Category = "MNA|Chat|UI")
	bool IsChatInputOpen() const { return bIsInputOpen; }

	/** Current render opacity [0..1] of the chat message scroll list */
	UFUNCTION(BlueprintPure, Category = "MNA|Chat|UI")
	float GetMessagesRenderOpacity() const;

	/** Deterministically advance unfocused inactivity timer (used by headless automation tests) */
	void SimulateInactiveTimeForTest(float ElapsedSeconds);

	/** Force layout prepass and schedule 3-frame deferred ScrollToEnd so wrapped/multi-line messages never clip */
	UFUNCTION(BlueprintCallable, Category = "MNA|Chat|UI")
	void RequestScrollToBottomDeferred();

	/** Remaining deferred scroll-to-bottom frames scheduled for NativeTick */
	UFUNCTION(BlueprintPure, Category = "MNA|Chat|UI")
	int32 GetPendingScrollToEndFrames() const { return PendingScrollToEndFrames; }

	/** Apply deep obsidian dark rounded-box background and pure crisp white text style to any UEditableTextBox */
	UFUNCTION(BlueprintCallable, Category = "MNA|Chat|UI")
	static void ApplyHighContrastEditableTextBoxStyle(UEditableTextBox* InputBox);

	/** Set the active outgoing chat channel tag */
	UFUNCTION(BlueprintCallable, Category = "MNA|Chat|UI")
	void SetActiveChannelTag(UPARAM(meta = (Categories = "MNA.Chat.Channel")) FGameplayTag InChannelTag);

	UFUNCTION(BlueprintPure, Category = "MNA|Chat|UI")
	FGameplayTag GetActiveChannelTag() const { return ActiveChannelTag; }

	/** Clear all displayed message widgets locally */
	UFUNCTION(BlueprintCallable, Category = "MNA|Chat|UI")
	void ClearDisplayedMessages();

	/** Returns the number of chat message rows currently displayed in the scroll box */
	UFUNCTION(BlueprintPure, Category = "MNA|Chat|UI")
	int32 GetDisplayedMessageCount() const;

	/** Returns the chat message row widget at Index, or nullptr if out of bounds */
	UFUNCTION(BlueprintPure, Category = "MNA|Chat|UI")
	UMNA_ChatMessageEntryWidget* GetDisplayedMessageEntryAt(int32 Index) const;

	/** Explicitly bind to UMNA_ChatStateComponent if present and populate existing history */
	UFUNCTION(BlueprintCallable, Category = "MNA|Chat|UI")
	void ForceSyncWithChatState();

	/** Submit a raw chat/command string through the owning player's chat controller */
	UFUNCTION(BlueprintCallable, Category = "MNA|Chat|UI")
	void SubmitInputText(const FString& InRawText);

protected:
	virtual void InitializeNativeClassData() override;
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual void OnChatInputOpenChanged(bool bInIsOpen) {}

	void RebuildMessageList();

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Chat|UI", meta = (BindWidget))
	TObjectPtr<UScrollBox> MessageScrollBox;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Chat|UI", meta = (BindWidget))
	TObjectPtr<UEditableTextBox> ChatInputBox;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Chat|UI", meta = (BindWidget))
	TObjectPtr<UButton> SendButton;

	UPROPERTY(BlueprintReadOnly, Category = "MNA|Chat|UI", meta = (BindWidget))
	TObjectPtr<UBorder> BackgroundBorder;

	/** Widget class used to instantiate each chat message row */
	UPROPERTY(EditDefaultsOnly, Category = "MNA|Chat|Config")
	TSubclassOf<UMNA_ChatMessageEntryWidget> EntryWidgetClass;

	/** Active outgoing channel tag */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MNA|Chat|Config", meta = (Categories = "MNA.Chat.Channel"))
	FGameplayTag ActiveChannelTag;

	/** Maximum message widgets kept in MessageScrollBox */
	UPROPERTY(EditDefaultsOnly, Category = "MNA|Chat|Config", meta = (ClampMin = "10", ClampMax = "200"))
	int32 MaxDisplayMessages = 50;

	/** Fade-out speed multiplier applied to FadeOutDuration when inactive */
	UPROPERTY(EditDefaultsOnly, Category = "MNA|Chat|Config", meta = (ClampMin = "0.1"))
	float FadeOutSpeed = 1.0f;

	/** Duration in seconds to smoothly fade out both border and message list once InactiveFadeDelay elapses */
	UPROPERTY(EditDefaultsOnly, Category = "MNA|Chat|Config", meta = (ClampMin = "0.05"))
	float FadeOutDuration = 1.0f;

	/** Seconds after receiving a new message before fading out when input is closed */
	UPROPERTY(EditDefaultsOnly, Category = "MNA|Chat|Config")
	float InactiveFadeDelay = 7.0f;

	/** Deep obsidian background border base color */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MNA|Chat|Config")
	FLinearColor ActiveBorderColor = FLinearColor(0.02f, 0.03f, 0.07f, 0.88f);

	/** Background border opacity while input is active */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MNA|Chat|Config", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ActiveBorderOpacity = 0.88f;

private:
	UFUNCTION()
	void HandleChatTextCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	UFUNCTION()
	void HandleSendButtonClicked();

	UFUNCTION()
	void HandleNewChatMessageReceived(const FMNA_ChatMessageItem& Message);

	UFUNCTION()
	void HandleChatHistoryCleared();

	void TryBindToChatStateComponent();
	void UnbindFromChatStateComponent();
	void AppendMessageWidget(const FMNA_ChatMessageItem& Message, bool bRequestScroll = true);
	void SubmitCurrentInput();
	void UpdateBackgroundVisuals(float Alpha);
	void AdvanceInactivityFade(float DeltaSeconds);

	bool bIsInputOpen = false;
	bool bIsFadedOut = false;
	int32 PendingScrollToEndFrames = 0;
	float InactiveElapsedSeconds = 0.0f;
	float CurrentBorderOpacity = 0.0f;
	float BorderFadeStartOpacity = 0.0f;
	float CurrentMessagesOpacity = 1.0f;
	TWeakObjectPtr<UMNA_ChatStateComponent> BoundChatState;
};

/**
 * Concrete out-of-the-box C++ multi-channel chat widget constructed via UWidgetTree (zero Blueprint dependency).
 */
UCLASS()
class MULTINETARCH_API UMNA_DefaultChatWidget : public UMNA_ChatWidget
{
	GENERATED_BODY()

protected:
	virtual void InitializeNativeClassData() override;
	virtual void NativeOnInitialized() override;
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void OnChatInputOpenChanged(bool bInIsOpen) override;

private:
	void EnsureDefaultWidgetTreeBuilt();
	UFUNCTION()
	void HandleCycleChannelClicked();

	void RefreshChannelButtonLabel();

	UPROPERTY(Transient)
	TObjectPtr<UButton> ChannelToggleButton;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ChannelToggleLabel;
};
