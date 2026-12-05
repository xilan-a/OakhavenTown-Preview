// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Actors/MGC_GameStateBase.h"
#include "Types/MGC_SDTypes.h"
#include "MGC_SDGameState.generated.h"

/** 阶段变化（各端触发；蓝图 UI 订阅） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnSDPhaseChanged, EMGC_SDPhase, NewPhase);

/** 开票公布（各端触发；开票前选票严禁进复制通道，本事件只在开票后触发） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMGC_OnSDVotesRevealed);

/** 生效移速同步（各端触发；服务端开局写入 / 客户端复制到达，角色 ApplyPhaseSpeed 订阅） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FMGC_OnSDConfiguredMoveSpeedChanged);

/** 任务进度变化（各端触发；挂接既有 TaskProgress/TaskTotal 复制属性，中央状态牌与身份揭示兜底订阅） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FMGC_OnSDTaskProgressChanged, int32, Progress, int32, Total);

/** 破坏状态变化（各端触发；本机据此驱动屏幕红色警示，表现层本地执行） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnSDSabotageChanged, bool, bActive);

/** 无记名已投计数变化（各端触发；仅计数不含任何投票目标，开票前唯一可公开的投票进度） */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FMGC_OnSDVotesCastChanged, int32, VotesCast);

/**
 * 《社交推理》GameState：阶段/任务进度/破坏/开票结果的复制载体（比赛时钟与 Room 引用由基类 AMGC_GameStateBase 统一承载）。
 *
 * 安全铁律：身份（EMGC_SDRole）与开票前的选票明细严禁出现在本类 ——
 * 身份仅经 AMGC_SDPlayerState::SecretRole/KnownImpostorSeats（COND_OwnerOnly）下发；
 * 选票在开票前不进任何复制通道，开票后经 PublishVotes 公布结果。
 */
UCLASS()
class MINIGAMECOLLECTION_API AMGC_SDGameState : public AMGC_GameStateBase
{
	GENERATED_BODY()

public:
	AMGC_SDGameState();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// ---------------- 服务端写入（HasAuthority 门卫） ----------------

	/** 服务器：同步阶段与阶段起止比赛时间（FreeRoam/Finished 无阶段倒计时，End = Start） */
	void SetSDPhase(EMGC_SDPhase NewPhase, float PhaseStartMatchTime, float PhaseEndMatchTime);

	/** 服务器：同步任务进度（仅变化时写入，避免逐帧复制） */
	void SyncTaskProgress(int32 InProgress, int32 InTotal);

	/**
	 * 服务器：同步无记名已投计数（Voting 期 = 规则层选票条数，其余阶段恒 0）。
	 * 安全边界：仅 int32 计数、不含任何投票目标/投票人——开票前选票明细仍严禁进复制通道；
	 * 本字段是投票期中央状态牌 "(N/M VOTED)" 的唯一数据源。
	 */
	void SyncVotesCast(int32 InVotesCast);

	/** 服务器：同步破坏状态（EndMatchTime = 倒计时归零的比赛时间；无破坏时无意义） */
	void SetSabotage(bool bActive, float EndMatchTime);

	/** 服务器：开票公布（开票前选票严禁复制；仅在开票后调用一次） */
	void PublishVotes(const TArray<FMGC_SDVoteRecord>& Votes, int32 EjectedSeat);

	/** 服务器：新一轮会议开始，复位开票状态（bVotesRevealed=false + 选票明细清空，保密期合同恢复） */
	void ClearRevealedVotes();

	/** 服务器：同步生效移速（SetupMatch 写入；各端角色 ApplyPhaseSpeed 读取，会议锁速外的自由移速唯一来源） */
	void SetConfiguredMoveSpeed(float InSpeed);

	/** 服务器：仅在比赛终局（Finished）写入阵营胜方 */
	void SetWinner(EMGC_SDWinner InWinner);

	// ---------------- 各端读取 ----------------

	/** 当前阶段剩余秒数（FreeRoam/Finished 恒 0） */
	UFUNCTION(BlueprintPure, Category = "MGC|SD")
	float GetPhaseTimeRemaining() const;

	/** 破坏倒计时剩余秒数（无破坏恒 0） */
	UFUNCTION(BlueprintPure, Category = "MGC|SD")
	float GetSabotageTimeRemaining() const;

	UFUNCTION(BlueprintPure, Category = "MGC|SD")
	EMGC_SDPhase GetSDPhase() const { return SDPhase; }

	UFUNCTION(BlueprintPure, Category = "MGC|SD")
	bool IsSabotageActive() const { return bSabotageActive; }

	/** 选票是否已开票公布（false = 保密期，客户端不存在选票数据） */
	UFUNCTION(BlueprintPure, Category = "MGC|SD")
	bool AreVotesRevealed() const { return bVotesRevealed; }

	/** 开票后公布的选票明细（保密期恒为空） */
	UFUNCTION(BlueprintPure, Category = "MGC|SD")
	const TArray<FMGC_SDVoteRecord>& GetRevealedVotes() const { return RevealedVotes; }

	/** 最近一次开票被放逐的席位（INDEX_NONE = 无人被放逐） */
	UFUNCTION(BlueprintPure, Category = "MGC|SD")
	int32 GetLastEjectedSeat() const { return LastEjectedSeat; }

	/** 生效移速（FreeRoam/Finished 的配置值；服务端 SetupMatch 下发） */
	UFUNCTION(BlueprintPure, Category = "MGC|SD")
	float GetConfiguredMoveSpeed() const { return ConfiguredMoveSpeed; }

	/** 已完成任务总数（中央状态牌 TASKS x/y 用；C++ 外部读取走此 getter） */
	UFUNCTION(BlueprintPure, Category = "MGC|SD")
	int32 GetTaskProgress() const { return TaskProgress; }

	/** 任务总目标（= 船员数 × TasksPerCrew） */
	UFUNCTION(BlueprintPure, Category = "MGC|SD")
	int32 GetTaskTotal() const { return TaskTotal; }

	/** 无记名已投计数（仅计数不含目标；投票期中央状态牌 "(N/M VOTED)" 用） */
	UFUNCTION(BlueprintPure, Category = "MGC|SD")
	int32 GetVotesCast() const { return RepVotesCast; }

	/** 比赛终局阵营胜方（未终局恒为 None） */
	UFUNCTION(BlueprintPure, Category = "MGC|SD")
	EMGC_SDWinner GetWinner() const { return Winner; }

	// ---------------- 事件 ----------------

	/** 阶段变化（各端触发） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|SD")
	FMGC_OnSDPhaseChanged OnSDPhaseChangedDyn;

	/** 开票公布（各端触发） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|SD")
	FMGC_OnSDVotesRevealed OnVotesRevealedDyn;

	/** 生效移速同步（各端触发；客户端初见/变更时触发，角色据此重算移速） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|SD")
	FMGC_OnSDConfiguredMoveSpeedChanged OnConfiguredMoveSpeedChangedDyn;

	/** 任务进度变化（各端触发；属性复制 OnRep 挂接，开局首次到达也触发） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|SD")
	FMGC_OnSDTaskProgressChanged OnTaskProgressChangedDyn;

	/** 破坏状态变化（各端触发；本机 PC 据此驱动红色屏幕警示） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|SD")
	FMGC_OnSDSabotageChanged OnSabotageChangedDyn;

	/** 无记名已投计数变化（各端触发；中央状态牌 Voting 期进度行订阅） */
	UPROPERTY(BlueprintAssignable, Category = "MGC|SD")
	FMGC_OnSDVotesCastChanged OnVotesCastChangedDyn;

protected:
	UFUNCTION()
	void OnRep_SDPhase();

	UFUNCTION()
	void OnRep_VotesRevealed();

	UFUNCTION()
	void OnRep_ConfiguredMoveSpeed();

	/** TaskProgress/TaskTotal 共用通知（两属性任一变化都广播全量进度） */
	UFUNCTION()
	void OnRep_TaskProgress();

	UFUNCTION()
	void OnRep_Sabotage();

	UFUNCTION()
	void OnRep_RepVotesCast();

	/** 当前阶段起始的比赛时间 */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|SD")
	float PhaseStartTime = 0.f;

	/** 当前阶段结束的比赛时间（FreeRoam/Finished = PhaseStartTime；客户端推导剩余时长用） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|SD")
	float PhaseEndTime = 0.f;

	UPROPERTY(ReplicatedUsing = OnRep_SDPhase, BlueprintReadOnly, Category = "MGC|SD")
	EMGC_SDPhase SDPhase = EMGC_SDPhase::FreeRoam;

	UPROPERTY(ReplicatedUsing = OnRep_TaskProgress, BlueprintReadOnly, Category = "MGC|SD")
	int32 TaskProgress = 0;

	UPROPERTY(ReplicatedUsing = OnRep_TaskProgress, BlueprintReadOnly, Category = "MGC|SD")
	int32 TaskTotal = 0;

	UPROPERTY(ReplicatedUsing = OnRep_Sabotage, BlueprintReadOnly, Category = "MGC|SD")
	bool bSabotageActive = false;

	/** 破坏倒计时归零的比赛时间（比赛时间轴；bSabotageActive 为 false 时无意义） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|SD")
	float SabotageEndTime = 0.f;

	/** 开票标志：false = 选票仍在保密期（客户端不含任何选票数据） */
	UPROPERTY(ReplicatedUsing = OnRep_VotesRevealed, BlueprintReadOnly, Category = "MGC|SD")
	bool bVotesRevealed = false;

	/** 开票后公布的选票明细（保密期恒为空） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|SD")
	TArray<FMGC_SDVoteRecord> RevealedVotes;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|SD")
	int32 LastEjectedSeat = INDEX_NONE;

	/**
	 * 无记名已投计数（Voting 期 = 已投票数，其余阶段 0）。
	 * 安全边界：int32 计数不含投票人/目标，无法还原任何投票方向；
	 * 选票明细仍只在开票后经 PublishVotes 公布（见安全铁律）。
	 */
	UPROPERTY(ReplicatedUsing = OnRep_RepVotesCast, BlueprintReadOnly, Category = "MGC|SD")
	int32 RepVotesCast = 0;

	/** 生效移速（FreeRoam/Finished 的配置值；服务端 SetupMatch 写入，各端 ApplyPhaseSpeed 本地生效） */
	UPROPERTY(ReplicatedUsing = OnRep_ConfiguredMoveSpeed, BlueprintReadOnly, Category = "MGC|SD")
	float ConfiguredMoveSpeed = 450.f;

	/** 比赛终局胜方（仅 Finished 阶段写入） */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MGC|SD")
	EMGC_SDWinner Winner = EMGC_SDWinner::None;
};
