// Copyright @Xilan

#include "Modules/SDQ_QuestObjective.h"

void USDQ_QuestObjective::ActivateObjective(UObject* ContextObject)
{
	// Base implementation does nothing. Subclasses should bind to subsystems here.
}

void USDQ_QuestObjective::DeactivateObjective(UObject* ContextObject)
{
	// Base implementation does nothing. Subclasses should unbind from subsystems here.
}

void USDQ_QuestObjective::SetProgress(int32 NewProgress)
{
	const int32 MaxProg = FMath::Max(1, GetMaxProgress());
	const int32 ClampedProgress = FMath::Clamp(NewProgress, 0, MaxProg);
	if (CurrentProgress != ClampedProgress)
	{
		CurrentProgress = ClampedProgress;
		bIsCompleted = (CurrentProgress >= MaxProg);
		OnProgressChanged.Broadcast(this);
	}
}

void USDQ_QuestObjective::SetCompleted(bool bCompleted)
{
	if (bIsCompleted != bCompleted)
	{
		bIsCompleted = bCompleted;
		OnProgressChanged.Broadcast(this);
	}
}
