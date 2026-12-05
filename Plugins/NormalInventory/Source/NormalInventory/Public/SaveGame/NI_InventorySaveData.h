// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Types/NI_InventoryData.h"
#include "Types/NI_ItemManifest.h"
#include "UObject/SoftObjectPtr.h"
#include "NI_InventorySaveData.generated.h"

class UNI_ItemDefinition;

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_InventoryItemSaveData
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (Categories = "GameItems",
			ToolTip = "保存的物品标签。用于存档恢复时查找 ItemDefinition。"))
	FGameplayTag ItemTag;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的物品定义资产引用。优先用于重建 Manifest 和恢复物品静态数据。"))
	TSoftObjectPtr<UNI_ItemDefinition> ItemDefinition;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的运行时 Manifest。用于保留随机属性、当前堆叠、描述片段等实例数据。"))
	FNI_ItemManifest ItemManifest;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的物品 Slot 索引。恢复时会尝试放回同一个格子。"))
	int32 SlotIndex = INDEX_NONE;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ClampMin = "1",
			ToolTip = "保存的堆叠数量。恢复时会写回物品实例。"))
	int32 StackCount = 1;

	bool IsValid() const
	{
		return SlotIndex >= 0 && StackCount > 0 &&
			   (ItemTag.IsValid() || !ItemDefinition.IsNull() ||
				ItemManifest.GetItemTypeTag().IsValid());
	}
};

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_LostAndFoundEntry
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|LostAndFound",
		meta = (Categories = "GameItems", ToolTip = "丢失物品的原始类型标签。"))
	FGameplayTag OriginalTag;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|LostAndFound",
		meta = (ToolTip = "丢失物品的原槽位索引。"))
	int32 SavedSlotIndex = INDEX_NONE;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|LostAndFound",
		meta = (ClampMin = "1", ToolTip = "丢失物品的堆叠数量。"))
	int32 StackCount = 1;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|LostAndFound",
		meta = (ToolTip = "丢失物品的原始 Manifest 数据快照。"))
	FNI_ItemManifest RawManifestSnapshot;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|LostAndFound",
		meta = (Categories = "NI.LostAndFound.Reason", ToolTip = "进入失物招领的原因标签。"))
	FGameplayTag FailureReasonTag;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|LostAndFound",
		meta = (ToolTip = "记录时间。"))
	FDateTime LostTimestamp;
};

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_InventorySaveData
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的库存 ID。优先使用显式 PersistentInventoryId，否则使用 Actor 路径和组件名生成。"))
	FName InventoryId = NAME_None;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "是否使用了显式库存 ID。用于区分手动配置 ID 和自动生成 ID。"))
	bool bUsesExplicitInventoryId = false;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "库存 Owner Actor 的路径。没有显式 ID 时用于定位世界中的箱子或商店。"))
	FString OwnerActorPath;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "库存组件名。配合 OwnerActorPath 定位具体的 Inventory 组件。"))
	FName ComponentName = NAME_None;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的库存存储模式。恢复时保持 Itemized 或 Lightweight 行为一致。"))
	ENI_InventoryStorageMode StorageMode = ENI_InventoryStorageMode::Itemized;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的库存金钱。用于玩家钱包或商店余额恢复。"))
	int32 Money = 0;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ClampMin = "1",
			ToolTip = "保存的库存格子数量。恢复动态 SlotCount 时使用。"))
	int32 InventorySlotCount = 1;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ClampMin = "1", ClampMax = "9",
			ToolTip = "保存的快捷栏格子数量。恢复动态快捷栏时使用。"))
	int32 HotbarSlotCount = 1;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的当前快捷栏选择索引。"))
	int32 SelectedHotbarIndex = 0;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的外部交互开关。恢复箱子、商店等可交互库存配置。"))
	bool bAllowExternalInteraction = false;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的玩家交互权限。"))
	bool bAllowPlayerInteraction = true;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的 NPC 交互权限。"))
	bool bAllowNpcInteraction = true;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的普通 Actor 交互权限。"))
	bool bAllowActorInteraction = false;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的交互锁超时开关。"))
	bool bEnableInteractionLockTimeout = true;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ClampMin = "1.0",
			ToolTip = "保存的交互锁超时时间，单位秒。"))
	float InteractionLockTimeoutSeconds = 30.0f;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的商店标记。恢复后继续按商店交易规则运行。"))
	bool bIsShopInventory = false;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的商店出售开关。"))
	bool bShopCanSellToPlayers = true;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的商店收购开关。"))
	bool bShopCanBuyFromPlayers = false;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的无限库存开关。"))
	bool bShopHasInfiniteStock = true;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的商店是否保留玩家卖出物品的开关。"))
	bool bShopStoresPurchasedItems = false;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的商店收购时是否检查余额的开关。"))
	bool bShopRequiresMoneyToBuyFromPlayers = false;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存时的服务端版本号。"))
	int64 ServerRevision = 0;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "保存的完整物品列表。Itemized 模式恢复时使用。"))
	TArray<FNI_InventoryItemSaveData> Items;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (Categories = "GameItems",
			ToolTip = "保存的轻量库存数据。Lightweight 模式恢复时使用。"))
	TMap<FGameplayTag, int32> LightweightItems;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "失物招领待补偿列表。无法识别或损坏的物品暂存至此。"))
	TArray<FNI_LostAndFoundEntry> LostAndFoundItems;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (Categories = "Equipment.Slot", ToolTip = "保存的已装备物品映射表（按装备槽位 Tag）。"))
	TMap<FGameplayTag, FNI_InventoryItemSaveData> EquippedItems;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "商店是否允许免费购买价格为 0 的物品。"))
	bool bAllowFreePurchase = false;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "是否允许将价格为 0 的物品卖给商店。"))
	bool bAllowZeroPriceSale = false;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (Categories = "GameItems", ToolTip = "容器允许放入的物品标签白名单。"))
	FGameplayTagContainer ContainerAllowedItemTags;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (Categories = "GameItems", ToolTip = "容器禁止放入的物品标签黑名单。"))
	FGameplayTagContainer ContainerBlockedItemTags;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "槽位级精细过滤规则列表。"))
	TArray<FNI_SlotFilterRule> SlotFilterRules;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "容器物品准入过滤规则。"))
	FGameplayTagQuery ItemAdmissionFilter;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "当前容器绑定的物品实例 ID。"))
	FNI_ItemInstanceId ContainerItemInstanceId;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category = "Inventory|Persistence",
		meta = (ToolTip = "是否允许将其他容器型物品放入当前库存。"))
	bool bAllowNestedContainers = false;
};

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_SaveRestoreReport
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|SaveGame")
	int32 TotalItemsRequested = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|SaveGame")
	int32 ItemsSuccessfullyRestored = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|SaveGame")
	int32 UnknownDefinitionsSkipped = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|SaveGame")
	int32 LostAndFoundEntriesAdded = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|SaveGame")
	bool bVersionMigrationApplied = false;
};
