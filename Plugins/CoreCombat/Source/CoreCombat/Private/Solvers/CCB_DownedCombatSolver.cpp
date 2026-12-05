// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_DownedCombatSolver.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Types/CCB_Tags.h"

bool UCCB_DownedCombatSolver::IsWeaponCategoryAllowed(
	const FGameplayTag& WeaponCategoryTag,
	const FCCB_DownedCombatConfig& Config)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableDownedCombat) return false;
	if (!WeaponCategoryTag.IsValid()) return false;
	return Config.AllowedWeaponCategories.HasTag(WeaponCategoryTag);
}

FCCB_DownedMovementRestrictions UCCB_DownedCombatSolver::ComputeDownedMovementRestrictions(
	const FCCB_DownedCombatConfig& Config)
{
	FCCB_DownedMovementRestrictions Restrictions;
	Restrictions.SpeedMultiplier = FMath::Clamp(Config.CrawlSpeedMultiplier, 0.05f, 0.80f);
	Restrictions.bAllowSprint = false;
	Restrictions.bAllowJump = false;
	Restrictions.bAllowAds = false;
	Restrictions.bForcedCrawling = true;
	return Restrictions;
}

float UCCB_DownedCombatSolver::ClampDownedAimPitch(
	float DesiredPitch,
	const FCCB_DownedCombatConfig& Config)
{
	return FMath::Clamp(DesiredPitch, Config.MinPitchDeg, Config.MaxPitchDeg);
}

bool UCCB_DownedCombatSolver::CheckExecutionEligibility(
	const FVector& ExecutionerLocation,
	const FVector& DownedTargetLocation,
	bool bTargetIsDowned,
	const FCCB_DownedCombatConfig& Config)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableDownedCombat) return false;
	if (!bTargetIsDowned) return false;
	return FVector::Dist(ExecutionerLocation, DownedTargetLocation) <= Config.MaxExecutionDistance;
}

float UCCB_DownedCombatSolver::ApplyDownedDamageModifier(
	float IncomingDamage,
	const FCCB_DownedCombatConfig& Config)
{
	if (IncomingDamage <= 0.0f) return 0.0f;
	return IncomingDamage * FMath::Max(0.0f, Config.DownedDamageMultiplier);
}

FCCB_DownedCombatConfig UCCB_DownedCombatSolver::MakeDefaultConfig()
{
	FCCB_DownedCombatConfig Config;
	Config.AllowedWeaponCategories.AddTag(CCB_Tags::Weapon_Pistol);
	Config.AllowedWeaponCategories.AddTag(CCB_Tags::Weapon_LightPistol);
	Config.CrawlSpeedMultiplier = 0.25f;
	Config.MaxTurnRateDegPerSec = 60.0f;
	Config.MinPitchDeg = -30.0f;
	Config.MaxPitchDeg = 30.0f;
	Config.DownedDamageMultiplier = 0.80f;
	Config.bAutoExitOnRevive = true;
	Config.MaxExecutionDistance = 150.0f;
	return Config;
}
