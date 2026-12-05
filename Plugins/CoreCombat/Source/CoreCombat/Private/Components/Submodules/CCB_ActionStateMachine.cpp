// Copyright @Xilan

#include "Components/Submodules/CCB_ActionStateMachine.h"

FCCB_ActionTransitionTable FCCB_ActionTransitionTable::CreateDefaultTable()
{
	FCCB_ActionTransitionTable Table;

	auto AddRule = [&Table](ECCB_ActionState From, ECCB_ActionState To, int32 Priority, bool bBeforeCommit, bool bAfterCommit)
	{
		FCCB_ActionTransitionRule Rule;
		Rule.FromState = From;
		Rule.ToState = To;
		Rule.Priority = Priority;
		Rule.bCanInterruptBeforeCommit = bBeforeCommit;
		Rule.bCanInterruptAfterCommit = bAfterCommit;
		Table.Rules.Add(Rule);
	};

	// --- Equipping ---
	AddRule(ECCB_ActionState::Equipping, ECCB_ActionState::Idle, 0, true, true);
	AddRule(ECCB_ActionState::Equipping, ECCB_ActionState::Holstering, 10, true, true);

	// --- Holstering ---
	AddRule(ECCB_ActionState::Holstering, ECCB_ActionState::Idle, 0, true, true);
	AddRule(ECCB_ActionState::Holstering, ECCB_ActionState::Equipping, 10, true, true);

	// --- Tactical Reload ---
	AddRule(ECCB_ActionState::ReloadingTactical, ECCB_ActionState::Idle, 0, true, true);
	AddRule(ECCB_ActionState::ReloadingTactical, ECCB_ActionState::Holstering, 10, true, true);
	AddRule(ECCB_ActionState::ReloadingTactical, ECCB_ActionState::Meleeing, 8, true, true);
	AddRule(ECCB_ActionState::ReloadingTactical, ECCB_ActionState::Throwing, 8, true, true);

	// --- Empty Reload ---
	AddRule(ECCB_ActionState::ReloadingEmpty, ECCB_ActionState::Idle, 0, true, true);
	AddRule(ECCB_ActionState::ReloadingEmpty, ECCB_ActionState::Holstering, 10, true, true);
	AddRule(ECCB_ActionState::ReloadingEmpty, ECCB_ActionState::Meleeing, 8, true, true);
	AddRule(ECCB_ActionState::ReloadingEmpty, ECCB_ActionState::Throwing, 8, true, true);

	// --- Sequential / Incremental Reload (Shotgun) ---
	AddRule(ECCB_ActionState::ReloadingStart, ECCB_ActionState::ReloadingLoop, 0, true, true);
	AddRule(ECCB_ActionState::ReloadingStart, ECCB_ActionState::Holstering, 10, true, true);
	AddRule(ECCB_ActionState::ReloadingStart, ECCB_ActionState::Idle, 5, true, true); // Fire-cancel immediately

	AddRule(ECCB_ActionState::ReloadingLoop, ECCB_ActionState::ReloadingLoop, 0, true, true); // Next shell
	AddRule(ECCB_ActionState::ReloadingLoop, ECCB_ActionState::ReloadingEnd, 0, true, true);  // Full mag
	AddRule(ECCB_ActionState::ReloadingLoop, ECCB_ActionState::Idle, 5, true, true);          // Fire-interrupt
	AddRule(ECCB_ActionState::ReloadingLoop, ECCB_ActionState::Holstering, 10, true, true);

	AddRule(ECCB_ActionState::ReloadingEnd, ECCB_ActionState::Idle, 0, true, true);
	AddRule(ECCB_ActionState::ReloadingEnd, ECCB_ActionState::Holstering, 10, true, true);

	// --- Inspecting (Low priority, easily interrupted by anything) ---
	AddRule(ECCB_ActionState::Inspecting, ECCB_ActionState::Idle, 0, true, true);
	AddRule(ECCB_ActionState::Inspecting, ECCB_ActionState::Equipping, 5, true, true);
	AddRule(ECCB_ActionState::Inspecting, ECCB_ActionState::Holstering, 5, true, true);
	AddRule(ECCB_ActionState::Inspecting, ECCB_ActionState::ReloadingTactical, 5, true, true);
	AddRule(ECCB_ActionState::Inspecting, ECCB_ActionState::ReloadingEmpty, 5, true, true);
	AddRule(ECCB_ActionState::Inspecting, ECCB_ActionState::ReloadingStart, 5, true, true);
	AddRule(ECCB_ActionState::Inspecting, ECCB_ActionState::Meleeing, 5, true, true);
	AddRule(ECCB_ActionState::Inspecting, ECCB_ActionState::Throwing, 5, true, true);

	// --- Deploying / Undeploying ---
	AddRule(ECCB_ActionState::Deploying, ECCB_ActionState::Idle, 0, true, true);
	AddRule(ECCB_ActionState::Deploying, ECCB_ActionState::Undeploying, 5, true, true);
	AddRule(ECCB_ActionState::Deploying, ECCB_ActionState::Holstering, 10, true, true);

	AddRule(ECCB_ActionState::Undeploying, ECCB_ActionState::Idle, 0, true, true);
	AddRule(ECCB_ActionState::Undeploying, ECCB_ActionState::Deploying, 5, true, true);
	AddRule(ECCB_ActionState::Undeploying, ECCB_ActionState::Holstering, 10, true, true);

	// --- Cycling (Bolt / Pump lockout) ---
	AddRule(ECCB_ActionState::Cycling, ECCB_ActionState::Idle, 0, true, true);
	AddRule(ECCB_ActionState::Cycling, ECCB_ActionState::Holstering, 10, true, true);
	AddRule(ECCB_ActionState::Idle, ECCB_ActionState::Cycling, 0, true, true);

	return Table;
}

FCCB_ActionStateMachine::FCCB_ActionStateMachine()
{
	TransitionTable = FCCB_ActionTransitionTable::CreateDefaultTable();
}

FCCB_ActionStateMachine::FCCB_ActionStateMachine(const FCCB_ActionTransitionTable& InTable)
	: TransitionTable(InTable)
{
}

void FCCB_ActionStateMachine::Initialize(const FCCB_ActionTransitionTable& InTable)
{
	TransitionTable = InTable;
	ForceReset();
}

void FCCB_ActionStateMachine::ForceReset()
{
	CurrentState = ECCB_ActionState::Idle;
	CurrentSpeedMultiplier = 1.0f;
	ActionStartTime = -1.0;
	ActionEndTime = -1.0;
	CommitPointTime = -1.0;
	CancelWindowEndTime = -1.0;
	CanFireEarlyTime = -1.0;
	BufferWindowStartTime = -1.0;
	bCommitted = false;
	bHasBufferedAction = false;
	BufferedState = ECCB_ActionState::Idle;
}

void FCCB_ActionStateMachine::StartActionInternal(ECCB_ActionState NewState, const FCCB_ActionTimingProfile& Timing,
	double CurrentTimeSeconds, float SpeedMultiplier)
{
	CurrentState = NewState;
	CurrentSpeedMultiplier = FMath::Max(SpeedMultiplier, 0.01f);
	CurrentTiming = Timing.GetScaledTiming(CurrentSpeedMultiplier);

	ActionStartTime = CurrentTimeSeconds;
	ActionEndTime = CurrentTimeSeconds + FMath::Max(CurrentTiming.TotalDurationSeconds, 0.0f);
	// CommitPointSeconds < 0 作为无提交点哨兵（如 ReloadingStart / ReloadingEnd / Cycling）
	CommitPointTime = (Timing.CommitPointSeconds >= 0.0f)
		? (CurrentTimeSeconds + CurrentTiming.CommitPointSeconds)
		: -1.0;
	CancelWindowEndTime = CurrentTimeSeconds + CurrentTiming.CancelWindowEndSeconds;
	CanFireEarlyTime = CurrentTimeSeconds + CurrentTiming.CanFireEarlySeconds;
	BufferWindowStartTime = CurrentTimeSeconds + CurrentTiming.BufferWindowStartSeconds;
	bCommitted = false;
}

bool FCCB_ActionStateMachine::RequestAction(ECCB_ActionState NewState, const FCCB_ActionTimingProfile& Timing,
	double CurrentTimeSeconds, float SpeedMultiplier)
{
	if (NewState == ECCB_ActionState::Idle)
	{
		ForceReset();
		return true;
	}

	// 1. Idle -> Start action immediately
	if (CurrentState == ECCB_ActionState::Idle)
	{
		StartActionInternal(NewState, Timing, CurrentTimeSeconds, SpeedMultiplier);
		return true;
	}

	// 2. Currently busy: check if transition is allowed
	int32 Priority = 0;
	if (TransitionTable.CanTransition(CurrentState, NewState, bCommitted, &Priority))
	{
		StartActionInternal(NewState, Timing, CurrentTimeSeconds, SpeedMultiplier);
		return true;
	}

	// 3. Cannot immediately transition: evaluate one-slot input buffer
	if (CurrentTiming.bAllowsInputBuffering && CurrentTimeSeconds >= BufferWindowStartTime - UE_KINDA_SMALL_NUMBER)
	{
		bHasBufferedAction = true;
		BufferedState = NewState;
		BufferedTiming = Timing;
		BufferedSpeedMultiplier = SpeedMultiplier;
		return true; // Accepted into buffer
	}

	return false;
}

bool FCCB_ActionStateMachine::CancelAction(double CurrentTimeSeconds, bool& bOutCommitted)
{
	bOutCommitted = bCommitted;
	if (CurrentState == ECCB_ActionState::Idle) return false;

	// Check if cancellation is permitted at current time
	const double CancelWindowStartTime = ActionStartTime + CurrentTiming.CancelWindowStartSeconds;
	const bool bInCancelWindow = (CurrentTimeSeconds >= CancelWindowStartTime - UE_KINDA_SMALL_NUMBER &&
		CurrentTimeSeconds <= CancelWindowEndTime + UE_KINDA_SMALL_NUMBER);

	if (bInCancelWindow || bCommitted)
	{
		const bool bWasCommitted = bCommitted;
		ForceReset();
		bOutCommitted = bWasCommitted;
		return true;
	}

	return false;
}

bool FCCB_ActionStateMachine::CanFireNow(double CurrentTimeSeconds) const
{
	if (CurrentState == ECCB_ActionState::Idle) return true;
	if (CanFireEarlyTime > 0.0 && CurrentTimeSeconds >= CanFireEarlyTime - UE_KINDA_SMALL_NUMBER) return true;
	return false;
}

float FCCB_ActionStateMachine::GetActionProgress(double CurrentTimeSeconds) const
{
	if (CurrentState == ECCB_ActionState::Idle || ActionStartTime < 0.0) return 0.0f;
	const double Duration = ActionEndTime - ActionStartTime;
	if (Duration <= 0.0) return 1.0f;
	return FMath::Clamp(static_cast<float>((CurrentTimeSeconds - ActionStartTime) / Duration), 0.0f, 1.0f);
}

bool FCCB_ActionStateMachine::ConsumeBufferedAction(ECCB_ActionState& OutState, FCCB_ActionTimingProfile& OutTiming, float& OutSpeedMultiplier)
{
	if (!bHasBufferedAction) return false;
	OutState = BufferedState;
	OutTiming = BufferedTiming;
	OutSpeedMultiplier = BufferedSpeedMultiplier;
	bHasBufferedAction = false;
	BufferedState = ECCB_ActionState::Idle;
	return true;
}

void FCCB_ActionStateMachine::Tick(double CurrentTimeSeconds, bool& bOutAmmoCommitted, bool& bOutActionFinished,
	ECCB_ActionState* OutFinishedState, ECCB_ActionState* OutCommittedState)
{
	bOutAmmoCommitted = false;
	bOutActionFinished = false;
	if (OutFinishedState) *OutFinishedState = ECCB_ActionState::Idle;
	if (OutCommittedState) *OutCommittedState = ECCB_ActionState::Idle;

	if (CurrentState == ECCB_ActionState::Idle) return;

	// Check commit point (CommitPointTime >= 0.0 excludes sentinel -1.0)
	if (!bCommitted && CommitPointTime >= 0.0 && CurrentTimeSeconds >= CommitPointTime - UE_KINDA_SMALL_NUMBER)
	{
		bCommitted = true;
		bOutAmmoCommitted = true;
		if (OutCommittedState) *OutCommittedState = CurrentState;
	}

	// Check completion
	if (ActionEndTime >= 0.0 && CurrentTimeSeconds >= ActionEndTime - UE_KINDA_SMALL_NUMBER)
	{
		const ECCB_ActionState CompletedState = CurrentState;
		bOutActionFinished = true;
		if (OutFinishedState) *OutFinishedState = CompletedState;

		// Consume buffered action if one exists
		if (bHasBufferedAction)
		{
			ECCB_ActionState NextState;
			FCCB_ActionTimingProfile NextTiming;
			float NextSpeed;
			if (ConsumeBufferedAction(NextState, NextTiming, NextSpeed))
			{
				StartActionInternal(NextState, NextTiming, CurrentTimeSeconds, NextSpeed);
				return;
			}
		}

		ForceReset();
	}
}
