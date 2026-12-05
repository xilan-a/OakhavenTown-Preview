// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Types/MGC_FloorTypes.h"

/**
 * 《地板消失》网格布局（纯函数，无引擎对象依赖）。
 * 服务器与所有客户端用同一配置各自计算，得到完全一致的 TileId → 位置映射，
 * 因此地砖本身无需网络同步，只同步触发三元组 (TileId, TriggerTime, Delay)。
 */
class MINIGAMECOLLECTION_API FMGC_FloorGrid
{
public:
	/**
	 * 计算圆形裁剪的方格地砖布局（与文档 TileGridBuilder 一致）：
	 * 以 (0,0) 为中心，按行优先 (x 从小到大、z 从小到大) 递增分配 TileId，
	 * 跳过 x²+z² > r²+1 的格子。地砖顶面位于 Z=0。
	 *
	 * @param InConfig     配置（GridRadius/TileSize）
	 * @param OutPositions 输出地砖顶面中心位置（下标即 TileId）
	 * @return             地砖总数
	 */
	static int32 ComputeLayout(const FMGC_FloorConfig& InConfig, TArray<FVector>& OutPositions);
};
