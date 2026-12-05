// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "Containers/Array.h"
#include "Types/MGC_ShooterTypes.h"

/**
 * 单把枪的运行时状态（纯 C++，可单测；服务器与客户端共用同一份逻辑：
 * 服务器用于权威判定，客户端可用于表现预测）。
 *
 * 关键点（与实现方案一致）：
 * - 射速/弹药/预热完全由本类的 Update 推进，客户端发来的"我开枪了"只是请求
 * - 随机数种子 = Hash(比赛种子, 玩家, 已发射数)，同种子可复现弹着点（回放/预测）
 */
class MINIGAMECOLLECTION_API FMGC_ShooterWeaponInstance
{
public:
	/** 单个弹丸相对瞄准方向的偏移角（度） */
	struct FMGC_PelletAngle
	{
		float YawDeg = 0.f;
		float PitchDeg = 0.f;
	};

	FMGC_ShooterWeaponInstance() = default;
	FMGC_ShooterWeaponInstance(const FMGC_ShooterWeaponStats& InStats, int32 Seed);

	/** 当前散布角（度）：基础 + 连射累积 + 移动附加，开镜乘 AdsSpreadMul */
	float GetCurrentSpread(bool bMoving, bool bAds) const;

	/** 请求换弹（换弹中/满弹/无备弹时忽略）；ReloadNow 为当前比赛时间 */
	void StartReload(float ReloadNow);

	/**
	 * 每帧推进（仅权威端调用）。返回 true 表示本帧开了一枪，
	 * OutPellets 为每个弹丸的锥内偏移角。
	 */
	bool Update(float Now, float DeltaSeconds, const FMGC_ShooterFireCommand& Input, TArray<FMGC_PelletAngle>& OutPellets);

	// ---------- 查询 ----------
	int32 GetMag() const { return Mag; }
	int32 GetReserve() const { return Reserve; }
	bool IsReloading() const { return ReloadEndTime >= 0.f; }
	float GetReloadRemain(float Now) const { return IsReloading() ? FMath::Max(ReloadEndTime - Now, 0.f) : 0.f; }
	/** 预热进度 0..1（无预热恒为 1） */
	float GetSpin() const { return Spin; }
	float GetBloom() const { return Bloom; }
	/** 已发射弹数（弹着点复现的随机序号基准） */
	int32 GetShotCount() const { return ShotCount; }
	const FMGC_ShooterWeaponStats& GetStats() const { return Stats; }

private:
	void RandomInCone(float SpreadDeg, TArray<FMGC_PelletAngle>& Out) const;

	FMGC_ShooterWeaponStats Stats;
	FRandomStream Rng;

	float NextFireTime = 0.f;
	float ReloadEndTime = -1.f;
	float Spin = 1.f;
	float Bloom = 0.f;
	int32 Mag = 0;
	int32 Reserve = 0;
	int32 ShotCount = 0;
};
