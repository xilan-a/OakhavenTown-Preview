// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_GameModeBase.h"
#include "Types/MGC_ChessTypes.h"
#include "MGC_ChessGameMode.generated.h"

class AMGC_ChessBoardActor;
class UMGC_ChessSettingSection;

/**
 * 《国际象棋（C++ 引擎）》GameMode：CGCV3 蓝图栈的 C++ 替代已就位（FMGC_ChessRules +
 * AMGC_ChessBoardActor），本类只做框架编排：
 * - 大厅入口流程：MGCStart/MGCPlayers URL 选项 → 凑齐人数自动开局（同 Floor/Shooter）
 * - 开局：按设置生成 AMGC_ChessBoardActor 并初始化经典布局；DefaultPawnClass = 桌面视角基类
 * - 结算：棋盘终局（将杀/逼和/认输）→ 胜方 = RepWinner（席位号即棋方：0=白 1=黑）→ 框架结算回大厅
 * - 观战：满员/中途入座转观战（框架能力），只读观棋
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_ChessGameMode : public AMGC_GameModeBase
{
	GENERATED_BODY()

public:
	AMGC_ChessGameMode();

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void HandleMatchHasStarted() override;

	// ---------------- 框架断线契约（AMGC_GameModeBase 虚函数） ----------------

	/** 玩家断线当下（Playing 中）：不终局，保留座位给宽限期内重连；AI 接管提示 UI 归打磨波 */
	virtual void HandleSeatDisconnected(int32 SeatIndex) override;

	/**
	 * 断线宽限到期座位释放：对局未结束则该方认输（ServerResignSeat，胜方 = 对方），
	 * 并清除该席位棋盘选中残留；保留框架默认的"全员断线 → AbortMatchWithReason"。
	 */
	virtual void HandleSeatReleased(int32 SeatIndex) override;

	/** 运行时设置分区（测试/调试用；无分区时为空） */
	const UMGC_ChessSettingSection* GetChessSection() const { return Section; }

	/** 当前棋盘（开局后有效） */
	UFUNCTION(BlueprintPure, Category = "MGC|Chess")
	AMGC_ChessBoardActor* GetBoard() const;

protected:
	virtual bool CanAutoStartMatch() const override;

	/** 权威端生成棋盘并初始化（开局时一次） */
	void SpawnBoard();

	/** 棋盘终局 → 框架结算 */
	UFUNCTION()
	void HandleBoardGameOver(EMGC_ChessGameOverReason Reason, int32 WinnerPlayer);

	/**
	 * 直接开局回退（无 MGCStart 的直接 PIE/关卡直载）：入座延时后自动开局。
	 * 街机流程（MGCStart=1）走 PostLogin 即时路径，不经过本回退。
	 */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Chess|Flow", meta = (ClampMin = "0.0"))
	float DirectStartDelaySeconds = 3.f;

	const UMGC_ChessSettingSection* Section = nullptr;
	TWeakObjectPtr<AMGC_ChessBoardActor> BoardPtr;

	/** 直接开局回退计时 */
	float DirectStartElapsed = 0.f;

	/** 单人 AI 行棋延时（秒） */
	UPROPERTY(EditDefaultsOnly, Category = "MGC|Chess|AI", meta = (ClampMin = "0.1"))
	float AIMoveDelaySeconds = 0.8f;

	FTimerHandle AIMoveTimerHandle;

	/** 当前挂 AI 的席位（Tick 调度时锁定；两个棋方席位均适用——断线补位与空席位开局） */
	int32 PendingAISeat = INDEX_NONE;

	void ExecuteAIMove();
};
