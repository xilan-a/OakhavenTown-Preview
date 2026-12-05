// Copyright @Cooker Dev

#pragma once

#include "Containers/Set.h"
#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "Math/RandomStream.h"
#include "Types/MGC_FloorTypes.h"

/**
 * 《地板消失》规则层（纯 C++，零引擎对象依赖，可单测/跑 Bot/在服务端驱动）。
 *
 * 设计核心（与实现方案文档一致）：
 * - 不存储"当前状态"，只存储"被触发的时间点"，状态由当前比赛时间推导
 * - Tick 与输入接口（ReportStep/ReportFell）分离：联网时仅服务器调用 Tick 与输入，
 *   客户端订阅事件做表现；事件携带绝对比赛时间，各端推导一致
 * - 同一帧多人淘汰归入同一名次组，天然处理并列
 *
 * 时间轴：比赛时间（秒），从规则层构造起累计；联网时由服务器时间驱动。
 */
class MINIGAMECOLLECTION_API FMGC_FloorRules
{
public:
	// ---------- 事件（表现层与未来网络层订阅；均为 C++ 多播，GameState 负责桥接复制） ----------

	/** 地砖被触发：TileId, TriggerTime（绝对比赛时间）, Delay */
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FMGC_OnFloorTileTriggered, int32, float, float);
	/** 玩家淘汰：PlayerId, Time */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FMGC_OnFloorPlayerEliminated, int32, float);
	/** 阶段变化 */
	DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnFloorPhaseChanged, EMGC_FloorPhase);
	/** 结束：排名分组，[0] 为第一名（可并列），组内为 PlayerId；淘汰越晚名次越靠前 */
	DECLARE_MULTICAST_DELEGATE_OneParam(FMGC_OnFloorFinished, const TArray<TArray<int32>>&);

	FMGC_OnFloorTileTriggered OnTileTriggered;
	FMGC_OnFloorPlayerEliminated OnPlayerEliminated;
	FMGC_OnFloorPhaseChanged OnPhaseChanged;
	FMGC_OnFloorFinished OnFinished;

	/**
	 * @param InConfig   规则配置
	 * @param TileCount  地砖总数（表现层按同一次建场地得到相同 TileId 布局）
	 * @param PlayerIds  参赛玩家标识（实践上用 MGC 席位号 SeatIndex）
	 * @param Seed       随机种子（猝死模式选砖；固定种子即可复现/回放）
	 */
	FMGC_FloorRules(const FMGC_FloorConfig& InConfig, int32 TileCount, const TArray<int32>& PlayerIds, int32 Seed);

	// ---------- 主循环：仅服务器/房主每帧调用 ----------

	void Tick(float DeltaTime);

	// ---------- 输入 ----------

	/** 玩家踩到地砖；返回是否接受（阶段/存活/有效性/未触发/宽限期校验全部通过才触发） */
	bool ReportStep(int32 PlayerId, int32 TileId);

	/** 单个玩家掉落 */
	void ReportFell(int32 PlayerId);

	/** 同一帧多人掉落：归入同一名次组（并列） */
	void ReportFellMany(const TArray<int32>& PlayerIds);

	// ---------- 查询 ----------

	EMGC_FloorPhase GetPhase() const { return Phase; }
	float GetTime() const { return Time; }
	int32 GetAliveCount() const { return Alive.Num(); }
	bool IsAlive(int32 PlayerId) const { return Alive.Contains(PlayerId); }
	int32 GetTileCount() const { return Tiles.Num(); }
	EMGC_TileState GetTileState(int32 TileId) const;
	const FMGC_FloorConfig& GetConfig() const { return Config; }
	/** 已触发地砖数量（联网时用于校验同步完整性） */
	int32 GetTriggeredCount() const;

private:
	void TriggerTile(int32 TileId);
	void TickSuddenDeath();
	void EliminateGroup(const TArray<int32>& Group);
	void Finish();
	void SetPhase(EMGC_FloorPhase NewPhase);

	FMGC_FloorConfig Config;
	TArray<FMGC_TileTimeline> Tiles;
	TSet<int32> Alive;
	TArray<TArray<int32>> EliminationOrder;
	int32 TotalPlayers = 0;
	FRandomStream Rng;

	float Time = 0.f;
	float PhaseStart = 0.f;
	float LastSuddenDeath = 0.f;
	EMGC_FloorPhase Phase = EMGC_FloorPhase::Countdown;
};
