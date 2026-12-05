// Copyright Cooker Team. All Rights Reserved.

#include "UI/MNA_SpectatorHUDWidget.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Styling/CoreStyle.h"
#include "TimerManager.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MNA_SpectatorHUDWidget"

UMNA_SpectatorHUDWidget::UMNA_SpectatorHUDWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

TSharedRef<SWidget> UMNA_SpectatorHUDWidget::RebuildWidget()
{
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("GenericWhiteBox");

	TSharedRef<SWidget> RootOverlay = SNew(SOverlay)
		.Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Top)
		.Padding(FMargin(0.0f, 16.0f, 0.0f, 0.0f))
		[
			SAssignNew(OuterBannerBorder, SBorder)
			.Visibility(EVisibility::Collapsed)
			.BorderImage(WhiteBrush)
			.BorderBackgroundColor(FLinearColor(0.08f, 0.56f, 0.88f, 0.92f))
			.Padding(FMargin(2.0f))
			[
				SNew(SBorder)
				.BorderImage(WhiteBrush)
				.BorderBackgroundColor(FLinearColor(0.03f, 0.05f, 0.09f, 0.94f))
				.Padding(FMargin(18.0f, 12.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					[
						SAssignNew(HeaderTextBlock, STextBlock)
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
						.Justification(ETextJustify::Center)
						.ColorAndOpacity(FLinearColor(0.45f, 0.90f, 1.0f, 1.0f))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(0.0f, 4.0f, 0.0f, 8.0f)
					[
						SAssignNew(SublineTextBlock, STextBlock)
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 11))
						.Justification(ETextJustify::Center)
						.ColorAndOpacity(FLinearColor(0.84f, 0.91f, 0.98f, 1.0f))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(4.0f, 0.0f)
						[
							SAssignNew(PrevTeammateButton, SButton)
							.ButtonColorAndOpacity(FLinearColor(0.10f, 0.22f, 0.36f, 1.0f))
							.ContentPadding(FMargin(12.0f, 5.0f))
							.OnClicked(FOnClicked::CreateUObject(this, &UMNA_SpectatorHUDWidget::HandlePrevTeammateClicked))
							[
								SNew(STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
								.ColorAndOpacity(FLinearColor::White)
								.Text(LOCTEXT("PrevTeammateButton", "< 上一位队友 (Q)"))
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(4.0f, 0.0f)
						[
							SAssignNew(NextTeammateButton, SButton)
							.ButtonColorAndOpacity(FLinearColor(0.10f, 0.22f, 0.36f, 1.0f))
							.ContentPadding(FMargin(12.0f, 5.0f))
							.OnClicked(FOnClicked::CreateUObject(this, &UMNA_SpectatorHUDWidget::HandleNextTeammateClicked))
							[
								SNew(STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
								.ColorAndOpacity(FLinearColor::White)
								.Text(LOCTEXT("NextTeammateButton", "下一位队友 (E) >"))
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(4.0f, 0.0f)
						[
							SAssignNew(ExitSpectatorButton, SButton)
							.ButtonColorAndOpacity(FLinearColor(0.16f, 0.44f, 0.28f, 1.0f))
							.ContentPadding(FMargin(12.0f, 5.0f))
							.OnClicked(FOnClicked::CreateUObject(this, &UMNA_SpectatorHUDWidget::HandleExitSpectatorClicked))
							[
								SNew(STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
								.ColorAndOpacity(FLinearColor::White)
								.Text(LOCTEXT("ExitSpectatorButton", "[返回] 退出观战上场 (B)"))
							]
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(4.0f, 0.0f)
						[
							SAssignNew(DeployWaitingButton, SButton)
							.ButtonColorAndOpacity(FLinearColor(0.82f, 0.50f, 0.10f, 1.0f))
							.ContentPadding(FMargin(12.0f, 5.0f))
							.OnClicked(FOnClicked::CreateUObject(this, &UMNA_SpectatorHUDWidget::HandleDeployWaitingClicked))
							[
								SAssignNew(DeployButtonLabel, STextBlock)
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
								.ColorAndOpacity(FLinearColor::White)
								.Text(LOCTEXT("DeployWaitingDefaultButton", "[部署] 部署观战玩家上场"))
							]
						]
					]
				]
			]
		];

	SyncSlateWidgets();
	return RootOverlay;
}

void UMNA_SpectatorHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	TryBindStateDelegates();
	RefreshFromWorldState();

	if (UWorld* World = GetWorld())
	{
		if (!World->GetTimerManager().IsTimerActive(FallbackRefreshTimerHandle))
		{
			World->GetTimerManager().SetTimer(
				FallbackRefreshTimerHandle,
				this,
				&ThisClass::HandleFallbackRefreshTimer,
				0.5f,
				true);
		}
	}
}

void UMNA_SpectatorHUDWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FallbackRefreshTimerHandle);
	}
	UnbindStateDelegates();
	Super::NativeDestruct();
}

void UMNA_SpectatorHUDWidget::TryBindStateDelegates()
{
	UWorld* World = GetWorld();
	if (!World) return;

	if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World))
	{
		if (BoundLobbyState.Get() != LobbyState)
		{
			if (UMNA_LobbyStateComponent* OldLobbyState = BoundLobbyState.Get())
			{
				OldLobbyState->OnLobbyRosterChanged.RemoveDynamic(this, &ThisClass::HandleLobbyRosterChanged);
			}
			BoundLobbyState = LobbyState;
			LobbyState->OnLobbyRosterChanged.AddUniqueDynamic(this, &ThisClass::HandleLobbyRosterChanged);
		}
	}

	APlayerController* OwningPC = GetOwningPlayer();
	APlayerState* PS = IsValid(OwningPC) ? OwningPC->PlayerState.Get() : nullptr;
	UMNA_LobbyPlayerComponent* LocalLobbyComp = IsValid(PS) ? PS->FindComponentByClass<UMNA_LobbyPlayerComponent>() : nullptr;
	if (LocalLobbyComp && BoundLocalLobbyPlayer.Get() != LocalLobbyComp)
	{
		if (UMNA_LobbyPlayerComponent* OldPlayerComp = BoundLocalLobbyPlayer.Get())
		{
			OldPlayerComp->OnSpectatorStateChanged.RemoveDynamic(this, &ThisClass::HandleLocalSpectatorStateChanged);
		}
		BoundLocalLobbyPlayer = LocalLobbyComp;
		LocalLobbyComp->OnSpectatorStateChanged.AddUniqueDynamic(this, &ThisClass::HandleLocalSpectatorStateChanged);
	}
}

void UMNA_SpectatorHUDWidget::UnbindStateDelegates()
{
	if (UMNA_LobbyStateComponent* OldLobbyState = BoundLobbyState.Get())
	{
		OldLobbyState->OnLobbyRosterChanged.RemoveDynamic(this, &ThisClass::HandleLobbyRosterChanged);
	}
	BoundLobbyState.Reset();

	if (UMNA_LobbyPlayerComponent* OldPlayerComp = BoundLocalLobbyPlayer.Get())
	{
		OldPlayerComp->OnSpectatorStateChanged.RemoveDynamic(this, &ThisClass::HandleLocalSpectatorStateChanged);
	}
	BoundLocalLobbyPlayer.Reset();
}

void UMNA_SpectatorHUDWidget::HandleFallbackRefreshTimer()
{
	TryBindStateDelegates();
	RefreshFromWorldState();
}

void UMNA_SpectatorHUDWidget::HandleLobbyRosterChanged()
{
	TryBindStateDelegates();
	RefreshFromWorldState();
}

void UMNA_SpectatorHUDWidget::HandleLocalSpectatorStateChanged(UMNA_LobbyPlayerComponent* PlayerComp, bool bIsSpectating)
{
	RefreshFromWorldState();
}

void UMNA_SpectatorHUDWidget::RefreshFromWorldState()
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableSpectatorSystem)
	{
		ApplySpectatorViewState(false, false, FString(), false, 0);
		return;
	}

	APlayerController* OwningPC = GetOwningPlayer();
	UWorld* World = GetWorld();
	if (!IsValid(OwningPC) || !IsValid(World))
	{
		ApplySpectatorViewState(false, false, FString(), false, 0);
		return;
	}

	TryBindStateDelegates();

	UMNA_LobbyStateComponent* LobbyState = BoundLobbyState.IsValid() ? BoundLobbyState.Get() : UMNA_LobbyStateComponent::Get(World);
	APlayerState* PS = OwningPC->PlayerState;
	UMNA_LobbyPlayerComponent* LobbyComp = BoundLocalLobbyPlayer.IsValid()
		? BoundLocalLobbyPlayer.Get()
		: (IsValid(PS) ? PS->FindComponentByClass<UMNA_LobbyPlayerComponent>() : nullptr);

	const bool bIsSpectating = LobbyComp ? LobbyComp->IsSpectating() : false;
	const bool bWaitingDeploy = LobbyComp ? LobbyComp->IsWaitingForLateJoinDeploy() : false;
	const FString TargetNickname = LobbyComp ? LobbyComp->GetSpectatedTargetNickname() : FString();
	const bool bViewerCanDeploy = LobbyState ? LobbyState->CanControllerManagePlayers(OwningPC) : false;
	const int32 WaitingCount = LobbyState ? LobbyState->GetWaitingSpectatorCount() : 0;

	ApplySpectatorViewState(bIsSpectating, bWaitingDeploy, TargetNickname, bViewerCanDeploy, WaitingCount);
}

void UMNA_SpectatorHUDWidget::ApplySpectatorViewState(
	bool bInIsSpectating,
	bool bInWaitingForLateJoinDeploy,
	const FString& InTargetNickname,
	bool bInViewerCanDeploy,
	int32 InWaitingSpectatorCount)
{
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableSpectatorSystem)
	{
		bBannerVisible = false;
		bCachedIsSpectating = false;
		bCachedWaitingForDeploy = false;
		bCachedViewerCanDeploy = false;
		CachedWaitingCount = 0;
		CachedHeaderText.Reset();
		CachedSublineText.Reset();
		SyncSlateWidgets();
		return;
	}

	bCachedIsSpectating = bInIsSpectating;
	bCachedWaitingForDeploy = bInWaitingForLateJoinDeploy;
	bCachedViewerCanDeploy = bInViewerCanDeploy;
	CachedWaitingCount = FMath::Max(0, InWaitingSpectatorCount);

	const bool bShowHostDeployPrompt = bCachedViewerCanDeploy && CachedWaitingCount > 0;
	bBannerVisible = bCachedIsSpectating || bShowHostDeployPrompt;

	if (!bBannerVisible)
	{
		CachedHeaderText.Reset();
		CachedSublineText.Reset();
		SyncSlateWidgets();
		return;
	}

	const FNumberFormattingOptions NoGroupFmt = FNumberFormattingOptions::DefaultNoGrouping();

	if (bCachedIsSpectating)
	{
		const FText SafeTarget = InTargetNickname.IsEmpty()
			? LOCTEXT("FreeCamFallbackTarget", "自由视角 / 等待在场队友")
			: FText::FromString(InTargetNickname);
		CachedHeaderText = FText::Format(
			LOCTEXT("SpectatingHeaderFormat", "[观战] 正在观战：{0}"),
			SafeTarget).ToString();
		CachedSublineText = (bCachedWaitingForDeploy
			? LOCTEXT("WaitingForHostDeploySubline", "[等待] 对局进行中中途加入 · 正在观战席等待房主部署上场（按 [Q] / [E] 切换队友视角）")
			: LOCTEXT("VoluntarySpectatingSubline", "按 [Q] / [E] 切换队友视角 · 按 [B] 退出观战返回角色（呼出光标时亦可点击下方按钮）")).ToString();
	}
	else
	{
		CachedHeaderText = FText::Format(
			LOCTEXT("HostDeployHeaderFormat", "[等待] 有 {0} 名中途加入玩家正在观战席等待部署"),
			FText::AsNumber(CachedWaitingCount, &NoGroupFmt)).ToString();
		CachedSublineText = LOCTEXT(
			"HostDeploySubline",
			"房主可在聊天栏输入 /deploy、按 [H] 打开管理面板，或呼出光标后点击下方按钮部署上场").ToString();
	}

	CachedDeployLabelText = FText::Format(
		LOCTEXT("DeployWaitingCountButton", "[部署] 部署观战玩家上场 ({0})"),
		FText::AsNumber(CachedWaitingCount, &NoGroupFmt)).ToString();
	SyncSlateWidgets();
}

void UMNA_SpectatorHUDWidget::SyncSlateWidgets()
{
	if (OuterBannerBorder.IsValid())
	{
		OuterBannerBorder->SetVisibility(bBannerVisible ? EVisibility::Visible : EVisibility::Collapsed);
		const bool bShowAmberWarning = bCachedWaitingForDeploy || (!bCachedIsSpectating && bCachedViewerCanDeploy && CachedWaitingCount > 0);
		const FLinearColor Accent = bShowAmberWarning
			? FLinearColor(0.95f, 0.68f, 0.14f, 0.95f)
			: FLinearColor(0.12f, 0.72f, 0.98f, 0.95f);
		OuterBannerBorder->SetBorderBackgroundColor(Accent);
	}

	if (!bBannerVisible) return;

	if (HeaderTextBlock.IsValid()) HeaderTextBlock->SetText(FText::FromString(CachedHeaderText));
	if (SublineTextBlock.IsValid()) SublineTextBlock->SetText(FText::FromString(CachedSublineText));
	if (DeployButtonLabel.IsValid()) DeployButtonLabel->SetText(FText::FromString(CachedDeployLabelText));

	const EVisibility CycleVis = bCachedIsSpectating ? EVisibility::Visible : EVisibility::Collapsed;
	if (PrevTeammateButton.IsValid()) PrevTeammateButton->SetVisibility(CycleVis);
	if (NextTeammateButton.IsValid()) NextTeammateButton->SetVisibility(CycleVis);

	const EVisibility ExitVis = (bCachedIsSpectating && !bCachedWaitingForDeploy) ? EVisibility::Visible : EVisibility::Collapsed;
	if (ExitSpectatorButton.IsValid()) ExitSpectatorButton->SetVisibility(ExitVis);

	const EVisibility DeployVis = (bCachedViewerCanDeploy && CachedWaitingCount > 0) ? EVisibility::Visible : EVisibility::Collapsed;
	if (DeployWaitingButton.IsValid()) DeployWaitingButton->SetVisibility(DeployVis);
}

UMNA_ChatControllerComponent* UMNA_SpectatorHUDWidget::ResolveOwningChatController() const
{
	APlayerController* OwningPC = GetOwningPlayer();
	if (!OwningPC) return nullptr;
	return OwningPC->FindComponentByClass<UMNA_ChatControllerComponent>();
}

FReply UMNA_SpectatorHUDWidget::HandlePrevTeammateClicked()
{
	if (UMNA_ChatControllerComponent* ChatCtrl = ResolveOwningChatController())
	{
		ChatCtrl->RequestCycleSpectatorTarget(-1);
	}
	return FReply::Handled();
}

FReply UMNA_SpectatorHUDWidget::HandleNextTeammateClicked()
{
	if (UMNA_ChatControllerComponent* ChatCtrl = ResolveOwningChatController())
	{
		ChatCtrl->RequestCycleSpectatorTarget(1);
	}
	return FReply::Handled();
}

FReply UMNA_SpectatorHUDWidget::HandleExitSpectatorClicked()
{
	if (UMNA_ChatControllerComponent* ChatCtrl = ResolveOwningChatController())
	{
		ChatCtrl->RequestSetSpectating(false);
	}
	return FReply::Handled();
}

FReply UMNA_SpectatorHUDWidget::HandleDeployWaitingClicked()
{
	if (UMNA_ChatControllerComponent* ChatCtrl = ResolveOwningChatController())
	{
		ChatCtrl->RequestHostDeployWaitingSpectators();
	}
	return FReply::Handled();
}

void UMNA_SpectatorHUDWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	OuterBannerBorder.Reset();
	HeaderTextBlock.Reset();
	SublineTextBlock.Reset();
	PrevTeammateButton.Reset();
	NextTeammateButton.Reset();
	ExitSpectatorButton.Reset();
	DeployWaitingButton.Reset();
	DeployButtonLabel.Reset();
}

#undef LOCTEXT_NAMESPACE
