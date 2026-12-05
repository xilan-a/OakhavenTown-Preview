// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "MGC_PlayerControllerBase.generated.h"

class AMGC_RoomState;

/**
 * 小游戏框架 PlayerController 基类。
 * 提供房间操作（入座/就绪/开局）与观战的客户端入口（Server RPC），
 * 服务端结果经 Client RPC 回传。写操作最终都落在服务端的 RoomState 上。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_PlayerControllerBase : public APlayerController
{
	GENERATED_BODY()

public:
	AMGC_PlayerControllerBase();

	// ---------------- 客户端调用入口（BlueprintCallable，内部转发服务端） ----------------

	/** 请求入座指定座位（大厅阶段；服务端校验后回传结果） */
	UFUNCTION(BlueprintCallable, Category = "MGC|Room")
	void RequestSeat(int32 DesiredSeatIndex) { Server_RequestSeat(DesiredSeatIndex); }

	/** 设置就绪/取消就绪（大厅阶段） */
	UFUNCTION(BlueprintCallable, Category = "MGC|Room")
	void SetReady(bool bNewReady) { Server_SetReady(bNewReady); }

	/** 离座转观战（大厅阶段） */
	UFUNCTION(BlueprintCallable, Category = "MGC|Room")
	void LeaveSeat() { Server_LeaveSeat(); }

	/** 请求开始比赛（大厅阶段；服务端校验人数/就绪） */
	UFUNCTION(BlueprintCallable, Category = "MGC|Room")
	void RequestStartMatch() { Server_RequestStartMatch(); }

	/** 观战指定座位的玩家 */
	UFUNCTION(BlueprintCallable, Category = "MGC|Spectate")
	void SpectateSeat(int32 SeatIndex) { Server_SpectateSeat(SeatIndex); }

	/** 在可观战玩家间轮换（bNext=true 顺时针/座位号递增） */
	UFUNCTION(BlueprintCallable, Category = "MGC|Spectate")
	void SpectateNext(bool bNext = true) { Server_SpectateNext(bNext); }

	/** 获取当前房间 */
	UFUNCTION(BlueprintPure, Category = "MGC|Room")
	AMGC_RoomState* GetRoom() const;

	// ---------------- 服务端 RPC ----------------

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestSeat(int32 DesiredSeatIndex);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SetReady(bool bNewReady);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_LeaveSeat();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_RequestStartMatch();

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SpectateSeat(int32 SeatIndex);

	UFUNCTION(Server, Reliable, WithValidation)
	void Server_SpectateNext(bool bNext);

	// ---------------- 客户端 RPC（服务端下发） ----------------

	/** 服务端拒绝/失败提示 */
	UFUNCTION(Client, Reliable)
	void Client_NotifyRejected(const FString& Reason);

	/** 入座成功 */
	UFUNCTION(Client, Reliable)
	void Client_OnSeatAssigned(int32 SeatIndex);

	/** 断线重连恢复完成 */
	UFUNCTION(Client, Reliable)
	void Client_OnReconnected(int32 RestoredSeatIndex);

	/** 观战视角切换（在拥有端执行 SetViewTarget） */
	UFUNCTION(Client, Reliable)
	void Client_SpectateTarget(AActor* NewViewTarget);

	// ---------------- 观战状态（服务端工具） ----------------

	/** 引擎 Controller 的观战状态名（等价引擎内部 NAME_Spectating） */
	static const FName SpectatingStateName;

	/** 上次观战的座位号（轮换基准） */
	int32 LastSpectateSeatIndex = INDEX_NONE;

	/** 最近一次服务端拒绝提示（供 HUD 在无 Pawn 时也能稳定展示） */
	const FString& GetLastRejectReason() const { return LastRejectReason; }
	double GetLastRejectWorldTime() const { return LastRejectWorldTime; }

protected:
	/** 查找下一个可观的座位（有连接玩家且其 Pawn 存在），失败返回 INDEX_NONE */
	int32 FindNextSpectatableSeat(bool bNext) const;

	FString LastRejectReason;
	double LastRejectWorldTime = -100.0;
};
