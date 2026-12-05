// Copyright Epic Games, Inc. All Rights Reserved.

#include "Camera/CCB_ViewKick.h"
#include "Settings/CCB_DeveloperSettings.h"
#include "Types/CCB_CombatTypes.h"
#include "GameFramework/Controller.h"

FCCB_ViewKick::FCCB_ViewKick()
{
}

void FCCB_ViewKick::ApplyLocalViewRecoil(
	float PitchUpDegrees,
	float YawDegrees,
	bool bRecoverViewRotation,
	float RecoveryDelaySeconds,
	float RecoverySpeedDegreesPerSecond,
	float KickApplicationSpeed,
	float RecoveryPercentage)
{
	const FCCB_SpreadAndRecoilFeatureConfig& RecoilCfg = UCCB_DeveloperSettings::GetActiveConfig().SpreadAndRecoil;
	if (!RecoilCfg.bEnableCameraRecoil) return;

	// GlobalVerticalRecoilScale / GlobalHorizontalRecoilScale are already applied in CCB_ComputeRecoilStep.
	LocalRecoilKickPitchPending += PitchUpDegrees;
	LocalRecoilKickYawPending += YawDegrees;
	LocalRecoilKickSpeed = FMath::Max(KickApplicationSpeed, 1.0f);

	bRecoverRotation = bRecoverViewRotation;
	if (!bRecoverViewRotation)
	{
		LocalRecoilPitchRemaining = 0.0f;
		LocalRecoilYawRemaining = 0.0f;
		RecoveryDelayTimer = 0.0f;
		return;
	}

	RecoveryRatio = FMath::Clamp(RecoveryPercentage, 0.0f, 1.0f);
	RecoveryDelayTimer = FMath::Max(RecoveryDelaySeconds, 0.0f);
	RecoverySpeed = FMath::Max(RecoverySpeedDegreesPerSecond, 0.01f);

	LocalRecoilPitchRemaining += PitchUpDegrees * RecoveryRatio;
	LocalRecoilYawRemaining += YawDegrees * RecoveryRatio;
}

void FCCB_ViewKick::AccumulateUserCounterRecoil(float UserPitchDeltaDegrees, float UserYawDeltaDegrees)
{
	if (bCompensatePitchUserPull && UserPitchDeltaDegrees < 0.0f)
	{
		LocalRecoilPitchRemaining = FMath::Max(0.0f, LocalRecoilPitchRemaining + UserPitchDeltaDegrees);
	}

	if (bCompensateYawUserPull && FMath::Abs(UserYawDeltaDegrees) > 0.0f)
	{
		if (LocalRecoilYawRemaining > 0.0f && UserYawDeltaDegrees < 0.0f)
		{
			LocalRecoilYawRemaining = FMath::Max(0.0f, LocalRecoilYawRemaining + UserYawDeltaDegrees);
		}
		else if (LocalRecoilYawRemaining < 0.0f && UserYawDeltaDegrees > 0.0f)
		{
			LocalRecoilYawRemaining = FMath::Min(0.0f, LocalRecoilYawRemaining + UserYawDeltaDegrees);
		}
	}
}

void FCCB_ViewKick::ResetViewRecoilState()
{
	LocalRecoilPitchRemaining = 0.0f;
	LocalRecoilYawRemaining = 0.0f;
	LocalRecoilKickPitchPending = 0.0f;
	LocalRecoilKickYawPending = 0.0f;
	LocalRecoilKickSpeed = 25.0f;
	RecoveryDelayTimer = 0.0f;
	RecoverySpeed = 60.0f;
	RecoveryRatio = 1.0f;
	bRecoverRotation = false;
	LastRecoilControlRotation = FRotator::ZeroRotator;
	bHasLastRecoilControlRotation = false;
}

void FCCB_ViewKick::Reset()
{
	ResetViewRecoilState();
	GunKickSpringTranslation = FVector::ZeroVector;
	GunKickSpringVelocity = FVector::ZeroVector;
	GunKickSpringRotation = FRotator::ZeroRotator;
	GunKickSpringRotationVelocity = FRotator::ZeroRotator;
}

void FCCB_ViewKick::ConfigureSpring(float InFrequency, float InDamping)
{
	if (InFrequency > 0.0f) SpringFrequency = InFrequency;
	if (InDamping >= 0.0f) DampingRatio = InDamping;
}

void FCCB_ViewKick::ApplyLocalGunKick(float StrengthMultiplier, float HorizontalBias)
{
	const FCCB_SpreadAndRecoilFeatureConfig& RecoilCfg = UCCB_DeveloperSettings::GetActiveConfig().SpreadAndRecoil;
	if (!RecoilCfg.bEnableGunKickSpring) return;

	// 冲量形式作用在弹簧速度上 (后坐方向 -X, 上跳 +Z, 左右侧偏)
	GunKickSpringVelocity += FVector(-18.0f * StrengthMultiplier, HorizontalBias * 8.0f, 10.0f * StrengthMultiplier);
}

void FCCB_ViewKick::ApplyLocalGunKick(const FVector& TranslationImpulse, const FRotator& RotationImpulse)
{
	const FCCB_SpreadAndRecoilFeatureConfig& RecoilCfg = UCCB_DeveloperSettings::GetActiveConfig().SpreadAndRecoil;
	if (!RecoilCfg.bEnableGunKickSpring) return;

	GunKickSpringVelocity += TranslationImpulse;
	GunKickSpringRotationVelocity += RotationImpulse;
}

void FCCB_ViewKick::GetGunKickTransform(FVector& OutTranslation, FRotator& OutRotation) const
{
	OutTranslation = GunKickSpringTranslation;
	OutRotation = GunKickSpringRotation;
}

void FCCB_ViewKick::Tick(float DeltaSeconds, AController* Controller, bool bIsFiring)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(CCB_ViewKick_Tick);

	if (Controller)
	{
		// 1. User counter-recoil (压枪) compensation
		if (bRecoverRotation && (LocalRecoilPitchRemaining > 0.0f || !FMath::IsNearlyZero(LocalRecoilYawRemaining)))
		{
			const FRotator CurrentControlRot = Controller->GetControlRotation();
			if (bHasLastRecoilControlRotation)
			{
				const float UserPitchDelta = FRotator::NormalizeAxis(CurrentControlRot.Pitch - LastRecoilControlRotation.Pitch);
				const float UserYawDelta = FRotator::NormalizeAxis(CurrentControlRot.Yaw - LastRecoilControlRotation.Yaw);
				if (!FMath::IsNearlyZero(UserPitchDelta, 0.001f) || !FMath::IsNearlyZero(UserYawDelta, 0.001f))
				{
					AccumulateUserCounterRecoil(UserPitchDelta, UserYawDelta);
				}
			}
		}

		// 2. Smooth recoil kick application onto Controller
		if (!FMath::IsNearlyZero(LocalRecoilKickPitchPending, 0.001f) || !FMath::IsNearlyZero(LocalRecoilKickYawPending, 0.001f))
		{
			const float SafeKickSpeed = FMath::Max(LocalRecoilKickSpeed, 1.0f);
			const float PitchApply = FMath::FInterpTo(0.0f, LocalRecoilKickPitchPending, DeltaSeconds, SafeKickSpeed);
			const float YawApply = FMath::FInterpTo(0.0f, LocalRecoilKickYawPending, DeltaSeconds, SafeKickSpeed);

			FRotator KickRotation = Controller->GetControlRotation();
			const float PreKickPitch = FRotator::NormalizeAxis(KickRotation.Pitch);
			const float PreKickYaw = FRotator::NormalizeAxis(KickRotation.Yaw);
			KickRotation.Pitch = FMath::Clamp(FRotator::NormalizeAxis(PreKickPitch + PitchApply), -89.0f, 89.0f);
			KickRotation.Yaw = FRotator::NormalizeAxis(PreKickYaw + YawApply);
			Controller->SetControlRotation(KickRotation);

			const float ActualPitchApplied = FMath::Clamp(
				FMath::FindDeltaAngleDegrees(PreKickPitch, KickRotation.Pitch),
				0.0f, FMath::Max(PitchApply, 0.0f));
			const float ActualYawApplied = FMath::FindDeltaAngleDegrees(PreKickYaw, KickRotation.Yaw);

			const float UnappliedPitch = PitchApply - ActualPitchApplied;
			if (UnappliedPitch > 0.0f && bRecoverRotation)
			{
				LocalRecoilPitchRemaining = FMath::Max(0.0f, LocalRecoilPitchRemaining - UnappliedPitch * RecoveryRatio);
			}

			LocalRecoilKickPitchPending -= PitchApply;
			LocalRecoilKickYawPending -= YawApply;

			if (FMath::IsNearlyZero(LocalRecoilKickPitchPending, 0.001f)) LocalRecoilKickPitchPending = 0.0f;
			if (FMath::IsNearlyZero(LocalRecoilKickYawPending, 0.001f)) LocalRecoilKickYawPending = 0.0f;
		}

		// 3. Firing or pending kick pauses view recovery
		if (bIsFiring || !FMath::IsNearlyZero(LocalRecoilKickPitchPending, 0.001f) || !FMath::IsNearlyZero(LocalRecoilKickYawPending, 0.001f))
		{
			LastRecoilControlRotation = Controller->GetControlRotation();
			bHasLastRecoilControlRotation = true;
		}
		else if (RecoveryDelayTimer > 0.0f)
		{
			RecoveryDelayTimer = FMath::Max(RecoveryDelayTimer - DeltaSeconds, 0.0f);
			LastRecoilControlRotation = Controller->GetControlRotation();
			bHasLastRecoilControlRotation = true;
		}
		else if (bRecoverRotation)
		{
			// 4. View recovery decay applied back to Controller
			const float SafeRecoverySpeed = FMath::Max(RecoverySpeed, 0.01f);
			const float NewPitchRemaining = FMath::FInterpConstantTo(LocalRecoilPitchRemaining, 0.0f, DeltaSeconds, SafeRecoverySpeed);
			const float NewYawRemaining = FMath::FInterpConstantTo(LocalRecoilYawRemaining, 0.0f, DeltaSeconds, SafeRecoverySpeed);
			const float PitchRecovery = LocalRecoilPitchRemaining - NewPitchRemaining;
			const float YawRecovery = LocalRecoilYawRemaining - NewYawRemaining;

			if (!FMath::IsNearlyZero(PitchRecovery) || !FMath::IsNearlyZero(YawRecovery))
			{
				FRotator ControlRotation = Controller->GetControlRotation();
				const float PreviousPitch = FRotator::NormalizeAxis(ControlRotation.Pitch);
				const float PreviousYaw = FRotator::NormalizeAxis(ControlRotation.Yaw);
				ControlRotation.Pitch = FMath::Clamp(FRotator::NormalizeAxis(PreviousPitch - PitchRecovery), -89.0f, 89.0f);
				ControlRotation.Yaw = FRotator::NormalizeAxis(PreviousYaw - YawRecovery);
				Controller->SetControlRotation(ControlRotation);

				const float AppliedPitchRecovery = FMath::Clamp(
					FMath::FindDeltaAngleDegrees(ControlRotation.Pitch, PreviousPitch),
					0.0f, FMath::Max(PitchRecovery, 0.0f));
				const float AppliedYawRecovery = -FMath::FindDeltaAngleDegrees(PreviousYaw, ControlRotation.Yaw);

				LocalRecoilPitchRemaining = (FMath::IsNearlyEqual(AppliedPitchRecovery, PitchRecovery, 0.001f) || AppliedPitchRecovery <= UE_KINDA_SMALL_NUMBER)
					? NewPitchRemaining
					: FMath::Max(LocalRecoilPitchRemaining - AppliedPitchRecovery, 0.0f);
				LocalRecoilYawRemaining = FMath::IsNearlyEqual(AppliedYawRecovery, YawRecovery, 0.001f)
					? NewYawRemaining
					: LocalRecoilYawRemaining - AppliedYawRecovery;
			}

			LastRecoilControlRotation = Controller->GetControlRotation();
			bHasLastRecoilControlRotation = true;

			if (FMath::IsNearlyZero(LocalRecoilPitchRemaining, 0.001f)
				&& FMath::IsNearlyZero(LocalRecoilYawRemaining, 0.001f)
				&& FMath::IsNearlyZero(LocalRecoilKickPitchPending, 0.001f)
				&& FMath::IsNearlyZero(LocalRecoilKickYawPending, 0.001f))
			{
				ResetViewRecoilState();
			}
		}
	}
	else
	{
		// Headless / Unit-test mode without PlayerController
		if (RecoveryDelayTimer > 0.0f)
		{
			RecoveryDelayTimer = FMath::Max(0.0f, RecoveryDelayTimer - DeltaSeconds);
		}
		else if (bRecoverRotation)
		{
			const float PitchStep = RecoverySpeed * DeltaSeconds;
			if (LocalRecoilPitchRemaining > 0.0f)
			{
				LocalRecoilPitchRemaining = FMath::Max(0.0f, LocalRecoilPitchRemaining - PitchStep);
			}

			const float YawStep = RecoverySpeed * DeltaSeconds;
			if (LocalRecoilYawRemaining > 0.0f)
			{
				LocalRecoilYawRemaining = FMath::Max(0.0f, LocalRecoilYawRemaining - YawStep);
			}
			else if (LocalRecoilYawRemaining < 0.0f)
			{
				LocalRecoilYawRemaining = FMath::Min(0.0f, LocalRecoilYawRemaining + YawStep);
			}
		}
	}

	// 5. GunKick 阻尼弹簧步进；旋转与位移各自独立弹簧
	CCB_Math::StepDampedSpring(GunKickSpringTranslation, GunKickSpringVelocity, SpringFrequency, DampingRatio, DeltaSeconds);
	CCB_Math::StepDampedSpring(GunKickSpringRotation, GunKickSpringRotationVelocity, SpringFrequency, DampingRatio, DeltaSeconds);
}
