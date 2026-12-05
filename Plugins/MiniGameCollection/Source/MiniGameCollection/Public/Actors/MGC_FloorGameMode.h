// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_GameModeBase.h"
#include "Solvers/MGC_FloorRules.h"
#include "Types/MGC_FloorTypes.h"
#include "MGC_FloorGameMode.generated.h"

class AMGC_FloorArena;

/**
 * 《地板消失》GameMode：服务端独占规则层 FMGC_FloorRules，
 * 客户端仅通过 GameState 的复制（时钟 + 触发三元组 + 阶段/淘汰）做本地表现。
 *
 * 服务端每帧：规则 Tick → 时钟/阶段同步 → 脚下探针 ReportStep → 掉落淘汰 ReportFellMany。
 * 排名分组直接映射为 FMGC_MatchResult（并列组同名次），走框架结算与奖励回调。
 * 比赛中玩家断线按掉落淘汰处理（座位仍保留，可重连观战）。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_FloorGameMode : public AMGC_GameModeBase
{
	GENERATED_BODY()

public:
	AMGC_FloorGameMode();
	virtual ~AMGC_FloorGameMode() override;

	virtual void Tick(float DeltaSeconds) override;
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void InitGameState() override;
	virtual void HandleMatchHasStarted() override;
	virtual void Logout(AController* Exiting) override;
	virtual bool ShouldSpawnPawnForReconnectingPlayer(const AMGC_PlayerStateBase* PS) const override;

	/** 当前规则层（仅服务器有效；未开局为空。纯 C++ 类型，不暴露蓝图） */
	const FMGC_FloorRules* GetFloorRules() const { return Rules.Get(); }

protected:
	virtual bool CanAutoStartMatch() const override;

	// ---------------- 框架断线契约（Bug#4：倒计时断线幽灵） ----------------

	virtual void HandleSeatDisconnected(int32 SeatIndex) override;
	virtual void HandleSeatReleased(int32 SeatIndex) override;

	/** 地图未摆放竞技场时自动生成于原点 */
	AMGC_FloorArena* EnsureArena();

	/** 服务器：多地砖踩踏检测（避免站在地砖边缘/砖缝处漏检） */
	void ProbeAndReportTilesUnder(int32 SeatIndex, const APawn* Pawn);

	/** 比赛结束：排名分组 → 框架结算 */
	void HandleFloorFinished(const TArray<TArray<int32>>& Ranking);

	/** 服务器：所有入座玩家重定位到地砖外圈出生点 */
	void RespawnSeatedPlayersToGrid();

	TUniquePtr<FMGC_FloorRules> Rules;
	FMGC_FloorConfig ServerConfig;
	/** Bug#4：非 Playing 阶段断线且仍存活的席位（规则层届时拒绝 ReportFell，座位释放时补淘汰） */
	TSet<int32> PendingDisconnectFalls;
};
