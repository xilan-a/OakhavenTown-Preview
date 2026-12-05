// Copyright Cooker Project. All Rights Reserved.

#include "UI/EGA_DialogueWidget.h"

#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_PlayerDialogueComponent.h"
#include "Components/TextBlock.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_InputSanitizer.h"

namespace EGA_DialogueWidgetPrivate
{
	// Mirrors the EmbodiedGameAgentLevel `FEGA_UIStyle::FPalette` tokens (the runtime module must not depend on the Level module).
	static const FLinearColor CounterNormalColor(0.70f, 0.78f, 0.88f, 1.0f);   // TextSecondary
	static const FLinearColor CounterMutedColor(0.46f, 0.53f, 0.63f, 1.0f);    // TextMuted
	static const FLinearColor CounterWarningColor(1.00f, 0.72f, 0.26f, 1.0f);  // Warning
	static const FLinearColor CounterDangerColor(1.00f, 0.40f, 0.40f, 1.0f);   // Danger
	static const FLinearColor PlaceholderColor(0.46f, 0.53f, 0.63f, 1.0f);     // TextMuted

	/** Counter turns amber once the utterance consumes this share of `MaxPlayerInputChars`. */
	static constexpr float NearLimitRatio = 0.85f;
}

void UEGA_DialogueWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (IsValid(InputTextBox))
	{
		InputTextBox->OnTextChanged.RemoveDynamic(this, &UEGA_DialogueWidget::HandleInputTextChanged);
		InputTextBox->OnTextCommitted.RemoveDynamic(this, &UEGA_DialogueWidget::HandleInputTextCommitted);
		InputTextBox->OnTextChanged.AddDynamic(this, &UEGA_DialogueWidget::HandleInputTextChanged);
		InputTextBox->OnTextCommitted.AddDynamic(this, &UEGA_DialogueWidget::HandleInputTextCommitted);

		// Respect designer-authored hints; only fill an empty one.
		if (InputTextBox->GetHintText().IsEmpty()) InputTextBox->SetHintText(FText::FromString(TEXT("输入想说的话，回车发送")));
	}

	if (IsValid(SendButton))
	{
		SendButton->OnClicked.RemoveDynamic(this, &UEGA_DialogueWidget::HandleSendButtonClicked);
		SendButton->OnClicked.AddDynamic(this, &UEGA_DialogueWidget::HandleSendButtonClicked);
	}

	if (IsValid(NPCSpeechTextBlock) && NPCSpeechTextBlock->GetText().IsEmpty()) ShowSpeechPlaceholder();

	if (!IsValid(BoundPlayerDialogueComp))
	{
		if (UEGA_PlayerDialogueComponent* AutoResolved = ResolveEffectivePlayerDialogueComponent())
		{
			BindDialogueContext(AutoResolved, TargetNPCActor);
		}
	}

	const FString InitialText = IsValid(InputTextBox) ? InputTextBox->GetText().ToString() : FString();
	RefreshCharacterCounter(InitialText);
}

void UEGA_DialogueWidget::NativeDestruct()
{
	if (IsValid(InputTextBox))
	{
		InputTextBox->OnTextChanged.RemoveDynamic(this, &UEGA_DialogueWidget::HandleInputTextChanged);
		InputTextBox->OnTextCommitted.RemoveDynamic(this, &UEGA_DialogueWidget::HandleInputTextCommitted);
	}

	if (IsValid(SendButton))
	{
		SendButton->OnClicked.RemoveDynamic(this, &UEGA_DialogueWidget::HandleSendButtonClicked);
	}

	UnbindContextDelegates();
	Super::NativeDestruct();
}

void UEGA_DialogueWidget::BindDialogueContext(
	UEGA_PlayerDialogueComponent* InPlayerDialogueComp,
	AActor* InTargetNPCActor)
{
	UnbindContextDelegates();

	const bool bTargetChanged = (InTargetNPCActor != TargetNPCActor);

	DisplayedTurnSequence = 0;
	bHasDisplayedTurnSequence = false;
	bIsQuarantinedByActiveNPC = false;

	BoundPlayerDialogueComp = InPlayerDialogueComp;
	TargetNPCActor = InTargetNPCActor;
	BoundAgentComp = IsValid(InTargetNPCActor)
		? InTargetNPCActor->FindComponentByClass<UEGA_AgentComponent>()
		: nullptr;

	// Never keep the previous NPC's subtitle on screen after switching targets.
	if (bTargetChanged || bSpeechPlaceholderActive) ShowSpeechPlaceholder();

	if (IsValid(BoundPlayerDialogueComp))
	{
		PrivateSessionHandle = BoundPlayerDialogueComp->OnPrivateSessionUpdated.AddUObject(
			this,
			&UEGA_DialogueWidget::HandlePrivateSessionUpdated);
		bIsQuarantinedByActiveNPC = BoundPlayerDialogueComp->GetPrivateSessionState().bIsQuarantinedByActiveNPC;
	}

	if (IsValid(BoundAgentComp))
	{
		SpeechSentenceHandle = BoundAgentComp->OnSpeechSentenceReceived.AddUObject(
			this,
			&UEGA_DialogueWidget::HandleNPCSpeechSentence);
	}

	const FString CurrentText = IsValid(InputTextBox) ? InputTextBox->GetText().ToString() : FString();
	RefreshCharacterCounter(CurrentText);
}

void UEGA_DialogueWidget::UnbindContextDelegates()
{
	if (PrivateSessionHandle.IsValid())
	{
		if (IsValid(BoundPlayerDialogueComp))
		{
			BoundPlayerDialogueComp->OnPrivateSessionUpdated.Remove(PrivateSessionHandle);
		}
		PrivateSessionHandle.Reset();
	}

	if (SpeechSentenceHandle.IsValid())
	{
		if (IsValid(BoundAgentComp))
		{
			BoundAgentComp->OnSpeechSentenceReceived.Remove(SpeechSentenceHandle);
		}
		SpeechSentenceHandle.Reset();
	}
}

UEGA_PlayerDialogueComponent* UEGA_DialogueWidget::ResolveEffectivePlayerDialogueComponent()
{
	if (IsValid(BoundPlayerDialogueComp)) return BoundPlayerDialogueComp;

	if (APlayerController* OwningPC = GetOwningPlayer())
	{
		UEGA_PlayerDialogueComponent* PCComp = OwningPC->FindComponentByClass<UEGA_PlayerDialogueComponent>();
		if (IsValid(PCComp)) return PCComp;

		APawn* OwningPawn = OwningPC->GetPawn();
		if (IsValid(OwningPawn))
		{
			UEGA_PlayerDialogueComponent* PawnComp = OwningPawn->FindComponentByClass<UEGA_PlayerDialogueComponent>();
			if (IsValid(PawnComp)) return PawnComp;
		}
	}

	return nullptr;
}

FString UEGA_DialogueWidget::FormatCharCounterText(const FString& InText) const
{
	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	const int32 MaxChars = FMath::Max(1, Config.SensoryAndAntiAbuse.MaxPlayerInputChars);
	return FString::Printf(TEXT("%d / %d"), InText.Len(), MaxChars);
}

bool UEGA_DialogueWidget::PreviewValidateInputText(const FString& InText, FString& OutWarning) const
{
	OutWarning.Reset();

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	const int32 MaxChars = FMath::Max(1, Config.SensoryAndAntiAbuse.MaxPlayerInputChars);
	if (Config.SensoryAndAntiAbuse.bEnableInputEntropyAndLengthGate && InText.Len() > MaxChars)
	{
		OutWarning = FString::Printf(TEXT("超出 %d 字（上限 %d）"), InText.Len() - MaxChars, MaxChars);
		return false;
	}

	const TArray<FString> EmptyHistory;
	const FEGA_InputSanitizeResult SanitizeResult = FEGA_InputSanitizer::SanitizePlayerInput(InText, EmptyHistory, Config);
	if (SanitizeResult.Verdict == EEGA_InputSanitizeVerdict::RejectedEmptyInput)
	{
		OutWarning = TEXT("请输入有效内容");
		return false;
	}
	if (SanitizeResult.Verdict == EEGA_InputSanitizeVerdict::RejectedLowEntropySpam)
	{
		OutWarning = TEXT("疑似刷屏或无意义内容，请换种说法");
		return false;
	}

	return true;
}

void UEGA_DialogueWidget::RefreshCharacterCounter(const FString& CurrentText)
{
	using namespace EGA_DialogueWidgetPrivate;

	const FEGA_FeatureConfig& Config = UEGA_DeveloperSettings::GetActiveConfig();
	const int32 MaxChars = FMath::Max(1, Config.SensoryAndAntiAbuse.MaxPlayerInputChars);
	const int32 CurrentLen = CurrentText.Len();
	const bool bIsBlank = CurrentText.TrimStartAndEnd().IsEmpty();

	FString PreviewWarning;
	const bool bPreviewValid = PreviewValidateInputText(CurrentText, PreviewWarning);
	const bool bValidToSend = !bIsQuarantinedByActiveNPC && bPreviewValid;

	if (IsValid(CharCountTextBlock))
	{
		FString CounterText = FormatCharCounterText(CurrentText);
		FLinearColor CounterColor = CounterNormalColor;
		FString StatusNote;

		if (bIsQuarantinedByActiveNPC)
		{
			StatusNote = TEXT("对方已拒绝与你交谈");
			CounterColor = CounterDangerColor;
		}
		else if (CurrentLen > MaxChars)
		{
			StatusNote = FString::Printf(TEXT("超出 %d 字"), CurrentLen - MaxChars);
			CounterColor = CounterDangerColor;
		}
		else if (bIsBlank)
		{
			// Empty input is a neutral resting state, not an error.
			CounterColor = CounterMutedColor;
		}
		else if (!bPreviewValid)
		{
			StatusNote = PreviewWarning;
			CounterColor = CounterWarningColor;
		}
		else if (CurrentLen >= FMath::CeilToInt(static_cast<float>(MaxChars) * NearLimitRatio))
		{
			CounterColor = CounterWarningColor;
		}

		if (!StatusNote.IsEmpty()) CounterText = FString::Printf(TEXT("%s  ·  %s"), *CounterText, *StatusNote);
		CharCountTextBlock->SetText(FText::FromString(CounterText));
		CharCountTextBlock->SetColorAndOpacity(FSlateColor(CounterColor));
		CharCountTextBlock->SetToolTipText(StatusNote.IsEmpty() ? FText::GetEmpty() : FText::FromString(StatusNote));
	}

	if (IsValid(SendButton)) SendButton->SetIsEnabled(bValidToSend);
}

bool UEGA_DialogueWidget::SubmitCurrentInput()
{
	if (bIsQuarantinedByActiveNPC) return false;
	if (!IsValid(InputTextBox) || !IsValid(TargetNPCActor)) return false;

	const FString RawInput = InputTextBox->GetText().ToString();
	FString ValidationWarning;
	if (!PreviewValidateInputText(RawInput, ValidationWarning)) return false;

	UEGA_PlayerDialogueComponent* DialogueComp = ResolveEffectivePlayerDialogueComponent();
	if (!IsValid(DialogueComp)) return false;

	const bool bDispatched = DialogueComp->RequestSendDialogueToNPC(TargetNPCActor, RawInput);
	if (bDispatched)
	{
		InputTextBox->SetText(FText::GetEmpty());
		RefreshCharacterCounter(FString());
	}
	return bDispatched;
}

void UEGA_DialogueWidget::ShowSpeechPlaceholder()
{
	if (!IsValid(NPCSpeechTextBlock)) return;

	if (!bHasCachedDefaultSpeechColor)
	{
		DefaultSpeechColor = NPCSpeechTextBlock->GetColorAndOpacity();
		bHasCachedDefaultSpeechColor = true;
	}

	const TCHAR* PlaceholderText = IsValid(TargetNPCActor)
		? TEXT("（对方尚未开口，输入内容开始对话）")
		: TEXT("（尚未选择对话对象）");
	NPCSpeechTextBlock->SetText(FText::FromString(PlaceholderText));
	NPCSpeechTextBlock->SetColorAndOpacity(FSlateColor(EGA_DialogueWidgetPrivate::PlaceholderColor));
	bSpeechPlaceholderActive = true;
}

void UEGA_DialogueWidget::AppendNPCSpeechSentence(const FString& SentenceText, bool bClearExisting)
{
	if (!IsValid(NPCSpeechTextBlock) || SentenceText.IsEmpty()) return;

	// First real sentence replaces the empty-state hint and restores the designer color.
	if (bSpeechPlaceholderActive)
	{
		bSpeechPlaceholderActive = false;
		if (bHasCachedDefaultSpeechColor) NPCSpeechTextBlock->SetColorAndOpacity(DefaultSpeechColor);
		bClearExisting = true;
	}

	if (bClearExisting)
	{
		NPCSpeechTextBlock->SetText(FText::FromString(SentenceText));
		return;
	}

	const FString ExistingText = NPCSpeechTextBlock->GetText().ToString();
	if (ExistingText.IsEmpty())
	{
		NPCSpeechTextBlock->SetText(FText::FromString(SentenceText));
		return;
	}

	const TCHAR LastExistingChar = ExistingText[ExistingText.Len() - 1];
	const TCHAR FirstIncomingChar = SentenceText[0];
	const bool bIsCjkBoundary = (static_cast<uint32>(LastExistingChar) >= 0x2E80u)
		|| (static_cast<uint32>(FirstIncomingChar) >= 0x2E80u);
	const FString CombinedText = bIsCjkBoundary
		? (ExistingText + SentenceText)
		: FString::Printf(TEXT("%s %s"), *ExistingText, *SentenceText);
	NPCSpeechTextBlock->SetText(FText::FromString(CombinedText));
}

void UEGA_DialogueWidget::HandleInputTextChanged(const FText& NewText)
{
	RefreshCharacterCounter(NewText.ToString());
}

void UEGA_DialogueWidget::HandleInputTextCommitted(const FText& /*CommittedText*/, ETextCommit::Type CommitMethod)
{
	if (CommitMethod != ETextCommit::OnEnter) return;
	SubmitCurrentInput();
}

void UEGA_DialogueWidget::HandleSendButtonClicked()
{
	SubmitCurrentInput();
}

void UEGA_DialogueWidget::HandleNPCSpeechSentence(
	const FString& SentenceText,
	EEGA_FaceEmotion /*Emotion*/,
	uint32 TurnSequence)
{
	const bool bStartOfNewTurn = !bHasDisplayedTurnSequence || (TurnSequence != DisplayedTurnSequence);
	DisplayedTurnSequence = TurnSequence;
	bHasDisplayedTurnSequence = true;
	AppendNPCSpeechSentence(SentenceText, bStartOfNewTurn);
}

void UEGA_DialogueWidget::HandlePrivateSessionUpdated(const FEGA_PrivateDialogueSessionState& SessionState)
{
	bIsQuarantinedByActiveNPC = SessionState.bIsQuarantinedByActiveNPC;
	const FString CurrentText = IsValid(InputTextBox) ? InputTextBox->GetText().ToString() : FString();
	RefreshCharacterCounter(CurrentText);
}
