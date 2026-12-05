// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Types/MGC_CardTypes.h"
#include "Actors/MGC_PlayingCardActor.h"
#include "Solvers/MGC_DDZRules.h"
#include "Solvers/MGC_BlackjackRules.h"
#include "Engine/World.h"

namespace
{
	FMGC_PlayingCard C(EMGC_CardSuit Suit, EMGC_CardRank Rank)
	{
		FMGC_PlayingCard Card;
		Card.Suit = Suit;
		Card.Rank = Rank;
		return Card;
	}

	/** 按斗地主权重取同花色牌面（3..17） */
	FMGC_PlayingCard W(int32 Weight)
	{
		if (Weight >= 16)
		{
			return C(EMGC_CardSuit::None, Weight == 16 ? EMGC_CardRank::SmallJoker : EMGC_CardRank::BigJoker);
		}
		const EMGC_CardRank Rank = Weight == 14 ? EMGC_CardRank::Ace
			: Weight == 15 ? EMGC_CardRank::Two
			: static_cast<EMGC_CardRank>(Weight);
		return C(EMGC_CardSuit::Spades, Rank);
	}

	TArray<FMGC_PlayingCard> Make(const TArray<int32>& Weights)
	{
		TArray<FMGC_PlayingCard> Cards;
		for (int32 Weight : Weights)
		{
			Cards.Add(W(Weight));
		}
		return Cards;
	}

	TArray<FMGC_PlayingCard> CardsOf(const TArray<int32>& Ids, const TArray<FMGC_PlayingCard>& Deck)
	{
		TArray<FMGC_PlayingCard> Cards;
		for (int32 Id : Ids)
		{
			Cards.Add(Deck[Id]);
		}
		return Cards;
	}
}

// ---------------- 斗地主：牌型解析 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_DDZParseTest,
	"MiniGameCollection.Cards.DDZ.Parse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_DDZParseTest::RunTest(const FString& Parameters)
{
	auto Parse = [](const TArray<int32>& Weights) { return FMGC_DDZState::ParsePlay(Make(Weights)); };

	TestEqual(TEXT("单张"), Parse({3}).Type, EMGC_DDZCombo::Single);
	TestEqual(TEXT("对子"), Parse({5, 5}).Type, EMGC_DDZCombo::Pair);
	TestEqual(TEXT("三张"), Parse({9, 9, 9}).Type, EMGC_DDZCombo::Triple);
	TestEqual(TEXT("三带一"), Parse({9, 9, 9, 3}).Type, EMGC_DDZCombo::TripleWithSingle);
	TestEqual(TEXT("三带对"), Parse({9, 9, 9, 4, 4}).Type, EMGC_DDZCombo::TripleWithPair);
	TestEqual(TEXT("顺子 34567"), Parse({3, 4, 5, 6, 7}).Type, EMGC_DDZCombo::Straight);
	TestEqual(TEXT("顺子 10JQKA"), Parse({10, 11, 12, 13, 14}).Type, EMGC_DDZCombo::Straight);
	TestEqual(TEXT("连对 334455"), Parse({3, 3, 4, 4, 5, 5}).Type, EMGC_DDZCombo::PairStraight);
	TestEqual(TEXT("飞机纯 333444"), Parse({3, 3, 3, 4, 4, 4}).Type, EMGC_DDZCombo::Airplane);
	TestEqual(TEXT("飞机带单 333444+5+6"), Parse({3, 3, 3, 4, 4, 4, 5, 6}).Type, EMGC_DDZCombo::AirplaneWithSingles);
	TestEqual(TEXT("飞机带对 333444+55+66"), Parse({3, 3, 3, 4, 4, 4, 5, 5, 6, 6}).Type, EMGC_DDZCombo::AirplaneWithPairs);
	TestEqual(TEXT("四带二单"), Parse({7, 7, 7, 7, 3, 5}).Type, EMGC_DDZCombo::FourWithTwoSingles);
	TestEqual(TEXT("四带两对"), Parse({7, 7, 7, 7, 3, 3, 5, 5}).Type, EMGC_DDZCombo::FourWithTwoPairs);
	TestEqual(TEXT("炸弹"), Parse({8, 8, 8, 8}).Type, EMGC_DDZCombo::Bomb);
	TestEqual(TEXT("王炸"), Parse({16, 17}).Type, EMGC_DDZCombo::Rocket);

	// 非法形态
	TestEqual(TEXT("4 张不成顺"), Parse({3, 4, 5, 6}).Type, EMGC_DDZCombo::None);
	TestEqual(TEXT("含 2 不成顺"), Parse({10, 11, 12, 13, 15}).Type, EMGC_DDZCombo::None);
	TestEqual(TEXT("33334444 无效"), Parse({3, 3, 3, 3, 4, 4, 4, 4}).Type, EMGC_DDZCombo::None);
	TestEqual(TEXT("王炸不作飞机随牌"), Parse({3, 3, 3, 4, 4, 4, 16, 17}).Type, EMGC_DDZCombo::None);
	TestEqual(TEXT("A 以上连对无效"), Parse({14, 14, 15, 15}).Type, EMGC_DDZCombo::None);

	return true;
}

// ---------------- 斗地主：压牌 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_DDZBeatTest,
	"MiniGameCollection.Cards.DDZ.Beat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_DDZBeatTest::RunTest(const FString& Parameters)
{
	auto Parse = [](const TArray<int32>& Weights) { return FMGC_DDZState::ParsePlay(Make(Weights)); };

	TestTrue(TEXT("空场任何有效牌型"), FMGC_DDZState::CanBeat(Parse({3}), FMGC_DDZPlay()));

	TestTrue(TEXT("大单压小单"), FMGC_DDZState::CanBeat(Parse({5}), Parse({3})));
	TestFalse(TEXT("小单不压大单"), FMGC_DDZState::CanBeat(Parse({3}), Parse({5})));
	TestTrue(TEXT("大对压小对"), FMGC_DDZState::CanBeat(Parse({8, 8}), Parse({5, 5})));
	TestTrue(TEXT("顺子同长比尾"), FMGC_DDZState::CanBeat(Parse({4, 5, 6, 7, 8}), Parse({3, 4, 5, 6, 7})));
	TestFalse(TEXT("顺子长度不同不压"), FMGC_DDZState::CanBeat(Parse({5, 6, 7, 8, 9}), Parse({3, 4, 5, 6, 7, 8})));
	TestTrue(TEXT("飞机同长比主体"), FMGC_DDZState::CanBeat(Parse({4, 4, 4, 5, 5, 5, 8, 9}), Parse({3, 3, 3, 4, 4, 4, 8, 9})));

	TestFalse(TEXT("炸弹不压王炸"), FMGC_DDZState::CanBeat(Parse({7, 7, 7, 7}), Parse({16, 17})));
	TestTrue(TEXT("王炸压一切"), FMGC_DDZState::CanBeat(Parse({16, 17}), Parse({7, 7, 7, 7})));
	TestTrue(TEXT("炸弹压顺子"), FMGC_DDZState::CanBeat(Parse({7, 7, 7, 7}), Parse({3, 4, 5, 6, 7})));
	TestTrue(TEXT("大炸压小炸"), FMGC_DDZState::CanBeat(Parse({9, 9, 9, 9}), Parse({7, 7, 7, 7})));
	TestFalse(TEXT("非炸不压炸"), FMGC_DDZState::CanBeat(Parse({14}), Parse({7, 7, 7, 7})));
	TestFalse(TEXT("异型不压"), FMGC_DDZState::CanBeat(Parse({5, 5}), Parse({3})));

	return true;
}

// ---------------- 斗地主：发牌与流转 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_DDZFlowTest,
	"MiniGameCollection.Cards.DDZ.Flow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_DDZFlowTest::RunTest(const FString& Parameters)
{
	FMGC_DDZState State;
	State.Deal(42);

	TestEqual(TEXT("每人 17 张"), State.Hands[0].Num(), 17);
	TestEqual(TEXT("底牌 3 张"), State.BottomIds.Num(), 3);
	{
		TSet<int32> All;
		for (const TArray<int32>& Hand : State.Hands)
		{
			All.Append(Hand);
		}
		All.Append(State.BottomIds);
		TestEqual(TEXT("54 张不重"), All.Num(), 54);
	}

	// 叫分：0 不叫 → 1 → 2（最后者最高）
	TestTrue(TEXT("p0 不叫"), State.Bid(0, 0));
	TestTrue(TEXT("p1 叫 1"), State.Bid(1, 1));
	TestFalse(TEXT("p2 不能叫不高于当前"), State.Bid(2, 1));
	TestTrue(TEXT("p2 叫 2"), State.Bid(2, 2));
	TestEqual(TEXT("地主 = p2"), State.Landlord, 2);
	TestEqual(TEXT("进入出牌"), State.Phase, EMGC_DDZPhase::Playing);
	TestEqual(TEXT("地主 20 张"), State.Hands[2].Num(), 20);
	TestEqual(TEXT("地主先出"), State.CurrentPlayer, 2);

	const int32 Landlord = 2;
	const int32 CardId = State.Hands[Landlord][0];
	TestTrue(TEXT("地主出单"), State.Play(Landlord, {CardId}));
	TestEqual(TEXT("轮到 p0"), State.CurrentPlayer, 0);

	TestTrue(TEXT("p0 过"), State.Pass(0));
	TestTrue(TEXT("p1 过"), State.Pass(1));
	TestEqual(TEXT("地主重获自由出牌权"), State.CurrentPlayer, Landlord);
	TestFalse(TEXT("压牌状态已清"), State.LastPlay.IsValid());

	TestFalse(TEXT("非行动方不能出"), State.Play(0, {State.Hands[0][0]}));
	TestFalse(TEXT("自由出牌权不能过"), State.Pass(Landlord));
	TestFalse(TEXT("重复 id 非法"), State.Play(Landlord, {State.Hands[Landlord][0], State.Hands[Landlord][0]}));

	return true;
}

// ---------------- 斗地主：全不叫重发与叫分再入防护 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_DDZRedealTest,
	"MiniGameCollection.Cards.DDZ.Redeal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_DDZRedealTest::RunTest(const FString& Parameters)
{
	FMGC_DDZState State;
	State.Deal(21);

	// 全不叫：NeedsRedeal 置位，停在叫分阶段等调用方重发
	TestTrue(TEXT("p0 不叫"), State.Bid(0, 0));
	TestTrue(TEXT("p1 不叫"), State.Bid(1, 0));
	TestTrue(TEXT("p2 不叫"), State.Bid(2, 0));
	TestTrue(TEXT("全不叫标记重发"), State.NeedsRedeal());
	TestEqual(TEXT("仍处叫分阶段"), State.Phase, EMGC_DDZPhase::Bidding);
	TestEqual(TEXT("地主未定"), State.Landlord, INDEX_NONE);

	// 再入防护（BUG-5）：叫分已满后任何 Bid 拒绝，状态不得被污染
	TestFalse(TEXT("重发待定期间再叫分被拒"), State.Bid(2, 3));
	TestTrue(TEXT("拒绝后仍待重发"), State.NeedsRedeal());
	TestEqual(TEXT("地主仍未定"), State.Landlord, INDEX_NONE);
	TestEqual(TEXT("出牌阶段未开启"), State.Phase, EMGC_DDZPhase::Bidding);

	// 重发：状态完整复位
	State.Redeal(33);
	TestFalse(TEXT("重发后不再需要重发"), State.NeedsRedeal());
	TestEqual(TEXT("重发后回合归零"), State.CurrentPlayer, 0);
	TestEqual(TEXT("重发后叫分计数归零"), State.BidsPlaced, 0);
	TestEqual(TEXT("重发后仍处叫分阶段"), State.Phase, EMGC_DDZPhase::Bidding);
	TestEqual(TEXT("重发后每人 17 张"), State.Hands[0].Num(), 17);
	TestEqual(TEXT("重发后无地主"), State.Landlord, INDEX_NONE);
	TestEqual(TEXT("重发后底牌 3 张"), State.BottomIds.Num(), 3);

	// 重发后可正常叫分定地主
	TestTrue(TEXT("重发后 p0 叫 1"), State.Bid(0, 1));
	TestTrue(TEXT("重发后 p1 不叫"), State.Bid(1, 0));
	TestTrue(TEXT("重发后 p2 不叫"), State.Bid(2, 0));
	TestEqual(TEXT("重发后地主 = p0"), State.Landlord, 0);
	TestEqual(TEXT("重发后进入出牌"), State.Phase, EMGC_DDZPhase::Playing);
	TestEqual(TEXT("重发后地主 20 张"), State.Hands[0].Num(), 20);
	TestEqual(TEXT("重发后地主先出"), State.CurrentPlayer, 0);

	return true;
}

// ---------------- 斗地主：终局计分（底分/炸弹翻倍/阵营） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_DDZScoreTest,
	"MiniGameCollection.Cards.DDZ.Scoring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_DDZScoreTest::RunTest(const FString& Parameters)
{
	// 地主胜（p0 叫 1，底分 100）：地主 +200，农民各 -100
	{
		FMGC_DDZState State;
		State.Deal(7);
		TestTrue(TEXT("p0 叫 1"), State.Bid(0, 1));
		TestTrue(TEXT("p1 不叫"), State.Bid(1, 0));
		TestTrue(TEXT("p2 不叫"), State.Bid(2, 0));
		TestEqual(TEXT("地主 = p0"), State.Landlord, 0);

		State.PlayCounts[1] = 1; // 模拟农民出过牌，非春天
		State.Hands[0].Reset();
		State.CheckWin();
		TestTrue(TEXT("终局"), State.bOver);
		TestEqual(TEXT("地主胜者"), State.WinnerPlayer, 0);
		TestEqual(TEXT("地主 +200"), State.Scores[0], 200);
		TestEqual(TEXT("农民 -100"), State.Scores[1], -100);
		TestEqual(TEXT("农民 -100"), State.Scores[2], -100);
	}

	// 农民胜 + 炸弹翻倍（p0 叫 2 → 底分 200 ×2 炸弹）：地主 -800，农民各 +400
	{
		FMGC_DDZState State;
		State.Deal(11);
		TestTrue(TEXT("p0 叫 2"), State.Bid(0, 2));
		TestTrue(TEXT("p1 不叫"), State.Bid(1, 0));
		TestTrue(TEXT("p2 不叫"), State.Bid(2, 0));
		TestEqual(TEXT("地主 = p0"), State.Landlord, 0);

		State.Multiplier = 2; // 模拟对局中出过一次炸弹
		State.PlayCounts[0] = 2; // 模拟地主出过多手牌，非反春
		State.Hands[2].Reset();
		State.CheckWin();
		TestTrue(TEXT("终局"), State.bOver);
		TestEqual(TEXT("农民胜者"), State.WinnerPlayer, 2);
		TestEqual(TEXT("地主 -800"), State.Scores[0], -800);
		TestEqual(TEXT("农民 +400"), State.Scores[1], 400);
		TestEqual(TEXT("农民 +400"), State.Scores[2], 400);
	}

	// 春天：地主胜且两农民一手未出 → ×2（p0 叫 3 → 底分 300 ×2 = 600；地主 +1200）
	{
		FMGC_DDZState State;
		State.Deal(13);
		TestTrue(TEXT("p0 叫 3"), State.Bid(0, 3));
		TestEqual(TEXT("地主 = p0"), State.Landlord, 0);

		State.Hands[0].Reset();
		State.CheckWin();
		TestEqual(TEXT("地主 +1200（春天）"), State.Scores[0], 1200);
		TestEqual(TEXT("农民 -600（春天）"), State.Scores[1], -600);
	}

	// 反春：农民胜且地主仅出过第一手牌 → 翻倍（p0 叫 1 → 底分 100 ×2 反春 = 200；地主 -400，农民各 +200）
	{
		FMGC_DDZState State;
		State.Deal(15);
		TestTrue(TEXT("p0 叫 1"), State.Bid(0, 1));
		TestTrue(TEXT("p1 不叫"), State.Bid(1, 0));
		TestTrue(TEXT("p2 不叫"), State.Bid(2, 0));
		TestEqual(TEXT("地主 = p0"), State.Landlord, 0);

		State.PlayCounts[0] = 1; // 地主仅出过第一手牌
		State.PlayCounts[1] = 1;
		State.Hands[1].Reset();  // 农民 1 获胜
		State.CheckWin();
		TestTrue(TEXT("终局"), State.bOver);
		TestEqual(TEXT("农民 1 胜者"), State.WinnerPlayer, 1);
		TestEqual(TEXT("地主 -400（反春）"), State.Scores[0], -400);
		TestEqual(TEXT("农民 1 +200（反春）"), State.Scores[1], 200);
		TestEqual(TEXT("农民 2 +200（反春）"), State.Scores[2], 200);
	}

	return true;
}

// ---------------- 21点：牌值 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_BJValueTest,
	"MiniGameCollection.Cards.BJ.HandValue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_BJValueTest::RunTest(const FString& Parameters)
{
	bool bSoft = false;

	TestEqual(TEXT("A+K=21"), FMGC_BlackjackState::HandValue(
		{C(EMGC_CardSuit::Spades, EMGC_CardRank::Ace), C(EMGC_CardSuit::Spades, EMGC_CardRank::King)}, bSoft), 21);
	TestTrue(TEXT("A+K 软"), bSoft);

	TestEqual(TEXT("A+A=12"), FMGC_BlackjackState::HandValue(
		{C(EMGC_CardSuit::Hearts, EMGC_CardRank::Ace), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Ace)}, bSoft), 12);
	TestTrue(TEXT("A+A 软"), bSoft);

	TestEqual(TEXT("10+6+A=17 硬"), FMGC_BlackjackState::HandValue(
		{C(EMGC_CardSuit::Clubs, EMGC_CardRank::Ten), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Six), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Ace)}, bSoft), 17);
	TestFalse(TEXT("10+6+A 硬"), bSoft);

	TestEqual(TEXT("10+9+8=27"), FMGC_BlackjackState::HandValue(
		{C(EMGC_CardSuit::Clubs, EMGC_CardRank::Ten), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Nine), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Eight)}, bSoft), 27);

	TestTrue(TEXT("两张 21 是 BJ"), FMGC_BlackjackState::IsBlackjack(
		{C(EMGC_CardSuit::Spades, EMGC_CardRank::Ace), C(EMGC_CardSuit::Spades, EMGC_CardRank::King)}));
	TestFalse(TEXT("三张 21 不是 BJ"), FMGC_BlackjackState::IsBlackjack(
		{C(EMGC_CardSuit::Spades, EMGC_CardRank::Ace), C(EMGC_CardSuit::Spades, EMGC_CardRank::King), C(EMGC_CardSuit::Spades, EMGC_CardRank::Ten)}));

	return true;
}

// ---------------- 21点：受控赔付矩阵 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_BJPayoutTest,
	"MiniGameCollection.Cards.BJ.Payout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_BJPayoutTest::RunTest(const FString& Parameters)
{
	// 受控牌序注入（友元访问 ShuffledIds）：把目标牌 id 挪到 ShuffledIds 前列连续槽位，
	// DrawCard 将依次取回这些 id（BUG-11：旧写法改写 Deck[4..] 对 DrawCard 无效，属假绿）
	auto ForceIds = [](FMGC_BlackjackState& BJ, const TArray<int32>& OrderedIds)
	{
		for (int32 Index = 0; Index < OrderedIds.Num(); ++Index)
		{
			const int32 Slot = BJ.ShuffledIds.Find(OrderedIds[Index]);
			BJ.ShuffledIds.Swap(Index, Slot);
		}
	};

	// 受控状态构造：玩家 2 张、庄家 2 张 + 受控补牌堆，直接驱动 Settle
	auto MakeState = [&ForceIds](const FMGC_PlayingCard& P1, const FMGC_PlayingCard& P2,
		const FMGC_PlayingCard& D1, const FMGC_PlayingCard& D2,
		const TArray<FMGC_PlayingCard>& DrawPile)
	{
		FMGC_BlackjackState BJ;
		BJ.StartRound(1, 1, 1);
		BJ.Deck[0] = P1;
		BJ.Deck[1] = P2;
		BJ.Deck[2] = D1;
		BJ.Deck[3] = D2;
		for (int32 Index = 0; Index < DrawPile.Num(); ++Index)
		{
			BJ.Deck[4 + Index] = DrawPile[Index];
		}
		TArray<int32> OrderedIds;
		for (int32 Index = 0; Index < 4 + DrawPile.Num(); ++Index)
		{
			OrderedIds.Add(Index);
		}
		ForceIds(BJ, OrderedIds); // ShuffledIds[0..] = 0,1,2,...，NextCard=4 起依次取回补牌堆
		BJ.NextCard = 4;
		BJ.Players[0].Bet = 100;
		BJ.Players[0].CardIds = {0, 1};
		BJ.Players[0].bDone = true;
		BJ.Players[0].bBlackjack = FMGC_BlackjackState::IsBlackjack(CardsOf(BJ.Players[0].CardIds, BJ.Deck));
		BJ.DealerIds = {2, 3};
		BJ.bDealerRevealed = true;
		BJ.Phase = EMGC_BJPhase::Dealer;
		return BJ;
	};

	const FMGC_PlayingCard Ten = C(EMGC_CardSuit::Hearts, EMGC_CardRank::Ten);
	const FMGC_PlayingCard Nine = C(EMGC_CardSuit::Hearts, EMGC_CardRank::Nine);
	const FMGC_PlayingCard King = C(EMGC_CardSuit::Hearts, EMGC_CardRank::King);
	const FMGC_PlayingCard Three = C(EMGC_CardSuit::Hearts, EMGC_CardRank::Three);
	const FMGC_PlayingCard Five = C(EMGC_CardSuit::Hearts, EMGC_CardRank::Five);
	const FMGC_PlayingCard Ace = C(EMGC_CardSuit::Spades, EMGC_CardRank::Ace);

	// 玩家 20 vs 庄家 19 → 胜 +100
	{
		FMGC_BlackjackState BJ = MakeState(King, Ten, Ten, Nine, {});
		BJ.Settle();
		TestEqual(TEXT("20>19 胜 +100"), BJ.Players[0].Net, 100);
	}

	// BLACKJACK → 3:2 = +150
	{
		FMGC_BlackjackState BJ = MakeState(Ace, King, Ten, Nine, {});
		BJ.Settle();
		TestEqual(TEXT("BJ 3:2 +150"), BJ.Players[0].Net, 150);
	}

	// 平局：19 vs 19 → 0
	{
		FMGC_BlackjackState BJ = MakeState(Nine, King, Ten, Nine, {});
		BJ.Settle();
		TestEqual(TEXT("平局 0"), BJ.Players[0].Net, 0);
	}

	// 玩家爆：15 + 补 K = 25 → -100（先于庄家比牌；手改 CardIds 后经 Settle 断言）
	{
		FMGC_BlackjackState BJ = MakeState(Nine, C(EMGC_CardSuit::Hearts, EMGC_CardRank::Six), Ten, Nine, {King});
		BJ.Players[0].CardIds.Add(4);
		BJ.Players[0].bBust = true;
		BJ.Settle();
		TestEqual(TEXT("爆牌 -100"), BJ.Players[0].Net, -100);
	}

	// 庄家补牌至爆的完整链路（BUG-11 补真实断言）：庄 10+3=13，PlayDealer 经 DrawCard 补 9 = 22 爆 → 玩家 19 胜
	{
		FMGC_BlackjackState BJ = MakeState(Nine, King, Ten, Three, {Nine});
		BJ.PlayDealer(); // 友元驱动私有入口：揭暗牌 → S17 补牌 → Settle
		TestEqual(TEXT("庄家补了一张"), BJ.DealerIds.Num(), 3);
		bool bDealerSoft = false;
		TestEqual(TEXT("庄家 22 爆"), FMGC_BlackjackState::HandValue(CardsOf(BJ.DealerIds, BJ.Deck), bDealerSoft), 22);
		TestEqual(TEXT("庄爆玩家胜 +100"), BJ.Players[0].Net, 100);
	}

	// 庄家 BLACKJACK（A+K）→ 玩家 20 负 -100
	{
		FMGC_BlackjackState BJ = MakeState(Nine, King, Ace, King, {});
		BJ.Settle();
		TestEqual(TEXT("庄 BJ 玩家负"), BJ.Players[0].Net, -100);
	}

	// 庄家 BLACKJACK × 玩家 BLACKJACK → 平局（Settle 庄 BJ 三元的 true 侧，BUG-11 补断言）
	{
		FMGC_BlackjackState BJ = MakeState(Ace, King, Ace, King, {});
		BJ.Settle();
		TestTrue(TEXT("玩家 BJ 已标记"), BJ.Players[0].bBlackjack);
		TestEqual(TEXT("庄 BJ × 玩家 BJ 平局"), BJ.Players[0].Net, 0);
	}

	// 奇数注 BLACKJACK 3:2 向玩家取整（BUG-7）：注 25 → +38（旧写法 25*3/2=37 截断偏向庄家）
	{
		FMGC_BlackjackState BJ = MakeState(Ace, King, Ten, Nine, {});
		BJ.Players[0].Bet = 25;
		BJ.Settle();
		TestEqual(TEXT("奇数注 BJ +38"), BJ.Players[0].Net, 38);
	}

	// 三张补到 21 不足 BJ：玩家 12 补 9 = 21 vs 庄 20 → 胜 +100
	{
		FMGC_BlackjackState BJ = MakeState(Ace, Ace, King, Nine, {Nine});
		BJ.Players[0].CardIds = {0, 1, 4};
		BJ.Players[0].bDone = true;
		BJ.Settle();
		TestEqual(TEXT("三张 21 胜 +100"), BJ.Players[0].Net, 100);
	}

	// 双倍拒绝一：3 张手牌（Hit 后未到 21）再按 D 被拒，注额与行动权不变（BUG-11）
	{
		FMGC_BlackjackState BJ;
		BJ.StartRound(1, 1, 3);
		ForceIds(BJ, {12, 1, 4, 2, 3}); // 发牌序 p0,庄,p0,庄 → p0=K+5=15、庄=2+3；下一张 4
		TestTrue(TEXT("下注"), BJ.PlaceBet(0, 100));
		TestTrue(TEXT("轮到玩家"), BJ.IsPlayersTurn(0));
		TestTrue(TEXT("要牌到 19"), BJ.Hit(0));
		TestFalse(TEXT("3 张后双倍被拒"), BJ.DoubleDown(0));
		TestEqual(TEXT("注额未变"), BJ.Players[0].Bet, 100);
		TestEqual(TEXT("仍 3 张"), BJ.Players[0].CardIds.Num(), 3);
		TestTrue(TEXT("行动权未丢"), BJ.IsPlayersTurn(0));
	}

	// 双倍拒绝二：bDoubled 已置位时再按 D 被拒（BUG-11）
	{
		FMGC_BlackjackState BJ;
		BJ.StartRound(1, 1, 5);
		ForceIds(BJ, {12, 1, 8, 2}); // p0=K+9=19、庄=2+3
		TestTrue(TEXT("下注"), BJ.PlaceBet(0, 100));
		TestTrue(TEXT("轮到玩家"), BJ.IsPlayersTurn(0));
		BJ.Players[0].bDoubled = true; // 模拟已双倍脏标记，单测第二闸
		TestFalse(TEXT("已双倍再按 D 被拒"), BJ.DoubleDown(0));
		TestEqual(TEXT("注额未翻倍"), BJ.Players[0].Bet, 100);
		TestEqual(TEXT("未补牌"), BJ.Players[0].CardIds.Num(), 2);
	}

	// 多人轮转（BUG-11）：未下注席位与 BLACKJACK 席位被跳过，庄家补牌爆牌全员按各自结果结算
	{
		FMGC_BlackjackState BJ;
		BJ.StartRound(3, 2, 77);
		ForceIds(BJ, {12, 0, 2, 8, 25, 5, 6, 7});
		// 发牌序 [p0, p2, 庄, p0, p2, 庄]（p1 未下注跳过）→ p0=K+9=19、p2=A+K=BJ、庄=3+6；庄补 7、8 → 24 爆
		TestTrue(TEXT("p0 下注"), BJ.PlaceBet(0, 100));
		TestTrue(TEXT("p2 下注并凑齐发牌"), BJ.PlaceBet(2, 100));
		TestEqual(TEXT("进入行动"), BJ.Phase, EMGC_BJPhase::PlayerTurns);
		TestEqual(TEXT("p1 未发牌"), BJ.Players[1].CardIds.Num(), 0);
		TestTrue(TEXT("p2 是 BLACKJACK"), BJ.Players[2].bBlackjack);
		TestTrue(TEXT("轮到 p0（跳过未下注的 p1 与 BJ 的 p2）"), BJ.IsPlayersTurn(0));
		TestTrue(TEXT("p0 停牌后 p1/p2 全跳过直达庄家"), BJ.Stand(0));
		TestEqual(TEXT("p1 未下注 Net 0"), BJ.Players[1].Net, 0);
		TestEqual(TEXT("p0 胜庄爆 +100"), BJ.Players[0].Net, 100);
		TestEqual(TEXT("p2 BLACKJACK +150"), BJ.Players[2].Net, 150);
	}

	return true;
}

// ---------------- 21点：流程（下注 → 发牌 → 行动 → 庄家 S17） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_BJFlowTest,
	"MiniGameCollection.Cards.BJ.Flow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_BJFlowTest::RunTest(const FString& Parameters)
{
	FMGC_BlackjackState BJ;
	BJ.StartRound(1, 1, 99);
	TestEqual(TEXT("下注阶段"), BJ.Phase, EMGC_BJPhase::Betting);
	TestFalse(TEXT("低于底注被拒"), BJ.PlaceBet(0, 10));
	TestTrue(TEXT("下注 100"), BJ.PlaceBet(0, 100));
	TestFalse(TEXT("重复下注被拒"), BJ.PlaceBet(0, 100));
	TestEqual(TEXT("发牌完成进入行动"), BJ.Phase, EMGC_BJPhase::PlayerTurns);
	TestEqual(TEXT("玩家 2 张"), BJ.Players[0].CardIds.Num(), 2);
	TestEqual(TEXT("庄家 2 张"), BJ.DealerIds.Num(), 2);

	if (BJ.Players[0].bBlackjack)
	{
		// 玩家 BJ：跳过行动直接进庄家/结算
		TestTrue(TEXT("BJ 跳过行动"), BJ.ActivePlayer == INDEX_NONE);
	}
	else
	{
		TestTrue(TEXT("轮到玩家"), BJ.IsPlayersTurn(0));
		TestTrue(TEXT("要牌"), BJ.Hit(0));
		TestTrue(TEXT("停牌"), BJ.Stand(0));
	}

	TestTrue(TEXT("一局终了"), BJ.Phase == EMGC_BJPhase::Over);

	// 庄家补牌合规：若玩家未爆，庄家（含补牌）>= 17（S17）
	if (!BJ.Players[0].bBust && !BJ.Players[0].bBlackjack)
	{
		bool bSoft = false;
		const int32 DealerValue = FMGC_BlackjackState::HandValue(CardsOf(BJ.DealerIds, BJ.Deck), bSoft);
		TestTrue(TEXT("庄家 >= 17"), DealerValue >= 17);
	}

	// 双倍：金额翻倍且只补一张
	{
		FMGC_BlackjackState BJ2;
		BJ2.StartRound(1, 1, 5);
		BJ2.PlaceBet(0, 50);
		if (!BJ2.Players[0].bBlackjack && BJ2.Phase == EMGC_BJPhase::PlayerTurns)
		{
			const int32 BetBefore = BJ2.Players[0].Bet;
			TestTrue(TEXT("双倍"), BJ2.DoubleDown(0));
			TestEqual(TEXT("注翻倍"), BJ2.Players[0].Bet, BetBefore * 2);
			TestEqual(TEXT("双倍后 3 张"), BJ2.Players[0].CardIds.Num(), 3);
			TestTrue(TEXT("双倍后停"), BJ2.Phase == EMGC_BJPhase::Over || BJ2.ActivePlayer == INDEX_NONE);
		}
	}

	return true;
}

// ---------------- 21点：断线兜底（SkipBettor / ForceStand） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_BJDisconnectTest,
	"MiniGameCollection.Cards.BJ.Disconnect",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_BJDisconnectTest::RunTest(const FString& Parameters)
{
	// 受控牌序注入（友元访问 ShuffledIds），保证发牌确定
	auto ForceIds = [](FMGC_BlackjackState& BJ, const TArray<int32>& OrderedIds)
	{
		for (int32 Index = 0; Index < OrderedIds.Num(); ++Index)
		{
			const int32 Slot = BJ.ShuffledIds.Find(OrderedIds[Index]);
			BJ.ShuffledIds.Swap(Index, Slot);
		}
	};

	// 下注期断线：跳过未下注席位仍能凑齐人数发牌（BUG-1 规则层）
	{
		FMGC_BlackjackState BJ;
		BJ.StartRound(2, 2, 42);
		ForceIds(BJ, {12, 4, 1, 8, 17, 2}); // p0=K+9=19、p1=5+5=10、庄=2+3
		TestTrue(TEXT("p0 下注"), BJ.PlaceBet(0, 100));
		TestEqual(TEXT("仍处下注阶段"), BJ.Phase, EMGC_BJPhase::Betting);
		TestTrue(TEXT("跳过未下注的断线席位"), BJ.SkipBettor(1));
		TestEqual(TEXT("凑齐人数即发牌"), BJ.Phase, EMGC_BJPhase::PlayerTurns);
		TestEqual(TEXT("断线席位未发牌"), BJ.Players[1].CardIds.Num(), 0);
		TestEqual(TEXT("断线席位未注"), BJ.Players[1].Bet, 0);
		TestTrue(TEXT("断线席位视作已完成"), BJ.Players[1].bDone);
		TestTrue(TEXT("轮到在席玩家"), BJ.IsPlayersTurn(0));

		// 断线席位被轮转跳过：p0 停牌后无人可动直达庄家/结算
		TestTrue(TEXT("p0 停牌"), BJ.Stand(0));
		TestTrue(TEXT("一局终了"), BJ.Phase == EMGC_BJPhase::Over);
	}

	// 已下注席位不可再 Skip（防重复计数）
	{
		FMGC_BlackjackState BJ;
		BJ.StartRound(1, 1, 42);
		TestTrue(TEXT("p0 下注"), BJ.PlaceBet(0, 100));
		TestFalse(TEXT("已下注席位跳过被拒"), BJ.SkipBettor(0));
	}

	// 行动期断线（恰为其回合）：ForceStand 强制停牌并推进到庄家/结算（BUG-1 规则层）
	{
		FMGC_BlackjackState BJ;
		BJ.StartRound(1, 1, 42);
		ForceIds(BJ, {12, 1, 8, 2}); // p0=K+9=19、庄=2+3
		TestTrue(TEXT("下注发牌"), BJ.PlaceBet(0, 100));
		TestTrue(TEXT("轮到 p0"), BJ.IsPlayersTurn(0));
		TestTrue(TEXT("ForceStand 成功"), BJ.ForceStand(0));
		TestTrue(TEXT("p0 视作停牌"), BJ.Players[0].bDone);
		TestTrue(TEXT("推进到庄家/结算"), BJ.Phase == EMGC_BJPhase::Dealer || BJ.Phase == EMGC_BJPhase::Over);
	}

	// 行动期断线（非其回合）：仅预标记，不推进；轮到时被跳过
	{
		FMGC_BlackjackState BJ;
		BJ.StartRound(2, 2, 42);
		ForceIds(BJ, {12, 4, 1, 8, 17, 2}); // p0=19、p1=10、庄=5
		TestTrue(TEXT("p0 下注"), BJ.PlaceBet(0, 100));
		TestTrue(TEXT("p1 下注"), BJ.PlaceBet(1, 100));
		TestTrue(TEXT("轮到 p0"), BJ.IsPlayersTurn(0));
		TestTrue(TEXT("ForceStand 非行动者仅标记"), BJ.ForceStand(1));
		TestTrue(TEXT("p1 已标记"), BJ.Players[1].bDone);
		TestEqual(TEXT("行动权仍在 p0"), BJ.ActivePlayer, 0);
		TestTrue(TEXT("p0 停牌后跳过 p1 直达结算"), BJ.Stand(0));
		TestEqual(TEXT("一局终了"), BJ.Phase, EMGC_BJPhase::Over);
	}

	// 非法入口：非下注阶段 SkipBettor / 非行动阶段 ForceStand 拒绝
	{
		FMGC_BlackjackState BJ;
		BJ.StartRound(1, 1, 42);
		TestFalse(TEXT("未开局 ForceStand 拒绝"), BJ.ForceStand(0));
	}
	{
		FMGC_BlackjackState BJ;
		BJ.StartRound(1, 1, 42);
		TestTrue(TEXT("p0 下注发牌"), BJ.PlaceBet(0, 100));
		TestFalse(TEXT("发牌后 SkipBettor 拒绝"), BJ.SkipBettor(0));
	}

	return true;
}

// ---------------- 扑克牌高亮与选中状态重置 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_CardActorHighlightStateTest,
	"MiniGameCollection.Cards.ActorStateReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_CardActorHighlightStateTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("CardTestWorld"));
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	FActorSpawnParameters Params;
	AMGC_PlayingCardActor* CardActor = World->SpawnActor<AMGC_PlayingCardActor>(AMGC_PlayingCardActor::StaticClass(), Params);
	if (!TestNotNull(TEXT("CardActor spawned"), CardActor))
	{
		World->DestroyWorld(false);
		return false;
	}

	FMGC_PlayingCard Card;
	Card.Suit = EMGC_CardSuit::Spades;
	Card.Rank = EMGC_CardRank::Ace;
	CardActor->InitCard(0, Card);

	TestFalse(TEXT("初始未选中"), CardActor->IsSelected());
	TestFalse(TEXT("初始未高亮"), CardActor->IsHighlighted());

	// 高亮并取消
	CardActor->SetHighlight(true);
	TestTrue(TEXT("高亮激活"), CardActor->IsHighlighted());
	CardActor->SetHighlight(false);
	TestFalse(TEXT("高亮取消恢复正常"), CardActor->IsHighlighted());

	// 选中
	CardActor->SetSelected(true);
	TestTrue(TEXT("选中激活"), CardActor->IsSelected());
	CardActor->SetSelected(false);
	TestFalse(TEXT("选中取消恢复正常"), CardActor->IsSelected());

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
