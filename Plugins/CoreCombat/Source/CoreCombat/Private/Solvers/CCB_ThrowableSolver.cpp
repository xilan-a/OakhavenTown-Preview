// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_ThrowableSolver.h"

FVector UCCB_ThrowableSolver::ComputeLaunchVelocity(
	const FVector& AimDirection,
	ECCB_ThrowMode ThrowMode,
	const UCCB_ThrowableDefinition* Def,
	const FVector& ThrowerVelocity)
{
	if (!Def) return AimDirection * 1000.0f;

	float BaseSpeed = Def->OverhandSpeed;
	if (ThrowMode == ECCB_ThrowMode::Underhand) BaseSpeed = Def->UnderhandSpeed;
	else if (ThrowMode == ECCB_ThrowMode::Drop) BaseSpeed = Def->DropSpeed;

	const FVector NormalizedAim = AimDirection.GetSafeNormal();
	const FVector InheritedVel = ThrowerVelocity * FMath::Clamp(Def->VelocityInheritanceScale, 0.0f, 1.0f);

	return (NormalizedAim * BaseSpeed) + InheritedVel;
}

float UCCB_ThrowableSolver::ComputeRemainingFuse(
	const UCCB_ThrowableDefinition* Def,
	float CookDurationSeconds)
{
	if (!Def) return 0.0f;
	const float BaseFuse = FMath::Max(0.0f, Def->FuseTimeSeconds);
	if (!Def->bAllowCooking) return BaseFuse;

	const float ClampedCook = FMath::Max(0.0f, CookDurationSeconds);
	if (Def->bExplodeInHandOnCookingTimeout)
	{
		if (Def->MaxCookingTimeSeconds > 0.0f && ClampedCook >= Def->MaxCookingTimeSeconds) return 0.0f;
		return FMath::Max(0.0f, BaseFuse - ClampedCook);
	}

	// bExplodeInHandOnCookingTimeout == false: clamp cook duration so the fuse never expires in hand
	const float MinSafetyFuse = FMath::Min(0.05f, BaseFuse);
	const float SafeMaxCook = (Def->MaxCookingTimeSeconds > 0.0f)
		? FMath::Min(Def->MaxCookingTimeSeconds, FMath::Max(0.0f, BaseFuse - MinSafetyFuse))
		: FMath::Max(0.0f, BaseFuse - MinSafetyFuse);
	const float EffectiveCook = FMath::Min(ClampedCook, SafeMaxCook);
	return FMath::Max(0.0f, BaseFuse - EffectiveCook);
}

void UCCB_ThrowableSolver::PredictThrowArc(
	const FVector& StartLocation,
	const FVector& LaunchVelocity,
	float GravityScale,
	float StepDeltaTime,
	float MaxSimTime,
	TArray<FVector>& OutTrajectoryPoints)
{
	OutTrajectoryPoints.Reset();
	OutTrajectoryPoints.Add(StartLocation);

	const float StepDt = FMath::Clamp(StepDeltaTime, 0.01f, 0.1f);
	const float MaxTime = FMath::Clamp(MaxSimTime, 0.1f, 10.0f);
	const FVector GravityAccel(0.0, 0.0, -980.0 * static_cast<double>(FMath::Max(0.0f, GravityScale)));

	// Exact analytical parabola P(t) = P0 + V0*t + 0.5*g*t^2 (eliminates Euler O(dt) drift)
	const int32 StepCount = FMath::CeilToInt(MaxTime / StepDt);
	OutTrajectoryPoints.Reserve(StepCount + 1);
	for (int32 Step = 1; Step <= StepCount; ++Step)
	{
		const double T = FMath::Min(static_cast<double>(Step) * static_cast<double>(StepDt), static_cast<double>(MaxTime));
		const FVector CurrentPos = StartLocation + LaunchVelocity * T + GravityAccel * (0.5 * T * T);
		OutTrajectoryPoints.Add(CurrentPos);
	}
}
