// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Types/MGC_Types.h"
#include "Types/MGC_ChessTypes.h"
#include "Solvers/MGC_ChessRules.h"
#include "MGC_ChessBoardActor.generated.h"

class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class AMGC_PlayerStateBase;

/** 终局（服务端与客户端均触发） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMGC_OnChessGameOver, EMGC_ChessGameOverReason, Reason, int32, WinnerPlayer);

/** 棋盘状态变化（OnRep 驱动；客户端可用于刷新 HUD） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMGC_OnChessStateChanged);

/**
 * C++ 国际象棋棋盘（CGCV3 蓝图棋盘栈的 C++ 替代）。
 *
 * - 规则全部在 FMGC_ChessRules（纯 C++）；本 Actor 负责：复制状态、视觉呈现、点击路由
 * - 服务端权威：ServerTryMove 由 ChessPlayerController 的 RPC 调入，按 PlayerIndex（=框架席位号，
 *   0=白 1=黑）校验轮次与归属
 * - 表现：方格/棋子静态网格组件本地重建（OnRep / 服务端初始化后各端自建）；
 *   网格默认引用 CGC 的 3D_Art 资产（方格 + 12 个棋子网格），可整体替换
 * - 高亮：RepHighlights 复制当前选中棋子的合法走位（观战者同样可见）
 */
UCLASS(Blueprintable)
class MINIGAMECOLLECTION_API AMGC_ChessBoardActor : public AActor
{
	GENERATED_BODY()

public:
	AMGC_ChessBoardActor();

	virtual void Tick(float DeltaSeconds) override;

	/** 是否启用 Gemini 4 Argon《Wizard Chess 3D》动态行棋与吃子碎石物理 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|Chess|Wizard3D")
	bool bEnableWizardChess3D = true;

	/** 行棋滑行/冲锋动画时长（秒） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MGC|Chess|Wizard3D", meta = (ClampMin = "0.1"))
	float MoveAnimDuration = 0.38f;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FMGC_ChessBoardClientVisualsTest;
#endif

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ---------------- 服务端流程 ----------------

	/** 初始化经典 8×8 开局（权威端，开局时调用一次） */
	void InitBoard();

	/**
	 * 点击路由（权威端）：空点/己方棋子=选择（高亮合法走位），目标格=尝试走子。
	 * @param PlayerIndex 框架席位号（0=白 1=黑）；观战者（INDEX_NONE）被拒绝
	 * @param Promotion 兵到底线升变的目标等级（1=Q 2=R 3=B 4=N 由 PC 数字键选择）；
	 *                  非法等级由 Rules.TryApplyMove 回退为后，非升变走子忽略该参数
	 * @return 本点击是否产生了有效选择或走子
	 */
	bool ServerTryMove(int32 PlayerIndex, int32 SquareIndex, EMGC_ChessRank Promotion = EMGC_ChessRank::Queen);

	/**
	 * 服务端：指定棋方认输终局（断线宽限到期座位释放时由 ChessGameMode 调用）。
	 * 内部走 Rules.Resign → SyncRepState 广播终局，胜方 = 对方；非法席位/已终局为空操作。
	 */
	void ServerResignSeat(int32 SeatIndex);

	/**
	 * 服务端：清除指定席位的选中残留（重连恢复成功 / 座位释放时由 ChessGameMode 调用）。
	 * 清 TMap 条目 + 复位 RepSelectedIndex/RepHighlights + SyncRepState，防残留选中一击误走子。
	 */
	void ClearSeatSelection(int32 PlayerIndex);

	const FMGC_ChessRules& GetRules() const { return Rules; }

	// ---------------- 复制状态（客户端表现源） ----------------

	UPROPERTY(ReplicatedUsing = OnRep_Squares, BlueprintReadOnly, Category = "MGC|Chess")
	TArray<FMGC_ChessPiece> RepSquares;

	UPROPERTY(ReplicatedUsing = OnRep_CurrentPlayer, BlueprintReadOnly, Category = "MGC|Chess")
	int32 RepCurrentPlayer = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Chess")
	bool RepGameOver = false;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Chess")
	EMGC_ChessGameOverReason RepReason = EMGC_ChessGameOverReason::None;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Chess")
	int32 RepWinner = INDEX_NONE;

	/** 当前选中棋子的合法走位（服务端写入；选择/走子后清空） */
	UPROPERTY(ReplicatedUsing = OnRep_Highlights, BlueprintReadOnly, Category = "MGC|Chess")
	TArray<int32> RepHighlights;

	/** 当前选中格（仅行动方能有选择；观战者/客户端高亮源） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Chess")
	int32 RepSelectedIndex = INDEX_NONE;

	/** 已走步数（记谱/表现） */
	UPROPERTY(ReplicatedUsing = OnRep_MoveList, BlueprintReadOnly, Category = "MGC|Chess")
	TArray<FMGC_ChessMove> RepMoveList;

	/**
	 * 将军警示（服务端走子后按"新行动方的王是否被攻击"计算，等价 IsSquareAttacked(FindKing(next))；
	 * 客户端 OnRep 驱动 CHECK! 红字横幅）。
	 */
	UPROPERTY(ReplicatedUsing = OnRep_CheckOnCurrentSide, BlueprintReadOnly, Category = "MGC|Chess")
	bool bCheckOnCurrentSide = false;

	UPROPERTY(BlueprintAssignable, Category = "MGC|Chess")
	FMGC_OnChessGameOver OnGameOver;

	UPROPERTY(BlueprintAssignable, Category = "MGC|Chess")
	FMGC_OnChessStateChanged OnStateChanged;

	// ---------------- 表现配置（CGC 资产软引用，可整体替换） ----------------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Chess|Visual")
	float SquareSize = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Chess|Visual")
	TSoftObjectPtr<UStaticMesh> SquareMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/CGCV3/3D_Art/Boards/BasicBoard/Square.Square")));

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Chess|Visual")
	TSoftObjectPtr<UStaticMesh> BaseMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));

	/**
	 * 白方棋子网格，下标 = Rank-1（Pawn..King）；默认引用 CGC GenericPieces 白子。
	 * 注意：非复制属性——客户端依赖类默认值（构造函数填 CGC 目录）渲染棋子。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Chess|Visual")
	TArray<TSoftObjectPtr<UStaticMesh>> WhitePieceMeshes = MGC_ChessAssets::MakeWhiteMeshes();

	/** 黑方棋子网格，下标同上（客户端同样依赖类默认值） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Chess|Visual")
	TArray<TSoftObjectPtr<UStaticMesh>> BlackPieceMeshes = MGC_ChessAssets::MakeBlackMeshes();

	/** 棋子整体缩放（相对 SquareSize/100 基准） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MGC|Chess|Visual")
	float PieceScale = 1.f;

	// ---------------- 坐标换算 ----------------

	/** 世界坐标 → 格子号（点击判定）；棋盘范围外返回 INDEX_NONE */
	int32 GetIndexFromWorldLocation(const FVector& WorldLocation) const;

	/** 格子中心世界坐标 */
	FVector GetSquareWorldLocation(int32 Index) const;

	UFUNCTION(BlueprintPure, Category = "MGC|Chess")
	int32 GetRows() const { return Rules.Rows; }

	UFUNCTION(BlueprintPure, Category = "MGC|Chess")
	int32 GetCols() const { return Rules.Cols; }

public:
	UFUNCTION()
	void OnRep_Squares();

	UFUNCTION()
	void OnRep_CurrentPlayer();

	UFUNCTION()
	void OnRep_CheckOnCurrentSide();

	/** 获取棋子网格组件列表（只读） */
	const TArray<TObjectPtr<UStaticMeshComponent>>& GetPieceComponents() const { return PieceComponents; }

protected:
	/** 若有新走步则启动平滑过渡与吃子粉碎表现 */
	void TriggerMovePresentationIfNeeded();

	/**
	 * 本端棋局反馈横幅（纯本地表现；服务端 SyncRepState 与客户端 OnRep 路径共用）：
	 * - 回合横幅：WHITE TURN / BLACK TURN（白/深灰），按本地哨兵 LastAnnouncedPlayer 去重
	 * - 将军横幅：CHECK!（红），按 RepMoveList 步数去重（连续将军时 bool 不翻转也能逐次播报）
	 * - AI 接管横幅：AI TAKING OVER SEAT N（灰），席位断线/空位时替代该回合横幅播报一次
	 */
	void PresentBoardFeedback();

	/** 惰性绑定房间席位/阶段观察（AI 接管的本地检测源 = 已复制的 RoomState，不新增复制通道） */
	void BindRoomStateObserversIfNeeded();

	/** RoomState.OnSeatsUpdated（两端均触发）：按当前快照播报 AI 接管 */
	UFUNCTION()
	void HandleRoomStateChangedLocal();

	/** RoomState.OnPhaseChanged（OneParam 动态委托签名转发）：与席位变化共用同一评估 */
	UFUNCTION()
	void HandleRoomPhaseChangedLocal(EMGC_RoomPhase NewPhase);

	/** 本地读复制房间：席位是否被真人活跃占用（房间未达/席位非法按占用处理，防误报 AI） */
	bool IsChessSeatActivelyOccupied(int32 SeatIndex) const;

	int32 LastPresentedMoveCount = 0;
	/** 首帧哨兵：本端首次重建表现时把 LastPresentedMoveCount 同步到 RepMoveList.Num()（中途加入/重连不回放历史步） */
	bool bMovePresentationBootstrapped = false;

	// ---------------- 棋局反馈横幅（本端表现哨兵，不复制） ----------------

	/** 回合横幅去重：本端已播报过的行动方 */
	int32 LastAnnouncedPlayer = INDEX_NONE;
	/** 将军横幅去重：本端已播报过的记谱步数 */
	int32 LastCheckAnnouncedMoveCount = INDEX_NONE;
	/** AI 接管横幅去重（席位 0/1 各一；重连入座时复位，可再次播报） */
	bool bAITakeoverAnnounced[2] = { false, false };
	/** 房间席位/阶段委托已绑定哨兵（惰性一次） */
	bool bRoomObserversBound = false;

	bool bAnimatingMove = false;
	float MoveAnimElapsed = 0.f;
	int32 AnimTargetIndex = INDEX_NONE;
	EMGC_ChessRank AnimMovingRank = EMGC_ChessRank::None;
	FVector AnimStartLocalPos = FVector::ZeroVector;
	FVector AnimEndLocalPos = FVector::ZeroVector;
	bool bPendingShatter = false;
	bool bShatterTriggered = false;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> AnimatingPieceComp = nullptr;

	/** 被吃棋子的临时视觉残留（等待进攻棋子冲锋撞击瞬间再粉碎） */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> VictimVisualComp = nullptr;

	UFUNCTION()
	void OnRep_Highlights();

	UFUNCTION()
	void OnRep_MoveList();

	/** Rules → 复制属性（服务端） */
	void SyncRepState();

	/** 依 Rep 状态重建棋子组件（各端） */
	void RebuildPieceVisuals();

	/** 高亮方格颜色（各端本地 MID） */
	void ApplySquareColors();

	/** 行主序 → 本地摆放：白方底线（大行号）位于 -Y 侧，面向 +Y */
	FVector GetLocalSquareOffset(int32 Index) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Chess")
	TObjectPtr<USceneComponent> BoardRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MGC|Chess")
	TObjectPtr<UStaticMeshComponent> BaseComponent;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> SquareComponents;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> PieceComponents;

	/** 每格 MID（color 参数：浅/深/高亮） */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> SquareMids;

	/** 权威端规则状态（客户端仅用 Rep 表现） */
	FMGC_ChessRules Rules;

	/** 服务端：每个玩家的当前选中格 */
	TMap<int32, int32> SelectedIndexByPlayer;

	bool bVisualsBuilt = false;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FMGC_ChessBoardClientVisualsTest;
	friend class FMGC_ChessBoardSeatSelectionTest;
	friend class FMGC_ChessMidJoinNoReplayTest;
	friend class FMGC_ChessWizardChessMovePresentationTest;
#endif
};
