// Copyright @Xilan
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/CCB_CombatComponent.h"
#include "Data/CCB_AttackDefinition.h"
#include "Types/CCB_CombatTypes.h"
#include "Types/CCB_Tags.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Tests/CCB_ScopedTestWorld.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Modules/CCB_BuiltinModules.h"

namespace CCB_RecoilTestHelpers
{
	using FScopedWorld = FCCB_ScopedTestWorld;
}

/**
 * Validates that CCB_ComputeRecoilStep produces bit-for-bit identical results to
 * UCCB_CameraRecoilPresentationModule::CalculateRecoilKick across 30 consecutive shots.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_RecoilPureModelEquivalenceTest,
	"CoreCombat.Recoil.PureModelEquivalence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RecoilPureModelEquivalenceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCCB_CameraRecoilPresentationModule* RecoilModule = NewObject<UCCB_CameraRecoilPresentationModule>(GetTransientPackage());
	RecoilModule->VerticalRecoilMinDegrees = 1.0f;
	RecoilModule->VerticalRecoilMaxDegrees = 2.0f;
	RecoilModule->VerticalRecoilPerShotDegrees = 0.1f;
	RecoilModule->MaxVerticalRecoilDegrees = 5.0f;
	RecoilModule->HorizontalRecoilMinDegrees = -0.8f;
	RecoilModule->HorizontalRecoilMaxDegrees = 1.2f;
	RecoilModule->HorizontalRecoilBias = 0.25f;
	RecoilModule->HorizontalRecoilPerShotDegrees = 0.05f;
	RecoilModule->MaxHorizontalRecoilDegrees = 3.0f;
	RecoilModule->RandomPitchJitterDegrees = 0.15f;
	RecoilModule->RandomYawJitterDegrees = 0.2f;
	RecoilModule->AimingMultiplier = 0.6f;
	RecoilModule->HipFireMultiplier = 1.2f;

	UCCB_WeaponDefinition* Weapon = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	Weapon->WeaponTag = CCB_Tags::Weapon_AssaultRifle;
	Weapon->HandlingConfiguration.WeaponMassKilograms = 3.6f;
	Weapon->HandlingConfiguration.RecoilControlMultiplier = 0.85f;
	Weapon->HandlingConfiguration.RecoilStabilizationMultiplier = 0.75f;

	FCCB_AttackContext Context;
	Context.WeaponDefinition = Weapon;

	const FCCB_WeaponHandlingConfiguration ResolvedHandling = Weapon->GetResolvedHandlingConfiguration();

	FCCB_RecoilModelConfiguration Config;
	Config.VerticalRecoilMinDegrees = RecoilModule->VerticalRecoilMinDegrees;
	Config.VerticalRecoilMaxDegrees = RecoilModule->VerticalRecoilMaxDegrees;
	Config.VerticalRecoilPerShotDegrees = RecoilModule->VerticalRecoilPerShotDegrees;
	Config.MaxVerticalRecoilDegrees = RecoilModule->MaxVerticalRecoilDegrees;
	Config.HorizontalRecoilMinDegrees = RecoilModule->HorizontalRecoilMinDegrees;
	Config.HorizontalRecoilMaxDegrees = RecoilModule->HorizontalRecoilMaxDegrees;
	Config.HorizontalRecoilBias = RecoilModule->HorizontalRecoilBias;
	Config.HorizontalRecoilPerShotDegrees = RecoilModule->HorizontalRecoilPerShotDegrees;
	Config.MaxHorizontalRecoilDegrees = RecoilModule->MaxHorizontalRecoilDegrees;
	Config.RandomPitchJitterDegrees = RecoilModule->RandomPitchJitterDegrees;
	Config.RandomYawJitterDegrees = RecoilModule->RandomYawJitterDegrees;
	Config.AimingMultiplier = RecoilModule->AimingMultiplier;
	Config.HipFireMultiplier = RecoilModule->HipFireMultiplier;
	Config.RecoilControlMultiplier = ResolvedHandling.RecoilControlMultiplier;
	Config.RecoilStabilizationMultiplier = ResolvedHandling.RecoilStabilizationMultiplier;

	// Verify 30 consecutive shots under both HipFire and Aiming
	for (int32 ShotIdx = 0; ShotIdx < 30; ++ShotIdx)
	{
		for (int32 AimIdx = 0; AimIdx < 2; ++AimIdx)
		{
			const bool bAiming = (AimIdx == 1);
			FCCB_AttackResult Result;
			Result.ResultCode = ECCB_AttackResultCode::Success;
			Result.ConsecutiveShotIndex = ShotIdx;
			Result.AuthoritativeShotSequence = 100 + ShotIdx;
			Result.bWasAiming = bAiming;

			float ModulePitch = 0.0f;
			float ModuleYaw = 0.0f;
			RecoilModule->CalculateRecoilKick(Context, Result, ModulePitch, ModuleYaw);

			const uint32 Seed = UCCB_CameraRecoilPresentationModule::CalculateShotSeed(Context, Result);

			FCCB_RecoilState State;
			State.bIsAiming = bAiming;

			float PurePitch = 0.0f;
			float PureYaw = 0.0f;
			CCB_ComputeRecoilStep(ShotIdx, Seed, Config, State, PurePitch, PureYaw);

			TestNearlyEqual(
				FString::Printf(TEXT("Shot %d Aim %d Pitch equivalence"), ShotIdx, AimIdx),
				ModulePitch, PurePitch, 1e-5f);
			TestNearlyEqual(
				FString::Printf(TEXT("Shot %d Aim %d Yaw equivalence"), ShotIdx, AimIdx),
				ModuleYaw, PureYaw, 1e-5f);
		}
	}

	return true;
}

/**
 * Validates partial counter-recoil compensation:
 * Recoil 5.0 deg, user pulls down 3.0 deg -> Remaining view recovery is 2.0 deg.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_RecoilCounterRecoilPartialTest,
	"CoreCombat.Recoil.CounterRecoilPartial",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RecoilCounterRecoilPartialTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	CCB_RecoilTestHelpers::FScopedWorld Fixture;
	if (!TestNotNull(TEXT("World created"), Fixture.World)) return false;

	AActor* Owner = Fixture.World->SpawnActor<AActor>();
	UCCB_CombatComponent* Comp = NewObject<UCCB_CombatComponent>(Owner);
	Comp->RegisterComponent();

	// Inject 5.0 deg view recoil
	Comp->SetTestRecoilRemaining(5.0f, 0.0f);
	Comp->SetUserRecoilCompensation(true, false);

	// User pulls down 3.0 deg (-3.0 deg pitch change)
	Comp->AccumulateUserCounterRecoil(-3.0f, 0.0f);

	TestNearlyEqual(TEXT("Remaining pitch recovery after 3.0 deg pull-down is 2.0 deg"),
		Comp->GetLocalRecoilPitchRemaining(), 2.0f, 1e-4f);

	// Incremental pull (e.g. mouse or gamepad frames): 10 steps of -0.1 deg = -1.0 deg total
	for (int32 i = 0; i < 10; ++i)
	{
		Comp->AccumulateUserCounterRecoil(-0.1f, 0.0f);
	}

	TestNearlyEqual(TEXT("Remaining pitch recovery after incremental 1.0 deg pull is 1.0 deg"),
		Comp->GetLocalRecoilPitchRemaining(), 1.0f, 1e-4f);

	return true;
}

/**
 * Validates overcompensation clamping:
 * Recoil 5.0 deg, user pulls down 6.0 deg -> Remaining view recovery clamped to 0.0 deg (never negative).
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_RecoilCounterRecoilOvercompensationTest,
	"CoreCombat.Recoil.CounterRecoilOvercompensation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RecoilCounterRecoilOvercompensationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	CCB_RecoilTestHelpers::FScopedWorld Fixture;
	if (!TestNotNull(TEXT("World created"), Fixture.World)) return false;

	AActor* Owner = Fixture.World->SpawnActor<AActor>();
	UCCB_CombatComponent* Comp = NewObject<UCCB_CombatComponent>(Owner);
	Comp->RegisterComponent();

	Comp->SetTestRecoilRemaining(5.0f, 0.0f);
	Comp->SetUserRecoilCompensation(true, false);

	// User over-pulls down 6.0 deg
	Comp->AccumulateUserCounterRecoil(-6.0f, 0.0f);

	TestNearlyEqual(TEXT("Remaining pitch recovery clamps to 0.0 deg on overcompensation"),
		Comp->GetLocalRecoilPitchRemaining(), 0.0f, 1e-4f);

	// User pulls up (+2.0 deg): should not increase remaining recoil
	Comp->AccumulateUserCounterRecoil(2.0f, 0.0f);
	TestNearlyEqual(TEXT("Pulling up does not increase remaining recoil"),
		Comp->GetLocalRecoilPitchRemaining(), 0.0f, 1e-4f);

	return true;
}

/**
 * Validates horizontal counter-recoil compensation when bCompensateYawUserPull is enabled.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_RecoilCounterRecoilYawTest,
	"CoreCombat.Recoil.CounterRecoilYaw",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RecoilCounterRecoilYawTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	CCB_RecoilTestHelpers::FScopedWorld Fixture;
	if (!TestNotNull(TEXT("World created"), Fixture.World)) return false;

	AActor* Owner = Fixture.World->SpawnActor<AActor>();
	UCCB_CombatComponent* Comp = NewObject<UCCB_CombatComponent>(Owner);
	Comp->RegisterComponent();

	Comp->SetUserRecoilCompensation(true, true);

	// Case 1: Gun kicked right (+3.0 deg), user pushes left (-1.0 deg)
	Comp->SetTestRecoilRemaining(0.0f, 3.0f);
	Comp->AccumulateUserCounterRecoil(0.0f, -1.0f);
	TestNearlyEqual(TEXT("Right kick compensated by left input: 3 - 1 = 2"),
		Comp->GetLocalRecoilYawRemaining(), 2.0f, 1e-4f);

	// Over-compensation: user pushes left another -3.0 deg -> clamped to 0.0
	Comp->AccumulateUserCounterRecoil(0.0f, -3.0f);
	TestNearlyEqual(TEXT("Right kick overcompensated clamps to 0"),
		Comp->GetLocalRecoilYawRemaining(), 0.0f, 1e-4f);

	// Case 2: Gun kicked left (-3.0 deg), user pushes right (+1.0 deg)
	Comp->SetTestRecoilRemaining(0.0f, -3.0f);
	Comp->AccumulateUserCounterRecoil(0.0f, 1.0f);
	TestNearlyEqual(TEXT("Left kick compensated by right input: -3 + 1 = -2"),
		Comp->GetLocalRecoilYawRemaining(), -2.0f, 1e-4f);

	// Over-compensation: user pushes right another +3.0 deg -> clamped to 0.0
	Comp->AccumulateUserCounterRecoil(0.0f, 3.0f);
	TestNearlyEqual(TEXT("Left kick overcompensated clamps to 0"),
		Comp->GetLocalRecoilYawRemaining(), 0.0f, 1e-4f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
