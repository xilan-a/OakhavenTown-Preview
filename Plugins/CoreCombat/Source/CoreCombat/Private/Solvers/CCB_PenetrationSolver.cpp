// Copyright Epic Games, Inc. All Rights Reserved.

#include "Solvers/CCB_PenetrationSolver.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Math/RandomStream.h"

float FCCB_PenetrationSolver::CalculateGrazingAngleDeg(const FVector& InDirection, const FVector& SurfaceNormal)
{
	const FVector SafeDir = InDirection.GetSafeNormal();
	const FVector SafeNorm = SurfaceNormal.GetSafeNormal();

	// Angle with surface normal: DotProduct = -cos(theta_impact)
	const float CosImpact = FMath::Clamp(FMath::Abs(FVector::DotProduct(SafeDir, SafeNorm)), 0.0f, 1.0f);
	const float AngleFromNormalRad = FMath::Acos(CosImpact);

	// Grazing angle is angle between trajectory and surface plane: 90 deg - AngleFromNormal
	const float GrazingRad = (HALF_PI - AngleFromNormalRad);
	return FMath::Clamp(FMath::RadiansToDegrees(GrazingRad), 0.0f, 90.0f);
}

bool FCCB_PenetrationSolver::TryCalculateRicochetDirection(
	const FVector& InDirection,
	const FVector& SurfaceNormal,
	int32 Seed,
	int32 BounceIndex,
	FVector& OutDirection)
{
	OutDirection = FVector::ZeroVector;
	if (!UCCB_DeveloperSettings::GetActiveConfig().BallisticsAndPenetration.bEnableRicochet) return false;
	if (InDirection.IsNearlyZero() || SurfaceNormal.IsNearlyZero()) return false;

	const FVector SafeDir = InDirection.GetSafeNormal();
	const FVector SafeNorm = SurfaceNormal.GetSafeNormal();

	// Incoming projectile must travel into the surface (Dot(D, N) < 0)
	const float DotIn = FVector::DotProduct(SafeDir, SafeNorm);
	if (DotIn >= 0.0f) return false;

	// Pure reflection vector: R = D - 2*(D.N)*N
	const FVector PureReflection = (SafeDir - 2.0f * DotIn * SafeNorm).GetSafeNormal();
	if (PureReflection.IsNearlyZero()) return false;

	// Unsigned hash seed avoids signed integer overflow UB (DATA-22)
	const uint32 CombinedSeed = HashCombineFast(static_cast<uint32>(Seed), static_cast<uint32>(BounceIndex) * 2654435761u);
	FRandomStream Rng(static_cast<int32>(CombinedSeed));
	const float PerturbPitch = Rng.FRandRange(-1.5f, 1.5f);
	const float PerturbYaw = Rng.FRandRange(-1.5f, 1.5f);

	FRotator Rot = PureReflection.Rotation();
	Rot.Pitch = FMath::Clamp(Rot.Pitch + PerturbPitch, -89.0f, 89.0f);
	Rot.Yaw += PerturbYaw;

	FVector Perturbed = Rot.Vector().GetSafeNormal();
	// Ensure the ricochet always points safely away from the surface
	if (FVector::DotProduct(Perturbed, SafeNorm) < 0.05f)
	{
		Perturbed = PureReflection;
		if (FVector::DotProduct(Perturbed, SafeNorm) < 0.05f)
		{
			Perturbed = (PureReflection + SafeNorm * 0.06f).GetSafeNormal();
		}
	}

	OutDirection = Perturbed;
	return true;
}

FVector FCCB_PenetrationSolver::CalculateRicochetDirection(
	const FVector& InDirection,
	const FVector& SurfaceNormal,
	int32 Seed,
	int32 BounceIndex)
{
	FVector OutDir = FVector::ZeroVector;
	TryCalculateRicochetDirection(InDirection, SurfaceNormal, Seed, BounceIndex, OutDir);
	return OutDir;
}

bool FCCB_PenetrationSolver::EvaluateMaterialPenetration(
	const FCCB_BallisticMaterialEntry& MatEntry,
	float PhysicalThicknessCm,
	float& InOutRemainingPowerCm,
	float& InOutCumulativeDamageMultiplier,
	float& OutEffectiveThicknessCm)
{
	const FCCB_BallisticsAndPenetrationFeatureConfig& BalCfg = UCCB_DeveloperSettings::GetActiveConfig().BallisticsAndPenetration;
	if (!BalCfg.bEnablePenetration || !MatEntry.bCanPenetrate) return false;

	const float PowerScale = FMath::Max(BalCfg.GlobalPenetrationPowerScale, 0.0f);
	if (PowerScale <= 0.0f) return false;

	const float Thickness = (PhysicalThicknessCm > 0.1f) ? PhysicalThicknessCm : MatEntry.DefaultThicknessCm;
	OutEffectiveThicknessCm = (Thickness * FMath::Max(MatEntry.PenetrationResistance, 0.1f)) / PowerScale;

	// Insufficient penetration capability
	if (InOutRemainingPowerCm < OutEffectiveThicknessCm) return false;

	// Consume penetration power
	InOutRemainingPowerCm = FMath::Max(0.0f, InOutRemainingPowerCm - OutEffectiveThicknessCm);

	// Calculate and apply fractional damage loss
	const float DamageLossFactor = Thickness * FMath::Clamp(MatEntry.DamageLossPerCm, 0.0f, 1.0f);
	const float RetentionFactor = FMath::Clamp(1.0f - DamageLossFactor, 0.05f, 1.0f);
	InOutCumulativeDamageMultiplier = FMath::Max(0.0f, InOutCumulativeDamageMultiplier * RetentionFactor);

	return true;
}
