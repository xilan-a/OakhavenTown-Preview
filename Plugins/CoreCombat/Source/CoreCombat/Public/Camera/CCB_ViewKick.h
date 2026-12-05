// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class AController;

/**
 * 视角后坐、压枪补偿与枪械物理弹簧震颤子模块 (仅在本地客户端运行)
 */
class CORECOMBAT_API FCCB_ViewKick
{
public:
	FCCB_ViewKick();

	void ApplyLocalViewRecoil(
		float PitchUpDegrees,
		float YawDegrees,
		bool bRecoverViewRotation,
		float RecoveryDelaySeconds,
		float RecoverySpeedDegreesPerSecond,
		float KickApplicationSpeed,
		float RecoveryPercentage = 1.0f);

	void AccumulateUserCounterRecoil(float UserPitchDeltaDegrees, float UserYawDeltaDegrees);

	void SetUserRecoilCompensation(bool bInCompensatePitch, bool bInCompensateYaw)
	{
		bCompensatePitchUserPull = bInCompensatePitch;
		bCompensateYawUserPull = bInCompensateYaw;
	}

	void Reset();

	void ConfigureSpring(float InFrequency, float InDamping);
	void ApplyLocalGunKick(float StrengthMultiplier = 1.0f, float HorizontalBias = 0.0f);
	void ApplyLocalGunKick(const FVector& TranslationImpulse, const FRotator& RotationImpulse);
	void GetGunKickTransform(FVector& OutTranslation, FRotator& OutRotation) const;

	void Tick(float DeltaSeconds, AController* Controller = nullptr, bool bIsFiring = false);

	float GetLocalRecoilPitchRemaining() const { return LocalRecoilPitchRemaining; }
	float GetLocalRecoilYawRemaining() const { return LocalRecoilYawRemaining; }

	void SetTestRecoilRemaining(float InPitch, float InYaw)
	{
		LocalRecoilPitchRemaining = InPitch;
		LocalRecoilYawRemaining = InYaw;
	}

private:
	void ResetViewRecoilState();

	// View recoil recovery state (degrees)
	float LocalRecoilPitchRemaining = 0.0f;
	float LocalRecoilYawRemaining = 0.0f;

	// Pending smooth kick application (degrees)
	float LocalRecoilKickPitchPending = 0.0f;
	float LocalRecoilKickYawPending = 0.0f;
	float LocalRecoilKickSpeed = 25.0f;

	bool bRecoverRotation = true;
	float RecoveryDelayTimer = 0.0f;
	float RecoverySpeed = 60.0f;
	float RecoveryRatio = 1.0f;

	bool bCompensatePitchUserPull = true;
	bool bCompensateYawUserPull = false;

	FRotator LastRecoilControlRotation = FRotator::ZeroRotator;
	bool bHasLastRecoilControlRotation = false;

	float SpringFrequency = 45.0f;
	float DampingRatio = 1.0f;

	// GunKick 弹簧物理模拟
	FVector GunKickSpringTranslation = FVector::ZeroVector;
	FVector GunKickSpringVelocity = FVector::ZeroVector;
	FRotator GunKickSpringRotation = FRotator::ZeroRotator;
	FRotator GunKickSpringRotationVelocity = FRotator::ZeroRotator;
};
