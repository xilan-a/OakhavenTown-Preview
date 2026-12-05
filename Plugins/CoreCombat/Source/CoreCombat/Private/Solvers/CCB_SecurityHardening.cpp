// Copyright Cooker Game. All Rights Reserved.

#include "Solvers/CCB_SecurityHardening.h"
#include "Settings/CCB_DeveloperSettings.h"

FVector UCCB_SecurityHardening::SanitizeVector(const FVector& InVector, const FVector& Fallback)
{
#if !UE_BUILD_SHIPPING
	if (!UCCB_DeveloperSettings::GetActiveConfig().NetworkAndLagComp.bEnableSecuritySanitization) return InVector;
#endif
	if (InVector.ContainsNaN()) return Fallback;
	if (!FMath::IsFinite(InVector.X) || !FMath::IsFinite(InVector.Y) || !FMath::IsFinite(InVector.Z)) return Fallback;
	return InVector;
}

bool UCCB_SecurityHardening::ValidateBatchSize(int32 RequestedBatchSize, int32 HardLimit)
{
	if (HardLimit <= 0) return false;
#if !UE_BUILD_SHIPPING
	if (!UCCB_DeveloperSettings::GetActiveConfig().NetworkAndLagComp.bEnableSecuritySanitization) return RequestedBatchSize > 0;
#endif
	if (RequestedBatchSize <= 0) return false;
	if (RequestedBatchSize > HardLimit) return false;
	return true;
}

float UCCB_SecurityHardening::UpdateSuspicionScore(
	float CurrentScore,
	float AddedScore,
	float DeltaTime,
	float DecayRate)
{
	const float SafeCurrent = FMath::IsFinite(CurrentScore) ? FMath::Max(0.0f, CurrentScore) : 0.0f;
	const float SafeAdded = FMath::IsFinite(AddedScore) ? FMath::Max(0.0f, AddedScore) : 0.0f;
	const float SafeDt = FMath::IsFinite(DeltaTime) ? FMath::Max(0.0f, DeltaTime) : 0.0f;
	const float SafeDecay = FMath::IsFinite(DecayRate) ? FMath::Max(0.0f, DecayRate) : 0.0f;
	const float DecayedScore = FMath::Max(0.0f, SafeCurrent - (SafeDecay * SafeDt));
	return DecayedScore + SafeAdded;
}

bool UCCB_SecurityHardening::IsSuspicionThresholdBreached(float Score, float Threshold)
{
	if (!FMath::IsFinite(Score) || !FMath::IsFinite(Threshold)) return false;
	return Score >= Threshold;
}
