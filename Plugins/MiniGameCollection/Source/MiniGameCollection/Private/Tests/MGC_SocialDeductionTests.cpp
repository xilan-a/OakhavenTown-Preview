// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Solvers/MGC_SDRules.h"
#include "Types/MGC_SDTypes.h"

namespace
{
	/** 小时间参数 Config：Discussion/Voting/Ejection 秒级 + KillCd 1s，便于 TickTo 快速驱动（破坏倒计时按用例覆盖） */
	FMGC_SDConfig MakeCfg(float SabotageCountdown = 45.f)
	{
		FMGC_SDConfig Cfg;
		Cfg.KillCooldownSeconds = 1.f;
		Cfg.SabotageCountdownSeconds = SabotageCountdown;
		Cfg.TasksPerCrew = 3;
		Cfg.DiscussionSeconds = 0.2f;
		Cfg.VotingSeconds = 0.2f;
		Cfg.EjectionSeconds = 0.1f;
		return Cfg;
	}

	/** 一步推进到目标比赛时间 */
	void TickTo(FMGC_SDRules& Rules, float TargetTime)
	{
		const float Now = Rules.GetTime();
		if (TargetTime > Now)
		{
			Rules.Tick(TargetTime - Now);
		}
	}

	/** 角色分组（测试与服务端同侧，GetRole 合法）：OutImpostor = 内鬼席位，OutCrew = 船员名单 */
	void SplitByRole(const FMGC_SDRules& Rules, const TArray<int32>& Seats, int32& OutImpostor, TArray<int32>& OutCrew)
	{
		OutImpostor = INDEX_NONE;
		OutCrew.Reset();
		for (const int32 Seat : Seats)
		{
			if (Rules.GetRole(Seat) == EMGC_SDRole::Impostor)
			{
				OutImpostor = Seat;
			}
			else
			{
				OutCrew.Add(Seat);
			}
		}
	}

	/**
	 * 开会并推进到投票期（Discussion=0.2 → 推 0.25 必进入 Voting）。
	 * 返回投票期起点的近似时间（相位切换时 PhaseStart 置为 Tick 结束时间，即该返回值）。
	 */
	float DriveToVoting(FMGC_SDRules& Rules, int32 CallerSeat)
	{
		const float T0 = Rules.GetTime();
		Rules.StartMeeting(CallerSeat);
		TickTo(Rules, T0 + 0.25f);
		return Rules.GetTime();
	}
}

// ---------------- 身份分配 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_SDRoleAssignmentTest,
	"MiniGameCollection.SocialDeduction.Rules.RoleAssignment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_SDRoleAssignmentTest::RunTest(const FString& Parameters)
{
	// 4 / 6 人 → 恰 1 内鬼；7 / 8 人 → 恰 2 内鬼
	for (const int32 NumPlayers : {4, 6, 7, 8})
	{
		TArray<int32> Seats;
		for (int32 Index = 1; Index <= NumPlayers; ++Index)
		{
			Seats.Add(Index);
		}

		FMGC_SDRules Rules(MakeCfg(), Seats, 42);
		const int32 ExpectedImpostors = NumPlayers >= 7 ? 2 : 1;
		TestEqual(*FString::Printf(TEXT("%d 人局内鬼数"), NumPlayers), Rules.NumImpostorsAssigned(), ExpectedImpostors);
		TestEqual(*FString::Printf(TEXT("%d 人局内鬼名单大小"), NumPlayers), Rules.GetImpostorSeats().Num(), ExpectedImpostors);
		TestEqual(TEXT("开局为 FreeRoam"), Rules.GetPhase(), EMGC_SDPhase::FreeRoam);
		TestEqual(TEXT("无胜方"), Rules.GetWinner(), EMGC_SDWinner::None);

		// 名单与身份一致 + 全员存活 + 全员有有效身份
		for (const int32 Seat : Seats)
		{
			TestTrue(*FString::Printf(TEXT("%d 人局席位 %d 存活"), NumPlayers, Seat), Rules.IsAlive(Seat));
			const EMGC_SDRole Role = Rules.GetRole(Seat);
			TestTrue(*FString::Printf(TEXT("%d 人局席位 %d 身份有效"), NumPlayers, Seat),
				Role == EMGC_SDRole::Crewmate || Role == EMGC_SDRole::Impostor);
		}
	}

	// 同种子结果一致：内鬼互见名单逐席位一致
	TArray<int32> Seats6 = { 1, 2, 3, 4, 5, 6 };
	FMGC_SDRules First(MakeCfg(), Seats6, 7);
	FMGC_SDRules Second(MakeCfg(), Seats6, 7);
	const TArray<int32> ImpFirst = First.GetImpostorSeats();
	const TArray<int32> ImpSecond = Second.GetImpostorSeats();
	TestTrue(TEXT("同种子内鬼名单一致"), ImpFirst == ImpSecond);
	for (const int32 Seat : Seats6)
	{
		TestTrue(*FString::Printf(TEXT("同种子席位 %d 身份一致"), Seat), First.GetRole(Seat) == Second.GetRole(Seat));
	}

	// 8 人局：2 内鬼互见同一份名单
	TArray<int32> Seats8 = { 1, 2, 3, 4, 5, 6, 7, 8 };
	FMGC_SDRules Eight(MakeCfg(), Seats8, 99);
	const TArray<int32> ImpEight = Eight.GetImpostorSeats();
	TestEqual(TEXT("8 人局 2 内鬼"), ImpEight.Num(), 2);
	for (const int32 Seat : ImpEight)
	{
		TestEqual(TEXT("名单成员身份为内鬼"), Eight.GetRole(Seat), EMGC_SDRole::Impostor);
	}

	return true;
}

// ---------------- 击杀流程 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_SDKillFlowTest,
	"MiniGameCollection.SocialDeduction.Rules.KillFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_SDKillFlowTest::RunTest(const FString& Parameters)
{
	FMGC_SDConfig Cfg = MakeCfg();
	TArray<int32> Seats = { 1, 2, 3, 4 };
	FMGC_SDRules Rules(Cfg, Seats, 5);

	int32 Impostor = INDEX_NONE;
	TArray<int32> Crew;
	SplitByRole(Rules, Seats, Impostor, Crew);
	const int32 Victim = Crew[0];
	const int32 OtherCrew = Crew[1];

	// 开局即冷却
	TestEqual(TEXT("开局即冷却"), Rules.GetKillCooldownRemaining(Impostor), Cfg.KillCooldownSeconds);

	// 冷却中拒杀
	TestEqual(TEXT("冷却中拒杀"), Rules.TryKill(Impostor, Victim), false);
	TestTrue(TEXT("受害者仍存活"), Rules.IsAlive(Victim));
	TestFalse(TEXT("未产生幽灵"), Rules.IsGhost(Victim));

	// 冷却好击杀成功
	int32 KilledSeat = -1;
	int32 KillerSeat = -1;
	Rules.OnPlayerKilled.AddLambda([&KilledSeat, &KillerSeat](int32 VictimSeat, int32 Killer)
	{
		KilledSeat = VictimSeat;
		KillerSeat = Killer;
	});
	TickTo(Rules, 1.0f);
	TestEqual(TEXT("冷却归零"), Rules.GetKillCooldownRemaining(Impostor), 0.f);
	TestEqual(TEXT("冷却好击杀成功"), Rules.TryKill(Impostor, Victim), true);
	TestEqual(TEXT("事件受害者"), KilledSeat, Victim);
	TestEqual(TEXT("事件击杀者"), KillerSeat, Impostor);
	TestFalse(TEXT("受害者死亡"), Rules.IsAlive(Victim));
	TestTrue(TEXT("死后进入幽灵态"), Rules.IsGhost(Victim));
	TestTrue(TEXT("尸体记入 Corpses"), Rules.GetCorpses().Contains(Victim));
	TestEqual(TEXT("击杀者冷却重置"), Rules.GetKillCooldownRemaining(Impostor), Cfg.KillCooldownSeconds);

	// 死人不可再杀
	TickTo(Rules, 2.1f);
	TestEqual(TEXT("对死者击杀被拒"), Rules.TryKill(Impostor, Victim), false);

	// 船员当凶手被拒（含船员杀内鬼）
	TestEqual(TEXT("船员击杀被拒"), Rules.TryKill(OtherCrew, Impostor), false);
	TestTrue(TEXT("内鬼仍存活"), Rules.IsAlive(Impostor));

	// 内鬼杀内鬼被拒（7 人局 2 内鬼）
	TArray<int32> Seats7 = { 11, 12, 13, 14, 15, 16, 17 };
	FMGC_SDRules Rules7(Cfg, Seats7, 9);
	TArray<int32> Impostors7;
	for (const int32 Seat : Seats7)
	{
		if (Rules7.GetRole(Seat) == EMGC_SDRole::Impostor)
		{
			Impostors7.Add(Seat);
		}
	}
	TestEqual(TEXT("7 人局 2 内鬼"), Impostors7.Num(), 2);
	TickTo(Rules7, 1.0f);
	TestEqual(TEXT("内鬼杀内鬼被拒"), Rules7.TryKill(Impostors7[0], Impostors7[1]), false);
	TestTrue(TEXT("内鬼受害者仍存活"), Rules7.IsAlive(Impostors7[1]));

	// 会议期击杀/做任务一律拒绝
	TestTrue(TEXT("船员开会"), Rules.StartMeeting(OtherCrew));
	TestEqual(TEXT("会议期击杀被拒"), Rules.TryKill(Impostor, OtherCrew), false);
	const int32 SomeTask = Rules.GetAssignedTasks(OtherCrew)[0];
	TestEqual(TEXT("会议期做任务被拒"), Rules.CompleteTask(OtherCrew, SomeTask), false);

	return true;
}

// ---------------- 幽灵任务 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_SDGhostTasksTest,
	"MiniGameCollection.SocialDeduction.Rules.GhostTasks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_SDGhostTasksTest::RunTest(const FString& Parameters)
{
	FMGC_SDConfig Cfg = MakeCfg();
	TArray<int32> Seats = { 1, 2, 3, 4 };
	FMGC_SDRules Rules(Cfg, Seats, 12);

	int32 Impostor = INDEX_NONE;
	TArray<int32> Crew;
	SplitByRole(Rules, Seats, Impostor, Crew);
	const int32 GhostSeat = Crew[0];
	const int32 OtherCrew = Crew[1];
	const int32 ThirdCrew = Crew[2];

	// 总目标 = 船员数(3) × TasksPerCrew(3)
	TestEqual(TEXT("总目标=船员数×TasksPerCrew"), Rules.GetTotalTasksTarget(), 9);
	TestEqual(TEXT("初始进度 0"), Rules.GetTaskProgress(), 0);

	// 击杀一名船员 → 幽灵
	TickTo(Rules, 1.0f);
	TestEqual(TEXT("击杀成立"), Rules.TryKill(Impostor, GhostSeat), true);
	TestTrue(TEXT("GhostSeat 为幽灵"), Rules.IsGhost(GhostSeat));

	// 幽灵可继续完成任务并推进进度
	const TArray<int32> GhostTasks = Rules.GetAssignedTasks(GhostSeat);
	TestEqual(TEXT("幽灵任务清单 3 个"), GhostTasks.Num(), 3);

	int32 LastProgress = -1;
	int32 LastTotal = -1;
	Rules.OnTaskProgressChanged.AddLambda([&LastProgress, &LastTotal](int32 Progress, int32 Total)
	{
		LastProgress = Progress;
		LastTotal = Total;
	});

	TestEqual(TEXT("幽灵完成任务"), Rules.CompleteTask(GhostSeat, GhostTasks[0]), true);
	TestEqual(TEXT("进度事件推进"), LastProgress, 1);
	TestEqual(TEXT("进度事件总数"), LastTotal, 9);
	TestEqual(TEXT("进度查询"), Rules.GetTaskProgress(), 1);
	TestTrue(TEXT("任务标记完成"), Rules.IsTaskCompleted(GhostSeat, GhostTasks[0]));

	// 重复完成 / 非清单任务 / 内鬼做任务 → 一律拒绝
	TestEqual(TEXT("重复完成被拒"), Rules.CompleteTask(GhostSeat, GhostTasks[0]), false);
	const TArray<int32> OtherTasks = Rules.GetAssignedTasks(OtherCrew);
	TestEqual(TEXT("他人清单任务被拒"), Rules.CompleteTask(GhostSeat, OtherTasks[0]), false);
	TestEqual(TEXT("内鬼做任务恒 false"), Rules.CompleteTask(Impostor, GhostTasks[1]), false);
	TestEqual(TEXT("内鬼做任意 id 恒 false"), Rules.CompleteTask(Impostor, 999), false);
	TestEqual(TEXT("进度不变"), Rules.GetTaskProgress(), 1);

	// 进度满 → 船员胜
	bool bFinished = false;
	EMGC_SDWinner Winner = EMGC_SDWinner::None;
	Rules.OnFinished.AddLambda([&bFinished, &Winner](EMGC_SDWinner InWinner)
	{
		bFinished = true;
		Winner = InWinner;
	});

	for (const int32 TaskId : GhostTasks)
	{
		Rules.CompleteTask(GhostSeat, TaskId);
	}
	for (const int32 TaskId : Rules.GetAssignedTasks(OtherCrew))
	{
		Rules.CompleteTask(OtherCrew, TaskId);
	}
	for (const int32 TaskId : Rules.GetAssignedTasks(ThirdCrew))
	{
		Rules.CompleteTask(ThirdCrew, TaskId);
	}

	TestTrue(TEXT("进度满触发船员胜"), bFinished);
	TestEqual(TEXT("胜方为船员"), Winner, EMGC_SDWinner::Crew);
	TestEqual(TEXT("阶段 Finished"), Rules.GetPhase(), EMGC_SDPhase::Finished);
	TestEqual(TEXT("进度=总目标"), Rules.GetTaskProgress(), Rules.GetTotalTasksTarget());

	return true;
}

// ---------------- 计票裁决 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_SDVoteTallyTest,
	"MiniGameCollection.SocialDeduction.Rules.VoteTally",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_SDVoteTallyTest::RunTest(const FString& Parameters)
{
	// 场景 A：最高票唯一且大于弃票 → 放逐（放逐船员，比赛继续）
	{
		FMGC_SDConfig Cfg = MakeCfg();
		TArray<int32> Seats = { 1, 2, 3, 4 };
		FMGC_SDRules Rules(Cfg, Seats, 21);
		int32 Impostor = INDEX_NONE;
		TArray<int32> Crew;
		SplitByRole(Rules, Seats, Impostor, Crew);
		const int32 Target = Crew[0];

		DriveToVoting(Rules, Crew[1]);
		TestEqual(TEXT("A 进入投票期"), Rules.GetPhase(), EMGC_SDPhase::Voting);

		int32 EjectedByEvent = -2;
		int32 ResolvedSeat = -3;
		int32 VoteCastCount = 0;
		Rules.OnPlayerEjected.AddLambda([&EjectedByEvent](int32 Seat) { EjectedByEvent = Seat; });
		Rules.OnVoteResolved.AddLambda([&ResolvedSeat](int32 EjectedSeat) { ResolvedSeat = EjectedSeat; });
		Rules.OnVoteCast.AddLambda([&VoteCastCount](int32, int32) { ++VoteCastCount; });

		TestTrue(TEXT("A 内鬼投目标"), Rules.CastVote(Impostor, Target));
		TestTrue(TEXT("A 船员 1 投目标"), Rules.CastVote(Crew[1], Target));
		TestTrue(TEXT("A 船员 2 投目标"), Rules.CastVote(Crew[2], Target));
		TestTrue(TEXT("A 目标本人弃票"), Rules.CastVote(Target, INDEX_NONE));
		TestEqual(TEXT("A 投票事件 4 次"), VoteCastCount, 4);

		TickTo(Rules, Rules.GetTime() + 0.01f); // 全员投完 → 提前开票
		TestEqual(TEXT("A 放逐最高票目标"), ResolvedSeat, Target);
		TestEqual(TEXT("A 放逐事件"), EjectedByEvent, Target);
		TestEqual(TEXT("A GetEjectedSeat"), Rules.GetEjectedSeat(), Target);
		TestEqual(TEXT("A 进入放逐阶段"), Rules.GetPhase(), EMGC_SDPhase::Ejection);
		TestFalse(TEXT("A 目标死亡"), Rules.IsAlive(Target));
		TestTrue(TEXT("A 目标转幽灵"), Rules.IsGhost(Target));
		TestTrue(TEXT("A 选票记录保留至 FreeRoam 前"), Rules.GetVotes().Num() == 4);
		TestEqual(TEXT("A 内鬼仍存活（比赛未结束）"), Rules.IsAlive(Impostor), true);
	}

	// 场景 B：平票 → 不放逐
	{
		TArray<int32> Seats = { 1, 2, 3, 4 };
		FMGC_SDRules Rules(MakeCfg(), Seats, 22);
		int32 Impostor = INDEX_NONE;
		TArray<int32> Crew;
		SplitByRole(Rules, Seats, Impostor, Crew);

		DriveToVoting(Rules, Crew[0]);
		int32 ResolvedSeat = -3;
		Rules.OnVoteResolved.AddLambda([&ResolvedSeat](int32 EjectedSeat) { ResolvedSeat = EjectedSeat; });

		// C0→C1, C1→C0, C2→C1, I→C0 → 两席各 2 票平票
		TestTrue(TEXT("B C0 投 C1"), Rules.CastVote(Crew[0], Crew[1]));
		TestTrue(TEXT("B C1 投 C0"), Rules.CastVote(Crew[1], Crew[0]));
		TestTrue(TEXT("B C2 投 C1"), Rules.CastVote(Crew[2], Crew[1]));
		TestTrue(TEXT("B 内鬼投 C0"), Rules.CastVote(Impostor, Crew[0]));

		TickTo(Rules, Rules.GetTime() + 0.01f);
		TestEqual(TEXT("B 平票无人放逐"), ResolvedSeat, INDEX_NONE);
		TestEqual(TEXT("B GetEjectedSeat 为空"), Rules.GetEjectedSeat(), INDEX_NONE);
		TestEqual(TEXT("B 进入放逐阶段"), Rules.GetPhase(), EMGC_SDPhase::Ejection);
		for (const int32 Seat : Seats)
		{
			TestTrue(*FString::Printf(TEXT("B 席位 %d 无人死亡"), Seat), Rules.IsAlive(Seat));
		}
	}

	// 场景 C：弃票最多 → 不放逐
	{
		TArray<int32> Seats = { 1, 2, 3, 4 };
		FMGC_SDRules Rules(MakeCfg(), Seats, 23);
		int32 Impostor = INDEX_NONE;
		TArray<int32> Crew;
		SplitByRole(Rules, Seats, Impostor, Crew);

		DriveToVoting(Rules, Crew[0]);
		int32 ResolvedSeat = -3;
		Rules.OnVoteResolved.AddLambda([&ResolvedSeat](int32 EjectedSeat) { ResolvedSeat = EjectedSeat; });

		// C0/C1/内鬼弃票，C2 投 C0 → 弃票 3 > C0 1 票
		TestTrue(TEXT("C C0 弃票"), Rules.CastVote(Crew[0], INDEX_NONE));
		TestTrue(TEXT("C C1 弃票"), Rules.CastVote(Crew[1], INDEX_NONE));
		TestTrue(TEXT("C C2 投 C0"), Rules.CastVote(Crew[2], Crew[0]));
		TestTrue(TEXT("C 内鬼弃票"), Rules.CastVote(Impostor, INDEX_NONE));

		TickTo(Rules, Rules.GetTime() + 0.01f);
		TestEqual(TEXT("C 弃票最多不放逐"), ResolvedSeat, INDEX_NONE);
		for (const int32 Seat : Seats)
		{
			TestTrue(*FString::Printf(TEXT("C 席位 %d 无人死亡"), Seat), Rules.IsAlive(Seat));
		}
	}

	// 场景 D：全员投完提前开票（Voting 计时未到就 resolve）
	{
		FMGC_SDConfig Cfg = MakeCfg();
		TArray<int32> Seats = { 1, 2, 3, 4 };
		FMGC_SDRules Rules(Cfg, Seats, 24);
		int32 Impostor = INDEX_NONE;
		TArray<int32> Crew;
		SplitByRole(Rules, Seats, Impostor, Crew);

		const float VotingStartTime = DriveToVoting(Rules, Crew[0]);
		TestEqual(TEXT("D 进入投票期"), Rules.GetPhase(), EMGC_SDPhase::Voting);

		bool bResolved = false;
		int32 ResolvedSeat = -3;
		Rules.OnVoteResolved.AddLambda([&bResolved, &ResolvedSeat](int32 EjectedSeat)
		{
			bResolved = true;
			ResolvedSeat = EjectedSeat;
		});

		// C0→C1, C1→C0, C2→C1, I→弃票 → C1 两票唯一最高（放逐船员，比赛继续）
		TestTrue(TEXT("D C0 投 C1"), Rules.CastVote(Crew[0], Crew[1]));
		TestTrue(TEXT("D C1 投 C0"), Rules.CastVote(Crew[1], Crew[0]));
		TestTrue(TEXT("D C2 投 C1"), Rules.CastVote(Crew[2], Crew[1]));
		TestTrue(TEXT("D 内鬼弃票"), Rules.CastVote(Impostor, INDEX_NONE));

		Rules.Tick(0.01f); // 全员投完 → 立即开票
		TestTrue(TEXT("D 已提前开票"), bResolved);
		// 投票期起点 = VotingStartTime（PhaseStart），超时点 = VotingStartTime + VotingSeconds
		TestTrue(TEXT("D Voting 计时未到即开票"),
			Rules.GetTime() < VotingStartTime + Cfg.VotingSeconds);
		TestEqual(TEXT("D 放逐 C1"), ResolvedSeat, Crew[1]);
		TestFalse(TEXT("D C1 死亡"), Rules.IsAlive(Crew[1]));
	}

	return true;
}

// ---------------- 胜负条件 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_SDWinConditionsTest,
	"MiniGameCollection.SocialDeduction.Rules.WinConditions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_SDWinConditionsTest::RunTest(const FString& Parameters)
{
	// 场景 1：存活内鬼数 == 0 → 船员胜（放逐唯一内鬼）
	{
		TArray<int32> Seats = { 1, 2, 3, 4 };
		FMGC_SDRules Rules(MakeCfg(), Seats, 31);
		int32 Impostor = INDEX_NONE;
		TArray<int32> Crew;
		SplitByRole(Rules, Seats, Impostor, Crew);

		bool bFinished = false;
		EMGC_SDWinner Winner = EMGC_SDWinner::None;
		Rules.OnFinished.AddLambda([&bFinished, &Winner](EMGC_SDWinner InWinner)
		{
			bFinished = true;
			Winner = InWinner;
		});

		DriveToVoting(Rules, Crew[0]);
		TestTrue(TEXT("全员投内鬼 1"), Rules.CastVote(Crew[0], Impostor));
		TestTrue(TEXT("全员投内鬼 2"), Rules.CastVote(Crew[1], Impostor));
		TestTrue(TEXT("全员投内鬼 3"), Rules.CastVote(Crew[2], Impostor));
		TestTrue(TEXT("内鬼弃票"), Rules.CastVote(Impostor, INDEX_NONE));
		Rules.Tick(0.01f);

		TestTrue(TEXT("内鬼清零触发船员胜"), bFinished);
		TestEqual(TEXT("胜方为船员"), Winner, EMGC_SDWinner::Crew);
		TestEqual(TEXT("GetWinner 为船员"), Rules.GetWinner(), EMGC_SDWinner::Crew);
		TestEqual(TEXT("阶段 Finished"), Rules.GetPhase(), EMGC_SDPhase::Finished);
		TestFalse(TEXT("内鬼被放逐"), Rules.IsAlive(Impostor));
	}

	// 场景 2：存活内鬼数 >= 存活船员数 → 内鬼胜（连续击杀杀穿）
	{
		TArray<int32> Seats = { 1, 2, 3, 4 };
		FMGC_SDRules Rules(MakeCfg(), Seats, 32);
		int32 Impostor = INDEX_NONE;
		TArray<int32> Crew;
		SplitByRole(Rules, Seats, Impostor, Crew);

		bool bFinished = false;
		EMGC_SDWinner Winner = EMGC_SDWinner::None;
		Rules.OnFinished.AddLambda([&bFinished, &Winner](EMGC_SDWinner InWinner)
		{
			bFinished = true;
			Winner = InWinner;
		});

		TickTo(Rules, 1.0f);
		TestEqual(TEXT("首杀"), Rules.TryKill(Impostor, Crew[0]), true);
		TestFalse(TEXT("2 船员对 1 内鬼尚未杀穿"), bFinished);
		TestEqual(TEXT("首杀后仍 FreeRoam"), Rules.GetPhase(), EMGC_SDPhase::FreeRoam);

		TickTo(Rules, 2.0f); // 冷却恢复
		TestEqual(TEXT("第二杀"), Rules.TryKill(Impostor, Crew[1]), true);
		TestTrue(TEXT("1 船员对 1 内鬼 → 内鬼胜"), bFinished);
		TestEqual(TEXT("胜方为内鬼"), Winner, EMGC_SDWinner::Impostor);
		TestEqual(TEXT("GetWinner 为内鬼"), Rules.GetWinner(), EMGC_SDWinner::Impostor);
	}

	// 场景 3：破坏倒计时归零 → 内鬼胜
	{
		FMGC_SDConfig Cfg = MakeCfg();
		Cfg.SabotageCountdownSeconds = 0.5f;
		TArray<int32> Seats = { 1, 2, 3, 4 };
		FMGC_SDRules Rules(Cfg, Seats, 33);
		int32 Impostor = INDEX_NONE;
		TArray<int32> Crew;
		SplitByRole(Rules, Seats, Impostor, Crew);

		bool bFinished = false;
		EMGC_SDWinner Winner = EMGC_SDWinner::None;
		Rules.OnFinished.AddLambda([&bFinished, &Winner](EMGC_SDWinner InWinner)
		{
			bFinished = true;
			Winner = InWinner;
		});

		TestTrue(TEXT("触发破坏"), Rules.TriggerSabotage(Impostor));
		TestTrue(TEXT("破坏进行中"), Rules.IsSabotageActive());
		TestEqual(TEXT("剩余倒计时"), Rules.GetSabotageTimeRemaining(), Cfg.SabotageCountdownSeconds);

		TickTo(Rules, 0.49f);
		TestFalse(TEXT("倒计时未到不结束"), bFinished);
		TestTrue(TEXT("仍在破坏中"), Rules.IsSabotageActive());

		TickTo(Rules, 0.51f);
		TestTrue(TEXT("破坏归零 → 内鬼胜"), bFinished);
		TestEqual(TEXT("胜方为内鬼"), Winner, EMGC_SDWinner::Impostor);
		TestEqual(TEXT("阶段 Finished"), Rules.GetPhase(), EMGC_SDPhase::Finished);
	}

	return true;
}

// ---------------- 会议流程 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_SDMeetingFlowTest,
	"MiniGameCollection.SocialDeduction.Rules.MeetingFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_SDMeetingFlowTest::RunTest(const FString& Parameters)
{
	// SabotageCountdown=0.5s：若会议未取消破坏，回 FreeRoam 后必过期判内鬼胜 → 可证明取消生效
	FMGC_SDConfig Cfg = MakeCfg(0.5f);
	TArray<int32> Seats = { 1, 2, 3, 4 };
	FMGC_SDRules Rules(Cfg, Seats, 41);
	int32 Impostor = INDEX_NONE;
	TArray<int32> Crew;
	SplitByRole(Rules, Seats, Impostor, Crew);
	const int32 DeadCrew = Crew[0];
	const int32 Caller = Crew[1];

	// 击杀产生尸体
	TickTo(Rules, 1.0f);
	TestEqual(TEXT("击杀成立"), Rules.TryKill(Impostor, DeadCrew), true);
	TestTrue(TEXT("尸体在册"), Rules.GetCorpses().Contains(DeadCrew));

	// 紧急破坏
	TestTrue(TEXT("内鬼触发破坏"), Rules.TriggerSabotage(Impostor));
	TestTrue(TEXT("破坏进行中"), Rules.IsSabotageActive());
	TestEqual(TEXT("破坏中重复触发被拒"), Rules.TriggerSabotage(Impostor), false);
	TestEqual(TEXT("船员触发破坏被拒"), Rules.TriggerSabotage(Caller), false);

	// 报尸开会：Corpses 清空 + 取消破坏
	int32 EventCaller = -1;
	int32 EventCorpse = -2;
	Rules.OnMeetingStarted.AddLambda([&EventCaller, &EventCorpse](int32 CallerSeat, int32 ReportedCorpseSeat)
	{
		EventCaller = CallerSeat;
		EventCorpse = ReportedCorpseSeat;
	});
	TestTrue(TEXT("报尸开会"), Rules.StartMeeting(Caller, DeadCrew));
	TestEqual(TEXT("会议发起人事件"), EventCaller, Caller);
	TestEqual(TEXT("报告尸体席位事件"), EventCorpse, DeadCrew);
	TestEqual(TEXT("阶段 Meeting"), Rules.GetPhase(), EMGC_SDPhase::Meeting);
	TestEqual(TEXT("Corpses 清空"), Rules.GetCorpses().Num(), 0);
	TestFalse(TEXT("会议取消破坏"), Rules.IsSabotageActive());
	TestEqual(TEXT("破坏剩余清零"), Rules.GetSabotageTimeRemaining(), 0.f);

	// 会议期守卫
	TestEqual(TEXT("会议中再开会被拒"), Rules.StartMeeting(Crew[2]), false);
	TestEqual(TEXT("会议期投票被拒"), Rules.CastVote(Caller, Impostor), false);
	TestEqual(TEXT("会议期击杀被拒"), Rules.TryKill(Impostor, Caller), false);
	const int32 SomeTask = Rules.GetAssignedTasks(Caller)[0];
	TestEqual(TEXT("会议期做任务被拒"), Rules.CompleteTask(Caller, SomeTask), false);

	// 会议 → 投票 → 放逐（全员弃票无人放逐）→ FreeRoam
	TickTo(Rules, Rules.GetTime() + 0.25f); // Discussion 0.2 → Voting
	TestEqual(TEXT("进入投票期"), Rules.GetPhase(), EMGC_SDPhase::Voting);
	for (const int32 Seat : Seats)
	{
		if (Rules.IsAlive(Seat))
		{
			TestTrue(*FString::Printf(TEXT("席位 %d 弃票"), Seat), Rules.CastVote(Seat, INDEX_NONE));
		}
	}
	TickTo(Rules, Rules.GetTime() + 0.25f); // 全员投完提前开票 → Ejection
	TestEqual(TEXT("无人放逐"), Rules.GetEjectedSeat(), INDEX_NONE);
	TickTo(Rules, Rules.GetTime() + 0.15f); // Ejection 0.1 → FreeRoam
	TestEqual(TEXT("会议结束回 FreeRoam"), Rules.GetPhase(), EMGC_SDPhase::FreeRoam);

	// 击杀冷却全员重置
	TestEqual(TEXT("内鬼冷却重置"), Rules.GetKillCooldownRemaining(Impostor), Cfg.KillCooldownSeconds);
	TestEqual(TEXT("船员冷却重置"), Rules.GetKillCooldownRemaining(Caller), Cfg.KillCooldownSeconds);
	TestEqual(TEXT("冷却重置后击杀被拒"), Rules.TryKill(Impostor, Caller), false);

	// 幽灵不能开会
	TestEqual(TEXT("幽灵开会被拒"), Rules.StartMeeting(DeadCrew), false);

	// 若会议未取消破坏（0.5s 倒计时），此时早已归零判内鬼胜；仍为 FreeRoam 证明取消生效
	TickTo(Rules, Rules.GetTime() + 1.0f);
	TestEqual(TEXT("破坏倒计时已随会议取消"), Rules.GetPhase(), EMGC_SDPhase::FreeRoam);

	// 紧急破坏再修复（紧急按钮语义：外层传 ReportedCorpseSeat=INDEX_NONE）
	int32 SabotageStartedCount = 0;
	int32 SabotageFixedCount = 0;
	Rules.OnSabotageStarted.AddLambda([&SabotageStartedCount]() { ++SabotageStartedCount; });
	Rules.OnSabotageFixed.AddLambda([&SabotageFixedCount]() { ++SabotageFixedCount; });

	TestTrue(TEXT("再次触发破坏"), Rules.TriggerSabotage(Impostor));
	TestEqual(TEXT("破坏开始事件"), SabotageStartedCount, 1);
	TestFalse(TEXT("幽灵不能修"), Rules.FixSabotage(DeadCrew));
	TestFalse(TEXT("内鬼不能修"), Rules.FixSabotage(Impostor));
	TestTrue(TEXT("存活船员修复"), Rules.FixSabotage(Caller));
	TestEqual(TEXT("修复事件"), SabotageFixedCount, 1);
	TestFalse(TEXT("破坏已解除"), Rules.IsSabotageActive());
	TickTo(Rules, Rules.GetTime() + 1.0f);
	TestEqual(TEXT("修复后不判内鬼胜"), Rules.GetPhase(), EMGC_SDPhase::FreeRoam);

	return true;
}

// ---------------- 投票资格：死者不可被投 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_SDVoteDeadTargetTest,
	"MiniGameCollection.SocialDeduction.Rules.VoteDeadTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_SDVoteDeadTargetTest::RunTest(const FString& Parameters)
{
	FMGC_SDConfig Cfg = MakeCfg();
	TArray<int32> Seats = { 1, 2, 3, 4 };
	FMGC_SDRules Rules(Cfg, Seats, 51);
	int32 Impostor = INDEX_NONE;
	TArray<int32> Crew;
	SplitByRole(Rules, Seats, Impostor, Crew);
	const int32 DeadSeat = Crew[0];

	// 击杀产生死者（投票期死者恰好最多，投死者 = 内鬼无损洗会议）
	TickTo(Rules, 1.0f);
	TestEqual(TEXT("击杀成立"), Rules.TryKill(Impostor, DeadSeat), true);
	TestFalse(TEXT("目标已死亡"), Rules.IsAlive(DeadSeat));

	DriveToVoting(Rules, Crew[1]);
	TestEqual(TEXT("进入投票期"), Rules.GetPhase(), EMGC_SDPhase::Voting);

	int32 VoteCastCount = 0;
	Rules.OnVoteCast.AddLambda([&VoteCastCount](int32, int32) { ++VoteCastCount; });

	// 存活者投死者 → 一律拒绝（不产生选票记录/事件）
	TestFalse(TEXT("船员投死者被拒"), Rules.CastVote(Crew[1], DeadSeat));
	TestFalse(TEXT("内鬼投死者被拒"), Rules.CastVote(Impostor, DeadSeat));
	TestEqual(TEXT("被拒票不产生事件"), VoteCastCount, 0);

	// 未入局席位仍被拒（原校验保持）
	TestFalse(TEXT("投未入局席位被拒"), Rules.CastVote(Crew[1], 99));

	// 弃票/投存活者不受影响
	TestTrue(TEXT("弃票有效"), Rules.CastVote(Crew[1], INDEX_NONE));
	TestTrue(TEXT("投存活者有效"), Rules.CastVote(Crew[2], Crew[1]));
	TestEqual(TEXT("有效票产生事件"), VoteCastCount, 2);

	// 剩余存活者（内鬼）投完 → 提前开票；弃票 2 > Crew[1] 1 票 → 无人放逐
	TestTrue(TEXT("内鬼弃票"), Rules.CastVote(Impostor, INDEX_NONE));
	Rules.Tick(0.01f);
	TestEqual(TEXT("全员投完提前开票"), Rules.GetPhase(), EMGC_SDPhase::Ejection);
	TestEqual(TEXT("弃票最多无人放逐"), Rules.GetEjectedSeat(), INDEX_NONE);
	TestTrue(TEXT("死者未被放逐仍为幽灵"), Rules.IsGhost(DeadSeat));

	return true;
}

// ---------------- 席位永久离场（断线宽限到期释放座位） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_SDRemoveSeatTest,
	"MiniGameCollection.SocialDeduction.Rules.RemoveSeat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_SDRemoveSeatTest::RunTest(const FString& Parameters)
{
	// 7 人局：2 内鬼 + 5 船员，总目标 15；移出船员后目标缩减且任务胜利可达
	FMGC_SDConfig Cfg = MakeCfg();
	TArray<int32> Seats = { 1, 2, 3, 4, 5, 6, 7 };
	FMGC_SDRules Rules(Cfg, Seats, 61);

	TArray<int32> Impostors;
	TArray<int32> Crew;
	for (const int32 Seat : Seats)
	{
		if (Rules.GetRole(Seat) == EMGC_SDRole::Impostor)
		{
			Impostors.Add(Seat);
		}
		else
		{
			Crew.Add(Seat);
		}
	}
	TestEqual(TEXT("7 人局 2 内鬼"), Impostors.Num(), 2);
	TestEqual(TEXT("7 人局 5 船员"), Crew.Num(), 5);
	TestEqual(TEXT("初始任务总目标"), Rules.GetTotalTasksTarget(), 15);

	// 击杀一名船员（死者任务仍计入目标：幽灵可代完成）
	TickTo(Rules, 1.0f);
	TestEqual(TEXT("击杀成立"), Rules.TryKill(Impostors[0], Crew[0]), true);
	TestTrue(TEXT("死者为幽灵"), Rules.IsGhost(Crew[0]));
	TestEqual(TEXT("死者任务仍计入目标"), Rules.GetTotalTasksTarget(), 15);

	int32 EventTotal = -1;
	Rules.OnTaskProgressChanged.AddLambda([&EventTotal](int32, int32 Total) { EventTotal = Total; });

	// 移出存活船员席位（断线永久离场）：目标缩减其未完成任务数，不产生尸体，不误判终局
	Rules.RemoveSeat(Crew[1]);
	TestFalse(TEXT("离场席位不再存活"), Rules.IsAlive(Crew[1]));
	TestEqual(TEXT("任务目标缩减未完成任务数"), Rules.GetTotalTasksTarget(), 12);
	TestEqual(TEXT("目标缩减广播进度事件"), EventTotal, 12);
	TestFalse(TEXT("离场不产生尸体"), Rules.GetCorpses().Contains(Crew[1]));
	TestEqual(TEXT("移出不误判终局"), Rules.GetPhase(), EMGC_SDPhase::FreeRoam);

	// 幂等：重复移出不再缩减
	Rules.RemoveSeat(Crew[1]);
	TestEqual(TEXT("重复移出不重复缩减"), Rules.GetTotalTasksTarget(), 12);

	// 幽灵船员离场：其未完成任务同样剔除（离场者永远无法完成）
	Rules.RemoveSeat(Crew[0]);
	TestEqual(TEXT("幽灵船员离场剔除遗留任务"), Rules.GetTotalTasksTarget(), 9);
	TestEqual(TEXT("进度事件总数"), EventTotal, 9);

	// 离场/死者席位不可被投票；剩余存活者（2 内鬼 + 3 船员）投完 → 提前开票不再被缺席者阻塞
	DriveToVoting(Rules, Crew[2]);
	TestEqual(TEXT("进入投票期"), Rules.GetPhase(), EMGC_SDPhase::Voting);
	TestFalse(TEXT("投离场席位被拒"), Rules.CastVote(Crew[2], Crew[1]));
	TestFalse(TEXT("投死者被拒"), Rules.CastVote(Crew[2], Crew[0]));
	for (const int32 Seat : { Impostors[0], Impostors[1], Crew[2], Crew[3], Crew[4] })
	{
		TestTrue(*FString::Printf(TEXT("存活席位 %d 弃票"), Seat), Rules.CastVote(Seat, INDEX_NONE));
	}
	Rules.Tick(0.01f);
	TestEqual(TEXT("缺席者不再阻塞提前开票"), Rules.GetPhase(), EMGC_SDPhase::Ejection);
	TestEqual(TEXT("全员弃票无人放逐"), Rules.GetEjectedSeat(), INDEX_NONE);
	TickTo(Rules, Rules.GetTime() + 0.15f); // Ejection 0.1 → FreeRoam
	TestEqual(TEXT("回自由行动"), Rules.GetPhase(), EMGC_SDPhase::FreeRoam);

	// 剩余 3 名船员完成各自任务（9 = 缩减后目标）→ 船员任务胜可达
	for (const int32 Seat : { Crew[2], Crew[3], Crew[4] })
	{
		for (const int32 TaskId : Rules.GetAssignedTasks(Seat))
		{
			TestTrue(*FString::Printf(TEXT("席位 %d 完成任务 %d"), Seat, TaskId), Rules.CompleteTask(Seat, TaskId));
		}
	}
	TestEqual(TEXT("进度=缩减后目标"), Rules.GetTaskProgress(), Rules.GetTotalTasksTarget());
	TestEqual(TEXT("任务胜利可达（船员胜）"), Rules.GetWinner(), EMGC_SDWinner::Crew);
	TestEqual(TEXT("阶段 Finished"), Rules.GetPhase(), EMGC_SDPhase::Finished);

	// 终局后移出为幂等无操作
	Rules.RemoveSeat(Crew[2]);
	TestEqual(TEXT("终局后移出无副作用"), Rules.GetTotalTasksTarget(), 9);

	// 场景 2：4 人局移出唯一内鬼 → 内鬼清零 → 船员胜（CheckWinCondition 联动）
	{
		TArray<int32> Seats4 = { 1, 2, 3, 4 };
		FMGC_SDRules Rules4(Cfg, Seats4, 62);
		int32 Impostor4 = INDEX_NONE;
		TArray<int32> Crew4;
		SplitByRole(Rules4, Seats4, Impostor4, Crew4);

		bool bFinished4 = false;
		EMGC_SDWinner Winner4 = EMGC_SDWinner::None;
		Rules4.OnFinished.AddLambda([&bFinished4, &Winner4](EMGC_SDWinner InWinner)
		{
			bFinished4 = true;
			Winner4 = InWinner;
		});

		Rules4.RemoveSeat(Impostor4);
		TestTrue(TEXT("移出唯一内鬼触发船员胜"), bFinished4);
		TestEqual(TEXT("胜方为船员"), Winner4, EMGC_SDWinner::Crew);
		TestEqual(TEXT("内鬼无任务，目标不变"), Rules4.GetTotalTasksTarget(), 9);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
