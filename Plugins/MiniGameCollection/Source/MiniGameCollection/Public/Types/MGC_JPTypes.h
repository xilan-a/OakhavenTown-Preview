// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Types/MGC_CardTypes.h"
#include "MGC_JPTypes.generated.h"

/**
 * 《小丑扑克 JokerPoker》共享类型（纯 C++ 规则层用）。
 * 52 张国际扑克（MGC_MakeStandard52Deck），出牌 1..5 张计分，Boss 盲注可禁花色。
 */

/** 小丑牌阶段 */
UENUM(BlueprintType)
enum class EMGC_JPPhase : uint8
{
	PlayingBlind UMETA(DisplayName = "打盲注"),
	Shop         UMETA(DisplayName = "商店"),
	MatchEnd     UMETA(DisplayName = "比赛结束")
};

/** 扑克牌型（共 9 种，枚举顺序即基础值表下标与 PlanetLevels 数组下标） */
UENUM(BlueprintType)
enum class EMGC_PokerHandType : uint8
{
	HighCard      UMETA(DisplayName = "高牌"),
	Pair          UMETA(DisplayName = "一对"),
	TwoPair       UMETA(DisplayName = "两对"),
	ThreeOfAKind  UMETA(DisplayName = "三条"),
	Straight      UMETA(DisplayName = "顺子"),
	Flush         UMETA(DisplayName = "同花"),
	FullHouse     UMETA(DisplayName = "葫芦"),
	FourOfAKind   UMETA(DisplayName = "四条"),
	StraightFlush UMETA(DisplayName = "同花顺")
};

/** 小丑触发条件 */
UENUM(BlueprintType)
enum class EMGC_JokerCondition : uint8
{
	Always              UMETA(DisplayName = "总是"),
	OnSuitScored        UMETA(DisplayName = "计分牌花色"),
	OnParityScored      UMETA(DisplayName = "计分牌奇偶"),
	OnFaceCardScored    UMETA(DisplayName = "人头牌计分"),
	OnHandContainsType  UMETA(DisplayName = "牌型匹配"),
	OnHandSizeAtMost    UMETA(DisplayName = "出牌张数上限"),
	OnZeroDiscardsLeft  UMETA(DisplayName = "弃牌用尽"),
	OnAllCardsSameColor UMETA(DisplayName = "全牌同色")
};

/** 商店货品类型 */
UENUM(BlueprintType)
enum class EMGC_JPShopItemType : uint8
{
	Joker  UMETA(DisplayName = "小丑"),
	Planet UMETA(DisplayName = "星球")
};

/** 小丑定义（小丑目录与玩家已购小丑共用） */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_JokerDef
{
	GENERATED_BODY()

	/** 唯一标识（目录键） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	FName JokerId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	FText DisplayName = FText::AsCultureInvariant(TEXT("小丑"));

	/** 商店售价 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 Cost = 4;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	EMGC_JokerCondition Condition = EMGC_JokerCondition::Always;

	/**
	 * 条件参数（按 Condition 解码）：
	 * - OnSuitScored：EMGC_CardSuit 的 int 值（黑桃 0 / 红桃 1 / 梅花 2 / 方块 3）
	 * - OnParityScored：0=偶数 1=奇数（按计分牌 GetBlackjackValue 的奇偶：A=11 奇、J/Q/K=10 偶、2..10 面值）
	 * - OnHandContainsType：EMGC_PokerHandType 的 int 值（「包含」语义，见 FMGC_JPRules::HandTypeContains：
	 *   葫芦吃对子/三条小丑、两对吃对子小丑、同花顺吃顺/花小丑）
	 * - OnHandSizeAtMost：出牌张数上限 N
	 * - OnAllCardsSameColor：0=全黑（黑桃/梅花） 1=全红（红桃/方块）
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 ConditionParam = 0;

	/** 每次触发加算筹码 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 AddChips = 0;

	/** 每次触发加算倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	float AddMult = 0.f;

	/** 每次触发乘算倍率（黑板 ×3 用） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	float MulMult = 1.0f;
};

/** 商店货槽：小丑或星球 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_JPShopItem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	EMGC_JPShopItemType ItemType = EMGC_JPShopItemType::Joker;

	/** ItemType == Joker 时有效 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	FMGC_JokerDef Joker;

	/** ItemType == Planet 时有效（升级对应牌型的基础值） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	EMGC_PokerHandType PlanetHandType = EMGC_PokerHandType::HighCard;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 Cost = 3;
};

/** 单轮盲注定义（Boss 盲注可禁用一种花色） */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_JPBlindDef
{
	GENERATED_BODY()

	/** 达标分数 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	int64 TargetScore = 300;

	/** 过关赏金 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 RewardMoney = 3;

	/** 是否 Boss 盲注 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	bool bBoss = false;

	/**
	 * Boss 盲注禁用花色（None = 不禁用）：该花色牌不作为计分牌、不触发单牌小丑，
	 * 但仍参与牌型识别（先全量判定牌型，再从计分牌中剔除）。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	EMGC_CardSuit DisabledSuit = EMGC_CardSuit::None;
};

/** 《小丑扑克》规则配置 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_JPConfig
{
	GENERATED_BODY()

	/** 每名玩家手牌张数（补牌补到该数） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker", meta = (ClampMin = "1"))
	int32 HandSize = 8;

	/** 每轮盲注可用出牌次数 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker", meta = (ClampMin = "1"))
	int32 HandsPerBlind = 4;

	/** 每轮盲注可用弃牌次数 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker", meta = (ClampMin = "1"))
	int32 DiscardsPerBlind = 3;

	/** 小丑槽位上限 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker", meta = (ClampMin = "1"))
	int32 MaxJokerSlots = 5;

	/** 商店阶段倒计时秒数 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker", meta = (ClampMin = "0.5"))
	float ShopSeconds = 20.f;

	/** 商店货槽数 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker", meta = (ClampMin = "1"))
	int32 ShopOfferCount = 3;

	/** 星球售价 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 PlanetCost = 3;

	/** 利息 = Min(Money / InterestDivisor, InterestCap) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker", meta = (ClampMin = "1"))
	int32 InterestDivisor = 5;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 InterestCap = 5;

	/** 过关时每剩一次出牌次数的奖励钱 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 HandsRewardPerLeft = 1;

	/** 盲注序列（最后一关后终局排名） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	TArray<FMGC_JPBlindDef> Blinds;

	/** 商店随机小丑的来源目录 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|JokerPoker")
	TArray<FMGC_JokerDef> JokerCatalog;

	/** 默认配置：3 关盲注（300/800/2000，末关 Boss 禁方块）+ 12 张小丑目录 */
	static FMGC_JPConfig MakeDefaultConfig()
	{
		FMGC_JPConfig Cfg;

		auto AddBlind = [&Cfg](int64 Target, int32 Reward, bool bBoss, EMGC_CardSuit Disabled)
		{
			FMGC_JPBlindDef Blind;
			Blind.TargetScore = Target;
			Blind.RewardMoney = Reward;
			Blind.bBoss = bBoss;
			Blind.DisabledSuit = Disabled;
			Cfg.Blinds.Add(Blind);
		};
		AddBlind(300, 3, false, EMGC_CardSuit::None);
		AddBlind(800, 4, false, EMGC_CardSuit::None);
		AddBlind(2000, 5, true, EMGC_CardSuit::Diamonds);

		auto AddJoker = [&Cfg](FName Id, const TCHAR* Name, int32 Cost, EMGC_JokerCondition Condition, int32 Param, int32 Chips, float InAddMult, float InMulMult)
		{
			FMGC_JokerDef Joker;
			Joker.JokerId = Id;
			Joker.DisplayName = FText::AsCultureInvariant(Name);
			Joker.Cost = Cost;
			Joker.Condition = Condition;
			Joker.ConditionParam = Param;
			Joker.AddChips = Chips;
			Joker.AddMult = InAddMult;
			Joker.MulMult = InMulMult;
			Cfg.JokerCatalog.Add(Joker);
		};
		//             Id                 名字           价  条件                                          参数                                                   筹码  加算  乘算
		AddJoker(TEXT("basic"),      TEXT("基础小丑"),     2, EMGC_JokerCondition::Always,                  0,                                                     0,  4.f, 1.f);
		AddJoker(TEXT("blue"),       TEXT("蓝小丑"),       3, EMGC_JokerCondition::Always,                  0,                                                    40,  0.f, 1.f);
		AddJoker(TEXT("greedy"),     TEXT("贪婪小丑"),     5, EMGC_JokerCondition::OnSuitScored,            static_cast<int32>(EMGC_CardSuit::Diamonds),           0,  3.f, 1.f);
		AddJoker(TEXT("lusty"),      TEXT("欲望小丑"),     5, EMGC_JokerCondition::OnSuitScored,            static_cast<int32>(EMGC_CardSuit::Hearts),             0,  3.f, 1.f);
		AddJoker(TEXT("evensteven"), TEXT("偶数史蒂夫"),   4, EMGC_JokerCondition::OnParityScored,          0,                                                     0,  4.f, 1.f);
		AddJoker(TEXT("oddtodd"),    TEXT("奇数托德"),     4, EMGC_JokerCondition::OnParityScored,          1,                                                    31,  0.f, 1.f);
		AddJoker(TEXT("smiley"),     TEXT("笑脸"),         4, EMGC_JokerCondition::OnFaceCardScored,        0,                                                     0,  5.f, 1.f);
		AddJoker(TEXT("crazy"),      TEXT("疯狂小丑"),     4, EMGC_JokerCondition::OnHandContainsType,      static_cast<int32>(EMGC_PokerHandType::ThreeOfAKind),  0, 12.f, 1.f);
		AddJoker(TEXT("scholar"),    TEXT("学者小丑"),     4, EMGC_JokerCondition::OnHandContainsType,      static_cast<int32>(EMGC_PokerHandType::Pair),          0,  8.f, 1.f);
		AddJoker(TEXT("half"),       TEXT("半张小丑"),     5, EMGC_JokerCondition::OnHandSizeAtMost,        3,                                                     0, 20.f, 1.f);
		AddJoker(TEXT("mystic"),     TEXT("神秘峰顶"),     5, EMGC_JokerCondition::OnZeroDiscardsLeft,      0,                                                     0, 15.f, 1.f);
		AddJoker(TEXT("blackboard"), TEXT("黑板"),         6, EMGC_JokerCondition::OnAllCardsSameColor,     0,                                                     0,  0.f, 3.f);

		return Cfg;
	}
};

/** 单次出牌的计分明细（表现层高亮用） */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_JPScoreBreakdown
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	EMGC_PokerHandType HandType = EMGC_PokerHandType::HighCard;

	/** 计分牌下标（对应 ScorePlayedHand 的 PlayedCardsLeftToRight 参数下标；表现层结合出牌 id 映射回卡牌） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	TArray<int32> ScoringCardIds;

	/** 牌型基础筹码（含星球等级加成，即管线步骤 2 的初始 Chips） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 BaseChips = 0;

	/** 计分结束时的筹码总值 */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 Chips = 0;

	/** 计分结束时的倍率总值 */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	float Mult = 0.f;

	/** FinalScore = RoundToInt(Chips * Mult) */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 FinalScore = 0;

	/** 触发过的小丑槽位下标（每次触发追加一条，同一小丑可出现多次） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	TArray<int32> TriggeredJokerSlotIndices;

	/**
	 * 出牌卡牌 id（牌桌 Deck 下标，与 PlayedCardsLeftToRight 同序）。
	 * 由 FMGC_JPRules::PlayHand 填充（ScorePlayedHand 是纯函数只见牌面不见 id）；
	 * 表现层用它把 ScoringCardIds（出牌下标）映射回卡牌，驱动计分牌高亮演出。
	 */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	TArray<int32> PlayedCardIds;
};

/** 单个席位的整局运行数据 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_JPPlayerRun
{
	GENERATED_BODY()

	/** MGC 席位号（未入座为 INDEX_NONE） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 SeatIndex = INDEX_NONE;

	/** 手牌卡牌 id（Deck 下标） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	TArray<int32> HandCardIds;

	/** 牌堆剩余卡牌 id（Deck 下标） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	TArray<int32> DeckPileCardIds;

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 HandsLeft = 4;

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 DiscardsLeft = 3;

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 Money = 0;

	/** 已购小丑（按架序，槽位下标即数组下标） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	TArray<FMGC_JokerDef> Jokers;

	/** 星球等级（下标 = EMGC_PokerHandType 的 int 值，长度 9 全 0 起） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	TArray<int32> PlanetLevels = {0, 0, 0, 0, 0, 0, 0, 0, 0};

	/** 本轮盲注累计分 */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int64 BlindScore = 0;

	/** 整局累计分（排名依据） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int64 TotalScore = 0;

	/** 已通过的盲注轮数（进入下一关时对通过上一关者 +1） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 BlindsSurvived = 0;

	/** 出牌次数耗尽未达标 → 淘汰 */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	bool bEliminated = false;

	/** 本轮盲注已收手（达标或淘汰） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	bool bFinishedBlind = false;

	/** 当前商店货架（已售槽位直接移除，OfferIndex 指当前数组下标） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	TArray<FMGC_JPShopItem> ShopOffers;
};

/**
 * 席位公开信息镜像（牌桌 RepPlayers 复制用；不含手牌/小丑/货架等私有信息）。
 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_JPPlayerView
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 SeatIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	bool bEliminated = false;

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	bool bFinishedBlind = false;

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int64 BlindScore = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int64 TotalScore = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 Money = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 HandsLeft = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 DiscardsLeft = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 JokerCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 BlindsSurvived = 0;
};

/**
 * 终局排名分组（Rank 从 1 起，组内并列）。
 * 动态委托 FMGC_OnJPTableMatchFinished 的参数载体：
 * UE 反射不支持嵌套容器（UHT 禁止 TArray<TArray<int32>>），故用结构包一层。
 */
USTRUCT(BlueprintType)
struct MINIGAMECOLLECTION_API FMGC_JPRankGroup
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	int32 Rank = 1;

	/** 本名次组内的席位号（同分并列） */
	UPROPERTY(BlueprintReadOnly, Category = "MGC|JokerPoker")
	TArray<int32> SeatIndices;
};
