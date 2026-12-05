// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_GameStateBase.h"
#include "Types/MGC_PHTypes.h"
#include "MGC_PHGameState.generated.h"

/**
 * 《物品躲猫猫》GameState：阶段/胜方/口哨事件的复制载体（比赛时钟由基类 AMGC_GameStateBase 统一承载）。
 *
 * 同步原则（照 Shooter GS 模式）——发送时间点和参数，不逐帧同步状态：
 * - 时钟用 REPNOTIFY_Always（值单调递增，客户端以 ClockRecvWorldTime 推导本地流逝）
 * - PhaseStartTime 只同步"当前阶段起始的比赛时间"，各端用配置时长自行推导剩余时间
 * - 口哨为事件流（只增不减），客户端按 AppliedWhistleIndex 去重后逐条广播
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_PHGameState : public AMGC_GameStateBase
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FMGC_PHWhistleReplayGateTest;
	friend class FMGC_PHClockGateTest;
#endif

public:
	AMGC_PHGameState();

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---------------- 服务端写入（HasAuthority 门卫） ----------------

	/** 服务器：开局一次性写入比赛配置（阶段时长供各端推导剩余时间） */
	void InitMatchConfig(const FMGC_PHConfig& InConfig);

	/** 服务器：同步阶段与阶段起始时间 */
	void SetPHPhase(EMGC_PHPhase NewPhase, float PhaseStartMatchTime);

	/** 服务器：同步胜方 */
	void SetWinner(EMGC_PHWinner NewWinner);

	/** 服务器：同步队伍移速（角色两端按此应用预测速度） */
	void SetMoveSpeeds(float InHunterMoveSpeed, float InPropMoveSpeed);

	/** 服务器：追加一条口哨事件（立即本端广播，客户端经 OnRep 逐条广播） */
	void AddWhistle(float TriggerTime, const TArray<int32>& PropSeats);

	// ---------------- 各端读取 ----------------

	/** 当前阶段剩余秒数（Finished 恒为 0；各端按同步时钟与配置时长推导） */
	UFUNCTION(BlueprintPure, Category = "MGC|PropHunt")
	float GetPhaseTimeRemaining() const;

	UFUNCTION(BlueprintPure, Category = "MGC|PropHunt")
	EMGC_PHPhase GetPHPhase() const { return PHPhase; }

	UFUNCTION(BlueprintPure, Category = "MGC|PropHunt")
	EMGC_PHWinner GetWinner() const { return Winner; }

	UFUNCTION(BlueprintPure, Category = "MGC|PropHunt")
	const FMGC_PHConfig& GetMatchConfig() const { return MatchConfig; }

	UFUNCTION(BlueprintPure, Category = "MGC|PropHunt")
	float GetHunterMoveSpeed() const { return HunterMoveSpeed; }

	UFUNCTION(BlueprintPure, Category = "MGC|PropHunt")
	float GetPropMoveSpeed() const { return PropMoveSpeed; }

	UFUNCTION(BlueprintPure, Category = "MGC|PropHunt")
	const TArray<FMGC_PHWhistleEvent>& GetWhistles() const { return Whistles; }

	// ---------------- 事件 ----------------

	/** 阶段变化（各端触发） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|PropHunt")
	FMGC_OnPHPhaseChangedDyn OnPhaseChangedDyn;

	/** 口哨（各端触发；原生委托，AMGC_PHCharacter 各端订阅） */
	FMGC_OnPHWhistleNative OnWhistleNative;

protected:
	UFUNCTION()
	void OnRep_Phase();

	UFUNCTION()
	void OnRep_Whistles();

	/** 比赛配置（开局写一次） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|PropHunt")
	FMGC_PHConfig MatchConfig;

	/** 当前阶段起始的比赛时间（各端计时推导基准） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|PropHunt")
	float PhaseStartTime = 0.f;

	UPROPERTY(ReplicatedUsing = OnRep_Phase)
	EMGC_PHPhase PHPhase = EMGC_PHPhase::Hiding;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|PropHunt")
	EMGC_PHWinner Winner = EMGC_PHWinner::None;

	/** 队伍移速（Section 移速经服务端同步下发，角色两端一致应用） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|PropHunt")
	float HunterMoveSpeed = 600.f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|PropHunt")
	float PropMoveSpeed = 450.f;

	UPROPERTY(ReplicatedUsing = OnRep_Whistles)
	TArray<FMGC_PHWhistleEvent> Whistles;

	/** 客户端：已广播的口哨条数（去重；重连全量重发的历史条目由 OnRep_Whistles 按触发时刻过滤） */
	int32 AppliedWhistleIndex = 0;
};
