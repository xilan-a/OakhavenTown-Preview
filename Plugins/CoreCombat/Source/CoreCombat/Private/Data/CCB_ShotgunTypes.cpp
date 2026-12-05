// Copyright Epic Games, Inc. All Rights Reserved.

#include "Data/CCB_ShotgunTypes.h"
#include "Types/CCB_CombatTypes.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

void FCCB_ShotgunRules::GeneratePatternOffsets(
	ECCB_ShotgunPatternType PatternType,
	int32 PelletCount,
	const TArray<FVector2D>& CustomFixedOffsets,
	float RingRadius,
	uint32 Seed,
	TArray<FVector2D>& OutOffsets)
{
	OutOffsets.Reset();
	const int32 SafePellets = FMath::Max(PelletCount, 1);
	OutOffsets.Reserve(SafePellets);

	switch (PatternType)
	{
	case ECCB_ShotgunPatternType::FixedOffsets:
	{
		if (!CustomFixedOffsets.IsEmpty())
		{
			for (int32 i = 0; i < SafePellets; ++i)
			{
				OutOffsets.Add(CustomFixedOffsets[i % CustomFixedOffsets.Num()]);
			}
		}
		else
		{
			// Builtin fallback: 8-pellet circular cross
			static const FVector2D DefaultOffsets[] =
			{
				FVector2D(0.0f, 0.0f),
				FVector2D(0.7f, 0.0f), FVector2D(-0.7f, 0.0f),
				FVector2D(0.0f, 0.7f), FVector2D(0.0f, -0.7f),
				FVector2D(0.5f, 0.5f), FVector2D(-0.5f, 0.5f),
				FVector2D(0.5f, -0.5f)
			};
			for (int32 i = 0; i < SafePellets; ++i)
			{
				OutOffsets.Add(DefaultOffsets[i % UE_ARRAY_COUNT(DefaultOffsets)]);
			}
		}
		break;
	}

	case ECCB_ShotgunPatternType::RandomInCone:
	{
		FRandomStream Stream(Seed);
		for (int32 i = 0; i < SafePellets; ++i)
		{
			const float U1 = Stream.FRand();
			const float U2 = Stream.FRand();
			const float R = FMath::Sqrt(U1);
			const float Theta = U2 * 2.0f * UE_PI;
			OutOffsets.Add(FVector2D(R * FMath::Cos(Theta), R * FMath::Sin(Theta)));
		}
		break;
	}

	case ECCB_ShotgunPatternType::CenterAndRing:
	{
		// Center pellet
		OutOffsets.Add(FVector2D::ZeroVector);
		if (SafePellets > 1)
		{
			const int32 RingCount = SafePellets - 1;
			const float SafeRadius = FMath::Clamp(RingRadius, 0.05f, 1.0f);
			for (int32 i = 0; i < RingCount; ++i)
			{
				const float Angle = (static_cast<float>(i) / static_cast<float>(RingCount)) * 2.0f * UE_PI;
				OutOffsets.Add(FVector2D(SafeRadius * FMath::Cos(Angle), SafeRadius * FMath::Sin(Angle)));
			}
		}
		break;
	}

	case ECCB_ShotgunPatternType::Honeycomb:
	{
		OutOffsets.Add(FVector2D::ZeroVector);
		int32 Generated = 1;
		int32 RingIndex = 1;
		while (Generated < SafePellets)
		{
			const int32 HexInRing = RingIndex * 6;
			const float CurrentRadius = FMath::Min(RingIndex * 0.35f, 1.0f);
			for (int32 i = 0; i < HexInRing && Generated < SafePellets; ++i, ++Generated)
			{
				const float Angle = (static_cast<float>(i) / static_cast<float>(HexInRing)) * 2.0f * UE_PI;
				OutOffsets.Add(FVector2D(CurrentRadius * FMath::Cos(Angle), CurrentRadius * FMath::Sin(Angle)));
			}
			++RingIndex;
		}
		break;
	}
	}
}

FVector FCCB_ShotgunRules::OffsetToDirection(
	const FVector& BaseDirection,
	const FVector2D& Offset,
	float HalfAngleDegrees)
{
	if (BaseDirection.IsNearlyZero()) return FVector::ForwardVector;
	const FVector NormalBase = BaseDirection.GetSafeNormal();
	if (HalfAngleDegrees <= UE_KINDA_SMALL_NUMBER) return NormalBase;

	// UE left-handed basis: Right = Cross(Up, Forward), TrueUp = Cross(Forward, Right)
	const FVector Up = (FMath::Abs(NormalBase.Z) < 0.999f) ? FVector(0.0f, 0.0f, 1.0f) : FVector(1.0f, 0.0f, 0.0f);
	const FVector Right = FVector::CrossProduct(Up, NormalBase).GetSafeNormal();
	const FVector TrueUp = FVector::CrossProduct(NormalBase, Right).GetSafeNormal();

	const float MaxRad = FMath::DegreesToRadians(FMath::Clamp(HalfAngleDegrees, 0.0f, 89.0f));
	const float Tangent = FMath::Tan(MaxRad);

	return (NormalBase + Right * Offset.X * Tangent + TrueUp * Offset.Y * Tangent).GetSafeNormal();
}

void UCCB_ShotgunPatternAsset::ResolvePelletOffsets(
	int32 InPelletCount,
	int32 Seed,
	TArray<FVector2D>& OutOffsets) const
{
	FCCB_ShotgunRules::GeneratePatternOffsets(PatternType, InPelletCount, FixedOffsets, RingRadius, static_cast<uint32>(Seed), OutOffsets);
}

FVector UCCB_ShotgunPatternAsset::ResolvePelletDirection(
	const FVector& BaseDirection,
	int32 PelletIndex,
	int32 InPelletCount,
	int32 Seed,
	float CustomHalfAngle) const
{
	TArray<FVector2D> Offsets;
	ResolvePelletOffsets(InPelletCount, Seed, Offsets);
	if (Offsets.IsEmpty()) return BaseDirection.GetSafeNormal();

	const int32 SafeIndex = FMath::Abs(PelletIndex) % Offsets.Num();
	const float EffectiveHalfAngle = (CustomHalfAngle >= 0.0f) ? CustomHalfAngle : PatternHalfAngleDegrees;
	return FCCB_ShotgunRules::OffsetToDirection(BaseDirection, Offsets[SafeIndex], EffectiveHalfAngle);
}

#if WITH_EDITOR
EDataValidationResult UCCB_ShotgunPatternAsset::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (PatternHalfAngleDegrees <= 0.0f || PatternHalfAngleDegrees > 45.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidShotgunHalfAngle", "PatternHalfAngleDegrees must be in (0, 45]."));
		Result = EDataValidationResult::Invalid;
	}

	if (RingRadius < 0.05f || RingRadius > 1.0f)
	{
		Context.AddError(NSLOCTEXT("CoreCombat", "InvalidShotgunRingRadius", "RingRadius must be in [0.05, 1.0]."));
		Result = EDataValidationResult::Invalid;
	}

	if (PatternType == ECCB_ShotgunPatternType::FixedOffsets && FixedOffsets.IsEmpty())
	{
		Context.AddWarning(NSLOCTEXT("CoreCombat", "EmptyShotgunFixedOffsets", "FixedOffsets pattern has no authored offsets and will fall back to default 8-pellet cross."));
	}

	if (Context.GetNumErrors() > 0) return EDataValidationResult::Invalid;
	return (Result == EDataValidationResult::NotValidated) ? EDataValidationResult::Valid : Result;
}
#endif
