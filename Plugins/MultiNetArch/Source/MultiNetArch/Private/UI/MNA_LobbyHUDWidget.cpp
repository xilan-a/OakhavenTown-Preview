// Copyright Cooker Team. All Rights Reserved.

#include "UI/MNA_LobbyHUDWidget.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Subsystems/MNA_SessionSubsystem.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Border.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/Button.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Styling/CoreStyle.h"

#define LOCTEXT_NAMESPACE "MNA_LobbyHUDWidget"

UMNA_LobbyHUDWidget::UMNA_LobbyHUDWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetVisibility(ESlateVisibility::Collapsed);
}

TSharedRef<SWidget> UMNA_LobbyHUDWidget::RebuildWidget()
{
	if (!WidgetTree) WidgetTree = NewObject<UWidgetTree>(this, TEXT("MNA_LobbyHUDWidgetTree"));

	if (!WidgetTree->RootWidget)
	{
		UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("RootCanvas"));
		WidgetTree->RootWidget = RootCanvas;

		UBorder* MainCard = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("MainCard"));
		MainCard->SetBrushColor(FLinearColor(0.03f, 0.04f, 0.07f, 0.90f));
		MainCard->SetPadding(FMargin(24.f, 20.f));

		if (UCanvasPanelSlot* CardSlot = RootCanvas->AddChildToCanvas(MainCard))
		{
			CardSlot->SetAnchors(FAnchors(1.0f, 0.0f, 1.0f, 0.0f));
			CardSlot->SetAlignment(FVector2D(1.0f, 0.0f));
			CardSlot->SetPosition(FVector2D(-28.f, 28.f));
			CardSlot->SetSize(FVector2D(540.f, 420.f));
			CardSlot->SetAutoSize(true);
		}

		UVerticalBox* CardVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("CardVBox"));
		MainCard->SetContent(CardVBox);

		const FText KeyText = CursorToggleKeyDisplayName.IsEmpty()
			? LOCTEXT("DefaultCursorKey", "F8")
			: CursorToggleKeyDisplayName;

		TitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TitleText"));
		TitleText->SetText(FText::Format(LOCTEXT("DefaultTitleFormat", "联机准备大厅 ({0} 隐藏/显示鼠标)"), KeyText));
		TitleText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.85f, 0.35f, 1.0f)));
		TitleText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 19));
		if (UVerticalBoxSlot* TitleSlot = CardVBox->AddChildToVerticalBox(TitleText))
		{
			TitleSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
		}

		StatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("StatusText"));
		StatusText->SetText(LOCTEXT("DefaultStatus", "等待玩家准备..."));
		StatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.78f, 0.87f, 1.0f, 1.0f)));
		StatusText->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 15));
		if (UVerticalBoxSlot* StatusSlot = CardVBox->AddChildToVerticalBox(StatusText))
		{
			StatusSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 14.f));
		}

		USizeBox* RosterSizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RosterSizeBox"));
		RosterSizeBox->SetMaxDesiredHeight(220.f);
		if (UVerticalBoxSlot* ListSlot = CardVBox->AddChildToVerticalBox(RosterSizeBox))
		{
			ListSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 16.f));
		}

		PlayerListScrollBox = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("PlayerListScrollBox"));
		RosterSizeBox->SetContent(PlayerListScrollBox);

		PlayerListBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("PlayerListBox"));
		PlayerListScrollBox->AddChild(PlayerListBox);

		UHorizontalBox* BtnRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("BtnRow"));
		CardVBox->AddChildToVerticalBox(BtnRow);

		ReadyButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ReadyButton"));
		ReadyButton->SetBackgroundColor(FLinearColor(0.15f, 0.55f, 0.85f, 1.0f));
		ReadyButtonText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ReadyButtonText"));
		ReadyButtonText->SetText(LOCTEXT("ReadyButtonLabel", "准备"));
		ReadyButtonText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 14));
		ReadyButton->SetContent(ReadyButtonText);
		if (UHorizontalBoxSlot* ReadySlot = BtnRow->AddChildToHorizontalBox(ReadyButton))
		{
			ReadySlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
		}

		StartGameButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("StartGameButton"));
		StartGameButton->SetBackgroundColor(FLinearColor(0.15f, 0.72f, 0.32f, 1.0f));
		StartGameButtonText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("StartGameButtonText"));
		StartGameButtonText->SetText(LOCTEXT("StartGameDefaultLabel", "全员准备后开局"));
		StartGameButtonText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 14));
		StartGameButton->SetContent(StartGameButtonText);
		if (UHorizontalBoxSlot* StartSlot = BtnRow->AddChildToHorizontalBox(StartGameButton))
		{
			StartSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
		}

		LeaveLobbyButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("LeaveLobbyButton"));
		LeaveLobbyButton->SetBackgroundColor(FLinearColor(0.75f, 0.22f, 0.22f, 1.0f));
		UTextBlock* LeaveText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("LeaveText"));
		LeaveText->SetText(LOCTEXT("LeaveLobbyButtonLabel", "离开大厅"));
		LeaveText->SetFont(FCoreStyle::GetDefaultFontStyle("Bold", 14));
		LeaveLobbyButton->SetContent(LeaveText);
		BtnRow->AddChildToHorizontalBox(LeaveLobbyButton);
	}

	return Super::RebuildWidget();
}

void UMNA_LobbyHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();

	bLeavingLobbyAfterDestroy = false;
	if (LeaveLobbyButton) LeaveLobbyButton->SetIsEnabled(true);

	if (ReadyButton)
	{
		ReadyButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleReadyButtonClicked);
		ReadyButton->OnClicked.AddDynamic(this, &ThisClass::HandleReadyButtonClicked);
	}
	if (StartGameButton)
	{
		StartGameButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleStartGameButtonClicked);
		StartGameButton->OnClicked.AddDynamic(this, &ThisClass::HandleStartGameButtonClicked);
	}
	if (LeaveLobbyButton)
	{
		LeaveLobbyButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleLeaveLobbyButtonClicked);
		LeaveLobbyButton->OnClicked.AddDynamic(this, &ThisClass::HandleLeaveLobbyButtonClicked);
	}

	TryBindLobbyStateDelegates();
	RefreshLobbyUI();
}

void UMNA_LobbyHUDWidget::NativeDestruct()
{
	bLeavingLobbyAfterDestroy = false;

	if (ReadyButton) ReadyButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleReadyButtonClicked);
	if (StartGameButton) StartGameButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleStartGameButtonClicked);
	if (LeaveLobbyButton) LeaveLobbyButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleLeaveLobbyButtonClicked);

	if (UMNA_SessionSubsystem* Sub = UMNA_SessionSubsystem::Get(this))
	{
		Sub->OnDestroySessionCompleteEvent.RemoveDynamic(this, &ThisClass::HandleDestroySessionComplete);
	}

	UnbindLobbyStateDelegates();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DeferredBindTimerHandle);
		World->GetTimerManager().ClearTimer(CountdownTickTimerHandle);
		World->GetTimerManager().ClearTimer(LeaveLobbySafetyTimerHandle);
	}
	Super::NativeDestruct();
}

void UMNA_LobbyHUDWidget::SetCursorToggleKeyDisplayName(const FText& InKeyName)
{
	CursorToggleKeyDisplayName = InKeyName;
	RefreshLobbyUI();
}

void UMNA_LobbyHUDWidget::TryBindLobbyStateDelegates()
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
		World->GetTimerManager().ClearTimer(DeferredBindTimerHandle);
	}
	else if (!World->GetTimerManager().IsTimerActive(DeferredBindTimerHandle))
	{
		World->GetTimerManager().SetTimer(
			DeferredBindTimerHandle,
			this,
			&ThisClass::TryBindLobbyStateDelegates,
			0.25f,
			true);
	}
}

void UMNA_LobbyHUDWidget::UnbindLobbyStateDelegates()
{
	if (UMNA_LobbyStateComponent* LobbyState = BoundLobbyState.Get())
	{
		LobbyState->OnLobbyPhaseChanged.RemoveDynamic(this, &ThisClass::HandleLobbyPhaseChanged);
		LobbyState->OnLobbyRosterChanged.RemoveDynamic(this, &ThisClass::HandleLobbyRosterChanged);
		LobbyState->OnLobbyCountdownChanged.RemoveDynamic(this, &ThisClass::HandleLobbyCountdownChanged);
	}
	BoundLobbyState.Reset();
}

void UMNA_LobbyHUDWidget::UpdateCountdownStatusText(int32 RemainingSeconds)
{
	if (!StatusText) return;
	const FNumberFormattingOptions NoGroupFmt = FNumberFormattingOptions::DefaultNoGrouping();
	StatusText->SetText(FText::Format(
		LOCTEXT("CountdownStatusFormat", "倒计时 {0} 秒后出发！任意玩家取消准备可中止倒计时"),
		FText::AsNumber(FMath::Max(0, RemainingSeconds), &NoGroupFmt)));
}

void UMNA_LobbyHUDWidget::HandleCountdownTick()
{
	UMNA_LobbyStateComponent* LobbyState = BoundLobbyState.Get();
	if (!IsValid(LobbyState) || LobbyState->GetLobbyPhase() != EMNA_LobbyPhase::Countdown)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(CountdownTickTimerHandle);
		}
		return;
	}
	UpdateCountdownStatusText(LobbyState->GetRemainingCountdownSeconds());
}

void UMNA_LobbyHUDWidget::HandleLobbyPhaseChanged(EMNA_LobbyPhase NewPhase)
{
	RefreshLobbyUI();
}

void UMNA_LobbyHUDWidget::HandleLobbyRosterChanged()
{
	RefreshLobbyUI();
}

void UMNA_LobbyHUDWidget::HandleLobbyCountdownChanged(int32 RemainingSeconds)
{
	UMNA_LobbyStateComponent* LobbyState = BoundLobbyState.Get();
	if (IsValid(LobbyState) && LobbyState->GetLobbyPhase() == EMNA_LobbyPhase::Countdown)
	{
		UpdateCountdownStatusText(RemainingSeconds);
		return;
	}
	RefreshLobbyUI();
}

void UMNA_LobbyHUDWidget::RefreshLobbyUI()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableLobbyHUD)
	{
		World->GetTimerManager().ClearTimer(CountdownTickTimerHandle);
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	if (!BoundLobbyState.IsValid()) TryBindLobbyStateDelegates();

	AGameStateBase* GS = World->GetGameState();
	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World);
	if (!GS || !LobbyState)
	{
		World->GetTimerManager().ClearTimer(CountdownTickTimerHandle);
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	const EMNA_LobbyPhase CurrentPhase = LobbyState->GetLobbyPhase();
	if (CurrentPhase != EMNA_LobbyPhase::Lobby && CurrentPhase != EMNA_LobbyPhase::Countdown)
	{
		World->GetTimerManager().ClearTimer(CountdownTickTimerHandle);
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	if (CurrentPhase == EMNA_LobbyPhase::Countdown)
	{
		if (!World->GetTimerManager().IsTimerActive(CountdownTickTimerHandle))
		{
			World->GetTimerManager().SetTimer(
				CountdownTickTimerHandle,
				this,
				&ThisClass::HandleCountdownTick,
				0.25f,
				true);
		}
	}
	else
	{
		World->GetTimerManager().ClearTimer(CountdownTickTimerHandle);
	}

	APlayerController* LocalPC = GetOwningPlayer();
	const bool bIsHost = (LocalPC && LocalPC->PlayerState)
		? LobbyState->IsPlayerLobbyHost(LocalPC->PlayerState)
		: (LocalPC && LocalPC->HasAuthority());
	const UMNA_LobbyPlayerComponent* LocalLobbyComp = LocalPC ? UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(LocalPC) : nullptr;
	const bool bLocalReady = LocalLobbyComp ? LocalLobbyComp->IsLobbyReady() : false;
	const bool bAllReady = LobbyState->AreAllLobbyPlayersReady();

	const FText KeyText = CursorToggleKeyDisplayName.IsEmpty()
		? LOCTEXT("DefaultCursorKey", "F8")
		: CursorToggleKeyDisplayName;

	const FString RoomName = LobbyState->GetRoomDisplayName();
	if (TitleText)
	{
		if (!RoomName.IsEmpty())
		{
			TitleText->SetText(FText::Format(
				LOCTEXT("RoomTitleFormat", "{0} ({1} 鼠标切换)"),
				FText::FromString(RoomName),
				KeyText));
		}
		else
		{
			TitleText->SetText(FText::Format(
				LOCTEXT("DefaultTitleFormat", "联机准备大厅 ({0} 隐藏/显示鼠标)"),
				KeyText));
		}
	}

	if (StatusText)
	{
		if (CurrentPhase == EMNA_LobbyPhase::Countdown)
		{
			UpdateCountdownStatusText(LobbyState->GetRemainingCountdownSeconds());
		}
		else
		{
			const FNumberFormattingOptions NoGroupFmt = FNumberFormattingOptions::DefaultNoGrouping();
			StatusText->SetText(FText::Format(
				LOCTEXT("LobbyStatusFormat", "当前人数: {0}  |  {1}  |  {2}"),
				FText::AsNumber(GS->PlayerArray.Num(), &NoGroupFmt),
				bIsHost ? LOCTEXT("LocalIsRoomHost", "您是房间房主") : LOCTEXT("LocalIsRoomMember", "您是房间成员"),
				bAllReady ? LOCTEXT("AllPlayersReady", "全员已就绪！") : LOCTEXT("WaitingForReady", "等待玩家点击准备...")));
		}
	}

	const bool bHostImplicitReady = Config.bHostImplicitlyReady;

	if (ReadyButton && ReadyButtonText)
	{
		if (bIsHost && bHostImplicitReady)
		{
			ReadyButton->SetVisibility(ESlateVisibility::Collapsed);
		}
		else
		{
			ReadyButton->SetVisibility(ESlateVisibility::Visible);
			ReadyButtonText->SetText(bLocalReady ? LOCTEXT("CancelReadyLabel", "取消准备") : LOCTEXT("ReadyButtonLabel", "准备"));
			ReadyButton->SetBackgroundColor(bLocalReady
				? FLinearColor(0.75f, 0.50f, 0.15f, 1.0f)
				: FLinearColor(0.15f, 0.55f, 0.85f, 1.0f));
		}
	}

	if (StartGameButton && StartGameButtonText)
	{
		StartGameButton->SetVisibility(bIsHost ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		const bool bCanClickStart = (CurrentPhase == EMNA_LobbyPhase::Countdown) || bAllReady;
		StartGameButton->SetIsEnabled(bCanClickStart);
		if (CurrentPhase == EMNA_LobbyPhase::Countdown)
		{
			StartGameButtonText->SetText(LOCTEXT("CancelCountdownLabel", "取消倒计时"));
			StartGameButton->SetBackgroundColor(FLinearColor(0.80f, 0.45f, 0.12f, 1.0f));
		}
		else
		{
			StartGameButtonText->SetText(bAllReady ? LOCTEXT("StartGameLabel", "开始游戏") : LOCTEXT("WaitingAllReadyLabel", "等待全员准备..."));
			StartGameButton->SetBackgroundColor(bAllReady
				? FLinearColor(0.15f, 0.72f, 0.32f, 1.0f)
				: FLinearColor(0.30f, 0.30f, 0.32f, 0.8f));
		}
	}

	if (PlayerListBox && WidgetTree)
	{
		PlayerListBox->ClearChildren();
		for (int32 i = 0; i < GS->PlayerArray.Num(); ++i)
		{
			APlayerState* PS = GS->PlayerArray[i];
			if (!IsValid(PS)) continue;

			const FString StableId = UMNA_IdentityLibrary::ResolvePlayerStableId(PS);
			const FString ShortId = UMNA_IdentityLibrary::FormatShortStableId(StableId);
			const UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PS);
			const FString DisplayName = (IdComp && !IdComp->GetVerifiedNickname().IsEmpty())
				? IdComp->GetVerifiedNickname()
				: PS->GetPlayerName();

			const bool bRowIsHost = LobbyState->IsPlayerLobbyHost(PS);
			const UMNA_LobbyPlayerComponent* RowLobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(PS);
			const bool bRowReady = (bRowIsHost && bHostImplicitReady) || (RowLobbyComp && RowLobbyComp->IsLobbyReady());

			UTextBlock* RowText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
			const FText RoleTag = bRowIsHost ? LOCTEXT("RowRoleHost", "[房主]") : LOCTEXT("RowRoleMember", "[成员]");
			const FText ReadyTag = bRowReady ? LOCTEXT("RowStateReady", "● 已准备") : LOCTEXT("RowStateNotReady", "○ 未准备");

			RowText->SetText(FText::Format(
				LOCTEXT("RosterRowFormat", "{0} {1} (#{2})   —   {3}"),
				RoleTag,
				FText::FromString(DisplayName),
				FText::FromString(ShortId),
				ReadyTag));

			RowText->SetColorAndOpacity(FSlateColor(
				bRowReady
				? FLinearColor(0.40f, 0.95f, 0.55f, 1.0f)
				: FLinearColor(0.95f, 0.72f, 0.42f, 1.0f)));

			RowText->SetFont(FCoreStyle::GetDefaultFontStyle("Regular", 14));

			if (UVerticalBoxSlot* RowSlot = PlayerListBox->AddChildToVerticalBox(RowText))
			{
				RowSlot->SetPadding(FMargin(0.f, 5.f));
			}
		}
	}
}

void UMNA_LobbyHUDWidget::HandleReadyButtonClicked()
{
	APlayerController* LocalPC = GetOwningPlayer();
	if (!LocalPC) return;

	const UMNA_LobbyPlayerComponent* LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(LocalPC);
	const bool bCurrentlyReady = LobbyComp ? LobbyComp->IsLobbyReady() : false;

	if (UMNA_ChatControllerComponent* ChatCtrl = LocalPC->FindComponentByClass<UMNA_ChatControllerComponent>())
	{
		ChatCtrl->ServerSetLobbyReady(!bCurrentlyReady);
	}
}

void UMNA_LobbyHUDWidget::HandleStartGameButtonClicked()
{
	if (APlayerController* LocalPC = GetOwningPlayer())
	{
		if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(LocalPC))
		{
			ChatCtrl->ServerRequestToggleLobbyStart();
			return;
		}
	}

	UWorld* World = GetWorld();
	if (!World) return;

	if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(World))
	{
		if (LobbyState->GetLobbyPhase() == EMNA_LobbyPhase::Countdown)
		{
			if (LobbyState->GetOwner() && LobbyState->GetOwner()->HasAuthority())
			{
				LobbyState->CancelReadyCountdown_Authority();
			}
			return;
		}
	}

	if (UMNA_SessionSubsystem* Sub = UMNA_SessionSubsystem::Get(this))
	{
		Sub->StartLobbyGame();
	}
}

void UMNA_LobbyHUDWidget::HandleLeaveLobbyButtonClicked()
{
	if (bLeavingLobbyAfterDestroy) return;

	if (const UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
	{
		if (LobbyState->UsesInPlaceMatchTransition())
		{
			if (APlayerController* LocalPC = GetOwningPlayer())
			{
				if (UMNA_ChatControllerComponent* ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(LocalPC))
				{
					ChatCtrl->HideLobbyHUD();
				}
			}
			return;
		}
	}

	if (UMNA_SessionSubsystem* Sub = UMNA_SessionSubsystem::Get(this))
	{
		bLeavingLobbyAfterDestroy = true;
		if (LeaveLobbyButton) LeaveLobbyButton->SetIsEnabled(false);
		if (StatusText) StatusText->SetText(LOCTEXT("LeavingLobbyStatus", "正在退出会话并返回大厅..."));

		Sub->OnDestroySessionCompleteEvent.AddUniqueDynamic(this, &ThisClass::HandleDestroySessionComplete);
		Sub->DestroySession();

		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(
				LeaveLobbySafetyTimerHandle,
				FTimerDelegate::CreateWeakLambda(this, [this]()
				{
					if (bLeavingLobbyAfterDestroy)
					{
						TravelAfterLeaveLobby();
					}
				}),
				2.0f,
				false);
		}
		return;
	}

	TravelAfterLeaveLobby();
}

void UMNA_LobbyHUDWidget::HandleDestroySessionComplete(bool bSuccess)
{
	if (UMNA_SessionSubsystem* Sub = UMNA_SessionSubsystem::Get(this))
	{
		Sub->OnDestroySessionCompleteEvent.RemoveDynamic(this, &ThisClass::HandleDestroySessionComplete);
	}
	if (!bLeavingLobbyAfterDestroy) return;
	TravelAfterLeaveLobby();
}

void UMNA_LobbyHUDWidget::TravelAfterLeaveLobby()
{
	bLeavingLobbyAfterDestroy = false;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LeaveLobbySafetyTimerHandle);
	}
	if (LeaveLobbyButton) LeaveLobbyButton->SetIsEnabled(true);

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (Config.DefaultLobbyMapPath.IsEmpty()) return;

	const UWorld* CurrentWorld = GetWorld();
	if (CurrentWorld && CurrentWorld->GetNetMode() == NM_Client)
	{
		if (APlayerController* LocalPC = GetOwningPlayer())
		{
			LocalPC->ClientTravel(Config.DefaultLobbyMapPath, TRAVEL_Absolute);
			return;
		}
	}

	UGameplayStatics::OpenLevel(this, FName(*Config.DefaultLobbyMapPath), true);
}

#undef LOCTEXT_NAMESPACE
