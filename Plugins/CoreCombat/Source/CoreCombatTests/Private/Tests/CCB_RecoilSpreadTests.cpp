// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Curves/CurveVector.h"
#include "Curves/CurveFloat.h"
#include "Types/CCB_CombatTypes.h"
#include "Solvers/CCB_SpreadModel.h"

#if WITH_DEV_AUTOMATION_TESTS

// 1. Recoil Pattern Curve Bit-For-Bit Determinism Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_RecoilPatternDeterminismTest, "CoreCombat.Recoil.PatternCurve.DeterministicBitForBit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RecoilPatternDeterminismTest::RunTest(const FString& Parameters)
{
	UCurveVector* Curve = NewObject<UCurveVector>();
	Curve->FloatCurves[0].AddKey(0.0f, 0.25f);  // Shot 0 Yaw
	Curve->FloatCurves[1].AddKey(0.0f, 1.20f);  // Shot 0 Pitch
	Curve->FloatCurves[0].AddKey(1.0f, -0.35f); // Shot 1 Yaw
	Curve->FloatCurves[1].AddKey(1.0f, 1.80f);  // Shot 1 Pitch
	Curve->FloatCurves[0].AddKey(2.0f, 0.50f);  // Shot 2 Yaw
	Curve->FloatCurves[1].AddKey(2.0f, 2.10f);  // Shot 2 Pitch

	FCCB_RecoilModelConfiguration Config;
	Config.RecoilPatternCurve = Curve;
	Config.bAddProceduralJitterToPattern = true;
	Config.RandomPitchJitterDegrees = 0.1f;
	Config.RandomYawJitterDegrees = 0.15f;
	Config.BurstClimbPerShot = 0.05f;

	FCCB_RecoilState State;
	State.bIsAiming = false;

	const uint32 TestSeed = 0xABCDEF01u;

	for (int32 Shot = 0; Shot < 3; ++Shot)
	{
		float PitchA = 0.0f;
		float YawA = 0.0f;
		CCB_ComputeRecoilStep(Shot, TestSeed, Config, State, PitchA, YawA);

		float PitchB = 0.0f;
		float YawB = 0.0f;
		CCB_ComputeRecoilStep(Shot, TestSeed, Config, State, PitchB, YawB);

		TestEqual(FString::Printf(TEXT("Shot %d Pitch bit-for-bit identical"), Shot), PitchA, PitchB);
		TestEqual(FString::Printf(TEXT("Shot %d Yaw bit-for-bit identical"), Shot), YawA, YawB);
	}

	return true;
}

// 2. First Shot Scale Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_RecoilFirstShotScaleTest, "CoreCombat.Recoil.PatternCurve.FirstShotScaling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RecoilFirstShotScaleTest::RunTest(const FString& Parameters)
{
	UCurveVector* Curve = NewObject<UCurveVector>();
	Curve->FloatCurves[0].AddKey(0.0f, 0.4f);
	Curve->FloatCurves[1].AddKey(0.0f, 2.0f);
	Curve->FloatCurves[0].AddKey(1.0f, 0.4f);
	Curve->FloatCurves[1].AddKey(1.0f, 2.0f);

	FCCB_RecoilModelConfiguration BaseConfig;
	BaseConfig.RecoilPatternCurve = Curve;
	BaseConfig.bAddProceduralJitterToPattern = false;
	BaseConfig.FirstShotScale = 1.0f;

	FCCB_RecoilModelConfiguration ScaledConfig = BaseConfig;
	ScaledConfig.FirstShotScale = 0.5f;

	FCCB_RecoilState State;

	float BasePitch0 = 0.0f, BaseYaw0 = 0.0f;
	CCB_ComputeRecoilStep(0, 12345, BaseConfig, State, BasePitch0, BaseYaw0);

	float ScaledPitch0 = 0.0f, ScaledYaw0 = 0.0f;
	CCB_ComputeRecoilStep(0, 12345, ScaledConfig, State, ScaledPitch0, ScaledYaw0);

	TestNearlyEqual(TEXT("First shot pitch scaled by 0.5"), ScaledPitch0, BasePitch0 * 0.5f, 1e-4f);
	TestNearlyEqual(TEXT("First shot yaw scaled by 0.5"), ScaledYaw0, BaseYaw0 * 0.5f, 1e-4f);

	// Second shot (ShotIndex 1) must NOT be scaled
	float BasePitch1 = 0.0f, BaseYaw1 = 0.0f;
	CCB_ComputeRecoilStep(1, 12345, BaseConfig, State, BasePitch1, BaseYaw1);

	float ScaledPitch1 = 0.0f, ScaledYaw1 = 0.0f;
	CCB_ComputeRecoilStep(1, 12345, ScaledConfig, State, ScaledPitch1, ScaledYaw1);

	TestEqual(TEXT("Second shot unaffected by FirstShotScale"), ScaledPitch1, BasePitch1);
	TestEqual(TEXT("Second shot unaffected by FirstShotScale"), ScaledYaw1, BaseYaw1);

	return true;
}

// 3. Backward Compatibility B2 Test (Null curve fallback)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_RecoilBackwardCompatibilityTest, "CoreCombat.Recoil.BackwardCompatibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RecoilBackwardCompatibilityTest::RunTest(const FString& Parameters)
{
	FCCB_RecoilModelConfiguration Config;
	Config.RecoilPatternCurve = nullptr;
	Config.RecoilPattern.Empty();
	Config.VerticalRecoilMinDegrees = 1.0f;
	Config.VerticalRecoilMaxDegrees = 1.5f;
	Config.MaxVerticalRecoilDegrees = 4.0f;
	Config.HorizontalRecoilMinDegrees = -0.5f;
	Config.HorizontalRecoilMaxDegrees = 0.5f;
	Config.MaxHorizontalRecoilDegrees = 2.0f;
	Config.FirstShotScale = 1.0f;
	Config.RecoilRandomness = 1.0f;

	FCCB_RecoilState State;
	float Pitch = 0.0f, Yaw = 0.0f;
	CCB_ComputeRecoilStep(0, 777, Config, State, Pitch, Yaw);

	TestTrue(TEXT("Pitch bounded within valid range"), Pitch >= 0.8f && Pitch <= 4.0f);
	TestTrue(TEXT("Yaw bounded within valid range"), Yaw >= -2.0f && Yaw <= 2.0f);

	return true;
}

// 4. Counter-recoil Non-Overshoot Damping Stability Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_RecoilCounterRecoilStabilityTest, "CoreCombat.Recoil.CounterRecoilNonOvershoot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_RecoilCounterRecoilStabilityTest::RunTest(const FString& Parameters)
{
	float Position = 5.0f;
	float Velocity = -20.0f;
	const float Frequency = 12.0f;
	const float DampingRatio = 1.0f; // Critical damping
	const float DeltaTime = 0.016f;

	bool bOvershotPastZero = false;

	for (int32 Step = 0; Step < 60; ++Step)
	{
		CCB_Math::StepDampedSpring(Position, Velocity, Frequency, DampingRatio, DeltaTime);
		if (Position < -0.001f)
		{
			bOvershotPastZero = true;
			break;
		}
	}

	TestFalse(TEXT("Critically damped spring does not overshoot zero"), bOvershotPastZero);
	TestTrue(TEXT("Position successfully converged close to zero"), FMath::Abs(Position) < 0.2f);

	return true;
}

// 5. Spread Determinism Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SpreadDeterminismTest, "CoreCombat.Spread.DeterministicBitForBit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SpreadDeterminismTest::RunTest(const FString& Parameters)
{
	const FVector BaseDir = FVector(1.0f, 0.0f, 0.0f);
	const float SpreadAngle = 3.5f;
	const uint32 Seed = 0xCAFEBABEu;

	for (int32 Shot = 0; Shot < 5; ++Shot)
	{
		const FVector DirA = FCCB_SpreadModel::ComputeSpreadDirection(BaseDir, SpreadAngle, Seed, Shot);
		const FVector DirB = FCCB_SpreadModel::ComputeSpreadDirection(BaseDir, SpreadAngle, Seed, Shot);
		TestEqual(FString::Printf(TEXT("Shot %d 3D direction bit-for-bit identical"), Shot), DirA, DirB);

		const FVector2D OffsetA = FCCB_SpreadModel::Compute2DSpreadOffset(SpreadAngle, Seed, Shot);
		const FVector2D OffsetB = FCCB_SpreadModel::Compute2DSpreadOffset(SpreadAngle, Seed, Shot);
		TestEqual(FString::Printf(TEXT("Shot %d 2D offset bit-for-bit identical"), Shot), OffsetA, OffsetB);
	}

	return true;
}

// 6. Spread Stance and ADS Convergence Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SpreadStanceAndConvergenceTest, "CoreCombat.Spread.StanceAndConvergence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SpreadStanceAndConvergenceTest::RunTest(const FString& Parameters)
{
	FCCB_SpreadModelConfiguration Config;
	Config.BaseHipSpreadDegrees = 3.0f;
	Config.BaseAimedSpreadDegrees = 0.5f;
	Config.CrouchMultiplier = 0.7f;
	Config.MovementMultiplier = 1.6f;
	Config.InAirMultiplier = 2.4f;

	FCCB_SpreadState StateHip;
	StateHip.AimProgress = 0.0f;
	const float HipSpread = FCCB_SpreadModel::ComputeEffectiveSpreadHalfAngle(Config, StateHip);
	TestEqual(TEXT("Base hip spread matches configuration"), HipSpread, 3.0f);

	FCCB_SpreadState StateAim;
	StateAim.AimProgress = 1.0f;
	const float AimSpread = FCCB_SpreadModel::ComputeEffectiveSpreadHalfAngle(Config, StateAim);
	TestEqual(TEXT("Fully aimed spread matches configuration"), AimSpread, 0.5f);

	// Crouch test
	FCCB_SpreadState StateCrouch = StateHip;
	StateCrouch.bIsCrouched = true;
	const float CrouchSpread = FCCB_SpreadModel::ComputeEffectiveSpreadHalfAngle(Config, StateCrouch);
	TestNearlyEqual(TEXT("Crouch spread is scaled by 0.7"), CrouchSpread, 3.0f * 0.7f, 1e-4f);

	// Moving test
	FCCB_SpreadState StateMoving = StateHip;
	StateMoving.bIsMoving = true;
	const float MoveSpread = FCCB_SpreadModel::ComputeEffectiveSpreadHalfAngle(Config, StateMoving);
	TestNearlyEqual(TEXT("Movement spread is scaled by 1.6"), MoveSpread, 3.0f * 1.6f, 1e-4f);

	// Airborne test
	FCCB_SpreadState StateAir = StateHip;
	StateAir.bIsInAir = true;
	const float AirSpread = FCCB_SpreadModel::ComputeEffectiveSpreadHalfAngle(Config, StateAir);
	TestNearlyEqual(TEXT("In-air spread is scaled by 2.4"), AirSpread, 3.0f * 2.4f, 1e-4f);

	return true;
}

// 7. Spread Statistical Distribution Test (1000 samples)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SpreadStatisticalDistributionTest, "CoreCombat.Spread.StatisticalDistribution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SpreadStatisticalDistributionTest::RunTest(const FString& Parameters)
{
	const FVector BaseDir = FVector(0.0f, 1.0f, 0.0f);
	const float SpreadAngle = 4.0f;
	const uint32 Seed = 0x1337BEEFu;
	const int32 NumSamples = 1000;

	double SumX = 0.0;
	double SumY = 0.0;
	bool bAllWithinCone = true;

	for (int32 i = 0; i < NumSamples; ++i)
	{
		const FVector Dir = FCCB_SpreadModel::ComputeSpreadDirection(BaseDir, SpreadAngle, Seed, i);
		const FVector2D Offset = FCCB_SpreadModel::Compute2DSpreadOffset(SpreadAngle, Seed, i);

		// Angular deviation check
		const float Dot = FVector::DotProduct(BaseDir, Dir);
		const float AngleDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Dot, -1.0f, 1.0f)));
		if (AngleDeg > SpreadAngle + 0.01f)
		{
			bAllWithinCone = false;
		}

		// Disc radius check
		if (Offset.Size() > SpreadAngle * 1.0001f)
		{
			bAllWithinCone = false;
		}

		SumX += Offset.X;
		SumY += Offset.Y;
	}

	TestTrue(TEXT("All 1000 samples strictly contained within cone and disc bounds"), bAllWithinCone);

	const double MeanX = SumX / NumSamples;
	const double MeanY = SumY / NumSamples;

	// Statistical zero-mean expectation (within 0.2 deg for 1000 uniform disc samples)
	TestTrue(FString::Printf(TEXT("Expectation of X deviation is near zero (Mean: %.4f)"), MeanX), FMath::Abs(MeanX) < 0.25);
	TestTrue(FString::Printf(TEXT("Expectation of Y deviation is near zero (Mean: %.4f)"), MeanY), FMath::Abs(MeanY) < 0.25);

	return true;
}

// 8. Spread Bloom Accumulation and Recovery Test
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCCB_SpreadBloomAndRecoveryTest, "CoreCombat.Spread.BloomAndRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCCB_SpreadBloomAndRecoveryTest::RunTest(const FString& Parameters)
{
	FCCB_SpreadModelConfiguration Config;
	Config.BloomPerShotDegrees = 0.5f;
	Config.MaxBloomDegrees = 2.0f;
	Config.RecoveryDelaySeconds = 0.1f;
	Config.RecoveryRateDegreesPerSecond = 5.0f;

	FCCB_SpreadState State;
	TestEqual(TEXT("Initial bloom is 0"), State.CurrentBloomDegrees, 0.0f);

	// Add 3 shots: bloom reaches 1.5
	FCCB_SpreadModel::AddSpreadBloom(State, Config);
	FCCB_SpreadModel::AddSpreadBloom(State, Config);
	FCCB_SpreadModel::AddSpreadBloom(State, Config);
	TestNearlyEqual(TEXT("Bloom after 3 shots is 1.5"), State.CurrentBloomDegrees, 1.5f, 1e-4f);

	// Add 2 more shots: bloom clamps at MaxBloom 2.0
	FCCB_SpreadModel::AddSpreadBloom(State, Config);
	FCCB_SpreadModel::AddSpreadBloom(State, Config);
	TestEqual(TEXT("Bloom clamped at MaxBloom 2.0"), State.CurrentBloomDegrees, 2.0f);

	// Recovery step during delay: no bloom removed
	FCCB_SpreadModel::StepSpreadRecovery(State, 0.05f, Config);
	TestEqual(TEXT("Bloom preserved during recovery delay"), State.CurrentBloomDegrees, 2.0f);

	// Step recovery past delay (e.g. 0.2s of active recovery -> removes 1.0 deg)
	FCCB_SpreadModel::StepSpreadRecovery(State, 0.25f, Config);
	TestNearlyEqual(TEXT("Bloom recovered by 1.0 deg"), State.CurrentBloomDegrees, 1.0f, 1e-4f);

	// Step recovery fully: bloom reaches 0.0
	FCCB_SpreadModel::StepSpreadRecovery(State, 1.0f, Config);
	TestEqual(TEXT("Bloom fully recovered to 0.0"), State.CurrentBloomDegrees, 0.0f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
