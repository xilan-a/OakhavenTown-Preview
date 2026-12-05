// Copyright @Cooker Dev

#include "Solvers/MGC_FloorGrid.h"

#include "Math/UnrealMathUtility.h"

int32 FMGC_FloorGrid::ComputeLayout(const FMGC_FloorConfig& InConfig, TArray<FVector>& OutPositions)
{
	OutPositions.Reset();

	const int32 R = FMath::Max(InConfig.GridRadius, 0);
	const float S = InConfig.TileSize;
	OutPositions.Reserve((2 * R + 1) * (2 * R + 1));

	for (int32 x = -R; x <= R; ++x)
	{
		for (int32 z = -R; z <= R; ++z)
		{
			// 圆形裁剪（与文档一致：放宽 1 格，让圆盘边缘更饱满）
			if (x * x + z * z > R * R + 1) continue;
			OutPositions.Add(FVector(x * S, z * S, 0.f));
		}
	}

	return OutPositions.Num();
}
