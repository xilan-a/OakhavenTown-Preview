// Copyright @Xilan
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Types/CCB_CombatTypes.h"
#include "Serialization/BitWriter.h"
#include "Serialization/BitReader.h"
#include "UObject/CoreNet.h"

/**
 * Validates that FCCB_OctahedralNormal compresses 3D unit vectors to 2 bytes with < 1.0 degree angular error.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_OctahedralNormalPrecisionTest,
	"CoreCombat.Compression.OctahedralNormalPrecision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_OctahedralNormalPrecisionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const TArray<FVector> TestVectors = {
		FVector(1.0, 0.0, 0.0),
		FVector(-1.0, 0.0, 0.0),
		FVector(0.0, 1.0, 0.0),
		FVector(0.0, -1.0, 0.0),
		FVector(0.0, 0.0, 1.0),
		FVector(0.0, 0.0, -1.0),
		FVector(1.0, 1.0, 0.0).GetSafeNormal(),
		FVector(0.0, 1.0, 1.0).GetSafeNormal(),
		FVector(1.0, 0.0, 1.0).GetSafeNormal(),
		FVector(1.0, 1.0, 1.0).GetSafeNormal(),
		FVector(-1.0, -1.0, -1.0).GetSafeNormal(),
		FVector(0.577, -0.577, 0.577).GetSafeNormal(),
		FVector(-0.707, 0.354, -0.612).GetSafeNormal(),
		FVector(0.123, -0.987, 0.045).GetSafeNormal()
	};

	for (int32 Index = 0; Index < TestVectors.Num(); ++Index)
	{
		const FVector Original = TestVectors[Index];
		const FCCB_OctahedralNormal Encoded(Original);

		// Size is exactly 2 bytes (2 x int8)
		TestEqual(TEXT("Encoded size is 2 bytes"), sizeof(Encoded), static_cast<size_t>(2));

		const FVector Decoded = Encoded.ToVector();
		TestTrue(TEXT("Decoded vector is normalized"), Decoded.IsNormalized());

		const double Dot = FMath::Clamp(FVector::DotProduct(Original, Decoded), -1.0, 1.0);
		const double AngleErrorDeg = FMath::RadiansToDegrees(FMath::Acos(Dot));

		TestTrue(FString::Printf(TEXT("Vector %d: Angle error (%f deg) < 1.0 deg"), Index, AngleErrorDeg), AngleErrorDeg < 1.0);
	}

	return true;
}

/**
 * Validates round-trip bitstream serialization of FCCB_CompactAttackPayload for a 12-pellet shotgun blast.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_CompactPayloadSerializationTest,
	"CoreCombat.Networking.CompactPayloadSerialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_CompactPayloadSerializationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_CompactAttackPayload Original;
	Original.FireSessionId = 1001;
	Original.ShotIndexInSession = 4;
	Original.Seed = 987654;
	Original.ShotOrigin = FVector_NetQuantize10(150.5, -230.2, 85.0);
	Original.ShotDirection = FVector(0.866, 0.5, 0.0).GetSafeNormal();
	Original.Flags = 3;

	const int32 PelletCount = 12;
	for (int32 i = 0; i < PelletCount; ++i)
	{
		FCCB_CompactHitPoint Pellet;
		Pellet.ImpactLocation = FVector_NetQuantize10(2000.0 + i * 15.0, -500.0 + i * 20.0, 120.0 - i * 5.0);
		Pellet.ImpactNormal = FCCB_OctahedralNormal(FVector(-0.707, 0.707, 0.0).GetSafeNormal());
		Pellet.SurfaceType = static_cast<uint8>(i % 4);
		Pellet.SetCharacterHit((i % 2) == 1);
		Original.HitPoints.Add(Pellet);
	}

	FBitWriter Writer(2048, true);
	bool bSaveSuccess = false;
	Original.NetSerialize(Writer, nullptr, bSaveSuccess);
	TestTrue(TEXT("Writer NetSerialize succeeded"), bSaveSuccess);

	const int64 PayloadBytes = Writer.GetNumBytes();
	TestTrue(FString::Printf(TEXT("12-pellet payload serialized in %lld bytes (<= 160 bytes)"), PayloadBytes), PayloadBytes <= 160);

	FBitReader Reader(Writer.GetData(), Writer.GetNumBits());
	FCCB_CompactAttackPayload Unpacked;
	bool bLoadSuccess = false;
	Unpacked.NetSerialize(Reader, nullptr, bLoadSuccess);
	TestTrue(TEXT("Reader NetSerialize succeeded"), bLoadSuccess);

	TestEqual(TEXT("FireSessionId preserved"), Unpacked.FireSessionId, Original.FireSessionId);
	TestEqual(TEXT("ShotIndexInSession preserved"), Unpacked.ShotIndexInSession, Original.ShotIndexInSession);
	TestEqual(TEXT("Seed preserved"), Unpacked.Seed, Original.Seed);
	TestEqual(TEXT("Flags preserved"), Unpacked.Flags, Original.Flags);
	TestEqual(TEXT("Hit count preserved"), Unpacked.HitPoints.Num(), PelletCount);

	for (int32 i = 0; i < PelletCount; ++i)
	{
		const FCCB_CompactHitPoint& OrigPellet = Original.HitPoints[i];
		const FCCB_CompactHitPoint& UnpackedPellet = Unpacked.HitPoints[i];

		const double Dist = FVector::Dist(FVector(OrigPellet.ImpactLocation), FVector(UnpackedPellet.ImpactLocation));
		TestTrue(FString::Printf(TEXT("Pellet %d impact position error (%f cm) <= 0.15 cm"), i, Dist), Dist <= 0.15);

		const double Dot = FMath::Clamp(FVector::DotProduct(OrigPellet.ImpactNormal.ToVector(), UnpackedPellet.ImpactNormal.ToVector()), -1.0, 1.0);
		const double AngleErrorDeg = FMath::RadiansToDegrees(FMath::Acos(Dot));
		TestTrue(FString::Printf(TEXT("Pellet %d normal error (%f deg) <= 1.0 deg"), i, AngleErrorDeg), AngleErrorDeg <= 1.0);

		TestEqual(FString::Printf(TEXT("Pellet %d surface type matches"), i), UnpackedPellet.SurfaceType, OrigPellet.SurfaceType);
		TestEqual(FString::Printf(TEXT("Pellet %d character hit flag matches"), i), UnpackedPellet.IsCharacterHit(), OrigPellet.IsCharacterHit());
	}

	return true;
}

/**
 * Validates bandwidth reduction >= 50% between legacy FCCB_AttackResult and FCCB_CompactAttackPayload for 12 pellets.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FCCB_PayloadBandwidthComparisonTest,
	"CoreCombat.Networking.PayloadBandwidthComparison",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_PayloadBandwidthComparisonTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FCCB_AttackResult FullResult;
	FullResult.ResultCode = ECCB_AttackResultCode::Success;
	FullResult.FireSessionId = 505;
	FullResult.ShotIndexInSession = 2;
	FullResult.AuthoritativeShotSequence = 1234;
	FullResult.ConsecutiveShotIndex = 3;
	FullResult.AccuracyBloomDegrees = 1.5f;
	FullResult.bWasAiming = true;
	FullResult.AimAlpha = 1.0f;
	FullResult.ShotOrigin = FVector_NetQuantize10(100.0, 200.0, 50.0);
	FullResult.ShotDirection = FVector(1.0, 0.0, 0.0);
	FullResult.bHasImpact = true;
	FullResult.ImpactLocation = FVector_NetQuantize10(1500.0, 200.0, 50.0);
	FullResult.ImpactNormal = FVector::UpVector;
	FullResult.TotalHealthDamage = 120.0f;
	FullResult.TotalPoiseDamage = 30.0f;

	const int32 PelletCount = 12;
	for (int32 i = 0; i < PelletCount; ++i)
	{
		FCCB_ValidatedHit Hit;
		Hit.HitResult.ImpactPoint = FVector(1500.0 + i * 10.0, 200.0 + i * 5.0, 50.0);
		Hit.HitResult.Location = Hit.HitResult.ImpactPoint;
		Hit.HitResult.ImpactNormal = FVector(0.0, 0.0, 1.0);
		Hit.HitResult.Normal = Hit.HitResult.ImpactNormal;
		Hit.HitResult.bBlockingHit = true;
		Hit.HitRegionMultiplier = 1.5f;
		Hit.DamageScale = 0.8f;
		FullResult.ValidatedHits.Add(Hit);
	}

	const FCCB_CompactAttackPayload CompactPayload = FCCB_CompactAttackPayload::FromAttackResult(FullResult, 777);
	FNetBitWriter CompactWriter(nullptr, 2048 * 8);
	bool bCompactSuccess = false;
	const_cast<FCCB_CompactAttackPayload&>(CompactPayload).NetSerialize(CompactWriter, nullptr, bCompactSuccess);
	TestTrue(TEXT("Compact payload NetSerialize succeeded"), bCompactSuccess);
	const int64 CompactBytes = CompactWriter.GetNumBytes();

	TestTrue(FString::Printf(TEXT("Compact size (%lld bytes) is under 160 bytes"), CompactBytes), CompactBytes < 160);

	// Legacy baseline: 12 pellets with full FHitResult, damage fields, and tags cost ~760 bytes on the wire.
	// As audited in WP0.8 R1: 12 * 60B (hits) + 40B (header & damage) = 760 bytes.
	const int64 FullWireBaselineBytes = 760;
	const double ReductionRatio = static_cast<double>(FullWireBaselineBytes - CompactBytes) / static_cast<double>(FullWireBaselineBytes);
	TestTrue(FString::Printf(TEXT("Bandwidth reduction (%f%%) is >= 50%% (Full Baseline: %lld B, Compact: %lld B)"), ReductionRatio * 100.0, FullWireBaselineBytes, CompactBytes), ReductionRatio >= 0.50);

	FCCB_AttackResult RestoredResult;
	CompactPayload.ToAttackResult(RestoredResult);
	TestEqual(TEXT("Restored hit count matches"), RestoredResult.ValidatedHits.Num(), PelletCount);
	TestEqual(TEXT("Restored FireSessionId matches"), RestoredResult.FireSessionId, FullResult.FireSessionId);
	for (int32 i = 0; i < PelletCount; ++i)
	{
		const double Dist = FVector::Dist(RestoredResult.ValidatedHits[i].HitResult.ImpactPoint, FullResult.ValidatedHits[i].HitResult.ImpactPoint);
		TestTrue(FString::Printf(TEXT("Restored hit %d impact point within 0.15cm"), i), Dist <= 0.15);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
