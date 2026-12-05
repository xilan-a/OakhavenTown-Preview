// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Types/MGC_ChessTypes.h"

/**
 * 纯 C++ 国际象棋引擎（CGCV3 蓝图规则层的 C++ 移植，无 UObject 依赖，可无头单测）。
 *
 * 数据模型与 CGC 对齐：
 * - 棋盘 Rows×Cols（经典 8×8），Index = Row * Cols + Col（行主序）
 * - 行 0 为黑方（PlayerIndex 1）底线，行 Rows-1 为白方（PlayerIndex 0）底线；
 *   白方向上（行号递减）推进、黑方向下——与 CGC 兵验证器 Up/Down 语义一致
 * - FMGC_ChessPiece 对应 S_Piece（Rank/PlayerIndex/TotalMoves）
 *
 * 对 CGC 行为的两处修正（引擎按正确国际象棋规则实现）：
 * - 兵的攻击仅斜向一格（CGC 的受攻击判定复用走子集，会把正前方也计入攻击）
 * - 升变为走子参数（CGC 经 UI 选择后回调）
 */
struct MINIGAMECOLLECTION_API FMGC_ChessRules
{
	// ---------------- 棋盘状态 ----------------

	int32 Rows = 8;
	int32 Cols = 8;

	/** 长度 Rows*Cols；空格 Rank=None */
	TArray<FMGC_ChessPiece> Squares;

	/** 当前行动方（0=白） */
	int32 CurrentPlayer = 0;

	/** 吃过路兵目标格（对方兵双步后跳过的那格）；无则 INDEX_NONE */
	int32 EnPassantTarget = INDEX_NONE;

	bool bGameOver = false;
	EMGC_ChessGameOverReason GameOverReason = EMGC_ChessGameOverReason::None;
	/** 终局胜方（逼和/中止 = INDEX_NONE） */
	int32 WinnerPlayer = INDEX_NONE;

	/** 已走步数记录（含易位/吃子/升变的展开条目） */
	TArray<FMGC_ChessMove> MoveList;

	// ---------------- 构建 ----------------

	/** 经典 8×8 标准布局（白方 0 在下方两行，行 7 为底线） */
	static FMGC_ChessRules MakeStandard();

	void InitEmpty(int32 InRows, int32 InCols);

	bool InBoard(int32 Row, int32 Col) const;
	bool IsValidIndex(int32 Index) const { return Squares.IsValidIndex(Index); }
	int32 ToIndex(int32 Row, int32 Col) const { return Row * Cols + Col; }
	int32 RowOf(int32 Index) const { return Index / Cols; }
	int32 ColOf(int32 Index) const { return Index % Cols; }

	// ---------------- 查询 ----------------

	/** 棋子伪合法走位（含阻挡/占位判定，未做己王安全过滤）；OutSpecial 带回易位与吃过路兵目标 */
	TArray<int32> GetPieceMoves(int32 Index, TArray<int32>* OutSpecial = nullptr) const;

	/** 目标格是否被 ByPlayer 方攻击（按棋子攻击模式；兵仅斜向；忽略牵制——标准将军语义） */
	bool IsSquareAttacked(int32 Index, int32 ByPlayer) const;

	/** Player 方王是否安全（未受对方攻击） */
	bool IsKingSafe(int32 Player) const;
	int32 FindKing(int32 Player) const;

	/** 从 From 走到 To 是否合法（模拟走子后己王安全） */
	bool IsLegalMove(int32 From, int32 To) const;

	/** 玩家是否已无任何合法走位（将杀/逼和的共用判定） */
	bool HasAnyLegalMove(int32 Player) const;

	/** 走子后刷新终局（对将要行动的一方判定将杀/逼和） */
	void RefreshGameOver();

	// ---------------- 执行 ----------------

	/**
	 * 执行一步棋（服务端权威入口）：合法性校验（含己王安全、易位资格、吃过路兵）
	 * → 应用（吃子/易位移车/升变）→ 记录 MoveList → 更新吃过路兵目标 → 换边 → 刷新终局。
	 * @return 是否成功成棋；失败不改动任何状态
	 */
	bool TryApplyMove(int32 From, int32 To, EMGC_ChessRank Promotion = EMGC_ChessRank::None, FMGC_ChessMove* OutMove = nullptr);

	/**
	 * 轻量级快速模拟走步（专供 AI 搜索与博弈模拟）：
	 * 仅更新 Squares、吃过路兵与易位移车，不写 MoveList，不触发深拷贝终局扫描。
	 */
	bool FastApplyMove(int32 From, int32 To);

	/** 认输/中止：直接置终局 */
	void Resign(int32 Player, EMGC_ChessGameOverReason Reason = EMGC_ChessGameOverReason::Resign);

private:
	/** 各棋子模式的伪合法走位（不含王安全过滤） */
	void AppendPawnMoves(int32 Index, const FMGC_ChessPiece& Piece, TArray<int32>& Out, TArray<int32>& OutSpecial) const;
	void AppendKnightMoves(int32 Index, int32 Player, TArray<int32>& Out) const;
	void AppendKingMoves(int32 Index, int32 Player, TArray<int32>& Out) const;
	void AppendSliderMoves(int32 Index, int32 Player, const int32 Directions[][2], int32 Count, int32 MaxDist, TArray<int32>& Out) const;
	void AppendCastlingSpecial(int32 Index, int32 Player, TArray<int32>& Out) const;
	bool IsPathClearAndUnattacked(int32 From, int32 To, int32 StepCol, int32 Player) const;
};

#include "AI/MGC_ChessAI.h"
