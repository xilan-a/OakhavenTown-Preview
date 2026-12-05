// Copyright Cooker Team. All Rights Reserved.

#include "UI/MNA_ChatWidget.h"
#include "UI/MNA_ChatMessageEntryWidget.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Types/MNA_Tags.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/EditableTextBox.h"
#include "Components/Button.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "GameFramework/PlayerController.h"
#include "Input/Events.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"

#define LOCTEXT_NAMESPACE "MNA_ChatWidget"

namespace MNA_ChatWidget_Private
{
	static const FName ChatInputLayerName(TEXT("MNA_ChatInput"));
}

void UMNA_ChatWidget::ApplyHighContrastEditableTextBoxStyle(UEditableTextBox* InputBox)
{
	if (!InputBox) return;

	const FSlateRoundedBoxBrush HighContrastBoxBrush(
		FLinearColor(0.045f, 0.050f, 0.062f, 0.96f),
		6.0f,
		FLinearColor(0.76f, 0.59f, 0.28f, 0.85f),
		1.4f);

	FTextBlockStyle HighContrastTextStyle = FTextBlockStyle::GetDefault();
	HighContrastTextStyle.SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 15));
	HighContrastTextStyle.SetColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.99f, 1.0f, 1.0f)));
	HighContrastTextStyle.SetShadowOffset(FVector2D(1.0f, 1.0f));
	HighContrastTextStyle.SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.90f));

	FEditableTextBoxStyle InputStyle = InputBox->GetWidgetStyle();
	InputStyle.SetBackgroundImageNormal(HighContrastBoxBrush);
	InputStyle.SetBackgroundImageHovered(HighContrastBoxBrush);
	InputStyle.SetBackgroundImageFocused(HighContrastBoxBrush);
	InputStyle.SetBackgroundImageReadOnly(HighContrastBoxBrush);
	InputStyle.SetBackgroundColor(FSlateColor(FLinearColor::White));
	InputStyle.SetForegroundColor(FSlateColor(FLinearColor(0.98f, 0.99f, 1.0f, 1.0f)));
	InputStyle.SetFocusedForegroundColor(FSlateColor(FLinearColor::White));
	InputStyle.SetReadOnlyForegroundColor(FSlateColor(FLinearColor(0.84f, 0.90f, 0.98f, 1.0f)));
	InputStyle.SetPadding(FMargin(10.0f, 6.0f));
	InputStyle.SetTextStyle(HighContrastTextStyle);

	InputBox->SetWidgetStyle(InputStyle);
}

void UMNA_ChatWidget::RequestScrollToBottomDeferred()
{
	PendingScrollToEndFrames = 3;
	if (MessageScrollBox)
	{
		MessageScrollBox->ForceLayoutPrepass();
		MessageScrollBox->ScrollToEnd();
	}
}

void UMNA_ChatWidget::InitializeNativeClassData()
{
	Super::InitializeNativeClassData();

	if (!ActiveChannelTag.IsValid())
	{
		const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
		ActiveChannelTag = Config.DefaultChatChannelTag.IsValid() ? Config.DefaultChatChannelTag : MNA_Tags::Chat_Channel_Global;
	}

	if (ChatInputBox)
	{
		ApplyHighContrastEditableTextBoxStyle(ChatInputBox);
		ChatInputBox->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (SendButton) SendButton->SetVisibility(ESlateVisibility::Collapsed);
	if (BackgroundBorder) BackgroundBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
	OnChatInputOpenChanged(false);

	bIsInputOpen = false;
	bIsFadedOut = false;
	PendingScrollToEndFrames = 0;
	InactiveElapsedSeconds = 0.0f;
	CurrentMessagesOpacity = 1.0f;
	CurrentBorderOpacity = 0.0f;
	BorderFadeStartOpacity = 0.0f;
	UpdateBackgroundVisuals(0.0f);
	if (MessageScrollBox)
	{
		MessageScrollBox->SetRenderOpacity(1.0f);
		MessageScrollBox->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
}

void UMNA_ChatWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (ChatInputBox) ApplyHighContrastEditableTextBoxStyle(ChatInputBox);
	if (!bIsInputOpen && BackgroundBorder) BackgroundBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UMNA_ChatWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (!ActiveChannelTag.IsValid())
	{
		const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
		ActiveChannelTag = Config.DefaultChatChannelTag.IsValid() ? Config.DefaultChatChannelTag : MNA_Tags::Chat_Channel_Global;
	}

	if (ChatInputBox)
	{
		ApplyHighContrastEditableTextBoxStyle(ChatInputBox);
		ChatInputBox->OnTextCommitted.RemoveDynamic(this, &UMNA_ChatWidget::HandleChatTextCommitted);
		ChatInputBox->OnTextCommitted.AddDynamic(this, &UMNA_ChatWidget::HandleChatTextCommitted);
		if (!bIsInputOpen) ChatInputBox->SetVisibility(ESlateVisibility::Collapsed);
	}

	if (SendButton)
	{
		SendButton->OnClicked.RemoveDynamic(this, &UMNA_ChatWidget::HandleSendButtonClicked);
		SendButton->OnClicked.AddDynamic(this, &UMNA_ChatWidget::HandleSendButtonClicked);
		if (!bIsInputOpen) SendButton->SetVisibility(ESlateVisibility::Collapsed);
	}

	if (BackgroundBorder)
	{
		BackgroundBorder->SetVisibility(bIsInputOpen ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);
	}

	OnChatInputOpenChanged(bIsInputOpen);

	if (!bIsInputOpen && !bIsFadedOut && InactiveElapsedSeconds <= 0.0f)
	{
		CurrentMessagesOpacity = 1.0f;
		UpdateBackgroundVisuals(CurrentBorderOpacity);
		if (MessageScrollBox)
		{
			MessageScrollBox->SetRenderOpacity(1.0f);
			MessageScrollBox->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
	}

	TryBindToChatStateComponent();
	if (GetDisplayedMessageCount() > 0) RequestScrollToBottomDeferred();
}

void UMNA_ChatWidget::NativeDestruct()
{
	if (bIsInputOpen) CloseChatInput();
	if (ChatInputBox) ChatInputBox->OnTextCommitted.RemoveDynamic(this, &UMNA_ChatWidget::HandleChatTextCommitted);
	if (SendButton) SendButton->OnClicked.RemoveDynamic(this, &UMNA_ChatWidget::HandleSendButtonClicked);
	UnbindFromChatStateComponent();
	Super::NativeDestruct();
}

void UMNA_ChatWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!BoundChatState.IsValid() || BoundChatState->GetWorld() != GetWorld())
	{
		TryBindToChatStateComponent();
	}

	if (PendingScrollToEndFrames > 0)
	{
		--PendingScrollToEndFrames;
		if (MessageScrollBox)
		{
			MessageScrollBox->ForceLayoutPrepass();
			MessageScrollBox->ScrollToEnd();
		}
	}

	if (bIsInputOpen) return;

	AdvanceInactivityFade(InDeltaTime);
}

float UMNA_ChatWidget::GetMessagesRenderOpacity() const
{
	return CurrentMessagesOpacity;
}

void UMNA_ChatWidget::SimulateInactiveTimeForTest(float ElapsedSeconds)
{
	if (bIsInputOpen || ElapsedSeconds <= 0.0f) return;
	AdvanceInactivityFade(ElapsedSeconds);
}

void UMNA_ChatWidget::AdvanceInactivityFade(float DeltaSeconds)
{
	if (bIsInputOpen || DeltaSeconds <= 0.0f) return;

	const float EffectiveDelay = InactiveFadeDelay * FMath::Max(0.1f, UMNA_DeveloperSettings::GetActiveConfig().ChatWidgetFadeDelayScale);
	const float SpeedScale = FMath::Max(0.1f, FadeOutSpeed);
	const float EffectiveDuration = FMath::Max(0.05f, FadeOutDuration / SpeedScale);

	if (bIsFadedOut && InactiveElapsedSeconds > (EffectiveDelay + EffectiveDuration)) return;

	InactiveElapsedSeconds += DeltaSeconds;

	if (InactiveElapsedSeconds <= EffectiveDelay)
	{
		CurrentMessagesOpacity = 1.0f;
		if (MessageScrollBox)
		{
			MessageScrollBox->SetRenderOpacity(1.0f);
			if (MessageScrollBox->GetVisibility() != ESlateVisibility::HitTestInvisible)
			{
				MessageScrollBox->SetVisibility(ESlateVisibility::HitTestInvisible);
			}
		}
		return;
	}

	const float FadeAlpha = 1.0f - FMath::Clamp((InactiveElapsedSeconds - EffectiveDelay) / EffectiveDuration, 0.0f, 1.0f);
	CurrentMessagesOpacity = FadeAlpha;
	CurrentBorderOpacity = BorderFadeStartOpacity * FadeAlpha;

	if (CurrentMessagesOpacity <= KINDA_SMALL_NUMBER)
	{
		CurrentMessagesOpacity = 0.0f;
		CurrentBorderOpacity = 0.0f;
		bIsFadedOut = true;
		UpdateBackgroundVisuals(0.0f);
		if (BackgroundBorder) BackgroundBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (MessageScrollBox)
		{
			MessageScrollBox->SetRenderOpacity(0.0f);
			MessageScrollBox->SetVisibility(ESlateVisibility::Hidden);
		}
	}
	else
	{
		bIsFadedOut = false;
		UpdateBackgroundVisuals(CurrentBorderOpacity);
		if (MessageScrollBox)
		{
			MessageScrollBox->SetRenderOpacity(CurrentMessagesOpacity);
			if (MessageScrollBox->GetVisibility() != ESlateVisibility::HitTestInvisible)
			{
				MessageScrollBox->SetVisibility(ESlateVisibility::HitTestInvisible);
			}
		}
	}
}

FReply UMNA_ChatWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (bIsInputOpen)
	{
		if (InKeyEvent.GetKey() == EKeys::Escape)
		{
			CloseChatInput();
			return FReply::Handled();
		}
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UMNA_ChatWidget::OpenChatInput()
{
	if (!UMNA_DeveloperSettings::GetActiveConfig().bEnableChatSystem) return;

	bIsFadedOut = false;
	InactiveElapsedSeconds = 0.0f;
	CurrentMessagesOpacity = 1.0f;
	CurrentBorderOpacity = ActiveBorderOpacity;
	BorderFadeStartOpacity = CurrentBorderOpacity;
	UpdateBackgroundVisuals(CurrentBorderOpacity);
	if (BackgroundBorder) BackgroundBorder->SetVisibility(ESlateVisibility::Visible);
	if (MessageScrollBox)
	{
		MessageScrollBox->SetRenderOpacity(1.0f);
		MessageScrollBox->SetVisibility(ESlateVisibility::Visible);
	}

	if (bIsInputOpen)
	{
		RequestScrollToBottomDeferred();
		if (ChatInputBox) ChatInputBox->SetKeyboardFocus();
		return;
	}
	bIsInputOpen = true;

	if (ChatInputBox)
	{
		ApplyHighContrastEditableTextBoxStyle(ChatInputBox);
		ChatInputBox->SetVisibility(ESlateVisibility::Visible);
	}
	if (SendButton) SendButton->SetVisibility(ESlateVisibility::Visible);
	OnChatInputOpenChanged(true);

	RequestScrollToBottomDeferred();

	if (APlayerController* PC = GetOwningPlayer())
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(PC))
		{
			ChatCtrl->PushUIInputLayer(
				MNA_ChatWidget_Private::ChatInputLayerName,
				/*bUIOnly=*/false,
				/*bShowCursor=*/true,
				/*bIgnoreLook=*/false,
				/*bIgnoreMove=*/false);
		}
		else
		{
			FInputModeGameAndUI InputMode;
			if (ChatInputBox) InputMode.SetWidgetToFocus(ChatInputBox->TakeWidget());
			InputMode.SetHideCursorDuringCapture(false);
			InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			PC->SetInputMode(InputMode);
			PC->SetShowMouseCursor(true);
		}
	}

	if (ChatInputBox) ChatInputBox->SetKeyboardFocus();
}

void UMNA_ChatWidget::CloseChatInput()
{
	bIsFadedOut = false;
	InactiveElapsedSeconds = 0.0f;
	CurrentMessagesOpacity = 1.0f;
	if (BackgroundBorder) BackgroundBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (MessageScrollBox)
	{
		MessageScrollBox->SetRenderOpacity(1.0f);
		MessageScrollBox->SetVisibility(ESlateVisibility::HitTestInvisible);
	}

	if (!bIsInputOpen) return;
	bIsInputOpen = false;

	if (ChatInputBox)
	{
		ChatInputBox->SetText(FText::GetEmpty());
		ChatInputBox->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (SendButton) SendButton->SetVisibility(ESlateVisibility::Collapsed);
	OnChatInputOpenChanged(false);

	CurrentBorderOpacity = FMath::Max(CurrentBorderOpacity, ActiveBorderOpacity * 0.65f);
	BorderFadeStartOpacity = CurrentBorderOpacity;
	UpdateBackgroundVisuals(CurrentBorderOpacity);
	RequestScrollToBottomDeferred();

	if (APlayerController* PC = GetOwningPlayer())
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(PC))
		{
			ChatCtrl->PopUIInputLayer(MNA_ChatWidget_Private::ChatInputLayerName);
		}
		else
		{
			PC->SetInputMode(FInputModeGameOnly());
			PC->SetShowMouseCursor(false);
		}
	}
}

void UMNA_ChatWidget::SetActiveChannelTag(FGameplayTag InChannelTag)
{
	if (!InChannelTag.IsValid()) return;
	ActiveChannelTag = InChannelTag;
}

void UMNA_ChatWidget::ClearDisplayedMessages()
{
	if (!MessageScrollBox) return;
	MessageScrollBox->ClearChildren();
	PendingScrollToEndFrames = 0;
}

int32 UMNA_ChatWidget::GetDisplayedMessageCount() const
{
	return MessageScrollBox ? MessageScrollBox->GetChildrenCount() : 0;
}

UMNA_ChatMessageEntryWidget* UMNA_ChatWidget::GetDisplayedMessageEntryAt(int32 Index) const
{
	if (!MessageScrollBox || Index < 0 || Index >= MessageScrollBox->GetChildrenCount()) return nullptr;
	return Cast<UMNA_ChatMessageEntryWidget>(MessageScrollBox->GetChildAt(Index));
}

void UMNA_ChatWidget::ForceSyncWithChatState()
{
	UMNA_ChatStateComponent* CurrentChatState = UMNA_ChatStateComponent::Get(this);
	if (BoundChatState.Get() != CurrentChatState)
	{
		TryBindToChatStateComponent();
	}
	else
	{
		RebuildMessageList();
	}
}

void UMNA_ChatWidget::RebuildMessageList()
{
	if (!MessageScrollBox) return;
	MessageScrollBox->ClearChildren();

	UMNA_ChatStateComponent* ChatState = BoundChatState.Get();
	if (!IsValid(ChatState)) return;

	const TArray<FMNA_ChatMessageItem> History = ChatState->GetChatHistory();
	for (const FMNA_ChatMessageItem& Item : History)
	{
		AppendMessageWidget(Item, /*bRequestScroll=*/false);
	}
	if (History.Num() > 0) RequestScrollToBottomDeferred();
}

void UMNA_ChatWidget::SubmitInputText(const FString& InRawText)
{
	FString InputStr = InRawText;
	InputStr.TrimStartAndEndInline();
	if (InputStr.IsEmpty()) return;

	if (APlayerController* PC = GetOwningPlayer())
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(PC))
		{
			ChatCtrl->SendChatOrCommand(InputStr, ActiveChannelTag);
		}
	}

	bIsFadedOut = false;
	InactiveElapsedSeconds = 0.0f;
	CurrentMessagesOpacity = 1.0f;
	if (MessageScrollBox)
	{
		MessageScrollBox->SetRenderOpacity(1.0f);
		MessageScrollBox->SetVisibility(bIsInputOpen ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);
	}
	CurrentBorderOpacity = FMath::Max(CurrentBorderOpacity, ActiveBorderOpacity * 0.65f);
	BorderFadeStartOpacity = CurrentBorderOpacity;
	UpdateBackgroundVisuals(CurrentBorderOpacity);
	RequestScrollToBottomDeferred();
}

void UMNA_ChatWidget::TryBindToChatStateComponent()
{
	UMNA_ChatStateComponent* CurrentChatState = UMNA_ChatStateComponent::Get(this);
	if (!IsValid(CurrentChatState)) return;
	if (BoundChatState.Get() == CurrentChatState) return;

	UnbindFromChatStateComponent();
	BoundChatState = CurrentChatState;
	CurrentChatState->OnChatMessageReceived.AddUniqueDynamic(this, &UMNA_ChatWidget::HandleNewChatMessageReceived);
	CurrentChatState->OnChatHistoryCleared.AddUniqueDynamic(this, &UMNA_ChatWidget::HandleChatHistoryCleared);

	RebuildMessageList();
}

void UMNA_ChatWidget::UnbindFromChatStateComponent()
{
	if (UMNA_ChatStateComponent* ChatState = BoundChatState.Get())
	{
		ChatState->OnChatMessageReceived.RemoveDynamic(this, &UMNA_ChatWidget::HandleNewChatMessageReceived);
		ChatState->OnChatHistoryCleared.RemoveDynamic(this, &UMNA_ChatWidget::HandleChatHistoryCleared);
	}
	BoundChatState.Reset();
}

void UMNA_ChatWidget::HandleNewChatMessageReceived(const FMNA_ChatMessageItem& Message)
{
	bIsFadedOut = false;
	InactiveElapsedSeconds = 0.0f;
	CurrentMessagesOpacity = 1.0f;
	if (MessageScrollBox)
	{
		MessageScrollBox->SetRenderOpacity(1.0f);
		MessageScrollBox->SetVisibility(bIsInputOpen ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);
	}
	if (!bIsInputOpen)
	{
		CurrentBorderOpacity = ActiveBorderOpacity * 0.72f;
		BorderFadeStartOpacity = CurrentBorderOpacity;
		UpdateBackgroundVisuals(CurrentBorderOpacity);
	}
	AppendMessageWidget(Message, /*bRequestScroll=*/true);
}

void UMNA_ChatWidget::HandleChatHistoryCleared()
{
	ClearDisplayedMessages();
}

void UMNA_ChatWidget::AppendMessageWidget(const FMNA_ChatMessageItem& Message, bool bRequestScroll)
{
	if (!MessageScrollBox) return;

	TSubclassOf<UMNA_ChatMessageEntryWidget> EffectiveEntryClass = EntryWidgetClass;
	if (!EffectiveEntryClass || EffectiveEntryClass->HasAnyClassFlags(CLASS_Abstract))
	{
		EffectiveEntryClass = UMNA_DefaultChatMessageEntryWidget::StaticClass();
	}

	while (MessageScrollBox->GetChildrenCount() >= MaxDisplayMessages)
	{
		MessageScrollBox->RemoveChildAt(0);
	}

	if (UMNA_ChatMessageEntryWidget* NewEntry = CreateWidget<UMNA_ChatMessageEntryWidget>(this, EffectiveEntryClass))
	{
		// Add to parent first so TakeWidget()/RebuildWidget() initializes BindWidget TextBlocks before SetupMessage
		MessageScrollBox->AddChild(NewEntry);
		NewEntry->SetupMessage(Message);
		if (bRequestScroll)
		{
			NewEntry->ForceLayoutPrepass();
			RequestScrollToBottomDeferred();
		}
	}
}

void UMNA_ChatWidget::HandleChatTextCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter)
	{
		const FString CommittedText = !Text.IsEmpty() ? Text.ToString() : (ChatInputBox ? ChatInputBox->GetText().ToString() : FString());
		SubmitInputText(CommittedText);
		if (ChatInputBox) ChatInputBox->SetText(FText::GetEmpty());
		CloseChatInput();
	}
	else if (CommitMethod == ETextCommit::OnCleared)
	{
		CloseChatInput();
	}
}

void UMNA_ChatWidget::HandleSendButtonClicked()
{
	SubmitCurrentInput();
	CloseChatInput();
}

void UMNA_ChatWidget::SubmitCurrentInput()
{
	if (!ChatInputBox) return;
	SubmitInputText(ChatInputBox->GetText().ToString());
	ChatInputBox->SetText(FText::GetEmpty());
}

void UMNA_ChatWidget::UpdateBackgroundVisuals(float Alpha)
{
	if (!BackgroundBorder) return;
	FLinearColor Color = ActiveBorderColor;
	Color.A = Alpha;
	BackgroundBorder->SetBrushColor(Color);
}

void UMNA_DefaultChatWidget::InitializeNativeClassData()
{
	EnsureDefaultWidgetTreeBuilt();
	Super::InitializeNativeClassData();
	RefreshChannelButtonLabel();
}

void UMNA_DefaultChatWidget::NativeOnInitialized()
{
	EnsureDefaultWidgetTreeBuilt();
	Super::NativeOnInitialized();
	RefreshChannelButtonLabel();
}

void UMNA_DefaultChatWidget::EnsureDefaultWidgetTreeBuilt()
{
	if (!EntryWidgetClass || EntryWidgetClass->HasAnyClassFlags(CLASS_Abstract))
	{
		EntryWidgetClass = UMNA_DefaultChatMessageEntryWidget::StaticClass();
	}

	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("MNA_DefaultChatWidgetTree"));
	if (WidgetTree->RootWidget) return;

	UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ChatRootCanvas"));
	RootCanvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	WidgetTree->RootWidget = RootCanvas;

	BackgroundBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("BackgroundBorder"));
	BackgroundBorder->SetBrushColor(FLinearColor(0.035f, 0.040f, 0.048f, ActiveBorderOpacity));
	BackgroundBorder->SetPadding(FMargin(14.0f));
	BackgroundBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UCanvasPanelSlot* ChatSlot = RootCanvas->AddChildToCanvas(BackgroundBorder))
	{
		ChatSlot->SetAnchors(FAnchors(0.0f, 1.0f, 0.0f, 1.0f));
		ChatSlot->SetAlignment(FVector2D(0.0f, 1.0f));
		ChatSlot->SetPosition(FVector2D(24.0f, -24.0f));
		ChatSlot->SetSize(FVector2D(620.0f, 320.0f));
	}

	UVerticalBox* ChatVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ChatVBox"));
	BackgroundBorder->SetContent(ChatVBox);

	MessageScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("MessageScrollBox"));
	MessageScrollBox->SetRenderOpacity(1.0f);
	MessageScrollBox->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UVerticalBoxSlot* ScrollSlot = ChatVBox->AddChildToVerticalBox(MessageScrollBox))
	{
		ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ScrollSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 10.0f));
	}

	UHorizontalBox* InputRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("InputRow"));
	ChatVBox->AddChildToVerticalBox(InputRow);

	ChannelToggleButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ChannelToggleButton"));
	ChannelToggleButton->SetBackgroundColor(FLinearColor(0.18f, 0.14f, 0.07f, 1.0f));
	ChannelToggleLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ChannelToggleLabel"));
	ChannelToggleLabel->SetText(LOCTEXT("ChannelGlobalLabel", "[世界]"));
	ChannelToggleLabel->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 14));
	ChannelToggleLabel->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	ChannelToggleLabel->SetShadowOffset(FVector2D(1.0f, 1.0f));
	ChannelToggleLabel->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.90f));
	ChannelToggleButton->SetContent(ChannelToggleLabel);
	if (UHorizontalBoxSlot* ChSlot = InputRow->AddChildToHorizontalBox(ChannelToggleButton))
	{
		ChSlot->SetPadding(FMargin(0.0f, 0.0f, 8.0f, 0.0f));
		ChSlot->SetVerticalAlignment(VAlign_Center);
	}

	ChatInputBox = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("ChatInputBox"));
	ChatInputBox->SetHintText(LOCTEXT("ChatInputHint", "输入聊天内容或 /help 查看指令..."));
	UMNA_ChatWidget::ApplyHighContrastEditableTextBoxStyle(ChatInputBox);
	if (UHorizontalBoxSlot* InputSlot = InputRow->AddChildToHorizontalBox(ChatInputBox))
	{
		InputSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		InputSlot->SetPadding(FMargin(0.0f, 0.0f, 8.0f, 0.0f));
		InputSlot->SetVerticalAlignment(VAlign_Center);
	}

	SendButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("SendButton"));
	SendButton->SetBackgroundColor(FLinearColor(0.14f, 0.50f, 0.86f, 1.0f));
	UTextBlock* SendLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SendLabel"));
	SendLabel->SetText(LOCTEXT("SendButtonLabel", "发送"));
	SendLabel->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 14));
	SendLabel->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	SendLabel->SetShadowOffset(FVector2D(1.0f, 1.0f));
	SendLabel->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.90f));
	SendButton->SetContent(SendLabel);
	if (UHorizontalBoxSlot* SendSlot = InputRow->AddChildToHorizontalBox(SendButton))
	{
		SendSlot->SetVerticalAlignment(VAlign_Center);
	}
}

TSharedRef<SWidget> UMNA_DefaultChatWidget::RebuildWidget()
{
	EnsureDefaultWidgetTreeBuilt();
	return Super::RebuildWidget();
}

void UMNA_DefaultChatWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (ChannelToggleButton)
	{
		ChannelToggleButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleCycleChannelClicked);
		ChannelToggleButton->OnClicked.AddDynamic(this, &ThisClass::HandleCycleChannelClicked);
	}
	RefreshChannelButtonLabel();
}

void UMNA_DefaultChatWidget::NativeDestruct()
{
	if (ChannelToggleButton)
	{
		ChannelToggleButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleCycleChannelClicked);
	}
	Super::NativeDestruct();
}

void UMNA_DefaultChatWidget::OnChatInputOpenChanged(bool bInIsOpen)
{
	if (!ChannelToggleButton) return;
	ChannelToggleButton->SetVisibility(bInIsOpen ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (bInIsOpen) RefreshChannelButtonLabel();
}

void UMNA_DefaultChatWidget::HandleCycleChannelClicked()
{
	const FGameplayTag NextChannel = (GetActiveChannelTag() == MNA_Tags::Chat_Channel_Party)
		? MNA_Tags::Chat_Channel_Global
		: MNA_Tags::Chat_Channel_Party;
	SetActiveChannelTag(NextChannel);
	RefreshChannelButtonLabel();
	if (IsChatInputOpen() && ChatInputBox) ChatInputBox->SetKeyboardFocus();
}

void UMNA_DefaultChatWidget::RefreshChannelButtonLabel()
{
	if (!ChannelToggleLabel) return;
	const bool bIsParty = (GetActiveChannelTag() == MNA_Tags::Chat_Channel_Party);
	ChannelToggleLabel->SetText(bIsParty ? LOCTEXT("ChannelPartyLabel", "[队伍]") : LOCTEXT("ChannelGlobalLabel", "[世界]"));
	ChannelToggleLabel->SetColorAndOpacity(FSlateColor(
		bIsParty ? FLinearColor(0.55f, 1.0f, 0.72f, 1.0f) : FLinearColor::White));
	if (ChannelToggleButton)
	{
		ChannelToggleButton->SetBackgroundColor(bIsParty
			? FLinearColor(0.10f, 0.38f, 0.22f, 1.0f)
			: FLinearColor(0.08f, 0.24f, 0.44f, 1.0f));
	}
}

#undef LOCTEXT_NAMESPACE
