// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "CCB_ActionTypes.generated.h"

/**
 * High-level weapon action states.
 */
UENUM(BlueprintType)
enum class ECCB_ActionState : uint8
{
	Idle,
	Equipping,
	Holstering,
	ReloadingTactical,
	ReloadingEmpty,
	ReloadingStart,
	ReloadingLoop,
	ReloadingEnd,
	Inspecting,
	Deploying,
	Undeploying,
	Meleeing,
	Throwing,
	Jammed,
	Cycling
};

/**
 * Fine-grained reload presentation stage for animation and foley playback.
 */
UENUM(BlueprintType)
enum class ECCB_ReloadPresentationType : uint8
{
	None,
	Tactical,
	Empty,
	PerRoundStart,
	PerRoundInsert,
	PerRoundEnd
};

/**
 * Detailed timings and critical execution thresholds for a single action.
 * Can be baked offline from montage animation notify tracks or authored directly.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ActionTimingProfile
{
	GENERATED_BODY()

	/** Total duration of the action animation/cycle (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|ActionTiming",
		meta=(ClampMin="0.05", Units="s"))
	float TotalDurationSeconds = 2.0f;

	/**
	 * Critical commit point (seconds).
	 * For reload actions: the precise moment magazine is seated and ammo count updates.
	 * Cancellations before this point preserve original ammo count.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|ActionTiming",
		meta=(ClampMin="0.0", Units="s"))
	float CommitPointSeconds = 1.2f;

	/** Start of window where player input or cancellation is permitted (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|ActionTiming",
		meta=(ClampMin="0.0", Units="s"))
	float CancelWindowStartSeconds = 0.0f;

	/** End of window where action can be safely interrupted (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|ActionTiming",
		meta=(ClampMin="0.0", Units="s"))
	float CancelWindowEndSeconds = 0.8f;

	/** Earliest timestamp at which weapon is cleared to fire early (sprint-cancel or cut-short). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|ActionTiming",
		meta=(ClampMin="0.0", Units="s"))
	float CanFireEarlySeconds = 1.8f;

	/** Whether a single subsequent input action can be buffered near the end of this action. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|ActionTiming")
	bool bAllowsInputBuffering = true;

	/** Earliest timestamp where subsequent input requests are accepted into the buffer (seconds). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|ActionTiming",
		meta=(ClampMin="0.0", Units="s"))
	float BufferWindowStartSeconds = 1.5f;

	/** Optional name of source animation montage from which this profile was baked. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|ActionTiming|Baking")
	FName SourceMontageName = NAME_None;

	/** Timestamp of last offline baking run. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|ActionTiming|Baking")
	FDateTime BakedTimestamp = FDateTime::MinValue();

	/** Target play rate applied during baking. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="CoreCombat|ActionTiming|Baking")
	float BakedPlayRate = 1.0f;

	/** Produces a new timing profile scaled by Handling speed multipliers (scales all key points uniformly). */
	FCCB_ActionTimingProfile GetScaledTiming(float SpeedMultiplier) const
	{
		const float SafeSpeed = FMath::Max(SpeedMultiplier, 0.01f);
		const float InvSpeed = 1.0f / SafeSpeed;

		FCCB_ActionTimingProfile Scaled = *this;
		Scaled.TotalDurationSeconds = TotalDurationSeconds * InvSpeed;
		Scaled.CommitPointSeconds = CommitPointSeconds * InvSpeed;
		Scaled.CancelWindowStartSeconds = CancelWindowStartSeconds * InvSpeed;
		Scaled.CancelWindowEndSeconds = CancelWindowEndSeconds * InvSpeed;
		Scaled.CanFireEarlySeconds = CanFireEarlySeconds * InvSpeed;
		Scaled.BufferWindowStartSeconds = BufferWindowStartSeconds * InvSpeed;
		return Scaled;
	}

	/** Validates if baked data is out-of-date compared against montage source asset last modification. */
	bool IsBakingExpired(const FDateTime& MontageLastModified) const
	{
		if (BakedTimestamp == FDateTime::MinValue()) return true;
		return MontageLastModified > BakedTimestamp;
	}
};

/**
 * Explicit rule declaring whether transition from one action to another is permissible.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ActionTransitionRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Action")
	ECCB_ActionState FromState = ECCB_ActionState::Idle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Action")
	ECCB_ActionState ToState = ECCB_ActionState::Idle;

	/** Relative priority of target action (higher priority can interrupt lower). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Action")
	int32 Priority = 0;

	/** Can interrupt FromState before its CommitPoint has elapsed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Action")
	bool bCanInterruptBeforeCommit = true;

	/** Can interrupt FromState after its CommitPoint has elapsed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Action")
	bool bCanInterruptAfterCommit = true;
};

/**
 * Data-driven transition table governing permissible state switches.
 * Prevents ad-hoc if/else spaghetti branches in component code.
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ActionTransitionTable
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Action")
	TArray<FCCB_ActionTransitionRule> Rules;

	/** Evaluates if transition is permissible under current commit status. */
	bool CanTransition(ECCB_ActionState From, ECCB_ActionState To, bool bPastCommitPoint, int32* OutPriority = nullptr) const
	{
		if (OutPriority) *OutPriority = 0;
		if (From == ECCB_ActionState::Idle && To != ECCB_ActionState::Idle) return true;

		for (const FCCB_ActionTransitionRule& Rule : Rules)
		{
			if (Rule.FromState == From && Rule.ToState == To)
			{
				const bool bPermitted = bPastCommitPoint ? Rule.bCanInterruptAfterCommit : Rule.bCanInterruptBeforeCommit;
				if (bPermitted)
				{
					if (OutPriority) *OutPriority = Rule.Priority;
					return true;
				}
				return false;
			}
		}
		return false;
	}

	/** Builds the authoritative default action transition matrix. */
	static FCCB_ActionTransitionTable CreateDefaultTable();
};
