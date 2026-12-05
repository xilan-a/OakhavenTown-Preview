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

namespace CCB_ValidationTestHelpers
{
	using FScopedWorld = FCCB_ScopedTestWorld;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ValidationDynamicToleranceMathTest,
	"CoreCombat.Validation.DynamicToleranceMath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ValidationDynamicToleranceMathTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ValidationTolerances Tolerances;
	Tolerances.BaseOriginToleranceCm = 60.0f;
	Tolerances.OriginLatencyMarginSeconds = 0.05f;
	Tolerances.AimAngleToleranceDegrees = 6.0f;
	Tolerances.MaxRewindSeconds = 0.30f;
	Tolerances.FutureRequestToleranceSeconds = 0.05f;

	// 1. Static character with 0 latency
	const float TolStaticZeroRTT = Tolerances.ComputeDynamicOriginTolerance(0.0f, 0.0f);
	TestNearlyEqual(TEXT("Static character at 0 RTT origin tolerance is base 60cm"), TolStaticZeroRTT, 60.0f, 1e-4f);

	// 2. Sprinting character (600 cm/s) with 200ms RTT: 60 + 600 * (0.2 + 0.05) = 210cm
	const float TolSprintingHighRTT = Tolerances.ComputeDynamicOriginTolerance(600.0f, 0.20f);
	TestNearlyEqual(TEXT("Sprinting character at 200ms RTT origin tolerance is 210cm"), TolSprintingHighRTT, 210.0f, 1e-4f);

	// 3. Request age limit: min(MaxRewind, RTT * 1.5 + Margin)
	// RTT = 50ms: RTT * 1.5 + 0.05 = 0.125s -> min(0.30, 0.125) = 0.125s
	const float AgeLimitLowRTT = Tolerances.ComputeDynamicRequestAgeLimit(0.05f);
	TestNearlyEqual(TEXT("Low RTT request age limit scales dynamically"), AgeLimitLowRTT, 0.125f, 1e-4f);

	// RTT = 200ms: RTT * 1.5 + 0.05 = 0.35s -> min(0.30, 0.35) = 0.30s (capped by MaxRewindSeconds)
	const float AgeLimitHighRTT = Tolerances.ComputeDynamicRequestAgeLimit(0.20f);
	TestNearlyEqual(TEXT("High RTT request age limit is clamped to MaxRewindSeconds"), AgeLimitHighRTT, 0.30f, 1e-4f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ValidationRejectionCountersTest,
	"CoreCombat.Validation.RejectionCounters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ValidationRejectionCountersTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	CCB_ValidationTestHelpers::FScopedWorld Fixture;
	if (!TestNotNull(TEXT("Transient world created"), Fixture.World)) return false;

	AActor* Owner = Fixture.World->SpawnActor<AActor>();
	UCCB_CombatComponent* Comp = NewObject<UCCB_CombatComponent>(Owner);
	if (!TestNotNull(TEXT("CombatComponent created"), Comp)) return false;

	Comp->ResetRejectionCounts();
	TestEqual(TEXT("Initial origin error count is 0"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::OriginError), 0);

	Comp->RecordValidationRejection(ECCB_ValidationRejectionReason::OriginError, TEXT("Test origin error 1"));
	Comp->RecordValidationRejection(ECCB_ValidationRejectionReason::OriginError, TEXT("Test origin error 2"));
	Comp->RecordValidationRejection(ECCB_ValidationRejectionReason::AngleError, TEXT("Test angle error"));
	Comp->RecordValidationRejection(ECCB_ValidationRejectionReason::TimeError, TEXT("Test time error"));
	Comp->RecordValidationRejection(ECCB_ValidationRejectionReason::RevisionMismatch, TEXT("Test revision error"));

	TestEqual(TEXT("Origin error count matches recorded 2"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::OriginError), 2);
	TestEqual(TEXT("Angle error count matches recorded 1"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::AngleError), 1);
	TestEqual(TEXT("Time error count matches recorded 1"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::TimeError), 1);
	TestEqual(TEXT("Revision mismatch count matches recorded 1"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::RevisionMismatch), 1);
	TestEqual(TEXT("FireRate error count remains 0"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::FireRateError), 0);

	Comp->ResetRejectionCounts();
	TestEqual(TEXT("Reset clears origin error count"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::OriginError), 0);
	TestEqual(TEXT("Reset clears angle error count"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::AngleError), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_ValidationToleranceTests,
	"CoreCombat.Validation.ComponentValidationEndToEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ValidationToleranceTests::RunTest(const FString& Parameters)
{
	(void)Parameters;

	CCB_ValidationTestHelpers::FScopedWorld Fixture;
	if (!TestNotNull(TEXT("Transient combat world is created"), Fixture.World)) return false;

	AActor* Owner = Fixture.World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Combat owner actor is created"), Owner)) return false;

	UCCB_CombatComponent* Comp = NewObject<UCCB_CombatComponent>(Owner);
	Comp->RegisterComponent();

	// Construct test attack and weapon definition
	UCCB_WeaponDefinition* Weapon = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	Weapon->WeaponTag = CCB_Tags::Weapon_AssaultRifle;
	Weapon->WeaponRevision = 1;

	UCCB_AttackDefinition* Attack = NewObject<UCCB_AttackDefinition>(Weapon);
	Attack->AttackTag = CCB_Tags::Attack_Hitscan_Primary;
	Attack->TargetingModule = NewObject<UCCB_HitscanTargetingModule>(Attack);
	Attack->CooldownSeconds = 0.05f;

	FCCB_AttackBinding Binding;
	Binding.InputTag = CCB_Tags::Input_Primary;
	Binding.AttackDefinition = Attack;
	Weapon->AttackBindings.Add(Binding);

	Comp->SetWeaponDefinition(Weapon);
	Comp->ResetRejectionCounts();
	Comp->SetSimulatedRTT(0.10f); // 100ms simulated RTT

	// 注入测试用例所期望的严格校验容差阈值（默认配置为宽松的 350cm / 60deg / 0.60s 生产参数）
	FCCB_ValidationTolerances TestTolerances;
	TestTolerances.BaseOriginToleranceCm = 60.0f;
	TestTolerances.OriginLatencyMarginSeconds = 0.05f;
	TestTolerances.AimAngleToleranceDegrees = 6.0f;
	TestTolerances.MaxRewindSeconds = 0.30f;
	TestTolerances.FutureRequestToleranceSeconds = 0.05f;
	Comp->SetValidationTolerances(TestTolerances);

	FVector EyeLocation;
	FRotator EyeRotation;
	Owner->GetActorEyesViewPoint(EyeLocation, EyeRotation);
	const double ServerTime = Comp->GetSynchronizedServerTimeSeconds();

	// Case 1: Normal request within dynamic tolerances -> Passes
	{
		FCCB_AttackRequest Request;
		Request.AttackTag = CCB_Tags::Attack_Hitscan_Primary;
		Request.ClientSequence = 1;
		Request.FireSessionId = 100;
		Request.ShotIndexInSession = 1;
		Request.AimSampleSequence = 1;
		Request.WeaponRevision = 1;
		Request.ClientWorldTimeSeconds = ServerTime - 0.05; // 50ms ago
		Request.AimOrigin = EyeLocation;
		Request.AimDirection = EyeRotation.Vector();

		UCCB_AttackDefinition* ValidatedAttack = nullptr;
		FCCB_AttackResult FailureResult;
		const bool bValid = Comp->ValidateServerRequest(CCB_Tags::Input_Primary, Request, ValidatedAttack, FailureResult);

		TestTrue(TEXT("Legitimate request passes validation"), bValid);
		TestEqual(TEXT("No rejections recorded for legitimate request"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::OriginError), 0);
	}

	// Case 2: Origin deviation of 200cm (> dynamic tolerance 60cm for static actor) -> Rejected with OriginError
	{
		FCCB_AttackRequest Request;
		Request.AttackTag = CCB_Tags::Attack_Hitscan_Primary;
		Request.ClientSequence = 2;
		Request.FireSessionId = 100;
		Request.ShotIndexInSession = 2;
		Request.AimSampleSequence = 2;
		Request.WeaponRevision = 1;
		Request.ClientWorldTimeSeconds = ServerTime - 0.05;
		Request.AimOrigin = EyeLocation + FVector(200.0, 0.0, 0.0); // 200cm away
		Request.AimDirection = EyeRotation.Vector();

		UCCB_AttackDefinition* ValidatedAttack = nullptr;
		FCCB_AttackResult FailureResult;
		const bool bValid = Comp->ValidateServerRequest(CCB_Tags::Input_Primary, Request, ValidatedAttack, FailureResult);

		TestFalse(TEXT("Origin deviation of 200cm is rejected"), bValid);
		TestEqual(TEXT("OriginError count incremented to 1"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::OriginError), 1);
	}

	// Case 3: Aim angle deviation of 15 degrees (> 6.0 deg tolerance) -> Rejected with AngleError
	{
		FCCB_AttackRequest Request;
		Request.AttackTag = CCB_Tags::Attack_Hitscan_Primary;
		Request.ClientSequence = 3;
		Request.FireSessionId = 100;
		Request.ShotIndexInSession = 3;
		Request.AimSampleSequence = 3;
		Request.WeaponRevision = 1;
		Request.ClientWorldTimeSeconds = ServerTime - 0.05;
		Request.AimOrigin = EyeLocation;
		Request.AimDirection = (EyeRotation + FRotator(0.0f, 15.0f, 0.0f)).Vector(); // 15 deg yaw offset

		UCCB_AttackDefinition* ValidatedAttack = nullptr;
		FCCB_AttackResult FailureResult;
		const bool bValid = Comp->ValidateServerRequest(CCB_Tags::Input_Primary, Request, ValidatedAttack, FailureResult);

		TestFalse(TEXT("Angle deviation of 15 degrees is rejected"), bValid);
		TestEqual(TEXT("AngleError count incremented to 1"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::AngleError), 1);
	}

	// Case 4: Expired timestamp (500ms ago > 300ms MaxRewind) -> Rejected with TimeError
	{
		FCCB_AttackRequest Request;
		Request.AttackTag = CCB_Tags::Attack_Hitscan_Primary;
		Request.ClientSequence = 4;
		Request.FireSessionId = 100;
		Request.ShotIndexInSession = 4;
		Request.AimSampleSequence = 4;
		Request.WeaponRevision = 1;
		Request.ClientWorldTimeSeconds = ServerTime - 0.50; // 500ms ago
		Request.AimOrigin = EyeLocation;
		Request.AimDirection = EyeRotation.Vector();

		UCCB_AttackDefinition* ValidatedAttack = nullptr;
		FCCB_AttackResult FailureResult;
		const bool bValid = Comp->ValidateServerRequest(CCB_Tags::Input_Primary, Request, ValidatedAttack, FailureResult);

		TestFalse(TEXT("Timestamp older than dynamic age limit is rejected"), bValid);
		TestEqual(TEXT("TimeError count incremented to 1"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::TimeError), 1);
	}

	// Case 5: Weapon revision mismatch (Request=99 vs Server=1) -> Rejected with RevisionMismatch
	{
		FCCB_AttackRequest Request;
		Request.AttackTag = CCB_Tags::Attack_Hitscan_Primary;
		Request.ClientSequence = 5;
		Request.FireSessionId = 100;
		Request.ShotIndexInSession = 5;
		Request.AimSampleSequence = 5;
		Request.WeaponRevision = 99; // Mismatched revision
		Request.ClientWorldTimeSeconds = ServerTime - 0.05;
		Request.AimOrigin = EyeLocation;
		Request.AimDirection = EyeRotation.Vector();

		UCCB_AttackDefinition* ValidatedAttack = nullptr;
		FCCB_AttackResult FailureResult;
		const bool bValid = Comp->ValidateServerRequest(CCB_Tags::Input_Primary, Request, ValidatedAttack, FailureResult);

		TestFalse(TEXT("Revision mismatch is rejected"), bValid);
		TestEqual(TEXT("RevisionMismatch count incremented to 1"), Comp->GetRejectionCount(ECCB_ValidationRejectionReason::RevisionMismatch), 1);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
