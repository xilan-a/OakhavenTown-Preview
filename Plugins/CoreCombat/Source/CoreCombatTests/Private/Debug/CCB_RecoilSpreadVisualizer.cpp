// Copyright Cooker Game. All Rights Reserved.

#include "Debug/CCB_RecoilSpreadVisualizer.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> CVarDebugRecoilSpread(
	TEXT("ccb.debug.recoilspread"),
	0,
	TEXT("启用后坐力与散布游戏内调试叠层 (0=关闭, 1=开启)"),
	ECVF_Cheat);

TArray<FCCB_RecoilBandPoint> UCCB_RecoilSpreadVisualizer::GenerateRecoilEnvelopeBand(
	float BasePitch,
	float BaseYaw,
	float RandomPitch,
	float RandomYaw,
	int32 ShotCount,
	const TArray<int32>& Seeds)
{
	if (ShotCount <= 0 || Seeds.Num() == 0) return TArray<FCCB_RecoilBandPoint>();

	// 1. 生成所有种子的独立轨迹
	TArray<TArray<FVector2D>> AllTrajectories;
	for (int32 Seed : Seeds)
	{
		AllTrajectories.Add(GenerateSingleTrajectory(BasePitch, BaseYaw, RandomPitch, RandomYaw, ShotCount, Seed));
	}

	// 2. 逐发聚合统计 (均值与极值包络)
	TArray<FCCB_RecoilBandPoint> Result;
	Result.Reserve(ShotCount);

	const float InvSeedCount = 1.0f / (float)Seeds.Num();
	for (int32 ShotIdx = 0; ShotIdx < ShotCount; ++ShotIdx)
	{
		FCCB_RecoilBandPoint BandPoint;
		BandPoint.ShotIndex = ShotIdx;

		FVector2D Sum(0.0f, 0.0f);
		FVector2D MinVal(TNumericLimits<float>::Max(), TNumericLimits<float>::Max());
		FVector2D MaxVal(-TNumericLimits<float>::Max(), -TNumericLimits<float>::Max());

		for (int32 s = 0; s < AllTrajectories.Num(); ++s)
		{
			const FVector2D& Pt = AllTrajectories[s][ShotIdx];
			Sum += Pt;
			MinVal.X = FMath::Min(MinVal.X, Pt.X);
			MinVal.Y = FMath::Min(MinVal.Y, Pt.Y);
			MaxVal.X = FMath::Max(MaxVal.X, Pt.X);
			MaxVal.Y = FMath::Max(MaxVal.Y, Pt.Y);
		}

		BandPoint.MeanOffset = Sum * InvSeedCount;
		BandPoint.MinBound = MinVal;
		BandPoint.MaxBound = MaxVal;
		Result.Add(BandPoint);
	}

	return Result;
}

FCCB_SpreadProjectionSample UCCB_RecoilSpreadVisualizer::ComputeSpreadProjection(float HalfAngleDeg, float DistanceMeters)
{
	FCCB_SpreadProjectionSample Sample;
	const float ClampedAngle = FMath::IsFinite(HalfAngleDeg) ? FMath::Clamp(HalfAngleDeg, 0.0f, 89.0f) : 0.0f;
	const float SafeDist = FMath::IsFinite(DistanceMeters) ? FMath::Max(0.0f, DistanceMeters) : 0.0f;

	Sample.DistanceMeters = SafeDist;
	Sample.HalfConeAngleDegrees = ClampedAngle;

	const float HalfRad = FMath::DegreesToRadians(ClampedAngle);
	Sample.ProjectedRadiusCm = FMath::Max(0.0f, SafeDist * 100.0f * FMath::Tan(HalfRad));
	return Sample;
}

TArray<FVector2D> UCCB_RecoilSpreadVisualizer::GenerateSingleTrajectory(
	float BasePitch,
	float BaseYaw,
	float RandomPitch,
	float RandomYaw,
	int32 ShotCount,
	int32 Seed)
{
	if (ShotCount <= 0) return TArray<FVector2D>();

	FRandomStream Stream(Seed);
	TArray<FVector2D> Points;
	Points.Reserve(ShotCount);

	for (int32 i = 0; i < ShotCount; ++i)
	{
		const float ShotFactor = (float)(i + 1);
		const float RandP = RandomPitch > 0.0f ? Stream.FRandRange(-RandomPitch, RandomPitch) : 0.0f;
		const float RandY = RandomYaw > 0.0f ? Stream.FRandRange(-RandomYaw, RandomYaw) : 0.0f;

		const float FinalPitch = BasePitch * ShotFactor + RandP;
		const float FinalYaw = BaseYaw * ShotFactor + RandY;
		Points.Add(FVector2D(FinalPitch, FinalYaw));
	}

	return Points;
}

FString UCCB_RecoilSpreadVisualizer::ExportTrajectoryToJson(const TArray<FVector2D>& Points)
{
	FString Json = TEXT("{\"ShotCount\":") + FString::FromInt(Points.Num()) + TEXT(",\"Points\":[");
	for (int32 i = 0; i < Points.Num(); ++i)
	{
		if (i > 0) Json += TEXT(",");
		Json += FString::Printf(TEXT("{\"Shot\":%d,\"Pitch\":%.4f,\"Yaw\":%.4f}"), i, Points[i].X, Points[i].Y);
	}
	Json += TEXT("]}");
	return Json;
}

// -----------------------------------------------------------------------------------------
// UCCB_RecoilSpreadDebugVisualizer
// -----------------------------------------------------------------------------------------

UCCB_RecoilSpreadDebugVisualizer::UCCB_RecoilSpreadDebugVisualizer()
{
	PrimaryComponentTick.bCanEverTick = false;
}

bool UCCB_RecoilSpreadDebugVisualizer::IsOverlayEnabled()
{
	return CVarDebugRecoilSpread.GetValueOnAnyThread() > 0;
}

void UCCB_RecoilSpreadDebugVisualizer::RecordLiveShot(const FVector2D& RecoilOffset, const FVector& WorldHitPoint)
{
	if (!IsOverlayEnabled()) return;

	const int32 SafeCapacity = FMath::Clamp(MaxRecordedShots, 1, 4096);
	if (RecordedOffsets.Num() < SafeCapacity)
	{
		RecordedOffsets.Add(RecoilOffset);
		RecordedHitPoints.Add(WorldHitPoint);
		RingWriteCursor = RecordedOffsets.Num() % SafeCapacity;
	}
	else
	{
		if (RecordedOffsets.Num() > SafeCapacity)
		{
			RecordedOffsets.SetNum(SafeCapacity);
			RecordedHitPoints.SetNum(SafeCapacity);
		}
		RingWriteCursor %= SafeCapacity;
		RecordedOffsets[RingWriteCursor] = RecoilOffset;
		RecordedHitPoints[RingWriteCursor] = WorldHitPoint;
		RingWriteCursor = (RingWriteCursor + 1) % SafeCapacity;
	}

	if (!IsRunningDedicatedServer())
	{
		if (UWorld* World = GetWorld())
		{
			DrawDebugSphere(World, WorldHitPoint, 4.0f, 6, FColor::Cyan, false, 2.0f, 0, 1.0f);
		}
	}
}

void UCCB_RecoilSpreadDebugVisualizer::ClearLiveShots()
{
	RecordedOffsets.Empty();
	RecordedHitPoints.Empty();
	RingWriteCursor = 0;
}
