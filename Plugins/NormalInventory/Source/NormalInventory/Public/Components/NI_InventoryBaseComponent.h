// Copyright @Xilan

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "Types/NI_InventoryData.h"
#include "SaveGame/NI_InventorySaveData.h"
#include "Types/NI_ItemManifest.h"
#include "Types/NI_ItemStateTypes.h"
#include "Types/NI_ItemInstanceId.h"
#include "StructUtils/InstancedStruct.h"
#include "TimerManager.h"
#include "UI/NI_InventoryBaseWidget.h"
#include "UObject/ObjectKey.h"
#include "NI_InventoryBaseComponent.generated.h"


class UNI_ItemComponent;
class UNI_InventoryItem;
class UNI_InventoryGrid;
class UNI_ItemDefinition;
class UNI_HoverItem;
class AActor;
class ANI_PortableContainerActor;
class APlayerController;
class INI_EquipmentProviderInterface;
struct FNI_ItemFragment;
struct FNI_ItemManifest;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FNI_OnMoneyChangedBP, int32,
                                             OldMoney, int32, NewMoney);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNI_InventoryItemChange,
                                            UNI_InventoryItem *, Item);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNI_StackChange,
                                            UNI_InventoryItem *, Item);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FNI_NoRoomInInventory);
/** 拾取交互成功把物品放入库存时广播（区别于 OnItemAdded 这种"任意入库"事件，仅 PickupInteractionComponent 会触发）。 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FNI_OnItemPickedUp,
                                             UNI_InventoryItem *, Item,
                                             int32, PickedQuantity);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNI_InventoryMenuToggled, bool,
                                            bOpen);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FNI_SelectedHotbarItemChanged,
                                             int32, SelectedIndex,
                                             UNI_InventoryItem *, Item);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNI_HotbarSlotCountChanged, int32,
                                            NewSlotCount);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNI_InventorySlotCountChanged,
                                            int32, NewSlotCount);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FNI_InventoryViewChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
    FNI_InventoryTransactionEvent, const FNI_InventoryTransactionResult &,
    Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
    FNI_OnServerRevisionChanged, int64,
    OldRevision, int64, NewRevision);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
    FNI_InventoryInteractionLockChanged, AActor *, Interactor, bool, bLocked);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
    FNI_InventoryInteractionLockTimedOut, AActor *, Interactor);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
    FNI_InventoryInteractionPermissionDenied, AActor *, Interactor);

/** 当库存界面打开或关闭请求抑制交互提示时广播（解耦 ExampleInteraction，由 Bridge 监听） */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FNI_OnInventoryPromptSuppressionRequested, APlayerController* /*ViewerController*/, FName /*Source*/, bool /*bSuppressed*/);

/** 本地拖拽状态变化通知（true = 开始手持拖拽，false = 清空/结束手持拖拽）。 */
DECLARE_MULTICAST_DELEGATE_OneParam(FNI_OnLocalDragStateChanged, bool);

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_DefaultInventorySeedItem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NormalInventory|Seed")
	TSoftObjectPtr<UNI_ItemDefinition> ItemDefinition;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NormalInventory|Seed", meta = (ClampMin = "-1"))
	int32 SlotIndex = -1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NormalInventory|Seed", meta = (ClampMin = "1"))
	int32 StackCount = 1;
};

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_ShopItemPriceOverride
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NormalInventory|Shop", meta = (Categories = "GameItems"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NormalInventory|Shop")
	FName ItemId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NormalInventory|Shop", meta = (ClampMin = "0"))
	int32 OverrideBuyPrice = 0;

	/** 可选客户标识（NAME_None 表示对该商店所有顾客生效）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NormalInventory|Shop")
	FName CustomerKey = NAME_None;
};

USTRUCT(BlueprintType)
struct NORMALINVENTORY_API FNI_BackroomStockEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NormalInventory|Shop", meta = (Categories = "GameItems"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NormalInventory|Shop")
	TSoftObjectPtr<UNI_ItemDefinition> ItemDefinition;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NormalInventory|Shop", meta = (ClampMin = "1"))
	int32 Quantity = 1;

	/** 上架到可见商店时可选应用的单价覆写（0 = 沿用 ItemDefinition 默认买价）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NormalInventory|Shop", meta = (ClampMin = "0"))
	int32 RevealedBuyPrice = 0;
};

UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class NORMALINVENTORY_API UNI_InventoryBaseComponent : public UActorComponent {
  GENERATED_BODY()

public:
  static FNI_OnInventoryPromptSuppressionRequested& OnInventoryPromptSuppressionRequested();


#if WITH_DEV_AUTOMATION_TESTS || WITH_AUTOMATION_TESTS
  // 自动化测试需要直接触达若干私有 API（CanAccessInventoryForInteraction、
  // TryBeginExclusiveInteraction 等），在此显式声明 friend 以避免对外暴露这些细节。
  friend class FNI_CanAccessInventoryRespectsExternalFlagTest;
  friend class FNI_TryBeginInventoryInteractionFailsWhenLockedTest;
  friend class FNI_InventoryTestAccess;
  friend class FNI_ShopZeroPriceTransactionTest;
  friend class FNI_SetStorageModeAuthorityTest;
  friend class FNI_MultiplayerOwnerOnlyAndInteractionIsolationTest;
  friend class FNI_ExternalInventoryTemporaryOwnerTest;
  friend class FNI_ClientDirectAddItemByTagFailsTest;
  friend class FNI_InventoryCommandIdempotencyBasicTest;
  friend class FNI_InventoryCommandSplitAndInstanceTest;
  friend class FNI_ItemStackSplitInstanceIsolationTest;
  friend class FNI_ItemInstanceInventoryLookupTest;
  friend class FNI_InventoryCommandTestAccess;
  friend class FNI_AdvancedFeaturesTestAccess;
  friend class FNI_InfiniteStockShopMultiplayerAccessTest;
  friend class FNI_ContainerAndSlotTagRulesTest;
  friend class FNI_SlotFilterAndAutoMergeTest;
  friend class FNI_ClientOptimisticPredictionTest;
  friend class FNI_PredictionRollbackTest;
  friend class FNI_CrossContainerPredictionTest;
  friend class FNI_HardeningStackableLabeledNumberTest;
  friend class FNI_HardeningDurabilityDifferentValuesNoStackTest;
  friend class FNI_AdvancedSortAndFilterTest;
  friend class FNI_CanFullyAddRespectsFiltersTest;
  friend class FNI_TransactionRollbackServerRevisionTest;
  friend class FNI_CrossContainerReplicationReconcileTest;
  friend class FNI_SlotCountShrinkPreflightTest;
  friend class FNI_ServerDirectCommandRevisionTest;
  friend class FNI_EquipmentSlotTagAndDisplacementTest;
  friend class FNI_DeepReviewFixTestAccess;
  friend class FNI_DeepReviewHardeningTestAccess;
  friend class FNI_AAAShopExploitGuardTest;
  friend class FNI_AAAChestDeadlockReleaseTest;
  friend class FNI_AAAFilterRulesTest;
  friend class FNI_AAAEquippedItemStateTest;
  friend class FNI_AAARevisionTrackingTest;
  friend class FNI_AAAFastArrayRemoveSwapTest;
  friend class FNI_AAAItemManifestSingleExecutionTest;
  friend class FNI_AAAEndInteractionMenuClosingTest;
  friend class FNI_AAAShopBuySellCommandsTest;
  friend class FNI_OrderedExternalPredictionChainTest;
  friend class FNI_ManifestPriceFragmentPriorityTest;
  friend class FNI_HardeningSubObjectReplicationConditionTest;
  friend class FNI_HardeningIdempotentDropAndNoOpFilterTest;
  friend class FNI_HardeningExternalChestRevisionTest;
  friend class FNI_HardeningHeldItemVisualTest;
  friend class FNI_HardeningNpcPawnInteractionReplicationTest;
  friend class FNI_AAAChestExclusiveLockTest;
  friend class FNI_DemoLevelMultiplayerAndControlFixesTest;

  void SetOverrideEquipmentProvider(INI_EquipmentProviderInterface* InProvider) { OverrideEquipmentProvider = InProvider; }
  INI_EquipmentProviderInterface* OverrideEquipmentProvider = nullptr;
#endif

public:
  /**
   * 轻量库存组件：
   * - 使用 FastArray 复制库存条目
   * - 提供拾取/丢弃/消耗基础流程
   * - 通过事件驱动 UI 更新
   */
  UNI_InventoryBaseComponent();

  virtual void GetLifetimeReplicatedProps(
      TArray<FLifetimeProperty> &OutLifetimeProps) const override;

  virtual void PreReplication(
      IRepChangedPropertyTracker &ChangedPropertyTracker) override;

  virtual void GetReplicatedCustomConditionState(
      FCustomPropertyConditionState &OutActiveState) const override;

  virtual void ReadyForReplication() override;

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory")
  FNI_InventoryOperationResult TryAddItem(UNI_ItemComponent *ItemComponent);

  /**
   * Adds a complete manifest only when its full quantity can be committed.
   * Validation or capacity failures leave the inventory unchanged.
   */
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Write")
  FNI_InventoryOperationResult TryAddItemManifestAtomic(
      const FNI_ItemManifest &Manifest);

  UFUNCTION(BlueprintPure, Category = "Inventory|Storage")
  ENI_InventoryStorageMode GetStorageMode() const { return StorageMode; }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Storage")
  void SetStorageMode(ENI_InventoryStorageMode NewStorageMode);

  UFUNCTION(BlueprintPure, Category = "Inventory|Persistence")
  FName GetPersistentInventoryId() const { return PersistentInventoryId; }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Persistence")
  void SetPersistentInventoryId(FName NewInventoryId);

  UFUNCTION(BlueprintPure, Category = "Inventory|Persistence")
  bool HasExplicitPersistentInventoryId() const {
    return !PersistentInventoryId.IsNone();
  }

  UFUNCTION(BlueprintPure, Category = "Inventory|Persistence")
  UNI_InventoryBaseComponent* FindInventoryComponentById(FName InventoryId) const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Persistence")
  FName GetResolvedInventoryPersistentId() const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Persistence")
  FNI_InventorySaveData CaptureInventorySaveData() const;

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Persistence")
  bool ApplyInventorySaveData(const FNI_InventorySaveData &SaveData);

  UFUNCTION(BlueprintPure, Category = "Inventory|Query")
  int32 GetItemCountByTag(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
      ENI_InventoryTagMatch MatchMode = ENI_InventoryTagMatch::Exact) const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Query")
  bool HasItemByTag(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag, int32 Quantity,
      ENI_InventoryTagMatch MatchMode = ENI_InventoryTagMatch::Exact) const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Query")
  UNI_InventoryItem* FindItemByInstanceId(const FNI_ItemInstanceId& InstanceId) const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Query")
  int32 FindSlotByInstanceId(const FNI_ItemInstanceId& InstanceId) const;

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Write")
  FNI_InventoryOperationResult TryAddItemByTag(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
      int32 Quantity);

  UFUNCTION(BlueprintPure, Category = "Inventory|Query")
  bool CanFullyAddItemByTag(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
      int32 Quantity) const;

  bool CanFullyAddItemsByTag(
      const TMap<FGameplayTag, int32>& ItemQuantities) const;

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Write")
  FNI_InventoryOperationResult TryRemoveItemByTag(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag, int32 Quantity,
      ENI_InventoryTagMatch MatchMode = ENI_InventoryTagMatch::Exact);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Write")
  FNI_InventoryOperationResult TryRemoveItemInstanceStack(
      UNI_InventoryItem *Item, int32 Quantity);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Transfer")
  FNI_InventoryOperationResult TransferItemsByTag(
      UNI_InventoryBaseComponent *TargetInventory,
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
      int32 Quantity,
      ENI_InventoryTagMatch MatchMode = ENI_InventoryTagMatch::Exact);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Transaction")
  FNI_InventoryTransactionResult ExecuteInventoryTransaction(
      const FNI_InventoryTransactionRequest &Request);

  UFUNCTION(BlueprintPure, Category = "Inventory|Revision")
  int64 GetServerRevision() const { return ServerRevision; }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Revision")
  int64 IncrementServerRevision();

  void BeginTransaction();
  void EndTransaction(bool bCommit = true);
  void RollbackTransaction() { EndTransaction(false); }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Transaction")
  FNI_InventoryTransactionResult ExecuteInventoryCommand(
      const FNI_InventoryCommand &Command);

  static FNI_ItemManifest ResolveManifestForSavedItem(
      const UObject* WorldContextObject,
      const FNI_InventoryItemSaveData& SavedItem);

  UFUNCTION(Server, Reliable, WithValidation)
  void Server_ExecuteInventoryCommand(const FNI_InventoryCommand &Command);

  UFUNCTION(Client, Reliable)
  void Client_OnInventoryCommandResult(const FNI_InventoryTransactionResult &Result);

  /**
   * 客户端与服务端统一的命令提交入口（替代原有的散装 CommitLocalDrag / Drop / Consume RPC）
   * - Authority: 直接调用 ExecuteInventoryCommand
   * - Client: 生成 CommandId -> 写入本地乐观预测层 -> 发送 Server_ExecuteInventoryCommand -> 立即刷新 UI
   */
  UFUNCTION(BlueprintCallable, Category = "Inventory|Transaction")
  bool SubmitInventoryCommand(FNI_InventoryCommand Command);

  /**
   * 供 UI (NI_InventoryGrid / NI_HotbarWidget) 查询的“有效槽位状态”（权威数据 + 本地未决预测覆盖）
   * @return 若该槽位有物品返回 true，并通过 OutItem / OutStackCount 输出
   */
  bool GetEffectiveSlotState(int32 SlotIndex, UNI_InventoryItem*& OutItem, int32& OutStackCount) const;

  /** 判断指定槽位当前是否处于等待服务端确认的预测状态（可供 UI 渲染半透明或流光态） */
  UFUNCTION(BlueprintPure, Category = "Inventory|Prediction")
  bool IsSlotPredictionPending(int32 SlotIndex) const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Prediction")
  int32 GetPendingPredictionsCount() const { return PendingPredictions.Num(); }

  UFUNCTION(BlueprintPure, Category = "Inventory|Transaction")
  bool IsShopInventory() const { return bIsShopInventory; }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Shop")
  void SetIsShopInventory(bool bInShop) { SetShopInventoryEnabled(bInShop); }

  UFUNCTION(BlueprintPure, Category = "Inventory|Replication")
  bool DoesReplicateItemsToAllClients() const { return bReplicateItemsToAllClients; }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Replication")
  void SetReplicateItemsToAllClients(bool bReplicateAll);

  /**
   * 是否参与 NI 自动发现（FindComponentByClass 流程）。默认 true：
   *  - true: 拾取 / 交互 / 商店 / Statics 等系统会通过 ResolveAutoResolveTargetFor() 找到该组件
   *  - false: 该组件被自动流程跳过（典型场景：建造背包，挂在 PC 上但不应接收掉落 / 拾取 / 主背包 UI 绑定）
   * 若同 Actor 上挂了多个 NI Inventory 组件，至少一个应保持 true 以便 ResolveAutoResolveTargetFor 命中。
   */
  UFUNCTION(BlueprintPure, Category = "Inventory|Behavior")
  bool IsAutoResolveTarget() const { return bAutoResolveTarget; }

  UFUNCTION(BlueprintCallable, Category = "Inventory|Behavior")
  void SetAutoResolveTarget(bool bNewAutoResolve) { bAutoResolveTarget = bNewAutoResolve; }

  UFUNCTION(BlueprintPure, Category = "Inventory|Transaction",
            meta = (WorldContext = "WorldContextObject"))
  static bool IsItemNonSellable(const UObject *WorldContextObject,
                                const UNI_InventoryItem *Item);

  /** 校验物品是否可出售给商店（拒绝不可售物品以及非空便携容器物品）。 */
  UFUNCTION(BlueprintPure, Category = "Inventory|Transaction")
  bool IsItemSellableToShop(const UNI_InventoryItem *Item) const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Transaction")
  bool CanShopSellToPlayers() const { return bShopCanSellToPlayers; }

  UFUNCTION(BlueprintPure, Category = "Inventory|Transaction")
  bool CanShopBuyFromPlayers() const { return bShopCanBuyFromPlayers; }

  UFUNCTION(BlueprintPure, Category = "Inventory|Transaction")
  bool DoesShopHaveInfiniteStock() const { return bShopHasInfiniteStock; }

  UFUNCTION(BlueprintPure, Category = "Inventory|Transaction")
  bool DoesShopStorePurchasedItems() const {
    return bShopStoresPurchasedItems;
  }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Transaction")
  void SetShopInventoryEnabled(bool bEnabled);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Transaction")
  void SetShopRules(bool bCanSellToPlayers, bool bCanBuyFromPlayers,
                    bool bHasInfiniteStock, bool bStoresPurchasedItems,
                    bool bRequiresMoneyToBuyFromPlayers);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Shop")
  void SetAllowFreePurchase(bool bAllow);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Shop")
  void SetAllowZeroPriceSale(bool bAllow);

  UFUNCTION(BlueprintPure, Category = "Inventory|Shop")
  bool IsAllowFreePurchase() const { return bAllowFreePurchase; }

  UFUNCTION(BlueprintPure, Category = "Inventory|Shop")
  bool IsAllowZeroPriceSale() const { return bAllowZeroPriceSale; }

  UFUNCTION(BlueprintPure, Category = "Inventory|Shop")
  bool CanBuyerPurchaseFromShopSlot(
      const UNI_InventoryBaseComponent *ShopInventory, int32 ShopSlotIndex,
      int32 Quantity, ENI_InventoryTransactionFailureReason &OutFailureReason,
      int32 &OutUnitPrice) const;

  static FName ResolveCustomerKeyForActor(const AActor *CustomerActor);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Shop")
  bool SetDynamicShopItemPrice(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
      int32 NewBuyPrice,
      FName CustomerKey = NAME_None,
      FName OptionalItemId = NAME_None);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Shop")
  bool ClearDynamicShopItemPrice(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
      FName CustomerKey = NAME_None);

  UFUNCTION(BlueprintPure, Category = "Inventory|Shop")
  int32 GetEffectiveShopUnitPrice(
      const UNI_InventoryItem *Item,
      bool bBuyingFromShop = true,
      const AActor *CustomerActor = nullptr) const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Shop")
  int32 GetEffectiveShopBuyPriceForTag(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
      const AActor *CustomerActor = nullptr) const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Shop")
  bool GetShopBaseBuyPriceForTag(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
      int32 &OutBasePrice) const;

  const TArray<FNI_ShopItemPriceOverride> &GetDynamicShopPriceOverrides() const {
    return DynamicShopPriceOverrides;
  }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Shop")
  bool AddBackroomItem(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
      int32 Quantity = 1,
      int32 RevealedBuyPrice = 0);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Shop")
  bool AddBackroomItemByDefinition(
      TSoftObjectPtr<UNI_ItemDefinition> ItemDefinition,
      int32 Quantity = 1,
      int32 RevealedBuyPrice = 0);

  UFUNCTION(BlueprintPure, Category = "Inventory|Shop")
  bool HasBackroomItem(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag) const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Shop")
  bool HasBackroomItemByQuery(const FString &ItemQuery) const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Shop")
  FString GetBackroomSummary() const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Shop")
  FString GetVisibleShopStockSummary(const AActor *CustomerActor = nullptr) const;

  const TArray<FNI_BackroomStockEntry> &GetBackroomStockItems() const {
    return BackroomStockItems;
  }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Shop")
  bool RevealBackroomItem(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
      int32 Quantity = 1);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Shop")
  bool RevealBackroomItemByQuery(
      const FString &ItemQuery,
      int32 Quantity,
      FGameplayTag &OutRevealedTag,
      FString &OutDisplayName);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Shop")
  bool OpenOrRefreshShopForCustomer(AActor *CustomerActor);

  void NotifyRejectedShopPreview(
      ENI_InventoryTransactionType TransactionType,
      ENI_InventoryTransactionFailureReason FailureReason,
      const UNI_InventoryItem *Item, int32 RequestedStackCount,
      int32 UnitPrice);

  bool DoesShopRequireMoneyToBuyFromPlayers() const { return bShopRequiresMoneyToBuyFromPlayers; }
  bool DoesRequireInteractionLineOfSight() const { return bRequireInteractionLineOfSight; }
  float GetMaxInteractionDistance() const { return MaxInteractionDistance; }
  float GetInteractionLockTimeoutSeconds() const { return InteractionLockTimeoutSeconds; }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Interaction")
  void SetMaxInteractionDistance(float NewDistance);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Interaction")
  void SetRequireInteractionLineOfSight(bool bRequire);

  /** @deprecated 废弃桩 RPC，服务端始终拒绝客户端直接按 Tag 移除物品（保留以兼容旧测试）。 */
  UFUNCTION(Server, Reliable)
  void Server_TryRemoveItemByTag(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
      int32 Quantity, ENI_InventoryTagMatch MatchMode);

  UFUNCTION(Server, Reliable, WithValidation)
  void Server_DropItem(UNI_InventoryItem *Item, int32 StackCount);
  UFUNCTION(Server, Reliable, WithValidation)
  void Server_ConsumeItem(UNI_InventoryItem *Item);
  UFUNCTION(Client, Reliable)
  void Client_NoRoomInInventory();

  /**
   * 由服务端发出，让客户端上的 InventoryComponent 广播 OnItemPickedUp，用于 HUD 提示。
   * 只传 Tag + 数量，避免客户端还没 replicate 到该 Item 时 RPC 带来的 nullptr 参数；
   * 客户端收到后会按 Tag 在 InventoryList / LightweightItems 里定位最新一份实例再广播。
   */
  UFUNCTION(Client, Reliable)
  void Client_NotifyItemPickedUp(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
      int32 PickedQuantity);

  /** 切换库存 UI 开关状态，并广播事件给界面层。 */
  UFUNCTION(BlueprintCallable, Category = "Inventory")
  void ToggleInventoryMenu();
  /** 注册可复制子对象，供 FastArray 中 `UObject` 条目复制。 */
  void AddRepSubObj(UObject *SubObj);
  void RemoveRepSubObj(UObject *SubObj);
  /** 更新当前已注册子对象的网络复制条件（当商店/外部容器状态切换时）。 */
  void UpdateReplicatedSubObjectsCondition();
  /** 计算子对象网络复制条件（综合商店/公开复制/外部交互状态）。 */
  ELifetimeCondition ResolveSubObjectReplicationCondition() const;
  /**
   * 尝试将指定堆叠数量作为掉落物生成到场景。
   * 不会修改库存；调用方应在返回 true 后再从库存扣除对应堆叠，确保原子性。
   * 返回 false 时物品未生成（类未配置、同步加载失败或 SpawnActor 失败），
   * 调用方应保留原始库存不动。
   */
  bool SpawnDroppedItem(UNI_InventoryItem *Item, int32 StackCount);
  /** 计算掉落物生成的几何落点（包含防贴墙推进与地面射线投射）。 */
  bool CalculateDroppedItemSpawnLocation(const AActor* SpawnOrigin, FVector& OutLocation) const;
  UNI_InventoryBaseWidget *GetInventoryMenu() const { return InventoryMenu; }
  bool IsMenuOpen() const { return bInventoryMenuOpen; }

  UFUNCTION(BlueprintCallable, Category = "Inventory|Hotbar")
  void SetSelectedHotbarIndex(int32 NewIndex);

  UFUNCTION(BlueprintCallable, Category = "Inventory|Hotbar")
  void CycleSelectedHotbarIndex(int32 Direction);

  UFUNCTION(BlueprintPure, Category = "Inventory|Hotbar")
  int32 GetSelectedHotbarIndex() const { return SelectedHotbarIndex; }

  UFUNCTION(BlueprintPure, Category = "Inventory|Hotbar")
  UNI_InventoryItem *GetSelectedHotbarItem() const;

  UFUNCTION(Server, Reliable, WithValidation)
  void Server_SetSelectedHotbarIndex(int32 NewIndex);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Organize")
  void SortInventory(ENI_InventorySortRule SortRule = ENI_InventorySortRule::Default);

  UFUNCTION(Server, Reliable, WithValidation)
  void Server_SortInventory(ENI_InventorySortRule SortRule);

  /** 客户端发起的整理请求（走 FNI_InventoryCommand 统一事务） */
  UFUNCTION(BlueprintCallable, Category = "Inventory|Sort")
  bool RequestSortInventory(
      UNI_InventoryBaseComponent* TargetInventory = nullptr,
      ENI_InventorySortRule SortRule = ENI_InventorySortRule::CategoryThenTag,
      bool bIncludeHotbar = false);

  /** 服务端权威执行的一键整理与自动合堆算法 */
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Sort")
  bool ExecuteSortInventory(
      ENI_InventorySortRule SortRule = ENI_InventorySortRule::CategoryThenTag,
      bool bIncludeHotbar = false);

  /** 容器级准入校验（仅凭 Tag 与 Category，同时适用于 Itemized 和 Lightweight 模式） */
  UFUNCTION(BlueprintPure, Category = "Inventory|Filter")
  bool CanAcceptItemTag(
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag ItemTag,
      ENI_ItemCategory Category = ENI_ItemCategory::None) const;

  /** 槽位级准入校验：同时检查容器级规则 + SlotIndex 专属的 FNI_SlotFilterRule */
  UFUNCTION(BlueprintPure, Category = "Inventory|Filter")
  bool CanSlotAcceptManifest(int32 SlotIndex, const FNI_ItemManifest& Manifest) const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Filter")
  bool CanSlotAcceptTag(
      int32 SlotIndex,
      UPARAM(meta = (Categories = "GameItems")) const FGameplayTag& ItemTag) const;

  /** UI 拖拽高亮统一准入查询：综合容器准入、槽位过滤、祖先容器环路以及占格反向交换合法性。 */
  UFUNCTION(BlueprintPure, Category = "NormalInventory|Filter")
  bool CanAcceptDraggedItemAtSlot(
      const UNI_InventoryBaseComponent* DragSourceInventory,
      const UNI_InventoryItem* DraggedItem,
      int32 TargetSlotIndex) const;

  bool CanAcceptDraggedManifestAtSlot(
      const UNI_InventoryBaseComponent* DragSourceInventory,
      const FNI_ItemManifest& DraggedManifest,
      int32 TargetSlotIndex) const;

  /** 查找第一个既为空、又通过该 Manifest 槽位过滤规则的槽位索引 */
  int32 FindFirstEmptySlotForManifest(const FNI_ItemManifest& Manifest, int32 SearchStartSlot = 0) const;

  void AddSlotFilterRule(const FNI_SlotFilterRule& Rule);
  void ClearSlotFilterRules();
  void SetContainerAllowedItemTags(const FGameplayTagContainer& Tags);
  void SetContainerBlockedItemTags(const FGameplayTagContainer& Tags);
  const TArray<FNI_SlotFilterRule>& GetSlotFilterRules() const { return SlotFilterRules; }
  const FGameplayTagContainer& GetContainerAllowedItemTags() const { return ContainerAllowedItemTags; }
  const FGameplayTagContainer& GetContainerBlockedItemTags() const { return ContainerBlockedItemTags; }

  UFUNCTION(BlueprintPure, Category = "Inventory|Filter")
  const FGameplayTagQuery& GetItemAdmissionFilter() const { return ItemAdmissionFilter; }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Filter")
  void SetItemAdmissionFilter(const FGameplayTagQuery& NewFilter);

  UFUNCTION(BlueprintPure, Category = "Inventory|Hotbar")
  int32 GetHotbarSlotCount() const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Hotbar")
  int32 GetMaxHotbarSlotCount() const;

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Hotbar")
  void SetHotbarSlotCount(int32 NewSlotCount);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Hotbar")
  void AddHotbarSlots(int32 Delta);

  UFUNCTION(BlueprintPure, Category = "Inventory|Slots")
  int32 GetInventorySlotCount() const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Slots")
  int32 GetMinInventorySlotCount() const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Slots")
  int32 GetMaxInventorySlotCount() const;

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Slots")
  bool SetInventorySlotCount(int32 NewSlotCount);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Slots")
  void SetMaxInventorySlotCount(int32 NewMaxSlotCount);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Slots")
  bool AddInventorySlots(int32 Delta);

  UFUNCTION(BlueprintPure, Category = "Inventory|Interaction")
  bool HasActiveInventoryInteraction() const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Interaction")
  AActor *GetActiveInteractionTargetActor() const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Interaction")
  UNI_InventoryBaseComponent *GetActiveInteractionTargetInventory() const;

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Interaction")
  void BeginInventoryInteraction(AActor *TargetActor);

  /**
   * Authoritative 打开交互：返回 true 表示已经成功占用目标库存锁，调用方可以广播
   * "打开成功"事件；返回 false 表示目标无效/已被占用/权限被拒绝，不要广播成功。
   * 非授权端调用时会转发 Server RPC 并返回 false（真实结果由复制回来的状态驱动）。
   */
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Interaction")
  bool TryBeginInventoryInteraction(AActor *TargetActor);

  UFUNCTION(BlueprintCallable, Category = "Inventory|Interaction")
  void EndInventoryInteraction();

  UFUNCTION(BlueprintPure, Category = "Inventory|Interaction")
  bool SupportsExternalInteraction() const { return bAllowExternalInteraction; }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Interaction")
  void SetAllowExternalInteraction(bool bAllowExternal);

  UFUNCTION(BlueprintPure, Category = "Inventory|Interaction")
  AActor *GetActiveInteractorActor() const { return ActiveInteractorActor; }

  UFUNCTION(BlueprintPure, Category = "Inventory|Interaction")
  bool IsInteractionLocked() const { return IsValid(ActiveInteractorActor); }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Interaction")
  bool RefreshInteractionLockHeartbeat(AActor *Interactor);

  /** 玩家侧发起的活动交互锁心跳刷新（权威刷新当前 ActiveInteractionTargetInventory 锁超时，支持箱子与 NPC Pawn）。 */
  UFUNCTION(Server, Reliable, WithValidation)
  void Server_RefreshActiveInteractionLockHeartbeat();

  UFUNCTION(Server, Reliable, WithValidation)
  void Server_RefreshInteractionLockHeartbeat(AActor *Interactor);

  UFUNCTION(BlueprintPure, Category = "Inventory|Container")
  bool CanAcceptManifestAsItem(const FNI_ItemManifest &Manifest) const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Container")
  const FNI_ItemInstanceId& GetContainerItemInstanceId() const { return ContainerItemInstanceId; }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Container")
  void SetContainerItemInstanceId(const FNI_ItemInstanceId &InInstanceId);

  UFUNCTION(BlueprintPure, Category = "Inventory|Container")
  bool AllowsNestedContainers() const { return bAllowNestedContainers; }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Container")
  void SetAllowNestedContainers(bool bAllow);

  /** 请求打开背包或容器中的便携容器物品（如空间折叠袋），自动分流本地权威或服务端 RPC。 */
  UFUNCTION(BlueprintCallable, Category = "NormalInventory|Container")
  bool RequestOpenItemContainer(UNI_InventoryBaseComponent *SourceInventory,
                                const FNI_ItemInstanceId &BagItemInstanceId);

  UFUNCTION(Server, Reliable, WithValidation)
  void Server_OpenItemContainer(UNI_InventoryBaseComponent *SourceInventory,
                                const FNI_ItemInstanceId &BagItemInstanceId);

  void SetAncestorContainerItemInstanceIds(
      const TArray<FNI_ItemInstanceId> &InAncestorIds);
  const TArray<FNI_ItemInstanceId> &GetAncestorContainerItemInstanceIds() const
  {
    return AncestorContainerItemInstanceIds;
  }

  /** FastArray 复制同步完成后的客户端缓存重建与视图刷新入口（供延迟刷新回调调用）。 */
  void HandleReplicatedInventoryListChanged();

  UFUNCTION(BlueprintPure, Category = "Inventory|Interaction")
  bool CanActorInteract(AActor *Interactor) const;

  UFUNCTION(BlueprintPure, Category = "Inventory|Interaction")
  float GetInteractionLockRemainingTime() const;

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Interaction")
  void SetInteractionPermissions(bool bAllowPlayers, bool bAllowNPCs,
                                 bool bAllowActors);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Interaction")
  void SetInteractionLockTimeout(bool bEnabled, float TimeoutSeconds);

  TArray<UNI_InventoryItem *> GetAllInventoryItems() const;
  UNI_InventoryItem *GetItemAtSlot(int32 SlotIndex) const;

  const TArray<FNI_LightweightItemEntry>& GetLightweightItems() const { return LightweightItems; }
  int32 GetLightweightItemCount() const { return LightweightItems.Num(); }

  UFUNCTION(BlueprintPure, Category = "Inventory|LostAndFound")
  const TArray<FNI_LostAndFoundEntry>& GetLostAndFoundItems() const { return LostAndFoundItems; }

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|LostAndFound")
  void AddLostAndFoundEntry(const FNI_LostAndFoundEntry& Entry);

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|LostAndFound")
  void ClearLostAndFoundItems();

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|LostAndFound")
  bool TryClaimLostAndFoundEntry(int32 Index);

  INI_EquipmentProviderInterface* ResolveEquipmentProvider(AActor*& OutResolvedTargetActor) const;

  /**
   * 判断当前库存是否承载指定 Item（FastArray 里是否包含它）。
   * 用于多库存 Actor 上 UNI_InventoryItem::ResolveOwnerInventory 的精确定位，
   * 避免 OnRep 回调打到错误的库存组件。
   */
  bool ContainsInventoryItem(const UNI_InventoryItem *Item) const;

  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Item")
  bool SetInventoryItemManifest(UNI_InventoryItem *Item,
                                const FNI_ItemManifest &NewManifest);
  bool SetInventoryItemFragment(
      UNI_InventoryItem *Item, const FGameplayTag &FragmentTag,
      const TInstancedStruct<FNI_ItemFragment> &NewFragment,
      bool bAddIfMissing = true);
  bool RemoveInventoryItemFragment(UNI_InventoryItem *Item,
                                   const FGameplayTag &FragmentTag);
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Item")
  bool NotifyInventoryItemManifestChanged(UNI_InventoryItem *Item);

  /**
   * Atomically commits one successful item use. Requested magazine rounds and
   * PerUse durability are fully validated before either value changes.
   */
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Item State")
  FNI_ItemUseResult CommitItemUse(UNI_InventoryItem *Item,
                                  bool bConsumeMagazine = true,
                                  bool bConsumePerUseDurability = true);
  /** Atomically commits UseCount uses after a complete state preflight. */
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Item State")
  FNI_ItemUseResult CommitItemUses(UNI_InventoryItem *Item, int32 UseCount,
                                   bool bConsumeMagazine = true,
                                   bool bConsumePerUseDurability = true);

  /**
   * Commits one use, or reloads instead when the only blocker is an empty
   * magazine. A successful auto-reload never counts as a successful use.
   */
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Item State")
  FNI_ItemUseWithAutoReloadResult CommitItemUseWithAutoReload(
      UNI_InventoryItem *Item,
      bool bConsumePerUseDurability = true);

  /** Applies an explicit durability loss to a Manual durability fragment. */
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Item State")
  FNI_ItemUseResult ApplyItemDurabilityLoss(UNI_InventoryItem *Item,
                                            float DurabilityLoss);

  /** Applies OverTime durability using the fragment's per-second rate. */
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Item State")
  FNI_ItemUseResult ConsumeItemDurabilityOverTime(UNI_InventoryItem *Item,
                                                   float DeltaSeconds);

  /**
   * Loads reserve ammo from this same inventory using AmmoItemTag. A negative
   * MaxRoundsToLoad fills all available room.
   */
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Item State")
  FNI_ItemReloadResult ReloadItemMagazine(UNI_InventoryItem *Item,
                                          int32 MaxRoundsToLoad = -1);

  /**
   * Atomically commits use of an item equipped via INI_EquipmentProviderInterface.
   * Consumes rounds and durability on the equipped manifest and commits back to the provider.
   */
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Item State",
            meta = (AutoCreateRefTerm = "EquipmentSlotTag"))
  FNI_ItemUseResult CommitEquippedItemUse(
      AActor *EquipmentOwner,
      UPARAM(meta = (Categories = "Equipment.Slot")) FGameplayTag EquipmentSlotTag,
      bool bConsumeMagazine = true,
      bool bConsumePerUseDurability = true);

  /**
   * Reloads magazine of an equipped item using reserve ammo from this inventory component.
   */
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Item State",
            meta = (AutoCreateRefTerm = "EquipmentSlotTag"))
  FNI_ItemReloadResult ReloadEquippedItemMagazine(
      AActor *EquipmentOwner,
      UPARAM(meta = (Categories = "Equipment.Slot")) FGameplayTag EquipmentSlotTag,
      int32 MaxRoundsToLoad = -1);

  /**
   * Applies durability loss to an equipped item.
   */
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Item State",
            meta = (AutoCreateRefTerm = "EquipmentSlotTag"))
  FNI_ItemUseResult ApplyEquippedItemDurabilityLoss(
      AActor *EquipmentOwner,
      UPARAM(meta = (Categories = "Equipment.Slot")) FGameplayTag EquipmentSlotTag,
      float DurabilityLoss);

  /**
   * Applies OverTime durability loss to an item equipped via INI_EquipmentProviderInterface.
   */
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly,
            Category = "Inventory|Item State",
            meta = (AutoCreateRefTerm = "EquipmentSlotTag"))
  FNI_ItemUseResult ConsumeEquippedItemDurabilityOverTime(
      AActor *EquipmentOwner,
      UPARAM(meta = (Categories = "Equipment.Slot")) FGameplayTag EquipmentSlotTag,
      float DeltaSeconds);

  void HandleReplicatedItemManifestChanged(UNI_InventoryItem *Item);
  void HandleReplicatedItemStackCountChanged(UNI_InventoryItem *Item,
                                             int32 OldStackCount);
  void HandleReplicatedItemSlotChanged(UNI_InventoryItem *Item,
                                       int32 OldSlotIndex);

  bool BeginLocalDrag(UNI_InventoryBaseComponent *SourceInventory,
                      UNI_InventoryItem *Item, int32 SourceSlotIndex,
                      int32 StackCount,
                      TSubclassOf<UNI_HoverItem> HoverWidgetClass,
                      float TileSize);
  bool BeginLocalDragFromEquipment(
      const FGameplayTag &EquipmentSlotTag,
      const FNI_ItemManifest &EquippedManifest,
      TSubclassOf<UNI_HoverItem> HoverWidgetClass, float TileSize);
  void SetLocalDragStartScreenPosition(const FVector2D &ScreenPosition);
  bool ShouldCommitLocalDragOnMouseUp(
      const FVector2D &CurrentScreenPosition,
      const UNI_InventoryBaseComponent *TargetInventory, int32 TargetSlotIndex,
      const FGameplayTag &TargetEquipmentSlotTag = FGameplayTag()) const;
  void ClearLocalDrag(bool bForce = false);
  bool HasLocalDragItem() const;
  bool IsLocalDragFromEquipment() const;
  FGameplayTag GetLocalDragSourceEquipmentSlotTag() const;
  const FNI_ItemManifest &GetLocalDragSourceEquipmentManifest() const;
  UNI_InventoryItem *GetLocalDragItem() const;
  UNI_InventoryBaseComponent *GetLocalDragSourceInventory() const;
  int32 GetLocalDragSourceSlotIndex() const;
  int32 GetLocalDragStackCount() const;
  UNI_HoverItem *GetLocalDragHoverWidget() const;
  bool CommitLocalDragToInventory(UNI_InventoryBaseComponent *TargetInventory,
                                  int32 TargetSlotIndex);
  bool CommitLocalDragToEquipment(const FGameplayTag &TargetEquipmentSlotTag);
  bool DropLocalDragToWorld();
  void BroadcastInventoryViewChanged();
  void RetryPendingInteractionTargetSync();
  bool RequestDropItemFromInventory(UNI_InventoryBaseComponent *SourceInventory,
                                    int32 SourceSlotIndex, int32 StackCount);
  bool RequestConsumeItemFromInventory(
      UNI_InventoryBaseComponent *SourceInventory, int32 SourceSlotIndex);
  bool RequestQuickTransferItem(UNI_InventoryBaseComponent *SourceInventory,
                                int32 SourceSlotIndex);

  /**
   * Authority-only 的统一消费流程：拷贝 Manifest -> 执行 Consumable 效果 -> 扣堆叠 / 移除。
   * 使 Server_ConsumeItem 和 RequestConsumeItemFromInventory 走同一条路径，避免两侧再次漂移。
   * ConsumerPC 由调用方显式传入（从发起消费的玩家一侧解析），避免在 chest / shop 作为
   * SourceInventory 时误把组件 owner 当成玩家。
   *
   * 返回 true 表示成功消费（已扣堆叠 / 已移除）；返回 false 表示拒绝消费且物品保持不变。
   * 拒绝原因包括：参数无效、Item 不属于 SourceInventory、Item 没有 FNI_ConsumableFragment。
   * 服务端入口（Server_ConsumeItem / RequestConsumeItemFromInventory）必须只在返回 true
   * 时才认为消费成功；UI 已经按此约定处理（NI_InventoryGrid 在显示菜单时已校验 fragment）。
   */
  static bool ConsumeInventoryItemInternal(
      UNI_InventoryBaseComponent *SourceInventory, UNI_InventoryItem *SourceItem,
      APlayerController *ConsumerPC);

  void OpenInventoryMenuForViewer(APlayerController *ViewerController);
  void CloseInventoryMenuForViewer();
  APlayerController *GetViewingController() const {
    return LocalViewingController.Get();
  }

  // Money相关
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Write")
  void SetMoney(int32 NewMoney);
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Write")
  void AddMoney(int32 Delta);
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Write")
  void ModifyMoney(int32 Delta) { AddMoney(Delta); }
  UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Write")
  bool ConsumeMoney(int32 Amount);

  UFUNCTION(BlueprintPure, Category = "Inventory|Query")
  int32 GetMoney() const { return Money; }

  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_OnMoneyChangedBP OnMoneyChanged;
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_InventoryItemChange OnItemAdded;
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_InventoryItemChange OnItemRemoved;
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_StackChange OnStackChange;
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_NoRoomInInventory NoRoomInInventory;
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_InventoryMenuToggled OnInventoryMenuToggled;
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_SelectedHotbarItemChanged OnSelectedHotbarItemChanged;
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_HotbarSlotCountChanged OnHotbarSlotCountChanged;
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_InventorySlotCountChanged OnInventorySlotCountChanged;
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_InventoryViewChanged OnInventoryViewChanged;
  FNI_OnLocalDragStateChanged OnLocalDragStateChanged;
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_InventoryTransactionEvent OnInventoryTransactionCompleted;
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_OnServerRevisionChanged OnServerRevisionChanged;
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_InventoryInteractionLockChanged OnInteractionLockChanged;
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_InventoryInteractionLockTimedOut OnInteractionLockTimedOut;
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_InventoryInteractionPermissionDenied OnInteractionPermissionDenied;

  /** 权威端 BeginPlay 时若 InventoryList 为空则自动填充的初始种子物品列表（可避免蓝图 SCS 组件重构造清空动态条目）。 */
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "NormalInventory|Seed")
  TArray<FNI_DefaultInventorySeedItem> DefaultSeedItems;

  /**
   * 专用于"拾取交互"成功后的通知。
   * PickupInteractionComponent 在 TryAddItem 完成后显式调用 NotifyItemPickedUp() 触发此事件。
   * UI/HUD 订阅此事件可以得到"仅拾取场景"才弹出的提示（与 OnItemAdded 区分，后者包含 UI 拖动、购买等所有入库情况）。
   */
  UPROPERTY(BlueprintAssignable, Category = "Inventory|Event")
  FNI_OnItemPickedUp OnItemPickedUp;

  /**
   * 由拾取交互路径显式调用，向订阅者广播 OnItemPickedUp 事件。
   * PickedQuantity 必须是真实入库堆叠数（调用方可使用 TryAddItem 返回的 ChangedQuantity）；
   * 传入 0 或负数视为本次未入库，函数会直接跳过通知，不会再错误地广播 "拾取 1"。
   * Item 允许为 nullptr（例如 Lightweight 模式下没有 Item 实例），此时函数会按 PickupTag
   * 触发 Tag-only 版本的通知；HUD/订阅者应自行处理 Item 可能为空的情况。
   */
  UFUNCTION(BlueprintCallable, Category = "Inventory|Event")
  void NotifyItemPickedUp(
      UNI_InventoryItem* Item,
      UPARAM(meta = (Categories = "GameItems")) FGameplayTag PickupTag,
      int32 PickedQuantity);

protected:
  UFUNCTION()
  void OnRep_Money(int32 OldMoney);

  UFUNCTION()
  void OnRep_HotbarSlotCount();

  UFUNCTION()
  void OnRep_InventorySlotCount();

  UFUNCTION()
  void OnRep_ActiveInteractionTargetActor();

  UFUNCTION()
  void OnRep_ActiveInteractorActor();

  UFUNCTION()
  void OnRep_StorageMode();

  UFUNCTION()
  void OnRep_LightweightItems();

  UFUNCTION()
  void OnRep_ServerRevision(int64 OldRevision);

  UFUNCTION()
  void OnRep_DynamicShopPriceOverrides();

  UFUNCTION()
  void OnRep_IsShopInventory();

  /** Closes any open inventory widget and destroys cached `InventoryMenu` so mode switches rebuild the matching shop/chest widget class. */
  void ResetCachedInventoryMenuForModeChange();


  UFUNCTION(Server, Reliable, WithValidation)
  void Server_EndInventoryInteraction();

  UFUNCTION(Client, Reliable)
  void Client_SyncInteractionSession(AActor* NewTargetActor);

  UFUNCTION(Client, Reliable)
  void Client_SyncInteractionSessionEx(AActor* NewTargetActor, uint32 SessionId, bool bIsOpening);

private:
  struct FNI_LocalDragState {
    TWeakObjectPtr<UNI_InventoryBaseComponent> SourceInventory;
    TWeakObjectPtr<UNI_InventoryItem> Item;
    int32 SourceSlotIndex = INDEX_NONE;
    int32 StackCount = 0;
    FGameplayTag SourceEquipmentSlotTag;
    FNI_ItemManifest SourceEquipmentManifest;
    FVector2D DragStartScreenPosition = FVector2D::ZeroVector;
    bool bStartedFromMouseDown = false;
    bool bCommitPending = false;
  };

  friend struct FNI_InventoryFastArray;

  virtual void BeginPlay() override;
  virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
  UFUNCTION()
  void HandleHotbarGridSlotUpdated(int32 SlotIndex);

  FNI_InventoryOperationResult AddItemizedManifest(
      const FNI_ItemManifest &Manifest, int32 Quantity, int32 MaxStackSize);
  FNI_InventoryOperationResult AddLightweightItem(FGameplayTag ItemTag,
                                                  int32 Quantity);
  FNI_InventoryOperationResult MakeOperationResult(
      FGameplayTag ItemTag, int32 RequestedQuantity, int32 ChangedQuantity,
      ENI_InventoryOperationFailureReason FailureReason) const;
  bool HasInventoryAuthority() const;
  bool ValidatePlayerOwnedServerRpcCaller() const;
  bool CheckServerRpcRateLimit(bool bHeavyRpc = false);
  bool ShouldReplicateInventoryContents() const;
  void UpdateDynamicReplicationConditions();
  INI_EquipmentProviderInterface* ResolveEquipmentProviderForActor(
      AActor* ExplicitOwner, AActor*& OutResolvedTargetActor) const;
  bool MatchesInventoryTag(const FGameplayTag &CandidateTag,
                           const FGameplayTag &QueryTag,
                           ENI_InventoryTagMatch MatchMode) const;
  bool PassesContainerTagLists(const FGameplayTag &ItemTag) const;
  bool CanSlotAcceptManifestAssumingContainerAccepted(
      int32 SlotIndex, const FNI_ItemManifest &Manifest) const;
  bool IsInventoryFull() const;
  bool IsSlotIndexActive(int32 SlotIndex) const;
  int32 ClampInventorySlotCount(int32 DesiredSlotCount) const;
  void SetMoneyInternal(int32 NewMoney);
  bool ConsumeMoneyInternal(int32 Amount);
  void SetHotbarSlotCountInternal(int32 NewSlotCount);
  bool SetInventorySlotCountInternal(int32 NewSlotCount);
  void CompactItemsIntoActiveSlots();
  int32 FindFirstEmptySlot() const;
  UNI_InventoryItem *CreateItemCopyAtSlot(const FNI_ItemManifest &Manifest,
                                          int32 StackCount, int32 SlotIndex);
  void RemoveInventoryItem(UNI_InventoryItem *Item);
  bool TryMoveOrTransferItem(UNI_InventoryBaseComponent *SourceInventory,
                             int32 SourceSlotIndex,
                             UNI_InventoryBaseComponent *TargetInventory,
                             int32 TargetSlotIndex, int32 StackCount);
  FNI_InventoryTransactionResult TryExecuteInventoryTransaction(
      const FNI_InventoryTransactionRequest &Request);
  FNI_InventoryTransactionResult TryExecuteInventoryTransactionInternal(
      const FNI_InventoryTransactionRequest &Request, bool bBroadcastEvent);
  FNI_InventoryTransactionResult TryExecuteShopPurchase(
      const FNI_InventoryTransactionRequest &Request,
      UNI_InventoryItem *SourceItem, int32 ClampedStackCount);
  FNI_InventoryTransactionResult TryExecuteShopSale(
      const FNI_InventoryTransactionRequest &Request,
      UNI_InventoryItem *SourceItem, int32 ClampedStackCount);
  ENI_InventoryTransactionType ResolveTransactionType(
      const UNI_InventoryBaseComponent *SourceInventory,
      const UNI_InventoryBaseComponent *TargetInventory) const;
  FNI_InventoryTransactionResult MakeTransactionResult(
      ENI_InventoryTransactionType TransactionType,
      ENI_InventoryTransactionFailureReason FailureReason,
      const UNI_InventoryItem *Item, int32 RequestedStackCount,
      int32 ChangedStackCount, int32 UnitPrice, int32 TotalPrice) const;
  int32 ResolveTransactionUnitPrice(const UNI_InventoryItem *Item,
                                    bool bBuyingFromShop) const;
  int32 CalculateTransactionTotal(int32 UnitPrice, int32 StackCount) const;
  int32 CalculateAcceptedItemTransferCount(
      const UNI_InventoryItem *SourceItem,
      const UNI_InventoryBaseComponent *TargetInventory,
      int32 TargetSlotIndex, int32 DesiredStackCount) const;
  bool AddItemCopyOrMergeIntoSlot(UNI_InventoryItem *SourceItem,
                                  UNI_InventoryBaseComponent *TargetInventory,
                                  int32 TargetSlotIndex, int32 StackCount);
  void RemoveItemStackForTransaction(UNI_InventoryBaseComponent *SourceInventory,
                                     UNI_InventoryItem *SourceItem,
                                     int32 StackCount);
  bool ExecuteQuickTransfer(
      UNI_InventoryBaseComponent *SourceInventory,
      int32 SourceSlotIndex,
      UNI_InventoryBaseComponent *TargetInventory,
      int32 *OutTransferredCount = nullptr,
      ENI_InventoryTransactionFailureReason *OutFailureReason = nullptr);
  bool TrySwapItems(UNI_InventoryBaseComponent *SourceInventory,
                    UNI_InventoryItem *SourceItem,
                    UNI_InventoryBaseComponent *TargetInventory,
                    UNI_InventoryItem *TargetItem);
  bool TryMergeItemStacks(UNI_InventoryBaseComponent *SourceInventory,
                          UNI_InventoryItem *SourceItem,
                          UNI_InventoryBaseComponent *TargetInventory,
                          UNI_InventoryItem *TargetItem, int32 StackCount);
  bool TryPlaceItemIntoEmptySlot(UNI_InventoryBaseComponent *SourceInventory,
                                 UNI_InventoryItem *SourceItem,
                                 UNI_InventoryBaseComponent *TargetInventory,
                                 int32 TargetSlotIndex, int32 StackCount);
  bool TryBeginExclusiveInteraction(AActor *Interactor);
  void ReleaseExclusiveInteractionLockInternal(bool bNotifyPairedInteractor);
  void EndExclusiveInteraction(AActor *Interactor);
  void EndInteractionSessionForInteractor(AActor *Interactor);
  bool IsInteractionLockedByAnother(const AActor *Interactor) const;
  bool IsPlayerInteractor(const AActor *Interactor) const;
  bool IsNpcInteractor(const AActor *Interactor) const;
  bool IsInteractorClassAllowed(const AActor *Interactor) const;
  bool IsInteractionSpatiallyValid(AActor *Interactor) const;
  bool HasInteractionLineOfSight(AActor *Interactor) const;
  bool CanAccessInventoryForInteraction(
      const UNI_InventoryBaseComponent *Inventory) const;
  bool ValidateInventoryAccessOrEndInteraction(
      const UNI_InventoryBaseComponent *Inventory);
  void RefreshInteractionLocksForTransaction(
      const FNI_InventoryTransactionRequest &Request);
  void RefreshInteractionSideViews(ENI_InventoryInteractionSide SourceSide,
                                   ENI_InventoryInteractionSide TargetSide);
  void ForceInventoryReplicationUpdate(
      UNI_InventoryBaseComponent *Inventory) const;
  double GetAuthoritativeServerWorldTimeSeconds() const;
  void RefreshInteractionLockTimeout(AActor *Interactor);
  void StartInteractionLockTimer();
  void ClearInteractionLockTimer();
  void HandleInteractionLockTimeout();
  void HandleInteractionSpatialValidation();
  AActor *ResolveInteractionActor() const;
  APlayerController *ResolveLocalViewingController() const;
  APlayerController *ResolvePlayerControllerOwner() const;
  ENI_InventoryInteractionSide ResolveInteractionSide(
      const UNI_InventoryBaseComponent *Inventory) const;
  UNI_InventoryBaseComponent *ResolveInteractionSideInventory(
      ENI_InventoryInteractionSide Side) const;
  UNI_InventoryBaseComponent *ResolveInventoryComponentFromActor(
      const AActor *Actor) const;
  void HandleInteractionTargetChanged(UNI_InventoryBaseComponent *OldTarget,
                                      UNI_InventoryBaseComponent *NewTarget);
  void SyncClientInteractionTargetView();
  void RebuildItemCountCache();
  void AddToItemCountCache(const FGameplayTag &ItemTag, int32 Delta);
  void SetInventoryItemStackCount(UNI_InventoryItem *Item, int32 NewCount,
                                  bool bBroadcastStackChange);
  void SetInventoryItemSlotIndex(UNI_InventoryItem *Item, int32 NewSlotIndex,
                                 bool bBroadcastViewChange);
  void BroadcastItemAdded(UNI_InventoryItem *Item);
  void BroadcastItemRemoved(UNI_InventoryItem *Item);
  void BroadcastStackChanged(UNI_InventoryItem *Item);
  void NotifyNoRoom();
  FGameplayTag ResolveSelectedHotbarItemTag() const;
  UNI_InventoryGrid *ResolveHotbarGrid() const;
  int32 ResolveHotbarSlotCount() const;
  int32 ClampHotbarSlotCount(int32 DesiredSlotCount) const;
  void BindHotbarGridCallbacks();
  void BroadcastSelectedHotbarItemChanged();
  void BroadcastHotbarSlotCountChanged();
  void BroadcastInventorySlotCountChanged();
  void EnsureInventoryMenuForViewer(APlayerController *ViewerController);
  bool SpawnDroppedItemFromOrigin(UNI_InventoryItem *Item, int32 StackCount,
                                  const AActor *ExplicitSpawnOrigin);
  void ResetLocalDragInternal(bool bForce, bool bBroadcastDragState);
  void ApplyDefaultSeedItems();
  bool ExecuteOpenItemContainer(UNI_InventoryBaseComponent *SourceInventory,
                                const FNI_ItemInstanceId &BagItemInstanceId);
  bool DoesManifestContainInstanceId(const FNI_ItemManifest &Manifest,
                                     const FNI_ItemInstanceId &TargetInstanceId,
                                     int32 Depth = 0) const;
  bool WouldViolateContainerCycle(const FNI_ItemManifest &Manifest) const;
  bool SyncActivePortableContainerToSourceItem();
  void SchedulePortableContainerSync();
  void FlushPendingPortableContainerSync();
  void CloseActivePortableContainer(bool bFlushBeforeClose);
  bool IsPortableContainerObservedByAnother(
      const UNI_InventoryBaseComponent *ViewerInventory,
      const FNI_ItemInstanceId &BagInstanceId) const;
  void RegisterPortableContainerObserver(
      UNI_InventoryBaseComponent *ViewerControllerInventory,
      const FNI_ItemInstanceId &BagInstanceId);
  void UnregisterPortableContainerObserver(
      UNI_InventoryBaseComponent *ViewerControllerInventory);
  void FlushPortableContainersForItem(const UNI_InventoryItem *Item);
  void FlushAndClosePortableContainersForItem(const UNI_InventoryItem *Item);
  void FlushAndCloseAllPortableContainerObservers(bool bFlushBeforeClose);

  UFUNCTION()
  void HandleActivePortableContainerViewChanged();

  TWeakObjectPtr<APlayerController> LocalViewingController;
  TWeakObjectPtr<UNI_InventoryGrid> BoundHotbarGrid;
  TWeakObjectPtr<UNI_InventoryBaseComponent> CachedInteractionTargetInventory;
  TWeakObjectPtr<UNI_InventoryBaseComponent> ServerInteractionTargetInventory;

  /**
   * 外部交互期间会临时把 GetOwner()->Owner 设成发起交互的 PlayerController，
   * 让 COND_OwnerOnly 复制属性 (Money / InventoryList / LightweightItems
   * 以及它们的 ReplicatedSubObject) 能进入对应的 NetConnection。
   * EndExclusiveInteraction 时用 CapturedOriginalActorOwner 把 Owner 还原；
   * bDidOverrideActorOwnerForInteraction 表示当前是否处于"借给别人"的状态。
   */
  TWeakObjectPtr<AActor> CapturedOriginalActorOwner;
  bool bDidOverrideActorOwnerForInteraction = false;

  void ConstructInventory();

  UPROPERTY(ReplicatedUsing = OnRep_StorageMode, EditAnywhere, Category = "Inventory|Storage",
            meta = (ToolTip = "库存存储模式。Itemized 保存完整物品实例和 Slot；Lightweight 只保存标签和数量，适合材料、货币类轻量库存。"))
  ENI_InventoryStorageMode StorageMode = ENI_InventoryStorageMode::Itemized;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, SaveGame,
            Category = "Inventory|Persistence",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "持久化库存 ID。用于 SaveGame 或服务器重启后把存档数据恢复到同一个箱子/商店/Actor。建议给世界中的箱子设置唯一 ID。"))
  FName PersistentInventoryId = NAME_None;

  UPROPERTY(ReplicatedUsing = OnRep_Money, EditAnywhere, BlueprintReadOnly,
            Category = "Inventory|Data",
            meta = (ClampMin = "0", UIMin = "0", AllowPrivateAccess = "true",
                    ToolTip = "当前库存持有的金钱。玩家和商店都可以配置初始值；运行时应通过 SetMoney/AddMoney/ConsumeMoney 修改。"))
  int32 Money = 0;

  UPROPERTY(EditAnywhere, Replicated, Category = "Inventory",
            meta = (ClampMin = "1",
                    ToolTip = "最大格子数量。运行时扩容不能超过该值。"))
  int32 MaxSlotCount = 40;

  UPROPERTY(EditAnywhere, Replicated, Category = "Inventory",
            meta = (ClampMin = "1",
                    ToolTip = "最小格子数量。运行时缩容不能低于该值。"))
  int32 MinSlotCount = 1;

  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ClampMin = "1",
                    ToolTip = "初始格子数量。BeginPlay/构造库存时使用，并会被限制在 MinSlotCount 与 MaxSlotCount 之间。"))
  int32 InitialSlotCount = 40;

  UPROPERTY(ReplicatedUsing = OnRep_InventorySlotCount, VisibleInstanceOnly,
            BlueprintReadOnly, Category = "Inventory",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "运行时当前格子数量。由服务器复制到客户端，用于 UI 刷新；通常不要手动编辑。"))
  int32 InventorySlotCount = 40;

  UPROPERTY(EditAnywhere, Category = "Inventory|Hotbar",
            meta = (ClampMin = "1", ClampMax = "9",
                    ToolTip = "快捷栏初始格子数量。开始游戏时生成的快捷栏 Slot 数。"))
  int32 InitialHotbarSlotCount = 5;

  UPROPERTY(EditAnywhere, Replicated, Category = "Inventory|Hotbar",
            meta = (ClampMin = "1", ClampMax = "9",
                    ToolTip = "快捷栏最大格子数量。运行时扩展快捷栏不能超过该值。"))
  int32 MaxHotbarSlotCount = 9;

  UPROPERTY(ReplicatedUsing = OnRep_HotbarSlotCount, VisibleInstanceOnly,
            BlueprintReadOnly, Category = "Inventory|Hotbar",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "运行时当前快捷栏格子数量。由服务器复制到客户端，用于 UI 刷新。"))
  int32 HotbarSlotCount = 9;

  UPROPERTY(Replicated)
  FNI_InventoryFastArray InventoryList;

  UPROPERTY(ReplicatedUsing = OnRep_LightweightItems, VisibleInstanceOnly, BlueprintReadOnly, Category = "Inventory|Data",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "轻量库存数据。仅在 Lightweight 模式下使用，保存物品标签到数量的映射。"))
  TArray<FNI_LightweightItemEntry> LightweightItems;

  TMap<FGameplayTag, int32> ItemCountCache;
  TMap<FObjectKey, int32> CachedStackCountByItem;

  UPROPERTY(Transient)
  TArray<TObjectPtr<UNI_InventoryItem>> SlotToItemCache;

  UPROPERTY(Transient)
  TMap<FNI_ItemInstanceId, TObjectPtr<UNI_InventoryItem>> InstanceToItemCache;

  bool bSlotCacheInitialized = false;

  void RebuildSlotAndInstanceIndex();

  int32 TransactionDepth = 0;
  bool bTransactionDirty = false;
  bool bTransactionViewChanged = false;

  UPROPERTY()
  TObjectPtr<UNI_InventoryBaseWidget> InventoryMenu;
  UPROPERTY(EditAnywhere, Replicated, Category = "Inventory",
            meta = (ToolTip = "库存 UI 类。打开该 Inventory 时创建的 Widget，玩家、箱子、商店可以配置不同 UI。"))
  TSubclassOf<UNI_InventoryBaseWidget> InventoryMenuClass;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated,
            Category = "Inventory|Interaction",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "是否允许外部 Actor 打开该库存。箱子、商店、NPC 库存通常需要开启；玩家自身背包通常不需要。"))
  bool bAllowExternalInteraction = false;

  UPROPERTY(EditAnywhere, BlueprintReadOnly,
            Category = "Inventory|Interaction",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "是否允许玩家交互该库存。关闭后玩家无法打开该箱子/商店/目标库存。"))
  bool bAllowPlayerInteraction = true;

  UPROPERTY(EditAnywhere, BlueprintReadOnly,
            Category = "Inventory|Interaction",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "是否允许 NPC 交互该库存。用于控制 AI、商人、工作台等非玩家 Actor 的访问权限。"))
  bool bAllowNpcInteraction = true;

  UPROPERTY(EditAnywhere, BlueprintReadOnly,
            Category = "Inventory|Interaction",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "是否允许普通 Actor 交互该库存。默认关闭，避免非玩家/NPC Actor 意外占用库存。"))
  bool bAllowActorInteraction = false;

  UPROPERTY(EditAnywhere, Category = "Inventory|Interaction",
            meta = (ToolTip = "交互白名单。填写后只有这些 Actor 类或其子类可以交互该库存。为空表示不使用白名单限制。"))
  TArray<TSubclassOf<AActor>> AllowedInteractorClasses;

  UPROPERTY(EditAnywhere, Category = "Inventory|Interaction",
            meta = (ToolTip = "交互黑名单。这些 Actor 类或其子类永远不能交互该库存，优先级高于白名单。"))
  TArray<TSubclassOf<AActor>> BlockedInteractorClasses;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated,
            Category = "Inventory|Interaction",
            meta = (AllowPrivateAccess = "true", ClampMin = "0.0",
                    Units = "cm",
                    ToolTip = "服务端允许打开并持续操作该库存的最大距离（厘米）。0 表示关闭距离限制；默认 450cm。"))
  float MaxInteractionDistance = 450.0f;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated,
            Category = "Inventory|Interaction",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "服务端是否要求交互者与库存 Actor 之间保持无遮挡视线。默认开启。"))
  bool bRequireInteractionLineOfSight = true;

  UPROPERTY(EditAnywhere, BlueprintReadOnly,
            Category = "Inventory|Interaction",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "服务端视线验证使用的碰撞通道。目标库存可不阻挡该通道，但中间障碍物必须阻挡它。"))
  TEnumAsByte<ECollisionChannel> InteractionLineOfSightTraceChannel =
      ECC_Visibility;

  UPROPERTY(EditAnywhere, BlueprintReadOnly,
            Category = "Inventory|Interaction",
            meta = (AllowPrivateAccess = "true", ClampMin = "0.1",
                    Units = "s",
                    ToolTip = "服务端重新验证活动库存会话距离与视线的间隔（秒）。"))
  float InteractionSpatialValidationIntervalSeconds = 0.5f;

  UPROPERTY(EditAnywhere, BlueprintReadOnly,
            Category = "Inventory|Interaction",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "是否启用交互锁超时。开启后占用箱子/商店的玩家长时间不操作会自动释放锁。"))
  bool bEnableInteractionLockTimeout = true;

  UPROPERTY(EditAnywhere, BlueprintReadOnly,
            Category = "Inventory|Interaction",
            meta = (AllowPrivateAccess = "true", ClampMin = "1.0",
                    ToolTip = "交互锁超时时间，单位秒。占用者在该时间内无有效操作时，锁会自动释放。"))
  float InteractionLockTimeoutSeconds = 30.0f;

  UPROPERTY(EditAnywhere, BlueprintReadOnly,
            Category = "Inventory|Behavior",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "true（默认）= 该 Inventory 参与 NI 自动发现（FindComponentByClass 路径）。 false = 自动流程跳过它。建造背包等\"挂在 PC 上但不应接收主背包/拾取的辅助库存\"应设 false。"))
  bool bAutoResolveTarget = true;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_IsShopInventory,
            Category = "Inventory|Shop",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "是否将该库存视为商店。开启后与玩家拖拽物品会走购买/出售交易规则。"))
  bool bIsShopInventory = false;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated,
            Category = "Inventory|Shop",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "商店是否允许向玩家出售物品。关闭后玩家不能从该商店购买。"))
  bool bShopCanSellToPlayers = true;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated,
            Category = "Inventory|Shop",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "商店是否允许从玩家处收购物品。关闭后玩家不能把物品卖给该商店。"))
  bool bShopCanBuyFromPlayers = true;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated,
            Category = "Inventory|Shop",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "商店是否拥有无限库存。开启后玩家购买不会减少商店物品数量。"))
  bool bShopHasInfiniteStock = true;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated,
            Category = "Inventory|Shop",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "商店是否保存玩家卖出的物品。关闭时出售成功后物品直接消失，只给玩家加钱。"))
  bool bShopStoresPurchasedItems = false;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated,
            Category = "Inventory|Shop",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "商店收购物品时是否需要检查自己的 Money。开启后商店余额不足会拒绝收购。"))
  bool bShopRequiresMoneyToBuyFromPlayers = false;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated,
            Category = "Inventory|Shop",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "商店是否允许免费购买价格为 0 的物品。"))
  bool bAllowFreePurchase = false;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated,
            Category = "Inventory|Shop",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "是否允许将价格为 0 的物品卖给商店。"))
  bool bAllowZeroPriceSale = false;

  UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly,
            ReplicatedUsing = OnRep_DynamicShopPriceOverrides,
            Category = "Inventory|Shop",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "动态同步的商店单价覆写列表（按物品 Tag/ItemId 与可选客户键匹配）。"))
  TArray<FNI_ShopItemPriceOverride> DynamicShopPriceOverrides;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Inventory|Shop",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "服务端权威的后厨/私藏真实库存（仅包含真实 ItemDefinition，上架后转入可见商店库存）。"))
  TArray<FNI_BackroomStockEntry> BackroomStockItems;

  UPROPERTY(ReplicatedUsing = OnRep_ActiveInteractionTargetActor)
  TObjectPtr<AActor> ActiveInteractionTargetActor = nullptr;

  UPROPERTY(ReplicatedUsing = OnRep_ActiveInteractorActor)
  TObjectPtr<AActor> ActiveInteractorActor = nullptr;

  UPROPERTY(Transient)
  TWeakObjectPtr<UNI_InventoryBaseComponent> ActiveInteractorInventory;

  TWeakObjectPtr<APlayerController> ActiveInteractorPC;
  bool bLockedByPlayer = false;
  bool bHadPairedInteractionTarget = false;

  TWeakObjectPtr<AActor> LocalClientInteractionTargetActor;
  bool bHasLocalClientInteractionOverride = false;
  uint32 ServerInteractionSessionId = 0;
  uint32 LastReceivedInteractionSessionId = 0;

  double LastServerRpcRefillTime = 0.0;
  double ServerRpcTokenBucket = 24.0;

  UPROPERTY(Replicated)
  double InteractionLockExpiresAtServerTime = 0.0;

  FTimerHandle InteractionLockTimerHandle;
  FTimerHandle InteractionSpatialValidationTimerHandle;
  FTimerHandle PortableContainerSyncDebounceTimerHandle;
  bool bPendingPortableContainerSync = false;

  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ToolTip = "丢弃物生成方向最小角度。用于在玩家前方随机散布掉落物。"))
  float DropSpawnAngleMin = -85.f;
  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ToolTip = "丢弃物生成方向最大角度。用于在玩家前方随机散布掉落物。"))
  float DropSpawnAngleMax = 85.f;
  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ToolTip = "丢弃物生成最小距离。控制掉落物离玩家多近。"))
  float DropSpawnDistanceMin = 50.f;
  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ToolTip = "丢弃物生成最大距离。控制掉落物离玩家多远。"))
  float DropSpawnDistanceMax = 120.f;
  UPROPERTY(EditAnywhere, Category = "Inventory",
            meta = (ToolTip = "丢弃物生成高度偏移。用于避免掉落物生成在地面以下或角色脚底。"))
  float RelativeSpawnElevation = 70.f;

  bool bInventoryMenuOpen = false;
  bool bSuppressItemChangeEvents = false;
  UPROPERTY(ReplicatedUsing = OnRep_SelectedHotbarIndex, VisibleInstanceOnly,
            BlueprintReadOnly, Category = "Inventory|Hotbar",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "当前选中的快捷栏槽位。由客户端预测并同步至服务端。"))
  int32 SelectedHotbarIndex = 0;

  UFUNCTION()
  void OnRep_SelectedHotbarIndex(int32 OldIndex);

  bool bInteractionOpenedMenus = false;
  FNI_LocalDragState LocalDragState;

  UPROPERTY(Transient)
  TObjectPtr<UNI_HoverItem> LocalDragHoverWidget;

  UPROPERTY(Transient)
  TObjectPtr<ANI_PortableContainerActor> ActivePortableContainerActor = nullptr;

  TWeakObjectPtr<UNI_InventoryBaseComponent> ActivePortableContainerSourceInventory;
  FNI_ItemInstanceId ActivePortableContainerBagItemId;
  bool bIsSyncingPortableContainer = false;
  bool bIsClosingActivePortableContainer = false;
  bool bIsHandlingInteractionTargetChange = false;
  bool bIsEndingInventoryInteraction = false;

  struct FNI_PortableContainerObserverEntry
  {
    TWeakObjectPtr<UNI_InventoryBaseComponent> ViewerControllerInventory;
    FNI_ItemInstanceId BagItemInstanceId;
  };
  TArray<FNI_PortableContainerObserverEntry> PortableContainerObservers;
  UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "Inventory|Container",
            meta = (AllowPrivateAccess = "true"))
  TArray<FNI_ItemInstanceId> AncestorContainerItemInstanceIds;

  UPROPERTY(ReplicatedUsing = OnRep_ServerRevision, VisibleInstanceOnly,
            BlueprintReadOnly, Category = "Inventory|Revision",
            meta = (AllowPrivateAccess = "true",
                    ToolTip = "服务端库存版本号。每次有效写操作递增，客户端凭此验证本地视图并支持乐观回退。"))
  int64 ServerRevision = 0;

  struct FNI_IdempotentCacheEntry {
    FNI_InventoryTransactionResult Result;
    double CachedTime = 0.0;
  };

  TMap<FGuid, FNI_IdempotentCacheEntry> IdempotencyCache;
  TArray<FGuid> IdempotencyFifoQueue;
  static constexpr int32 MaxIdempotencyCacheSize = 64;

  void RecordIdempotentResult(const FGuid& CommandId, const FNI_InventoryTransactionResult& Result);
  bool FindIdempotentResult(const FGuid& CommandId, FNI_InventoryTransactionResult& OutResult) const;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory|Replication",
            meta = (AllowPrivateAccess = "true", ToolTip = "是否向所有相关客户端广播容器内物品实例（默认 false，遵循 OwnerOnly，防止物资透视并节约网络带宽；仅商店或全员公开陈列箱开启）。"))
  bool bReplicateItemsToAllClients = false;

  UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "Inventory|Filter",
            meta = (AllowPrivateAccess = "true", ToolTip = "容器物品准入过滤规则。为空时允许所有非嵌套容器物品；配置后仅匹配成功的物品可存入。"))
  FGameplayTagQuery ItemAdmissionFilter;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "Inventory|Container",
            meta = (AllowPrivateAccess = "true", ToolTip = "是否允许将其他容器型物品放入当前库存。默认 false，防止无限套娃与刷取。"))
  bool bAllowNestedContainers = false;

  UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "Inventory|Container",
            meta = (AllowPrivateAccess = "true", ToolTip = "当前容器绑定的物品实例 ID（若当前库存代表一个物理背包物品自身）。"))
  FNI_ItemInstanceId ContainerItemInstanceId;

  UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, ReplicatedUsing = OnRep_LostAndFoundItems, Category = "Inventory|LostAndFound",
            meta = (AllowPrivateAccess = "true", ToolTip = "失物招领待补偿列表。无法识别或损坏的物品暂存至此。"))
  TArray<FNI_LostAndFoundEntry> LostAndFoundItems;

  UFUNCTION()
  void OnRep_LostAndFoundItems();

  bool CanPreflightShopCommand(const FNI_InventoryCommand& Command) const;
  bool TryBuildClientPrediction(const FNI_InventoryCommand& Command, FNI_PendingCommandPrediction& OutPrediction) const;
  void ReconcilePendingPredictions();

  void AddIncomingExternalPrediction(
      const FNI_InventoryCommandId& CommandId,
      const TMap<int32, FNI_PredictedSlotOverride>& SlotOverrides,
      UNI_InventoryBaseComponent* InitiatorInventory = nullptr);
  void RemoveIncomingExternalPrediction(const FNI_InventoryCommandId& CommandId);
  void ClearIncomingExternalPredictions();

  TArray<FNI_IncomingExternalPredictionEntry> IncomingExternalPredictions;
  TMap<FNI_InventoryCommandId, TWeakObjectPtr<UNI_InventoryBaseComponent>> IncomingExternalPredictionInitiators;
  TArray<FNI_PendingCommandPrediction> PendingPredictions;
  uint64 NextClientCommandSequence = 1;
  FTimerHandle PredictionTimeoutTimerHandle;
  FTimerHandle PendingInteractionTargetSyncTimerHandle;
  int32 PendingInteractionTargetRetryCount = 0;
  static constexpr double MaxPredictionLifetimeSeconds = 3.0;

  /** 容器级白名单（为空不限制） */
  UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_ContainerRules, Category = "Inventory|Filter",
      meta = (AllowPrivateAccess = "true", Categories = "GameItems"))
  FGameplayTagContainer ContainerAllowedItemTags;

  /** 容器级黑名单 */
  UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_ContainerRules, Category = "Inventory|Filter",
      meta = (AllowPrivateAccess = "true", Categories = "GameItems"))
  FGameplayTagContainer ContainerBlockedItemTags;

  /** 槽位级精细过滤规则列表 */
  UPROPERTY(EditAnywhere, BlueprintReadOnly, ReplicatedUsing = OnRep_SlotFilterRules, Category = "Inventory|Filter",
      meta = (AllowPrivateAccess = "true"))
  TArray<FNI_SlotFilterRule> SlotFilterRules;

  UFUNCTION()
  void OnRep_SlotFilterRules();

  UFUNCTION()
  void OnRep_ContainerRules();

  void OpenInventoryMenu();
  void CloseInventoryMenu();
};

/**
 * 作用域版本号合并器 (FScopedRevisionBatcher)。
 * 在复杂操作（合堆、排序、批量转移）期间合并多次底层修改产生的 ServerRevision 自增，
 * 保证操作结束且有脏标记时严格只递增 +1，避免向客户端发送冗余的版本号脉冲与重入对账风暴。
 * 数据原子性依靠 Preflight 预检保证；若未 Commit 即析构则撤销版本号自增标记。
 */
struct NORMALINVENTORY_API FScopedRevisionBatcher
{
	explicit FScopedRevisionBatcher(UNI_InventoryBaseComponent* InComp);
	~FScopedRevisionBatcher();
	void Commit();
	void DiscardRevisionIncrement();
	void Rollback();

private:
	TWeakObjectPtr<UNI_InventoryBaseComponent> Comp;
	bool bCommitted = false;
};

using FScopedInventoryTransaction = FScopedRevisionBatcher;

