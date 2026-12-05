// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Info.h"
#include "Types/MGC_Types.h"
#include "MGC_RoomState.generated.h"

class AMGC_GameStateBase;
class AMGC_PlayerStateBase;

/**
 * 小游戏房间状态（每个小游戏世界一个，由 MGC_GameModeBase 在 InitGame 时生成）。
 */
UCLASS(Blueprintable)
class MINIGAMECOLLECTION_API AMGC_RoomState : public AInfo
{
	GENERATED_BODY()

public:
	AMGC_RoomState();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 从 WorldContext 定位当前世界的房间（经 GameState.Room）；无则返回空 */
	static AMGC_RoomState* Get(const UObject* WorldContextObject);

	// ---------------- 复制状态 ----------------

	UPROPERTY(ReplicatedUsing = OnRep_Phase, BlueprintReadOnly, Category = "MGC|Room")
	EMGC_RoomPhase Phase = EMGC_RoomPhase::Lobby;

	/** 席位上限；数组长度恒等于该值 */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Room")
	int32 MaxSeats = 4;

	/** 开局所需最低人数（由 GameMode.MinPlayersToStart 同步，供客户端大厅等待提示使用） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Room")
	int32 MinPlayers = 1;

	UPROPERTY(ReplicatedUsing = OnRep_Seats, BlueprintReadOnly, Category = "MGC|Room")
	TArray<FMGC_PlayerSlot> Seats;

	/** 观战中的玩家（未入座） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Room")
	TArray<TObjectPtr<AMGC_PlayerStateBase>> Spectators;

	/** 最近一场比赛的结算结果（结算阶段后有效） */
	UPROPERTY(ReplicatedUsing = OnRep_MatchResult, BlueprintReadOnly, Category = "MGC|Room")
	FMGC_MatchResult MatchResult;

	// ---------------- 委托（服务端与客户端均触发） ----------------

	UPROPERTY(BlueprintAssignable, Category = "MGC|Room")
	FMGC_OnRoomPhaseChanged OnPhaseChanged;

	UPROPERTY(BlueprintAssignable, Category = "MGC|Room")
	FMGC_OnRoomSeatsUpdated OnSeatsUpdated;

	UPROPERTY(BlueprintAssignable, Category = "MGC|Room")
	FMGC_OnMatchSettled OnMatchSettled;

	// ---------------- 服务端：房间生命周期 ----------------

	void InitRoom(int32 InMaxSeats);
	void SetPhase(EMGC_RoomPhase NewPhase);
	bool SettleMatch(const FMGC_MatchResult& InResult);
	void CloseRoom();

	// ---------------- 服务端：席位 ----------------

	bool AssignSeat(AMGC_PlayerStateBase* PlayerState);
	bool TrySitAtSeat(AMGC_PlayerStateBase* PlayerState, int32 SeatIndex);
	void LeaveSeat(AMGC_PlayerStateBase* PlayerState);
	void MakeSpectator(AMGC_PlayerStateBase* PlayerState);
	void RemoveSpectator(AMGC_PlayerStateBase* PlayerState);
	void MarkDisconnected(AMGC_PlayerStateBase* PlayerState);
	bool TryRestoreConnection(AMGC_PlayerStateBase* NewPlayerState);
	void RebindSeatToPlayerState(int32 SeatIndex, AMGC_PlayerStateBase* NewPS);
	void ReleaseDisconnectedSeat(int32 SeatIndex);
	void SetReady(AMGC_PlayerStateBase* PlayerState, bool bInReady);

	// ---------------- 查询（BlueprintPure） ----------------

	UFUNCTION(BlueprintPure, Category = "MGC|Room")
	bool IsSeatFree(int32 SeatIndex) const;

	UFUNCTION(BlueprintPure, Category = "MGC|Room")
	bool IsSeatOccupied(int32 SeatIndex) const { return !IsSeatFree(SeatIndex); }

	UFUNCTION(BlueprintPure, Category = "MGC|Room")
	AMGC_PlayerStateBase* GetPlayerAtSeat(int32 SeatIndex) const;

	UFUNCTION(BlueprintPure, Category = "MGC|Room")
	bool IsSeated(AMGC_PlayerStateBase* PlayerState) const;

	UFUNCTION(BlueprintPure, Category = "MGC|Room")
	bool IsSpectator(AMGC_PlayerStateBase* PlayerState) const;

	UFUNCTION(BlueprintPure, Category = "MGC|Room")
	int32 NumSeated() const;

	UFUNCTION(BlueprintPure, Category = "MGC|Room")
	int32 NumActiveSeated() const;

	UFUNCTION(BlueprintPure, Category = "MGC|Room")
	int32 NumReady() const;

	UFUNCTION(BlueprintPure, Category = "MGC|Room")
	int32 NumFreeSeats() const;

	UFUNCTION(BlueprintPure, Category = "MGC|Room")
	bool IsFull() const;

	// ---------------- 内部 ----------------

	int32 FindFreeSeat() const;
	void ClearSeatBinding(AMGC_PlayerStateBase* PlayerState);

protected:
	UFUNCTION()
	void OnRep_Phase();

	UFUNCTION()
	void OnRep_Seats();

	UFUNCTION()
	void OnRep_MatchResult();

	void BroadcastPhase();
	void BroadcastSeats();

	int64 NextMatchId = 1;
};
