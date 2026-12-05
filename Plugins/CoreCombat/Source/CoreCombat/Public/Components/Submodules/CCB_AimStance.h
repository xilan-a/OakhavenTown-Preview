// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Ports/CCB_MovementPort.h"

/**
 * 瞄准开镜 (ADS) 连续插值、冲刺意图与冲刺转开火冷却管理子模块
 */
class CORECOMBAT_API FCCB_AimStance
{
public:
	FCCB_AimStance();

	void SetAiming(bool bNewAiming);
	void SetAimAlphaImmediate(float InAlpha);
	bool IsAiming() const { return bIsAiming; }
	float GetAimAlpha() const { return AimAlpha; }

	void SetOwnerSprinting(bool bNewSprinting, float SprintToFireDelaySeconds = 0.2f);
	bool IsOwnerSprinting() const { return bIsSprinting; }
	float GetRemainingSprintToFireDelaySeconds() const { return RemainingSprintToFireDelay; }

	FCCB_MovementCombatProfile ComputeMovementProfile(float WeightPenalty, bool bIsFiring) const;

	void Tick(float DeltaSeconds, float AdsTransitionSpeed = 5.0f);
	void TickAimAlphaConstant(float DeltaSeconds, float AimDurationSeconds);
	void TickSprintDecay(float DeltaSeconds);

private:
	bool bIsAiming = false;
	float AimAlpha = 0.0f;

	bool bIsSprinting = false;
	float RemainingSprintToFireDelay = 0.0f;
};
