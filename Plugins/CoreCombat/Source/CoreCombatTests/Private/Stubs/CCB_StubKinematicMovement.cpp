// Copyright Epic Games, Inc. All Rights Reserved.

#include "Stubs/CCB_StubKinematicMovement.h"

FCCB_MovementFacts UCCB_StubKinematicMovement::GetFacts() const
{
	return CurrentFacts;
}

FCCB_MovementFacts UCCB_StubKinematicMovement::GetFactsAtTime(float ServerTimeMs) const
{
	if (HistoryBuffer.IsEmpty()) return CurrentFacts;

	// 若请求时间晚于最新历史快照，直接取最新
	if (ServerTimeMs >= HistoryBuffer.Last().TimeMs) return HistoryBuffer.Last().Facts;

	// 若请求时间早于最旧历史快照，取最旧
	if (ServerTimeMs <= HistoryBuffer[0].TimeMs) return HistoryBuffer[0].Facts;

	// 线性插值查找相邻两帧
	for (int32 i = 0; i < HistoryBuffer.Num() - 1; ++i)
	{
		const FFactHistoryEntry& Early = HistoryBuffer[i];
		const FFactHistoryEntry& Late = HistoryBuffer[i + 1];

		if (ServerTimeMs >= Early.TimeMs && ServerTimeMs <= Late.TimeMs)
		{
			const float Span = Late.TimeMs - Early.TimeMs;
			const float Alpha = (Span > 0.0001f) ? ((ServerTimeMs - Early.TimeMs) / Span) : 0.0f;

			FCCB_MovementFacts Interpolated = Early.Facts;
			Interpolated.Velocity = FMath::Lerp(Early.Facts.Velocity, Late.Facts.Velocity, Alpha);
			Interpolated.GroundSpeed = FMath::Lerp(Early.Facts.GroundSpeed, Late.Facts.GroundSpeed, Alpha);
			Interpolated.SimFrame = Early.Facts.SimFrame;
			return Interpolated;
		}
	}

	return CurrentFacts;
}

bool UCCB_StubKinematicMovement::IsResimulating() const
{
	return bIsResimulating;
}

bool UCCB_StubKinematicMovement::ApplyCombatProfile(const FCCB_MovementCombatProfile& Profile, int32 Revision)
{
	AppliedProfile = Profile;
	AppliedRevision = Revision;
	return true;
}

int64 UCCB_StubKinematicMovement::RequestMovementEffect(const FCCB_MovementEffectRequest& Request)
{
	const int64 Id = NextEffectId++;
	ActiveEffects.Add(Id, Request);
	return Id;
}

void UCCB_StubKinematicMovement::CancelMovementEffect(int64 EffectId)
{
	ActiveEffects.Remove(EffectId);
}

void UCCB_StubKinematicMovement::SetMockFacts(const FCCB_MovementFacts& InFacts)
{
	CurrentFacts = InFacts;
	HistoryBuffer.Add({ CurrentServerTimeMs, InFacts });
	if (HistoryBuffer.Num() > 64) HistoryBuffer.RemoveAt(0);
}

void UCCB_StubKinematicMovement::AdvanceSimulationStep(float DeltaSeconds, const FVector& NewVelocity)
{
	CurrentServerTimeMs += DeltaSeconds * 1000.0f;
	CurrentFacts.Velocity = NewVelocity;
	CurrentFacts.GroundSpeed = FVector2D(NewVelocity.X, NewVelocity.Y).Size();
	CurrentFacts.SimFrame++;

	HistoryBuffer.Add({ CurrentServerTimeMs, CurrentFacts });
	if (HistoryBuffer.Num() > 64) HistoryBuffer.RemoveAt(0);
}

bool UCCB_StubKinematicMovement::TryConsumeSimEvent(int64 SimFrame)
{
	if (ConsumedSimFrames.Contains(SimFrame)) return false;

	ConsumedSimFrames.Add(SimFrame);
	return true;
}
