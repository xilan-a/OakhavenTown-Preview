// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Types/MGC_CardTypes.h"
#include "Types/MGC_BlackjackTypes.h"

/**
 * 21点纯 C++ 规则引擎（无 UObject，可无头单测）。
 * 流程：全员下注 → 各发 2 张（明）+ 庄家 1 明 1 暗 → 依次要牌(H)/停牌(S)/双倍(D)
 * → 庄家揭暗牌并按 S17 补牌（<17 必须要牌，软 17 停）→ 结算：
 * BLACKJACK（首两张 21，未双倍）3:2、胜 1:1、平 0、爆/负 -1:1；庄家 BLACKJACK 全场（除 BJ 平）即负。
 * 单副牌每轮重洗；引擎不感知席位，回合推进由调用方驱动。
 */
struct MINIGAMECOLLECTION_API FMGC_BlackjackState
{
	// ---------------- 状态 ----------------

	TArray<FMGC_PlayingCard> Deck;
	int32 NextCard = 0;

	int32 NumPlayers = 0;
	TArray<FMGC_BJPlayerView> Players;

	/** 庄家手牌（引擎全量；暗牌是否公开由 bDealerRevealed 控制，表现层据此渲染） */
	TArray<int32> DealerIds;
	bool bDealerRevealed = false;

	EMGC_BJPhase Phase = EMGC_BJPhase::Betting;
	int32 ActivePlayer = INDEX_NONE;

	/** 需要下注的人数（=入座人数），全部下注后自动发牌 */
	int32 ExpectedBettors = 0;
	int32 PlacedBettors = 0;

	int32 MinBet = 50;

	// ---------------- 构建 ----------------

	void StartRound(int32 InNumPlayers, int32 InExpectedBettors, int32 Seed);

	// ---------------- 下注 ----------------

	/** 下注（Betting 阶段；金额 >= MinBet）；全员下注后自动发牌 */
	bool PlaceBet(int32 Player, int32 Amount);

	// ---------------- 行动 ----------------

	bool IsPlayersTurn(int32 Player) const { return Phase == EMGC_BJPhase::PlayerTurns && ActivePlayer == Player; }

	bool Hit(int32 Player);
	bool Stand(int32 Player);
	/** 双倍：仅首两张且未双倍时可用；加注一倍、只发一张并停牌 */
	bool DoubleDown(int32 Player);

	// ---------------- 断线兜底（GameMode 在席位断线时调用，BUG-1） ----------------

	/** 下注阶段跳过断线席位：视作已完成下注决策（Bet 保持 0、bDone=true）并计入已定人数，
	 *  凑齐 ExpectedBettors 时立即发牌。非下注阶段/非法席位/已下注席位返回 false */
	bool SkipBettor(int32 Player);

	/** 行动阶段强制断线席位停牌：bDone=true；若恰为当前行动者则推进回合（可能直达庄家/结算）。
	 *  非行动阶段/非法席位/已行动席位返回 false */
	bool ForceStand(int32 Player);

	// ---------------- 规则原语（静态，便于单测） ----------------

	/** 手牌点数与是否软牌（A 计 11 时为软）；>21 爆牌 */
	static int32 HandValue(const TArray<FMGC_PlayingCard>& Cards, bool& bOutSoft);
	static bool IsBlackjack(const TArray<FMGC_PlayingCard>& Cards);

	/** 结算赔付（一般由庄家阶段流程内部调用；公开以便受控牌堆的单测直接驱动） */
	void Settle();

private:
	TArray<int32> ShuffledIds;
	int32 DrawCard();
	void DealInitial();
	void AdvanceTurn();
	void PlayDealer();

#if WITH_DEV_AUTOMATION_TESTS
	friend class FMGC_BJPayoutTest;
	friend class FMGC_BJDisconnectTest;
#endif
};
