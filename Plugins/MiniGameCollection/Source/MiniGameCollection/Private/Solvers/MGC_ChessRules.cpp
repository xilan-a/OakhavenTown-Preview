// Copyright @Cooker Dev

#include "Solvers/MGC_ChessRules.h"

namespace
{
	constexpr int32 NumDirs = 8;
	// 滑行方向：上/下/左/右/四斜向（上=行号递减，白方推进方向）
	constexpr int32 SlideDirs[NumDirs][2] = {
		{-1, 0}, {1, 0}, {0, -1}, {0, 1},
		{-1, -1}, {-1, 1}, {1, -1}, {1, 1},
	};
	constexpr int32 KnightOffsets[8][2] = {
		{-2, -1}, {-2, 1}, {-1, -2}, {-1, 2}, {1, -2}, {1, 2}, {2, -1}, {2, 1},
	};
	constexpr int32 KingDirs[8][2] = {
		{-1, 0}, {1, 0}, {0, -1}, {0, 1},
		{-1, -1}, {-1, 1}, {1, -1}, {1, 1},
	};

	bool IsSlider(EMGC_ChessRank Rank)
	{
		return Rank == EMGC_ChessRank::Bishop || Rank == EMGC_ChessRank::Rook || Rank == EMGC_ChessRank::Queen;
	}

	bool IsInsufficientMaterial(const TArray<FMGC_ChessPiece>& Squares)
	{
		int32 MinorCount = 0;
		for (const FMGC_ChessPiece& P : Squares)
		{
			if (P.IsEmpty() || P.IsKing()) continue;
			if (P.Rank == EMGC_ChessRank::Pawn || P.Rank == EMGC_ChessRank::Rook || P.Rank == EMGC_ChessRank::Queen) return false; // 只要有兵/车/后，即具备将杀子力
			if (P.Rank == EMGC_ChessRank::Bishop || P.Rank == EMGC_ChessRank::Knight)
			{
				if (++MinorCount > 1) return false; // 超过 1 个轻子则继续对局
			}
		}
		return true; // K vs K, K+B vs K, K+N vs K 均自动判和
	}

	/** BUG-8 兜底判和的半步数上限：100 回合 = 200 半步（MoveList 每半步记 1 条） */
	constexpr int32 DrawHalfMoveLimit = 200;
}

FMGC_ChessRules FMGC_ChessRules::MakeStandard()
{
	FMGC_ChessRules Rules;
	Rules.InitEmpty(8, 8);

	// 行 6-7：白方（PlayerIndex 0，行 7 为底线）；行 0-1：黑方（PlayerIndex 1，行 0 为底线）
	const int32 LastRow = Rules.Rows - 1;
	const int32 BackRanks[2] = { LastRow, 0 };
	const int32 PawnRows[2] = { LastRow - 1, 1 };
	const EMGC_ChessRank BackLayout[8] = {
		EMGC_ChessRank::Rook, EMGC_ChessRank::Knight, EMGC_ChessRank::Bishop, EMGC_ChessRank::Queen,
		EMGC_ChessRank::King, EMGC_ChessRank::Bishop, EMGC_ChessRank::Knight, EMGC_ChessRank::Rook,
	};

	for (int32 Player = 0; Player < 2; ++Player)
	{
		for (int32 Col = 0; Col < Rules.Cols; ++Col)
		{
			FMGC_ChessPiece Back;
			Back.Rank = BackLayout[Col];
			Back.PlayerIndex = Player;
			Rules.Squares[Rules.ToIndex(BackRanks[Player], Col)] = Back;

			FMGC_ChessPiece Pawn;
			Pawn.Rank = EMGC_ChessRank::Pawn;
			Pawn.PlayerIndex = Player;
			Rules.Squares[Rules.ToIndex(PawnRows[Player], Col)] = Pawn;
		}
	}

	return Rules;
}

void FMGC_ChessRules::InitEmpty(int32 InRows, int32 InCols)
{
	Rows = FMath::Max(InRows, 2);
	Cols = FMath::Max(InCols, 2);
	Squares.Init(FMGC_ChessPiece(), Rows * Cols);
	CurrentPlayer = 0;
	EnPassantTarget = INDEX_NONE;
	bGameOver = false;
	GameOverReason = EMGC_ChessGameOverReason::None;
	WinnerPlayer = INDEX_NONE;
	MoveList.Reset();
}

bool FMGC_ChessRules::InBoard(int32 Row, int32 Col) const
{
	return Row >= 0 && Row < Rows && Col >= 0 && Col < Cols;
}

int32 FMGC_ChessRules::FindKing(int32 Player) const
{
	for (int32 Index = 0; Index < Squares.Num(); ++Index)
	{
		const FMGC_ChessPiece& Piece = Squares[Index];
		if (Piece.IsKing() && Piece.PlayerIndex == Player) return Index;
	}
	return INDEX_NONE;
}

bool FMGC_ChessRules::IsSquareAttacked(int32 Index, int32 ByPlayer) const
{
	if (!IsValidIndex(Index)) return false;

	const int32 Row = RowOf(Index);
	const int32 Col = ColOf(Index);

	// 兵：白方（0）从下方攻击（row+1 斜向），黑方（1）从上方攻击（row-1 斜向）
	const int32 PawnRow = Row + (ByPlayer == 0 ? 1 : -1);
	for (int32 Delta = -1; Delta <= 1; Delta += 2)
	{
		const int32 AtkRow = PawnRow;
		const int32 AtkCol = Col + Delta;
		if (InBoard(AtkRow, AtkCol))
		{
			const FMGC_ChessPiece& Piece = Squares[ToIndex(AtkRow, AtkCol)];
			if (Piece.Rank == EMGC_ChessRank::Pawn && Piece.PlayerIndex == ByPlayer) return true;
		}
	}

	// 骑士
	for (const auto& Off : KnightOffsets)
	{
		const int32 AtkRow = Row + Off[0];
		const int32 AtkCol = Col + Off[1];
		if (InBoard(AtkRow, AtkCol))
		{
			const FMGC_ChessPiece& Piece = Squares[ToIndex(AtkRow, AtkCol)];
			if (Piece.Rank == EMGC_ChessRank::Knight && Piece.PlayerIndex == ByPlayer) return true;
		}
	}

	// 王（相邻）
	for (const auto& Dir : KingDirs)
	{
		const int32 AtkRow = Row + Dir[0];
		const int32 AtkCol = Col + Dir[1];
		if (InBoard(AtkRow, AtkCol))
		{
			const FMGC_ChessPiece& Piece = Squares[ToIndex(AtkRow, AtkCol)];
			if (Piece.IsKing() && Piece.PlayerIndex == ByPlayer) return true;
		}
	}

	// 滑行：沿 8 方向找第一个棋子，若是 ByPlayer 的斜/直滑子则受攻击
	for (const auto& Dir : SlideDirs)
	{
		int32 AtkRow = Row + Dir[0];
		int32 AtkCol = Col + Dir[1];
		while (InBoard(AtkRow, AtkCol))
		{
			const FMGC_ChessPiece& Piece = Squares[ToIndex(AtkRow, AtkCol)];
			if (!Piece.IsEmpty())
			{
				if (Piece.PlayerIndex == ByPlayer && IsSlider(Piece.Rank))
				{
					const bool bDiagonal = Dir[0] != 0 && Dir[1] != 0;
					if (Piece.Rank == EMGC_ChessRank::Queen ||
						(Piece.Rank == EMGC_ChessRank::Bishop && bDiagonal) ||
						(Piece.Rank == EMGC_ChessRank::Rook && !bDiagonal))
					{
						return true;
					}
				}
				break; // 方向被阻挡
			}
			AtkRow += Dir[0];
			AtkCol += Dir[1];
		}
	}

	return false;
}

bool FMGC_ChessRules::IsKingSafe(int32 Player) const
{
	const int32 KingIndex = FindKing(Player);
	if (KingIndex == INDEX_NONE) return false;
	const int32 Opponent = 1 - Player;
	return !IsSquareAttacked(KingIndex, Opponent);
}

TArray<int32> FMGC_ChessRules::GetPieceMoves(int32 Index, TArray<int32>* OutSpecial) const
{
	TArray<int32> Out;
	TArray<int32> SpecialOut;
	if (!IsValidIndex(Index))
	{
		if (OutSpecial) *OutSpecial = MoveTemp(SpecialOut);
		return Out;
	}

	const FMGC_ChessPiece Piece = Squares[Index];
	if (Piece.IsEmpty())
	{
		if (OutSpecial) *OutSpecial = MoveTemp(SpecialOut);
		return Out;
	}

	switch (Piece.Rank)
	{
	case EMGC_ChessRank::Pawn:
		AppendPawnMoves(Index, Piece, Out, SpecialOut);
		break;
	case EMGC_ChessRank::Knight:
		AppendKnightMoves(Index, Piece.PlayerIndex, Out);
		break;
	case EMGC_ChessRank::King:
		AppendKingMoves(Index, Piece.PlayerIndex, Out);
		AppendCastlingSpecial(Index, Piece.PlayerIndex, SpecialOut);
		break;
	case EMGC_ChessRank::Bishop:
		AppendSliderMoves(Index, Piece.PlayerIndex, &SlideDirs[4], 4, Rows + Cols, Out);
		break;
	case EMGC_ChessRank::Rook:
		AppendSliderMoves(Index, Piece.PlayerIndex, &SlideDirs[0], 4, Rows + Cols, Out);
		break;
	case EMGC_ChessRank::Queen:
		AppendSliderMoves(Index, Piece.PlayerIndex, SlideDirs, NumDirs, Rows + Cols, Out);
		break;
	default:
		break;
	}

	if (OutSpecial) *OutSpecial = SpecialOut;
	return Out;
}

void FMGC_ChessRules::AppendPawnMoves(int32 Index, const FMGC_ChessPiece& Piece, TArray<int32>& Out, TArray<int32>& OutSpecial) const
{
	const int32 Row = RowOf(Index);
	const int32 Col = ColOf(Index);
	// 白方（0）向上（行号递减），黑方（1）向下（行号递增）——CGC 兵验证器 Up/Down 语义
	const int32 StepDir = Piece.PlayerIndex == 0 ? -1 : 1;

	// 前进一格（OnlyOpenPath：目标必须为空；IncludeOpponent=false）
	const int32 FwdRow = Row + StepDir;
	if (InBoard(FwdRow, Col) && Squares[ToIndex(FwdRow, Col)].IsEmpty())
	{
		Out.Add(ToIndex(FwdRow, Col));

		// 双步：TotalMoves == 0（CGC 兵双步资格）且中间格为空
		const int32 DblRow = Row + StepDir * 2;
		if (Piece.TotalMoves == 0 && InBoard(DblRow, Col) && Squares[ToIndex(DblRow, Col)].IsEmpty())
		{
			Out.Add(ToIndex(DblRow, Col));
		}
	}

	// 斜向吃子（含吃过路兵）
	for (int32 Delta = -1; Delta <= 1; Delta += 2)
	{
		const int32 AtkCol = Col + Delta;
		if (!InBoard(FwdRow, AtkCol)) continue;

		const int32 Target = ToIndex(FwdRow, AtkCol);
		const FMGC_ChessPiece& Occupant = Squares[Target];
		if (!Occupant.IsEmpty() && Occupant.PlayerIndex != Piece.PlayerIndex)
		{
			Out.Add(Target);
		}
		// 吃过路兵：目标格为空且等于吃过路兵目标
		else if (Occupant.IsEmpty() && Target == EnPassantTarget)
		{
			OutSpecial.Add(Target);
		}
	}
}

void FMGC_ChessRules::AppendKnightMoves(int32 Index, int32 Player, TArray<int32>& Out) const
{
	const int32 Row = RowOf(Index);
	const int32 Col = ColOf(Index);
	for (const auto& Off : KnightOffsets)
	{
		const int32 R = Row + Off[0];
		const int32 C = Col + Off[1];
		if (!InBoard(R, C)) continue;
		const FMGC_ChessPiece& Occupant = Squares[ToIndex(R, C)];
		if (Occupant.IsEmpty() || Occupant.PlayerIndex != Player)
		{
			Out.Add(ToIndex(R, C));
		}
	}
}

void FMGC_ChessRules::AppendKingMoves(int32 Index, int32 Player, TArray<int32>& Out) const
{
	const int32 Row = RowOf(Index);
	const int32 Col = ColOf(Index);
	for (const auto& Dir : KingDirs)
	{
		const int32 R = Row + Dir[0];
		const int32 C = Col + Dir[1];
		if (!InBoard(R, C)) continue;
		const FMGC_ChessPiece& Occupant = Squares[ToIndex(R, C)];
		if (Occupant.IsEmpty() || Occupant.PlayerIndex != Player)
		{
			Out.Add(ToIndex(R, C));
		}
	}
}

void FMGC_ChessRules::AppendSliderMoves(int32 Index, int32 Player, const int32 Directions[][2], int32 Count, int32 MaxDist, TArray<int32>& Out) const
{
	const int32 Row = RowOf(Index);
	const int32 Col = ColOf(Index);
	for (int32 DirIndex = 0; DirIndex < Count; ++DirIndex)
	{
		const auto& Dir = Directions[DirIndex];
		int32 R = Row + Dir[0];
		int32 C = Col + Dir[1];
		for (int32 Step = 0; Step < MaxDist && InBoard(R, C); ++Step)
		{
			const FMGC_ChessPiece& Occupant = Squares[ToIndex(R, C)];
			if (Occupant.IsEmpty())
			{
				Out.Add(ToIndex(R, C));
			}
			else
			{
				if (Occupant.PlayerIndex != Player)
				{
					Out.Add(ToIndex(R, C)); // 吃
				}
				break; // 阻挡
			}
			R += Dir[0];
			C += Dir[1];
		}
	}
}

bool FMGC_ChessRules::IsPathClearAndUnattacked(int32 From, int32 To, int32 StepCol, int32 Player) const
{
	// 从 From 沿行方向步进到 To（不含两端），要求逐格为空且不被对方攻击
	const int32 DirCol = FMath::Sign(StepCol);
	int32 Col = ColOf(From) + DirCol;
	const int32 Row = RowOf(From);
	const int32 Opponent = 1 - Player;
	while (Col != ColOf(To))
	{
		const int32 Index = ToIndex(Row, Col);
		if (!Squares[Index].IsEmpty() || IsSquareAttacked(Index, Opponent)) return false;
		Col += DirCol;
	}
	// 落点也不能受攻击（王不进将军）
	return !IsSquareAttacked(To, Opponent);
}

void FMGC_ChessRules::AppendCastlingSpecial(int32 Index, int32 Player, TArray<int32>& Out) const
{
	// 易位几何（h/a 列车位、±2 王位移）按经典 8×8 硬编码；非 8 列盘面直接跳过，
	// 防止畸形布局下跨行取子/数组越界读（BUG-7）
	if (Cols != 8) return;

	// 王未动且不在将军中
	if (Squares[Index].TotalMoves != 0 || !IsKingSafe(Player)) return;

	const int32 Row = RowOf(Index);
	const int32 KingCol = ColOf(Index);
	if (KingCol != 4) return;

	// 双方王初始都在 e 列（col 4）；短易位 +2，长易位 -2
	struct FCastleSide { int32 RookCol; int32 KingToColDelta; };
	const FCastleSide Sides[2] = {
		{ Cols - 1, 2 },  // 短易位：h 列车 → f 列
		{ 0, -2 },        // 长易位：a 列车 → d 列
	};

	for (const FCastleSide& Side : Sides)
	{
		const int32 RookIndex = ToIndex(Row, Side.RookCol);
		const FMGC_ChessPiece& Rook = Squares[RookIndex];
		if (Rook.Rank != EMGC_ChessRank::Rook || Rook.PlayerIndex != Player || Rook.TotalMoves != 0) continue;

		const int32 KingTo = ToIndex(Row, KingCol + Side.KingToColDelta);
		const int32 StepCol = Side.KingToColDelta > 0 ? 1 : -1;
		// 王的落点必须为空；王与车之间路径逐格为空且不受攻击（长易位 b 列只需为空不需安全）
		if (Squares[KingTo].IsEmpty() &&
			IsPathClearAndUnattacked(Index, KingTo, StepCol, Player) &&
			Squares[ToIndex(Row, KingCol + StepCol)].IsEmpty() &&
			Squares[ToIndex(Row, Side.RookCol + (Side.RookCol == 0 ? 1 : -1))].IsEmpty())
		{
			Out.Add(KingTo);
		}
	}
}

bool FMGC_ChessRules::IsLegalMove(int32 From, int32 To) const
{
	if (!IsValidIndex(From) || !IsValidIndex(To) || From == To || bGameOver) return false;

	const FMGC_ChessPiece Piece = Squares[From];
	if (Piece.IsEmpty() || Piece.PlayerIndex != CurrentPlayer) return false;

	// 目标格必须在可用集合（含特殊：易位/吃过路兵）内
	TArray<int32> Special;
	TArray<int32> Moves = GetPieceMoves(From, &Special);
	if (!Moves.Contains(To) && !Special.Contains(To)) return false;

	// 模拟：走子（含吃过路兵/易位）后己王必须安全
	FMGC_ChessRules Sim = *this;
	Sim.Squares[To] = Sim.Squares[From];
	Sim.Squares[From] = FMGC_ChessPiece();

	// 吃过路兵：移除被吃的兵（在 From 所在行的 To 列）
	if (Piece.Rank == EMGC_ChessRank::Pawn && Sim.Squares[To].Rank == EMGC_ChessRank::Pawn &&
		ColOf(From) != ColOf(To) && EnPassantTarget == To)
	{
		Sim.Squares[ToIndex(RowOf(From), ColOf(To))] = FMGC_ChessPiece();
	}

	// 易位：同步移车
	if (Piece.IsKing() && FMath::Abs(ColOf(To) - ColOf(From)) == 2)
	{
		const int32 Row = RowOf(From);
		if (ColOf(To) == 6)
		{
			Sim.Squares[ToIndex(Row, 5)] = Sim.Squares[ToIndex(Row, 7)];
			Sim.Squares[ToIndex(Row, 7)] = FMGC_ChessPiece();
		}
		else if (ColOf(To) == 2)
		{
			Sim.Squares[ToIndex(Row, 3)] = Sim.Squares[ToIndex(Row, 0)];
			Sim.Squares[ToIndex(Row, 0)] = FMGC_ChessPiece();
		}
	}

	return Sim.IsKingSafe(Piece.PlayerIndex);
}

bool FMGC_ChessRules::HasAnyLegalMove(int32 Player) const
{
	for (int32 Index = 0; Index < Squares.Num(); ++Index)
	{
		const FMGC_ChessPiece& Piece = Squares[Index];
		if (Piece.IsEmpty() || Piece.PlayerIndex != Player) continue;

		TArray<int32> Special;
		TArray<int32> Moves = GetPieceMoves(Index, &Special);
		for (int32 To : Moves)
		{
			if (IsLegalMove(Index, To)) return true;
		}
		for (int32 To : Special)
		{
			if (IsLegalMove(Index, To)) return true;
		}
	}
	return false;
}

void FMGC_ChessRules::RefreshGameOver()
{
	if (IsInsufficientMaterial(Squares))
	{
		bGameOver = true;
		GameOverReason = EMGC_ChessGameOverReason::Stalemate;
		WinnerPlayer = INDEX_NONE;
		return;
	}

	// 对将要行动的一方判定将杀/逼和
	if (HasAnyLegalMove(CurrentPlayer))
	{
		// 100 回合（200 半步）兜底判和：长僵持局强制无胜方终局，防对局永不结束（BUG-8）。
		// 置于将杀/逼和判定之后：真实终局（含第 200 半步将杀）优先于该兜底
		if (MoveList.Num() >= DrawHalfMoveLimit)
		{
			bGameOver = true;
			GameOverReason = EMGC_ChessGameOverReason::Stalemate;
			WinnerPlayer = INDEX_NONE;
		}
		return;
	}

	bGameOver = true;
	if (IsKingSafe(CurrentPlayer))
	{
		GameOverReason = EMGC_ChessGameOverReason::Stalemate;
		WinnerPlayer = INDEX_NONE;
	}
	else
	{
		GameOverReason = EMGC_ChessGameOverReason::Checkmate;
		WinnerPlayer = 1 - CurrentPlayer;
	}
}

bool FMGC_ChessRules::TryApplyMove(int32 From, int32 To, EMGC_ChessRank Promotion, FMGC_ChessMove* OutMove)
{
	if (!IsLegalMove(From, To)) return false;

	const FMGC_ChessPiece MovingPiece = Squares[From];
	const FMGC_ChessPiece Destination = Squares[To];
	const bool bEnPassant = MovingPiece.Rank == EMGC_ChessRank::Pawn &&
		Destination.IsEmpty() && ColOf(From) != ColOf(To) && EnPassantTarget == To;
	const bool bCastle = MovingPiece.IsKing() && FMath::Abs(ColOf(To) - ColOf(From)) == 2;

	// 升变：兵到底线
	FMGC_ChessPiece Landed = MovingPiece;
	EMGC_ChessRank PromotionRank = EMGC_ChessRank::None;
	const int32 LastRankRow = MovingPiece.PlayerIndex == 0 ? 0 : Rows - 1;
	if (MovingPiece.Rank == EMGC_ChessRank::Pawn && RowOf(To) == LastRankRow)
	{
		PromotionRank = (Promotion == EMGC_ChessRank::Queen || Promotion == EMGC_ChessRank::Rook ||
			Promotion == EMGC_ChessRank::Bishop || Promotion == EMGC_ChessRank::Knight)
			? Promotion : EMGC_ChessRank::Queen;
		Landed.Rank = PromotionRank;
	}

	// 记录（Change 为主体条目；吃子/易位/升变追加伴随条目）
	FMGC_ChessMove Move;
	Move.StartIndex = From;
	Move.DestinationIndex = To;
	Move.MoveType = Destination.IsEmpty() ? EMGC_ChessMoveType::Change : EMGC_ChessMoveType::Remove;
	Move.Rank = Landed.Rank;
	Move.bIsUndo = false;

	// 吃过路兵：移除被吃兵
	if (bEnPassant)
	{
		const int32 CapturedIndex = ToIndex(RowOf(From), ColOf(To));
		FMGC_ChessMove CaptureMove;
		CaptureMove.StartIndex = CapturedIndex;
		CaptureMove.DestinationIndex = INDEX_NONE;
		CaptureMove.MoveType = EMGC_ChessMoveType::Remove;
		CaptureMove.Rank = Squares[CapturedIndex].Rank;
		MoveList.Add(CaptureMove);
		Squares[CapturedIndex] = FMGC_ChessPiece();
		Move.SpecialIndex1 = CapturedIndex;
	}

	// 落子
	Squares[To] = Landed;
	Squares[From] = FMGC_ChessPiece();
	Squares[To].TotalMoves = MovingPiece.TotalMoves + 1;

	// 易位：同步移车（车同样记步）
	if (bCastle)
	{
		const int32 Row = RowOf(From);
		const int32 RookFrom = ColOf(To) == 6 ? ToIndex(Row, 7) : ToIndex(Row, 0);
		const int32 RookTo = ColOf(To) == 6 ? ToIndex(Row, 5) : ToIndex(Row, 3);
		FMGC_ChessMove RookMove;
		RookMove.StartIndex = RookFrom;
		RookMove.DestinationIndex = RookTo;
		RookMove.MoveType = EMGC_ChessMoveType::Change;
		RookMove.Rank = EMGC_ChessRank::Rook;
		Squares[RookTo] = Squares[RookFrom];
		Squares[RookTo].TotalMoves = Squares[RookFrom].TotalMoves + 1;
		Squares[RookFrom] = FMGC_ChessPiece();
		Move.SpecialIndex1 = RookFrom;
		MoveList.Add(RookMove);
	}

	// 升变条目
	if (PromotionRank != EMGC_ChessRank::None)
	{
		Move.SpecialIndex2 = PromotionRank;
	}

	MoveList.Add(Move);
	if (OutMove) *OutMove = Move;

	// 吃过路兵目标：仅本步为兵双步时有效（落点背后的那格）
	EnPassantTarget = INDEX_NONE;
	if (MovingPiece.Rank == EMGC_ChessRank::Pawn && FMath::Abs(RowOf(To) - RowOf(From)) == 2)
	{
		EnPassantTarget = ToIndex((RowOf(From) + RowOf(To)) / 2, ColOf(From));
	}

	CurrentPlayer = 1 - CurrentPlayer;
	RefreshGameOver();
	return true;
}

bool FMGC_ChessRules::FastApplyMove(int32 From, int32 To)
{
	if (!IsLegalMove(From, To)) return false;

	const FMGC_ChessPiece MovingPiece = Squares[From];
	const FMGC_ChessPiece Destination = Squares[To];
	const bool bEnPassant = MovingPiece.Rank == EMGC_ChessRank::Pawn &&
		Destination.IsEmpty() && ColOf(From) != ColOf(To) && EnPassantTarget == To;
	const bool bCastle = MovingPiece.IsKing() && FMath::Abs(ColOf(To) - ColOf(From)) == 2;

	FMGC_ChessPiece Landed = MovingPiece;
	const int32 LastRankRow = MovingPiece.PlayerIndex == 0 ? 0 : Rows - 1;
	if (MovingPiece.Rank == EMGC_ChessRank::Pawn && RowOf(To) == LastRankRow)
	{
		Landed.Rank = EMGC_ChessRank::Queen;
	}

	if (bEnPassant)
	{
		const int32 CapturedIndex = ToIndex(RowOf(From), ColOf(To));
		Squares[CapturedIndex] = FMGC_ChessPiece();
	}

	Squares[To] = Landed;
	Squares[From] = FMGC_ChessPiece();
	Squares[To].TotalMoves = MovingPiece.TotalMoves + 1;

	if (bCastle)
	{
		const int32 Row = RowOf(From);
		const int32 RookFrom = ColOf(To) == 6 ? ToIndex(Row, 7) : ToIndex(Row, 0);
		const int32 RookTo = ColOf(To) == 6 ? ToIndex(Row, 5) : ToIndex(Row, 3);
		Squares[RookTo] = Squares[RookFrom];
		Squares[RookTo].TotalMoves = Squares[RookFrom].TotalMoves + 1;
		Squares[RookFrom] = FMGC_ChessPiece();
	}

	EnPassantTarget = INDEX_NONE;
	if (MovingPiece.Rank == EMGC_ChessRank::Pawn && FMath::Abs(RowOf(To) - RowOf(From)) == 2)
	{
		EnPassantTarget = ToIndex((RowOf(From) + RowOf(To)) / 2, ColOf(From));
	}

	CurrentPlayer = 1 - CurrentPlayer;
	return true;
}

void FMGC_ChessRules::Resign(int32 Player, EMGC_ChessGameOverReason Reason)
{
	if (bGameOver) return;

	bGameOver = true;
	GameOverReason = Reason;
	WinnerPlayer = Reason == EMGC_ChessGameOverReason::Resign ? 1 - Player : INDEX_NONE;
}
