#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/CCB_CombatComponent.h"
#include "Ports/CCB_ResourceProvider.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Stubs/CCB_ScopedTestWorld.h"
#include "Stubs/CCB_TestResourceProvider.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Types/CCB_Tags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_WeaponCadenceTest,
	"CoreCombat.WeaponHandling.AbsoluteCadence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponCadenceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TestTrue(TEXT("On-time cadence preserves the absolute deadline"),
		FMath::IsNearlyEqual(UCCB_CombatComponent::AdvanceCadenceDeadline(
			10.0, 0.1, 10.05), 10.1, UE_DOUBLE_SMALL_NUMBER));
	const double DeadlineAfterHitch =
		UCCB_CombatComponent::AdvanceCadenceDeadline(10.0, 0.1, 10.35);
	TestTrue(TEXT("A hitch skips missed intervals instead of catch-up firing"),
		FMath::IsNearlyEqual(DeadlineAfterHitch, 10.4, 0.000001));
	TestTrue(TEXT("The advanced deadline is strictly after current time"),
		DeadlineAfterHitch > 10.35);
	TestTrue(TEXT("Invalid intervals clamp to one millisecond"),
		FMath::IsNearlyEqual(UCCB_CombatComponent::AdvanceCadenceDeadline(
			1.0, 0.0, 1.0), 1.001, 0.000001));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_WeaponBloomTest,
	"CoreCombat.WeaponHandling.AccuracyBloom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponBloomTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UCCB_HitscanTargetingModule* Module =
		NewObject<UCCB_HitscanTargetingModule>(GetTransientPackage());
	if (!TestNotNull(TEXT("Bloom module is created"), Module))
	{
		return false;
	}
	Module->SpreadPerConsecutiveShotDegrees = 0.4f;
	Module->MaximumConsecutiveSpreadDegrees = 1.2f;
	Module->BloomRecoveryDelaySeconds = 0.2f;
	Module->BloomRecoveryDegreesPerSecond = 2.0f;
	Module->HipSpreadHalfAngleDegrees = 1.0f;
	Module->AimedSpreadHalfAngleDegrees = 0.2f;
	Module->MovementSpreadHalfAngleDegrees = 0.0f;

	TestEqual(TEXT("Each shot adds configured bloom"),
		Module->AdvanceBloom(0.4f), 0.8f, 0.001f);
	TestEqual(TEXT("Bloom clamps at the configured maximum"),
		Module->AdvanceBloom(1.0f), 1.2f, 0.001f);
	TestEqual(TEXT("Bloom does not recover during its delay"),
		Module->RecoverBloom(0.8f, 0.1), 0.8f, 0.001f);
	TestEqual(TEXT("Bloom recovers continuously after the delay"),
		Module->RecoverBloom(0.8f, 0.45), 0.3f, 0.001f);
	TestEqual(TEXT("Bloom recovery never becomes negative"),
		Module->RecoverBloom(0.8f, 1.0), 0.0f, 0.001f);
	TestEqual(TEXT("Half ADS continuously interpolates base spread"),
		Module->CalculateSpreadHalfAngleDegreesFromBloom(
			0.5f, 0.0f, 0.3f), 0.9f, 0.001f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_WeaponDamageFalloffTest,
	"CoreCombat.WeaponHandling.DamageFalloff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponDamageFalloffTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TestEqual(TEXT("Shotgun damage is full before falloff"),
		UCCB_ShotgunTargetingModule::CalculateDistanceDamageScale(
			400.0f, 800.0f, 2200.0f, 0.4f), 1.0f, 0.001f);
	TestEqual(TEXT("Shotgun damage interpolates halfway through falloff"),
		UCCB_ShotgunTargetingModule::CalculateDistanceDamageScale(
			1500.0f, 800.0f, 2200.0f, 0.4f), 0.7f, 0.001f);
	TestEqual(TEXT("Shotgun damage reaches minimum at falloff end"),
		UCCB_ShotgunTargetingModule::CalculateDistanceDamageScale(
			2200.0f, 800.0f, 2200.0f, 0.4f), 0.4f, 0.001f);
	TestEqual(TEXT("Shotgun damage stays at minimum beyond falloff"),
		UCCB_ShotgunTargetingModule::CalculateDistanceDamageScale(
			5000.0f, 800.0f, 2200.0f, 0.4f), 0.4f, 0.001f);

	TestEqual(TEXT("RPG center uses full damage scale"),
		UCCB_ProjectileTargetingModule::CalculateRadialDamageScale(
			0.0f, 450.0f, 1.0f, 0.25f), 1.0f, 0.001f);
	TestEqual(TEXT("RPG half radius interpolates damage scale"),
		UCCB_ProjectileTargetingModule::CalculateRadialDamageScale(
			225.0f, 450.0f, 1.0f, 0.25f), 0.625f, 0.001f);
	TestEqual(TEXT("RPG edge uses minimum damage scale"),
		UCCB_ProjectileTargetingModule::CalculateRadialDamageScale(
			450.0f, 450.0f, 1.0f, 0.25f), 0.25f, 0.001f);
	TestEqual(TEXT("RPG damage clamps beyond explosion radius"),
		UCCB_ProjectileTargetingModule::CalculateRadialDamageScale(
			900.0f, 450.0f, 1.0f, 0.25f), 0.25f, 0.001f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_WeaponReloadResourceTest,
	"CoreCombat.WeaponHandling.ReloadResourceContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_WeaponReloadResourceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UCCB_TestResourceProvider* Provider = NewObject<UCCB_TestResourceProvider>(
		GetTransientPackage());
	if (!TestNotNull(TEXT("Reload provider is created"), Provider))
	{
		return false;
	}
	Provider->WeaponResourceSnapshot.bHasMagazine = true;
	Provider->WeaponResourceSnapshot.MagazineCapacity = 5;
	Provider->WeaponResourceSnapshot.MagazineRounds = 0;
	Provider->WeaponResourceSnapshot.ReserveRounds = 7;

	FCCB_WeaponResourceSnapshot Snapshot;
	TestTrue(TEXT("Provider exposes a firearm resource snapshot"),
		ICCB_ResourceProvider::Execute_GetWeaponResourceSnapshot(
			Provider, Snapshot));
	TestEqual(TEXT("Snapshot reports magazine capacity"),
		Snapshot.MagazineCapacity, 5);
	FText FailureReason;
	TestTrue(TEXT("Provider accepts reload validation"),
		ICCB_ResourceProvider::Execute_CanReloadWeapon(
			Provider, 3, FailureReason));
	TestTrue(TEXT("Successful validation clears failure reason"),
		FailureReason.IsEmpty());

	FCCB_ReloadCommitResult PartialReload;
	TestTrue(TEXT("Partial per-round reload commits"),
		ICCB_ResourceProvider::Execute_CommitWeaponReload(
			Provider, 3, PartialReload));
	TestEqual(TEXT("Partial reload loads requested rounds"),
		PartialReload.RoundsLoaded, 3);
	TestEqual(TEXT("Partial reload updates magazine"),
		PartialReload.ResourceSnapshot.MagazineRounds, 3);
	TestEqual(TEXT("Partial reload consumes matching reserve"),
		PartialReload.ResourceSnapshot.ReserveRounds, 4);

	FCCB_ReloadCommitResult FillReload;
	TestTrue(TEXT("Magazine reload fills remaining room"),
		ICCB_ResourceProvider::Execute_CommitWeaponReload(
			Provider, -1, FillReload));
	TestEqual(TEXT("Fill reload loads only remaining room"),
		FillReload.RoundsLoaded, 2);
	TestEqual(TEXT("Fill reload reaches capacity"),
		FillReload.ResourceSnapshot.MagazineRounds, 5);
	TestEqual(TEXT("Fill reload preserves unneeded reserve"),
		FillReload.ResourceSnapshot.ReserveRounds, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_DualRecoilHandlingTest,
	"CoreCombat.WeaponHandling.DualHorizontalVerticalRecoil",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_DualRecoilHandlingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UCCB_CameraRecoilPresentationModule* Recoil =
		NewObject<UCCB_CameraRecoilPresentationModule>(GetTransientPackage());
	if (!TestNotNull(TEXT("Recoil module is created"), Recoil))
	{
		return false;
	}

	Recoil->VerticalRecoilMinDegrees = 1.0f;
	Recoil->VerticalRecoilMaxDegrees = 1.0f;
	Recoil->VerticalRecoilPerShotDegrees = 0.2f;
	Recoil->MaxVerticalRecoilDegrees = 2.5f;

	Recoil->HorizontalRecoilMinDegrees = -0.5f;
	Recoil->HorizontalRecoilMaxDegrees = 0.5f;
	Recoil->HorizontalRecoilBias = 0.0f;
	Recoil->HorizontalRecoilPerShotDegrees = 0.1f;
	Recoil->MaxHorizontalRecoilDegrees = 1.5f;
	Recoil->RandomPitchJitterDegrees = 0.0f;
	Recoil->RandomYawJitterDegrees = 0.0f;
	Recoil->AimingMultiplier = 0.5f;
	Recoil->HipFireMultiplier = 1.0f;

	FCCB_AttackContext Context;
	FCCB_AttackResult Result;
	Result.ResultCode = ECCB_AttackResultCode::Success;
	Result.ConsecutiveShotIndex = 0;
	Result.bWasAiming = false;

	float PitchKick = 0.0f;
	float YawKick = 0.0f;
	Recoil->CalculateRecoilKick(Context, Result, PitchKick, YawKick);

	TestEqual(TEXT("Base vertical kick equals configured single-value"),
		PitchKick, 1.0f, 0.001f);
	TestTrue(TEXT("Base horizontal kick is within min/max bounds"),
		YawKick >= -0.5f - 0.001f && YawKick <= 0.5f + 0.001f);

	Result.ConsecutiveShotIndex = 3;
	Recoil->CalculateRecoilKick(Context, Result, PitchKick, YawKick);
	TestEqual(TEXT("Consecutive shots accumulate vertical kick"),
		PitchKick, 1.0f + 3 * 0.2f, 0.001f);

	Result.ConsecutiveShotIndex = 10;
	Recoil->CalculateRecoilKick(Context, Result, PitchKick, YawKick);
	TestEqual(TEXT("Vertical kick clamps to maximum"),
		PitchKick, 2.5f, 0.001f);

	Result.bWasAiming = true;
	Result.ConsecutiveShotIndex = 0;
	Recoil->CalculateRecoilKick(Context, Result, PitchKick, YawKick);
	TestEqual(TEXT("Aiming multiplier scales vertical kick"),
		PitchKick, 0.5f, 0.001f);

	// Test Right-biased horizontal recoil
	Recoil->HorizontalRecoilBias = 1.0f;
	Recoil->CalculateRecoilKick(Context, Result, PitchKick, YawKick);
	TestTrue(TEXT("Right bias pulls yaw kick positive"),
		YawKick >= -0.01f);

	Recoil->RecoilPattern = {FVector2D(0.4f, 1.2f)};
	Recoil->HipFireMultiplier = 1.0f;
	Recoil->RandomPitchJitterDegrees = 0.25f;
	Recoil->RandomYawJitterDegrees = 0.25f;
	Recoil->bAddProceduralJitterToPattern = false;
	Result.bWasAiming = false;
	Result.ConsecutiveShotIndex = 0;
	Recoil->CalculateRecoilKick(Context, Result, PitchKick, YawKick);
	TestEqual(TEXT("Pattern remains exact when procedural jitter is disabled"),
		PitchKick, 1.2f, 0.001f);
	TestEqual(TEXT("Pattern yaw remains exact when procedural jitter is disabled"),
		YawKick, 0.4f, 0.001f);

	Recoil->bAddProceduralJitterToPattern = true;
	Context.Request.ClientSequence = 73;
	Result.AuthoritativeShotSequence = 41;
	float RepeatedPitchKick = 0.0f;
	float RepeatedYawKick = 0.0f;
	Recoil->CalculateRecoilKick(Context, Result, PitchKick, YawKick);
	Recoil->CalculateRecoilKick(
		Context, Result, RepeatedPitchKick, RepeatedYawKick);
	TestEqual(TEXT("Pattern jitter is deterministic for the same shot pitch"),
		PitchKick, RepeatedPitchKick, UE_KINDA_SMALL_NUMBER);
	TestEqual(TEXT("Pattern jitter is deterministic for the same shot yaw"),
		YawKick, RepeatedYawKick, UE_KINDA_SMALL_NUMBER);
	TestTrue(TEXT("Enabled pattern jitter adds micro-variation"),
		!FMath::IsNearlyEqual(PitchKick, 1.2f, UE_KINDA_SMALL_NUMBER)
			|| !FMath::IsNearlyEqual(YawKick, 0.4f, UE_KINDA_SMALL_NUMBER));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_RecoilMultipliersAndFalloffTest,
	"CoreCombat.WeaponHandling.RecoilMultipliersAndFalloff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RecoilMultipliersAndFalloffTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Test Hitscan linear falloff via base class
	TestEqual(TEXT("Hitscan damage is full at or before falloff start"),
		UCCB_HitscanTargetingModule::CalculateDistanceDamageScale(500.0f, 1000.0f, 3000.0f, 0.2f),
		1.0f, 0.001f);
	TestEqual(TEXT("Hitscan damage interpolates linearly at midpoint"),
		UCCB_HitscanTargetingModule::CalculateDistanceDamageScale(2000.0f, 1000.0f, 3000.0f, 0.2f),
		0.6f, 0.001f);
	TestEqual(TEXT("Hitscan damage hits floor at falloff end"),
		UCCB_HitscanTargetingModule::CalculateDistanceDamageScale(3000.0f, 1000.0f, 3000.0f, 0.2f),
		0.2f, 0.001f);
	TestEqual(TEXT("Hitscan damage remains clamped beyond falloff end"),
		UCCB_HitscanTargetingModule::CalculateDistanceDamageScale(6000.0f, 1000.0f, 3000.0f, 0.2f),
		0.2f, 0.001f);

	// 2. Test RecoilControlMultiplier and RecoilStabilizationMultiplier
	UCCB_CameraRecoilPresentationModule* Recoil =
		NewObject<UCCB_CameraRecoilPresentationModule>(GetTransientPackage());
	Recoil->VerticalRecoilMinDegrees = 1.0f;
	Recoil->VerticalRecoilMaxDegrees = 1.0f;
	Recoil->VerticalRecoilPerShotDegrees = 0.0f;
	Recoil->MaxVerticalRecoilDegrees = 5.0f;
	Recoil->HorizontalRecoilMinDegrees = 0.5f;
	Recoil->HorizontalRecoilMaxDegrees = 0.5f;
	Recoil->HorizontalRecoilPerShotDegrees = 0.0f;
	Recoil->MaxHorizontalRecoilDegrees = 5.0f;
	Recoil->HipFireMultiplier = 1.0f;
	Recoil->AimingMultiplier = 1.0f;
	Recoil->RandomPitchJitterDegrees = 0.0f;
	Recoil->RandomYawJitterDegrees = 0.0f;

	UCCB_WeaponDefinition* Weapon =
		NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	Weapon->HandlingConfiguration.RecoilControlMultiplier = 0.8f;
	Weapon->HandlingConfiguration.RecoilStabilizationMultiplier = 0.5f;

	FCCB_AttackContext Context;
	Context.WeaponDefinition = Weapon;
	FCCB_AttackResult Result;
	Result.ConsecutiveShotIndex = 0;
	Result.bWasAiming = false;

	float PitchKick = 0.0f;
	float YawKick = 0.0f;
	Recoil->CalculateRecoilKick(Context, Result, PitchKick, YawKick);

	TestEqual(TEXT("RecoilControlMultiplier scales pitch kick"),
		PitchKick, 0.8f, 0.001f);
	TestEqual(TEXT("RecoilStabilizationMultiplier scales yaw kick"),
		YawKick, 0.25f, 0.001f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_SprintToFireAndGunKickTest,
	"CoreCombat.WeaponHandling.SprintToFireAndGunKick",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SprintToFireAndGunKickTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Test WeaponDefinition preset sprint to fire defaults
	UCCB_WeaponDefinition* Pistol = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	Pistol->WeaponTag = CCB_Tags::Weapon_Pistol;
	FCCB_WeaponHandlingConfiguration PistolHandling = Pistol->GetResolvedHandlingConfiguration();
	TestEqual(TEXT("Pistol preset has snappy sprint-to-fire delay"),
		PistolHandling.SprintToFireDelaySeconds, 0.12f, 0.001f);

	UCCB_WeaponDefinition* Rifle = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	Rifle->WeaponTag = CCB_Tags::Weapon_AssaultRifle;
	FCCB_WeaponHandlingConfiguration RifleHandling = Rifle->GetResolvedHandlingConfiguration();
	TestEqual(TEXT("Assault rifle preset has standard sprint-to-fire delay"),
		RifleHandling.SprintToFireDelaySeconds, 0.22f, 0.001f);

	UCCB_WeaponDefinition* HMG = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	HMG->WeaponTag = CCB_Tags::Weapon_HeavyMachineGun;
	FCCB_WeaponHandlingConfiguration HMGHandling = HMG->GetResolvedHandlingConfiguration();
	TestEqual(TEXT("Heavy machine gun preset has heavy sprint-to-fire delay"),
		HMGHandling.SprintToFireDelaySeconds, 0.40f, 0.001f);

	// 2. Test Gun Kick initial transform and getters
	UCCB_CombatComponent* Comp = NewObject<UCCB_CombatComponent>(GetTransientPackage());
	FVector Translation = FVector::OneVector;
	FRotator Rotation = FRotator(1.0f, 1.0f, 1.0f);
	Comp->GetGunKickTransform(Translation, Rotation);
	TestTrue(TEXT("Default gun kick translation is zero"), Translation.IsNearlyZero());
	TestTrue(TEXT("Default gun kick rotation is zero"), Rotation.IsNearlyZero());

	Comp->ApplyLocalGunKick(1.0f, 0.5f);
	TestFalse(TEXT("Owner sprinting is false by default"), Comp->IsOwnerSprinting());

	Comp->SetOwnerSprinting(true);
	TestTrue(TEXT("SetOwnerSprinting updates cached state"), Comp->IsOwnerSprinting());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_RecoilPhysicsRegressionTest,
	"CoreCombat.WeaponHandling.RecoilPhysicsRegressionTest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RecoilPhysicsRegressionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	constexpr float Omega = 45.0f;
	constexpr float Zeta = 1.0f;
	constexpr float InitialPos = 10.0f;
	constexpr float InitialVel = -20.0f;
	constexpr float TotalDuration = 0.24f;

	const TArray<int32> FrameRates = {30, 60, 120, 144};
	for (int32 Fps : FrameRates)
	{
		const float Dt = 1.0f / static_cast<float>(Fps);
		const int32 StepCount = FMath::Max(FMath::RoundToInt(TotalDuration / Dt), 1);
		const float ActualDuration = StepCount * Dt;

		float GroundTruthPos = InitialPos;
		float GroundTruthVel = InitialVel;
		CCB_Math::StepDampedSpring(GroundTruthPos, GroundTruthVel, Omega, Zeta, ActualDuration);

		float SimPos = InitialPos;
		float SimVel = InitialVel;
		for (int32 Step = 0; Step < StepCount; ++Step)
		{
			CCB_Math::StepDampedSpring(SimPos, SimVel, Omega, Zeta, Dt);
		}

		const float PosError = FMath::Abs(SimPos - GroundTruthPos);
		const float VelError = FMath::Abs(SimVel - GroundTruthVel);

		TestTrue(FString::Printf(TEXT("Analytical spring position error at %d fps < 1e-4 (Actual: %f)"), Fps, PosError),
			PosError < 1e-4f);
		TestTrue(FString::Printf(TEXT("Analytical spring velocity error at %d fps < 1e-4 (Actual: %f)"), Fps, VelError),
			VelError < 1e-4f);
	}

	float ExtremePos = 50.0f;
	float ExtremeVel = 1000.0f;
	CCB_Math::StepDampedSpring(ExtremePos, ExtremeVel, Omega, Zeta, 1.0f);
	TestTrue(TEXT("Analytical spring is unconditionally stable under 1s hitch and returns towards zero"),
		FMath::Abs(ExtremePos) < 1.0f);
	TestTrue(TEXT("Analytical spring velocity decays to near zero under 1s hitch"),
		FMath::Abs(ExtremeVel) < 1.0f);

	FVector KickTranslation = FVector(10.0f, -5.0f, 2.0f);
	FVector KickVelocity = FVector(-100.0f, 50.0f, -20.0f);
	CCB_Math::StepDampedSpring(KickTranslation, KickVelocity, Omega, Zeta, 0.05f);
	TestTrue(TEXT("Vector damped spring steps all axes correctly"),
		!KickTranslation.ContainsNaN() && !KickVelocity.ContainsNaN());

	FRotator KickRotation = FRotator(8.0f, -4.0f, 2.0f);
	FRotator KickRotVelocity = FRotator(-50.0f, 25.0f, -10.0f);
	CCB_Math::StepDampedSpring(KickRotation, KickRotVelocity, Omega, Zeta, 0.05f);
	TestTrue(TEXT("Rotator damped spring steps all axes correctly"),
		!KickRotation.ContainsNaN() && !KickRotVelocity.ContainsNaN());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_SpreadOwnershipAndScaleTest,
	"CoreCombat.WeaponHandling.SpreadOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SpreadOwnershipAndScaleTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCCB_WeaponDefinition* Weapon = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	Weapon->WeaponTag = CCB_Tags::Weapon_AssaultRifle;
	Weapon->HandlingConfiguration.AimedSpreadDegrees = 0.20f;
	Weapon->HandlingConfiguration.HipSpreadDegrees = 1.50f;

	UCCB_HitscanTargetingModule* HitscanModule = NewObject<UCCB_HitscanTargetingModule>(GetTransientPackage());
	HitscanModule->SpreadScale = 1.5f;

	FCCB_AttackContext Context;
	Context.WeaponDefinition = Weapon;

	const float EffectiveAimedSpread = HitscanModule->ResolveEffectiveAimedSpread(Context);
	TestNearlyEqual(TEXT("Effective aimed spread uses Handling scaled by SpreadScale"), EffectiveAimedSpread, 0.30f, 1e-4f);

	const float EffectiveHipSpread = HitscanModule->ResolveEffectiveHipSpread(Context);
	TestNearlyEqual(TEXT("Effective hip spread uses Handling scaled by SpreadScale"), EffectiveHipSpread, 2.25f, 1e-4f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_HandlingResolutionCacheTest,
	"CoreCombat.WeaponHandling.ResolutionCache",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_HandlingResolutionCacheTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedTestWorld TestWorld;
	if (!TestNotNull(TEXT("Transient world created"), TestWorld.Get())) return false;

	AActor* Owner = TestWorld->SpawnActor<AActor>();
	UCCB_CombatComponent* Comp = NewObject<UCCB_CombatComponent>(Owner);
	Comp->RegisterComponent();

	UCCB_WeaponDefinition* WeaponA = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	WeaponA->WeaponTag = CCB_Tags::Weapon_AssaultRifle;
	WeaponA->HandlingConfiguration.AimInSeconds = 0.25f;

	UCCB_WeaponDefinition* WeaponB = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
	WeaponB->WeaponTag = CCB_Tags::Weapon_Pistol;
	WeaponB->HandlingConfiguration.AimInSeconds = 0.12f;

	Comp->SetWeaponDefinition(WeaponA);

	const FCCB_WeaponHandlingConfiguration& Handling1 = Comp->GetResolvedHandlingConfiguration();
	TestEqual(TEXT("First access resolves handling once"), Comp->GetHandlingResolutionCounter(), 1);
	TestNearlyEqual(TEXT("WeaponA AimInSeconds matches"), Handling1.AimInSeconds, 0.25f, 1e-4f);

	for (int32 i = 0; i < 100; ++i)
	{
		const FCCB_WeaponHandlingConfiguration& CachedHandling = Comp->GetResolvedHandlingConfiguration();
		(void)CachedHandling;
	}
	TestEqual(TEXT("100 subsequent queries hit cache with zero re-resolutions"), Comp->GetHandlingResolutionCounter(), 1);

	Comp->InvalidateResolvedHandling();
	const FCCB_WeaponHandlingConfiguration& HandlingAfterInvalidate = Comp->GetResolvedHandlingConfiguration();
	TestEqual(TEXT("Counter increments to 2 after invalidation"), Comp->GetHandlingResolutionCounter(), 2);
	TestNearlyEqual(TEXT("WeaponA AimInSeconds remains consistent"), HandlingAfterInvalidate.AimInSeconds, 0.25f, 1e-4f);

	Comp->SetWeaponDefinition(WeaponB);
	const FCCB_WeaponHandlingConfiguration& HandlingWeaponB = Comp->GetResolvedHandlingConfiguration();
	TestEqual(TEXT("Counter increments to 3 after weapon swap"), Comp->GetHandlingResolutionCounter(), 3);
	TestNearlyEqual(TEXT("WeaponB AimInSeconds is correctly resolved"), HandlingWeaponB.AimInSeconds, 0.12f, 1e-4f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
