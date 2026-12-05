// Copyright @Xilan

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/CCB_Tags.h"
#include "SaveGame/CCB_CustomVersion.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Data/CCB_WeaponArchetype.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_WeaponArchetypeBaselineEquivalenceTest,
	"CoreCombat.Archetype.BaselineEquivalenceWithB1",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponArchetypeBaselineEquivalenceTest::RunTest(const FString& Parameters)
{
	struct FExpectedValues
	{
		FGameplayTag Tag;
		float Mass;
		float HipSpeed;
		float AimSpeed;
		bool bSprint;
		float CamMotion;
		float SwayPitch;
		float SwayYaw;
		float SwayFreq;
		float BobVert;
		float BobLat;
		float BobRoll;
		float BobFreq;
		float AimCamMotion;
		float AimSpread;
		float HipSpread;
		float SprintDelay;
		float RecoilCtrl;
		float RecoilStab;
		float GunKick;
		float ViewRatio;
		float AimedFov;
	};

	const TArray<FExpectedValues> ExpectedTable = {
		{ CCB_Tags::Weapon_LightPistol,    0.8f, 0.99f, 0.92f, true,  0.78f, 0.025f, 0.035f, 0.95f, 0.35f, 0.18f, 0.08f, 1.85f, 0.42f, 0.55f, 2.2f, 0.10f, 0.95f, 0.95f, 0.85f, 0.60f, 65.0f },
		{ CCB_Tags::Weapon_Pistol,         1.1f, 0.98f, 0.88f, true,  0.88f, 0.030f, 0.045f, 0.90f, 0.40f, 0.20f, 0.09f, 1.80f, 0.38f, 0.50f, 2.0f, 0.12f, 1.00f, 1.00f, 0.90f, 0.65f, 65.0f },
		{ CCB_Tags::Weapon_SubmachineGun,  2.8f, 0.96f, 0.82f, true,  0.90f, 0.030f, 0.040f, 0.90f, 0.45f, 0.22f, 0.10f, 1.85f, 0.34f, 0.35f, 2.4f, 0.15f, 1.05f, 1.10f, 1.10f, 0.65f, 65.0f },
		{ CCB_Tags::Weapon_AssaultRifle,   3.6f, 0.94f, 0.78f, true,  1.00f, 0.035f, 0.050f, 0.85f, 0.45f, 0.22f, 0.10f, 1.70f, 0.32f, 0.12f, 1.8f, 0.22f, 1.00f, 1.00f, 1.00f, 0.65f, 65.0f },
		{ CCB_Tags::Weapon_Shotgun,        4.2f, 0.92f, 0.70f, true,  1.25f, 0.045f, 0.065f, 0.75f, 0.52f, 0.27f, 0.14f, 1.55f, 0.28f, 2.00f, 4.0f, 0.25f, 1.15f, 1.00f, 1.25f, 0.70f, 65.0f },
		{ CCB_Tags::Weapon_SniperRifle,    5.5f, 0.88f, 0.28f, true,  1.35f, 0.060f, 0.080f, 0.65f, 0.50f, 0.28f, 0.16f, 1.40f, 0.18f, 0.02f, 4.5f, 0.35f, 1.20f, 0.90f, 1.35f, 0.80f, 18.0f },
		{ CCB_Tags::Weapon_HeavyMachineGun,9.5f, 0.78f, 0.32f, false, 1.15f, 0.055f, 0.070f, 0.62f, 0.65f, 0.34f, 0.18f, 1.35f, 0.24f, 0.25f, 3.0f, 0.40f, 1.25f, 1.20f, 1.40f, 0.70f, 65.0f },
		{ CCB_Tags::Weapon_RocketLauncher, 7.0f, 0.82f, 0.35f, true,  1.55f, 0.070f, 0.090f, 0.58f, 0.72f, 0.35f, 0.22f, 1.25f, 0.20f, 0.05f, 1.0f, 0.45f, 1.30f, 1.10f, 1.50f, 0.85f, 65.0f }
	};

	constexpr float Tolerance = 1e-4f;

	for (const FExpectedValues& Exp : ExpectedTable)
	{
		UCCB_WeaponDefinition* Weapon = NewObject<UCCB_WeaponDefinition>();
		Weapon->WeaponTag = Exp.Tag;

		const FCCB_WeaponHandlingConfiguration Resolved = Weapon->GetResolvedHandlingConfiguration();

		const FString TagName = Exp.Tag.ToString();
		TestNearlyEqual(TagName + TEXT(": Mass"), Resolved.WeaponMassKilograms, Exp.Mass, Tolerance);
		TestNearlyEqual(TagName + TEXT(": HipSpeed"), Resolved.MovementSpeedMultiplier, Exp.HipSpeed, Tolerance);
		TestNearlyEqual(TagName + TEXT(": AimSpeed"), Resolved.AimingMovementSpeedMultiplier, Exp.AimSpeed, Tolerance);
		TestEqual(TagName + TEXT(": bCanSprint"), Resolved.bCanSprint, Exp.bSprint);
		TestNearlyEqual(TagName + TEXT(": CamMotion"), Resolved.CameraMotionMultiplier, Exp.CamMotion, Tolerance);
		TestNearlyEqual(TagName + TEXT(": SwayPitch"), Resolved.IdleSwayPitchDegrees, Exp.SwayPitch, Tolerance);
		TestNearlyEqual(TagName + TEXT(": SwayYaw"), Resolved.IdleSwayYawDegrees, Exp.SwayYaw, Tolerance);
		TestNearlyEqual(TagName + TEXT(": SwayFreq"), Resolved.IdleSwayFrequencyHz, Exp.SwayFreq, Tolerance);
		TestNearlyEqual(TagName + TEXT(": BobVert"), Resolved.MovementBobVerticalCentimeters, Exp.BobVert, Tolerance);
		TestNearlyEqual(TagName + TEXT(": BobLat"), Resolved.MovementBobLateralCentimeters, Exp.BobLat, Tolerance);
		TestNearlyEqual(TagName + TEXT(": BobRoll"), Resolved.MovementBobRollDegrees, Exp.BobRoll, Tolerance);
		TestNearlyEqual(TagName + TEXT(": BobFreq"), Resolved.MovementBobFrequencyHz, Exp.BobFreq, Tolerance);
		TestNearlyEqual(TagName + TEXT(": AimCamMotion"), Resolved.AimingCameraMotionMultiplier, Exp.AimCamMotion, Tolerance);
		TestNearlyEqual(TagName + TEXT(": AimSpread"), Resolved.AimedSpreadDegrees, Exp.AimSpread, Tolerance);
		TestNearlyEqual(TagName + TEXT(": HipSpread"), Resolved.HipSpreadDegrees, Exp.HipSpread, Tolerance);
		TestNearlyEqual(TagName + TEXT(": SprintDelay"), Resolved.SprintToFireDelaySeconds, Exp.SprintDelay, Tolerance);
		TestNearlyEqual(TagName + TEXT(": RecoilCtrl"), Resolved.RecoilControlMultiplier, Exp.RecoilCtrl, Tolerance);
		TestNearlyEqual(TagName + TEXT(": RecoilStab"), Resolved.RecoilStabilizationMultiplier, Exp.RecoilStab, Tolerance);
		TestNearlyEqual(TagName + TEXT(": GunKick"), Resolved.GunKickMultiplier, Exp.GunKick, Tolerance);
		TestNearlyEqual(TagName + TEXT(": ViewRatio"), Resolved.ViewKickToGunKickRatio, Exp.ViewRatio, Tolerance);
		TestNearlyEqual(TagName + TEXT(": AimedFov"), Resolved.AimedFieldOfViewDegrees, Exp.AimedFov, Tolerance);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_WeaponArchetypeSparseOverridesTest,
	"CoreCombat.Archetype.SparseOverrides",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponArchetypeSparseOverridesTest::RunTest(const FString& Parameters)
{
	UCCB_WeaponArchetype* Archetype = NewObject<UCCB_WeaponArchetype>();
	Archetype->WeaponCategoryTag = CCB_Tags::Weapon_AssaultRifle;
	Archetype->HandlingDefaults = UCCB_WeaponArchetype::GetDefaultHandlingForTag(CCB_Tags::Weapon_AssaultRifle);

	UCCB_WeaponDefinition* Weapon = NewObject<UCCB_WeaponDefinition>();
	Weapon->Archetype = Archetype;
	Weapon->WeaponTag = CCB_Tags::Weapon_AssaultRifle;

	// Apply sparse overrides to only Mass and HipSpread
	Weapon->HandlingOverrides.bOverride_WeaponMassKilograms = true;
	Weapon->HandlingOverrides.WeaponMassKilograms = 5.25f;

	Weapon->HandlingOverrides.bOverride_HipSpreadDegrees = true;
	Weapon->HandlingOverrides.HipSpreadDegrees = 3.65f;

	const FCCB_WeaponHandlingConfiguration Resolved = Weapon->GetResolvedHandlingConfiguration();

	// Explicitly overridden properties
	TestNearlyEqual(TEXT("Sparse override: Mass applied"), Resolved.WeaponMassKilograms, 5.25f, 1e-4f);
	TestNearlyEqual(TEXT("Sparse override: HipSpread applied"), Resolved.HipSpreadDegrees, 3.65f, 1e-4f);

	// Inherited non-overridden baseline properties
	TestNearlyEqual(TEXT("Inherited: HipSpeed from Archetype"),
		Resolved.MovementSpeedMultiplier, Archetype->HandlingDefaults.MovementSpeedMultiplier, 1e-4f);
	TestNearlyEqual(TEXT("Inherited: AimSpread from Archetype"),
		Resolved.AimedSpreadDegrees, Archetype->HandlingDefaults.AimedSpreadDegrees, 1e-4f);
	TestNearlyEqual(TEXT("Inherited: GunKick from Archetype"),
		Resolved.GunKickMultiplier, Archetype->HandlingDefaults.GunKickMultiplier, 1e-4f);

	return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_WeaponArchetypeDataValidationTest,
	"CoreCombat.Archetype.DataValidationRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponArchetypeDataValidationTest::RunTest(const FString& Parameters)
{
	// 1. Valid Archetype
	{
		UCCB_WeaponArchetype* GoodArchetype = NewObject<UCCB_WeaponArchetype>();
		GoodArchetype->WeaponCategoryTag = CCB_Tags::Weapon_Pistol;
		GoodArchetype->HandlingDefaults = UCCB_WeaponArchetype::GetDefaultHandlingForTag(CCB_Tags::Weapon_Pistol);
		GoodArchetype->DefaultDamageRangeStartMeters = 10.0f;
		GoodArchetype->DefaultDamageRangeEndMeters = 35.0f;
		GoodArchetype->DefaultMinDamageScale = 0.4f;

		FDataValidationContext Context;
		const EDataValidationResult Res = GoodArchetype->IsDataValid(Context);
		TestEqual(TEXT("Valid Archetype passes"), Res, EDataValidationResult::Valid);
		TestEqual(TEXT("Valid Archetype has 0 errors"), Context.GetNumErrors(), 0);
	}

	// 2. Inverted damage falloff
	{
		UCCB_WeaponArchetype* BadArchetype = NewObject<UCCB_WeaponArchetype>();
		BadArchetype->WeaponCategoryTag = CCB_Tags::Weapon_Pistol;
		BadArchetype->HandlingDefaults = UCCB_WeaponArchetype::GetDefaultHandlingForTag(CCB_Tags::Weapon_Pistol);
		BadArchetype->DefaultDamageRangeStartMeters = 40.0f;
		BadArchetype->DefaultDamageRangeEndMeters = 15.0f; // Inverted

		FDataValidationContext Context;
		const EDataValidationResult Res = BadArchetype->IsDataValid(Context);
		TestEqual(TEXT("Inverted range fails"), Res, EDataValidationResult::Invalid);
		TestTrue(TEXT("Inverted range reports errors"), Context.GetNumErrors() > 0);
	}

	// 3. Out-of-bounds MinDamageScale
	{
		UCCB_WeaponArchetype* BadArchetype = NewObject<UCCB_WeaponArchetype>();
		BadArchetype->WeaponCategoryTag = CCB_Tags::Weapon_Pistol;
		BadArchetype->HandlingDefaults = UCCB_WeaponArchetype::GetDefaultHandlingForTag(CCB_Tags::Weapon_Pistol);
		BadArchetype->DefaultMinDamageScale = 1.5f; // Out of [0, 1]

		FDataValidationContext Context;
		const EDataValidationResult Res = BadArchetype->IsDataValid(Context);
		TestEqual(TEXT("Invalid MinScale fails"), Res, EDataValidationResult::Invalid);
		TestTrue(TEXT("Invalid MinScale reports errors"), Context.GetNumErrors() > 0);
	}

	// 4. Invalid Mass (<= 0)
	{
		UCCB_WeaponArchetype* BadArchetype = NewObject<UCCB_WeaponArchetype>();
		BadArchetype->WeaponCategoryTag = CCB_Tags::Weapon_Pistol;
		BadArchetype->HandlingDefaults.WeaponMassKilograms = 0.0f; // Zero mass forbidden

		FDataValidationContext Context;
		const EDataValidationResult Res = BadArchetype->IsDataValid(Context);
		TestEqual(TEXT("Zero mass fails"), Res, EDataValidationResult::Invalid);
		TestTrue(TEXT("Zero mass reports errors"), Context.GetNumErrors() > 0);
	}

	return true;
}
#endif // WITH_EDITOR

#endif // WITH_DEV_AUTOMATION_TESTS
