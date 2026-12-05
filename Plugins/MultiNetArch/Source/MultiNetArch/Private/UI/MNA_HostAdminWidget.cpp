// Copyright Cooker Team. All Rights Reserved.

#include "UI/MNA_HostAdminWidget.h"
#include "UI/MNA_ChatWidget.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Border.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/EditableTextBox.h"
#include "Components/Spacer.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Brushes/SlateRoundedBoxBrush.h"

#define LOCTEXT_NAMESPACE "MNA_HostAdminWidget"

namespace MNA_HostAdminUI_Private
{
	static const FName HostAdminInputLayerName(TEXT("HostAdmin"));

	FButtonStyle MakeSolidButtonStyle(const FLinearColor& BaseColor, const FLinearColor& OutlineColor, float CornerRadius = 4.0f)
	{
		FButtonStyle Style = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
		const FLinearColor HoveredColor(
			FMath::Min(1.0f, BaseColor.R * 1.25f + 0.04f),
			FMath::Min(1.0f, BaseColor.G * 1.25f + 0.04f),
			FMath::Min(1.0f, BaseColor.B * 1.25f + 0.04f),
			BaseColor.A);
		const FLinearColor PressedColor(BaseColor.R * 0.78f, BaseColor.G * 0.78f, BaseColor.B * 0.78f, BaseColor.A);
		const FLinearColor DisabledColor(0.08f, 0.10f, 0.14f, 0.72f);

		Style.SetNormal(FSlateRoundedBoxBrush(BaseColor, CornerRadius, OutlineColor, 1.25f));
		Style.SetHovered(FSlateRoundedBoxBrush(HoveredColor, CornerRadius, FLinearColor::White, 1.5f));
		Style.SetPressed(FSlateRoundedBoxBrush(PressedColor, CornerRadius, OutlineColor, 1.25f));
		Style.SetDisabled(FSlateRoundedBoxBrush(DisabledColor, CornerRadius, FLinearColor(0.22f, 0.26f, 0.34f, 0.6f), 1.0f));
		Style.SetNormalPadding(FMargin(10.0f, 5.0f));
		Style.SetPressedPadding(FMargin(10.0f, 6.0f, 10.0f, 4.0f));
		return Style;
	}

	void ApplyFallbackHighContrastTextBoxStyle(UEditableTextBox* InputBox)
	{
		if (!InputBox) return;
		UMNA_ChatWidget::ApplyHighContrastEditableTextBoxStyle(InputBox);

		FEditableTextBoxStyle DarkInputStyle = InputBox->GetWidgetStyle();
		DarkInputStyle.SetBackgroundImageNormal(FSlateRoundedBoxBrush(FLinearColor(0.045f, 0.050f, 0.062f, 0.98f), 6.0f, FLinearColor(0.54f, 0.44f, 0.24f, 0.72f), 1.2f));
		DarkInputStyle.SetBackgroundImageHovered(FSlateRoundedBoxBrush(FLinearColor(0.065f, 0.072f, 0.088f, 0.99f), 6.0f, FLinearColor(0.76f, 0.59f, 0.28f, 0.92f), 1.4f));
		DarkInputStyle.SetBackgroundImageFocused(FSlateRoundedBoxBrush(FLinearColor(0.055f, 0.062f, 0.076f, 1.0f), 6.0f, FLinearColor(0.94f, 0.80f, 0.46f, 1.0f), 1.8f));
		DarkInputStyle.SetBackgroundImageReadOnly(FSlateRoundedBoxBrush(FLinearColor(0.038f, 0.043f, 0.052f, 0.90f), 6.0f, FLinearColor(0.24f, 0.26f, 0.30f, 0.70f), 1.0f));
		DarkInputStyle.SetForegroundColor(FSlateColor(FLinearColor(0.98f, 0.99f, 1.0f, 1.0f)));
		DarkInputStyle.SetFocusedForegroundColor(FSlateColor(FLinearColor::White));
		DarkInputStyle.SetReadOnlyForegroundColor(FSlateColor(FLinearColor(0.78f, 0.84f, 0.92f, 1.0f)));
		DarkInputStyle.SetPadding(FMargin(10.0f, 6.0f));

		FTextBlockStyle InputFontStyle = DarkInputStyle.TextStyle;
		InputFontStyle.SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 15));
		InputFontStyle.SetColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.99f, 1.0f, 1.0f)));
		DarkInputStyle.SetTextStyle(InputFontStyle);

		InputBox->SetWidgetStyle(DarkInputStyle);
	}

	UButton* ConstructActionPillButton(
		UWidgetTree* Tree,
		FName ButtonName,
		const FText& LabelText,
		const FLinearColor& FillColor,
		const FLinearColor& BorderColor,
		int32 FontSize = 14,
		UTextBlock** OutLabelBlock = nullptr)
	{
		UButton* Btn = Tree->ConstructWidget<UButton>(UButton::StaticClass(), ButtonName);
		Btn->SetStyle(MakeSolidButtonStyle(FillColor, BorderColor, 4.0f));

		UTextBlock* Label = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Label->SetText(LabelText);
		Label->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", FontSize));
		Label->SetColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.99f, 1.0f, 1.0f)));
		Label->SetShadowOffset(FVector2D(1.0f, 1.0f));
		Label->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.88f));
		Btn->SetContent(Label);

		if (OutLabelBlock) *OutLabelBlock = Label;
		return Btn;
	}

	FString BuildSettingsSignature(const FMNA_RoomBaseSettings& S)
	{
		return FString::Printf(TEXT("%s|%d|%d|%d|%d|%d|%.2f|%d|%.1f"),
			*S.RoomName,
			S.MaxPlayers,
			S.bRoomLocked ? 1 : 0,
			S.bAllowNonHostStartVote ? 1 : 0,
			S.bAllowWorldPing ? 1 : 0,
			S.bHoldLateJoinersInSpectator ? 1 : 0,
			S.ChatSlowModeSeconds,
			S.ReadyCountdownSeconds,
			S.ReconnectGraceSeconds);
	}

	FString ResolveDisplayNickname(const APlayerState* PS)
	{
		if (!IsValid(PS)) return TEXT("Player");
		if (const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PS))
		{
			if (!IdComp->GetVerifiedNickname().IsEmpty()) return IdComp->GetVerifiedNickname();
		}
		const FString RawName = PS->GetPlayerName();
		return RawName.IsEmpty() ? TEXT("Player") : RawName;
	}
}

void UMNA_HostAdminRowActionProxy::Setup(
	UMNA_HostAdminWidget* InOwnerWidget,
	EMNA_HostAdminRowActionType InActionType,
	const FString& InTargetStableId,
	const FString& InTargetNickname)
{
	OwnerWidget = InOwnerWidget;
	ActionType = InActionType;
	TargetStableId = InTargetStableId;
	TargetNickname = InTargetNickname;
}

void UMNA_HostAdminRowActionProxy::HandleButtonClicked()
{
	if (UMNA_HostAdminWidget* Widget = OwnerWidget.Get())
	{
		Widget->ExecuteRowAction(ActionType, TargetStableId, TargetNickname);
	}
}

UMNA_HostAdminWidget::UMNA_HostAdminWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsFocusable(true);
}

void UMNA_HostAdminWidget::InitializeNativeClassData()
{
	Super::InitializeNativeClassData();
	SetIsFocusable(true);
	EnsureWidgetHierarchyBuilt();
}

void UMNA_HostAdminWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	EnsureWidgetHierarchyBuilt();
	RefreshAdminDisplay();
}

TSharedRef<SWidget> UMNA_HostAdminWidget::RebuildWidget()
{
	EnsureWidgetHierarchyBuilt();
	TSharedRef<SWidget> Rebuilt = Super::RebuildWidget();
	RefreshAdminDisplay();
	return Rebuilt;
}

void UMNA_HostAdminWidget::NativeConstruct()
{
	Super::NativeConstruct();
	EnsureWidgetHierarchyBuilt();
	BindStaticControlEvents();
	TryBindLobbyStateDelegates();
	TryBindChatControllerDelegates();

	if (APlayerController* PC = GetOwningPlayer())
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(PC))
		{
			if (!ChatCtrl->bManageHostAdminInputExternally
				&& !ChatCtrl->IsHostAdminPanelOpen()
				&& !ChatCtrl->HasActiveUIInputLayer(MNA_HostAdminUI_Private::HostAdminInputLayerName))
			{
				ChatCtrl->PushUIInputLayer(
					MNA_HostAdminUI_Private::HostAdminInputLayerName,
					/*bUIOnly=*/false,
					/*bShowCursor=*/true,
					/*bIgnoreLook=*/false,
					/*bIgnoreMove=*/false);
				bPushedFallbackInputLayer = true;
			}
			if (IsLocalViewerHostOrModerator())
			{
				ChatCtrl->RequestSyncHostBanRecords();
			}
		}
	}

	LastRenderedRosterSignature.Reset();
	LastRenderedBanSignature.Reset();
	RefreshAdminDisplay();

	UnregisterRefreshActiveTimer();
	if (TSharedPtr<SWidget> CachedSlate = GetCachedWidget())
	{
		ActiveRefreshTimerHandle = CachedSlate->RegisterActiveTimer(
			0.4f,
			FWidgetActiveTimerDelegate::CreateUObject(this, &ThisClass::HandleActiveRefreshTimer));
	}
}

void UMNA_HostAdminWidget::NativeDestruct()
{
	UnregisterRefreshActiveTimer();
	UnbindLobbyStateDelegates();
	UnbindChatControllerDelegates();
	UnbindStaticControlEvents();

	if (APlayerController* PC = GetOwningPlayer())
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(PC))
		{
			if (bPushedFallbackInputLayer
				|| (!ChatCtrl->bManageHostAdminInputExternally && ChatCtrl->HasActiveUIInputLayer(MNA_HostAdminUI_Private::HostAdminInputLayerName)))
			{
				ChatCtrl->PopUIInputLayer(MNA_HostAdminUI_Private::HostAdminInputLayerName);
			}
		}
	}
	bPushedFallbackInputLayer = false;

	if (OnlinePlayersListBox) OnlinePlayersListBox->ClearChildren();
	if (BanListBox) BanListBox->ClearChildren();
	OnlineRowActionProxies.Reset();
	BanRowActionProxies.Reset();
	LastRenderedRosterSignature.Reset();
	LastRenderedBanSignature.Reset();
	bAwaitingRoomSettingsSaveAck = false;

	Super::NativeDestruct();
}

void UMNA_HostAdminWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	UnregisterRefreshActiveTimer();
	Super::ReleaseSlateResources(bReleaseChildren);
}

void UMNA_HostAdminWidget::UnregisterRefreshActiveTimer()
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

EActiveTimerReturnType UMNA_HostAdminWidget::HandleActiveRefreshTimer(double InCurrentTime, float InDeltaTime)
{
	if (!BoundLobbyState.IsValid()) TryBindLobbyStateDelegates();
	if (!BoundChatController.IsValid()) TryBindChatControllerDelegates();
	RefreshAdminDisplay();
	return EActiveTimerReturnType::Continue;
}

FReply UMNA_HostAdminWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape)
	{
		ClosePanel();
		return FReply::Handled();
	}
	if (Key == EKeys::H && (!RoomNameInputBox || !RoomNameInputBox->HasKeyboardFocus()))
	{
		ClosePanel();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UMNA_HostAdminWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape)
	{
		ClosePanel();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

bool UMNA_HostAdminWidget::IsLocalViewerStrictHost() const
{
	const APlayerController* OwningPC = GetOwningPlayer();
	if (!OwningPC) return false;
	if (const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
	{
		return LobbyState->HasControllerHostPrivilege(OwningPC);
	}
	return OwningPC->HasAuthority() && OwningPC->IsLocalController();
}

bool UMNA_HostAdminWidget::IsLocalViewerHostOrModerator() const
{
	const APlayerController* OwningPC = GetOwningPlayer();
	if (!OwningPC) return false;
	if (const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
	{
		return LobbyState->HasControllerManagePrivilege(OwningPC, false);
	}
	return OwningPC->HasAuthority() && OwningPC->IsLocalController();
}

void UMNA_HostAdminWidget::ClosePanel()
{
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(PC))
		{
			if (ChatCtrl->IsHostAdminPanelOpen())
			{
				ChatCtrl->HideHostAdminPanel();
				return;
			}
			if (bPushedFallbackInputLayer || ChatCtrl->HasActiveUIInputLayer(MNA_HostAdminUI_Private::HostAdminInputLayerName))
			{
				ChatCtrl->PopUIInputLayer(MNA_HostAdminUI_Private::HostAdminInputLayerName);
				bPushedFallbackInputLayer = false;
			}
		}
		else if (PC->IsLocalController())
		{
			PC->SetInputMode(FInputModeGameOnly());
			PC->SetShowMouseCursor(false);
		}
	}
	RemoveFromParent();
}

void UMNA_HostAdminWidget::EnsureWidgetHierarchyBuilt()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("MNA_HostAdminWidgetTree"));
	if (WidgetTree->RootWidget) return;

	SetVisibility(ESlateVisibility::Visible);

	UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("AdminRootCanvas"));
	WidgetTree->RootWidget = RootCanvas;

	BackdropBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("AdminBackdropBorder"));
	BackdropBorder->SetBrushColor(FLinearColor(0.015f, 0.018f, 0.022f, 0.80f));
	if (UCanvasPanelSlot* BgSlot = RootCanvas->AddChildToCanvas(BackdropBorder))
	{
		BgSlot->SetAnchors(FAnchors(0.0f, 0.0f, 1.0f, 1.0f));
		BgSlot->SetOffsets(FMargin(0.0f));
	}

	// Responsive full-viewport relative anchor frame so 720p / 150% DPI / small PIE viewports never clip header or footer
	UBorder* OuterFrameBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("AdminOuterFrameBorder"));
	OuterFrameBorder->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.038f, 0.043f, 0.052f, 0.97f),
		10.0f,
		FLinearColor(0.76f, 0.59f, 0.28f, 0.90f),
		1.8f));
	OuterFrameBorder->SetPadding(FMargin(2.0f));
	if (UCanvasPanelSlot* FrameSlot = RootCanvas->AddChildToCanvas(OuterFrameBorder))
	{
		FrameSlot->SetAnchors(FAnchors(0.04f, 0.05f, 0.96f, 0.95f));
		FrameSlot->SetOffsets(FMargin(0.0f));
	}

	UBorder* InnerPanelBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("AdminInnerPanelBorder"));
	InnerPanelBorder->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.038f, 0.043f, 0.052f, 0.98f),
		8.0f));
	InnerPanelBorder->SetPadding(FMargin(20.0f, 16.0f));
	OuterFrameBorder->SetContent(InnerPanelBorder);

	UVerticalBox* MainVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("AdminMainVBox"));
	InnerPanelBorder->SetContent(MainVBox);

	// ==================== 1. HEADER BAR ====================
	UBorder* HeaderBarBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("HeaderBarBorder"));
	HeaderBarBorder->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.058f, 0.064f, 0.076f, 0.96f),
		8.0f,
		FLinearColor(0.76f, 0.59f, 0.28f, 0.42f),
		1.0f));
	HeaderBarBorder->SetPadding(FMargin(16.0f, 10.0f));
	if (UVerticalBoxSlot* HeaderSlot = MainVBox->AddChildToVerticalBox(HeaderBarBorder))
	{
		HeaderSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 12.0f));
	}

	UHorizontalBox* HeaderHBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("HeaderHBox"));
	HeaderBarBorder->SetContent(HeaderHBox);

	HeaderTitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("HeaderTitleText"));
	HeaderTitleText->SetText(LOCTEXT("HeaderTitle", "★ 房主最高权限与房间管控中心"));
	HeaderTitleText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 20));
	HeaderTitleText->SetColorAndOpacity(FSlateColor(FLinearColor(0.94f, 0.80f, 0.46f, 1.0f)));
	HeaderTitleText->SetShadowOffset(FVector2D(1.5f, 1.5f));
	HeaderTitleText->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.92f));
	if (UHorizontalBoxSlot* TitleSlot = HeaderHBox->AddChildToHorizontalBox(HeaderTitleText))
	{
		TitleSlot->SetVerticalAlignment(VAlign_Center);
		TitleSlot->SetPadding(FMargin(0.0f, 0.0f, 14.0f, 0.0f));
	}

	IdentityBadgeBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("IdentityBadgeBorder"));
	IdentityBadgeBorder->SetBrushColor(FLinearColor(0.18f, 0.13f, 0.04f, 0.95f));
	IdentityBadgeBorder->SetPadding(FMargin(12.0f, 5.0f));
	if (UHorizontalBoxSlot* BadgeSlot = HeaderHBox->AddChildToHorizontalBox(IdentityBadgeBorder))
	{
		BadgeSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		BadgeSlot->SetVerticalAlignment(VAlign_Center);
		BadgeSlot->SetPadding(FMargin(0.0f, 0.0f, 12.0f, 0.0f));
	}

	IdentityBadgeText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("IdentityBadgeText"));
	IdentityBadgeText->SetText(LOCTEXT("IdentityBadgeDefault", "当前窗口身份：[房主] 最高权限"));
	IdentityBadgeText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 14));
	IdentityBadgeText->SetColorAndOpacity(FSlateColor(FLinearColor(0.96f, 0.86f, 0.52f, 1.0f)));
	IdentityBadgeText->SetAutoWrapText(true);
	IdentityBadgeBorder->SetContent(IdentityBadgeText);

	CloseButton = MNA_HostAdminUI_Private::ConstructActionPillButton(
		WidgetTree,
		TEXT("CloseButton"),
		LOCTEXT("CloseButtonLabel", "[ 关闭 (Esc / H) ]"),
		FLinearColor(0.36f, 0.13f, 0.14f, 0.96f),
		FLinearColor(0.80f, 0.34f, 0.34f, 0.92f),
		14);
	if (UHorizontalBoxSlot* CloseSlot = HeaderHBox->AddChildToHorizontalBox(CloseButton))
	{
		CloseSlot->SetVerticalAlignment(VAlign_Center);
	}

	// ==================== BODY SPLIT: LEFT (ONLINE + BAN LIST) | RIGHT (ROOM SETTINGS) ====================
	UHorizontalBox* BodyColumnsHBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("BodyColumnsHBox"));
	if (UVerticalBoxSlot* BodySlot = MainVBox->AddChildToVerticalBox(BodyColumnsHBox))
	{
		BodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}

	UVerticalBox* LeftColumnVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("LeftColumnVBox"));
	if (UHorizontalBoxSlot* LeftColSlot = BodyColumnsHBox->AddChildToHorizontalBox(LeftColumnVBox))
	{
		FSlateChildSize LeftSize(ESlateSizeRule::Fill);
		LeftSize.Value = 0.62f;
		LeftColSlot->SetSize(LeftSize);
		LeftColSlot->SetPadding(FMargin(0.0f, 0.0f, 12.0f, 0.0f));
	}

	// ==================== 2. ONLINE PLAYER PERMISSIONS SECTION ====================
	UBorder* OnlineCardBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("OnlineCardBorder"));
	OnlineCardBorder->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.055f, 0.061f, 0.073f, 0.96f),
		8.0f,
		FLinearColor(0.76f, 0.59f, 0.28f, 0.35f),
		1.0f));
	OnlineCardBorder->SetPadding(FMargin(14.0f, 10.0f));
	if (UVerticalBoxSlot* OnlineCardSlot = LeftColumnVBox->AddChildToVerticalBox(OnlineCardBorder))
	{
		FSlateChildSize OnlineSize(ESlateSizeRule::Fill);
		OnlineSize.Value = 0.62f;
		OnlineCardSlot->SetSize(OnlineSize);
		OnlineCardSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 10.0f));
	}

	UVerticalBox* OnlineCardVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("OnlineCardVBox"));
	OnlineCardBorder->SetContent(OnlineCardVBox);

	OnlineSectionSummaryText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("OnlineSectionSummaryText"));
	OnlineSectionSummaryText->SetText(LOCTEXT("OnlineSectionDefaultSummary", "[在线] 在线玩家权限管控区（禁言 / 禁标点 / 禁发起投票 / 设为协管 / 移交房主 / 踢出 / 拉黑封禁）"));
	OnlineSectionSummaryText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 15));
	OnlineSectionSummaryText->SetColorAndOpacity(FSlateColor(FLinearColor(0.94f, 0.80f, 0.46f, 1.0f)));
	OnlineSectionSummaryText->SetAutoWrapText(true);
	if (UVerticalBoxSlot* OnlineHeaderSlot = OnlineCardVBox->AddChildToVerticalBox(OnlineSectionSummaryText))
	{
		OnlineHeaderSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
	}

	OnlinePlayersScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("OnlinePlayersScrollBox"));
	if (UVerticalBoxSlot* OnlineScrollSlot = OnlineCardVBox->AddChildToVerticalBox(OnlinePlayersScrollBox))
	{
		OnlineScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}

	OnlinePlayersListBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("OnlinePlayersListBox"));
	OnlinePlayersScrollBox->AddChild(OnlinePlayersListBox);

	// ==================== 3. BLACKLIST BAN MANAGEMENT SECTION ====================
	UBorder* BanCardBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("BanCardBorder"));
	BanCardBorder->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.062f, 0.048f, 0.056f, 0.96f),
		8.0f,
		FLinearColor(0.76f, 0.34f, 0.34f, 0.38f),
		1.0f));
	BanCardBorder->SetPadding(FMargin(14.0f, 10.0f));
	if (UVerticalBoxSlot* BanCardSlot = LeftColumnVBox->AddChildToVerticalBox(BanCardBorder))
	{
		FSlateChildSize BanSize(ESlateSizeRule::Fill);
		BanSize.Value = 0.38f;
		BanCardSlot->SetSize(BanSize);
	}

	UVerticalBox* BanCardVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("BanCardVBox"));
	BanCardBorder->SetContent(BanCardVBox);

	BanSectionSummaryText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("BanSectionSummaryText"));
	BanSectionSummaryText->SetText(LOCTEXT("BanSectionDefaultSummary", "[黑名单] 黑名单封禁管理区（PreLogin 硬拦截 · 支持跨局存档持久化与随时解除拉黑）"));
	BanSectionSummaryText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 15));
	BanSectionSummaryText->SetColorAndOpacity(FSlateColor(FLinearColor(0.95f, 0.58f, 0.56f, 1.0f)));
	BanSectionSummaryText->SetAutoWrapText(true);
	if (UVerticalBoxSlot* BanHeaderSlot = BanCardVBox->AddChildToVerticalBox(BanSectionSummaryText))
	{
		BanHeaderSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
	}

	BanListScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("BanListScrollBox"));
	if (UVerticalBoxSlot* BanScrollSlot = BanCardVBox->AddChildToVerticalBox(BanListScrollBox))
	{
		BanScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}

	BanListBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("BanListBox"));
	BanListScrollBox->AddChild(BanListBox);

	// ==================== 4. ROOM BASE SETTINGS SECTION (RIGHT COLUMN WITH SCROLLBOX) ====================
	UBorder* SettingsCardBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("SettingsCardBorder"));
	SettingsCardBorder->SetBrush(FSlateRoundedBoxBrush(
		FLinearColor(0.055f, 0.061f, 0.073f, 0.96f),
		8.0f,
		FLinearColor(0.76f, 0.59f, 0.28f, 0.35f),
		1.0f));
	SettingsCardBorder->SetPadding(FMargin(16.0f, 12.0f));
	if (UHorizontalBoxSlot* RightColSlot = BodyColumnsHBox->AddChildToHorizontalBox(SettingsCardBorder))
	{
		FSlateChildSize RightSize(ESlateSizeRule::Fill);
		RightSize.Value = 0.38f;
		RightColSlot->SetSize(RightSize);
	}

	UVerticalBox* SettingsOuterVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("SettingsOuterVBox"));
	SettingsCardBorder->SetContent(SettingsOuterVBox);

	UTextBlock* SettingsHeaderText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SettingsHeaderText"));
	SettingsHeaderText->SetText(LOCTEXT("SettingsHeader", "[设置] 房间基础设置修改区"));
	SettingsHeaderText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 17));
	SettingsHeaderText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.88f, 0.42f, 1.0f)));
	if (UVerticalBoxSlot* SetTitleSlot = SettingsOuterVBox->AddChildToVerticalBox(SettingsHeaderText))
	{
		SetTitleSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 10.0f));
	}

	SettingsScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("SettingsScrollBox"));
	if (UVerticalBoxSlot* SettingsScrollSlot = SettingsOuterVBox->AddChildToVerticalBox(SettingsScrollBox))
	{
		SettingsScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		SettingsScrollSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
	}

	UVerticalBox* SettingsVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("SettingsVBox"));
	SettingsScrollBox->AddChild(SettingsVBox);

	// Room Name input
	UTextBlock* RoomNameLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("RoomNameLabel"));
	RoomNameLabel->SetText(LOCTEXT("RoomNameLabel", "房间显示名称（全服同步）："));
	RoomNameLabel->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 14));
	RoomNameLabel->SetColorAndOpacity(FSlateColor(FLinearColor(0.88f, 0.94f, 1.0f, 1.0f)));
	if (UVerticalBoxSlot* NameLblSlot = SettingsVBox->AddChildToVerticalBox(RoomNameLabel))
	{
		NameLblSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 6.0f));
	}

	RoomNameInputBox = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), TEXT("RoomNameInputBox"));
	RoomNameInputBox->SetHintText(LOCTEXT("RoomNameHint", "输入房间名称（最多 48 字）..."));
	MNA_HostAdminUI_Private::ApplyFallbackHighContrastTextBoxStyle(RoomNameInputBox);
	if (UVerticalBoxSlot* NameInputSlot = SettingsVBox->AddChildToVerticalBox(RoomNameInputBox))
	{
		NameInputSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 12.0f));
	}

	auto AddStepperRow = [&](const FText& LabelText, FName BaseName, TObjectPtr<UButton>& OutMinus, TObjectPtr<UTextBlock>& OutValue, TObjectPtr<UButton>& OutPlus)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		if (UVerticalBoxSlot* RowSlot = SettingsVBox->AddChildToVerticalBox(Row))
		{
			RowSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 9.0f));
		}

		UTextBlock* Lbl = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Lbl->SetText(LabelText);
		Lbl->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 14));
		Lbl->SetColorAndOpacity(FSlateColor(FLinearColor(0.90f, 0.95f, 1.0f, 1.0f)));
		if (UHorizontalBoxSlot* LblSlot = Row->AddChildToHorizontalBox(Lbl))
		{
			LblSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			LblSlot->SetVerticalAlignment(VAlign_Center);
		}

		OutMinus = MNA_HostAdminUI_Private::ConstructActionPillButton(
			WidgetTree,
			FName(*FString::Printf(TEXT("%s_Minus"), *BaseName.ToString())),
			LOCTEXT("StepperMinus", " - "),
			FLinearColor(0.14f, 0.22f, 0.38f, 0.96f),
			FLinearColor(0.36f, 0.58f, 0.92f, 0.90f),
			14);
		if (UHorizontalBoxSlot* MinusSlot = Row->AddChildToHorizontalBox(OutMinus))
		{
			MinusSlot->SetVerticalAlignment(VAlign_Center);
		}

		OutValue = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), FName(*FString::Printf(TEXT("%s_Val"), *BaseName.ToString())));
		OutValue->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 14));
		OutValue->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.92f, 0.52f, 1.0f)));
		if (UHorizontalBoxSlot* ValSlot = Row->AddChildToHorizontalBox(OutValue))
		{
			ValSlot->SetVerticalAlignment(VAlign_Center);
			ValSlot->SetPadding(FMargin(10.0f, 0.0f));
		}

		OutPlus = MNA_HostAdminUI_Private::ConstructActionPillButton(
			WidgetTree,
			FName(*FString::Printf(TEXT("%s_Plus"), *BaseName.ToString())),
			LOCTEXT("StepperPlus", " + "),
			FLinearColor(0.14f, 0.22f, 0.38f, 0.96f),
			FLinearColor(0.36f, 0.58f, 0.92f, 0.90f),
			14);
		if (UHorizontalBoxSlot* PlusSlot = Row->AddChildToHorizontalBox(OutPlus))
		{
			PlusSlot->SetVerticalAlignment(VAlign_Center);
		}
	};

	auto AddCheckRow = [&](const FText& LabelText, FName CheckName, TObjectPtr<UCheckBox>& OutCheckBox)
	{
		UBorder* CheckRowBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		CheckRowBorder->SetBrushColor(FLinearColor(0.06f, 0.095f, 0.18f, 0.90f));
		CheckRowBorder->SetPadding(FMargin(10.0f, 7.0f));
		if (UVerticalBoxSlot* CheckSlot = SettingsVBox->AddChildToVerticalBox(CheckRowBorder))
		{
			CheckSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
		}

		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		CheckRowBorder->SetContent(Row);

		OutCheckBox = WidgetTree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(), CheckName);
		if (UHorizontalBoxSlot* BoxSlot = Row->AddChildToHorizontalBox(OutCheckBox))
		{
			BoxSlot->SetVerticalAlignment(VAlign_Center);
			BoxSlot->SetPadding(FMargin(0.0f, 0.0f, 10.0f, 0.0f));
		}

		UTextBlock* Lbl = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Lbl->SetText(LabelText);
		Lbl->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 13));
		Lbl->SetColorAndOpacity(FSlateColor(FLinearColor(0.95f, 0.98f, 1.0f, 1.0f)));
		Lbl->SetAutoWrapText(true);
		if (UHorizontalBoxSlot* LblSlot = Row->AddChildToHorizontalBox(Lbl))
		{
			LblSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			LblSlot->SetVerticalAlignment(VAlign_Center);
		}
	};

	AddStepperRow(LOCTEXT("SettingMaxPlayers", "房间最大人数上限："), TEXT("MaxPlayers"), MaxPlayersMinusButton, MaxPlayersValueText, MaxPlayersPlusButton);
	AddCheckRow(LOCTEXT("SettingRoomLocked", "[锁定] 锁定房间禁止新玩家加入（断线重连除外）"), TEXT("RoomLockedCheckBox"), RoomLockedCheckBox);
	AddCheckRow(LOCTEXT("SettingAllowVote", "[投票] 允许普通玩家发起集体投票 / 就位确认"), TEXT("AllowVoteCheckBox"), AllowVoteCheckBox);
	AddCheckRow(LOCTEXT("SettingAllowPing", "[标点] 允许房间内玩家使用 3D 战术标点"), TEXT("AllowPingCheckBox"), AllowPingCheckBox);
	AddCheckRow(LOCTEXT("SettingHoldLateJoiners", "[观战] 对局中中途加入先入观战席等待部署"), TEXT("HoldLateJoinersCheckBox"), HoldLateJoinersCheckBox);
	AddStepperRow(LOCTEXT("SettingSlowMode", "聊天慢速模式间隔："), TEXT("SlowMode"), SlowModeMinusButton, SlowModeValueText, SlowModePlusButton);
	AddStepperRow(LOCTEXT("SettingCountdown", "全员就绪开局倒计时："), TEXT("Countdown"), CountdownMinusButton, CountdownValueText, CountdownPlusButton);
	AddStepperRow(LOCTEXT("SettingGrace", "意外断线角色保留时长："), TEXT("Grace"), GraceMinusButton, GraceValueText, GracePlusButton);

	// Footer area pinned outside ScrollBox so feedback + Deploy + Save are always reachable on 720p/high DPI
	SettingsStatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SettingsStatusText"));
	SettingsStatusText->SetText(LOCTEXT("SettingsStatusDefault", "修改上方房间规则后点击下方按钮立即全服生效。"));
	SettingsStatusText->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 13));
	SettingsStatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.74f, 0.87f, 0.98f, 1.0f)));
	SettingsStatusText->SetAutoWrapText(true);
	if (UVerticalBoxSlot* StatusSlot = SettingsOuterVBox->AddChildToVerticalBox(SettingsStatusText))
	{
		StatusSlot->SetPadding(FMargin(0.0f, 2.0f, 0.0f, 8.0f));
	}

	UTextBlock* DeployLabel = nullptr;
	DeploySpectatorsButton = MNA_HostAdminUI_Private::ConstructActionPillButton(
		WidgetTree,
		TEXT("DeploySpectatorsButton"),
		LOCTEXT("DeploySpectatorsDefault", "[部署] 一键部署观战席等待玩家上场 (当前 0 人)"),
		FLinearColor(0.08f, 0.32f, 0.48f, 0.98f),
		FLinearColor(0.32f, 0.84f, 1.0f, 0.96f),
		14,
		&DeployLabel);
	DeploySpectatorsButtonLabel = DeployLabel;
	if (UVerticalBoxSlot* DeploySlot = SettingsOuterVBox->AddChildToVerticalBox(DeploySpectatorsButton))
	{
		DeploySlot->SetHorizontalAlignment(HAlign_Fill);
		DeploySlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
	}

	UTextBlock* SaveLabel = nullptr;
	SaveRoomSettingsButton = MNA_HostAdminUI_Private::ConstructActionPillButton(
		WidgetTree,
		TEXT("SaveRoomSettingsButton"),
		LOCTEXT("SaveSettingsDefault", "[保存] 立即保存并同步全服房间设置"),
		FLinearColor(0.09f, 0.44f, 0.24f, 0.98f),
		FLinearColor(0.32f, 0.92f, 0.56f, 0.96f),
		15,
		&SaveLabel);
	SaveRoomSettingsButtonLabel = SaveLabel;
	if (UVerticalBoxSlot* SaveSlot = SettingsOuterVBox->AddChildToVerticalBox(SaveRoomSettingsButton))
	{
		SaveSlot->SetHorizontalAlignment(HAlign_Fill);
	}
}

void UMNA_HostAdminWidget::BindStaticControlEvents()
{
	UnbindStaticControlEvents();

	if (CloseButton) CloseButton->OnClicked.AddDynamic(this, &ThisClass::HandleCloseButtonClicked);
	if (RoomNameInputBox) RoomNameInputBox->OnTextChanged.AddDynamic(this, &ThisClass::HandleRoomNameTextChanged);
	if (MaxPlayersMinusButton) MaxPlayersMinusButton->OnClicked.AddDynamic(this, &ThisClass::HandleMaxPlayersMinusClicked);
	if (MaxPlayersPlusButton) MaxPlayersPlusButton->OnClicked.AddDynamic(this, &ThisClass::HandleMaxPlayersPlusClicked);
	if (RoomLockedCheckBox) RoomLockedCheckBox->OnCheckStateChanged.AddDynamic(this, &ThisClass::HandleRoomLockedCheckChanged);
	if (AllowVoteCheckBox) AllowVoteCheckBox->OnCheckStateChanged.AddDynamic(this, &ThisClass::HandleAllowVoteCheckChanged);
	if (AllowPingCheckBox) AllowPingCheckBox->OnCheckStateChanged.AddDynamic(this, &ThisClass::HandleAllowPingCheckChanged);
	if (HoldLateJoinersCheckBox) HoldLateJoinersCheckBox->OnCheckStateChanged.AddDynamic(this, &ThisClass::HandleHoldLateJoinersCheckChanged);
	if (SlowModeMinusButton) SlowModeMinusButton->OnClicked.AddDynamic(this, &ThisClass::HandleSlowModeMinusClicked);
	if (SlowModePlusButton) SlowModePlusButton->OnClicked.AddDynamic(this, &ThisClass::HandleSlowModePlusClicked);
	if (CountdownMinusButton) CountdownMinusButton->OnClicked.AddDynamic(this, &ThisClass::HandleCountdownMinusClicked);
	if (CountdownPlusButton) CountdownPlusButton->OnClicked.AddDynamic(this, &ThisClass::HandleCountdownPlusClicked);
	if (GraceMinusButton) GraceMinusButton->OnClicked.AddDynamic(this, &ThisClass::HandleGraceMinusClicked);
	if (GracePlusButton) GracePlusButton->OnClicked.AddDynamic(this, &ThisClass::HandleGracePlusClicked);
	if (DeploySpectatorsButton) DeploySpectatorsButton->OnClicked.AddDynamic(this, &ThisClass::HandleDeploySpectatorsClicked);
	if (SaveRoomSettingsButton) SaveRoomSettingsButton->OnClicked.AddDynamic(this, &ThisClass::HandleSaveRoomSettingsClicked);
}

void UMNA_HostAdminWidget::UnbindStaticControlEvents()
{
	if (CloseButton) CloseButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleCloseButtonClicked);
	if (RoomNameInputBox) RoomNameInputBox->OnTextChanged.RemoveDynamic(this, &ThisClass::HandleRoomNameTextChanged);
	if (MaxPlayersMinusButton) MaxPlayersMinusButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleMaxPlayersMinusClicked);
	if (MaxPlayersPlusButton) MaxPlayersPlusButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleMaxPlayersPlusClicked);
	if (RoomLockedCheckBox) RoomLockedCheckBox->OnCheckStateChanged.RemoveDynamic(this, &ThisClass::HandleRoomLockedCheckChanged);
	if (AllowVoteCheckBox) AllowVoteCheckBox->OnCheckStateChanged.RemoveDynamic(this, &ThisClass::HandleAllowVoteCheckChanged);
	if (AllowPingCheckBox) AllowPingCheckBox->OnCheckStateChanged.RemoveDynamic(this, &ThisClass::HandleAllowPingCheckChanged);
	if (HoldLateJoinersCheckBox) HoldLateJoinersCheckBox->OnCheckStateChanged.RemoveDynamic(this, &ThisClass::HandleHoldLateJoinersCheckChanged);
	if (SlowModeMinusButton) SlowModeMinusButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleSlowModeMinusClicked);
	if (SlowModePlusButton) SlowModePlusButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleSlowModePlusClicked);
	if (CountdownMinusButton) CountdownMinusButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleCountdownMinusClicked);
	if (CountdownPlusButton) CountdownPlusButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleCountdownPlusClicked);
	if (GraceMinusButton) GraceMinusButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleGraceMinusClicked);
	if (GracePlusButton) GracePlusButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleGracePlusClicked);
	if (DeploySpectatorsButton) DeploySpectatorsButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleDeploySpectatorsClicked);
	if (SaveRoomSettingsButton) SaveRoomSettingsButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleSaveRoomSettingsClicked);
}

void UMNA_HostAdminWidget::TryBindLobbyStateDelegates()
{
	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	if (!LobbyState || BoundLobbyState.Get() == LobbyState) return;

	UnbindLobbyStateDelegates();
	BoundLobbyState = LobbyState;
	LobbyState->OnLobbyRosterChanged.AddUniqueDynamic(this, &ThisClass::HandleLobbyRosterUpdated);
	LobbyState->OnPlayerPermissionsChanged.AddUniqueDynamic(this, &ThisClass::HandlePlayerPermissionsUpdated);
	LobbyState->OnHostBanListChanged.AddUniqueDynamic(this, &ThisClass::HandleHostBanListUpdated);
	LobbyState->OnRoomBaseSettingsChanged.AddUniqueDynamic(this, &ThisClass::HandleRoomBaseSettingsUpdated);
}

void UMNA_HostAdminWidget::UnbindLobbyStateDelegates()
{
	if (UMNA_LobbyStateComponent* LobbyState = BoundLobbyState.Get())
	{
		LobbyState->OnLobbyRosterChanged.RemoveDynamic(this, &ThisClass::HandleLobbyRosterUpdated);
		LobbyState->OnPlayerPermissionsChanged.RemoveDynamic(this, &ThisClass::HandlePlayerPermissionsUpdated);
		LobbyState->OnHostBanListChanged.RemoveDynamic(this, &ThisClass::HandleHostBanListUpdated);
		LobbyState->OnRoomBaseSettingsChanged.RemoveDynamic(this, &ThisClass::HandleRoomBaseSettingsUpdated);
	}
	BoundLobbyState.Reset();
}

void UMNA_HostAdminWidget::TryBindChatControllerDelegates()
{
	APlayerController* OwningPC = GetOwningPlayer();
	if (!IsValid(OwningPC)) return;

	UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(OwningPC);
	if (!IsValid(ChatCtrl) || BoundChatController.Get() == ChatCtrl) return;

	UnbindChatControllerDelegates();
	BoundChatController = ChatCtrl;
	ChatCtrl->OnHostAdminActionFeedback.AddUObject(this, &ThisClass::HandleHostAdminActionFeedback);
	ChatCtrl->OnHostBanRecordsSynced.AddUObject(this, &ThisClass::HandleHostBanRecordsSynced);
}

void UMNA_HostAdminWidget::UnbindChatControllerDelegates()
{
	if (UMNA_ChatControllerComponent* ChatCtrl = BoundChatController.Get())
	{
		ChatCtrl->OnHostAdminActionFeedback.RemoveAll(this);
		ChatCtrl->OnHostBanRecordsSynced.RemoveAll(this);
	}
	BoundChatController.Reset();
}

void UMNA_HostAdminWidget::HandleHostAdminActionFeedback(bool bSuccess, const FString& ActionTag, const FString& FeedbackMessage)
{
	const bool bIsRoomSettingsAction =
		ActionTag.Equals(TEXT("UpdateRoomBaseSettings"), ESearchCase::IgnoreCase) ||
		ActionTag.Contains(TEXT("RoomBaseSettings"), ESearchCase::IgnoreCase);

	if (bIsRoomSettingsAction || (bAwaitingRoomSettingsSaveAck && ActionTag.IsEmpty()))
	{
		bAwaitingRoomSettingsSaveAck = false;
		if (bSuccess)
		{
			bDraftDirty = false;
			if (const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
			{
				SyncDraftSettingsFromReplicated(LobbyState->GetRoomBaseSettings(), /*bForceOverwrite=*/true);
			}
		}
	}

	if (SettingsStatusText)
	{
		const FText DisplayFeedback = !FeedbackMessage.IsEmpty()
			? FText::FromString(FeedbackMessage)
			: (bSuccess ? LOCTEXT("ActionFeedbackSuccessFallback", "● 服务器已确认并执行该管理操作。") : LOCTEXT("ActionFeedbackFailedFallback", "[!] 操作被服务器拒绝或未能生效。"));
		SettingsStatusText->SetText(DisplayFeedback);
		SettingsStatusText->SetColorAndOpacity(FSlateColor(
			bSuccess ? FLinearColor(0.45f, 0.98f, 0.62f, 1.0f) : FLinearColor(1.0f, 0.44f, 0.44f, 1.0f)));
	}

	LastRenderedRosterSignature.Reset();
	LastRenderedBanSignature.Reset();
	RefreshAdminDisplay();
}

void UMNA_HostAdminWidget::HandleHostBanRecordsSynced(const TArray<FMNA_HostBanRecord>& SyncedBans)
{
	LastRenderedBanSignature.Reset();
	RefreshAdminDisplay();
}

void UMNA_HostAdminWidget::HandleLobbyRosterUpdated()
{
	RefreshAdminDisplay();
}

void UMNA_HostAdminWidget::HandlePlayerPermissionsUpdated(const TArray<FMNA_PlayerPermissionRecord>& UpdatedPermissions)
{
	RefreshAdminDisplay();
}

void UMNA_HostAdminWidget::HandleHostBanListUpdated(const TArray<FMNA_HostBanRecord>& UpdatedBans)
{
	LastRenderedBanSignature.Reset();
	RefreshAdminDisplay();
}

void UMNA_HostAdminWidget::HandleRoomBaseSettingsUpdated(const FMNA_RoomBaseSettings& UpdatedSettings)
{
	// Only overwrite user draft if not dirty or when this broadcast confirms our own pending save request
	const bool bForceOverwrite = bAwaitingRoomSettingsSaveAck;
	if (bAwaitingRoomSettingsSaveAck) bAwaitingRoomSettingsSaveAck = false;
	SyncDraftSettingsFromReplicated(UpdatedSettings, bForceOverwrite);
	RefreshAdminDisplay();
}

void UMNA_HostAdminWidget::SyncDraftSettingsFromReplicated(const FMNA_RoomBaseSettings& SourceSettings, bool bForceOverwrite)
{
	const FString ReplicatedSig = MNA_HostAdminUI_Private::BuildSettingsSignature(SourceSettings);
	if (!bDraftInitialized || bForceOverwrite || (!bDraftDirty && LastSyncedReplicatedSettingsSignature != ReplicatedSig))
	{
		DraftRoomSettings = SourceSettings;
		bDraftInitialized = true;
		bDraftDirty = false;
		LastSyncedReplicatedSettingsSignature = ReplicatedSig;
	}
}

void UMNA_HostAdminWidget::RefreshDraftSettingsControls()
{
	bUpdatingControlsProgrammatically = true;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	const bool bCanEditRoomSettings = IsLocalViewerStrictHost() ||
		(!Config.bRestrictSettingsChangesToHost && IsLocalViewerHostOrModerator());
	const FNumberFormattingOptions NoGroupFmt = FNumberFormattingOptions::DefaultNoGrouping();

	if (RoomNameInputBox)
	{
		if (!RoomNameInputBox->HasKeyboardFocus() && RoomNameInputBox->GetText().ToString() != DraftRoomSettings.RoomName)
		{
			RoomNameInputBox->SetText(FText::FromString(DraftRoomSettings.RoomName));
		}
		RoomNameInputBox->SetIsReadOnly(!bCanEditRoomSettings);
	}

	if (MaxPlayersValueText)
	{
		MaxPlayersValueText->SetText(FText::Format(
			LOCTEXT("MaxPlayersValFormat", "{0} 人"),
			FText::AsNumber(DraftRoomSettings.MaxPlayers, &NoGroupFmt)));
	}
	if (SlowModeValueText)
	{
		SlowModeValueText->SetText(DraftRoomSettings.ChatSlowModeSeconds <= 0.01f
			? LOCTEXT("SlowModeOff", "关闭 (0秒)")
			: FText::Format(
				LOCTEXT("SecondsValFormat", "{0} 秒"),
				FText::FromString(FString::Printf(TEXT("%.0f"), DraftRoomSettings.ChatSlowModeSeconds))));
	}
	if (CountdownValueText)
	{
		CountdownValueText->SetText(FText::Format(
			LOCTEXT("SecondsValFormat", "{0} 秒"),
			FText::AsNumber(DraftRoomSettings.ReadyCountdownSeconds, &NoGroupFmt)));
	}
	if (GraceValueText)
	{
		GraceValueText->SetText(FText::Format(
			LOCTEXT("SecondsValFormat", "{0} 秒"),
			FText::FromString(FString::Printf(TEXT("%.0f"), DraftRoomSettings.ReconnectGraceSeconds))));
	}

	if (RoomLockedCheckBox)
	{
		RoomLockedCheckBox->SetIsChecked(DraftRoomSettings.bRoomLocked);
		RoomLockedCheckBox->SetIsEnabled(bCanEditRoomSettings);
	}
	if (AllowVoteCheckBox)
	{
		AllowVoteCheckBox->SetIsChecked(DraftRoomSettings.bAllowNonHostStartVote);
		AllowVoteCheckBox->SetIsEnabled(bCanEditRoomSettings);
	}
	if (AllowPingCheckBox)
	{
		AllowPingCheckBox->SetIsChecked(DraftRoomSettings.bAllowWorldPing);
		AllowPingCheckBox->SetIsEnabled(bCanEditRoomSettings);
	}
	if (HoldLateJoinersCheckBox)
	{
		HoldLateJoinersCheckBox->SetIsChecked(DraftRoomSettings.bHoldLateJoinersInSpectator);
		HoldLateJoinersCheckBox->SetIsEnabled(bCanEditRoomSettings);
	}

	const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	const int32 WaitingSpectatorCount = LobbyState ? LobbyState->GetWaitingSpectatorCount() : 0;
	const bool bViewerCanManage = IsLocalViewerHostOrModerator();
	if (DeploySpectatorsButton)
	{
		DeploySpectatorsButton->SetIsEnabled(bViewerCanManage && WaitingSpectatorCount > 0);
	}
	if (DeploySpectatorsButtonLabel)
	{
		DeploySpectatorsButtonLabel->SetText(WaitingSpectatorCount > 0
			? FText::Format(
				LOCTEXT("DeploySpectatorsWaitingFormat", "[部署] 一键部署观战席等待玩家上场 (当前 {0} 人等待)"),
				FText::AsNumber(WaitingSpectatorCount, &NoGroupFmt))
			: LOCTEXT("DeploySpectatorsNone", "[部署] 观战席当前无等待部署的中途加入玩家"));
	}

	if (MaxPlayersMinusButton) MaxPlayersMinusButton->SetIsEnabled(bCanEditRoomSettings);
	if (MaxPlayersPlusButton) MaxPlayersPlusButton->SetIsEnabled(bCanEditRoomSettings);
	if (SlowModeMinusButton) SlowModeMinusButton->SetIsEnabled(bCanEditRoomSettings);
	if (SlowModePlusButton) SlowModePlusButton->SetIsEnabled(bCanEditRoomSettings);
	if (CountdownMinusButton) CountdownMinusButton->SetIsEnabled(bCanEditRoomSettings);
	if (CountdownPlusButton) CountdownPlusButton->SetIsEnabled(bCanEditRoomSettings);
	if (GraceMinusButton) GraceMinusButton->SetIsEnabled(bCanEditRoomSettings);
	if (GracePlusButton) GracePlusButton->SetIsEnabled(bCanEditRoomSettings);
	if (SaveRoomSettingsButton) SaveRoomSettingsButton->SetIsEnabled(bCanEditRoomSettings);

	if (SaveRoomSettingsButtonLabel)
	{
		if (!bCanEditRoomSettings)
		{
			SaveRoomSettingsButtonLabel->SetText(LOCTEXT("SaveSettingsLockedHostOnly", "[锁定] 仅房主可修改并保存全服房间设置"));
		}
		else if (bAwaitingRoomSettingsSaveAck)
		{
			SaveRoomSettingsButtonLabel->SetText(LOCTEXT("SaveSettingsPendingAck", "[同步中] 正在等待服务器确认房间设置..."));
		}
		else if (bDraftDirty)
		{
			SaveRoomSettingsButtonLabel->SetText(LOCTEXT("SaveSettingsDirty", "[保存] 立即保存并同步全服房间设置（有未保存修改）"));
		}
		else
		{
			SaveRoomSettingsButtonLabel->SetText(LOCTEXT("SaveSettingsDefault", "[保存] 立即保存并同步全服房间设置"));
		}
	}

	bUpdatingControlsProgrammatically = false;
}

void UMNA_HostAdminWidget::RefreshAdminDisplay()
{
	EnsureWidgetHierarchyBuilt();

	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	const bool bViewerIsStrictHost = IsLocalViewerStrictHost();
	const bool bViewerCanManage = IsLocalViewerHostOrModerator();

	if (IdentityBadgeText && IdentityBadgeBorder)
	{
		if (bViewerIsStrictHost)
		{
			IdentityBadgeText->SetText(LOCTEXT("IdentityHost", "当前窗口身份：★ 房主（最高权限 · 可管控全员与房间设置）"));
			IdentityBadgeText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.90f, 0.42f, 1.0f)));
			IdentityBadgeBorder->SetBrushColor(FLinearColor(0.24f, 0.17f, 0.03f, 0.96f));
		}
		else if (bViewerCanManage)
		{
			IdentityBadgeText->SetText(LOCTEXT("IdentityModerator", "当前窗口身份：[协管] 协管员（副管理 · 可管理普通玩家）"));
			IdentityBadgeText->SetColorAndOpacity(FSlateColor(FLinearColor(0.52f, 0.92f, 1.0f, 1.0f)));
			IdentityBadgeBorder->SetBrushColor(FLinearColor(0.04f, 0.18f, 0.28f, 0.96f));
		}
		else
		{
			IdentityBadgeText->SetText(LOCTEXT("IdentityMemberReadOnly", "当前窗口身份：[只读] 普通玩家（仅房主可修改 · 当前只读浏览）"));
			IdentityBadgeText->SetColorAndOpacity(FSlateColor(FLinearColor(0.82f, 0.88f, 0.96f, 1.0f)));
			IdentityBadgeBorder->SetBrushColor(FLinearColor(0.10f, 0.13f, 0.20f, 0.96f));
		}
	}

	if (LobbyState)
	{
		SyncDraftSettingsFromReplicated(LobbyState->GetRoomBaseSettings(), false);
	}
	else if (!bDraftInitialized)
	{
		bDraftInitialized = true;
	}

	RefreshDraftSettingsControls();
	RebuildOnlinePlayersSection(LobbyState, bViewerIsStrictHost, bViewerCanManage);
	RebuildBanListSection(LobbyState, bViewerCanManage);
}

void UMNA_HostAdminWidget::RebuildOnlinePlayersSection(
	UMNA_LobbyStateComponent* LobbyState,
	bool bViewerIsStrictHost,
	bool bViewerCanManage)
{
	if (!OnlinePlayersListBox || !WidgetTree) return;

	const UWorld* World = GetWorld();
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	const APlayerController* OwningPC = GetOwningPlayer();
	const FString ViewerStableId = (OwningPC && OwningPC->PlayerState)
		? UMNA_IdentityLibrary::ResolvePlayerStableId(OwningPC->PlayerState)
		: FString();
	const double CurrentServerTime = LobbyState ? LobbyState->GetServerWorldTimeSecondsSafe() : 0.0;
	const bool bAllowModerator = UMNA_DeveloperSettings::GetActiveConfig().bAllowModeratorRole;

	FString NewRosterSig = FString::Printf(TEXT("%d|%d|%d|"), bViewerIsStrictHost ? 1 : 0, bViewerCanManage ? 1 : 0, bAllowModerator ? 1 : 0);
	if (GS)
	{
		for (const APlayerState* PS : GS->PlayerArray)
		{
			if (!IsValid(PS) || PS->IsActorBeingDestroyed() || PS->IsInactive()) continue;
			const FString Pid = UMNA_IdentityLibrary::ResolvePlayerStableId(PS);
			const FString VerifiedNick = MNA_HostAdminUI_Private::ResolveDisplayNickname(PS);
			const FMNA_PlayerPermissionRecord Perm = LobbyState ? LobbyState->GetEffectivePlayerPermission(Pid) : FMNA_PlayerPermissionRecord();
			float RemMuteSec = 0.0f;
			const bool bCanSendChatEffective = LobbyState
				? LobbyState->CanPlayerSendChat(Pid, RemMuteSec)
				: (Perm.bCanSendChat && Perm.ChatMutedUntilServerTime <= CurrentServerTime);
			const UMNA_LobbyPlayerComponent* SpecComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS);
			const int32 SpecFlag = (SpecComp && SpecComp->IsSpectating())
				? (SpecComp->IsWaitingForLateJoinDeploy() ? 2 : 1)
				: (PS->IsOnlyASpectator() ? 3 : 0);
			NewRosterSig += FString::Printf(TEXT("[%s:%s:%d:%d:%d:%d:%d:%d]"),
				*Pid,
				*VerifiedNick,
				static_cast<int32>(Perm.Role),
				bCanSendChatEffective ? 1 : 0,
				Perm.bCanPlaceWorldPing ? 1 : 0,
				Perm.bCanInitiateVote ? 1 : 0,
				(LobbyState && LobbyState->IsPlayerLobbyHost(PS)) ? 1 : 0,
				SpecFlag);
		}
	}

	if (NewRosterSig == LastRenderedRosterSignature && OnlinePlayersListBox->GetChildrenCount() > 0) return;
	LastRenderedRosterSignature = NewRosterSig;

	OnlinePlayersListBox->ClearChildren();
	OnlineRowActionProxies.Reset();

	int32 DisplayedCount = 0;
	if (GS)
	{
		for (APlayerState* PS : GS->PlayerArray)
		{
			if (!IsValid(PS) || PS->IsActorBeingDestroyed() || PS->IsInactive()) continue;
			++DisplayedCount;

			const FString PlayerStableId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS);
			const FString ShortStableId = UMNA_IdentityLibrary::FormatShortStableId(PlayerStableId);
			const FString Nickname = MNA_HostAdminUI_Private::ResolveDisplayNickname(PS);

			const bool bRowIsHost = LobbyState ? LobbyState->IsPlayerLobbyHost(PS) : false;
			const FMNA_PlayerPermissionRecord Perm = LobbyState ? LobbyState->GetEffectivePlayerPermission(PlayerStableId) : FMNA_PlayerPermissionRecord();
			float RemainingMuteSecs = 0.0f;
			const bool bCanSendChatEffective = LobbyState ? LobbyState->CanPlayerSendChat(PlayerStableId, RemainingMuteSecs) : true;

			FText RoleBadge = LOCTEXT("RoleBadgeMember", "[普通]");
			FLinearColor RoleColor(0.62f, 0.86f, 1.0f, 1.0f);
			if (bRowIsHost || Perm.Role == EMNA_PlayerPrivilegeRole::Host)
			{
				RoleBadge = LOCTEXT("RoleBadgeHost", "[房主]");
				RoleColor = FLinearColor(1.0f, 0.86f, 0.32f, 1.0f);
			}
			else if (Perm.Role == EMNA_PlayerPrivilegeRole::Moderator)
			{
				RoleBadge = LOCTEXT("RoleBadgeModerator", "[协管]");
				RoleColor = FLinearColor(0.36f, 0.96f, 0.88f, 1.0f);
			}
			else if (Perm.Role == EMNA_PlayerPrivilegeRole::Restricted || !bCanSendChatEffective || !Perm.bCanPlaceWorldPing || !Perm.bCanInitiateVote)
			{
				RoleBadge = LOCTEXT("RoleBadgeRestricted", "[受限]");
				RoleColor = FLinearColor(1.0f, 0.64f, 0.34f, 1.0f);
			}

			UBorder* RowBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
			RowBorder->SetBrushColor(bRowIsHost
				? FLinearColor(0.11f, 0.095f, 0.035f, 0.94f)
				: FLinearColor(0.06f, 0.095f, 0.175f, 0.94f));
			RowBorder->SetPadding(FMargin(12.0f, 9.0f));
			if (UVerticalBoxSlot* RowSlot = OnlinePlayersListBox->AddChildToVerticalBox(RowBorder))
			{
				RowSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
			}

			UVerticalBox* RowVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
			RowBorder->SetContent(RowVBox);

			UHorizontalBox* TopLineHBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
			RowVBox->AddChildToVerticalBox(TopLineHBox);

			const FString SelfSuffix = (!ViewerStableId.IsEmpty() && ViewerStableId == PlayerStableId)
				? LOCTEXT("SelfWindowSuffix", "（当前窗口）").ToString()
				: FString();
			const UMNA_LobbyPlayerComponent* RowLobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS);
			FString SpectatorSuffix;
			if (RowLobbyComp && RowLobbyComp->IsSpectating())
			{
				SpectatorSuffix = (RowLobbyComp->IsWaitingForLateJoinDeploy()
					? LOCTEXT("SpectatorWaitingDeploySuffix", "  [观战待部署]")
					: LOCTEXT("SpectatingSuffix", "  [观战中]")).ToString();
			}
			else if (PS->IsOnlyASpectator())
			{
				SpectatorSuffix = LOCTEXT("SpectatingSuffix", "  [观战中]").ToString();
			}

			UTextBlock* PlayerTitle = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			PlayerTitle->SetText(FText::Format(
				LOCTEXT("OnlinePlayerRowTitleFormat", "{0}  {1}{2}{3}   ·   ID: {4}"),
				RoleBadge,
				FText::FromString(Nickname),
				FText::FromString(SelfSuffix),
				FText::FromString(SpectatorSuffix),
				FText::FromString(ShortStableId)));
			PlayerTitle->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 15));
			PlayerTitle->SetColorAndOpacity(FSlateColor(RoleColor));
			PlayerTitle->SetAutoWrapText(true);
			if (UHorizontalBoxSlot* InfoSlot = TopLineHBox->AddChildToHorizontalBox(PlayerTitle))
			{
				InfoSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				InfoSlot->SetVerticalAlignment(VAlign_Center);
			}

			if (bRowIsHost)
			{
				UTextBlock* HostImmuneNote = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
				HostImmuneNote->SetText(LOCTEXT("HostImmuneNote", "★ 房主拥有最高权限（全功能始终开启，免疫踢出 / 拉黑 / 禁言 / 限权）"));
				HostImmuneNote->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 13));
				HostImmuneNote->SetColorAndOpacity(FSlateColor(FLinearColor(0.95f, 0.84f, 0.48f, 1.0f)));
				HostImmuneNote->SetAutoWrapText(true);
				if (UVerticalBoxSlot* NoteSlot = RowVBox->AddChildToVerticalBox(HostImmuneNote))
				{
					NoteSlot->SetPadding(FMargin(0.0f, 5.0f, 0.0f, 0.0f));
				}
				continue;
			}

			const bool bRowIsModerator = (Perm.Role == EMNA_PlayerPrivilegeRole::Moderator);
			const bool bRowIsSelf = (!ViewerStableId.IsEmpty() && ViewerStableId == PlayerStableId);
			const bool bCanManageThisRow = bViewerIsStrictHost || (bViewerCanManage && !bRowIsModerator && !bRowIsSelf);

			// UWrapBox wraps all 7 action buttons cleanly on 720p / high-DPI viewports without clipping Kick/Ban
			UWrapBox* ActionRowWrapBox = WidgetTree->ConstructWidget<UWrapBox>(UWrapBox::StaticClass());
			ActionRowWrapBox->SetInnerSlotPadding(FVector2D(6.0f, 6.0f));
			if (UVerticalBoxSlot* ActSlot = RowVBox->AddChildToVerticalBox(ActionRowWrapBox))
			{
				ActSlot->SetPadding(FMargin(0.0f, 7.0f, 0.0f, 0.0f));
			}

			auto AddBoundRowButton = [&](EMNA_HostAdminRowActionType ActionType, const FText& BtnText, const FLinearColor& Fill, const FLinearColor& Outline, bool bEnabled)
			{
				UButton* Btn = MNA_HostAdminUI_Private::ConstructActionPillButton(
					WidgetTree, NAME_None, BtnText, Fill, Outline, 13);
				Btn->SetIsEnabled(bEnabled);

				UMNA_HostAdminRowActionProxy* Proxy = NewObject<UMNA_HostAdminRowActionProxy>(this);
				Proxy->Setup(this, ActionType, PlayerStableId, Nickname);
				OnlineRowActionProxies.Add(Proxy);
				Btn->OnClicked.AddDynamic(Proxy, &UMNA_HostAdminRowActionProxy::HandleButtonClicked);

				if (UWrapBoxSlot* BtnSlot = ActionRowWrapBox->AddChildToWrapBox(Btn))
				{
					BtnSlot->SetVerticalAlignment(VAlign_Center);
				}
			};

			AddBoundRowButton(
				EMNA_HostAdminRowActionType::ToggleChat,
				bCanSendChatEffective ? LOCTEXT("BtnChatAllow", "发言: 允许") : LOCTEXT("BtnChatMuted", "发言: 已禁言"),
				bCanSendChatEffective ? FLinearColor(0.08f, 0.34f, 0.22f, 0.95f) : FLinearColor(0.46f, 0.16f, 0.10f, 0.96f),
				bCanSendChatEffective ? FLinearColor(0.28f, 0.85f, 0.54f, 0.90f) : FLinearColor(0.95f, 0.45f, 0.28f, 0.95f),
				bCanManageThisRow);

			AddBoundRowButton(
				EMNA_HostAdminRowActionType::TogglePing,
				Perm.bCanPlaceWorldPing ? LOCTEXT("BtnPingAllow", "标点: 允许") : LOCTEXT("BtnPingBlocked", "标点: 已禁止"),
				Perm.bCanPlaceWorldPing ? FLinearColor(0.08f, 0.30f, 0.40f, 0.95f) : FLinearColor(0.42f, 0.18f, 0.12f, 0.96f),
				Perm.bCanPlaceWorldPing ? FLinearColor(0.28f, 0.78f, 0.98f, 0.90f) : FLinearColor(0.92f, 0.46f, 0.30f, 0.95f),
				bCanManageThisRow);

			AddBoundRowButton(
				EMNA_HostAdminRowActionType::ToggleVote,
				Perm.bCanInitiateVote ? LOCTEXT("BtnVoteAllow", "发起投票: 允许") : LOCTEXT("BtnVoteBlocked", "发起投票: 已禁止"),
				Perm.bCanInitiateVote ? FLinearColor(0.10f, 0.28f, 0.42f, 0.95f) : FLinearColor(0.42f, 0.18f, 0.12f, 0.96f),
				Perm.bCanInitiateVote ? FLinearColor(0.36f, 0.72f, 0.98f, 0.90f) : FLinearColor(0.92f, 0.46f, 0.30f, 0.95f),
				bCanManageThisRow);

			if (bAllowModerator)
			{
				AddBoundRowButton(
					EMNA_HostAdminRowActionType::ToggleModerator,
					bRowIsModerator ? LOCTEXT("BtnModRevoke", "协管: 取消协管") : LOCTEXT("BtnModGrant", "协管: 设为协管"),
					bRowIsModerator ? FLinearColor(0.16f, 0.36f, 0.44f, 0.96f) : FLinearColor(0.14f, 0.18f, 0.30f, 0.95f),
					FLinearColor(0.42f, 0.86f, 0.96f, 0.90f),
					bViewerIsStrictHost);
			}

			AddBoundRowButton(
				EMNA_HostAdminRowActionType::TransferHost,
				LOCTEXT("BtnTransferHost", "移交房主"),
				FLinearColor(0.36f, 0.26f, 0.05f, 0.96f),
				FLinearColor(0.96f, 0.76f, 0.22f, 0.95f),
				bViewerIsStrictHost);

			AddBoundRowButton(
				EMNA_HostAdminRowActionType::KickPlayer,
				LOCTEXT("BtnKickPlayer", "踢出"),
				FLinearColor(0.46f, 0.20f, 0.08f, 0.96f),
				FLinearColor(0.98f, 0.54f, 0.24f, 0.95f),
				bCanManageThisRow);

			AddBoundRowButton(
				EMNA_HostAdminRowActionType::BanPlayer,
				LOCTEXT("BtnBanPlayer", "拉黑封禁"),
				FLinearColor(0.48f, 0.10f, 0.14f, 0.98f),
				FLinearColor(1.0f, 0.32f, 0.36f, 0.96f),
				bViewerIsStrictHost);
		}
	}

	if (OnlineSectionSummaryText)
	{
		const FNumberFormattingOptions NoGroupFmt = FNumberFormattingOptions::DefaultNoGrouping();
		OnlineSectionSummaryText->SetText(FText::Format(
			LOCTEXT("OnlineSectionSummaryFormat", "[在线] 在线玩家权限管控区（当前在线 {0} 人 · 支持逐人禁言/禁标点/禁发起投票/移交房主/踢出/拉黑）"),
			FText::AsNumber(DisplayedCount, &NoGroupFmt)));
	}

	if (DisplayedCount == 0)
	{
		UTextBlock* EmptyText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		EmptyText->SetText(LOCTEXT("OnlinePlayersEmpty", "当前暂无在线玩家记录。"));
		EmptyText->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 14));
		EmptyText->SetColorAndOpacity(FSlateColor(FLinearColor(0.76f, 0.82f, 0.92f, 1.0f)));
		OnlinePlayersListBox->AddChildToVerticalBox(EmptyText);
	}
}

void UMNA_HostAdminWidget::RebuildBanListSection(UMNA_LobbyStateComponent* LobbyState, bool bViewerCanManage)
{
	if (!BanListBox || !WidgetTree) return;

	const bool bViewerIsStrictHost = IsLocalViewerStrictHost();
	const TArray<FMNA_HostBanRecord> EmptyBans;
	const TArray<FMNA_HostBanRecord>* BansPtr = &EmptyBans;

	const bool bIsAuthorityLobby = LobbyState && LobbyState->GetOwner() && LobbyState->GetOwner()->HasAuthority();
	if (bIsAuthorityLobby)
	{
		BansPtr = &LobbyState->GetHostBanRecords();
	}
	else
	{
		const UMNA_ChatControllerComponent* ChatCtrl = BoundChatController.Get();
		if (!IsValid(ChatCtrl))
		{
			if (const APlayerController* OwningPC = GetOwningPlayer())
			{
				ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(OwningPC);
			}
		}

		if (IsValid(ChatCtrl))
		{
			BansPtr = &ChatCtrl->GetCachedHostBanRecords();
		}
		else if (LobbyState)
		{
			BansPtr = &LobbyState->GetHostBanRecords();
		}
	}

	const TArray<FMNA_HostBanRecord>& Bans = *BansPtr;

	FString NewBanSig = FString::Printf(TEXT("%d|%d|"), bViewerIsStrictHost ? 1 : 0, bViewerCanManage ? 1 : 0);
	for (const FMNA_HostBanRecord& Entry : Bans)
	{
		NewBanSig += FString::Printf(TEXT("[%s:%s:%s]"), *Entry.StablePlayerId, *Entry.Nickname, *Entry.Reason);
	}

	if (NewBanSig == LastRenderedBanSignature && BanListBox->GetChildrenCount() > 0) return;
	LastRenderedBanSignature = NewBanSig;

	BanListBox->ClearChildren();
	BanRowActionProxies.Reset();

	if (BanSectionSummaryText)
	{
		const FNumberFormattingOptions NoGroupFmt = FNumberFormattingOptions::DefaultNoGrouping();
		BanSectionSummaryText->SetText(FText::Format(
			LOCTEXT("BanSectionSummaryFormat", "[黑名单] 黑名单封禁管理区（共 {0} 条封禁记录 · 被拉黑玩家在 PreLogin 阶段直接拒绝连接）"),
			FText::AsNumber(Bans.Num(), &NoGroupFmt)));
	}

	if (Bans.Num() == 0)
	{
		UTextBlock* EmptyBanText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		EmptyBanText->SetText(bViewerCanManage
			? LOCTEXT("BanListEmptyAdmin", "当前黑名单为空。房主点击玩家行的 [拉黑封禁] 或输入 /ban <玩家> 即可将其永久拦截至解除拉黑。")
			: LOCTEXT("BanListRestrictedReadOnly", "黑名单记录仅对房间房主与授权协管员可见。"));
		EmptyBanText->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 14));
		EmptyBanText->SetColorAndOpacity(FSlateColor(FLinearColor(0.76f, 0.82f, 0.90f, 1.0f)));
		EmptyBanText->SetAutoWrapText(true);
		BanListBox->AddChildToVerticalBox(EmptyBanText);
		return;
	}

	for (const FMNA_HostBanRecord& Entry : Bans)
	{
		UBorder* BanRowBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		BanRowBorder->SetBrushColor(FLinearColor(0.11f, 0.055f, 0.08f, 0.94f));
		BanRowBorder->SetPadding(FMargin(12.0f, 8.0f));
		if (UVerticalBoxSlot* RowSlot = BanListBox->AddChildToVerticalBox(BanRowBorder))
		{
			RowSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 6.0f));
		}

		UHorizontalBox* RowHBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		BanRowBorder->SetContent(RowHBox);

		const FText BanNickText = Entry.Nickname.IsEmpty() ? LOCTEXT("UnknownNickname", "未知") : FText::FromString(Entry.Nickname);
		const FText BanReasonText = Entry.Reason.IsEmpty() ? LOCTEXT("DefaultBanReason", "房主封禁") : FText::FromString(Entry.Reason);
		const FString ShortBanId = UMNA_IdentityLibrary::FormatShortStableId(Entry.StablePlayerId);

		UTextBlock* BanInfoText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		BanInfoText->SetText(FText::Format(
			LOCTEXT("BanRowInfoFormat", "昵称：{0}   |   ID：{1}   |   原因：{2}"),
			BanNickText,
			FText::FromString(ShortBanId),
			BanReasonText));
		BanInfoText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 14));
		BanInfoText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.80f, 0.80f, 1.0f)));
		BanInfoText->SetAutoWrapText(true);
		if (UHorizontalBoxSlot* InfoSlot = RowHBox->AddChildToHorizontalBox(BanInfoText))
		{
			InfoSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			InfoSlot->SetVerticalAlignment(VAlign_Center);
			InfoSlot->SetPadding(FMargin(0.0f, 0.0f, 10.0f, 0.0f));
		}

		UButton* UnbanBtn = MNA_HostAdminUI_Private::ConstructActionPillButton(
			WidgetTree,
			NAME_None,
			LOCTEXT("BtnUnbanPlayer", "解除拉黑"),
			FLinearColor(0.10f, 0.40f, 0.24f, 0.96f),
			FLinearColor(0.32f, 0.90f, 0.56f, 0.94f),
			14);
		UnbanBtn->SetIsEnabled(bViewerIsStrictHost);

		UMNA_HostAdminRowActionProxy* Proxy = NewObject<UMNA_HostAdminRowActionProxy>(this);
		Proxy->Setup(this, EMNA_HostAdminRowActionType::UnbanPlayer, Entry.StablePlayerId, Entry.Nickname);
		BanRowActionProxies.Add(Proxy);
		UnbanBtn->OnClicked.AddDynamic(Proxy, &UMNA_HostAdminRowActionProxy::HandleButtonClicked);

		if (UHorizontalBoxSlot* BtnSlot = RowHBox->AddChildToHorizontalBox(UnbanBtn))
		{
			BtnSlot->SetVerticalAlignment(VAlign_Center);
		}
	}
}

void UMNA_HostAdminWidget::ExecuteRowAction(
	EMNA_HostAdminRowActionType ActionType,
	const FString& TargetStableId,
	const FString& TargetNickname)
{
	APlayerController* OwningPC = GetOwningPlayer();
	if (!OwningPC || TargetStableId.IsEmpty()) return;

	UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(OwningPC);
	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	if (!ChatCtrl || !LobbyState) return;

	FMNA_PlayerPermissionRecord UpdatedPerm = LobbyState->GetEffectivePlayerPermission(TargetStableId);
	if (UpdatedPerm.LastKnownNickname.IsEmpty()) UpdatedPerm.LastKnownNickname = TargetNickname;

	// Set pending text BEFORE Server RPC so synchronous ListenServer callbacks are never overwritten
	if (SettingsStatusText)
	{
		SettingsStatusText->SetText(LOCTEXT("RowActionPendingFeedback", "已向服务器提交管理操作，等待服务器确认..."));
		SettingsStatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.55f, 0.88f, 1.0f, 1.0f)));
	}

	switch (ActionType)
	{
	case EMNA_HostAdminRowActionType::ToggleChat:
	{
		float MuteRemaining = 0.0f;
		const bool bCurrentlyAllowed = LobbyState->CanPlayerSendChat(TargetStableId, MuteRemaining);
		UpdatedPerm.bCanSendChat = !bCurrentlyAllowed;
		UpdatedPerm.ChatMutedUntilServerTime = 0.0;
		ChatCtrl->ServerHostSetPlayerPermissions(UpdatedPerm);
		break;
	}
	case EMNA_HostAdminRowActionType::TogglePing:
	{
		UpdatedPerm.bCanPlaceWorldPing = !UpdatedPerm.bCanPlaceWorldPing;
		ChatCtrl->ServerHostSetPlayerPermissions(UpdatedPerm);
		break;
	}
	case EMNA_HostAdminRowActionType::ToggleVote:
	{
		UpdatedPerm.bCanInitiateVote = !UpdatedPerm.bCanInitiateVote;
		ChatCtrl->ServerHostSetPlayerPermissions(UpdatedPerm);
		break;
	}
	case EMNA_HostAdminRowActionType::ToggleModerator:
	{
		UpdatedPerm.Role = (UpdatedPerm.Role == EMNA_PlayerPrivilegeRole::Moderator)
			? EMNA_PlayerPrivilegeRole::Member
			: EMNA_PlayerPrivilegeRole::Moderator;
		if (UpdatedPerm.Role == EMNA_PlayerPrivilegeRole::Moderator)
		{
			UpdatedPerm.bCanSendChat = true;
			UpdatedPerm.bCanPlaceWorldPing = true;
			UpdatedPerm.bCanInitiateVote = true;
			UpdatedPerm.bCanToggleReady = true;
			UpdatedPerm.ChatMutedUntilServerTime = 0.0;
		}
		ChatCtrl->ServerHostSetPlayerPermissions(UpdatedPerm);
		break;
	}
	case EMNA_HostAdminRowActionType::TransferHost:
	{
		ChatCtrl->ServerTransferHost(TargetStableId);
		break;
	}
	case EMNA_HostAdminRowActionType::KickPlayer:
	{
		ChatCtrl->ServerHostKickPlayer(TargetStableId, LOCTEXT("KickFromAdminReason", "已被房主通过管理面板移出房间").ToString());
		break;
	}
	case EMNA_HostAdminRowActionType::BanPlayer:
	{
		ChatCtrl->ServerHostBanPlayer(TargetStableId, TargetNickname, LOCTEXT("BanFromAdminReason", "已被房主通过管理面板拉黑封禁").ToString());
		break;
	}
	case EMNA_HostAdminRowActionType::UnbanPlayer:
	{
		ChatCtrl->ServerHostUnbanPlayer(TargetStableId);
		break;
	}
	default:
		break;
	}
}

void UMNA_HostAdminWidget::HandleCloseButtonClicked()
{
	ClosePanel();
}

void UMNA_HostAdminWidget::HandleRoomNameTextChanged(const FText& NewText)
{
	if (bUpdatingControlsProgrammatically) return;
	DraftRoomSettings.RoomName = UMNA_IdentityLibrary::TruncateUtf16Safe(NewText.ToString(), 48);
	bDraftDirty = true;
	RefreshDraftSettingsControls();
}

void UMNA_HostAdminWidget::HandleMaxPlayersMinusClicked()
{
	DraftRoomSettings.MaxPlayers = FMath::Clamp(DraftRoomSettings.MaxPlayers - 1, 1, 64);
	bDraftDirty = true;
	RefreshDraftSettingsControls();
}

void UMNA_HostAdminWidget::HandleMaxPlayersPlusClicked()
{
	DraftRoomSettings.MaxPlayers = FMath::Clamp(DraftRoomSettings.MaxPlayers + 1, 1, 64);
	bDraftDirty = true;
	RefreshDraftSettingsControls();
}

void UMNA_HostAdminWidget::HandleRoomLockedCheckChanged(bool bIsChecked)
{
	if (bUpdatingControlsProgrammatically) return;
	DraftRoomSettings.bRoomLocked = bIsChecked;
	bDraftDirty = true;
	RefreshDraftSettingsControls();
}

void UMNA_HostAdminWidget::HandleAllowVoteCheckChanged(bool bIsChecked)
{
	if (bUpdatingControlsProgrammatically) return;
	DraftRoomSettings.bAllowNonHostStartVote = bIsChecked;
	bDraftDirty = true;
	RefreshDraftSettingsControls();
}

void UMNA_HostAdminWidget::HandleAllowPingCheckChanged(bool bIsChecked)
{
	if (bUpdatingControlsProgrammatically) return;
	DraftRoomSettings.bAllowWorldPing = bIsChecked;
	bDraftDirty = true;
	RefreshDraftSettingsControls();
}

void UMNA_HostAdminWidget::HandleHoldLateJoinersCheckChanged(bool bIsChecked)
{
	if (bUpdatingControlsProgrammatically) return;
	DraftRoomSettings.bHoldLateJoinersInSpectator = bIsChecked;
	bDraftDirty = true;
	RefreshDraftSettingsControls();
}

void UMNA_HostAdminWidget::HandleDeploySpectatorsClicked()
{
	APlayerController* OwningPC = GetOwningPlayer();
	if (!OwningPC) return;

	if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(OwningPC))
	{
		// Set pending text BEFORE Server RPC so synchronous ListenServer feedback is not overwritten
		if (SettingsStatusText)
		{
			SettingsStatusText->SetText(LOCTEXT("DeployPendingAck", "[部署] 已向服务器发送观战席部署请求，等待服务器确认..."));
			SettingsStatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.55f, 0.88f, 1.0f, 1.0f)));
		}
		ChatCtrl->RequestHostDeployWaitingSpectators();
	}
	RefreshDraftSettingsControls();
}

void UMNA_HostAdminWidget::HandleSlowModeMinusClicked()
{
	const float Step = DraftRoomSettings.ChatSlowModeSeconds <= 5.0f ? 1.0f : 5.0f;
	DraftRoomSettings.ChatSlowModeSeconds = FMath::Clamp(DraftRoomSettings.ChatSlowModeSeconds - Step, 0.0f, 60.0f);
	bDraftDirty = true;
	RefreshDraftSettingsControls();
}

void UMNA_HostAdminWidget::HandleSlowModePlusClicked()
{
	const float Step = DraftRoomSettings.ChatSlowModeSeconds < 5.0f ? 1.0f : 5.0f;
	DraftRoomSettings.ChatSlowModeSeconds = FMath::Clamp(DraftRoomSettings.ChatSlowModeSeconds + Step, 0.0f, 60.0f);
	bDraftDirty = true;
	RefreshDraftSettingsControls();
}

void UMNA_HostAdminWidget::HandleCountdownMinusClicked()
{
	DraftRoomSettings.ReadyCountdownSeconds = FMath::Clamp(DraftRoomSettings.ReadyCountdownSeconds - 1, 0, 30);
	bDraftDirty = true;
	RefreshDraftSettingsControls();
}

void UMNA_HostAdminWidget::HandleCountdownPlusClicked()
{
	DraftRoomSettings.ReadyCountdownSeconds = FMath::Clamp(DraftRoomSettings.ReadyCountdownSeconds + 1, 0, 30);
	bDraftDirty = true;
	RefreshDraftSettingsControls();
}

void UMNA_HostAdminWidget::HandleGraceMinusClicked()
{
	DraftRoomSettings.ReconnectGraceSeconds = FMath::Clamp(DraftRoomSettings.ReconnectGraceSeconds - 15.0f, 0.0f, 600.0f);
	bDraftDirty = true;
	RefreshDraftSettingsControls();
}

void UMNA_HostAdminWidget::HandleGracePlusClicked()
{
	DraftRoomSettings.ReconnectGraceSeconds = FMath::Clamp(DraftRoomSettings.ReconnectGraceSeconds + 15.0f, 0.0f, 600.0f);
	bDraftDirty = true;
	RefreshDraftSettingsControls();
}

void UMNA_HostAdminWidget::HandleSaveRoomSettingsClicked()
{
	APlayerController* OwningPC = GetOwningPlayer();
	if (!OwningPC) return;

	if (RoomNameInputBox)
	{
		DraftRoomSettings.RoomName = UMNA_IdentityLibrary::TruncateUtf16Safe(RoomNameInputBox->GetText().ToString().TrimStartAndEnd(), 48);
	}
	if (DraftRoomSettings.RoomName.IsEmpty())
	{
		DraftRoomSettings.RoomName = LOCTEXT("DefaultRoomNameFallback", "MultiNetArch 联机房间").ToString();
	}

	if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(OwningPC))
	{
		// Set pending flag & text BEFORE Server RPC so synchronous ListenServer ack is preserved cleanly
		bAwaitingRoomSettingsSaveAck = true;
		if (SettingsStatusText)
		{
			SettingsStatusText->SetText(LOCTEXT("SaveSettingsPendingStatus", "已提交全服房间设置，正在等待服务器校验与确认..."));
			SettingsStatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.55f, 0.88f, 1.0f, 1.0f)));
		}
		ChatCtrl->ServerHostUpdateRoomBaseSettings(DraftRoomSettings);
	}
	RefreshDraftSettingsControls();
}

#undef LOCTEXT_NAMESPACE
