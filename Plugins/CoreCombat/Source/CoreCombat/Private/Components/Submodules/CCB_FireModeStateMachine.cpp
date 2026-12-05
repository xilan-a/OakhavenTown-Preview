// Copyright @Xilan

#include "Components/Submodules/CCB_FireModeStateMachine.h"

FCCB_FireModeStateMachine::FCCB_FireModeStateMachine()
{
	Config.ModeType = ECCB_FireModeType::Auto;
	Config.RoundsPerMinute = 600.0f;
}

FCCB_FireModeStateMachine::FCCB_FireModeStateMachine(const FCCB_FireModeConfig& InConfig)
	: Config(InConfig)
{
}

void FCCB_FireModeStateMachine::SetConfig(const FCCB_FireModeConfig& InConfig)
{
	Config = InConfig;
	Reset();
}

void FCCB_FireModeStateMachine::Reset()
{
	CurrentState = EState::Idle;
	bTriggerHeld = false;
	bSingleShotFiredThisPress = false;
	BurstShotsFired = 0;
	TriggerPressTime = -1.0;
	LastShotTime = -1.0;
	NextAllowedShotTime = -1.0;
	LastEvaluationTime = -1.0;
	ModeSwitchEndTime = -1.0;
}

void FCCB_FireModeStateMachine::TransitionTo(EState NewState)
{
	CurrentState = NewState;
}

bool FCCB_FireModeStateMachine::IsSessionActive() const
{
	if (bTriggerHeld) return true;
	if (CurrentState == EState::Firing || CurrentState == EState::BurstCooling) return true;
	return false;
}

bool FCCB_FireModeStateMachine::CanFireNow(double CurrentTimeSeconds, int32 AvailableAmmo) const
{
	if (AvailableAmmo <= 0) return false;
	if (CurrentState == EState::SwitchingMode) return false;
	if (CurrentState == EState::BurstCooling && CurrentTimeSeconds < NextAllowedShotTime - UE_KINDA_SMALL_NUMBER) return false;
	if (CurrentState == EState::SingleShotCooldown && CurrentTimeSeconds < NextAllowedShotTime - UE_KINDA_SMALL_NUMBER) return false;
	return true;
}

float FCCB_FireModeStateMachine::GetChargeProgress(double CurrentTimeSeconds) const
{
	if (Config.ModeType != ECCB_FireModeType::Charge) return 0.0f;
	if (CurrentState != EState::Charging || TriggerPressTime < 0.0) return 0.0f;
	const float Duration = FMath::Max(Config.ChargeDurationSeconds, 0.01f);
	const double Elapsed = CurrentTimeSeconds - TriggerPressTime;
	return FMath::Clamp(static_cast<float>(Elapsed / Duration), 0.0f, 1.0f);
}

float FCCB_FireModeStateMachine::GetSpinUpProgress(double CurrentTimeSeconds) const
{
	if (Config.ModeType != ECCB_FireModeType::SpinUp) return 0.0f;
	if (CurrentState == EState::Firing) return 1.0f;
	if (CurrentState != EState::SpinningUp || TriggerPressTime < 0.0) return 0.0f;
	const float Duration = FMath::Max(Config.SpinUpDurationSeconds, 0.01f);
	const double Elapsed = CurrentTimeSeconds - TriggerPressTime;
	return FMath::Clamp(static_cast<float>(Elapsed / Duration), 0.0f, 1.0f);
}

void FCCB_FireModeStateMachine::PressTrigger(double TimeSeconds)
{
	bTriggerHeld = true;
	TriggerPressTime = TimeSeconds;

	if (CurrentState == EState::SwitchingMode) return;

	switch (Config.ModeType)
	{
	case ECCB_FireModeType::Semi:
		bSingleShotFiredThisPress = false;
		if (TimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
		{
			TransitionTo(EState::Firing);
		}
		else
		{
			TransitionTo(EState::SingleShotCooldown);
		}
		break;

	case ECCB_FireModeType::Burst:
		if (TimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
		{
			BurstShotsFired = 0;
			TransitionTo(EState::Firing);
		}
		break;

	case ECCB_FireModeType::Auto:
		if (TimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
		{
			TransitionTo(EState::Firing);
		}
		break;

	case ECCB_FireModeType::Charge:
		if (TimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
		{
			TransitionTo(EState::Charging);
		}
		else
		{
			TransitionTo(EState::SingleShotCooldown);
		}
		break;

	case ECCB_FireModeType::SpinUp:
		if (TimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
		{
			TransitionTo(EState::SpinningUp);
		}
		else
		{
			TransitionTo(EState::SingleShotCooldown);
		}
		break;
	}
}

void FCCB_FireModeStateMachine::ReleaseTrigger(double TimeSeconds)
{
	bTriggerHeld = false;

	if (CurrentState == EState::SwitchingMode) return;

	switch (Config.ModeType)
	{
	case ECCB_FireModeType::Semi:
		bSingleShotFiredThisPress = false;
		if (TimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
		{
			TransitionTo(EState::Idle);
		}
		break;

	case ECCB_FireModeType::Burst:
		if (!Config.bBurstRequiresFullCycle && CurrentState == EState::Firing)
		{
			TransitionTo(EState::BurstCooling);
			NextAllowedShotTime = TimeSeconds + Config.BurstCooldownSeconds;
		}
		break;

	case ECCB_FireModeType::Auto:
		if (CurrentState == EState::Firing)
		{
			TransitionTo(EState::Idle);
		}
		break;

	case ECCB_FireModeType::Charge:
		if (CurrentState == EState::Charging)
		{
			const double Elapsed = TimeSeconds - TriggerPressTime;
			if (!Config.bAutoReleaseOnFullCharge && Elapsed >= Config.ChargeDurationSeconds - UE_KINDA_SMALL_NUMBER)
			{
				// Shot triggers on release if charge complete
				TransitionTo(EState::Firing);
			}
			else
			{
				// Cancelled incomplete charge
				TransitionTo(EState::Idle);
			}
		}
		break;

	case ECCB_FireModeType::SpinUp:
		if (CurrentState == EState::SpinningUp || CurrentState == EState::Firing)
		{
			TransitionTo(EState::Idle);
		}
		break;
	}
}

bool FCCB_FireModeStateMachine::RequestSwitchMode(const FCCB_FireModeConfig& NewConfig, double CurrentTimeSeconds)
{
	if (CurrentState == EState::SwitchingMode) return false;
	if (CurrentState == EState::Firing && Config.ModeType == ECCB_FireModeType::Burst) return false;

	bTriggerHeld = false;
	PendingSwitchConfig = NewConfig;

	if (NewConfig.ModeSwitchTimeSeconds <= UE_KINDA_SMALL_NUMBER)
	{
		Config = NewConfig;
		Reset();
		return true;
	}

	TransitionTo(EState::SwitchingMode);
	ModeSwitchEndTime = CurrentTimeSeconds + NewConfig.ModeSwitchTimeSeconds;
	return true;
}

bool FCCB_FireModeStateMachine::AdvanceTime(double CurrentTimeSeconds, int32 AvailableAmmo, bool bActionBlocked, TArray<double>& OutFiredShotTimes)
{
	OutFiredShotTimes.Reset();
	LastEvaluationTime = CurrentTimeSeconds;

	if (CurrentState == EState::SwitchingMode)
	{
		if (CurrentTimeSeconds >= ModeSwitchEndTime - UE_KINDA_SMALL_NUMBER)
		{
			Config = PendingSwitchConfig;
			TransitionTo(EState::Idle);
			Reset();
		}
		return false;
	}

	if (bActionBlocked || AvailableAmmo <= 0)
	{
		// 阻断或空弹时安全复位 Burst / Charge / Auto / SpinUp / Semi，避免换弹结束后残留 Firing 自动吐弹
		if (CurrentState == EState::Firing)
		{
			if (Config.ModeType == ECCB_FireModeType::Burst && BurstShotsFired > 0)
			{
				NextAllowedShotTime = CurrentTimeSeconds + Config.BurstCooldownSeconds;
				BurstShotsFired = 0;
				TransitionTo(EState::BurstCooling);
			}
			else
			{
				BurstShotsFired = 0;
				TransitionTo(EState::Idle);
			}
		}
		else if (CurrentState == EState::SpinningUp || CurrentState == EState::Charging)
		{
			TransitionTo(EState::Idle);
		}
		else if (CurrentState == EState::BurstCooling && CurrentTimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
		{
			BurstShotsFired = 0;
			TransitionTo(EState::Idle);
		}
		else if (CurrentState == EState::SingleShotCooldown && !bTriggerHeld && CurrentTimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
		{
			TransitionTo(EState::Idle);
		}
		return false;
	}

	int32 RemainingAmmo = AvailableAmmo;

	switch (Config.ModeType)
	{
	case ECCB_FireModeType::Semi:
	{
		if (CurrentState == EState::SingleShotCooldown && CurrentTimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
		{
			TransitionTo(bTriggerHeld ? EState::SingleShotCooldown : EState::Idle);
		}

		if (bTriggerHeld && !bSingleShotFiredThisPress && (CurrentState == EState::Firing || CurrentState == EState::Idle))
		{
			if (CurrentTimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
			{
				OutFiredShotTimes.Add(CurrentTimeSeconds);
				bSingleShotFiredThisPress = true;
				LastShotTime = CurrentTimeSeconds;
				NextAllowedShotTime = CurrentTimeSeconds + Config.GetCycleIntervalSeconds();
				TransitionTo(EState::SingleShotCooldown);
				--RemainingAmmo;
			}
		}
		break;
	}

	case ECCB_FireModeType::Burst:
	{
		if (CurrentState == EState::BurstCooling)
		{
			if (CurrentTimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
			{
				if (bTriggerHeld)
				{
					BurstShotsFired = 0;
					TransitionTo(EState::Firing);
				}
				else
				{
					TransitionTo(EState::Idle);
				}
			}
		}

		if (CurrentState == EState::Firing)
		{
			const double IntraInterval = Config.GetEffectiveBurstIntervalSeconds();
			while (RemainingAmmo > 0 && BurstShotsFired < Config.BurstCount && CurrentTimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
			{
				const double ShotTime = FMath::Max(NextAllowedShotTime > 0.0 ? NextAllowedShotTime : CurrentTimeSeconds, CurrentTimeSeconds);
				OutFiredShotTimes.Add(ShotTime);
				LastShotTime = ShotTime;
				++BurstShotsFired;
				--RemainingAmmo;

				if (BurstShotsFired < Config.BurstCount)
				{
					NextAllowedShotTime = ShotTime + IntraInterval;
				}
				else
				{
					NextAllowedShotTime = ShotTime + Config.BurstCooldownSeconds;
					TransitionTo(EState::BurstCooling);
					break;
				}
			}
		}
		break;
	}

	case ECCB_FireModeType::Auto:
	{
		if (bTriggerHeld)
		{
			if (CurrentState == EState::Idle && CurrentTimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
			{
				TransitionTo(EState::Firing);
			}

			if (CurrentState == EState::Firing)
			{
				const double Cycle = Config.GetCycleIntervalSeconds();
				while (RemainingAmmo > 0 && CurrentTimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
				{
					const double ShotTime = (NextAllowedShotTime > 0.0 && NextAllowedShotTime >= CurrentTimeSeconds - Cycle)
						? NextAllowedShotTime
						: CurrentTimeSeconds;
					OutFiredShotTimes.Add(ShotTime);
					LastShotTime = ShotTime;
					NextAllowedShotTime = ShotTime + Cycle;
					--RemainingAmmo;
				}
			}
		}
		else
		{
			if (CurrentState == EState::Firing)
			{
				TransitionTo(EState::Idle);
			}
		}
		break;
	}

	case ECCB_FireModeType::Charge:
	{
		if (bTriggerHeld && CurrentState == EState::Charging)
		{
			const double Elapsed = CurrentTimeSeconds - TriggerPressTime;
			if (Config.bAutoReleaseOnFullCharge && Elapsed >= Config.ChargeDurationSeconds - UE_KINDA_SMALL_NUMBER)
			{
				OutFiredShotTimes.Add(CurrentTimeSeconds);
				LastShotTime = CurrentTimeSeconds;
				NextAllowedShotTime = CurrentTimeSeconds + Config.GetCycleIntervalSeconds();
				TransitionTo(EState::SingleShotCooldown);
				--RemainingAmmo;
			}
		}
		else if (CurrentState == EState::Firing)
		{
			OutFiredShotTimes.Add(CurrentTimeSeconds);
			LastShotTime = CurrentTimeSeconds;
			NextAllowedShotTime = CurrentTimeSeconds + Config.GetCycleIntervalSeconds();
			TransitionTo(EState::SingleShotCooldown);
			--RemainingAmmo;
		}
		else if (CurrentState == EState::SingleShotCooldown && CurrentTimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
		{
			TransitionTo(bTriggerHeld ? EState::SingleShotCooldown : EState::Idle);
		}
		break;
	}

	case ECCB_FireModeType::SpinUp:
	{
		if (bTriggerHeld)
		{
			if (CurrentState == EState::SingleShotCooldown && CurrentTimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
			{
				TriggerPressTime = CurrentTimeSeconds;
				TransitionTo(EState::SpinningUp);
			}
			if (CurrentState == EState::SpinningUp)
			{
				const double Elapsed = CurrentTimeSeconds - TriggerPressTime;
				if (Elapsed >= Config.SpinUpDurationSeconds - UE_KINDA_SMALL_NUMBER)
				{
					TransitionTo(EState::Firing);
					NextAllowedShotTime = CurrentTimeSeconds;
				}
			}

			if (CurrentState == EState::Firing)
			{
				const double Cycle = Config.GetCycleIntervalSeconds();
				while (RemainingAmmo > 0 && CurrentTimeSeconds >= NextAllowedShotTime - UE_KINDA_SMALL_NUMBER)
				{
					const double ShotTime = (NextAllowedShotTime > 0.0 && NextAllowedShotTime >= CurrentTimeSeconds - Cycle)
						? NextAllowedShotTime
						: CurrentTimeSeconds;
					OutFiredShotTimes.Add(ShotTime);
					LastShotTime = ShotTime;
					NextAllowedShotTime = ShotTime + Cycle;
					--RemainingAmmo;
				}
			}
		}
		else
		{
			TransitionTo(EState::Idle);
		}
		break;
	}
	}

	return OutFiredShotTimes.Num() > 0;
}

void FCCB_FireModeStateMachine::SimulateShotTimeline(const FCCB_FireModeConfig& InConfig, double TriggerHoldDurationSeconds,
	int32 InitialAmmo, TArray<double>& OutShotOffsets)
{
	OutShotOffsets.Reset();
	if (InitialAmmo <= 0 || TriggerHoldDurationSeconds <= 0.0) return;

	FCCB_FireModeStateMachine Sim(InConfig);
	const double TimeStep = 0.001; // 1 millisecond evaluation resolution
	const double EndTime = TriggerHoldDurationSeconds + InConfig.BurstCooldownSeconds + 0.1;

	Sim.PressTrigger(0.0);

	double CurrentTime = 0.0;
	int32 AmmoLeft = InitialAmmo;
	bool bReleased = false;

	while (CurrentTime <= EndTime && AmmoLeft > 0)
	{
		if (!bReleased && CurrentTime >= TriggerHoldDurationSeconds)
		{
			Sim.ReleaseTrigger(CurrentTime);
			bReleased = true;
		}

		TArray<double> StepShots;
		if (Sim.AdvanceTime(CurrentTime, AmmoLeft, false, StepShots))
		{
			for (double ShotTime : StepShots)
			{
				OutShotOffsets.Add(ShotTime);
				--AmmoLeft;
				if (AmmoLeft <= 0) break;
			}
		}

		CurrentTime += TimeStep;
	}
}
