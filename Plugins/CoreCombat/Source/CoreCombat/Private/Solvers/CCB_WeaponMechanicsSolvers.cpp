// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_WeaponMechanicsSolvers.h"
#include "Settings/CCB_DeveloperSettings.h"

bool UCCB_WeaponMechanicsSolvers::StepHeat(
	FCCB_WeaponHeatState& InOutState,
	const FCCB_WeaponHeatConfig& Config,
	bool bFiredThisStep,
	float DeltaTime)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableWeaponOverheat)
	{
		InOutState.bIsOverheated = false;
		InOutState.CurrentHeat = 0.0f;
		InOutState.LockoutRemainingSeconds = 0.0f;
		return true;
	}

	if (!FMath::IsFinite(DeltaTime) || DeltaTime < 0.0f) return !InOutState.bIsOverheated;

	if (InOutState.bIsOverheated)
	{
		// 热量必须恰好在锁定窗口结束时排空；即使 CoolingRatePerSecond == 0，倒计时归零也必须解除过热锁定
		const float TimeLeft = FMath::Max(InOutState.LockoutRemainingSeconds, 0.0f);
		const float MinRateToDrain = TimeLeft > KINDA_SMALL_NUMBER
			? InOutState.CurrentHeat / TimeLeft
			: Config.CoolingRatePerSecond;
		const float CoolRate = FMath::Max(FMath::Max(Config.CoolingRatePerSecond, 0.0f), MinRateToDrain);
		InOutState.CurrentHeat = FMath::Max(0.0f, InOutState.CurrentHeat - CoolRate * DeltaTime);
		InOutState.LockoutRemainingSeconds = FMath::Max(0.0f, InOutState.LockoutRemainingSeconds - DeltaTime);

		if (InOutState.LockoutRemainingSeconds <= 0.0f)
		{
			InOutState.bIsOverheated = false;
			InOutState.CurrentHeat = 0.0f;
			InOutState.LockoutRemainingSeconds = 0.0f;
		}
		return false;
	}

	if (bFiredThisStep) InOutState.CurrentHeat += Config.HeatPerShot;
	else InOutState.CurrentHeat = FMath::Max(0.0f, InOutState.CurrentHeat - Config.CoolingRatePerSecond * DeltaTime);

	if (InOutState.CurrentHeat >= Config.OverheatThreshold)
	{
		InOutState.bIsOverheated = true;
		InOutState.LockoutRemainingSeconds = Config.OverheatLockoutDurationSeconds;
		return false;
	}

	return true;
}

bool UCCB_WeaponMechanicsSolvers::StepBreath(
	float& InOutBreathRemaining,
	bool bWantsHoldBreath,
	const FCCB_BreathConfig& Config,
	float DeltaTime,
	float& OutSwayMultiplier)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableHoldBreath || !FMath::IsFinite(DeltaTime) || DeltaTime < 0.0f)
	{
		OutSwayMultiplier = 1.0f;
		return false;
	}

	if (bWantsHoldBreath)
	{
		if (InOutBreathRemaining > 0.0f)
		{
			InOutBreathRemaining = FMath::Max(0.0f, InOutBreathRemaining - DeltaTime);
			OutSwayMultiplier = Config.AimSwayReductionMultiplier;
			return true;
		}

		OutSwayMultiplier = 1.0f;
		return false;
	}

	InOutBreathRemaining = FMath::Min(Config.MaxBreathDurationSeconds, InOutBreathRemaining + Config.BreathRegenRate * DeltaTime);
	OutSwayMultiplier = 1.0f;
	return false;
}

float UCCB_WeaponMechanicsSolvers::ComputeChargeRatio(
	float HeldDurationSeconds,
	float MaxChargeDurationSeconds,
	float Exponent)
{
	if (MaxChargeDurationSeconds <= 0.0f) return 1.0f;
	const float ClampedNorm = FMath::Clamp(HeldDurationSeconds / MaxChargeDurationSeconds, 0.0f, 1.0f);
	if (FMath::IsNearlyEqual(Exponent, 1.0f)) return ClampedNorm;
	return FMath::Pow(ClampedNorm, FMath::Max(0.01f, Exponent));
}

bool UCCB_WeaponMechanicsSolvers::CheckDeployFeasibility(
	const FVector& SurfaceNormal,
	float SurfaceHeight)
{
	const float UpDot = FVector::DotProduct(SurfaceNormal.GetSafeNormal(), FVector::UpVector);
	if (UpDot < 0.707f) return false; // 倾角超过 45 度拒绝架枪

	// 掩体架枪高 70~125cm，俯卧架枪高 0~25cm
	if ((SurfaceHeight >= 70.0f && SurfaceHeight <= 125.0f) || (SurfaceHeight >= 0.0f && SurfaceHeight <= 25.0f)) return true;
	return false;
}

bool UCCB_WeaponMechanicsSolvers::IsPointInFlameCone(
	const FVector& ConeOrigin,
	const FVector& ConeForward,
	float ConeHalfAngleDeg,
	float ConeRange,
	const FVector& TargetPoint)
{
	if (!FMath::IsFinite(ConeRange) || ConeRange < 0.0f) return false;
	const FVector SafeForward = ConeForward.GetSafeNormal();
	if (SafeForward.IsNearlyZero()) return false;

	const FVector ToTarget = TargetPoint - ConeOrigin;
	const float Dist = ToTarget.Size();
	if (Dist > ConeRange) return false;
	if (Dist <= KINDA_SMALL_NUMBER) return true;

	const float ClampedHalfAngle = FMath::Clamp(ConeHalfAngleDeg, 0.0f, 180.0f);
	const float Dot = FVector::DotProduct(SafeForward, ToTarget / Dist);
	const float MinCos = FMath::Cos(FMath::DegreesToRadians(ClampedHalfAngle));
	return Dot >= MinCos;
}

int32 UCCB_WeaponMechanicsSolvers::StepAlternatingTrigger(
	int32 CurrentWeaponIndex,
	int32 NumWeapons)
{
	if (NumWeapons <= 1) return 0;
	return (((CurrentWeaponIndex % NumWeapons) + NumWeapons) + 1) % NumWeapons;
}
