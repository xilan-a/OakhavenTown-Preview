// Copyright @Cooker Dev

#include "Solvers/C_CardGameDDZBotSolver.h"

#define LOCTEXT_NAMESPACE "OakhavenDDZBot"

namespace OakhavenDDZBotInternal
{
	static void GroupHandByWeight(
		const TArray<FMGC_PlayingCard>& Deck,
		const TArray<int32>& HandIds,
		TMap<int32, TArray<int32>>& OutByWeight,
		TArray<int32>& OutSortedWeightsAsc)
	{
		OutByWeight.Reset();
		for (int32 Id : HandIds)
		{
			if (!Deck.IsValidIndex(Id)) continue;
			OutByWeight.FindOrAdd(Deck[Id].GetWeight()).Add(Id);
		}
		OutByWeight.GetKeys(OutSortedWeightsAsc);
		OutSortedWeightsAsc.Sort();
	}

	static void AppendIfLegal(
		const FMGC_DDZState& State,
		const TArray<int32>& CandidateIds,
		bool bFreeLead,
		TArray<TArray<int32>>& OutCandidates)
	{
		if (CandidateIds.IsEmpty()) return;

		TArray<FMGC_PlayingCard> Cards;
		Cards.Reserve(CandidateIds.Num());
		for (int32 Id : CandidateIds)
		{
			if (!State.Deck.IsValidIndex(Id)) return;
			Cards.Add(State.Deck[Id]);
		}

		const FMGC_DDZPlay Parsed = FMGC_DDZState::ParsePlay(Cards);
		if (!Parsed.IsValid()) return;
		if (!bFreeLead && !FMGC_DDZState::CanBeat(Parsed, State.LastPlay)) return;

		OutCandidates.Add(CandidateIds);
	}

	static void CollectBombsAndRocket(
		const FMGC_DDZState& State,
		const TMap<int32, TArray<int32>>& ByWeight,
		const TArray<int32>& WeightsAsc,
		bool bFreeLead,
		TArray<TArray<int32>>& OutCandidates)
	{
		for (int32 W : WeightsAsc)
		{
			const TArray<int32>& Group = ByWeight[W];
			if (Group.Num() == 4)
			{
				AppendIfLegal(State, Group, bFreeLead, OutCandidates);
			}
		}

		const TArray<int32>* SmallJ = ByWeight.Find(16);
		const TArray<int32>* BigJ = ByWeight.Find(17);
		if (SmallJ && BigJ && SmallJ->Num() > 0 && BigJ->Num() > 0)
		{
			TArray<int32> Rocket = { (*SmallJ)[0], (*BigJ)[0] };
			AppendIfLegal(State, Rocket, bFreeLead, OutCandidates);
		}
	}

	/** 寻找不含目标权重集合的最小单张或对子作带牌（优先拆散牌不拆炸弹/大牌） */
	static bool FindBestKickerSingles(
		const TMap<int32, TArray<int32>>& ByWeight,
		const TArray<int32>& WeightsAsc,
		const TSet<int32>& ExcludedWeights,
		int32 CountNeeded,
		TArray<int32>& OutKickers)
	{
		OutKickers.Reset();
		// 先挑纯单张，再挑对子拆单，最后才动三张（跳过炸弹与双王）
		for (int32 Pass = 0; Pass < 3 && OutKickers.Num() < CountNeeded; ++Pass)
		{
			for (int32 W : WeightsAsc)
			{
				if (ExcludedWeights.Contains(W)) continue;
				const TArray<int32>& Group = ByWeight[W];
				if (Group.Num() == 4) continue;
				if (Pass == 0 && Group.Num() != 1) continue;
				if (Pass == 1 && Group.Num() != 2) continue;
				if (Pass == 2 && Group.Num() != 3) continue;

				for (int32 Id : Group)
				{
					OutKickers.Add(Id);
					if (OutKickers.Num() >= CountNeeded) break;
				}
				if (OutKickers.Num() >= CountNeeded) break;
			}
		}
		return OutKickers.Num() == CountNeeded;
	}

	static bool FindBestKickerPairs(
		const TMap<int32, TArray<int32>>& ByWeight,
		const TArray<int32>& WeightsAsc,
		const TSet<int32>& ExcludedWeights,
		int32 PairsNeeded,
		TArray<int32>& OutKickers)
	{
		OutKickers.Reset();
		int32 FoundPairs = 0;
		for (int32 Pass = 0; Pass < 2 && FoundPairs < PairsNeeded; ++Pass)
		{
			for (int32 W : WeightsAsc)
			{
				if (ExcludedWeights.Contains(W)) continue;
				const TArray<int32>& Group = ByWeight[W];
				if (Group.Num() == 4) continue;
				if (Pass == 0 && Group.Num() != 2) continue;
				if (Pass == 1 && Group.Num() != 3) continue;

				OutKickers.Add(Group[0]);
				OutKickers.Add(Group[1]);
				++FoundPairs;
				if (FoundPairs >= PairsNeeded) break;
			}
		}
		return FoundPairs == PairsNeeded;
	}
}

void FC_CardGameDDZBotSolver::SortHandIdsDescending(const TArray<FMGC_PlayingCard>& Deck, TArray<int32>& InOutCardIds)
{
	InOutCardIds.Sort([&Deck](int32 A, int32 B)
	{
		if (!Deck.IsValidIndex(A)) return false;
		if (!Deck.IsValidIndex(B)) return true;
		const FMGC_PlayingCard& CardA = Deck[A];
		const FMGC_PlayingCard& CardB = Deck[B];
		const int32 WeightA = CardA.GetWeight();
		const int32 WeightB = CardB.GetWeight();
		if (WeightA != WeightB) return WeightA > WeightB;
		return static_cast<uint8>(CardA.Suit) < static_cast<uint8>(CardB.Suit);
	});
}

int32 FC_CardGameDDZBotSolver::EvaluateBotBidScore(const FMGC_DDZState& State, int32 SeatIndex)
{
	if (!State.Hands.IsValidIndex(SeatIndex)) return 0;

	TMap<int32, TArray<int32>> ByWeight;
	TArray<int32> WeightsAsc;
	OakhavenDDZBotInternal::GroupHandByWeight(State.Deck, State.Hands[SeatIndex], ByWeight, WeightsAsc);

	int32 Strength = 0;
	const bool bHasSmallJ = ByWeight.Contains(16);
	const bool bHasBigJ = ByWeight.Contains(17);
	if (bHasBigJ) Strength += 4;
	if (bHasSmallJ) Strength += 3;
	if (bHasBigJ && bHasSmallJ) Strength += 3;

	if (const TArray<int32>* Twos = ByWeight.Find(15)) Strength += Twos->Num() * 2;
	if (const TArray<int32>* Aces = ByWeight.Find(14)) Strength += Aces->Num();

	for (int32 W : WeightsAsc)
	{
		if (ByWeight[W].Num() == 4) Strength += 5;
		else if (ByWeight[W].Num() == 3 && W >= 10) Strength += 1;
	}

	int32 DesiredBid = 0;
	if (Strength >= 11) DesiredBid = 3;
	else if (Strength >= 7) DesiredBid = 2;
	else if (Strength >= 4) DesiredBid = 1;

	return (DesiredBid > State.CurrentBid) ? DesiredBid : 0;
}

void FC_CardGameDDZBotSolver::FindLegalPlayCandidates(const FMGC_DDZState& State, int32 SeatIndex, TArray<TArray<int32>>& OutCandidates)
{
	OutCandidates.Reset();
	if (!State.Hands.IsValidIndex(SeatIndex)) return;
	const TArray<int32>& HandIds = State.Hands[SeatIndex];
	if (HandIds.IsEmpty()) return;

	TMap<int32, TArray<int32>> ByWeight;
	TArray<int32> WeightsAsc;
	OakhavenDDZBotInternal::GroupHandByWeight(State.Deck, HandIds, ByWeight, WeightsAsc);

	const bool bFreeLead = (!State.LastPlay.IsValid() || State.LastPlayer == SeatIndex || State.LastPlayer == INDEX_NONE);

	// 一手直接出完的绝杀检测（优先排最前）
	if (HandIds.Num() <= 20)
	{
		OakhavenDDZBotInternal::AppendIfLegal(State, HandIds, bFreeLead, OutCandidates);
	}

	if (bFreeLead)
	{
		// 自由领出优先级：顺子 → 连对 → 三带对/三带一/三张 → 对子 → 单张 → 炸弹/王炸
		// 1. 顺子（5张及以上，3..A）
		for (int32 StartW = 3; StartW <= 10; ++StartW)
		{
			TArray<int32> RunIds;
			for (int32 W = StartW; W <= 14; ++W)
			{
				const TArray<int32>* Group = ByWeight.Find(W);
				if (!Group || Group->Num() == 0 || Group->Num() == 4) break;
				RunIds.Add((*Group)[0]);
				if (RunIds.Num() >= 5)
				{
					OakhavenDDZBotInternal::AppendIfLegal(State, RunIds, true, OutCandidates);
				}
			}
		}

		// 2. 连对（3对及以上，3..A）
		for (int32 StartW = 3; StartW <= 12; ++StartW)
		{
			TArray<int32> PairRunIds;
			for (int32 W = StartW; W <= 14; ++W)
			{
				const TArray<int32>* Group = ByWeight.Find(W);
				if (!Group || Group->Num() < 2 || Group->Num() == 4) break;
				PairRunIds.Add((*Group)[0]);
				PairRunIds.Add((*Group)[1]);
				if (PairRunIds.Num() >= 6)
				{
					OakhavenDDZBotInternal::AppendIfLegal(State, PairRunIds, true, OutCandidates);
				}
			}
		}

		// 3. 三带一 / 三带对 / 纯三张
		for (int32 W : WeightsAsc)
		{
			const TArray<int32>& Group = ByWeight[W];
			if (Group.Num() != 3) continue;
			TSet<int32> Excl = { W };

			TArray<int32> Kicker;
			if (OakhavenDDZBotInternal::FindBestKickerSingles(ByWeight, WeightsAsc, Excl, 1, Kicker))
			{
				TArray<int32> Play = { Group[0], Group[1], Group[2], Kicker[0] };
				OakhavenDDZBotInternal::AppendIfLegal(State, Play, true, OutCandidates);
			}
			if (OakhavenDDZBotInternal::FindBestKickerPairs(ByWeight, WeightsAsc, Excl, 1, Kicker))
			{
				TArray<int32> Play = { Group[0], Group[1], Group[2], Kicker[0], Kicker[1] };
				OakhavenDDZBotInternal::AppendIfLegal(State, Play, true, OutCandidates);
			}
			OakhavenDDZBotInternal::AppendIfLegal(State, Group, true, OutCandidates);
		}

		// 4. 对子（先纯对子）
		for (int32 W : WeightsAsc)
		{
			const TArray<int32>& Group = ByWeight[W];
			if (Group.Num() == 2)
			{
				OakhavenDDZBotInternal::AppendIfLegal(State, Group, true, OutCandidates);
			}
		}

		// 5. 单张（先纯单张，再可拆对子/三张）
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (int32 W : WeightsAsc)
			{
				const TArray<int32>& Group = ByWeight[W];
				if (Group.Num() == 4) continue;
				if (Pass == 0 && Group.Num() != 1) continue;
				if (Pass == 1 && Group.Num() == 1) continue;
				TArray<int32> Single = { Group[0] };
				OakhavenDDZBotInternal::AppendIfLegal(State, Single, true, OutCandidates);
			}
		}

		// 6. 炸弹与王炸兜底
		OakhavenDDZBotInternal::CollectBombsAndRocket(State, ByWeight, WeightsAsc, true, OutCandidates);
		return;
	}

	// ---------------- 压牌模式：按上家牌型精准生成最小压制候选 ----------------
	const FMGC_DDZPlay& Target = State.LastPlay;
	if (Target.Type == EMGC_DDZCombo::Rocket) return;

	switch (Target.Type)
	{
	case EMGC_DDZCombo::Single:
	{
		// 优先用纯单张压，再用对子/三张拆单压（不动炸弹）
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (int32 W : WeightsAsc)
			{
				if (W <= Target.MainWeight) continue;
				const TArray<int32>& Group = ByWeight[W];
				if (Group.Num() == 4) continue;
				if (Pass == 0 && Group.Num() != 1) continue;
				if (Pass == 1 && Group.Num() == 1) continue;
				TArray<int32> Play = { Group[0] };
				OakhavenDDZBotInternal::AppendIfLegal(State, Play, false, OutCandidates);
			}
		}
		break;
	}
	case EMGC_DDZCombo::Pair:
	{
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (int32 W : WeightsAsc)
			{
				if (W <= Target.MainWeight) continue;
				const TArray<int32>& Group = ByWeight[W];
				if (Group.Num() < 2 || Group.Num() == 4) continue;
				if (Pass == 0 && Group.Num() != 2) continue;
				if (Pass == 1 && Group.Num() != 3) continue;
				TArray<int32> Play = { Group[0], Group[1] };
				OakhavenDDZBotInternal::AppendIfLegal(State, Play, false, OutCandidates);
			}
		}
		break;
	}
	case EMGC_DDZCombo::Triple:
	case EMGC_DDZCombo::TripleWithSingle:
	case EMGC_DDZCombo::TripleWithPair:
	{
		for (int32 W : WeightsAsc)
		{
			if (W <= Target.MainWeight) continue;
			const TArray<int32>& Group = ByWeight[W];
			if (Group.Num() < 3 || Group.Num() == 4) continue;

			TArray<int32> Play = { Group[0], Group[1], Group[2] };
			TSet<int32> Excl = { W };
			if (Target.Type == EMGC_DDZCombo::TripleWithSingle)
			{
				TArray<int32> Kicker;
				if (!OakhavenDDZBotInternal::FindBestKickerSingles(ByWeight, WeightsAsc, Excl, 1, Kicker)) continue;
				Play.Append(Kicker);
			}
			else if (Target.Type == EMGC_DDZCombo::TripleWithPair)
			{
				TArray<int32> Kicker;
				if (!OakhavenDDZBotInternal::FindBestKickerPairs(ByWeight, WeightsAsc, Excl, 1, Kicker)) continue;
				Play.Append(Kicker);
			}
			OakhavenDDZBotInternal::AppendIfLegal(State, Play, false, OutCandidates);
		}
		break;
	}
	case EMGC_DDZCombo::Straight:
	{
		const int32 Len = Target.Length;
		const int32 MinEndW = Target.MainWeight + 1;
		for (int32 EndW = MinEndW; EndW <= 14; ++EndW)
		{
			const int32 StartW = EndW - Len + 1;
			if (StartW < 3) continue;
			TArray<int32> Play;
			bool bComplete = true;
			for (int32 W = StartW; W <= EndW; ++W)
			{
				const TArray<int32>* Group = ByWeight.Find(W);
				if (!Group || Group->Num() == 0 || Group->Num() == 4) { bComplete = false; break; }
				Play.Add((*Group)[0]);
			}
			if (bComplete) OakhavenDDZBotInternal::AppendIfLegal(State, Play, false, OutCandidates);
		}
		break;
	}
	case EMGC_DDZCombo::PairStraight:
	{
		const int32 NumPairs = Target.Length / 2;
		const int32 MinEndW = Target.MainWeight + 1;
		for (int32 EndW = MinEndW; EndW <= 14; ++EndW)
		{
			const int32 StartW = EndW - NumPairs + 1;
			if (StartW < 3) continue;
			TArray<int32> Play;
			bool bComplete = true;
			for (int32 W = StartW; W <= EndW; ++W)
			{
				const TArray<int32>* Group = ByWeight.Find(W);
				if (!Group || Group->Num() < 2 || Group->Num() == 4) { bComplete = false; break; }
				Play.Add((*Group)[0]);
				Play.Add((*Group)[1]);
			}
			if (bComplete) OakhavenDDZBotInternal::AppendIfLegal(State, Play, false, OutCandidates);
		}
		break;
	}
	case EMGC_DDZCombo::Airplane:
	case EMGC_DDZCombo::AirplaneWithSingles:
	case EMGC_DDZCombo::AirplaneWithPairs:
	{
		const int32 WingCount = Target.Length;
		const int32 MinEndW = Target.MainWeight + 1;
		for (int32 EndW = MinEndW; EndW <= 14; ++EndW)
		{
			const int32 StartW = EndW - WingCount + 1;
			if (StartW < 3) continue;
			TArray<int32> Play;
			TSet<int32> Excl;
			bool bComplete = true;
			for (int32 W = StartW; W <= EndW; ++W)
			{
				const TArray<int32>* Group = ByWeight.Find(W);
				if (!Group || Group->Num() < 3 || Group->Num() == 4) { bComplete = false; break; }
				Play.Add((*Group)[0]);
				Play.Add((*Group)[1]);
				Play.Add((*Group)[2]);
				Excl.Add(W);
			}
			if (!bComplete) continue;

			if (Target.Type == EMGC_DDZCombo::AirplaneWithSingles)
			{
				TArray<int32> Kickers;
				if (!OakhavenDDZBotInternal::FindBestKickerSingles(ByWeight, WeightsAsc, Excl, WingCount, Kickers)) continue;
				Play.Append(Kickers);
			}
			else if (Target.Type == EMGC_DDZCombo::AirplaneWithPairs)
			{
				TArray<int32> Kickers;
				if (!OakhavenDDZBotInternal::FindBestKickerPairs(ByWeight, WeightsAsc, Excl, WingCount, Kickers)) continue;
				Play.Append(Kickers);
			}
			OakhavenDDZBotInternal::AppendIfLegal(State, Play, false, OutCandidates);
		}
		break;
	}
	case EMGC_DDZCombo::FourWithTwoSingles:
	case EMGC_DDZCombo::FourWithTwoPairs:
	{
		for (int32 W : WeightsAsc)
		{
			if (W <= Target.MainWeight) continue;
			const TArray<int32>& Group = ByWeight[W];
			if (Group.Num() != 4) continue;
			TArray<int32> Play = Group;
			TSet<int32> Excl = { W };
			TArray<int32> Kickers;
			const bool bHasKickers = (Target.Type == EMGC_DDZCombo::FourWithTwoSingles)
				? OakhavenDDZBotInternal::FindBestKickerSingles(ByWeight, WeightsAsc, Excl, 2, Kickers)
				: OakhavenDDZBotInternal::FindBestKickerPairs(ByWeight, WeightsAsc, Excl, 2, Kickers);
			if (!bHasKickers) continue;
			Play.Append(Kickers);
			OakhavenDDZBotInternal::AppendIfLegal(State, Play, false, OutCandidates);
		}
		break;
	}
	default:
		break;
	}

	// 所有非王炸牌型末尾均附加合法炸弹与王炸候选
	OakhavenDDZBotInternal::CollectBombsAndRocket(State, ByWeight, WeightsAsc, false, OutCandidates);
}

bool FC_CardGameDDZBotSolver::ChooseBotPlay(const FMGC_DDZState& State, int32 SeatIndex, TArray<int32>& OutCardIds)
{
	OutCardIds.Reset();
	TArray<TArray<int32>> Candidates;
	FindLegalPlayCandidates(State, SeatIndex, Candidates);
	if (Candidates.IsEmpty()) return false;

	const bool bFreeLead = (!State.LastPlay.IsValid() || State.LastPlayer == SeatIndex || State.LastPlayer == INDEX_NONE);
	if (bFreeLead)
	{
		OutCardIds = Candidates[0];
		return true;
	}

	// 农民协作策略：若上家出牌者是同阵营农民，且对方牌力不小且我们不是一手绝杀，则温和放过
	const bool bSelfIsFarmer = (SeatIndex != State.Landlord);
	const bool bLastWasTeammate = bSelfIsFarmer && (State.LastPlayer != State.Landlord) && (State.LastPlayer != INDEX_NONE);
	if (bLastWasTeammate)
	{
		const int32 SelfHandSize = State.Hands.IsValidIndex(SeatIndex) ? State.Hands[SeatIndex].Num() : 0;
		if (Candidates[0].Num() == SelfHandSize)
		{
			OutCardIds = Candidates[0];
			return true;
		}
		if (State.LastPlay.MainWeight >= 12 || State.LastPlay.Type == EMGC_DDZCombo::Bomb)
		{
			return false;
		}
	}

	// 压牌策略：如果首候选是炸弹/王炸，但对手余牌很多且非必胜则保留实力
	TArray<FMGC_PlayingCard> FirstCards;
	for (int32 Id : Candidates[0])
	{
		if (State.Deck.IsValidIndex(Id)) FirstCards.Add(State.Deck[Id]);
	}
	const FMGC_DDZPlay FirstParsed = FMGC_DDZState::ParsePlay(FirstCards);
	const bool bIsBombOrRocket = (FirstParsed.Type == EMGC_DDZCombo::Bomb || FirstParsed.Type == EMGC_DDZCombo::Rocket);
	if (bIsBombOrRocket && State.Hands.IsValidIndex(State.LastPlayer))
	{
		const int32 OppCards = State.Hands[State.LastPlayer].Num();
		const int32 SelfCards = State.Hands[SeatIndex].Num();
		if (OppCards > 6 && SelfCards > Candidates[0].Num() + 2)
		{
			return false;
		}
	}

	OutCardIds = Candidates[0];
	return true;
}

FText FC_CardGameDDZBotSolver::GetComboDisplayText(EMGC_DDZCombo Combo)
{
	switch (Combo)
	{
	case EMGC_DDZCombo::Single:              return LOCTEXT("DDZComboSingle", "单张");
	case EMGC_DDZCombo::Pair:                return LOCTEXT("DDZComboPair", "对子");
	case EMGC_DDZCombo::Triple:              return LOCTEXT("DDZComboTriple", "三张");
	case EMGC_DDZCombo::TripleWithSingle:    return LOCTEXT("DDZComboTriple1", "三带一");
	case EMGC_DDZCombo::TripleWithPair:      return LOCTEXT("DDZComboTriple2", "三带对");
	case EMGC_DDZCombo::Straight:            return LOCTEXT("DDZComboStraight", "顺子");
	case EMGC_DDZCombo::PairStraight:        return LOCTEXT("DDZComboPairStr", "连对");
	case EMGC_DDZCombo::Airplane:            return LOCTEXT("DDZComboPlane", "飞机");
	case EMGC_DDZCombo::AirplaneWithSingles: return LOCTEXT("DDZComboPlane1", "飞机带单");
	case EMGC_DDZCombo::AirplaneWithPairs:   return LOCTEXT("DDZComboPlane2", "飞机带对");
	case EMGC_DDZCombo::FourWithTwoSingles:  return LOCTEXT("DDZComboFour2", "四带二");
	case EMGC_DDZCombo::FourWithTwoPairs:    return LOCTEXT("DDZComboFour22", "四带两对");
	case EMGC_DDZCombo::Bomb:                return LOCTEXT("DDZComboBomb", "炸弹！");
	case EMGC_DDZCombo::Rocket:              return LOCTEXT("DDZComboRocket", "王炸！！");
	default:                                 return FText::GetEmpty();
	}
}

#undef LOCTEXT_NAMESPACE
