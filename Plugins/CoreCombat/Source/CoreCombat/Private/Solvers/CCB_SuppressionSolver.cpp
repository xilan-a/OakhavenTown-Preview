// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_SuppressionSolver.h"
#include "Settings/CCB_DeveloperSettings.h"

float UCCB_SuppressionSolver::ComputePointToSegmentDistance(
	const FVector& Point,
	const FVector& SegmentStart,
	const FVector& SegmentEnd)
{
	return FMath::PointDistToSegment(Point, SegmentStart, SegmentEnd);
}

float UCCB_SuppressionSolver::ComputeSuppressionIntensity(
	float ClosestDistance,
	const FCCB_SuppressionConfig& Config)
{
	const FCCB_TacticalMechanicsFeatureConfig& TacCfg = UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics;
	if (!TacCfg.bEnableSuppression) return 0.0f;
	if (ClosestDistance < 0.0f) return 0.0f;
	if (ClosestDistance >= Config.NearMissRadius) return 0.0f;
	if (Config.NearMissRadius <= 0.0f) return 0.0f;

	const float NormalizedDistance = ClosestDistance / Config.NearMissRadius;
	const float BaseFactor = 1.0f - FMath::Clamp(NormalizedDistance, 0.0f, 1.0f);
	const float Exponent = FMath::Max(0.1f, Config.FalloffExponent);
	const float Intensity = FMath::Pow(BaseFactor, Exponent) * Config.WeaponSuppressionScale * FMath::Max(TacCfg.GlobalSuppressionScale, 0.0f);

	return FMath::Clamp(Intensity, 0.0f, Config.MaxSuppressionAccumulation);
}

bool UCCB_SuppressionSolver::CheckNearMiss(
	const FVector& TargetHeadLocation,
	const FVector& BulletStart,
	const FVector& BulletEnd,
	const FCCB_SuppressionConfig& Config,
	FCCB_SuppressionEvent& OutEvent)
{
	const float ClosestDistance = ComputePointToSegmentDistance(TargetHeadLocation, BulletStart, BulletEnd);
	if (ClosestDistance > Config.NearMissRadius) return false;

	const float Intensity = ComputeSuppressionIntensity(ClosestDistance, Config);
	if (Intensity <= 0.001f) return false;

	OutEvent.BulletTraceStart = BulletStart;
	OutEvent.BulletTraceEnd = BulletEnd;
	OutEvent.ClosestDistanceToHead = ClosestDistance;
	OutEvent.CalculatedIntensity = Intensity;
	return true;
}

FCCB_SuppressionConfig UCCB_SuppressionSolver::MakeDefaultSuppressionConfig()
{
	FCCB_SuppressionConfig Config;
	Config.NearMissRadius = 150.0f;
	Config.FalloffExponent = 1.5f;
	Config.WeaponSuppressionScale = 1.0f;
	Config.MaxSuppressionAccumulation = 1.0f;
	return Config;
}
