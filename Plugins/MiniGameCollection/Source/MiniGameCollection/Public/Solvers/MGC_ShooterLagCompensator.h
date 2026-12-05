// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Containers/Map.h"
#include "Types/MGC_ShooterTypes.h"

/** 战斗者的位置快照（服务器每帧记录一次） */
struct MINIGAMECOLLECTION_API FMGC_ShooterSnapshot
{
	float Time = 0.f;
	FVector Location = FVector::ZeroVector;
	float CapsuleRadius = 42.f;
	float CapsuleHalfHeight = 96.f;
};

/** 一次回溯弹道命中的结果 */
struct MINIGAMECOLLECTION_API FMGC_ShooterRewindHit
{
	int32 Seat = INDEX_NONE;
	/** 沿射线距离（厘米） */
	float Distance = 0.f;
	FVector Point = FVector::ZeroVector;
	EMGC_ShooterHitZone Zone = EMGC_ShooterHitZone::Body;
};

/**
 * 延迟补偿（纯 C++，零场景依赖，可单测）。
 *
 * 与文档 LagCompensator 的差异：不做"临时搬动场景对象再射线"，而是保留每席位的位置
 * 历史帧，用纯数学（射线 vs 回溯时刻的胶囊体/头部球）直接求交——
 * 好处是无需同步物理、无场景竞态、天然可单元测试。
 *
 * 世界墙体由适配层用真实射线检测（墙壁不需要回溯，它们不动），
 * 两者的最近命中即为最终弹着。
 */
class MINIGAMECOLLECTION_API FMGC_ShooterLagCompensator
{
public:
	/** @param RetainSeconds 历史保留时长；@param MaxRewindSeconds 回溯上限（防高延迟"透视击杀"） */
	explicit FMGC_ShooterLagCompensator(float RetainSeconds = 1.f, float HeadRadiusCm = 18.f, float MaxRewindSeconds = 0.25f);

	/** 服务器每帧记录战斗者快照（自动清理过期历史） */
	void Record(int32 Seat, float Now, const FVector& Location, float CapsuleRadius, float CapsuleHalfHeight);

	/**
	 * 回溯弹道：把射线与"RewindSeconds 之前"各席位碰撞体求交，取最近命中。
	 * @param ExceptSeat 射手自己
	 * @param TargetTime 服务器当前时间（用于换算回溯目标时刻）
	 */
	bool RewindTrace(const FVector& Origin, const FVector& Dir, float MaxRange, float TargetTime, float RewindSeconds, int32 ExceptSeat, FMGC_ShooterRewindHit& OutHit) const;

	/** 移除某席位的历史（淘汰/离场时调用，避免击中死人） */
	void Forget(int32 Seat) { History.Remove(Seat); }
	void Empty() { History.Empty(); }

	// ---------- 纯几何（可单测） ----------

	/** 射线 vs 竖直胶囊体（Location 为中心，半高 HalfHeight，半径 Radius）；命中返回沿射线距离 */
	static bool RayIntersectCapsule(const FVector& Origin, const FVector& Dir, const FVector& Location, float HalfHeight, float Radius, float& OutDistance);

	/** 射线 vs 球 */
	static bool RayIntersectSphere(const FVector& Origin, const FVector& Dir, const FVector& Center, float Radius, float& OutDistance);

private:
	bool InterpolateAt(int32 Seat, float TargetSnapshotTime, FMGC_ShooterSnapshot& Out) const;

	TMap<int32, TArray<FMGC_ShooterSnapshot>> History;
	float RetainSeconds = 1.f;
	float HeadRadiusCm = 18.f;
	float MaxRewindSeconds = 0.25f;
};
