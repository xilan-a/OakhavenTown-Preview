// Copyright Cooker Team. All Rights Reserved.

#include "UI/MNA_LevelRuntimeWidgets.h"
#include "Actors/MNA_LevelArenaBuilder.h"
#include "Actors/MNA_LevelTestActors.h"
#include "Framework/MNA_LevelCharacter.h"
#include "Framework/MNA_LevelPlayerController.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Types/MNA_Tags.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Styling/CoreStyle.h"

// ============================================================================
// UMNA_LevelChatMessageEntryWidget
// ============================================================================

void UMNA_LevelChatMessageEntryWidget::InitializeNativeClassData()
{
	Super::InitializeNativeClassData();
	EnsureEntryWidgetTreeBuilt();
	if (bHasCachedMessage) ApplyCachedMessageToWidgets();
}

void UMNA_LevelChatMessageEntryWidget::EnsureEntryWidgetTreeBuilt()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));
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
	ContentTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.99f, 1.0f, 1.0f)));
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

TSharedRef<SWidget> UMNA_LevelChatMessageEntryWidget::RebuildWidget()
{
	EnsureEntryWidgetTreeBuilt();
	TSharedRef<SWidget> BuiltWidget = Super::RebuildWidget();
	if (bHasCachedMessage) ApplyCachedMessageToWidgets();
	return BuiltWidget;
}

// ============================================================================
// UMNA_LevelChatWidget
// ============================================================================

void UMNA_LevelChatWidget::InitializeNativeClassData()
{
	EnsureLevelChatWidgetTreeBuilt();
	Super::InitializeNativeClassData();
	RefreshChannelButtonLabel();
}

void UMNA_LevelChatWidget::NativeOnInitialized()
{
	EnsureLevelChatWidgetTreeBuilt();
	Super::NativeOnInitialized();
	RefreshChannelButtonLabel();
}

void UMNA_LevelChatWidget::EnsureLevelChatWidgetTreeBuilt()
{
	EntryWidgetClass = UMNA_LevelChatMessageEntryWidget::StaticClass();
	ActiveBorderOpacity = 0.88f;

	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));
	if (WidgetTree->RootWidget) return;

	UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ChatRootCanvas"));
	RootCanvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	WidgetTree->RootWidget = RootCanvas;

	BackgroundBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("BackgroundBorder"));
	BackgroundBorder->SetBrushColor(FLinearColor(0.02f, 0.03f, 0.07f, ActiveBorderOpacity));
	BackgroundBorder->SetPadding(FMargin(12.0f));
	BackgroundBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UCanvasPanelSlot* ChatSlot = RootCanvas->AddChildToCanvas(BackgroundBorder))
	{
		ChatSlot->SetAnchors(FAnchors(0.0f, 1.0f, 0.0f, 1.0f));
		ChatSlot->SetAlignment(FVector2D(0.0f, 1.0f));
		ChatSlot->SetPosition(FVector2D(16.0f, -16.0f));
		ChatSlot->SetSize(FVector2D(520.0f, 250.0f));
	}

	UVerticalBox* ChatVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ChatVBox"));
	BackgroundBorder->SetContent(ChatVBox);

	MessageScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("MessageScrollBox"));
	MessageScrollBox->SetRenderOpacity(1.0f);
	MessageScrollBox->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UVerticalBoxSlot* ScrollSlot = ChatVBox->AddChildToVerticalBox(MessageScrollBox))
	{
		ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ScrollSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
	}

	UHorizontalBox* InputRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("InputRow"));
	ChatVBox->AddChildToVerticalBox(InputRow);

	ChannelToggleButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ChannelToggleButton"));
	ChannelToggleButton->SetBackgroundColor(FLinearColor(0.09f, 0.22f, 0.42f, 0.98f));
	ChannelToggleLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ChannelToggleLabel"));
	ChannelToggleLabel->SetText(FText::FromString(TEXT("[世界]")));
	ChannelToggleLabel->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 13));
	ChannelToggleLabel->SetColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.99f, 1.0f, 1.0f)));
	ChannelToggleLabel->SetShadowOffset(FVector2D(1.0f, 1.0f));
	ChannelToggleLabel->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.90f));
	ChannelToggleButton->SetContent(ChannelToggleLabel);
	if (UHorizontalBoxSlot* ChanSlot = InputRow->AddChildToHorizontalBox(ChannelToggleButton))
	{
		ChanSlot->SetPadding(FMargin(0.0f, 0.0f, 8.0f, 0.0f));
		ChanSlot->SetVerticalAlignment(VAlign_Center);
	}

	ChatInputBox = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("ChatInputBox"));
	ChatInputBox->SetHintText(FText::FromString(TEXT("输入聊天内容或指令：/roll 100、/w <昵称> <内容>、/mvote <议题>、/help")));
	UMNA_ChatWidget::ApplyHighContrastEditableTextBoxStyle(ChatInputBox);
	if (UHorizontalBoxSlot* InputSlot = InputRow->AddChildToHorizontalBox(ChatInputBox))
	{
		InputSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		InputSlot->SetPadding(FMargin(0.0f, 0.0f, 8.0f, 0.0f));
		InputSlot->SetVerticalAlignment(VAlign_Center);
	}

	SendButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("SendButton"));
	SendButton->SetBackgroundColor(FLinearColor(0.12f, 0.48f, 0.86f, 0.98f));
	UTextBlock* SendLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SendLabel"));
	SendLabel->SetText(FText::FromString(TEXT("发送")));
	SendLabel->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 13));
	SendLabel->SetColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.99f, 1.0f, 1.0f)));
	SendLabel->SetShadowOffset(FVector2D(1.0f, 1.0f));
	SendLabel->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.90f));
	SendButton->SetContent(SendLabel);
	if (UHorizontalBoxSlot* SendSlot = InputRow->AddChildToHorizontalBox(SendButton))
	{
		SendSlot->SetVerticalAlignment(VAlign_Center);
	}
}

TSharedRef<SWidget> UMNA_LevelChatWidget::RebuildWidget()
{
	EnsureLevelChatWidgetTreeBuilt();
	return Super::RebuildWidget();
}

void UMNA_LevelChatWidget::NativeConstruct()
{
	Super::NativeConstruct();
	UMNA_ChatWidget::ApplyHighContrastEditableTextBoxStyle(ChatInputBox);

	if (ChannelToggleButton)
	{
		ChannelToggleButton->OnClicked.RemoveDynamic(this, &UMNA_LevelChatWidget::HandleChannelToggleClicked);
		ChannelToggleButton->OnClicked.AddDynamic(this, &UMNA_LevelChatWidget::HandleChannelToggleClicked);
		ChannelToggleButton->SetVisibility(IsChatInputOpen() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (BackgroundBorder)
	{
		BackgroundBorder->SetVisibility(IsChatInputOpen() ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::HitTestInvisible);
	}
	RefreshChannelButtonLabel();
}

void UMNA_LevelChatWidget::NativeDestruct()
{
	if (ChannelToggleButton)
	{
		ChannelToggleButton->OnClicked.RemoveDynamic(this, &UMNA_LevelChatWidget::HandleChannelToggleClicked);
	}
	Super::NativeDestruct();
}

void UMNA_LevelChatWidget::OnChatInputOpenChanged(bool bInIsOpen)
{
	if (BackgroundBorder)
	{
		BackgroundBorder->SetVisibility(bInIsOpen ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::HitTestInvisible);
	}
	if (!ChannelToggleButton) return;
	ChannelToggleButton->SetVisibility(bInIsOpen ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (bInIsOpen) RefreshChannelButtonLabel();
}

void UMNA_LevelChatWidget::HandleChannelToggleClicked()
{
	const FGameplayTag Current = GetActiveChannelTag();
	const FGameplayTag Next = (Current == MNA_Tags::Chat_Channel_Party)
		? FGameplayTag(MNA_Tags::Chat_Channel_Global)
		: FGameplayTag(MNA_Tags::Chat_Channel_Party);
	SetActiveChannelTag(Next);
	RefreshChannelButtonLabel();
	if (ChatInputBox && IsChatInputOpen()) ChatInputBox->SetKeyboardFocus();
}

void UMNA_LevelChatWidget::RefreshChannelButtonLabel()
{
	if (!ChannelToggleLabel) return;
	const bool bIsParty = (GetActiveChannelTag() == MNA_Tags::Chat_Channel_Party);
	ChannelToggleLabel->SetText(FText::FromString(bIsParty ? TEXT("[队伍]") : TEXT("[世界]")));
	ChannelToggleLabel->SetColorAndOpacity(FSlateColor(
		bIsParty ? FLinearColor(0.65f, 1.0f, 0.80f, 1.0f) : FLinearColor(0.98f, 0.99f, 1.0f, 1.0f)));
	if (ChannelToggleButton)
	{
		ChannelToggleButton->SetBackgroundColor(bIsParty
			? FLinearColor(0.10f, 0.38f, 0.24f, 0.98f)
			: FLinearColor(0.09f, 0.22f, 0.42f, 0.98f));
	}
}

// ============================================================================
// UMNA_LevelHUDWidget
// ============================================================================

void UMNA_LevelHUDWidget::InitializeNativeClassData()
{
	EnsureHUDWidgetTreeBuilt();
	Super::InitializeNativeClassData();
}

void UMNA_LevelHUDWidget::EnsureHUDWidgetTreeBuilt()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));
	if (WidgetTree->RootWidget) return;

	// Non-interactive HUD root must be HitTestInvisible so it never steals clicks from Lobby/Admin/Chat panels
	UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("HUDRootCanvas"));
	RootCanvas->SetVisibility(ESlateVisibility::HitTestInvisible);
	WidgetTree->RootWidget = RootCanvas;

	// 1. Top-Left 【当前站点实操指引卡】 (narrow-screen safe width for 720p & multi-PIE split windows)
	GuideCardBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("GuideCardBorder"));
	GuideCardBorder->SetBrushColor(FLinearColor(0.02f, 0.05f, 0.11f, 0.86f));
	GuideCardBorder->SetPadding(FMargin(14.0f, 10.0f));
	GuideCardBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UCanvasPanelSlot* LeftSlot = RootCanvas->AddChildToCanvas(GuideCardBorder))
	{
		LeftSlot->SetAnchors(FAnchors(0.0f, 0.0f, 0.0f, 0.0f));
		LeftSlot->SetPosition(FVector2D(14.0f, 14.0f));
		LeftSlot->SetAutoSize(true);
	}

	UVerticalBox* LeftBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("LeftBox"));
	GuideCardBorder->SetContent(LeftBox);

	StationGuideTitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("StationGuideTitleText"));
	StationGuideTitleText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 15));
	StationGuideTitleText->SetColorAndOpacity(FSlateColor(FLinearColor(0.35f, 0.90f, 1.0f, 1.0f)));
	StationGuideTitleText->SetAutoWrapText(true);
	StationGuideTitleText->SetWrapTextAt(420.0f);
	if (UVerticalBoxSlot* TitleSlot = LeftBox->AddChildToVerticalBox(StationGuideTitleText))
	{
		TitleSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 5.0f));
	}

	StationGuideBodyText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("StationGuideBodyText"));
	StationGuideBodyText->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 13));
	StationGuideBodyText->SetColorAndOpacity(FSlateColor(FLinearColor(0.95f, 0.98f, 1.0f, 1.0f)));
	StationGuideBodyText->SetAutoWrapText(true);
	StationGuideBodyText->SetWrapTextAt(420.0f);
	if (UVerticalBoxSlot* BodySlot = LeftBox->AddChildToVerticalBox(StationGuideBodyText))
	{
		BodySlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 6.0f));
	}

	WindowStatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("WindowStatusText"));
	WindowStatusText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 12));
	WindowStatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.45f, 1.0f, 0.72f, 1.0f)));
	WindowStatusText->SetAutoWrapText(true);
	WindowStatusText->SetWrapTextAt(420.0f);
	LeftBox->AddChildToVerticalBox(WindowStatusText);

	// 2. Top-Right Compact Hotkey Reference Bar (offset below UMNA_NetHealthWidget so weak-net alerts never overlap)
	UBorder* RightCard = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("RightCard"));
	RightCard->SetBrushColor(FLinearColor(0.02f, 0.05f, 0.11f, 0.84f));
	RightCard->SetPadding(FMargin(12.0f, 8.0f));
	RightCard->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UCanvasPanelSlot* RightSlot = RootCanvas->AddChildToCanvas(RightCard))
	{
		RightSlot->SetAnchors(FAnchors(1.0f, 0.0f, 1.0f, 0.0f));
		RightSlot->SetAlignment(FVector2D(1.0f, 0.0f));
		RightSlot->SetPosition(FVector2D(-14.0f, 108.0f));
		RightSlot->SetAutoSize(true);
	}

	HotkeyGuideText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("HotkeyGuideText"));
	HotkeyGuideText->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 12));
	HotkeyGuideText->SetColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.92f, 0.65f, 1.0f)));
	HotkeyGuideText->SetAutoWrapText(true);
	HotkeyGuideText->SetWrapTextAt(360.0f);
	RightCard->SetContent(HotkeyGuideText);

	// 3. Prominent Top-Center Disconnected Standalone Banner (`按 [F6] 一键重连`)
	DisconnectedBannerBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DisconnectedBannerBorder"));
	DisconnectedBannerBorder->SetBrushColor(FLinearColor(0.58f, 0.14f, 0.06f, 0.96f));
	DisconnectedBannerBorder->SetPadding(FMargin(16.0f, 10.0f));
	DisconnectedBannerBorder->SetVisibility(ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* DisconnSlot = RootCanvas->AddChildToCanvas(DisconnectedBannerBorder))
	{
		DisconnSlot->SetAnchors(FAnchors(0.5f, 0.0f, 0.5f, 0.0f));
		DisconnSlot->SetAlignment(FVector2D(0.5f, 0.0f));
		DisconnSlot->SetPosition(FVector2D(0.0f, 14.0f));
		DisconnSlot->SetAutoSize(true);
	}

	DisconnectedBannerText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("DisconnectedBannerText"));
	DisconnectedBannerText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 14));
	DisconnectedBannerText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.95f, 0.45f, 1.0f)));
	DisconnectedBannerText->SetJustification(ETextJustify::Center);
	DisconnectedBannerText->SetAutoWrapText(true);
	DisconnectedBannerText->SetWrapTextAt(420.0f);
	DisconnectedBannerBorder->SetContent(DisconnectedBannerText);

	// 4. Upper-Center Non-Mandatory Standard Timed Vote Banner (collapsed during Mandatory Pause Vote)
	VoteBannerBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("VoteBannerBorder"));
	VoteBannerBorder->SetBrushColor(FLinearColor(0.16f, 0.10f, 0.34f, 0.94f));
	VoteBannerBorder->SetPadding(FMargin(16.0f, 8.0f));
	VoteBannerBorder->SetVisibility(ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* VoteSlot = RootCanvas->AddChildToCanvas(VoteBannerBorder))
	{
		VoteSlot->SetAnchors(FAnchors(0.5f, 0.0f, 0.5f, 0.0f));
		VoteSlot->SetAlignment(FVector2D(0.5f, 0.0f));
		VoteSlot->SetPosition(FVector2D(0.0f, 14.0f));
		VoteSlot->SetAutoSize(true);
	}

	VoteBannerText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("VoteBannerText"));
	VoteBannerText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 13));
	VoteBannerText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.92f, 0.45f, 1.0f)));
	VoteBannerText->SetJustification(ETextJustify::Center);
	VoteBannerText->SetAutoWrapText(true);
	VoteBannerText->SetWrapTextAt(420.0f);
	VoteBannerBorder->SetContent(VoteBannerText);

	// 5. Bottom-Right Console Interaction Prompt + Action Feedback (cleanly separated from Bottom-Left Chat & Crosshair)
	InteractPromptBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("InteractPromptBorder"));
	InteractPromptBorder->SetBrushColor(FLinearColor(0.02f, 0.06f, 0.12f, 0.86f));
	InteractPromptBorder->SetPadding(FMargin(14.0f, 10.0f));
	InteractPromptBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (UCanvasPanelSlot* PromptSlot = RootCanvas->AddChildToCanvas(InteractPromptBorder))
	{
		PromptSlot->SetAnchors(FAnchors(1.0f, 1.0f, 1.0f, 1.0f));
		PromptSlot->SetAlignment(FVector2D(1.0f, 1.0f));
		PromptSlot->SetPosition(FVector2D(-16.0f, -16.0f));
		PromptSlot->SetAutoSize(true);
	}

	UVerticalBox* BottomBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("BottomBox"));
	InteractPromptBorder->SetContent(BottomBox);

	InteractPromptText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("InteractPromptText"));
	InteractPromptText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 14));
	InteractPromptText->SetColorAndOpacity(FSlateColor(FLinearColor(0.40f, 1.0f, 0.65f, 1.0f)));
	InteractPromptText->SetJustification(ETextJustify::Left);
	InteractPromptText->SetAutoWrapText(true);
	InteractPromptText->SetWrapTextAt(480.0f);
	BottomBox->AddChildToVerticalBox(InteractPromptText);

	LastReportText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("LastReportText"));
	LastReportText->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 12));
	LastReportText->SetColorAndOpacity(FSlateColor(FLinearColor(0.86f, 0.94f, 1.0f, 1.0f)));
	LastReportText->SetJustification(ETextJustify::Left);
	LastReportText->SetAutoWrapText(true);
	LastReportText->SetWrapTextAt(480.0f);
	if (UVerticalBoxSlot* ReportSlot = BottomBox->AddChildToVerticalBox(LastReportText))
	{
		ReportSlot->SetPadding(FMargin(0.0f, 4.0f, 0.0f, 0.0f));
	}

	ApplyStaticHotkeyGuideText();
}

void UMNA_LevelHUDWidget::ApplyStaticHotkeyGuideText()
{
	if (!HotkeyGuideText) return;
	HotkeyGuideText->SetText(FText::FromString(
		TEXT("【核心操作快捷键】\n")
		TEXT("[E] 交互控制台 / 观战下一队友  [C] 参数与跳站中心\n")
		TEXT("[H] 房主最高权限面板  [L] 准备大厅  [Tab] 计分板\n")
		TEXT("[V] 长按 5 扇区标点轮盘  [1~5] 切类型 + [G] 放置\n")
		TEXT("[B] 多人观战 ([Q/E] 切视角)  [R] 准备 [K] 暂离\n")
		TEXT("[Enter] 聊天 (/netsim 弱网)  [F8/F9] 投票  [F6] 重连")));
}

TSharedRef<SWidget> UMNA_LevelHUDWidget::RebuildWidget()
{
	EnsureHUDWidgetTreeBuilt();
	return Super::RebuildWidget();
}

void UMNA_LevelHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::HitTestInvisible);
	ApplyStaticHotkeyGuideText();
	RefreshHUDTelemetry();
}

void UMNA_LevelHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	RefreshAccumulator += InDeltaTime;
	if (RefreshAccumulator >= 0.15f)
	{
		RefreshAccumulator = 0.0f;
		RefreshHUDTelemetry();
	}
}

FString UMNA_LevelHUDWidget::GetCurrentStationTitleText() const
{
	return StationGuideTitleText ? StationGuideTitleText->GetText().ToString() : FString();
}

FString UMNA_LevelHUDWidget::GetCurrentStationGuideText() const
{
	return StationGuideBodyText ? StationGuideBodyText->GetText().ToString() : FString();
}

FString UMNA_LevelHUDWidget::GetDisplayedWindowStatusText() const
{
	return WindowStatusText ? WindowStatusText->GetText().ToString() : FString();
}

bool UMNA_LevelHUDWidget::IsDisconnectedBannerVisible() const
{
	return DisconnectedBannerBorder && DisconnectedBannerBorder->GetVisibility() != ESlateVisibility::Collapsed;
}

FString UMNA_LevelHUDWidget::GetFallbackStationTitle(int32 StationIndex)
{
	const TArray<FMNA_ShowcaseZoneDescriptor>& DefaultZones = AMNA_LevelArenaBuilder::GetDefaultZoneDescriptors();
	const int32 ClampedIdx = FMath::Clamp(StationIndex, 0, FMath::Max(0, DefaultZones.Num() - 1));
	return DefaultZones.IsValidIndex(ClampedIdx) ? DefaultZones[ClampedIdx].ZoneTitle : FString();
}

FString UMNA_LevelHUDWidget::GetFallbackStationGuide(int32 StationIndex)
{
	const TArray<FMNA_ShowcaseZoneDescriptor>& DefaultZones = AMNA_LevelArenaBuilder::GetDefaultZoneDescriptors();
	const int32 ClampedIdx = FMath::Clamp(StationIndex, 0, FMath::Max(0, DefaultZones.Num() - 1));
	return DefaultZones.IsValidIndex(ClampedIdx) ? DefaultZones[ClampedIdx].HudStepGuide : FString();
}

void UMNA_LevelHUDWidget::RefreshHUDTelemetry()
{
	AMNA_LevelPlayerController* PC = Cast<AMNA_LevelPlayerController>(GetOwningPlayer());
	AMNA_LevelCharacter* Char = PC ? Cast<AMNA_LevelCharacter>(PC->GetPawn()) : nullptr;

	AMNA_LevelArenaBuilder* Builder = PC ? PC->GetCachedArenaBuilder() : nullptr;
	if (!Builder)
	{
		if (!CachedArenaBuilder.IsValid()) CachedArenaBuilder = AMNA_LevelArenaBuilder::Get(this);
		Builder = CachedArenaBuilder.Get();
	}

	if (!CachedLobbyState.IsValid()) CachedLobbyState = UMNA_LobbyStateComponent::Get(this);
	UMNA_LobbyStateComponent* LobbyState = CachedLobbyState.Get();

	APlayerState* PS = PC ? PC->PlayerState : nullptr;
	const UMNA_LobbyPlayerComponent* LP = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS);
	const bool bIsSpectating = (LP && LP->IsSpectating());
	const bool bWaitingDeploy = (LP && LP->IsWaitingForLateJoinDeploy());

	// Resolve world position from owned Pawn, or from ViewTarget while spectating so HUD reflects the watched station
	FVector RefWorldLoc = FVector::ZeroVector;
	if (Char)
	{
		RefWorldLoc = Char->GetActorLocation();
	}
	else if (PC)
	{
		if (const AActor* ViewTarget = PC->GetViewTarget())
		{
			RefWorldLoc = ViewTarget->GetActorLocation();
		}
		else
		{
			RefWorldLoc = PC->GetFocalLocation();
		}
	}

	int32 StationIdx = (RefWorldLoc.X < -900.0f)
		? (5 + FMath::Clamp(FMath::RoundToInt(-RefWorldLoc.X / 1800.0f), 1, 4))
		: FMath::Clamp(FMath::RoundToInt(RefWorldLoc.X / 1800.0f), 0, 5);
	FString StationTitle = GetFallbackStationTitle(StationIdx);
	FString StationGuide = GetFallbackStationGuide(StationIdx);
	FLinearColor StationAccent(0.35f, 0.90f, 1.0f, 1.0f);

	if (Builder)
	{
		if (Char || PC) StationIdx = Builder->ResolveNearestZoneIndex(RefWorldLoc);
		const TArray<FMNA_ShowcaseZoneDescriptor>& Zones = Builder->GetZoneDescriptors();
		if (Zones.IsValidIndex(StationIdx))
		{
			StationTitle = Zones[StationIdx].ZoneTitle;
			if (!Zones[StationIdx].HudStepGuide.IsEmpty()) StationGuide = Zones[StationIdx].HudStepGuide;
			StationAccent = Zones[StationIdx].AccentColor;
		}
	}

	// 1. Top-Left 【当前站点实操指引卡】 (dirty-checked)
	const FString FormattedTitle = bIsSpectating
		? FString::Printf(TEXT("【观战视角所在站点】%s"), *StationTitle)
		: FString::Printf(TEXT("【当前站点实操指引】%s"), *StationTitle);
	if (StationGuideTitleText)
	{
		if (FormattedTitle != LastRenderedStationTitle)
		{
			LastRenderedStationTitle = FormattedTitle;
			StationGuideTitleText->SetText(FText::FromString(FormattedTitle));
		}
		const FLinearColor TargetAccent = FLinearColor::LerpUsingHSV(StationAccent, FLinearColor::White, 0.25f);
		if (!TargetAccent.Equals(LastRenderedStationAccent, 0.001f))
		{
			LastRenderedStationAccent = TargetAccent;
			StationGuideTitleText->SetColorAndOpacity(FSlateColor(TargetAccent));
		}
	}

	const FString FormattedGuide = FString::Printf(TEXT("你现在该怎么做：\n%s"), *StationGuide);
	if (StationGuideBodyText && FormattedGuide != LastRenderedStationGuide)
	{
		LastRenderedStationGuide = FormattedGuide;
		StationGuideBodyText->SetText(FText::FromString(FormattedGuide));
	}

	const bool bIsDisconnectedWindow = (PC && PC->IsInDisconnectedStandaloneState());
	const bool bMandatoryPauseActive = (LobbyState && LobbyState->IsMandatoryVoteActive());
	const FString SavedEndpointStr = PC ? PC->FormatSavedServerEndpoint() : TEXT("127.0.0.1:7777");

	if (WindowStatusText)
	{
		const UMNA_PlayerIdentityComponent* IdComp = PS ? UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PS) : nullptr;
		const FString Nickname = (IdComp && !IdComp->GetVerifiedNickname().IsEmpty())
			? IdComp->GetVerifiedNickname()
			: (PS ? PS->GetPlayerName() : UMNA_IdentityLibrary::GetContextualClientNickname(this));

		FString RoleDesc;
		if (bIsDisconnectedWindow)
		{
			RoleDesc = FString::Printf(TEXT("[已断线独立窗口 — 按 F6 重连 %s]"), *SavedEndpointStr);
		}
		else if (PC && PC->HasAuthority())
		{
			const bool bIsHost = (!LobbyState || !PS || LobbyState->IsPlayerLobbyHost(PS));
			RoleDesc = bIsHost ? TEXT("[房主服务器窗口]") : TEXT("[监听服务器窗口]");
		}
		else
		{
			const bool bIsHost = (LobbyState && PS && LobbyState->IsPlayerLobbyHost(PS));
			RoleDesc = bIsHost ? TEXT("[客户端窗口 · 当前房主]") : TEXT("[客户端窗口]");
		}

		const bool bReady = LP ? LP->IsLobbyReady() : false;
		const bool bAFK = LP ? LP->IsPlayerAFK() : false;

		FString StateSuffix;
		if (bWaitingDeploy) StateSuffix = TEXT(" · 观战待部署");
		else if (bIsSpectating) StateSuffix = TEXT(" · 观战中");
		else if (bAFK) StateSuffix = TEXT(" · 暂离中");

		const int32 OnlineCount = (GetWorld() && GetWorld()->GetGameState()) ? GetWorld()->GetGameState()->PlayerArray.Num() : 1;
		const int32 GraceCount = LobbyState ? LobbyState->GetDisconnectedPawnRecords().Num() : 0;
		const int32 CountdownSec = LobbyState ? LobbyState->GetRemainingCountdownSeconds() : 0;

		const EMNA_PingType SelectedPing = PC ? PC->GetSelectedPingType() : EMNA_PingType::Location;
		FString LiveTail = FString::Printf(
			TEXT("当前窗口：%s  |  昵称：%s (%s%s)\n房间在线：%d 人  |  断线保留角色：%d 个"),
			*RoleDesc,
			*Nickname,
			bReady ? TEXT("已准备") : TEXT("未准备"),
			*StateSuffix,
			OnlineCount,
			GraceCount);
		if (CountdownSec > 0)
		{
			LiveTail += FString::Printf(TEXT("  |  开局倒计时：%d 秒"), CountdownSec);
		}
		LiveTail += FString::Printf(
			TEXT("\n当前标点类型：[1~5 切换] %s（对准目标按 [G] 放置）"),
			*AMNA_LevelPlayerController::GetNumberedPingTypeBadge(SelectedPing));

		if (LiveTail != LastRenderedWindowStatus)
		{
			LastRenderedWindowStatus = LiveTail;
			WindowStatusText->SetText(FText::FromString(LiveTail));
		}

		const FLinearColor StatusColor = bIsDisconnectedWindow
			? FLinearColor(1.0f, 0.85f, 0.35f, 1.0f)
			: (bIsSpectating ? FLinearColor(0.55f, 0.82f, 1.0f, 1.0f) : FLinearColor(0.45f, 1.0f, 0.72f, 1.0f));
		if (!StatusColor.Equals(LastRenderedWindowStatusColor, 0.001f))
		{
			LastRenderedWindowStatusColor = StatusColor;
			WindowStatusText->SetColorAndOpacity(FSlateColor(StatusColor));
		}
	}

	// 2. Top-Center Disconnected Standalone Banner
	if (DisconnectedBannerBorder && DisconnectedBannerText)
	{
		if (bIsDisconnectedWindow && !bMandatoryPauseActive)
		{
			if (DisconnectedBannerBorder->GetVisibility() != ESlateVisibility::HitTestInvisible)
			{
				DisconnectedBannerBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
			}
			const FString DisconnStr = FString::Printf(
				TEXT("【当前窗口已断开联机】请先看窗口 1 确认角色保留在站台 -> 按 [F6] 一键重连 (%s)！"),
				*SavedEndpointStr);
			if (DisconnStr != LastRenderedDisconnectedText)
			{
				LastRenderedDisconnectedText = DisconnStr;
				DisconnectedBannerText->SetText(FText::FromString(DisconnStr));
			}
		}
		else if (DisconnectedBannerBorder->GetVisibility() != ESlateVisibility::Collapsed)
		{
			DisconnectedBannerBorder->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	// 3. Upper-Center Standard Timed Vote Banner
	if (VoteBannerBorder && VoteBannerText)
	{
		if (!bIsDisconnectedWindow && LobbyState && LobbyState->IsVoteInProgress() && !bMandatoryPauseActive)
		{
			const FMNA_VoteSessionState& V = LobbyState->GetActiveVoteSession();
			const int32 LiveVoteRem = LobbyState->GetVoteRemainingSeconds();
			if (VoteBannerBorder->GetVisibility() != ESlateVisibility::HitTestInvisible)
			{
				VoteBannerBorder->SetVisibility(ESlateVisibility::HitTestInvisible);
			}
			const FString VoteStr = FString::Printf(
				TEXT("【常规限时投票进行中】%s  |  赞成: %d  反对: %d  (需 %d 人)  |  剩余 %d 秒 — [F8] 赞成 / [F9] 反对"),
				*V.TopicTitle, V.YesVoterIds.Num(), V.NoVoterIds.Num(), V.RequiredVoterCount, LiveVoteRem);
			if (VoteStr != LastRenderedVoteText)
			{
				LastRenderedVoteText = VoteStr;
				VoteBannerText->SetText(FText::FromString(VoteStr));
			}
		}
		else if (VoteBannerBorder->GetVisibility() != ESlateVisibility::Collapsed)
		{
			VoteBannerBorder->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	// 4. Bottom-Right Console / Spectator Interaction Prompt & Action Feedback (HitTestInvisible)
	if (InteractPromptBorder)
	{
		const ESlateVisibility DesiredVis = bMandatoryPauseActive ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible;
		if (InteractPromptBorder->GetVisibility() != DesiredVis)
		{
			InteractPromptBorder->SetVisibility(DesiredVis);
		}
	}

	if (InteractPromptText)
	{
		FString PromptStr;
		if (bIsDisconnectedWindow)
		{
			PromptStr = FString::Printf(TEXT(">>> 当前窗口已断线！请按 [F6] 重连服务器 (%s) <<<"), *SavedEndpointStr);
		}
		else if (bWaitingDeploy)
		{
			const FString TargetNick = LP && !LP->GetSpectatedTargetNickname().IsEmpty()
				? LP->GetSpectatedTargetNickname()
				: TEXT("队友");
			PromptStr = FString::Printf(
				TEXT(">>> 【观战待部署 · 观看：%s】按 [Q] / [E] 切队友视角 | 等待房主一键部署上场 <<<"),
				*TargetNick);
		}
		else if (bIsSpectating)
		{
			const FString TargetNick = LP && !LP->GetSpectatedTargetNickname().IsEmpty()
				? LP->GetSpectatedTargetNickname()
				: TEXT("队友");
			PromptStr = FString::Printf(
				TEXT(">>> 【多人观战模式 · 观看：%s】按 [Q] 上一位 / [E] 下一位 | 按 [B] 返回赛场 <<<"),
				*TargetNick);
		}
		else
		{
			PromptStr = TEXT("走近控制台按 [E] 操作  |  前方 (+X) 第 1~5 站  |  身后 (-X) 后 1~后 4 专站");
			if (Char)
			{
				if (AMNA_LevelActionConsole* Console = Cast<AMNA_LevelActionConsole>(Char->FindFocusedInteractActor(420.0f)))
				{
					PromptStr = FString::Printf(TEXT(">>> 按 [E] 键：%s — %s <<<"),
						*Console->GetConsoleTitle(), *Console->GetConsoleDescription());
				}
			}
		}

		if (PromptStr != LastRenderedInteractPrompt)
		{
			LastRenderedInteractPrompt = PromptStr;
			InteractPromptText->SetText(FText::FromString(PromptStr));
		}
	}

	if (LastReportText && PC)
	{
		const FString& FeedbackStr = PC->GetLastActionFeedback();
		if (FeedbackStr != LastRenderedReportText)
		{
			LastRenderedReportText = FeedbackStr;
			LastReportText->SetText(FText::FromString(FeedbackStr));
		}
	}
}
