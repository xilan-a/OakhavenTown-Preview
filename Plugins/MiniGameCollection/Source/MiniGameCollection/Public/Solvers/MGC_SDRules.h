// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Delegates/Delegate.h"
#include "Math/RandomStream.h"
#include "Types/MGC_SDTypes.h"

/**
 * 《社交推理》（类 Among Us）规则层（纯 C++，非 UObject；可单测/跑 Bot/无头模拟）。
 *
 * 与《地板消失》《射击对决》同一设计核心：
 * - Tick 与输入接口（TryKill/CompleteTask/TriggerSabotage/StartMeeting/CastVote...）分离：
 *   联网时仅服务器调用 Tick 与输入，客户端订阅事件做表现
 * - 身份/冷却/阶段/计票全部在规则层；距离、视线等空间校验由调用方在调 TryKill 前完成，
 *   本层只管身份/冷却/阶段/计票
 * - 事件为 C++ 多播，GameState 负责桥接复制（身份与选票严禁直接复制，见各查询注释）
 *
 * 流程：FreeRoam（击杀/任务/破坏/报告）→ Meeting（讨论）→ Voting（投票）
 *       → Ejection（放逐展示）→ FreeRoam ...；任一胜负条件满足 → Finished。
 * 计票：最高票唯一且大于弃票数 → 放逐；平票 / 弃票最多 / 弃票并列最多 → 无人放逐。
 */
struct MINIGAMECOLLECTION_API FMGC_SDRules
{
public:
	// ---------- 事件（表现层与网络层订阅） ----------

	/** 阶段变化 */
	DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnSDPhaseChanged, EMGC_SDPhase);
	/** 击杀：VictimSeat, KillerSeat */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FMGC_OnSDPlayerKilled, int32, int32);
	/** 放逐：Seat */
	DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnSDPlayerEjected, int32);
	/** 会议开始：CallerSeat, ReportedCorpseSeat（INDEX_NONE = 紧急按钮，无尸体） */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FMGC_OnSDMeetingStarted, int32, int32);
	/** 投票：VoterSeat, TargetSeat（INDEX_NONE = 弃票） */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FMGC_OnSDVoteCast, int32, int32);
	/** 开票：EjectedSeat（INDEX_NONE = 无人被放逐） */
	DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnSDVoteResolved, int32);
	/** 破坏开始 */
	DECLARE_MULTICAST_DELEGATE(FMGC_OnSDSabotageStarted);
	/** 破坏被修复 */
	DECLARE_MULTICAST_DELEGATE(FMGC_OnSDSabotageFixed);
	/** 任务进度：Progress, Total */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FMGC_OnSDTaskProgressChanged, int32, int32);
	/** 比赛结束：Winner */
	DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnSDFinished, EMGC_SDWinner);

	FMGC_OnSDPhaseChanged OnPhaseChanged;
	FMGC_OnSDPlayerKilled OnPlayerKilled;
	FMGC_OnSDPlayerEjected OnPlayerEjected;
	FMGC_OnSDMeetingStarted OnMeetingStarted;
	FMGC_OnSDVoteCast OnVoteCast;
	FMGC_OnSDVoteResolved OnVoteResolved;
	FMGC_OnSDSabotageStarted OnSabotageStarted;
	FMGC_OnSDSabotageFixed OnSabotageFixed;
	FMGC_OnSDTaskProgressChanged OnTaskProgressChanged;
	FMGC_OnSDFinished OnFinished;

	/**
	 * @param InConfig       规则配置
	 * @param SeatedPlayers  参赛席位号（MGC 席位；负数/重复席位忽略）
	 * @param Seed           随机种子（身份分配按种子洗牌，固定种子可复现/回放）
	 */
	FMGC_SDRules(const FMGC_SDConfig& InConfig, const TArray<int32>& SeatedPlayers, int32 Seed);

	// ---------- 主循环：仅服务器每帧调用 ----------

	/**
	 * 推进阶段：FreeRoam 推进击杀冷却与破坏倒计时（破坏归零 = 内鬼胜）；
	 * Meeting 到时 → Voting；Voting 全员存活者投完立即开票或到时开票 → 计票裁决 →
	 * Ejection（有人被放逐则该席位死亡转幽灵）→ 到时回 FreeRoam（击杀冷却全员重置、选票清空）。
	 * Finished 后冻结时间。
	 */
	void Tick(float DeltaTime);

	// ---------- 输入（仅服务器；距离/视线等空间校验由调用方负责） ----------

	/**
	 * 内鬼击杀。校验：FreeRoam、Killer 存活且为内鬼、Victim 存活且为船员（内鬼不可互杀）、
	 * Killer 冷却结束。成功：Victim 死亡转幽灵（仍可做任务）、Killer 冷却重置、尸体记入 Corpses。
	 * @return 是否接受
	 */
	bool TryKill(int32 KillerSeat, int32 VictimSeat);

	/** 船员完成任务（幽灵允许！）：任务在其分配清单且未完成、FreeRoam 阶段；内鬼一律 false */
	bool CompleteTask(int32 Seat, int32 TaskId);

	/** 内鬼触发破坏（FreeRoam、存活内鬼、当前无破坏时有效） */
	bool TriggerSabotage(int32 ImpostorSeat);

	/** 修复破坏（FreeRoam、破坏进行中、存活船员；幽灵不能修、内鬼不能修） */
	bool FixSabotage(int32 Seat);

	/**
	 * 召开会议（FreeRoam、Caller 存活时有效；船员/内鬼皆可）：清空 Corpses、取消进行中的破坏、
	 * 清空选票、复位放逐记录。
	 * @param ReportedCorpseSeat 报告的尸体席位；INDEX_NONE = 紧急按钮（无尸体）。
	 *                           紧急按钮次数（EmergencyButtonUsesPerPlayer）由外层计量。
	 */
	bool StartMeeting(int32 CallerSeat, int32 ReportedCorpseSeat = INDEX_NONE);

	/** 投票（Voting 阶段、Voter 存活、未投过）：TargetSeat = INDEX_NONE（弃票）或存活席位（死者/离场席位不可被投）；全员投完由 Tick 提前开票 */
	bool CastVote(int32 VoterSeat, int32 TargetSeat);

	/**
	 * 三大胜负检查（状态变化后调用；幂等，已 Finished 不重复判）：
	 * 1) 任务进度 >= 总目标 → 船员胜；2) 存活内鬼数 == 0 → 船员胜；
	 * 3) 存活内鬼数 >= 存活船员数 或 破坏倒计时归零 → 内鬼胜。
	 * 胜出 → Phase=Finished、Winner 置位、OnFinished。
	 */
	void CheckWinCondition();

	/**
	 * 席位永久离场（断线宽限到期释放座位等；仅服务器调用）：
	 * 移出 AliveSeats（杀穿判定/提前开票不再计入该缺席席位）、不产生尸体；
	 * 船员席位同时从任务总目标剔除其未完成任务（含已死幽灵的遗留任务——离场者永远无法完成，
	 * 保船员任务胜可达），并立即 CheckWinCondition（如移出唯一内鬼 → 船员胜）。
	 * 幂等：重复移出同一席位无副作用；未入局席位 / 已终局忽略。
	 */
	void RemoveSeat(int32 Seat);

	// ---------- 查询 ----------

	EMGC_SDPhase GetPhase() const { return Phase; }
	EMGC_SDWinner GetWinner() const { return Winner; }
	float GetTime() const { return Time; }

	/** 当前阶段剩余秒数（FreeRoam/Finished 无阶段倒计时恒 0；破坏倒计时走 GetSabotageTimeRemaining） */
	float GetPhaseTimeRemaining() const;

	/**
	 * 席位身份。
	 * ⚠ 仅服务端/测试可用，身份严禁进复制通道；客户端只能经 COND_OwnerOnly 通道拿到自己的身份。
	 */
	EMGC_SDRole GetRole(int32 Seat) const
	{
		const EMGC_SDRole* Found = SeatRole.Find(Seat);
		return Found ? *Found : EMGC_SDRole::Crewmate;
	}

	/** 是否存活 */
	bool IsAlive(int32 Seat) const { return AliveSeats.Contains(Seat); }

	/** 是否幽灵（曾入局且已死；死船员仍可做任务） */
	bool IsGhost(int32 Seat) const { return SeatRole.Contains(Seat) && !AliveSeats.Contains(Seat); }

	/** 已完成任务总数 */
	int32 GetTaskProgress() const { return TaskProgress; }

	/** 任务总目标（= 船员数 × TasksPerCrew） */
	int32 GetTotalTasksTarget() const { return TotalTasksTarget; }

	/** 当前尸体席位列表（供报告；会议开始时清空） */
	const TArray<int32>& GetCorpses() const { return Corpses; }

	/** 击杀冷却剩余秒数（未入局席位为 0） */
	float GetKillCooldownRemaining(int32 Seat) const
	{
		const float* Found = KillCd.Find(Seat);
		return Found ? *Found : 0.f;
	}

	/** 破坏是否进行中 */
	bool IsSabotageActive() const { return bSabotageActive; }

	/** 破坏倒计时剩余秒数（无破坏为 0） */
	float GetSabotageTimeRemaining() const { return bSabotageActive ? SabotageRemaining : 0.f; }

	/**
	 * 当前选票记录。
	 * ⚠ 选票在开票前不得复制给客户端，开票后仅随 OnVoteResolved 公布结果（EjectedSeat）。
	 */
	const TArray<FMGC_SDVoteRecord>& GetVotes() const { return Votes; }

	/** 最近一次开票被放逐的席位（INDEX_NONE = 无人被放逐；下次会议开始时复位） */
	int32 GetEjectedSeat() const { return LastEjectedSeat; }

	/** 席位的任务 id 清单（内鬼/未入局席位返回空） */
	TArray<int32> GetAssignedTasks(int32 Seat) const;

	/** 席位的某任务是否已完成 */
	bool IsTaskCompleted(int32 Seat, int32 TaskId) const;

	/** 存活船员数 */
	int32 NumAliveCrew() const;

	/** 存活内鬼数 */
	int32 NumAliveImpostors() const;

	/** 分配的内鬼总数（含已死亡） */
	int32 NumImpostorsAssigned() const;

	/**
	 * 内鬼同伙名单（按席位传入顺序）。
	 * ⚠ 仅服务端用（内鬼互见）；如需下发内鬼客户端须配 COND_OwnerOnly 且仅发给内鬼。
	 */
	TArray<int32> GetImpostorSeats() const;

private:
	/** 切换阶段并广播（同阶段不重复广播；PhaseStart 置为当前时间） */
	void SetPhase(EMGC_SDPhase NewPhase);

	/** 计票裁决 → OnPlayerEjected/OnVoteResolved → Ejection（放逐触发胜负则直接 Finished） */
	void ResolveVotes();

	/** 结束比赛 */
	void Finish(EMGC_SDWinner InWinner);

	/** 是否全员存活者已投票 */
	bool HasEveryoneVoted() const;

	FMGC_SDConfig Config;
	FRandomStream Rng;

	/** 参赛席位（保持传入顺序，去重去非法） */
	TArray<int32> Seats;
	TMap<int32, EMGC_SDRole> SeatRole;
	TSet<int32> AliveSeats;
	/** 已永久离场席位（RemoveSeat 幂等标记；席位仍在 Seats/SeatRole 中保留身份供结算参考） */
	TSet<int32> RemovedSeats;
	/** 击杀冷却剩余（全员开局即满；FreeRoam 递减，会议结束回 FreeRoam 时全员重置） */
	TMap<int32, float> KillCd;
	/** 每船员的任务 id 清单（内鬼无任务） */
	TMap<int32, TArray<int32>> AssignedTasks;
	/** 每船员已完成的任务 id */
	TMap<int32, TSet<int32>> CompletedTasks;
	int32 TaskProgress = 0;
	int32 TotalTasksTarget = 0;

	/** 尸体席位（供报告；会议开始清空） */
	TArray<int32> Corpses;

	TArray<FMGC_SDVoteRecord> Votes;
	TSet<int32> VotedSeats;
	int32 LastEjectedSeat = INDEX_NONE;

	bool bSabotageActive = false;
	float SabotageRemaining = 0.f;

	float Time = 0.f;
	float PhaseStart = 0.f;
	EMGC_SDPhase Phase = EMGC_SDPhase::FreeRoam;
	EMGC_SDWinner Winner = EMGC_SDWinner::None;
};
