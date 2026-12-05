// Copyright @Cooker Dev

#include "UI/C_CardGameWidget.h"

#include "Actors/C_CardGameTableActor.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/C_CardGameSessionComponent.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Solvers/C_CardGameDDZBotSolver.h"
#include "Styling/SlateTypes.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "OakhavenCardGameWidget"

void UC_DDZHandCardButton::InitCardId(int32 InCardId)
{
	CardId = InCardId;
	OnClicked.RemoveDynamic(this, &UC_DDZHandCardButton::HandleInternalClicked);
	OnClicked.AddDynamic(this, &UC_DDZHandCardButton::HandleInternalClicked);
}

void UC_DDZHandCardButton::HandleInternalClicked()
{
	OnCardClickedNative.ExecuteIfBound(CardId);
}

void UC_CardGameWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true);

	if (!bButtonsBound)
	{
		if (IsValid(BlackjackModeButton)) BlackjackModeButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleSelectBlackjackModeClicked);
		if (IsValid(DouDiZhuModeButton)) DouDiZhuModeButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleSelectDouDiZhuModeClicked);
		if (IsValid(SelectLeftOpponentButton)) SelectLeftOpponentButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleSelectLeftOpponentClicked);
		if (IsValid(SelectRightOpponentButton)) SelectRightOpponentButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleSelectRightOpponentClicked);
		if (IsValid(CameraToggleButton)) CameraToggleButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleCameraToggleClicked);
		if (IsValid(LeaveTableButton)) LeaveTableButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleLeaveTableClicked);

		if (IsValid(BetTier1Button)) BetTier1Button->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleBetTier1Clicked);
		if (IsValid(BetTier2Button)) BetTier2Button->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleBetTier2Clicked);
		if (IsValid(BetTier3Button)) BetTier3Button->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleBetTier3Clicked);
		if (IsValid(HitButton)) HitButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleHitClicked);
		if (IsValid(StandButton)) StandButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleStandClicked);
		if (IsValid(DoubleDownButton)) DoubleDownButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleDoubleDownClicked);
		if (IsValid(PlayAgainButton)) PlayAgainButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandlePlayAgainClicked);
		if (IsValid(RoundOverLeaveButton)) RoundOverLeaveButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleLeaveTableClicked);

		if (IsValid(DDZStake1Button)) DDZStake1Button->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleDDZStake1Clicked);
		if (IsValid(DDZStake2Button)) DDZStake2Button->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleDDZStake2Clicked);
		if (IsValid(DDZStake3Button)) DDZStake3Button->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleDDZStake3Clicked);
		if (IsValid(DDZBidPassButton)) DDZBidPassButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleDDZBidPassClicked);
		if (IsValid(DDZBid1Button)) DDZBid1Button->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleDDZBid1Clicked);
		if (IsValid(DDZBid2Button)) DDZBid2Button->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleDDZBid2Clicked);
		if (IsValid(DDZBid3Button)) DDZBid3Button->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleDDZBid3Clicked);
		if (IsValid(DDZHintButton)) DDZHintButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleDDZHintClicked);
		if (IsValid(DDZPlayButton)) DDZPlayButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleDDZPlayClicked);
		if (IsValid(DDZPassButton)) DDZPassButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleDDZPassClicked);
		if (IsValid(DDZClearSelectionButton)) DDZClearSelectionButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleDDZClearSelectionClicked);
		if (IsValid(DDZPlayAgainButton)) DDZPlayAgainButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandlePlayAgainClicked);
		if (IsValid(DDZRoundOverLeaveButton)) DDZRoundOverLeaveButton->OnClicked.AddUniqueDynamic(this, &UC_CardGameWidget::HandleLeaveTableClicked);

		bButtonsBound = true;
	}

	RefreshFromTableState();
}

void UC_CardGameWidget::NativeDestruct()
{
	UnbindSessionAndTable();
	Super::NativeDestruct();
}

void UC_CardGameWidget::BindSessionAndTable(UC_CardGameSessionComponent* InSession, AC_CardGameTableActor* InTable)
{
	UnbindSessionAndTable();

	BoundSession = InSession;
	BoundTable = InTable;

	if (IsValid(InTable))
	{
		TableUpdatedHandle = InTable->OnTableStateUpdated.AddUObject(this, &UC_CardGameWidget::HandleTableStateUpdated);
	}
	if (IsValid(InSession))
	{
		PrivateHandUpdatedHandle = InSession->OnPrivateDDZHandUpdated.AddUObject(this, &UC_CardGameWidget::HandlePrivateDDZHandUpdated);
	}

	if (APlayerController* PC = GetOwningPlayer())
	{
		if (UNI_InventoryBaseComponent* MainInv = AC_CardGameTableActor::ResolvePlayerMainInventory(PC))
		{
			BoundInventory = MainInv;
			MainInv->OnMoneyChanged.AddUniqueDynamic(this, &UC_CardGameWidget::HandlePlayerMoneyChanged);
		}
	}

	RefreshFromTableState();
}

void UC_CardGameWidget::UnbindSessionAndTable()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TransientNoticeTimerHandle);
	}

	if (AC_CardGameTableActor* Table = BoundTable.Get())
	{
		if (TableUpdatedHandle.IsValid()) Table->OnTableStateUpdated.Remove(TableUpdatedHandle);
	}
	TableUpdatedHandle.Reset();

	if (UC_CardGameSessionComponent* Session = BoundSession.Get())
	{
		if (PrivateHandUpdatedHandle.IsValid()) Session->OnPrivateDDZHandUpdated.Remove(PrivateHandUpdatedHandle);
	}
	PrivateHandUpdatedHandle.Reset();

	if (UNI_InventoryBaseComponent* Inv = BoundInventory.Get())
	{
		Inv->OnMoneyChanged.RemoveDynamic(this, &UC_CardGameWidget::HandlePlayerMoneyChanged);
	}
	BoundInventory.Reset();
	BoundSession.Reset();
	BoundTable.Reset();
	SelectedDDZCardIds.Reset();
	CachedRenderedDDZCardIds.Reset();
}

void UC_CardGameWidget::ShowTransientNotice(const FText& NoticeText)
{
	TransientNoticeText = NoticeText;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(TransientNoticeTimerHandle);
		World->GetTimerManager().SetTimer(TransientNoticeTimerHandle, this, &UC_CardGameWidget::ClearTransientNotice, 3.2f, false);
	}
	RefreshFromTableState();
}

void UC_CardGameWidget::ClearTransientNotice()
{
	TransientNoticeText = FText::GetEmpty();
	RefreshFromTableState();
}

int32 UC_CardGameWidget::GetLocalSeatIndex() const
{
	if (const UC_CardGameSessionComponent* Session = BoundSession.Get()) return Session->GetLocalSeatIndex();
	return 0;
}

FReply UC_CardGameWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	UC_CardGameSessionComponent* Session = BoundSession.Get();
	AC_CardGameTableActor* Table = BoundTable.Get();
	if (!IsValid(Session) || !IsValid(Table)) return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);

	if (Key == EKeys::Escape)
	{
		HandleLeaveTableClicked();
		return FReply::Handled();
	}
	if (Key == EKeys::V || Key == EKeys::Tab)
	{
		HandleCameraToggleClicked();
		return FReply::Handled();
	}
	if (Key == EKeys::Q)
	{
		const EC_CardCameraFocusTarget Target = (Session->GetTableCameraFocusTarget() == EC_CardCameraFocusTarget::LeftOpponent)
			? EC_CardCameraFocusTarget::TableSurface
			: EC_CardCameraFocusTarget::LeftOpponent;
		Session->SetTableCameraFocusTarget(Target);
		RefreshCameraToggleLabel();
		return FReply::Handled();
	}

	const EC_CardGameType GameType = Table->GetActiveGameType();
	const EC_CardTableSessionPhase Phase = Table->GetSessionPhase();

	// 21 点快捷键
	if (GameType == EC_CardGameType::Blackjack)
	{
		if (Key == EKeys::E && Phase != EC_CardTableSessionPhase::PlayerTurn)
		{
			const EC_CardCameraFocusTarget Target = (Session->GetTableCameraFocusTarget() == EC_CardCameraFocusTarget::RightOpponent)
				? EC_CardCameraFocusTarget::TableSurface
				: EC_CardCameraFocusTarget::RightOpponent;
			Session->SetTableCameraFocusTarget(Target);
			RefreshCameraToggleLabel();
			return FReply::Handled();
		}

		if (Phase == EC_CardTableSessionPhase::Betting || Phase == EC_CardTableSessionPhase::RoundOver)
		{
			if (Key == EKeys::One || Key == EKeys::NumPadOne) { HandleBetTier1Clicked(); return FReply::Handled(); }
			if (Key == EKeys::Two || Key == EKeys::NumPadTwo) { HandleBetTier2Clicked(); return FReply::Handled(); }
			if (Key == EKeys::Three || Key == EKeys::NumPadThree) { HandleBetTier3Clicked(); return FReply::Handled(); }
			if (Phase == EC_CardTableSessionPhase::RoundOver && (Key == EKeys::SpaceBar || Key == EKeys::Enter))
			{
				HandlePlayAgainClicked();
				return FReply::Handled();
			}
		}
		else if (Phase == EC_CardTableSessionPhase::PlayerTurn)
		{
			if (Key == EKeys::H || Key == EKeys::SpaceBar) { HandleHitClicked(); return FReply::Handled(); }
			if (Key == EKeys::S || Key == EKeys::E) { HandleStandClicked(); return FReply::Handled(); }
			if (Key == EKeys::D) { HandleDoubleDownClicked(); return FReply::Handled(); }
		}
		return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
	}

	// 斗地主快捷键
	if (Key == EKeys::E)
	{
		const EC_CardCameraFocusTarget Target = (Session->GetTableCameraFocusTarget() == EC_CardCameraFocusTarget::RightOpponent)
			? EC_CardCameraFocusTarget::TableSurface
			: EC_CardCameraFocusTarget::RightOpponent;
		Session->SetTableCameraFocusTarget(Target);
		RefreshCameraToggleLabel();
		return FReply::Handled();
	}

	const FC_DDZPublicSnapshot& DDZ = Table->GetDDZPublicSnapshot();
	const int32 LocalSeat = GetLocalSeatIndex();

	if (Phase == EC_CardTableSessionPhase::Betting)
	{
		if (Key == EKeys::One || Key == EKeys::NumPadOne) { HandleDDZStake1Clicked(); return FReply::Handled(); }
		if (Key == EKeys::Two || Key == EKeys::NumPadTwo) { HandleDDZStake2Clicked(); return FReply::Handled(); }
		if (Key == EKeys::Three || Key == EKeys::NumPadThree) { HandleDDZStake3Clicked(); return FReply::Handled(); }
	}
	else if (Phase == EC_CardTableSessionPhase::RoundOver)
	{
		if (Key == EKeys::SpaceBar || Key == EKeys::Enter) { HandlePlayAgainClicked(); return FReply::Handled(); }
	}
	else if (Table->IsMatchActive() && DDZ.CurrentTurnSeat == LocalSeat)
	{
		if (DDZ.Phase == EMGC_DDZPhase::Bidding)
		{
			if (Key == EKeys::Zero || Key == EKeys::NumPadZero || Key == EKeys::P) { HandleDDZBidPassClicked(); return FReply::Handled(); }
			if (Key == EKeys::One || Key == EKeys::NumPadOne) { HandleDDZBid1Clicked(); return FReply::Handled(); }
			if (Key == EKeys::Two || Key == EKeys::NumPadTwo) { HandleDDZBid2Clicked(); return FReply::Handled(); }
			if (Key == EKeys::Three || Key == EKeys::NumPadThree) { HandleDDZBid3Clicked(); return FReply::Handled(); }
		}
		else if (DDZ.Phase == EMGC_DDZPhase::Playing)
		{
			if (Key == EKeys::H) { HandleDDZHintClicked(); return FReply::Handled(); }
			if (Key == EKeys::SpaceBar || Key == EKeys::Enter) { HandleDDZPlayClicked(); return FReply::Handled(); }
			if (Key == EKeys::P) { HandleDDZPassClicked(); return FReply::Handled(); }
			if (Key == EKeys::C) { HandleDDZClearSelectionClicked(); return FReply::Handled(); }
		}
	}

	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UC_CardGameWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (InKeyEvent.GetKey() == EKeys::Escape && BoundSession.IsValid())
	{
		HandleLeaveTableClicked();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

int32 UC_CardGameWidget::ResolveBetTierAmount(int32 TierIndex) const
{
	if (const AC_CardGameTableActor* Table = BoundTable.Get())
	{
		const TArray<int32>& Tiers = Table->GetBetTiers();
		if (Tiers.IsValidIndex(TierIndex)) return Tiers[TierIndex];
	}
	static const int32 DefaultTiers[3] = { 10, 25, 50 };
	return DefaultTiers[FMath::Clamp(TierIndex, 0, 2)];
}

int32 UC_CardGameWidget::ResolveDDZStakeAmount(int32 TierIndex) const
{
	if (const AC_CardGameTableActor* Table = BoundTable.Get())
	{
		const TArray<int32>& Tiers = Table->GetDDZStakeTiers();
		if (Tiers.IsValidIndex(TierIndex)) return Tiers[TierIndex];
	}
	static const int32 DefaultStakes[3] = { 5, 10, 25 };
	return DefaultStakes[FMath::Clamp(TierIndex, 0, 2)];
}

int32 UC_CardGameWidget::GetCurrentPlayerGold() const
{
	if (const UNI_InventoryBaseComponent* Inv = BoundInventory.Get()) return Inv->GetMoney();
	if (APlayerController* PC = GetOwningPlayer())
	{
		if (const UNI_InventoryBaseComponent* Inv = AC_CardGameTableActor::ResolvePlayerMainInventory(PC))
		{
			return Inv->GetMoney();
		}
	}
	return 0;
}

void UC_CardGameWidget::RefreshCameraToggleLabel()
{
	if (!IsValid(CameraToggleText)) return;
	const UC_CardGameSessionComponent* Session = BoundSession.Get();
	const EC_CardCameraFocusTarget Focus = IsValid(Session) ? Session->GetTableCameraFocusTarget() : EC_CardCameraFocusTarget::TableSurface;

	switch (Focus)
	{
	case EC_CardCameraFocusTarget::LeftOpponent:
		CameraToggleText->SetText(LOCTEXT("CamFocusLeft", "切换视角 [V] · 左席"));
		break;
	case EC_CardCameraFocusTarget::RightOpponent:
		CameraToggleText->SetText(LOCTEXT("CamFocusRight", "切换视角 [V] · 右席"));
		break;
	case EC_CardCameraFocusTarget::TableSurface:
	default:
		CameraToggleText->SetText(LOCTEXT("CamFocusTable", "抬眼看牌友 [V]"));
		break;
	}
}

void UC_CardGameWidget::RefreshFromTableState()
{
	AC_CardGameTableActor* Table = BoundTable.Get();
	if (!IsValid(Table)) return;

	const int32 PlayerGold = GetCurrentPlayerGold();
	const int32 OccupiedCount = Table->GetOccupiedSeatCount();
	const bool bCanSwitchMode = !Table->IsMatchActive();
	const EC_CardGameType GameType = Table->GetActiveGameType();

	// 1. 钱包与视角按钮
	if (IsValid(PlayerGoldText))
	{
		PlayerGoldText->SetText(FText::Format(LOCTEXT("PlayerGoldFmt", "行囊金币：{0}"), FText::AsNumber(PlayerGold)));
	}
	RefreshCameraToggleLabel();

	// 2. 顶部玩法切换栏（21点 / 斗地主）
	if (IsValid(GameModeBar))
	{
		GameModeBar->SetVisibility(OccupiedCount >= 2 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (IsValid(BlackjackModeButton) && IsValid(BlackjackModeText))
	{
		BlackjackModeButton->SetIsEnabled(bCanSwitchMode && Table->CanPlayBlackjack());
		BlackjackModeText->SetText(GameType == EC_CardGameType::Blackjack
			? LOCTEXT("ModeBJSelected", "● 21点")
			: LOCTEXT("ModeBJ", "21点"));
	}
	if (IsValid(DouDiZhuModeButton) && IsValid(DouDiZhuModeText))
	{
		const bool bDDZUnlocked = Table->CanPlayDouDiZhu();
		DouDiZhuModeButton->SetIsEnabled(bCanSwitchMode && bDDZUnlocked);
		if (!bDDZUnlocked)
		{
			DouDiZhuModeText->SetText(FText::Format(LOCTEXT("ModeDDZLocked", "斗地主 ({0}/3)"), FText::AsNumber(OccupiedCount)));
		}
		else
		{
			DouDiZhuModeText->SetText(GameType == EC_CardGameType::DouDiZhu
				? LOCTEXT("ModeDDZSelected", "● 斗地主")
				: LOCTEXT("ModeDDZ", "斗地主"));
		}
	}

	// 3. 左右席状态卡片（在斗地主或 3 人满席时显示，让左/右牌友状态清晰可见）
	const int32 LocalSeat = GetLocalSeatIndex();
	const int32 LeftSeatIdx = AC_CardGameTableActor::GetLeftRelativeSeatIndex(LocalSeat);
	const int32 RightSeatIdx = AC_CardGameTableActor::GetRightRelativeSeatIndex(LocalSeat);
	const FC_CardTableSeatState* LeftSeat = Table->GetSeatState(LeftSeatIdx);
	const FC_CardTableSeatState* RightSeat = Table->GetSeatState(RightSeatIdx);

	// 21 点 3 人齐席时的自由选对手胶囊
	const bool bShowOpponentPicker = (GameType == EC_CardGameType::Blackjack) && Table->CanPlayDouDiZhu() && !Table->IsMatchActive();
	if (IsValid(OpponentSelectorBox))
	{
		OpponentSelectorBox->SetVisibility(bShowOpponentPicker ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (bShowOpponentPicker)
	{
		const int32 ChosenOppSeat = Table->GetBlackjackOpponentSeatIndex();
		if (IsValid(SelectLeftOpponentText) && LeftSeat)
		{
			const bool bPicked = (ChosenOppSeat == LeftSeatIdx);
			SelectLeftOpponentText->SetText(FText::Format(
				bPicked ? LOCTEXT("PickLeftActive", "★ 左席·{0}") : LOCTEXT("PickLeft", "左席·{0}"),
				FText::FromString(LeftSeat->DisplayName)));
		}
		if (IsValid(SelectRightOpponentText) && RightSeat)
		{
			const bool bPicked = (ChosenOppSeat == RightSeatIdx);
			SelectRightOpponentText->SetText(FText::Format(
				bPicked ? LOCTEXT("PickRightActive", "★ 右席·{0}") : LOCTEXT("PickRight", "右席·{0}"),
				FText::FromString(RightSeat->DisplayName)));
		}
	}

	// 4. 分玩法刷新主体面板
	if (GameType == EC_CardGameType::DouDiZhu)
	{
		if (IsValid(GameControlsSwitcher)) GameControlsSwitcher->SetActiveWidgetIndex(1);
		RefreshDouDiZhuView(Table, PlayerGold);
	}
	else
	{
		if (IsValid(GameControlsSwitcher)) GameControlsSwitcher->SetActiveWidgetIndex(0);
		RefreshBlackjackView(Table, PlayerGold);
	}
}

void UC_CardGameWidget::RefreshBlackjackView(AC_CardGameTableActor* Table, int32 PlayerGold)
{
	const EC_CardTableSessionPhase Phase = Table->GetSessionPhase();
	const bool bHasOpponent = Table->HasSeatedOpponent();
	const int32 CurrentBet = Table->GetCurrentBet();

	// 21 点模式下折叠斗地主左右侧栏，保持极简开阔构图
	if (IsValid(LeftSeatPanel)) LeftSeatPanel->SetVisibility(ESlateVisibility::Collapsed);
	if (IsValid(RightSeatPanel)) RightSeatPanel->SetVisibility(ESlateVisibility::Collapsed);

	if (IsValid(OpponentNameText))
	{
		OpponentNameText->SetText(bHasOpponent
			? FText::Format(LOCTEXT("OpponentNamed", "庄家 · {0}"), FText::FromString(Table->GetOpponentDisplayName()))
			: LOCTEXT("OpponentVacant", "对面席位 · 空缺"));
	}

	if (IsValid(OpponentScoreText))
	{
		if (!bHasOpponent)
		{
			OpponentScoreText->SetText(LOCTEXT("WaitSeatSub", "等待酒馆居民走来入座"));
		}
		else if (Phase == EC_CardTableSessionPhase::PlayerTurn)
		{
			OpponentScoreText->SetText(FText::Format(LOCTEXT("DealerVisibleFmt", "明牌 {0} 点 + 暗牌"), FText::AsNumber(Table->GetDealerVisibleScore())));
		}
		else if (Phase == EC_CardTableSessionPhase::DealerTurn || Phase == EC_CardTableSessionPhase::RoundOver)
		{
			OpponentScoreText->SetText(FText::Format(LOCTEXT("DealerTotalFmt", "庄家点数：{0}"), FText::AsNumber(Table->GetDealerVisibleScore())));
		}
		else
		{
			OpponentScoreText->SetText(Table->CanPlayDouDiZhu()
				? LOCTEXT("OpponentReady3Seat", "3人齐席 · 可选对手或切斗地主")
				: LOCTEXT("OpponentReady", "已就座 · 等待下注"));
		}
	}

	if (IsValid(SessionRecordText))
	{
		SessionRecordText->SetText(FText::Format(
			LOCTEXT("SessionRecordFmt", "战绩  {0} 胜 · {1} 负"),
			FText::AsNumber(Table->GetPlayerWins()),
			FText::AsNumber(Table->GetOpponentWins())));
	}

	if (IsValid(CurrentPotText))
	{
		CurrentPotText->SetText(CurrentBet > 0
			? FText::Format(LOCTEXT("CurrentPotFmt", "本局押注：{0} 金币"), FText::AsNumber(CurrentBet))
			: LOCTEXT("NoPotYet", "本局押注：未下注"));
	}

	if (IsValid(PlayerScoreText))
	{
		if (Phase == EC_CardTableSessionPhase::PlayerTurn || Phase == EC_CardTableSessionPhase::DealerTurn || Phase == EC_CardTableSessionPhase::RoundOver)
		{
			PlayerScoreText->SetText(Table->IsPlayerScoreSoft()
				? FText::Format(LOCTEXT("PlayerSoftScoreFmt", "你的点数：{0}（软牌）"), FText::AsNumber(Table->GetPlayerScore()))
				: FText::Format(LOCTEXT("PlayerScoreFmt", "你的点数：{0}"), FText::AsNumber(Table->GetPlayerScore())));
		}
		else
		{
			PlayerScoreText->SetText(LOCTEXT("PlayerIdlePrompt", "酒馆二十一点 · 黑杰克 3:2 赔付"));
		}
	}

	const bool bShowBetting = (Phase == EC_CardTableSessionPhase::WaitingForOpponent || Phase == EC_CardTableSessionPhase::Betting || Phase == EC_CardTableSessionPhase::Idle);
	const bool bShowPlay = (Phase == EC_CardTableSessionPhase::PlayerTurn || Phase == EC_CardTableSessionPhase::DealerTurn);
	const bool bShowRoundOver = (Phase == EC_CardTableSessionPhase::RoundOver);

	if (IsValid(BettingControlsBox)) BettingControlsBox->SetVisibility(bShowBetting ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (IsValid(PlayControlsBox)) PlayControlsBox->SetVisibility(bShowPlay ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (IsValid(RoundOverControlsBox)) RoundOverControlsBox->SetVisibility(bShowRoundOver ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);

	const int32 Bet1 = ResolveBetTierAmount(0);
	const int32 Bet2 = ResolveBetTierAmount(1);
	const int32 Bet3 = ResolveBetTierAmount(2);
	if (IsValid(BetTier1Text)) BetTier1Text->SetText(FText::Format(LOCTEXT("Bet1Fmt", "押 {0} 金币 [1]"), FText::AsNumber(Bet1)));
	if (IsValid(BetTier2Text)) BetTier2Text->SetText(FText::Format(LOCTEXT("Bet2Fmt", "押 {0} 金币 [2]"), FText::AsNumber(Bet2)));
	if (IsValid(BetTier3Text)) BetTier3Text->SetText(FText::Format(LOCTEXT("Bet3Fmt", "押 {0} 金币 [3]"), FText::AsNumber(Bet3)));

	const bool bCanBetNow = bHasOpponent && (Phase == EC_CardTableSessionPhase::Betting);
	if (IsValid(BetTier1Button)) BetTier1Button->SetIsEnabled(bCanBetNow && PlayerGold >= Bet1);
	if (IsValid(BetTier2Button)) BetTier2Button->SetIsEnabled(bCanBetNow && PlayerGold >= Bet2);
	if (IsValid(BetTier3Button)) BetTier3Button->SetIsEnabled(bCanBetNow && PlayerGold >= Bet3);

	const bool bIsMyTurn = (Phase == EC_CardTableSessionPhase::PlayerTurn);
	if (IsValid(HitButton)) HitButton->SetIsEnabled(bIsMyTurn);
	if (IsValid(StandButton)) StandButton->SetIsEnabled(bIsMyTurn);
	if (IsValid(DoubleDownButton)) DoubleDownButton->SetIsEnabled(bIsMyTurn && Table->CanPlayerDoubleDown() && PlayerGold >= CurrentBet);

	FText BannerTitle;
	FText BannerSub;
	bool bShowBanner = false;

	if (!TransientNoticeText.IsEmpty())
	{
		bShowBanner = true;
		BannerTitle = TransientNoticeText;
		BannerSub = LOCTEXT("TransientHintSub", "提示");
	}
	else if (Phase == EC_CardTableSessionPhase::WaitingForOpponent || !bHasOpponent)
	{
		bShowBanner = true;
		BannerTitle = LOCTEXT("WaitOppTitle", "等待酒馆牌友入座对面……");
		BannerSub = LOCTEXT("WaitOppSub", "2 人落座可玩 21 点，3 人齐席解锁斗地主，随时按 [Esc] 起身");
	}
	else if (Phase == EC_CardTableSessionPhase::Betting && PlayerGold < Bet1)
	{
		bShowBanner = true;
		BannerTitle = LOCTEXT("LowGoldTitle", "行囊金币不足");
		BannerSub = FText::Format(LOCTEXT("LowGoldSub", "最低底注需要 {0} 金币，请先赚取金币后再来对弈"), FText::AsNumber(Bet1));
	}
	else if (Phase == EC_CardTableSessionPhase::DealerTurn)
	{
		bShowBanner = true;
		BannerTitle = LOCTEXT("DealerRevealTitle", "庄家揭开暗牌中……");
		BannerSub = LOCTEXT("DealerRevealSub", "庄家不足 17 点必须补牌");
	}
	else if (Phase == EC_CardTableSessionPhase::RoundOver)
	{
		bShowBanner = true;
		const int32 NetDelta = Table->GetLastNetGoldDelta();
		switch (Table->GetLastOutcome())
		{
		case EC_CardRoundOutcome::Blackjack:
			BannerTitle = FText::Format(LOCTEXT("OutBJ", "黑杰克大胜！ +{0} 金币"), FText::AsNumber(NetDelta));
			break;
		case EC_CardRoundOutcome::Win:
			BannerTitle = FText::Format(LOCTEXT("OutWin", "赢得本局！ +{0} 金币"), FText::AsNumber(NetDelta));
			break;
		case EC_CardRoundOutcome::Push:
			BannerTitle = LOCTEXT("OutPush", "势均力敌 · 平局退还押注");
			break;
		case EC_CardRoundOutcome::Bust:
			BannerTitle = FText::Format(LOCTEXT("OutBust", "爆牌落败  {0} 金币"), FText::AsNumber(NetDelta));
			break;
		case EC_CardRoundOutcome::Lose:
		default:
			BannerTitle = FText::Format(LOCTEXT("OutLose", "本局惜败  {0} 金币"), FText::AsNumber(NetDelta));
			break;
		}
		BannerSub = FText::Format(
			LOCTEXT("RoundOverCompare", "你 {0} 点 vs 庄家 {1} 点"),
			FText::AsNumber(Table->GetPlayerScore()),
			FText::AsNumber(Table->GetDealerVisibleScore()));
	}

	if (IsValid(StatusBannerBorder)) StatusBannerBorder->SetVisibility(bShowBanner ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (IsValid(StatusBannerText)) StatusBannerText->SetText(BannerTitle);
	if (IsValid(StatusSubText)) StatusSubText->SetText(BannerSub);

	if (IsValid(ControlHintText))
	{
		ControlHintText->SetText(LOCTEXT("BJControlsHint", "[1/2/3] 押注  ·  [H/空格] 要牌  ·  [S/E] 停牌  ·  [D] 双倍  ·  [Q/V] 环顾牌友  ·  [Esc] 起身"));
	}
}

void UC_CardGameWidget::RefreshDouDiZhuView(AC_CardGameTableActor* Table, int32 PlayerGold)
{
	const EC_CardTableSessionPhase Phase = Table->GetSessionPhase();
	const FC_DDZPublicSnapshot& DDZ = Table->GetDDZPublicSnapshot();
	const int32 LocalSeat = GetLocalSeatIndex();
	const int32 LeftSeatIdx = AC_CardGameTableActor::GetLeftRelativeSeatIndex(LocalSeat);
	const int32 RightSeatIdx = AC_CardGameTableActor::GetRightRelativeSeatIndex(LocalSeat);
	const FC_CardTableSeatState* LocalState = Table->GetSeatState(LocalSeat);
	const FC_CardTableSeatState* LeftState = Table->GetSeatState(LeftSeatIdx);
	const FC_CardTableSeatState* RightState = Table->GetSeatState(RightSeatIdx);

	// 顶部信息条：斗地主模式标题、当前倍率与底分
	if (IsValid(OpponentNameText))
	{
		if (Table->IsMatchActive() || Phase == EC_CardTableSessionPhase::RoundOver)
		{
			OpponentNameText->SetText(FText::Format(
				LOCTEXT("DDZHeaderActive", "酒馆斗地主 · 底分 {0} 金 × {1} 倍"),
				FText::AsNumber(DDZ.BaseStake),
				FText::AsNumber(FMath::Max(1, DDZ.Multiplier))));
		}
		else
		{
			OpponentNameText->SetText(LOCTEXT("DDZHeaderLobby", "酒馆斗地主 · 3 人齐席就绪"));
		}
	}

	if (IsValid(OpponentScoreText))
	{
		if (Table->IsMatchActive() && DDZ.Phase == EMGC_DDZPhase::Bidding)
		{
			OpponentScoreText->SetText(FText::Format(LOCTEXT("DDZBidSub", "叫地主阶段 · 当前最高 {0} 分"), FText::AsNumber(DDZ.CurrentBid)));
		}
		else if (Table->IsMatchActive() && DDZ.LandlordSeat >= 0)
		{
			const FC_CardTableSeatState* LandlordState = Table->GetSeatState(DDZ.LandlordSeat);
			const FString LandlordName = LandlordState ? LandlordState->DisplayName : TEXT("地主");
			OpponentScoreText->SetText(FText::Format(LOCTEXT("DDZLandlordSub", "地主：{0}（底牌已翻开）"), FText::FromString(LandlordName)));
		}
		else if (Phase == EC_CardTableSessionPhase::RoundOver)
		{
			OpponentScoreText->SetText(DDZ.bLandlordWon ? LOCTEXT("DDZLandlordWinSub", "地主胜出") : LOCTEXT("DDZFarmerWinSub", "农民联手胜出"));
		}
		else
		{
			OpponentScoreText->SetText(LOCTEXT("DDZChooseStakeSub", "选择每倍底分后发牌（54张含大小王）"));
		}
	}

	if (IsValid(SessionRecordText))
	{
		const int32 Wins = LocalState ? LocalState->SessionWins : Table->GetPlayerWins();
		const int32 Losses = LocalState ? LocalState->SessionLosses : Table->GetOpponentWins();
		SessionRecordText->SetText(FText::Format(LOCTEXT("DDZRecordFmt", "战绩  {0} 胜 · {1} 负"), FText::AsNumber(Wins), FText::AsNumber(Losses)));
	}

	if (IsValid(CurrentPotText))
	{
		CurrentPotText->SetText(Table->IsMatchActive() || Phase == EC_CardTableSessionPhase::RoundOver
			? FText::Format(LOCTEXT("DDZCurrentPotFmt", "当前倍率：{0} 金/倍 × {1}"), FText::AsNumber(DDZ.BaseStake), FText::AsNumber(FMath::Max(1, DDZ.Multiplier)))
			: LOCTEXT("DDZNoPotYet", "当前底分：待选"));
	}

	// 左右两位牌友徽章
	auto FillSideBadge = [&](UBorder* Panel, UTextBlock* NameTxt, UTextBlock* StatusTxt, const FC_CardTableSeatState* SeatState, const TCHAR* SideLabel)
	{
		if (!IsValid(Panel)) return;
		Panel->SetVisibility(ESlateVisibility::Visible);
		if (!SeatState || !SeatState->IsOccupied())
		{
			if (IsValid(NameTxt)) NameTxt->SetText(FText::FromString(FString::Printf(TEXT("%s · 空席"), SideLabel)));
			if (IsValid(StatusTxt)) StatusTxt->SetText(LOCTEXT("SideWait", "等待入座"));
			return;
		}

		const FString RoleTag = (Table->IsMatchActive() || Phase == EC_CardTableSessionPhase::RoundOver)
			? (SeatState->bIsLandlord ? TEXT("【地主】") : (DDZ.LandlordSeat >= 0 ? TEXT("【农民】") : TEXT("")))
			: TEXT("");
		const bool bIsTheirTurn = Table->IsMatchActive() && (DDZ.CurrentTurnSeat == SeatState->SeatIndex);
		if (IsValid(NameTxt))
		{
			NameTxt->SetText(FText::FromString(FString::Printf(TEXT("%s%s %s"),
				bIsTheirTurn ? TEXT("▶ ") : TEXT(""),
				*SeatState->DisplayName,
				*RoleTag)));
		}

		if (IsValid(StatusTxt))
		{
			if (!Table->IsMatchActive() && Phase != EC_CardTableSessionPhase::RoundOver)
			{
				StatusTxt->SetText(LOCTEXT("SideReady", "已就座"));
			}
			else if (DDZ.Phase == EMGC_DDZPhase::Bidding)
			{
				if (SeatState->LastBidScore < 0) StatusTxt->SetText(bIsTheirTurn ? LOCTEXT("SideBiddingNow", "思考叫分中…") : LOCTEXT("SideWaitBid", "等待叫分"));
				else if (SeatState->LastBidScore == 0) StatusTxt->SetText(LOCTEXT("SideBidPass", "不叫"));
				else StatusTxt->SetText(FText::Format(LOCTEXT("SideBidVal", "叫 {0} 分"), FText::AsNumber(SeatState->LastBidScore)));
			}
			else
			{
				const FString ActionStr = bIsTheirTurn
					? TEXT("出牌中…")
					: (SeatState->bPassedLastTurn ? TEXT("不出") : TEXT("持牌"));
				StatusTxt->SetText(FText::Format(
					LOCTEXT("SideCardCount", "余 {0} 张 · {1}"),
					FText::AsNumber(SeatState->RemainingCards),
					FText::FromString(ActionStr)));
			}
		}
	};
	FillSideBadge(LeftSeatPanel, LeftSeatNameText, LeftSeatStatusText, LeftState, TEXT("左席"));
	FillSideBadge(RightSeatPanel, RightSeatNameText, RightSeatStatusText, RightState, TEXT("右席"));

	// 底部操作栏子状态切换
	const bool bInLobby = (Phase == EC_CardTableSessionPhase::Betting || Phase == EC_CardTableSessionPhase::WaitingForOpponent || Phase == EC_CardTableSessionPhase::Idle);
	const bool bInBidding = Table->IsMatchActive() && (DDZ.Phase == EMGC_DDZPhase::Bidding);
	const bool bInPlaying = Table->IsMatchActive() && (DDZ.Phase == EMGC_DDZPhase::Playing);
	const bool bRoundOver = (Phase == EC_CardTableSessionPhase::RoundOver);
	const bool bMyTurn = Table->IsMatchActive() && (DDZ.CurrentTurnSeat == LocalSeat);

	if (IsValid(DDZStakeControlsBox)) DDZStakeControlsBox->SetVisibility(bInLobby ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (IsValid(DDZBidControlsBox)) DDZBidControlsBox->SetVisibility(bInBidding ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (IsValid(DDZPlayControlsBox)) DDZPlayControlsBox->SetVisibility(bInPlaying ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (IsValid(DDZRoundOverControlsBox)) DDZRoundOverControlsBox->SetVisibility(bRoundOver ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);

	// 选底分按钮
	const int32 S1 = ResolveDDZStakeAmount(0);
	const int32 S2 = ResolveDDZStakeAmount(1);
	const int32 S3 = ResolveDDZStakeAmount(2);
	if (IsValid(DDZStake1Text)) DDZStake1Text->SetText(FText::Format(LOCTEXT("DDZStake1Fmt", "底分 {0} 金 [1]"), FText::AsNumber(S1)));
	if (IsValid(DDZStake2Text)) DDZStake2Text->SetText(FText::Format(LOCTEXT("DDZStake2Fmt", "底分 {0} 金 [2]"), FText::AsNumber(S2)));
	if (IsValid(DDZStake3Text)) DDZStake3Text->SetText(FText::Format(LOCTEXT("DDZStake3Fmt", "底分 {0} 金 [3]"), FText::AsNumber(S3)));

	const bool bCanStartDDZ = bInLobby && Table->CanPlayDouDiZhu();
	if (IsValid(DDZStake1Button)) DDZStake1Button->SetIsEnabled(bCanStartDDZ && PlayerGold >= S1 * 2);
	if (IsValid(DDZStake2Button)) DDZStake2Button->SetIsEnabled(bCanStartDDZ && PlayerGold >= S2 * 2);
	if (IsValid(DDZStake3Button)) DDZStake3Button->SetIsEnabled(bCanStartDDZ && PlayerGold >= S3 * 2);

	// 叫分按钮
	if (IsValid(DDZBidPassButton)) DDZBidPassButton->SetIsEnabled(bInBidding && bMyTurn);
	if (IsValid(DDZBid1Button)) DDZBid1Button->SetIsEnabled(bInBidding && bMyTurn && DDZ.CurrentBid < 1);
	if (IsValid(DDZBid2Button)) DDZBid2Button->SetIsEnabled(bInBidding && bMyTurn && DDZ.CurrentBid < 2);
	if (IsValid(DDZBid3Button)) DDZBid3Button->SetIsEnabled(bInBidding && bMyTurn && DDZ.CurrentBid < 3);

	// 出牌/提示/不出按钮
	const bool bCanPassNow = bInPlaying && bMyTurn && DDZ.LastPlaySeat != INDEX_NONE && DDZ.LastPlaySeat != LocalSeat && DDZ.LastPlayCombo != EMGC_DDZCombo::None;
	if (IsValid(DDZHintButton)) DDZHintButton->SetIsEnabled(bInPlaying && bMyTurn);
	if (IsValid(DDZPlayButton)) DDZPlayButton->SetIsEnabled(bInPlaying && bMyTurn && !SelectedDDZCardIds.IsEmpty());
	if (IsValid(DDZPassButton)) DDZPassButton->SetIsEnabled(bCanPassNow);
	if (IsValid(DDZClearSelectionButton)) DDZClearSelectionButton->SetIsEnabled(bInPlaying && !SelectedDDZCardIds.IsEmpty());

	// 底部玩家状态标题
	if (IsValid(PlayerScoreText))
	{
		if (bInLobby)
		{
			PlayerScoreText->SetText(LOCTEXT("DDZPlayerLobbyTitle", "三人斗地主 · 选底分立即发牌（支持炸弹/王炸翻倍与春天）"));
		}
		else if (bInBidding)
		{
			PlayerScoreText->SetText(bMyTurn
				? LOCTEXT("DDZYourBidTurn", "轮到你叫地主！请选择 1/2/3 分或不叫")
				: LOCTEXT("DDZWaitOtherBid", "等待牌友叫分……"));
		}
		else if (bInPlaying)
		{
			const FString RoleStr = (LocalState && LocalState->bIsLandlord) ? TEXT("【地主】") : TEXT("【农民】");
			const int32 HandNum = LocalState ? LocalState->RemainingCards : 0;
			PlayerScoreText->SetText(FText::Format(
				bMyTurn ? LOCTEXT("DDZMyPlayTurn", "你的身份 {0} · 余 {1} 张 · 轮到你出牌（已选 {2} 张）")
				        : LOCTEXT("DDZWaitOtherPlay", "你的身份 {0} · 余 {1} 张 · 等待对手出牌…"),
				FText::FromString(RoleStr),
				FText::AsNumber(HandNum),
				FText::AsNumber(SelectedDDZCardIds.Num())));
		}
		else
		{
			PlayerScoreText->SetText(LOCTEXT("DDZRoundOverTitle", "本局斗地主已结算"));
		}
	}

	// 顶部悬浮状态/结算横幅
	FText BannerTitle;
	FText BannerSub;
	bool bShowBanner = false;
	if (!TransientNoticeText.IsEmpty())
	{
		bShowBanner = true;
		BannerTitle = TransientNoticeText;
		BannerSub = LOCTEXT("DDZTransientSub", "提示");
	}
	else if (bRoundOver && LocalState)
	{
		bShowBanner = true;
		const int32 Delta = LocalState->LastNetGoldDelta;
		if (Delta >= 0)
		{
			BannerTitle = FText::Format(LOCTEXT("DDZWinBanner", "{0}胜利！ +{1} 金币"),
				DDZ.bLandlordWon ? LOCTEXT("DDZLandlordLabel", "地主") : LOCTEXT("DDZFarmerLabel", "农民"),
				FText::AsNumber(Delta));
		}
		else
		{
			BannerTitle = FText::Format(LOCTEXT("DDZLoseBanner", "本局落败  {0} 金币"), FText::AsNumber(Delta));
		}
		BannerSub = FText::FromString(DDZ.LastActionSummary + (DDZ.bWasSpring ? TEXT("（春天 ×2！）") : TEXT("")));
	}
	else if (Table->IsMatchActive() && !DDZ.LastActionSummary.IsEmpty())
	{
		bShowBanner = true;
		BannerTitle = FText::FromString(DDZ.LastActionSummary);
		BannerSub = bMyTurn ? LOCTEXT("DDZNowYours", "轮到你行动") : LOCTEXT("DDZOtherActing", "对手行动中…");
	}

	if (IsValid(StatusBannerBorder)) StatusBannerBorder->SetVisibility(bShowBanner ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (IsValid(StatusBannerText)) StatusBannerText->SetText(BannerTitle);
	if (IsValid(StatusSubText)) StatusSubText->SetText(BannerSub);

	if (IsValid(ControlHintText))
	{
		ControlHintText->SetText(LOCTEXT("DDZControlsHint", "点击手牌选牌  ·  [H] 提示  ·  [空格] 出牌  ·  [P] 不出  ·  [C] 重选  ·  [Q/E/V] 环顾牌友  ·  [Esc] 起身"));
	}

	// 同步重建或刷新底部私密手牌条
	RebuildDDZHandCardButtons();
}

void UC_CardGameWidget::RebuildDDZHandCardButtons()
{
	if (!IsValid(DDZHandCardsBox)) return;

	const AC_CardGameTableActor* Table = BoundTable.Get();
	const UC_CardGameSessionComponent* Session = BoundSession.Get();
	const bool bShowHand = IsValid(Table) && IsValid(Session)
		&& Table->GetActiveGameType() == EC_CardGameType::DouDiZhu
		&& (Table->IsMatchActive() || Table->GetSessionPhase() == EC_CardTableSessionPhase::RoundOver);

	if (!bShowHand)
	{
		DDZHandCardsBox->SetVisibility(ESlateVisibility::Collapsed);
		if (!CachedRenderedDDZCardIds.IsEmpty())
		{
			DDZHandCardsBox->ClearChildren();
			SpawnedDDZCardButtons.Reset();
			CachedRenderedDDZCardIds.Reset();
			SelectedDDZCardIds.Reset();
		}
		return;
	}

	const FC_DDZPrivateHandSnapshot& PrivateHand = Session->GetLocalPrivateDDZHand();
	DDZHandCardsBox->SetVisibility(PrivateHand.CardIds.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);

	if (PrivateHand.CardIds == CachedRenderedDDZCardIds)
	{
		RefreshDDZHandCardSelectionVisuals();
		return;
	}

	CachedRenderedDDZCardIds = PrivateHand.CardIds;
	HintCycleIndex = 0;

	// 清除已不在手中的旧选中项
	TSet<int32> ValidSet(PrivateHand.CardIds);
	for (auto It = SelectedDDZCardIds.CreateIterator(); It; ++It)
	{
		if (!ValidSet.Contains(*It)) It.RemoveCurrent();
	}

	DDZHandCardsBox->ClearChildren();
	SpawnedDDZCardButtons.Reset();

	const int32 Count = PrivateHand.CardIds.Num();
	const float OverlapMargin = (Count > 14) ? -16.0f : ((Count > 9) ? -10.0f : -4.0f);

	for (int32 i = 0; i < Count && i < PrivateHand.Cards.Num(); ++i)
	{
		const int32 CardId = PrivateHand.CardIds[i];
		const FMGC_PlayingCard& Card = PrivateHand.Cards[i];

		UC_DDZHandCardButton* CardBtn = NewObject<UC_DDZHandCardButton>(this);
		if (!IsValid(CardBtn)) continue;
		CardBtn->InitCardId(CardId);
		CardBtn->OnCardClickedNative.BindUObject(this, &UC_CardGameWidget::HandleDDZHandCardToggled);

		FButtonStyle BtnStyle = CardBtn->GetStyle();
		FSlateBrush CardFrameBrush;
		CardFrameBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
		CardFrameBrush.TintColor = FSlateColor(FLinearColor(0.08f, 0.06f, 0.04f, 0.92f));
		CardFrameBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		CardFrameBrush.OutlineSettings.CornerRadii = FVector4(4.0f, 4.0f, 4.0f, 4.0f);
		CardFrameBrush.OutlineSettings.Width = 1.4f;
		CardFrameBrush.OutlineSettings.Color = FSlateColor(FLinearColor(0.76f, 0.59f, 0.25f, 0.9f));
		BtnStyle.SetNormal(CardFrameBrush);
		CardFrameBrush.OutlineSettings.Color = FSlateColor(FLinearColor(1.0f, 0.86f, 0.36f, 1.0f));
		CardFrameBrush.OutlineSettings.Width = 2.2f;
		BtnStyle.SetHovered(CardFrameBrush);
		BtnStyle.SetPressed(CardFrameBrush);
		BtnStyle.SetNormalPadding(FMargin(2.0f));
		BtnStyle.SetPressedPadding(FMargin(2.0f));
		CardBtn->SetStyle(BtnStyle);
		CardBtn->SetBackgroundColor(FLinearColor::White);

		USizeBox* CardSize = NewObject<USizeBox>(this);
		CardSize->SetWidthOverride(64.0f);
		CardSize->SetHeightOverride(92.0f);

		UImage* CardImg = NewObject<UImage>(this);
		if (UTexture2D* FaceTex = LoadObject<UTexture2D>(nullptr, *AC_CardGameTableActor::ResolveFabCardFaceTexturePath(Card)))
		{
			CardImg->SetBrushFromTexture(FaceTex, false);
		}
		CardSize->SetContent(CardImg);
		CardBtn->SetContent(CardSize);

		if (UHorizontalBoxSlot* HSlot = DDZHandCardsBox->AddChildToHorizontalBox(CardBtn))
		{
			HSlot->SetPadding(FMargin((i == 0) ? 0.0f : OverlapMargin, 18.0f, 0.0f, 2.0f));
			HSlot->SetVerticalAlignment(VAlign_Bottom);
		}
		SpawnedDDZCardButtons.Add(CardBtn);
	}

	RefreshDDZHandCardSelectionVisuals();
}

void UC_CardGameWidget::RefreshDDZHandCardSelectionVisuals()
{
	for (const TWeakObjectPtr<UC_DDZHandCardButton>& WeakBtn : SpawnedDDZCardButtons)
	{
		UC_DDZHandCardButton* Btn = WeakBtn.Get();
		if (!IsValid(Btn)) continue;
		const bool bSelected = SelectedDDZCardIds.Contains(Btn->GetCardId());
		Btn->SetRenderTranslation(bSelected ? FVector2D(0.0f, -18.0f) : FVector2D::ZeroVector);
		Btn->SetColorAndOpacity(bSelected ? FLinearColor(1.05f, 0.98f, 0.80f, 1.0f) : FLinearColor::White);
	}
}

void UC_CardGameWidget::HandleDDZHandCardToggled(int32 CardId)
{
	if (SelectedDDZCardIds.Contains(CardId)) SelectedDDZCardIds.Remove(CardId);
	else SelectedDDZCardIds.Add(CardId);
	RefreshFromTableState();
}

void UC_CardGameWidget::HandleTableStateUpdated(AC_CardGameTableActor* UpdatedTable)
{
	RefreshFromTableState();
}

void UC_CardGameWidget::HandlePrivateDDZHandUpdated(const FC_DDZPrivateHandSnapshot& Snapshot)
{
	RefreshFromTableState();
}

void UC_CardGameWidget::HandlePlayerMoneyChanged(int32 OldMoney, int32 NewMoney)
{
	RefreshFromTableState();
}

void UC_CardGameWidget::HandleSelectBlackjackModeClicked()
{
	if (UC_CardGameSessionComponent* Session = BoundSession.Get()) Session->RequestSelectGameType(EC_CardGameType::Blackjack);
}

void UC_CardGameWidget::HandleSelectDouDiZhuModeClicked()
{
	if (UC_CardGameSessionComponent* Session = BoundSession.Get()) Session->RequestSelectGameType(EC_CardGameType::DouDiZhu);
}

void UC_CardGameWidget::HandleSelectLeftOpponentClicked()
{
	if (UC_CardGameSessionComponent* Session = BoundSession.Get())
	{
		const int32 LeftSeat = AC_CardGameTableActor::GetLeftRelativeSeatIndex(GetLocalSeatIndex());
		Session->RequestSelectBlackjackOpponent(LeftSeat);
	}
}

void UC_CardGameWidget::HandleSelectRightOpponentClicked()
{
	if (UC_CardGameSessionComponent* Session = BoundSession.Get())
	{
		const int32 RightSeat = AC_CardGameTableActor::GetRightRelativeSeatIndex(GetLocalSeatIndex());
		Session->RequestSelectBlackjackOpponent(RightSeat);
	}
}

void UC_CardGameWidget::HandleBetTier1Clicked() { if (UC_CardGameSessionComponent* S = BoundSession.Get()) S->RequestPlaceBet(ResolveBetTierAmount(0)); }
void UC_CardGameWidget::HandleBetTier2Clicked() { if (UC_CardGameSessionComponent* S = BoundSession.Get()) S->RequestPlaceBet(ResolveBetTierAmount(1)); }
void UC_CardGameWidget::HandleBetTier3Clicked() { if (UC_CardGameSessionComponent* S = BoundSession.Get()) S->RequestPlaceBet(ResolveBetTierAmount(2)); }
void UC_CardGameWidget::HandleHitClicked() { if (UC_CardGameSessionComponent* S = BoundSession.Get()) S->RequestHit(); }
void UC_CardGameWidget::HandleStandClicked() { if (UC_CardGameSessionComponent* S = BoundSession.Get()) S->RequestStand(); }
void UC_CardGameWidget::HandleDoubleDownClicked() { if (UC_CardGameSessionComponent* S = BoundSession.Get()) S->RequestDoubleDown(); }
void UC_CardGameWidget::HandlePlayAgainClicked() { if (UC_CardGameSessionComponent* S = BoundSession.Get()) S->RequestPrepareNextRound(); }

void UC_CardGameWidget::HandleDDZStake1Clicked() { if (UC_CardGameSessionComponent* S = BoundSession.Get()) S->RequestStartDDZMatch(ResolveDDZStakeAmount(0)); }
void UC_CardGameWidget::HandleDDZStake2Clicked() { if (UC_CardGameSessionComponent* S = BoundSession.Get()) S->RequestStartDDZMatch(ResolveDDZStakeAmount(1)); }
void UC_CardGameWidget::HandleDDZStake3Clicked() { if (UC_CardGameSessionComponent* S = BoundSession.Get()) S->RequestStartDDZMatch(ResolveDDZStakeAmount(2)); }
void UC_CardGameWidget::HandleDDZBidPassClicked() { if (UC_CardGameSessionComponent* S = BoundSession.Get()) S->RequestDDZBid(0); }
void UC_CardGameWidget::HandleDDZBid1Clicked() { if (UC_CardGameSessionComponent* S = BoundSession.Get()) S->RequestDDZBid(1); }
void UC_CardGameWidget::HandleDDZBid2Clicked() { if (UC_CardGameSessionComponent* S = BoundSession.Get()) S->RequestDDZBid(2); }
void UC_CardGameWidget::HandleDDZBid3Clicked() { if (UC_CardGameSessionComponent* S = BoundSession.Get()) S->RequestDDZBid(3); }

void UC_CardGameWidget::HandleDDZHintClicked()
{
	AC_CardGameTableActor* Table = BoundTable.Get();
	UC_CardGameSessionComponent* Session = BoundSession.Get();
	if (!IsValid(Table) || !IsValid(Session)) return;

	TArray<TArray<int32>> Candidates;
	if (!Table->ComputeDDZHintCandidatesForLocalHand(GetLocalSeatIndex(), Session->GetLocalPrivateDDZHand(), Candidates) || Candidates.IsEmpty())
	{
		ShowTransientNotice(LOCTEXT("DDZNoLegalBeat", "当前手牌无更大的合法压牌，可按 [P] 选择不出。"));
		return;
	}

	const TArray<int32>& Chosen = Candidates[HintCycleIndex % Candidates.Num()];
	++HintCycleIndex;

	SelectedDDZCardIds.Reset();
	for (int32 Id : Chosen) SelectedDDZCardIds.Add(Id);
	RefreshFromTableState();
}

void UC_CardGameWidget::HandleDDZPlayClicked()
{
	UC_CardGameSessionComponent* Session = BoundSession.Get();
	if (!IsValid(Session)) return;
	if (SelectedDDZCardIds.IsEmpty())
	{
		ShowTransientNotice(LOCTEXT("DDZSelectFirst", "请先点击选中手牌，或按 [H] 自动提示！"));
		return;
	}
	TArray<int32> PlayIds = SelectedDDZCardIds.Array();
	SelectedDDZCardIds.Reset();
	Session->RequestDDZPlayCards(PlayIds);
}

void UC_CardGameWidget::HandleDDZPassClicked()
{
	SelectedDDZCardIds.Reset();
	if (UC_CardGameSessionComponent* Session = BoundSession.Get()) Session->RequestDDZPass();
}

void UC_CardGameWidget::HandleDDZClearSelectionClicked()
{
	SelectedDDZCardIds.Reset();
	RefreshFromTableState();
}

void UC_CardGameWidget::HandleCameraToggleClicked()
{
	if (UC_CardGameSessionComponent* Session = BoundSession.Get())
	{
		Session->CycleTableCameraFocus();
		RefreshCameraToggleLabel();
	}
}

void UC_CardGameWidget::HandleLeaveTableClicked()
{
	if (UC_CardGameSessionComponent* Session = BoundSession.Get()) Session->RequestLeaveCurrentTable();
}

#undef LOCTEXT_NAMESPACE
