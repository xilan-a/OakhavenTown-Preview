// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/Submodules/CCB_FireController.h"

FCCB_FireController::FCCB_FireController()
{
}

double FCCB_FireController::AdvanceCadenceDeadline(double PreviousDeadline, double IntervalSeconds, double CurrentTimeSeconds)
{
	const double SafeInterval = FMath::Max(IntervalSeconds, 0.001);
	double NextDeadline = PreviousDeadline + SafeInterval;
	if (NextDeadline <= CurrentTimeSeconds)
	{
		const double MissedIntervals = FMath::FloorToDouble(
			(CurrentTimeSeconds - NextDeadline) / SafeInterval) + 1.0;
		NextDeadline += MissedIntervals * SafeInterval;
	}
	return NextDeadline;
}

bool FCCB_FireController::RequestSwitchFireMode(FGameplayTag NewFireModeTag, const TArray<FGameplayTag>& AllowedModes)
{
	if (!NewFireModeTag.IsValid()) return false;
	if (!AllowedModes.Contains(NewFireModeTag)) return false;

	CurrentFireModeTag = NewFireModeTag;
	return true;
}
