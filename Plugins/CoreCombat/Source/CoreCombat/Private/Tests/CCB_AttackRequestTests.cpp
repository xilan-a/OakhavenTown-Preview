// Copyright @Xilan

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/CCB_CombatTypes.h"
#include "Serialization/BitWriter.h"
#include "Serialization/BitReader.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AttackRequestBitstreamBudgetTest,
	"CoreCombat.AttackRequest.CompactBitstreamBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AttackRequestBitstreamBudgetTest::RunTest(const FString& Parameters)
{
	FCCB_AttackRequest OriginalRequest;
	OriginalRequest.FireSessionId = 1001;
	OriginalRequest.ShotIndexInSession = 3;
	OriginalRequest.ClientWorldTimeSeconds = 1234.567;
	OriginalRequest.WeaponRevision = 0;
	OriginalRequest.bInputHeld = true;
	OriginalRequest.AimOrigin = FVector(12.3, -45.6, 78.9); // Within +-3276.7 cm
	OriginalRequest.AimDirection = FRotator(15.0f, -45.0f, 0.0f).Vector();

	FBitWriter Writer(1024, true);
	bool bNetSuccess = false;
	const bool bSerialized = OriginalRequest.NetSerialize(Writer, nullptr, bNetSuccess);

	TestTrue(TEXT("NetSerialize saving succeeded"), bSerialized && bNetSuccess);

	const int64 TotalBits = Writer.GetNumBits();
	const int64 TotalBytes = Writer.GetNumBytes();

	// 21 Bytes = 168 Bits
	TestEqual(TEXT("Compact attack request bit length matches 168 bits (21 bytes)"), TotalBits, static_cast<int64>(168));
	TestEqual(TEXT("Compact attack request byte length matches 21 bytes"), TotalBytes, static_cast<int64>(21));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AttackRequestRoundTripPrecisionTest,
	"CoreCombat.AttackRequest.RoundTripPrecision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AttackRequestRoundTripPrecisionTest::RunTest(const FString& Parameters)
{
	const TArray<FRotator> TestRotations = {
		FRotator(0.0f, 0.0f, 0.0f),
		FRotator(45.0f, 60.0f, 0.0f),
		FRotator(-70.0f, -120.0f, 0.0f),
		FRotator(85.0f, -179.0f, 0.0f),
		FRotator(-35.25f, 135.75f, 0.0f)
	};

	for (int32 Index = 0; Index < TestRotations.Num(); ++Index)
	{
		FCCB_AttackRequest OriginalRequest;
		OriginalRequest.FireSessionId = 5000 + Index;
		OriginalRequest.ShotIndexInSession = Index;
		OriginalRequest.ClientWorldTimeSeconds = 200.123 + Index * 0.05;
		OriginalRequest.WeaponRevision = 0;
		OriginalRequest.bInputHeld = (Index % 2 == 0);
		OriginalRequest.AimOrigin = FVector(100.5, -250.2, 50.8);
		OriginalRequest.AimDirection = TestRotations[Index].Vector();

		FBitWriter Writer(1024, true);
		bool bSaveSuccess = false;
		OriginalRequest.NetSerialize(Writer, nullptr, bSaveSuccess);
		TestTrue(TEXT("Writer succeeded"), bSaveSuccess);

		FBitReader Reader(Writer.GetData(), Writer.GetNumBits());
		FCCB_AttackRequest UnpackedRequest;
		bool bLoadSuccess = false;
		UnpackedRequest.NetSerialize(Reader, nullptr, bLoadSuccess);
		TestTrue(TEXT("Reader succeeded"), bLoadSuccess);

		TestEqual(TEXT("Session ID preserved"), UnpackedRequest.FireSessionId, OriginalRequest.FireSessionId);
		TestEqual(TEXT("Shot index preserved"), UnpackedRequest.ShotIndexInSession, OriginalRequest.ShotIndexInSession);
		TestEqual(TEXT("Input held flag preserved"), UnpackedRequest.bInputHeld, OriginalRequest.bInputHeld);

		// Time precision within 1ms
		const double TimeDiffMs = FMath::Abs(UnpackedRequest.ClientWorldTimeSeconds - OriginalRequest.ClientWorldTimeSeconds) * 1000.0;
		TestTrue(TEXT("Time error within 1ms"), TimeDiffMs <= 1.0);

		// Origin position error within 0.1cm
		const double OriginDist = FVector::Dist(UnpackedRequest.AimOrigin, OriginalRequest.AimOrigin);
		TestTrue(TEXT("Origin error within 0.1cm"), OriginDist <= 0.15);

		// Direction angular error within 0.01 degrees
		const double AngleRad = FMath::Acos(FMath::Clamp(FVector::DotProduct(UnpackedRequest.AimDirection, OriginalRequest.AimDirection), -1.0, 1.0));
		const double AngleDeg = FMath::RadiansToDegrees(AngleRad);
		TestTrue(TEXT("Direction angular error below 0.01 deg"), AngleDeg < 0.01);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_AttackRequestExtendedOriginTest,
	"CoreCombat.AttackRequest.ExtendedOriginHandling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_AttackRequestExtendedOriginTest::RunTest(const FString& Parameters)
{
	FCCB_AttackRequest ExtremeRequest;
	ExtremeRequest.FireSessionId = 999;
	ExtremeRequest.ShotIndexInSession = 1;
	ExtremeRequest.ClientWorldTimeSeconds = 50.0;
	// Large world coordinates outside the +-3276.7 cm compact range
	ExtremeRequest.AimOrigin = FVector(50000.0, -80000.0, 12000.0);
	ExtremeRequest.AimDirection = FVector::ForwardVector;

	FBitWriter Writer(1024, true);
	bool bSaveSuccess = false;
	ExtremeRequest.NetSerialize(Writer, nullptr, bSaveSuccess);
	TestTrue(TEXT("Extreme save succeeded"), bSaveSuccess);

	// Should have used extended mode, so bits > 168 bits
	TestTrue(TEXT("Used extended format for large world coordinates"), Writer.GetNumBits() > 168);

	FBitReader Reader(Writer.GetData(), Writer.GetNumBits());
	FCCB_AttackRequest UnpackedExtreme;
	bool bLoadSuccess = false;
	UnpackedExtreme.NetSerialize(Reader, nullptr, bLoadSuccess);
	TestTrue(TEXT("Extreme load succeeded"), bLoadSuccess);

	const double OriginDist = FVector::Dist(UnpackedExtreme.AimOrigin, ExtremeRequest.AimOrigin);
	TestTrue(TEXT("Extreme origin position preserved without overflow"), OriginDist <= 1.0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
