#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Modules/CCB_BuiltinModules.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_TrajectoryLaunchSpeedTest,
	"CoreCombat.Trajectory.LaunchSpeed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TrajectoryLaunchSpeedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCCB_ProjectileTargetingModule* Module =
		NewObject<UCCB_ProjectileTargetingModule>(GetTransientPackage());
	if (!TestNotNull(TEXT("Transient projectile targeting module is created"),
		Module))
	{
		return false;
	}

	Module->InitialSpeed = 2000.0f;
	Module->ReferenceStrength = 100.0f;
	Module->MinSpeedMultiplier = 0.5f;
	Module->MaxSpeedMultiplier = 1.5f;

	Module->StrengthSpeedInfluence = 0.0f;
	TestEqual(TEXT("Zero influence keeps the authored speed at low strength"),
		Module->ComputeLaunchSpeed(10.0f), 2000.0f, 0.01f);
	TestEqual(TEXT("Zero influence keeps the authored speed at high strength"),
		Module->ComputeLaunchSpeed(500.0f), 2000.0f, 0.01f);

	Module->StrengthSpeedInfluence = 1.0f;
	TestEqual(TEXT("Reference strength always yields the authored speed"),
		Module->ComputeLaunchSpeed(100.0f), 2000.0f, 0.01f);
	TestTrue(TEXT("Speed grows monotonically with strength"),
		Module->ComputeLaunchSpeed(150.0f) > Module->ComputeLaunchSpeed(100.0f)
		&& Module->ComputeLaunchSpeed(100.0f) > Module->ComputeLaunchSpeed(60.0f));
	TestEqual(TEXT("Strength 150 with influence 1 scales speed by 1.5x cap"),
		Module->ComputeLaunchSpeed(150.0f), 3000.0f, 0.01f);
	TestEqual(TEXT("Zero strength clamps at the minimum multiplier"),
		Module->ComputeLaunchSpeed(0.0f), 1000.0f, 0.01f);
	TestEqual(TEXT("Absurd strength clamps at the maximum multiplier"),
		Module->ComputeLaunchSpeed(100000.0f), 3000.0f, 0.01f);
	TestEqual(TEXT("Negative strength behaves like zero strength"),
		Module->ComputeLaunchSpeed(-50.0f), 1000.0f, 0.01f);

	// Half influence halves the deviation from the reference before clamping.
	Module->StrengthSpeedInfluence = 0.5f;
	TestEqual(TEXT("Half influence yields half the relative speed gain"),
		Module->ComputeLaunchSpeed(150.0f), 2500.0f, 0.01f);

	return true;
}

#endif
