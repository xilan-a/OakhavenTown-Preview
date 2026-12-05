// Copyright @Xilan

#include "Solvers/GWM_TrackingMath.h"
#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"
#include "Math/NumericLimits.h"

namespace GWM_TrackingMathInternal
{
	static bool IsFinite2D(const FVector2D& Vec)
	{
		return FMath::IsFinite(Vec.X) && FMath::IsFinite(Vec.Y);
	}

	static bool IsFinite3D(const FVector& Vec)
	{
		return FMath::IsFinite(Vec.X) && FMath::IsFinite(Vec.Y) && FMath::IsFinite(Vec.Z);
	}

	static bool IsFiniteRotator(const FRotator& Rot)
	{
		return FMath::IsFinite(Rot.Pitch) && FMath::IsFinite(Rot.Yaw) && FMath::IsFinite(Rot.Roll);
	}

	static bool IsFiniteMargin(const FMargin& Margin)
	{
		return FMath::IsFinite(Margin.Left)
			&& FMath::IsFinite(Margin.Top)
			&& FMath::IsFinite(Margin.Right)
			&& FMath::IsFinite(Margin.Bottom);
	}

	static bool ComputeSafeRect(
		const FVector2D& ViewportSize,
		const FMargin& EdgePadding,
		double& OutLeft,
		double& OutTop,
		double& OutRight,
		double& OutBottom)
	{
		if (!IsFinite2D(ViewportSize) || !IsFiniteMargin(EdgePadding)) return false;
		if (ViewportSize.X <= 0.0 || ViewportSize.Y <= 0.0) return false;

		const double PadLeft = FMath::Max(0.0, static_cast<double>(EdgePadding.Left));
		const double PadTop = FMath::Max(0.0, static_cast<double>(EdgePadding.Top));
		const double PadRight = FMath::Max(0.0, static_cast<double>(EdgePadding.Right));
		const double PadBottom = FMath::Max(0.0, static_cast<double>(EdgePadding.Bottom));

		OutLeft = FMath::Clamp(PadLeft, 0.0, ViewportSize.X);
		OutRight = FMath::Clamp(ViewportSize.X - PadRight, 0.0, ViewportSize.X);
		if (OutLeft > OutRight)
		{
			const double MidX = ViewportSize.X * 0.5;
			OutLeft = MidX;
			OutRight = MidX;
		}

		OutTop = FMath::Clamp(PadTop, 0.0, ViewportSize.Y);
		OutBottom = FMath::Clamp(ViewportSize.Y - PadBottom, 0.0, ViewportSize.Y);
		if (OutTop > OutBottom)
		{
			const double MidY = ViewportSize.Y * 0.5;
			OutTop = MidY;
			OutBottom = MidY;
		}

		return true;
	}

	static bool GetPlayerSubViewportSize(const APlayerController* PC, FVector2D& OutViewportSize)
	{
		if (!IsValid(PC)) return false;

		int32 SizeX = 0;
		int32 SizeY = 0;
		PC->GetViewportSize(SizeX, SizeY);
		if (SizeX <= 0 || SizeY <= 0) return false;

		double ViewWidth = static_cast<double>(SizeX);
		double ViewHeight = static_cast<double>(SizeY);
		if (const ULocalPlayer* LP = PC->GetLocalPlayer())
		{
			if (IsFinite2D(LP->Size) && LP->Size.X > 0.0 && LP->Size.Y > 0.0)
			{
				ViewWidth *= LP->Size.X;
				ViewHeight *= LP->Size.Y;
			}
		}

		if (!FMath::IsFinite(ViewWidth) || !FMath::IsFinite(ViewHeight) || ViewWidth <= 0.0 || ViewHeight <= 0.0) return false;

		OutViewportSize = FVector2D(ViewWidth, ViewHeight);
		return true;
	}
}

bool UGWM_TrackingMath::ProjectWorldToClampedScreen(
	APlayerController* PC,
	const FVector& WorldLocation,
	const FMargin& EdgePadding,
	FGWM_ArrowLayout& OutLayout,
	bool& bOutIsClamped)
{
	bOutIsClamped = false;

	if (!IsValid(PC)) return false;
	if (!GWM_TrackingMathInternal::IsFinite3D(WorldLocation) || !GWM_TrackingMathInternal::IsFiniteMargin(EdgePadding)) return false;

	FVector2D ViewportSize = FVector2D::ZeroVector;
	if (!GWM_TrackingMathInternal::GetPlayerSubViewportSize(PC, ViewportSize)) return false;

	const FVector2D ScreenCenter = ViewportSize * 0.5;

	// 1. 判断是否在相机后方
	FVector CamLoc = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	PC->GetPlayerViewPoint(CamLoc, CamRot);
	if (!GWM_TrackingMathInternal::IsFinite3D(CamLoc) || !GWM_TrackingMathInternal::IsFiniteRotator(CamRot)) return false;

	const FVector LocalDir = CamRot.UnrotateVector(WorldLocation - CamLoc);
	if (!GWM_TrackingMathInternal::IsFinite3D(LocalDir)) return false;

	const bool bBehindCamera = (LocalDir.X <= 0.0);

	FVector2D Intersection = FVector2D::ZeroVector;
	float AngleDegrees = 0.0f;

	if (bBehindCamera)
	{
		// 目标在相机后方：根据相机局部空间方向推导屏幕射线（+Y朝右，+Z朝上->屏幕-Y）
		FVector2D RayDir(LocalDir.Y, -LocalDir.Z);
		if (RayDir.IsNearlyZero()) RayDir = FVector2D(0.0, 1.0);
		RayDir.Normalize();

		if (!CalculateScreenEdgeIntersectionFromRay(ScreenCenter, RayDir, ViewportSize, EdgePadding, Intersection, AngleDegrees)) return false;
		bOutIsClamped = true;
	}
	else
	{
		// 与 TrackingSubsystem 统一使用 bPlayerViewportRelative = true 并匹配本地玩家子视口尺寸（兼容分屏）
		FVector2D ScreenTarget = FVector2D::ZeroVector;
		const bool bProjected = PC->ProjectWorldLocationToScreen(WorldLocation, ScreenTarget, true);
		if (!bProjected || !GWM_TrackingMathInternal::IsFinite2D(ScreenTarget))
		{
			FVector2D RayDir(LocalDir.Y, -LocalDir.Z);
			if (RayDir.IsNearlyZero()) RayDir = FVector2D(0.0, 1.0);
			RayDir.Normalize();
			if (!CalculateScreenEdgeIntersectionFromRay(ScreenCenter, RayDir, ViewportSize, EdgePadding, Intersection, AngleDegrees)) return false;
			bOutIsClamped = true;
		}
		else
		{
			bOutIsClamped = CalculateScreenEdgeIntersection(ScreenCenter, ScreenTarget, ViewportSize, EdgePadding, false, Intersection, AngleDegrees);
		}
	}

	OutLayout.ScreenPosition = Intersection;
	OutLayout.AngleDegrees = AngleDegrees;
	OutLayout.Opacity = 1.0f;
	OutLayout.bShowDistance = true;
	OutLayout.bShowName = true;

	return true;
}

bool UGWM_TrackingMath::CalculateScreenEdgeIntersection(
	const FVector2D& ScreenCenter,
	const FVector2D& ScreenTarget,
	const FVector2D& ViewportSize,
	const FMargin& EdgePadding,
	bool bBehindCamera,
	FVector2D& OutIntersection,
	float& OutAngleDegrees)
{
	OutIntersection = FVector2D::ZeroVector;
	OutAngleDegrees = 0.0f;

	if (!GWM_TrackingMathInternal::IsFinite2D(ScreenCenter) || !GWM_TrackingMathInternal::IsFinite2D(ScreenTarget)) return false;

	double LeftBound = 0.0;
	double TopBound = 0.0;
	double RightBound = 0.0;
	double BottomBound = 0.0;
	if (!GWM_TrackingMathInternal::ComputeSafeRect(ViewportSize, EdgePadding, LeftBound, TopBound, RightBound, BottomBound)) return false;

	// 1. 若在相机前方且处于安全边距内，无需裁剪
	if (!bBehindCamera
		&& ScreenTarget.X >= LeftBound && ScreenTarget.X <= RightBound
		&& ScreenTarget.Y >= TopBound && ScreenTarget.Y <= BottomBound)
	{
		OutIntersection = ScreenTarget;
		const FVector2D Dir = ScreenTarget - ScreenCenter;
		OutAngleDegrees = Dir.IsNearlyZero() ? 0.0f : static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)));
		return false;
	}

	// 2. 计算方向向量
	FVector2D RayDir = ScreenTarget - ScreenCenter;
	if (bBehindCamera)
	{
		RayDir = -RayDir;
		if (RayDir.IsNearlyZero()) RayDir = FVector2D(0.0, 1.0);
	}

	return CalculateScreenEdgeIntersectionFromRay(ScreenCenter, RayDir, ViewportSize, EdgePadding, OutIntersection, OutAngleDegrees);
}

bool UGWM_TrackingMath::CalculateScreenEdgeIntersectionFromRay(
	const FVector2D& ScreenCenter,
	const FVector2D& RayDir,
	const FVector2D& ViewportSize,
	const FMargin& EdgePadding,
	FVector2D& OutIntersection,
	float& OutAngleDegrees)
{
	OutIntersection = FVector2D::ZeroVector;
	OutAngleDegrees = 0.0f;

	if (!GWM_TrackingMathInternal::IsFinite2D(ScreenCenter) || !GWM_TrackingMathInternal::IsFinite2D(RayDir)) return false;

	double LeftBound = 0.0;
	double TopBound = 0.0;
	double RightBound = 0.0;
	double BottomBound = 0.0;
	if (!GWM_TrackingMathInternal::ComputeSafeRect(ViewportSize, EdgePadding, LeftBound, TopBound, RightBound, BottomBound)) return false;

	// 保证射线起点位于安全矩形内部，彻底杜绝非对称 Padding 或小窗口下产生负 t 反向投射
	FVector2D SafeOrigin = ScreenCenter;
	if (SafeOrigin.X < LeftBound || SafeOrigin.X > RightBound || SafeOrigin.Y < TopBound || SafeOrigin.Y > BottomBound)
	{
		SafeOrigin.X = (LeftBound + RightBound) * 0.5;
		SafeOrigin.Y = (TopBound + BottomBound) * 0.5;
	}

	// 零射线统一回退至正下方 (0, 1) -> 90 度，与相机正后方兜底策略完全一致
	FVector2D NormalizedRayDir = RayDir;
	if (NormalizedRayDir.IsNearlyZero()) NormalizedRayDir = FVector2D(0.0, 1.0);
	NormalizedRayDir.Normalize();
	if (!GWM_TrackingMathInternal::IsFinite2D(NormalizedRayDir)) return false;

	// 3. 计算旋转角度 (0 度朝右，90 度朝下，-90 度朝上，180 度朝左)
	OutAngleDegrees = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(NormalizedRayDir.Y, NormalizedRayDir.X)));

	// 4. Ray-Box 求交（SafeOrigin 位于安全盒内，tX 与 tY 必 >= 0）
	double tX = TNumericLimits<double>::Max();
	if (NormalizedRayDir.X > 1e-6)
	{
		tX = (RightBound - SafeOrigin.X) / NormalizedRayDir.X;
	}
	else if (NormalizedRayDir.X < -1e-6)
	{
		tX = (LeftBound - SafeOrigin.X) / NormalizedRayDir.X;
	}

	double tY = TNumericLimits<double>::Max();
	if (NormalizedRayDir.Y > 1e-6)
	{
		tY = (BottomBound - SafeOrigin.Y) / NormalizedRayDir.Y;
	}
	else if (NormalizedRayDir.Y < -1e-6)
	{
		tY = (TopBound - SafeOrigin.Y) / NormalizedRayDir.Y;
	}

	double t = FMath::Min(tX, tY);
	if (!FMath::IsFinite(t) || t < 0.0) t = 0.0;

	OutIntersection = SafeOrigin + NormalizedRayDir * t;

	// 限制在边界范围内防止微小浮点溢出
	OutIntersection.X = FMath::Clamp(OutIntersection.X, LeftBound, RightBound);
	OutIntersection.Y = FMath::Clamp(OutIntersection.Y, TopBound, BottomBound);

	return true;
}

FText UGWM_TrackingMath::FormatDistanceText(float DistanceInCentimeters)
{
	const double SafeCm = FMath::IsFinite(DistanceInCentimeters) ? FMath::Max(0.0, static_cast<double>(DistanceInCentimeters)) : 0.0;
	const double Meters = SafeCm / 100.0;
	if (Meters >= 999.5)
	{
		const double Kilometers = Meters / 1000.0;
		FNumberFormattingOptions KmOptions;
		KmOptions.SetUseGrouping(false)
			.SetMinimumFractionalDigits(1)
			.SetMaximumFractionalDigits(1)
			.SetRoundingMode(ERoundingMode::HalfFromZero);
		return FText::Format(NSLOCTEXT("GWM", "DistanceKm", "{0} km"), FText::AsNumber(Kilometers, &KmOptions));
	}

	FNumberFormattingOptions MeterOptions;
	MeterOptions.SetUseGrouping(false)
		.SetMaximumFractionalDigits(0)
		.SetRoundingMode(ERoundingMode::HalfFromZero);
	return FText::Format(NSLOCTEXT("GWM", "DistanceM", "{0} m"), FText::AsNumber(FMath::RoundToInt(Meters), &MeterOptions));
}

bool UGWM_TrackingMath::TriangulatePolygonEarClipping(const TArray<FVector2D>& Vertices, TArray<int32>& OutIndices)
{
	OutIndices.Reset();
	const int32 NumVerts = Vertices.Num();
	if (NumVerts < 3) return false;

	// 1. 校验全部顶点为有限值并计算包围盒尺度
	double MinX = TNumericLimits<double>::Max();
	double MaxX = TNumericLimits<double>::Lowest();
	double MinY = TNumericLimits<double>::Max();
	double MaxY = TNumericLimits<double>::Lowest();
	for (const FVector2D& V : Vertices)
	{
		if (!GWM_TrackingMathInternal::IsFinite2D(V)) return false;
		MinX = FMath::Min(MinX, V.X);
		MaxX = FMath::Max(MaxX, V.X);
		MinY = FMath::Min(MinY, V.Y);
		MaxY = FMath::Max(MaxY, V.Y);
	}

	const double MaxSpan = FMath::Max(MaxX - MinX, MaxY - MinY);
	if (!FMath::IsFinite(MaxSpan) || MaxSpan <= 1e-12) return false;

	// 基于包围盒尺度动态推导距离与面积容差（同时适配 [0,1] UV 小尺度与厘米级大世界尺度）
	const double DistEps = MaxSpan * 1e-7;
	const double DistEpsSq = DistEps * DistEps;
	const double AreaEps = (MaxSpan * MaxSpan) * 1e-10;

	auto Cross2D = [](const FVector2D& A, const FVector2D& B, const FVector2D& C) -> double
	{
		return (B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X);
	};

	// 2. 预处理：保留原始索引，剔除首尾闭合重复点、连续重复点与共线中间点
	TArray<int32> CleanIndices;
	CleanIndices.Reserve(NumVerts);
	for (int32 i = 0; i < NumVerts; ++i)
	{
		if (CleanIndices.Num() > 0 && FVector2D::DistSquared(Vertices[CleanIndices.Last()], Vertices[i]) <= DistEpsSq) continue;
		CleanIndices.Add(i);
	}
	while (CleanIndices.Num() > 1 && FVector2D::DistSquared(Vertices[CleanIndices[0]], Vertices[CleanIndices.Last()]) <= DistEpsSq)
	{
		CleanIndices.Pop();
	}

	bool bRemovedAny = true;
	while (bRemovedAny && CleanIndices.Num() >= 3)
	{
		bRemovedAny = false;
		for (int32 i = 0; i < CleanIndices.Num() && CleanIndices.Num() >= 3; ++i)
		{
			const int32 Count = CleanIndices.Num();
			const int32 PrevIdx = (i + Count - 1) % Count;
			const int32 NextIdx = (i + 1) % Count;
			const FVector2D& A = Vertices[CleanIndices[PrevIdx]];
			const FVector2D& B = Vertices[CleanIndices[i]];
			const FVector2D& C = Vertices[CleanIndices[NextIdx]];

			const bool bZeroDistPrev = FVector2D::DistSquared(A, B) <= DistEpsSq;
			const bool bZeroDistNext = FVector2D::DistSquared(B, C) <= DistEpsSq;
			const bool bZeroWidthSpike = FVector2D::DistSquared(A, C) <= DistEpsSq;
			const double Cross = Cross2D(A, B, C);
			const double Dot = (B.X - A.X) * (C.X - B.X) + (B.Y - A.Y) * (C.Y - B.Y);
			const bool bCollinearIntermediate = (FMath::Abs(Cross) <= AreaEps) && (Dot >= 0.0);

			if (bZeroDistPrev || bZeroDistNext || bZeroWidthSpike || bCollinearIntermediate)
			{
				CleanIndices.RemoveAt(i);
				bRemovedAny = true;
				break;
			}
		}
	}

	const int32 CleanCount = CleanIndices.Num();
	if (CleanCount < 3) return false;

	// 3. 计算相对原点的多边形有向面积（避免大坐标相减丢精度）以统一 CCW 环绕方向
	const FVector2D Origin = Vertices[CleanIndices[0]];
	double SignedArea2 = 0.0;
	for (int32 i = 0; i < CleanCount; ++i)
	{
		const FVector2D P1 = Vertices[CleanIndices[i]] - Origin;
		const FVector2D P2 = Vertices[CleanIndices[(i + 1) % CleanCount]] - Origin;
		SignedArea2 += (P1.X * P2.Y - P2.X * P1.Y);
	}

	if (CleanCount == 3)
	{
		if (FMath::Abs(SignedArea2) <= AreaEps) return false;
		if (SignedArea2 > 0.0)
		{
			OutIndices.Add(CleanIndices[0]);
			OutIndices.Add(CleanIndices[1]);
			OutIndices.Add(CleanIndices[2]);
		}
		else
		{
			OutIndices.Add(CleanIndices[2]);
			OutIndices.Add(CleanIndices[1]);
			OutIndices.Add(CleanIndices[0]);
		}
		return true;
	}

	// 统一维护 CCW 顺序的剩余顶点索引列表
	TArray<int32> VIndices;
	VIndices.Reserve(CleanCount);
	if (SignedArea2 >= 0.0)
	{
		for (int32 i = 0; i < CleanCount; ++i) VIndices.Add(CleanIndices[i]);
	}
	else
	{
		for (int32 i = CleanCount - 1; i >= 0; --i) VIndices.Add(CleanIndices[i]);
	}

	// A, B, C 为严格 CCW 三角形（Cross2D(A, B, C) > AreaEps）
	auto IsPointInCCWTriangle = [&Cross2D, DistEpsSq, AreaEps](const FVector2D& P, const FVector2D& A, const FVector2D& B, const FVector2D& C) -> bool
	{
		// 排除与三角形三顶点重合的点，防止重复/接触顶点错误阻塞合法耳尖
		if (FVector2D::DistSquared(P, A) <= DistEpsSq
			|| FVector2D::DistSquared(P, B) <= DistEpsSq
			|| FVector2D::DistSquared(P, C) <= DistEpsSq)
		{
			return false;
		}

		const double C1 = Cross2D(A, B, P);
		const double C2 = Cross2D(B, C, P);
		const double C3 = Cross2D(C, A, P);
		return (C1 >= -AreaEps) && (C2 >= -AreaEps) && (C3 >= -AreaEps);
	};

	OutIndices.Reserve((CleanCount - 2) * 3);
	int32 SafetyCounter = 2 * CleanCount * CleanCount;

	while (VIndices.Num() > 3 && SafetyCounter-- > 0)
	{
		const int32 Count = VIndices.Num();
		bool bEarFound = false;

		for (int32 i = 0; i < Count; ++i)
		{
			const int32 PrevIdx = (i + Count - 1) % Count;
			const int32 NextIdx = (i + 1) % Count;

			const int32 ViPrev = VIndices[PrevIdx];
			const int32 ViCurr = VIndices[i];
			const int32 ViNext = VIndices[NextIdx];

			const FVector2D& A = Vertices[ViPrev];
			const FVector2D& B = Vertices[ViCurr];
			const FVector2D& C = Vertices[ViNext];

			const double Cross = Cross2D(A, B, C);
			// 若切除前序耳尖后产生新的共线顶点，直接剥离以避免阻塞后续耳尖
			if (FMath::Abs(Cross) <= AreaEps)
			{
				const double Dot = (B.X - A.X) * (C.X - B.X) + (B.Y - A.Y) * (C.Y - B.Y);
				if (Dot >= 0.0 || FVector2D::DistSquared(A, C) <= DistEpsSq)
				{
					VIndices.RemoveAt(i);
					bEarFound = true;
					break;
				}
				continue;
			}

			// 仅凸顶点 (CCW 顺序下叉积 > AreaEps) 可构成耳尖
			if (Cross <= AreaEps) continue;

			// 检查是否有任何其他顶点位于该三角形内部或边上
			bool bAnyInside = false;
			for (int32 j = 0; j < Count; ++j)
			{
				if (j == PrevIdx || j == i || j == NextIdx) continue;
				if (IsPointInCCWTriangle(Vertices[VIndices[j]], A, B, C))
				{
					bAnyInside = true;
					break;
				}
			}

			if (!bAnyInside)
			{
				OutIndices.Add(ViPrev);
				OutIndices.Add(ViCurr);
				OutIndices.Add(ViNext);
				VIndices.RemoveAt(i);
				bEarFound = true;
				break;
			}
		}

		if (!bEarFound)
		{
			// 自交或退化情况下的容错降级：优先选取 Cross2D > AreaEps 的最小正面积凸角，绝不盲切凹角
			int32 BestConvexIdx = INDEX_NONE;
			double BestConvexArea = TNumericLimits<double>::Max();
			int32 FallbackCollinearIdx = INDEX_NONE;

			for (int32 i = 0; i < Count; ++i)
			{
				const int32 PrevIdx = (i + Count - 1) % Count;
				const int32 NextIdx = (i + 1) % Count;
				const double Cross = Cross2D(Vertices[VIndices[PrevIdx]], Vertices[VIndices[i]], Vertices[VIndices[NextIdx]]);
				if (Cross > AreaEps && Cross < BestConvexArea)
				{
					BestConvexArea = Cross;
					BestConvexIdx = i;
				}
				else if (FallbackCollinearIdx == INDEX_NONE && Cross >= -AreaEps)
				{
					FallbackCollinearIdx = i;
				}
			}

			if (BestConvexIdx != INDEX_NONE)
			{
				const int32 PrevIdx = (BestConvexIdx + Count - 1) % Count;
				const int32 NextIdx = (BestConvexIdx + 1) % Count;
				OutIndices.Add(VIndices[PrevIdx]);
				OutIndices.Add(VIndices[BestConvexIdx]);
				OutIndices.Add(VIndices[NextIdx]);
				VIndices.RemoveAt(BestConvexIdx);
			}
			else if (FallbackCollinearIdx != INDEX_NONE)
			{
				VIndices.RemoveAt(FallbackCollinearIdx);
			}
			else
			{
				break;
			}
		}
	}

	if (VIndices.Num() == 3)
	{
		const double FinalCross = Cross2D(Vertices[VIndices[0]], Vertices[VIndices[1]], Vertices[VIndices[2]]);
		if (FinalCross > 0.0)
		{
			OutIndices.Add(VIndices[0]);
			OutIndices.Add(VIndices[1]);
			OutIndices.Add(VIndices[2]);
		}
	}

	return OutIndices.Num() >= 3;
}
