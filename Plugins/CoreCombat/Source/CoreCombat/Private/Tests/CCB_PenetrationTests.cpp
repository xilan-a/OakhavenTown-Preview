// Copyright Epic Games, Inc. All Rights Reserved.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/CCB_BallisticMaterialTable.h"
#include "Solvers/CCB_PenetrationSolver.h"
#include "Data/CCB_HitZoneProfile.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_BallisticMaterialTableLookupTest,
	"CoreCombat.Ballistics.MaterialTableLookup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_BallisticMaterialTableLookupTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UCCB_BallisticMaterialTable* Table = UCCB_BallisticMaterialTable::CreateDefaultTable();
	TestNotNull(TEXT("Ballistic material table created"), Table);
	if (!Table) return false;

	// Wood lookup
	const FCCB_BallisticMaterialEntry& Wood = Table->GetEntryForSurface(SurfaceType1);
	TestEqual(TEXT("Wood surface name"), Wood.SurfaceName, FName(TEXT("Wood")));
	TestNearlyEqual(TEXT("Wood penetration resistance"), Wood.PenetrationResistance, 1.0f, 0.001f);
	TestTrue(TEXT("Wood can penetrate"), Wood.bCanPenetrate);

	// Metal lookup
	const FCCB_BallisticMaterialEntry& Metal = Table->GetEntryForSurface(SurfaceType2);
	TestEqual(TEXT("Metal surface name"), Metal.SurfaceName, FName(TEXT("Metal")));
	TestNearlyEqual(TEXT("Metal penetration resistance"), Metal.PenetrationResistance, 6.0f, 0.001f);
	TestNearlyEqual(TEXT("Metal max ricochet angle"), Metal.MaxRicochetAngle, 25.0f, 0.001f);

	// Unmapped surface fallback to DefaultEntry
	const FCCB_BallisticMaterialEntry& Fallback = Table->GetEntryForSurface(SurfaceType_Max);
	TestEqual(TEXT("Unmapped surface falls back to default name"), Fallback.SurfaceName, Table->DefaultEntry.SurfaceName);
	TestNearlyEqual(TEXT("Fallback resistance matches default"), Fallback.PenetrationResistance, Table->DefaultEntry.PenetrationResistance, 0.001f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_PenetrationMathEvaluationTest,
	"CoreCombat.Ballistics.PenetrationEvaluation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PenetrationMathEvaluationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_BallisticMaterialEntry WoodEntry;
	WoodEntry.PenetrationResistance = 1.0f;
	WoodEntry.DamageLossPerCm = 0.02f; // 2% loss per cm
	WoodEntry.bCanPenetrate = true;
	WoodEntry.DefaultThicknessCm = 10.0f;

	// 1. Thin plate: 5cm wood plate with 30cm bullet penetration power
	float RemainingPower = 30.0f;
	float DamageMult = 1.0f;
	float EffectiveThickness = 0.0f;

	const bool bPenSuccess = FCCB_PenetrationSolver::EvaluateMaterialPenetration(
		WoodEntry, 5.0f, RemainingPower, DamageMult, EffectiveThickness);

	TestTrue(TEXT("5cm wood plate penetrated successfully"), bPenSuccess);
	TestNearlyEqual(TEXT("Effective thickness is 5.0cm"), EffectiveThickness, 5.0f, 0.001f);
	TestNearlyEqual(TEXT("Remaining penetration power is 25.0cm"), RemainingPower, 25.0f, 0.001f);
	// Damage loss: 5cm * 0.02 = 0.10 -> retention 0.90
	TestNearlyEqual(TEXT("Damage retention is 0.90x"), DamageMult, 0.90f, 0.001f);

	// 2. Thick wall: 20cm steel wall (resistance 6.0x -> effective 120cm) against remaining 25cm power
	FCCB_BallisticMaterialEntry SteelEntry;
	SteelEntry.PenetrationResistance = 6.0f;
	SteelEntry.bCanPenetrate = true;

	const bool bSteelBlocked = FCCB_PenetrationSolver::EvaluateMaterialPenetration(
		SteelEntry, 20.0f, RemainingPower, DamageMult, EffectiveThickness);

	TestFalse(TEXT("120cm effective thickness steel blocks 25cm power bullet"), bSteelBlocked);
	TestNearlyEqual(TEXT("Effective thickness calculated as 120cm"), EffectiveThickness, 120.0f, 0.001f);

	// 3. Fallback thickness when exit trace fails (physical thickness = 0.0f)
	RemainingPower = 50.0f;
	DamageMult = 1.0f;
	const bool bFallbackPen = FCCB_PenetrationSolver::EvaluateMaterialPenetration(
		WoodEntry, 0.0f, RemainingPower, DamageMult, EffectiveThickness);

	TestTrue(TEXT("Single-sided mesh penetrates using default thickness"), bFallbackPen);
	TestNearlyEqual(TEXT("Effective thickness matches default 10.0cm"), EffectiveThickness, 10.0f, 0.001f);
	TestNearlyEqual(TEXT("Remaining power is 40.0cm"), RemainingPower, 40.0f, 0.001f);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_RicochetAngleAndDeterminismTest,
	"CoreCombat.Ballistics.RicochetAndDeterminism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RicochetAngleAndDeterminismTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FVector WallNormal = FVector(-1.0f, 0.0f, 0.0f); // Wall facing -X

	// 1. Grazing Angle Calculation:
	// A) Perpendicular hit (InDir = +X): Grazing angle is 90 degrees (direct impact)
	const float DirectImpactGrazing = FCCB_PenetrationSolver::CalculateGrazingAngleDeg(FVector(1.0f, 0.0f, 0.0f), WallNormal);
	TestNearlyEqual(TEXT("Direct perpendicular impact has 90 deg grazing angle"), DirectImpactGrazing, 90.0f, 0.01f);

	// B) Glancing hit at 10 degrees to surface plane:
	// Surface plane is YZ plane. Direction with small X component: (0.1736, 0.9848, 0) -> sin(10 deg) = 0.1736
	const FVector GlancingDir = FVector(0.173648f, 0.984808f, 0.0f).GetSafeNormal();
	const float GlancingAngle = FCCB_PenetrationSolver::CalculateGrazingAngleDeg(GlancingDir, WallNormal);
	TestNearlyEqual(TEXT("Glancing hit has ~10.0 deg grazing angle"), GlancingAngle, 10.0f, 0.1f);

	// 2. Deterministic Ricochet Reflection:
	const int32 Seed = 424242;
	const FVector RicochetA = FCCB_PenetrationSolver::CalculateRicochetDirection(GlancingDir, WallNormal, Seed, 0);
	const FVector RicochetB = FCCB_PenetrationSolver::CalculateRicochetDirection(GlancingDir, WallNormal, Seed, 0);

	TestEqual(TEXT("Identical seed produces bitwise identical ricochet X"), RicochetA.X, RicochetB.X);
	TestEqual(TEXT("Identical seed produces bitwise identical ricochet Y"), RicochetA.Y, RicochetB.Y);
	TestEqual(TEXT("Identical seed produces bitwise identical ricochet Z"), RicochetA.Z, RicochetB.Z);

	// Verify ricochet points away from wall (X component must be negative)
	TestTrue(TEXT("Ricochet reflects away from wall (-X)"), RicochetA.X < 0.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
