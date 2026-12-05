// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Delegates/Delegate.h"
#include "Math/RandomStream.h"
#include "Types/MGC_PHTypes.h"

/**
 * 《物品躲猫猫》规则层（纯 C++，零引擎对象依赖，可单测/无头模拟）。
 *
 * 与《地板消失》《射击对决》同一设计核心：
 * - Tick 与输入接口（ApplyPropDamage/ApplyHunterPenalty/UpdatePropMaxHp/KillSeat）分离：
 *   联网时仅服务器调用 Tick 与输入，客户端订阅事件做表现
 * - 队伍/血量/阶段/口哨/胜负全部在规则层；变形的射线/距离/网格校验由表现层调用方完成，
 *   规则层只接收结论（变身 = UpdatePropMaxHp 换血量上限）
 * - 事件为 C++ 多播，GameState 负责桥接复制
 *
 * 流程：Hiding（伪装者选物件变身）→ Hunting（猎人搜猎；每 WhistleIntervalSeconds 全场口哨
 * 强制暴露一次存活伪装者，猎人误射自扣血）→ 结束：
 * - 存活伪装者 == 0 → 猎人胜
 * - 存活猎人   == 0 → 伪装者胜
 * - 猎杀期倒计时归零 → 伪装者胜（躲满即赢）
 */
class MINIGAMECOLLECTION_API FMGC_PHRules
{
public:
	// ---------- 事件（表现层与网络层订阅） ----------

	/** 阶段变化 */
	DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnPHPhaseChanged, EMGC_PHPhase);
	/** 席位死亡：VictimSeat, KillerSeat（INDEX_NONE=环境（断线等 KillSeat）；误射自伤致死时 KillerSeat=自身席位） */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FMGC_OnPHSeatKilled, int32, int32);
	/** 口哨：参数为触发时刻的存活伪装者席位列表（升序，全场强制暴露） */
	DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnPHWhistleTriggered, const TArray<int32>&);
	/** 结束：胜方 + 排名分组（[0]=胜方阵营全体席位，[1]=负方阵营全体席位，组内升序） */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FMGC_OnPHFinished, EMGC_PHWinner, const TArray<TArray<int32>>&);

	FMGC_OnPHPhaseChanged OnPhaseChanged;
	FMGC_OnPHSeatKilled OnSeatKilled;
	FMGC_OnPHWhistleTriggered OnWhistleTriggered;
	FMGC_OnPHFinished OnFinished;

	/**
	 * @param InConfig   规则配置
	 * @param SeatToTeam 席位 → 队伍号（0=伪装者 1=猎人，见 EMGC_PHTeam）
	 * @param Seed       随机种子（复现/回放保留位；当前规则层无随机决策）
	 */
	FMGC_PHRules(const FMGC_PHConfig& InConfig, const TMap<int32, int32>& SeatToTeam, int32 Seed);

	// ---------- 主循环：仅服务器每帧调用 ----------

	/**
	 * Hiding 倒计时 → Hunting；Hunting 期间按周期广播口哨（恰好落在猎杀期终点的那次不吹，
	 * 该时刻比赛已结束）；Hunting 倒计时归零 → 伪装者胜终局。结束后时间冻结。
	 */
	void Tick(float DeltaTime);

	// ---------- 输入 ----------

	/**
	 * 猎人命中伪装者（服务器裁决入口）。守卫：比赛未结束、Victim 存活且属伪装者队、
	 * Attacker 属猎人队、Damage>0。躲藏期同样生效（躲藏期被找到照样扣血）。
	 * 致死广播 OnSeatKilled 并 CheckWin。返回是否生效。
	 */
	bool ApplyPropDamage(int32 VictimSeat, int32 AttackerSeat, float Damage);

	/**
	 * 猎人误射惩罚：该席位须为存活 Hunter，扣自身血。致死广播 OnSeatKilled（KillerSeat=自身）
	 * 并 CheckWin。返回是否生效。
	 */
	bool ApplyHunterPenalty(int32 HunterSeat, float PenaltyHp);

	/**
	 * 变身换体积血量：NewMaxHp 先 Clamp(MinPropHp, MaxPropHp)，按当前血量百分比折算保持
	 * （Hp = NewMaxHp * (Hp / OldMaxHp)）。仅存活伪装者生效。返回是否生效。
	 */
	bool UpdatePropMaxHp(int32 Seat, float NewMaxHp);

	/** 环境淘汰（断线等）：直接置 0 血走死亡链（OnSeatKilled 的 KillerSeat=INDEX_NONE）；幂等 */
	void KillSeat(int32 Seat);

	/** 胜负判定（幂等）：存活伪装者==0 → 猎人胜；存活猎人==0 → 伪装者胜 */
	void CheckWin();

	// ---------- 纯函数 ----------

	/** 物件体积 → 变身血量上限：[VolumeMinCm3, VolumeMaxCm3] 线性映射到 [MinPropHp, MaxPropHp]，两端夹紧 */
	static float VolumeToMaxHp(float VolumeCm3, const FMGC_PHConfig& Config);

	// ---------- 查询 ----------

	EMGC_PHPhase GetPhase() const { return Phase; }
	float GetTime() const { return Time; }
	/** 当前阶段剩余秒数（Finished 恒为 0） */
	float GetPhaseTimeRemaining() const;
	EMGC_PHWinner GetWinner() const { return Winner; }
	bool IsAlive(int32 Seat) const { return Hp.Contains(Seat) && Hp.FindChecked(Seat) > 0.f; }
	float GetHp(int32 Seat) const { return Hp.Contains(Seat) ? Hp.FindChecked(Seat) : 0.f; }
	float GetMaxHp(int32 Seat) const { return MaxHp.Contains(Seat) ? MaxHp.FindChecked(Seat) : 0.f; }
	/** 席位 → 队伍号；未知席位返回 INDEX_NONE（沿用 Shooter 惯例：未知席位不属于任何队伍，全部输入路径自然拒绝） */
	int32 TeamOf(int32 Seat) const { return SeatTeam.Contains(Seat) ? SeatTeam.FindChecked(Seat) : INDEX_NONE; }
	bool IsParticipant(int32 Seat) const { return SeatTeam.Contains(Seat); }
	int32 GetAliveProps() const { return GetAliveCount(TeamProp); }
	int32 GetAliveHunters() const { return GetAliveCount(TeamHunter); }
	const TMap<int32, int32>& GetSeatTeams() const { return SeatTeam; }

private:
	void SetPhase(EMGC_PHPhase NewPhase);
	void Finish();
	int32 GetAliveCount(int32 Team) const;
	TArray<int32> CollectAliveProps() const;
	TArray<int32> CollectTeamSeats(int32 Team) const;

	// TeamId 约定（与 EMGC_PHTeam 一致）：0=伪装者 1=猎人
	static constexpr int32 TeamProp = 0;
	static constexpr int32 TeamHunter = 1;

	FMGC_PHConfig Config;
	TMap<int32, int32> SeatTeam;
	TMap<int32, float> Hp;
	TMap<int32, float> MaxHp;
	FRandomStream Rng;

	float Time = 0.f;
	float PhaseStart = 0.f;
	/** 下一个口哨点（进入 Hunting 时置为 Time + WhistleIntervalSeconds，触发后滚动一个周期） */
	float NextWhistleTime = 0.f;
	EMGC_PHPhase Phase = EMGC_PHPhase::Hiding;
	EMGC_PHWinner Winner = EMGC_PHWinner::None;
};
