// Copyright @Xilan

#include "Misc/AutomationTest.h"
#include "Components/Submodules/CCB_FireModeStateMachine.h"
#include "Types/CCB_FireModeTypes.h"
#include "Types/CCB_CombatTypes.h"
#include "Types/CCB_Tags.h"

#if WITH_DEV_AUTOMATION_TESTS

// ------------------------------------------------------------------------------------------------
// 1. Semi-automatic fire mode test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_FireModeSemiTest,
	"CoreCombat.FireMode.Semi",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FireModeSemiTest::RunTest(const FString& Parameters)
{
	FCCB_FireModeConfig Config;
	Config.ModeType = ECCB_FireModeType::Semi;
	Config.RoundsPerMinute = 600.0f; // 100ms cycle

	FCCB_FireModeStateMachine StateMachine(Config);

	TArray<double> Shots;

	// Press trigger at t = 1.0s
	StateMachine.PressTrigger(1.0);
	TestTrue(TEXT("CanFireNow at press"), StateMachine.CanFireNow(1.0, 10));

	StateMachine.AdvanceTime(1.0, 10, false, Shots);
	TestEqual(TEXT("Semi fires exactly 1 shot on initial press"), Shots.Num(), 1);
	TestEqual(TEXT("First shot timestamp"), Shots[0], 1.0);

	// Hold trigger for multiple cycles: advance to t = 1.05s, 1.15s, 1.25s
	StateMachine.AdvanceTime(1.05, 9, false, Shots);
	TestEqual(TEXT("Semi does not fire during hold at 1.05s"), Shots.Num(), 0);

	StateMachine.AdvanceTime(1.15, 9, false, Shots);
	TestEqual(TEXT("Semi does not fire during hold at 1.15s"), Shots.Num(), 0);

	StateMachine.AdvanceTime(1.25, 9, false, Shots);
	TestEqual(TEXT("Semi does not fire during hold at 1.25s"), Shots.Num(), 0);

	// Release trigger at t = 1.30s
	StateMachine.ReleaseTrigger(1.30);
	StateMachine.AdvanceTime(1.30, 9, false, Shots);
	TestEqual(TEXT("Release produces no shots"), Shots.Num(), 0);

	// Press trigger again at t = 1.35s -> fires second shot
	StateMachine.PressTrigger(1.35);
	StateMachine.AdvanceTime(1.35, 9, false, Shots);
	TestEqual(TEXT("Second press fires 1 shot"), Shots.Num(), 1);
	TestEqual(TEXT("Second shot timestamp"), Shots[0], 1.35);

	return true;
}

// ------------------------------------------------------------------------------------------------
// 2. Burst fire mode test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_FireModeBurstTest,
	"CoreCombat.FireMode.Burst",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FireModeBurstTest::RunTest(const FString& Parameters)
{
	FCCB_FireModeConfig Config;
	Config.ModeType = ECCB_FireModeType::Burst;
	Config.BurstCount = 3;
	Config.BurstIntervalSeconds = 0.08f;
	Config.BurstCooldownSeconds = 0.20f;
	Config.bBurstRequiresFullCycle = true;

	FCCB_FireModeStateMachine StateMachine(Config);

	TArray<double> Shots;

	// Press at t = 10.0s -> fires shot 1
	StateMachine.PressTrigger(10.0);
	StateMachine.AdvanceTime(10.0, 30, false, Shots);
	TestEqual(TEXT("Burst shot 1 fired immediately"), Shots.Num(), 1);
	TestNearlyEqual(TEXT("Shot 1 time"), Shots[0], 10.0, 0.001);

	// Advance to t = 10.05s (< 0.08s interval) -> no shot
	StateMachine.AdvanceTime(10.05, 29, false, Shots);
	TestEqual(TEXT("Burst shot 2 not yet ready"), Shots.Num(), 0);

	// Advance to t = 10.08s -> fires shot 2
	StateMachine.AdvanceTime(10.08, 29, false, Shots);
	TestEqual(TEXT("Burst shot 2 fired at interval"), Shots.Num(), 1);
	TestNearlyEqual(TEXT("Shot 2 time"), Shots[0], 10.08, 0.001);

	// Advance to t = 10.16s -> fires shot 3 (burst complete)
	StateMachine.AdvanceTime(10.16, 28, false, Shots);
	TestEqual(TEXT("Burst shot 3 fired"), Shots.Num(), 1);
	TestNearlyEqual(TEXT("Shot 3 time"), Shots[0], 10.16, 0.001);
	TestEqual(TEXT("Burst enters BurstCooling"), StateMachine.GetCurrentState(), FCCB_FireModeStateMachine::EState::BurstCooling);

	// Advance during cooldown: t = 10.25s (cooldown is 0.20s, next allowed is 10.36s) -> no shot
	StateMachine.AdvanceTime(10.25, 27, false, Shots);
	TestEqual(TEXT("No shots during burst cooldown"), Shots.Num(), 0);

	// Release trigger at t = 10.30s
	StateMachine.ReleaseTrigger(10.30);
	StateMachine.AdvanceTime(10.30, 27, false, Shots);

	// Advance past cooldown to t = 10.40s
	StateMachine.AdvanceTime(10.40, 27, false, Shots);
	TestEqual(TEXT("Returns to Idle after cooldown"), StateMachine.GetCurrentState(), FCCB_FireModeStateMachine::EState::Idle);

	return true;
}

// ------------------------------------------------------------------------------------------------
// 3. Fully automatic fire mode test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_FireModeAutoTest,
	"CoreCombat.FireMode.Auto",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FireModeAutoTest::RunTest(const FString& Parameters)
{
	FCCB_FireModeConfig Config;
	Config.ModeType = ECCB_FireModeType::Auto;
	Config.RoundsPerMinute = 600.0f; // 0.10s interval

	FCCB_FireModeStateMachine StateMachine(Config);

	TArray<double> AllFiredShots;

	StateMachine.PressTrigger(0.0);

	// Simulate 350ms of continuous hold evaluated every 50ms
	int32 Ammo = 30;
	for (double t = 0.0; t <= 0.35; t += 0.05)
	{
		TArray<double> StepShots;
		if (StateMachine.AdvanceTime(t, Ammo, false, StepShots))
		{
			for (double ShotTime : StepShots)
			{
				AllFiredShots.Add(ShotTime);
				--Ammo;
			}
		}
	}

	// 0.0s, 0.10s, 0.20s, 0.30s -> 4 shots total
	TestEqual(TEXT("Auto fires 4 shots in 350ms at 600 RPM"), AllFiredShots.Num(), 4);
	if (AllFiredShots.Num() == 4)
	{
		TestNearlyEqual(TEXT("Shot 0 at 0.00s"), AllFiredShots[0], 0.00, 0.001);
		TestNearlyEqual(TEXT("Shot 1 at 0.10s"), AllFiredShots[1], 0.10, 0.001);
		TestNearlyEqual(TEXT("Shot 2 at 0.20s"), AllFiredShots[2], 0.20, 0.001);
		TestNearlyEqual(TEXT("Shot 3 at 0.30s"), AllFiredShots[3], 0.30, 0.001);
	}

	// Release at 0.36s
	StateMachine.ReleaseTrigger(0.36);
	TArray<double> StepShots;
	StateMachine.AdvanceTime(0.40, Ammo, false, StepShots);
	TestEqual(TEXT("No shots after release"), StepShots.Num(), 0);
	TestEqual(TEXT("State is Idle after release"), StateMachine.GetCurrentState(), FCCB_FireModeStateMachine::EState::Idle);

	return true;
}

// ------------------------------------------------------------------------------------------------
// 4. Charge fire mode test (Auto-release & Manual release)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_FireModeChargeTest,
	"CoreCombat.FireMode.Charge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FireModeChargeTest::RunTest(const FString& Parameters)
{
	// Variant A: Auto-release on full charge
	{
		FCCB_FireModeConfig Config;
		Config.ModeType = ECCB_FireModeType::Charge;
		Config.ChargeDurationSeconds = 0.50f;
		Config.bAutoReleaseOnFullCharge = true;

		FCCB_FireModeStateMachine StateMachine(Config);
		StateMachine.PressTrigger(0.0);

		TArray<double> Shots;

		// 250ms -> 50% charge
		StateMachine.AdvanceTime(0.25, 10, false, Shots);
		TestEqual(TEXT("Charge 50% does not fire"), Shots.Num(), 0);
		TestNearlyEqual(TEXT("Charge progress 0.5"), StateMachine.GetChargeProgress(0.25), 0.5f, 0.02f);

		// 500ms -> full charge fires automatically
		StateMachine.AdvanceTime(0.50, 10, false, Shots);
		TestEqual(TEXT("Full charge fires automatically"), Shots.Num(), 1);
		TestNearlyEqual(TEXT("Shot time at full charge"), Shots[0], 0.50, 0.001);
	}

	// Variant B: Release on full charge vs Premature release cancel
	{
		FCCB_FireModeConfig Config;
		Config.ModeType = ECCB_FireModeType::Charge;
		Config.ChargeDurationSeconds = 0.50f;
		Config.bAutoReleaseOnFullCharge = false;

		// Sub-test B1: Premature release at 0.3s (cancelled)
		{
			FCCB_FireModeStateMachine StateMachine(Config);
			StateMachine.PressTrigger(0.0);
			TArray<double> Shots;
			StateMachine.AdvanceTime(0.30, 10, false, Shots);
			StateMachine.ReleaseTrigger(0.30);
			StateMachine.AdvanceTime(0.30, 10, false, Shots);
			TestEqual(TEXT("Premature release cancels charge without firing"), Shots.Num(), 0);
			TestEqual(TEXT("Cancelled charge returns to Idle"), StateMachine.GetCurrentState(), FCCB_FireModeStateMachine::EState::Idle);
		}

		// Sub-test B2: Held to full charge (0.6s) and released
		{
			FCCB_FireModeStateMachine StateMachine(Config);
			StateMachine.PressTrigger(0.0);
			TArray<double> Shots;
			StateMachine.AdvanceTime(0.60, 10, false, Shots);
			TestEqual(TEXT("Full charge does not auto-fire when bAutoReleaseOnFullCharge=false"), Shots.Num(), 0);

			StateMachine.ReleaseTrigger(0.60);
			StateMachine.AdvanceTime(0.60, 10, false, Shots);
			TestEqual(TEXT("Fires on trigger release when fully charged"), Shots.Num(), 1);
			TestNearlyEqual(TEXT("Shot timestamp on release"), Shots[0], 0.60, 0.001);
		}
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// 5. SpinUp fire mode test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_FireModeSpinUpTest,
	"CoreCombat.FireMode.SpinUp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FireModeSpinUpTest::RunTest(const FString& Parameters)
{
	FCCB_FireModeConfig Config;
	Config.ModeType = ECCB_FireModeType::SpinUp;
	Config.SpinUpDurationSeconds = 0.40f;
	Config.RoundsPerMinute = 600.0f; // 0.10s interval

	FCCB_FireModeStateMachine StateMachine(Config);
	StateMachine.PressTrigger(0.0);

	TArray<double> Shots;

	// Advance during warm-up (0.2s)
	StateMachine.AdvanceTime(0.20, 50, false, Shots);
	TestEqual(TEXT("SpinUp produces no shots during warm-up"), Shots.Num(), 0);
	TestNearlyEqual(TEXT("SpinUp progress 0.5"), StateMachine.GetSpinUpProgress(0.20), 0.5f, 0.02f);

	// Complete spin-up at 0.40s
	StateMachine.AdvanceTime(0.40, 50, false, Shots);
	TestEqual(TEXT("SpinUp completes and fires first shot"), Shots.Num(), 1);
	TestNearlyEqual(TEXT("First shot at 0.40s"), Shots[0], 0.40, 0.001);

	// Continuous firing after spin-up at 0.50s and 0.60s
	StateMachine.AdvanceTime(0.50, 49, false, Shots);
	TestEqual(TEXT("Second shot at 0.50s"), Shots.Num(), 1);

	StateMachine.AdvanceTime(0.60, 48, false, Shots);
	TestEqual(TEXT("Third shot at 0.60s"), Shots.Num(), 1);

	return true;
}

// ------------------------------------------------------------------------------------------------
// 6. Mode Switch and TTK Timeline Simulation test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_FireModeSimulateTimelineTest,
	"CoreCombat.FireMode.SimulateTimeline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FireModeSimulateTimelineTest::RunTest(const FString& Parameters)
{
	// Simulate 3-round burst timeline
	FCCB_FireModeConfig BurstConfig;
	BurstConfig.ModeType = ECCB_FireModeType::Burst;
	BurstConfig.BurstCount = 3;
	BurstConfig.BurstIntervalSeconds = 0.075f;
	BurstConfig.BurstCooldownSeconds = 0.25f;

	TArray<double> Offsets;
	FCCB_FireModeStateMachine::SimulateShotTimeline(BurstConfig, 0.50, 30, Offsets);

	TestTrue(TEXT("Burst timeline has at least 3 shots"), Offsets.Num() >= 3);
	if (Offsets.Num() >= 3)
	{
		TestNearlyEqual(TEXT("Offset 0"), Offsets[0], 0.000, 0.005);
		TestNearlyEqual(TEXT("Offset 1"), Offsets[1], 0.075, 0.005);
		TestNearlyEqual(TEXT("Offset 2"), Offsets[2], 0.150, 0.005);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// 7. Authoritative Server FireMode Validator test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_FireModeValidatorAntiCheatTest,
	"CoreCombat.FireMode.ValidatorAntiCheat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FireModeValidatorAntiCheatTest::RunTest(const FString& Parameters)
{
	FCCB_FireModeValidator Validator;
	FText FailReason;

	// 1. Burst mode: 3 shots allowed
	{
		FCCB_FireModeConfig BurstCfg;
		BurstCfg.ModeType = ECCB_FireModeType::Burst;
		BurstCfg.BurstCount = 3;
		BurstCfg.BurstIntervalSeconds = 0.08f;
		BurstCfg.BurstCooldownSeconds = 0.20f;

		Validator.Reset();

		// Legitimate shots 0, 1, 2
		TestTrue(TEXT("Burst shot 0 valid"), Validator.ValidateModeShot(BurstCfg, 101, 0, 10.00, 10.00, FailReason));
		TestTrue(TEXT("Burst shot 1 valid"), Validator.ValidateModeShot(BurstCfg, 101, 1, 10.08, 10.00, FailReason));
		TestTrue(TEXT("Burst shot 2 valid"), Validator.ValidateModeShot(BurstCfg, 101, 2, 10.16, 10.00, FailReason));

		// Cheat: Attempting 4th shot in the same session
		const bool bIllegalShot = Validator.ValidateModeShot(BurstCfg, 101, 3, 10.24, 10.00, FailReason);
		TestFalse(TEXT("Burst shot 3 intercepted and rejected"), bIllegalShot);

		// Cheat: Starting new burst session before cooldown has expired
		const bool bPrematureSession = Validator.ValidateModeShot(BurstCfg, 102, 0, 10.20, 10.20, FailReason);
		TestFalse(TEXT("Premature burst session during cooldown rejected"), bPrematureSession);
	}

	// 2. Charge mode: 0.5s charge duration
	{
		FCCB_FireModeConfig ChargeCfg;
		ChargeCfg.ModeType = ECCB_FireModeType::Charge;
		ChargeCfg.ChargeDurationSeconds = 0.50f;

		Validator.Reset();

		// Cheat: Client reports firing at 0.15s (< 0.50s)
		const bool bPrematureCharge = Validator.ValidateModeShot(ChargeCfg, 201, 0, 10.15, 10.00, FailReason);
		TestFalse(TEXT("Premature charge shot rejected"), bPrematureCharge);

		// Legitimate: Client reports firing at 10.50s (>= 0.50s)
		const bool bLegitimateCharge = Validator.ValidateModeShot(ChargeCfg, 202, 0, 10.50, 10.00, FailReason);
		TestTrue(TEXT("Legitimate charge shot accepted"), bLegitimateCharge);
	}

	// 3. SpinUp mode: 0.4s spin duration
	{
		FCCB_FireModeConfig SpinUpCfg;
		SpinUpCfg.ModeType = ECCB_FireModeType::SpinUp;
		SpinUpCfg.SpinUpDurationSeconds = 0.40f;

		Validator.Reset();

		// Cheat: Client reports firing at 0.10s (< 0.40s)
		const bool bPrematureSpin = Validator.ValidateModeShot(SpinUpCfg, 301, 0, 20.10, 20.00, FailReason);
		TestFalse(TEXT("Premature spin-up shot rejected"), bPrematureSpin);

		// Legitimate: Client reports firing at 20.40s (>= 0.40s)
		const bool bLegitimateSpin = Validator.ValidateModeShot(SpinUpCfg, 302, 0, 20.40, 20.00, FailReason);
		TestTrue(TEXT("Legitimate spin-up shot accepted"), bLegitimateSpin);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
