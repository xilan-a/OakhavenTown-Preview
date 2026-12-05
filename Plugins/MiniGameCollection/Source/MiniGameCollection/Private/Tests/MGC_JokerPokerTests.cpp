// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Types/MGC_CardTypes.h"
#include "Types/MGC_JPTypes.h"
#include "Solvers/MGC_JPRules.h"

namespace
{
	FMGC_PlayingCard C(EMGC_CardSuit Suit, EMGC_CardRank Rank)
	{
		FMGC_PlayingCard Card;
		Card.Suit = Suit;
		Card.Rank = Rank;
		return Card;
	}

	/** 快速拼手牌：MakeHand({C(Suit, Rank), C(Suit, Rank), ...}) */
	TArray<FMGC_PlayingCard> MakeHand(std::initializer_list<FMGC_PlayingCard> Cards)
	{
		TArray<FMGC_PlayingCard> Result;
		for (const FMGC_PlayingCard& Card : Cards)
		{
			Result.Add(Card);
		}
		return Result;
	}

	/** 9 级星球全 0（可选把 Pair 抬到指定级） */
	TArray<int32> MakePlanetLevels(int32 PairLevel = 0)
	{
		TArray<int32> Levels;
		Levels.Init(0, 9);
		Levels[static_cast<int32>(EMGC_PokerHandType::Pair)] = PairLevel;
		return Levels;
	}

	/** 小参数流程配置：目标分/赏金可指定，商店计时取归一下限（0.5s，与 BUG-8 ClampMin 一致）便于 Tick 驱动 */
	FMGC_JPConfig MakeCfg(int32 TargetScore = 20, int32 RewardMoney = 3)
	{
		FMGC_JPConfig Cfg;
		Cfg.HandSize = 8;
		Cfg.HandsPerBlind = 4;
		Cfg.DiscardsPerBlind = 3;
		Cfg.MaxJokerSlots = 5;
		Cfg.ShopSeconds = 0.5f;
		Cfg.ShopOfferCount = 3;
		Cfg.PlanetCost = 3;
		Cfg.InterestDivisor = 5;
		Cfg.InterestCap = 5;
		Cfg.HandsRewardPerLeft = 1;

		FMGC_JPBlindDef Blind;
		Blind.TargetScore = TargetScore;
		Blind.RewardMoney = RewardMoney;
		Cfg.Blinds = {Blind, Blind}; // 两关，第二关后终局

		Cfg.JokerCatalog = FMGC_JPConfig::MakeDefaultConfig().JokerCatalog;
		return Cfg;
	}

	/** 按默认目录取小丑定义（basic=0 blue=1 greedy=2 lusty=3 evensteven=4 oddtodd=5 smiley=6 crazy=7 scholar=8 half=9 mystic=10 blackboard=11） */
	FMGC_JokerDef CatalogJoker(int32 Index)
	{
		return FMGC_JPConfig::MakeDefaultConfig().JokerCatalog[Index];
	}
}

// ---------------- 牌型识别与计分牌提取 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_JPHandTypesTest,
	"MiniGameCollection.JokerPoker.Rules.HandTypes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_JPHandTypesTest::RunTest(const FString& Parameters)
{
	TArray<int32> Scoring;

	// 高牌：只计最大点数一张（A 最大）
	Scoring.Reset();
	TestEqual(TEXT("5 张杂牌为高牌"), FMGC_JPRules::EvaluateHandType(
		MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::King), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Ace),
			C(EMGC_CardSuit::Diamonds, EMGC_CardRank::Three), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Five),
			C(EMGC_CardSuit::Spades, EMGC_CardRank::Seven)}), Scoring), EMGC_PokerHandType::HighCard);
	TestEqual(TEXT("高牌只计 1 张"), Scoring.Num(), 1);
	if (Scoring.Num() == 1)
	{
		TestEqual(TEXT("高牌计最大张 A"), Scoring[0], 1);
	}

	// 不足 5 张的杂牌也是高牌
	Scoring.Reset();
	TestEqual(TEXT("4 张无对为高牌"), FMGC_JPRules::EvaluateHandType(
		MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::King), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Queen),
			C(EMGC_CardSuit::Diamonds, EMGC_CardRank::Three), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Five)}), Scoring), EMGC_PokerHandType::HighCard);
	TestEqual(TEXT("4 张高牌计 1 张"), Scoring.Num(), 1);

	// 对子：♠8♥8♦K♣3 → 计分牌恰为两张 8
	Scoring.Reset();
	TestEqual(TEXT("一对"), FMGC_JPRules::EvaluateHandType(
		MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Eight), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Eight),
			C(EMGC_CardSuit::Diamonds, EMGC_CardRank::King), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Three)}), Scoring), EMGC_PokerHandType::Pair);
	if (TestEqual(TEXT("对子计 2 张"), Scoring.Num(), 2))
	{
		TestTrue(TEXT("计分牌恰为两张 8"), Scoring.Contains(0) && Scoring.Contains(1) && !Scoring.Contains(2) && !Scoring.Contains(3));
	}

	// 两对：计 4 张（不含单张）
	Scoring.Reset();
	TestEqual(TEXT("两对"), FMGC_JPRules::EvaluateHandType(
		MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Eight), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Eight),
			C(EMGC_CardSuit::Diamonds, EMGC_CardRank::King), C(EMGC_CardSuit::Clubs, EMGC_CardRank::King),
			C(EMGC_CardSuit::Spades, EMGC_CardRank::Three)}), Scoring), EMGC_PokerHandType::TwoPair);
	if (TestEqual(TEXT("两对计 4 张"), Scoring.Num(), 4))
	{
		TestTrue(TEXT("两对计 4 张不含单张"), !Scoring.Contains(4));
	}

	// 三条：计 3 张
	Scoring.Reset();
	TestEqual(TEXT("三条"), FMGC_JPRules::EvaluateHandType(
		MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Nine), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Nine),
			C(EMGC_CardSuit::Diamonds, EMGC_CardRank::Nine), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Three),
			C(EMGC_CardSuit::Spades, EMGC_CardRank::Five)}), Scoring), EMGC_PokerHandType::ThreeOfAKind);
	if (TestEqual(TEXT("三条计 3 张"), Scoring.Num(), 3))
	{
		TestTrue(TEXT("三条计分牌为 9 的三张"), Scoring.Contains(0) && Scoring.Contains(1) && Scoring.Contains(2) && !Scoring.Contains(3) && !Scoring.Contains(4));
	}

	// 顺子：A2345（A 作最小张）
	Scoring.Reset();
	TestEqual(TEXT("顺子 A2345"), FMGC_JPRules::EvaluateHandType(
		MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Ace), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Two),
			C(EMGC_CardSuit::Diamonds, EMGC_CardRank::Three), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Four),
			C(EMGC_CardSuit::Spades, EMGC_CardRank::Five)}), Scoring), EMGC_PokerHandType::Straight);
	TestEqual(TEXT("顺子计全部 5 张"), Scoring.Num(), 5);

	// 顺子：10JQKA（A 作最大张）
	Scoring.Reset();
	TestEqual(TEXT("顺子 10JQKA"), FMGC_JPRules::EvaluateHandType(
		MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Ten), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Jack),
			C(EMGC_CardSuit::Diamonds, EMGC_CardRank::Queen), C(EMGC_CardSuit::Clubs, EMGC_CardRank::King),
			C(EMGC_CardSuit::Spades, EMGC_CardRank::Ace)}), Scoring), EMGC_PokerHandType::Straight);
	TestEqual(TEXT("10JQKA 计全部 5 张"), Scoring.Num(), 5);

	// 4 张不成顺（含 A 也不行）
	Scoring.Reset();
	TestEqual(TEXT("4 张连牌不是顺子"), FMGC_JPRules::EvaluateHandType(
		MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Ace), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Two),
			C(EMGC_CardSuit::Diamonds, EMGC_CardRank::Three), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Four)}), Scoring), EMGC_PokerHandType::HighCard);
	if (TestEqual(TEXT("4 张顺子候选计 1 张"), Scoring.Num(), 1))
	{
		TestEqual(TEXT("计最大张 A"), Scoring[0], 0);
	}

	// 同花：计全部 5 张
	Scoring.Reset();
	TestEqual(TEXT("同花"), FMGC_JPRules::EvaluateHandType(
		MakeHand({C(EMGC_CardSuit::Hearts, EMGC_CardRank::Two), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Four),
			C(EMGC_CardSuit::Hearts, EMGC_CardRank::Six), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Eight),
			C(EMGC_CardSuit::Hearts, EMGC_CardRank::Ten)}), Scoring), EMGC_PokerHandType::Flush);
	TestEqual(TEXT("同花计全部 5 张"), Scoring.Num(), 5);

	// 葫芦：3+2 计全部 5 张
	Scoring.Reset();
	TestEqual(TEXT("葫芦"), FMGC_JPRules::EvaluateHandType(
		MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Nine), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Nine),
			C(EMGC_CardSuit::Diamonds, EMGC_CardRank::Nine), C(EMGC_CardSuit::Clubs, EMGC_CardRank::King),
			C(EMGC_CardSuit::Spades, EMGC_CardRank::King)}), Scoring), EMGC_PokerHandType::FullHouse);
	TestEqual(TEXT("葫芦计全部 5 张"), Scoring.Num(), 5);

	// 四条：计 4 张
	Scoring.Reset();
	TestEqual(TEXT("四条"), FMGC_JPRules::EvaluateHandType(
		MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Seven), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Seven),
			C(EMGC_CardSuit::Diamonds, EMGC_CardRank::Seven), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Seven),
			C(EMGC_CardSuit::Spades, EMGC_CardRank::Two)}), Scoring), EMGC_PokerHandType::FourOfAKind);
	if (TestEqual(TEXT("四条计 4 张"), Scoring.Num(), 4))
	{
		TestTrue(TEXT("四条计分牌不含单张"), !Scoring.Contains(4));
	}

	// 同花顺：计全部 5 张
	Scoring.Reset();
	TestEqual(TEXT("同花顺"), FMGC_JPRules::EvaluateHandType(
		MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Five), C(EMGC_CardSuit::Spades, EMGC_CardRank::Six),
			C(EMGC_CardSuit::Spades, EMGC_CardRank::Seven), C(EMGC_CardSuit::Spades, EMGC_CardRank::Eight),
			C(EMGC_CardSuit::Spades, EMGC_CardRank::Nine)}), Scoring), EMGC_PokerHandType::StraightFlush);
	TestEqual(TEXT("同花顺计全部 5 张"), Scoring.Num(), 5);

	return true;
}

// ---------------- 计分管线：筹码/倍率/小丑顺序 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_JPScoringPipelineTest,
	"MiniGameCollection.JokerPoker.Rules.ScoringPipeline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_JPScoringPipelineTest::RunTest(const FString& Parameters)
{
	const TArray<int32> Levels = MakePlanetLevels();

	// 无小丑对 A：基础 10/2，A=11 每张 → (10+11+11)*2 = 64
	{
		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Ace), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Ace)}),
			{}, Levels, 3, nullptr);
		TestEqual(TEXT("对 A 牌型"), B.HandType, EMGC_PokerHandType::Pair);
		TestEqual(TEXT("对 A 基础筹码 10"), B.BaseChips, 10);
		TestEqual(TEXT("对 A 计分牌 2 张"), B.ScoringCardIds.Num(), 2);
		TestEqual(TEXT("对 A 筹码 = 10+11+11"), B.Chips, 32);
		TestEqual(TEXT("对 A 倍率 = 2"), B.Mult, 2.f);
		TestEqual(TEXT("对 A 最终 = 64"), B.FinalScore, 64);
	}

	// 无小丑对 J：人头牌计 10 筹码 → (10+10+10)*2 = 60
	{
		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Jack), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Jack)}),
			{}, Levels, 3, nullptr);
		TestEqual(TEXT("对 J 筹码 = 30"), B.Chips, 30);
		TestEqual(TEXT("对 J 最终 = 60"), B.FinalScore, 60);
	}

	// 无小丑同花：基础 35/4，计全部出牌 → (35+2+4+6+8+10)*4 = 260
	{
		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Hearts, EMGC_CardRank::Two), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Four),
				C(EMGC_CardSuit::Hearts, EMGC_CardRank::Six), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Eight),
				C(EMGC_CardSuit::Hearts, EMGC_CardRank::Ten)}),
			{}, Levels, 3, nullptr);
		TestEqual(TEXT("同花计分牌 5 张"), B.ScoringCardIds.Num(), 5);
		TestEqual(TEXT("同花最终 = 260"), B.FinalScore, 260);
	}

	// 阶段A：笑脸（J/Q/K 计分每张 +5Mult）对 J → Mult = 2+5*2 = 12，(10+20)*12 = 360
	{
		FMGC_JokerDef Smiley = CatalogJoker(6);
		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Jack), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Jack)}),
			{Smiley}, Levels, 3, nullptr);
		TestEqual(TEXT("笑脸对 J 最终 = 360"), B.FinalScore, 360);
		TestTrue(TEXT("笑脸触发槽 0"), B.TriggeredJokerSlotIndices.Contains(0));
	}

	// 阶段A：笑脸对非人头不触发 → (10+9+9)*2 = 56
	{
		FMGC_JokerDef Smiley = CatalogJoker(6);
		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Nine), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Nine)}),
			{Smiley}, Levels, 3, nullptr);
		TestEqual(TEXT("笑脸对 9 最终 = 56"), B.FinalScore, 56);
		TestEqual(TEXT("笑脸未触发"), B.TriggeredJokerSlotIndices.Num(), 0);
	}

	// 阶段A：花色小丑（贪婪：方块计分每张 +3Mult），♦5♥5 → 仅 ♦5 触发
	{
		FMGC_JokerDef Greedy = CatalogJoker(2);
		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Diamonds, EMGC_CardRank::Five), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Five)}),
			{Greedy}, Levels, 3, nullptr);
		TestEqual(TEXT("贪婪触发 1 次"), B.TriggeredJokerSlotIndices.Num(), 1);
		TestEqual(TEXT("贪婪对 ♦5♥5 最终 = (10+5+5)*(2+3) = 100"), B.FinalScore, 100);
	}

	// 阶段A：奇数小丑（奇数托德：奇数计分每张 +31Chips），对 A（A=11 奇）双触发
	{
		FMGC_JokerDef OddTodd = CatalogJoker(5);
		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Ace), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Ace)}),
			{OddTodd}, Levels, 3, nullptr);
		TestEqual(TEXT("奇数托德触发 2 次"), B.TriggeredJokerSlotIndices.Num(), 2);
		TestEqual(TEXT("奇数托德筹码 = 32+31*2"), B.Chips, 94);
		TestEqual(TEXT("奇数托德最终 = 188"), B.FinalScore, 188);
	}

	// 阶段B：OnHandContainsType（疯狂小丑：三条 +12Mult）→ (30+27)*(3+12) = 855
	{
		FMGC_JokerDef Crazy = CatalogJoker(7);
		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Nine), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Nine),
				C(EMGC_CardSuit::Diamonds, EMGC_CardRank::Nine)}),
			{Crazy}, Levels, 3, nullptr);
		TestEqual(TEXT("三条 + 疯狂小丑最终 = 855"), B.FinalScore, 855);
	}

	// 阶段B：OnHandSizeAtMost（半张小丑：≤3 张 +20Mult）；3 张触发、4 张不触发
	{
		FMGC_JokerDef Half = CatalogJoker(9);
		const FMGC_JPScoreBreakdown B3 = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Two), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Three),
				C(EMGC_CardSuit::Hearts, EMGC_CardRank::Four)}),
			{Half}, Levels, 3, nullptr);
		TestEqual(TEXT("3 张触发半张小丑 → (5+4)*(1+20) = 189"), B3.FinalScore, 189);

		const FMGC_JPScoreBreakdown B4 = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Two), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Three),
				C(EMGC_CardSuit::Hearts, EMGC_CardRank::Four), C(EMGC_CardSuit::Diamonds, EMGC_CardRank::Five)}),
			{Half}, Levels, 3, nullptr);
		TestEqual(TEXT("4 张不触发 → (5+5)*1 = 10"), B4.FinalScore, 10);
	}

	// 阶段B：OnZeroDiscardsLeft（神秘峰顶：弃牌用尽 +15Mult）
	{
		FMGC_JokerDef Mystic = CatalogJoker(10);
		const FMGC_JPScoreBreakdown B0 = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Two)}), {Mystic}, Levels, 0, nullptr);
		TestEqual(TEXT("弃牌用尽触发 → (5+2)*(1+15) = 112"), B0.FinalScore, 112);

		const FMGC_JPScoreBreakdown B1 = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Two)}), {Mystic}, Levels, 1, nullptr);
		TestEqual(TEXT("还有弃牌不触发 → 7"), B1.FinalScore, 7);
	}

	// 阶段B顺序敏感：黑板(×3)放加算小丑(+4Mult)之后得分高于放之前（同为全黑高牌 ♠2♣3，筹码 = 5+3 = 8）
	{
		FMGC_JokerDef Basic = CatalogJoker(0);      // Always +4Mult
		FMGC_JokerDef Blackboard = CatalogJoker(11); // 全黑 ×3Mult
		const TArray<FMGC_PlayingCard> Cards = MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Two), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Three)});

		const FMGC_JPScoreBreakdown BAfter = FMGC_JPRules::ScorePlayedHand(Cards, {Basic, Blackboard}, Levels, 3, nullptr);
		TestEqual(TEXT("先加算后乘算：(5+4)*3 倍率 = 15 → 8*15 = 120"), BAfter.FinalScore, 120);

		const FMGC_JPScoreBreakdown BBefore = FMGC_JPRules::ScorePlayedHand(Cards, {Blackboard, Basic}, Levels, 3, nullptr);
		TestEqual(TEXT("先乘算后加算：倍率 = 1*3+4 = 7 → 8*7 = 56"), BBefore.FinalScore, 56);
		TestTrue(TEXT("黑板放加算小丑之后得分更高"), BAfter.FinalScore > BBefore.FinalScore);
	}

	// RoundToInt 收尾：MulMult=1.5 → 7*1.5 = 10.5 → 11（远离零取整）
	{
		FMGC_JokerDef Halfer;
		Halfer.JokerId = TEXT("halfer");
		Halfer.Condition = EMGC_JokerCondition::Always;
		Halfer.MulMult = 1.5f;
		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Two)}), {Halfer}, Levels, 3, nullptr);
		TestEqual(TEXT("10.5 → 11"), B.FinalScore, 11);
	}

	// Boss 禁花色：禁方块，♦A♥A 仍判对子但只有 ♥A 计分 → (10+11)*2 = 42
	{
		FMGC_JPBlindDef BossBlind;
		BossBlind.TargetScore = 99999;
		BossBlind.bBoss = true;
		BossBlind.DisabledSuit = EMGC_CardSuit::Diamonds;

		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Diamonds, EMGC_CardRank::Ace), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Ace)}),
			{}, Levels, 3, &BossBlind);
		TestEqual(TEXT("Boss 禁花色仍判对子"), B.HandType, EMGC_PokerHandType::Pair);
		if (TestEqual(TEXT("计分牌剔除方块后 1 张"), B.ScoringCardIds.Num(), 1))
		{
			TestEqual(TEXT("剩余计分牌为 ♥A"), B.ScoringCardIds[0], 1);
		}
		TestEqual(TEXT("筹码只算 ♥A = 10+11"), B.Chips, 21);
		TestEqual(TEXT("Boss 禁花色最终 = 42"), B.FinalScore, 42);
	}

	return true;
}

// ---------------- 牌型「包含」语义（BUG-3）：葫芦吃对子/三条小丑、两对吃对子小丑 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_JPHandContainmentTest,
	"MiniGameCollection.JokerPoker.Rules.HandContainment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_JPHandContainmentTest::RunTest(const FString& Parameters)
{
	// 直接断言裁决包含表
	using HT = EMGC_PokerHandType;
	TestTrue(TEXT("葫芦包含对子"), FMGC_JPRules::HandTypeContains(HT::FullHouse, HT::Pair));
	TestTrue(TEXT("葫芦包含三条"), FMGC_JPRules::HandTypeContains(HT::FullHouse, HT::ThreeOfAKind));
	TestTrue(TEXT("两对包含对子"), FMGC_JPRules::HandTypeContains(HT::TwoPair, HT::Pair));
	TestTrue(TEXT("三条包含对子"), FMGC_JPRules::HandTypeContains(HT::ThreeOfAKind, HT::Pair));
	TestTrue(TEXT("四条包含对子"), FMGC_JPRules::HandTypeContains(HT::FourOfAKind, HT::Pair));
	TestTrue(TEXT("四条包含三条"), FMGC_JPRules::HandTypeContains(HT::FourOfAKind, HT::ThreeOfAKind));
	TestTrue(TEXT("同花顺包含顺子"), FMGC_JPRules::HandTypeContains(HT::StraightFlush, HT::Straight));
	TestTrue(TEXT("同花顺包含同花"), FMGC_JPRules::HandTypeContains(HT::StraightFlush, HT::Flush));
	TestTrue(TEXT("对子包含对子（同型）"), FMGC_JPRules::HandTypeContains(HT::Pair, HT::Pair));

	TestFalse(TEXT("两对不包含三条"), FMGC_JPRules::HandTypeContains(HT::TwoPair, HT::ThreeOfAKind));
	TestFalse(TEXT("对子不包含三条"), FMGC_JPRules::HandTypeContains(HT::Pair, HT::ThreeOfAKind));
	TestFalse(TEXT("顺子不包含同花"), FMGC_JPRules::HandTypeContains(HT::Straight, HT::Flush));
	TestFalse(TEXT("同花不包含顺子"), FMGC_JPRules::HandTypeContains(HT::Flush, HT::Straight));
	TestFalse(TEXT("高牌不包含对子"), FMGC_JPRules::HandTypeContains(HT::HighCard, HT::Pair));
	TestFalse(TEXT("两对不匹配两对以外"), FMGC_JPRules::HandTypeContains(HT::FullHouse, HT::TwoPair));
	TestFalse(TEXT("四条不匹配葫芦"), FMGC_JPRules::HandTypeContains(HT::FourOfAKind, HT::FullHouse));

	const TArray<int32> Levels = MakePlanetLevels();

	// 葫芦（999KK）同时吃疯狂小丑（三条 +12）与学者小丑（对子 +8）：
	// 筹码 = 40+9+9+9+10+10 = 87，倍率 = 4+12+8 = 24 → 2088
	{
		FMGC_JokerDef Crazy = CatalogJoker(7);
		FMGC_JokerDef Scholar = CatalogJoker(8);
		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Nine), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Nine),
				C(EMGC_CardSuit::Diamonds, EMGC_CardRank::Nine), C(EMGC_CardSuit::Clubs, EMGC_CardRank::King),
				C(EMGC_CardSuit::Spades, EMGC_CardRank::King)}),
			{Crazy, Scholar}, Levels, 3, nullptr);
		TestEqual(TEXT("葫芦 + 疯狂/学者最终 = 2088"), B.FinalScore, 2088);
		TestTrue(TEXT("疯狂小丑触发（槽 0）"), B.TriggeredJokerSlotIndices.Contains(0));
		TestTrue(TEXT("学者小丑触发（槽 1）"), B.TriggeredJokerSlotIndices.Contains(1));
	}

	// 两对（88KK3）吃学者小丑（+8）：筹码 = 20+8+8+10+10 = 56，倍率 = 2+8 = 10 → 560
	{
		FMGC_JokerDef Scholar = CatalogJoker(8);
		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Eight), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Eight),
				C(EMGC_CardSuit::Diamonds, EMGC_CardRank::King), C(EMGC_CardSuit::Clubs, EMGC_CardRank::King),
				C(EMGC_CardSuit::Spades, EMGC_CardRank::Three)}),
			{Scholar}, Levels, 3, nullptr);
		TestEqual(TEXT("两对 + 学者最终 = 560"), B.FinalScore, 560);
		TestEqual(TEXT("学者触发 1 次"), B.TriggeredJokerSlotIndices.Num(), 1);
	}

	// 顺子（A2345）不吃学者（顺子不含对子原子）：(30+11+2+3+4+5)*4 = 220，零触发
	{
		FMGC_JokerDef Scholar = CatalogJoker(8);
		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Ace), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Two),
				C(EMGC_CardSuit::Diamonds, EMGC_CardRank::Three), C(EMGC_CardSuit::Clubs, EMGC_CardRank::Four),
				C(EMGC_CardSuit::Spades, EMGC_CardRank::Five)}),
			{Scholar}, Levels, 3, nullptr);
		TestEqual(TEXT("顺子 + 学者不触发 = 220"), B.FinalScore, 220);
		TestEqual(TEXT("学者未触发"), B.TriggeredJokerSlotIndices.Num(), 0);
	}

	return true;
}

// ---------------- 星球升级抬基础值 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_JPPlanetUpgradeTest,
	"MiniGameCollection.JokerPoker.Rules.PlanetUpgrade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_JPPlanetUpgradeTest::RunTest(const FString& Parameters)
{
	int32 Chips = 0;
	int32 Mult = 0;

	// Pair 0 级 = 10/2，2 级 = 40/4（10+2*15, 2+2*1）
	FMGC_JPRules::GetHandBaseStats(EMGC_PokerHandType::Pair, 0, Chips, Mult);
	TestEqual(TEXT("Pair 0 级筹码"), Chips, 10);
	TestEqual(TEXT("Pair 0 级倍率"), Mult, 2);
	FMGC_JPRules::GetHandBaseStats(EMGC_PokerHandType::Pair, 2, Chips, Mult);
	TestEqual(TEXT("Pair 2 级筹码"), Chips, 40);
	TestEqual(TEXT("Pair 2 级倍率"), Mult, 4);

	// 其余牌型抽查
	FMGC_JPRules::GetHandBaseStats(EMGC_PokerHandType::HighCard, 1, Chips, Mult);
	TestEqual(TEXT("HighCard 1 级筹码"), Chips, 15);
	TestEqual(TEXT("HighCard 1 级倍率"), Mult, 2);
	FMGC_JPRules::GetHandBaseStats(EMGC_PokerHandType::Flush, 1, Chips, Mult);
	TestEqual(TEXT("Flush 1 级筹码"), Chips, 50);
	TestEqual(TEXT("Flush 1 级倍率"), Mult, 6);
	FMGC_JPRules::GetHandBaseStats(EMGC_PokerHandType::FourOfAKind, 1, Chips, Mult);
	TestEqual(TEXT("FourOfAKind 1 级筹码"), Chips, 90);
	TestEqual(TEXT("FourOfAKind 1 级倍率"), Mult, 10);
	FMGC_JPRules::GetHandBaseStats(EMGC_PokerHandType::StraightFlush, 1, Chips, Mult);
	TestEqual(TEXT("StraightFlush 1 级筹码"), Chips, 140);
	TestEqual(TEXT("StraightFlush 1 级倍率"), Mult, 12);

	// 经管线验证：Pair 2 级 → (40+8+8)*4 = 224
	{
		TArray<int32> Levels = MakePlanetLevels();
		Levels[static_cast<int32>(EMGC_PokerHandType::Pair)] = 2;
		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Eight), C(EMGC_CardSuit::Hearts, EMGC_CardRank::Eight)}),
			{}, Levels, 3, nullptr);
		TestEqual(TEXT("管线基础筹码 = 40"), B.BaseChips, 40);
		TestEqual(TEXT("管线基础倍率 = 4"), B.Mult, 4.f);
		TestEqual(TEXT("Pair 2 级最终 = 224"), B.FinalScore, 224);
	}

	return true;
}

// ---------------- 盲注流程：发牌/出牌/弃牌/淘汰 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_JPBlindFlowTest,
	"MiniGameCollection.JokerPoker.Rules.BlindFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_JPBlindFlowTest::RunTest(const FString& Parameters)
{
	// a) 同种子两家牌相同
	{
		FMGC_JPRules JPA;
		FMGC_JPRules JPB;
		JPA.InitMatch(MakeCfg(1), {0, 1}, 4242);
		JPB.InitMatch(MakeCfg(1), {0, 1}, 4242);
		TestEqual(TEXT("同种子席位 0 手牌一致"), JPA.Runs[0].HandCardIds, JPB.Runs[0].HandCardIds);
		TestEqual(TEXT("同种子席位 1 手牌一致"), JPA.Runs[1].HandCardIds, JPB.Runs[1].HandCardIds);
		TestEqual(TEXT("手牌 8 张"), JPA.Runs[0].HandCardIds.Num(), 8);
		TestEqual(TEXT("牌堆 44 张"), JPA.Runs[0].DeckPileCardIds.Num(), 44);
		TestTrue(TEXT("两家手牌互不相同"), JPA.Runs[0].HandCardIds != JPA.Runs[1].HandCardIds);
	}

	// b) 出牌达标过关 → 商店 → 下一关 → 终局
	{
		FMGC_JPRules JP;
		JP.InitMatch(MakeCfg(1), {0}, 7); // 目标 1：任意出牌即达标

		TArray<EMGC_JPPhase> PhaseLog;
		JP.OnPhaseChanged.AddLambda([&PhaseLog](EMGC_JPPhase NewPhase) { PhaseLog.Add(NewPhase); });
		TArray<int32> SettledBlinds;
		JP.OnBlindSettled.AddLambda([&SettledBlinds](int32 BlindIdx) { SettledBlinds.Add(BlindIdx); });

		const int32 CardId = JP.Runs[0].HandCardIds[0];
		TestTrue(TEXT("出牌成功"), JP.PlayHand(0, {CardId}));
		TestTrue(TEXT("达标收手"), JP.Runs[0].bFinishedBlind);
		TestFalse(TEXT("达标未淘汰"), JP.Runs[0].bEliminated);
		TestEqual(TEXT("手牌补满 8 张"), JP.Runs[0].HandCardIds.Num(), 8);
		TestTrue(TEXT("打出牌已离手"), !JP.Runs[0].HandCardIds.Contains(CardId));
		TestEqual(TEXT("牌堆余 43 张"), JP.Runs[0].DeckPileCardIds.Num(), 43);

		// 盲注分与静态管线一致
		const int64 ExpectedScore = FMGC_JPRules::ScorePlayedHand(
			{JP.Deck[CardId]}, {}, JP.Runs[0].PlanetLevels, JP.Runs[0].DiscardsLeft, JP.GetCurrentBlindDef()).FinalScore;
		TestEqual(TEXT("盲注分 = 管线分"), JP.Runs[0].BlindScore, ExpectedScore);

		TestFalse(TEXT("收手后再出被拒"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));

		// Tick → 结算进商店：Money = 赏金 3 + 剩余出牌 3*1 + 利息 0
		JP.Tick(0.1f);
		TestEqual(TEXT("进入商店"), JP.Phase, EMGC_JPPhase::Shop);
		TestEqual(TEXT("商店 3 个货槽"), JP.Runs[0].ShopOffers.Num(), 3);
		TestEqual(TEXT("过关发钱 = 3+3"), JP.Runs[0].Money, 6);
		TestEqual(TEXT("盲注结算事件 1 次"), SettledBlinds.Num(), 1);
		if (TestEqual(TEXT("结算事件数 1"), SettledBlinds.Num(), 1))
		{
			TestEqual(TEXT("结算下标 0"), SettledBlinds[0], 0);
		}
		TestEqual(TEXT("存活计数未计"), JP.Runs[0].BlindsSurvived, 0);

		// 商店计时归零（0.5s）→ 第 2 关
		JP.Tick(1.f);
		TestEqual(TEXT("进入第 2 关"), JP.Phase, EMGC_JPPhase::PlayingBlind);
		TestEqual(TEXT("盲注下标 1"), JP.BlindIndex, 1);
		TestEqual(TEXT("通过第 1 关 +1"), JP.Runs[0].BlindsSurvived, 1);
		TestEqual(TEXT("出牌次数重置"), JP.Runs[0].HandsLeft, 4);
		TestEqual(TEXT("弃牌次数重置"), JP.Runs[0].DiscardsLeft, 3);
		TestEqual(TEXT("盲注分清零"), JP.Runs[0].BlindScore, INT64_C(0));
		TestEqual(TEXT("重发满手牌"), JP.Runs[0].HandCardIds.Num(), 8);
		TestEqual(TEXT("商店货架清空"), JP.Runs[0].ShopOffers.Num(), 0);

		// 最后一关达标 → 终局
		TestTrue(TEXT("第 2 关出牌"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));
		JP.Tick(0.1f);
		TestTrue(TEXT("比赛结束"), JP.bMatchOver);
		TestEqual(TEXT("MatchEnd 阶段"), JP.Phase, EMGC_JPPhase::MatchEnd);

		// 阶段事件序：Shop → PlayingBlind → MatchEnd
		if (TestEqual(TEXT("阶段事件 3 次"), PhaseLog.Num(), 3))
		{
			TestEqual(TEXT("阶段 1 进商店"), PhaseLog[0], EMGC_JPPhase::Shop);
			TestEqual(TEXT("阶段 2 回打盲注"), PhaseLog[1], EMGC_JPPhase::PlayingBlind);
			TestEqual(TEXT("阶段 3 终局"), PhaseLog[2], EMGC_JPPhase::MatchEnd);
		}
	}

	// c) 弃牌：不耗出牌次数、不计分、补满手牌、次数耗尽被拒
	{
		FMGC_JPRules JP;
		JP.InitMatch(MakeCfg(1), {0}, 9);

		const int32 DiscardId = JP.Runs[0].HandCardIds[0];
		TestTrue(TEXT("弃 1 张"), JP.DiscardHand(0, {DiscardId}));
		TestEqual(TEXT("弃牌不耗出牌次数"), JP.Runs[0].HandsLeft, 4);
		TestEqual(TEXT("弃牌次数 -1"), JP.Runs[0].DiscardsLeft, 2);
		TestEqual(TEXT("弃牌不计分"), JP.Runs[0].BlindScore, INT64_C(0));
		TestEqual(TEXT("手牌补满 8 张"), JP.Runs[0].HandCardIds.Num(), 8);
		TestTrue(TEXT("弃牌已离手"), !JP.Runs[0].HandCardIds.Contains(DiscardId));

		// 一次性弃 3 张（弃牌次数按动作计：3 次机会已用 2 次）
		TestTrue(TEXT("弃 3 张"), JP.DiscardHand(0, {JP.Runs[0].HandCardIds[0], JP.Runs[0].HandCardIds[1], JP.Runs[0].HandCardIds[2]}));
		TestEqual(TEXT("弃牌次数剩 1"), JP.Runs[0].DiscardsLeft, 1);
		TestTrue(TEXT("第 3 次弃牌"), JP.DiscardHand(0, {JP.Runs[0].HandCardIds[0]}));
		TestEqual(TEXT("弃牌次数耗尽"), JP.Runs[0].DiscardsLeft, 0);
		TestFalse(TEXT("无弃牌次数被拒"), JP.DiscardHand(0, {JP.Runs[0].HandCardIds[0]}));
		TestEqual(TEXT("手牌仍 8 张"), JP.Runs[0].HandCardIds.Num(), 8);

		// 出牌守卫：空牌 / 重复 id / 非手牌
		TestFalse(TEXT("空出牌被拒"), JP.PlayHand(0, {}));
		TestFalse(TEXT("重复 id 被拒"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0], JP.Runs[0].HandCardIds[0]}));
		TestFalse(TEXT("非手牌被拒"), JP.PlayHand(0, {99}));
		TestFalse(TEXT("6 张被拒"), JP.PlayHand(0, {0, 1, 2, 3, 4, 5}));
	}

	// d) 出牌耗尽未达标 → 淘汰（单张最高 16 分，目标 1000 必不可达）
	{
		FMGC_JPRules JP;
		JP.InitMatch(MakeCfg(1000), {0}, 11);
		TestTrue(TEXT("第 1 手"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));
		TestFalse(TEXT("未达标未收手"), JP.Runs[0].bFinishedBlind);
		TestFalse(TEXT("未达标未淘汰"), JP.Runs[0].bEliminated);
		TestTrue(TEXT("第 2 手"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));
		TestTrue(TEXT("第 3 手"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));
		TestTrue(TEXT("第 4 手"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));
		TestTrue(TEXT("出牌耗尽被淘汰"), JP.Runs[0].bEliminated);
		TestTrue(TEXT("淘汰同时收手"), JP.Runs[0].bFinishedBlind);
		TestFalse(TEXT("淘汰后出牌被拒"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));
		TestFalse(TEXT("淘汰后弃牌被拒"), JP.DiscardHand(0, {JP.Runs[0].HandCardIds[0]}));

		// 全员出局：Tick 空转结算直至终局，淘汰者无赏金
		JP.Tick(0.1f);  // 结算 → 商店
		JP.Tick(1.f);   // 商店计时归零 → 第 2 关
		JP.Tick(0.1f);  // 全员已出局 → 最后一关结算 → 终局
		TestTrue(TEXT("无人存活也终局"), JP.bMatchOver);
		TestEqual(TEXT("淘汰者无赏金"), JP.Runs[0].Money, 0);
	}

	return true;
}

// ---------------- 断线弃权（BUG-1）：断线席位立即出局，其余玩家不被卡死 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_JPForfeitTest,
	"MiniGameCollection.JokerPoker.Rules.ForfeitSeat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_JPForfeitTest::RunTest(const FString& Parameters)
{
	// a) 打盲注期间弃权：双标记立即生效、幂等、存活玩家可继续（防死锁核心锚点）
	{
		FMGC_JPRules JP;
		JP.InitMatch(MakeCfg(1000), {0, 1}, 31); // 目标 1000 不可达，出牌耗尽必淘汰

		TArray<TArray<int32>> Ranking;
		JP.OnMatchFinished.AddLambda([&Ranking](const TArray<TArray<int32>>& Groups) { Ranking = Groups; });

		JP.ForfeitSeat(1);
		TestTrue(TEXT("弃权即收手"), JP.Runs[1].bFinishedBlind);
		TestTrue(TEXT("弃权即淘汰"), JP.Runs[1].bEliminated);

		JP.ForfeitSeat(1); // 幂等：重复调用无副作用
		TestTrue(TEXT("重复弃权仍收手"), JP.Runs[1].bFinishedBlind);
		TestTrue(TEXT("重复弃权仍淘汰"), JP.Runs[1].bEliminated);

		JP.ForfeitSeat(5); // 局外席位：无效果不崩溃
		TestFalse(TEXT("局外席位弃权无副作用"), JP.Runs[0].bFinishedBlind || JP.Runs[0].bEliminated);

		TestFalse(TEXT("弃权后出牌被拒"), JP.PlayHand(1, {JP.Runs[1].HandCardIds[0]}));
		TestFalse(TEXT("弃权后弃牌被拒"), JP.DiscardHand(1, {JP.Runs[1].HandCardIds[0]}));

		// 存活玩家不受影响：未全员收手不提前结算，席位 0 正常出牌耗尽
		TestTrue(TEXT("席位 0 第 1 手"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));
		TestTrue(TEXT("存活期间不提前结算"), JP.Phase == EMGC_JPPhase::PlayingBlind);
		TestTrue(TEXT("席位 0 第 2 手"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));
		TestTrue(TEXT("席位 0 第 3 手"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));
		TestTrue(TEXT("席位 0 第 4 手"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));
		TestTrue(TEXT("席位 0 耗尽淘汰"), JP.Runs[0].bEliminated);

		// 弃权 + 出牌耗尽 → AllAliveFinished → Tick 链自然结算至终局（不再死锁）
		JP.Tick(0.1f); // 结算 → 商店
		TestEqual(TEXT("断线后进入商店"), JP.Phase, EMGC_JPPhase::Shop);
		TestEqual(TEXT("弃权者无赏金"), JP.Runs[1].Money, 0);
		JP.Tick(1.f);  // 商店计时归零 → 第 2 关
		JP.Tick(0.1f); // 全员已出局 → 最后一关结算 → 终局
		TestTrue(TEXT("弃权后比赛仍能终局"), JP.bMatchOver);
		if (TestEqual(TEXT("终局 2 个名次组"), Ranking.Num(), 2))
		{
			TestEqual(TEXT("存活席位名次靠前"), Ranking[0][0], 0);
			TestTrue(TEXT("弃权者垫底"), Ranking[1].Contains(1));
		}

		// 局外席位弃权已在 a) 开头验证（幂等/无副作用）
	}

	// b) 商店期间弃权：直接淘汰，不干扰他人购物，下一关不出场
	{
		FMGC_JPRules JP;
		JP.InitMatch(MakeCfg(1), {0, 1}, 33);
		JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]});
		JP.PlayHand(1, {JP.Runs[1].HandCardIds[0]});
		JP.Tick(0.1f);
		TestEqual(TEXT("进入商店"), JP.Phase, EMGC_JPPhase::Shop);

		JP.ForfeitSeat(1);
		TestTrue(TEXT("商店弃权即淘汰"), JP.Runs[1].bEliminated);

		JP.Tick(0.05f);
		TestEqual(TEXT("弃权不提前结束商店"), JP.Phase, EMGC_JPPhase::Shop);

		JP.Tick(0.45f); // 商店计时归零（0.5s）→ 第 2 关
		TestEqual(TEXT("回到第 2 关"), JP.Phase, EMGC_JPPhase::PlayingBlind);
		TestEqual(TEXT("弃权者存活数未增"), JP.Runs[1].BlindsSurvived, 0);
		TestFalse(TEXT("弃权者第 2 关不可出牌"), JP.PlayHand(1, {JP.Runs[1].HandCardIds[0]}));
		TestTrue(TEXT("存活者第 2 关可出牌"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));
	}

	return true;
}

// ---------------- 商店经济：发钱/利息/购买 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_JPShopEconomyTest,
	"MiniGameCollection.JokerPoker.Rules.ShopEconomy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_JPShopEconomyTest::RunTest(const FString& Parameters)
{
	// a) 过关发钱 = 赏金 + 剩余出牌奖励 + 利息（封顶）
	{
		FMGC_JPRules JP;
		JP.InitMatch(MakeCfg(1, 100), {0}, 13); // 赏金 100 放大利息差异

		// 第 1 关：出 1 手剩 3 次 → Money = 100 + 3 + 0 = 103
		JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]});
		JP.Tick(0.1f); // 结算 → 商店
		TestEqual(TEXT("第 1 关结算 = 103"), JP.Runs[0].Money, 103);

		// 商店计时归零（0.5s）→ 第 2 关
		JP.Tick(1.f);
		TestEqual(TEXT("回到第 2 关"), JP.Phase, EMGC_JPPhase::PlayingBlind);

		// 第 2 关（最后一关）：利息 = min(103/5=20, 5) = 5（封顶）→ 103+100+3+5 = 211
		JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]});
		JP.Tick(0.1f); // 结算 → 终局
		TestTrue(TEXT("终局"), JP.bMatchOver);
		TestEqual(TEXT("利息封顶后总额 = 211"), JP.Runs[0].Money, 211);
	}

	// b) 买小丑占槽（满 5 槽拒买）、买星球升级生效、余额不足拒买
	{
		FMGC_JPConfig Cfg = MakeCfg(1);
		FMGC_JPRules JP;
		JP.InitMatch(Cfg, {0}, 17);
		FMGC_JPPlayerRun& Run = JP.Runs[0]; // 受控构造（对照 21 点赔付矩阵测试做法）

		const FMGC_JokerDef BasicJoker = CatalogJoker(0); // 价 2
		FMGC_JPShopItem OfferJoker;
		OfferJoker.ItemType = EMGC_JPShopItemType::Joker;
		OfferJoker.Joker = BasicJoker;
		OfferJoker.Cost = BasicJoker.Cost;
		FMGC_JPShopItem OfferPlanet;
		OfferPlanet.ItemType = EMGC_JPShopItemType::Planet;
		OfferPlanet.PlanetHandType = EMGC_PokerHandType::Pair;
		OfferPlanet.Cost = Cfg.PlanetCost;

		Run.Money = 100;
		Run.ShopOffers = {OfferJoker, OfferPlanet};
		TestFalse(TEXT("非商店阶段拒买"), JP.BuyShopItem(0, 0));
		JP.Phase = EMGC_JPPhase::Shop;

		// 买小丑：扣钱、上架、货槽移除
		TestTrue(TEXT("买下小丑"), JP.BuyShopItem(0, 0));
		TestEqual(TEXT("扣小丑价"), Run.Money, 98);
		TestEqual(TEXT("小丑上架 1 张"), Run.Jokers.Num(), 1);
		TestEqual(TEXT("已售槽位移除"), Run.ShopOffers.Num(), 1);

		// 移除语义：原第 2 槽（星球）现为下标 0
		TestTrue(TEXT("OfferIndex 指当前下标"), JP.BuyShopItem(0, 0));
		TestEqual(TEXT("星球升级 1 级"), Run.PlanetLevels[static_cast<int32>(EMGC_PokerHandType::Pair)], 1);
		TestEqual(TEXT("星球不占小丑槽"), Run.Jokers.Num(), 1);
		TestEqual(TEXT("扣星球价"), Run.Money, 95);

		// 再买一次星球 → 2 级
		Run.ShopOffers.Add(OfferPlanet);
		TestTrue(TEXT("再买星球"), JP.BuyShopItem(0, 0));
		TestEqual(TEXT("星球升级 2 级"), Run.PlanetLevels[static_cast<int32>(EMGC_PokerHandType::Pair)], 2);

		// 满槽拒买：小丑架满 5 槽
		Run.Money = 100;
		Run.ShopOffers = {OfferJoker};
		while (Run.Jokers.Num() < Cfg.MaxJokerSlots)
		{
			Run.Jokers.Add(BasicJoker);
		}
		TestFalse(TEXT("满 5 槽拒买"), JP.BuyShopItem(0, 0));
		TestEqual(TEXT("拒买不扣钱"), Run.Money, 100);
		TestEqual(TEXT("拒买不销货"), Run.ShopOffers.Num(), 1);

		// 腾出 1 槽后可买
		Run.Jokers.RemoveAt(4);
		TestTrue(TEXT("腾槽后可买"), JP.BuyShopItem(0, 0));
		TestEqual(TEXT("小丑架回到 5 张"), Run.Jokers.Num(), 5);
		TestEqual(TEXT("扣小丑价 98"), Run.Money, 98);

		// 余额不足拒买
		Run.Money = 1;
		Run.ShopOffers = {OfferJoker};
		TestFalse(TEXT("余额不足拒买"), JP.BuyShopItem(0, 0));
		TestEqual(TEXT("拒买不扣钱 2"), Run.Money, 1);
		TestEqual(TEXT("拒买不销货 2"), Run.ShopOffers.Num(), 1);

		// 槽位无效
		TestFalse(TEXT("越界货槽拒买"), JP.BuyShopItem(0, 99));
	}

	return true;
}

// ---------------- 商店购买身份校验（BUG-2）：下标前移竞态不得买错货 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_JPShopBuyIdentityTest,
	"MiniGameCollection.JokerPoker.Rules.ShopBuyIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_JPShopBuyIdentityTest::RunTest(const FString& Parameters)
{
	FMGC_JPConfig Cfg = MakeCfg(1);
	FMGC_JPRules JP;
	JP.InitMatch(Cfg, {0}, 37);
	FMGC_JPPlayerRun& Run = JP.Runs[0]; // 受控构造（同 ShopEconomy 做法）

	const FMGC_JokerDef BasicJoker = CatalogJoker(0); // 价 2
	FMGC_JPShopItem OfferJoker;
	OfferJoker.ItemType = EMGC_JPShopItemType::Joker;
	OfferJoker.Joker = BasicJoker;
	OfferJoker.Cost = BasicJoker.Cost;
	FMGC_JPShopItem OfferPlanet;
	OfferPlanet.ItemType = EMGC_JPShopItemType::Planet;
	OfferPlanet.PlanetHandType = EMGC_PokerHandType::Pair;
	OfferPlanet.Cost = Cfg.PlanetCost;

	Run.Money = 100;
	Run.ShopOffers = {OfferJoker, OfferPlanet};
	JP.Phase = EMGC_JPPhase::Shop;

	// 身份一致正常成交
	TestTrue(TEXT("身份一致成交"), JP.BuyShopItem(0, 0, &OfferJoker));
	TestEqual(TEXT("扣小丑价"), Run.Money, 98);
	TestEqual(TEXT("小丑上架"), Run.Jokers.Num(), 1);
	TestEqual(TEXT("货槽前移剩 1"), Run.ShopOffers.Num(), 1);

	// 竞态锚点（BUG-2）：购买后原下标 1 前移为 0，携带旧小丑身份的请求必须整单拒绝
	// （修复前：按显示买 B 实得 C，钱照扣）
	TestFalse(TEXT("身份不符拒买（下标前移竞态）"), JP.BuyShopItem(0, 0, &OfferJoker));
	TestEqual(TEXT("拒买不扣钱"), Run.Money, 98);
	TestEqual(TEXT("拒买不销货"), Run.ShopOffers.Num(), 1);
	TestEqual(TEXT("拒买不上架小丑"), Run.Jokers.Num(), 1);

	// 星球身份一致可成交
	TestTrue(TEXT("星球身份一致成交"), JP.BuyShopItem(0, 0, &OfferPlanet));
	TestEqual(TEXT("星球升级 1 级"), Run.PlanetLevels[static_cast<int32>(EMGC_PokerHandType::Pair)], 1);

	// 同货品但价格不符（被篡改请求）拒买
	FMGC_JPShopItem Tampered = OfferPlanet;
	Tampered.Cost = 1;
	Run.ShopOffers = {OfferPlanet};
	Run.Money = 100;
	TestFalse(TEXT("价格不符拒买"), JP.BuyShopItem(0, 0, &Tampered));
	TestEqual(TEXT("篡改请求不扣钱"), Run.Money, 100);
	TestEqual(TEXT("篡改请求不销货"), Run.ShopOffers.Num(), 1);

	// nullptr 身份：服务端内部受信路径不做校验（回归旧行为）
	TestTrue(TEXT("无身份快照仍可成交"), JP.BuyShopItem(0, 0));
	TestEqual(TEXT("星球升级 2 级"), Run.PlanetLevels[static_cast<int32>(EMGC_PokerHandType::Pair)], 2);

	return true;
}

// ---------------- 终局排名 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_JPMatchRankingTest,
	"MiniGameCollection.JokerPoker.Rules.MatchRanking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_JPMatchRankingTest::RunTest(const FString& Parameters)
{
	// a) 两家通关按 TotalScore 排名（受控覆盖总分以便确定性断言）
	{
		FMGC_JPRules JP;
		JP.InitMatch(MakeCfg(1), {0, 1}, 21);

		TArray<TArray<int32>> Ranking;
		int32 FinishCount = 0;
		JP.OnMatchFinished.AddLambda([&Ranking, &FinishCount](const TArray<TArray<int32>>& Groups)
		{
			++FinishCount;
			Ranking = Groups;
		});

		// 第 1 关：两家各出 1 手即达标 → 商店 → 第 2 关
		JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]});
		JP.PlayHand(1, {JP.Runs[1].HandCardIds[0]});
		JP.Tick(0.1f);
		TestEqual(TEXT("进入商店"), JP.Phase, EMGC_JPPhase::Shop);
		JP.Tick(1.f);
		TestEqual(TEXT("进入第 2 关"), JP.Phase, EMGC_JPPhase::PlayingBlind);

		// 第 2 关：两家各出 1 手；覆盖总分（席位 0 高）后结算终局
		JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]});
		JP.PlayHand(1, {JP.Runs[1].HandCardIds[0]});
		JP.Runs[0].TotalScore = 5000;
		JP.Runs[1].TotalScore = 2000;
		JP.Tick(0.1f);

		TestTrue(TEXT("终局"), JP.bMatchOver);
		TestEqual(TEXT("结束事件 1 次"), FinishCount, 1);
		if (TestEqual(TEXT("2 个名次组"), Ranking.Num(), 2))
		{
			TestEqual(TEXT("总分高者第一"), Ranking[0][0], 0);
			TestEqual(TEXT("总分低者第二"), Ranking[1][0], 1);
		}
	}

	// b) 同分并列同组
	{
		FMGC_JPRules JP;
		JP.InitMatch(MakeCfg(1), {0, 1}, 22);

		TArray<TArray<int32>> Ranking;
		JP.OnMatchFinished.AddLambda([&Ranking](const TArray<TArray<int32>>& Groups) { Ranking = Groups; });

		JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]});
		JP.PlayHand(1, {JP.Runs[1].HandCardIds[0]});
		JP.Tick(0.1f); // 结算 → 商店
		JP.Tick(1.f);  // 商店计时归零 → 第 2 关
		JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]});
		JP.PlayHand(1, {JP.Runs[1].HandCardIds[0]});
		JP.Runs[0].TotalScore = 3000;
		JP.Runs[1].TotalScore = 3000;
		JP.Tick(0.1f);

		if (TestEqual(TEXT("同分并列 1 组"), Ranking.Num(), 1))
		{
			TestEqual(TEXT("并列组 2 人"), Ranking[0].Num(), 2);
			TestTrue(TEXT("组内含席位 0 与 1"), Ranking[0].Contains(0) && Ranking[0].Contains(1));
		}
	}

	// c) 淘汰者不进排名前列、不参与结算
	{
		FMGC_JPRules JP;
		JP.InitMatch(MakeCfg(1), {0, 1, 2}, 23);

		TArray<TArray<int32>> Ranking;
		JP.OnMatchFinished.AddLambda([&Ranking](const TArray<TArray<int32>>& Groups) { Ranking = Groups; });

		// 第 1 关：全员出 1 手达标
		JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]});
		JP.PlayHand(1, {JP.Runs[1].HandCardIds[0]});
		JP.PlayHand(2, {JP.Runs[2].HandCardIds[0]});
		JP.Tick(0.1f);
		TestEqual(TEXT("席位 2 过关发钱 = 6"), JP.Runs[2].Money, 6);

		// 受控构造：模拟席位 2 商店期间出局（真实路径为出牌耗尽未达标）
		JP.Runs[2].bEliminated = true;
		JP.Tick(1.f);
		TestEqual(TEXT("进入第 2 关"), JP.BlindIndex, 1);
		TestFalse(TEXT("淘汰者出牌被拒"), JP.PlayHand(2, {JP.Runs[2].HandCardIds[0]}));

		// 存活两家出牌收手；覆盖总分（淘汰者垫底）后结算终局
		TestTrue(TEXT("席位 0 出牌"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));
		TestTrue(TEXT("席位 1 出牌"), JP.PlayHand(1, {JP.Runs[1].HandCardIds[0]}));
		JP.Runs[0].TotalScore = 5000;
		JP.Runs[1].TotalScore = 2000;
		JP.Runs[2].TotalScore = 800;
		const int32 Money2Before = JP.Runs[2].Money;
		JP.Tick(0.1f);

		TestTrue(TEXT("终局"), JP.bMatchOver);
		if (TestEqual(TEXT("3 个名次组"), Ranking.Num(), 3))
		{
			TestEqual(TEXT("席位 0 第一"), Ranking[0][0], 0);
			TestEqual(TEXT("席位 1 第二"), Ranking[1][0], 1);
			TestTrue(TEXT("淘汰者垫底"), Ranking[2].Contains(2));
		}
		TestEqual(TEXT("淘汰者不参与第 2 关结算"), JP.Runs[2].Money, Money2Before);
	}

	// d) 排序键（BUG-7 裁决）：TotalScore 降序 → BlindsSurvived 降序 → SeatIndex 升序
	{
		// 打完两关到「最后一关收手、尚未终局」：终局由调用方在覆盖分数/存活数后自行触发
		auto PlayToLastBlindEnd = [](FMGC_JPRules& Rules, TArray<TArray<int32>>& OutRanking)
		{
			Rules.OnMatchFinished.AddLambda([&OutRanking](const TArray<TArray<int32>>& Groups) { OutRanking = Groups; });
			Rules.PlayHand(0, {Rules.Runs[0].HandCardIds[0]});
			Rules.PlayHand(1, {Rules.Runs[1].HandCardIds[0]});
			Rules.Tick(0.1f); // 结算 → 商店
			Rules.Tick(1.f);  // 商店计时归零 → 第 2 关
			Rules.PlayHand(0, {Rules.Runs[0].HandCardIds[0]});
			Rules.PlayHand(1, {Rules.Runs[1].HandCardIds[0]});
		};

		// d-1 总分优先于存活数：5000 分/存活 1 关 vs 3000 分/存活 3 关 → 按总分
		FMGC_JPRules JP;
		JP.InitMatch(MakeCfg(1), {0, 1}, 24);
		TArray<TArray<int32>> Ranking;
		PlayToLastBlindEnd(JP, Ranking);
		JP.Runs[0].TotalScore = 5000;
		JP.Runs[0].BlindsSurvived = 1;
		JP.Runs[1].TotalScore = 3000;
		JP.Runs[1].BlindsSurvived = 3;
		JP.Tick(0.1f); // → 终局
		TestTrue(TEXT("d-1 终局"), JP.bMatchOver);
		if (TestEqual(TEXT("d-1 总分优先：2 个名次组"), Ranking.Num(), 2))
		{
			TestEqual(TEXT("d-1 总分高者第一（尽管存活少）"), Ranking[0][0], 0);
			TestEqual(TEXT("d-1 总分低者第二"), Ranking[1][0], 1);
		}

		// d-2 同分按存活数：3000/存活 1 vs 3000/存活 3 → 存活多者第一
		FMGC_JPRules JP2;
		JP2.InitMatch(MakeCfg(1), {0, 1}, 25);
		TArray<TArray<int32>> Ranking2;
		PlayToLastBlindEnd(JP2, Ranking2);
		JP2.Runs[0].TotalScore = 3000;
		JP2.Runs[0].BlindsSurvived = 1;
		JP2.Runs[1].TotalScore = 3000;
		JP2.Runs[1].BlindsSurvived = 3;
		JP2.Tick(0.1f);
		TestTrue(TEXT("d-2 终局"), JP2.bMatchOver);
		if (TestEqual(TEXT("d-2 同分比存活：2 个名次组"), Ranking2.Num(), 2))
		{
			TestEqual(TEXT("d-2 存活多者第一"), Ranking2[0][0], 1);
			TestEqual(TEXT("d-2 存活少者第二"), Ranking2[1][0], 0);
		}

		// d-3 总分与存活数全同 → 席位号升序并列一组
		FMGC_JPRules JP3;
		JP3.InitMatch(MakeCfg(1), {0, 1}, 26);
		TArray<TArray<int32>> Ranking3;
		PlayToLastBlindEnd(JP3, Ranking3);
		JP3.Runs[0].TotalScore = 3000;
		JP3.Runs[1].TotalScore = 3000;
		JP3.Tick(0.1f);
		if (TestEqual(TEXT("d-3 全同并列 1 组"), Ranking3.Num(), 1))
		{
			TestEqual(TEXT("d-3 并列组 2 人"), Ranking3[0].Num(), 2);
			TestEqual(TEXT("d-3 并列组内席位升序"), Ranking3[0][0], 0);
		}
	}

	return true;
}

// ---------------- 高牌同值人头牌优先 (K>Q>J>10) 与商店提前就绪回归 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_JPHighCardTieBreakAndShopReadyTest,
	"MiniGameCollection.JokerPoker.Rules.HighCardTieBreakAndShopReady",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_JPHighCardTieBreakAndShopReadyTest::RunTest(const FString& Parameters)
{
	// 1. [10, K] 高牌计分牌应选 K（下标 1），从而正确触发笑脸（人头牌 +5 倍率）小丑
	{
		FMGC_JokerDef Smiley = FMGC_JPConfig::MakeDefaultConfig().JokerCatalog[6]; // smiley: 人头牌 +5 Mult
		const FMGC_JPScoreBreakdown B = FMGC_JPRules::ScorePlayedHand(
			MakeHand({C(EMGC_CardSuit::Spades, EMGC_CardRank::Ten), C(EMGC_CardSuit::Hearts, EMGC_CardRank::King)}),
			{Smiley}, MakePlanetLevels(), 3, nullptr);
		if (TestEqual(TEXT("高牌 1 张计分牌"), B.ScoringCardIds.Num(), 1))
		{
			TestEqual(TEXT("[10, K] 高牌计分牌选 K (下标 1)"), B.ScoringCardIds[0], 1);
		}
		TestEqual(TEXT("K 触发笑脸小丑 1 次"), B.TriggeredJokerSlotIndices.Num(), 1);
		TestEqual(TEXT("(5+10) * (1+5) = 90"), B.FinalScore, 90);
	}

	// 2. 商店阶段 ReadyNextBlind：提前推进至下一关且下一关 bFinishedBlind 正确清零
	{
		FMGC_JPConfig Cfg = MakeCfg(1);
		Cfg.ShopSeconds = 20.f;
		FMGC_JPRules JP;
		JP.InitMatch(Cfg, {0}, 77);
		TestTrue(TEXT("首关出牌达标"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));
		JP.Tick(0.1f);
		TestEqual(TEXT("进入 20s 商店"), JP.Phase, EMGC_JPPhase::Shop);

		TestTrue(TEXT("商店提前就绪成功"), JP.ReadyNextBlind(0));
		JP.Tick(0.05f);
		TestEqual(TEXT("无需等待 20s 即刻进入第 2 关"), JP.Phase, EMGC_JPPhase::PlayingBlind);
		TestEqual(TEXT("盲注推进至下标 1"), JP.BlindIndex, 1);
		TestFalse(TEXT("新盲注 bFinishedBlind 已复位为 false"), JP.Runs[0].bFinishedBlind);
		TestTrue(TEXT("新盲注可正常出牌"), JP.PlayHand(0, {JP.Runs[0].HandCardIds[0]}));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
