// Copyright @Cooker Dev

#pragma once

#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "Math/RandomStream.h"
#include "Types/MGC_JPTypes.h"

/**
 * 《小丑扑克 JokerPoker》纯 C++ 规则层（无 UObject，可无头单测/服务端驱动）。
 *
 * 流程：打盲注（出牌 1..5 张计分 / 弃牌换牌；达标收手或出牌耗尽淘汰）
 * → 商店（倒计时内买小丑/星球）→ 下一轮盲注（整副 52 张重洗重发）→ 最后一关结算后终局排名
 * （TotalScore 降序 → BlindsSurvived 降序 → SeatIndex 升序；总分与存活数完全相同者并列）。
 *
 * 一切随机走 FRandomStream（每席位独立流 Seed + Seat*7919，发牌与商店货架共用），全程可无头复现。
 * Tick 与玩家操作（PlayHand/DiscardHand/BuyShopItem）分离：联网时仅服务器调用；
 * 客户端订阅事件做表现，GameState 负责桥接复制。
 */

/** 阶段变化 */
DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnJPPhaseChanged, EMGC_JPPhase);
/** 一轮盲注结算完成：BlindIndex */
DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnJPBlindSettled, int32);
/** 比赛结束：排名分组，[0] 为第一名（可并列），组内为席位号 SeatIndex */
DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnJPMatchFinished, const TArray<TArray<int32>>&);

struct MINIGAMECOLLECTION_API FMGC_JPRules
{
	// ---------------- 状态 ----------------

	FMGC_JPConfig Config;
	TArray<FMGC_JPPlayerRun> Runs;
	EMGC_JPPhase Phase = EMGC_JPPhase::PlayingBlind;
	int32 BlindIndex = 0;
	/** 商店阶段剩余秒数（其他阶段为 0） */
	float PhaseTimeRemaining = 0.f;
	bool bMatchOver = false;

	/** 52 张共享 id→牌面映射（id = 数组下标），各玩家仅持有各自的洗牌序 */
	TArray<FMGC_PlayingCard> Deck;

	/**
	 * 最近一次成功 PlayHand 的算分明细（含出牌 id；网络层据此经该席位 PS 的 OwnerOnly
	 * 通道下发，客户端 OnRep 驱动算分演出）。InitMatch 清空；弃牌/购买不写。
	 */
	FMGC_JPScoreBreakdown LastBreakdown;

	// ---------------- 事件（表现层与未来网络层订阅；均为 C++ 多播） ----------------

	FMGC_OnJPPhaseChanged OnPhaseChanged;
	FMGC_OnJPBlindSettled OnBlindSettled;
	FMGC_OnJPMatchFinished OnMatchFinished;

	// ---------------- 生命周期 ----------------

	/**
	 * 初始化一局比赛。
	 * @param InConfig      规则配置（Blinds 为空时用 FMGC_JPConfig::MakeDefaultConfig 补全）
	 * @param SeatedPlayers 参赛席位号（MGC SeatIndex）
	 * @param Seed          随机种子（每席位独立流 Seed + Seat*7919；固定种子即可复现）
	 */
	void InitMatch(const FMGC_JPConfig& InConfig, const TArray<int32>& SeatedPlayers, int32 Seed);

	/** 主循环：仅服务器/房主每帧调用（仅商店阶段倒计时；全员收手即结算） */
	void Tick(float DeltaTime);

	// ---------------- 玩家操作 ----------------

	/**
	 * 出牌计分（1..5 张，均在手且不重复）：
	 * 用 ScorePlayedHand 计分累计 BlindScore/TotalScore，HandsLeft--，
	 * 打出牌移除并从牌堆补满手牌；达标收手，出牌耗尽未达标淘汰。
	 */
	bool PlayHand(int32 Seat, const TArray<int32>& CardIds);

	/** 弃牌换牌（1..5 张，不耗出牌次数；弃牌后补满手牌，不计分） */
	bool DiscardHand(int32 Seat, const TArray<int32>& CardIds);

	/**
	 * 商店购买：OfferIndex 指当前 ShopOffers 数组下标（购买成功后该槽移除，后续下标前移）。
	 * ExpectedItem 为请求方看到的货品身份快照：OfferIndex 处货品与身份不符
	 * （类型 / 小丑 JokerId / 星球牌型 / 价格任一不一致）时拒绝成交，防下标前移竞态买错货；
	 * 传 nullptr 跳过身份校验（仅限服务端内部受信调用）。
	 */
	bool BuyShopItem(int32 Seat, int32 OfferIndex, const FMGC_JPShopItem* ExpectedItem = nullptr);

	/**
	 * 商店阶段提前准备下一关（仅商店阶段且未淘汰席位有效）：
	 * 标记该席位已完成商店选购；当所有存活玩家均准备完毕时，Tick 立即开启下一轮盲注。
	 */
	bool ReadyNextBlind(int32 Seat);

	/**
	 * 断线弃权（仅服务端调用）：未淘汰且未收手的席位立即 bEliminated = bFinishedBlind = true。
	 * 若因此全员收手，由既有 Tick 链自然结算（防断线玩家卡死全场）。
	 * 幂等：已淘汰 / 已收手 / 不在局中的席位调用无效果。
	 */
	void ForfeitSeat(int32 Seat);

	// ---------------- 查询 ----------------

	const FMGC_JPPlayerRun* FindRun(int32 Seat) const;

	/** 当前盲注目标分（无盲注返回 0） */
	int64 GetCurrentBlindTarget() const;

	const FMGC_JPBlindDef* GetCurrentBlindDef() const;

	bool IsAlive(int32 Seat) const;

	// ---------------- 规则原语（静态，便于单测） ----------------

	/**
	 * 牌型判定与计分牌提取（OutScoringIndices 为 Cards 参数下标）。
	 * 规则：五条不存在；A 可作顺子最大张（10JQKA）也可作最小张（A2345）；
	 * 不足 5 张时顺子/同花不可能成立；HighCard 只计最大点数一张（A 最大）。
	 */
	static EMGC_PokerHandType EvaluateHandType(const TArray<FMGC_PlayingCard>& Cards, TArray<int32>& OutScoringIndices);

	/**
	 * 牌型「包含」判定：出牌牌型 Actual 是否包含条件要求的 Required（OnHandContainsType 用）。
	 * 裁决包含表：
	 * - Pair 被 TwoPair / ThreeOfAKind / FullHouse / FourOfAKind 包含（对子视角）；
	 * - ThreeOfAKind 被 FullHouse / FourOfAKind 包含；
	 * - Straight / Flush 被 StraightFlush 包含；
	 * - HighCard / TwoPair / FullHouse / FourOfAKind / StraightFlush 作为 Required 时只与同型匹配；
	 *   （HighCard 被所有 5 张牌型包含不另算）
	 */
	static bool HandTypeContains(EMGC_PokerHandType Actual, EMGC_PokerHandType Required);

	/** 牌型基础值：公式 = 基础 + PlanetLevel * 每级星球加成 */
	static void GetHandBaseStats(EMGC_PokerHandType Type, int32 PlanetLevel, int32& OutBaseChips, int32& OutBaseMult);

	/**
	 * 核心算分管线，严格按序：
	 * 1) EvaluateHandType 得类型与计分牌（Boss 禁花色 → 先全量判定牌型，再从计分牌剔除该花色）；
	 * 2) GetHandBaseStats 得初始 Chips/Mult；
	 * 3) 阶段A：按出牌从左到右遍历每张计分牌：Chips += 该牌点数筹码（GetBlackjackValue：A=11、J/Q/K=10、
	 *    2..10 面值），随后按小丑架从左到右触发单牌条件小丑（OnSuitScored/OnParityScored/OnFaceCardScored）；
	 * 4) 阶段B：按架序触发全局小丑（Always/OnHandContainsType/OnHandSizeAtMost/OnZeroDiscardsLeft/
	 *    OnAllCardsSameColor）：AddMult 加算、MulMult 乘算按序即时生效（黑板 ×3 放加算小丑之后才吃满）；
	 * 5) FinalScore = RoundToInt(Chips * Mult)。
	 */
	static FMGC_JPScoreBreakdown ScorePlayedHand(const TArray<FMGC_PlayingCard>& PlayedCardsLeftToRight, const TArray<FMGC_JokerDef>& Jokers, const TArray<int32>& PlanetLevels, int32 DiscardsLeft, const FMGC_JPBlindDef* BlindDef);

private:
	/** 与 Runs 平行的每席位随机流（发牌/商店货架共用） */
	TArray<FRandomStream> SeatRngs;

	int32 IndexOfRun(int32 Seat) const;
	bool AllAliveFinished() const;
	void SettleBlind();
	void StartNextBlind();
	void FinishMatch();
	void SetPhase(EMGC_JPPhase NewPhase);
	void ShuffleAndDeal(FMGC_JPPlayerRun& Run, FRandomStream& SeatRng);
	void DrawUpToHandSize(FMGC_JPPlayerRun& Run);
	void GenerateShopOffers(FMGC_JPPlayerRun& Run, FRandomStream& SeatRng);
};
