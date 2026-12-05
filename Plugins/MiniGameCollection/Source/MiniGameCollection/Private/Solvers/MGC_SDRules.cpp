// Copyright @Cooker Dev

#include "Solvers/MGC_SDRules.h"

#include "Math/UnrealMathUtility.h"
#include "Settings/MGC_DeveloperSettings.h"
#include "Types/MGC_Types.h"

// ---------------- 构造 ----------------

FMGC_SDRules::FMGC_SDRules(const FMGC_SDConfig& InConfig, const TArray<int32>& SeatedPlayers, int32 Seed)
	: Config(InConfig)
	, Rng(Seed)
{
	Config.KillCooldownSeconds *= FMath::Max(UMGC_DeveloperSettings::GetActiveConfig().SDKillCooldownScale, 0.1f);
	for (const int32 Seat : SeatedPlayers)
	{
		if (Seat < 0 || SeatRole.Contains(Seat)) continue; // 防御：忽略非法（含 INDEX_NONE）或重复席位
		Seats.Add(Seat);
		SeatRole.Add(Seat, EMGC_SDRole::Crewmate);
		AliveSeats.Add(Seat);
		KillCd.Add(Seat, Config.KillCooldownSeconds); // 开局即处于冷却
	}

	// 内鬼数：席位数 <=6 → 1 内鬼，>= TwoImpostorMinPlayers → 2 内鬼
	const int32 NumImpostors = FMath::Min((Seats.Num() >= Config.TwoImpostorMinPlayers) ? 2 : 1, Seats.Num());
	TArray<int32> Shuffled = Seats;
	MGC_ShuffleArray(Shuffled, Rng);
	for (int32 Index = 0; Index < NumImpostors; ++Index)
	{
		SeatRole[Shuffled[Index]] = EMGC_SDRole::Impostor;
	}

	// 任务分配：任务 id = 席次命名空间 SeatIndex*100 + i（确定性方案，规格允许）。
	// id 语义 = 场景任务点编号，表现层可把不同玩家的 id 映射到同一场景任务点（任务可重叠）；
	// 规则层只负责计数，总目标 = 船员数 × TasksPerCrew（幽灵的任务保留，死亡不清零）。
	int32 CrewCount = 0;
	int32 SeatIndex = 0;
	for (const int32 Seat : Seats)
	{
		if (SeatRole.FindChecked(Seat) == EMGC_SDRole::Crewmate)
		{
			TArray<int32>& TaskList = AssignedTasks.Add(Seat);
			TaskList.Reserve(FMath::Max(Config.TasksPerCrew, 0));
			for (int32 TaskIdx = 0; TaskIdx < Config.TasksPerCrew; ++TaskIdx)
			{
				TaskList.Add(SeatIndex * 100 + TaskIdx);
			}
			++CrewCount;
		}
		++SeatIndex;
	}
	TotalTasksTarget = CrewCount * FMath::Max(Config.TasksPerCrew, 0);

	// Phase=FreeRoam、Time=0 由成员默认值给出（构造不广播事件）
}

// ---------------- 主循环 ----------------

void FMGC_SDRules::Tick(float DeltaTime)
{
	if (Phase == EMGC_SDPhase::Finished) return;

	Time += DeltaTime;
	const float PhaseTime = Time - PhaseStart;

	switch (Phase)
	{
	case EMGC_SDPhase::FreeRoam:
	{
		// 击杀冷却推进（仅 FreeRoam；会议期间冻结）
		for (TPair<int32, float>& Pair : KillCd)
		{
			Pair.Value = FMath::Max(0.f, Pair.Value - DeltaTime);
		}

		// 破坏倒计时推进；归零 → 内鬼胜
		if (bSabotageActive)
		{
			SabotageRemaining = FMath::Max(0.f, SabotageRemaining - DeltaTime);
			if (SabotageRemaining <= 0.f)
			{
				CheckWinCondition();
				if (Phase != EMGC_SDPhase::Finished)
				{
					bSabotageActive = false; // 兜底（正常路径倒计时归零必判内鬼胜）
				}
			}
		}
		break;
	}

	case EMGC_SDPhase::Meeting:
		if (PhaseTime >= Config.DiscussionSeconds)
		{
			SetPhase(EMGC_SDPhase::Voting);
		}
		break;

	case EMGC_SDPhase::Voting:
		// 全员存活者投完立即开票，否则到时开票
		if (HasEveryoneVoted() || PhaseTime >= Config.VotingSeconds)
		{
			ResolveVotes();
		}
		break;

	case EMGC_SDPhase::Ejection:
		if (PhaseTime >= Config.EjectionSeconds)
		{
			// 回 FreeRoam：击杀冷却全员重置、选票清空
			for (TPair<int32, float>& Pair : KillCd)
			{
				Pair.Value = Config.KillCooldownSeconds;
			}
			Votes.Reset();
			VotedSeats.Reset();
			SetPhase(EMGC_SDPhase::FreeRoam);
		}
		break;

	default:
		break;
	}
}

// ---------------- 输入 ----------------

bool FMGC_SDRules::TryKill(int32 KillerSeat, int32 VictimSeat)
{
	if (Phase != EMGC_SDPhase::FreeRoam) return false;
	// Killer 必须是存活内鬼（距离/视线校验由调用方在调用前完成）
	if (!IsAlive(KillerSeat) || GetRole(KillerSeat) != EMGC_SDRole::Impostor) return false;
	// Victim 必须是存活船员（内鬼不可互杀、死者不可再杀）
	if (!IsAlive(VictimSeat) || GetRole(VictimSeat) != EMGC_SDRole::Crewmate) return false;
	const float* CdPtr = KillCd.Find(KillerSeat);
	if (!CdPtr || *CdPtr > 0.f) return false;

	// 击杀成立：受害者死亡转幽灵（仍可做任务）、击杀者冷却重置、尸体记入 Corpses 供报告
	AliveSeats.Remove(VictimSeat);
	KillCd[KillerSeat] = Config.KillCooldownSeconds;
	Corpses.Add(VictimSeat);
	OnPlayerKilled.Broadcast(VictimSeat, KillerSeat);
	CheckWinCondition();
	return true;
}

bool FMGC_SDRules::CompleteTask(int32 Seat, int32 TaskId)
{
	// 幽灵船员允许做任务（无存活校验）；内鬼一律 false
	if (Phase != EMGC_SDPhase::FreeRoam || GetRole(Seat) != EMGC_SDRole::Crewmate) return false;
	const TArray<int32>* Assigned = AssignedTasks.Find(Seat);
	if (!Assigned || !Assigned->Contains(TaskId)) return false;
	TSet<int32>* Completed = CompletedTasks.Find(Seat);
	if (Completed && Completed->Contains(TaskId)) return false;

	CompletedTasks.FindOrAdd(Seat).Add(TaskId);
	++TaskProgress;
	OnTaskProgressChanged.Broadcast(TaskProgress, TotalTasksTarget);
	CheckWinCondition();
	return true;
}

bool FMGC_SDRules::TriggerSabotage(int32 ImpostorSeat)
{
	if (!UMGC_DeveloperSettings::GetActiveConfig().bEnableSDSabotage) return false;
	if (Phase != EMGC_SDPhase::FreeRoam || bSabotageActive) return false; // 当前无破坏才可触发
	if (!IsAlive(ImpostorSeat) || GetRole(ImpostorSeat) != EMGC_SDRole::Impostor) return false;

	bSabotageActive = true;
	SabotageRemaining = Config.SabotageCountdownSeconds;
	OnSabotageStarted.Broadcast();
	return true;
}

bool FMGC_SDRules::FixSabotage(int32 Seat)
{
	if (Phase != EMGC_SDPhase::FreeRoam || !bSabotageActive) return false;
	// 仅存活船员可修（幽灵不能修、内鬼不能修）
	if (!IsAlive(Seat) || GetRole(Seat) != EMGC_SDRole::Crewmate) return false;

	bSabotageActive = false;
	SabotageRemaining = 0.f;
	OnSabotageFixed.Broadcast();
	return true;
}

bool FMGC_SDRules::StartMeeting(int32 CallerSeat, int32 ReportedCorpseSeat)
{
	if (Phase != EMGC_SDPhase::FreeRoam || !IsAlive(CallerSeat)) return false;

	// 会议重置：清尸体（已上报）、清选票、取消进行中的破坏（静默，不广播 SabotageFixed）、复位放逐记录
	Corpses.Reset();
	Votes.Reset();
	VotedSeats.Reset();
	bSabotageActive = false;
	SabotageRemaining = 0.f;
	LastEjectedSeat = INDEX_NONE;

	SetPhase(EMGC_SDPhase::Meeting);
	OnMeetingStarted.Broadcast(CallerSeat, ReportedCorpseSeat);
	return true;
}

bool FMGC_SDRules::CastVote(int32 VoterSeat, int32 TargetSeat)
{
	if (Phase != EMGC_SDPhase::Voting || !IsAlive(VoterSeat) || VotedSeats.Contains(VoterSeat)) return false;
	// TargetSeat = INDEX_NONE（弃票）或存活席位：死者/离场席位不可被投票
	//（Among Us 正统规则；否则放逐死者 = 无损消耗一场会议，污染放逐展示）
	if (TargetSeat != INDEX_NONE && !IsAlive(TargetSeat)) return false;

	FMGC_SDVoteRecord Record;
	Record.VoterSeat = VoterSeat;
	Record.TargetSeat = TargetSeat;
	Votes.Add(Record);
	VotedSeats.Add(VoterSeat);
	OnVoteCast.Broadcast(VoterSeat, TargetSeat);
	return true;
}

void FMGC_SDRules::CheckWinCondition()
{
	if (Phase == EMGC_SDPhase::Finished || Winner != EMGC_SDWinner::None) return;

	// 1) 任务全部完成 → 船员胜
	if (TotalTasksTarget > 0 && TaskProgress >= TotalTasksTarget)
	{
		Finish(EMGC_SDWinner::Crew);
		return;
	}
	// 2) 存活内鬼数 == 0 → 船员胜
	if (NumAliveImpostors() == 0)
	{
		Finish(EMGC_SDWinner::Crew);
		return;
	}
	// 3) 存活内鬼数 >= 存活船员数（杀穿）或 破坏倒计时归零 → 内鬼胜
	if (NumAliveImpostors() >= NumAliveCrew() || (bSabotageActive && SabotageRemaining <= 0.f))
	{
		Finish(EMGC_SDWinner::Impostor);
	}
}

void FMGC_SDRules::RemoveSeat(int32 Seat)
{
	if (!SeatRole.Contains(Seat) || Phase == EMGC_SDPhase::Finished) return; // 未入局席位 / 已终局
	if (RemovedSeats.Contains(Seat)) return; // 幂等：重复移出无副作用
	RemovedSeats.Add(Seat);

	// 永久离场：移出存活集（杀穿判定/提前开票 HasEveryoneVoted 不再计入），
	// 不产生尸体、不广播 OnPlayerKilled/OnPlayerEjected（非游戏内死亡语义）
	AliveSeats.Remove(Seat);

	if (GetRole(Seat) == EMGC_SDRole::Crewmate)
	{
		// 未完成任务从总目标剔除（含幽灵遗留任务），保任务胜利可达
		int32 Unfinished = 0;
		if (const TArray<int32>* Assigned = AssignedTasks.Find(Seat))
		{
			const TSet<int32>* Completed = CompletedTasks.Find(Seat);
			for (const int32 TaskId : *Assigned)
			{
				if (!Completed || !Completed->Contains(TaskId))
				{
					++Unfinished;
				}
			}
		}
		if (Unfinished > 0)
		{
			TotalTasksTarget = FMath::Max(0, TotalTasksTarget - Unfinished);
			OnTaskProgressChanged.Broadcast(TaskProgress, TotalTasksTarget);
		}
	}

	// 移出可能直接触发胜负（如移出唯一内鬼 → 内鬼清零船员胜；或杀穿条件成立 → 内鬼胜）
	CheckWinCondition();
}

// ---------------- 查询 ----------------

float FMGC_SDRules::GetPhaseTimeRemaining() const
{
	switch (Phase)
	{
	case EMGC_SDPhase::Meeting:
		return FMath::Max(Config.DiscussionSeconds - (Time - PhaseStart), 0.f);
	case EMGC_SDPhase::Voting:
		return FMath::Max(Config.VotingSeconds - (Time - PhaseStart), 0.f);
	case EMGC_SDPhase::Ejection:
		return FMath::Max(Config.EjectionSeconds - (Time - PhaseStart), 0.f);
	// FreeRoam 无阶段倒计时（破坏倒计时走 GetSabotageTimeRemaining）；Finished 恒 0
	default:
		return 0.f;
	}
}

TArray<int32> FMGC_SDRules::GetAssignedTasks(int32 Seat) const
{
	const TArray<int32>* Found = AssignedTasks.Find(Seat);
	return Found ? *Found : TArray<int32>();
}

bool FMGC_SDRules::IsTaskCompleted(int32 Seat, int32 TaskId) const
{
	const TSet<int32>* Completed = CompletedTasks.Find(Seat);
	return Completed && Completed->Contains(TaskId);
}

int32 FMGC_SDRules::NumAliveCrew() const
{
	int32 Count = 0;
	for (const int32 Seat : Seats)
	{
		if (AliveSeats.Contains(Seat) && SeatRole.FindChecked(Seat) == EMGC_SDRole::Crewmate)
		{
			++Count;
		}
	}
	return Count;
}

int32 FMGC_SDRules::NumAliveImpostors() const
{
	int32 Count = 0;
	for (const int32 Seat : Seats)
	{
		if (AliveSeats.Contains(Seat) && SeatRole.FindChecked(Seat) == EMGC_SDRole::Impostor)
		{
			++Count;
		}
	}
	return Count;
}

int32 FMGC_SDRules::NumImpostorsAssigned() const
{
	int32 Count = 0;
	for (const TPair<int32, EMGC_SDRole>& Pair : SeatRole)
	{
		if (Pair.Value == EMGC_SDRole::Impostor)
		{
			++Count;
		}
	}
	return Count;
}

TArray<int32> FMGC_SDRules::GetImpostorSeats() const
{
	TArray<int32> ImpostorSeats;
	for (const int32 Seat : Seats)
	{
		if (SeatRole.FindChecked(Seat) == EMGC_SDRole::Impostor)
		{
			ImpostorSeats.Add(Seat);
		}
	}
	return ImpostorSeats;
}

// ---------------- 内部 ----------------

void FMGC_SDRules::SetPhase(EMGC_SDPhase NewPhase)
{
	if (Phase == NewPhase) return;
	Phase = NewPhase;
	PhaseStart = Time;
	OnPhaseChanged.Broadcast(NewPhase);
}

void FMGC_SDRules::ResolveVotes()
{
	// 计票：真实席位各一桶，弃票（INDEX_NONE = -1）单独一桶
	TMap<int32, int32> Tally;
	for (const FMGC_SDVoteRecord& Vote : Votes)
	{
		++Tally.FindOrAdd(Vote.TargetSeat);
	}

	int32 SkipCount = 0;
	if (const int32* SkipBucket = Tally.Find(INDEX_NONE))
	{
		SkipCount = *SkipBucket;
	}

	// 得票最高的真实席位；记录是否唯一最高
	int32 BestSeat = INDEX_NONE;
	int32 BestCount = 0;
	bool bUnique = false;
	for (const TPair<int32, int32>& Pair : Tally)
	{
		if (Pair.Key == INDEX_NONE) continue;
		if (Pair.Value > BestCount)
		{
			BestCount = Pair.Value;
			BestSeat = Pair.Key;
			bUnique = true;
		}
		else if (Pair.Value == BestCount)
		{
			bUnique = false; // 平票
		}
	}

	// 放逐条件：最高票唯一、是真实席位（非 Skip）、且严格大于弃票数；
	// 平票 / 弃票最多 / 弃票并列最多 → 无人放逐
	int32 EjectedSeat = INDEX_NONE;
	if (BestSeat != INDEX_NONE && bUnique && BestCount > SkipCount)
	{
		EjectedSeat = BestSeat;
	}

	if (EjectedSeat != INDEX_NONE)
	{
		AliveSeats.Remove(EjectedSeat); // 死亡转幽灵（船员幽灵仍可做任务）
		LastEjectedSeat = EjectedSeat;
		OnPlayerEjected.Broadcast(EjectedSeat);
	}
	else
	{
		LastEjectedSeat = INDEX_NONE;
	}

	OnVoteResolved.Broadcast(EjectedSeat);
	SetPhase(EMGC_SDPhase::Ejection);
	CheckWinCondition(); // 放逐可能触发胜负（如最后一名内鬼被放逐 → 船员胜）
}

void FMGC_SDRules::Finish(EMGC_SDWinner InWinner)
{
	Winner = InWinner; // 先置位，OnPhaseChanged 观察者即可读到 Winner
	SetPhase(EMGC_SDPhase::Finished);
	OnFinished.Broadcast(InWinner);
}

bool FMGC_SDRules::HasEveryoneVoted() const
{
	for (const int32 Seat : Seats)
	{
		if (AliveSeats.Contains(Seat) && !VotedSeats.Contains(Seat)) return false;
	}
	return true;
}
