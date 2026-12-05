// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_GameStateBase.h"
#include "Types/MGC_FloorTypes.h"
#include "MGC_FloorGameState.generated.h"

class AMGC_FloorArena;

/**
 * 《地板消失》GameState：触发三元组 + 阶段/淘汰的复制载体（比赛时钟由基类 AMGC_GameStateBase 统一承载）。
 * 断线重连时 TriggeredTiles 全量重发（配合框架的座位恢复即完成状态重建）。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_FloorGameState : public AMGC_GameStateBase
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FMGC_FloorGameStateRepTest;
#endif

public:
	AMGC_FloorGameState();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 竞技场引用（含配置与本地地砖表） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Floor")
	TObjectPtr<AMGC_FloorArena> FloorArena;

	// ---------------- 服务端写入 ----------------

	/** 服务器：追加一条触发记录（立即本端广播，客户端经 OnRep 广播） */
	void AddTriggeredTile(int32 TileId, float TriggerTime, float Delay);

	/** 服务器：同步阶段 */
	void SetFloorPhase(EMGC_FloorPhase NewPhase);

	/** 服务器：追加淘汰席位 */
	void AddEliminatedSeat(int32 SeatIndex);

	// ---------------- 各端读取 ----------------

	UFUNCTION(BlueprintPure, Category = "MGC|Floor")
	EMGC_FloorPhase GetFloorPhase() const { return FloorPhase; }

	UFUNCTION(BlueprintPure, Category = "MGC|Floor")
	const TArray<FMGC_TileTriggerNet>& GetTriggeredTiles() const { return TriggeredTiles; }

	/** 已淘汰席位号（表现层在绑定时读它做播报基线：晚加入/重连不重播旧淘汰） */
	UFUNCTION(BlueprintPure, Category = "MGC|Floor")
	const TArray<int32>& GetEliminatedSeats() const { return EliminatedSeats; }

	/** 地砖触发（各端触发；Arena 订阅它驱动本地地砖表现） */
	FMGC_OnNetTileTriggeredNative OnNetTileTriggeredNative;

	/** 阶段变化（各端触发） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|Floor")
	FMGC_OnFloorPhaseChanged OnFloorPhaseChanged;

	/** 淘汰席位集合变化（Bug#5：服务端本端立即广播，客户端经 OnRep 广播，两路同构） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|Floor")
	FMGC_OnEliminatedSeatsChanged OnEliminatedSeatsChanged;

protected:
	UFUNCTION()
	void OnRep_TriggeredTiles();

	UFUNCTION()
	void OnRep_FloorPhase();

	UFUNCTION()
	void OnRep_EliminatedSeats();

	UPROPERTY(ReplicatedUsing = OnRep_TriggeredTiles)
	TArray<FMGC_TileTriggerNet> TriggeredTiles;

	UPROPERTY(ReplicatedUsing = OnRep_FloorPhase)
	EMGC_FloorPhase FloorPhase = EMGC_FloorPhase::Countdown;

	UPROPERTY(ReplicatedUsing = OnRep_EliminatedSeats)
	TArray<int32> EliminatedSeats;

	/** 客户端：已应用的触发条数（去重；重连全量重发时跳过旧条目） */
	int32 NetAppliedIndex = 0;
};
