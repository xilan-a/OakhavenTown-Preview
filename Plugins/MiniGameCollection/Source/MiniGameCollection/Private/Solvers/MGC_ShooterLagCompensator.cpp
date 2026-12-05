// Copyright @Cooker Dev

#include "Solvers/MGC_ShooterLagCompensator.h"

FMGC_ShooterLagCompensator::FMGC_ShooterLagCompensator(float InRetainSeconds, float InHeadRadiusCm, float InMaxRewindSeconds)
	: RetainSeconds(FMath::Max(InRetainSeconds, 0.1f))
	, HeadRadiusCm(FMath::Max(InHeadRadiusCm, 1.f))
	, MaxRewindSeconds(FMath::Clamp(InMaxRewindSeconds, 0.f, 0.5f))
{
}

void FMGC_ShooterLagCompensator::Record(int32 Seat, float Now, const FVector& Location, float CapsuleRadius, float CapsuleHalfHeight)
{
	TArray<FMGC_ShooterSnapshot>& List = History.FindOrAdd(Seat);
	List.Add({ Now, Location, CapsuleRadius, CapsuleHalfHeight });

	// 保留窗口裁剪
	while (List.Num() > 0 && Now - List[0].Time > RetainSeconds)
	{
		List.RemoveAt(0, 1, EAllowShrinking::No);
	}
}

bool FMGC_ShooterLagCompensator::InterpolateAt(int32 Seat, float TargetSnapshotTime, FMGC_ShooterSnapshot& Out) const
{
	const TArray<FMGC_ShooterSnapshot>* List = History.Find(Seat);
	if (!List || List->Num() == 0) return false;

	// 早于最老快照 → 用最老帧；晚于最新快照 → 用最新帧
	if (TargetSnapshotTime <= (*List)[0].Time)
	{
		Out = (*List)[0];
		return true;
	}
	if (TargetSnapshotTime >= List->Last().Time)
	{
		Out = List->Last();
		return true;
	}

	// 找到跨目标时刻的两帧做插值（历史帧均匀采样，直接线性扫描，规模很小）
	for (int32 i = List->Num() - 1; i > 0; --i)
	{
		const FMGC_ShooterSnapshot& Newer = (*List)[i];
		const FMGC_ShooterSnapshot& Older = (*List)[i - 1];
		if (Older.Time <= TargetSnapshotTime)
		{
			const float Span = FMath::Max(Newer.Time - Older.Time, KINDA_SMALL_NUMBER);
			const float k = FMath::Clamp((TargetSnapshotTime - Older.Time) / Span, 0.f, 1.f);
			Out.Time = TargetSnapshotTime;
			Out.Location = FMath::Lerp(Older.Location, Newer.Location, k);
			Out.CapsuleRadius = FMath::Lerp(Older.CapsuleRadius, Newer.CapsuleRadius, k);
			Out.CapsuleHalfHeight = FMath::Lerp(Older.CapsuleHalfHeight, Newer.CapsuleHalfHeight, k);
			return true;
		}
	}
	return false;
}

bool FMGC_ShooterLagCompensator::RewindTrace(const FVector& Origin, const FVector& Dir, float MaxRange, float TargetTime, float RewindSeconds, int32 ExceptSeat, FMGC_ShooterRewindHit& OutHit) const
{
	if (History.IsEmpty()) return false;

	const float ClampedRewind = FMath::Clamp(RewindSeconds, 0.f, MaxRewindSeconds);
	const float SnapshotTime = TargetTime - ClampedRewind;
	const FVector UnitDir = Dir.GetSafeNormal();

	bool bFound = false;
	FMGC_ShooterRewindHit Best;
	Best.Distance = MaxRange;

	for (const TPair<int32, TArray<FMGC_ShooterSnapshot>>& Pair : History)
	{
		if (Pair.Key == ExceptSeat) continue;

		FMGC_ShooterSnapshot Snap;
		if (!InterpolateAt(Pair.Key, SnapshotTime, Snap)) continue;

		// 身体：竖直胶囊体；头部：顶部球（判 Head/Body 取更近者）
		float BodyDist = 0.f;
		float HeadDist = 0.f;
		const bool bBody = RayIntersectCapsule(Origin, UnitDir, Snap.Location, Snap.CapsuleHalfHeight, Snap.CapsuleRadius, BodyDist);
		const FVector HeadCenter = Snap.Location + FVector(0.f, 0.f, Snap.CapsuleHalfHeight);
		const bool bHead = RayIntersectSphere(Origin, UnitDir, HeadCenter, HeadRadiusCm, HeadDist);

		if (!bBody && !bHead) continue;

		float Dist = 0.f;
		EMGC_ShooterHitZone Zone = EMGC_ShooterHitZone::Body;
		// 头部球位于胶囊体顶端内部（Z = HalfHeight），水平射击眉心/面部时射线会先接触半径 42cm 的胶囊体顶盖半球；
		// 因此只要命中头部球且深度差在胶囊体半径范围内，均判定为爆头
		if (bHead && (!bBody || HeadDist <= BodyDist + Snap.CapsuleRadius))
		{
			Dist = HeadDist;
			Zone = EMGC_ShooterHitZone::Head;
		}
		else
		{
			Dist = BodyDist;
		}

		if (Dist >= 0.f && Dist < Best.Distance)
		{
			Best.Seat = Pair.Key;
			Best.Distance = Dist;
			Best.Zone = Zone;
			Best.Point = Origin + UnitDir * Dist;
			bFound = true;
		}
	}

	if (bFound) OutHit = Best;
	return bFound;
}

// ---------------- 纯几何 ----------------

bool FMGC_ShooterLagCompensator::RayIntersectSphere(const FVector& Origin, const FVector& Dir, const FVector& Center, float Radius, float& OutDistance)
{
	const FVector Oc = Origin - Center;
	const float b = FVector::DotProduct(Oc, Dir);
	const float c = FVector::DotProduct(Oc, Oc) - Radius * Radius;
	const float Disc = b * b - c;
	if (Disc < 0.f) return false;

	const float SqrtDisc = FMath::Sqrt(Disc);
	float t = -b - SqrtDisc;
	if (t < 0.f)
	{
		// 起点在球内：命中点即起点
		t = -b + SqrtDisc;
		if (t < 0.f) return false;
		OutDistance = 0.f;
		return true;
	}
	OutDistance = t;
	return true;
}

bool FMGC_ShooterLagCompensator::RayIntersectCapsule(const FVector& Origin, const FVector& Dir, const FVector& Location, float HalfHeight, float Radius, float& OutDistance)
{
	// 竖直胶囊体 = 轴线圆柱段 + 两端半球；取各部分最近命中
	const float HalfAxis = FMath::Max(HalfHeight - Radius, 0.f);
	const FVector AxisBottom = Location - FVector(0.f, 0.f, HalfAxis);
	const FVector AxisTop = Location + FVector(0.f, 0.f, HalfAxis);

	bool bFound = false;
	float Best = TNumericLimits<float>::Max();

	float t = 0.f;
	// 两端半球
	if (RayIntersectSphere(Origin, Dir, AxisBottom, Radius, t) && t < Best) { Best = t; bFound = true; }
	if (RayIntersectSphere(Origin, Dir, AxisTop, Radius, t) && t < Best) { Best = t; bFound = true; }

	// 圆柱侧面：以胶囊体中心 Location 作为 Oc 参考原点，使 AxisHeight 对称分布在 [-HalfAxis, +HalfAxis]
	const FVector Axis = FVector(0.f, 0.f, 1.f);
	const FVector Oc = Origin - Location;
	const FVector DPerp = Dir - FVector::DotProduct(Dir, Axis) * Axis;
	const FVector OcPerp = Oc - FVector::DotProduct(Oc, Axis) * Axis;

	const float a = FVector::DotProduct(DPerp, DPerp);
	if (a > KINDA_SMALL_NUMBER)
	{
		const float b = 2.f * FVector::DotProduct(DPerp, OcPerp);
		const float c = FVector::DotProduct(OcPerp, OcPerp) - Radius * Radius;
		const float Disc = b * b - 4.f * a * c;
		if (Disc >= 0.f)
		{
			const float SqrtDisc = FMath::Sqrt(Disc);
			for (const float Root : { (-b - SqrtDisc) / (2.f * a), (-b + SqrtDisc) / (2.f * a) })
			{
				if (Root < 0.f) continue;
				const float AxisHeight = FVector::DotProduct(Oc + Root * Dir, Axis);
				if (AxisHeight >= -HalfAxis && AxisHeight <= HalfAxis)
				{
					if (Root < Best)
					{
						Best = Root;
						bFound = true;
					}
					break;
				}
			}
		}
	}

	if (bFound)
	{
		OutDistance = FMath::Max(Best, 0.f);
		return true;
	}
	return false;
}
