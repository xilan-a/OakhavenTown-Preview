#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Modules/CCB_BuiltinModules.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_MeleeArcAcceptanceTest,
	"CoreCombat.Targeting.MeleeArc",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_MeleeArcAcceptanceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FVector Attacker = FVector(100.0f, 200.0f, 300.0f);
	const FVector Forward = FVector::ForwardVector;
	const float MaxRange = 150.0f;
	const float CosHalfAngle60 = FMath::Cos(FMath::DegreesToRadians(60.0f));
	const float VerticalHalfHeight = 90.0f;

	TestTrue(TEXT("Target straight ahead within range is accepted"),
		UCCB_MeleeSweepTargetingModule::IsHitWithinMeleeArc(Attacker, Forward,
			Attacker + FVector(100.0f, 0.0f, 0.0f),
			MaxRange, CosHalfAngle60, VerticalHalfHeight));

	TestFalse(TEXT("Target directly behind the attacker is rejected"),
		UCCB_MeleeSweepTargetingModule::IsHitWithinMeleeArc(Attacker, Forward,
			Attacker + FVector(-80.0f, 0.0f, 0.0f),
			MaxRange, CosHalfAngle60, VerticalHalfHeight));

	TestFalse(TEXT("Target ahead but beyond range is rejected"),
		UCCB_MeleeSweepTargetingModule::IsHitWithinMeleeArc(Attacker, Forward,
			Attacker + FVector(151.0f, 0.0f, 0.0f),
			MaxRange, CosHalfAngle60, VerticalHalfHeight));

	TestFalse(TEXT("Target inside the yaw arc but above the vertical band is rejected"),
		UCCB_MeleeSweepTargetingModule::IsHitWithinMeleeArc(Attacker, Forward,
			Attacker + FVector(100.0f, 0.0f, 120.0f),
			MaxRange, CosHalfAngle60, VerticalHalfHeight));

	TestTrue(TEXT("Target slightly inside the 60-degree half-angle is accepted"),
		UCCB_MeleeSweepTargetingModule::IsHitWithinMeleeArc(Attacker, Forward,
			Attacker + FVector(
				100.0f * FMath::Cos(FMath::DegreesToRadians(59.0f)),
				100.0f * FMath::Sin(FMath::DegreesToRadians(59.0f)), 0.0f),
			MaxRange, CosHalfAngle60, VerticalHalfHeight));

	TestFalse(TEXT("Target slightly outside the 60-degree half-angle is rejected"),
		UCCB_MeleeSweepTargetingModule::IsHitWithinMeleeArc(Attacker, Forward,
			Attacker + FVector(
				100.0f * FMath::Cos(FMath::DegreesToRadians(61.0f)),
				100.0f * FMath::Sin(FMath::DegreesToRadians(61.0f)), 0.0f),
			MaxRange, CosHalfAngle60, VerticalHalfHeight));

	TestTrue(TEXT("Target overlapping the attacker is accepted regardless of facing"),
		UCCB_MeleeSweepTargetingModule::IsHitWithinMeleeArc(Attacker, Forward,
			Attacker + FVector(0.0f, 0.0f, 20.0f),
			MaxRange, CosHalfAngle60, VerticalHalfHeight));

	TestFalse(TEXT("Lateral target at 90 degrees is rejected by a 60-degree arc"),
		UCCB_MeleeSweepTargetingModule::IsHitWithinMeleeArc(Attacker, Forward,
			Attacker + FVector(0.0f, 100.0f, 0.0f),
			MaxRange, CosHalfAngle60, VerticalHalfHeight));

	return true;
}

#endif
