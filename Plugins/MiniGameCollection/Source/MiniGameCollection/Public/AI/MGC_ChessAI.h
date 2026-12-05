// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"

struct FMGC_ChessRules;

/** 轻量级国际象棋单人博弈 AI（Minimax + Alpha-Beta 剪枝 + 局面价值评估） */
struct MINIGAMECOLLECTION_API FMGC_ChessAI
{
	/** 静态局面评估（正值有利于白方 0，负值有利于黑方 1） */
	static int32 EvaluateBoard(const FMGC_ChessRules& Rules);

	/** Alpha-Beta 剪枝搜索最佳估值 */
	static int32 AlphaBeta(const FMGC_ChessRules& State, int32 Depth, int32 Alpha, int32 Beta, bool bMaximizing);

	/** 为当前行动方计算一步最佳走法（OutFrom -> OutTo） */
	static bool FindBestMove(const FMGC_ChessRules& State, int32 Depth, int32& OutFrom, int32& OutTo);
};
