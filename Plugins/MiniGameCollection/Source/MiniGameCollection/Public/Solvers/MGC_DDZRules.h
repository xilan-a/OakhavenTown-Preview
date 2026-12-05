// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Types/MGC_CardTypes.h"
#include "Types/MGC_DDZTypes.h"

/**
 * 斗地主纯 C++ 规则引擎（无 UObject，可无头单测）。
 * 3 人 54 张：每人 17 张 + 3 张底牌归地主；叫分 1-3 定地主（全不叫自动重发）；
 * 地主先出、逆时针压牌/过，连续两家过 → 最后一手重获出牌权；
 * 炸弹/王炸翻倍；春天 ×2；计分：地主 ±2×底分×倍数，农民各 ±1×底分×倍数。
 *
 * 隐藏信息约定：手牌为玩家私有（多人铁律④），引擎内是服务端全量状态；
 * 表现层仅把"本玩家手牌 id"Owner-only 复制，其余公开信息走牌桌 Actor。
 */
struct MINIGAMECOLLECTION_API FMGC_DDZState
{
	// ---------------- 派牌 ----------------

	/** id → 牌面（发牌时洗好，整局不变） */
	TArray<FMGC_PlayingCard> Deck;

	/** 每个玩家手牌 id（服务端全量；地主 20 张） */
	TArray<TArray<int32>> Hands;

	/** 3 张底牌 id */
	TArray<int32> BottomIds;

	// ---------------- 阶段 ----------------

	EMGC_DDZPhase Phase = EMGC_DDZPhase::Bidding;
	int32 CurrentPlayer = 0;
	int32 Landlord = INDEX_NONE;
	int32 CurrentBid = 0;
	/** 每人最近一次叫分（-1 未轮到，0 不叫） */
	TArray<int32> Bids;
	int32 BidsPlaced = 0;

	// ---------------- 出牌 ----------------

	FMGC_DDZPlay LastPlay;
	int32 LastPlayer = INDEX_NONE;
	int32 PassCount = 0;
	TArray<int32> LastPlayedIds;
	int32 Multiplier = 1;
	/** 每人成功出牌手数（春天判定） */
	TArray<int32> PlayCounts;

	// ---------------- 终局 ----------------

	bool bOver = false;
	int32 WinnerPlayer = INDEX_NONE;
	/** 每人净得分（底分×倍数体系） */
	TArray<int32> Scores;

	// ---------------- 构建 ----------------

	/** 洗牌发牌并进入叫分阶段（全 3 人）；NumPlayers 固定 3 */
	void Deal(int32 Seed);

	/** 重发（全不叫后调用） */
	void Redeal(int32 Seed);

	// ---------------- 叫分 ----------------

	/**
	 * 叫分：0=不叫，1-3=叫分（必须高于当前）。
	 * 有人叫 3 立即定地主；全部叫完取最高分者；全不叫返回 false（调用方重发）。
	 */
	bool Bid(int32 Player, int32 Score);

	/** 全不叫（需要重发） */
	bool NeedsRedeal() const { return Phase == EMGC_DDZPhase::Bidding && BidsPlaced >= 3 && CurrentBid <= 0; }

	// ---------------- 出牌 ----------------

	bool IsPlayersTurn(int32 Player) const { return !bOver && Phase == EMGC_DDZPhase::Playing && CurrentPlayer == Player; }

	/** 出牌：校验轮次/持牌/牌型/压牌 → 应用；非法返回 false 不改状态 */
	bool Play(int32 Player, const TArray<int32>& CardIds, FMGC_DDZPlay* OutPlay = nullptr);

	/** 过牌：仅当需要压牌（LastPlay 有效且非自己最后一手） */
	bool Pass(int32 Player);

	// ---------------- 规则原语（静态，便于单测） ----------------

	/** 解析一手牌的牌型；非法返回 Type=None */
	static FMGC_DDZPlay ParsePlay(const TArray<FMGC_PlayingCard>& Cards);

	/** New 是否压过 Prev（Prev 无效=自由出牌，任何有效牌型可出） */
	static bool CanBeat(const FMGC_DDZPlay& New, const FMGC_DDZPlay& Prev);

private:
	void FinalizeBidding();

#if WITH_DEV_AUTOMATION_TESTS
	friend class FMGC_DDZScoreTest;
#endif
	void CheckWin();
	void ApplyScores(int32 EmptyHandPlayer);
};
