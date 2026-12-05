// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Types/MGC_PHTypes.h"
#include "Solvers/MGC_PHRules.h"
#include "Actors/MGC_PHGameState.h"

namespace
{
	/** 常用测试配置：小时间参数，便于快速驱动阶段 */
	FMGC_PHConfig MakeCfg()
	{
		FMGC_PHConfig Cfg;
		Cfg.HidingSeconds = 0.2f;
		Cfg.HuntingSeconds = 2.f;
		Cfg.WhistleIntervalSeconds = 0.5f;
		return Cfg;
	}

	/** 默认局：席位 1 为猎人，席位 2、3 为伪装者 */
	TMap<int32, int32> MakeTeams()
	{
		TMap<int32, int32> Teams;
		Teams.Add(1, static_cast<int32>(EMGC_PHTeam::Hunter));
		Teams.Add(2, static_cast<int32>(EMGC_PHTeam::Prop));
		Teams.Add(3, static_cast<int32>(EMGC_PHTeam::Prop));
		return Teams;
	}

	/** 双猎人局：席位 1、2 为猎人，席位 3、4 为伪装者（误射惩罚/守卫测试用） */
	TMap<int32, int32> MakeTeamsTwoHunters()
	{
		TMap<int32, int32> Teams;
		Teams.Add(1, static_cast<int32>(EMGC_PHTeam::Hunter));
		Teams.Add(2, static_cast<int32>(EMGC_PHTeam::Hunter));
		Teams.Add(3, static_cast<int32>(EMGC_PHTeam::Prop));
		Teams.Add(4, static_cast<int32>(EMGC_PHTeam::Prop));
		return Teams;
	}

	/** 一步推进到目标比赛时间 */
	void TickTo(FMGC_PHRules& Rules, float TargetTime)
	{
		const float Now = Rules.GetTime();
		if (TargetTime > Now)
		{
			Rules.Tick(TargetTime - Now);
		}
	}
}

// ---------------- 阶段流转与超时胜负 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_PHPhaseFlowTest,
	"MiniGameCollection.PropHunt.Rules.PhaseFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_PHPhaseFlowTest::RunTest(const FString& Parameters)
{
	FMGC_PHRules Rules(MakeCfg(), MakeTeams(), 1);

	TArray<EMGC_PHPhase> Phases;
	Rules.OnPhaseChanged.AddLambda([&Phases](EMGC_PHPhase Phase) { Phases.Add(Phase); });

	EMGC_PHWinner Winner = EMGC_PHWinner::None;
	TArray<TArray<int32>> Ranking;
	Rules.OnFinished.AddLambda([&Winner, &Ranking](EMGC_PHWinner InWinner, const TArray<TArray<int32>>& Groups)
	{
		Winner = InWinner;
		Ranking = Groups;
	});

	// 构造即进入躲藏期
	TestEqual(TEXT("构造后为躲藏期"), Rules.GetPhase(), EMGC_PHPhase::Hiding);
	TestEqual(TEXT("进行中未分胜负"), Rules.GetWinner(), EMGC_PHWinner::None);
	TestTrue(TEXT("躲藏期剩余时间≈HidingSeconds"), FMath::IsNearlyEqual(Rules.GetPhaseTimeRemaining(), 0.2f, 0.01f));

	TickTo(Rules, 0.1f);
	TestEqual(TEXT("0.1s 仍在躲藏期"), Rules.GetPhase(), EMGC_PHPhase::Hiding);

	TickTo(Rules, 0.25f);
	TestEqual(TEXT("超过 HidingSeconds 进入猎杀期"), Rules.GetPhase(), EMGC_PHPhase::Hunting);
	TestTrue(TEXT("猎杀期剩余时间≈HuntingSeconds"), FMath::IsNearlyEqual(Rules.GetPhaseTimeRemaining(), 2.f, 0.01f));

	// 猎杀期倒计时归零（绝对时间 0.25 + 2 = 2.25s）→ 伪装者存活到底获胜
	TickTo(Rules, 2.3f);
	TestEqual(TEXT("超时进入结束"), Rules.GetPhase(), EMGC_PHPhase::Finished);
	TestEqual(TEXT("超时伪装者胜"), Rules.GetWinner(), EMGC_PHWinner::Props);
	TestEqual(TEXT("结束后剩余时间为 0"), Rules.GetPhaseTimeRemaining(), 0.f);

	// 阶段事件按序广播（构造期的 Hiding 广播早于绑定，此处捕获 Hunting → Finished）
	if (TestEqual(TEXT("阶段事件数"), Phases.Num(), 2))
	{
		TestEqual(TEXT("先进入猎杀"), Phases[0], EMGC_PHPhase::Hunting);
		TestEqual(TEXT("后进入结束"), Phases[1], EMGC_PHPhase::Finished);
	}

	// 终局分组：[0]=胜方（伪装者）全体席位，[1]=负方（猎人）
	TestEqual(TEXT("终局事件胜方"), Winner, EMGC_PHWinner::Props);
	if (TestEqual(TEXT("排名组数"), Ranking.Num(), 2))
	{
		TestTrue(TEXT("[0] 为伪装者全体"), Ranking[0].Contains(2) && Ranking[0].Contains(3) && Ranking[0].Num() == 2);
		TestTrue(TEXT("[1] 为猎人"), Ranking[1].Contains(1) && Ranking[1].Num() == 1);
	}

	// 结束后时间冻结
	const float FrozenTime = Rules.GetTime();
	Rules.Tick(1.f);
	TestEqual(TEXT("结束后时间冻结"), Rules.GetTime(), FrozenTime);

	return true;
}

// ---------------- 口哨周期 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_PHWhistleTest,
	"MiniGameCollection.PropHunt.Rules.Whistle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_PHWhistleTest::RunTest(const FString& Parameters)
{
	FMGC_PHRules Rules(MakeCfg(), MakeTeams(), 1);

	TArray<TArray<int32>> Whistles;
	TArray<float> WhistleTimes;
	Rules.OnWhistleTriggered.AddLambda([&Whistles, &WhistleTimes, &Rules](const TArray<int32>& AliveProps)
	{
		Whistles.Add(AliveProps);
		WhistleTimes.Add(Rules.GetTime());
	});

	// 躲藏期不吹哨
	TickTo(Rules, 0.1f);
	TestEqual(TEXT("躲藏期无哨"), Whistles.Num(), 0);

	// 单次 Tick 跨过 Hiding（0.2s）→ 猎杀期起点 0.5s，首个口哨点 1.0s
	TickTo(Rules, 0.5f);
	TestEqual(TEXT("进入猎杀期"), Rules.GetPhase(), EMGC_PHPhase::Hunting);
	TickTo(Rules, 0.9f);
	TestEqual(TEXT("首个口哨点前无哨"), Whistles.Num(), 0);

	// 口哨点 1.0s：全员存活 → 列表含两名伪装者
	TickTo(Rules, 1.f);
	if (TestEqual(TEXT("1.0s 吹第一哨"), Whistles.Num(), 1))
	{
		TestTrue(TEXT("第一哨含伪装者 2"), Whistles[0].Contains(2));
		TestTrue(TEXT("第一哨含伪装者 3"), Whistles[0].Contains(3));
		TestEqual(TEXT("第一哨人数"), Whistles[0].Num(), 2);
	}

	// 口哨点 1.5s：两哨恰好间隔一个周期
	TickTo(Rules, 1.5f);
	if (TestEqual(TEXT("1.5s 吹第二哨"), Whistles.Num(), 2))
	{
		TestTrue(TEXT("两哨间隔一个周期"), FMath::IsNearlyEqual(WhistleTimes[1] - WhistleTimes[0], 0.5f));
	}

	// 间隔内不重复吹哨；随后击杀伪装者 3（2 名伪装者只死 1 名，比赛继续）
	TickTo(Rules, 1.9f);
	TestEqual(TEXT("间隔内无哨"), Whistles.Num(), 2);
	TestTrue(TEXT("伤害生效击杀伪装者 3"), Rules.ApplyPropDamage(3, 1, 999.f));
	TestEqual(TEXT("存活伪装者剩 1"), Rules.GetAliveProps(), 1);

	// 口哨点 2.0s：列表只含仍存活的伪装者 2
	TickTo(Rules, 2.f);
	if (TestEqual(TEXT("2.0s 吹第三哨"), Whistles.Num(), 3))
	{
		TestTrue(TEXT("第三哨只含存活伪装者 2"), Whistles[2].Contains(2) && Whistles[2].Num() == 1);
	}

	// 2.5s 恰为猎杀期终点：该口哨点被抑制，倒计时归零伪装者胜
	TickTo(Rules, 2.4f);
	TestEqual(TEXT("终点前仍在猎杀"), Rules.GetPhase(), EMGC_PHPhase::Hunting);
	TickTo(Rules, 2.6f);
	TestEqual(TEXT("猎杀期归零伪装者胜"), Rules.GetWinner(), EMGC_PHWinner::Props);
	TestEqual(TEXT("猎杀期终点口哨点不触发"), Whistles.Num(), 3);

	return true;
}

// ---------------- 体积 → 血量映射与变身保血 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_PHVolumeHpTest,
	"MiniGameCollection.PropHunt.Rules.VolumeHp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_PHVolumeHpTest::RunTest(const FString& Parameters)
{
	const FMGC_PHConfig Cfg = MakeCfg();

	// 纯映射：两端与端内取值
	TestEqual(TEXT("1000cm³ → 25"), FMGC_PHRules::VolumeToMaxHp(1000.f, Cfg), 25.f);
	TestEqual(TEXT("50000cm³ → 100"), FMGC_PHRules::VolumeToMaxHp(50000.f, Cfg), 100.f);
	TestEqual(TEXT("低于下限夹紧到 25"), FMGC_PHRules::VolumeToMaxHp(500.f, Cfg), 25.f);
	TestEqual(TEXT("高于上限夹紧到 100"), FMGC_PHRules::VolumeToMaxHp(100000.f, Cfg), 100.f);
	TestTrue(TEXT("中点 25500cm³ → 62.5"), FMath::IsNearlyEqual(FMGC_PHRules::VolumeToMaxHp(25500.f, Cfg), 62.5f));

	// 变身保血：猎人 1 + 伪装者 2、3
	FMGC_PHRules Rules(Cfg, MakeTeams(), 1);

	// 超上限 → 夹紧到 MaxPropHp（满血比例 1，血量不变）
	TestTrue(TEXT("变身血量 9999 被接受"), Rules.UpdatePropMaxHp(2, 9999.f));
	TestEqual(TEXT("上限夹紧为 100"), Rules.GetMaxHp(2), 100.f);
	TestEqual(TEXT("满血保持 100"), Rules.GetHp(2), 100.f);

	// 低于下限 → 夹紧到 MinPropHp
	TestTrue(TEXT("变身血量 1 被接受"), Rules.UpdatePropMaxHp(2, 1.f));
	TestEqual(TEXT("上限夹紧为 25"), Rules.GetMaxHp(2), 25.f);
	TestEqual(TEXT("满血折算为 25"), Rules.GetHp(2), 25.f);

	// 恢复满血上限后扣到 50%，再变身 25 上限：血量按百分比折算减半
	TestTrue(TEXT("恢复上限 100"), Rules.UpdatePropMaxHp(2, 100.f));
	TestTrue(TEXT("扣血生效"), Rules.ApplyPropDamage(2, 1, 50.f));
	TestEqual(TEXT("半血 50"), Rules.GetHp(2), 50.f);
	TestTrue(TEXT("变身 25 上限被接受"), Rules.UpdatePropMaxHp(2, 25.f));
	TestEqual(TEXT("上限 25"), Rules.GetMaxHp(2), 25.f);
	TestTrue(TEXT("血量按百分比折算保持"), FMath::IsNearlyEqual(Rules.GetHp(2), 12.5f));

	// 守卫：猎人不可变身、死亡/未知席位拒绝
	TestEqual(TEXT("猎人变身被拒"), Rules.UpdatePropMaxHp(1, 50.f), false);
	TestTrue(TEXT("击杀伪装者 3（仍有伪装者 2 存活）"), Rules.ApplyPropDamage(3, 1, 999.f));
	TestEqual(TEXT("死亡席位变身被拒"), Rules.UpdatePropMaxHp(3, 50.f), false);
	TestEqual(TEXT("未知席位变身被拒"), Rules.UpdatePropMaxHp(99, 50.f), false);

	return true;
}

// ---------------- 猎人误射惩罚 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_PHHunterPenaltyTest,
	"MiniGameCollection.PropHunt.Rules.HunterPenalty",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_PHHunterPenaltyTest::RunTest(const FString& Parameters)
{
	const FMGC_PHConfig Cfg = MakeCfg();
	FMGC_PHRules Rules(Cfg, MakeTeamsTwoHunters(), 1);

	TArray<TPair<int32, int32>> Kills;
	Rules.OnSeatKilled.AddLambda([&Kills](int32 VictimSeat, int32 KillerSeat)
	{
		Kills.Add(TPair<int32, int32>(VictimSeat, KillerSeat));
	});

	// 误射一次扣 MissPenaltyHp
	TestTrue(TEXT("误射惩罚生效"), Rules.ApplyHunterPenalty(1, Cfg.MissPenaltyHp));
	TestEqual(TEXT("猎人血量 100 → 94"), Rules.GetHp(1), 94.f);

	// 守卫：伪装者/未知席位不受误射惩罚
	TestEqual(TEXT("伪装者不受误射惩罚"), Rules.ApplyHunterPenalty(3, Cfg.MissPenaltyHp), false);
	TestEqual(TEXT("未知席位误射惩罚被拒"), Rules.ApplyHunterPenalty(99, Cfg.MissPenaltyHp), false);

	// 连扣到 0 死亡：KillerSeat=自身
	TestTrue(TEXT("再次惩罚生效"), Rules.ApplyHunterPenalty(1, 50.f));
	TestTrue(TEXT("扣至 0 死亡"), Rules.ApplyHunterPenalty(1, 50.f));
	TestFalse(TEXT("猎人 1 已死亡"), Rules.IsAlive(1));
	if (TestEqual(TEXT("收到 1 次死亡事件"), Kills.Num(), 1))
	{
		TestEqual(TEXT("死者为猎人 1"), Kills[0].Key, 1);
		TestEqual(TEXT("误射自伤 Killer=自身"), Kills[0].Value, 1);
	}

	// 已死亡猎人不再受惩罚、不重复广播
	TestEqual(TEXT("死亡猎人惩罚被拒"), Rules.ApplyHunterPenalty(1, Cfg.MissPenaltyHp), false);
	TestEqual(TEXT("死亡事件不重复"), Kills.Num(), 1);

	// 最后一名猎人也误射致死 → 伪装者胜
	TestTrue(TEXT("猎人 2 惩罚生效"), Rules.ApplyHunterPenalty(2, Cfg.HunterMaxHp));
	TestEqual(TEXT("猎人死光伪装者胜"), Rules.GetWinner(), EMGC_PHWinner::Props);
	TestEqual(TEXT("比赛结束"), Rules.GetPhase(), EMGC_PHPhase::Finished);
	if (TestEqual(TEXT("死亡事件共 2 次"), Kills.Num(), 2))
	{
		TestEqual(TEXT("死者为猎人 2"), Kills[1].Key, 2);
		TestEqual(TEXT("Killer=自身"), Kills[1].Value, 2);
	}

	// 终局后拒绝一切惩罚
	TestEqual(TEXT("结束后惩罚被拒"), Rules.ApplyHunterPenalty(2, Cfg.MissPenaltyHp), false);

	return true;
}

// ---------------- 猎人击杀伪装者 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_PHPropsKilledTest,
	"MiniGameCollection.PropHunt.Rules.PropsKilled",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_PHPropsKilledTest::RunTest(const FString& Parameters)
{
	const FMGC_PHConfig Cfg = MakeCfg();
	FMGC_PHRules Rules(Cfg, MakeTeams(), 1);

	TArray<TPair<int32, int32>> Kills;
	Rules.OnSeatKilled.AddLambda([&Kills](int32 VictimSeat, int32 KillerSeat)
	{
		Kills.Add(TPair<int32, int32>(VictimSeat, KillerSeat));
	});

	EMGC_PHWinner Winner = EMGC_PHWinner::None;
	TArray<TArray<int32>> Ranking;
	Rules.OnFinished.AddLambda([&Winner, &Ranking](EMGC_PHWinner InWinner, const TArray<TArray<int32>>& Groups)
	{
		Winner = InWinner;
		Ranking = Groups;
	});

	TickTo(Rules, 0.25f);
	TestEqual(TEXT("进入猎杀期"), Rules.GetPhase(), EMGC_PHPhase::Hunting);

	// 猎人伤害逐次扣血（4 × HunterDamagePerShot 致死）
	for (int32 Shot = 1; Shot <= 3; ++Shot)
	{
		TestTrue(*FString::Printf(TEXT("第 %d 枪生效"), Shot), Rules.ApplyPropDamage(2, 1, Cfg.HunterDamagePerShot));
	}
	TestEqual(TEXT("3 枪后剩 25 血"), Rules.GetHp(2), 25.f);
	TestTrue(TEXT("伪装者 2 仍存活"), Rules.IsAlive(2));

	TestTrue(TEXT("第 4 枪致死"), Rules.ApplyPropDamage(2, 1, Cfg.HunterDamagePerShot));
	TestFalse(TEXT("伪装者 2 已死亡"), Rules.IsAlive(2));
	if (TestEqual(TEXT("收到 1 次死亡事件"), Kills.Num(), 1))
	{
		TestEqual(TEXT("死者为伪装者 2"), Kills[0].Key, 2);
		TestEqual(TEXT("击杀者为猎人 1"), Kills[0].Value, 1);
	}
	TestFalse(TEXT("仍有伪装者存活，未结束"), Rules.GetPhase() == EMGC_PHPhase::Finished);

	// 最后一名伪装者死亡 → 猎人胜（即使 Hunting 计时远未走完）
	TestTrue(TEXT("击杀最后伪装者"), Rules.ApplyPropDamage(3, 1, Cfg.HunterDamagePerShot * 4.f));
	TestTrue(TEXT("猎杀计时未走完即终局"), Rules.GetTime() < 1.f);
	TestEqual(TEXT("猎人胜"), Rules.GetWinner(), EMGC_PHWinner::Hunters);
	TestEqual(TEXT("比赛结束"), Rules.GetPhase(), EMGC_PHPhase::Finished);

	// 排名：[0]=胜方猎人，[1]=负方伪装者全体
	TestEqual(TEXT("终局事件胜方"), Winner, EMGC_PHWinner::Hunters);
	if (TestEqual(TEXT("排名组数"), Ranking.Num(), 2))
	{
		TestTrue(TEXT("[0] 为猎人"), Ranking[0].Contains(1) && Ranking[0].Num() == 1);
		TestTrue(TEXT("[1] 为伪装者全体"), Ranking[1].Contains(2) && Ranking[1].Contains(3) && Ranking[1].Num() == 2);
	}

	// 终局后输入全部拒绝
	TestEqual(TEXT("结束后伤害被拒"), Rules.ApplyPropDamage(3, 1, 10.f), false);

	return true;
}

// ---------------- 输入守卫 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_PHDamageGuardsTest,
	"MiniGameCollection.PropHunt.Rules.DamageGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_PHDamageGuardsTest::RunTest(const FString& Parameters)
{
	const FMGC_PHConfig Cfg = MakeCfg();
	FMGC_PHRules Rules(Cfg, MakeTeamsTwoHunters(), 1); // 猎人 1、2；伪装者 3、4；开局处于躲藏期

	TArray<TPair<int32, int32>> Kills;
	Rules.OnSeatKilled.AddLambda([&Kills](int32 VictimSeat, int32 KillerSeat)
	{
		Kills.Add(TPair<int32, int32>(VictimSeat, KillerSeat));
	});

	// 躲藏期伤害同样生效（躲藏期被找到照样扣）
	TestTrue(TEXT("躲藏期伤害生效"), Rules.ApplyPropDamage(3, 1, Cfg.HunterDamagePerShot));
	TestEqual(TEXT("伪装者 3 血量 75"), Rules.GetHp(3), 75.f);
	TestEqual(TEXT("仍在躲藏期"), Rules.GetPhase(), EMGC_PHPhase::Hiding);

	// 非正伤害被拒
	TestEqual(TEXT("0 伤害被拒"), Rules.ApplyPropDamage(3, 1, 0.f), false);
	TestEqual(TEXT("负伤害被拒"), Rules.ApplyPropDamage(3, 1, -5.f), false);
	TestEqual(TEXT("血量不变"), Rules.GetHp(3), 75.f);

	// 死亡席位免疫（环境淘汰 4 号后仍有伪装者 3 存活，比赛继续）
	Rules.KillSeat(4);
	TestFalse(TEXT("伪装者 4 已死亡"), Rules.IsAlive(4));
	TestEqual(TEXT("死亡席位伤害被拒"), Rules.ApplyPropDamage(4, 1, 10.f), false);
	TestEqual(TEXT("血量保持 0"), Rules.GetHp(4), 0.f);

	// 环境淘汰走死亡链：KillerSeat=INDEX_NONE，且 KillSeat 幂等
	if (TestEqual(TEXT("收到 1 次死亡事件"), Kills.Num(), 1))
	{
		TestEqual(TEXT("死者为伪装者 4"), Kills[0].Key, 4);
		TestEqual(TEXT("环境淘汰 Killer=INDEX_NONE"), Kills[0].Value, INDEX_NONE);
	}
	Rules.KillSeat(4);
	Rules.KillSeat(99);
	TestEqual(TEXT("重复/未知环境淘汰不重复广播"), Kills.Num(), 1);

	// Hunter 不能作为 ApplyPropDamage 的受害者（也不接受伪装者作为攻击者）
	TestEqual(TEXT("Hunter 受害被拒"), Rules.ApplyPropDamage(2, 1, 10.f), false);
	TestEqual(TEXT("Hunter 自打自被拒"), Rules.ApplyPropDamage(1, 1, 10.f), false);
	TestEqual(TEXT("伪装者攻击者被拒"), Rules.ApplyPropDamage(3, 4, 10.f), false);
	TestEqual(TEXT("猎人 1 血量未变"), Rules.GetHp(1), 100.f);
	TestEqual(TEXT("猎人 2 血量未变"), Rules.GetHp(2), 100.f);

	// 未知席位：受害者与攻击者均拒绝
	TestEqual(TEXT("未知受害者被拒"), Rules.ApplyPropDamage(99, 1, 10.f), false);
	TestEqual(TEXT("未知攻击者被拒"), Rules.ApplyPropDamage(3, 99, 10.f), false);
	TestEqual(TEXT("双未知被拒"), Rules.ApplyPropDamage(99, 99, 10.f), false);
	TestEqual(TEXT("伪装者 3 血量仍 75"), Rules.GetHp(3), 75.f);

	// 上述守卫均未造成死亡/胜负变化
	TestEqual(TEXT("比赛未结束"), Rules.GetPhase(), EMGC_PHPhase::Hiding);
	TestEqual(TEXT("未分胜负"), Rules.GetWinner(), EMGC_PHWinner::None);

	return true;
}

// ---------------- 贴地枢轴补偿与体积公式（P2/P7：负缩放判向） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_PHGroundAlignTest,
	"MiniGameCollection.PropHunt.Rules.GroundAlign",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_PHGroundAlignTest::RunTest(const FString& Parameters)
{
	// 引擎基础形状口径：枢轴在几何中心（Origin=0），半高 50
	const FBoxSphereBounds CenterPivot(FVector::ZeroVector, FVector(50.f), 0.f);
	// 偏轴枢轴：Origin.Z=100（底面 Origin.Z-Extent.Z=50 在枢轴上方）
	const FBoxSphereBounds HighPivot(FVector(0.f, 0.f, 100.f), FVector(50.f), 0.f);

	// 正缩放：Cube 等比 1 → 底面在枢轴下 50，落地需抬升 50（修复前直接放地面 Z = 半埋 50cm）
	TestTrue(TEXT("枢轴居中网格等比 1 抬升 50"), FMath::IsNearlyEqual(MGC_PHComputeGroundAlignDeltaZ(CenterPivot, FVector::OneVector), 50.f));
	// 非均匀 Z 缩放：半高随缩放轴取值
	TestTrue(TEXT("Z×2 抬升 100"), FMath::IsNearlyEqual(MGC_PHComputeGroundAlignDeltaZ(CenterPivot, FVector(1.f, 1.f, 2.f)), 100.f));
	// 偏轴枢轴：底面在枢轴上方 50 → 抬升 -50（枢轴需下沉到地面下）
	TestTrue(TEXT("偏轴枢轴（Origin.Z=100）抬升 -50"), FMath::IsNearlyEqual(MGC_PHComputeGroundAlignDeltaZ(HighPivot, FVector::OneVector), -50.f));

	// 负缩放（镜像，审计 P7）：底面判向不翻转
	// Origin=0, S.Z=-1：世界底面仍在 -50 → 抬升仍为 50
	TestTrue(TEXT("镜像 Z×-1 抬升仍为 50"), FMath::IsNearlyEqual(MGC_PHComputeGroundAlignDeltaZ(CenterPivot, FVector(1.f, 1.f, -1.f)), 50.f));
	// 偏轴 + 镜像：世界底面 =（Origin+Extent）×S = 150×-1 = -150 → 抬升 150
	TestTrue(TEXT("镜像+偏轴（Origin.Z=100, S.Z=-1）抬升 150"), FMath::IsNearlyEqual(MGC_PHComputeGroundAlignDeltaZ(HighPivot, FVector(1.f, 1.f, -1.f)), 150.f));

	// 体积公式：半轴乘积口径（=真实体积×1/8，方案原公式）
	TestTrue(TEXT("半轴 50 等比 1 体积 125000"), FMath::IsNearlyEqual(MGC_PHComputePropVolumeCm3(CenterPivot, FVector::OneVector), 125000.f));
	// 镜像缩放不产生负体积（修复前负缩放会把 VolumeCm3 翻负 → 血量被错误夹紧到下限）
	TestTrue(TEXT("镜像缩放体积为正"), MGC_PHComputePropVolumeCm3(CenterPivot, FVector(-1.f, 2.f, -2.f)) > 0.f);
	TestTrue(TEXT("镜像缩放体积与正向一致"), FMath::IsNearlyEqual(MGC_PHComputePropVolumeCm3(CenterPivot, FVector(-1.f, 2.f, -2.f)), MGC_PHComputePropVolumeCm3(CenterPivot, FVector(1.f, 2.f, 2.f))));

	return true;
}

// ---------------- 口哨事件流重连重放过滤（P4） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_PHWhistleReplayGateTest,
	"MiniGameCollection.PropHunt.GameState.WhistleReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_PHWhistleReplayGateTest::RunTest(const FString& Parameters)
{
	// 独立 GS 对象（无 World）：默认 ROLE_Authority，GetSyncedMatchTime 即 MatchClock
	AMGC_PHGameState* GS = NewObject<AMGC_PHGameState>(GetTransientPackage());
	GS->MatchClock = 100.f; // 同步时钟 = 100s，历史过滤下限 = 98s

	TArray<TArray<int32>> Broadcasts;
	GS->OnWhistleNative.AddLambda([&Broadcasts](const TArray<int32>& PropSeats)
	{
		Broadcasts.Add(PropSeats);
	});

	auto AddEvent = [GS](float TriggerTime, int32 Seat)
	{
		FMGC_PHWhistleEvent Event;
		Event.TriggerTime = TriggerTime;
		Event.PropSeats.Add(Seat);
		GS->Whistles.Add(Event);
	};

	// 重连场景：GS 代理重建 → AppliedWhistleIndex 归零 + Whistles 全量重发（含整场历史条目）
	AddEvent(25.f, 2);  // 历史：早于 98 → 应跳过
	AddEvent(50.f, 3);  // 历史：早于 98 → 应跳过
	AddEvent(99.f, 2);  // 近 2s 内 → 应广播
	AddEvent(100.f, 3); // 当前 → 应广播
	GS->AppliedWhistleIndex = 0;

	GS->OnRep_Whistles();
	if (TestEqual(TEXT("历史条目被时间门跳过，仅广播近 2s 内 2 条"), Broadcasts.Num(), 2))
	{
		TestTrue(TEXT("第一条为 99s 的伪装者 2"), Broadcasts[0].Contains(2) && Broadcasts[0].Num() == 1);
		TestTrue(TEXT("第二条为 100s 的伪装者 3"), Broadcasts[1].Contains(3) && Broadcasts[1].Num() == 1);
	}
	TestEqual(TEXT("应用游标推进到全量末尾"), GS->AppliedWhistleIndex, 4);

	// 同一代理上的增量追加不受过滤影响
	AddEvent(100.5f, 2);
	GS->OnRep_Whistles();
	TestEqual(TEXT("增量条目正常广播"), Broadcasts.Num(), 3);
	TestTrue(TEXT("增量条目为伪装者 2"), Broadcasts[2].Contains(2));
	TestEqual(TEXT("应用游标随增量推进"), GS->AppliedWhistleIndex, 5);

	// 无新条目重复调用不重播
	GS->OnRep_Whistles();
	TestEqual(TEXT("重复调用不重播"), Broadcasts.Num(), 3);

	// 卫生：GS 对象在临时包等待 GC，清掉引用栈变量的委托绑定
	GS->OnWhistleNative.Clear();

	return true;
}

// ---------------- 同步时钟首包门（与 Floor Bug#7 同款） ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_PHClockGateTest,
	"MiniGameCollection.PropHunt.GameState.ClockGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_PHClockGateTest::RunTest(const FString& Parameters)
{
	// 权威端（服务器/单机）：门不影响权威路径
	AMGC_PHGameState* ServerGS = NewObject<AMGC_PHGameState>(GetTransientPackage());
	ServerGS->MatchClock = 7.f;
	TestEqual(TEXT("权威端直接返回 MatchClock"), ServerGS->GetSyncedMatchTime(), 7.f);

	// 客户端路径：首包前不外推（修复前返回 0 + 世界已运行秒数的时间量级垃圾值）
	AMGC_PHGameState* ClientGS = NewObject<AMGC_PHGameState>(GetTransientPackage());
	ClientGS->SetRole(ROLE_SimulatedProxy);
	TestEqual(TEXT("首包前同步时钟为 0"), ClientGS->GetSyncedMatchTime(), 0.f);

	// 模拟首个时钟包到达：OnRep 置位首包门
	ClientGS->MatchClock = 55.f;
	ClientGS->OnRep_MatchClock();
	TestTrue(TEXT("首包后 bClockReceived 置位"), ClientGS->bClockReceived);

	// 无 World 环境下本地流逝为 0：返回最近收到的时钟值
	TestEqual(TEXT("首包后返回收到的时钟"), ClientGS->GetSyncedMatchTime(), 55.f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
