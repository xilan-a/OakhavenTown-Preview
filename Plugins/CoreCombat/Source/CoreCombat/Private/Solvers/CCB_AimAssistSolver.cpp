// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_AimAssistSolver.h"
#include "Settings/CCB_DeveloperSettings.h"

FVector2D UCCB_AimAssistSolver::ApplyDeadzoneAndCurve(
	const FVector2D& RawStickInput,
	const FCCB_InputFeelSettings& Settings,
	bool bIsAiming)
{
	const float Magnitude = RawStickInput.Size();
	if (!FMath::IsFinite(Magnitude) || Magnitude <= Settings.InnerDeadzone) return FVector2D::ZeroVector;

	const float NormalizedMagnitude = FMath::Clamp(
		(Magnitude - Settings.InnerDeadzone) / FMath::Max(0.001f, Settings.OuterDeadzone - Settings.InnerDeadzone),
		0.0f,
		1.0f);

	const float CurvedMagnitude = FMath::Pow(NormalizedMagnitude, FMath::Max(0.1f, Settings.ResponseCurveExponent));
	const float SensitivityMult = bIsAiming ? FMath::Max(Settings.AdsSensitivityMultiplier, 0.0f) : 1.0f;
	return RawStickInput.GetSafeNormal() * (CurvedMagnitude * SensitivityMult);
}

FVector2D UCCB_AimAssistSolver::ComputeAimAssistDelta(
	const FVector2D& FilteredInput,
	const TArray<FCCB_AimAssistCandidate>& Candidates,
	const FCCB_AimAssistParams& Params,
	bool bIsPvP,
	float DeltaTime)
{
	const FCCB_TacticalMechanicsFeatureConfig& TacCfg = UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics;
	if (!TacCfg.bEnableAimAssist || !Params.bEnableAimAssist) return FilteredInput;
	if (FilteredInput.IsNearlyZero()) return FilteredInput;
	if (!FMath::IsFinite(Params.FrictionRadius) || Params.FrictionRadius <= KINDA_SMALL_NUMBER) return FilteredInput;

	// 找出屏幕正中最优有效候选目标
	const FCCB_AimAssistCandidate* BestCandidate = nullptr;
	float ClosestScreenDist = Params.FrictionRadius;

	for (const FCCB_AimAssistCandidate& Cand : Candidates)
	{
		if (Cand.bIsOccluded) continue;
		const float DistToCrosshair = Cand.ScreenPosition.Size();
		if (DistToCrosshair < ClosestScreenDist)
		{
			ClosestScreenDist = DistToCrosshair;
			BestCandidate = &Cand;
		}
	}

	if (!BestCandidate) return FilteredInput;

	// 计算全局强度缩放因子 (PvP 模式下整体削弱，并乘上 Settings 全局倍率)
	const float GlobalScale = (bIsPvP ? FMath::Clamp(Params.PvPScaleFactor, 0.0f, 1.0f) : 1.0f) * FMath::Max(TacCfg.GlobalAimAssistScale, 0.0f);
	const float SafeDt = FMath::IsFinite(DeltaTime) ? FMath::Max(DeltaTime, 0.0f) : 0.0f;

	// 1. 摩擦阻尼 (Friction): 准星越接近中心，阻尼越大
	const float Proximity = FMath::Clamp(1.0f - (ClosestScreenDist / Params.FrictionRadius), 0.0f, 1.0f);
	const float FrictionDamping = 1.0f - (Params.FrictionStrength * Proximity * GlobalScale);
	FVector2D AdjustedInput = FilteredInput * FMath::Clamp(FrictionDamping, 0.2f, 1.0f);

	// 2. 目标微移动追踪补偿 (Tracking): FilteredInput 为 (Pitch, Yaw)，ScreenVelocity 为 (ScreenX=Yaw, ScreenY=Pitch)
	const FVector2D TrackingPitchYaw(BestCandidate->ScreenVelocity.Y, BestCandidate->ScreenVelocity.X);
	const FVector2D TrackingAssist = TrackingPitchYaw * (Params.TrackingStrength * Proximity * GlobalScale * SafeDt);
	AdjustedInput += TrackingAssist;

	// 3. 可选吸附牵引 (Snap-to-Target)
	if (Params.bEnableSnapToTarget && Params.SnapStrength > 0.0f)
	{
		const FVector2D SnapPitchYaw(BestCandidate->ScreenPosition.Y, BestCandidate->ScreenPosition.X);
		AdjustedInput += SnapPitchYaw * (Params.SnapStrength * Proximity * GlobalScale * SafeDt);
	}

	return AdjustedInput;
}

FCCB_AimAssistParams UCCB_AimAssistSolver::MakeDefaultAimAssistParams()
{
	FCCB_AimAssistParams Params;
	Params.bEnableAimAssist = true;
	Params.FrictionRadius = 0.25f;
	Params.FrictionStrength = 0.40f;
	Params.TrackingStrength = 0.30f;
	Params.bEnableSnapToTarget = false; // 竞技默认关闭 ADS 吸附
	Params.SnapStrength = 0.0f;
	Params.PvPScaleFactor = 0.5f;
	return Params;
}

FCCB_InputFeelSettings UCCB_AimAssistSolver::MakeDefaultInputFeelSettings()
{
	FCCB_InputFeelSettings Settings;
	Settings.InnerDeadzone = 0.08f;
	Settings.OuterDeadzone = 0.95f;
	Settings.ResponseCurveExponent = 1.4f;
	Settings.AdsSensitivityMultiplier = 0.75f;
	return Settings;
}
