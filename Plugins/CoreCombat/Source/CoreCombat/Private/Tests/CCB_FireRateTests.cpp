#include "Misc/AutomationTest.h"
#include "Types/CCB_CombatTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_FireRateLegitimateTrafficTest,
	"CoreCombat.FireRate.LegitimateTraffic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FireRateLegitimateTrafficTest::RunTest(const FString& Parameters)
{
	const float TestRPMs[] = { 600.0f, 900.0f, 1200.0f };

	for (float RPM : TestRPMs)
	{
		FCCB_FireRateValidator Validator;
		double ServerTime = 100.0;
		Validator.Initialize(RPM, ServerTime);

		const double CycleSeconds = 60.0 / static_cast<double>(RPM);
		double ClientShotTime = 100.0;
		const int32 TotalShots = 30;

		int32 SuccessfulShots = 0;
		FText FailureReason;

		// Simulate batch arrival: client shoots every CycleSeconds,
		// but packets arrive at server in batches of 3 every 3 * CycleSeconds with +/- 5ms jitter
		for (int32 ShotIndex = 0; ShotIndex < TotalShots; ++ShotIndex)
		{
			// Server receive time reflects batching: every 3 shots arrive together
			const int32 BatchIndex = ShotIndex / 3;
			const double BatchArrivalTime = 100.0 + (BatchIndex + 1) * (3.0 * CycleSeconds) - 0.005;

			const bool bValid = Validator.ValidateShot(ClientShotTime, BatchArrivalTime, FailureReason);
			if (bValid)
			{
				++SuccessfulShots;
			}
			else
			{
				TestTrue(FString::Printf(TEXT("RPM %f Shot %d should not fail: %s"), RPM, ShotIndex, *FailureReason.ToString()), false);
			}

			ClientShotTime += CycleSeconds;
		}

		TestEqual(FString::Printf(TEXT("Zero false positives at %f RPM"), RPM), SuccessfulShots, TotalShots);
		TestFalse(TEXT("Speed hack not suspected for legitimate traffic"), Validator.IsSpeedHackSuspected());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_FireRateSpeedHackInterceptionTest,
	"CoreCombat.FireRate.SpeedHackInterception",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_FireRateSpeedHackInterceptionTest::RunTest(const FString& Parameters)
{
	FCCB_FireRateValidator Validator;
	const float BaseRPM = 600.0f; // Standard Cycle = 100ms
	double ServerTime = 50.0;
	Validator.Initialize(BaseRPM, ServerTime);

	// Cheat engine accelerates fire rate by 1.3x -> Cycle compressed from 100ms down to ~76.9ms
	const double CheatingCycleSeconds = (60.0 / 600.0) / 1.3;
	double ClientShotTime = 50.0;
	double CheaterServerTime = 50.0;

	int32 RejectedShots = 0;
	FText FailureReason;

	for (int32 i = 0; i < 20; ++i)
	{
		const bool bValid = Validator.ValidateShot(ClientShotTime, CheaterServerTime, FailureReason);
		if (!bValid)
		{
			++RejectedShots;
		}

		ClientShotTime += CheatingCycleSeconds;
		CheaterServerTime += CheatingCycleSeconds;
	}

	TestTrue(TEXT("Speed hacked traffic was intercepted"), RejectedShots >= 10);
	TestTrue(TEXT("Speed hack flag successfully triggered"), Validator.IsSpeedHackSuspected());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
