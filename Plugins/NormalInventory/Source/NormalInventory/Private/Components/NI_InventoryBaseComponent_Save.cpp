// Copyright @Xilan

#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_InventoryBaseComponentInternal.h"
#include "Data/NI_InventoryItem.h"
#include "Data/NI_ItemDefinition.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Ports/NI_EquipmentProviderInterface.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Solvers/NI_InventoryStatics.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_ItemFragment.h"
#include "Types/NI_ItemManifest.h"

using namespace NI_InventoryInternal;

FNI_ItemManifest UNI_InventoryBaseComponent::ResolveManifestForSavedItem(
	const UObject* WorldContextObject,
	const FNI_InventoryItemSaveData& SavedItem)
{
	const FNI_ItemManifest& SavedManifest = SavedItem.ItemManifest;
	const int32 StackCount = FMath::Max(1, SavedItem.StackCount);
	const FGameplayTag SavedItemTag = SavedItem.ItemTag.IsValid()
		? SavedItem.ItemTag
		: SavedManifest.GetItemTypeTag();

	const UNI_ItemDefinition* Definition = SavedItem.ItemDefinition.LoadSynchronous();
	if (!IsValid(Definition))
	{
		Definition = SavedManifest.GetItemDefinition().LoadSynchronous();
	}
	if (!IsValid(Definition) && SavedItemTag.IsValid())
	{
		Definition = UNI_ItemRegistrySubsystem::FindDefinition(WorldContextObject, SavedItemTag);
	}

	if (!IsValid(Definition) && !SavedManifest.GetItemTypeTag().IsValid()) return FNI_ItemManifest();

	FNI_ItemManifest Manifest = IsValid(Definition)
		? Definition->BuildManifest(StackCount)
		: SavedManifest;
	if (IsValid(Definition))
	{
		for (const TInstancedStruct<FNI_ItemFragment>& SavedFragment : SavedManifest.GetFragments())
		{
			if (!SavedFragment.IsValid()) continue;

			const FNI_ItemFragment* Fragment = SavedFragment.GetPtr<FNI_ItemFragment>();
			if (!Fragment || !Fragment->ShouldPersistInSaveGame()) continue;

			const FGameplayTag FragmentTag = Fragment->GetFragmentTag();
			if (FragmentTag.IsValid())
			{
				Manifest.SetFragmentByTag(FragmentTag, SavedFragment, true);
			}
			else
			{
				const UScriptStruct* SavedStruct = SavedFragment.GetScriptStruct();
				bool bReplaced = false;
				if (SavedStruct)
				{
					for (TInstancedStruct<FNI_ItemFragment>& ExistingFrag : Manifest.GetFragmentsMutable())
					{
						if (ExistingFrag.GetScriptStruct() == SavedStruct)
						{
							ExistingFrag = SavedFragment;
							bReplaced = true;
							break;
						}
					}
				}
				if (!bReplaced)
				{
					Manifest.GetFragmentsMutable().Add(SavedFragment);
				}
			}
		}
	}

	// 若存档中的数值碎片已持有实例随机结果，禁止反序列化或重新 Manifest 时再次覆盖该数值
	for (TInstancedStruct<FNI_ItemFragment>& RestoredFragment : Manifest.GetFragmentsMutable())
	{
		if (FNI_LabeledNumberFragment* LabeledFragment = RestoredFragment.GetMutablePtr<FNI_LabeledNumberFragment>())
		{
			if (LabeledFragment->HasInstanceValue()) LabeledFragment->SetRandomizeOnManifest(false);
		}
	}

	if (!Manifest.GetItemTypeTag().IsValid())
	{
		Manifest.SetItemTypeTag(SavedItemTag);
	}

	if (FNI_StackableFragment* Stackable = Manifest.GetMutableFragment<FNI_StackableFragment>())
	{
		Stackable->SetStackCount(StackCount);
	}
	else if (StackCount > 1)
	{
		FNI_StackableFragment NewStackableFragment;
		NewStackableFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		NewStackableFragment.SetMaxStackSize(StackCount);
		NewStackableFragment.SetStackCount(StackCount);
		Manifest.GetFragmentsMutable().Add(
			TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(NewStackableFragment));
	}

	// 实例 ID 与版本继承/迁移
	if (SavedManifest.GetInstanceId().IsValid())
	{
		Manifest.SetInstanceId(SavedManifest.GetInstanceId());
		Manifest.SetSchemaVersion(SavedManifest.GetSchemaVersion());
		Manifest.SetDefinitionVersion(SavedManifest.GetDefinitionVersion());
	}
	else
	{
		Manifest.EnsureValidInstanceId();
		Manifest.SetSchemaVersion(1);
		UE_LOG(LogTemp, Log, TEXT("[NI Migration] Old saved item (%s) lacked InstanceId, auto-assigned: %s"),
			*Manifest.GetItemTypeTag().ToString(), *Manifest.GetInstanceId().ToString());
	}

	return Manifest;
}

FNI_InventorySaveData UNI_InventoryBaseComponent::CaptureInventorySaveData() const
{
	if (bPendingPortableContainerSync && HasInventoryAuthority())
	{
		const_cast<UNI_InventoryBaseComponent*>(this)->FlushPendingPortableContainerSync();
	}

	FNI_InventorySaveData SaveData;
	SaveData.InventoryId = GetResolvedInventoryPersistentId();
	SaveData.bUsesExplicitInventoryId = HasExplicitPersistentInventoryId();
	SaveData.OwnerActorPath = IsValid(GetOwner())
		? UNI_InventoryStatics::NormalizePieObjectPath(GetOwner())
		: FString();
	SaveData.ComponentName = GetFName();
	SaveData.StorageMode = StorageMode;
	SaveData.Money = Money;
	SaveData.InventorySlotCount = GetInventorySlotCount();
	SaveData.HotbarSlotCount = GetHotbarSlotCount();
	SaveData.SelectedHotbarIndex = SelectedHotbarIndex;
	SaveData.bAllowExternalInteraction = bAllowExternalInteraction;
	SaveData.bAllowPlayerInteraction = bAllowPlayerInteraction;
	SaveData.bAllowNpcInteraction = bAllowNpcInteraction;
	SaveData.bAllowActorInteraction = bAllowActorInteraction;
	SaveData.bEnableInteractionLockTimeout = bEnableInteractionLockTimeout;
	SaveData.InteractionLockTimeoutSeconds = InteractionLockTimeoutSeconds;
	SaveData.bIsShopInventory = bIsShopInventory;
	SaveData.bShopCanSellToPlayers = bShopCanSellToPlayers;
	SaveData.bShopCanBuyFromPlayers = bShopCanBuyFromPlayers;
	SaveData.bShopHasInfiniteStock = bShopHasInfiniteStock;
	SaveData.bShopStoresPurchasedItems = bShopStoresPurchasedItems;
	SaveData.bShopRequiresMoneyToBuyFromPlayers = bShopRequiresMoneyToBuyFromPlayers;
	SaveData.LightweightItems.Reset();
	for (const FNI_LightweightItemEntry& Entry : LightweightItems)
	{
		if (Entry.ItemTag.IsValid() && Entry.Count > 0)
		{
			SaveData.LightweightItems.Add(Entry.ItemTag, Entry.Count);
		}
	}

	for (const FNI_InventoryEntry& Entry : InventoryList.GetEntries())
	{
		UNI_InventoryItem* Item = Entry.Item;
		if (!IsValid(Item) || Item->GetTotalStackCount() <= 0) continue;

		if (HasInventoryAuthority())
		{
			const_cast<UNI_InventoryBaseComponent*>(this)->FlushPortableContainersForItem(Item);
		}

		FNI_InventoryItemSaveData ItemData;
		ItemData.ItemManifest = Item->GetItemManifestSnapshotWithStackCount();
		ItemData.ItemTag = ItemData.ItemManifest.GetItemTypeTag();
		ItemData.ItemDefinition = ItemData.ItemManifest.GetItemDefinition();
		ItemData.SlotIndex = Item->GetSlotIndex();
		ItemData.StackCount = Item->GetTotalStackCount();
		if (ItemData.ItemDefinition.IsNull())
		{
			if (UNI_ItemDefinition* Definition = UNI_ItemRegistrySubsystem::FindDefinition(this, ItemData.ItemTag))
			{
				ItemData.ItemDefinition = Definition;
			}
		}

		SaveData.Items.Add(MoveTemp(ItemData));
	}

	SaveData.ServerRevision = ServerRevision;
	SaveData.LostAndFoundItems = LostAndFoundItems;
	SaveData.bAllowFreePurchase = bAllowFreePurchase;
	SaveData.bAllowZeroPriceSale = bAllowZeroPriceSale;
	SaveData.ContainerAllowedItemTags = ContainerAllowedItemTags;
	SaveData.ContainerBlockedItemTags = ContainerBlockedItemTags;
	SaveData.SlotFilterRules = SlotFilterRules;
	SaveData.ItemAdmissionFilter = ItemAdmissionFilter;
	SaveData.ContainerItemInstanceId = ContainerItemInstanceId;
	SaveData.bAllowNestedContainers = bAllowNestedContainers;

	AActor* EquipmentTargetActor = nullptr;
	if (INI_EquipmentProviderInterface* EquipmentProvider = ResolveEquipmentProvider(EquipmentTargetActor))
	{
		if (IsValid(EquipmentTargetActor))
		{
			TArray<FGameplayTag> SupportedSlots;
			EquipmentProvider->GetSupportedEquipmentSlots(EquipmentTargetActor, SupportedSlots);
			for (const FGameplayTag& SlotTag : SupportedSlots)
			{
				FNI_ItemManifest EquippedManifest;
				if (EquipmentProvider->GetEquippedItemManifest(EquipmentTargetActor, SlotTag, EquippedManifest) &&
					EquippedManifest.GetItemTypeTag().IsValid())
				{
					FNI_InventoryItemSaveData ItemData;
					ItemData.ItemManifest = EquippedManifest;
					ItemData.ItemTag = EquippedManifest.GetItemTypeTag();
					ItemData.ItemDefinition = EquippedManifest.GetItemDefinition();
					ItemData.SlotIndex = INDEX_NONE;
					ItemData.StackCount = 1;
					if (ItemData.ItemDefinition.IsNull())
					{
						if (UNI_ItemDefinition* Definition = UNI_ItemRegistrySubsystem::FindDefinition(this, ItemData.ItemTag))
						{
							ItemData.ItemDefinition = Definition;
						}
					}
					SaveData.EquippedItems.Add(SlotTag, MoveTemp(ItemData));
				}
			}
		}
	}

	return SaveData;
}

bool UNI_InventoryBaseComponent::ApplyInventorySaveData(
	const FNI_InventorySaveData& SaveData)
{
	if (!HasInventoryAuthority()) return false;

	FScopedRevisionBatcher Batcher(this);

	if (PersistentInventoryId.IsNone() && SaveData.bUsesExplicitInventoryId && !SaveData.InventoryId.IsNone())
	{
		PersistentInventoryId = SaveData.InventoryId;
		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, PersistentInventoryId, this);
	}

	CloseActivePortableContainer(false);
	FlushAndCloseAllPortableContainerObservers(false);

	if (ActiveInteractionTargetActor)
	{
		EndInventoryInteraction();
	}
	else if (ActiveInteractorActor)
	{
		EndExclusiveInteraction(ActiveInteractorActor);
	}

	const bool bWasSuppressingItemChangeEvents = bSuppressItemChangeEvents;
	bSuppressItemChangeEvents = true;

	// P0-05: 倒序清理旧条目，遇到无效指针直接移除并 MarkArrayDirty，彻底避免死循环
	for (int32 i = InventoryList.Entries.Num() - 1; i >= 0; --i)
	{
		if (UNI_InventoryItem* ExistingItem = InventoryList.Entries[i].Item; IsValid(ExistingItem))
		{
			RemoveInventoryItem(ExistingItem);
		}
		else
		{
			InventoryList.Entries.RemoveAtSwap(i);
			InventoryList.MarkArrayDirty();
		}
	}

	StorageMode = SaveData.StorageMode;
	const int32 OldMoney = Money;
	Money = FMath::Max(0, SaveData.Money);
	if (OldMoney != Money)
	{
		OnMoneyChanged.Broadcast(OldMoney, Money);
	}

	const int32 RequiredSlotCount = ResolveRequiredSlotCount(SaveData);
	MaxSlotCount = FMath::Max(MaxSlotCount, RequiredSlotCount);
	InventorySlotCount = ClampInventorySlotCount(RequiredSlotCount);
	InitialSlotCount = InventorySlotCount;
	MaxHotbarSlotCount = FMath::Clamp(FMath::Max(MaxHotbarSlotCount, SaveData.HotbarSlotCount), 1, 9);
	HotbarSlotCount = ClampHotbarSlotCount(SaveData.HotbarSlotCount);
	InitialHotbarSlotCount = HotbarSlotCount;
	SelectedHotbarIndex = FMath::Clamp(SaveData.SelectedHotbarIndex, 0, FMath::Max(0, HotbarSlotCount - 1));

	bAllowExternalInteraction = SaveData.bAllowExternalInteraction;
	bAllowPlayerInteraction = SaveData.bAllowPlayerInteraction;
	bAllowNpcInteraction = SaveData.bAllowNpcInteraction;
	bAllowActorInteraction = SaveData.bAllowActorInteraction;
	bEnableInteractionLockTimeout = SaveData.bEnableInteractionLockTimeout;
	InteractionLockTimeoutSeconds = FMath::Max(1.0f, SaveData.InteractionLockTimeoutSeconds);
	bIsShopInventory = SaveData.bIsShopInventory;
	bShopCanSellToPlayers = SaveData.bShopCanSellToPlayers;
	bShopCanBuyFromPlayers = SaveData.bShopCanBuyFromPlayers;
	bShopHasInfiniteStock = SaveData.bShopHasInfiniteStock;
	bShopStoresPurchasedItems = SaveData.bShopStoresPurchasedItems;
	bShopRequiresMoneyToBuyFromPlayers = SaveData.bShopRequiresMoneyToBuyFromPlayers;

	bAllowFreePurchase = SaveData.bAllowFreePurchase;
	bAllowZeroPriceSale = SaveData.bAllowZeroPriceSale;
	ContainerAllowedItemTags = SaveData.ContainerAllowedItemTags;
	ContainerBlockedItemTags = SaveData.ContainerBlockedItemTags;
	SlotFilterRules = SaveData.SlotFilterRules;
	ItemAdmissionFilter = SaveData.ItemAdmissionFilter;
	ContainerItemInstanceId = SaveData.ContainerItemInstanceId;
	bAllowNestedContainers = SaveData.bAllowNestedContainers;

	const bool bEnableLostAndFound = UNI_DeveloperSettings::GetActiveConfig().NetworkAndPersistence.bEnableLostAndFoundRecovery;
	LostAndFoundItems = bEnableLostAndFound ? SaveData.LostAndFoundItems : TArray<FNI_LostAndFoundEntry>();

	// P1-12: 保持 ServerRevision 严格单调递增，禁止读旧档导致版本号倒退卡死客户端预测对账
	ServerRevision = FMath::Max(ServerRevision, SaveData.ServerRevision);

	LightweightItems.Reset();
	for (const TPair<FGameplayTag, int32>& Pair : SaveData.LightweightItems)
	{
		if (Pair.Key.IsValid() && Pair.Value > 0)
		{
			LightweightItems.Emplace(Pair.Key, Pair.Value);
		}
	}

	RebuildSlotAndInstanceIndex();

	bool bAppliedAllItems = true;
	if (StorageMode == ENI_InventoryStorageMode::Itemized)
	{
		TArray<FNI_InventoryItemSaveData> SavedItems = SaveData.Items;
		SavedItems.Sort(
			[](const FNI_InventoryItemSaveData& A, const FNI_InventoryItemSaveData& B)
			{
				return A.SlotIndex < B.SlotIndex;
			});

		for (const FNI_InventoryItemSaveData& SavedItem : SavedItems)
		{
			if (!SavedItem.IsValid())
			{
				bAppliedAllItems = false;
				continue;
			}

			if (!IsSlotIndexActive(SavedItem.SlotIndex) || IsValid(GetItemAtSlot(SavedItem.SlotIndex)))
			{
				bAppliedAllItems = false;
				if (bEnableLostAndFound)
				{
					FNI_LostAndFoundEntry LostEntry;
					LostEntry.OriginalTag = SavedItem.ItemTag;
					LostEntry.SavedSlotIndex = SavedItem.SlotIndex;
					LostEntry.StackCount = SavedItem.StackCount;
					LostEntry.RawManifestSnapshot = SavedItem.ItemManifest;
					LostEntry.FailureReasonTag = NI::LostAndFound::Reason::SlotOverflow.GetTag();
					LostEntry.LostTimestamp = FDateTime::UtcNow();
					LostAndFoundItems.Add(LostEntry);
				}
				UE_LOG(LogTemp, Warning, TEXT("[NI LostAndFound] Saved item with tag %s at slot %d encountered slot collision or out-of-bounds, logged to LostAndFound"),
					*SavedItem.ItemTag.ToString(), SavedItem.SlotIndex);
				continue;
			}

			FNI_ItemManifest Manifest = UNI_InventoryBaseComponent::ResolveManifestForSavedItem(this, SavedItem);
			if (!Manifest.GetItemTypeTag().IsValid())
			{
				bAppliedAllItems = false;
				if (bEnableLostAndFound)
				{
					FNI_LostAndFoundEntry LostEntry;
					LostEntry.OriginalTag = SavedItem.ItemTag;
					LostEntry.SavedSlotIndex = SavedItem.SlotIndex;
					LostEntry.StackCount = SavedItem.StackCount;
					LostEntry.RawManifestSnapshot = SavedItem.ItemManifest;
					LostEntry.FailureReasonTag = NI::LostAndFound::Reason::MissingDefinition.GetTag();
					LostEntry.LostTimestamp = FDateTime::UtcNow();
					LostAndFoundItems.Add(LostEntry);
				}
				UE_LOG(LogTemp, Warning, TEXT("[NI LostAndFound] Saved item with tag %s at slot %d lacked valid manifest, logged to LostAndFound"),
					*SavedItem.ItemTag.ToString(), SavedItem.SlotIndex);
				continue;
			}

			if (!CreateItemCopyAtSlot(Manifest, FMath::Max(1, SavedItem.StackCount), SavedItem.SlotIndex))
			{
				bAppliedAllItems = false;
				if (bEnableLostAndFound)
				{
					FNI_LostAndFoundEntry LostEntry;
					LostEntry.OriginalTag = SavedItem.ItemTag;
					LostEntry.SavedSlotIndex = SavedItem.SlotIndex;
					LostEntry.StackCount = SavedItem.StackCount;
					LostEntry.RawManifestSnapshot = SavedItem.ItemManifest;
					LostEntry.FailureReasonTag = NI::LostAndFound::Reason::SlotOverflow.GetTag();
					LostEntry.LostTimestamp = FDateTime::UtcNow();
					LostAndFoundItems.Add(LostEntry);
				}
				UE_LOG(LogTemp, Warning, TEXT("[NI LostAndFound] Failed to create item copy for tag %s at slot %d, logged to LostAndFound"),
					*SavedItem.ItemTag.ToString(), SavedItem.SlotIndex);
			}
		}
	}

	// P1-12: 恢复已装备物品前先卸下所有当前已占用装备槽，杜绝读档装备复制
	AActor* EquipmentTargetActor = nullptr;
	if (INI_EquipmentProviderInterface* EquipmentProvider = ResolveEquipmentProvider(EquipmentTargetActor))
	{
		if (IsValid(EquipmentTargetActor))
		{
			TArray<FGameplayTag> CurrentlyEquippedSlots;
			EquipmentProvider->GetAllEquippedSlots(EquipmentTargetActor, CurrentlyEquippedSlots);
			for (const FGameplayTag& ExistingSlotTag : CurrentlyEquippedSlots)
			{
				FNI_ItemManifest ExistingManifest;
				if (EquipmentProvider->GetEquippedItemManifest(EquipmentTargetActor, ExistingSlotTag, ExistingManifest) &&
					ExistingManifest.GetItemTypeTag().IsValid())
				{
					EquipmentProvider->UnequipItem(EquipmentTargetActor, ExistingSlotTag);
				}
			}

			for (const TPair<FGameplayTag, FNI_InventoryItemSaveData>& Pair : SaveData.EquippedItems)
			{
				const FGameplayTag& SlotTag = Pair.Key;
				const FNI_InventoryItemSaveData& SavedItem = Pair.Value;
				if (!SavedItem.IsValid() && !SavedItem.ItemTag.IsValid() && !SavedItem.ItemManifest.GetItemTypeTag().IsValid()) continue;

				FNI_ItemManifest Manifest = UNI_InventoryBaseComponent::ResolveManifestForSavedItem(this, SavedItem);
				if (Manifest.GetItemTypeTag().IsValid())
				{
					EquipmentProvider->EquipItem(EquipmentTargetActor, SlotTag, Manifest);
				}
			}
		}
	}

	// 标记 PushModel 脏位
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, StorageMode, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, Money, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, MaxSlotCount, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, InventorySlotCount, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, MaxHotbarSlotCount, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, HotbarSlotCount, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, SelectedHotbarIndex, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bAllowExternalInteraction, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bIsShopInventory, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bShopCanSellToPlayers, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bShopCanBuyFromPlayers, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bShopHasInfiniteStock, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bShopStoresPurchasedItems, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bShopRequiresMoneyToBuyFromPlayers, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bAllowFreePurchase, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bAllowZeroPriceSale, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ContainerAllowedItemTags, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ContainerBlockedItemTags, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, SlotFilterRules, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ItemAdmissionFilter, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ContainerItemInstanceId, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, bAllowNestedContainers, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, LostAndFoundItems, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, LightweightItems, this);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, ServerRevision, this);

	bSuppressItemChangeEvents = bWasSuppressingItemChangeEvents;

	RebuildItemCountCache();
	BroadcastHotbarSlotCountChanged();
	BroadcastSelectedHotbarItemChanged();
	BroadcastInventorySlotCountChanged();
	BroadcastInventoryViewChanged();
	UpdateReplicatedSubObjectsCondition();
	IncrementServerRevision();
	Batcher.Commit();
	ForceInventoryReplicationUpdate(this);
	return bAppliedAllItems;
}

bool UNI_InventoryBaseComponent::TryClaimLostAndFoundEntry(int32 Index)
{
	if (!UNI_DeveloperSettings::GetActiveConfig().NetworkAndPersistence.bEnableLostAndFoundRecovery) return false;
	if (!HasInventoryAuthority()) return false;
	if (!LostAndFoundItems.IsValidIndex(Index)) return false;

	const FNI_LostAndFoundEntry& Entry = LostAndFoundItems[Index];
	FNI_InventoryItemSaveData SavedItem;
	SavedItem.ItemTag = Entry.OriginalTag;
	SavedItem.ItemManifest = Entry.RawManifestSnapshot;
	SavedItem.StackCount = Entry.StackCount;
	SavedItem.SlotIndex = Entry.SavedSlotIndex;

	FNI_ItemManifest Manifest = UNI_InventoryBaseComponent::ResolveManifestForSavedItem(this, SavedItem);
	if (!Manifest.GetItemTypeTag().IsValid()) return false;
	if (FNI_StackableFragment* Stackable = Manifest.GetMutableFragment<FNI_StackableFragment>())
	{
		Stackable->SetStackCount(FMath::Max(1, Entry.StackCount));
	}

	const FNI_InventoryOperationResult Result = TryAddItemManifestAtomic(Manifest);
	if (!Result.bSuccess) return false;

	LostAndFoundItems.RemoveAt(Index);
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, LostAndFoundItems, this);
	IncrementServerRevision();
	return true;
}
