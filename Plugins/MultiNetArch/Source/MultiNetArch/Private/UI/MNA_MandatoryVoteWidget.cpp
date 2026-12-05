// Copyright Cooker Team. All Rights Reserved.

#include "UI/MNA_MandatoryVoteWidget.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Border.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/Button.h"
#include "Components/Spacer.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Styling/CoreStyle.h"
#include "Brushes/SlateRoundedBoxBrush.h"

#define LOCTEXT_NAMESPACE "MNA_MandatoryVoteWidget"

UMNA_MandatoryVoteWidget::UMNA_MandatoryVoteWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsFocusable(true);
	CachedDisplayedTopicText = LOCTEXT("DefaultVoteTopic", "是否同意执行当前团队决策？").ToString();
	CachedDisplayedProgressText = LOCTEXT("DefaultVoteProgress", "当前投票进度：已投 0 / 1 人  |  赞成 0  ·  反对 0").ToString();
}

void UMNA_MandatoryVoteWidget::InitializeNativeClassData()
{
	Super::InitializeNativeClassData();
	SetIsFocusable(true);
}

void UMNA_MandatoryVoteWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	EnsureWidgetHierarchyBuilt();
}

TSharedRef<SWidget> UMNA_MandatoryVoteWidget::RebuildWidget()
{
	EnsureWidgetHierarchyBuilt();
	TSharedRef<SWidget> Rebuilt = Super::RebuildWidget();
	RefreshVoteDisplay();
	return Rebuilt;
}

void UMNA_MandatoryVoteWidget::NativeConstruct()
{
	Super::NativeConstruct();

	EnsureWidgetHierarchyBuilt();

	if (!bCardContentExtended && CustomExtensionBox)
	{
		bCardContentExtended = true;
		ExtendCardContent(CustomExtensionBox);
	}

	if (ApproveButton)
	{
		ApproveButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleApproveButtonClicked);
		ApproveButton->OnClicked.AddDynamic(this, &ThisClass::HandleApproveButtonClicked);
	}
	if (RejectButton)
	{
		RejectButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleRejectButtonClicked);
		RejectButton->OnClicked.AddDynamic(this, &ThisClass::HandleRejectButtonClicked);
	}

	TryBindLobbyStateDelegates();
	RefreshVoteDisplay();

	UnregisterRefreshActiveTimer();
	if (TSharedPtr<SWidget> CachedSlate = GetCachedWidget())
	{
		ActiveRefreshTimerHandle = CachedSlate->RegisterActiveTimer(
			0.2f,
			FWidgetActiveTimerDelegate::CreateUObject(this, &ThisClass::HandleActiveRefreshTimer));
	}
}

void UMNA_MandatoryVoteWidget::NativeDestruct()
{
	UnregisterRefreshActiveTimer();
	UnbindLobbyStateDelegates();
	if (ApproveButton) ApproveButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleApproveButtonClicked);
	if (RejectButton) RejectButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleRejectButtonClicked);
	PendingSubmittedVoteId = 0;
	Super::NativeDestruct();
}

void UMNA_MandatoryVoteWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	UnregisterRefreshActiveTimer();
	Super::ReleaseSlateResources(bReleaseChildren);
}

void UMNA_MandatoryVoteWidget::UnregisterRefreshActiveTimer()
{
	if (ActiveRefreshTimerHandle.IsValid())
	{
		if (TSharedPtr<SWidget> CachedSlate = GetCachedWidget())
		{
			CachedSlate->UnRegisterActiveTimer(ActiveRefreshTimerHandle.ToSharedRef());
		}
		ActiveRefreshTimerHandle.Reset();
	}
}

EActiveTimerReturnType UMNA_MandatoryVoteWidget::HandleActiveRefreshTimer(double InCurrentTime, float InDeltaTime)
{
	if (!BoundLobbyState.IsValid()) TryBindLobbyStateDelegates();
	RefreshVoteDisplay();
	return EActiveTimerReturnType::Continue;
}

bool UMNA_MandatoryVoteWidget::IsAllowedNavigationOrConfirmKey(const FKey& Key)
{
	return Key == EKeys::Up ||
		Key == EKeys::Down ||
		Key == EKeys::Left ||
		Key == EKeys::Right ||
		Key == EKeys::Enter ||
		Key == EKeys::SpaceBar ||
		Key == EKeys::Gamepad_DPad_Up ||
		Key == EKeys::Gamepad_DPad_Down ||
		Key == EKeys::Gamepad_DPad_Left ||
		Key == EKeys::Gamepad_DPad_Right ||
		Key == EKeys::Gamepad_LeftStick_Up ||
		Key == EKeys::Gamepad_LeftStick_Down ||
		Key == EKeys::Gamepad_LeftStick_Left ||
		Key == EKeys::Gamepad_LeftStick_Right ||
		Key == EKeys::Gamepad_FaceButton_Bottom;
}

FReply UMNA_MandatoryVoteWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (IsAllowedNavigationOrConfirmKey(InKeyEvent.GetKey()))
	{
		return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
	}
	// Block Escape, Tab, gameplay hotkeys, and gamepad cancel/menu bypass inputs
	return FReply::Handled();
}

FReply UMNA_MandatoryVoteWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (IsAllowedNavigationOrConfirmKey(InKeyEvent.GetKey()))
	{
		return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
	}
	return FReply::Handled();
}

FReply UMNA_MandatoryVoteWidget::NativeOnKeyUp(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (IsAllowedNavigationOrConfirmKey(InKeyEvent.GetKey()))
	{
		return Super::NativeOnKeyUp(InGeometry, InKeyEvent);
	}
	return FReply::Handled();
}

FReply UMNA_MandatoryVoteWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return FReply::Handled();
}

FReply UMNA_MandatoryVoteWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return FReply::Handled();
}

FReply UMNA_MandatoryVoteWidget::NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return FReply::Handled();
}

FReply UMNA_MandatoryVoteWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return FReply::Handled();
}

void UMNA_MandatoryVoteWidget::EnsureWidgetHierarchyBuilt()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("MNA_MandatoryVoteWidgetTree"));
	if (WidgetTree->RootWidget) return;

	SetVisibility(ESlateVisibility::Visible);

	UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("ModalRootCanvas"));
	RootCanvas->SetVisibility(ESlateVisibility::Visible);
	WidgetTree->RootWidget = RootCanvas;

	BackdropBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("BackdropBorder"));
	BackdropBorder->SetBrushColor(FLinearColor(0.015f, 0.018f, 0.022f, 0.86f));
	BackdropBorder->SetVisibility(ESlateVisibility::Visible);
	if (UCanvasPanelSlot* BackdropSlot = RootCanvas->AddChildToCanvas(BackdropBorder))
	{
		BackdropSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
		BackdropSlot->SetOffsets(FMargin(0.0f));
	}

	UBorder* CardOuterBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("CardOuterBorder"));
	CardOuterBorder->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.038f, 0.043f, 0.052f, 0.98f),
		10.0f,
		FLinearColor(0.76f, 0.59f, 0.28f, 0.92f),
		2.0f));
	CardOuterBorder->SetPadding(FMargin(2.0f));
	CardOuterBorder->SetVisibility(ESlateVisibility::Visible);
	if (UCanvasPanelSlot* CardSlot = RootCanvas->AddChildToCanvas(CardOuterBorder))
	{
		CardSlot->SetAnchors(FAnchors(0.5f, 0.5f, 0.5f, 0.5f));
		CardSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		CardSlot->SetPosition(FVector2D(0.0f, 0.0f));
		CardSlot->SetSize(FVector2D(780.0f, 520.0f));
		CardSlot->SetAutoSize(true);
	}

	UBorder* CardInnerBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("CardInnerBorder"));
	CardInnerBorder->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.038f, 0.043f, 0.052f, 0.98f),
		8.0f));
	CardInnerBorder->SetPadding(FMargin(36.0f, 30.0f));
	CardOuterBorder->SetContent(CardInnerBorder);

	CardVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("CardVBox"));
	CardInnerBorder->SetContent(CardVBox);

	UBorder* WarningBanner = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("WarningBanner"));
	WarningBanner->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.18f, 0.13f, 0.04f, 0.95f),
		6.0f,
		FLinearColor(0.76f, 0.59f, 0.28f, 0.65f),
		1.0f));
	WarningBanner->SetPadding(FMargin(16.0f, 10.0f));
	if (UVerticalBoxSlot* BannerSlot = CardVBox->AddChildToVerticalBox(WarningBanner))
	{
		BannerSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 18.0f));
	}

	WarningBadgeText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("WarningBadgeText"));
	WarningBadgeText->SetText(LOCTEXT("WarningPausedDefault", "[暂停] 世界时间已暂停 · 强制全员表决（无时间限制，完成投票前无法继续）"));
	WarningBadgeText->SetColorAndOpacity(FSlateColor(FLinearColor(0.96f, 0.82f, 0.44f, 1.0f)));
	WarningBadgeText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 15));
	WarningBadgeText->SetAutoWrapText(true);
	WarningBanner->SetContent(WarningBadgeText);

	TopicTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TopicTextBlock"));
	TopicTextBlock->SetText(FText::FromString(CachedDisplayedTopicText));
	TopicTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(0.96f, 0.94f, 0.90f, 1.0f)));
	TopicTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 24));
	TopicTextBlock->SetAutoWrapText(true);
	if (UVerticalBoxSlot* TopicSlot = CardVBox->AddChildToVerticalBox(TopicTextBlock))
	{
		TopicSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 10.0f));
	}

	InitiatorTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("InitiatorTextBlock"));
	InitiatorTextBlock->SetText(LOCTEXT("InitiatorSystemDefault", "发起人：系统"));
	InitiatorTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(0.76f, 0.76f, 0.74f, 1.0f)));
	InitiatorTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 15));
	if (UVerticalBoxSlot* InitSlot = CardVBox->AddChildToVerticalBox(InitiatorTextBlock))
	{
		InitSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 6.0f));
	}

	RuleTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("RuleTextBlock"));
	RuleTextBlock->SetText(LOCTEXT("RuleUnanimous", "表决规则：全员一致同意方可继续（1 票反对即否决）"));
	RuleTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(0.94f, 0.80f, 0.46f, 1.0f)));
	RuleTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 15));
	if (UVerticalBoxSlot* RuleSlot = CardVBox->AddChildToVerticalBox(RuleTextBlock))
	{
		RuleSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 16.0f));
	}

	ProgressTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ProgressTextBlock"));
	ProgressTextBlock->SetText(FText::FromString(CachedDisplayedProgressText));
	ProgressTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(0.96f, 0.90f, 0.68f, 1.0f)));
	ProgressTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 18));
	if (UVerticalBoxSlot* ProgSlot = CardVBox->AddChildToVerticalBox(ProgressTextBlock))
	{
		ProgSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 12.0f));
	}

	UBorder* ListContainerBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ListContainerBorder"));
	ListContainerBorder->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.052f, 0.058f, 0.068f, 0.94f),
		6.0f,
		FLinearColor(0.32f, 0.34f, 0.38f, 0.50f),
		1.0f));
	ListContainerBorder->SetPadding(FMargin(16.0f, 12.0f));
	if (UVerticalBoxSlot* ListBorderSlot = CardVBox->AddChildToVerticalBox(ListContainerBorder))
	{
		ListBorderSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 18.0f));
	}

	USizeBox* ListSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ListSizeBox"));
	ListSizeBox->SetMinDesiredWidth(680.0f);
	ListSizeBox->SetMaxDesiredHeight(220.0f);
	ListContainerBorder->SetContent(ListSizeBox);

	VoterListScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("VoterListScrollBox"));
	ListSizeBox->SetContent(VoterListScrollBox);

	VoterListBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("VoterListBox"));
	VoterListScrollBox->AddChild(VoterListBox);

	LocalVoteStatusTextBlock = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("LocalVoteStatusTextBlock"));
	LocalVoteStatusTextBlock->SetText(LOCTEXT("PromptClickToVote", "请选择下方按钮提交您的表决意见（完成前无法进行其他操作）"));
	LocalVoteStatusTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(0.84f, 0.90f, 0.98f, 1.0f)));
	LocalVoteStatusTextBlock->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 15));
	if (UVerticalBoxSlot* StatusSlot = CardVBox->AddChildToVerticalBox(LocalVoteStatusTextBlock))
	{
		StatusSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 14.0f));
	}

	CustomExtensionBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("CustomExtensionBox"));
	CardVBox->AddChildToVerticalBox(CustomExtensionBox);

	ButtonRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("ButtonRow"));
	CardVBox->AddChildToVerticalBox(ButtonRow);

	ApproveButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ApproveButton"));
	ApproveButton->SetBackgroundColor(FLinearColor(0.12f, 0.65f, 0.32f, 1.0f));
	ApproveButtonLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ApproveButtonLabel"));
	ApproveButtonLabel->SetText(LOCTEXT("ApproveButtonText", "[ 投赞成票 ]"));
	ApproveButtonLabel->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	ApproveButtonLabel->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 18));
	ApproveButton->SetContent(ApproveButtonLabel);
	if (UHorizontalBoxSlot* ApproveSlot = ButtonRow->AddChildToHorizontalBox(ApproveButton))
	{
		ApproveSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		ApproveSlot->SetPadding(FMargin(0.0f, 0.0f, 12.0f, 0.0f));
	}

	RejectButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("RejectButton"));
	RejectButton->SetBackgroundColor(FLinearColor(0.75f, 0.18f, 0.20f, 1.0f));
	RejectButtonLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("RejectButtonLabel"));
	RejectButtonLabel->SetText(LOCTEXT("RejectButtonText", "[ 投反对票 ]"));
	RejectButtonLabel->SetColorAndOpacity(FSlateColor(FLinearColor::White));
	RejectButtonLabel->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 18));
	RejectButton->SetContent(RejectButtonLabel);
	if (UHorizontalBoxSlot* RejectSlot = ButtonRow->AddChildToHorizontalBox(RejectButton))
	{
		RejectSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		RejectSlot->SetPadding(FMargin(12.0f, 0.0f, 0.0f, 0.0f));
	}
}

void UMNA_MandatoryVoteWidget::TryBindLobbyStateDelegates()
{
	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	if (!LobbyState) return;
	if (BoundLobbyState.Get() == LobbyState) return;

	UnbindLobbyStateDelegates();
	BoundLobbyState = LobbyState;
	LobbyState->OnVoteSessionUpdated.AddUniqueDynamic(this, &ThisClass::HandleVoteSessionUpdated);
	LobbyState->OnLobbyRosterChanged.AddUniqueDynamic(this, &ThisClass::HandleLobbyRosterChanged);
}

void UMNA_MandatoryVoteWidget::UnbindLobbyStateDelegates()
{
	if (UMNA_LobbyStateComponent* LobbyState = BoundLobbyState.Get())
	{
		LobbyState->OnVoteSessionUpdated.RemoveDynamic(this, &ThisClass::HandleVoteSessionUpdated);
		LobbyState->OnLobbyRosterChanged.RemoveDynamic(this, &ThisClass::HandleLobbyRosterChanged);
	}
	BoundLobbyState.Reset();
}

void UMNA_MandatoryVoteWidget::HandleVoteSessionUpdated(const FMNA_VoteSessionState& VoteState)
{
	RefreshVoteDisplay();
}

void UMNA_MandatoryVoteWidget::HandleLobbyRosterChanged()
{
	RefreshVoteDisplay();
}

void UMNA_MandatoryVoteWidget::HandleApproveButtonClicked()
{
	SubmitLocalVote(true);
}

void UMNA_MandatoryVoteWidget::HandleRejectButtonClicked()
{
	SubmitLocalVote(false);
}

void UMNA_MandatoryVoteWidget::SubmitLocalVote(bool bApprove)
{
	const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	if (!LobbyState) return;

	const FMNA_VoteSessionState& VoteState = LobbyState->GetActiveVoteSession();
	if (!VoteState.bIsActive) return;
	if (HasLocalPlayerVoted()) return;
	if (PendingSubmittedVoteId > 0 && PendingSubmittedVoteId == VoteState.VoteId) return;

	PendingSubmittedVoteId = VoteState.VoteId;
	if (ApproveButton) ApproveButton->SetIsEnabled(false);
	if (RejectButton) RejectButton->SetIsEnabled(false);

	if (APlayerController* PC = GetOwningPlayer())
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(PC))
		{
			ChatCtrl->ServerCastVote(bApprove);
		}
	}
	LastHeaderSnapshot.Reset();
	RefreshVoteDisplay();
}

bool UMNA_MandatoryVoteWidget::HasLocalPlayerVoted() const
{
	const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	if (!LobbyState) return false;

	const FMNA_VoteSessionState& VoteState = LobbyState->GetActiveVoteSession();
	if (!VoteState.bIsActive) return false;

	const APlayerController* OwningPC = GetOwningPlayer();
	if (!OwningPC) return false;

	TArray<FString> CandidateIds;
	UMNA_IdentityLibrary::BuildPlayerStableIdCandidates(OwningPC, CandidateIds);
	if (OwningPC->PlayerState)
	{
		const FString DirectId = UMNA_IdentityLibrary::ResolvePlayerStableId(OwningPC->PlayerState);
		if (!DirectId.IsEmpty()) CandidateIds.AddUnique(DirectId);
	}

	for (const FString& Id : CandidateIds)
	{
		if (Id.IsEmpty()) continue;
		if (VoteState.YesVoterIds.Contains(Id) || VoteState.NoVoterIds.Contains(Id)) return true;
	}
	return false;
}

FString UMNA_MandatoryVoteWidget::GetDisplayedTopicText() const
{
	if (TopicTextBlock)
	{
		const FString LiveText = TopicTextBlock->GetText().ToString();
		if (!LiveText.IsEmpty()) return LiveText;
	}
	return CachedDisplayedTopicText;
}

FString UMNA_MandatoryVoteWidget::GetDisplayedProgressText() const
{
	if (ProgressTextBlock)
	{
		const FString LiveText = ProgressTextBlock->GetText().ToString();
		if (!LiveText.IsEmpty()) return LiveText;
	}
	return CachedDisplayedProgressText;
}

void UMNA_MandatoryVoteWidget::RefreshVoteDisplay()
{
	EnsureWidgetHierarchyBuilt();

	const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	const FMNA_VoteSessionState VoteState = LobbyState ? LobbyState->GetActiveVoteSession() : FMNA_VoteSessionState();
	const bool bWorldPaused = LobbyState ? LobbyState->IsWorldPausedByMandatoryVote() : VoteState.bPauseWorld;

	if (!VoteState.bIsActive || VoteState.VoteId != PendingSubmittedVoteId)
	{
		PendingSubmittedVoteId = 0;
	}

	const int32 YesCount = VoteState.YesVoterIds.Num();
	const int32 NoCount = VoteState.NoVoterIds.Num();
	const int32 TotalCast = YesCount + NoCount;
	const int32 RequiredCount = FMath::Max(1, VoteState.RequiredVoterCount);
	const bool bLocalVoted = HasLocalPlayerVoted();
	const bool bSubmissionPending = VoteState.bIsActive && !bLocalVoted && (PendingSubmittedVoteId > 0 && PendingSubmittedVoteId == VoteState.VoteId);

	const FString NewHeaderSnapshot = FString::Printf(
		TEXT("%d|%d|%d|%d|%s|%s|%d|%d|%d|%d|%d"),
		VoteState.VoteId,
		VoteState.bIsActive ? 1 : 0,
		bWorldPaused ? 1 : 0,
		static_cast<int32>(VoteState.VoteType),
		*VoteState.TopicTitle,
		*VoteState.InitiatorNickname,
		YesCount,
		NoCount,
		RequiredCount,
		bLocalVoted ? 1 : 0,
		bSubmissionPending ? 1 : 0);

	if (NewHeaderSnapshot != LastHeaderSnapshot)
	{
		LastHeaderSnapshot = NewHeaderSnapshot;
		const FNumberFormattingOptions NoGroupFmt = FNumberFormattingOptions::DefaultNoGrouping();

		if (WarningBadgeText)
		{
			WarningBadgeText->SetText(bWorldPaused
				? LOCTEXT("WarningPaused", "[暂停] 世界时间已暂停 · 强制全员表决（无时间限制，完成投票前无法继续）")
				: LOCTEXT("WarningActive", "[表决] 强制全员表决进行中（无时间限制，完成投票前无法继续）"));
		}

		const FText TopicText = !VoteState.TopicTitle.IsEmpty()
			? FText::FromString(VoteState.TopicTitle)
			: LOCTEXT("DefaultVoteTopic", "是否同意执行当前团队决策？");
		CachedDisplayedTopicText = TopicText.ToString();
		if (TopicTextBlock) TopicTextBlock->SetText(TopicText);

		const FText InitiatorNameText = !VoteState.InitiatorNickname.IsEmpty()
			? FText::FromString(VoteState.InitiatorNickname)
			: LOCTEXT("SystemInitiatorName", "系统");
		if (InitiatorTextBlock)
		{
			InitiatorTextBlock->SetText(FText::Format(
				LOCTEXT("InitiatorFormat", "发起人：{0}"),
				InitiatorNameText));
		}

		if (RuleTextBlock)
		{
			RuleTextBlock->SetText(VoteState.VoteType == EMNA_VoteType::ReadyCheck
				? LOCTEXT("RuleUnanimous", "表决规则：全员一致同意方可继续（1 票反对即否决）")
				: LOCTEXT("RuleMajority", "表决规则：过半数赞成通过"));
		}

		const FText ProgressText = FText::Format(
			LOCTEXT("VoteProgressFormat", "当前投票进度：已投 {0} / {1} 人  |  赞成 {2}  ·  反对 {3}"),
			FText::AsNumber(TotalCast, &NoGroupFmt),
			FText::AsNumber(RequiredCount, &NoGroupFmt),
			FText::AsNumber(YesCount, &NoGroupFmt),
			FText::AsNumber(NoCount, &NoGroupFmt));
		CachedDisplayedProgressText = ProgressText.ToString();
		if (ProgressTextBlock) ProgressTextBlock->SetText(ProgressText);

		const bool bCanClickButtons = VoteState.bIsActive && !bLocalVoted && !bSubmissionPending;
		if (ApproveButton) ApproveButton->SetIsEnabled(bCanClickButtons);
		if (RejectButton) RejectButton->SetIsEnabled(bCanClickButtons);

		if (LocalVoteStatusTextBlock)
		{
			if (!VoteState.bIsActive)
			{
				LocalVoteStatusTextBlock->SetText(LOCTEXT("VoteResolvedStatus", "本次表决已结束，正在关闭表决界面..."));
				LocalVoteStatusTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(0.76f, 0.84f, 0.94f, 1.0f)));
			}
			else if (bLocalVoted)
			{
				LocalVoteStatusTextBlock->SetText(LOCTEXT("LocalVotedWaiting", "● 你已完成投票，正在等待其余玩家完成表决..."));
				LocalVoteStatusTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(0.32f, 0.95f, 0.55f, 1.0f)));
			}
			else if (bSubmissionPending)
			{
				LocalVoteStatusTextBlock->SetText(LOCTEXT("LocalVoteSubmitting", "● 正在向服务器提交您的表决意见，请稍候..."));
				LocalVoteStatusTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(0.45f, 0.88f, 1.0f, 1.0f)));
			}
			else
			{
				LocalVoteStatusTextBlock->SetText(LOCTEXT("PromptClickToVote", "请选择下方按钮提交您的表决意见（完成前无法进行其他操作）"));
				LocalVoteStatusTextBlock->SetColorAndOpacity(FSlateColor(FLinearColor(0.85f, 0.90f, 0.98f, 1.0f)));
			}
		}
	}

	RefreshCustomVoteContent(VoteState);

	if (!VoterListBox || !WidgetTree) return;

	struct FVoterRowEntry
	{
		FString DisplayName;
		int32 VoteCode = 0; // 1 = Yes, -1 = No, 0 = Pending
	};

	TArray<FVoterRowEntry> Rows;
	TSet<FString> ListedPlayerIds;
	FString NewSnapshot = FString::Printf(TEXT("%d|%d|%d|"), VoteState.VoteId, YesCount, NoCount);

	if (const UWorld* World = GetWorld())
	{
		if (const AGameStateBase* GS = World->GetGameState())
		{
			for (const APlayerState* PS : GS->PlayerArray)
			{
				if (!IsValid(PS) || PS->IsActorBeingDestroyed() || PS->IsOnlyASpectator()) continue;
				const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS);
				if (LobbyComp && LobbyComp->IsSpectating()) continue;

				const FString PlayerId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS);
				if (!PlayerId.IsEmpty()) ListedPlayerIds.Add(PlayerId);
				const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PS);
				const FString DisplayName = (IdComp && !IdComp->GetVerifiedNickname().IsEmpty())
					? IdComp->GetVerifiedNickname()
					: (PS->GetPlayerName().IsEmpty() ? TEXT("Player") : PS->GetPlayerName());

				int32 Code = 0;
				if (!PlayerId.IsEmpty() && VoteState.YesVoterIds.Contains(PlayerId)) Code = 1;
				else if (!PlayerId.IsEmpty() && VoteState.NoVoterIds.Contains(PlayerId)) Code = -1;

				Rows.Add({ DisplayName, Code });
				NewSnapshot += FString::Printf(TEXT("%s:%d;"), *DisplayName, Code);
			}
		}
	}

	if (LobbyState && VoteState.bIsMandatoryBlocking && !VoteState.bAllowDisconnectShrink)
	{
		for (const FMNA_DisconnectedPawnRecord& GraceRec : LobbyState->GetDisconnectedPawnRecords())
		{
			const FString GraceId = GraceRec.StablePlayerId.TrimStartAndEnd();
			if (GraceId.IsEmpty() || ListedPlayerIds.Contains(GraceId)) continue;
			ListedPlayerIds.Add(GraceId);

			const FString BaseName = !GraceRec.PlayerNickname.IsEmpty()
				? GraceRec.PlayerNickname
				: UMNA_IdentityLibrary::FormatShortStableId(GraceId);
			const FString DisplayName = FText::Format(
				LOCTEXT("DisconnectedVoterFormat", "{0} (断线保留中)"),
				FText::FromString(BaseName)).ToString();

			int32 Code = 0;
			if (VoteState.YesVoterIds.Contains(GraceId)) Code = 1;
			else if (VoteState.NoVoterIds.Contains(GraceId)) Code = -1;

			Rows.Add({ DisplayName, Code });
			NewSnapshot += FString::Printf(TEXT("%s:%d;"), *DisplayName, Code);
		}
	}

	if (NewSnapshot == LastVoterListSnapshot && VoterListBox->GetChildrenCount() > 0) return;
	LastVoterListSnapshot = NewSnapshot;

	VoterListBox->ClearChildren();

	if (Rows.Num() == 0)
	{
		UTextBlock* EmptyRowText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		EmptyRowText->SetText(LOCTEXT("SyncingVoters", "正在同步房间在线玩家表决状态..."));
		EmptyRowText->SetColorAndOpacity(FSlateColor(FLinearColor(0.74f, 0.82f, 0.92f, 1.0f)));
		EmptyRowText->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 14));
		VoterListBox->AddChildToVerticalBox(EmptyRowText);
		return;
	}

	for (const FVoterRowEntry& Entry : Rows)
	{
		UHorizontalBox* RowBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());

		UTextBlock* NameText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		NameText->SetText(FText::Format(LOCTEXT("VoterRowNameFormat", "● {0}"), FText::FromString(Entry.DisplayName)));
		NameText->SetColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.95f, 1.0f, 1.0f)));
		NameText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 15));
		if (UHorizontalBoxSlot* NameSlot = RowBox->AddChildToHorizontalBox(NameText))
		{
			NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			NameSlot->SetVerticalAlignment(VAlign_Center);
		}

		UTextBlock* StateText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		if (Entry.VoteCode > 0)
		{
			StateText->SetText(LOCTEXT("VoterStateYes", "已投赞成"));
			StateText->SetColorAndOpacity(FSlateColor(FLinearColor(0.28f, 0.92f, 0.48f, 1.0f)));
		}
		else if (Entry.VoteCode < 0)
		{
			StateText->SetText(LOCTEXT("VoterStateNo", "已投反对"));
			StateText->SetColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.36f, 0.36f, 1.0f)));
		}
		else
		{
			StateText->SetText(LOCTEXT("VoterStatePending", "等待表决..."));
			StateText->SetColorAndOpacity(FSlateColor(FLinearColor(0.95f, 0.78f, 0.35f, 1.0f)));
		}
		StateText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 15));
		if (UHorizontalBoxSlot* StateSlot = RowBox->AddChildToHorizontalBox(StateText))
		{
			StateSlot->SetVerticalAlignment(VAlign_Center);
		}

		if (UVerticalBoxSlot* RowSlot = VoterListBox->AddChildToVerticalBox(RowBox))
		{
			RowSlot->SetPadding(FMargin(0.0f, 3.0f));
		}
	}
}

#undef LOCTEXT_NAMESPACE
