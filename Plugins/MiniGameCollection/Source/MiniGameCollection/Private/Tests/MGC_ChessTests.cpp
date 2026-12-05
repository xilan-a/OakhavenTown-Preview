// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Solvers/MGC_InputLibrary.h"
#include "AI/MGC_ChessAI.h"
#include "Actors/MGC_ChessBoardActor.h"
#include "Solvers/MGC_ChessRules.h"
#include "Modules/MGC_ChessSettingSection.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "InputMappingContext.h"

namespace
{
	void Place(FMGC_ChessRules& Rules, int32 Row, int32 Col, EMGC_ChessRank Rank, int32 Player, int32 TotalMoves = 0)
	{
		FMGC_ChessPiece Piece;
		Piece.Rank = Rank;
		Piece.PlayerIndex = Player;
		Piece.TotalMoves = TotalMoves;
		Rules.Squares[Rules.ToIndex(Row, Col)] = Piece;
	}

	int32 CountRank(const FMGC_ChessRules& Rules, EMGC_ChessRank Rank, int32 Player)
	{
		int32 Count = 0;
		for (const FMGC_ChessPiece& Piece : Rules.Squares)
		{
			if (Piece.Rank == Rank && Piece.PlayerIndex == Player)
			{
				++Count;
			}
		}
		return Count;
	}
}

// ---------------- 开局布局 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessStandardSetupTest,
	"MiniGameCollection.Chess.Rules.StandardSetup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessStandardSetupTest::RunTest(const FString& Parameters)
{
	const FMGC_ChessRules Rules = FMGC_ChessRules::MakeStandard();

	TestEqual(TEXT("棋盘 64 格"), Rules.Squares.Num(), 64);
	TestEqual(TEXT("白兵 8"), CountRank(Rules, EMGC_ChessRank::Pawn, 0), 8);
	TestEqual(TEXT("黑兵 8"), CountRank(Rules, EMGC_ChessRank::Pawn, 1), 8);
	TestEqual(TEXT("白车 2"), CountRank(Rules, EMGC_ChessRank::Rook, 0), 2);
	TestEqual(TEXT("黑马 2"), CountRank(Rules, EMGC_ChessRank::Knight, 0), 2);
	TestEqual(TEXT("白后 1"), CountRank(Rules, EMGC_ChessRank::Queen, 0), 1);
	TestEqual(TEXT("黑王 1"), CountRank(Rules, EMGC_ChessRank::King, 1), 1);

	// 行 7 = 白方底线，行 0 = 黑方底线
	TestEqual(TEXT("e1 白王"), Rules.Squares[60].Rank, EMGC_ChessRank::King);
	TestEqual(TEXT("e1 白方"), Rules.Squares[60].PlayerIndex, 0);
	TestEqual(TEXT("e8 黑王"), Rules.Squares[4].Rank, EMGC_ChessRank::King);
	TestEqual(TEXT("e8 黑方"), Rules.Squares[4].PlayerIndex, 1);
	TestEqual(TEXT("d1 白后"), Rules.Squares[59].Rank, EMGC_ChessRank::Queen);
	TestEqual(TEXT("d8 黑后"), Rules.Squares[3].Rank, EMGC_ChessRank::Queen);

	TestTrue(TEXT("白王安全"), Rules.IsKingSafe(0));
	TestTrue(TEXT("黑王安全"), Rules.IsKingSafe(1));
	return true;
}

// ---------------- 兵走位 / 吃过路兵 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessPawnMovesTest,
	"MiniGameCollection.Chess.Rules.PawnAndEnPassant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessPawnMovesTest::RunTest(const FString& Parameters)
{
	FMGC_ChessRules Rules = FMGC_ChessRules::MakeStandard();

	// 白兵 e2（52）：e3（44）/ e4（36）双步可用
	TArray<int32> Special;
	TArray<int32> Moves = Rules.GetPieceMoves(52, &Special);
	TestTrue(TEXT("e2→e3 可用"), Moves.Contains(44));
	TestTrue(TEXT("e2→e4 可用（未动）"), Moves.Contains(36));
	TestTrue(TEXT("开局无特殊走位"), Special.Num() == 0);

	TestTrue(TEXT("e2→e4 合法"), Rules.TryApplyMove(52, 36));
	TestEqual(TEXT("吃过路兵目标 = e3"), Rules.EnPassantTarget, 44);
	TestEqual(TEXT("e4 兵记步 1"), Rules.Squares[36].TotalMoves, 1);

	// 黑 a7→a6（让开），白兵 e4→e5（抵达吃子位），黑 d7 双步 d5 → 过路格 d6
	TestTrue(TEXT("黑 a7→a6"), Rules.TryApplyMove(8, 16));
	TestTrue(TEXT("白 e4→e5"), Rules.TryApplyMove(36, 28));
	TestTrue(TEXT("黑 d7→d5"), Rules.TryApplyMove(11, 27));
	TestEqual(TEXT("吃过路兵目标 = d6"), Rules.EnPassantTarget, 19);

	// 白兵 e5（28）吃过路兵 d6（19）：目标格为空也允许
	TArray<int32> WhiteSpecial;
	Moves = Rules.GetPieceMoves(28, &WhiteSpecial);
	TestTrue(TEXT("e5 特殊走位含 d6"), WhiteSpecial.Contains(19));
	TestTrue(TEXT("e5xd6 吃过路兵合法"), Rules.TryApplyMove(28, 19));
	TestTrue(TEXT("d5 黑兵被移除"), Rules.Squares[27].IsEmpty());

	// 走子完成后吃过路兵目标复位
	TestEqual(TEXT("走子后吃过路兵目标复位"), Rules.EnPassantTarget, INDEX_NONE);

	return true;
}

// ---------------- 王车易位 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessCastlingTest,
	"MiniGameCollection.Chess.Rules.Castling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessCastlingTest::RunTest(const FString& Parameters)
{
	// 空盘 + 白王/双车（王未动）
	FMGC_ChessRules Rules;
	Rules.InitEmpty(8, 8);
	Place(Rules, 7, 4, EMGC_ChessRank::King, 0);
	Place(Rules, 7, 0, EMGC_ChessRank::Rook, 0);
	Place(Rules, 7, 7, EMGC_ChessRank::Rook, 0);
	Place(Rules, 0, 4, EMGC_ChessRank::King, 1);

	TArray<int32> Special;
	Rules.GetPieceMoves(60, &Special);
	TestTrue(TEXT("短易位 g1 可用"), Special.Contains(62));
	TestTrue(TEXT("长易位 c1 可用"), Special.Contains(58));

	// 路径被占（b1 放子）→ 长易位不可用
	Place(Rules, 7, 1, EMGC_ChessRank::Knight, 0);
	Special.Reset();
	Rules.GetPieceMoves(60, &Special);
	TestFalse(TEXT("b1 被占时长易位不可用"), Special.Contains(58));
	Rules.Squares[Rules.ToIndex(7, 1)] = FMGC_ChessPiece();

	// 王动过 → 均不可用
	Rules.Squares[60].TotalMoves = 1;
	Special.Reset();
	Rules.GetPieceMoves(60, &Special);
	TestFalse(TEXT("王动过不可易位"), Special.Contains(62));
	Rules.Squares[60].TotalMoves = 0;

	// 路径受攻击（黑车 f4 直射 f 列）→ 短易位不可用
	Place(Rules, 3, 5, EMGC_ChessRank::Rook, 1);
	Special.Reset();
	Rules.GetPieceMoves(60, &Special);
	TestFalse(TEXT("路径受攻击时短易位不可用"), Special.Contains(62));

	// 实际易位：移开黑车后短易位成棋
	Rules.Squares[Rules.ToIndex(3, 5)] = FMGC_ChessPiece();
	TestTrue(TEXT("短易位成棋"), Rules.TryApplyMove(60, 62));
	TestEqual(TEXT("王到 g1"), Rules.Squares[62].Rank, EMGC_ChessRank::King);
	TestEqual(TEXT("车到 f1"), Rules.Squares[61].Rank, EMGC_ChessRank::Rook);
	TestTrue(TEXT("h1 已空"), Rules.Squares[63].IsEmpty());
	TestTrue(TEXT("e1 已空"), Rules.Squares[60].IsEmpty());

	return true;
}

// ---------------- 牵制（模拟走子保王安全） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessPinTest,
	"MiniGameCollection.Chess.Rules.PinnedPiece",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessPinTest::RunTest(const FString& Parameters)
{
	FMGC_ChessRules Rules;
	Rules.InitEmpty(8, 8);
	Place(Rules, 0, 0, EMGC_ChessRank::King, 1);   // a8 黑王
	Place(Rules, 0, 4, EMGC_ChessRank::Rook, 1);   // e8 黑车（e-file 直射，牵制白车）
	Place(Rules, 7, 4, EMGC_ChessRank::King, 0);   // e1 白王
	Place(Rules, 4, 4, EMGC_ChessRank::Rook, 0);   // e4 白车（被牵制）
	Rules.CurrentPlayer = 0;

	// 白车离开 e 列 → 暴露白王，非法
	TestFalse(TEXT("被牵制车横移非法"), Rules.IsLegalMove(Rules.ToIndex(4, 4), Rules.ToIndex(4, 0)));
	// 沿 e 列移动（不脱离牵制线）合法
	TestTrue(TEXT("被牵制车纵向移动合法"), Rules.IsLegalMove(Rules.ToIndex(4, 4), Rules.ToIndex(3, 4)));

	return true;
}

// ---------------- 升变 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessPromotionTest,
	"MiniGameCollection.Chess.Rules.Promotion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessPromotionTest::RunTest(const FString& Parameters)
{
	FMGC_ChessRules Rules;
	Rules.InitEmpty(8, 8);
	Place(Rules, 1, 0, EMGC_ChessRank::Pawn, 0); // a7 白兵
	Place(Rules, 0, 4, EMGC_ChessRank::King, 0); // e1
	Place(Rules, 7, 4, EMGC_ChessRank::King, 1); // e8
	Rules.CurrentPlayer = 0;

	FMGC_ChessMove Move;
	TestTrue(TEXT("a7→a8 升变合法"), Rules.TryApplyMove(Rules.ToIndex(1, 0), Rules.ToIndex(0, 0), EMGC_ChessRank::Queen, &Move));
	TestEqual(TEXT("a8 为白后"), Rules.Squares[0].Rank, EMGC_ChessRank::Queen);
	TestEqual(TEXT("走子记录含升变等级"), Move.SpecialIndex2, EMGC_ChessRank::Queen);

	return true;
}

// ---------------- 愚人杀（将杀端到端） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessCheckmateTest,
	"MiniGameCollection.Chess.Rules.Checkmate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessCheckmateTest::RunTest(const FString& Parameters)
{
	FMGC_ChessRules Rules = FMGC_ChessRules::MakeStandard();

	// 1. f3 e5 2. g4 Qh4#
	TestTrue(TEXT("1.f3"), Rules.TryApplyMove(53, 45));   // f2→f3
	TestTrue(TEXT("1...e5"), Rules.TryApplyMove(12, 28)); // e7→e5
	TestTrue(TEXT("2.g4"), Rules.TryApplyMove(54, 38));   // g2→g4
	TestTrue(TEXT("2...Qh4"), Rules.TryApplyMove(3, 39)); // d8→h4（行4=第4横排）

	TestTrue(TEXT("终局"), Rules.bGameOver);
	TestEqual(TEXT("将杀"), Rules.GameOverReason, EMGC_ChessGameOverReason::Checkmate);
	TestEqual(TEXT("黑方胜"), Rules.WinnerPlayer, 1);
	TestFalse(TEXT("白方已无合法走位"), Rules.HasAnyLegalMove(0));

	return true;
}

// ---------------- 逼和 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessStalemateTest,
	"MiniGameCollection.Chess.Rules.Stalemate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessStalemateTest::RunTest(const FString& Parameters)
{
	FMGC_ChessRules Rules;
	Rules.InitEmpty(8, 8);
	Place(Rules, 0, 0, EMGC_ChessRank::King, 1);  // a8 黑王（将行动；行 0 = 黑方底线）
	Place(Rules, 1, 2, EMGC_ChessRank::Queen, 0); // c7 白后
	Place(Rules, 2, 1, EMGC_ChessRank::King, 0);  // b6 白王
	Rules.CurrentPlayer = 1;

	TestFalse(TEXT("a8 未受攻击（非将军）"), Rules.IsSquareAttacked(0, 0));
	TestFalse(TEXT("黑方无合法走位"), Rules.HasAnyLegalMove(1));

	Rules.RefreshGameOver();
	TestTrue(TEXT("终局"), Rules.bGameOver);
	TestEqual(TEXT("逼和"), Rules.GameOverReason, EMGC_ChessGameOverReason::Stalemate);
	TestEqual(TEXT("无胜方"), Rules.WinnerPlayer, INDEX_NONE);

	return true;
}

// ---------------- 棋盘 Actor（生成/选子/走子/表现，覆盖 ApplySquareColors 崩溃路径） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessBoardActorTest,
	"MiniGameCollection.Chess.BoardActorBasic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessBoardActorTest::RunTest(const FString& Parameters)
{
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance))
	{
		return false;
	}
	GameInstance->InitializeStandalone(FName(TEXT("MGCChessBoardTestWorld")));
	UWorld* World = GameInstance->GetWorld();
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };
	if (!TestNotNull(TEXT("World"), World))
	{
		return false;
	}

	AMGC_ChessBoardActor* Board = World->SpawnActor<AMGC_ChessBoardActor>();
	if (!TestNotNull(TEXT("棋盘"), Board))
	{
		return false;
	}

	// InitBoard：复制状态同步 + 各端表现重建（方格组件/MID 创建即原崩溃路径）
	Board->InitBoard();
	TestEqual(TEXT("RepSquares 64"), Board->RepSquares.Num(), 64);
	TestEqual(TEXT("当前行动方 = 白"), Board->RepCurrentPlayer, 0);

	// 白方（席位 0）选 e2 兵 → 高亮含 e3/e4
	TestTrue(TEXT("选中 e2"), Board->ServerTryMove(0, 52));
	TestTrue(TEXT("高亮含 e3"), Board->RepHighlights.Contains(44));
	TestTrue(TEXT("高亮含 e4"), Board->RepHighlights.Contains(36));

	// 走 e2→e4 → 换边
	TestTrue(TEXT("e2→e4 成棋"), Board->ServerTryMove(0, 36));
	TestEqual(TEXT("轮到黑方"), Board->RepCurrentPlayer, 1);
	TestEqual(TEXT("高亮已清空"), Board->RepHighlights.Num(), 0);

	// 轮次校验：白方在黑方回合点击被拒；观战者（-1）被拒
	TestFalse(TEXT("白方非回合被拒"), Board->ServerTryMove(0, 52));
	TestFalse(TEXT("观战者被拒"), Board->ServerTryMove(INDEX_NONE, 12));

	// 黑方应答 d7→d5（两段式：先选 d7 再走 d5）
	TestTrue(TEXT("黑方选 d7"), Board->ServerTryMove(1, 11));
	TestTrue(TEXT("黑方 d7→d5"), Board->ServerTryMove(1, 27));
	TestEqual(TEXT("吃过路兵目标 = d6"), Board->GetRules().EnPassantTarget, 19);

	return true;
}

// ---------------- 客户端表现路径（OnRep → 棋子组件创建） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessBoardClientVisualsTest,
	"MiniGameCollection.Chess.BoardClientVisualsBasic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessBoardClientVisualsTest::RunTest(const FString& Parameters)
{
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance))
	{
		return false;
	}
	GameInstance->InitializeStandalone(FName(TEXT("MGCChessClientTestWorld")));
	UWorld* World = GameInstance->GetWorld();
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };
	if (!TestNotNull(TEXT("World"), World))
	{
		return false;
	}

	// 模拟客户端：棋盘 Actor 从复制生成（构造函数默认网格目录，无 GameMode 注入）
	AMGC_ChessBoardActor* Board = World->SpawnActor<AMGC_ChessBoardActor>();
	if (!TestNotNull(TEXT("棋盘"), Board))
	{
		return false;
	}

	// 客户端收到复制状态（不经服务端 InitBoard/SettleMatch）
	FMGC_ChessRules Standard = FMGC_ChessRules::MakeStandard();
	Board->RepSquares = Standard.Squares;
	Board->RepCurrentPlayer = 0;
	Board->OnRep_Squares(); // 客户端路径：重建棋子表现

	// 32 个棋子组件被创建且带网格（此前客户端目录为空 → 0 个 → "棋子消失"）
	int32 PieceComps = 0;
	int32 WithMesh = 0;
	for (UStaticMeshComponent* Comp : Board->GetPieceComponents())
	{
		if (Comp)
		{
			++PieceComps;
			if (Comp->GetStaticMesh())
			{
				++WithMesh;
			}
		}
	}
	TestEqual(TEXT("客户端棋子组件 32"), PieceComps, 32);
	TestEqual(TEXT("全部带网格"), WithMesh, 32);
	TestEqual(TEXT("白兵网格目录默认 6"), Board->WhitePieceMeshes.Num(), 6);
	TestEqual(TEXT("黑兵网格目录默认 6"), Board->BlackPieceMeshes.Num(), 6);

	return true;
}

// ---------------- 设置分区默认值 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessSectionDefaultsTest,
	"MiniGameCollection.Chess.SettingSectionDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessSectionDefaultsTest::RunTest(const FString& Parameters)
{
	UMGC_ChessSettingSection* Section = NewObject<UMGC_ChessSettingSection>();
	if (!TestNotNull(TEXT("分区实例"), Section))
	{
		return false;
	}

	TestEqual(TEXT("GameId=Chess"), Section->GameId, FName(TEXT("Chess")));
	TestFalse(TEXT("显示名非空"), Section->DisplayName.IsEmpty());
	TestEqual(TEXT("白子目录 6 件"), Section->WhitePieceMeshes.Num(), 6);
	TestEqual(TEXT("黑子目录 6 件"), Section->BlackPieceMeshes.Num(), 6);
	TestFalse(TEXT("方格网格默认引用 CGC"), Section->SquareMesh.ToString().IsEmpty());
	TestTrue(TEXT("方格尺寸 > 0"), Section->SquareSize > 0.f);

	return true;
}

// ---------------- 桌面输入上下文 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_TableInputContextTest,
	"MiniGameCollection.Framework.TableInputContext",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_TableInputContextTest::RunTest(const FString& Parameters)
{
	TObjectPtr<UInputAction> Zoom;
	TObjectPtr<UInputAction> Primary;
	TObjectPtr<UInputAction> Look;
	TObjectPtr<UInputAction> Orbit;
	// 适配 BuildTableContext 扩展的 Look 与 Orbit 参数
	UInputMappingContext* Context = UMGC_InputLibrary::BuildTableContext(GetTransientPackage(), Zoom, Primary, Look, Orbit);

	if (!TestNotNull(TEXT("IMC 实例"), Context) ||
		!TestNotNull(TEXT("缩放动作"), Zoom.Get()) ||
		!TestNotNull(TEXT("主键动作"), Primary.Get()) ||
		!TestNotNull(TEXT("视角动作"), Look.Get()) ||
		!TestNotNull(TEXT("旋转动作"), Orbit.Get())) return false;

	TestEqual(TEXT("缩放为 Axis1D"), Zoom->ValueType, EInputActionValueType::Axis1D);
	TestEqual(TEXT("主键为 Boolean"), Primary->ValueType, EInputActionValueType::Boolean);
	TestEqual(TEXT("视角为 Axis2D"), Look->ValueType, EInputActionValueType::Axis2D);
	TestEqual(TEXT("旋转为 Boolean"), Orbit->ValueType, EInputActionValueType::Boolean);
	TestEqual(TEXT("映射条目（滚轮 1 + 左键/手柄 2 + 视角 1 + 右键 1）"), Context->GetMappings().Num(), 5);

	return true;
}

// ---------------- 残局子力不足和棋 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessInsufficientMaterialTest,
	"MiniGameCollection.Chess.Rules.InsufficientMaterial",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessInsufficientMaterialTest::RunTest(const FString& Parameters)
{
	// 1. 单王对单王（K vs K）
	FMGC_ChessRules Rules;
	Rules.InitEmpty(8, 8);
	Place(Rules, 0, 4, EMGC_ChessRank::King, 1);
	Place(Rules, 7, 4, EMGC_ChessRank::King, 0);
	Rules.RefreshGameOver();
	TestTrue(TEXT("单王对单王应判和"), Rules.bGameOver);
	TestEqual(TEXT("终局原因为逼和"), Rules.GameOverReason, EMGC_ChessGameOverReason::Stalemate);

	// 2. 王象对单王（K+B vs K）
	Rules.InitEmpty(8, 8);
	Place(Rules, 0, 4, EMGC_ChessRank::King, 1);
	Place(Rules, 7, 4, EMGC_ChessRank::King, 0);
	Place(Rules, 7, 2, EMGC_ChessRank::Bishop, 0);
	Rules.RefreshGameOver();
	TestTrue(TEXT("王象对单王应判和"), Rules.bGameOver);

	// 3. 王马对单王（K+N vs K）
	Rules.InitEmpty(8, 8);
	Place(Rules, 0, 4, EMGC_ChessRank::King, 1);
	Place(Rules, 7, 4, EMGC_ChessRank::King, 0);
	Place(Rules, 7, 1, EMGC_ChessRank::Knight, 0);
	Rules.RefreshGameOver();
	TestTrue(TEXT("王马对单王应判和"), Rules.bGameOver);

	// 4. 王兵对单王（K+P vs K）具有升变潜能，不判和
	Rules.InitEmpty(8, 8);
	Place(Rules, 0, 4, EMGC_ChessRank::King, 1);
	Place(Rules, 7, 4, EMGC_ChessRank::King, 0);
	Place(Rules, 6, 4, EMGC_ChessRank::Pawn, 0);
	Rules.RefreshGameOver();
	TestFalse(TEXT("王兵对单王不应判和"), Rules.bGameOver);

	return true;
}

// ---------------- AI 搜索与最佳走法 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessAIFindBestMoveTest,
	"MiniGameCollection.Chess.AI.FindBestMove",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessAIFindBestMoveTest::RunTest(const FString& Parameters)
{
	// 构造残局：黑方后面对白方无防守后，黑方必须选出吃后最佳步
	FMGC_ChessRules Rules;
	Rules.InitEmpty(8, 8);
	Place(Rules, 0, 4, EMGC_ChessRank::King, 1); // e8 黑王
	Place(Rules, 0, 3, EMGC_ChessRank::Queen, 1); // d8 黑后
	Place(Rules, 7, 4, EMGC_ChessRank::King, 0); // e1 白王
	Place(Rules, 3, 3, EMGC_ChessRank::Queen, 0); // d5 白后（暴露无防）
	Rules.CurrentPlayer = 1; // 黑方行动

	int32 BestFrom = INDEX_NONE;
	int32 BestTo = INDEX_NONE;
	const bool bFound = FMGC_ChessAI::FindBestMove(Rules, 2, BestFrom, BestTo);
	TestTrue(TEXT("AI 成功找到最佳走法"), bFound);
	TestEqual(TEXT("最佳走法来源为黑后 d8"), BestFrom, Rules.ToIndex(0, 3));
	TestEqual(TEXT("最佳走法目标为白后 d5（吃后）"), BestTo, Rules.ToIndex(3, 3));

	// 验证 FastApplyMove 正确更新状态且不增加 MoveList
	TestEqual(TEXT("执行前 MoveList 为空"), Rules.MoveList.Num(), 0);
	const bool bApplied = Rules.FastApplyMove(BestFrom, BestTo);
	TestTrue(TEXT("FastApplyMove 成功"), bApplied);
	TestEqual(TEXT("FastApplyMove 后不写入 MoveList"), Rules.MoveList.Num(), 0);
	TestEqual(TEXT("目标格棋子已变为黑后"), Rules.Squares[BestTo].Rank, EMGC_ChessRank::Queen);
	TestEqual(TEXT("行动方切换为白方"), Rules.CurrentPlayer, 0);

	return true;
}

// ---------------- Wizard Chess 3D 行棋与碎石判定测试 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessWizardChessMovePresentationTest,
	"MiniGameCollection.Chess.WizardChess.MovePresentationAndShatter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessWizardChessMovePresentationTest::RunTest(const FString& Parameters)
{
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;
	GameInstance->InitializeStandalone(FName(TEXT("MGCChessWizardPresentationTestWorld")));
	UWorld* World = GameInstance->GetWorld();
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };
	if (!TestNotNull(TEXT("World"), World)) return false;

	AMGC_ChessBoardActor* Board = World->SpawnActor<AMGC_ChessBoardActor>();
	if (!TestNotNull(TEXT("棋盘"), Board)) return false;

	// 模拟客户端初始状态：Rules.Squares 为空数组（仅服务端初始化），RepSquares 复制了 64 格
	FMGC_ChessRules Standard = FMGC_ChessRules::MakeStandard();
	Board->RepSquares = Standard.Squares;
	Board->RepCurrentPlayer = 0;
	Board->OnRep_Squares(); // 重建棋子组件

	// 验证客户端下 Rules.Squares 为空，但 RepSquares 有效
	TestEqual(TEXT("服务端规则 Squares 为空（客户端）"), Board->Rules.Squares.Num(), 0);
	TestEqual(TEXT("RepSquares 长度为 64"), Board->RepSquares.Num(), 64);
	TestTrue(TEXT("RepSquares.IsValidIndex(52) 为真"), Board->RepSquares.IsValidIndex(52));
	TestFalse(TEXT("Rules.IsValidIndex(52) 在客户端为假"), Board->Rules.IsValidIndex(52));

	// 1. 测试普通移动（白兵 e2->e4，无吃子）：bPendingShatter 应为 false，且客户端能成功进入动画
	FMGC_ChessMove NormalMove;
	NormalMove.Rank = EMGC_ChessRank::Pawn;
	NormalMove.MoveType = EMGC_ChessMoveType::Change;
	NormalMove.StartIndex = 52;
	NormalMove.DestinationIndex = 36;
	Board->RepSquares[36] = Board->RepSquares[52];
	Board->RepSquares[52] = FMGC_ChessPiece();
	Board->RepMoveList.Add(NormalMove);

	Board->OnRep_Squares(); // 模拟客户端收到状态：重建棋子视觉并触发动画
	TestTrue(TEXT("普通移动在客户端成功启动动画"), Board->bAnimatingMove);
	TestFalse(TEXT("普通移动不触发碎石"), Board->bPendingShatter);
	TestEqual(TEXT("动画目标格为 DestinationIndex"), Board->AnimTargetIndex, 36);

	// 2. 测试王车易位（Castling，王移动，SpecialIndex1 为车起始位置）：
	// 验证 Castling 不会被误判为吃过路兵炸毁自家的车！
	FMGC_ChessMove CastlingMove;
	CastlingMove.Rank = EMGC_ChessRank::King;
	CastlingMove.MoveType = EMGC_ChessMoveType::Change;
	CastlingMove.StartIndex = 60; // e1
	CastlingMove.DestinationIndex = 62; // g1
	CastlingMove.SpecialIndex1 = 63; // h1（车的起始位置）
	Board->RepSquares[62] = Board->RepSquares[60];
	Board->RepSquares[60] = FMGC_ChessPiece();
	Board->RepSquares[61] = Board->RepSquares[63];
	Board->RepSquares[63] = FMGC_ChessPiece();
	Board->RepMoveList.Add(CastlingMove);

	Board->OnRep_Squares();
	TestTrue(TEXT("王车易位在客户端成功启动动画"), Board->bAnimatingMove);
	TestFalse(TEXT("王车易位绝不触发碎石（自家车不被炸碎）"), Board->bPendingShatter);
	TestEqual(TEXT("易位目标格为王的目的地"), Board->AnimTargetIndex, 62);
	TestNull(TEXT("王车易位不产生被粉碎棋子残留组件"), Board->VictimVisualComp.Get());

	// 3. 先在 35 放置一个黑兵作为被吃目标
	FMGC_ChessPiece EnemyPawn;
	EnemyPawn.Rank = EMGC_ChessRank::Pawn;
	EnemyPawn.PlayerIndex = 1;
	Board->RepSquares[35] = EnemyPawn;
	Board->OnRep_Squares(); // 放置被吃黑兵

	// 测试兵吃过路兵（En Passant，Rank 为 Pawn，SpecialIndex1 为被吃兵格）：
	// 验证 SpecialIndex1 处触发碎石
	FMGC_ChessMove EnPassantMove;
	EnPassantMove.Rank = EMGC_ChessRank::Pawn;
	EnPassantMove.MoveType = EMGC_ChessMoveType::Change;
	EnPassantMove.StartIndex = 36;
	EnPassantMove.DestinationIndex = 27; // d6
	EnPassantMove.SpecialIndex1 = 35; // d5（被吃黑兵位置）
	Board->RepSquares[27] = Board->RepSquares[36];
	Board->RepSquares[36] = FMGC_ChessPiece();
	Board->RepSquares[35] = FMGC_ChessPiece();
	Board->RepMoveList.Add(EnPassantMove);

	Board->OnRep_Squares();
	TestTrue(TEXT("吃过路兵成功启动动画"), Board->bAnimatingMove);
	TestTrue(TEXT("吃过路兵触发碎石"), Board->bPendingShatter);
	TestEqual(TEXT("吃过路兵碎石爆裂位置为被吃黑兵 SpecialIndex1"), Board->AnimTargetIndex, 35);
	TestNotNull(TEXT("吃过路兵截留被吃黑兵视觉组件"), Board->VictimVisualComp.Get());

	// 4. 先在 35 放置一个白兵供黑马走落点
	FMGC_ChessPiece TargetPiece;
	TargetPiece.Rank = EMGC_ChessRank::Pawn;
	TargetPiece.PlayerIndex = 0;
	Board->RepSquares[35] = TargetPiece;
	Board->OnRep_Squares();

	// 测试普通吃子（MoveType == Remove）：
	FMGC_ChessMove CaptureMove;
	CaptureMove.Rank = EMGC_ChessRank::Knight;
	CaptureMove.MoveType = EMGC_ChessMoveType::Remove;
	CaptureMove.StartIndex = 18;
	CaptureMove.DestinationIndex = 35;
	Board->RepSquares[35] = Board->RepSquares[18];
	Board->RepSquares[18] = FMGC_ChessPiece();
	Board->RepMoveList.Add(CaptureMove);

	Board->OnRep_Squares();
	TestTrue(TEXT("普通吃子成功启动动画"), Board->bAnimatingMove);
	TestTrue(TEXT("普通吃子触发碎石"), Board->bPendingShatter);
	TestEqual(TEXT("普通吃子碎石目标格为 DestinationIndex"), Board->AnimTargetIndex, 35);
	TestNotNull(TEXT("普通吃子截留被吃棋子视觉组件"), Board->VictimVisualComp.Get());

	return true;
}

// ---------------- 两段式点击首点初始化（BUG-2 幻影选中 0 回归） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessBoardFirstClickTest,
	"MiniGameCollection.Chess.BoardActor.FirstClickNoPhantom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessBoardFirstClickTest::RunTest(const FString& Parameters)
{
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;
	GameInstance->InitializeStandalone(FName(TEXT("MGCChessFirstClickTestWorld")));
	UWorld* World = GameInstance->GetWorld();
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };
	if (!TestNotNull(TEXT("World"), World)) return false;

	AMGC_ChessBoardActor* Board = World->SpawnActor<AMGC_ChessBoardActor>();
	if (!TestNotNull(TEXT("棋盘"), Board)) return false;

	Board->InitBoard();

	// 白方先行让出回合：e2→e4（两段式）
	TestTrue(TEXT("白方选 e2"), Board->ServerTryMove(0, 52));
	TestTrue(TEXT("白方 e2→e4"), Board->ServerTryMove(0, 36));
	TestEqual(TEXT("轮到黑方"), Board->RepCurrentPlayer, 1);

	// 黑方本局第一次点击 a8（索引 0，被自家兵/马堵死的车）：
	// 修复前 FindOrAdd 新建条目值 = 0（幻影选中 a8），走进"再次点击选中格=取消"分支并返回 true（点击被吞）；
	// 修复后应走正常首点选择路径：a8 车无合法走位 → 返回 false，且不产生任何选中/高亮
	TestFalse(TEXT("黑方首点 a8 不被幻影 0 吞点"), Board->ServerTryMove(1, 0));
	TestEqual(TEXT("无幻影选中格"), Board->RepSelectedIndex, INDEX_NONE);
	TestEqual(TEXT("无幻影高亮"), Board->RepHighlights.Num(), 0);

	// 首点被拒后，黑方第一次有效点击仍正常选中（条目已按 INDEX_NONE 初始化，而非残留 0）
	TestTrue(TEXT("黑方随后首点 a7 正常选中"), Board->ServerTryMove(1, 8));
	TestEqual(TEXT("选中 a7"), Board->RepSelectedIndex, 8);
	TestTrue(TEXT("高亮含 a6"), Board->RepHighlights.Contains(16));

	return true;
}

// ---------------- 选中残留清理（BUG-3 重连/座位释放回归） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessBoardSeatSelectionTest,
	"MiniGameCollection.Chess.BoardActor.SeatSelectionClear",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessBoardSeatSelectionTest::RunTest(const FString& Parameters)
{
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;
	GameInstance->InitializeStandalone(FName(TEXT("MGCChessSeatSelectionTestWorld")));
	UWorld* World = GameInstance->GetWorld();
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };
	if (!TestNotNull(TEXT("World"), World)) return false;

	AMGC_ChessBoardActor* Board = World->SpawnActor<AMGC_ChessBoardActor>();
	if (!TestNotNull(TEXT("棋盘"), Board)) return false;

	Board->InitBoard();

	// 白方选中 e2（高亮 e3/e4 广播）
	TestTrue(TEXT("白方选 e2"), Board->ServerTryMove(0, 52));
	TestEqual(TEXT("选中 e2"), Board->RepSelectedIndex, 52);
	TestTrue(TEXT("高亮已广播"), Board->RepHighlights.Num() > 0);
	TestTrue(TEXT("TMap 存在席位条目"), Board->SelectedIndexByPlayer.Contains(0));

	// 模拟重连恢复成功 / 座位释放后的清理
	Board->ClearSeatSelection(0);
	TestFalse(TEXT("选中 TMap 条目已移除"), Board->SelectedIndexByPlayer.Contains(0));
	TestEqual(TEXT("RepSelectedIndex 已复位"), Board->RepSelectedIndex, INDEX_NONE);
	TestEqual(TEXT("RepHighlights 已清空"), Board->RepHighlights.Num(), 0);

	// 审计场景：残留选中（e2）时点击空格 e4 会直接误走子；清理后同样的点击
	// 走"首点选择"路径：e4 为空格 → 仅拒绝，不发生走子
	TestFalse(TEXT("清理后点击空格不再误走子"), Board->ServerTryMove(0, 36));
	TestEqual(TEXT("仍轮到白方"), Board->RepCurrentPlayer, 0);
	TestEqual(TEXT("RepMoveList 无新增"), Board->RepMoveList.Num(), 0);

	return true;
}

// ---------------- 认输入口（BUG-1 断线终局兜底回归） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessResignSeatTest,
	"MiniGameCollection.Chess.BoardActor.ServerResignSeat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessResignSeatTest::RunTest(const FString& Parameters)
{
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;
	GameInstance->InitializeStandalone(FName(TEXT("MGCChessResignSeatTestWorld")));
	UWorld* World = GameInstance->GetWorld();
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };
	if (!TestNotNull(TEXT("World"), World)) return false;

	AMGC_ChessBoardActor* Board = World->SpawnActor<AMGC_ChessBoardActor>();
	if (!TestNotNull(TEXT("棋盘"), Board)) return false;
	Board->InitBoard();

	// 黑方（席位 1）认输 → 终局广播，胜方 = 白方（席位 0）
	Board->ServerResignSeat(1);
	TestTrue(TEXT("认输后终局置位"), Board->RepGameOver);
	TestEqual(TEXT("终局理由 = 认输"), Board->RepReason, EMGC_ChessGameOverReason::Resign);
	TestEqual(TEXT("胜方 = 白方席位 0"), Board->RepWinner, 0);

	// 已终局的棋盘重复认输不改变结果
	Board->ServerResignSeat(0);
	TestEqual(TEXT("终局后重复认输不改胜方"), Board->RepWinner, 0);
	TestEqual(TEXT("终局理由保持认输"), Board->RepReason, EMGC_ChessGameOverReason::Resign);

	// 非法席位（观战/越界）不接受认输
	AMGC_ChessBoardActor* Board2 = World->SpawnActor<AMGC_ChessBoardActor>();
	if (!TestNotNull(TEXT("棋盘 2"), Board2)) return false;
	Board2->InitBoard();
	Board2->ServerResignSeat(5);
	Board2->ServerResignSeat(INDEX_NONE);
	TestFalse(TEXT("非法席位不触发终局"), Board2->RepGameOver);
	TestEqual(TEXT("终局理由保持进行中"), Board2->RepReason, EMGC_ChessGameOverReason::None);

	return true;
}

// ---------------- 中途加入/重连不回放历史步（BUG-5 首帧哨兵回归） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessMidJoinNoReplayTest,
	"MiniGameCollection.Chess.BoardClientVisuals.MidJoinNoReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessMidJoinNoReplayTest::RunTest(const FString& Parameters)
{
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("GameInstance"), GameInstance)) return false;
	GameInstance->InitializeStandalone(FName(TEXT("MGCChessMidJoinTestWorld")));
	UWorld* World = GameInstance->GetWorld();
	ON_SCOPE_EXIT { GameInstance->Shutdown(); };
	if (!TestNotNull(TEXT("World"), World)) return false;

	// 模拟对局中途加入的客户端：初始复制一次性带来 64 格 + 1 条历史步（e2→e4）
	AMGC_ChessBoardActor* Board = World->SpawnActor<AMGC_ChessBoardActor>();
	if (!TestNotNull(TEXT("棋盘"), Board)) return false;

	FMGC_ChessRules Standard = FMGC_ChessRules::MakeStandard();
	Board->RepSquares = Standard.Squares;
	Board->RepCurrentPlayer = 1;

	FMGC_ChessMove HistoryMove;
	HistoryMove.Rank = EMGC_ChessRank::Pawn;
	HistoryMove.MoveType = EMGC_ChessMoveType::Change;
	HistoryMove.StartIndex = 52;
	HistoryMove.DestinationIndex = 36;
	Board->RepMoveList.Add(HistoryMove);

	// 首次 OnRep：应正常重建 32 个棋子表现，但不把历史最后一手当新步回放
	Board->OnRep_Squares();
	TestFalse(TEXT("中途加入不回放历史步动画"), Board->bAnimatingMove);
	TestNull(TEXT("中途加入不截留幽灵被吃棋子"), Board->VictimVisualComp.Get());
	TestEqual(TEXT("首帧哨兵同步历史步数"), Board->LastPresentedMoveCount, 1);
	TestEqual(TEXT("棋子组件正常重建 32"), Board->GetPieceComponents().Num(), 32);

	// 此后到达的新步（黑方 d7→d5）仍正常触发行棋动画
	FMGC_ChessMove NewMove;
	NewMove.Rank = EMGC_ChessRank::Pawn;
	NewMove.MoveType = EMGC_ChessMoveType::Change;
	NewMove.StartIndex = 11;
	NewMove.DestinationIndex = 27;
	Board->RepSquares[27] = Board->RepSquares[11];
	Board->RepSquares[11] = FMGC_ChessPiece();
	Board->RepMoveList.Add(NewMove);

	Board->OnRep_Squares();
	TestTrue(TEXT("新步正常触发行棋动画"), Board->bAnimatingMove);
	TestEqual(TEXT("动画目标格 = d5"), Board->AnimTargetIndex, 27);

	return true;
}

// ---------------- 非 8 列盘面易位守卫（BUG-7 越界读回归） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessCastlingNonStandardBoardTest,
	"MiniGameCollection.Chess.Rules.CastlingNonStandardBoard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessCastlingNonStandardBoardTest::RunTest(const FString& Parameters)
{
	// 4×4 畸形盘面：未动王贴邻末列车。修复前 AppendCastlingSpecial 按 8 列几何计算
	// KingTo = ToIndex(3, 4) = 16（数组长度 16）→ 跨行/越界读并可能产出伪易位；
	// 修复后入口守卫直接跳过，易位特殊走位为空、王的普通走位不受影响
	FMGC_ChessRules Rules;
	Rules.InitEmpty(4, 4);
	Place(Rules, 3, 2, EMGC_ChessRank::King, 0);
	Place(Rules, 3, 3, EMGC_ChessRank::Rook, 0);
	Rules.CurrentPlayer = 0;

	TArray<int32> Special;
	Rules.GetPieceMoves(Rules.ToIndex(3, 2), &Special);
	TestTrue(TEXT("非 8 列盘面不产生易位特殊走位"), Special.Num() == 0);

	TArray<int32> Moves = Rules.GetPieceMoves(Rules.ToIndex(3, 2));
	TestTrue(TEXT("王的普通走位仍正常生成"), Moves.Num() > 0);

	return true;
}

// ---------------- 100 回合兜底判和（BUG-8 回归） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessLongGameDrawTest,
	"MiniGameCollection.Chess.Rules.LongGameDraw",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessLongGameDrawTest::RunTest(const FString& Parameters)
{
	// 双王 + 双车隔空对摇：白车 h1↔g1、黑车 h8↔g8，每循环 4 个半步；
	// 200 半步（100 回合）时强制无胜方判和，长僵持局可自然终局
	FMGC_ChessRules Rules;
	Rules.InitEmpty(8, 8);
	Place(Rules, 7, 4, EMGC_ChessRank::King, 0); // e1
	Place(Rules, 0, 4, EMGC_ChessRank::King, 1); // e8
	Place(Rules, 7, 7, EMGC_ChessRank::Rook, 0); // h1
	Place(Rules, 0, 7, EMGC_ChessRank::Rook, 1); // h8
	Rules.CurrentPlayer = 0;

	const int32 WhiteH = Rules.ToIndex(7, 7);
	const int32 WhiteG = Rules.ToIndex(7, 6);
	const int32 BlackH = Rules.ToIndex(0, 7);
	const int32 BlackG = Rules.ToIndex(0, 6);

	for (int32 Cycle = 0; Cycle < 50; ++Cycle)
	{
		TestTrue(TEXT("白 Rh1-g1"), Rules.TryApplyMove(WhiteH, WhiteG));
		TestTrue(TEXT("黑 Rh8-g8"), Rules.TryApplyMove(BlackH, BlackG));
		TestTrue(TEXT("白 Rg1-h1"), Rules.TryApplyMove(WhiteG, WhiteH));
		if (Cycle < 49)
		{
			TestFalse(TEXT("未达 200 半步不判和"), Rules.bGameOver);
		}
		else
		{
			TestFalse(TEXT("199 半步不判和"), Rules.bGameOver);
		}
		TestTrue(TEXT("黑 Rg8-h8"), Rules.TryApplyMove(BlackG, BlackH));
		if (Cycle < 49)
		{
			TestFalse(TEXT("未达 200 半步不判和（完整循环）"), Rules.bGameOver);
		}
	}

	TestTrue(TEXT("200 半步（100 回合）强制判和"), Rules.bGameOver);
	TestEqual(TEXT("终局理由 = 无胜方和棋"), Rules.GameOverReason, EMGC_ChessGameOverReason::Stalemate);
	TestEqual(TEXT("无胜方"), Rules.WinnerPlayer, INDEX_NONE);

	return true;
}

// ---------------- 非标准王列禁易位 + 必败局 AI 兜底走子回归 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ChessCastlingWrongKingColumnAndAIFallbackTest,
	"MiniGameCollection.Chess.Rules.CastlingWrongKingColumnAndAIFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ChessCastlingWrongKingColumnAndAIFallbackTest::RunTest(const FString& Parameters)
{
	// 1. 8×8 盘面但王位于 d1 (Col=3, TotalMoves=0) 且双车未动：不应生成非法王车易位
	{
		FMGC_ChessRules Rules;
		Rules.InitEmpty(8, 8);
		Place(Rules, 7, 3, EMGC_ChessRank::King, 0, 0); // d1
		Place(Rules, 7, 0, EMGC_ChessRank::Rook, 0, 0); // a1
		Place(Rules, 7, 7, EMGC_ChessRank::Rook, 0, 0); // h1
		Place(Rules, 0, 4, EMGC_ChessRank::King, 1, 0); // e8
		Rules.CurrentPlayer = 0;

		TArray<int32> Special;
		Rules.GetPieceMoves(Rules.ToIndex(7, 3), &Special);
		TestEqual(TEXT("非 e 列未动王不产生易位特殊走位"), Special.Num(), 0);
	}

	// 2. 黑王被将军且唯一合法应着在下一层必被将杀（Kh8-g8 后 Ra1-a8#）：AI 仍须产出合法兜底步而不卡死
	{
		FMGC_ChessRules Rules;
		Rules.InitEmpty(8, 8);
		Place(Rules, 0, 7, EMGC_ChessRank::King, 1, 1);   // h8 黑王（被 Bf6 将军）
		Place(Rules, 2, 6, EMGC_ChessRank::King, 0, 1);   // g6 白王（封锁 g7/h7）
		Place(Rules, 2, 5, EMGC_ChessRank::Bishop, 0, 1); // f6 白象（将军 h8，不攻击 g8）
		Place(Rules, 7, 0, EMGC_ChessRank::Rook, 0, 1);   // a1 白车（黑走 Kh8-g8 后白走 Ra1-a8#）
		Rules.CurrentPlayer = 1;

		int32 BestFrom = INDEX_NONE;
		int32 BestTo = INDEX_NONE;
		TestTrue(TEXT("必败被将局面 AI 仍返回合法走子"), FMGC_ChessAI::FindBestMove(Rules, 3, BestFrom, BestTo));
		TestEqual(TEXT("必败兜底起点 h8"), BestFrom, Rules.ToIndex(0, 7));
		TestEqual(TEXT("必败兜底终点 g8"), BestTo, Rules.ToIndex(0, 6));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
