// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/Submodules/CCB_AimStance.h"

FCCB_AimStance::FCCB_AimStance()
{
}

void FCCB_AimStance::SetAiming(bool bNewAiming)
{
	bIsAiming = bNewAiming;
}

void FCCB_AimStance::SetAimAlphaImmediate(float InAlpha)
{
	AimAlpha = FMath::Clamp(InAlpha, 0.0f, 1.0f);
}

void FCCB_AimStance::SetOwnerSprinting(bool bNewSprinting, float SprintToFireDelaySeconds)
{
	if (bIsSprinting && !bNewSprinting)
	{
		// 从冲刺退出时进入冲刺转开火冷却延迟
		RemainingSprintToFireDelay = FMath::Max(0.0f, SprintToFireDelaySeconds);
	}
	bIsSprinting = bNewSprinting;
}

FCCB_MovementCombatProfile FCCB_AimStance::ComputeMovementProfile(float WeightPenalty, bool bIsFiring) const
{
	return FCCB_MovementPortLibrary::ComputeMovementProfile(WeightPenalty, AimAlpha, bIsFiring, bIsSprinting);
}

void FCCB_AimStance::Tick(float DeltaSeconds, float AdsTransitionSpeed)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(CCB_AimStance_Tick);

	// 1. ADS Alpha 平滑过渡
	const float TargetAlpha = bIsAiming ? 1.0f : 0.0f;
	const float Speed = FMath::Max(1.0f, AdsTransitionSpeed);
	AimAlpha = FMath::FInterpTo(AimAlpha, TargetAlpha, DeltaSeconds, Speed);

	// 2. 冲刺转开火倒计时
	TickSprintDecay(DeltaSeconds);
}

void FCCB_AimStance::TickAimAlphaConstant(float DeltaSeconds, float AimDurationSeconds)
{
	const float TargetAlpha = bIsAiming ? 1.0f : 0.0f;
	if (AimDurationSeconds <= UE_KINDA_SMALL_NUMBER)
	{
		AimAlpha = TargetAlpha;
		return;
	}
	AimAlpha = FMath::FInterpConstantTo(AimAlpha, TargetAlpha, DeltaSeconds, 1.0f / AimDurationSeconds);
}

void FCCB_AimStance::TickSprintDecay(float DeltaSeconds)
{
	if (RemainingSprintToFireDelay > 0.0f && DeltaSeconds > 0.0f)
	{
		RemainingSprintToFireDelay = FMath::Max(0.0f, RemainingSprintToFireDelay - DeltaSeconds);
	}
}
