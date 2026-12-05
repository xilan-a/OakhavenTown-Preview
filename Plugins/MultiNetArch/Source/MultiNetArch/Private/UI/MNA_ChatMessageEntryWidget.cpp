// Copyright Cooker Team. All Rights Reserved.

#include "UI/MNA_ChatMessageEntryWidget.h"
#include "Types/MNA_Tags.h"
#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "MNA_ChatMessageEntryWidget"

void UMNA_ChatMessageEntryWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (bHasCachedMessage) ApplyCachedMessageToWidgets();
}

void UMNA_ChatMessageEntryWidget::SetupMessage(const FMNA_ChatMessageItem& InMessage)
{
	CachedMessage = InMessage;
	bHasCachedMessage = true;
	ApplyCachedMessageToWidgets();
}

FString UMNA_ChatMessageEntryWidget::GetDisplayedSenderText() const
{
	return SenderTextBlock ? SenderTextBlock->GetText().ToString() : FString();
}

FString UMNA_ChatMessageEntryWidget::GetDisplayedContentText() const
{
	return ContentTextBlock ? ContentTextBlock->GetText().ToString() : FString();
}

void UMNA_ChatMessageEntryWidget::ApplyCachedMessageToWidgets()
{
	if (!bHasCachedMessage || !SenderTextBlock || !ContentTextBlock) return;

	FLinearColor TargetColor = PlayerSenderColor;
	FText FormattedPrefix;

	switch (CachedMessage.MessageType)
	{
	case EMNA_ChatMessageType::System:
		TargetColor = SystemSenderColor;
		FormattedPrefix = LOCTEXT("SystemPrefix", "[系统] ");
		break;

	case EMNA_ChatMessageType::CommandFeedback:
	{
		TargetColor = SystemSenderColor;
		const FString CustomSender = CachedMessage.SenderNickname.TrimStartAndEnd();
		if (CustomSender.IsEmpty())
		{
			FormattedPrefix = LOCTEXT("SystemPrefix", "[系统] ");
		}
		else if (CustomSender.StartsWith(TEXT("[")) && CustomSender.EndsWith(TEXT("]")))
		{
			FormattedPrefix = FText::Format(
				LOCTEXT("CommandFeedbackBracketedPrefix", "{0} "),
				FText::FromString(CustomSender));
		}
		else
		{
			FormattedPrefix = FText::Format(
				LOCTEXT("CommandFeedbackSenderPrefix", "[{0}] "),
				FText::FromString(CustomSender));
		}
		break;
	}

	case EMNA_ChatMessageType::Announcement:
		TargetColor = AnnouncementSenderColor;
		FormattedPrefix = LOCTEXT("AnnouncementPrefix", "[全服公告] ");
		break;

	case EMNA_ChatMessageType::Whisper:
		TargetColor = WhisperSenderColor;
		FormattedPrefix = FText::Format(
			LOCTEXT("WhisperSenderPrefix", "[密语][{0}]: "),
			FText::FromString(CachedMessage.SenderNickname));
		break;

	case EMNA_ChatMessageType::Party:
		TargetColor = PartySenderColor;
		FormattedPrefix = FText::Format(
			LOCTEXT("PartySenderPrefix", "[队伍][{0}]: "),
			FText::FromString(CachedMessage.SenderNickname));
		break;

	case EMNA_ChatMessageType::Player:
	default:
		if (CachedMessage.ChannelTag == MNA_Tags::Chat_Channel_Party)
		{
			TargetColor = PartySenderColor;
			FormattedPrefix = FText::Format(
				LOCTEXT("PartySenderPrefix", "[队伍][{0}]: "),
				FText::FromString(CachedMessage.SenderNickname));
		}
		else
		{
			TargetColor = PlayerSenderColor;
			FormattedPrefix = FText::Format(
				LOCTEXT("PlayerSenderPrefix", "[{0}]: "),
				FText::FromString(CachedMessage.SenderNickname));
		}
		break;
	}

	SenderTextBlock->SetText(FormattedPrefix);
	SenderTextBlock->SetColorAndOpacity(FSlateColor(TargetColor));
	SenderTextBlock->SetShadowOffset(FVector2D(1.5f, 1.5f));
	SenderTextBlock->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.92f));

	ContentTextBlock->SetText(FText::FromString(CachedMessage.MessageContent));
	ContentTextBlock->SetColorAndOpacity(FSlateColor(MessageBodyColor));
	ContentTextBlock->SetShadowOffset(FVector2D(1.5f, 1.5f));
	ContentTextBlock->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.92f));
	ContentTextBlock->SetAutoWrapText(true);
}

void UMNA_DefaultChatMessageEntryWidget::InitializeNativeClassData()
{
	Super::InitializeNativeClassData();
	EnsureEntryWidgetTreeBuilt();
	if (bHasCachedMessage) ApplyCachedMessageToWidgets();
}

void UMNA_DefaultChatMessageEntryWidget::EnsureEntryWidgetTreeBuilt()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("MNA_DefaultChatEntryWidgetTree"));
	if (WidgetTree->RootWidget) return;

	UHorizontalBox* RowBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("RowBox"));
	WidgetTree->RootWidget = RowBox;

	SenderTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SenderTextBlock"));
	SenderTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 14));
	SenderTextBlock->SetShadowOffset(FVector2D(1.5f, 1.5f));
	SenderTextBlock->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.92f));
	if (UHorizontalBoxSlot* SenderSlot = RowBox->AddChildToHorizontalBox(SenderTextBlock))
	{
		SenderSlot->SetPadding(FMargin(0.0f, 3.0f, 6.0f, 3.0f));
		SenderSlot->SetVerticalAlignment(VAlign_Top);
	}

	ContentTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ContentTextBlock"));
	ContentTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 14));
	ContentTextBlock->SetColorAndOpacity(FSlateColor(MessageBodyColor));
	ContentTextBlock->SetShadowOffset(FVector2D(1.5f, 1.5f));
	ContentTextBlock->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.92f));
	ContentTextBlock->SetAutoWrapText(true);
	if (UHorizontalBoxSlot* BodySlot = RowBox->AddChildToHorizontalBox(ContentTextBlock))
	{
		BodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		BodySlot->SetPadding(FMargin(0.0f, 3.0f, 0.0f, 3.0f));
		BodySlot->SetVerticalAlignment(VAlign_Top);
	}
}

TSharedRef<SWidget> UMNA_DefaultChatMessageEntryWidget::RebuildWidget()
{
	EnsureEntryWidgetTreeBuilt();
	TSharedRef<SWidget> BuiltWidget = Super::RebuildWidget();
	if (bHasCachedMessage) ApplyCachedMessageToWidgets();
	return BuiltWidget;
}

#undef LOCTEXT_NAMESPACE
