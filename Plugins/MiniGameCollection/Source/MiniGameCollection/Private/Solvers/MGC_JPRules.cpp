// Copyright @Cooker Dev

#include "Solvers/MGC_JPRules.h"

#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Types/MGC_Types.h"

namespace
{
	/** 牌面扑克值：A=14、K..2 = 13..2（区别于斗地主权重，专供顺子判定；王/无效为 0） */
	int32 JP_GetPokerValue(const FMGC_PlayingCard& Card)
	{
		if (Card.Rank == EMGC_CardRank::Ace) return 14;
		const int32 Value = static_cast<int32>(Card.Rank);
		const bool bValid = Value >= static_cast<int32>(EMGC_CardRank::Two) && Value <= static_cast<int32>(EMGC_CardRank::King);
		return bValid ? Value : 0;
	}

	/** 人头牌：J/Q/K */
	bool JP_IsFaceCard(const FMGC_PlayingCard& Card)
	{
		return Card.Rank == EMGC_CardRank::Jack || Card.Rank == EMGC_CardRank::Queen || Card.Rank == EMGC_CardRank::King;
	}

	/** 牌的颜色：0=黑（黑桃/梅花） 1=红（红桃/方块），None 返回 -1（不同色） */
	int32 JP_GetCardColor(const FMGC_PlayingCard& Card)
	{
		switch (Card.Suit)
		{
		case EMGC_CardSuit::Spades:
		case EMGC_CardSuit::Clubs: return 0;
		case EMGC_CardSuit::Hearts:
		case EMGC_CardSuit::Diamonds: return 1;
		default: return -1;
		}
	}

	/** 牌型包含判定原子位（HandTypeContains 用）：对子 / 三条 / 顺子 / 同花 */
	constexpr int32 JP_HandAtomPair = 1 << 0;
	constexpr int32 JP_HandAtomTrips = 1 << 1;
	constexpr int32 JP_HandAtomStraight = 1 << 2;
	constexpr int32 JP_HandAtomFlush = 1 << 3;
	constexpr int32 JP_HandUniqueShift = 4; // 无原子语义的牌型各占独立位（只与同型匹配）

	/**
	 * 实际牌型 → 构成原子位集（Actual 视角）：
	 * 葫芦/四条由「三条+对子」构成，两对由「对子」构成，同花顺由「顺子+同花」构成；
	 * 无原子语义的牌型（HighCard 等）占独立位，只与自身匹配。
	 */
	int32 JP_GetActualHandMask(EMGC_PokerHandType Type)
	{
		switch (Type)
		{
		case EMGC_PokerHandType::HighCard:      return 1 << (JP_HandUniqueShift + 0);
		case EMGC_PokerHandType::Pair:          return JP_HandAtomPair;
		case EMGC_PokerHandType::TwoPair:       return JP_HandAtomPair | (1 << (JP_HandUniqueShift + 1));
		case EMGC_PokerHandType::ThreeOfAKind:  return JP_HandAtomPair | JP_HandAtomTrips;
		case EMGC_PokerHandType::Straight:      return JP_HandAtomStraight;
		case EMGC_PokerHandType::Flush:         return JP_HandAtomFlush;
		case EMGC_PokerHandType::FullHouse:     return JP_HandAtomPair | JP_HandAtomTrips | (1 << (JP_HandUniqueShift + 2));
		case EMGC_PokerHandType::FourOfAKind:   return JP_HandAtomPair | JP_HandAtomTrips | (1 << (JP_HandUniqueShift + 3));
		case EMGC_PokerHandType::StraightFlush: return JP_HandAtomStraight | JP_HandAtomFlush | (1 << (JP_HandUniqueShift + 4));
		default: return 0;
		}
	}

	/** 条件要求牌型 → 可命中位集（Required 视角）：要求三条/对子/顺/花时按其原子判定，其余只接受同型 */
	int32 JP_GetRequiredHandMask(EMGC_PokerHandType Type)
	{
		switch (Type)
		{
		case EMGC_PokerHandType::Pair:         return JP_HandAtomPair;
		case EMGC_PokerHandType::ThreeOfAKind: return JP_HandAtomTrips;
		case EMGC_PokerHandType::Straight:     return JP_HandAtomStraight;
		case EMGC_PokerHandType::Flush:        return JP_HandAtomFlush;
		case EMGC_PokerHandType::HighCard:     return 1 << (JP_HandUniqueShift + 0);
		case EMGC_PokerHandType::TwoPair:      return 1 << (JP_HandUniqueShift + 1);
		case EMGC_PokerHandType::FullHouse:    return 1 << (JP_HandUniqueShift + 2);
		case EMGC_PokerHandType::FourOfAKind:  return 1 << (JP_HandUniqueShift + 3);
		case EMGC_PokerHandType::StraightFlush: return 1 << (JP_HandUniqueShift + 4);
		default: return 0;
		}
	}
}

// ---------------- 生命周期 ----------------

void FMGC_JPRules::InitMatch(const FMGC_JPConfig& InConfig, const TArray<int32>& SeatedPlayers, int32 Seed)
{
	// Blinds 为空视为未配置 → 用默认配置整体补全
	Config = (InConfig.Blinds.Num() > 0) ? InConfig : FMGC_JPConfig::MakeDefaultConfig();

	// 关键数值归一（防编辑器 Clamp 之外直接 C++ 构造出 0/负值：除零 UB、商店瞬跳、小丑永远买不了）
	Config.HandSize = FMath::Max(1, Config.HandSize);
	Config.HandsPerBlind = FMath::Max(1, Config.HandsPerBlind);
	Config.DiscardsPerBlind = FMath::Max(1, Config.DiscardsPerBlind);
	Config.MaxJokerSlots = FMath::Max(1, Config.MaxJokerSlots);
	Config.ShopSeconds = FMath::Max(0.5f, Config.ShopSeconds);
	Config.ShopOfferCount = FMath::Max(1, Config.ShopOfferCount);
	Config.InterestDivisor = FMath::Max(1, Config.InterestDivisor);

	const float BlindScale = FMath::Max(UMGC_DeveloperSettings::GetActiveConfig().JokerPokerBlindTargetScale, 0.1f);
	if (!FMath::IsNearlyEqual(BlindScale, 1.0f))
	{
		for (FMGC_JPBlindDef& Blind : Config.Blinds)
		{
			Blind.TargetScore = FMath::Max<int64>(1, FMath::RoundToInt64(static_cast<double>(Blind.TargetScore) * BlindScale));
		}
	}

	Deck.Reset();
	MGC_MakeStandard52Deck(Deck);

	Runs.Reset();
	SeatRngs.Reset();
	for (const int32 Seat : SeatedPlayers)
	{
		FMGC_JPPlayerRun& Run = Runs.AddDefaulted_GetRef();
		Run.SeatIndex = Seat;
		Run.HandsLeft = Config.HandsPerBlind;
		Run.DiscardsLeft = Config.DiscardsPerBlind;
		Run.PlanetLevels.Init(0, 9);

		FRandomStream& SeatRng = SeatRngs.AddDefaulted_GetRef();
		SeatRng.Initialize(Seed + Seat * 7919);
		ShuffleAndDeal(Run, SeatRng);
	}

	BlindIndex = 0;
	Phase = EMGC_JPPhase::PlayingBlind;
	PhaseTimeRemaining = 0.f;
	bMatchOver = false;
	LastBreakdown = FMGC_JPScoreBreakdown();
}

void FMGC_JPRules::Tick(float DeltaTime)
{
	if (bMatchOver || Phase == EMGC_JPPhase::MatchEnd) return;

	if (Phase == EMGC_JPPhase::Shop)
	{
		PhaseTimeRemaining = FMath::Max(0.f, PhaseTimeRemaining - DeltaTime);
		if (PhaseTimeRemaining <= 0.f || AllAliveFinished())
		{
			StartNextBlind();
		}
		return;
	}

	// PlayingBlind：所有未淘汰玩家收手 → 结算本轮
	if (AllAliveFinished())
	{
		SettleBlind();
	}
}

// ---------------- 玩家操作 ----------------

bool FMGC_JPRules::PlayHand(int32 Seat, const TArray<int32>& CardIds)
{
	const int32 RunIndex = IndexOfRun(Seat);
	if (!Runs.IsValidIndex(RunIndex)) return false;
	FMGC_JPPlayerRun& Run = Runs[RunIndex];

	if (Phase != EMGC_JPPhase::PlayingBlind || Run.bEliminated || Run.bFinishedBlind) return false;
	if (Run.HandsLeft <= 0) return false;
	if (CardIds.Num() < 1 || CardIds.Num() > 5) return false;

	// 每张必须唯一且在该玩家手中
	TSet<int32> UniqueIds;
	for (const int32 Id : CardIds)
	{
		UniqueIds.Add(Id);
	}
	if (UniqueIds.Num() != CardIds.Num()) return false;
	for (const int32 Id : CardIds)
	{
		if (!Run.HandCardIds.Contains(Id)) return false;
	}

	// 计分（Boss 禁花色在管线内处理）
	TArray<FMGC_PlayingCard> PlayedCards;
	PlayedCards.Reserve(CardIds.Num());
	for (const int32 Id : CardIds)
	{
		PlayedCards.Add(Deck.IsValidIndex(Id) ? Deck[Id] : FMGC_PlayingCard());
	}
	const FMGC_JPScoreBreakdown Breakdown = ScorePlayedHand(PlayedCards, Run.Jokers, Run.PlanetLevels, Run.DiscardsLeft, GetCurrentBlindDef());
	LastBreakdown = Breakdown;
	LastBreakdown.PlayedCardIds = CardIds; // 表现层把 ScoringCardIds（出牌下标）映射回卡牌用
	Run.BlindScore += Breakdown.FinalScore;
	Run.TotalScore += Breakdown.FinalScore;
	--Run.HandsLeft;

	// 打出牌移除并从牌堆补满
	for (const int32 Id : CardIds)
	{
		Run.HandCardIds.RemoveSingle(Id);
	}
	DrawUpToHandSize(Run);

	// 达标收手；出牌耗尽仍未达标 → 淘汰
	if (Run.BlindScore >= GetCurrentBlindTarget())
	{
		Run.bFinishedBlind = true;
	}
	else if (Run.HandsLeft <= 0)
	{
		Run.bFinishedBlind = true;
		Run.bEliminated = true;
	}
	return true;
}

bool FMGC_JPRules::DiscardHand(int32 Seat, const TArray<int32>& CardIds)
{
	const int32 RunIndex = IndexOfRun(Seat);
	if (!Runs.IsValidIndex(RunIndex)) return false;
	FMGC_JPPlayerRun& Run = Runs[RunIndex];

	if (Phase != EMGC_JPPhase::PlayingBlind || Run.bEliminated || Run.bFinishedBlind) return false;
	if (Run.DiscardsLeft <= 0) return false;
	if (CardIds.Num() < 1 || CardIds.Num() > 5) return false;

	TSet<int32> UniqueIds;
	for (const int32 Id : CardIds)
	{
		UniqueIds.Add(Id);
	}
	if (UniqueIds.Num() != CardIds.Num()) return false;
	for (const int32 Id : CardIds)
	{
		if (!Run.HandCardIds.Contains(Id)) return false;
	}

	// 校验全部通过才动状态（弃牌不计分、不耗出牌次数）
	--Run.DiscardsLeft;
	for (const int32 Id : CardIds)
	{
		Run.HandCardIds.RemoveSingle(Id);
	}
	DrawUpToHandSize(Run);
	return true;
}

bool FMGC_JPRules::BuyShopItem(int32 Seat, int32 OfferIndex, const FMGC_JPShopItem* ExpectedItem)
{
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnableJokerPokerShop) return false;
	const int32 RunIndex = IndexOfRun(Seat);
	if (!Runs.IsValidIndex(RunIndex)) return false;
	FMGC_JPPlayerRun& Run = Runs[RunIndex];

	if (Phase != EMGC_JPPhase::Shop || Run.bEliminated) return false;
	if (!Run.ShopOffers.IsValidIndex(OfferIndex)) return false;

	const FMGC_JPShopItem Item = Run.ShopOffers[OfferIndex];

	// 货品身份校验（BUG-2）：购买后 RemoveAt 使后续槽位前移，RTT 窗口内按旧显示连买会指向错位下标；
	// 请求必须携带客户端所见身份（类型/小丑 JokerId/星球牌型/价格一致）才允许成交
	if (ExpectedItem != nullptr)
	{
		bool bSameIdentity = Item.ItemType == ExpectedItem->ItemType && Item.Cost == ExpectedItem->Cost;
		if (bSameIdentity)
		{
			if (Item.ItemType == EMGC_JPShopItemType::Joker)
			{
				bSameIdentity = Item.Joker.JokerId == ExpectedItem->Joker.JokerId;
			}
			else
			{
				bSameIdentity = Item.PlanetHandType == ExpectedItem->PlanetHandType;
			}
		}
		if (!bSameIdentity) return false; // 身份不符：客户端本地保留选择不受损，仅本次请求作废
	}

	if (Run.Money < Item.Cost) return false;

	if (Item.ItemType == EMGC_JPShopItemType::Joker)
	{
		if (Run.Jokers.Num() >= Config.MaxJokerSlots) return false;
		Run.Jokers.Add(Item.Joker);
	}
	else
	{
		const int32 TypeIndex = static_cast<int32>(Item.PlanetHandType);
		if (TypeIndex < 0 || TypeIndex >= 9) return false;
		if (!Run.PlanetLevels.IsValidIndex(TypeIndex))
		{
			Run.PlanetLevels.Init(0, 9);
		}
		++Run.PlanetLevels[TypeIndex];
	}

	Run.Money -= Item.Cost;
	// 已售槽位直接移除：OfferIndex 指当前 ShopOffers 数组下标，购买后后续槽位前移
	Run.ShopOffers.RemoveAt(OfferIndex);
	return true;
}

bool FMGC_JPRules::ReadyNextBlind(int32 Seat)
{
	if (bMatchOver || Phase != EMGC_JPPhase::Shop) return false;

	const int32 RunIndex = IndexOfRun(Seat);
	if (!Runs.IsValidIndex(RunIndex)) return false;
	FMGC_JPPlayerRun& Run = Runs[RunIndex];
	if (Run.bEliminated || Run.bFinishedBlind) return false;

	Run.bFinishedBlind = true;
	return true;
}

void FMGC_JPRules::ForfeitSeat(int32 Seat)
{
	if (bMatchOver) return;

	const int32 RunIndex = IndexOfRun(Seat);
	if (!Runs.IsValidIndex(RunIndex)) return;
	FMGC_JPPlayerRun& Run = Runs[RunIndex];

	// 断线=弃权出局：未淘汰且未收手才生效（幂等）；置双标记后由既有 Tick 链自然走 AllAliveFinished → SettleBlind
	if (Run.bEliminated || Run.bFinishedBlind) return;
	Run.bFinishedBlind = true;
	Run.bEliminated = true;
}

// ---------------- 查询 ----------------

int32 FMGC_JPRules::IndexOfRun(int32 Seat) const
{
	for (int32 Index = 0; Index < Runs.Num(); ++Index)
	{
		if (Runs[Index].SeatIndex == Seat) return Index;
	}
	return INDEX_NONE;
}

const FMGC_JPPlayerRun* FMGC_JPRules::FindRun(int32 Seat) const
{
	const int32 Index = IndexOfRun(Seat);
	return Runs.IsValidIndex(Index) ? &Runs[Index] : nullptr;
}

int64 FMGC_JPRules::GetCurrentBlindTarget() const
{
	const FMGC_JPBlindDef* BlindDef = GetCurrentBlindDef();
	return BlindDef ? BlindDef->TargetScore : 0;
}

const FMGC_JPBlindDef* FMGC_JPRules::GetCurrentBlindDef() const
{
	return Config.Blinds.IsValidIndex(BlindIndex) ? &Config.Blinds[BlindIndex] : nullptr;
}

bool FMGC_JPRules::IsAlive(int32 Seat) const
{
	const FMGC_JPPlayerRun* Run = FindRun(Seat);
	return Run != nullptr && !Run->bEliminated;
}

// ---------------- 规则原语 ----------------

EMGC_PokerHandType FMGC_JPRules::EvaluateHandType(const TArray<FMGC_PlayingCard>& Cards, TArray<int32>& OutScoringIndices)
{
	OutScoringIndices.Reset();
	if (Cards.Num() == 0) return EMGC_PokerHandType::HighCard;

	// 点数 → 出牌下标分组（保持出牌顺序）
	TMap<int32, TArray<int32>> RankToIndices;
	for (int32 Index = 0; Index < Cards.Num(); ++Index)
	{
		RankToIndices.FindOrAdd(JP_GetPokerValue(Cards[Index])).Add(Index);
	}

	// 分组按点数从大到小，多对/多条时取大牌
	struct FRankGroup
	{
		int32 Value = 0;
		TArray<int32> Indices;
	};
	TArray<FRankGroup> Groups;
	for (const TPair<int32, TArray<int32>>& Pair : RankToIndices)
	{
		FRankGroup Group;
		Group.Value = Pair.Key;
		Group.Indices = Pair.Value;
		Groups.Add(Group);
	}
	Groups.Sort([](const FRankGroup& A, const FRankGroup& B) { return A.Value > B.Value; });

	const TArray<int32>* QuadIndices = nullptr;
	const TArray<int32>* TripIndices = nullptr;
	TArray<const TArray<int32>*> PairIndicesList;
	for (const FRankGroup& Group : Groups)
	{
		if (Group.Indices.Num() == 4 && QuadIndices == nullptr)
		{
			QuadIndices = &Group.Indices;
		}
		else if (Group.Indices.Num() == 3 && TripIndices == nullptr)
		{
			TripIndices = &Group.Indices;
		}
		else if (Group.Indices.Num() == 2)
		{
			PairIndicesList.Add(&Group.Indices);
		}
	}

	// 顺子/同花：仅恰好 5 张才可能成立
	bool bFlush = false;
	bool bStraight = false;
	if (Cards.Num() == 5)
	{
		bFlush = true;
		for (int32 Index = 1; Index < Cards.Num(); ++Index)
		{
			if (Cards[Index].Suit != Cards[0].Suit)
			{
				bFlush = false;
				break;
			}
		}

		if (Groups.Num() == 5) // 五张点数互不相同
		{
			// Groups 已按值降序：[最大 ... 最小]
			const int32 MaxValue = Groups[0].Value;
			const int32 MinValue = Groups[4].Value;
			if (MaxValue - MinValue == 4)
			{
				bStraight = true;
			}
			// A2345：A 视作最小张（降序 = 14,5,4,3,2）
			else if (Groups[0].Value == 14 && Groups[1].Value == 5 && Groups[2].Value == 4 && Groups[3].Value == 3 && Groups[4].Value == 2)
			{
				bStraight = true;
			}
		}
	}

	auto SetAllIndices = [&OutScoringIndices, &Cards]()
	{
		for (int32 Index = 0; Index < Cards.Num(); ++Index)
		{
			OutScoringIndices.Add(Index);
		}
	};

	// 从强到弱判定
	if (bStraight && bFlush)
	{
		SetAllIndices();
		return EMGC_PokerHandType::StraightFlush;
	}
	if (QuadIndices != nullptr)
	{
		OutScoringIndices = *QuadIndices;
		return EMGC_PokerHandType::FourOfAKind;
	}
	if (TripIndices != nullptr && PairIndicesList.Num() >= 1)
	{
		SetAllIndices();
		return EMGC_PokerHandType::FullHouse;
	}
	if (bFlush)
	{
		SetAllIndices();
		return EMGC_PokerHandType::Flush;
	}
	if (bStraight)
	{
		SetAllIndices();
		return EMGC_PokerHandType::Straight;
	}
	if (TripIndices != nullptr)
	{
		OutScoringIndices = *TripIndices;
		return EMGC_PokerHandType::ThreeOfAKind;
	}
	if (PairIndicesList.Num() >= 2)
	{
		OutScoringIndices = *PairIndicesList[0];
		OutScoringIndices.Append(*PairIndicesList[1]);
		return EMGC_PokerHandType::TwoPair;
	}
	if (PairIndicesList.Num() == 1)
	{
		OutScoringIndices = *PairIndicesList[0];
		return EMGC_PokerHandType::Pair;
	}

	// HighCard：只计最大牌面点数一张（A=14 > K=13 > Q=12 > J=11 > 10..2，确保人头牌优先于 10 触发人头小丑）
	int32 BestIndex = 0;
	for (int32 Index = 1; Index < Cards.Num(); ++Index)
	{
		if (JP_GetPokerValue(Cards[Index]) > JP_GetPokerValue(Cards[BestIndex]))
		{
			BestIndex = Index;
		}
	}
	OutScoringIndices.Add(BestIndex);
	return EMGC_PokerHandType::HighCard;
}

bool FMGC_JPRules::HandTypeContains(EMGC_PokerHandType Actual, EMGC_PokerHandType Required)
{
	const int32 RequiredMask = JP_GetRequiredHandMask(Required);
	if (RequiredMask == 0) return false;
	return (JP_GetActualHandMask(Actual) & RequiredMask) != 0;
}

void FMGC_JPRules::GetHandBaseStats(EMGC_PokerHandType Type, int32 PlanetLevel, int32& OutBaseChips, int32& OutBaseMult)
{
	constexpr int32 NumTypes = 9;
	static_assert(static_cast<int32>(EMGC_PokerHandType::StraightFlush) == NumTypes - 1, "牌型枚举顺序即基础值表下标");
	static constexpr int32 BaseChips[NumTypes]     = {5, 10, 20, 30, 30, 35, 40, 60, 100};
	static constexpr int32 BaseMult[NumTypes]      = {1,  2,  2,  3,  4,  4,  4,  7, 8};
	static constexpr int32 ChipsPerLevel[NumTypes] = {10, 15, 20, 20, 30, 15, 25, 30, 40};
	static constexpr int32 MultPerLevel[NumTypes]  = {1,  1,  1,  2,  3,  2,  2,  3, 4};

	const int32 Index = FMath::Clamp(static_cast<int32>(Type), 0, NumTypes - 1);
	const int32 Level = FMath::Max(0, PlanetLevel);
	OutBaseChips = BaseChips[Index] + ChipsPerLevel[Index] * Level;
	OutBaseMult = BaseMult[Index] + MultPerLevel[Index] * Level;
}

FMGC_JPScoreBreakdown FMGC_JPRules::ScorePlayedHand(const TArray<FMGC_PlayingCard>& PlayedCardsLeftToRight, const TArray<FMGC_JokerDef>& Jokers, const TArray<int32>& PlanetLevels, int32 DiscardsLeft, const FMGC_JPBlindDef* BlindDef)
{
	FMGC_JPScoreBreakdown Breakdown;

	// 1) 牌型判定（全量，含被 Boss 禁用的花色）→ 计分牌（剔除禁用花色，牌型不变）
	TArray<int32> ScoringIndices;
	Breakdown.HandType = EvaluateHandType(PlayedCardsLeftToRight, ScoringIndices);
	if (BlindDef != nullptr && BlindDef->DisabledSuit != EMGC_CardSuit::None)
	{
		ScoringIndices.RemoveAll([&PlayedCardsLeftToRight, BlindDef](int32 CardIndex)
		{
			return PlayedCardsLeftToRight.IsValidIndex(CardIndex) && PlayedCardsLeftToRight[CardIndex].Suit == BlindDef->DisabledSuit;
		});
	}
	Breakdown.ScoringCardIds = ScoringIndices;

	// 2) 牌型基础筹码/倍率（含星球等级）作为初始 Chips/Mult
	const int32 TypeIndex = static_cast<int32>(Breakdown.HandType);
	const int32 PlanetLevel = PlanetLevels.IsValidIndex(TypeIndex) ? PlanetLevels[TypeIndex] : 0;
	int32 BaseChips = 0;
	int32 BaseMult = 0;
	GetHandBaseStats(Breakdown.HandType, PlanetLevel, BaseChips, BaseMult);
	Breakdown.BaseChips = BaseChips;
	Breakdown.Mult = static_cast<float>(BaseMult);
	Breakdown.Chips = BaseChips;

	// 单个小丑按序生效：加算筹码 → 加算倍率 → 乘算倍率，并记录触发槽位
	auto ApplyTrigger = [&Breakdown](int32 Slot, const FMGC_JokerDef& Joker)
	{
		Breakdown.Chips += Joker.AddChips;
		Breakdown.Mult += Joker.AddMult;
		Breakdown.Mult *= Joker.MulMult;
		Breakdown.TriggeredJokerSlotIndices.Add(Slot);
	};

	// 3) 阶段A：逐张计分牌（左→右）：先加该牌筹码，再按架序触发单牌条件小丑
	for (const int32 CardIndex : ScoringIndices)
	{
		if (!PlayedCardsLeftToRight.IsValidIndex(CardIndex)) continue;
		const FMGC_PlayingCard& Card = PlayedCardsLeftToRight[CardIndex];
		Breakdown.Chips += Card.GetBlackjackValue();

		for (int32 Slot = 0; Slot < Jokers.Num(); ++Slot)
		{
			const FMGC_JokerDef& Joker = Jokers[Slot];
			bool bTrigger = false;
			switch (Joker.Condition)
			{
			case EMGC_JokerCondition::OnSuitScored:
				bTrigger = Joker.ConditionParam == static_cast<int32>(Card.Suit);
				break;
			case EMGC_JokerCondition::OnParityScored:
				bTrigger = Joker.ConditionParam == (Card.GetBlackjackValue() % 2);
				break;
			case EMGC_JokerCondition::OnFaceCardScored:
				bTrigger = JP_IsFaceCard(Card);
				break;
			default:
				break;
			}
			if (bTrigger)
			{
				ApplyTrigger(Slot, Joker);
			}
		}
	}

	// 4) 阶段B：按架序触发全局小丑（加算/乘算按序即时生效，黑板 ×3 在加算之后才吃满）
	for (int32 Slot = 0; Slot < Jokers.Num(); ++Slot)
	{
		const FMGC_JokerDef& Joker = Jokers[Slot];
		bool bTrigger = false;
		switch (Joker.Condition)
		{
		case EMGC_JokerCondition::Always:
			bTrigger = true;
			break;
		case EMGC_JokerCondition::OnHandContainsType:
			// 「包含」语义（BUG-3）：葫芦吃对子/三条小丑、两对吃对子小丑、同花顺吃顺/花小丑
			bTrigger = static_cast<int32>(EMGC_PokerHandType::HighCard) <= Joker.ConditionParam
				&& Joker.ConditionParam <= static_cast<int32>(EMGC_PokerHandType::StraightFlush)
				&& HandTypeContains(Breakdown.HandType, static_cast<EMGC_PokerHandType>(Joker.ConditionParam));
			break;
		case EMGC_JokerCondition::OnHandSizeAtMost:
			bTrigger = PlayedCardsLeftToRight.Num() <= Joker.ConditionParam;
			break;
		case EMGC_JokerCondition::OnZeroDiscardsLeft:
			bTrigger = DiscardsLeft == 0;
			break;
		case EMGC_JokerCondition::OnAllCardsSameColor:
			{
				bTrigger = true;
				for (const FMGC_PlayingCard& Card : PlayedCardsLeftToRight)
				{
					if (JP_GetCardColor(Card) != Joker.ConditionParam)
					{
						bTrigger = false;
						break;
					}
				}
			}
			break;
		default:
			break;
		}
		if (bTrigger)
		{
			ApplyTrigger(Slot, Joker);
		}
	}

	// 5) 收尾
	Breakdown.FinalScore = FMath::RoundToInt(Breakdown.Chips * Breakdown.Mult);
	return Breakdown;
}

// ---------------- 内部流程 ----------------

bool FMGC_JPRules::AllAliveFinished() const
{
	for (const FMGC_JPPlayerRun& Run : Runs)
	{
		if (!Run.bEliminated && !Run.bFinishedBlind) return false;
	}
	return true;
}

void FMGC_JPRules::SetPhase(EMGC_JPPhase NewPhase)
{
	if (Phase == NewPhase) return;
	Phase = NewPhase;
	OnPhaseChanged.Broadcast(NewPhase);
}

void FMGC_JPRules::ShuffleAndDeal(FMGC_JPPlayerRun& Run, FRandomStream& SeatRng)
{
	const int32 Total = Deck.Num(); // 52
	TArray<int32> Ids;
	Ids.SetNum(Total);
	for (int32 Index = 0; Index < Total; ++Index)
	{
		Ids[Index] = Index;
	}
	MGC_ShuffleArray(Ids, SeatRng);

	Run.HandCardIds.Reset();
	Run.DeckPileCardIds.Reset();
	const int32 HandSize = FMath::Clamp(Config.HandSize, 1, Total);
	for (int32 Index = 0; Index < Total; ++Index)
	{
		if (Index < HandSize)
		{
			Run.HandCardIds.Add(Ids[Index]);
		}
		else
		{
			Run.DeckPileCardIds.Add(Ids[Index]);
		}
	}
}

void FMGC_JPRules::DrawUpToHandSize(FMGC_JPPlayerRun& Run)
{
	// 从牌堆尾部抽牌补满手牌（牌堆不足则发完为止）
	while (Run.HandCardIds.Num() < Config.HandSize && Run.DeckPileCardIds.Num() > 0)
	{
		Run.HandCardIds.Add(Run.DeckPileCardIds.Pop());
	}
}

void FMGC_JPRules::SettleBlind()
{
	const FMGC_JPBlindDef* BlindDef = GetCurrentBlindDef();
	const int32 SettledIndex = BlindIndex;

	// 存活通过者发钱：赏金 + 剩余出牌奖励 + 利息（淘汰者已在 PlayHand 标记，无奖励）
	for (FMGC_JPPlayerRun& Run : Runs)
	{
		if (Run.bEliminated) continue;
		const int32 Interest = FMath::Min(static_cast<int32>(Run.Money / Config.InterestDivisor), Config.InterestCap);
		Run.Money += (BlindDef ? BlindDef->RewardMoney : 0) + Run.HandsLeft * Config.HandsRewardPerLeft + Interest;
	}

	OnBlindSettled.Broadcast(SettledIndex);

	if (BlindIndex >= Config.Blinds.Num() - 1)
	{
		FinishMatch();
		return;
	}

	// 开商店：为每个未淘汰玩家生成货架并重置收手标记
	for (int32 RunIndex = 0; RunIndex < Runs.Num(); ++RunIndex)
	{
		FMGC_JPPlayerRun& Run = Runs[RunIndex];
		Run.bFinishedBlind = false;
		if (!Run.bEliminated && SeatRngs.IsValidIndex(RunIndex))
		{
			GenerateShopOffers(Run, SeatRngs[RunIndex]);
		}
	}
	SetPhase(EMGC_JPPhase::Shop);
	PhaseTimeRemaining = Config.ShopSeconds;
}

void FMGC_JPRules::StartNextBlind()
{
	++BlindIndex;

	// 通过上一关者记一次存活；重置本关资源并整副重洗重发
	for (int32 RunIndex = 0; RunIndex < Runs.Num(); ++RunIndex)
	{
		FMGC_JPPlayerRun& Run = Runs[RunIndex];
		if (Run.bEliminated) continue;
		++Run.BlindsSurvived;
		Run.bFinishedBlind = false;
		Run.BlindScore = 0;
		Run.HandsLeft = Config.HandsPerBlind;
		Run.DiscardsLeft = Config.DiscardsPerBlind;
		Run.ShopOffers.Reset();
		if (SeatRngs.IsValidIndex(RunIndex))
		{
			ShuffleAndDeal(Run, SeatRngs[RunIndex]);
		}
	}

	SetPhase(EMGC_JPPhase::PlayingBlind);
	PhaseTimeRemaining = 0.f;
}

void FMGC_JPRules::FinishMatch()
{
	bMatchOver = true;
	PhaseTimeRemaining = 0.f;
	SetPhase(EMGC_JPPhase::MatchEnd);

	// 排序（BUG-7 裁决）：TotalScore 降序 → BlindsSurvived 降序 → SeatIndex 升序；
	// 前两项完全相同者并列同组
	TArray<int32> Order;
	Order.Reserve(Runs.Num());
	for (int32 Index = 0; Index < Runs.Num(); ++Index)
	{
		Order.Add(Index);
	}
	Order.Sort([this](int32 A, int32 B)
	{
		if (Runs[A].TotalScore != Runs[B].TotalScore) return Runs[A].TotalScore > Runs[B].TotalScore;
		if (Runs[A].BlindsSurvived != Runs[B].BlindsSurvived) return Runs[A].BlindsSurvived > Runs[B].BlindsSurvived;
		return Runs[A].SeatIndex < Runs[B].SeatIndex;
	});

	TArray<TArray<int32>> Ranking;
	int64 LastScore = 0;
	int32 LastBlindsSurvived = 0;
	for (int32 OrderIndex = 0; OrderIndex < Order.Num(); ++OrderIndex)
	{
		const FMGC_JPPlayerRun& Run = Runs[Order[OrderIndex]];
		if (OrderIndex == 0 || Run.TotalScore != LastScore || Run.BlindsSurvived != LastBlindsSurvived)
		{
			(void)Ranking.AddDefaulted();
			LastScore = Run.TotalScore;
			LastBlindsSurvived = Run.BlindsSurvived;
		}
		Ranking.Last().Add(Run.SeatIndex);
	}

	OnMatchFinished.Broadcast(Ranking);
}

void FMGC_JPRules::GenerateShopOffers(FMGC_JPPlayerRun& Run, FRandomStream& SeatRng)
{
	Run.ShopOffers.Reset();
	for (int32 Slot = 0; Slot < Config.ShopOfferCount; ++Slot)
	{
		FMGC_JPShopItem Item;
		// 每槽 60% 小丑 / 40% 星球（小丑目录为空时兜底出星球）
		const bool bJoker = SeatRng.FRand() < 0.6f && Config.JokerCatalog.Num() > 0;
		if (bJoker)
		{
			Item.ItemType = EMGC_JPShopItemType::Joker;
			const int32 Pick = SeatRng.RandRange(0, Config.JokerCatalog.Num() - 1);
			Item.Joker = Config.JokerCatalog[Pick];
			Item.Cost = Item.Joker.Cost;
		}
		else
		{
			Item.ItemType = EMGC_JPShopItemType::Planet;
			const int32 Pick = SeatRng.RandRange(0, 9 - 1);
			Item.PlanetHandType = static_cast<EMGC_PokerHandType>(Pick);
			Item.Cost = Config.PlanetCost;
		}
		Run.ShopOffers.Add(Item);
	}
}
