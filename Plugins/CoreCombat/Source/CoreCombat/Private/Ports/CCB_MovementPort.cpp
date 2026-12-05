// Copyright Epic Games, Inc. All Rights Reserved.

#include "Ports/CCB_MovementPort.h"

FCCB_MovementCombatProfile FCCB_MovementPortLibrary::ComputeMovementProfile(
	float WeaponWeightPenalty,
	float AdsBlendAlpha,
	bool bIsFiring,
	bool bWantsSprint)
{
	FCCB_MovementCombatProfile Profile;
	const float BasePenalty = FMath::Clamp(1.0f - WeaponWeightPenalty, 0.5f, 1.0f);

	// 1. 腰射基准速度
	Profile.HipfireSpeedMult = 1.0f * BasePenalty;

	// 2. 开镜瞄准 (ADS) 速度插值衰减
	const float ClampedAds = FMath::Clamp(AdsBlendAlpha, 0.0f, 1.0f);
	Profile.AdsSpeedMult = FMath::Lerp(Profile.HipfireSpeedMult, 0.45f * BasePenalty, ClampedAds);

	// 3. 冲刺许可与开火、瞄准互斥，同时反映玩家冲刺意图
	if (bIsFiring)
	{
		Profile.bAllowSprint = false;
		Profile.bAllowSlide = false;
		Profile.SprintSpeedMult = Profile.HipfireSpeedMult;
	}
	else
	{
		const bool bCanSprintNow = (ClampedAds < 0.2f);
		Profile.bAllowSprint = bCanSprintNow;
		Profile.bAllowSlide = true;
		Profile.SprintSpeedMult = (bCanSprintNow && bWantsSprint) ? (1.4f * BasePenalty) : Profile.HipfireSpeedMult;
	}

	// 4. 转向速率随开镜收紧
	Profile.TurnRateMult = FMath::Lerp(1.0f, 0.6f, ClampedAds);

	return Profile;
}
