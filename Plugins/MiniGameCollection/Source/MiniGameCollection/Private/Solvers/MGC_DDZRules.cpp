// Copyright @Cooker Dev

#include "Solvers/MGC_DDZRules.h"

#include "Settings/MGC_DeveloperSettings.h"
#include "Types/MGC_Types.h"

namespace
{
	constexpr int32 DDZPlayerCount = 3;

	/** 统计权重 → 张数 */
	TMap<int32, int32> CountByWeight(const TArray<FMGC_PlayingCard>& Cards)
	{
		TMap<int32, int32> Counts;
		for (const FMGC_PlayingCard& Card : Cards)
		{
			Counts.FindOrAdd(Card.GetWeight())++;
		}
		return Counts;
	}

	/** 权重是否连续（升序无断档） */
	bool IsConsecutive(const TArray<int32>& SortedWeights)
	{
		for (int32 Index = 1; Index < SortedWeights.Num(); ++Index)
		{
			if (SortedWeights[Index] != SortedWeights[Index - 1] + 1) return false;
		}
		return true;
	}

	/** 飞机主体：在 counts 中找恰好 T 组连续、各 >=3 张的权重（优先最大主权），权重 <=14（2 不入连） */
	bool FindTripleRun(const TMap<int32, int32>& Counts, int32 RunLength, int32& OutMaxWeight)
	{
		TArray<int32> Candidates;
		for (const TPair<int32, int32>& Pair : Counts)
		{
			if (Pair.Value >= 3 && Pair.Key <= 14)
			{
				Candidates.Add(Pair.Key);
			}
		}
		Candidates.Sort();

		for (int32 Start = Candidates.Num() - RunLength; Start >= 0; --Start) // 优先大权重
		{
			bool bRun = true;
			for (int32 Offset = 0; Offset < RunLength; ++Offset)
			{
				if (Candidates[Start + Offset] != Candidates[Start] + Offset)
				{
					bRun = false;
					break;
				}
			}
			if (bRun)
			{
				OutMaxWeight = Candidates[Start + RunLength - 1];
				return true;
			}
		}
		return false;
	}

	bool HasBothJokers(const TArray<FMGC_PlayingCard>& Cards)
	{
		bool bSmall = false;
		bool bBig = false;
		for (const FMGC_PlayingCard& Card : Cards)
		{
			bSmall |= Card.Rank == EMGC_CardRank::SmallJoker;
			bBig |= Card.Rank == EMGC_CardRank::BigJoker;
		}
		return bSmall && bBig;
	}
}

void FMGC_DDZState::Deal(int32 Seed)
{
	Redeal(Seed);
}

void FMGC_DDZState::Redeal(int32 Seed)
{
	MGC_MakeStandardDeck(Deck);

	TArray<int32> Ids;
	Ids.SetNum(Deck.Num());
	for (int32 Index = 0; Index < Ids.Num(); ++Index)
	{
		Ids[Index] = Index;
	}
	FRandomStream Random(Seed);
	MGC_ShuffleArray(Ids, Random);

	Hands.SetNum(DDZPlayerCount);
	for (int32 Player = 0; Player < DDZPlayerCount; ++Player)
	{
		Hands[Player].Reset();
	}
	BottomIds.Reset();
	for (int32 Index = 0; Index < Ids.Num(); ++Index)
	{
		if (Index < 51)
		{
			Hands[Index / 17].Add(Ids[Index]);
		}
		else
		{
			BottomIds.Add(Ids[Index]);
		}
	}

	// 发牌后立即按权重从大到小理牌，方便玩家在叫地主阶段看牌
	for (TArray<int32>& Hand : Hands)
	{
		Hand.Sort([this](int32 A, int32 B)
		{
			const int32 WA = Deck[A].GetWeight();
			const int32 WB = Deck[B].GetWeight();
			return WA != WB ? WA > WB : A < B;
		});
	}

	Phase = EMGC_DDZPhase::Bidding;
	CurrentPlayer = 0;
	Landlord = INDEX_NONE;
	CurrentBid = 0;
	Bids.Init(-1, DDZPlayerCount);
	BidsPlaced = 0;
	LastPlay = FMGC_DDZPlay();
	LastPlayer = INDEX_NONE;
	PassCount = 0;
	LastPlayedIds.Reset();
	Multiplier = 1;
	PlayCounts.Init(0, DDZPlayerCount);
	bOver = false;
	WinnerPlayer = INDEX_NONE;
	Scores.Init(0, DDZPlayerCount);
}

bool FMGC_DDZState::Bid(int32 Player, int32 Score)
{
	// 叫分已满（含全不叫待重发窗口）：FinalizeBidding 在全不叫时不锁阶段，
	// 无此防护则重发待定期间可继续 Bid 污染状态（BUG-5）
	if (BidsPlaced >= DDZPlayerCount) return false;
	if (bOver || Phase != EMGC_DDZPhase::Bidding || Player != CurrentPlayer) return false;
	if (Score < 0 || Score > 3) return false;
	if (Score > 0 && Score <= CurrentBid) return false; // 必须高于当前叫分

	Bids[Player] = Score;
	++BidsPlaced;
	if (Score > CurrentBid)
	{
		CurrentBid = Score;
		Landlord = Player;
	}

	if (Score == 3 || BidsPlaced >= DDZPlayerCount)
	{
		FinalizeBidding();
	}
	else
	{
		CurrentPlayer = (CurrentPlayer + 1) % DDZPlayerCount;
	}
	return true;
}

void FMGC_DDZState::FinalizeBidding()
{
	if (CurrentBid <= 0 || Landlord == INDEX_NONE) return; // 全不叫：调用方负责 Redeal；标记重发（回到 Bidding 且不推进）

	Phase = EMGC_DDZPhase::Playing;
	Hands[Landlord].Append(BottomIds);
	// 保留 BottomIds 供牌桌在整个出牌阶段展示 3 张地主底牌，切勿在此处 Reset()！
	// 同时对三家手牌按斗地主权重从大到小自动排序（理牌）：
	for (TArray<int32>& Hand : Hands)
	{
		Hand.Sort([this](int32 A, int32 B)
		{
			const int32 WA = Deck[A].GetWeight();
			const int32 WB = Deck[B].GetWeight();
			return WA != WB ? WA > WB : A < B;
		});
	}
	CurrentPlayer = Landlord;
}

bool FMGC_DDZState::Play(int32 Player, const TArray<int32>& CardIds, FMGC_DDZPlay* OutPlay)
{
	if (!IsPlayersTurn(Player)) return false;

	// 持牌校验（id 去重且都在手）
	TSet<int32> HandSet(Hands[Player]);
	TSet<int32> PlaySet(CardIds);
	if (PlaySet.Num() != CardIds.Num()) return false;
	for (int32 Id : CardIds)
	{
		if (!HandSet.Contains(Id)) return false;
	}

	// 牌型解析
	TArray<FMGC_PlayingCard> Cards;
	Cards.Reserve(CardIds.Num());
	for (int32 Id : CardIds)
	{
		Cards.Add(Deck[Id]);
	}
	const FMGC_DDZPlay Play = ParsePlay(Cards);
	if (!Play.IsValid()) return false;
	// 压牌校验
	if (LastPlay.IsValid() && !CanBeat(Play, LastPlay)) return false;

	// 应用
	for (int32 Id : CardIds)
	{
		Hands[Player].Remove(Id);
	}
	LastPlay = Play;
	LastPlayer = Player;
	LastPlayedIds = CardIds;
	PassCount = 0;
	++PlayCounts[Player];
	if (Play.Type == EMGC_DDZCombo::Bomb || Play.Type == EMGC_DDZCombo::Rocket)
	{
		Multiplier *= 2;
	}

	if (OutPlay) *OutPlay = Play;

	CheckWin();
	if (!bOver)
	{
		CurrentPlayer = (CurrentPlayer + 1) % DDZPlayerCount;
	}
	return true;
}

bool FMGC_DDZState::Pass(int32 Player)
{
	if (!IsPlayersTurn(Player)) return false;
	// 自由出牌权不能过
	if (!LastPlay.IsValid() || LastPlayer == Player) return false;

	++PassCount;
	if (PassCount >= DDZPlayerCount - 1)
	{
		// 两家皆过：最后一手重获自由出牌权
		CurrentPlayer = LastPlayer;
		LastPlay = FMGC_DDZPlay();
		LastPlayer = INDEX_NONE;
		LastPlayedIds.Reset();
		PassCount = 0;
	}
	else
	{
		CurrentPlayer = (CurrentPlayer + 1) % DDZPlayerCount;
	}
	return true;
}

FMGC_DDZPlay FMGC_DDZState::ParsePlay(const TArray<FMGC_PlayingCard>& Cards)
{
	FMGC_DDZPlay Out;
	const int32 Num = Cards.Num();
	if (Num == 0) return Out;

	const TMap<int32, int32> Counts = CountByWeight(Cards);

	// 王炸
	if (Num == 2 && HasBothJokers(Cards))
	{
		Out.Type = EMGC_DDZCombo::Rocket;
		Out.MainWeight = 17;
		return Out;
	}

	// 单张 / 对子 / 三张
	if (Num == 1)
	{
		Out.Type = EMGC_DDZCombo::Single;
		Out.MainWeight = Cards[0].GetWeight();
		return Out;
	}
	if (Num == 2 && Counts.Num() == 1)
	{
		Out.Type = EMGC_DDZCombo::Pair;
		Out.MainWeight = Cards[0].GetWeight();
		return Out;
	}
	if (Num == 3 && Counts.Num() == 1)
	{
		Out.Type = EMGC_DDZCombo::Triple;
		Out.MainWeight = Cards[0].GetWeight();
		return Out;
	}

	// 炸弹
	if (Num == 4)
	{
		for (const TPair<int32, int32>& Pair : Counts)
		{
			if (Pair.Value == 4)
			{
				Out.Type = EMGC_DDZCombo::Bomb;
				Out.MainWeight = Pair.Key;
				return Out;
			}
		}
	}

	// 三带一 / 三带对
	if (Num == 4 && Counts.Num() == 2)
	{
		for (const TPair<int32, int32>& Pair : Counts)
		{
			if (Pair.Value == 3)
			{
				Out.Type = EMGC_DDZCombo::TripleWithSingle;
				Out.MainWeight = Pair.Key;
				return Out;
			}
		}
	}
	if (Num == 5 && Counts.Num() == 2)
	{
		bool bHas3 = false;
		bool bHas2 = false;
		int32 Weight3 = 0;
		for (const TPair<int32, int32>& Pair : Counts)
		{
			bHas3 |= Pair.Value == 3;
			bHas2 |= Pair.Value == 2;
			if (Pair.Value == 3) Weight3 = Pair.Key;
		}
		if (bHas3 && bHas2)
		{
			Out.Type = EMGC_DDZCombo::TripleWithPair;
			Out.MainWeight = Weight3;
			return Out;
		}
	}

	// 顺子（>=5 连续单张，不含 2/王）
	if (Num >= 5 && Counts.Num() == Num)
	{
		TArray<int32> Weights;
		Counts.GetKeys(Weights);
		Weights.Sort();
		if (Weights.Last() <= 14 && IsConsecutive(Weights))
		{
			Out.Type = EMGC_DDZCombo::Straight;
			Out.MainWeight = Weights.Last();
			Out.Length = Num;
			return Out;
		}
	}

	// 连对（>=3 对连续，不含 2/王）
	if (Num >= 6 && Num % 2 == 0 && Counts.Num() == Num / 2)
	{
		bool bAllPairs = true;
		for (const TPair<int32, int32>& Pair : Counts)
		{
			bAllPairs &= Pair.Value == 2;
		}
		TArray<int32> Weights;
		Counts.GetKeys(Weights);
		Weights.Sort();
		if (bAllPairs && Weights.Last() <= 14 && IsConsecutive(Weights))
		{
			Out.Type = EMGC_DDZCombo::PairStraight;
			Out.MainWeight = Weights.Last();
			Out.Length = Num;
			return Out;
		}
	}

	// 四带二单 / 四带两对
	if (Num == 6 || Num == 8)
	{
		int32 BombWeight = INDEX_NONE;
		for (const TPair<int32, int32>& Pair : Counts)
		{
			if (Pair.Value == 4)
			{
				BombWeight = Pair.Key;
				break;
			}
		}
		if (BombWeight != INDEX_NONE)
		{
			if (Num == 6)
			{
				// 带二单：两张随牌不能凑成王炸
				TArray<FMGC_PlayingCard> Wings;
				for (const FMGC_PlayingCard& Card : Cards)
				{
					if (Card.GetWeight() != BombWeight)
					{
						Wings.Add(Card);
					}
				}
				if (Wings.Num() == 2 && !HasBothJokers(Wings))
				{
					Out.Type = EMGC_DDZCombo::FourWithTwoSingles;
					Out.MainWeight = BombWeight;
					return Out;
				}
			}
			else // Num == 8
			{
				// 带两对：随牌恰为两对
				TMap<int32, int32> WingCounts;
				for (const FMGC_PlayingCard& Card : Cards)
				{
					if (Card.GetWeight() != BombWeight)
					{
						WingCounts.FindOrAdd(Card.GetWeight())++;
					}
				}
				bool bTwoPairs = WingCounts.Num() == 2;
				for (const TPair<int32, int32>& Pair : WingCounts)
				{
					bTwoPairs &= Pair.Value == 2;
				}
				if (bTwoPairs)
				{
					Out.Type = EMGC_DDZCombo::FourWithTwoPairs;
					Out.MainWeight = BombWeight;
					return Out;
				}
			}
		}
	}

	// 飞机（纯/带单/带对）
	{
		struct FMGC_AirplaneMode
		{
			int32 Mode;
			int32 Divisor;
			int32 MinCards;
		};
		const FMGC_AirplaneMode Modes[] = {
			{ 0, 3, 6 },
			{ 1, 4, 8 },
			{ 2, 5, 10 }
		};

		for (const FMGC_AirplaneMode& M : Modes)
		{
			if (Num >= M.MinCards && Num % M.Divisor == 0)
			{
				const int32 RunLength = Num / M.Divisor;
				if (RunLength >= 2)
				{
					int32 MaxWeight = 0;
					if (FindTripleRun(Counts, RunLength, MaxWeight))
					{
						// 剩余牌（去掉三张主体）
						TMap<int32, int32> Wings = Counts;
						for (int32 Weight = MaxWeight - RunLength + 1; Weight <= MaxWeight; ++Weight)
						{
							Wings.FindOrAdd(Weight) -= 3;
							if (Wings[Weight] <= 0)
							{
								Wings.Remove(Weight);
							}
						}

						if (M.Mode == 0)
						{
							if (Wings.Num() == 0)
							{
								Out.Type = EMGC_DDZCombo::Airplane;
								Out.MainWeight = MaxWeight;
								Out.Length = RunLength;
								return Out;
							}
						}
						else if (M.Mode == 1)
						{
							// 带单：剩余 T 张，随牌不得含主体权重，双王不得拆作随牌
							int32 WingTotal = 0;
							bool bValid = true;
							for (const TPair<int32, int32>& Pair : Wings)
							{
								WingTotal += Pair.Value;
								bValid &= Pair.Key > 14 || Pair.Key < MaxWeight - RunLength + 1 || Pair.Key > MaxWeight;
							}
							bValid &= !(Wings.Contains(16) && Wings.Contains(17)); // 仅禁止双王同时作为随牌拆王炸
							if (bValid && WingTotal == RunLength)
							{
								Out.Type = EMGC_DDZCombo::AirplaneWithSingles;
								Out.MainWeight = MaxWeight;
								Out.Length = RunLength;
								return Out;
							}
						}
						else // M.Mode == 2
						{
							// 带对：剩余恰为 T 对
							int32 PairCount = 0;
							bool bValid = true;
							for (const TPair<int32, int32>& Pair : Wings)
							{
								bValid &= Pair.Value == 2;
								bValid &= Pair.Key <= 14 || Pair.Value != 2 || Pair.Key < MaxWeight - RunLength + 1 || Pair.Key > MaxWeight;
								++PairCount;
							}
							if (bValid && PairCount == RunLength)
							{
								Out.Type = EMGC_DDZCombo::AirplaneWithPairs;
								Out.MainWeight = MaxWeight;
								Out.Length = RunLength;
								return Out;
							}
						}
					}
				}
			}
		}
	}

	return Out; // None
}

bool FMGC_DDZState::CanBeat(const FMGC_DDZPlay& New, const FMGC_DDZPlay& Prev)
{
	if (!New.IsValid()) return false;
	if (!Prev.IsValid()) return true; // 自由出牌

	// 王炸压一切
	if (New.Type == EMGC_DDZCombo::Rocket) return true;
	if (Prev.Type == EMGC_DDZCombo::Rocket) return false;
	// 炸弹压非炸；炸比炸比主权
	if (New.Type == EMGC_DDZCombo::Bomb)
	{
		return Prev.Type != EMGC_DDZCombo::Bomb || New.MainWeight > Prev.MainWeight;
	}
	if (Prev.Type == EMGC_DDZCombo::Bomb) return false;
	// 同型同长比主权
	if (New.Type != Prev.Type) return false;
	if ((Prev.Type == EMGC_DDZCombo::Straight || Prev.Type == EMGC_DDZCombo::PairStraight ||
		Prev.Type == EMGC_DDZCombo::Airplane || Prev.Type == EMGC_DDZCombo::AirplaneWithSingles ||
		Prev.Type == EMGC_DDZCombo::AirplaneWithPairs) && New.Length != Prev.Length)
	{
		return false;
	}
	return New.MainWeight > Prev.MainWeight;
}

void FMGC_DDZState::CheckWin()
{
	for (int32 Player = 0; Player < Hands.Num(); ++Player)
	{
		if (Hands[Player].Num() == 0)
		{
			bOver = true;
			Phase = EMGC_DDZPhase::Over;
			WinnerPlayer = Player;
			ApplyScores(Player);
			return;
		}
	}
}

void FMGC_DDZState::ApplyScores(int32 EmptyHandPlayer)
{
	// 春天：地主赢且两农民一手未出 → 倍数 ×2
	int32 SpringMultiplier = Multiplier;
	if (EmptyHandPlayer == Landlord)
	{
		bool bSpring = true;
		for (int32 Player = 0; Player < Hands.Num(); ++Player)
		{
			if (Player != Landlord)
			{
				bSpring &= PlayCounts[Player] == 0;
			}
		}
		if (bSpring)
		{
			SpringMultiplier *= 2;
		}
	}
	else
	{
		// 补充“反春”判定：农民获胜且地主仅出过第一手牌
		if (PlayCounts.IsValidIndex(Landlord) && PlayCounts[Landlord] <= 1)
		{
			SpringMultiplier *= 2;
		}
	}

	const float ScoreScale = FMath::Max(UMGC_DeveloperSettings::GetActiveConfig().DDZBaseScoreScale, 0.1f);
	const int32 Base = FMath::RoundToInt(CurrentBid * 100.f * SpringMultiplier * ScoreScale);
	Scores.Init(0, Hands.Num());
	if (EmptyHandPlayer == Landlord)
	{
		Scores[Landlord] = 2 * Base;
		for (int32 Player = 0; Player < Hands.Num(); ++Player)
		{
			if (Player != Landlord)
			{
				Scores[Player] = -Base;
			}
		}
	}
	else
	{
		Scores[Landlord] = -2 * Base;
		// 农民阵营共胜负
		for (int32 Player = 0; Player < Hands.Num(); ++Player)
		{
			if (Player != Landlord)
			{
				Scores[Player] = Base;
			}
		}
	}
}
