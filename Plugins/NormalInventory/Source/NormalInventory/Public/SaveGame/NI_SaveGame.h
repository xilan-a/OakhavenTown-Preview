// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "SaveGame/NI_InventorySaveData.h"
#include "GameFramework/SaveGame.h"
#include "NI_SaveGame.generated.h"

class UNI_InventoryBaseComponent;

UCLASS(BlueprintType)
class NORMALINVENTORY_API UNI_SaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 LatestSaveVersion = 2;

	UNI_SaveGame();

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "NormalInventory|SaveGame",
		meta = (ToolTip = "存档版本号。未来存档结构升级时用于兼容旧数据。"))
	int32 SaveVersion = 2;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "NormalInventory|SaveGame",
		meta = (ToolTip = "已捕获的所有 NI 库存数据。保存世界箱子、商店、玩家库存等可持久化内容。"))
	TArray<FNI_InventorySaveData> Inventories;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "NormalInventory|SaveGame",
		meta = (ToolTip = "已记录在世界中被拾取销毁的静态 Actor 唯一 ID 列表。"))
	TArray<FString> PickedUpWorldActorIds;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "NormalInventory|SaveGame",
		meta = (ToolTip = "已记录在世界中被部分拾取后剩余堆叠数量的 Actor 唯一 ID 映射表。"))
	TMap<FString, int32> PartialPickupQuantities;

	UFUNCTION(BlueprintCallable, Category = "NormalInventory|SaveGame")
	void ResetInventories();

	UFUNCTION(BlueprintCallable, Category = "NormalInventory|SaveGame")
	bool CaptureInventory(UNI_InventoryBaseComponent* Inventory);

	UFUNCTION(BlueprintCallable, Category = "NormalInventory|SaveGame",
		meta = (WorldContext = "WorldContextObject"))
	int32 CaptureInventoriesFromWorld(const UObject* WorldContextObject,
		bool bRequireExplicitInventoryId = false);

	UFUNCTION(BlueprintCallable, Category = "NormalInventory|SaveGame")
	bool ApplyToInventory(UNI_InventoryBaseComponent* Inventory) const;

	UFUNCTION(BlueprintCallable, Category = "NormalInventory|SaveGame")
	bool ApplyToInventoryWithReport(UNI_InventoryBaseComponent* Inventory, FNI_SaveRestoreReport& OutReport) const;

	UFUNCTION(BlueprintCallable, Category = "NormalInventory|SaveGame",
		meta = (WorldContext = "WorldContextObject"))
	int32 ApplyInventoriesToWorld(const UObject* WorldContextObject) const;

	UFUNCTION(BlueprintCallable, Category = "NormalInventory|SaveGame")
	bool FindInventoryData(FName InventoryId,
		FNI_InventorySaveData& OutData) const;

	UFUNCTION(BlueprintCallable, Category = "NormalInventory|SaveGame")
	bool RemoveInventoryData(FName InventoryId);

	UFUNCTION(BlueprintCallable, Category = "NormalInventory|SaveGame")
	bool SaveToSlot(const FString& SlotName, int32 UserIndex = 0);

	UFUNCTION(BlueprintCallable, Category = "NormalInventory|SaveGame")
	static UNI_SaveGame* LoadFromSlot(const FString& SlotName,
		int32 UserIndex = 0, bool bCreateIfMissing = true);

	UFUNCTION(BlueprintCallable, Category = "NormalInventory|SaveGame",
		meta = (WorldContext = "WorldContextObject"))
	static UNI_SaveGame* CreateFromWorld(const UObject* WorldContextObject,
		bool bRequireExplicitInventoryId = false);

	UFUNCTION(BlueprintCallable, Category = "NormalInventory|SaveGame",
		meta = (WorldContext = "WorldContextObject"))
	static bool SaveWorldInventoriesToSlot(const UObject* WorldContextObject,
		const FString& SlotName, int32 UserIndex = 0,
		bool bRequireExplicitInventoryId = false);

	UFUNCTION(BlueprintCallable, Category = "NormalInventory|SaveGame",
		meta = (WorldContext = "WorldContextObject"))
	static int32 LoadWorldInventoriesFromSlot(const UObject* WorldContextObject,
		const FString& SlotName, int32 UserIndex = 0);

	/** 执行旧版本（v1 -> v2）数据结构迁移与边界清洗，返回是否发生了版本迁移。 */
	bool MigrateAndSanitizeSaveData();

private:
	int32 FindInventoryDataIndex(FName InventoryId) const;
	static UWorld* ResolveWorld(const UObject* WorldContextObject);

	UPROPERTY(Transient)
	bool bWasMigratedOnLoad = false;
};
