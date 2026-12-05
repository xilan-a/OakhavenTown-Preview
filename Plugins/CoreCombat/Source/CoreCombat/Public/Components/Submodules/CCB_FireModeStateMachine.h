// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Types/CCB_FireModeTypes.h"

/**
 * Pure C++ state machine managing weapon firing cycles, burst sequencing, charge accumulation,
 * and spin-up progression.
 * Follows Rule R10 (Pure Logic First) and Rule R11 (Single Source of Truth).
 * Shared across client prediction, authoritative server validation, and headless TTK simulation.
 */
class CORECOMBAT_API FCCB_FireModeStateMachine
{
public:
	enum class EState : uint8
	{
		Idle,
		SpinningUp,
		Charging,
		Firing,
		BurstCooling,
		SingleShotCooldown,
		SwitchingMode
	};

	FCCB_FireModeStateMachine();
	explicit FCCB_FireModeStateMachine(const FCCB_FireModeConfig& InConfig);

	/** Replaces current fire mode configuration. Resets active transient firing state. */
	void SetConfig(const FCCB_FireModeConfig& InConfig);
	const FCCB_FireModeConfig& GetConfig() const { return Config; }

	/** Notifies the state machine that player pressed the trigger at TimeSeconds. */
	void PressTrigger(double TimeSeconds);

	/** Notifies the state machine that player released the trigger at TimeSeconds. */
	void ReleaseTrigger(double TimeSeconds);

	/**
	 * Advances time to CurrentTimeSeconds and determines if any shots should fire.
	 * @param CurrentTimeSeconds Current evaluation time (monotonic seconds).
	 * @param AvailableAmmo Current available ammunition count in the active magazine.
	 * @param bActionBlocked True if weapon action is blocked (e.g. reloading, sprinting, swapping).
	 * @param OutFiredShotTimes Collected shot timestamps that fired during this step.
	 * @return True if at least one shot fired during this advancement.
	 */
	bool AdvanceTime(double CurrentTimeSeconds, int32 AvailableAmmo, bool bActionBlocked, TArray<double>& OutFiredShotTimes);

	/**
	 * Requests switching into a new fire mode configuration.
	 * @return True if transition started or completed immediately, False if busy.
	 */
	bool RequestSwitchMode(const FCCB_FireModeConfig& NewConfig, double CurrentTimeSeconds);

	/** Hard reset to Idle state, clearing all transient timers and burst counters. */
	void Reset();

	// --- State queries ---

	EState GetCurrentState() const { return CurrentState; }
	bool IsTriggerHeld() const { return bTriggerHeld; }
	bool IsSessionActive() const;
	bool CanFireNow(double CurrentTimeSeconds, int32 AvailableAmmo) const;

	/** Returns normalized charge progress in range [0.0, 1.0] (Charge mode). */
	float GetChargeProgress(double CurrentTimeSeconds) const;

	/** Returns normalized spin-up progress in range [0.0, 1.0] (SpinUp mode). */
	float GetSpinUpProgress(double CurrentTimeSeconds) const;

	/** Number of rounds successfully fired within the current burst sequence. */
	int32 GetBurstShotsFiredInRound() const { return BurstShotsFired; }

	double GetLastShotTime() const { return LastShotTime; }
	double GetNextAllowedShotTime() const { return NextAllowedShotTime; }

	// --- Pure Simulation Tool (R11 Single Source of Truth for TTK / Analytics) ---

	/**
	 * Headless deterministic simulation of weapon shot timeline given hold duration and ammo.
	 * Output contains timestamps (relative to trigger press = 0.0) for every round fired.
	 */
	static void SimulateShotTimeline(const FCCB_FireModeConfig& InConfig, double TriggerHoldDurationSeconds,
		int32 InitialAmmo, TArray<double>& OutShotOffsets);

private:
	FCCB_FireModeConfig Config;
	EState CurrentState = EState::Idle;
	bool bTriggerHeld = false;
	bool bSingleShotFiredThisPress = false;
	int32 BurstShotsFired = 0;

	double TriggerPressTime = -1.0;
	double LastShotTime = -1.0;
	double NextAllowedShotTime = -1.0;
	double LastEvaluationTime = -1.0;

	FCCB_FireModeConfig PendingSwitchConfig;
	double ModeSwitchEndTime = -1.0;

	void TransitionTo(EState NewState);
};
