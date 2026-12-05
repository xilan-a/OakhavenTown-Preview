// Copyright @Cooker Dev

#include "Solvers/MGC_ShooterWeaponInstance.h"

FMGC_ShooterWeaponInstance::FMGC_ShooterWeaponInstance(const FMGC_ShooterWeaponStats& InStats, int32 Seed)
	: Stats(InStats)
	, Rng(Seed)
{
	Mag = FMath::Max(Stats.MagSize, 0);
	Reserve = FMath::Max(Stats.MagSize, 0) * FMath::Max(Stats.ReserveMags, 0);
	Spin = Stats.SpinUpSeconds <= 0.f ? 1.f : 0.f;
}

float FMGC_ShooterWeaponInstance::GetCurrentSpread(bool bMoving, bool bAds) const
{
	const float Base = Stats.BaseSpreadDeg + Bloom + (bMoving ? Stats.MoveSpreadDeg : 0.f);
	return bAds ? Base * Stats.AdsSpreadMul : Base;
}

void FMGC_ShooterWeaponInstance::StartReload(float ReloadNow)
{
	if (IsReloading() || Mag >= Stats.MagSize || Reserve <= 0) return;
	ReloadEndTime = ReloadNow + FMath::Max(Stats.ReloadSeconds, 0.f);
}

bool FMGC_ShooterWeaponInstance::Update(float Now, float DeltaSeconds, const FMGC_ShooterFireCommand& Input, TArray<FMGC_PelletAngle>& OutPellets)
{
	// 1) 换弹推进
	if (IsReloading() && Now >= ReloadEndTime)
	{
		if (Stats.bReloadPerShell)
		{
			++Mag;
			--Reserve;
			ReloadEndTime = (Mag < Stats.MagSize && Reserve > 0) ? Now + FMath::Max(Stats.ReloadSeconds, 0.f) : -1.f;
		}
		else
		{
			const int32 Take = FMath::Min(Stats.MagSize - Mag, Reserve);
			Mag += Take;
			Reserve -= Take;
			ReloadEndTime = -1.f;
		}
	}

	// 2) 散布恢复、预热推进（预热由服务器权威计时，客户端只做表现）
	Bloom = FMath::Max(0.f, Bloom - Stats.BloomRecoverPerSec * DeltaSeconds);
	if (Stats.SpinUpSeconds <= 0.f)
	{
		Spin = 1.f;
	}
	else if (Input.bTriggerHeld && !IsReloading())
	{
		Spin = FMath::Min(1.f, Spin + DeltaSeconds / FMath::Max(Stats.SpinUpSeconds, 0.01f));
	}
	else
	{
		Spin = FMath::Max(0.f, Spin - DeltaSeconds / (FMath::Max(Stats.SpinUpSeconds, 0.01f) * 0.5f));
	}

	// 3) 开火判定：Semi 看按下沿，Auto 看按住
	const bool bWant = (Stats.FireMode == EMGC_ShooterFireMode::Auto) ? Input.bTriggerHeld : Input.bTriggerDown;
	if (!bWant || Now < NextFireTime || Spin < 1.f) return false;

	// 换弹中：逐发装填允许打断（仍有余弹），整匣装填不允许
	if (IsReloading())
	{
		if (Stats.bReloadPerShell && Mag > 0)
		{
			ReloadEndTime = -1.f;
		}
		else
		{
			return false;
		}
	}

	if (Mag <= 0)
	{
		StartReload(Now);
		return false;
	}

	--Mag;
	NextFireTime = Now + Stats.GetCycleTime();

	// 散布：移动位由服务器以 Pawn 实际速度写入（不信任客户端），开镜位来自客户端意图
	const float Spread = GetCurrentSpread(Input.bMoving, Input.bAds);
	RandomInCone(Spread, OutPellets);

	Bloom = FMath::Min(Stats.MaxBloomDeg, Bloom + Stats.BloomPerShotDeg);
	++ShotCount;
	if (Mag == 0)
	{
		StartReload(Now);
	}
	return true;
}

void FMGC_ShooterWeaponInstance::RandomInCone(float SpreadDeg, TArray<FMGC_PelletAngle>& Out) const
{
	Out.Reset();
	for (int32 i = 0; i < FMath::Max(Stats.Pellets, 1); ++i)
	{
		// 均匀分布在圆盘内：sqrt 抽样半径，避免向心聚簇
		const float Angle = Rng.FRand() * 2.f * PI;
		const float Rad = FMath::Sqrt(Rng.FRand()) * SpreadDeg;
		FMGC_PelletAngle Pellet;
		Pellet.YawDeg = FMath::Cos(Angle) * Rad;
		Pellet.PitchDeg = FMath::Sin(Angle) * Rad;
		Out.Add(Pellet);
	}
}
