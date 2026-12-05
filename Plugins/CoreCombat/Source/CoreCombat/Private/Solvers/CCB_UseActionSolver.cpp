// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_UseActionSolver.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Types/CCB_Tags.h"

void UCCB_UseActionSolver::StepUseAction(
	FCCB_UseActionState& InOutState,
	const FCCB_UseActionDefinition& Def,
	float DeltaTime,
	bool& OutJustCommitted,
	bool& OutJustFinished)
{
	OutJustCommitted = false;
	OutJustFinished = false;

	if (!UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableUseActions)
	{
		InOutState.bIsActive = false;
		InOutState.bInterrupted = true;
		return;
	}

	if (!InOutState.bIsActive || InOutState.bCompleted || InOutState.bInterrupted) return;
	if (!FMath::IsFinite(DeltaTime) || DeltaTime <= 0.0f) return;

	InOutState.ElapsedTime += DeltaTime;

	const float CommitTime = Def.DurationSeconds * FMath::Clamp(Def.CommitPointRatio, 0.0f, 1.0f);
	if (!InOutState.bCommitted && InOutState.ElapsedTime >= CommitTime)
	{
		InOutState.bCommitted = true;
		OutJustCommitted = true;
	}

	if (InOutState.ElapsedTime >= Def.DurationSeconds)
	{
		InOutState.bCompleted = true;
		InOutState.bIsActive = false;
		OutJustFinished = true;
	}
}

bool UCCB_UseActionSolver::CheckInterrupt(
	const FCCB_UseActionDefinition& Def,
	float CurrentSpeed,
	float DamageTaken,
	bool bWantsSwitchWeapon,
	bool bWantsFire)
{
	if (Def.InterruptRules.bInterruptOnMovement && CurrentSpeed > Def.InterruptRules.MaxAllowedMovementSpeed) return true;
	if (Def.InterruptRules.bInterruptOnDamage && DamageTaken > 0.0f && DamageTaken >= FMath::Max(0.0f, Def.InterruptRules.MinDamageToInterrupt)) return true;
	if (Def.InterruptRules.bInterruptOnWeaponSwitch && bWantsSwitchWeapon) return true;
	if (Def.InterruptRules.bInterruptOnFire && bWantsFire) return true;
	return false;
}

FCCB_UseActionDefinition UCCB_UseActionSolver::MakePresetDefinition(const FString& PresetName)
{
	FCCB_UseActionDefinition Def;

	if (PresetName == TEXT("Bandage"))
	{
		Def.ActionTag = CCB_Tags::Action_Use_Bandage;
		Def.DurationSeconds = 3.0f;
		Def.CommitPointRatio = 0.85f;
		Def.TargetType = ECCB_UseActionTargetType::Self;
		Def.InterruptRules.bInterruptOnMovement = true;
		Def.InterruptRules.MaxAllowedMovementSpeed = 120.0f;
		Def.InterruptRules.bInterruptOnDamage = true;
		Def.InterruptRules.MinDamageToInterrupt = 5.0f;
	}
	else if (PresetName == TEXT("Medkit"))
	{
		Def.ActionTag = CCB_Tags::Action_Use_Medkit;
		Def.DurationSeconds = 5.0f;
		Def.CommitPointRatio = 0.85f;
		Def.TargetType = ECCB_UseActionTargetType::Self;
		Def.InterruptRules.bInterruptOnMovement = true;
		Def.InterruptRules.MaxAllowedMovementSpeed = 80.0f;
		Def.InterruptRules.bInterruptOnDamage = true;
		Def.InterruptRules.MinDamageToInterrupt = 10.0f;
	}
	else if (PresetName == TEXT("ArmorPlate"))
	{
		Def.ActionTag = CCB_Tags::Action_Use_ArmorPlate;
		Def.DurationSeconds = 2.5f;
		Def.CommitPointRatio = 0.80f;
		Def.TargetType = ECCB_UseActionTargetType::Self;
		Def.InterruptRules.bInterruptOnMovement = true;
		Def.InterruptRules.MaxAllowedMovementSpeed = 150.0f;
		Def.InterruptRules.bInterruptOnDamage = false; // 护甲板受击不打断
	}
	else if (PresetName == TEXT("Defibrillator"))
	{
		Def.ActionTag = CCB_Tags::Action_Use_Defibrillator;
		Def.DurationSeconds = 4.0f;
		Def.CommitPointRatio = 0.90f;
		Def.TargetType = ECCB_UseActionTargetType::OtherActor;
		Def.InterruptRules.bInterruptOnMovement = true;
		Def.InterruptRules.MaxAllowedMovementSpeed = 50.0f; // 救援需几乎静止
		Def.InterruptRules.bInterruptOnDamage = true;
		Def.InterruptRules.MinDamageToInterrupt = 1.0f;
	}
	else
	{
		Def.ActionTag = CCB_Tags::Action_Use_Generic;
		Def.DurationSeconds = 2.0f;
		Def.CommitPointRatio = 0.80f;
		Def.TargetType = ECCB_UseActionTargetType::Self;
	}

	return Def;
}
