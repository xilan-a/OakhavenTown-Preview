// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Delegates/Delegate.h"
#include "Math/RandomStream.h"
#include "Types/MGC_ShooterTypes.h"

/**
 * 《射击对决》规则层（纯 C++，零引擎对象依赖，可单测/跑 Bot/无头模拟）。
 *
 * 与《地板消失》同一设计核心：
 * - Tick 与输入接口（ApplyDamage/SetOutsideRing/SubmitLoadout）分离：仅服务器调用 Tick 与输入
 * - 血量/弹药/胜负全部在规则层，不依赖场景；事件携带绝对比赛时间
 * - 事件为 C++ 多播，GameState 负责桥接复制
 *
 * 回合流程：Loadout（全员提交或超时）→ Freeze → Live（一方全灭 / 硬超时比总血量）→ RoundEnd → 下一回合 / MatchEnd
 * 防龟缩：Live 中按时间缩圈，圈外每秒扣血递增（SetOutsideRing 由适配层按服务器位置上报）。
 */
class MINIGAMECOLLECTION_API FMGC_ShooterRules
{
public:
	// ---------- 事件（表现层与网络层订阅） ----------

	/** 阶段变化 */
	DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnShooterPhaseChanged, EMGC_ShooterPhase);
	/** 受伤：Victim, Attacker（-1=环境）, Damage, WeaponId, 剩余血量 */
	DECLARE_MULTICAST_DELEGATE_FiveParams(FMGC_OnShooterDamaged, int32, int32, float, FName, float);
	/** 死亡：Victim, Killer（-1=环境）, WeaponId, 比赛时间 */
	DECLARE_MULTICAST_DELEGATE_FourParams(FMGC_OnShooterKilled, int32, int32, FName, float);
	/** 回合结束：WinnerTeam（-1=平局） */
	DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnShooterRoundEnded, int32);
	/** 比赛结束：WinnerTeam（-1=平局） */
	DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnShooterMatchEnded, int32);
	/** 配装提交：Seat, WeaponId */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FMGC_OnShooterLoadoutSubmitted, int32, FName);

	FMGC_OnShooterPhaseChanged OnPhaseChanged;
	FMGC_OnShooterDamaged OnDamaged;
	FMGC_OnShooterKilled OnKilled;
	FMGC_OnShooterRoundEnded OnRoundEnded;
	FMGC_OnShooterMatchEnded OnMatchEnded;
	FMGC_OnShooterLoadoutSubmitted OnLoadoutSubmitted;

	/**
	 * @param InConfig   规则配置
	 * @param Catalog    武器目录（SubmitLoadout 校验 + 默认武器解析）
	 * @param SeatToTeam 席位 → 队伍号（0..NumTeams-1）
	 * @param Seed       随机种子（复现/回放）
	 */
	FMGC_ShooterRules(const FMGC_ShooterConfig& InConfig, const TArray<FMGC_ShooterWeaponStats>& InCatalog, const TMap<int32, int32>& SeatToTeam, int32 Seed);

	// ---------- 主循环：仅服务器每帧调用 ----------

	void Tick(float DeltaTime);

	/**
	 * 同帧原子结算开关（适配层使用）：置位期间任何击杀不立即判回合，
	 * 解除后必须手动调 CheckRoundEndNow() 统一结算——
	 * 用于武器仿真跨整帧：同帧互杀双方都能出枪 → 双灭 → 平局（与缩圈路径同构）。
	 */
	void SetDeferRoundEndCheck(bool bDefer) { bDeferRoundEndCheck = bDefer; }

	/** 手动回合结束检查（与 SetDeferRoundEndCheck(true) 配对使用；非 Live/非置位态调用安全） */
	void CheckRoundEndNow() { CheckRoundEnd(); }

	// ---------- 输入 ----------

	/** 提交配装（Loadout 阶段有效；重武器受每队上限约束）。返回是否接受 */
	bool SubmitLoadout(int32 Seat, FName WeaponId);

	/** 配装查询（未提交返回默认武器） */
	FName GetLoadout(int32 Seat) const;

	/** 目录查询；找到返回 true */
	bool FindWeaponStats(FName WeaponId, FMGC_ShooterWeaponStats& OutStats) const;

	/**
	 * 施加伤害（服务器）。友军伤害拒绝（attacker 与 victim 同队且非自伤），
	 * 非 Live 阶段/已死亡拒绝。返回是否造成死亡。
	 */
	bool ApplyDamage(int32 VictimSeat, int32 AttackerSeat, float Damage, FName WeaponId, EMGC_ShooterHitZone Zone = EMGC_ShooterHitZone::Body);

	/** 圈外状态上报（适配层按服务器位置判定；Inside/Outside 状态变更才生效） */
	void SetOutsideRing(int32 Seat, bool bOutside);

	/** 强制击杀（断线等环境因素；WeaponId 用语义键如 "ring"/"dc"） */
	void ForceKill(int32 VictimSeat, FName ReasonWeaponId);

	// ---------- 查询 ----------

	EMGC_ShooterPhase GetPhase() const { return Phase; }
	float GetTime() const { return Time; }
	/** 当前阶段内经过的时间 */
	float GetPhaseTime() const { return Time - PhaseStart; }
	int32 GetRound() const { return Round; }
	int32 GetScore(int32 Team) const { return Score.IsValidIndex(Team) ? Score[Team] : 0; }
	const TArray<int32>& GetScores() const { return Score; }
	bool IsAlive(int32 Seat) const { return Hp.Contains(Seat) && Hp.FindChecked(Seat) > 0.f; }
	float GetHp(int32 Seat) const { return Hp.Contains(Seat) ? Hp.FindChecked(Seat) : 0.f; }
	int32 TeamOf(int32 Seat) const { return SeatTeam.Contains(Seat) ? SeatTeam.FindChecked(Seat) : INDEX_NONE; }
	bool IsParticipant(int32 Seat) const { return SeatTeam.Contains(Seat); }
	/** 某队存活人数 */
	int32 GetAliveCount(int32 Team) const;
	/** 某队总血量（硬超时判定用） */
	float GetTeamTotalHp(int32 Team) const;
	const FMGC_ShooterConfig& GetConfig() const { return Config; }

private:
	void SetPhase(EMGC_ShooterPhase NewPhase);
	void StartRound();
	void ResetHp();
	void CheckRoundEnd();
	void ResolveTimeout();
	void EndRound(int32 WinnerTeam);
	void ApplyRingDamage(float DeltaTime);
	int32 CountTeamHeavy(int32 Team, int32 ExceptSeat) const;

	FMGC_ShooterConfig Config;
	TMap<FName, FMGC_ShooterWeaponStats> Catalog;
	TMap<int32, int32> SeatTeam;
	TMap<int32, float> Hp;
	TMap<int32, FName> Loadouts;
	TSet<int32> OutsideRing;
	TArray<int32> Score;
	FRandomStream Rng;

	bool bDeferRoundEndCheck = false;

	float Time = 0.f;
	float PhaseStart = 0.f;
	int32 Round = 0;
	EMGC_ShooterPhase Phase = EMGC_ShooterPhase::Loadout;
};
