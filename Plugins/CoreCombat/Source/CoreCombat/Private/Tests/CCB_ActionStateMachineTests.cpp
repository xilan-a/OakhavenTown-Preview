// Copyright @Xilan

#include "Misc/AutomationTest.h"
#include "Components/Submodules/CCB_ActionStateMachine.h"
#include "Types/CCB_ActionTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

// ------------------------------------------------------------------------------------------------
// 1. Transition Table Validity Test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ActionTransitionValidityTest,
	"CoreCombat.Action.TransitionValidity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ActionTransitionValidityTest::RunTest(const FString& Parameters)
{
	FCCB_ActionTransitionTable Table = FCCB_ActionTransitionTable::CreateDefaultTable();

	// Idle can transition to anything
	TestTrue(TEXT("Idle to Equipping allowed"), Table.CanTransition(ECCB_ActionState::Idle, ECCB_ActionState::Equipping, false));
	TestTrue(TEXT("Idle to ReloadingTactical allowed"), Table.CanTransition(ECCB_ActionState::Idle, ECCB_ActionState::ReloadingTactical, false));

	// Inspecting can be interrupted by Holstering or Meleeing
	TestTrue(TEXT("Inspecting to Holstering allowed"), Table.CanTransition(ECCB_ActionState::Inspecting, ECCB_ActionState::Holstering, false));
	TestTrue(TEXT("Inspecting to Meleeing allowed"), Table.CanTransition(ECCB_ActionState::Inspecting, ECCB_ActionState::Meleeing, false));

	// Tactical reload cannot directly jump into Deploying without holstering/idle
	TestFalse(TEXT("Reloading to Deploying directly is illegal"), Table.CanTransition(ECCB_ActionState::ReloadingTactical, ECCB_ActionState::Deploying, false));

	return true;
}

// ------------------------------------------------------------------------------------------------
// 2. Commit Point & Cancellation Semantics Test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ActionCommitPointTest,
	"CoreCombat.Action.CommitPointAndCancel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ActionCommitPointTest::RunTest(const FString& Parameters)
{
	FCCB_ActionTimingProfile ReloadTiming;
	ReloadTiming.TotalDurationSeconds = 2.0f;
	ReloadTiming.CommitPointSeconds = 1.2f;
	ReloadTiming.CancelWindowStartSeconds = 0.0f;
	ReloadTiming.CancelWindowEndSeconds = 0.8f;
	ReloadTiming.CanFireEarlySeconds = 1.8f;

	// Case A: Cancel before commit point (within cancel window at 0.5s)
	{
		FCCB_ActionStateMachine StateMachine;
		StateMachine.RequestAction(ECCB_ActionState::ReloadingTactical, ReloadTiming, 0.0);

		bool bCommitted = false;
		bool bFinished = false;
		StateMachine.Tick(0.5, bCommitted, bFinished);
		TestFalse(TEXT("Not committed at 0.5s"), bCommitted);

		bool bCancelCommitted = false;
		const bool bCancelled = StateMachine.CancelAction(0.5, bCancelCommitted);
		TestTrue(TEXT("Cancellation succeeds at 0.5s"), bCancelled);
		TestFalse(TEXT("Ammo not committed when cancelled at 0.5s"), bCancelCommitted);
		TestEqual(TEXT("State reset to Idle after cancel"), StateMachine.GetCurrentState(), ECCB_ActionState::Idle);
	}

	// Case B: Cross commit point (at 1.2s)
	{
		FCCB_ActionStateMachine StateMachine;
		StateMachine.RequestAction(ECCB_ActionState::ReloadingTactical, ReloadTiming, 0.0);

		bool bCommitted = false;
		bool bFinished = false;

		StateMachine.Tick(1.0, bCommitted, bFinished);
		TestFalse(TEXT("Not committed at 1.0s"), bCommitted);

		StateMachine.Tick(1.25, bCommitted, bFinished);
		TestTrue(TEXT("Ammo committed when crossing 1.2s commit point"), bCommitted);
		TestTrue(TEXT("StateMachine reports IsPastCommitPoint"), StateMachine.IsPastCommitPoint());

		// Cancel after commit (e.g. at 1.4s): state resets, but ammo was committed
		bool bCancelCommitted = false;
		const bool bCancelled = StateMachine.CancelAction(1.4, bCancelCommitted);
		TestTrue(TEXT("Cancel allowed post-commit"), bCancelled);
		TestTrue(TEXT("Ammo remained committed"), bCancelCommitted);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// 3. One-Slot Input Buffering Test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ActionInputBufferingTest,
	"CoreCombat.Action.InputBuffering",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ActionInputBufferingTest::RunTest(const FString& Parameters)
{
	FCCB_ActionTimingProfile ReloadTiming;
	ReloadTiming.TotalDurationSeconds = 2.0f;
	ReloadTiming.CommitPointSeconds = 1.2f;
	ReloadTiming.BufferWindowStartSeconds = 1.5f; // Buffer window: 1.5s ~ 2.0s
	ReloadTiming.bAllowsInputBuffering = true;

	FCCB_ActionTimingProfile HolsterTiming;
	HolsterTiming.TotalDurationSeconds = 0.5f;

	FCCB_ActionStateMachine StateMachine;
	StateMachine.RequestAction(ECCB_ActionState::ReloadingTactical, ReloadTiming, 0.0);

	// Attempt to buffer Holster at 1.0s (< 1.5s buffer start):
	// Note: ReloadingTactical -> Holstering can interrupt if rule allows, but for testing buffer let's test a non-interrupting state:
	// We check buffer at 1.6s
	const bool bBuffered = StateMachine.RequestAction(ECCB_ActionState::Equipping, HolsterTiming, 1.6);
	TestTrue(TEXT("Action accepted into buffer at 1.6s"), bBuffered);
	TestTrue(TEXT("HasBufferedAction is true"), StateMachine.HasBufferedAction());
	TestEqual(TEXT("Buffered state is Equipping"), StateMachine.GetBufferedAction(), ECCB_ActionState::Equipping);

	// Advance time to 2.0s (Action completion):
	bool bCommitted = false;
	bool bFinished = false;
	StateMachine.Tick(2.0, bCommitted, bFinished);

	TestTrue(TEXT("Action finished at 2.0s"), bFinished);
	TestFalse(TEXT("Buffered action was consumed"), StateMachine.HasBufferedAction());
	TestEqual(TEXT("Seamlessly transitioned into buffered action"), StateMachine.GetCurrentState(), ECCB_ActionState::Equipping);

	return true;
}

// ------------------------------------------------------------------------------------------------
// 4. Uniform Speed Scaling Test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ActionSpeedScalingTest,
	"CoreCombat.Action.SpeedScaling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ActionSpeedScalingTest::RunTest(const FString& Parameters)
{
	FCCB_ActionTimingProfile Base;
	Base.TotalDurationSeconds = 2.0f;
	Base.CommitPointSeconds = 1.2f;
	Base.CanFireEarlySeconds = 1.8f;

	const float Speed = 1.5f; // 1.5x speed
	const FCCB_ActionTimingProfile Scaled = Base.GetScaledTiming(Speed);

	TestNearlyEqual(TEXT("Scaled total duration"), Scaled.TotalDurationSeconds, 2.0f / 1.5f, 0.001f);
	TestNearlyEqual(TEXT("Scaled commit point"), Scaled.CommitPointSeconds, 1.2f / 1.5f, 0.001f);
	TestNearlyEqual(TEXT("Scaled can fire early"), Scaled.CanFireEarlySeconds, 1.8f / 1.5f, 0.001f);

	return true;
}

// ------------------------------------------------------------------------------------------------
// 5. Sequential / Incremental Shotgun Reload Test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ActionIncrementalReloadTest,
	"CoreCombat.Action.IncrementalReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ActionIncrementalReloadTest::RunTest(const FString& Parameters)
{
	FCCB_ActionStateMachine StateMachine;

	FCCB_ActionTimingProfile StartTiming;
	StartTiming.TotalDurationSeconds = 0.3f;

	FCCB_ActionTimingProfile LoopTiming;
	LoopTiming.TotalDurationSeconds = 0.6f;
	LoopTiming.CommitPointSeconds = 0.35f;

	// Start phase
	StateMachine.RequestAction(ECCB_ActionState::ReloadingStart, StartTiming, 0.0);
	TestEqual(TEXT("In ReloadingStart"), StateMachine.GetCurrentState(), ECCB_ActionState::ReloadingStart);

	bool bCommitted = false;
	bool bFinished = false;
	StateMachine.Tick(0.3, bCommitted, bFinished);
	TestTrue(TEXT("Start phase finished at 0.3s"), bFinished);

	// Insert shell 1
	StateMachine.RequestAction(ECCB_ActionState::ReloadingLoop, LoopTiming, 0.3);
	StateMachine.Tick(0.66, bCommitted, bFinished);
	TestTrue(TEXT("Shell 1 committed at 0.65s (0.3s + 0.35s)"), bCommitted);

	// Insert shell 2
	StateMachine.RequestAction(ECCB_ActionState::ReloadingLoop, LoopTiming, 0.9);
	StateMachine.Tick(1.26, bCommitted, bFinished);
	TestTrue(TEXT("Shell 2 committed at 1.25s (0.9s + 0.35s)"), bCommitted);

	// Fire interrupt mid-loop
	const bool bInterrupted = StateMachine.RequestAction(ECCB_ActionState::Idle, FCCB_ActionTimingProfile(), 1.3);
	TestTrue(TEXT("Fire interruption returns to Idle immediately"), bInterrupted);
	TestEqual(TEXT("State is Idle after fire interrupt"), StateMachine.GetCurrentState(), ECCB_ActionState::Idle);

	return true;
}

// ------------------------------------------------------------------------------------------------
// 6. Baking Expiration Validation Test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ActionBakingExpirationTest,
	"CoreCombat.Action.BakingExpiration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ActionBakingExpirationTest::RunTest(const FString& Parameters)
{
	FCCB_ActionTimingProfile Profile;
	Profile.BakedTimestamp = FDateTime(2026, 10, 1, 12, 0, 0);

	// Montage modified earlier -> Not expired
	const FDateTime EarlierMod(2026, 9, 30, 12, 0, 0);
	TestFalse(TEXT("Montage older than baking is not expired"), Profile.IsBakingExpired(EarlierMod));

	// Montage modified later -> Expired
	const FDateTime LaterMod(2026, 10, 2, 8, 0, 0);
	TestTrue(TEXT("Montage modified after baking is expired"), Profile.IsBakingExpired(LaterMod));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
