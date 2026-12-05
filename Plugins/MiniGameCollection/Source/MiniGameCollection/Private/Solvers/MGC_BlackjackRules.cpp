// Copyright @Cooker Dev

#include "Solvers/MGC_BlackjackRules.h"

#include "Settings/MGC_DeveloperSettings.h"
#include "Types/MGC_Types.h"

void FMGC_BlackjackState::StartRound(int32 InNumPlayers, int32 InExpectedBettors, int32 Seed)
{
	MGC_MakeStandard52Deck(Deck);
	ShuffledIds.SetNum(Deck.Num());
	for (int32 i = 0; i < ShuffledIds.Num(); ++i)
	{
		ShuffledIds[i] = i;
	}
	FRandomStream Random(Seed);
	MGC_ShuffleArray(ShuffledIds, Random);
	NextCard = 0;

	NumPlayers = InNumPlayers;
	Players.Init(FMGC_BJPlayerView(), NumPlayers);
	DealerIds.Reset();
	bDealerRevealed = false;
	Phase = EMGC_BJPhase::Betting;
	ActivePlayer = INDEX_NONE;
	ExpectedBettors = InExpectedBettors;
	PlacedBettors = 0;
}

bool FMGC_BlackjackState::PlaceBet(int32 Player, int32 Amount)
{
	if (Phase != EMGC_BJPhase::Betting || !Players.IsValidIndex(Player)) return false;
	FMGC_BJPlayerView& PlayerView = Players[Player];
	const int32 EffectiveMinBet = FMath::Max(1, FMath::RoundToInt32(static_cast<float>(MinBet) * FMath::Max(0.1f, UMGC_DeveloperSettings::GetActiveConfig().BlackjackMinBetScale)));
	if (PlayerView.Bet > 0 || Amount < EffectiveMinBet) return false;

	PlayerView.Bet = Amount;
	++PlacedBettors;
	if (PlacedBettors >= ExpectedBettors)
	{
		DealInitial();
	}
	return true;
}

bool FMGC_BlackjackState::SkipBettor(int32 Player)
{
	if (Phase != EMGC_BJPhase::Betting || !Players.IsValidIndex(Player)) return false;
	FMGC_BJPlayerView& PlayerView = Players[Player];
	if (PlayerView.Bet > 0) return false; // 已下注者不阻塞发牌，跳过反而会重复计数

	// 视作"已决定不下注"：Bet 保持 0、bDone=true，计入已定人数（断线兜底，BUG-1）
	PlayerView.bDone = true;
	++PlacedBettors;
	if (PlacedBettors >= ExpectedBettors)
	{
		DealInitial();
	}
	return true;
}

bool FMGC_BlackjackState::ForceStand(int32 Player)
{
	if (Phase != EMGC_BJPhase::PlayerTurns || !Players.IsValidIndex(Player)) return false;
	FMGC_BJPlayerView& PlayerView = Players[Player];
	if (PlayerView.bDone) return false; // 已行动完毕（含 BJ/爆牌自动停）

	PlayerView.bDone = true;
	if (ActivePlayer == Player)
	{
		// 恰为其回合：推进（可能轮到下家，也可能直达庄家/结算，BUG-1）
		AdvanceTurn();
	}
	return true;
}

int32 FMGC_BlackjackState::DrawCard()
{
	if (ShuffledIds.Num() > 0)
	{
		return ShuffledIds.IsValidIndex(NextCard) ? ShuffledIds[NextCard++] : INDEX_NONE;
	}
	return Deck.IsValidIndex(NextCard) ? NextCard++ : INDEX_NONE;
}

void FMGC_BlackjackState::DealInitial()
{
	// 仅给已下注玩家轮发两张，庄家一明一暗
	for (int32 Round = 0; Round < 2; ++Round)
	{
		for (int32 Player = 0; Player < NumPlayers; ++Player)
		{
			if (Players[Player].Bet > 0)
			{
				const int32 CardId = DrawCard();
				if (CardId == INDEX_NONE)
				{
					// 牌堆耗尽守护（BUG-6）：正常开局最多 2×5+2=12 张绝不触达；防御 INDEX_NONE 进数组后被 Deck[-1] 越界读。
					// 终结本局走结算而非停在半发牌状态，避免房间卡死
					UE_LOG(LogTemp, Error, TEXT("[MGC][BJ] DealInitial 牌堆耗尽（Round %d Player %d），按现状强制结算"), Round, Player);
					Phase = EMGC_BJPhase::Over;
					Settle();
					return;
				}
				Players[Player].CardIds.Add(CardId);
			}
		}
		const int32 DealerCardId = DrawCard();
		if (DealerCardId == INDEX_NONE)
		{
			UE_LOG(LogTemp, Error, TEXT("[MGC][BJ] DealInitial 牌堆耗尽（庄家，Round %d），按现状强制结算"), Round);
			Phase = EMGC_BJPhase::Over;
			Settle();
			return;
		}
		DealerIds.Add(DealerCardId);
	}

	// 庄家 BLACKJACK 检查
	TArray<FMGC_PlayingCard> DealerCards;
	for (int32 Id : DealerIds)
	{
		DealerCards.Add(Deck[Id]);
	}
	if (IsBlackjack(DealerCards))
	{
		bDealerRevealed = true;
		Phase = EMGC_BJPhase::Over;
		Settle();
		return;
	}

	// 玩家 BLACKJACK 标记并跳过行动
	for (int32 Player = 0; Player < NumPlayers; ++Player)
	{
		if (Players[Player].Bet <= 0) continue;
		TArray<FMGC_PlayingCard> Cards;
		for (int32 Id : Players[Player].CardIds)
		{
			Cards.Add(Deck[Id]);
		}
		Players[Player].bBlackjack = IsBlackjack(Cards);
	}

	Phase = EMGC_BJPhase::PlayerTurns;
	ActivePlayer = INDEX_NONE;
	AdvanceTurn();
}

void FMGC_BlackjackState::AdvanceTurn()
{
	for (int32 Offset = 1; Offset <= NumPlayers; ++Offset)
	{
		const int32 Candidate = (ActivePlayer == INDEX_NONE ? 0 : ActivePlayer + Offset) % NumPlayers;
		// 兼容 ActivePlayer=INDEX_NONE 的首轮：从 0 开始
		const int32 Index = ActivePlayer == INDEX_NONE ? Offset - 1 : Candidate;
		if (!Players.IsValidIndex(Index)) break;
		const FMGC_BJPlayerView& PlayerView = Players[Index];
		if (PlayerView.Bet > 0 && !PlayerView.bDone && !PlayerView.bBlackjack)
		{
			ActivePlayer = Index;
			return;
		}
	}

	// 全员行动完毕
	ActivePlayer = INDEX_NONE;
	Phase = EMGC_BJPhase::Dealer;
	PlayDealer();
}

int32 FMGC_BlackjackState::HandValue(const TArray<FMGC_PlayingCard>& Cards, bool& bOutSoft)
{
	int32 Total = 0;
	int32 Aces = 0;
	for (const FMGC_PlayingCard& Card : Cards)
	{
		Total += Card.GetBlackjackValue();
		Aces += Card.Rank == EMGC_CardRank::Ace ? 1 : 0;
	}
	// A 尽量按 11 计；超 21 则逐个降为 1
	while (Total > 21 && Aces > 0)
	{
		Total -= 10;
		--Aces;
	}
	bOutSoft = Aces > 0;
	return Total;
}

bool FMGC_BlackjackState::IsBlackjack(const TArray<FMGC_PlayingCard>& Cards)
{
	if (Cards.Num() != 2) return false;
	bool bSoft = false;
	return HandValue(Cards, bSoft) == 21;
}

bool FMGC_BlackjackState::Hit(int32 Player)
{
	if (!IsPlayersTurn(Player)) return false;

	FMGC_BJPlayerView& PlayerView = Players[Player];
	const int32 CardId = DrawCard();
	if (CardId == INDEX_NONE) return false;
	PlayerView.CardIds.Add(CardId);

	TArray<FMGC_PlayingCard> Cards;
	for (int32 Id : PlayerView.CardIds)
	{
		Cards.Add(Deck[Id]);
	}
	bool bSoft = false;
	const int32 Val = HandValue(Cards, bSoft);
	if (Val >= 21)
	{
		PlayerView.bBust = (Val > 21);
		PlayerView.bDone = true;
		AdvanceTurn();
	}
	return true;
}

bool FMGC_BlackjackState::Stand(int32 Player)
{
	if (!IsPlayersTurn(Player)) return false;

	Players[Player].bDone = true;
	AdvanceTurn();
	return true;
}

bool FMGC_BlackjackState::DoubleDown(int32 Player)
{
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnableBlackjackDoubleDown) return false;
	if (!IsPlayersTurn(Player)) return false;

	FMGC_BJPlayerView& PlayerView = Players[Player];
	if (PlayerView.CardIds.Num() != 2 || PlayerView.bDoubled) return false;

	PlayerView.bDoubled = true;
	PlayerView.Bet *= 2;
	const int32 CardId = DrawCard();
	if (CardId != INDEX_NONE)
	{
		PlayerView.CardIds.Add(CardId);
	}
	else
	{
		// 摸空回滚（BUG-6）：加注必须伴随摸到第三张，否则回滚注额与双倍标志，按 2 张原注结算
		PlayerView.Bet /= 2;
		PlayerView.bDoubled = false;
	}
	PlayerView.bDone = true;

	TArray<FMGC_PlayingCard> Cards;
	for (int32 Id : PlayerView.CardIds)
	{
		Cards.Add(Deck[Id]);
	}
	bool bSoft = false;
	PlayerView.bBust = HandValue(Cards, bSoft) > 21;

	AdvanceTurn();
	return true;
}

void FMGC_BlackjackState::PlayDealer()
{
	if (Phase != EMGC_BJPhase::Dealer) return;

	bDealerRevealed = true;

	TArray<FMGC_PlayingCard> DealerCards;
	auto RefreshDealerCards = [&]()
	{
		DealerCards.Reset();
		for (int32 Id : DealerIds)
		{
			DealerCards.Add(Deck[Id]);
		}
	};
	RefreshDealerCards();

	// 有玩家未爆且非自然 Blackjack 才需要补牌
	bool bAnyLive = false;
	for (const FMGC_BJPlayerView& PlayerView : Players)
	{
		bAnyLive |= PlayerView.Bet > 0 && !PlayerView.bBust && !PlayerView.bBlackjack;
	}
	if (bAnyLive)
	{
		bool bSoft = false;
		while (HandValue(DealerCards, bSoft) < 17) // S17：软 17 停
		{
			const int32 CardId = DrawCard();
			if (CardId == INDEX_NONE) break;
			DealerIds.Add(CardId);
			RefreshDealerCards();
		}
	}

	Settle();
}

void FMGC_BlackjackState::Settle()
{
	Phase = EMGC_BJPhase::Over;

	TArray<FMGC_PlayingCard> DealerCards;
	for (int32 Id : DealerIds)
	{
		DealerCards.Add(Deck[Id]);
	}
	bool bSoft = false;
	const int32 DealerValue = HandValue(DealerCards, bSoft);
	const bool bDealerBust = DealerValue > 21;
	const bool bDealerBlackjack = DealerCards.Num() == 2 && DealerValue == 21;

	for (FMGC_BJPlayerView& PlayerView : Players)
	{
		if (PlayerView.Bet <= 0)
		{
			PlayerView.Net = 0;
			continue;
		}

		TArray<FMGC_PlayingCard> Cards;
		for (int32 Id : PlayerView.CardIds)
		{
			Cards.Add(Deck[Id]);
		}
		const int32 Value = HandValue(Cards, bSoft);

		if (PlayerView.bBust)
		{
			PlayerView.Net = -PlayerView.Bet;
		}
		else if (bDealerBlackjack)
		{
			// 庄家 BLACKJACK：玩家 BLACKJACK 平局，其余全负
			PlayerView.Net = PlayerView.bBlackjack ? 0 : -PlayerView.Bet;
		}
		else if (PlayerView.bBlackjack)
		{
			PlayerView.Net = (PlayerView.Bet * 3 + 1) / 2; // 3:2，奇数注向玩家取整（BUG-7：旧写法整数截断偏向庄家）
		}
		else if (bDealerBust || Value > DealerValue)
		{
			PlayerView.Net = PlayerView.Bet;
		}
		else if (Value == DealerValue)
		{
			PlayerView.Net = 0;
		}
		else
		{
			PlayerView.Net = -PlayerView.Bet;
		}
	}
}
