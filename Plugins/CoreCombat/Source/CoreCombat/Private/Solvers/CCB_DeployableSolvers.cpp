// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_DeployableSolvers.h"
#include "Settings/CCB_DeveloperSettings.h"

bool UCCB_DeployableSolvers::CheckPlacementValidity(
	const FVector& SurfaceNormal,
	float MaxSlopeDeg)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableDeployables) return false;
	const float SafeMaxSlope = FMath::Clamp(MaxSlopeDeg, 0.0f, 89.0f);
	const float MinCos = FMath::Cos(FMath::DegreesToRadians(SafeMaxSlope));
	const float UpDot = FVector::DotProduct(SurfaceNormal.GetSafeNormal(), FVector::UpVector);
	return UpDot >= MinCos;
}

bool UCCB_DeployableSolvers::CanDeployMore(
	int32 CurrentCount,
	int32 MaxAllowedPerOwner)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableDeployables) return false;
	if (MaxAllowedPerOwner <= 0) return true;
	return CurrentCount < MaxAllowedPerOwner;
}

bool UCCB_DeployableSolvers::CheckProximityTrigger(
	const FVector& MineLocation,
	float TriggerRadius,
	const FVector& TargetLocation,
	uint8 TargetTeam,
	uint8 MineTeam,
	bool bArmed,
	bool bDisabled)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableDeployables) return false;
	if (!bArmed || bDisabled) return false;
	if (!FMath::IsFinite(TriggerRadius) || TriggerRadius < 0.0f) return false;
	if (MineTeam != 255 && TargetTeam == MineTeam) return false; // 友军不触发

	const float DistSq = FVector::DistSquared(MineLocation, TargetLocation);
	return DistSq <= FMath::Square(TriggerRadius);
}

bool UCCB_DeployableSolvers::CheckClaymoreTrigger(
	const FVector& MineLocation,
	const FVector& MineForward,
	float TriggerRange,
	float HalfAngleDeg,
	const FVector& TargetLocation,
	uint8 TargetTeam,
	uint8 MineTeam,
	bool bArmed,
	bool bDisabled)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableDeployables) return false;
	if (!bArmed || bDisabled) return false;
	if (!FMath::IsFinite(TriggerRange) || TriggerRange < 0.0f) return false;
	const FVector SafeForward = MineForward.GetSafeNormal();
	if (SafeForward.IsNearlyZero()) return false;
	if (MineTeam != 255 && TargetTeam == MineTeam) return false;

	const FVector ToTarget = TargetLocation - MineLocation;
	const float Dist = ToTarget.Size();
	if (Dist > TriggerRange) return false;
	if (Dist <= KINDA_SMALL_NUMBER) return true;

	const float ClampedHalfAngle = FMath::Clamp(HalfAngleDeg, 0.0f, 180.0f);
	const float Dot = FVector::DotProduct(SafeForward, ToTarget / Dist);
	const float MinCos = FMath::Cos(FMath::DegreesToRadians(ClampedHalfAngle));
	return Dot >= MinCos;
}

int32 UCCB_DeployableSolvers::ComputeAmmoRestock(
	int32 CurrentAmmo,
	int32 MaxAmmo,
	float RestockRatio)
{
	if (CurrentAmmo >= MaxAmmo || MaxAmmo <= 0 || RestockRatio <= 0.0f) return 0;

	const int32 DesiredAdd = FMath::Max(1, FMath::RoundToInt((float)MaxAmmo * RestockRatio));
	const int32 ActualAdd = FMath::Min(DesiredAdd, MaxAmmo - CurrentAmmo);
	return ActualAdd;
}

void UCCB_DeployableSolvers::ComputeCoverAbsorption(
	float IncomingDamage,
	float CurrentCoverIntegrity,
	float AbsorptionRatio,
	float& OutDamageToCover,
	float& OutPenetratedDamage)
{
	if (!FMath::IsFinite(IncomingDamage) || IncomingDamage <= 0.0f)
	{
		OutDamageToCover = 0.0f;
		OutPenetratedDamage = 0.0f;
		return;
	}

	const float SafeIntegrity = FMath::IsFinite(CurrentCoverIntegrity) ? CurrentCoverIntegrity : 0.0f;
	if (SafeIntegrity <= 0.0f)
	{
		OutDamageToCover = 0.0f;
		OutPenetratedDamage = IncomingDamage;
		return;
	}

	const float SafeAbsorption = FMath::IsFinite(AbsorptionRatio) ? FMath::Clamp(AbsorptionRatio, 0.0f, 1.0f) : 0.0f;
	const float AbsorbedAmount = IncomingDamage * SafeAbsorption;
	OutDamageToCover = FMath::Min(SafeIntegrity, AbsorbedAmount);

	// 穿透伤害 = 未被吸收的基础伤害 + 超出掩体耐久被击穿的溢出伤害
	const float ResidualBreakthrough = FMath::Max(0.0f, AbsorbedAmount - SafeIntegrity);
	OutPenetratedDamage = (IncomingDamage - AbsorbedAmount) + ResidualBreakthrough;
}
