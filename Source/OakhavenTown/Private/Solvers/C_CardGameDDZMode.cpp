// Copyright @Cooker Dev

#include "Solvers/C_CardGameDDZMode.h"

#include "Solvers/C_CardGameDDZBotSolver.h"

void FC_CardGameDDZMode::Reset()
{
	Rules = FMGC_DDZState();
	bActive = false;
	LastActionSummary.Reset();
	InstanceKeyMap.Reset();
	for (int32 i = 0; i < 3; ++i)
	{
		LastPlayedCardIdsBySeat[i].Reset();
		bPassedThisTrickBySeat[i] = false;
	}
}

void FC_CardGameDDZMode::StartRound(int32 InBaseStake, int32 Seed)
{
	BaseStake = FMath::Max(1, InBaseStake);
	bActive = true;
	InstanceKeyMap.Reset();
	for (int32 i = 0; i < 3; ++i)
	{
		LastPlayedCardIdsBySeat[i].Reset();
		bPassedThisTrickBySeat[i] = false;
	}

	Rules.Deal(Seed);
	LastActionSummary = TEXT("发牌完毕，开始叫地主！");
}

bool FC_CardGameDDZMode::HandleBid(int32 SeatIndex, int32 BidScore, int32 RedealSeed, const FString& SeatName, bool& bOutRedealt)
{
	bOutRedealt = false;
	if (!bActive || Rules.Phase != EMGC_DDZPhase::Bidding || Rules.CurrentPlayer != SeatIndex) return false;

	const bool bAccepted = Rules.Bid(SeatIndex, BidScore);
	if (!bAccepted && !Rules.NeedsRedeal()) return false;

	if (Rules.NeedsRedeal())
	{
		Rules.Redeal(RedealSeed);
		InstanceKeyMap.Reset();
		for (int32 i = 0; i < 3; ++i)
		{
			LastPlayedCardIdsBySeat[i].Reset();
			bPassedThisTrickBySeat[i] = false;
		}
		bOutRedealt = true;
		LastActionSummary = TEXT("三家皆不叫，已重新洗牌发牌！");
		return true;
	}

	if (Rules.Phase == EMGC_DDZPhase::Playing)
	{
		LastActionSummary = FString::Printf(TEXT("%s 叫 %d 分成为地主，三张底牌已翻开！"),
			*SeatName, FMath::Max(1, Rules.CurrentBid));
	}
	else if (BidScore <= 0)
	{
		LastActionSummary = FString::Printf(TEXT("%s 选择不叫"), *SeatName);
	}
	else
	{
		LastActionSummary = FString::Printf(TEXT("%s 叫地主 %d 分"), *SeatName, BidScore);
	}
	return true;
}

bool FC_CardGameDDZMode::HandlePlay(int32 SeatIndex, const TArray<int32>& CardIds, const FString& SeatName, FMGC_DDZPlay& OutParsedPlay)
{
	OutParsedPlay = FMGC_DDZPlay();
	if (!bActive || !Rules.IsPlayersTurn(SeatIndex)) return false;

	// 若本席位开启新一轮自由领出，先清空桌面三家上轮残牌，让新牌型清晰展现
	const bool bNewTrickLead = (!Rules.LastPlay.IsValid() || Rules.LastPlayer == SeatIndex || Rules.LastPlayer == INDEX_NONE);

	if (!Rules.Play(SeatIndex, CardIds, &OutParsedPlay)) return false;

	if (bNewTrickLead)
	{
		for (int32 i = 0; i < 3; ++i)
		{
			LastPlayedCardIdsBySeat[i].Reset();
			bPassedThisTrickBySeat[i] = false;
		}
	}

	TArray<int32> SortedPlayed = CardIds;
	FC_CardGameDDZBotSolver::SortHandIdsDescending(Rules.Deck, SortedPlayed);
	LastPlayedCardIdsBySeat[SeatIndex] = MoveTemp(SortedPlayed);
	bPassedThisTrickBySeat[SeatIndex] = false;

	const FString ComboStr = FC_CardGameDDZBotSolver::GetComboDisplayText(OutParsedPlay.Type).ToString();
	if (Rules.bOver)
	{
		bActive = false;
		const bool bLandlordWon = (Rules.WinnerPlayer == Rules.Landlord);
		LastActionSummary = FString::Printf(TEXT("%s 打出【%s】清空手牌，%s获胜！"),
			*SeatName,
			*ComboStr,
			bLandlordWon ? TEXT("地主") : TEXT("农民"));
	}
	else
	{
		LastActionSummary = FString::Printf(TEXT("%s 出牌：%s"), *SeatName, *ComboStr);
	}
	return true;
}

bool FC_CardGameDDZMode::HandlePass(int32 SeatIndex, const FString& SeatName)
{
	if (!bActive || !Rules.IsPlayersTurn(SeatIndex)) return false;
	if (!Rules.Pass(SeatIndex)) return false;

	LastPlayedCardIdsBySeat[SeatIndex].Reset();
	bPassedThisTrickBySeat[SeatIndex] = true;
	LastActionSummary = FString::Printf(TEXT("%s 选择不出"), *SeatName);
	return true;
}

bool FC_CardGameDDZMode::IsSpringRound() const
{
	if (!Rules.bOver || Rules.Landlord < 0 || Rules.Landlord >= 3 || Rules.PlayCounts.Num() < 3) return false;
	const bool bLandlordWon = (Rules.WinnerPlayer == Rules.Landlord);
	if (bLandlordWon)
	{
		for (int32 i = 0; i < 3; ++i)
		{
			if (i != Rules.Landlord && Rules.PlayCounts[i] > 0) return false;
		}
		return true;
	}
	return Rules.PlayCounts[Rules.Landlord] <= 1;
}

void FC_CardGameDDZMode::BuildPublicSnapshot(FC_DDZPublicSnapshot& OutPublic, TArray<FC_CardTableSeatState>& InOutSeats) const
{
	OutPublic = FC_DDZPublicSnapshot();
	OutPublic.Phase = Rules.Phase;
	OutPublic.CurrentTurnSeat = Rules.bOver ? INDEX_NONE : Rules.CurrentPlayer;
	OutPublic.LandlordSeat = Rules.Landlord;
	OutPublic.CurrentBid = Rules.CurrentBid;
	OutPublic.BaseStake = BaseStake;
	OutPublic.Multiplier = FMath::Max(1, Rules.Multiplier);
	OutPublic.LastPlaySeat = Rules.LastPlayer;
	OutPublic.LastPlayCombo = Rules.LastPlay.Type;
	OutPublic.WinnerSeat = Rules.WinnerPlayer;
	OutPublic.bLandlordWon = Rules.bOver && (Rules.WinnerPlayer == Rules.Landlord);
	OutPublic.bWasSpring = IsSpringRound();
	OutPublic.LastActionSummary = LastActionSummary;

	// 叫分阶段严格隐藏底牌，定地主后（Playing/Over）公开三张底牌
	if (Rules.Phase != EMGC_DDZPhase::Bidding)
	{
		for (int32 BottomId : Rules.BottomIds)
		{
			if (Rules.Deck.IsValidIndex(BottomId)) OutPublic.RevealedBottomCards.Add(Rules.Deck[BottomId]);
		}
	}

	for (int32 i = 0; i < 3 && i < InOutSeats.Num(); ++i)
	{
		InOutSeats[i].RemainingCards = Rules.Hands.IsValidIndex(i) ? Rules.Hands[i].Num() : 0;
		InOutSeats[i].LastBidScore = Rules.Bids.IsValidIndex(i) ? Rules.Bids[i] : -1;
		InOutSeats[i].bPassedLastTurn = bPassedThisTrickBySeat[i];
		InOutSeats[i].bIsLandlord = (Rules.Landlord == i);
	}
}

void FC_CardGameDDZMode::BuildPrivateHandForSeat(int32 SeatIndex, int32 RoundCounter, FC_DDZPrivateHandSnapshot& OutPrivate) const
{
	OutPrivate = FC_DDZPrivateHandSnapshot();
	OutPrivate.RoundCounter = RoundCounter;
	OutPrivate.LocalSeatIndex = SeatIndex;

	if (!Rules.Hands.IsValidIndex(SeatIndex)) return;

	TArray<int32> SortedIds = Rules.Hands[SeatIndex];
	FC_CardGameDDZBotSolver::SortHandIdsDescending(Rules.Deck, SortedIds);

	OutPrivate.CardIds.Reserve(SortedIds.Num());
	OutPrivate.Cards.Reserve(SortedIds.Num());
	for (int32 Id : SortedIds)
	{
		if (!Rules.Deck.IsValidIndex(Id)) continue;
		OutPrivate.CardIds.Add(Id);
		OutPrivate.Cards.Add(Rules.Deck[Id]);
	}
}

int32 FC_CardGameDDZMode::ResolveCardInstanceId(int32 Key)
{
	if (int32* Existing = InstanceKeyMap.Find(Key)) return *Existing;
	const int32 NewId = NextCardSerial++;
	InstanceKeyMap.Add(Key, NewId);
	return NewId;
}

void FC_CardGameDDZMode::BuildTabletopCardSlots(TArray<FC_TabletopCardSlotState>& OutSlots)
{
	OutSlots.Reset();

	// 1. Zone 3: 三张地主底牌（叫分期间背面朝上，定地主后平滑翻转翻明）
	const bool bBottomFaceUp = (Rules.Phase != EMGC_DDZPhase::Bidding);
	for (int32 i = 0; i < Rules.BottomIds.Num(); ++i)
	{
		const int32 CardId = Rules.BottomIds[i];
		if (!Rules.Deck.IsValidIndex(CardId)) continue;

		FC_TabletopCardSlotState Slot;
		Slot.CardInstanceId = ResolveCardInstanceId(1000 + i);
		Slot.Card = bBottomFaceUp ? Rules.Deck[CardId] : FMGC_PlayingCard();
		Slot.bFaceUp = bBottomFaceUp;
		Slot.ZoneIndex = 3;
		Slot.OrderIndex = static_cast<uint8>(i);
		OutSlots.Add(Slot);
	}

	// 2. Zone 4 / 5 / 6: 三个席位最近一次打出的公开牌型（按降序整齐扇排在牌桌中央对应方位）
	for (int32 Seat = 0; Seat < 3; ++Seat)
	{
		const TArray<int32>& Played = LastPlayedCardIdsBySeat[Seat];
		for (int32 i = 0; i < Played.Num(); ++i)
		{
			const int32 CardId = Played[i];
			if (!Rules.Deck.IsValidIndex(CardId)) continue;

			FC_TabletopCardSlotState Slot;
			Slot.CardInstanceId = ResolveCardInstanceId(2000 + Seat * 100 + CardId);
			Slot.Card = Rules.Deck[CardId];
			Slot.bFaceUp = true;
			Slot.ZoneIndex = static_cast<uint8>(4 + Seat);
			Slot.OrderIndex = static_cast<uint8>(i);
			OutSlots.Add(Slot);
		}
	}
}

void FC_CardGameDDZMode::ComputeGoldDeltas(TArray<int32>& OutGoldDeltas) const
{
	OutGoldDeltas.Init(0, 3);
	if (!Rules.bOver || Rules.Scores.Num() < 3) return;
	for (int32 i = 0; i < 3; ++i)
	{
		OutGoldDeltas[i] = Rules.Scores[i] * BaseStake;
	}
}
