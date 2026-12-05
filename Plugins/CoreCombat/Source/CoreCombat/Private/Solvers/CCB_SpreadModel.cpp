// Copyright Epic Games, Inc. All Rights Reserved.

#include "Solvers/CCB_SpreadModel.h"
#include "Settings/CCB_DeveloperSettings.h"

float FCCB_SpreadModel::ComputeEffectiveSpreadHalfAngle(
	const FCCB_SpreadModelConfiguration& Config,
	const FCCB_SpreadState& State,
	int32 ShotIndex)
{
	const FCCB_SpreadAndRecoilFeatureConfig& SpreadCfg = UCCB_DeveloperSettings::GetActiveConfig().SpreadAndRecoil;
	if (!SpreadCfg.bEnableWeaponSpread) return 0.0f;
	float Convergence = FMath::Clamp(State.AimProgress, 0.0f, 1.0f);
	if (Config.AdsConvergenceCurve)
	{
		Convergence = FMath::Clamp(Config.AdsConvergenceCurve->GetFloatValue(Convergence), 0.0f, 1.0f);
	}
	else
	{
		Convergence = FMath::SmoothStep(0.0f, 1.0f, Convergence);
	}

	const float BaseSpread = FMath::Lerp(Config.BaseHipSpreadDegrees, Config.BaseAimedSpreadDegrees, Convergence);

	float StanceMult = 1.0f;
	if (State.bIsCrouched)
	{
		StanceMult *= FMath::Max(Config.CrouchMultiplier, 0.0f);
	}
	if (State.bIsMoving)
	{
		StanceMult *= FMath::Max(Config.MovementMultiplier, 0.0f);
	}
	if (State.bIsInAir)
	{
		StanceMult *= FMath::Max(Config.InAirMultiplier, 0.0f);
	}
	else if (State.bIsLanding)
	{
		StanceMult *= FMath::Max(Config.LandingMultiplier, 0.0f);
	}

	const float EffectiveBloom = SpreadCfg.bEnableSpreadBloom ? (State.CurrentBloomDegrees * (1.0f - Convergence * 0.5f)) : 0.0f;
	float EffectiveSpread = BaseSpread * StanceMult + EffectiveBloom;
	if (ShotIndex == 0)
	{
		EffectiveSpread *= FMath::Max(Config.FirstShotSpreadMultiplier, 0.0f);
	}
	EffectiveSpread *= FMath::Max(SpreadCfg.GlobalSpreadScale, 0.0f);

	return FMath::Clamp(EffectiveSpread, 0.0f, 89.0f);
}

void FCCB_SpreadModel::StepSpreadRecovery(
	FCCB_SpreadState& InOutState,
	float DeltaTime,
	const FCCB_SpreadModelConfiguration& Config)
{
	if (DeltaTime <= 0.0f) return;
	InOutState.SecondsSinceLastShot += DeltaTime;
	if (InOutState.SecondsSinceLastShot > Config.RecoveryDelaySeconds)
	{
		const float ElapsedActiveRecovery = InOutState.SecondsSinceLastShot - Config.RecoveryDelaySeconds;
		const float StepRecoveryTime = FMath::Min(DeltaTime, ElapsedActiveRecovery);
		const float RecoveryAmount = StepRecoveryTime * FMath::Max(Config.RecoveryRateDegreesPerSecond, 0.0f);
		InOutState.CurrentBloomDegrees = FMath::Max(InOutState.CurrentBloomDegrees - RecoveryAmount, 0.0f);
	}
}

void FCCB_SpreadModel::AddSpreadBloom(
	FCCB_SpreadState& InOutState,
	const FCCB_SpreadModelConfiguration& Config)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().SpreadAndRecoil.bEnableSpreadBloom)
	{
		InOutState.CurrentBloomDegrees = 0.0f;
		InOutState.SecondsSinceLastShot = 0.0f;
		return;
	}
	InOutState.CurrentBloomDegrees = FMath::Clamp(
		InOutState.CurrentBloomDegrees + FMath::Max(Config.BloomPerShotDegrees, 0.0f),
		0.0f,
		FMath::Max(Config.MaxBloomDegrees, 0.0f));
	InOutState.SecondsSinceLastShot = 0.0f;
}

FVector2D FCCB_SpreadModel::Compute2DSpreadOffset(
	float SpreadHalfAngleDegrees,
	uint32 Seed,
	int32 ShotIndex)
{
	if (SpreadHalfAngleDegrees <= UE_KINDA_SMALL_NUMBER) return FVector2D::ZeroVector;

	uint32 CombinedSeed = HashCombine(Seed, ::GetTypeHash(ShotIndex));
	CombinedSeed = HashCombine(CombinedSeed, 0x85EBCA6Bu);
	FRandomStream Stream(CombinedSeed);

	const float U1 = Stream.FRand();
	const float U2 = Stream.FRand();
	const float R = FMath::Sqrt(U1);
	const float Theta = U2 * 2.0f * UE_PI;

	const float DiskX = R * FMath::Cos(Theta);
	const float DiskY = R * FMath::Sin(Theta);

	return FVector2D(DiskX * SpreadHalfAngleDegrees, DiskY * SpreadHalfAngleDegrees);
}

FVector FCCB_SpreadModel::ComputeSpreadDirection(
	const FVector& BaseDirection,
	float SpreadHalfAngleDegrees,
	uint32 Seed,
	int32 ShotIndex)
{
	if (BaseDirection.IsNearlyZero()) return FVector::ForwardVector;
	const FVector NormalBase = BaseDirection.GetSafeNormal();
	if (SpreadHalfAngleDegrees <= UE_KINDA_SMALL_NUMBER) return NormalBase;

	uint32 CombinedSeed = HashCombine(Seed, ::GetTypeHash(ShotIndex));
	CombinedSeed = HashCombine(CombinedSeed, 0x85EBCA6Bu);
	FRandomStream Stream(CombinedSeed);

	const float U1 = Stream.FRand();
	const float U2 = Stream.FRand();
	const float R = FMath::Sqrt(U1);
	const float Theta = U2 * 2.0f * UE_PI;

	// UE left-handed basis: Forward=(1,0,0), Up=(0,0,1) => Right=Cross(Up, Forward)=(0,1,0), TrueUp=Cross(Forward, Right)=(0,0,1)
	const FVector Up = (FMath::Abs(NormalBase.Z) < 0.999f) ? FVector(0.0f, 0.0f, 1.0f) : FVector(1.0f, 0.0f, 0.0f);
	const FVector Right = FVector::CrossProduct(Up, NormalBase).GetSafeNormal();
	const FVector TrueUp = FVector::CrossProduct(NormalBase, Right).GetSafeNormal();

	const float MaxRad = FMath::DegreesToRadians(FMath::Clamp(SpreadHalfAngleDegrees, 0.0f, 89.9f));
	const float ConeRad = MaxRad * R;
	const float SinCone = FMath::Sin(ConeRad);
	const float CosCone = FMath::Cos(ConeRad);
	const FVector OffsetVec = (Right * FMath::Cos(Theta) + TrueUp * FMath::Sin(Theta)) * SinCone;

	return (NormalBase * CosCone + OffsetVec).GetSafeNormal();
}

FCCB_SpreadResult FCCB_SpreadModel::EvaluateSpread(
	const FCCB_SpreadModelConfiguration& Config,
	const FCCB_SpreadState& State,
	const FVector& BaseDirection,
	uint32 Seed,
	int32 ShotIndex)
{
	FCCB_SpreadResult Result;
	Result.EffectiveSpreadHalfAngleDegrees = ComputeEffectiveSpreadHalfAngle(Config, State, ShotIndex);
	Result.Direction = ComputeSpreadDirection(BaseDirection, Result.EffectiveSpreadHalfAngleDegrees, Seed, ShotIndex);
	Result.DiscOffsetDegrees = Compute2DSpreadOffset(Result.EffectiveSpreadHalfAngleDegrees, Seed, ShotIndex);
	return Result;
}
