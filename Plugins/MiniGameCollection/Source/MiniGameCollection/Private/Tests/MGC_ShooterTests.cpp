// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Solvers/MGC_ShooterDamageModel.h"
#include "Solvers/MGC_ShooterLagCompensator.h"
#include "Solvers/MGC_ShooterRules.h"
#include "Modules/MGC_ShooterSettingSection.h"
#include "Solvers/MGC_ShooterWeaponInstance.h"

namespace
{
	FMGC_ShooterWeaponStats MakeWeapon(FName Id, EMGC_ShooterFireMode Mode = EMGC_ShooterFireMode::Semi, bool bHeavy = false)
	{
		FMGC_ShooterWeaponStats W;
		W.WeaponId = Id;
		W.FireMode = Mode;
		W.bHeavy = bHeavy;
		W.Rpm = 600.f;            // 循环 0.1s
		W.Damage = 10.f;
		W.MagSize = 30;
		W.ReserveMags = 3;
		W.ReloadSeconds = 0.5f;
		W.BloomPerShotDeg = 0.f;
		W.BloomRecoverPerSec = 0.f;
		W.BaseSpreadDeg = 5.f;
		return W;
	}

	TArray<FMGC_ShooterWeaponStats> MakeCatalog()
	{
		TArray<FMGC_ShooterWeaponStats> Catalog;
		Catalog.Add(MakeWeapon(TEXT("rifle"), EMGC_ShooterFireMode::Auto));
		Catalog.Add(MakeWeapon(TEXT("pistol")));
		Catalog.Add(MakeWeapon(TEXT("sniper"), EMGC_ShooterFireMode::Semi, true));
		return Catalog;
	}

	/** 小时间参数：Loadout/Freeze/RoundEnd 各 0.2s，硬上限 5s */
	FMGC_ShooterConfig MakeCfg()
	{
		FMGC_ShooterConfig Cfg;
		Cfg.RoundsToWin = 4;
		Cfg.LoadoutSeconds = 0.2f;
		Cfg.FreezeSeconds = 0.2f;
		Cfg.RoundEndSeconds = 0.2f;
		Cfg.RoundHardCapSeconds = 5.f;
		Cfg.MaxHp = 100.f;
		Cfg.RingStartTime = 1.f;
		Cfg.RingEndTime = 2.f;
		Cfg.RingBaseDps = 5.f;
		Cfg.RingDpsRamp = 0.f;
		return Cfg;
	}

	/** 2v2：席位 1,2 → 队 0；席位 3,4 → 队 1 */
	TMap<int32, int32> MakeTeams()
	{
		TMap<int32, int32> Teams;
		Teams.Add(1, 0);
		Teams.Add(2, 0);
		Teams.Add(3, 1);
		Teams.Add(4, 1);
		return Teams;
	}

	void TickFor(FMGC_ShooterRules& Rules, float Seconds)
	{
		Rules.Tick(Seconds);
	}

	/** 推进到 Live 阶段（Loadout 超时 → Freeze 超时 → Live） */
	void AdvanceToLive(FMGC_ShooterRules& Rules)
	{
		TickFor(Rules, 0.25f);
		TickFor(Rules, 0.25f);
	}
}

// ---------------- 武器运行时 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterWeaponSemiTest,
	"MiniGameCollection.Shooter.Weapon.SemiRateAndEdge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterWeaponSemiTest::RunTest(const FString& Parameters)
{
	FMGC_ShooterWeaponStats W = MakeWeapon(TEXT("pistol"));
	FMGC_ShooterWeaponInstance Weapon(W, 1);
	TArray<FMGC_ShooterWeaponInstance::FMGC_PelletAngle> Pellets;

	FMGC_ShooterFireCommand Press;
	Press.bTriggerDown = true;
	Press.bTriggerHeld = true;

	FMGC_ShooterFireCommand Hold;
	Hold.bTriggerHeld = true;

	// 按下沿开一枪
	TestEqual(TEXT("Semi 首枪"), Weapon.Update(0.f, 0.01f, Press, Pellets), true);
	TestEqual(TEXT("弹匣-1"), Weapon.GetMag(), W.MagSize - 1);

	// 按住不开（无下沿 + 射速门）
	TestEqual(TEXT("按住不开"), Weapon.Update(0.05f, 0.05f, Hold, Pellets), false);

	// 射速门内新按下沿不开
	TestEqual(TEXT("射速门内不开"), Weapon.Update(0.08f, 0.03f, Press, Pellets), false);

	// 循环结束后新按下沿开枪
	TestEqual(TEXT("循环后开枪"), Weapon.Update(0.15f, 0.07f, Press, Pellets), true);
	TestEqual(TEXT("弹匣-2"), Weapon.GetMag(), W.MagSize - 2);

	// 已发射数递增（弹着点复现基准）
	TestEqual(TEXT("ShotCount"), Weapon.GetShotCount(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterWeaponAutoReloadTest,
	"MiniGameCollection.Shooter.Weapon.AutoAndReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterWeaponAutoReloadTest::RunTest(const FString& Parameters)
{
	FMGC_ShooterWeaponStats W = MakeWeapon(TEXT("rifle"), EMGC_ShooterFireMode::Auto);
	W.MagSize = 2;
	W.ReserveMags = 2; // 备弹 4
	FMGC_ShooterWeaponInstance Weapon(W, 1);
	TArray<FMGC_ShooterWeaponInstance::FMGC_PelletAngle> Pellets;

	FMGC_ShooterFireCommand Hold;
	Hold.bTriggerHeld = true;

	// Auto 按住连射：0.1s 循环，两发后弹匣空自动换弹
	TestEqual(TEXT("第 1 发"), Weapon.Update(0.f, 0.01f, Hold, Pellets), true);
	TestEqual(TEXT("射速门"), Weapon.Update(0.02f, 0.02f, Hold, Pellets), false);
	TestEqual(TEXT("第 2 发"), Weapon.Update(0.12f, 0.1f, Hold, Pellets), true);
	TestEqual(TEXT("空匣触发换弹"), Weapon.IsReloading(), true);
	TestEqual(TEXT("换弹中不开火"), Weapon.Update(0.2f, 0.08f, Hold, Pellets), false);

	// 松扳机等待换弹完成：整匣装填（按住会在装填完成的同一帧立即再开火，故此处松开）
	TestEqual(TEXT("换弹完成不开火"), Weapon.Update(0.7f, 0.5f, FMGC_ShooterFireCommand(), Pellets), false);
	TestEqual(TEXT("弹匣已满"), Weapon.GetMag(), 2);
	TestEqual(TEXT("备弹-2"), Weapon.GetReserve(), 2);

	// 再打空一次：备弹归零后无法再装填
	TestEqual(TEXT("第 3 发"), Weapon.Update(1.f, 0.1f, Hold, Pellets), true);
	TestEqual(TEXT("第 4 发"), Weapon.Update(1.2f, 0.2f, Hold, Pellets), true);
	TestEqual(TEXT("最后一次装填"), Weapon.Update(1.8f, 0.1f, FMGC_ShooterFireCommand(), Pellets), false);
	TestEqual(TEXT("第 5 发"), Weapon.Update(2.f, 0.2f, Hold, Pellets), true);
	TestEqual(TEXT("第 6 发"), Weapon.Update(2.4f, 0.4f, Hold, Pellets), true);
	TestEqual(TEXT("最终备弹 0"), Weapon.GetReserve(), 0);
	TestEqual(TEXT("无法再装填"), Weapon.IsReloading(), false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterWeaponPerShellTest,
	"MiniGameCollection.Shooter.Weapon.PerShellReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterWeaponPerShellTest::RunTest(const FString& Parameters)
{
	FMGC_ShooterWeaponStats W = MakeWeapon(TEXT("shotgun"), EMGC_ShooterFireMode::Semi);
	W.MagSize = 3;
	W.ReserveMags = 2;
	W.ReloadSeconds = 0.4f;
	W.bReloadPerShell = true;
	FMGC_ShooterWeaponInstance Weapon(W, 1);
	TArray<FMGC_ShooterWeaponInstance::FMGC_PelletAngle> Pellets;

	FMGC_ShooterFireCommand Press;
	Press.bTriggerDown = true;
	Press.bTriggerHeld = true;

	// 打空：逐发装填开始
	for (int32 i = 0; i < 3; ++i)
	{
		Weapon.Update(i * 0.2f, 0.2f, Press, Pellets);
	}
	TestEqual(TEXT("弹匣空"), Weapon.GetMag(), 0);
	TestEqual(TEXT("自动逐发装填"), Weapon.IsReloading(), true);

	// 0.85s：装好第 1 发（未扣扳机，不触发开火）
	Weapon.Update(0.85f, 0.3f, FMGC_ShooterFireCommand(), Pellets);
	TestEqual(TEXT("装好 1 发"), Weapon.GetMag(), 1);
	TestEqual(TEXT("仍在装填"), Weapon.IsReloading(), true);
	TestEqual(TEXT("备弹 5"), Weapon.GetReserve(), 5);

	// 开火打断逐发装填（仍有余弹时允许）
	TestEqual(TEXT("装填中可开火"), Weapon.Update(0.9f, 0.05f, Press, Pellets), true);
	TestEqual(TEXT("打空后自动再装填"), Weapon.IsReloading(), true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterWeaponBloomSpinTest,
	"MiniGameCollection.Shooter.Weapon.BloomAndSpinUp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterWeaponBloomSpinTest::RunTest(const FString& Parameters)
{
	// 预热：重机枪 spinUp 1s
	FMGC_ShooterWeaponStats W = MakeWeapon(TEXT("lmg"), EMGC_ShooterFireMode::Auto);
	W.SpinUpSeconds = 1.f;
	FMGC_ShooterWeaponInstance Weapon(W, 1);
	TArray<FMGC_ShooterWeaponInstance::FMGC_PelletAngle> Pellets;

	FMGC_ShooterFireCommand Hold;
	Hold.bTriggerHeld = true;

	TestEqual(TEXT("预热中不开火"), Weapon.Update(0.f, 0.5f, Hold, Pellets), false);
	TestEqual(TEXT("预热进度"), Weapon.GetSpin(), 0.5f);
	TestEqual(TEXT("预热完成开火"), Weapon.Update(1.f, 0.5f, Hold, Pellets), true);

	// 松扳机预热衰减
	Weapon.Update(1.5f, 0.5f, FMGC_ShooterFireCommand(), Pellets);
	TestTrue(TEXT("预热已衰减"), Weapon.GetSpin() < 0.6f);

	// 连射散布累积 + 上限（无恢复）
	FMGC_ShooterWeaponStats B = MakeWeapon(TEXT("rifle"), EMGC_ShooterFireMode::Auto);
	B.BloomPerShotDeg = 1.f;
	B.MaxBloomDeg = 4.f;
	B.BloomRecoverPerSec = 0.f;
	FMGC_ShooterWeaponInstance Bloom(B, 1);
	for (int32 i = 0; i < 10; ++i)
	{
		Bloom.Update(i * 0.2f, 0.2f, Hold, Pellets);
	}
	TestEqual(TEXT("散布封顶"), Bloom.GetBloom(), 4.f);

	// 有恢复时散布随时间归零
	FMGC_ShooterWeaponStats R = MakeWeapon(TEXT("rifle"), EMGC_ShooterFireMode::Auto);
	R.BloomPerShotDeg = 2.f;
	R.MaxBloomDeg = 4.f;
	R.BloomRecoverPerSec = 6.f;
	FMGC_ShooterWeaponInstance Recover(R, 1);
	Recover.Update(0.f, 0.01f, Hold, Pellets);
	Recover.Update(5.f, 1.f, FMGC_ShooterFireCommand(), Pellets);
	TestTrue(TEXT("1s 后恢复 0"), Recover.GetBloom() <= KINDA_SMALL_NUMBER);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterWeaponSpreadTest,
	"MiniGameCollection.Shooter.Weapon.PelletsAndCone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterWeaponSpreadTest::RunTest(const FString& Parameters)
{
	// 霰弹：每扳机 10 弹丸
	FMGC_ShooterWeaponStats W = MakeWeapon(TEXT("shotgun"));
	W.Pellets = 10;
	FMGC_ShooterWeaponInstance Weapon(W, 42);
	TArray<FMGC_ShooterWeaponInstance::FMGC_PelletAngle> Pellets;

	FMGC_ShooterFireCommand Press;
	Press.bTriggerDown = true;
	Press.bTriggerHeld = true;

	Weapon.Update(0.f, 0.01f, Press, Pellets);
	TestEqual(TEXT("霰弹 10 弹丸"), Pellets.Num(), 10);

	// 锥界：Bloom 恒 0，散布恒 5°，200 次采样全部在锥内
	float MaxAbs = 0.f;
	for (int32 i = 0; i < 200; ++i)
	{
		Weapon.Update(1.f + i * 0.2f, 0.2f, Press, Pellets);
		for (const FMGC_ShooterWeaponInstance::FMGC_PelletAngle& P : Pellets)
		{
			MaxAbs = FMath::Max(MaxAbs, FMath::Max(FMath::Abs(P.YawDeg), FMath::Abs(P.PitchDeg)));
		}
	}
	TestTrue(TEXT("散布不出锥"), MaxAbs <= 5.0001f);
	TestTrue(TEXT("散布有随机性"), MaxAbs > 1.f);
	return true;
}

// ---------------- 伤害模型 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterDamageTest,
	"MiniGameCollection.Shooter.Damage.FalloffAndSplash",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterDamageTest::RunTest(const FString& Parameters)
{
	FMGC_ShooterWeaponStats W;
	W.Damage = 20.f;
	W.HeadMul = 2.f;
	W.MaxRange = 1000.f;
	W.FalloffStart = 250.f;
	W.MinFalloffMul = 0.5f;
	W.ExplosionRadius = 400.f;
	W.SplashEdgeMul = 0.3f;

	// 衰减起点内全额；终点乘数；头部倍率叠加
	TestEqual(TEXT("FalloffStart 内全额"), MGC_ShooterDamage::Hitscan(W, 0.f, EMGC_ShooterHitZone::Body), 20.f);
	TestEqual(TEXT("MaxRange 处半伤"), MGC_ShooterDamage::Hitscan(W, 1000.f, EMGC_ShooterHitZone::Body), 10.f);
	TestEqual(TEXT("爆头翻倍"), MGC_ShooterDamage::Hitscan(W, 0.f, EMGC_ShooterHitZone::Head), 40.f);
	TestEqual(TEXT("爆炸中心全额"), MGC_ShooterDamage::Splash(W, 0.f), 20.f);
	TestEqual(TEXT("爆炸边缘 30%"), MGC_ShooterDamage::Splash(W, 400.f), 6.f);
	TestTrue(TEXT("爆炸中途衰减"), MGC_ShooterDamage::Splash(W, 200.f) > 6.f && MGC_ShooterDamage::Splash(W, 200.f) < 20.f);
	return true;
}

// ---------------- 比赛规则 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterRulesPhaseTest,
	"MiniGameCollection.Shooter.Rules.PhaseFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterRulesPhaseTest::RunTest(const FString& Parameters)
{
	FMGC_ShooterRules Rules(MakeCfg(), MakeCatalog(), MakeTeams(), 1);

	TArray<EMGC_ShooterPhase> Phases;
	Rules.OnPhaseChanged.AddLambda([&Phases](EMGC_ShooterPhase Phase) { Phases.Add(Phase); });

	TestEqual(TEXT("构造即配装期"), Rules.GetPhase(), EMGC_ShooterPhase::Loadout);
	TestEqual(TEXT("回合 1"), Rules.GetRound(), 1);

	// 非战斗期伤害被拒
	TestEqual(TEXT("配装期伤害被拒"), Rules.ApplyDamage(3, 1, 50.f, TEXT("rifle")), false);

	AdvanceToLive(Rules);
	TestEqual(TEXT("进入战斗期"), Rules.GetPhase(), EMGC_ShooterPhase::Live);
	TickFor(Rules, 0.1f);
	TestEqual(TEXT("战斗期回合时间推进"), Rules.GetPhaseTime() > 0.f, true);

	// 回合结束 → 下一回合回配装期
	TickFor(Rules, 5.5f); // 硬上限：总血量判定（两队均满血 → 平局，不计分）
	TestEqual(TEXT("硬超时进入回合结算"), Rules.GetPhase(), EMGC_ShooterPhase::RoundEnd);
	TickFor(Rules, 0.25f);
	TestEqual(TEXT("回到配装期"), Rules.GetPhase(), EMGC_ShooterPhase::Loadout);
	TestEqual(TEXT("回合数+1"), Rules.GetRound(), 2);
	TestEqual(TEXT("平局不计分"), Rules.GetScore(0), 0);

	// 阶段事件序：Loadout(构造中错过) → Freeze → Live → RoundEnd → Loadout
	TestEqual(TEXT("阶段事件数量"), Phases.Num(), 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterRulesLoadoutTest,
	"MiniGameCollection.Shooter.Rules.LoadoutAndHeavyLimit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterRulesLoadoutTest::RunTest(const FString& Parameters)
{
	FMGC_ShooterRules Rules(MakeCfg(), MakeCatalog(), MakeTeams(), 1);

	// 未提交返回默认武器
	TestEqual(TEXT("默认武器兜底"), Rules.GetLoadout(3), FName(TEXT("rifle")));

	// 未注册武器被拒
	TestEqual(TEXT("未知武器被拒"), Rules.SubmitLoadout(1, TEXT("laser")), false);

	// 队 0 先拿狙击成功；队 1 第一把成功
	TestEqual(TEXT("队 0 拿狙击"), Rules.SubmitLoadout(1, TEXT("sniper")), true);
	TestEqual(TEXT("队 1 拿狙击"), Rules.SubmitLoadout(3, TEXT("sniper")), true);

	// 重武器每队 1 把：队友再拿被拒，改普通枪成功
	TestEqual(TEXT("队 0 重武器超限"), Rules.SubmitLoadout(2, TEXT("sniper")), false);
	TestEqual(TEXT("队 1 重武器超限"), Rules.SubmitLoadout(4, TEXT("sniper")), false);
	TestEqual(TEXT("普通枪不限"), Rules.SubmitLoadout(2, TEXT("pistol")), true);
	TestEqual(TEXT("队 1 普通枪"), Rules.SubmitLoadout(4, TEXT("rifle")), true);

	// 全员提交 → 下一帧提前进入冻结
	TickFor(Rules, 0.01f);
	TestEqual(TEXT("全员提交进冻结"), Rules.GetPhase(), EMGC_ShooterPhase::Freeze);
	TestEqual(TEXT("配装锁定"), Rules.GetLoadout(1), FName(TEXT("sniper")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterRulesFriendlyFireTest,
	"MiniGameCollection.Shooter.Rules.FriendlyFire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterRulesFriendlyFireTest::RunTest(const FString& Parameters)
{
	FMGC_ShooterRules Rules(MakeCfg(), MakeCatalog(), MakeTeams(), 1);
	AdvanceToLive(Rules);

	// 队友伤害无效（席位 1,2 同队）
	TestEqual(TEXT("友伤被拒"), Rules.ApplyDamage(2, 1, 50.f, TEXT("rifle")), false);
	TestEqual(TEXT("血量不变"), Rules.GetHp(2), 100.f);

	// 敌方伤害有效
	TestEqual(TEXT("敌伤有效"), Rules.ApplyDamage(3, 1, 30.f, TEXT("rifle")), false); // 未死亡返回 false
	TestEqual(TEXT("血量扣除"), Rules.GetHp(3), 70.f);

	// 环境伤害（缩圈）有效
	Rules.ApplyDamage(3, INDEX_NONE, 20.f, TEXT("ring"));
	TestEqual(TEXT("环境伤害有效"), Rules.GetHp(3), 50.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterRulesRoundEndTest,
	"MiniGameCollection.Shooter.Rules.RoundEndAndReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterRulesRoundEndTest::RunTest(const FString& Parameters)
{
	FMGC_ShooterRules Rules(MakeCfg(), MakeCatalog(), MakeTeams(), 1);

	int32 RoundWinner = INDEX_NONE;
	Rules.OnRoundEnded.AddLambda([&RoundWinner](int32 WinnerTeam) { RoundWinner = WinnerTeam; });

	AdvanceToLive(Rules);

	// 击杀队 1 第一人：队友存活 → 回合继续
	TestEqual(TEXT("击杀返回阵亡"), Rules.ApplyDamage(3, 1, 1000.f, TEXT("rifle")), true);
	TestEqual(TEXT("队友存活回合继续"), Rules.GetPhase(), EMGC_ShooterPhase::Live);

	// 团灭队 1 → 队 0 得分
	TestEqual(TEXT("团灭返回阵亡"), Rules.ApplyDamage(4, 1, 1000.f, TEXT("rifle")), true);
	TestEqual(TEXT("回合结束胜方 0"), RoundWinner, 0);
	TestEqual(TEXT("比分 1:0"), Rules.GetScore(0), 1);
	TestEqual(TEXT("进入回合结算"), Rules.GetPhase(), EMGC_ShooterPhase::RoundEnd);

	// 回合结算 → 新回合：血量复位
	TickFor(Rules, 0.25f);
	AdvanceToLive(Rules);
	TestEqual(TEXT("新回合血量复位"), Rules.GetHp(3), 100.f);
	TestTrue(TEXT("阵亡者复活"), Rules.IsAlive(3));

	// 强制击杀（断线）
	Rules.ForceKill(3, TEXT("dc"));
	TestEqual(TEXT("强制击杀生效"), Rules.IsAlive(3), false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterRulesTimeoutTest,
	"MiniGameCollection.Shooter.Rules.TimeoutAndMatchEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterRulesTimeoutTest::RunTest(const FString& Parameters)
{
	FMGC_ShooterConfig Cfg = MakeCfg();
	Cfg.RoundsToWin = 2;
	FMGC_ShooterRules Rules(Cfg, MakeCatalog(), MakeTeams(), 1);

	int32 MatchWinner = INDEX_NONE;
	bool bMatchEnded = false;
	Rules.OnMatchEnded.AddLambda([&MatchWinner, &bMatchEnded](int32 WinnerTeam)
	{
		bMatchEnded = true;
		MatchWinner = WinnerTeam;
	});

	// 回合 1：硬超时按总血量判定（队 0 扣血更多 → 队 1 胜）
	AdvanceToLive(Rules);
	Rules.ApplyDamage(1, 3, 60.f, TEXT("rifle")); // 未致死
	TickFor(Rules, 5.f);
	TestEqual(TEXT("总血量判定胜方 1"), Rules.GetScore(1), 1);

	// 回合 2：队 1 再胜 → MatchEnd
	TickFor(Rules, 0.25f); // 回合结算 → 配装
	AdvanceToLive(Rules);
	Rules.ApplyDamage(1, 3, 1000.f, TEXT("rifle")); // 击杀队 0 第一人
	Rules.ApplyDamage(2, 4, 1000.f, TEXT("rifle")); // 团灭
	TickFor(Rules, 0.25f); // 回合结算
	TickFor(Rules, 0.25f); // 应进入 MatchEnd
	TestTrue(TEXT("比赛结束事件"), bMatchEnded);
	TestEqual(TEXT("冠军队 1"), MatchWinner, 1);
	TestEqual(TEXT("MatchEnd 后 Tick 停摆"), Rules.GetPhase(), EMGC_ShooterPhase::MatchEnd);

	const float FrozenTime = Rules.GetTime();
	TickFor(Rules, 1.f);
	TestEqual(TEXT("时间冻结"), Rules.GetTime(), FrozenTime);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterRulesDrawTest,
	"MiniGameCollection.Shooter.Rules.SimultaneousWipeDraw",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterRulesDrawTest::RunTest(const FString& Parameters)
{
	// 1v1 简化：同帧互杀 → 平局不计分
	TMap<int32, int32> Teams;
	Teams.Add(1, 0);
	Teams.Add(2, 1);

	FMGC_ShooterConfig Cfg = MakeCfg();
	Cfg.RingStartTime = 0.f; // 缩圈立即开始
	Cfg.RingBaseDps = 10000.f; // 一跳致伤超血量
	Cfg.RingEndTime = 2.f;

	FMGC_ShooterRules Rules(Cfg, MakeCatalog(), Teams, 1);
	AdvanceToLive(Rules);

	int32 RoundWinner = 99;
	Rules.OnRoundEnded.AddLambda([&RoundWinner](int32 WinnerTeam) { RoundWinner = WinnerTeam; });

	// 双方都在圈外 → 同帧环伤致双双死亡 → 平局
	Rules.SetOutsideRing(1, true);
	Rules.SetOutsideRing(2, true);
	TickFor(Rules, 0.05f);

	TestEqual(TEXT("同帧团灭平局"), RoundWinner, INDEX_NONE);
	TestEqual(TEXT("平局不计分 0"), Rules.GetScore(0), 0);
	TestEqual(TEXT("平局不计分 1"), Rules.GetScore(1), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterRulesRingTest,
	"MiniGameCollection.Shooter.Rules.RingDamage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterRulesRingTest::RunTest(const FString& Parameters)
{
	FMGC_ShooterRules Rules(MakeCfg(), MakeCatalog(), MakeTeams(), 1);
	AdvanceToLive(Rules);

	// 圈内无伤
	Rules.SetOutsideRing(3, false);
	TickFor(Rules, 0.5f);
	TestEqual(TEXT("圈内无伤"), Rules.GetHp(3), 100.f);

	// 圈外掉血（0.5s × 5dps = 2.5）
	Rules.SetOutsideRing(3, true);
	TickFor(Rules, 0.5f);
	TestEqual(TEXT("圈外掉血"), Rules.GetHp(3), 100.f - 2.5f);

	// 回到圈内停止掉血
	Rules.SetOutsideRing(3, false);
	TickFor(Rules, 0.5f);
	TestEqual(TEXT("回圈停止掉血"), Rules.GetHp(3), 97.5f);

	// 缩圈伤害随进度递增（RingDps = Base + Ramp × 进度）
	FMGC_ShooterConfig RingCfg = Rules.GetConfig();
	RingCfg.RingDpsRamp = 15.f;
	const float DpsStart = RingCfg.RingDps(1.f);
	const float DpsLate = RingCfg.RingDps(2.f);
	TestEqual(TEXT("缩圈起始 Dps"), DpsStart, 5.f);
	TestEqual(TEXT("缩圈终态 Dps"), DpsLate, 20.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterRulesMutualKillDrawTest,
	"MiniGameCollection.Shooter.Rules.MutualKillDraw",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterRulesMutualKillDrawTest::RunTest(const FString& Parameters)
{
	// 1v1：defer 期间同帧互杀 → 双灭平局不计分（B2：枪击路径与缩圈路径同构）
	TMap<int32, int32> Teams;
	Teams.Add(1, 0);
	Teams.Add(2, 1);

	// 对照组：不 defer 时先结算方获胜（保留旧行为，防 defer API 误改语义）
	{
		FMGC_ShooterRules Rules(MakeCfg(), MakeCatalog(), Teams, 1);
		AdvanceToLive(Rules);
		int32 RoundWinner = 99;
		Rules.OnRoundEnded.AddLambda([&RoundWinner](int32 WinnerTeam) { RoundWinner = WinnerTeam; });

		TestEqual(TEXT("对照：先手击杀生效"), Rules.ApplyDamage(2, 1, 1000.f, TEXT("rifle")), true);
		TestEqual(TEXT("对照：回合结算期后手被拒"), Rules.ApplyDamage(1, 2, 1000.f, TEXT("rifle")), false);
		TestEqual(TEXT("对照：先手获胜"), RoundWinner, 0);
	}

	// defer 路径：仿真层先挂起判定 → 双方都出枪 → 统一结算平局
	{
		FMGC_ShooterRules Rules(MakeCfg(), MakeCatalog(), Teams, 1);
		AdvanceToLive(Rules);
		int32 RoundWinner = 99;
		Rules.OnRoundEnded.AddLambda([&RoundWinner](int32 WinnerTeam) { RoundWinner = WinnerTeam; });

		Rules.SetDeferRoundEndCheck(true);
		TestEqual(TEXT("先手击杀生效"), Rules.ApplyDamage(2, 1, 1000.f, TEXT("rifle")), true);
		TestEqual(TEXT("defer 期间不结束回合"), Rules.GetPhase(), EMGC_ShooterPhase::Live);
		TestEqual(TEXT("后手也能出枪击杀"), Rules.ApplyDamage(1, 2, 1000.f, TEXT("rifle")), true);
		Rules.SetDeferRoundEndCheck(false);
		Rules.CheckRoundEndNow();

		TestEqual(TEXT("同帧互杀平局"), RoundWinner, INDEX_NONE);
		TestEqual(TEXT("平局不计分 0"), Rules.GetScore(0), 0);
		TestEqual(TEXT("平局不计分 1"), Rules.GetScore(1), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterRulesThreeTeamsTest,
	"MiniGameCollection.Shooter.Rules.MultiTeamRoundEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterRulesThreeTeamsTest::RunTest(const FString& Parameters)
{
	// B3：NumTeams=3 时灭两队 → 剩余队获胜（旧实现硬编码只查队 0/1，会漏判甚至误判平局）
	TMap<int32, int32> Teams;
	Teams.Add(1, 0);
	Teams.Add(2, 1);
	Teams.Add(3, 2);

	FMGC_ShooterConfig Cfg = MakeCfg();
	Cfg.NumTeams = 3;

	FMGC_ShooterRules Rules(Cfg, MakeCatalog(), Teams, 1);
	AdvanceToLive(Rules);

	int32 RoundWinner = 99;
	Rules.OnRoundEnded.AddLambda([&RoundWinner](int32 WinnerTeam) { RoundWinner = WinnerTeam; });

	// 灭队 0：队 1/2 仍在 → 回合继续
	TestEqual(TEXT("击杀队 0 生效"), Rules.ApplyDamage(1, 2, 1000.f, TEXT("rifle")), true);
	TestEqual(TEXT("多队存活回合继续"), Rules.GetPhase(), EMGC_ShooterPhase::Live);

	// 灭队 1 → 队 2 独存获胜并计分
	TestEqual(TEXT("击杀队 1 生效"), Rules.ApplyDamage(2, 3, 1000.f, TEXT("rifle")), true);
	TestEqual(TEXT("第三队获胜"), RoundWinner, 2);
	TestEqual(TEXT("队 2 计分"), Rules.GetScore(2), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterDefaultCatalogTest,
	"MiniGameCollection.Shooter.Weapon.DefaultCatalog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterDefaultCatalogTest::RunTest(const FString& Parameters)
{
	// B10：内置默认目录（无设置合集时的裸机回退）须与武器 DA 资产行为一致
	const TArray<FMGC_ShooterWeaponStats> Catalog = UMGC_ShooterSettingSection::MakeDefaultCatalogStats();
	TestEqual(TEXT("默认目录 6 把枪"), Catalog.Num(), 6);

	const FMGC_ShooterWeaponStats* Sniper = Catalog.FindByPredicate(
		[](const FMGC_ShooterWeaponStats& S) { return S.WeaponId == TEXT("sniper"); });
	TestNotNull(TEXT("目录含狙击枪"), Sniper);
	if (Sniper)
	{
		TestEqual(TEXT("狙击枪半自动（与 DA 资产一致）"), Sniper->FireMode, EMGC_ShooterFireMode::Semi);
	}

	const FMGC_ShooterWeaponStats* Rifle = Catalog.FindByPredicate(
		[](const FMGC_ShooterWeaponStats& S) { return S.WeaponId == TEXT("rifle"); });
	TestNotNull(TEXT("目录含步枪"), Rifle);
	if (Rifle)
	{
		TestEqual(TEXT("步枪保持全自动"), Rifle->FireMode, EMGC_ShooterFireMode::Auto);
	}

	const FMGC_ShooterWeaponStats* Shotgun = Catalog.FindByPredicate(
		[](const FMGC_ShooterWeaponStats& S) { return S.WeaponId == TEXT("shotgun"); });
	TestNotNull(TEXT("目录含霰弹枪"), Shotgun);
	if (Shotgun)
	{
		TestEqual(TEXT("霰弹枪泵动半自动"), Shotgun->FireMode, EMGC_ShooterFireMode::Semi);
	}

	const FMGC_ShooterWeaponStats* Rpg = Catalog.FindByPredicate(
		[](const FMGC_ShooterWeaponStats& S) { return S.WeaponId == TEXT("rpg"); });
	TestNotNull(TEXT("目录含火箭筒"), Rpg);
	if (Rpg)
	{
		TestEqual(TEXT("火箭筒单发半自动"), Rpg->FireMode, EMGC_ShooterFireMode::Semi);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterSinglePlayerNoInstantEndTest,
	"MiniGameCollection.Shooter.Rules.SinglePlayerNoInstantEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterSinglePlayerNoInstantEndTest::RunTest(const FString& Parameters)
{
	// 单人 PIE 练枪兜底：仅 1 个参赛队伍时，进入 Live 首帧不得因 AliveTeams==1 秒判回合结束
	TMap<int32, int32> SoloTeam;
	SoloTeam.Add(0, 0);

	FMGC_ShooterRules Rules(MakeCfg(), MakeCatalog(), SoloTeam, 42);
	AdvanceToLive(Rules);
	Rules.Tick(1.0f);
	TestEqual(TEXT("单人模式进入 Live 后持续可玩"), Rules.GetPhase(), EMGC_ShooterPhase::Live);

	// 单人若自伤阵亡（如 RPG 自爆），AliveTeams==0 仍能正常结束回合防卡死
	Rules.ApplyDamage(0, 0, 1000.f, TEXT("rpg"));
	TestNotEqual(TEXT("单人阵亡后正常结束回合"), Rules.GetPhase(), EMGC_ShooterPhase::Live);
	return true;
}

// ---------------- 延迟补偿数学 ----------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterMathRayTest,
	"MiniGameCollection.Shooter.Math.RayPrimitives",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterMathRayTest::RunTest(const FString& Parameters)
{
	const FVector Origin(-500.f, 0.f, 0.f);
	const FVector Dir(1.f, 0.f, 0.f);

	// 竖直胶囊（半高 96，半径 42）：中心射线命中 500-42
	float Dist = 0.f;
	TestTrue(TEXT("胶囊命中"), FMGC_ShooterLagCompensator::RayIntersectCapsule(Origin, Dir, FVector::ZeroVector, 96.f, 42.f, Dist));
	TestTrue(TEXT("胶囊命中距离"), FMath::IsNearlyEqual(Dist, 458.f, 0.5f));

	// 偏移射线脱靶
	Dist = 0.f;
	TestEqual(TEXT("胶囊脱靶"), FMGC_ShooterLagCompensator::RayIntersectCapsule(Origin, Dir, FVector(0.f, 100.f, 0.f), 96.f, 42.f, Dist), false);

	// 球体
	Dist = 0.f;
	TestTrue(TEXT("球命中"), FMGC_ShooterLagCompensator::RayIntersectSphere(Origin, Dir, FVector(0.f, 0.f, 0.f), 42.f, Dist));
	TestTrue(TEXT("球命中距离"), FMath::IsNearlyEqual(Dist, 458.f, 0.5f));

	// 射线起点在球内 → 命中距离 0
	Dist = 999.f;
	TestTrue(TEXT("球内命中"), FMGC_ShooterLagCompensator::RayIntersectSphere(FVector::ZeroVector, Dir, FVector(10.f, 0.f, 0.f), 42.f, Dist));
	TestEqual(TEXT("球内距离 0"), Dist, 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMGC_ShooterMathRewindTest,
	"MiniGameCollection.Shooter.Math.RewindTrace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMGC_ShooterMathRewindTest::RunTest(const FString& Parameters)
{
	FMGC_ShooterLagCompensator Compensator(1.f, 18.f, 0.25f);

	const FVector Origin(-500.f, 0.f, 0.f);
	const FVector Dir(1.f, 0.f, 0.f);

	// 席位 6 从 (0,0,0) 侧移到 (0,500,0)：t=0 在 A，t=0.2 到 B
	Compensator.Record(6, 0.f, FVector(0.f, 0.f, 0.f), 42.f, 96.f);
	Compensator.Record(6, 0.2f, FVector(0.f, 500.f, 0.f), 42.f, 96.f);

	FMGC_ShooterRewindHit Hit;

	// 无回溯：命中当前位置 B（射线 y=0 与 B 无交）→ 脱靶
	TestEqual(TEXT("当前帧脱靶"), Compensator.RewindTrace(Origin, Dir, 2000.f, 0.3f, 0.f, INDEX_NONE, Hit), false);

	// 回溯 0.25s：目标时刻 0.05s 前 → 命中历史位置 A
	TestTrue(TEXT("回溯命中历史位置"), Compensator.RewindTrace(Origin, Dir, 2000.f, 0.25f, 0.25f, INDEX_NONE, Hit));
	TestEqual(TEXT("命中席位"), Hit.Seat, 6);
	TestTrue(TEXT("命中距离"), FMath::IsNearlyEqual(Hit.Distance, 458.f, 0.5f));
	TestEqual(TEXT("命中部位：身体"), Hit.Zone, EMGC_ShooterHitZone::Body);

	// 回溯上限裁剪：请求 10s → 钳到 0.25s → 目标 0.05s → 插值位置 (0,125,0) → 脱靶
	TestEqual(TEXT("回溯上限裁剪"), Compensator.RewindTrace(Origin, Dir, 2000.f, 0.3f, 10.f, INDEX_NONE, Hit), false);

	// 射程限制
	TestEqual(TEXT("射程外不命中"), Compensator.RewindTrace(Origin, Dir, 100.f, 0.3f, 0.3f, INDEX_NONE, Hit), false);

	// 头部球（胶囊顶部，z=96 处瞄准头部球心）：身体射线在 z=96 擦不到柱体，头球先中
	Compensator.Record(7, 0.f, FVector(1000.f, 0.f, 0.f), 42.f, 96.f);
	const FVector HeadOrigin(-500.f, 0.f, 96.f);
	TestTrue(TEXT("头部命中"), Compensator.RewindTrace(HeadOrigin, Dir, 2000.f, 0.2f, 0.f, INDEX_NONE, Hit));
	TestEqual(TEXT("部位：头"), Hit.Zone, EMGC_ShooterHitZone::Head);
	TestTrue(TEXT("头球距离"), FMath::IsNearlyEqual(Hit.Distance, 1482.f, 1.f));

	// 射手本人排除（其余目标均在射线外）
	Compensator.Record(6, 0.3f, FVector(0.f, 0.f, 0.f), 42.f, 96.f);
	Compensator.Record(7, 0.3f, FVector(1000.f, 500.f, 0.f), 42.f, 96.f);
	Compensator.Record(8, 0.3f, FVector(0.f, 500.f, 0.f), 42.f, 96.f);
	TestEqual(TEXT("排除射手自身"), Compensator.RewindTrace(Origin, Dir, 2000.f, 0.3f, 0.f, 6, Hit), false);

	// Forget 后不再被命中
	Compensator.Forget(7);
	Compensator.Forget(6);
	TestEqual(TEXT("遗忘后脱靶"), Compensator.RewindTrace(Origin, Dir, 2000.f, 0.3f, 0.f, INDEX_NONE, Hit), false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
