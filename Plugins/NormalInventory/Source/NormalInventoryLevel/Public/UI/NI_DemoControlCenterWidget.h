// Copyright @Cooker Dev / NormalInventory

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/NI_InventoryData.h"
#include "NI_DemoControlCenterWidget.generated.h"

class UNI_InventoryBaseComponent;
class UNI_InventoryItem;
class UTextBlock;
class UButton;
class UScrollBox;
class UWidgetSwitcher;
class USlider;
class UCheckBox;
class UComboBoxString;
class UEditableTextBox;

/**
 * 全屏 QA 控制中心控件 C++ 基类。
 * 包含左侧监控面板、中央 6-Tab 切换器、右侧 14-Delegate 审计日志。
 * 派生蓝图 WBP_NI_Demo_ControlCenter 仅需完成 UI 视觉布局与 BindWidget 命名，0 蓝图连线。
 */
UCLASS()
class NORMALINVENTORYLEVEL_API UNI_DemoControlCenterWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UNI_DemoControlCenterWidget(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

	// --- 顶部栏 ---
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_FPS;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_NetMode;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Teleport_Spawn;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Teleport_ZoneA;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Teleport_ZoneB;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Teleport_ZoneC;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Teleport_ZoneD;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Teleport_ZoneE;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Teleport_ZoneF;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Teleport_ZoneG;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Teleport_ZoneH;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Close;

	// --- 左侧监控面板 ---
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_PlayerMoney;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_AddMoney100;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_SubMoney100;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_SlotCount;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_HotbarCount;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_SelectedHotbar;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_HeldItemTag;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_MainHandItem;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_OffHandItem;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_LightweightCount;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_LostAndFoundCount;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_ClearInventory;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_FillInventory;

	// --- 中央切换器与 6 大 Tab ---
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidgetSwitcher> Switcher_Tabs;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Tab_Spawner;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Tab_Capacity;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Tab_Durability;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Tab_MultiInv;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Tab_ShopSecurity;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Tab_SaveNet;

	// Tab 0: 发放与词条
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UComboBoxString> Combo_SpawnItemTag;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USlider> Slider_SpawnQuantity;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_SpawnQuantity;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_TryAddItemByTag;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_TryAddItemAtomic;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_SpawnPickupInWorld;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UEditableTextBox> Edit_RuntimeInscription;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_ApplyInscription;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USlider> Slider_OverridePrice;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_OverridePrice;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_ApplyPriceOverride;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_SpawnIdenticalFireFernFruit;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_SpawnDifferentFireFernFruit;

	// Tab 1: 容量、整理与过滤
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USlider> Slider_InventorySlotCount;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_InventorySlotCount;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_ApplyInventorySlotCount;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USlider> Slider_HotbarSlotCount;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_HotbarSlotCount;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_ApplyHotbarSlotCount;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UComboBoxString> Combo_SortRule;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCheckBox> Check_IncludeHotbarInSort;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_SortMainInventory;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_SortExternalInventory;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_SortLightweightInventory;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Filter_Slots0to2Tools;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Filter_BlacklistRedPotion;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Filter_AllowCraftablesOnly;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Filter_ClearAll;

	// Tab 2: 耐久、弹匣与装备
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_CommitItemUse;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_CommitItemUseAutoReload;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_ReloadMagazine;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_ApplyDurabilityLoss25;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_CommitEquippedItemUse;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_ReloadEquippedMagazine;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_ApplyEquippedDurabilityLoss25;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCheckBox> Check_SimulateOverTimeDrain;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCheckBox> Check_AutoSyncHeldItem;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCheckBox> Check_SuppressExternalSwordMesh;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCheckBox> Check_EnableCustomItemUseHandler;

	// Tab 3: 多库存与轻量包
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_MainInventorySummary;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_LightweightSummary;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Lightweight_AddSeed50;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Lightweight_RemoveSeed20;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_Lightweight_AddWeaponFail;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_TransferPotionsToChest;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_TransferSeedByPersistentId;

	// Tab 4: 商店与空间安全
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCheckBox> Check_IsShopInventory;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCheckBox> Check_ShopCanSellToPlayers;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCheckBox> Check_ShopCanBuyFromPlayers;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCheckBox> Check_ShopHasInfiniteStock;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCheckBox> Check_ShopStoresPurchasedItems;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCheckBox> Check_ShopRequiresMoney;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCheckBox> Check_AllowFreePurchase;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCheckBox> Check_AllowZeroPriceSale;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCheckBox> Check_RequireLineOfSight;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USlider> Slider_MaxInteractionDistance;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_MaxInteractionDistance;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<USlider> Slider_LockTimeoutSeconds;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_LockTimeoutSeconds;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_SpawnDummyAcquireLock;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_DestroyDummyHoldingLock;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_RefreshLockHeartbeat;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_SendMaliciousShopCommand;

	// Tab 5: 存档与网络预测
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_SaveWorldInventories;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_LoadWorldInventories;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_InjectCorruptedSaveData;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UScrollBox> ScrollBox_LostAndFound;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_ClaimLostAndFound;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_ForceIncrementServerRevision15;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_SendDuplicateCommandId;

	// --- 右侧审计面板 ---
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_ServerRevision;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_ExternalRevision;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_PendingPredictions;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> Text_ActiveTarget;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UScrollBox> ScrollBox_AuditLog;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_ClearLog;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> Btn_CopyLog;

	// --- 公共接口 ---
	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Audit")
	void AddAuditLogEntry(const FString& Category, const FString& Message, FLinearColor Color);

	UFUNCTION(BlueprintCallable, Category = "ControlCenter|Target")
	void SetActiveTargetInventory(UNI_InventoryBaseComponent* InTargetComp);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	void SubscribeInventoryDelegates(UNI_InventoryBaseComponent* InComp);
	void UnsubscribeInventoryDelegates(UNI_InventoryBaseComponent* InComp);

	UNI_InventoryBaseComponent* ResolvePlayerInventory() const;
	UNI_InventoryBaseComponent* ResolveLightweightInventory() const;

	void UpdateRealTimeTelemetry();
	void RefreshLostAndFoundList();
	void TeleportToLocation(const FVector& TargetLocation, const FRotator& TargetRotation);

	// --- 15 个委托回调 ---
	UFUNCTION()
	void HandleOnMoneyChanged(int32 OldMoney, int32 NewMoney);

	UFUNCTION()
	void HandleOnItemAdded(UNI_InventoryItem* Item);

	UFUNCTION()
	void HandleOnItemRemoved(UNI_InventoryItem* Item);

	UFUNCTION()
	void HandleOnStackChange(UNI_InventoryItem* Item);

	UFUNCTION()
	void HandleNoRoomInInventory();

	UFUNCTION()
	void HandleOnItemPickedUp(UNI_InventoryItem* Item, int32 PickedQuantity);

	UFUNCTION()
	void HandleOnInventoryMenuToggled(bool bOpen);

	UFUNCTION()
	void HandleOnSelectedHotbarItemChanged(int32 SelectedIndex, UNI_InventoryItem* Item);

	UFUNCTION()
	void HandleOnHotbarSlotCountChanged(int32 NewSlotCount);

	UFUNCTION()
	void HandleOnInventorySlotCountChanged(int32 NewSlotCount);

	UFUNCTION()
	void HandleOnInventoryTransactionCompleted(const FNI_InventoryTransactionResult& Result);

	UFUNCTION()
	void HandleOnServerRevisionChanged(int64 OldRevision, int64 NewRevision);

	UFUNCTION()
	void HandleOnInteractionLockChanged(AActor* Interactor, bool bLocked);

	UFUNCTION()
	void HandleOnInteractionLockTimedOut(AActor* Interactor);

	UFUNCTION()
	void HandleOnInteractionPermissionDenied(AActor* Interactor);

private:
	// Button click handlers
	UFUNCTION() void OnClickClose();
	UFUNCTION() void OnClickTeleportSpawn();
	UFUNCTION() void OnClickTeleportZoneA();
	UFUNCTION() void OnClickTeleportZoneB();
	UFUNCTION() void OnClickTeleportZoneC();
	UFUNCTION() void OnClickTeleportZoneD();
	UFUNCTION() void OnClickTeleportZoneE();
	UFUNCTION() void OnClickTeleportZoneF();
	UFUNCTION() void OnClickTeleportZoneG();
	UFUNCTION() void OnClickTeleportZoneH();

	UFUNCTION() void OnClickTabSpawner();
	UFUNCTION() void OnClickTabCapacity();
	UFUNCTION() void OnClickTabDurability();
	UFUNCTION() void OnClickTabMultiInv();
	UFUNCTION() void OnClickTabShopSecurity();
	UFUNCTION() void OnClickTabSaveNet();

	UFUNCTION() void OnClickAddMoney100();
	UFUNCTION() void OnClickSubMoney100();
	UFUNCTION() void OnClickClearInventory();
	UFUNCTION() void OnClickFillInventory();

	UFUNCTION() void OnSpawnQuantitySliderChanged(float Value);
	UFUNCTION() void OnClickTryAddItemByTag();
	UFUNCTION() void OnClickTryAddItemAtomic();
	UFUNCTION() void OnClickSpawnPickupInWorld();
	UFUNCTION() void OnClickApplyInscription();
	UFUNCTION() void OnOverridePriceSliderChanged(float Value);
	UFUNCTION() void OnClickApplyPriceOverride();
	UFUNCTION() void OnClickSpawnIdenticalFireFernFruit();
	UFUNCTION() void OnClickSpawnDifferentFireFernFruit();

	UFUNCTION() void OnInventorySlotSliderChanged(float Value);
	UFUNCTION() void OnClickApplyInventorySlotCount();
	UFUNCTION() void OnHotbarSlotSliderChanged(float Value);
	UFUNCTION() void OnClickApplyHotbarSlotCount();
	UFUNCTION() void OnClickSortMainInventory();
	UFUNCTION() void OnClickSortExternalInventory();
	UFUNCTION() void OnClickSortLightweightInventory();
	UFUNCTION() void OnClickFilterSlots0to2Tools();
	UFUNCTION() void OnClickFilterSlots0to19BlockSeed();
	UFUNCTION() void OnClickFilterSlots0to4BlockWeapons();
	UFUNCTION() void OnClickFilterBlacklistRedPotion();
	UFUNCTION() void OnClickFilterAllowCraftablesOnly();
	UFUNCTION() void OnClickFilterClearAll();
	UFUNCTION() void OnClickBindSelfNestingContainerId();

	UFUNCTION() void OnClickCommitItemUse();
	UFUNCTION() void OnClickCommitItemUseAutoReload();
	UFUNCTION() void OnClickReloadMagazine();
	UFUNCTION() void OnClickApplyDurabilityLoss25();
	UFUNCTION() void OnClickCommitEquippedItemUse();
	UFUNCTION() void OnClickReloadEquippedMagazine();
	UFUNCTION() void OnClickApplyEquippedDurabilityLoss25();
	UFUNCTION() void OnCheckSimulateOverTimeDrainChanged(bool bIsChecked);
	UFUNCTION() void OnCheckAutoSyncHeldItemChanged(bool bIsChecked);
	UFUNCTION() void OnCheckSuppressExternalSwordMeshChanged(bool bIsChecked);
	UFUNCTION() void OnCheckEnableCustomItemUseHandlerChanged(bool bIsChecked);

	UFUNCTION() void OnClickLightweightAddSeed50();
	UFUNCTION() void OnClickLightweightRemoveSeed20();
	UFUNCTION() void OnClickLightweightAddWeaponFail();
	UFUNCTION() void OnClickTransferPotionsToChest();
	UFUNCTION() void OnClickTransferSeedByPersistentId();

	UFUNCTION() void OnCheckShopChanged(bool bIsChecked);
	UFUNCTION() void OnMaxDistSliderChanged(float Value);
	UFUNCTION() void OnMaxDistSliderCaptureEnd();
	UFUNCTION() void OnLockTimeoutSliderChanged(float Value);
	UFUNCTION() void OnLockTimeoutSliderCaptureEnd();
	UFUNCTION() void OnClickSpawnDummyAcquireLock();
	UFUNCTION() void OnClickDestroyDummyHoldingLock();
	UFUNCTION() void OnClickRefreshLockHeartbeat();
	UFUNCTION() void OnClickSendMaliciousShopCommand();

	UFUNCTION() void OnClickSaveWorldInventories();
	UFUNCTION() void OnClickLoadWorldInventories();
	UFUNCTION() void OnClickSimulatePhysicsDrift();
	UFUNCTION() void OnClickResetWorldState();
	UFUNCTION() void OnClickSimulatePredictionReject();
	UFUNCTION() void OnClickInjectCorruptedSaveData();
	UFUNCTION() void OnClickClaimLostAndFound();
	UFUNCTION() void OnClickForceIncrementServerRevision15();
	UFUNCTION() void OnClickSendDuplicateCommandId();

	UFUNCTION() void OnClickClearLog();
	UFUNCTION() void OnClickCopyLog();

	UFUNCTION() UWidget* HandleGenerateComboItemWidget(FString Item);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UWidget>> GeneratedComboOptionWidgets;

	void ApplyResponsiveLayoutAndChineseFonts();
	void UpdateAdminControlAvailability();

	UPROPERTY(Transient)
	TObjectPtr<UButton> DynamicBtn_FilterSlots0to19BlockSeed;

	UPROPERTY(Transient)
	TObjectPtr<UButton> DynamicBtn_FilterSlots0to4BlockWeapons;

	UPROPERTY(Transient)
	TObjectPtr<UButton> DynamicBtn_BindSelfNestingContainerId;

	UPROPERTY(Transient)
	TObjectPtr<UButton> DynamicBtn_SimulatePhysicsDrift;

	UPROPERTY(Transient)
	TObjectPtr<UButton> DynamicBtn_ResetWorldState;

	UPROPERTY(Transient)
	TObjectPtr<UButton> DynamicBtn_SimulatePredictionReject;

	UPROPERTY(Transient)
	TObjectPtr<UNI_InventoryBaseComponent> SubscribedMainInventory;

	UPROPERTY(Transient)
	TObjectPtr<UNI_InventoryBaseComponent> SubscribedLightweightInventory;

	UPROPERTY(Transient)
	TObjectPtr<UNI_InventoryBaseComponent> SubscribedTargetInventory;

	FTimerHandle TelemetryTimerHandle;
	TArray<FString> LogHistory;
	int32 CachedLostAndFoundCount = -1;
	bool bIsControlCenterInitialized = false;
	bool bIsSyncingUI = false;

#if WITH_DEV_AUTOMATION_TESTS
	friend class FNI_DemoLevelWidgetEmpiricalChallengeTest;
	friend class FNI_DemoLevelMultiplayerAndControlFixesTest;
#endif
};
