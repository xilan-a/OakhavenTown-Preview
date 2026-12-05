// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "SaveGame/GWM_MapSaveData.h"
#include "GameFramework/SaveGame.h"
#include "GWM_SaveGame.generated.h"

class UGWM_MapPlayerProxyComponent;

/**
 * GWM 地图系统的存档对象。
 * 
 * 参照 NI_SaveGame 的 Capture/Apply 模式设计：
 * - CapturePlayerProxy: 从运行时组件中抓取数据到存档
 * - ApplyToPlayerProxy: 将存档数据还原到运行时组件
 * - SaveToSlot / LoadFromSlot: 磁盘持久化
 * 
 * 在主流程中保存时，只需调用:
 *   UGWM_SaveGame::SaveWorldMapToSlot(WorldContextObject, SlotName);
 * 加载时:
 *   UGWM_SaveGame::LoadWorldMapFromSlot(WorldContextObject, SlotName);
 */
UCLASS(BlueprintType)
class GENERALWORLDMAP_API UGWM_SaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 LatestSaveVersion = 2;

	UGWM_SaveGame();

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "MapSystem|SaveGame",
		meta = (ToolTip = "存档版本号。未来存档结构升级时用于兼容旧数据。"))
	int32 SaveVersion = 2;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "MapSystem|SaveGame",
		meta = (ToolTip = "所有玩家的地图持久化数据（已解锁区域、自定义标记等）。"))
	TArray<FGWM_PlayerMapSaveData> PlayerMapData;

	// ==================== 单组件操作 ====================

	/** 清空所有已捕获的玩家数据 */
	void ResetPlayerMapData();

	/** 从单个 PlayerProxy 组件中捕获数据到存档 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|SaveGame")
	bool CapturePlayerProxy(UGWM_MapPlayerProxyComponent* PlayerProxy);

	/** 将存档数据应用到单个 PlayerProxy 组件 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|SaveGame")
	bool ApplyToPlayerProxy(UGWM_MapPlayerProxyComponent* PlayerProxy) const;

	// ==================== 批量世界操作 ====================

	/** 遍历世界中所有 PlayerProxy 组件并捕获数据 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|SaveGame",
		meta = (WorldContext = "WorldContextObject"))
	int32 CaptureFromWorld(const UObject* WorldContextObject,
		bool bRequireExplicitId = false);

	/** 遍历世界中所有 PlayerProxy 组件并恢复数据 */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|SaveGame",
		meta = (WorldContext = "WorldContextObject"))
	int32 ApplyToWorld(const UObject* WorldContextObject) const;

	// ==================== 数据查询 ====================

	UFUNCTION(BlueprintCallable, Category = "MapSystem|SaveGame")
	bool FindPlayerData(FName PlayerPersistentId,
		FGWM_PlayerMapSaveData& OutData) const;

	UFUNCTION(BlueprintCallable, Category = "MapSystem|SaveGame")
	bool RemovePlayerData(FName PlayerPersistentId);

	// ==================== 磁盘 I/O ====================

	UFUNCTION(BlueprintCallable, Category = "MapSystem|SaveGame")
	bool SaveToSlot(const FString& SlotName, int32 UserIndex = 0);

	UFUNCTION(BlueprintCallable, Category = "MapSystem|SaveGame")
	static UGWM_SaveGame* LoadFromSlot(const FString& SlotName,
		int32 UserIndex = 0, bool bCreateIfMissing = true);

	// ==================== 一键式静态便捷函数 ====================

	/** 从当前世界中捕获所有玩家地图数据并保存到指定 Slot */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|SaveGame",
		meta = (WorldContext = "WorldContextObject"))
	static bool SaveWorldMapToSlot(const UObject* WorldContextObject,
		const FString& SlotName, int32 UserIndex = 0,
		bool bRequireExplicitId = false);

	/** 从指定 Slot 读取存档并恢复到当前世界的所有 PlayerProxy */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|SaveGame",
		meta = (WorldContext = "WorldContextObject"))
	static int32 LoadWorldMapFromSlot(const UObject* WorldContextObject,
		const FString& SlotName, int32 UserIndex = 0);

	/** 校验并迁移旧版本存档数据至 LatestSaveVersion（对高于当前版本的存档给出告警并保守兼容） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|SaveGame")
	void MigrateLoadedData();

private:
	int32 FindPlayerDataIndex(FName PlayerPersistentId) const;
	static UWorld* ResolveWorld(const UObject* WorldContextObject);
};
