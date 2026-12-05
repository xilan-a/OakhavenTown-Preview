// Copyright Epic Games, Inc. All Rights Reserved.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Solvers/CCB_SimulationLibrary.h"
#include "Data/CCB_AttackDefinition.h"
#include "Data/CCB_WeaponDefinition.h"
#include "Types/CCB_Tags.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Stubs/CCB_PortStubs.h"
#include "Stubs/CCB_ScopedTestWorld.h"
#include "Ports/CCB_PortResolver.h"
#include "GameFramework/Actor.h"

// ------------------------------------------------------------------------------------------------
// TTK Mathematical Calculation Test
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_TTKCalculationTest,
	"CoreCombat.TTK.Calculation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TTKCalculationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Case 1: Rifle against standard 100 HP unarmored target (30 Dmg, 600 RPM)
	{
		FCCB_TTKWeaponStats Rifle;
		Rifle.WeaponName = TEXT("AssaultRifle");
		Rifle.BaseDamage = 30.0f;
		Rifle.RoundsPerMinute = 600.0f; // 10 rounds/sec -> 0.1s interval
		Rifle.MagazineCapacity = 30;

		FCCB_TTKTargetScenario Scenario;
		Scenario.TargetHealth = 100.0f;
		Scenario.TargetArmor = 0.0f;
		Scenario.HeadshotRatio = 0.0f;

		FCCB_TTKResult Res = UCCB_TTKCalculator::CalculateTTK(Rifle, Scenario);
		// 100 / 30 = 4 shots needed (30, 60, 90, 120 >= 100)
		TestEqual(TEXT("Rifle shots to kill"), Res.ShotsToKill, 4);
		// 4 shots -> 3 intervals = 0.3s
		TestNearlyEqual(TEXT("Rifle TTK seconds"), Res.TimeToKillSeconds, 0.3f, 0.001f);
		TestFalse(TEXT("Rifle requires reload"), Res.bRequiresReload);
	}

	// Case 2: Sniper one-shot kill (110 Dmg vs 100 HP)
	{
		FCCB_TTKWeaponStats Sniper;
		Sniper.WeaponName = TEXT("SniperRifle");
		Sniper.BaseDamage = 110.0f;
		Sniper.RoundsPerMinute = 60.0f;
		Sniper.MagazineCapacity = 5;

		FCCB_TTKTargetScenario Scenario;
		Scenario.TargetHealth = 100.0f;

		FCCB_TTKResult Res = UCCB_TTKCalculator::CalculateTTK(Sniper, Scenario);
		TestEqual(TEXT("Sniper one shot kill"), Res.ShotsToKill, 1);
		TestNearlyEqual(TEXT("Sniper instant TTK"), Res.TimeToKillSeconds, 0.0f, 0.001f);
	}

	// Case 3: Armor 100 mitigates damage by 50%
	{
		FCCB_TTKWeaponStats Pistol;
		Pistol.WeaponName = TEXT("Pistol");
		Pistol.BaseDamage = 25.0f;
		Pistol.RoundsPerMinute = 300.0f; // 0.2s interval
		Pistol.MagazineCapacity = 10;

		FCCB_TTKTargetScenario Scenario;
		Scenario.TargetHealth = 100.0f;
		Scenario.TargetArmor = 100.0f; // 50% mitigation -> 12.5 dmg/shot

		FCCB_TTKResult Res = UCCB_TTKCalculator::CalculateTTK(Pistol, Scenario);
		// 100 / 12.5 = 8 shots needed
		TestEqual(TEXT("Pistol shots against armored target"), Res.ShotsToKill, 8);
		// 7 intervals * 0.2s = 1.4s
		TestNearlyEqual(TEXT("Pistol TTK with armor"), Res.TimeToKillSeconds, 1.4f, 0.001f);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Golden File Verification for 8 Weapons + Melee
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_TTKGoldenFileTest,
	"CoreCombat.TTK.GoldenFileComparison",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_TTKGoldenFileTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	TArray<FCCB_TTKWeaponStats> AllWeapons = UCCB_TTKCalculator::GetDefaultWeaponsStats();
	TestEqual(TEXT("Default weapon count is 9 (8 guns + 1 melee)"), AllWeapons.Num(), 9);

	FCCB_TTKTargetScenario StandardScenario;
	StandardScenario.TargetHealth = 100.0f;
	StandardScenario.TargetArmor = 0.0f;
	StandardScenario.HeadshotRatio = 0.0f;
	StandardScenario.DistanceCentimeters = 1000.0f;
	StandardScenario.AccuracyRatio = 1.0f;

	TArray<FCCB_TTKResult> Results;
	for (const FCCB_TTKWeaponStats& W : AllWeapons)
	{
		Results.Add(UCCB_TTKCalculator::CalculateTTK(W, StandardScenario));
	}

	const FString CSVOutput = UCCB_TTKCalculator::ExportTTKReportToCSV(Results);
	TestTrue(TEXT("CSV contains header"), CSVOutput.StartsWith(TEXT("WeaponName,ShotsToKill")));
	TestTrue(TEXT("CSV contains AssaultRifle"), CSVOutput.Contains(TEXT("AssaultRifle,4,0.300")));
	TestTrue(TEXT("CSV contains SniperRifle"), CSVOutput.Contains(TEXT("SniperRifle,1,0.000")));
	TestTrue(TEXT("CSV contains Shotgun"), CSVOutput.Contains(TEXT("Shotgun,2,0.750")));
	TestTrue(TEXT("CSV contains RocketLauncher"), CSVOutput.Contains(TEXT("RocketLauncher,1,0.000")));

	return true;
}

// ------------------------------------------------------------------------------------------------
// End-to-End Smoke Test: Eight Weapons + Melee executing real UCCB_DirectDamageEffectModule pipeline
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_EightWeaponsEndToEndSmokeTest,
	"CoreCombat.EndToEnd.EightWeaponsSmoke",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_EightWeaponsEndToEndSmokeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_ScopedTestWorld TestWorld(TEXT("CCB_EightWeaponsSmokeWorld"));
	if (!TestNotNull(TEXT("Smoke test world created"), TestWorld.Get())) return false;

	AActor* ShooterActor = TestWorld->SpawnActor<AActor>();
	AActor* TargetActor = TestWorld->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Shooter actor spawned"), ShooterActor)
		|| !TestNotNull(TEXT("Target actor spawned"), TargetActor))
	{
		return false;
	}

	UCCB_StubHealthComponent* TargetHealth = NewObject<UCCB_StubHealthComponent>(TargetActor);
	TargetHealth->RegisterComponent();

	UCCB_DirectDamageEffectModule* DamageModule = NewObject<UCCB_DirectDamageEffectModule>(GetTransientPackage());
	DamageModule->bApplyHitRegionMultiplier = false;
	DamageModule->bNotifyImpactReceiver = false;

	const TArray<FCCB_TTKWeaponStats> AllWeapons = UCCB_TTKCalculator::GetDefaultWeaponsStats();
	TestEqual(TEXT("9 weapon presets evaluated through real DirectDamageEffectModule"), AllWeapons.Num(), 9);

	for (const FCCB_TTKWeaponStats& W : AllWeapons)
	{
		TargetHealth->MaxHealth = 500.0f;
		TargetHealth->CurrentHealth = 500.0f;

		UCCB_WeaponDefinition* WeaponDef = NewObject<UCCB_WeaponDefinition>(GetTransientPackage());
		WeaponDef->WeaponTag = CCB_Tags::Weapon_AssaultRifle;

		UCCB_AttackDefinition* AttackDef = NewObject<UCCB_AttackDefinition>(GetTransientPackage());
		AttackDef->AttackTag = CCB_Tags::Attack_Hitscan_Primary;
		AttackDef->DamageTypeTag = (W.WeaponName == TEXT("Melee") || W.WeaponName == TEXT("Knife"))
			? CCB_CoreTags::Damage_Type_Melee.GetTag()
			: CCB_CoreTags::Damage_Type_Ranged.GetTag();
		AttackDef->BaseDamage = W.BaseDamage;
		AttackDef->CooldownSeconds = (W.RoundsPerMinute > 0.0f) ? (60.0f / W.RoundsPerMinute) : 0.5f;

		FCCB_AttackContext Context;
		Context.InstigatorActor = ShooterActor;
		Context.WeaponDefinition = WeaponDef;
		Context.AttackDefinition = AttackDef;

		TArray<FCCB_ValidatedHit> Hits;
		const int32 Pellets = FMath::Max(1, W.PelletsPerShot);
		for (int32 p = 0; p < Pellets; ++p)
		{
			FCCB_ValidatedHit Hit;
			Hit.TargetActor = TargetActor;
			Hit.HitResult.bBlockingHit = true;
			Hit.HitResult.ImpactPoint = FVector(100.0, 0.0, 50.0);
			Hit.HitRegionTag = CCB_CoreTags::Zone_Torso.GetTag();
			Hit.HitRegionMultiplier = 1.0f;
			Hit.DamageScale = 1.0f;
			Hits.Add(Hit);
		}

		FCCB_AttackResult AttackResult;
		AttackResult.ResultCode = ECCB_AttackResultCode::Success;
		FText FailureReason;
		const bool bApplied = DamageModule->ApplyEffects(Context, Hits, AttackResult, FailureReason);

		const float ExpectedTotalDamage = W.BaseDamage * static_cast<float>(Pellets);
		TestTrue(FString::Printf(TEXT("%s real DirectDamageEffectModule applied"), *W.WeaponName.ToString()), bApplied);
		TestNearlyEqual(FString::Printf(TEXT("%s real pipeline subtracted expected health"), *W.WeaponName.ToString()),
			TargetHealth->CurrentHealth, FMath::Max(0.0f, 500.0f - ExpectedTotalDamage), 0.1f);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
