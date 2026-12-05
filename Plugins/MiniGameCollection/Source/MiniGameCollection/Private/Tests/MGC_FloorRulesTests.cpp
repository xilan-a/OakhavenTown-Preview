// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Solvers/MGC_FloorRules.h"
#include "Actors/MGC_FloorTile.h"
#include "Actors/MGC_FloorGameState.h"
#include "Engine/World.h"

namespace
{
	/** 常用测试配置：小时间参数，便于快速驱动阶段 */
	FMGC_FloorConfig MakeCfg(float Countdown = 0.2f, float GracePeriod = 0.f, float MaxMatchTime = 90.f)
	{
		FMGC_FloorConfig Cfg;
		Cfg.Countdown = Countdown;
		Cfg.GracePeriod = GracePeriod;
		Cfg.MaxMatchTime = MaxMatchTime;
		Cfg.SuddenDeathInterval = 0.5f;
		Cfg.BaseDelay = 3.2f;
		Cfg.MinDelay = 1.6f;
		Cfg.WarnRatio = 0.5f;
		Cfg.FallDuration = 0.3f;
		return Cfg;
	}

	/** 一步推进到目标比赛时间 */
	void TickTo(FMGC_FloorRules& Rules, float TargetTime)
	{
		const float Now = Rules.GetTime();
		if (TargetTime > Now)
		{
			Rules.Tick(TargetTime - Now);
		}
	}
}

// ---------------- 阶段流转与宽限期 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FloorPhaseGraceTest,
	"MiniGameCollection.Floor.PhaseAndGrace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FloorPhaseGraceTest::RunTest(const FString& Parameters)
{
	FMGC_FloorConfig Cfg = MakeCfg(0.2f, 0.5f);
	FMGC_FloorRules Rules(Cfg, 10, { 1, 2, 3 }, 1);

	TArray<EMGC_FloorPhase> Phases;
	Rules.OnPhaseChanged.AddLambda([&Phases](EMGC_FloorPhase Phase) { Phases.Add(Phase); });

	// 构造即进入 Countdown
	TestEqual(TEXT("构造后为倒计时"), Rules.GetPhase(), EMGC_FloorPhase::Countdown);
	TestEqual(TEXT("倒计时阶段触发被拒"), Rules.ReportStep(1, 0), false);

	TickTo(Rules, 0.1f);
	TestEqual(TEXT("0.1s 仍在倒计时"), Rules.GetPhase(), EMGC_FloorPhase::Countdown);

	TickTo(Rules, 0.25f);
	TestEqual(TEXT("超过 Countdown 进入 Playing"), Rules.GetPhase(), EMGC_FloorPhase::Playing);
	// 构造函数的 Countdown 广播早于委托绑定，此处仅捕获到 Playing 一次
	TestEqual(TEXT("阶段事件序"), Phases.Num(), 1);

	// 宽限期内不触发
	TestEqual(TEXT("宽限期内触发被拒"), Rules.ReportStep(1, 0), false);
	TickTo(Rules, 0.8f);
	TestEqual(TEXT("宽限期后触发成功"), Rules.ReportStep(1, 0), true);
	TestEqual(TEXT("地砖进入已触发态"), Rules.GetTileState(0), EMGC_TileState::Triggered);

	// 重复触发被拒
	TestEqual(TEXT("同一地砖重复触发被拒"), Rules.ReportStep(2, 0), false);

	return true;
}

// ---------------- 时间推导状态机 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FloorTimelineTest,
	"MiniGameCollection.Floor.TimelineStates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FloorTimelineTest::RunTest(const FString& Parameters)
{
	FMGC_FloorConfig Cfg = MakeCfg(0.f, 0.f); // 无倒计时无宽限，构造即近似可玩
	FMGC_FloorRules Rules(Cfg, 20, { 1, 2, 3, 4, 5, 6, 7, 8 }, 7);
	TickTo(Rules, 0.01f); // 进入 Playing

	float TriggerTime = -1.f;
	float TriggerDelay = -1.f;
	Rules.OnTileTriggered.AddLambda([&TriggerTime, &TriggerDelay](int32, float Time, float Delay)
	{
		TriggerTime = Time;
		TriggerDelay = Delay;
	});

	// 满员触发 → BaseDelay
	TestTrue(TEXT("满员触发成功"), Rules.ReportStep(1, 5));
	TestEqual(TEXT("满员延迟为 BaseDelay"), TriggerDelay, 3.2f);
	TestEqual(TEXT("事件时间为当前比赛时间"), TriggerTime, Rules.GetTime());

	// 未触发地砖恒为 Idle
	TestEqual(TEXT("未触发生成 Idle"), Rules.GetTileState(6), EMGC_TileState::Idle);

	// Triggered → Warning（warnRatio=0.5，delay=3.2 → 1.6s 进入警告）
	TickTo(Rules, TriggerTime + 1.5f);
	TestEqual(TEXT("警告期前为 Triggered"), Rules.GetTileState(5), EMGC_TileState::Triggered);
	TickTo(Rules, TriggerTime + 1.7f);
	TestEqual(TEXT("半程后为 Warning"), Rules.GetTileState(5), EMGC_TileState::Warning);

	// delay 满 → Falling（持续 FallDuration）
	TickTo(Rules, TriggerTime + 3.25f);
	TestEqual(TEXT("Delay 满进入 Falling"), Rules.GetTileState(5), EMGC_TileState::Falling);

	// delay + FallDuration → Removed
	TickTo(Rules, TriggerTime + 3.55f);
	TestEqual(TEXT("坠落完成后 Removed"), Rules.GetTileState(5), EMGC_TileState::Removed);

	return true;
}

// ---------------- 延迟随存活人数缩放 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FloorDelayScalingTest,
	"MiniGameCollection.Floor.DelayScaling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FloorDelayScalingTest::RunTest(const FString& Parameters)
{
	FMGC_FloorConfig Cfg = MakeCfg(0.f, 0.f);
	FMGC_FloorRules Rules(Cfg, 30, { 1, 2, 3, 4, 5, 6, 7, 8 }, 3);
	TickTo(Rules, 0.01f);

	TArray<float> Delays;
	Rules.OnTileTriggered.AddLambda([&Delays](int32, float, float Delay) { Delays.Add(Delay); });

	// 满员（8 人，Total=8）→ BaseDelay
	TestTrue(TEXT("满员触发"), Rules.ReportStep(1, 0));
	if (TestEqual(TEXT("收到 1 次触发事件"), Delays.Num(), 1))
	{
		TestEqual(TEXT("满员 → BaseDelay"), Delays.Last(), 3.2f);
	}

	// 淘汰到 2 人 → MinDelay
	Rules.ReportFellMany({ 3, 4, 5, 6, 7, 8 });
	TestEqual(TEXT("淘汰后存活 2 人"), Rules.GetAliveCount(), 2);
	TestTrue(TEXT("2 人触发"), Rules.ReportStep(1, 1));
	if (TestEqual(TEXT("收到 2 次触发事件"), Delays.Num(), 2))
	{
		TestEqual(TEXT("2 人 → MinDelay"), Delays.Last(), 1.6f);
	}

	// GetDelay 中点：4 人存活（Total=8）→ lerp(1.6, 3.2, 1/3)
	TestTrue(TEXT("中点延迟插值"), FMath::IsNearlyEqual(Cfg.GetDelay(4, 8), 1.6f + 1.6f / 3.f));

	return true;
}

// ---------------- 同帧淘汰并列与排名 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FloorRankingTest,
	"MiniGameCollection.Floor.Ranking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FloorRankingTest::RunTest(const FString& Parameters)
{
	FMGC_FloorConfig Cfg = MakeCfg(0.f, 0.f);
	FMGC_FloorRules Rules(Cfg, 10, { 1, 2, 3, 4 }, 5);
	TickTo(Rules, 0.01f);

	TArray<TArray<int32>> Ranking;
	bool bFinished = false;
	Rules.OnFinished.AddLambda([&Ranking, &bFinished](const TArray<TArray<int32>>& Groups)
	{
		bFinished = true;
		Ranking = Groups;
	});

	// 4 号先掉
	Rules.ReportFell(4);
	TestEqual(TEXT("存活 3 人"), Rules.GetAliveCount(), 3);
	TestFalse(TEXT("未结束"), bFinished);

	// 2、3 同帧掉落 → 并列
	Rules.ReportFellMany({ 2, 3 });
	TestTrue(TEXT("存活 1 人即结束"), bFinished);
	TestEqual(TEXT("进入 Finished"), Rules.GetPhase(), EMGC_FloorPhase::Finished);

	// 排名：[冠军] → [同帧并列组] → [最早淘汰组]
	TestEqual(TEXT("排名组数"), Ranking.Num(), 3);
	if (Ranking.Num() == 3)
	{
		TestEqual(TEXT("冠军为最后存活者"), Ranking[0].Num(), 1);
		if (Ranking[0].Num() == 1)
		{
			TestEqual(TEXT("冠军 Id"), Ranking[0][0], 1);
		}
		TestTrue(TEXT("并列组包含 2 与 3"), Ranking[1].Contains(2) && Ranking[1].Contains(3));
		TestEqual(TEXT("最早淘汰组垫底"), Ranking[2][0], 4);
	}

	// 结束后 Tick 冻结时间、输入全部拒绝
	const float FrozenTime = Rules.GetTime();
	Rules.Tick(1.f);
	TestEqual(TEXT("结束后时间冻结"), Rules.GetTime(), FrozenTime);
	TestEqual(TEXT("结束后 ReportStep 被拒"), Rules.ReportStep(1, 2), false);
	Rules.ReportFell(1);
	TestEqual(TEXT("结束后淘汰无效"), Rules.GetAliveCount(), 1);

	return true;
}

// ---------------- 猝死模式 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FloorSuddenDeathTest,
	"MiniGameCollection.Floor.SuddenDeath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FloorSuddenDeathTest::RunTest(const FString& Parameters)
{
	FMGC_FloorConfig Cfg = MakeCfg(0.1f, 100.f, 1.0f); // 宽限期拉满：猝死触发不依赖玩家踩踏
	FMGC_FloorRules Rules(Cfg, 20, { 1, 2, 3, 4 }, 11);
	TickTo(Rules, 0.1f); // 进入 Playing（Time=0.1）

	// playTime <= MaxMatchTime 期间无任何触发
	TickTo(Rules, 1.05f);
	TestEqual(TEXT("超时前无强制触发"), Rules.GetTriggeredCount(), 0);

	// playTime 超限后按 SuddenDeathInterval 强制触发
	TickTo(Rules, 1.15f); // playTime=1.05 > 1.0，距上次 1.15s >= 0.5 → 触发 1 块
	TestEqual(TEXT("超时后触发第 1 块"), Rules.GetTriggeredCount(), 1);

	TickTo(Rules, 1.35f); // 距上次 0.2s < 0.5 → 不触发
	TestEqual(TEXT("间隔内节流"), Rules.GetTriggeredCount(), 1);

	TickTo(Rules, 1.75f); // 距上次 0.6s → 再触发 1 块
	TestEqual(TEXT("间隔后再触发"), Rules.GetTriggeredCount(), 2);

	return true;
}

// ---------------- 输入守卫与团灭 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FloorGuardsTest,
	"MiniGameCollection.Floor.Guards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FloorGuardsTest::RunTest(const FString& Parameters)
{
	FMGC_FloorConfig Cfg = MakeCfg(0.f, 0.f);
	FMGC_FloorRules Rules(Cfg, 10, { 1, 2, 3 }, 9);
	TickTo(Rules, 0.01f);

	// 无效参数
	TestEqual(TEXT("非法地砖 Id 被拒"), Rules.ReportStep(1, -1), false);
	TestEqual(TEXT("越界地砖 Id 被拒"), Rules.ReportStep(1, 99), false);
	TestEqual(TEXT("非法地砖状态为 Idle"), Rules.GetTileState(99), EMGC_TileState::Idle);

	// 淘汰玩家无法触发（淘汰 2 号后仍剩 2 人，不结束）
	Rules.ReportFell(2);
	TestEqual(TEXT("存活 2 人"), Rules.GetAliveCount(), 2);
	TestEqual(TEXT("已淘汰玩家触发被拒"), Rules.ReportStep(2, 0), false);
	TestEqual(TEXT("未结束"), Rules.GetPhase(), EMGC_FloorPhase::Playing);

	// 团灭（alive=0）：先淘汰的 2 号垫底，1、3 同帧团灭并列第一
	TArray<TArray<int32>> Ranking;
	Rules.OnFinished.AddLambda([&Ranking](const TArray<TArray<int32>>& Groups) { Ranking = Groups; });
	Rules.ReportFellMany({ 1, 3 });
	TestEqual(TEXT("团灭即结束"), Rules.GetPhase(), EMGC_FloorPhase::Finished);
	TestEqual(TEXT("排名组数（团灭组 + 先前淘汰组）"), Ranking.Num(), 2);
	if (Ranking.Num() == 2)
	{
		TestTrue(TEXT("并列第一"), Ranking[0].Contains(1) && Ranking[0].Contains(3));
		TestEqual(TEXT("先淘汰者垫底"), Ranking[1][0], 2);
	}

	return true;
}

// ---------------- 地砖 Removed 态碰撞与隐藏测试 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FloorTileRemovedCollisionTest,
	"MiniGameCollection.Floor.TileRemovedCollision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FloorTileRemovedCollisionTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("FloorTestWorld"));
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	FActorSpawnParameters Params;
	AMGC_FloorTile* Tile = World->SpawnActor<AMGC_FloorTile>(AMGC_FloorTile::StaticClass(), Params);
	if (!TestNotNull(TEXT("Tile spawned"), Tile))
	{
		World->DestroyWorld(false);
		return false;
	}

	FMGC_FloorConfig Cfg;
	Cfg.BaseDelay = 1.0f;
	Cfg.FallDuration = 0.5f;
	Tile->InitTile(0, Cfg);

	TestTrue(TEXT("初始状态碰撞开启"), Tile->GetActorEnableCollision());

	// 模拟已过去很久的触发事件（如断线重连补放）：TriggerTime = 0, Delay = 1.0f
	Tile->ApplyTrigger(0.f, 1.0f);
	// 在 3.0s 时，t = 3.0s > 1.0s + 0.5s，已完全进入 Removed 状态
	const EMGC_TileState State = Tile->EvaluateState(3.0f);
	TestEqual(TEXT("3.0s 状态为 Removed"), State, EMGC_TileState::Removed);

	World->DestroyWorld(false);
	return true;
}

// ---------------- 断线淘汰守卫（Bug#4 回归） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FloorDisconnectFellGuardTest,
	"MiniGameCollection.Floor.DisconnectFellGuard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FloorDisconnectFellGuardTest::RunTest(const FString& Parameters)
{
	// Bug#4：断线淘汰路径依赖的规则层契约 ——
	// (a) 倒计时阶段 ReportFell/ReportFellMany 被拒（GameMode 改记待处理集合的依据）；
	// (b) 对已死席位重复上报幂等（HandleSeatDisconnected 与既有 Logout 兜底可能双路触发）；
	// (c) 座位释放（Playing 阶段）补报生效，正常终局。
	FMGC_FloorConfig Cfg = MakeCfg(0.5f, 0.f); // 倒计时 0.5s
	FMGC_FloorRules Rules(Cfg, 10, { 1, 2, 3 }, 13);

	int32 EliminatedEvents = 0;
	bool bFinished = false;
	Rules.OnPlayerEliminated.AddLambda([&EliminatedEvents](int32, float) { ++EliminatedEvents; });
	Rules.OnFinished.AddLambda([&bFinished](const TArray<TArray<int32>>&) { bFinished = true; });

	// (a) 倒计时阶段断线：上报被拒，席位仍存活、无淘汰事件、不结束
	Rules.ReportFell(1);
	TestEqual(TEXT("倒计时阶段 ReportFell 后席位仍存活"), Rules.IsAlive(1), true);
	TestEqual(TEXT("倒计时阶段淘汰事件为 0"), EliminatedEvents, 0);
	TestFalse(TEXT("倒计时阶段不结束"), bFinished);
	TestEqual(TEXT("阶段仍为倒计时"), Rules.GetPhase(), EMGC_FloorPhase::Countdown);

	Rules.ReportFellMany({ 2, 3 });
	TestEqual(TEXT("倒计时阶段同帧多人断线也全部存活"), Rules.GetAliveCount(), 3);

	// (b) 进入 Playing 后模拟框架双路径重复上报同一席位，必须只淘汰一次
	TickTo(Rules, 0.6f);
	TestEqual(TEXT("进入 Playing"), Rules.GetPhase(), EMGC_FloorPhase::Playing);
	Rules.ReportFell(1);
	Rules.ReportFell(1);
	TestEqual(TEXT("重复 ReportFell 只触发一次淘汰事件"), EliminatedEvents, 1);
	TestEqual(TEXT("重复 ReportFell 后存活 2 人"), Rules.GetAliveCount(), 2);
	Rules.ReportFellMany({ 1 });
	TestEqual(TEXT("已死席位经 ReportFellMany 仍幂等"), EliminatedEvents, 1);

	// (c) 座位释放（Playing）补报：最后一人淘汰 → 正常结束并进入 Finished
	Rules.ReportFell(2);
	TestTrue(TEXT("剩余 1 人触发结束"), bFinished);
	TestEqual(TEXT("进入 Finished"), Rules.GetPhase(), EMGC_FloorPhase::Finished);

	const int32 EventsAtFinish = EliminatedEvents;
	Rules.ReportFell(3);
	Rules.ReportFellMany({ 1, 2, 3 });
	TestEqual(TEXT("结束后所有掉落上报均被拒"), EliminatedEvents, EventsAtFinish);

	return true;
}

// ---------------- 地砖几何取自 InitTile（Bug#3 回归） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FloorTileGeometryTest,
	"MiniGameCollection.Floor.TileGeometry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FloorTileGeometryTest::RunTest(const FString& Parameters)
{
	// Bug#3：几何设置已挪入 InitTile —— 砖尺寸必须取自传入 Config 的 TileSize，
	// 不再受"BeginPlay（SpawnActor 内同步执行）早于 InitTile、只能读到类默认值"的时序影响。
	// 修复前：本测试以 TileSize=300 建砖仍得到 230 默认尺寸（2.116），断言失败。
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("FloorTileGeomWorld"));
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	FActorSpawnParameters Params;
	AMGC_FloorTile* Tile = World->SpawnActor<AMGC_FloorTile>(AMGC_FloorTile::StaticClass(), Params);
	if (!TestNotNull(TEXT("Tile spawned"), Tile))
	{
		World->DestroyWorld(false);
		return false;
	}

	FMGC_FloorConfig Cfg;
	Cfg.TileSize = 300.f; // 非 CDO 默认（230），用于证明几何取自传入 Config
	Tile->InitTile(7, Cfg);

	TestEqual(TEXT("TileId 来自 InitTile"), Tile->TileId, 7);

	if (TestNotNull(TEXT("Mesh 组件存在"), Tile->Mesh.Get()))
	{
		const float ExpectedScale = 300.f * 0.92f / 100.f; // 引擎 Cube 基础 100cm，留 8% 缝隙
		TestTrue(TEXT("砖尺寸取自 InitTile 传入的 Config"),
			FMath::IsNearlyEqual(Tile->Mesh->GetComponentScale().X, ExpectedScale, 0.001f));
		TestTrue(TEXT("砖体下沉 Z=-15（顶面位于 Z=0）"),
			FMath::IsNearlyEqual(Tile->GetActorLocation().Z, -15.f, 0.001f));
	}

	World->DestroyWorld(false);
	return true;
}

// ---------------- GameState 复制层（Bug#5/#7 回归） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_FloorGameStateRepTest,
	"MiniGameCollection.Floor.GameStateRep",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_FloorGameStateRepTest::RunTest(const FString& Parameters)
{
	// Bug#5/#7：GameState 复制层 —— 淘汰席位写入的权威门、比赛时钟首包门与 OnRep 路径。
	// 注：OnEliminatedSeatsChanged 为动态多播，纯 C++ 测试类无法直接订阅（需 UFUNCTION），
	// 其广播代码与其余三个既有 OnRep 的广播同构；此处验证数据路径与权威门。
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("FloorGSRepWorld"));
	if (!TestNotNull(TEXT("World exists"), World)) return false;

	AMGC_FloorGameState* GS = World->SpawnActor<AMGC_FloorGameState>(AMGC_FloorGameState::StaticClass());
	if (!TestNotNull(TEXT("GameState spawned"), GS))
	{
		World->DestroyWorld(false);
		return false;
	}

	// ---- 服务端路径：AddEliminatedSeat 追加集合 ----
	GS->AddEliminatedSeat(2);
	GS->AddEliminatedSeat(5);
	TestEqual(TEXT("服务端追加 2 条淘汰席位"), GS->EliminatedSeats.Num(), 2);
	TestTrue(TEXT("集合含席位 2"), GS->EliminatedSeats.Contains(2));
	TestTrue(TEXT("集合含席位 5"), GS->EliminatedSeats.Contains(5));

	// ---- 模拟客户端（SimulatedProxy）：无权威写被拒 ----
	GS->SetRole(ROLE_SimulatedProxy);
	GS->AddEliminatedSeat(9);
	TestEqual(TEXT("客户端无权威写入被拒"), GS->EliminatedSeats.Num(), 2);

	// Bug#7：未收到任何 MatchClock 首包前，同步比赛时间必须为 0（旧实现返回世界时间量级垃圾值）
	TestEqual(TEXT("首包前 GetSyncedMatchTime 为 0"), GS->GetSyncedMatchTime(), 0.f);

	// 模拟收到首个 MatchClock=42.5（OnRep 路径：记本地时间 + 开首包门 + 广播）
	GS->MatchClock = 42.5f;
	GS->OnRep_MatchClock();
	const float Synced = GS->GetSyncedMatchTime();
	TestTrue(TEXT("首包后时间 ≈ MatchClock + 亚秒流逝"),
		Synced >= 42.5f && Synced < 43.5f);

	// 模拟客户端收到淘汰集合（REPNOTIFY_Always：同值重复触发 OnRep 不崩溃）
	GS->OnRep_EliminatedSeats();
	GS->OnRep_EliminatedSeats();
	TestEqual(TEXT("客户端淘汰集合与服务端一致"), GS->EliminatedSeats.Num(), 2);

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
