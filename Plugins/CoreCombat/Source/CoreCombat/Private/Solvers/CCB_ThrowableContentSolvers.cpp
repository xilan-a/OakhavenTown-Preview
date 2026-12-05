// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_ThrowableContentSolvers.h"
#include "Settings/CCB_DeveloperSettings.h"

float FCCB_SmokeVolume::GetOpacityAtTime(float CurrentTimeSeconds) const
{
	if (TotalDurationSeconds <= 0.0f) return 0.0f;
	const float Elapsed = CurrentTimeSeconds - SpawnTimeSeconds;
	if (Elapsed < 0.0f || Elapsed > TotalDurationSeconds) return 0.0f;

	const float ExpandAlpha = (ExpandDurationSeconds > 0.0f)
		? FMath::Clamp(Elapsed / ExpandDurationSeconds, 0.0f, 1.0f)
		: 1.0f;
	const float Remaining = TotalDurationSeconds - Elapsed;
	const float DissipateAlpha = (DissipateDurationSeconds > 0.0f)
		? FMath::Clamp(Remaining / DissipateDurationSeconds, 0.0f, 1.0f)
		: 1.0f;

	return FMath::Min(ExpandAlpha, DissipateAlpha);
}

FCCB_FlashbangResult UCCB_ThrowableContentSolvers::EvaluateFlashbang(
	const FVector& ViewerLocation,
	const FVector& ViewerForward,
	const FVector& FlashOrigin,
	float MaxFlashDistance,
	float MaxDuration,
	bool bHasLineOfSight)
{
	FCCB_FlashbangResult Result;
	if (!UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableThrowables) return Result;
	if (!bHasLineOfSight) return Result;
	if (!FMath::IsFinite(MaxFlashDistance) || MaxFlashDistance <= 0.0f) return Result;
	if (!FMath::IsFinite(MaxDuration) || MaxDuration <= 0.0f) return Result;

	const float Dist = FVector::Dist(ViewerLocation, FlashOrigin);
	if (Dist >= MaxFlashDistance) return Result;

	// Coincident flashbang directly at viewer eyes triggers full direct blind
	if (Dist <= KINDA_SMALL_NUMBER)
	{
		Result.bDirectView = true;
		Result.Intensity = 1.0f;
		Result.BlindDurationSeconds = MaxDuration;
		return Result;
	}

	const float DistFactor = 1.0f - (Dist / MaxFlashDistance);
	const FVector DirToFlash = (FlashOrigin - ViewerLocation).GetSafeNormal();
	const float Dot = FVector::DotProduct(ViewerForward.GetSafeNormal(), DirToFlash);

	float AngleFactor = 0.15f;
	if (Dot > 0.5f)
	{
		AngleFactor = 1.0f;
		Result.bDirectView = true;
	}
	else if (Dot >= 0.0f)
	{
		AngleFactor = 0.2f + 0.8f * (Dot / 0.5f);
	}

	Result.Intensity = FMath::Clamp(DistFactor * AngleFactor, 0.0f, 1.0f);
	Result.BlindDurationSeconds = MaxDuration * Result.Intensity;
	return Result;
}

bool UCCB_ThrowableContentSolvers::IsSegmentBlockedBySmoke(
	const FVector& Start,
	const FVector& End,
	const TArray<FCCB_SmokeVolume>& ActiveVolumes,
	float CurrentTimeSeconds,
	float MinBlockingOpacity)
{
	if (!UCCB_DeveloperSettings::GetActiveConfig().TacticalMechanics.bEnableThrowables) return false;
	for (const FCCB_SmokeVolume& Vol : ActiveVolumes)
	{
		if (Vol.Radius <= 0.0f) continue;
		const float Opacity = Vol.GetOpacityAtTime(CurrentTimeSeconds);
		if (Opacity < MinBlockingOpacity) continue;

		const float DistToSegment = FMath::PointDistToSegment(Vol.Center, Start, End);
		if (DistToSegment <= Vol.Radius) return true;
	}

	return false;
}

float UCCB_ThrowableContentSolvers::CalculateRadialCoverage(
	int32 UnoccludedSamplePoints,
	int32 TotalSamplePoints)
{
	if (TotalSamplePoints <= 0) return 0.0f;
	return FMath::Clamp((float)UnoccludedSamplePoints / (float)TotalSamplePoints, 0.0f, 1.0f);
}
