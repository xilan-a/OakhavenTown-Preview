// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/GWM_TrackingData.h"
#include "GWM_MapSaveData.generated.h"

/**
 * 自定义标记的存档数据结构体。
 * 与运行时的 FGWM_CustomMarker 分离，只保存需要持久化的字段。
 */
USTRUCT(BlueprintType)
struct FGWM_CustomMarkerSaveData
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "MapSystem|SaveGame")
	FGuid MarkerID;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "MapSystem|SaveGame")
	FVector2D Normalized2D = FVector2D::ZeroVector;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "MapSystem|SaveGame",
		meta = (Categories = "Map.POI"))
	FGameplayTag IconTag;

	// #4 修复：标记归属用稳定的持久化 ID（与 PlayerPersistentId 同源），
	// 替换旧版本 int32 网络 session ID，避免重连/读档后判断失效。
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "MapSystem|SaveGame")
	FName OwnerPersistentId;
};

/**
 * 单个玩家的地图存档数据。
 * 按 PlayerPersistentId 唯一标识，存储该玩家的已解锁区域和自定义标记。
 */
USTRUCT(BlueprintType)
struct FGWM_PlayerMapSaveData
{
	GENERATED_BODY()

	// 玩家持久化标识 (通常为 PlayerState 的名称或显式设置的 ID)
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "MapSystem|SaveGame")
	FName PlayerPersistentId;

	// 已解锁的区域标签列表 (战争迷雾)
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "MapSystem|SaveGame",
		meta = (Categories = "Map.Region"))
	TArray<FGameplayTag> UnlockedRegions;

	// 玩家自定义标记列表
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "MapSystem|SaveGame")
	TArray<FGWM_CustomMarkerSaveData> CustomMarkers;

	// 玩家当前主追踪目标（版本 2 引入）
	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "MapSystem|SaveGame")
	FGWM_TrackableId SavedPrimaryTargetId;
};
