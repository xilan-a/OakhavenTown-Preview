// Copyright @Cooker Dev

#include "AI/MGC_ChessAI.h"

#include "Solvers/MGC_ChessRules.h"

int32 FMGC_ChessAI::EvaluateBoard(const FMGC_ChessRules& Rules)
{
	if (Rules.bGameOver)
	{
		if (Rules.WinnerPlayer == 0) return 100000;
		if (Rules.WinnerPlayer == 1) return -100000;
		return 0;
	}

	static constexpr int32 PieceValues[] = { 0, 100, 330, 320, 500, 900, 20000, 0, 0, 100 };
	int32 Score = 0;

	for (int32 Index = 0; Index < Rules.Squares.Num(); ++Index)
	{
		const FMGC_ChessPiece& P = Rules.Squares[Index];
		if (P.IsEmpty()) continue;

		const int32 RankIdx = static_cast<int32>(P.Rank);
		int32 Val = (RankIdx >= 0 && RankIdx < UE_ARRAY_COUNT(PieceValues)) ? PieceValues[RankIdx] : 0;

		// 中心控制加分（8×8 棋盘对中心四格 (3..4, 3..4) 完全对称）
		const int32 Row = Rules.RowOf(Index);
		const int32 Col = Rules.ColOf(Index);
		const int32 DistFromEdge = FMath::Min(Row, Rules.Rows - 1 - Row) + FMath::Min(Col, Rules.Cols - 1 - Col);
		Val += DistFromEdge * 6;

		Score += (P.PlayerIndex == 0) ? Val : -Val;
	}
	return Score;
}

int32 FMGC_ChessAI::AlphaBeta(const FMGC_ChessRules& State, int32 Depth, int32 Alpha, int32 Beta, bool bMaximizing)
{
	if (Depth <= 0 || State.bGameOver) return EvaluateBoard(State);

	const int32 Player = State.CurrentPlayer;
	int32 BestVal = bMaximizing ? -1000000 : 1000000;
	bool bAnyMove = false;

	for (int32 From = 0; From < State.Squares.Num(); ++From)
	{
		const FMGC_ChessPiece& Piece = State.Squares[From];
		if (Piece.IsEmpty() || Piece.PlayerIndex != Player) continue;

		TArray<int32> Special;
		TArray<int32> Candidates = State.GetPieceMoves(From, &Special);
		Candidates.Append(Special);

		for (int32 To : Candidates)
		{
			FMGC_ChessRules NextState = State;
			if (!NextState.FastApplyMove(From, To)) continue;
			bAnyMove = true;

			const int32 Eval = AlphaBeta(NextState, Depth - 1, Alpha, Beta, !bMaximizing);
			if (bMaximizing)
			{
				BestVal = FMath::Max(BestVal, Eval);
				Alpha = FMath::Max(Alpha, Eval);
			}
			else
			{
				BestVal = FMath::Min(BestVal, Eval);
				Beta = FMath::Min(Beta, Eval);
			}
			if (Beta <= Alpha) break;
		}
		if (Beta <= Alpha) break;
	}

	if (!bAnyMove)
	{
		// 无合法走位：若王被攻击为将杀（大分），若王安全为逼和（0 分）
		if (!State.IsKingSafe(Player)) return bMaximizing ? (-900000 - Depth * 1000) : (900000 + Depth * 1000);
		return 0; // 逼和
	}

	return BestVal;
}

bool FMGC_ChessAI::FindBestMove(const FMGC_ChessRules& State, int32 Depth, int32& OutFrom, int32& OutTo)
{
	OutFrom = INDEX_NONE;
	OutTo = INDEX_NONE;
	if (State.bGameOver) return false;

	const int32 Player = State.CurrentPlayer;
	const bool bMaximizing = (Player == 0);
	int32 BestScore = bMaximizing ? -1000000 : 1000000;

	for (int32 From = 0; From < State.Squares.Num(); ++From)
	{
		const FMGC_ChessPiece& Piece = State.Squares[From];
		if (Piece.IsEmpty() || Piece.PlayerIndex != Player) continue;

		TArray<int32> Special;
		TArray<int32> Candidates = State.GetPieceMoves(From, &Special);
		Candidates.Append(Special);

		for (int32 To : Candidates)
		{
			FMGC_ChessRules NextState = State;
			if (!NextState.FastApplyMove(From, To)) continue;

			const int32 Score = AlphaBeta(NextState, Depth - 1, -1000000, 1000000, !bMaximizing);
			if (OutFrom == INDEX_NONE || (bMaximizing && Score > BestScore) || (!bMaximizing && Score < BestScore))
			{
				BestScore = Score;
				OutFrom = From;
				OutTo = To;
			}
		}
	}
	return OutFrom != INDEX_NONE && OutTo != INDEX_NONE;
}
