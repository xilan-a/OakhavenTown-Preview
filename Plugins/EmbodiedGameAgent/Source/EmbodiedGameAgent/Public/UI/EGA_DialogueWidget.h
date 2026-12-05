// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/SlateEnums.h"
#include "EGA_DialogueWidget.generated.h"

class AActor;
class UButton;
class UEditableTextBox;
class UEGA_AgentComponent;
class UEGA_PlayerDialogueComponent;
class UTextBlock;
struct FEGA_PrivateDialogueSessionState;

/**
 * UMG Dialogue Widget for Embodied NPC interaction (Master TDD v3.0 §7.2 & §8.1).
 *
 * Uses strict `BindWidget` pointers (`InputTextBox`, `NPCSpeechTextBlock`, `CharCountTextBlock`, `SendButton`),
 * renders a live character counter (`CurrentLen / MaxPlayerInputChars`) with normal / near-limit / over-limit color
 * states and inline System 0 preview warnings, shows an empty-state hint until the NPC speaks, disables `SendButton`
 * while the input is invalid or the NPC ignores the player, and routes dialogue submissions through
 * `UEGA_PlayerDialogueComponent::RequestSendDialogueToNPC`.
 */
UCLASS(Abstract, Blueprintable)
class EMBODIEDGAMEAGENT_API UEGA_DialogueWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Player free-text utterance input box (`BindWidget`). */
	UPROPERTY(BlueprintReadOnly, Category = "EmbodiedAgent|UI", meta = (BindWidget))
	TObjectPtr<UEditableTextBox> InputTextBox = nullptr;

	/** Incremental NPC subtitle / spoken sentence display block (`BindWidget`). */
	UPROPERTY(BlueprintReadOnly, Category = "EmbodiedAgent|UI", meta = (BindWidget))
	TObjectPtr<UTextBlock> NPCSpeechTextBlock = nullptr;

	/** Live character budget counter `CurrentLen / MaxPlayerInputChars` (`BindWidget`). */
	UPROPERTY(BlueprintReadOnly, Category = "EmbodiedAgent|UI", meta = (BindWidget))
	TObjectPtr<UTextBlock> CharCountTextBlock = nullptr;

	/** Submit button dispatching player utterance to `UEGA_PlayerDialogueComponent` (`BindWidget`). */
	UPROPERTY(BlueprintReadOnly, Category = "EmbodiedAgent|UI", meta = (BindWidget))
	TObjectPtr<UButton> SendButton = nullptr;

public:
	/** Binds the owning player's `UEGA_PlayerDialogueComponent` and target NPC actor (`UEGA_AgentComponent` speech feed). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|UI")
	void BindDialogueContext(UEGA_PlayerDialogueComponent* InPlayerDialogueComp, AActor* InTargetNPCActor);

	/** Submits the current `InputTextBox` text to the bound `TargetNPCActor` via `UEGA_PlayerDialogueComponent`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|UI")
	bool SubmitCurrentInput();

	/** Appends (or replaces) a streamed NPC speech sentence inside `NPCSpeechTextBlock`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|UI")
	void AppendNPCSpeechSentence(const FString& SentenceText, bool bClearExisting = false);

	/** Formats `CurrentLen / MaxPlayerInputChars` using the active `FEGA_FeatureConfig` character cap. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|UI")
	FString FormatCharCounterText(const FString& InText) const;

	/**
	 * Programmatic System 0 preview validator checking character length (`MaxPlayerInputChars`), empty/control tokens,
	 * and Shannon entropy spam before submission.
	 * @return True if `InText` passes preview validation; false when empty, over-budget, or low-entropy spam.
	 */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|UI")
	bool PreviewValidateInputText(const FString& InText, FString& OutWarning) const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	UFUNCTION()
	void HandleInputTextChanged(const FText& NewText);

	UFUNCTION()
	void HandleInputTextCommitted(const FText& CommittedText, ETextCommit::Type CommitMethod);

	UFUNCTION()
	void HandleSendButtonClicked();

	void RefreshCharacterCounter(const FString& CurrentText);
	void UnbindContextDelegates();
	UEGA_PlayerDialogueComponent* ResolveEffectivePlayerDialogueComponent();

	/** Shows a muted empty-state hint inside `NPCSpeechTextBlock` until the first NPC sentence arrives. */
	void ShowSpeechPlaceholder();

	void HandleNPCSpeechSentence(const FString& SentenceText, EEGA_FaceEmotion Emotion, uint32 TurnSequence);
	void HandlePrivateSessionUpdated(const FEGA_PrivateDialogueSessionState& SessionState);

private:
	UPROPERTY(Transient)
	TObjectPtr<UEGA_PlayerDialogueComponent> BoundPlayerDialogueComp = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AActor> TargetNPCActor = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UEGA_AgentComponent> BoundAgentComp = nullptr;

	FDelegateHandle SpeechSentenceHandle;
	FDelegateHandle PrivateSessionHandle;
	uint32 DisplayedTurnSequence = 0;
	bool bHasDisplayedTurnSequence = false;
	bool bIsQuarantinedByActiveNPC = false;

	/** Designer-authored `NPCSpeechTextBlock` color, restored when real speech replaces the placeholder. */
	FSlateColor DefaultSpeechColor;
	bool bHasCachedDefaultSpeechColor = false;
	bool bSpeechPlaceholderActive = false;
};
