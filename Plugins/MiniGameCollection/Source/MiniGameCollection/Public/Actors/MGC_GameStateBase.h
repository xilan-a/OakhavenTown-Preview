// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "Types/MGC_Types.h"
#include "MGC_GameStateBase.generated.h"

class AMGC_RoomState;

/**
 * 小游戏框架 GameState 基类。
 * - Room：指向本世界的房间状态（服务端 InitGame 时赋值，随 GameState 复制到客户端）
 * - 计时器：服务端权威倒计时（每秒一次），通过 RemainingSeconds 复制 + 委托同步所有端
 * - MatchClock：连续对局时钟（服务端驱动 SyncMatchClock，客户端本地线性外推 GetSyncedMatchTime，含首包门守卫）
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_GameStateBase : public AGameStateBase
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FMGC_FrameworkCountdownTest;
	friend class FMGC_FloorGameStateRepTest;
	friend class FMGC_PHWhistleReplayGateTest;
	friend class FMGC_PHClockGateTest;
#endif

public:
	AMGC_GameStateBase();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 本世界的房间（可能为空：未使用框架 GameMode 的地图） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC")
	TObjectPtr<AMGC_RoomState> Room;

	// ---------------- 服务端权威倒计时 ----------------

	/** 启动倒计时（服务端；<=0 等价于 StopCountdown） */
	UFUNCTION(BlueprintCallable, Category = "MGC|Timer")
	void StartCountdown(int32 InSeconds);

	/** 主动取消倒计时（不触发 OnCountdownFinished） */
	UFUNCTION(BlueprintCallable, Category = "MGC|Timer")
	void StopCountdown();

	/** 暂停/恢复倒计时（服务端） */
	UFUNCTION(BlueprintCallable, Category = "MGC|Timer")
	void SetCountdownPaused(bool bPaused);

	UFUNCTION(BlueprintPure, Category = "MGC|Timer")
	bool IsCountdownActive() const { return RemainingSeconds > 0; }

	/** 剩余秒数；0 表示无进行中的倒计时 */
	UPROPERTY(ReplicatedUsing = OnRep_RemainingSeconds, BlueprintReadOnly, Category = "MGC|Timer")
	int32 RemainingSeconds = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Timer")
	bool bCountdownPaused = false;

	/** 倒计时是否为主动取消（避免客户端误触发 OnCountdownFinished） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|Timer")
	bool bCountdownCanceled = false;

	/** 每秒更新（服务端与客户端均触发） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|Timer")
	FMGC_OnCountdownUpdated OnCountdownUpdated;

	/** 倒计时自然归零时触发（主动取消不触发） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|Timer")
	FMGC_OnCountdownFinished OnCountdownFinished;

	// ---------------- 连续对局时钟同步与外推 ----------------

	/** 服务端推送对局时钟（内部记录同步锚点并按整秒变化广播 OnMatchClockUpdated） */
	void SyncMatchClock(float ServerMatchTime);

	/** 获取当前同步后的对局时钟（服务端直接返回 MatchClock，客户端基于最近一次网络包做本地线性外推；未收到首包前返回 0） */
	UFUNCTION(BlueprintPure, Category = "MGC|Timer")
	float GetSyncedMatchTime() const;

	/** 对局时钟整秒更新广播 */
	UPROPERTY(BlueprintAssignable, Category = "MGC|Timer")
	FMGC_OnCountdownUpdated OnMatchClockUpdated;

protected:
	UFUNCTION()
	void OnRep_RemainingSeconds();

	UFUNCTION()
	virtual void OnRep_MatchClock();

	/** 服务端每秒扣减（测试通过 friend 直接驱动） */
	void HandleCountdownTick();

	FTimerHandle CountdownTimerHandle;

	/** 客户端用于识别"归零"事件的上一帧值 */
	int32 PrevRemainingSeconds = 0;

	/** 连续对局时钟（秒） */
	UPROPERTY(ReplicatedUsing = OnRep_MatchClock, BlueprintReadOnly, Category = "MGC|Timer")
	float MatchClock = 0.f;

	/** 最近一次收到 MatchClock 时的本地 WorldTime（客户端线性外推基准） */
	float ClockRecvWorldTime = 0.f;

	/** 客户端是否已收到至少一次 MatchClock 同步包（首包门守卫） */
	bool bClockReceived = false;
};
