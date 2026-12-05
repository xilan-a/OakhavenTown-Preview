// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Types/CCB_CombatTypes.h"
#include "Data/CCB_ShotgunTypes.h"
#include "Solvers/CCB_DamageCalculation.h"
#include "Data/CCB_AttackDefinition.h"
#include "Data/CCB_CombatRuleSet.h"
#include "Types/CCB_Tags.h"
#include "Modules/CCB_BuiltinModules.h"
#include "Stubs/CCB_PortStubs.h"
#include "Stubs/CCB_ScopedTestWorld.h"

namespace CCB_ShotgunTestHelpers
{
	using FScopedWorld = FCCB_ScopedTestWorld;
}

// 1. Shotgun Pattern Center and Ring Pattern Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ShotgunCenterAndRingTest, "CoreCombat.Shotgun.PatternAsset.CenterAndRing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ShotgunCenterAndRingTest::RunTest(const FString& Parameters)
{
	UCCB_ShotgunPatternAsset* Asset = NewObject<UCCB_ShotgunPatternAsset>();
	Asset->PatternType = ECCB_ShotgunPatternType::CenterAndRing;
	Asset->RingRadius = 0.8f;
	Asset->PatternHalfAngleDegrees = 10.0f;

	TArray<FVector2D> Offsets;
	Asset->ResolvePelletOffsets(9, 12345, Offsets);

	TestEqual(TEXT("Resolved 9 pellet offsets"), Offsets.Num(), 9);
	TestNearlyEqual(TEXT("Pellet 0 is central point"), static_cast<float>(Offsets[0].Size()), 0.0f, 1e-4f);

	for (int32 i = 1; i < 9; ++i)
	{
		TestNearlyEqual(FString::Printf(TEXT("Pellet %d lies on ring radius 0.8"), i), static_cast<float>(Offsets[i].Size()), 0.8f, 1e-4f);
	}

	// Determinism check: repeating with same seed produces identical results
	TArray<FVector2D> SecondOffsets;
	Asset->ResolvePelletOffsets(9, 12345, SecondOffsets);
	for (int32 i = 0; i < 9; ++i)
	{
		TestEqual(FString::Printf(TEXT("Pellet %d deterministic offset"), i), Offsets[i], SecondOffsets[i]);
	}

	return true;
}

// 2. Shotgun Pattern RandomInCone Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ShotgunRandomInConeTest, "CoreCombat.Shotgun.PatternAsset.RandomInCone",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ShotgunRandomInConeTest::RunTest(const FString& Parameters)
{
	UCCB_ShotgunPatternAsset* Asset = NewObject<UCCB_ShotgunPatternAsset>();
	Asset->PatternType = ECCB_ShotgunPatternType::RandomInCone;

	TArray<FVector2D> Offsets;
	Asset->ResolvePelletOffsets(16, 0xBEEFCAFEu, Offsets);

	TestEqual(TEXT("Resolved 16 pellet offsets"), Offsets.Num(), 16);
	for (int32 i = 0; i < 16; ++i)
	{
		TestTrue(FString::Printf(TEXT("Pellet %d offset within unit disc"), i), Offsets[i].Size() <= 1.0f + 1e-4f);
	}

	// Determinism check
	TArray<FVector2D> SecondOffsets;
	Asset->ResolvePelletOffsets(16, 0xBEEFCAFEu, SecondOffsets);
	for (int32 i = 0; i < 16; ++i)
	{
		TestEqual(FString::Printf(TEXT("Pellet %d bit-for-bit identical"), i), Offsets[i], SecondOffsets[i]);
	}

	return true;
}

// 3. Multi-Pellet Hit Consolidation (Single Target)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ShotgunPelletConsolidationSingleTargetTest, "CoreCombat.Shotgun.PelletConsolidation.SingleTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ShotgunPelletConsolidationSingleTargetTest::RunTest(const FString& Parameters)
{
	CCB_ShotgunTestHelpers::FScopedWorld Fixture;
	if (!TestNotNull(TEXT("World created"), Fixture.World)) return false;

	AActor* Instigator = Fixture.World->SpawnActor<AActor>();
	AActor* Target = Fixture.World->SpawnActor<AActor>();
	UCCB_StubHealthComponent* HealthStub = NewObject<UCCB_StubHealthComponent>(Target);
	Target->AddOwnedComponent(HealthStub);
	HealthStub->RegisterComponent();

	UCCB_DirectDamageEffectModule* EffectModule = NewObject<UCCB_DirectDamageEffectModule>();
	UCCB_CombatRuleSet* NeutralRules = NewObject<UCCB_CombatRuleSet>(GetTransientPackage());
	NeutralRules->VsAI.DamageScale = 1.0f;
	NeutralRules->VsAI.HeadshotDamageScale = 1.0f;
	EffectModule->RuleSetOverride = NeutralRules;

	UCCB_AttackDefinition* AttackDef = NewObject<UCCB_AttackDefinition>();
	AttackDef->BaseDamage = 10.0f;
	AttackDef->PoiseDamage = 5.0f;
	AttackDef->DamageTypeTag = CCB_CoreTags::Damage_Type_Ranged;

	FCCB_AttackContext Context;
	Context.InstigatorActor = Instigator;
	Context.AttackDefinition = AttackDef;

	// Construct 8 pellet hits on Target
	TArray<FCCB_ValidatedHit> Hits;
	for (int32 i = 0; i < 8; ++i)
	{
		FCCB_ValidatedHit& Hit = Hits.AddDefaulted_GetRef();
		Hit.TargetActor = Target;
		Hit.DamageScale = 1.0f;
		Hit.HitRegionMultiplier = (i == 0) ? 2.0f : 1.0f; // Shot 0 hit the head
		Hit.HitRegionTag = (i == 0) ? CCB_CoreTags::Zone_Head : CCB_CoreTags::Zone_Chest;
		Hit.HitResult.ImpactPoint = FVector(100.0f, 0.0f, 50.0f + i * 2.0f);
		Hit.HitResult.Distance = 500.0f;
	}

	FCCB_AttackResult Result;
	FText FailReason;
	const bool bApplied = EffectModule->ApplyEffects(Context, Hits, Result, FailReason);
	TestTrue(TEXT("Effects applied successfully"), bApplied);

	// Verification of consolidated packet with per-pellet region multipliers (NEW-BUG-04: default false)
	TestEqual(TEXT("Target received consolidated packet with 8 hits"), HealthStub->LastReceivedPacket.HitCountInPacket, 8);
	TestTrue(TEXT("Packet recorded bHeadshotAny due to headshot pellet"), HealthStub->LastReceivedPacket.bHeadshotAny);
	TestTrue(TEXT("Packet recorded bRegionMultiplierAlreadyApplied"), HealthStub->LastReceivedPacket.bRegionMultiplierAlreadyApplied);
	TestEqual(TEXT("Consolidated damage with headshot pellet is 90.0 (1*20 + 7*10)"), HealthStub->LastReceivedPacket.Amount, 90.0f);
	TestEqual(TEXT("Target health reduced from 100 to 10"), HealthStub->CurrentHealth, 10.0f);
	TestEqual(TEXT("Total poise damage accumulated to 45.0 (1*10 + 7*5)"), Result.TotalPoiseDamage, 45.0f);

	// Verify legacy consolidation option if explicitly requested
	EffectModule->bConsolidateBaseDamageForMultiPellets = true;
	HealthStub->CurrentHealth = 100.0f;
	FCCB_AttackResult LegacyResult;
	EffectModule->ApplyEffects(Context, Hits, LegacyResult, FailReason);
	TestEqual(TEXT("Legacy consolidated base damage without multipliers is 80.0"), HealthStub->LastReceivedPacket.Amount, 80.0f);
	TestEqual(TEXT("Legacy target health reduced from 100 to 20"), HealthStub->CurrentHealth, 20.0f);
	TestEqual(TEXT("Legacy total poise damage is 40.0"), LegacyResult.TotalPoiseDamage, 40.0f);

	return true;
}

// 4. Multi-Pellet Hit Consolidation (Multi Target)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_ShotgunPelletConsolidationMultiTargetTest, "CoreCombat.Shotgun.PelletConsolidation.MultiTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_ShotgunPelletConsolidationMultiTargetTest::RunTest(const FString& Parameters)
{
	CCB_ShotgunTestHelpers::FScopedWorld Fixture;
	if (!TestNotNull(TEXT("World created"), Fixture.World)) return false;

	AActor* Instigator = Fixture.World->SpawnActor<AActor>();
	AActor* TargetA = Fixture.World->SpawnActor<AActor>();
	AActor* TargetB = Fixture.World->SpawnActor<AActor>();

	UCCB_StubHealthComponent* HealthA = NewObject<UCCB_StubHealthComponent>(TargetA);
	TargetA->AddOwnedComponent(HealthA);
	HealthA->RegisterComponent();

	UCCB_StubHealthComponent* HealthB = NewObject<UCCB_StubHealthComponent>(TargetB);
	TargetB->AddOwnedComponent(HealthB);
	HealthB->RegisterComponent();

	UCCB_DirectDamageEffectModule* EffectModule = NewObject<UCCB_DirectDamageEffectModule>();
	UCCB_CombatRuleSet* NeutralRules = NewObject<UCCB_CombatRuleSet>(GetTransientPackage());
	NeutralRules->VsAI.DamageScale = 1.0f;
	NeutralRules->VsAI.HeadshotDamageScale = 1.0f;
	EffectModule->RuleSetOverride = NeutralRules;

	UCCB_AttackDefinition* AttackDef = NewObject<UCCB_AttackDefinition>();
	AttackDef->BaseDamage = 15.0f;
	AttackDef->DamageTypeTag = CCB_CoreTags::Damage_Type_Ranged;

	FCCB_AttackContext Context;
	Context.InstigatorActor = Instigator;
	Context.AttackDefinition = AttackDef;

	// 7 pellets hit Target A, 5 pellets hit Target B
	TArray<FCCB_ValidatedHit> Hits;
	for (int32 i = 0; i < 7; ++i)
	{
		FCCB_ValidatedHit& Hit = Hits.AddDefaulted_GetRef();
		Hit.TargetActor = TargetA;
		Hit.DamageScale = 1.0f;
		Hit.HitRegionMultiplier = 1.0f;
		Hit.HitRegionTag = CCB_CoreTags::Zone_Chest;
	}
	for (int32 i = 0; i < 5; ++i)
	{
		FCCB_ValidatedHit& Hit = Hits.AddDefaulted_GetRef();
		Hit.TargetActor = TargetB;
		Hit.DamageScale = 1.0f;
		Hit.HitRegionMultiplier = 1.0f;
		Hit.HitRegionTag = CCB_CoreTags::Zone_Chest;
	}

	FCCB_AttackResult Result;
	FText FailReason;
	EffectModule->ApplyEffects(Context, Hits, Result, FailReason);

	TestEqual(TEXT("Target A hit count in packet is 7"), HealthA->LastReceivedPacket.HitCountInPacket, 7);
	TestEqual(TEXT("Target A damage amount is 105.0 (7 * 15)"), HealthA->LastReceivedPacket.Amount, 105.0f);
	TestEqual(TEXT("Target B hit count in packet is 5"), HealthB->LastReceivedPacket.HitCountInPacket, 5);
	TestEqual(TEXT("Target B damage amount is 75.0 (5 * 15)"), HealthB->LastReceivedPacket.Amount, 75.0f);

	return true;
}

// 5. Radial Damage Falloff Profile Distance Evaluation Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_RadialFalloffProfileEvaluationTest, "CoreCombat.Radial.FalloffProfile.DistanceEvaluation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RadialFalloffProfileEvaluationTest::RunTest(const FString& Parameters)
{
	FCCB_FalloffProfile Profile;
	Profile.Interpolation = ECCB_FalloffInterpolation::Linear;
	Profile.Points = {
		{0.0f, 1.0f},
		{10.0f, 0.5f},
		{20.0f, 0.0f}
	};

	TestEqual(TEXT("Distance 0m is 1.0"), Profile.Evaluate(0.0f), 1.0f);
	TestNearlyEqual(TEXT("Distance 5m is 0.75"), Profile.Evaluate(5.0f), 0.75f, 1e-4f);
	TestEqual(TEXT("Distance 10m is 0.5"), Profile.Evaluate(10.0f), 0.5f);
	TestNearlyEqual(TEXT("Distance 15m is 0.25"), Profile.Evaluate(15.0f), 0.25f, 1e-4f);
	TestEqual(TEXT("Distance 20m is 0.0"), Profile.Evaluate(20.0f), 0.0f);
	TestEqual(TEXT("Distance 25m clamped at min 0.0"), Profile.Evaluate(25.0f), 0.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
