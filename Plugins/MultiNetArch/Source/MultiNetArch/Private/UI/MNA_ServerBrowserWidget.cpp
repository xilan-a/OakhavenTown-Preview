// Copyright Cooker Team. All Rights Reserved.

#include "UI/MNA_ServerBrowserWidget.h"
#include "Subsystems/MNA_SessionSubsystem.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Brushes/SlateColorBrush.h"
#include "Misc/ConfigCacheIni.h"
#include "Styling/CoreStyle.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MNA_ServerBrowserWidget"

namespace
{
	const FButtonStyle& GetMNABrowserButtonStyle()
	{
		static const FSlateColorBrush NormalBrush(FLinearColor(0.105f, 0.125f, 0.14f, 0.98f));
		static const FSlateColorBrush HoveredBrush(FLinearColor(0.26f, 0.17f, 0.08f, 1.f));
		static const FSlateColorBrush PressedBrush(FLinearColor(0.42f, 0.22f, 0.07f, 1.f));
		static const FSlateColorBrush DisabledBrush(FLinearColor(0.06f, 0.068f, 0.078f, 0.84f));
		static const FButtonStyle Style = FButtonStyle()
			.SetNormal(NormalBrush)
			.SetHovered(HoveredBrush)
			.SetPressed(PressedBrush)
			.SetDisabled(DisabledBrush)
			.SetNormalPadding(FMargin(0.f))
			.SetPressedPadding(FMargin(0.f));
		return Style;
	}
}

UMNA_ServerBrowserWidget::UMNA_ServerBrowserWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UMNA_ServerBrowserWidget::SetPanelMode(EMNA_ServerBrowserPanelMode InMode)
{
	CurrentMode = InMode;
	CurrentStatusText = FText::GetEmpty();
	LastLobbyRosterSignature.Reset();
	if (CurrentMode == EMNA_ServerBrowserPanelMode::Lobby)
	{
		TryBindLobbyStateDelegates();
	}
	RefreshBrowserUI();
}

void UMNA_ServerBrowserWidget::SetMapPathsOverride(const FString& InLobbyMapPath, const FString& InGameMapPath)
{
	OverrideLobbyMapPath = InLobbyMapPath;
	OverrideGameMapPath = InGameMapPath;
}

void UMNA_ServerBrowserWidget::SetUseLAN(bool bInUseLAN)
{
	bUseLAN = bInUseLAN;
	bHasExplicitLANOverride = true;
}

bool UMNA_ServerBrowserWidget::ShouldOpenInLobbyMode(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return false;
	if (const UMNA_SessionSubsystem* SessionSubsystem = UMNA_SessionSubsystem::Get(WorldContextObject))
	{
		if (SessionSubsystem->IsManagedLobbySession()) return true;
	}
	const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(WorldContextObject);
	return LobbyState && (LobbyState->GetLobbyPhase() == EMNA_LobbyPhase::Lobby || LobbyState->GetLobbyPhase() == EMNA_LobbyPhase::Countdown);
}

TSharedRef<SWidget> UMNA_ServerBrowserWidget::RebuildWidget()
{
	SAssignNew(RootContentBox, SVerticalBox);
	RefreshBrowserUI();
	return RootContentBox.ToSharedRef();
}

void UMNA_ServerBrowserWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	RootContentBox.Reset();
	StatusBannerBorder.Reset();
	StatusTextBlock.Reset();
	PasswordInputBox.Reset();
	BrowserHostButtonRefs = FActionButtonRefs();
	BrowserRefreshButtonRefs = FActionButtonRefs();
	BrowserJoinButtonRefs.Reset();
	LobbyCountdownBannerBorder.Reset();
	LobbyCountdownBannerText.Reset();
	LobbyRosterScrollBox.Reset();
	LobbyRosterContainer.Reset();
	LobbyReadyButtonContainer.Reset();
	LobbyStartButtonContainer.Reset();
	LobbyCancelCountdownButtonContainer.Reset();
	LobbyReadyButtonRefs = FActionButtonRefs();
	LobbyStartButtonRefs = FActionButtonRefs();
	LobbyCancelCountdownButtonRefs = FActionButtonRefs();
	LastLobbyRosterSignature.Reset();
}

void UMNA_ServerBrowserWidget::NativeConstruct()
{
	Super::NativeConstruct();

	bAsyncSessionOpInFlight = false;
	bReturnToLobbyAfterDestroy = false;

	if (UMNA_SessionSubsystem* SessionSubsystem = GetSessionSubsystem())
	{
		SessionSubsystem->OnCreateSessionCompleteEvent.AddUniqueDynamic(this, &UMNA_ServerBrowserWidget::HandleHostSessionComplete);
		SessionSubsystem->OnFindSessionsCompleteEvent.AddUniqueDynamic(this, &UMNA_ServerBrowserWidget::HandleFindSessionsComplete);
		SessionSubsystem->OnJoinSessionCompleteEvent.AddUniqueDynamic(this, &UMNA_ServerBrowserWidget::HandleJoinSessionComplete);
		SessionSubsystem->OnDestroySessionCompleteEvent.AddUniqueDynamic(this, &UMNA_ServerBrowserWidget::HandleDestroySessionComplete);
	}

	TryBindLobbyStateDelegates();
	RefreshBrowserUI();
}

void UMNA_ServerBrowserWidget::NativeDestruct()
{
	bAsyncSessionOpInFlight = false;
	bReturnToLobbyAfterDestroy = false;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DeferredBindLobbyStateTimerHandle);
		World->GetTimerManager().ClearTimer(CountdownStatusTimerHandle);
		World->GetTimerManager().ClearTimer(AsyncOpSafetyTimerHandle);
		World->GetTimerManager().ClearTimer(LeaveLobbySafetyTimerHandle);
	}

	UnbindLobbyStateDelegates();

	if (UMNA_SessionSubsystem* SessionSubsystem = GetSessionSubsystem())
	{
		SessionSubsystem->OnCreateSessionCompleteEvent.RemoveDynamic(this, &UMNA_ServerBrowserWidget::HandleHostSessionComplete);
		SessionSubsystem->OnFindSessionsCompleteEvent.RemoveDynamic(this, &UMNA_ServerBrowserWidget::HandleFindSessionsComplete);
		SessionSubsystem->OnJoinSessionCompleteEvent.RemoveDynamic(this, &UMNA_ServerBrowserWidget::HandleJoinSessionComplete);
		SessionSubsystem->OnDestroySessionCompleteEvent.RemoveDynamic(this, &UMNA_ServerBrowserWidget::HandleDestroySessionComplete);
	}

	Super::NativeDestruct();
}

void UMNA_ServerBrowserWidget::TryBindLobbyStateDelegates()
{
	UWorld* World = GetWorld();
	if (!World) return;

	if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World))
	{
		if (BoundLobbyState.Get() != LobbyState)
		{
			UnbindLobbyStateDelegates();
			BoundLobbyState = LobbyState;
			LobbyState->OnLobbyPhaseChanged.AddUniqueDynamic(this, &ThisClass::HandleLobbyPhaseChanged);
			LobbyState->OnLobbyRosterChanged.AddUniqueDynamic(this, &ThisClass::HandleLobbyRosterChanged);
			LobbyState->OnLobbyCountdownChanged.AddUniqueDynamic(this, &ThisClass::HandleLobbyCountdownChanged);
		}
		World->GetTimerManager().ClearTimer(DeferredBindLobbyStateTimerHandle);
		if (CurrentMode == EMNA_ServerBrowserPanelMode::Lobby && LobbyRosterContainer.IsValid())
		{
			RefreshLobbyModeInPlace(false);
		}
	}
	else if (CurrentMode == EMNA_ServerBrowserPanelMode::Lobby && !World->GetTimerManager().IsTimerActive(DeferredBindLobbyStateTimerHandle))
	{
		World->GetTimerManager().SetTimer(
			DeferredBindLobbyStateTimerHandle,
			this,
			&ThisClass::TryBindLobbyStateDelegates,
			0.25f,
			true);
	}
}

void UMNA_ServerBrowserWidget::UnbindLobbyStateDelegates()
{
	if (UMNA_LobbyStateComponent* LobbyState = BoundLobbyState.Get())
	{
		LobbyState->OnLobbyPhaseChanged.RemoveDynamic(this, &ThisClass::HandleLobbyPhaseChanged);
		LobbyState->OnLobbyRosterChanged.RemoveDynamic(this, &ThisClass::HandleLobbyRosterChanged);
		LobbyState->OnLobbyCountdownChanged.RemoveDynamic(this, &ThisClass::HandleLobbyCountdownChanged);
	}
	BoundLobbyState.Reset();
}

void UMNA_ServerBrowserWidget::BeginAsyncSessionOp()
{
	bAsyncSessionOpInFlight = true;
	UpdateBrowserAsyncButtonsState();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			AsyncOpSafetyTimerHandle,
			this,
			&ThisClass::HandleAsyncOpTimeout,
			15.0f,
			false);
	}
}

void UMNA_ServerBrowserWidget::EndAsyncSessionOp()
{
	bAsyncSessionOpInFlight = false;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AsyncOpSafetyTimerHandle);
	}
	UpdateBrowserAsyncButtonsState();
}

void UMNA_ServerBrowserWidget::HandleAsyncOpTimeout()
{
	if (!bAsyncSessionOpInFlight) return;
	EndAsyncSessionOp();
	SetStatusMessage(LOCTEXT("AsyncSessionOpTimedOut", "会话操作超时，请重试"));
}

void UMNA_ServerBrowserWidget::UpdateBrowserAsyncButtonsState()
{
	if (CurrentMode != EMNA_ServerBrowserPanelMode::Browser) return;

	const bool bCanInvoke = !bAsyncSessionOpInFlight;
	ApplyActionButtonVisualState(BrowserHostButtonRefs, bCanInvoke);
	ApplyActionButtonVisualState(BrowserRefreshButtonRefs, bCanInvoke);
	for (const TPair<FActionButtonRefs, bool>& JoinEntry : BrowserJoinButtonRefs)
	{
		ApplyActionButtonVisualState(JoinEntry.Key, bCanInvoke && JoinEntry.Value);
	}
}

void UMNA_ServerBrowserWidget::RefreshBrowserUI()
{
	if (!RootContentBox.IsValid()) return;

	RootContentBox->ClearChildren();
	StatusBannerBorder.Reset();
	StatusTextBlock.Reset();
	PasswordInputBox.Reset();
	BrowserHostButtonRefs = FActionButtonRefs();
	BrowserRefreshButtonRefs = FActionButtonRefs();
	BrowserJoinButtonRefs.Reset();
	LobbyCountdownBannerBorder.Reset();
	LobbyCountdownBannerText.Reset();
	LobbyRosterScrollBox.Reset();
	LobbyRosterContainer.Reset();
	LobbyReadyButtonContainer.Reset();
	LobbyStartButtonContainer.Reset();
	LobbyCancelCountdownButtonContainer.Reset();
	LobbyReadyButtonRefs = FActionButtonRefs();
	LobbyStartButtonRefs = FActionButtonRefs();
	LobbyCancelCountdownButtonRefs = FActionButtonRefs();
	LastLobbyRosterSignature.Reset();

	const bool bHasStatus = !CurrentStatusText.IsEmpty();
	RootContentBox->AddSlot()
	.AutoHeight()
	.Padding(0.f, 0.f, 0.f, 10.f)
	[
		SAssignNew(StatusBannerBorder, SBorder)
		.Visibility(bHasStatus ? EVisibility::Visible : EVisibility::Collapsed)
		.Padding(FMargin(12.f, 8.f))
		.BorderBackgroundColor(FLinearColor(0.16f, 0.11f, 0.045f, bHasStatus ? 0.78f : 0.f))
		[
			SAssignNew(StatusTextBlock, STextBlock)
			.Text(CurrentStatusText)
			.AutoWrapText(true)
			.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 15))
			.ColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.84f, 0.46f)))
		]
	];

	if (CurrentMode == EMNA_ServerBrowserPanelMode::Lobby)
	{
		RebuildLobbyModeContent();
	}
	else
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(CountdownStatusTimerHandle);
		}
		RebuildBrowserModeContent();
	}
}

void UMNA_ServerBrowserWidget::RebuildBrowserModeContent()
{
	const bool bCanInvoke = !bAsyncSessionOpInFlight;

	RootContentBox->AddSlot()
	.AutoHeight()
	.Padding(0.f, 4.f, 0.f, 8.f)
	[
		SNew(SBorder)
		.Padding(FMargin(12.f, 8.f))
		.BorderBackgroundColor(FLinearColor(0.05f, 0.06f, 0.075f, 0.92f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(0.f, 0.f, 12.f, 0.f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("RoomPasswordLabel", "房间密码 (可选):"))
				.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 13))
				.ColorAndOpacity(FSlateColor(FLinearColor(0.84f, 0.88f, 0.94f)))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			[
				SAssignNew(PasswordInputBox, SEditableTextBox)
				.Text(FText::FromString(PendingPasswordInput))
				.HintText(LOCTEXT("RoomPasswordHint", "创建加密房间或加入[密码]房间时输入..."))
				.IsPassword(true)
				.OnTextChanged_UObject(this, &UMNA_ServerBrowserWidget::HandlePasswordTextChanged)
			]
		]
	];

	RootContentBox->AddSlot()
	.AutoHeight()
	.Padding(0.f, 7.f)
	[
		MakeActionButton(
			LOCTEXT("HostLobby", "创建大厅"),
			FOnClicked::CreateUObject(this, &UMNA_ServerBrowserWidget::HandleHostLobbyClicked),
			bCanInvoke,
			&BrowserHostButtonRefs)
	];

	RootContentBox->AddSlot()
	.AutoHeight()
	.Padding(0.f, 7.f)
	[
		MakeActionButton(
			LOCTEXT("RefreshLobbies", "刷新大厅列表"),
			FOnClicked::CreateUObject(this, &UMNA_ServerBrowserWidget::HandleRefreshLobbiesClicked),
			bCanInvoke,
			&BrowserRefreshButtonRefs)
	];

	const UMNA_SessionSubsystem* SessionSubsystem = GetSessionSubsystem();
	const TArray<FMNA_SessionSearchResult>* Results = SessionSubsystem ? &SessionSubsystem->GetLastSearchResults() : nullptr;
	const bool bAllowGraceReconnect = UMNA_DeveloperSettings::GetActiveConfig().bEnableReconnectGracePeriod;
	const FNumberFormattingOptions NoGroupFmt = FNumberFormattingOptions::DefaultNoGrouping();

	if (Results && Results->Num() > 0)
	{
		TSharedRef<SScrollBox> ScrollBox = SNew(SScrollBox);
		for (const FMNA_SessionSearchResult& Result : *Results)
		{
			const bool bHasOpenSlot = Result.CurrentPlayers < Result.MaxPlayers;
			const bool bCanJoinOrReconnect = bHasOpenSlot || bAllowGraceReconnect;
			const FText JoinStateText = bHasOpenSlot
				? LOCTEXT("RoomStateJoinable", "可加入")
				: (bAllowGraceReconnect ? LOCTEXT("RoomStateFullReconnect", "满员 (仅限重连)") : LOCTEXT("RoomStateFull", "已满员"));
			const FText BaseRoomTitle = FText::FromString(Result.SessionName.IsEmpty() ? Result.HostName : Result.SessionName);
			const FText DisplayRoomTitle = Result.bHasPassword
				? FText::Format(LOCTEXT("PasswordRoomTitleFormat", "[密码] {0}"), BaseRoomTitle)
				: BaseRoomTitle;

			FActionButtonRefs JoinBtnRefs;
			TSharedRef<SWidget> JoinButtonWidget = MakeActionButton(
				LOCTEXT("JoinLobby", "加入"),
				FOnClicked::CreateUObject(this, &UMNA_ServerBrowserWidget::HandleJoinLobbyClicked, Result.ResultIndex),
				bCanInvoke && bCanJoinOrReconnect,
				&JoinBtnRefs);
			BrowserJoinButtonRefs.Add(TPair<FActionButtonRefs, bool>(JoinBtnRefs, bCanJoinOrReconnect));

			ScrollBox->AddSlot()
			.Padding(0.f, 6.f)
			[
				SNew(SBorder)
				.Padding(FMargin(16.f, 12.f))
				.BorderBackgroundColor(FLinearColor(0.045f, 0.052f, 0.058f, 0.94f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					.VAlign(VAlign_Center)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot()
						.AutoHeight()
						[
							SNew(STextBlock)
							.Text(DisplayRoomTitle)
							.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 15))
							.ColorAndOpacity(FSlateColor(FLinearColor::White))
						]
						+ SVerticalBox::Slot()
						.AutoHeight()
						.Padding(0.f, 4.f, 0.f, 0.f)
						[
							SNew(STextBlock)
							.Text(FText::Format(
								LOCTEXT("RoomResultMetaFormat", "{0}/{1}  |  {2}  |  {3} ms"),
								FText::AsNumber(Result.CurrentPlayers, &NoGroupFmt),
								FText::AsNumber(Result.MaxPlayers, &NoGroupFmt),
								JoinStateText,
								FText::AsNumber(Result.PingInMs, &NoGroupFmt)))
							.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 12))
							.ColorAndOpacity(FSlateColor(FLinearColor(0.78f, 0.83f, 0.88f, 1.0f)))
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.Padding(8.f, 0.f, 0.f, 0.f)
					[
						JoinButtonWidget
					]
				]
			];
		}

		RootContentBox->AddSlot()
		.FillHeight(1.f)
		.Padding(0.f, 16.f, 0.f, 16.f)
		[
			ScrollBox
		];
	}

	RootContentBox->AddSlot()
	.AutoHeight()
	.Padding(0.f, 7.f)
	[
		MakeActionButton(LOCTEXT("BackFromBrowser", "返回"), FOnClicked::CreateUObject(this, &UMNA_ServerBrowserWidget::HandleBackButtonClicked))
	];
}

void UMNA_ServerBrowserWidget::RebuildLobbyModeContent()
{
	RootContentBox->AddSlot()
	.AutoHeight()
	.Padding(0.f, 0.f, 0.f, 8.f)
	[
		SAssignNew(LobbyCountdownBannerBorder, SBorder)
		.Visibility(EVisibility::Collapsed)
		.Padding(FMargin(14.f, 8.f))
		.BorderBackgroundColor(FLinearColor(0.24f, 0.14f, 0.03f, 0.90f))
		[
			SAssignNew(LobbyCountdownBannerText, STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 14))
			.ColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.86f, 0.42f, 1.0f)))
		]
	];

	RootContentBox->AddSlot()
	.FillHeight(1.f)
	.Padding(0.f, 12.f, 0.f, 12.f)
	[
		SAssignNew(LobbyRosterScrollBox, SScrollBox)
		+ SScrollBox::Slot()
		[
			SAssignNew(LobbyRosterContainer, SVerticalBox)
		]
	];

	RootContentBox->AddSlot()
	.AutoHeight()
	.Padding(0.f, 7.f)
	[
		SAssignNew(LobbyReadyButtonContainer, SBox)
		[
			MakeActionButton(
				LOCTEXT("Ready", "准备"),
				FOnClicked::CreateUObject(this, &UMNA_ServerBrowserWidget::HandleToggleReadyClicked),
				true,
				&LobbyReadyButtonRefs)
		]
	];

	RootContentBox->AddSlot()
	.AutoHeight()
	.Padding(0.f, 7.f)
	[
		SAssignNew(LobbyStartButtonContainer, SBox)
		[
			MakeActionButton(
				LOCTEXT("StartLobbyGame", "开始游戏"),
				FOnClicked::CreateUObject(this, &UMNA_ServerBrowserWidget::HandleStartLobbyGameClicked),
				false,
				&LobbyStartButtonRefs)
		]
	];

	RootContentBox->AddSlot()
	.AutoHeight()
	.Padding(0.f, 7.f)
	[
		SAssignNew(LobbyCancelCountdownButtonContainer, SBox)
		.Visibility(EVisibility::Collapsed)
		[
			MakeActionButton(
				LOCTEXT("CancelCountdown", "取消倒计时"),
				FOnClicked::CreateUObject(this, &UMNA_ServerBrowserWidget::HandleCancelCountdownClicked),
				false,
				&LobbyCancelCountdownButtonRefs)
		]
	];

	RootContentBox->AddSlot()
	.AutoHeight()
	.Padding(0.f, 7.f)
	[
		MakeActionButton(
			LOCTEXT("LeaveLobby", "离开大厅"),
			FOnClicked::CreateUObject(this, &UMNA_ServerBrowserWidget::HandleLeaveLobbyClicked))
	];

	TryBindLobbyStateDelegates();
	RefreshLobbyModeInPlace(true);
}

void UMNA_ServerBrowserWidget::RefreshLobbyModeInPlace(bool bForceRebuildRoster)
{
	if (CurrentMode != EMNA_ServerBrowserPanelMode::Lobby || !LobbyRosterContainer.IsValid()) return;

	UWorld* World = GetWorld();
	const UMNA_LobbyStateComponent* LobbyState = World ? UMNA_LobbyStateComponent::Get(World) : nullptr;
	const AGameStateBase* GameState = World ? World->GetGameState<AGameStateBase>() : nullptr;
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();

	const bool bGameStarting = LobbyState && LobbyState->GetLobbyPhase() == EMNA_LobbyPhase::Starting;
	const bool bInCountdown = LobbyState && LobbyState->GetLobbyPhase() == EMNA_LobbyPhase::Countdown;
	const bool bAllReady = (LobbyState != nullptr) && LobbyState->AreAllLobbyPlayersReady();
	const bool bIsHost = IsHostAuthority();
	const bool bHideReadyForHost = bIsHost && Config.bHostImplicitlyReady;

	if (LobbyReadyButtonContainer.IsValid())
	{
		LobbyReadyButtonContainer->SetVisibility(bHideReadyForHost ? EVisibility::Collapsed : EVisibility::Visible);
	}
	const FText ReadyBtnLabel = IsLocalPlayerReady() ? LOCTEXT("CancelReady", "取消准备") : LOCTEXT("Ready", "准备");
	ApplyActionButtonVisualState(LobbyReadyButtonRefs, !bGameStarting, &ReadyBtnLabel);

	if (LobbyStartButtonContainer.IsValid())
	{
		LobbyStartButtonContainer->SetVisibility(bInCountdown ? EVisibility::Collapsed : EVisibility::Visible);
	}
	const FText StartBtnLabel = bAllReady ? LOCTEXT("StartLobbyGame", "开始游戏") : LOCTEXT("WaitingAllReady", "开始游戏 (等待全员准备)");
	ApplyActionButtonVisualState(LobbyStartButtonRefs, bIsHost && !bGameStarting && bAllReady, &StartBtnLabel);

	if (LobbyCancelCountdownButtonContainer.IsValid())
	{
		LobbyCancelCountdownButtonContainer->SetVisibility(bInCountdown ? EVisibility::Visible : EVisibility::Collapsed);
	}
	ApplyActionButtonVisualState(LobbyCancelCountdownButtonRefs, bIsHost && !bGameStarting);

	UpdateCountdownBannerInPlace();
	if (World)
	{
		if (bInCountdown)
		{
			if (!World->GetTimerManager().IsTimerActive(CountdownStatusTimerHandle))
			{
				World->GetTimerManager().SetTimer(
					CountdownStatusTimerHandle,
					this,
					&ThisClass::UpdateCountdownBannerInPlace,
					0.25f,
					true);
			}
		}
		else
		{
			World->GetTimerManager().ClearTimer(CountdownStatusTimerHandle);
		}
	}

	FString NewSignature;
	if (GameState)
	{
		for (APlayerState* PlayerState : GameState->PlayerArray)
		{
			if (!IsValid(PlayerState)) continue;
			const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PlayerState);
			const bool bIsRowHost = LobbyState && LobbyState->IsPlayerLobbyHost(PlayerState);
			const bool bReady = (bIsRowHost && Config.bHostImplicitlyReady) || (LobbyComp && LobbyComp->IsLobbyReady());
			const FString StableId = UMNA_IdentityLibrary::ResolvePlayerStableId(PlayerState);
			const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PlayerState);
			const FString BaseName = (IdComp && !IdComp->GetVerifiedNickname().IsEmpty())
				? IdComp->GetVerifiedNickname()
				: PlayerState->GetPlayerName();
			NewSignature += FString::Printf(TEXT("[%s:%s:%d:%d]"), *StableId, *BaseName, bIsRowHost ? 1 : 0, bReady ? 1 : 0);
		}
	}

	if (!bForceRebuildRoster && NewSignature == LastLobbyRosterSignature && LobbyRosterContainer->GetChildren()->Num() > 0) return;
	LastLobbyRosterSignature = NewSignature;

	LobbyRosterContainer->ClearChildren();

	if (GameState && GameState->PlayerArray.Num() > 0)
	{
		for (APlayerState* PlayerState : GameState->PlayerArray)
		{
			if (!IsValid(PlayerState)) continue;
			const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PlayerState);
			const bool bIsRowHost = LobbyState && LobbyState->IsPlayerLobbyHost(PlayerState);
			const bool bReady = (bIsRowHost && Config.bHostImplicitlyReady) || (LobbyComp && LobbyComp->IsLobbyReady());
			const FString StableId = UMNA_IdentityLibrary::ResolvePlayerStableId(PlayerState);
			const FString ShortId = UMNA_IdentityLibrary::FormatShortStableId(StableId);
			const FText ReadyLabel = bReady ? LOCTEXT("PlayerReadyState", "已准备") : LOCTEXT("PlayerNotReadyState", "未准备");
			const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PlayerState);
			const FString BaseName = (IdComp && !IdComp->GetVerifiedNickname().IsEmpty())
				? IdComp->GetVerifiedNickname()
				: PlayerState->GetPlayerName();
			const FText PlayerNameText = bIsRowHost
				? FText::Format(LOCTEXT("HostPlayerRowNameFormat", "[房主] {0}"), FText::FromString(BaseName))
				: FText::FromString(BaseName);

			LobbyRosterContainer->AddSlot()
			.AutoHeight()
			.Padding(0.f, 6.f)
			[
				SNew(SBorder)
				.Padding(FMargin(16.f, 12.f))
				.BorderBackgroundColor(FLinearColor(0.045f, 0.052f, 0.058f, 0.94f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(STextBlock)
						.Text(PlayerNameText)
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 15))
						.ColorAndOpacity(FSlateColor(FLinearColor::White))
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.f, 4.f, 0.f, 0.f)
					[
						SNew(STextBlock)
						.Text(FText::Format(
							LOCTEXT("LobbyPlayerRowMetaFormat", "ID: {0}  |  {1}"),
							FText::FromString(ShortId),
							ReadyLabel))
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 12))
						.ColorAndOpacity(FSlateColor(bReady ? FLinearColor(0.45f, 0.92f, 0.56f, 1.0f) : FLinearColor(0.78f, 0.83f, 0.88f, 1.0f)))
					]
				]
			];
		}
	}
	else
	{
		LobbyRosterContainer->AddSlot()
		.AutoHeight()
		.Padding(0.f, 24.f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("WaitingForPlayers", "等待玩家连接..."))
			.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 15))
			.ColorAndOpacity(FSlateColor(FLinearColor(0.84f, 0.88f, 0.92f)))
		];
	}
}

void UMNA_ServerBrowserWidget::UpdateCountdownBannerInPlace()
{
	if (!LobbyCountdownBannerBorder.IsValid() || !LobbyCountdownBannerText.IsValid()) return;

	const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(GetWorld());
	const bool bInCountdown = LobbyState && LobbyState->GetLobbyPhase() == EMNA_LobbyPhase::Countdown;
	LobbyCountdownBannerBorder->SetVisibility(bInCountdown ? EVisibility::Visible : EVisibility::Collapsed);
	if (!bInCountdown) return;

	const FNumberFormattingOptions NoGroupFmt = FNumberFormattingOptions::DefaultNoGrouping();
	LobbyCountdownBannerText->SetText(FText::Format(
		LOCTEXT("LobbyCountdownBannerFormat", "开局倒计时：{0} 秒后进入游戏"),
		FText::AsNumber(FMath::Max(0, LobbyState->GetRemainingCountdownSeconds()), &NoGroupFmt)));
}

void UMNA_ServerBrowserWidget::ApplyActionButtonVisualState(const FActionButtonRefs& Refs, bool bEnabled, const FText* OptionalNewLabel) const
{
	const FLinearColor TextColor = bEnabled
		? FLinearColor(0.96f, 0.98f, 0.98f, 1.f)
		: FLinearColor(0.64f, 0.68f, 0.72f, 1.f);
	const FLinearColor AccentColor = bEnabled
		? FLinearColor(1.f, 0.68f, 0.25f, 1.f)
		: FLinearColor(0.36f, 0.38f, 0.42f, 0.85f);

	if (Refs.Button.IsValid())
	{
		Refs.Button->SetEnabled(bEnabled);
		Refs.Button->SetForegroundColor(FSlateColor(TextColor));
	}
	if (Refs.AccentBar.IsValid())
	{
		Refs.AccentBar->SetBorderBackgroundColor(AccentColor);
	}
	if (OptionalNewLabel && Refs.LabelText.IsValid())
	{
		Refs.LabelText->SetText(*OptionalNewLabel);
	}
}

TSharedRef<SWidget> UMNA_ServerBrowserWidget::MakeActionButton(const FText& Label, FOnClicked OnClicked, bool bEnabled, FActionButtonRefs* OutRefs) const
{
	const FLinearColor TextColor = bEnabled
		? FLinearColor(0.96f, 0.98f, 0.98f, 1.f)
		: FLinearColor(0.64f, 0.68f, 0.72f, 1.f);

	TSharedPtr<SButton> ButtonWidget;
	TSharedPtr<SBorder> AccentBarWidget;
	TSharedPtr<STextBlock> LabelWidget;

	TSharedRef<SWidget> BuiltWidget = SNew(SBox)
		.HeightOverride(58.f)
		[
			SAssignNew(ButtonWidget, SButton)
			.IsEnabled(bEnabled)
			.ButtonStyle(&GetMNABrowserButtonStyle())
			.ContentPadding(0.f)
			.ButtonColorAndOpacity(FLinearColor::White)
			.ForegroundColor(FSlateColor(TextColor))
			.OnClicked(OnClicked)
			[
				SNew(SBorder)
				.Padding(0.f)
				.BorderBackgroundColor(FLinearColor::Transparent)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Fill)
					[
						SNew(SBox)
						.WidthOverride(8.f)
						[
							SAssignNew(AccentBarWidget, SBorder)
							.BorderBackgroundColor(bEnabled ? FLinearColor(1.f, 0.68f, 0.25f, 1.f) : FLinearColor(0.36f, 0.38f, 0.42f, 0.85f))
						]
					]
					+ SHorizontalBox::Slot()
					.FillWidth(1.f)
					.VAlign(VAlign_Center)
					.Padding(22.f, 0.f, 18.f, 0.f)
					[
						SAssignNew(LabelWidget, STextBlock)
						.Text(Label)
						.Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 18))
						.Justification(ETextJustify::Left)
					]
				]
			]
		];

	if (OutRefs)
	{
		OutRefs->Button = ButtonWidget;
		OutRefs->AccentBar = AccentBarWidget;
		OutRefs->LabelText = LabelWidget;
	}
	return BuiltWidget;
}

void UMNA_ServerBrowserWidget::HandlePasswordTextChanged(const FText& NewText)
{
	PendingPasswordInput = NewText.ToString();
}

FReply UMNA_ServerBrowserWidget::HandleHostLobbyClicked()
{
	if (bAsyncSessionOpInFlight) return FReply::Handled();

	if (UMNA_SessionSubsystem* SessionSubsystem = GetSessionSubsystem())
	{
		BeginAsyncSessionOp();
		SetStatusMessage(LOCTEXT("CreatingLobby", "正在创建大厅..."));
		SessionSubsystem->SetPendingLobbySaveSlot(FString());
		const bool bEffectiveLAN = ResolveEffectiveUseLAN();
		const FString TrimmedPwd = PendingPasswordInput.TrimStartAndEnd();
		if (!TrimmedPwd.IsEmpty())
		{
			FMNA_SessionCreateParams Params;
			Params.MaxPlayers = ResolveEffectiveMaxPlayers();
			Params.bIsLAN = bEffectiveLAN;
			Params.Password = TrimmedPwd;
			Params.LobbyMapPath = ResolveEffectiveLobbyMapPath();
			Params.GameMapPath = ResolveEffectiveGameMapPath();
			Params.ModeTag = UMNA_DeveloperSettings::GetActiveConfig().DefaultLobbyModeTag;
			SessionSubsystem->HostLobbyWithParams(Params);
		}
		else
		{
			SessionSubsystem->HostLobby(
				ResolveEffectiveMaxPlayers(),
				bEffectiveLAN,
				ResolveEffectiveLobbyMapPath(),
				ResolveEffectiveGameMapPath());
		}
	}
	return FReply::Handled();
}

FReply UMNA_ServerBrowserWidget::HandleRefreshLobbiesClicked()
{
	if (bAsyncSessionOpInFlight) return FReply::Handled();

	if (UMNA_SessionSubsystem* SessionSubsystem = GetSessionSubsystem())
	{
		BeginAsyncSessionOp();
		SetStatusMessage(LOCTEXT("SearchingLobbies", "正在搜索大厅..."));
		SessionSubsystem->FindSessions(50, ResolveEffectiveUseLAN());
	}
	return FReply::Handled();
}

FReply UMNA_ServerBrowserWidget::HandleJoinLobbyClicked(int32 ResultIndex)
{
	if (bAsyncSessionOpInFlight) return FReply::Handled();

	if (UMNA_SessionSubsystem* SessionSubsystem = GetSessionSubsystem())
	{
		BeginAsyncSessionOp();
		SetStatusMessage(LOCTEXT("JoiningLobby", "正在加入大厅..."));
		SessionSubsystem->JoinSessionWithPassword(ResultIndex, PendingPasswordInput.TrimStartAndEnd());
	}
	return FReply::Handled();
}

FReply UMNA_ServerBrowserWidget::HandleBackButtonClicked()
{
	OnBackRequested.Broadcast();
	return FReply::Handled();
}

FReply UMNA_ServerBrowserWidget::HandleToggleReadyClicked()
{
	if (APlayerController* OwningPC = GetOwningPlayer())
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(OwningPC))
		{
			ChatCtrl->ServerSetLobbyReady(!IsLocalPlayerReady());
		}
	}
	return FReply::Handled();
}

FReply UMNA_ServerBrowserWidget::HandleStartLobbyGameClicked()
{
	if (!IsHostAuthority()) return FReply::Handled();

	if (const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(GetWorld()))
	{
		const EMNA_LobbyPhase Phase = LobbyState->GetLobbyPhase();
		if (Phase == EMNA_LobbyPhase::Countdown || Phase == EMNA_LobbyPhase::Starting) return FReply::Handled();
		if (!LobbyState->AreAllLobbyPlayersReady())
		{
			SetStatusMessage(LOCTEXT("StartBlockedNotAllReady", "请等待全部玩家准备就绪后再开始游戏"));
			return FReply::Handled();
		}
	}

	OnBeforeStartLobbyGame.Broadcast();

	if (APlayerController* OwningPC = GetOwningPlayer())
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(OwningPC))
		{
			ChatCtrl->ServerRequestToggleLobbyStart(ResolveEffectiveGameMapPath());
			SetStatusMessage(LOCTEXT("StartingCountdownRequest", "已提交开局倒计时请求..."));
			return FReply::Handled();
		}
	}

	if (UMNA_SessionSubsystem* SessionSubsystem = GetSessionSubsystem())
	{
		const bool bStarted = SessionSubsystem->StartLobbyGame(ResolveEffectiveGameMapPath());
		SetStatusMessage(bStarted
			? LOCTEXT("StartingLobbyGame", "正在开始游戏...")
			: LOCTEXT("StartLobbyGameFailedImmediate", "开始游戏请求未能启动（请确认全员已准备）"));
	}
	return FReply::Handled();
}

FReply UMNA_ServerBrowserWidget::HandleCancelCountdownClicked()
{
	if (!IsHostAuthority()) return FReply::Handled();

	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(GetWorld());
	if (!LobbyState || LobbyState->GetLobbyPhase() != EMNA_LobbyPhase::Countdown) return FReply::Handled();

	if (APlayerController* OwningPC = GetOwningPlayer())
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(OwningPC))
		{
			ChatCtrl->ServerRequestToggleLobbyStart();
			SetStatusMessage(LOCTEXT("CancellingCountdown", "已请求取消开局倒计时..."));
			return FReply::Handled();
		}
	}

	if (LobbyState->GetOwner() && LobbyState->GetOwner()->HasAuthority())
	{
		LobbyState->CancelReadyCountdown_Authority();
		SetStatusMessage(LOCTEXT("CancelledCountdownImmediate", "已取消开局倒计时"));
	}
	return FReply::Handled();
}

FReply UMNA_ServerBrowserWidget::HandleLeaveLobbyClicked()
{
	if (bReturnToLobbyAfterDestroy) return FReply::Handled();

	if (UMNA_SessionSubsystem* SessionSubsystem = GetSessionSubsystem())
	{
		bReturnToLobbyAfterDestroy = true;
		BeginAsyncSessionOp();
		SetStatusMessage(LOCTEXT("LeavingLobby", "正在离开大厅..."));
		SessionSubsystem->DestroySession();
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(
				LeaveLobbySafetyTimerHandle,
				FTimerDelegate::CreateWeakLambda(this, [this]()
				{
					if (bReturnToLobbyAfterDestroy)
					{
						bReturnToLobbyAfterDestroy = false;
						EndAsyncSessionOp();
						TravelToLobbyMap();
					}
				}),
				2.0f,
				false);
		}
		return FReply::Handled();
	}

	TravelToLobbyMap();
	return FReply::Handled();
}

void UMNA_ServerBrowserWidget::HandleLobbyPhaseChanged(EMNA_LobbyPhase NewPhase)
{
	if (CurrentMode == EMNA_ServerBrowserPanelMode::Lobby)
	{
		RefreshLobbyModeInPlace(false);
	}
}

void UMNA_ServerBrowserWidget::HandleLobbyRosterChanged()
{
	if (CurrentMode == EMNA_ServerBrowserPanelMode::Lobby)
	{
		RefreshLobbyModeInPlace(false);
	}
}

void UMNA_ServerBrowserWidget::HandleLobbyCountdownChanged(int32 RemainingSeconds)
{
	if (CurrentMode == EMNA_ServerBrowserPanelMode::Lobby)
	{
		UpdateCountdownBannerInPlace();
	}
}

void UMNA_ServerBrowserWidget::HandleHostSessionComplete(bool bSuccess)
{
	EndAsyncSessionOp();
	SetStatusMessage(bSuccess
		? LOCTEXT("HostSessionComplete", "大厅已创建，正在进入大厅...")
		: LOCTEXT("HostSessionFailed", "创建大厅失败"));

	if (bSuccess)
	{
		if (APlayerController* OwningPC = GetOwningPlayer())
		{
			if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(OwningPC))
			{
				ChatCtrl->ShowLobbyHUD();
			}
		}
		OnLobbyHostedSuccess.Broadcast();
	}
}

void UMNA_ServerBrowserWidget::HandleFindSessionsComplete(const TArray<FMNA_SessionSearchResult>& Results, bool bSuccess)
{
	EndAsyncSessionOp();
	const FNumberFormattingOptions NoGroupFmt = FNumberFormattingOptions::DefaultNoGrouping();
	SetStatusMessage(bSuccess
		? FText::Format(LOCTEXT("FoundLobbiesFormat", "找到 {0} 个大厅"), FText::AsNumber(Results.Num(), &NoGroupFmt))
		: LOCTEXT("FindSessionsFailed", "搜索大厅失败"));
	if (CurrentMode == EMNA_ServerBrowserPanelMode::Browser)
	{
		RefreshBrowserUI();
	}
}

void UMNA_ServerBrowserWidget::HandleJoinSessionComplete(bool bSuccess)
{
	EndAsyncSessionOp();
	SetStatusMessage(bSuccess
		? LOCTEXT("JoinSessionComplete", "已加入大厅，正在连接...")
		: LOCTEXT("JoinSessionFailed", "加入大厅失败"));
}

void UMNA_ServerBrowserWidget::HandleDestroySessionComplete(bool bSuccess)
{
	EndAsyncSessionOp();
	if (!bReturnToLobbyAfterDestroy) return;

	bReturnToLobbyAfterDestroy = false;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LeaveLobbySafetyTimerHandle);
	}

	TravelToLobbyMap();
}

void UMNA_ServerBrowserWidget::SetStatusMessage(const FText& InStatus)
{
	CurrentStatusText = InStatus;
	const bool bHasStatus = !CurrentStatusText.IsEmpty();
	if (StatusBannerBorder.IsValid())
	{
		StatusBannerBorder->SetVisibility(bHasStatus ? EVisibility::Visible : EVisibility::Collapsed);
		StatusBannerBorder->SetBorderBackgroundColor(FLinearColor(0.16f, 0.11f, 0.045f, bHasStatus ? 0.78f : 0.f));
	}
	if (StatusTextBlock.IsValid())
	{
		StatusTextBlock->SetText(CurrentStatusText);
	}
	OnStatusMessageChanged.Broadcast(CurrentStatusText);
}

void UMNA_ServerBrowserWidget::TravelToLobbyMap()
{
	if (const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(GetWorld()))
	{
		if (LobbyState->UsesInPlaceMatchTransition())
		{
			SetPanelMode(EMNA_ServerBrowserPanelMode::Browser);
			OnBackRequested.Broadcast();
			return;
		}
	}

	const FString TargetLobbyMap = ResolveEffectiveLobbyMapPath();
	if (TargetLobbyMap.IsEmpty())
	{
		SetPanelMode(EMNA_ServerBrowserPanelMode::Browser);
		OnBackRequested.Broadcast();
		return;
	}

	const UWorld* CurrentWorld = GetWorld();
	const bool bIsClient = CurrentWorld && CurrentWorld->GetNetMode() == NM_Client;
	if (bIsClient)
	{
		if (APlayerController* PC = GetOwningPlayer())
		{
			PC->ClientTravel(TargetLobbyMap, TRAVEL_Absolute);
			return;
		}
	}

	UGameplayStatics::OpenLevel(this, FName(*TargetLobbyMap), true);
}

FString UMNA_ServerBrowserWidget::ResolveEffectiveLobbyMapPath() const
{
	if (!OverrideLobbyMapPath.IsEmpty()) return OverrideLobbyMapPath;
	return UMNA_DeveloperSettings::GetActiveConfig().DefaultLobbyMapPath;
}

FString UMNA_ServerBrowserWidget::ResolveEffectiveGameMapPath() const
{
	if (!OverrideGameMapPath.IsEmpty()) return OverrideGameMapPath;
	return UMNA_DeveloperSettings::GetActiveConfig().DefaultGameMapPath;
}

int32 UMNA_ServerBrowserWidget::ResolveEffectiveMaxPlayers() const
{
	return FMath::Max(1, UMNA_DeveloperSettings::GetActiveConfig().DefaultLobbyMaxPlayers);
}

bool UMNA_ServerBrowserWidget::ResolveEffectiveUseLAN() const
{
	if (bHasExplicitLANOverride) return bUseLAN;

	bool bConfigLAN = false;
	if (GConfig && GConfig->GetBool(TEXT("/Script/MultiNetArch.MNA_ServerBrowserWidget"), TEXT("bUseLAN"), bConfigLAN, GGameIni))
	{
		return bConfigLAN;
	}

	if (bUseLAN) return true;

	if (const UMNA_SessionSubsystem* SessionSub = GetSessionSubsystem())
	{
		if (SessionSub->GetActiveOnlineSubsystemName().Equals(TEXT("NULL"), ESearchCase::IgnoreCase)) return true;
	}
	return false;
}

bool UMNA_ServerBrowserWidget::IsHostAuthority() const
{
	const UWorld* World = GetWorld();
	if (!World) return false;
	if (const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World))
	{
		if (const APlayerController* OwningPC = GetOwningPlayer())
		{
			if (OwningPC->PlayerState)
			{
				return LobbyState->IsPlayerLobbyHost(OwningPC->PlayerState);
			}
		}
	}
	return World->GetNetMode() != NM_Client;
}

bool UMNA_ServerBrowserWidget::IsLocalPlayerReady() const
{
	const APlayerController* OwningPC = GetOwningPlayer();
	const UMNA_LobbyPlayerComponent* LobbyComp = OwningPC ? UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(OwningPC) : nullptr;
	return LobbyComp && LobbyComp->IsLobbyReady();
}

UMNA_SessionSubsystem* UMNA_ServerBrowserWidget::GetSessionSubsystem() const
{
	return UMNA_SessionSubsystem::Get(this);
}

#undef LOCTEXT_NAMESPACE
