// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Types/CCB_ActionTypes.h"

/**
 * Pure C++ state machine managing weapon actions (Equip, Holster, Reload variants, Inspect).
 * Implements data-driven transitions, one-slot input buffering, and commit point semantics.
 * Follows Rule R10 (Pure Logic First) and Rule R11 (Single Source of Truth).
 */
class CORECOMBAT_API FCCB_ActionStateMachine
{
public:
	FCCB_ActionStateMachine();
	explicit FCCB_ActionStateMachine(const FCCB_ActionTransitionTable& InTable);

	void Initialize(const FCCB_ActionTransitionTable& InTable);

	/**
	 * Requests initiating a new action.
	 * If current action allows immediate interruption, switches immediately.
	 * If current action cannot be interrupted but evaluation time is within the buffer window,
	 * stores the request in the single-slot input buffer.
	 * @return True if action started immediately or was buffered. False if rejected.
	 */
	bool RequestAction(ECCB_ActionState NewState, const FCCB_ActionTimingProfile& Timing,
		double CurrentTimeSeconds, float SpeedMultiplier = 1.0f);

	/**
	 * Manually cancels the active action if currently within the cancellation window.
	 * @param bOutCommitted Set to true if cancellation took place AFTER commit point.
	 * @return True if cancelled to Idle, False if cancellation is not allowed.
	 */
	bool CancelAction(double CurrentTimeSeconds, bool& bOutCommitted);

	/**
	 * Advances action time and evaluates lifecycle milestones (CommitPoint, CanFireEarly, Completion, Buffer execution).
	 * @param CurrentTimeSeconds Monotonic evaluation time.
	 * @param bOutAmmoCommitted True during the single frame where commit point is crossed.
	 * @param bOutActionFinished True if the current action has completed during this step.
	 * @param OutFinishedState Optional out pointer receiving the state that just completed before transitioning to Idle/buffered state.
	 * @param OutCommittedState Optional out pointer receiving the state whose commit point just triggered.
	 */
	void Tick(double CurrentTimeSeconds, bool& bOutAmmoCommitted, bool& bOutActionFinished,
		ECCB_ActionState* OutFinishedState = nullptr, ECCB_ActionState* OutCommittedState = nullptr);

	/** Hard reset clearing active action and input buffer. */
	void ForceReset();

	// --- Query accessors ---

	ECCB_ActionState GetCurrentState() const { return CurrentState; }
	bool IsIdle() const { return CurrentState == ECCB_ActionState::Idle; }
	bool IsPastCommitPoint() const { return bCommitted; }
	bool CanFireNow(double CurrentTimeSeconds) const;
	float GetActionProgress(double CurrentTimeSeconds) const;
	double GetActionStartTime() const { return ActionStartTime; }
	double GetActionEndTime() const { return ActionEndTime; }
	double GetCommitPointTime() const { return CommitPointTime; }

	bool HasBufferedAction() const { return bHasBufferedAction; }
	ECCB_ActionState GetBufferedAction() const { return BufferedState; }
	bool ConsumeBufferedAction(ECCB_ActionState& OutState, FCCB_ActionTimingProfile& OutTiming, float& OutSpeedMultiplier);

private:
	FCCB_ActionTransitionTable TransitionTable;
	ECCB_ActionState CurrentState = ECCB_ActionState::Idle;
	FCCB_ActionTimingProfile CurrentTiming;
	float CurrentSpeedMultiplier = 1.0f;

	double ActionStartTime = -1.0;
	double ActionEndTime = -1.0;
	double CommitPointTime = -1.0;
	double CancelWindowEndTime = -1.0;
	double CanFireEarlyTime = -1.0;
	double BufferWindowStartTime = -1.0;

	bool bCommitted = false;

	// Single-slot input buffer
	bool bHasBufferedAction = false;
	ECCB_ActionState BufferedState = ECCB_ActionState::Idle;
	FCCB_ActionTimingProfile BufferedTiming;
	float BufferedSpeedMultiplier = 1.0f;

	void StartActionInternal(ECCB_ActionState NewState, const FCCB_ActionTimingProfile& Timing,
		double CurrentTimeSeconds, float SpeedMultiplier);
};
