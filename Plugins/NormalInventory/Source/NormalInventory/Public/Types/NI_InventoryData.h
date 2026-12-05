// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Types/NI_InventoryCommandTypes.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "Types/NI_GridType.h"
#include "NI_InventoryData.generated.h"

class AActor;
class UActorComponent;
class UNI_InventoryBaseComponent;
class UNI_InventoryItem;
class UNI_ItemComponent;

UENUM(BlueprintType)
enum class ENI_InventoryStorageMode : uint8
{
	Itemized UMETA(DisplayName = "Itemized"),
	Lightweight UMETA(DisplayName = "Lightweight")
};

/**
 * 槽位区间过滤规则：限制特定槽位范围（例如快捷栏、专属弹药格、熔炉燃料格）可放入的物品
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_SlotFilterRule
{
	GENERATED_BODY()

	/** 起始槽位索引（包含） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Filter", meta = (ClampMin = "0"))
	int32 StartSlotIndex = 0;

	/** 结束槽位索引（包含） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Filter", meta = (ClampMin = "0"))
	int32 EndSlotIndex = 0;

	/** 允许的物品分类（为空表示不限制分类） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Filter")
	TSet<ENI_ItemCategory> AllowedCategories;

	/** 白名单标签（支持层级匹配 HasTag，如配置 GameItems.Ammo 则允许所有子标签；为空表示不限制） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Filter", meta = (Categories = "GameItems"))
	FGameplayTagContainer AllowedItemTags;

	/** 黑名单标签（优先级高于白名单，匹配即拒绝） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Filter", meta = (Categories = "GameItems"))
	FGameplayTagContainer BlockedItemTags;

	/** 高级 Tag 表达式查询（可选，非空时必须匹配） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Filter")
	FGameplayTagQuery CustomTagQuery;

	bool AppliesToSlot(int32 SlotIndex) const
	{
		return SlotIndex >= StartSlotIndex && SlotIndex <= EndSlotIndex;
	}

	bool Matches(const FGameplayTag& ItemTag, ENI_ItemCategory Category) const
	{
		if (!ItemTag.IsValid()) return false;
		if (!AllowedCategories.IsEmpty() && !AllowedCategories.Contains(Category)) return false;
		if (!BlockedItemTags.IsEmpty() && ItemTag.MatchesAny(BlockedItemTags)) return false;
		if (!AllowedItemTags.IsEmpty() && !ItemTag.MatchesAny(AllowedItemTags)) return false;
		if (!CustomTagQuery.IsEmpty() && !CustomTagQuery.Matches(FGameplayTagContainer(ItemTag))) return false;
		return true;
	}
};

/**
 * 轻量库存的单条数据：Tag + Count。用于在 Replicated TArray 里承载轻量库存，
 * 替代原先的 TMap<FGameplayTag,int32>（UHT 不支持 Replicated TMap）。
 */
USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_LightweightItemEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Lightweight",
		meta = (Categories = "GameItems",
			ToolTip = "轻量库存条目的物品标签。"))
	FGameplayTag ItemTag;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Lightweight",
		meta = (ClampMin = "0",
			ToolTip = "轻量库存条目的堆叠数量。"))
	int32 Count = 0;

	FNI_LightweightItemEntry() = default;
	FNI_LightweightItemEntry(const FGameplayTag& InItemTag, int32 InCount)
		: ItemTag(InItemTag), Count(InCount) {}
};

UENUM(BlueprintType)
enum class ENI_InventoryTagMatch : uint8
{
	Exact UMETA(DisplayName = "Exact"),
	IncludeChildren UMETA(DisplayName = "Include Children")
};

UENUM(BlueprintType)
enum class ENI_InventoryOperationFailureReason : uint8
{
	None UMETA(DisplayName = "None"),
	InvalidTag UMETA(DisplayName = "Invalid Tag"),
	InvalidQuantity UMETA(DisplayName = "Invalid Quantity"),
	DefinitionMissing UMETA(DisplayName = "Definition Missing"),
	NoRoom UMETA(DisplayName = "No Room"),
	NotEnoughItems UMETA(DisplayName = "Not Enough Items"),
	InvalidTarget UMETA(DisplayName = "Invalid Target"),
	NoAuthority UMETA(DisplayName = "No Authority"),
	StatefulItemRequiresItemized UMETA(DisplayName = "Stateful Item Requires Itemized Inventory"),
	StatefulItemMustBeSingleInstance UMETA(DisplayName = "Stateful Item Must Be Single Instance"),
	FilterRejected UMETA(DisplayName = "Filter Rejected")
};

UENUM(BlueprintType)
enum class ENI_InventoryTransactionType : uint8
{
	Move UMETA(DisplayName = "Move"),
	Buy UMETA(DisplayName = "Buy"),
	Sell UMETA(DisplayName = "Sell")
};

UENUM(BlueprintType)
enum class ENI_InventoryTransactionFailureReason : uint8
{
	None UMETA(DisplayName = "None"),
	NoAuthority UMETA(DisplayName = "No Authority"),
	InvalidInventory UMETA(DisplayName = "Invalid Inventory"),
	InvalidItem UMETA(DisplayName = "Invalid Item"),
	InvalidSlot UMETA(DisplayName = "Invalid Slot"),
	InvalidQuantity UMETA(DisplayName = "Invalid Quantity"),
	UnsupportedStorageMode UMETA(DisplayName = "Unsupported Storage Mode"),
	SameSlot UMETA(DisplayName = "Same Slot"),
	NoRoom UMETA(DisplayName = "No Room"),
	PartialStackCannotSwap UMETA(DisplayName = "Partial Stack Cannot Swap"),
	InsufficientFunds UMETA(DisplayName = "Insufficient Funds"),
	ShopDoesNotSell UMETA(DisplayName = "Shop Does Not Sell"),
	ShopDoesNotBuy UMETA(DisplayName = "Shop Does Not Buy"),
	MerchantInsufficientFunds UMETA(DisplayName = "Merchant Insufficient Funds"),
	InvalidShop UMETA(DisplayName = "Invalid Shop"),
	PermissionDenied UMETA(DisplayName = "Permission Denied"),
	InteractionRequired UMETA(DisplayName = "Interaction Required"),
	NonSellable UMETA(DisplayName = "Non Sellable"),
	NoBuyPrice UMETA(DisplayName = "No Buy Price"),
	NoSellPrice UMETA(DisplayName = "No Sell Price"),
	StaleClientView UMETA(DisplayName = "Stale Client View"),
	DuplicateCommandIgnored UMETA(DisplayName = "Duplicate Command Ignored"),
	CommandTypeUnsupported UMETA(DisplayName = "Command Type Unsupported"),
	SlotFilterRejected UMETA(DisplayName = "Slot Filter Rejected")
};

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_InventoryTransactionRequest
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Inventory|Transaction",
		meta = (ToolTip = "交易源库存。移动、购买或出售时，从该库存取出物品。"))
	TObjectPtr<UNI_InventoryBaseComponent> SourceInventory = nullptr;

	UPROPERTY(BlueprintReadWrite, Category = "Inventory|Transaction",
		meta = (ToolTip = "交易源 Slot 索引。表示要移动、购买或出售的物品所在格子。"))
	int32 SourceSlotIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadWrite, Category = "Inventory|Transaction",
		meta = (ToolTip = "交易目标库存。移动、购买或出售时，物品进入或结算到该库存。"))
	TObjectPtr<UNI_InventoryBaseComponent> TargetInventory = nullptr;

	UPROPERTY(BlueprintReadWrite, Category = "Inventory|Transaction",
		meta = (ToolTip = "交易目标 Slot 索引。表示物品要放入的目标格子，部分交易可使用 INDEX_NONE 让系统自动找位置。"))
	int32 TargetSlotIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadWrite, Category = "Inventory|Transaction",
		meta = (ClampMin = "1",
			ToolTip = "本次交易请求的堆叠数量。购买、出售、移动都会按该数量执行。"))
	int32 StackCount = 1;
};

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_InventoryTransactionResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Transaction",
		meta = (ToolTip = "交易是否成功。失败时查看 FailureReason 获取原因。"))
	bool bSuccess = false;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Transaction",
		meta = (ToolTip = "实际执行的交易类型：普通移动、购买或出售。"))
	ENI_InventoryTransactionType TransactionType =
		ENI_InventoryTransactionType::Move;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Transaction",
		meta = (ToolTip = "交易失败原因。成功时通常为 None。"))
	ENI_InventoryTransactionFailureReason FailureReason =
		ENI_InventoryTransactionFailureReason::None;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Transaction",
		meta = (Categories = "GameItems",
			ToolTip = "交易涉及的物品标签。用于 UI 提示、日志和调试。"))
	FGameplayTag ItemTag;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Transaction",
		meta = (ToolTip = "请求交易的堆叠数量。"))
	int32 RequestedStackCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Transaction",
		meta = (ToolTip = "实际改变的堆叠数量。部分成功或失败时可能小于请求数量。"))
	int32 ChangedStackCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Transaction",
		meta = (ToolTip = "单个物品价格。购买使用 BuyPrice，出售使用 SellPrice。"))
	int32 UnitPrice = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Transaction",
		meta = (ToolTip = "本次交易总价，等于 UnitPrice 乘以实际交易数量。"))
	int32 TotalPrice = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Transaction",
		meta = (ToolTip = "客户端命令唯一标识符。"))
	FNI_InventoryCommandId CommandId;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Transaction",
		meta = (ToolTip = "本次事务提交后服务端的最新单调版本号。"))
	int64 ServerRevision = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Transaction",
		meta = (ToolTip = "跨容器操作时外部容器的最新单调版本号。"))
	int64 ExternalServerRevision = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Transaction",
		meta = (ToolTip = "是否建议客户端立即回滚乐观预测状态。"))
	bool bRollbackHint = false;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Transaction",
		meta = (Categories = "Inventory.Failure",
			ToolTip = "统一失败原因 GameplayTag。"))
	FGameplayTag FailureReasonTag;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory|Transaction",
		meta = (ToolTip = "失败回滚提示文本。"))
	FText RollbackHint;
};

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_InventoryOperationResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Inventory",
		meta = (ToolTip = "库存操作是否成功。失败时查看 FailureReason。"))
	bool bSuccess = false;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory",
		meta = (Categories = "GameItems",
			ToolTip = "本次操作涉及的物品标签。"))
	FGameplayTag ItemTag;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory",
		meta = (ToolTip = "请求添加、移除或处理的数量。"))
	int32 RequestedQuantity = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory",
		meta = (ToolTip = "实际成功改变的数量。"))
	int32 ChangedQuantity = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory",
		meta = (ToolTip = "未能处理的剩余数量。背包空间不足时通常会大于 0。"))
	int32 RemainingQuantity = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Inventory",
		meta = (ToolTip = "库存操作失败原因。成功时通常为 None。"))
	ENI_InventoryOperationFailureReason FailureReason =
		ENI_InventoryOperationFailureReason::None;
};

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_InventoryEntry : public FFastArraySerializerItem
{
	GENERATED_BODY()

	FNI_InventoryEntry() {}
private:
	friend struct FNI_InventoryFastArray;
	friend UNI_InventoryBaseComponent;

	UPROPERTY()
	TObjectPtr<UNI_InventoryItem> Item = nullptr;
};

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_InventoryFastArray : public FFastArraySerializer
{
	GENERATED_BODY()
public:
   /**
	 * FastArray 容器，负责库存条目增删改同步。
	 * `OwnerComponent` 用于在复制回调中转发蓝图事件。
	 */
	FNI_InventoryFastArray() : OwnerComponent(nullptr) {}
	FNI_InventoryFastArray(UActorComponent* InComponent) : OwnerComponent(InComponent) {}

	void SetOwnerComponent(UActorComponent* InComponent) { OwnerComponent = InComponent; }
	TArray<UNI_InventoryItem*> GetAllItems() const;
	const TArray<FNI_InventoryEntry>& GetEntries() const { return Entries; }

	void PreReplicatedRemove(const TArrayView<int32> RemovedIndices, int32 FinalSize);
	void PostReplicatedAdd(const TArrayView<int32> AddedIndices, int32 FinalSize);
	void PostReplicatedChange(const TArrayView<int32> ChangedIndices, int32 FinalSize);

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParams)
	{
		return FastArrayDeltaSerialize<FNI_InventoryEntry, FNI_InventoryFastArray>(Entries, DeltaParams, *this);
	}

	UNI_InventoryItem* AddEntry(UNI_InventoryItem* Item);
	void RemoveEntry(UNI_InventoryItem* Item);
	UNI_InventoryItem* FindFirstItemByType(const FGameplayTag& ItemType) const;
private:
	friend UNI_InventoryBaseComponent;
#if WITH_DEV_AUTOMATION_TESTS || WITH_AUTOMATION_TESTS
	friend class FNI_AdvancedFeaturesTestAccess;
#endif

	UPROPERTY()
	TArray<FNI_InventoryEntry> Entries;

	UPROPERTY(NotReplicated)
	TObjectPtr<UActorComponent> OwnerComponent;
};

template<>
struct TStructOpsTypeTraits<FNI_InventoryFastArray> : public TStructOpsTypeTraitsBase2<FNI_InventoryFastArray>
{
	enum { WithNetDeltaSerializer = true };
};
