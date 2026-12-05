// Copyright @Cooker Dev

#include "Actors/MGC_ChessBoardActor.h"

#include "Settings/MGC_DeveloperSettings.h"
#include "Settings/MGC_MinigameSettings.h"
#include "Modules/MGC_ChessSettingSection.h"
#include "Types/MGC_ChessTypes.h"
#include "Solvers/MGC_ChessRules.h"
#include "Actors/MGC_ChessShatterFxActor.h"
#include "Actors/MGC_FloatingTextActor.h"
#include "Actors/MGC_RoomState.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/EngineTypes.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "Actors/MGC_PlayerStateBase.h"
#include "GameFramework/PlayerController.h"

namespace
{
	const FLinearColor LightSquareColor(0.86f, 0.82f, 0.72f);
	const FLinearColor DarkSquareColor(0.36f, 0.30f, 0.24f);
	const FLinearColor HighlightColor(0.95f, 0.75f, 0.15f);
	const FLinearColor SelectedColor(0.95f, 0.55f, 0.10f);
	const FLinearColor LastMoveColor(0.82f, 0.70f, 0.38f); // 上一步轨迹淡金（弱于高亮金）
	const TCHAR* ColorParamName = TEXT("color");

	// ---------------- 棋局反馈横幅（打磨波：回合/将军/AI 接管，纯本地表现） ----------------
	const FLinearColor BlackTurnColor(0.45f, 0.45f, 0.48f);  // BLACK TURN 深灰
	const FLinearColor CheckColor(0.95f, 0.25f, 0.25f);      // CHECK! 警示红（MGC_FloatingTextActor 推荐色）
	const FLinearColor AITakeoverColor(0.60f, 0.60f, 0.62f); // AI TAKING OVER SEAT N 灰
	constexpr float BannerWorldSize = 16.f;                  // 横幅世界字号（棋盘中心上方可读）
	constexpr float BannerLifeSeconds = 1.6f;
	constexpr float BannerRiseSpeed = 40.f;
	constexpr float BannerHeightScale = 1.5f;                // 横幅悬停高度 = SquareSize × 该倍数

	/** 中心横幅：棋盘中心上方生成上浮文字（纯本地表现；专用服务器无观众不生成） */
	void SpawnCenterBanner(AMGC_ChessBoardActor* Board, const FText& Text, const FLinearColor& Color)
	{
		if (!Board || Board->GetNetMode() == NM_DedicatedServer) return;
		UWorld* World = Board->GetWorld();
		if (!World) return;
		const FVector Location = Board->GetActorLocation() + FVector(0.f, 0.f, Board->SquareSize * BannerHeightScale);
		AMGC_FloatingTextActor::SpawnFloatingText(World, Location, Text, Color, BannerLifeSeconds, BannerRiseSpeed, BannerWorldSize);
	}

	/** CGC 棋子美术的原生基准方格尺寸（厘米）：棋子按 SquareSize/该值 等比缩放，保持原相对比例 */
	constexpr float CgcNativeSquareSize = 50.f;

	/** 按目标间距自动缩放网格（以最大水平包围盒为准） */
	float ComputeFitScale(const UStaticMesh* Mesh, float TargetSize, float FallbackScale)
	{
		if (!Mesh) return FallbackScale;
		const FBoxSphereBounds Bounds = Mesh->GetBounds();
		const float Extent = FMath::Max(Bounds.BoxExtent.X, Bounds.BoxExtent.Y);
		return Extent > KINDA_SMALL_NUMBER ? TargetSize / (Extent * 2.f) : FallbackScale;
	}

	struct FMGC_PieceVisualMetrics
	{
		FVector Scale = FVector::OneVector;
		float ZOffset = 0.f;
		bool bIsFallback = false;
	};

	FMGC_PieceVisualMetrics GetPieceMetrics(EMGC_ChessRank Rank, bool bFallback, float SquareSize, float PieceScale)
	{
		FMGC_PieceVisualMetrics Metrics;
		Metrics.bIsFallback = bFallback;
		if (!bFallback)
		{
			const float BaseScale = (SquareSize / CgcNativeSquareSize) * PieceScale;
			Metrics.Scale = FVector(BaseScale);
			Metrics.ZOffset = SquareSize * 0.08f;
			return Metrics;
		}

		const float M = (SquareSize / 100.f) * PieceScale;
		switch (Rank)
		{
		case EMGC_ChessRank::Pawn:
			Metrics.Scale = FVector(0.50f, 0.50f, 0.45f) * M;
			break;
		case EMGC_ChessRank::Rook:
			Metrics.Scale = FVector(0.62f, 0.62f, 0.60f) * M;
			break;
		case EMGC_ChessRank::Knight:
			Metrics.Scale = FVector(0.55f, 0.55f, 0.70f) * M;
			break;
		case EMGC_ChessRank::Bishop:
			Metrics.Scale = FVector(0.50f, 0.50f, 0.80f) * M;
			break;
		case EMGC_ChessRank::Queen:
			Metrics.Scale = FVector(0.65f, 0.65f, 0.90f) * M;
			break;
		case EMGC_ChessRank::King:
			Metrics.Scale = FVector(0.68f, 0.68f, 0.96f) * M;
			break;
		default:
			Metrics.Scale = FVector(0.50f, 0.50f, 0.50f) * M;
			break;
		}

		// 引擎基础几何体轴心在体心([-50, +50])，Z 偏移 = 50 * Scale.Z 使底部紧贴棋盘
		Metrics.ZOffset = 50.f * Metrics.Scale.Z + (SquareSize * 0.01f);
		return Metrics;
	}

	UStaticMesh* LoadPieceMeshWithFallback(const TArray<TSoftObjectPtr<UStaticMesh>>& Catalog, int32 MeshIndex, EMGC_ChessRank Rank, bool& bOutUsedFallback)
	{
		bOutUsedFallback = false;
		if (Catalog.IsValidIndex(MeshIndex))
		{
			if (UStaticMesh* Mesh = Catalog[MeshIndex].LoadSynchronous()) return Mesh;
		}
		bOutUsedFallback = true;
		return LoadObject<UStaticMesh>(nullptr, MGC_ChessAssets::GetFallbackMeshPath(Rank));
	}
}

AMGC_ChessBoardActor::AMGC_ChessBoardActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false; // 仅在行棋动画期间开启 Tick
	bReplicates = true;
	SetReplicateMovement(true); // 棋盘生成变换复制到客户端（非原点放置必须）
	bAlwaysRelevant = true;
	NetDormancy = DORM_Never;

	BoardRoot = CreateDefaultSubobject<USceneComponent>(TEXT("BoardRoot"));
	SetRootComponent(BoardRoot);

	BaseComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Base"));
	BaseComponent->SetupAttachment(BoardRoot);
}

void AMGC_ChessBoardActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(AMGC_ChessBoardActor, RepSquares, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_ChessBoardActor, RepCurrentPlayer, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_ChessBoardActor, RepGameOver, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_ChessBoardActor, RepReason, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_ChessBoardActor, RepWinner, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_ChessBoardActor, RepHighlights, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_ChessBoardActor, RepSelectedIndex, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_ChessBoardActor, RepMoveList, COND_None);
	DOREPLIFETIME_CONDITION(AMGC_ChessBoardActor, bCheckOnCurrentSide, COND_None);
}

void AMGC_ChessBoardActor::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	// 所有端自读设置分区（CGC 模式）：服务端/客户端确定性一致，分区改动无需复制即到达各端；
	// 同时修复"GameMode 注入发生在方格构建之后、尺寸覆盖不生效"的顺序问题
	if (const UMGC_MinigameSettings* Settings = LoadObject<UMGC_MinigameSettings>(nullptr, UMGC_MinigameSettings::DefaultCollectionPath))
	{
		if (const UMGC_ChessSettingSection* Section = Settings->FindSection<UMGC_ChessSettingSection>())
		{
			SquareSize = Section->SquareSize;
			PieceScale = Section->PieceScale;
			SquareMesh = Section->SquareMesh;
			// 棋子网格目录与服务端 SpawnBoard 同源、无条件应用：
			// 类默认值已预填 CGC 目录（恒非空），旧的"仅空才应用"守卫是死分支，
			// 会导致纯客户端永远渲染类默认皮而与服务端换皮分裂（BUG-4）
			WhitePieceMeshes = Section->WhitePieceMeshes;
			BlackPieceMeshes = Section->BlackPieceMeshes;
		}
	}

	if (SquareComponents.Num() > 0) return;

	const int32 Rows = 8;
	const int32 Cols = 8;
	UStaticMesh* Mesh = SquareMesh.LoadSynchronous();
	if (!Mesh) Mesh = LoadObject<UStaticMesh>(nullptr, MGC_ChessAssets::FallbackPlane);

	for (int32 Index = 0; Index < Rows * Cols; ++Index)
	{
		UStaticMeshComponent* Square = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("Square_%d"), Index));
		Square->SetupAttachment(BoardRoot);
		Square->SetStaticMesh(Mesh);
		Square->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Square->SetRelativeLocation(GetLocalSquareOffset(Index));
		Square->RegisterComponent();
		SquareComponents.Add(Square);

		if (Square->GetStaticMesh())
		{
			const float Scale = ComputeFitScale(Square->GetStaticMesh(), SquareSize, SquareSize / 100.f);
			Square->SetWorldScale3D(FVector(Scale));
		}
	}

	// 底座（引擎 Cube 兜底，配合缩放做棋盘托盘）
	UStaticMesh* Base = BaseMesh.LoadSynchronous();
	if (Base)
	{
		BaseComponent->SetStaticMesh(Base);
		const float Margin = SquareSize * 0.5f;
		BaseComponent->SetRelativeLocation(FVector(0.f, 0.f, -SquareSize * 0.25f));
		BaseComponent->SetWorldScale3D(FVector(
			(Cols * SquareSize + Margin) / 100.f,
			(Rows * SquareSize + Margin) / 100.f,
			(SquareSize * 0.5f) / 100.f));
	}

	bVisualsBuilt = true;
	ApplySquareColors();
}

void AMGC_ChessBoardActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// 房间观察解绑（AI 接管本地检测源；房关/回大厅时棋盘先于房间销毁的防御性清理）
	if (bRoomObserversBound)
	{
		if (AMGC_RoomState* Room = AMGC_RoomState::Get(this))
		{
			Room->OnSeatsUpdated.RemoveAll(this);
			Room->OnPhaseChanged.RemoveAll(this);
		}
		bRoomObserversBound = false;
	}
	Super::EndPlay(EndPlayReason);
}

FVector AMGC_ChessBoardActor::GetLocalSquareOffset(int32 Index) const
{
	// 头文件外的兜底实现（OnConstruction 阶段 Rules 尚为默认 8×8）
	const int32 Cols = FMath::Max(Rules.Cols, 8);
	const int32 Rows = FMath::Max(Rules.Rows, 8);
	const int32 Row = Index / Cols;
	const int32 Col = Index % Cols;
	// 行 0（黑方底线）在 +Y，白方底线在 -Y：座位 0（白，-Y 侧）面向 +Y 即面向黑方
	const float Y = ((Rows - 1) - Row - (Rows - 1) * 0.5f) * SquareSize;
	const float X = (Col - (Cols - 1) * 0.5f) * SquareSize;
	return FVector(X, Y, 0.f);
}

FVector AMGC_ChessBoardActor::GetSquareWorldLocation(int32 Index) const
{
	return GetActorTransform().TransformPosition(GetLocalSquareOffset(Index));
}

int32 AMGC_ChessBoardActor::GetIndexFromWorldLocation(const FVector& WorldLocation) const
{
	// 注意：不能以 Rules.Squares 判空——客户端上 Rules 为默认构造（Squares 空），
	// 但格子映射只需要行列数（8×8 固定），否则客户端所有点击都会被吞掉
	if (!RootComponent) return INDEX_NONE;
	if (SquareSize <= KINDA_SMALL_NUMBER) return INDEX_NONE;

	const FVector Local = GetActorTransform().InverseTransformPosition(WorldLocation);
	const int32 Col = FMath::FloorToInt32((Local.X / SquareSize) + Rules.Cols * 0.5f);
	const float FlippedRows = (Local.Y / SquareSize) + Rules.Rows * 0.5f;
	const int32 Row = Rules.Rows - 1 - FMath::FloorToInt32(FlippedRows);

	if (Rules.InBoard(Row, Col)) return Rules.ToIndex(Row, Col);
	return INDEX_NONE;
}

void AMGC_ChessBoardActor::InitBoard()
{
	if (!HasAuthority()) return;

	// 重新计算并应用方格网格与位置（支持 GameMode 在 SpawnActor 之后注入的 Section 配置覆盖）
	const int32 Rows = 8;
	const int32 Cols = 8;
	if (SquareComponents.Num() == Rows * Cols)
	{
		UStaticMesh* Mesh = SquareMesh.LoadSynchronous();
		if (!Mesh) Mesh = LoadObject<UStaticMesh>(nullptr, MGC_ChessAssets::FallbackPlane);
		for (int32 Index = 0; Index < Rows * Cols; ++Index)
		{
			if (UStaticMeshComponent* Square = SquareComponents[Index])
			{
				if (Mesh && Square->GetStaticMesh() != Mesh) Square->SetStaticMesh(Mesh);
				Square->SetRelativeLocation(GetLocalSquareOffset(Index));
				if (Square->GetStaticMesh())
				{
					const float Scale = ComputeFitScale(Square->GetStaticMesh(), SquareSize, SquareSize / 100.f);
					Square->SetWorldScale3D(FVector(Scale));
				}
			}
		}
		if (BaseComponent && BaseComponent->GetStaticMesh())
		{
			const float Margin = SquareSize * 0.5f;
			BaseComponent->SetRelativeLocation(FVector(0.f, 0.f, -SquareSize * 0.25f));
			BaseComponent->SetWorldScale3D(FVector(
				(Cols * SquareSize + Margin) / 100.f,
				(Rows * SquareSize + Margin) / 100.f,
				(SquareSize * 0.5f) / 100.f));
		}
	}

	Rules = FMGC_ChessRules::MakeStandard();
	LastPresentedMoveCount = 0;
	if (VictimVisualComp)
	{
		VictimVisualComp->DestroyComponent();
		VictimVisualComp = nullptr;
	}
	SyncRepState();
}

bool AMGC_ChessBoardActor::ServerTryMove(int32 PlayerIndex, int32 SquareIndex, EMGC_ChessRank Promotion)
{
	if (!HasAuthority() || RepGameOver || !Rules.IsValidIndex(SquareIndex)) return false;
	if (PlayerIndex != 0 && PlayerIndex != 1)
	{
		return false; // 观战者
	}
	if (Rules.CurrentPlayer != PlayerIndex)
	{
		return false; // 轮次
	}

	// 首点初始化：TMap 新建条目值默认构造为 0（= a8 格）会造成"幻影选中 0"，
	// 必须显式以 INDEX_NONE 起步（BUG-2）
	int32* FoundSelected = SelectedIndexByPlayer.Find(PlayerIndex);
	if (!FoundSelected)
	{
		FoundSelected = &SelectedIndexByPlayer.Add(PlayerIndex, INDEX_NONE);
	}
	int32& Selected = *FoundSelected;

	// 第一次点击：选择己方有合法走位的棋子
	if (Selected == INDEX_NONE || !Rules.IsValidIndex(Selected))
	{
		const FMGC_ChessPiece& Piece = Rules.Squares[SquareIndex];
		if (Piece.IsEmpty() || Piece.PlayerIndex != PlayerIndex) return false;

		TArray<int32> Legal;
		TArray<int32> Special;
		TArray<int32> Moves = Rules.GetPieceMoves(SquareIndex, &Special);
		for (int32 To : Moves)
		{
			if (Rules.IsLegalMove(SquareIndex, To))
			{
				Legal.Add(To);
			}
		}
		for (int32 To : Special)
		{
			if (Rules.IsLegalMove(SquareIndex, To))
			{
				Legal.Add(To);
			}
		}
		if (Legal.Num() == 0) return false;

		Selected = SquareIndex;
		RepSelectedIndex = SquareIndex;
		RepHighlights = Legal;
		ApplySquareColors();
		OnStateChanged.Broadcast(); // 选中态直达复制属性（不经 SyncRepState）：显式广播供 HUD/升变提示刷新
		return true;
	}

	// 再次点击选中格：取消选择
	if (Selected == SquareIndex)
	{
		Selected = INDEX_NONE;
		RepSelectedIndex = INDEX_NONE;
		RepHighlights.Reset();
		ApplySquareColors();
		OnStateChanged.Broadcast(); // 取消选中同样广播（升变提示随高亮清空而隐藏）
		return true;
	}

	// 点击另一己方棋子：改选
	const FMGC_ChessPiece& Target = Rules.Squares[SquareIndex];
	if (!Target.IsEmpty() && Target.PlayerIndex == PlayerIndex)
	{
		Selected = INDEX_NONE;
		RepSelectedIndex = INDEX_NONE;
		RepHighlights.Reset();
		return ServerTryMove(PlayerIndex, SquareIndex);
	}

	// 尝试走子（升变等级由 PC 数字键选择传入；Rules 对非法等级回退为后，非升变走子忽略）
	FMGC_ChessMove Move;
	if (!Rules.TryApplyMove(Selected, SquareIndex, Promotion, &Move)) return false;

	Selected = INDEX_NONE;
	RepSelectedIndex = INDEX_NONE;
	SyncRepState();
	return true;
}

void AMGC_ChessBoardActor::ServerResignSeat(int32 SeatIndex)
{
	// 仅服务端、仅两个棋方席位（0=白 1=黑）可认输；观战/非法席位拒绝
	if (!HasAuthority() || (SeatIndex != 0 && SeatIndex != 1)) return;
	if (Rules.bGameOver)
	{
		return; // 对局已结束，不重复终局
	}

	Rules.Resign(SeatIndex, EMGC_ChessGameOverReason::Resign);
	SyncRepState(); // 广播终局（RepWinner = 对方）→ ChessGameMode::HandleBoardGameOver → 框架结算
}

void AMGC_ChessBoardActor::ClearSeatSelection(int32 PlayerIndex)
{
	SelectedIndexByPlayer.Remove(PlayerIndex);
	RepSelectedIndex = INDEX_NONE;
	RepHighlights.Reset();

	if (HasAuthority())
	{
		// 服务端：随全量状态刷新复位并广播（选中/高亮清空随复制到达各端）
		SyncRepState();
	}
	else
	{
		// 防御路径：非权威端仅本地刷新格子颜色（本函数正常只在服务端生命周期钩子里调用）
		ApplySquareColors();
	}
}

void AMGC_ChessBoardActor::SyncRepState()
{
	RepSquares = Rules.Squares;
	RepCurrentPlayer = Rules.CurrentPlayer;
	RepGameOver = Rules.bGameOver;
	RepReason = Rules.GameOverReason;
	RepWinner = Rules.WinnerPlayer;
	RepMoveList = Rules.MoveList;
	RepHighlights.Reset();
	RepSelectedIndex = INDEX_NONE;

	// 将军警示（服务端权威计算）：走子后新行动方的王是否被攻击
	// （= IsSquareAttacked(FindKing(CurrentPlayer), 对方)，Rules.IsKingSafe 即该语义）；终局不再警示
	bCheckOnCurrentSide = !Rules.bGameOver && !Rules.IsKingSafe(Rules.CurrentPlayer);

	RebuildPieceVisuals();
	ApplySquareColors();
	PresentBoardFeedback(); // 服务端路径（监听主机/单机同屏可见；纯客户端经 OnRep 驱动）
	OnStateChanged.Broadcast();

	if (Rules.bGameOver)
	{
		OnGameOver.Broadcast(Rules.GameOverReason, Rules.WinnerPlayer);
	}
}

void AMGC_ChessBoardActor::OnRep_Squares()
{
	RebuildPieceVisuals();
	ApplySquareColors();
	PresentBoardFeedback(); // 同一复制束内 bCheckOnCurrentSide/RepCurrentPlayer 已先应用，可安全一并播报
	OnStateChanged.Broadcast();
}

void AMGC_ChessBoardActor::OnRep_Highlights()
{
	ApplySquareColors();
	OnStateChanged.Broadcast(); // 选中/高亮变化（选中棋子/取消）驱动升变提示等本地 HUD 刷新
}

void AMGC_ChessBoardActor::OnRep_CurrentPlayer()
{
	PresentBoardFeedback();
}

void AMGC_ChessBoardActor::OnRep_CheckOnCurrentSide()
{
	PresentBoardFeedback(); // 连续将军时 bool 可能不翻转：由 RepMoveList 步数哨兵保证逐次播报
}

void AMGC_ChessBoardActor::OnRep_MoveList()
{
	TriggerMovePresentationIfNeeded();
	ApplySquareColors(); // 上一步轨迹淡金随记谱更新（与 OnRep_Squares 双保险）
	PresentBoardFeedback();
	OnStateChanged.Broadcast();
}

void AMGC_ChessBoardActor::RebuildPieceVisuals()
{
	// 首帧哨兵（BUG-5）：本端首次重建（中途加入/重连的初始复制）时，
	// 历史最后一手视为已呈现——不回放旧动画、不产生幽灵碎石
	if (!bMovePresentationBootstrapped)
	{
		bMovePresentationBootstrapped = true;
		LastPresentedMoveCount = RepMoveList.Num();
	}

	if (VictimVisualComp)
	{
		VictimVisualComp->DestroyComponent();
		VictimVisualComp = nullptr;
	}

	// 吃子表现：若有捕获步（普通吃子 Remove，或兵吃过路兵 SpecialIndex1），在清空旧棋子前先截留被吃棋子组件
	if (bEnableWizardChess3D && RepMoveList.Num() > LastPresentedMoveCount)
	{
		const FMGC_ChessMove& LastMove = RepMoveList.Last();
		const bool bEnPassantCapture = (LastMove.Rank == EMGC_ChessRank::Pawn && RepSquares.IsValidIndex(LastMove.SpecialIndex1));
		const int32 VictimSquare = (LastMove.MoveType == EMGC_ChessMoveType::Remove)
			? LastMove.DestinationIndex
			: (bEnPassantCapture ? LastMove.SpecialIndex1 : INDEX_NONE);

		if (RepSquares.IsValidIndex(VictimSquare))
		{
			const FVector Expected2D = GetLocalSquareOffset(VictimSquare);
			for (int32 i = PieceComponents.Num() - 1; i >= 0; --i)
			{
				UStaticMeshComponent* Comp = PieceComponents[i];
				if (Comp && FVector2D(Comp->GetRelativeLocation()).Equals(FVector2D(Expected2D), 5.f))
				{
					VictimVisualComp = Comp;
					PieceComponents.RemoveAt(i);
					break;
				}
			}
		}
	}

	for (UStaticMeshComponent* Piece : PieceComponents)
	{
		if (Piece) Piece->DestroyComponent();
	}
	PieceComponents.Reset();

	for (int32 Index = 0; Index < RepSquares.Num(); ++Index)
	{
		const FMGC_ChessPiece& Piece = RepSquares[Index];
		if (Piece.IsEmpty())
		{
			continue;
		}

		// Rank → 网格（Pawn..King 连续区段，下标 Rank-1）
		const int32 MeshIndex = static_cast<int32>(Piece.Rank) - 1;
		const TArray<TSoftObjectPtr<UStaticMesh>>& Catalog = Piece.PlayerIndex == 0 ? WhitePieceMeshes : BlackPieceMeshes;

		bool bUsedFallback = false;
		UStaticMesh* Mesh = LoadPieceMeshWithFallback(Catalog, MeshIndex, Piece.Rank, bUsedFallback);
		if (!Mesh) continue;

		const FMGC_PieceVisualMetrics Metrics = GetPieceMetrics(Piece.Rank, bUsedFallback, SquareSize, PieceScale);

		UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this, *FString::Printf(TEXT("Piece_%d"), Index));
		Comp->SetupAttachment(BoardRoot);
		Comp->SetStaticMesh(Mesh);
		Comp->SetRelativeLocation(GetLocalSquareOffset(Index) + FVector(0.f, 0.f, Metrics.ZOffset));
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetWorldScale3D(Metrics.Scale);
		Comp->RegisterComponent();

		if (bUsedFallback)
		{
			static const FLinearColor WhitePieceColor(0.88f, 0.85f, 0.80f, 1.0f);
			static const FLinearColor BlackPieceColor(0.12f, 0.12f, 0.14f, 1.0f);
			const FLinearColor& PieceColor = (Piece.PlayerIndex == 0) ? WhitePieceColor : BlackPieceColor;

			UMaterialInterface* BaseMat = Comp->GetMaterial(0);
			if (!BaseMat) BaseMat = LoadObject<UMaterialInterface>(nullptr, MGC_ChessAssets::FallbackMaterial);
			if (BaseMat)
			{
				if (UMaterialInstanceDynamic* MID = Comp->CreateDynamicMaterialInstance(0, BaseMat))
				{
					MID->SetVectorParameterValue(TEXT("Color"), PieceColor);
					MID->SetVectorParameterValue(TEXT("color"), PieceColor);
				}
			}
		}

		PieceComponents.Add(Comp);
	}

	TriggerMovePresentationIfNeeded();
}

void AMGC_ChessBoardActor::TriggerMovePresentationIfNeeded()
{
	// 首帧哨兵与 RebuildPieceVisuals 共用：防 RepMoveList 先于 RepSquares 到达时把历史步当新步
	if (!bMovePresentationBootstrapped)
	{
		bMovePresentationBootstrapped = true;
		LastPresentedMoveCount = RepMoveList.Num();
	}

	if (!bEnableWizardChess3D || !UMGC_DeveloperSettings::GetActiveConfig().bEnableChessWizard3DVisuals || RepMoveList.Num() <= LastPresentedMoveCount)
	{
		LastPresentedMoveCount = RepMoveList.Num();
		return;
	}

	const FMGC_ChessMove& LastMove = RepMoveList.Last();
	LastPresentedMoveCount = RepMoveList.Num();

	if (!RepSquares.IsValidIndex(LastMove.StartIndex) || !RepSquares.IsValidIndex(LastMove.DestinationIndex)) return;

	// 找到刚刚落位在 DestinationIndex 上的棋子组件
	const FVector Target2D = GetLocalSquareOffset(LastMove.DestinationIndex);
	AnimatingPieceComp = nullptr;
	for (UStaticMeshComponent* Comp : PieceComponents)
	{
		if (Comp && FVector2D(Comp->GetRelativeLocation()).Equals(FVector2D(Target2D), 5.f))
		{
			AnimatingPieceComp = Comp;
			break;
		}
	}
	if (!AnimatingPieceComp) return;

	const bool bEnPassantCapture = (LastMove.Rank == EMGC_ChessRank::Pawn && RepSquares.IsValidIndex(LastMove.SpecialIndex1));
	AnimEndLocalPos = AnimatingPieceComp->GetRelativeLocation();
	AnimStartLocalPos = GetLocalSquareOffset(LastMove.StartIndex) + FVector(0.f, 0.f, AnimEndLocalPos.Z);
	AnimTargetIndex = bEnPassantCapture ? LastMove.SpecialIndex1 : LastMove.DestinationIndex;
	AnimMovingRank = LastMove.Rank;
	bPendingShatter = (LastMove.MoveType == EMGC_ChessMoveType::Remove || bEnPassantCapture);
	bShatterTriggered = false;
	MoveAnimElapsed = 0.f;
	bAnimatingMove = true;

	AnimatingPieceComp->SetRelativeLocation(AnimStartLocalPos);
	SetActorTickEnabled(true);
}

void AMGC_ChessBoardActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bAnimatingMove || !AnimatingPieceComp)
	{
		if (VictimVisualComp)
		{
			VictimVisualComp->DestroyComponent();
			VictimVisualComp = nullptr;
		}
		SetActorTickEnabled(false);
		return;
	}

	MoveAnimElapsed += DeltaSeconds;
	const float Duration = FMath::Max(MoveAnimDuration, 0.1f);
	const float Alpha = FMath::Clamp(MoveAnimElapsed / Duration, 0.f, 1.f);
	// SmoothStep 缓入缓出，吃子时加速冲刺
	const float SmoothAlpha = bPendingShatter ? FMath::InterpEaseIn(0.f, 1.f, Alpha, 1.8f) : FMath::SmoothStep(0.f, 1.f, Alpha);

	FVector CurrentPos = FMath::Lerp(AnimStartLocalPos, AnimEndLocalPos, SmoothAlpha);
	// 骑士（Knight）跃起抛物线弧度，其余棋子沿石盘滑行
	if (AnimMovingRank == EMGC_ChessRank::Knight)
	{
		CurrentPos.Z += FMath::Sin(Alpha * PI) * (SquareSize * 0.65f);
	}
	AnimatingPieceComp->SetRelativeLocation(CurrentPos);

	// 冲锋至 80% 路程（撞击瞬间）引爆目标格石雕碎裂物理并粉碎被吃棋子
	if (bPendingShatter && !bShatterTriggered && Alpha >= 0.8f)
	{
		bShatterTriggered = true;
		if (UWorld* World = GetWorld())
		{
			const FVector WorldImpactPos = GetSquareWorldLocation(AnimTargetIndex);
			const FVector WorldAttackDir = GetActorTransform().TransformVectorNoScale(AnimEndLocalPos - AnimStartLocalPos);
			if (AMGC_ChessShatterFxActor* Shatter = World->SpawnActor<AMGC_ChessShatterFxActor>(
				AMGC_ChessShatterFxActor::StaticClass(), WorldImpactPos, FRotator::ZeroRotator))
			{
				UMaterialInterface* ShatterMat = VictimVisualComp ? VictimVisualComp->GetMaterial(0) : (AnimatingPieceComp ? AnimatingPieceComp->GetMaterial(0) : nullptr);
				Shatter->InitShatter(WorldAttackDir, SquareSize, ShatterMat);
			}
		}
		if (VictimVisualComp)
		{
			VictimVisualComp->DestroyComponent();
			VictimVisualComp = nullptr;
		}
	}

	if (Alpha >= 1.f)
	{
		AnimatingPieceComp->SetRelativeLocation(AnimEndLocalPos);
		bAnimatingMove = false;
		AnimatingPieceComp = nullptr;
		if (VictimVisualComp)
		{
			VictimVisualComp->DestroyComponent();
			VictimVisualComp = nullptr;
		}
		SetActorTickEnabled(false);
	}
}

void AMGC_ChessBoardActor::ApplySquareColors()
{
	// 仅当前行动方玩家或观众可见高亮与选中（避免向对手泄露思考/选子意图）
	bool bShowHighlights = true;
	if (UWorld* World = GetWorld())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (AMGC_PlayerStateBase* PS = PC->GetPlayerState<AMGC_PlayerStateBase>())
			{
				if (PS->SeatIndex != INDEX_NONE && PS->SeatIndex != RepCurrentPlayer) bShowHighlights = false;
			}
		}
	}

	for (int32 Index = 0; Index < SquareComponents.Num(); ++Index)
	{
		UStaticMeshComponent* Square = SquareComponents[Index];
		if (!Square) continue;

		if (!SquareMids.IsValidIndex(Index)) SquareMids.SetNum(Index + 1); // 首次/扩容：补齐槽位（空指针占位）
		if (!SquareMids[Index])
		{
			UMaterialInterface* Source = Square->GetMaterial(0);
			if (!Source) continue;
			SquareMids[Index] = Square->CreateDynamicMaterialInstance(0, Source);
		}

		UMaterialInstanceDynamic* Mid = SquareMids[Index];
		if (!Mid) continue;

		const int32 Cols = FMath::Max(Rules.Cols, 8);
		const int32 Row = Index / Cols;
		const int32 Col = Index % Cols;
		FLinearColor Color = ((Row + Col) % 2 == 0) ? LightSquareColor : DarkSquareColor;

		// 上一步轨迹：记谱最后一手的起止两格染淡金（本端表现；高亮/选中色优先级更高，随后的分支覆盖）
		if (RepMoveList.Num() > 0)
		{
			const FMGC_ChessMove& LastMove = RepMoveList.Last();
			if (LastMove.StartIndex == Index || LastMove.DestinationIndex == Index)
			{
				Color = LastMoveColor;
			}
		}

		if (bShowHighlights)
		{
			if (RepHighlights.Contains(Index)) Color = HighlightColor;
			if (RepSelectedIndex == Index) Color = SelectedColor;
		}

		Mid->SetVectorParameterValue(ColorParamName, Color);
	}
}

void AMGC_ChessBoardActor::PresentBoardFeedback()
{
	// 终局后不再播报回合/将军（终局表现归结算流程）；同步哨兵防后续无操作 SyncRepState 补播
	if (RepGameOver)
	{
		LastAnnouncedPlayer = RepCurrentPlayer;
		return;
	}

	BindRoomStateObserversIfNeeded();

	// ---- 回合横幅（OnRep_CurrentPlayer / SyncRepState 驱动；按本地哨兵去重） ----
	if ((RepCurrentPlayer == 0 || RepCurrentPlayer == 1) && RepCurrentPlayer != LastAnnouncedPlayer)
	{
		LastAnnouncedPlayer = RepCurrentPlayer;

		if (!IsChessSeatActivelyOccupied(RepCurrentPlayer))
		{
			if (!bAITakeoverAnnounced[RepCurrentPlayer])
			{
				// 断线/空位席位的 AI 接管时刻：灰字接管横幅替代本回合黑白横幅
				bAITakeoverAnnounced[RepCurrentPlayer] = true;
				SpawnCenterBanner(this,
					FText::FromString(FString::Printf(TEXT("AI TAKING OVER SEAT %d"), RepCurrentPlayer)),
					AITakeoverColor);
				return;
			}
			// 已播报过接管：该 AI 席位后续回合回落常规黑白横幅（保留轮次感知）
		}
		else
		{
			bAITakeoverAnnounced[RepCurrentPlayer] = false; // 重连/入座复位，再次断线可重新播报
		}

		SpawnCenterBanner(this,
			RepCurrentPlayer == 0 ? FText::FromString(TEXT("WHITE TURN")) : FText::FromString(TEXT("BLACK TURN")),
			RepCurrentPlayer == 0 ? FLinearColor::White : BlackTurnColor);
	}

	// ---- 将军警示（红字；按记谱步数去重——连续将军 bool 不翻转也能逐次播报） ----
	if (bCheckOnCurrentSide && RepMoveList.Num() != LastCheckAnnouncedMoveCount)
	{
		LastCheckAnnouncedMoveCount = RepMoveList.Num();
		SpawnCenterBanner(this, FText::FromString(TEXT("CHECK!")), CheckColor);
	}
}

void AMGC_ChessBoardActor::BindRoomStateObserversIfNeeded()
{
	if (bRoomObserversBound) return;

	// 房间尚未复制到位（纯客户端早期）：下次表现调用再试
	AMGC_RoomState* Room = AMGC_RoomState::Get(this);
	if (!Room) return;

	bRoomObserversBound = true;
	Room->OnSeatsUpdated.AddDynamic(this, &AMGC_ChessBoardActor::HandleRoomStateChangedLocal);
	Room->OnPhaseChanged.AddDynamic(this, &AMGC_ChessBoardActor::HandleRoomPhaseChangedLocal);
	HandleRoomStateChangedLocal(); // 绑定即刻按当前快照评估（开局空席位/已断线席位的接管播报）
}

void AMGC_ChessBoardActor::HandleRoomPhaseChangedLocal(EMGC_RoomPhase NewPhase)
{
	HandleRoomStateChangedLocal(); // 阶段到达 Playing（开局）即评估空席位 AI 接管
}

void AMGC_ChessBoardActor::HandleRoomStateChangedLocal()
{
	if (RepGameOver) return;

	const AMGC_RoomState* Room = AMGC_RoomState::Get(this);
	if (!Room || Room->Phase != EMGC_RoomPhase::Playing) return;

	// Playing 阶段席位断线/空位 → 服务端 AI 接管该席位（ChessGameMode Tick 调度）：本地灰字播报一次
	for (int32 Seat = 0; Seat < 2; ++Seat)
	{
		if (IsChessSeatActivelyOccupied(Seat))
		{
			bAITakeoverAnnounced[Seat] = false; // 重连/入座复位
			continue;
		}
		if (!bAITakeoverAnnounced[Seat])
		{
			bAITakeoverAnnounced[Seat] = true;
			SpawnCenterBanner(this,
				FText::FromString(FString::Printf(TEXT("AI TAKING OVER SEAT %d"), Seat)),
				AITakeoverColor);
		}
	}
}

bool AMGC_ChessBoardActor::IsChessSeatActivelyOccupied(int32 SeatIndex) const
{
	const AMGC_RoomState* Room = AMGC_RoomState::Get(this);
	if (!Room || !Room->Seats.IsValidIndex(SeatIndex))
	{
		return true; // 房间未达/席位非法：按真人占用处理，防误报 AI 接管
	}
	const EMGC_PlayerSlotState State = Room->Seats[SeatIndex].State;
	return State == EMGC_PlayerSlotState::Occupied || State == EMGC_PlayerSlotState::Ready;
}
