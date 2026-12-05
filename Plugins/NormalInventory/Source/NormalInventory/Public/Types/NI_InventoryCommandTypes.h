// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/NI_ItemInstanceId.h"
#include "NI_InventoryCommandTypes.generated.h"

UENUM(BlueprintType)
enum class ENI_InventoryInteractionSide : uint8
{
	Player UMETA(DisplayName = "Player"),
	Target UMETA(DisplayName = "Target")
};

UENUM(BlueprintType)
enum class ENI_InventorySortRule : uint8
{
	CategoryThenTag   UMETA(DisplayName = "Category -> Tag -> StackCount"),
	TagAlphabetical   UMETA(DisplayName = "ItemTag Alphabetical"),
	QualityDescending UMETA(DisplayName = "Quality / Rarity Descending"),
	StackCountDesc    UMETA(DisplayName = "Stack Count Descending"),
	Default           UMETA(DisplayName = "Default"),
	ByTag             UMETA(DisplayName = "By Tag"),
	ByStackCount      UMETA(DisplayName = "By Stack Count")
};

/**
 * 客户端发起的统一库存操作命令类型。
 */
UENUM(BlueprintType)
enum class ENI_InventoryCommandType : uint8
{
	None = 0,
	Move,           // 槽位间移动
	Split,          // 拆分堆叠
	Merge,          // 合并堆叠
	Swap,           // 交换两个槽位的物品
	Drop,           // 丢弃到世界
	Consume,        // 消耗/使用物品
	Equip,          // 装备物品
	Unequip,        // 卸下装备
	Buy,            // 商店购买
	Sell,           // 商店出售
	QuickTransfer,  // 跨库存快捷转移
	Sort,           // 一键合堆与整理排序
	Custom          // 外部自定义扩展命令
};

class UNI_InventoryItem;
class UNI_InventoryBaseComponent;

/**
 * 单个槽位的客户端乐观预测快照
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_PredictedSlotOverride
{
	GENERATED_BODY()

	/** 预测发生在该槽位上的物品（nullptr 表示预测该槽位变为空槽） */
	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Prediction")
	TWeakObjectPtr<class UNI_InventoryItem> PredictedItem = nullptr;

	/** 预测该槽位显示的堆叠数量（0 表示空槽） */
	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Prediction")
	int32 PredictedStackCount = 0;
};

/**
 * 客户端事务命令唯一标识符。
 * 结合客户端单调自增序号与 GUID，保障幂等防重发。
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_InventoryCommandId
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "客户端单调递增的命令序号。"))
	int64 SequenceNumber = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "命令的全局唯一 GUID。"))
	FGuid ClientGuid;

	static FNI_InventoryCommandId GenerateNew(int64 InSeq = 0)
	{
		FNI_InventoryCommandId Id;
		Id.SequenceNumber = InSeq;
		Id.ClientGuid = FGuid::NewGuid();
		return Id;
	}

	bool IsValid() const { return ClientGuid.IsValid(); }
	void Invalidate() { ClientGuid.Invalidate(); SequenceNumber = 0; }

	bool operator==(const FNI_InventoryCommandId& Other) const
	{
		return SequenceNumber == Other.SequenceNumber && ClientGuid == Other.ClientGuid;
	}

	bool operator!=(const FNI_InventoryCommandId& Other) const
	{
		return !(*this == Other);
	}

	friend uint32 GetTypeHash(const FNI_InventoryCommandId& Id)
	{
		return HashCombine(GetTypeHash(Id.SequenceNumber), GetTypeHash(Id.ClientGuid));
	}
};

/**
 * 单条待服务端确认的客户端预测事务
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_PendingCommandPrediction
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Prediction")
	FNI_InventoryCommandId CommandId;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Prediction")
	ENI_InventoryCommandType CommandType = ENI_InventoryCommandType::None;

	/** 发起预测时的本地平台时间戳（用于超时自动回滚） */
	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Prediction")
	double ClientTimestamp = 0.0;

	/** 是否已收到服务端 RPC 成功确认（等待属性复制追平 ServerRevision） */
	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Prediction")
	bool bAckedByServer = false;

	/** 服务端确认该命令执行后的目标版本号 */
	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Prediction")
	int64 ExpectedServerRevision = 0;

	/** 跨容器操作时外部容器的目标版本号 */
	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Prediction")
	int64 ExpectedExternalServerRevision = 0;

	/** 本库存受影响的槽位覆盖表：SlotIndex -> 预测显示状态 */
	TMap<int32, FNI_PredictedSlotOverride> LocalSlotOverrides;

	/** 跨容器操作时（如箱子交互），目标库存受影响的槽位覆盖表 */
	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Prediction")
	TWeakObjectPtr<class UNI_InventoryBaseComponent> ExternalTargetInventory;

	TMap<int32, FNI_PredictedSlotOverride> ExternalSlotOverrides;
};

/**
 * 接收来自外部库存操作的未决预测条目。
 * 保持严格的插入顺序（TArray 序列化），避免 TMap 哈希无序导致的链式预测 UI 错乱。
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_IncomingExternalPredictionEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Prediction")
	FNI_InventoryCommandId CommandId;

	/** 发起该跨容器预测的源库存组件（用于 OnRep_ServerRevision 精确唤醒非 AutoResolve / 无限库存发起方）。 */
	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Prediction")
	TWeakObjectPtr<class UNI_InventoryBaseComponent> InitiatorInventory;

	TMap<int32, FNI_PredictedSlotOverride> SlotOverrides;
};

/**
 * 统一库存事务操作命令。
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_InventoryCommand
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "命令唯一标识符。"))
	FNI_InventoryCommandId CommandId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "操作命令类型。"))
	ENI_InventoryCommandType CommandType = ENI_InventoryCommandType::None;

	/** 源容器持久化逻辑 ID */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "源容器逻辑 ID。"))
	FName SourceInventoryId = NAME_None;

	/** 目标容器持久化逻辑 ID */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "目标容器逻辑 ID。"))
	FName TargetInventoryId = NAME_None;

	/** 源交互端（Player 或 Target） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "源交互端。"))
	ENI_InventoryInteractionSide SourceSide = ENI_InventoryInteractionSide::Player;

	/** 目标交互端（Player 或 Target） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "目标交互端。"))
	ENI_InventoryInteractionSide TargetSide = ENI_InventoryInteractionSide::Player;

	/** 目标库存组件弱指针（本地调用优先使用） */
	UPROPERTY(BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "目标库存组件指针（本地调用优先使用）。"))
	TWeakObjectPtr<class UNI_InventoryBaseComponent> TargetInventory;

	/** 操作的物品实例 ID（可选） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "目标物品实例 ID。"))
	FNI_ItemInstanceId TargetInstanceId;

	/** 源槽位索引 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "源槽位索引。"))
	int32 SourceSlotIndex = INDEX_NONE;

	/** 目标槽位索引 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "目标槽位索引。"))
	int32 TargetSlotIndex = INDEX_NONE;

	/** 操作数量 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ClampMin = "1", ToolTip = "操作数量。"))
	int32 Quantity = 1;

	/** 发起命令时客户端所依据的服务端修订版本号（用于过期拖拽检测） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "发起命令时客户端视图所依据的服务端版本号。"))
	int64 ClientViewRevision = 0;

	/** 跨容器操作时发起命令时客户端视图所依据的外部容器服务端版本号 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "跨容器操作时客户端视图所依据的外部容器服务端版本号。"))
	int64 ClientExternalViewRevision = 0;

	/** 整理规则（仅当 CommandType == Sort 时生效） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "整理规则。"))
	ENI_InventorySortRule SortRule = ENI_InventorySortRule::CategoryThenTag;

	/** 整理时是否包含快捷栏槽位（默认 false，保护玩家快捷栏） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (ToolTip = "整理时是否包含快捷栏槽位。"))
	bool bIncludeHotbarInSort = false;

	/** 目标装备插槽标签（Equip/Unequip 命令使用） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Command",
		meta = (Categories = "Equipment.Slot", ToolTip = "目标装备插槽标签（Equip/Unequip 命令使用）。"))
	FGameplayTag EquipmentSlotTag;
};
