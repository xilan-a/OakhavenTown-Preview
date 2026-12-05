#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/CCB_AttackDefinition.h"
#include "Types/CCB_Tags.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Components/CCB_LagCompensationComponent.h"
#include "Modules/CCB_BuiltinModules.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_AttackDefinitionValidationTest,
	"CoreCombat.Definitions.AttackValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AttackDefinitionValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCCB_AttackDefinition* Attack = NewObject<UCCB_AttackDefinition>(
		GetTransientPackage());
	if (!TestNotNull(TEXT("Transient attack definition is created"), Attack))
	{
		return false;
	}
	Attack->AttackTag = CCB_Tags::Attack_Hitscan_Primary;

	FText FailureReason;
	TestFalse(TEXT("Attack without targeting module is invalid"),
		Attack->IsDefinitionValid(FailureReason));
	TestFalse(TEXT("Missing targeting module returns a useful reason"),
		FailureReason.IsEmpty());

	Attack->TargetingModule = NewObject<UCCB_HitscanTargetingModule>(Attack);
	if (!TestNotNull(TEXT("Native hitscan targeting module is created"),
		Attack->TargetingModule.Get()))
	{
		return false;
	}

	FailureReason = FText::FromString(TEXT("stale failure"));
	TestTrue(TEXT("Attack with one native targeting module is valid"),
		Attack->IsDefinitionValid(FailureReason));
	TestTrue(TEXT("Successful validation clears the failure reason"),
		FailureReason.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_WeaponDefinitionLookupTest,
	"CoreCombat.Definitions.WeaponLookup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponDefinitionLookupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCCB_WeaponDefinition* Weapon = NewObject<UCCB_WeaponDefinition>(
		GetTransientPackage());
	UCCB_AttackDefinition* PrimaryAttack = NewObject<UCCB_AttackDefinition>(Weapon);
	UCCB_AttackDefinition* HeavyAttack = NewObject<UCCB_AttackDefinition>(Weapon);
	UCCB_AttackDefinition* AimedThrowAttack =
		NewObject<UCCB_AttackDefinition>(Weapon);
	if (!TestNotNull(TEXT("Transient weapon definition is created"), Weapon)
		|| !TestNotNull(TEXT("Primary attack definition is created"), PrimaryAttack)
		|| !TestNotNull(TEXT("Heavy attack definition is created"), HeavyAttack)
		|| !TestNotNull(TEXT("Aimed throw definition is created"), AimedThrowAttack))
	{
		return false;
	}

	PrimaryAttack->AttackTag = CCB_Tags::Attack_Melee_Light;
	HeavyAttack->AttackTag = CCB_Tags::Attack_Melee_Heavy;
	AimedThrowAttack->AttackTag = CCB_Tags::Attack_Projectile_Throw;

	FCCB_AttackBinding& PrimaryBinding = Weapon->AttackBindings.AddDefaulted_GetRef();
	PrimaryBinding.InputTag = CCB_Tags::Input_Primary;
	PrimaryBinding.AttackDefinition = PrimaryAttack;
	PrimaryBinding.AimedAttackDefinition = AimedThrowAttack;
	PrimaryBinding.AimRequirement = ECCB_AttackAimRequirement::NotAiming;
	FCCB_AttackBinding& HeavyBinding = Weapon->AttackBindings.AddDefaulted_GetRef();
	HeavyBinding.InputTag = CCB_Tags::Input_Heavy;
	HeavyBinding.AttackDefinition = HeavyAttack;
	FCCB_AttackBinding& ThrowBinding = Weapon->AttackBindings.AddDefaulted_GetRef();
	ThrowBinding.InputTag = CCB_Tags::Input_Throw;
	ThrowBinding.AttackDefinition = AimedThrowAttack;
	ThrowBinding.AimRequirement = ECCB_AttackAimRequirement::Aiming;

	TestTrue(TEXT("Input tag resolves the exact primary attack"),
		Weapon->FindAttackForInputTag(CCB_Tags::Input_Primary) == PrimaryAttack);
	TestTrue(TEXT("Input tag resolves the exact heavy attack"),
		Weapon->FindAttackForInputTag(CCB_Tags::Input_Heavy) == HeavyAttack);
	TestTrue(TEXT("Attack tag resolves the exact light attack"),
		Weapon->FindAttackByTag(CCB_Tags::Attack_Melee_Light) == PrimaryAttack);
	TestTrue(TEXT("Attack tag resolves the exact heavy attack"),
		Weapon->FindAttackByTag(CCB_Tags::Attack_Melee_Heavy) == HeavyAttack);
	TestNull(TEXT("Aimed-only input is unavailable outside aim mode"),
		Weapon->FindAttackForInputTag(CCB_Tags::Input_Throw));
	TestTrue(TEXT("Aimed input resolves the throw attack while aiming"),
		Weapon->FindAttackForInputTagForAimState(
			CCB_Tags::Input_Throw, true) == AimedThrowAttack);
	TestTrue(TEXT("Primary input swaps to its aimed attack while aiming"),
		Weapon->FindAttackForInputTagForAimState(
			CCB_Tags::Input_Primary, true) == AimedThrowAttack);
	TestTrue(TEXT("Attack tag lookup remains independent from aim state"),
		Weapon->FindAttackByTag(
			CCB_Tags::Attack_Projectile_Throw) == AimedThrowAttack);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_WeaponHandlingTest,
	"CoreCombat.Definitions.WeaponHandling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponHandlingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_WeaponHandlingConfiguration Handling;
	Handling.MovementSpeedMultiplier = 0.92f;
	Handling.AimingMovementSpeedMultiplier = 0.68f;
	TestEqual(TEXT("Hip movement uses the carried-weight multiplier"),
		Handling.ResolveMovementSpeedMultiplier(0.0f), 0.92f, 0.001f);
	TestEqual(TEXT("ADS movement uses the aimed multiplier"),
		Handling.ResolveMovementSpeedMultiplier(1.0f), 0.68f, 0.001f);
	TestEqual(TEXT("Movement speed blends continuously through ADS"),
		Handling.ResolveMovementSpeedMultiplier(0.5f), 0.80f, 0.001f);

	Handling.bCanSprint = true;
	Handling.bCanSprintWhileAiming = false;
	TestTrue(TEXT("A sprint-capable weapon allows hip sprinting"),
		Handling.AllowsSprinting(0.0f));
	TestFalse(TEXT("The same weapon blocks sprinting while aiming"),
		Handling.AllowsSprinting(1.0f));
	Handling.bCanSprintWhileAiming = true;
	TestTrue(TEXT("Explicit aimed sprint permission is honored"),
		Handling.AllowsSprinting(1.0f));
	Handling.bCanSprint = false;
	TestFalse(TEXT("A heavy weapon can disable sprinting entirely"),
		Handling.AllowsSprinting(0.0f));

	UCCB_WeaponDefinition* LightPistol =
		NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	UCCB_WeaponDefinition* HeavyMachineGun =
		NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	if (!TestNotNull(TEXT("Light-pistol preset weapon is created"), LightPistol)
		|| !TestNotNull(TEXT("HMG preset weapon is created"), HeavyMachineGun))
	{
		return false;
	}
	LightPistol->WeaponTag = CCB_Tags::Weapon_LightPistol;
	HeavyMachineGun->WeaponTag = CCB_Tags::Weapon_HeavyMachineGun;
	const FCCB_WeaponHandlingConfiguration LightHandling =
		LightPistol->GetResolvedHandlingConfiguration();
	const FCCB_WeaponHandlingConfiguration HeavyHandling =
		HeavyMachineGun->GetResolvedHandlingConfiguration();
	TestTrue(TEXT("The HMG preset is heavier than the light pistol preset"),
		HeavyHandling.WeaponMassKilograms > LightHandling.WeaponMassKilograms);
	TestTrue(TEXT("The light pistol preset preserves more hip movement speed"),
		LightHandling.MovementSpeedMultiplier
			> HeavyHandling.MovementSpeedMultiplier);
	TestTrue(TEXT("The light pistol preset allows sprinting"),
		LightHandling.bCanSprint);
	TestFalse(TEXT("The HMG preset disables sprinting"),
		HeavyHandling.bCanSprint);

	UCCB_WeaponDefinition* CustomMassWeapon =
		NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	if (!TestNotNull(TEXT("Custom-mass weapon is created"), CustomMassWeapon))
	{
		return false;
	}
	CustomMassWeapon->WeaponTag = CCB_Tags::Weapon_AssaultRifle;
	CustomMassWeapon->HandlingConfiguration.WeaponMassKilograms = 4.0f;
	CustomMassWeapon->HandlingConfiguration.MovementSpeedMultiplier = 0.91f;
	const FCCB_WeaponHandlingConfiguration CustomMassHandling =
		CustomMassWeapon->GetResolvedHandlingConfiguration();
	TestEqual(TEXT("Custom mass preserves an explicitly authored movement multiplier"),
		CustomMassHandling.MovementSpeedMultiplier, 0.91f, 0.001f);
	TestEqual(TEXT("Custom mass still receives the rifle aimed spread default"),
		CustomMassHandling.AimedSpreadDegrees, 0.12f, 0.001f);
	TestEqual(TEXT("Custom mass still receives the rifle hip spread default"),
		CustomMassHandling.HipSpreadDegrees, 1.8f, 0.001f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_HitscanSpreadTest,
	"CoreCombat.Targeting.HitscanDeterministicSpread",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_HitscanSpreadTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCCB_HitscanTargetingModule* Module =
		NewObject<UCCB_HitscanTargetingModule>(GetTransientPackage());
	UCCB_AttackDefinition* Attack =
		NewObject<UCCB_AttackDefinition>(GetTransientPackage());
	UCCB_WeaponDefinition* Weapon =
		NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	if (!TestNotNull(TEXT("Hitscan spread module is created"), Module)
		|| !TestNotNull(TEXT("Spread test attack is created"), Attack)
		|| !TestNotNull(TEXT("Spread test weapon is created"), Weapon))
	{
		return false;
	}

	Module->HipSpreadHalfAngleDegrees = 1.0f;
	Module->AimedSpreadHalfAngleDegrees = 0.25f;
	Module->MovementSpreadHalfAngleDegrees = 2.0f;
	Module->SpreadPerConsecutiveShotDegrees = 0.5f;
	Module->MaximumConsecutiveSpreadDegrees = 1.5f;
	Module->FullMovementSpeedCentimetersPerSecond = 600.0f;
	const float MovementAlphaAt300 = (300.0f - 111.0f) / (600.0f - 111.0f);
	TestEqual(TEXT("Hip, thresholded movement and bloom spread combine"),
		Module->CalculateSpreadHalfAngleDegrees(false, 300.0f, 4),
		1.0f + MovementAlphaAt300 * 2.0f + 1.5f, 0.001f);
	TestEqual(TEXT("Aiming replaces only the base spread"),
		Module->CalculateSpreadHalfAngleDegrees(true, 300.0f, 4),
		0.25f + MovementAlphaAt300 * 2.0f + 1.5f, 0.001f);
	TestTrue(TEXT("Full-speed movement increases first-shot spread"),
		Module->CalculateSpreadHalfAngleDegrees(false, 600.0f, 0)
			> Module->CalculateSpreadHalfAngleDegrees(false, 0.0f, 0));
	Module->MovementSpreadNoPenaltySpeedCentimetersPerSecond = 111.0f;
	TestEqual(TEXT("Movement at the no-penalty threshold adds no spread"),
		Module->CalculateSpreadHalfAngleDegrees(false, 111.0f, 0),
		1.0f, 0.001f);
	TestEqual(TEXT("Movement below the no-penalty threshold adds no spread"),
		Module->CalculateSpreadHalfAngleDegrees(false, 90.0f, 0),
		1.0f, 0.001f);
	TestTrue(TEXT("Movement immediately above the threshold starts adding spread"),
		Module->CalculateSpreadHalfAngleDegrees(false, 112.0f, 0) > 1.0f);
	TestEqual(TEXT("Movement penalty interpolates above the threshold"),
		Module->CalculateSpreadHalfAngleDegrees(false, 355.5f, 0),
		2.0f, 0.001f);
	TestEqual(TEXT("Full movement speed applies the complete movement spread"),
		Module->CalculateSpreadHalfAngleDegrees(false, 600.0f, 0),
		3.0f, 0.001f);
	TestTrue(TEXT("Crouched movement spread bypass is enabled by default"),
		Module->bIgnoreMovementSpreadWhileCrouched);
	Module->InAirSpreadPenaltyDegrees = 3.5f;
	Module->bApplyInAirSpreadPenalty = true;
	TestEqual(TEXT("In-air spread applies when airborne"),
		Module->CalculateSpreadHalfAngleDegreesFromBloom(0.0f, 0.0f, 0.0f, true),
		4.5f, 0.001f);
	TestEqual(TEXT("In-air spread penalty is reduced when aiming"),
		Module->CalculateSpreadHalfAngleDegreesFromBloom(1.0f, 0.0f, 0.0f, true),
		0.25f + 1.75f, 0.001f);
	TestTrue(TEXT("Targets without rewind history can use current-frame collision"),
		UCCB_HitscanTargetingModule::CanUseCurrentFrameFallback(
			false, ECCB_HitscanRewindResult::Miss));
	TestTrue(TEXT("Unavailable rewind data can use current-frame collision"),
		UCCB_HitscanTargetingModule::CanUseCurrentFrameFallback(
			true, ECCB_HitscanRewindResult::Unavailable));
	TestFalse(TEXT("A valid historical miss cannot use current-frame collision"),
		UCCB_HitscanTargetingModule::CanUseCurrentFrameFallback(
			true, ECCB_HitscanRewindResult::Miss));
	TestFalse(TEXT("Hitscan debug trajectories are opt-in by default"),
		Module->bDrawDebugTrajectory);
	Module->HipSpreadHalfAngleDegrees = 45.0f;
	Module->MovementSpreadHalfAngleDegrees = 45.0f;
	Module->SpreadPerConsecutiveShotDegrees = 45.0f;
	Module->MaximumConsecutiveSpreadDegrees = 45.0f;
	TestEqual(TEXT("Combined spread never points behind the shooter"),
		Module->CalculateSpreadHalfAngleDegrees(false, 600.0f, 1),
		89.0f, 0.001f);
	Module->HipSpreadHalfAngleDegrees = 1.0f;
	Module->MovementSpreadHalfAngleDegrees = 2.0f;
	Module->SpreadPerConsecutiveShotDegrees = 0.5f;
	Module->MaximumConsecutiveSpreadDegrees = 1.5f;

	Attack->AttackTag = CCB_Tags::Attack_Hitscan_Automatic;
	Weapon->WeaponTag = CCB_Tags::Weapon_SubmachineGun;
	FCCB_AttackContext Context;
	Context.AttackDefinition = Attack;
	Context.WeaponDefinition = Weapon;
	Context.Request.AimDirection = FVector::ForwardVector;
	Context.Request.ClientSequence = 17;
	Context.AuthoritativeShotSequence = 29;
	Context.ConsecutiveShotIndex = 3;
	Context.bWasAiming = true;
	const FVector FirstDirection = Module->ResolveShotDirection(Context);
	const FVector RepeatedDirection = Module->ResolveShotDirection(Context);
	TestTrue(TEXT("Identical authoritative shot metadata is deterministic"),
		FirstDirection.Equals(RepeatedDirection, UE_KINDA_SMALL_NUMBER));

	// Automatic fire prediction must use the stable session/shot key.  Aim
	// samples and transport sequences can legitimately differ between the
	// predicted request and the authoritative timer callback.
	Context.Request.FireSessionId = 0xCCB12345u;
	Context.Request.ShotIndexInSession = 2u;
	Context.Request.ClientSequence = 101u;
	Context.Request.AimSampleSequence = 7u;
	Context.AuthoritativeShotSequence = 29u;
	Context.Request.AimDirection = FVector::ForwardVector;
	Context.bHasResolvedShotDirection = false;
	const FVector SessionDirectionA = Module->ResolveShotDirection(Context);

	Context.Request.ClientSequence = 901u;
	Context.Request.AimSampleSequence = 7001u;
	Context.AuthoritativeShotSequence = 9029u;
	const FVector SessionDirectionB = Module->ResolveShotDirection(Context);
	TestTrue(TEXT("Automatic-fire spread is stable across transport and aim-sample sequences"),
		SessionDirectionA.Equals(SessionDirectionB, UE_KINDA_SMALL_NUMBER));

	Context.Request.ShotIndexInSession = 3u;
	const FVector NextSessionDirection = Module->ResolveShotDirection(Context);
	TestFalse(TEXT("A subsequent automatic-fire shot receives a distinct spread sample"),
		SessionDirectionA.Equals(NextSessionDirection, UE_KINDA_SMALL_NUMBER));

	Context.ResolvedShotDirection = FirstDirection;
	Context.bHasResolvedShotDirection = true;
	Context.Request.AimDirection = FVector::RightVector;
	Context.AuthoritativeShotSequence = 30;
	const FVector CachedDirection = Module->ResolveShotDirection(Context);
	TestTrue(TEXT("Resolved shot cache prevents a second spread application"),
		FirstDirection.Equals(CachedDirection, UE_KINDA_SMALL_NUMBER));

	const float MaximumCone = Module->ResolveSpreadHalfAngleDegrees(Context);
	const float ActualAngle = FMath::RadiansToDegrees(FMath::Acos(
		FMath::Clamp(FVector::DotProduct(FVector::ForwardVector,
			FirstDirection), -1.0f, 1.0f)));
	TestTrue(TEXT("Resolved direction remains inside the configured cone"),
		ActualAngle <= MaximumCone + 0.001f);

	Context.bHasResolvedShotDirection = false;
	Context.Request.FireSessionId = 0u;
	Context.Request.ShotIndexInSession = 0u;
	Context.Request.ClientSequence = 17u;
	Context.Request.AimSampleSequence = 0u;
	Context.Request.AimDirection = FVector::ForwardVector;
	Context.AuthoritativeShotSequence = 30u;
	const FVector NextDirection = Module->ResolveShotDirection(Context);
	TestFalse(TEXT("Different server shot sequences vary the direction"),
		FirstDirection.Equals(NextDirection, UE_KINDA_SMALL_NUMBER));

	UCCB_ShotgunTargetingModule* ShotgunModule =
		NewObject<UCCB_ShotgunTargetingModule>(GetTransientPackage());
	ShotgunModule->FixedPelletPattern = {FVector2D(1.0f, 0.0f)};
	ShotgunModule->PatternHalfAngleDegrees = 5.0f;
	ShotgunModule->HipSpreadHalfAngleDegrees = 20.0f;
	FCCB_AttackContext ShotgunContext;
	ShotgunContext.Request.AimDirection = FVector::RightVector;
	ShotgunContext.ResolvedShotDirection = FVector::ForwardVector;
	ShotgunContext.bHasResolvedShotDirection = true;
	const FVector PelletDirection = ShotgunModule->ResolvePelletDirection(
		ShotgunContext, 0);
	const float PelletAngle = FMath::RadiansToDegrees(FMath::Acos(
		FMath::Clamp(FVector::DotProduct(FVector::ForwardVector,
			PelletDirection), -1.0f, 1.0f)));
	TestEqual(TEXT("Shotgun pattern does not add base spread a second time"),
		PelletAngle, 5.0f, 0.001f);

	// Verify different firearm types have distinct non-zero aimed spreads (e.g. sniper very small, pistol larger)
	UCCB_WeaponDefinition* SniperWeapon = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	SniperWeapon->WeaponTag = CCB_Tags::Weapon_SniperRifle;
	UCCB_WeaponDefinition* PistolWeapon = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	PistolWeapon->WeaponTag = CCB_Tags::Weapon_Pistol;
	UCCB_WeaponDefinition* RifleWeapon = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	RifleWeapon->WeaponTag = CCB_Tags::Weapon_AssaultRifle;

	UCCB_HitscanTargetingModule* UnconfiguredModule = NewObject<UCCB_HitscanTargetingModule>(GetTransientPackage());
	FCCB_AttackContext SniperContext;
	SniperContext.WeaponDefinition = SniperWeapon;
	SniperContext.AimAlpha = 1.0f;
	const float SniperAimedSpread = UnconfiguredModule->ResolveSpreadHalfAngleDegrees(SniperContext);
	TestTrue(TEXT("Sniper rifle has non-zero aimed spread"), SniperAimedSpread > 0.0f);
	TestTrue(TEXT("Sniper rifle aimed spread is very small (<= 0.05 deg)"), SniperAimedSpread <= 0.05f);

	FCCB_AttackContext PistolContext;
	PistolContext.WeaponDefinition = PistolWeapon;
	PistolContext.AimAlpha = 1.0f;
	const float PistolAimedSpread = UnconfiguredModule->ResolveSpreadHalfAngleDegrees(PistolContext);
	TestTrue(TEXT("Pistol has non-zero aimed spread"), PistolAimedSpread > 0.0f);
	TestTrue(TEXT("Pistol aimed spread is noticeably larger than sniper rifle"), PistolAimedSpread > SniperAimedSpread * 5.0f);

	FCCB_AttackContext RifleContext;
	RifleContext.WeaponDefinition = RifleWeapon;
	RifleContext.AimAlpha = 1.0f;
	const float RifleAimedSpread = UnconfiguredModule->ResolveSpreadHalfAngleDegrees(RifleContext);
	TestTrue(TEXT("Rifle aimed spread is between sniper and pistol"),
		RifleAimedSpread > SniperAimedSpread && RifleAimedSpread < PistolAimedSpread);

	const UCCB_CameraRecoilPresentationModule* Recoil =
		NewObject<UCCB_CameraRecoilPresentationModule>(GetTransientPackage());
	TestNotNull(TEXT("Camera recoil module is created"), Recoil);
	if (Recoil)
	{
		TestFalse(TEXT("Camera recoil does not auto-recover by default"),
			Recoil->bRecoverViewRotation);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
