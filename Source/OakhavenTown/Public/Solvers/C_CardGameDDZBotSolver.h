// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Solvers/MGC_DDZRules.h"

/**
 * 斗地主纯 C++ 智能出牌提示与城镇居民 NPC 决策求解器（无 UObject，可独立无头单测）。
 * - 同时服务于玩家 UI 的「提示」按钮（循环给出合法压牌/领出候选）与城镇 NPC 的自动叫分/出牌决策；
 * - 所有候选组合均经 FMGC_DDZState::ParsePlay / CanBeat 二次核验，确保 100% 合法。
 */
struct OAKHAVENTOWN_API FC_CardGameDDZBotSolver
{
	/** 按斗地主标准权重降序排序手牌 ID（大王 > 小王 > 2 > A > K > ... > 3，同权按黑红梅方） */
	static void SortHandIdsDescending(const TArray<FMGC_PlayingCard>& Deck, TArray<int32>& InOutCardIds);

	/** 根据手牌强弱为城镇 NPC 计算合法叫分（0=不叫，1..3 严格高于 State.CurrentBid） */
	static int32 EvaluateBotBidScore(const FMGC_DDZState& State, int32 SeatIndex);

	/**
	 * 枚举当前席位全部实用合法出牌候选（供玩家「提示」循环与 NPC 决策共享）：
	 * - 自由出牌（首出或上轮全部过牌）时给出最优拆牌序列（顺子/连对/三带/对子/单张/炸弹/王炸）；
	 * - 压牌时给出所有可压过 State.LastPlay 的最小代价候选（同型压牌优先，炸弹/王炸排后）。
	 */
	static void FindLegalPlayCandidates(const FMGC_DDZState& State, int32 SeatIndex, TArray<TArray<int32>>& OutCandidates);

	/** 为城镇 NPC 选择本轮决策：返回 true 表示出牌（写入 OutCardIds），false 表示过牌（Pass） */
	static bool ChooseBotPlay(const FMGC_DDZState& State, int32 SeatIndex, TArray<int32>& OutCardIds);

	/** 将斗地主牌型枚举转为中文化酒馆播报文本 */
	static FText GetComboDisplayText(EMGC_DDZCombo Combo);
};
