// Copyright Cooker Project. All Rights Reserved.

#include "Types/EGA_OutputContracts.h"

bool FEGA_MCPToolCallPayload::HasToolCall() const
{
	if (ToolName.IsEmpty()) return false;
	return !ToolName.Equals(TEXT("none"), ESearchCase::IgnoreCase);
}

bool FEGA_ActorStreamOutput::IsSubtextWithinBudget() const
{
	return Subtext.Len() <= MaxSubtextChars;
}

bool FEGA_ActorStreamOutput::HasMicroLeak() const
{
	return LeakEmotion != EEGA_MicroLeakEmotion::None;
}

void FEGA_MemoryConsolidationOutput::SanitizeInPlace()
{
	EpisodicImportance = FMath::Clamp(EpisodicImportance, 0.0f, 100.0f);
	FearScore = FMath::Clamp(FearScore, 0.0f, 100.0f);
	RespectScore = FMath::Clamp(RespectScore, 0.0f, 100.0f);
	DisgustScore = FMath::Clamp(DisgustScore, 0.0f, 100.0f);
	EpisodicSummary60.TrimStartAndEndInline();
	if (EpisodicSummary60.Len() > MaxEpisodicSummaryChars)
	{
		EpisodicSummary60.LeftInline(MaxEpisodicSummaryChars, EAllowShrinking::No);
	}
	if (RewrittenImpression80.Len() > MaxImpressionChars)
	{
		RewrittenImpression80.LeftInline(MaxImpressionChars, EAllowShrinking::No);
	}
}

void FEGA_AutonomousPlanOutput::SanitizeInPlace()
{
	CurrentMotivation.TrimStartAndEndInline();
	if (CurrentMotivation.Len() > 80)
	{
		CurrentMotivation.LeftInline(80, EAllowShrinking::No);
	}
	if (PlanSteps.Num() > 3)
	{
		PlanSteps.SetNum(3, EAllowShrinking::No);
	}
	for (FEGA_AutonomousPlanStepOutput& Step : PlanSteps)
	{
		Step.PrimitiveTool.TrimStartAndEndInline();
		Step.TargetId.TrimStartAndEndInline();
		Step.ActionArg.TrimStartAndEndInline();
		Step.Gait.TrimStartAndEndInline();
		if (Step.Gait.IsEmpty()) Step.Gait = TEXT("walk");
		Step.ExpectedDuration = FMath::Clamp(Step.ExpectedDuration, 0.5f, 30.0f);
	}
}
