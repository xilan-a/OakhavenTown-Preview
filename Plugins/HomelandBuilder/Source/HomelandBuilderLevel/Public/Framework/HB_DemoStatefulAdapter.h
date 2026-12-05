// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Ports/IHB_InventoryAdapter.h"
#include "Ports/IHB_InteractionAdapter.h"

class UGameInstance;

/**
 * 演示与 QA 边界测试专用的纯 C++ 有状态内存适配器。
 * 同时实现 IHB_InventoryAdapter 与 IHB_InteractionAdapter。
 * 支持多人按 PlayerController 隔离的资金管理、背包上限模拟、手持物品切换、客户端快照同步及全套扣费/退款事务测试。
 */
class HOMELANDBUILDERLEVEL_API FHB_DemoStatefulAdapter : public IHB_InventoryAdapter, public IHB_InteractionAdapter, public TSharedFromThis<FHB_DemoStatefulAdapter>
{
public:
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnDemoPlayerStateMutated, APlayerController*);

	FHB_DemoStatefulAdapter();
	virtual ~FHB_DemoStatefulAdapter() = default;

	static TSharedRef<FHB_DemoStatefulAdapter> Create(const UObject* WorldContextObject = nullptr);
	static void SetActiveInstance(TSharedPtr<FHB_DemoStatefulAdapter> InAdapter, const UObject* WorldContextObject = nullptr);
	static void ClearActiveInstanceIfMatches(const TSharedPtr<FHB_DemoStatefulAdapter>& ExpectedAdapter, const UObject* WorldContextObject = nullptr);
	static TSharedPtr<FHB_DemoStatefulAdapter> Get(const UObject* WorldContextObject = nullptr);

	//~ Begin IHB_InventoryAdapter
	virtual bool HasBuildingInventory(APlayerController* PC) const override { (void)PC; return true; }
	virtual bool HasItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) const override;
	virtual bool ConsumeItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) override;
	virtual bool GrantItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) override;
	virtual int32 GrantItemCount(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) override;
	virtual bool CanAddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& Items) const override;
	virtual bool AddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& Items) override;
	virtual bool CanAffordBuildingPlacement(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) const override;
	virtual bool CanAffordBuildingPlacementCount(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag, int32 Quantity = 1) const override;
	virtual void OnBuildingPlacementCommitted(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) override;
	virtual void OnBuildingRemovalCommitted(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) override;
	virtual TArray<FHB_InventoryBackpackEntry> EnumerateOwnedBuildingAssets(APlayerController* PC) const override;
	virtual bool HasTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money) const override;
	virtual bool ConsumeTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money) override;
	virtual bool RefundTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money, float RefundRatio) override;
	virtual int32 GetPlayerMoney(APlayerController* PC) const override;
	virtual FDelegateHandle BindOnInventoryChanged(APlayerController* PC, const FSimpleDelegate& Callback) override;
	virtual void UnbindOnInventoryChanged(APlayerController* PC, FDelegateHandle Handle) override;
	virtual FDelegateHandle BindOnMoneyChanged(APlayerController* PC, const FSimpleDelegate& Callback) override;
	virtual void UnbindOnMoneyChanged(APlayerController* PC, FDelegateHandle Handle) override;
	virtual bool ResolveFertilizerItem(APlayerController* PC, const FGameplayTag& HeldItemTag, FGameplayTag& OutFertilizerTypeTag, int32& OutDurationDays) const override;
	virtual FGameplayTag GetPlayerHeldItemTag(APlayerController* PC) const override;
	//~ End IHB_InventoryAdapter

	//~ Begin IHB_InteractionAdapter
	virtual void SetPromptSuppression(APlayerController* PC, FName SourceName, bool bSuppressed) override;
	virtual void NotifyItemPickedUp(APlayerController* PC, const FGameplayTag& ItemTag) override;
	//~ End IHB_InteractionAdapter

	// Testing / QA Mutators & Accessors (per-PC with nullptr default fallback)
	void SetHeldItemTag(const FGameplayTag& NewTag, APlayerController* PC = nullptr);
	FGameplayTag GetHeldItemTag(APlayerController* PC = nullptr) const;

	void SetPlayerMoney(int32 NewMoney, APlayerController* PC = nullptr);
	void AddPlayerMoney(int32 DeltaMoney, APlayerController* PC = nullptr);
	bool SpendPlayerMoney(int32 Amount, APlayerController* PC = nullptr);

	void SetSimulateInventoryFull(bool bInFull, APlayerController* PC = nullptr);
	bool IsSimulatingInventoryFull(APlayerController* PC = nullptr) const;

	void SetSimulateRestrictedCapacity(bool bInRestricted, int32 InMaxGrantSlots = 2, APlayerController* PC = nullptr);
	bool IsSimulatingRestrictedCapacity(APlayerController* PC = nullptr) const;
	int32 GetRestrictedCapacityMaxSlots(APlayerController* PC = nullptr) const;

	void SetItemCount(const FGameplayTag& ItemTag, int32 Count, APlayerController* PC = nullptr);
	int32 GetItemCount(const FGameplayTag& ItemTag, APlayerController* PC = nullptr) const;
	const TMap<FGameplayTag, int32>& GetAllItemCounts(APlayerController* PC = nullptr) const;

	void GiveAllBuildingMaterialsAndSeeds(int32 Amount = 50, APlayerController* PC = nullptr);
	void ClearAllItems(APlayerController* PC = nullptr);
	void RemovePlayerEntry(APlayerController* PC);

	// Multiplayer Client Sync Helpers
	void ExportPlayerSnapshot(
		APlayerController* PC,
		int32& OutMoney,
		FGameplayTag& OutHeldTag,
		bool& bOutSimFull,
		bool& bOutSimRestricted,
		int32& OutMaxSlots,
		TArray<FGameplayTag>& OutItemTags,
		TArray<int32>& OutItemCounts) const;

	void ApplyClientSnapshot(
		APlayerController* PC,
		int32 InMoney,
		const FGameplayTag& InHeldTag,
		bool bInSimFull,
		bool bInSimRestricted,
		int32 InMaxSlots,
		const TArray<FGameplayTag>& InItemTags,
		const TArray<int32>& InItemCounts);

	FOnDemoPlayerStateMutated OnPlayerStateMutated;

private:
	struct FPlayerStateEntry
	{
		FGameplayTag HeldItemTag;
		int32 PlayerMoney = 1500;
		TMap<FGameplayTag, int32> ItemCounts;
		bool bSimulateInventoryFull = false;
		bool bSimulateRestrictedCapacity = false;
		int32 RestrictedCapacityMaxSlots = 2;
		FSimpleMulticastDelegate OnInventoryChangedDelegate;
		FSimpleMulticastDelegate OnMoneyChangedDelegate;
	};

	FPlayerStateEntry& ResolveEntryMutable(APlayerController* PC) const;
	const FPlayerStateEntry& ResolveEntryConst(APlayerController* PC) const;
	void PruneStalePlayerEntries() const;
	static void PopulateInitialItems(TMap<FGameplayTag, int32>& OutItemCounts, int32 Amount);
	static bool AggregateTemplateRequirements(const TArray<FHB_InventoryResourceRequirement>& Requirements, TMap<FGameplayTag, int32>& OutTotals);

	void NotifyInventoryChanged(APlayerController* PC);
	void NotifyMoneyChanged(APlayerController* PC);
	void NotifyStateMutated(APlayerController* PC);

	static TWeakPtr<FHB_DemoStatefulAdapter> ActiveInstance;
	static TMap<TWeakObjectPtr<UGameInstance>, TWeakPtr<FHB_DemoStatefulAdapter>> InstanceByGameInstance;

	mutable FPlayerStateEntry DefaultEntry;
	FPlayerStateEntry InitialTemplateEntry;
	mutable TMap<TWeakObjectPtr<APlayerController>, FPlayerStateEntry> PlayerEntries;
	bool bSuppressMutationBroadcast = false;

	TMap<FGameplayTag, TPair<FGameplayTag, int32>> FertilizerItemMap;
};
