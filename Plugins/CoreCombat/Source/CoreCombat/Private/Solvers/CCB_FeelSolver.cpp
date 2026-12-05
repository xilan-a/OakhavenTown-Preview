// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_FeelSolver.h"
#include "Settings/CCB_DeveloperSettings.h"

FCCB_ViewModelOffsets UCCB_FeelSolver::ComputeViewModelOffsets(
	float CurrentSpeed,
	float WalkBobTime,
	float LandingDipProgress,
	float AdsAlpha,
	const FVector& ViewKickOffset,
	const UCCB_FeelProfile* FeelProfile)
{
	FCCB_ViewModelOffsets Result;
	const FCCB_PresentationAndFeelFeatureConfig& FeelCfg = UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel;
	const float GlobalSwayScale = FeelCfg.bEnableViewModelSwayAndBob ? FMath::Max(FeelCfg.GlobalViewModelSwayScale, 0.0f) : 0.0f;
	const float ProfileSwayScale = FeelProfile ? FMath::Max(FeelProfile->ViewKickSettings.WeaponSwayScale, 0.0f) : 1.0f;
	const float EffectiveSwayScale = GlobalSwayScale * ProfileSwayScale;

	// 1. 基础行走呼吸晃动与步态起伏 (Bobbing & Sway)
	const float SpeedFactor = FMath::Clamp(CurrentSpeed / 600.0f, 0.0f, 1.5f);
	// ADS 状态下极大幅度抑制走动起伏
	const float AdsSuppression = FMath::Lerp(1.0f, 0.15f, FMath::Clamp(AdsAlpha, 0.0f, 1.0f));

	const float BobZ = FMath::Sin(WalkBobTime * 10.0f) * 1.2f * SpeedFactor * AdsSuppression * EffectiveSwayScale;
	const float BobY = FMath::Cos(WalkBobTime * 5.0f) * 0.8f * SpeedFactor * AdsSuppression * EffectiveSwayScale;

	// 2. 落地冲击下沉 (Landing Dip)
	float LandingOffsetZ = 0.0f;
	if (FeelProfile && LandingDipProgress > 0.0f && FeelCfg.bEnableViewModelSwayAndBob)
	{
		const float DipCurve = FMath::Sin(FMath::Clamp(LandingDipProgress, 0.0f, 1.0f) * PI);
		LandingOffsetZ = -FeelProfile->ViewKickSettings.LandingDipZ * DipCurve * GlobalSwayScale;
	}

	// 3. ViewKick 后坐位移混合
	Result.LocationOffset = FVector(
		ViewKickOffset.X * 0.5f,
		ViewKickOffset.Y + BobY,
		ViewKickOffset.Z + BobZ + LandingOffsetZ
	);

	// 4. 旋转微调 (后座上扬与侧摆)
	Result.RotationOffset = FRotator(
		ViewKickOffset.Z * 0.75f,
		ViewKickOffset.Y * 0.5f,
		BobY * 0.2f
	);

	return Result;
}

bool UCCB_FeelSolver::ShouldTriggerTracer(
	int32 ShotIndex,
	const FCCB_TracerVisualSettings& Settings)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel.bEnableBulletTracers) return false;
	if (!Settings.bEnableTracers) return false;
	if (Settings.TracerFrequency <= 1) return true;
	return (ShotIndex % Settings.TracerFrequency) == 0;
}

float UCCB_FeelSolver::GetClampedHitStopDuration(const FCCB_HitStopSettings& Settings)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().PresentationAndFeel.bEnableHitStop) return 0.0f;
	if (!Settings.bEnableHitStop) return 0.0f;
	// 严格遵循 R19 铁律: 不得超过 0.08 秒
	return FMath::Clamp(Settings.DurationSeconds, 0.0f, 0.08f);
}

bool UCCB_FeelSolver::ShouldRenderPresentation(ECCB_PresentationRole Role, bool bFirstPersonOnly)
{
	if (Role == ECCB_PresentationRole::DedicatedServer) return false;
	if (bFirstPersonOnly) return Role == ECCB_PresentationRole::Owner;
	return true;
}

UCCB_FeelProfile* UCCB_FeelSolver::MakeDefaultFeelProfile()
{
	UCCB_FeelProfile* Profile = NewObject<UCCB_FeelProfile>();
	if (!Profile) return nullptr;

	Profile->TracerSettings.TracerFrequency = 1;
	Profile->TracerSettings.TracerSpeed = 15000.0f;
	Profile->TracerSettings.TracerLength = 150.0f;
	Profile->TracerSettings.TracerColor = FLinearColor(1.0f, 0.85f, 0.3f, 1.0f);

	Profile->MuzzleSettings.MuzzleFlashScale = 1.0f;
	Profile->MuzzleSettings.MuzzleFlashDuration = 0.05f;

	Profile->ViewKickSettings.FovKickDegrees = 1.5f;
	Profile->ViewKickSettings.LandingDipZ = 4.0f;

	Profile->HitStopSettings.bEnableHitStop = true;
	Profile->HitStopSettings.PlayRateScale = 0.1f;
	Profile->HitStopSettings.DurationSeconds = 0.05f;

	return Profile;
}
