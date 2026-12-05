// Copyright @Xilan

#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_InventoryBaseComponentInternal.h"
#include "Algo/StableSort.h"
#include "Components/NI_ItemComponent.h"
#include "Data/NI_InventoryItem.h"
#include "Data/NI_ItemDefinition.h"
#include "Engine/World.h"
#include "Net/Core/PushModel/PushModel.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Subsystems/NI_PickupPersistenceSubsystem.h"
#include "Types/NI_GameplayTags.h"
#include "Types/NI_ItemFragment.h"
#include "Types/NI_ItemManifest.h"

using namespace NI_InventoryInternal;

void UNI_InventoryBaseComponent::SetStorageMode(
	ENI_InventoryStorageMode NewStorageMode)
{
	if (!HasInventoryAuthority()) return;
	if (StorageMode == NewStorageMode) return;

	FScopedRevisionBatcher Batcher(this);
	const bool bPrevSuppress = bSuppressItemChangeEvents;
	bSuppressItemChangeEvents = true;

	if (StorageMode == ENI_InventoryStorageMode::Itemized &&
		NewStorageMode == ENI_InventoryStorageMode::Lightweight)
	{
		FlushAndCloseAllPortableContainerObservers(true);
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
	}
	else if (StorageMode == ENI_InventoryStorageMode::Lightweight &&
		NewStorageMode == ENI_InventoryStorageMode::Itemized)
	{
		if (!LightweightItems.IsEmpty())
		{
			LightweightItems.Reset();
			MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, LightweightItems, this);
		}
	}

	StorageMode = NewStorageMode;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, StorageMode, this);
	bSuppressItemChangeEvents = bPrevSuppress;

	RebuildItemCountCache();
	IncrementServerRevision();
	Batcher.Commit();
	BroadcastSelectedHotbarItemChanged();
	BroadcastInventoryViewChanged();
	ForceInventoryReplicationUpdate(this);
}

FNI_InventoryOperationResult UNI_InventoryBaseComponent::TryAddItem(UNI_ItemComponent* ItemComponent)
{
	if (!IsValid(ItemComponent)) return MakeOperationResult(FGameplayTag::EmptyTag, 0, 0, ENI_InventoryOperationFailureReason::InvalidTarget);

	FNI_ItemManifest Manifest = ItemComponent->GetItemManifest();
	const FGameplayTag ItemType = Manifest.GetItemTypeTag();
	const FNI_StackableFragment* StackableFragment = Manifest.GetFragment<FNI_StackableFragment>();
	const int32 MaxStackSize = StackableFragment ? StackableFragment->GetMaxStackSize() : 1;
	const int32 InputStackCount = StackableFragment ? StackableFragment->GetStackCount() : 1;
	if (!HasInventoryAuthority()) return MakeOperationResult(ItemType, InputStackCount, 0, ENI_InventoryOperationFailureReason::NoAuthority);

	if (HasPerInstanceItemState(Manifest))
	{
		if (StorageMode != ENI_InventoryStorageMode::Itemized) return MakeOperationResult(ItemType, InputStackCount, 0, ENI_InventoryOperationFailureReason::StatefulItemRequiresItemized);
		if (!HasValidPerInstanceMaxStack(Manifest, MaxStackSize)) return MakeOperationResult(ItemType, InputStackCount, 0, ENI_InventoryOperationFailureReason::StatefulItemMustBeSingleInstance);
	}

	if (StorageMode == ENI_InventoryStorageMode::Lightweight)
	{
		const FNI_InventoryOperationResult LightResult = AddLightweightItem(ItemType, InputStackCount);
		if (LightResult.RemainingQuantity <= 0 && LightResult.ChangedQuantity > 0)
		{
			ItemComponent->Pickup();
		}
		else if (LightResult.ChangedQuantity > 0)
		{
			if (AActor* ItemOwner = ItemComponent->GetOwner())
			{
				if (UWorld* World = ItemOwner->GetWorld())
				{
					if (UNI_PickupPersistenceSubsystem* PickupPersistence = World->GetSubsystem<UNI_PickupPersistenceSubsystem>())
					{
						PickupPersistence->RecordPartialPickup(ItemOwner, LightResult.RemainingQuantity);
					}
				}
			}
			ItemComponent->SetPickupQuantity(LightResult.RemainingQuantity);
		}
		return LightResult;
	}

	FNI_InventoryOperationResult Result = AddItemizedManifest(Manifest, InputStackCount, MaxStackSize);
	if (Result.RemainingQuantity <= 0)
	{
		ItemComponent->Pickup();
		return Result;
	}

	if (Result.ChangedQuantity > 0)
	{
		if (AActor* ItemOwner = ItemComponent->GetOwner())
		{
			if (UWorld* World = ItemOwner->GetWorld())
			{
				if (UNI_PickupPersistenceSubsystem* PickupPersistence = World->GetSubsystem<UNI_PickupPersistenceSubsystem>())
				{
					PickupPersistence->RecordPartialPickup(ItemOwner, Result.RemainingQuantity);
				}
			}
		}
	}

	if (StackableFragment)
	{
		if (FNI_StackableFragment* MutableStackable = Manifest.GetMutableFragment<FNI_StackableFragment>())
		{
			MutableStackable->SetStackCount(Result.RemainingQuantity);
			ItemComponent->InitItemManifest(MoveTemp(Manifest));
			ItemComponent->SetPickupQuantity(Result.RemainingQuantity);
		}
	}

	if (Result.FailureReason == ENI_InventoryOperationFailureReason::NoRoom)
	{
		NotifyNoRoom();
	}

	return Result;
}

FNI_InventoryOperationResult UNI_InventoryBaseComponent::TryAddItemManifestAtomic(
	const FNI_ItemManifest& Manifest)
{
	const FGameplayTag ItemType = Manifest.GetItemTypeTag();
	const FNI_StackableFragment* Stackable = Manifest.GetFragment<FNI_StackableFragment>();
	const int32 Quantity = Stackable ? Stackable->GetStackCount() : 1;
	const int32 SafeMaxStackSize = FMath::Max(1, Stackable ? Stackable->GetMaxStackSize() : 1);

	if (!HasInventoryAuthority()) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::NoAuthority);
	if (!ItemType.IsValid()) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidTag);
	if (Quantity <= 0) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidQuantity);
	if (WouldViolateContainerCycle(Manifest)) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidTarget);
	if (!bAllowNestedContainers && (Manifest.GetItemTypeTag().MatchesTag(GameItems::Container.GetTag()) || Manifest.GetFragment<FNI_ContainerFragment>() != nullptr)) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidTarget);
	if (!CanAcceptManifestAsItem(Manifest)) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::FilterRejected);

	if (HasPerInstanceItemState(Manifest))
	{
		if (StorageMode != ENI_InventoryStorageMode::Itemized) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::StatefulItemRequiresItemized);
		if (!IsValidSingleInstanceState(Manifest, Quantity, SafeMaxStackSize)) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::StatefulItemMustBeSingleInstance);
	}

	if (StorageMode == ENI_InventoryStorageMode::Lightweight) return AddLightweightItem(ItemType, Quantity);

	TArray<TPair<UNI_InventoryItem*, int32>> PendingStackIncreases;
	int32 Remaining = Quantity;
	if (SafeMaxStackSize > 1)
	{
		for (const FNI_InventoryEntry& Entry : InventoryList.GetEntries())
		{
			UNI_InventoryItem* ExistingItem = Entry.Item;
			if (!IsValid(ExistingItem) ||
				!ExistingItem->GetItemManifest().IsStackCompatibleWith(Manifest) ||
				!CanSlotAcceptManifestAssumingContainerAccepted(ExistingItem->GetSlotIndex(), Manifest))
			{
				continue;
			}

			const int32 Room = FMath::Max(0, SafeMaxStackSize - ExistingItem->GetTotalStackCount());
			const int32 ToAdd = FMath::Min(Room, Remaining);
			if (ToAdd <= 0) continue;

			PendingStackIncreases.Emplace(ExistingItem, ToAdd);
			Remaining -= ToAdd;
			if (Remaining <= 0) break;
		}
	}

	TArray<int32> EmptySlots;
	if (Remaining > 0)
	{
		for (int32 SlotIndex = 0; SlotIndex < GetInventorySlotCount(); ++SlotIndex)
		{
			if (IsSlotIndexActive(SlotIndex) && !IsValid(GetItemAtSlot(SlotIndex)) &&
				CanSlotAcceptManifestAssumingContainerAccepted(SlotIndex, Manifest))
			{
				EmptySlots.Add(SlotIndex);
			}
		}

		const int32 RequiredNewSlots = FMath::DivideAndRoundUp(Remaining, SafeMaxStackSize);
		if (RequiredNewSlots > EmptySlots.Num()) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::NoRoom);
	}

	TArray<UNI_InventoryItem*> PendingNewItems;
	PendingNewItems.Reserve(EmptySlots.Num());
	for (int32 EmptySlotIndex = 0; Remaining > 0; ++EmptySlotIndex)
	{
		const int32 NewStackCount = FMath::Min(SafeMaxStackSize, Remaining);
		FNI_ItemManifest NewManifest = Manifest;
		if (FNI_StackableFragment* NewStackable = NewManifest.GetMutableFragment<FNI_StackableFragment>())
		{
			NewStackable->SetStackCount(NewStackCount);
		}

		if (EmptySlotIndex > 0 || !NewManifest.GetInstanceId().IsValid() || FindItemByInstanceId(NewManifest.GetInstanceId()))
		{
			NewManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
		}

		UNI_InventoryItem* NewItem = NewManifest.Manifest(this);
		if (!IsValid(NewItem)) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidTarget);

		NewItem->SetTotalStackCount(NewStackCount);
		NewItem->SetSlotIndex(EmptySlots[EmptySlotIndex]);
		PendingNewItems.Add(NewItem);
		Remaining -= NewStackCount;
	}

	if (!bSlotCacheInitialized || SlotToItemCache.Num() != GetInventorySlotCount())
	{
		RebuildSlotAndInstanceIndex();
	}

	FScopedRevisionBatcher Batcher(this);
	bool bTouchedSelectedHotbar = false;
	for (const TPair<UNI_InventoryItem*, int32>& StackIncrease : PendingStackIncreases)
	{
		if (StackIncrease.Key->GetSlotIndex() == SelectedHotbarIndex) bTouchedSelectedHotbar = true;
		SetInventoryItemStackCount(StackIncrease.Key,
			StackIncrease.Key->GetTotalStackCount() + StackIncrease.Value, true);
	}
	for (UNI_InventoryItem* NewItem : PendingNewItems)
	{
		InventoryList.AddEntry(NewItem);
		const int32 NewSlot = NewItem->GetSlotIndex();
		if (SlotToItemCache.IsValidIndex(NewSlot))
		{
			SlotToItemCache[NewSlot] = NewItem;
		}
		if (NewItem->GetItemManifest().GetInstanceId().IsValid())
		{
			InstanceToItemCache.Add(NewItem->GetItemManifest().GetInstanceId(), NewItem);
		}
		CachedStackCountByItem.Add(FObjectKey(NewItem), NewItem->GetTotalStackCount());
		AddToItemCountCache(ItemType, NewItem->GetTotalStackCount());
		BroadcastItemAdded(NewItem);
		if (NewSlot == SelectedHotbarIndex) bTouchedSelectedHotbar = true;
	}

	IncrementServerRevision();
	BroadcastInventoryViewChanged();
	Batcher.Commit();
	if (bTouchedSelectedHotbar && !bSuppressItemChangeEvents) BroadcastSelectedHotbarItemChanged();
	if (UNI_ItemRegistrySubsystem* Subsystem = UNI_ItemRegistrySubsystem::Get(this))
	{
		Subsystem->PreloadPickupActorClasses({ItemType});
	}

	return MakeOperationResult(ItemType, Quantity, Quantity, ENI_InventoryOperationFailureReason::None);
}

int32 UNI_InventoryBaseComponent::GetItemCountByTag(
	FGameplayTag ItemTag, ENI_InventoryTagMatch MatchMode) const
{
	if (!ItemTag.IsValid()) return 0;

	const TMap<FGameplayTag, int32>& SourceCounts = ItemCountCache;
	if (MatchMode == ENI_InventoryTagMatch::Exact)
	{
		if (const int32* FoundCount = SourceCounts.Find(ItemTag)) return *FoundCount;
		return 0;
	}

	int64 TotalCount = 0;
	for (const TPair<FGameplayTag, int32>& Pair : SourceCounts)
	{
		if (MatchesInventoryTag(Pair.Key, ItemTag, MatchMode))
		{
			TotalCount += static_cast<int64>(FMath::Max(0, Pair.Value));
		}
	}
	return static_cast<int32>(FMath::Clamp<int64>(TotalCount, 0, MAX_int32));
}

bool UNI_InventoryBaseComponent::HasItemByTag(
	FGameplayTag ItemTag, int32 Quantity, ENI_InventoryTagMatch MatchMode) const
{
	return GetItemCountByTag(ItemTag, MatchMode) >= FMath::Max(0, Quantity);
}

FNI_InventoryOperationResult UNI_InventoryBaseComponent::TryAddItemByTag(
	FGameplayTag ItemTag, int32 Quantity)
{
	if (!HasInventoryAuthority()) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::NoAuthority);
	if (!ItemTag.IsValid()) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidTag);
	if (Quantity <= 0) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidQuantity);

	if (StorageMode == ENI_InventoryStorageMode::Lightweight)
	{
		if (const UNI_ItemDefinition* LightweightDefinition = UNI_ItemRegistrySubsystem::FindDefinition(this, ItemTag))
		{
			if (HasPerInstanceItemState(LightweightDefinition->BuildManifest(1))) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::StatefulItemRequiresItemized);
		}
		return AddLightweightItem(ItemTag, Quantity);
	}

	const UNI_ItemDefinition* Definition = UNI_ItemRegistrySubsystem::FindDefinition(this, ItemTag);
	if (!IsValid(Definition)) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::DefinitionMissing);

	return AddItemizedManifest(Definition->BuildManifest(Quantity), Quantity, Definition->GetMaxStackSize());
}

bool UNI_InventoryBaseComponent::CanFullyAddItemByTag(
	FGameplayTag ItemTag, int32 Quantity) const
{
	TMap<FGameplayTag, int32> RequestedItems;
	RequestedItems.Add(ItemTag, Quantity);
	return CanFullyAddItemsByTag(RequestedItems);
}

bool UNI_InventoryBaseComponent::CanFullyAddItemsByTag(
	const TMap<FGameplayTag, int32>& ItemQuantities) const
{
	if (!HasInventoryAuthority()) return false;

	if (StorageMode == ENI_InventoryStorageMode::Lightweight)
	{
		for (const TPair<FGameplayTag, int32>& Pair : ItemQuantities)
		{
			if (!Pair.Key.IsValid() || Pair.Value <= 0) return false;
			if (!CanAcceptItemTag(Pair.Key)) return false;
			if (const UNI_ItemDefinition* Definition = UNI_ItemRegistrySubsystem::FindDefinition(this, Pair.Key))
			{
				if (HasPerInstanceItemState(Definition->BuildManifest(1))) return false;
			}
		}
		return true;
	}

	TSet<int32> ClaimedEmptySlots;
	for (const TPair<FGameplayTag, int32>& Pair : ItemQuantities)
	{
		const FGameplayTag ItemTag = Pair.Key;
		int32 RemainingQuantity = Pair.Value;
		if (!ItemTag.IsValid() || RemainingQuantity <= 0) return false;

		const UNI_ItemDefinition* Definition = UNI_ItemRegistrySubsystem::FindDefinition(this, ItemTag);
		int32 SafeMaxStackSize = 999;
		FNI_ItemManifest Manifest;
		if (IsValid(Definition))
		{
			SafeMaxStackSize = Definition->GetMaxStackSize();
			Manifest = Definition->BuildManifest(RemainingQuantity);
			if (!HasValidPerInstanceMaxStack(Manifest, SafeMaxStackSize)) return false;
			if (!CanAcceptManifestAsItem(Manifest)) return false;
		}
		else
		{
			if (!CanAcceptItemTag(ItemTag)) return false;
			Manifest.SetItemTypeTag(ItemTag);
		}

		if (SafeMaxStackSize > 1)
		{
			for (const FNI_InventoryEntry& Entry : InventoryList.GetEntries())
			{
				const UNI_InventoryItem* ExistingItem = Entry.Item;
				if (!IsValid(ExistingItem) ||
					!ExistingItem->GetItemManifest().IsStackCompatibleWith(Manifest) ||
					!CanSlotAcceptManifestAssumingContainerAccepted(ExistingItem->GetSlotIndex(), Manifest))
				{
					continue;
				}

				const int32 ExistingRoom = SafeMaxStackSize - ExistingItem->GetTotalStackCount();
				if (ExistingRoom > 0)
				{
					RemainingQuantity -= FMath::Min(ExistingRoom, RemainingQuantity);
					if (RemainingQuantity <= 0) break;
				}
			}
		}

		if (RemainingQuantity <= 0) continue;

		const int32 RequiredNewSlots = FMath::DivideAndRoundUp(RemainingQuantity, SafeMaxStackSize);
		int32 FoundSlots = 0;
		for (int32 SlotIndex = 0; SlotIndex < GetInventorySlotCount(); ++SlotIndex)
		{
			if (IsSlotIndexActive(SlotIndex) && !IsValid(GetItemAtSlot(SlotIndex)) && !ClaimedEmptySlots.Contains(SlotIndex))
			{
				if (CanSlotAcceptManifestAssumingContainerAccepted(SlotIndex, Manifest))
				{
					ClaimedEmptySlots.Add(SlotIndex);
					++FoundSlots;
					if (FoundSlots >= RequiredNewSlots) break;
				}
			}
		}

		if (FoundSlots < RequiredNewSlots) return false;
	}

	return true;
}

FNI_InventoryOperationResult UNI_InventoryBaseComponent::TryRemoveItemByTag(
	FGameplayTag ItemTag, int32 Quantity, ENI_InventoryTagMatch MatchMode)
{
	if (!HasInventoryAuthority()) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::NoAuthority);
	if (!ItemTag.IsValid()) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidTag);
	if (Quantity <= 0) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidQuantity);
	if (GetItemCountByTag(ItemTag, MatchMode) < Quantity) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::NotEnoughItems);

	int32 RemainingToRemove = Quantity;
	if (StorageMode == ENI_InventoryStorageMode::Lightweight)
	{
		for (int32 EntryIndex = LightweightItems.Num() - 1; EntryIndex >= 0 && RemainingToRemove > 0; --EntryIndex)
		{
			FNI_LightweightItemEntry& Entry = LightweightItems[EntryIndex];
			if (!MatchesInventoryTag(Entry.ItemTag, ItemTag, MatchMode)) continue;

			const int32 Removed = FMath::Min(Entry.Count, RemainingToRemove);
			Entry.Count -= Removed;
			RemainingToRemove -= Removed;
			if (Entry.Count <= 0)
			{
				LightweightItems.RemoveAtSwap(EntryIndex);
			}
		}

		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, LightweightItems, this);
		IncrementServerRevision();
		RebuildItemCountCache();
		BroadcastInventoryViewChanged();
		return MakeOperationResult(ItemTag, Quantity, Quantity, ENI_InventoryOperationFailureReason::None);
	}

	FScopedRevisionBatcher Batcher(this);
	for (int32 Index = InventoryList.GetEntries().Num() - 1; Index >= 0 && RemainingToRemove > 0; --Index)
	{
		if (!InventoryList.GetEntries().IsValidIndex(Index)) continue;
		UNI_InventoryItem* Item = InventoryList.GetEntries()[Index].Item;
		if (!IsValid(Item) || !MatchesInventoryTag(Item->GetItemManifest().GetItemTypeTag(), ItemTag, MatchMode)) continue;

		const int32 Removed = FMath::Min(Item->GetTotalStackCount(), RemainingToRemove);
		const int32 NewStackCount = Item->GetTotalStackCount() - Removed;
		RemainingToRemove -= Removed;

		if (NewStackCount > 0)
		{
			SetInventoryItemStackCount(Item, NewStackCount, true);
		}
		else
		{
			RemoveInventoryItem(Item);
		}
	}

	Batcher.Commit();
	return MakeOperationResult(ItemTag, Quantity, Quantity, ENI_InventoryOperationFailureReason::None);
}

FNI_InventoryOperationResult UNI_InventoryBaseComponent::TryRemoveItemInstanceStack(
	UNI_InventoryItem* Item, int32 Quantity)
{
	const FGameplayTag ItemTag = IsValid(Item) ? Item->GetItemManifest().GetItemTypeTag() : FGameplayTag::EmptyTag;

	if (!HasInventoryAuthority()) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::NoAuthority);
	if (!IsValid(Item) || !ContainsInventoryItem(Item)) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidTarget);
	if (Quantity <= 0) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidQuantity);
	if (Item->GetTotalStackCount() < Quantity) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::NotEnoughItems);

	const int32 NewStackCount = Item->GetTotalStackCount() - Quantity;
	if (NewStackCount > 0)
	{
		SetInventoryItemStackCount(Item, NewStackCount, true);
	}
	else
	{
		RemoveInventoryItem(Item);
	}

	return MakeOperationResult(ItemTag, Quantity, Quantity, ENI_InventoryOperationFailureReason::None);
}

void UNI_InventoryBaseComponent::Server_TryRemoveItemByTag_Implementation(
	FGameplayTag ItemTag, int32 Quantity, ENI_InventoryTagMatch MatchMode)
{
	(void)MatchMode;
	UE_LOG(LogTemp, Warning,
		TEXT("NI_Inventory: rejected direct client item removal request tag=%s quantity=%d on %s."),
		*ItemTag.ToString(), Quantity, *GetNameSafe(this));
}

FNI_InventoryOperationResult UNI_InventoryBaseComponent::AddLightweightItem(
	FGameplayTag ItemTag, int32 Quantity)
{
	if (!ItemTag.IsValid()) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidTag);
	if (Quantity <= 0) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidQuantity);
	if (!CanAcceptItemTag(ItemTag)) return MakeOperationResult(ItemTag, Quantity, 0, ENI_InventoryOperationFailureReason::FilterRejected);

	FNI_LightweightItemEntry* ExistingEntry = LightweightItems.FindByPredicate(
		[&ItemTag](const FNI_LightweightItemEntry& Entry)
		{
			return Entry.ItemTag.MatchesTagExact(ItemTag);
		});
	if (ExistingEntry)
	{
		ExistingEntry->Count = SaturatingAddInt32(ExistingEntry->Count, Quantity);
	}
	else
	{
		LightweightItems.Emplace(ItemTag, Quantity);
	}

	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, LightweightItems, this);
	RebuildItemCountCache();
	BroadcastInventoryViewChanged();
	IncrementServerRevision();
	return MakeOperationResult(ItemTag, Quantity, Quantity, ENI_InventoryOperationFailureReason::None);
}

FNI_InventoryOperationResult UNI_InventoryBaseComponent::AddItemizedManifest(
	const FNI_ItemManifest& Manifest, int32 Quantity, int32 MaxStackSize)
{
	const FGameplayTag ItemType = Manifest.GetItemTypeTag();
	if (!ItemType.IsValid()) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidTag);
	if (Quantity <= 0) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidQuantity);
	if (!HasValidPerInstanceMaxStack(Manifest, FMath::Max(1, MaxStackSize))) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::StatefulItemMustBeSingleInstance);
	if (WouldViolateContainerCycle(Manifest)) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidTarget);
	if (!bAllowNestedContainers && (Manifest.GetItemTypeTag().MatchesTag(GameItems::Container.GetTag()) || Manifest.GetFragment<FNI_ContainerFragment>() != nullptr)) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::InvalidTarget);
	if (!CanAcceptManifestAsItem(Manifest)) return MakeOperationResult(ItemType, Quantity, 0, ENI_InventoryOperationFailureReason::FilterRejected);

	if (!bSlotCacheInitialized || SlotToItemCache.Num() != GetInventorySlotCount())
	{
		RebuildSlotAndInstanceIndex();
	}

	const int32 SafeMaxStackSize = FMath::Max(1, MaxStackSize);
	int32 Remaining = Quantity;
	int32 Changed = 0;
	bool bTouchedSelectedHotbar = false;

	FScopedRevisionBatcher Batcher(this);

	if (SafeMaxStackSize > 1)
	{
		for (const FNI_InventoryEntry& Entry : InventoryList.GetEntries())
		{
			UNI_InventoryItem* ExistingItem = Entry.Item;
			if (!IsValid(ExistingItem) ||
				!ExistingItem->GetItemManifest().IsStackCompatibleWith(Manifest) ||
				!CanSlotAcceptManifestAssumingContainerAccepted(ExistingItem->GetSlotIndex(), Manifest))
			{
				continue;
			}

			const int32 Room = SafeMaxStackSize - ExistingItem->GetTotalStackCount();
			const int32 ToAdd = FMath::Min(Room, Remaining);
			if (ToAdd <= 0) continue;

			SetInventoryItemStackCount(ExistingItem, ExistingItem->GetTotalStackCount() + ToAdd, true);
			if (ExistingItem->GetSlotIndex() == SelectedHotbarIndex) bTouchedSelectedHotbar = true;
			Remaining -= ToAdd;
			Changed += ToAdd;
			if (Remaining <= 0) break;
		}
	}

	while (Remaining > 0)
	{
		const int32 EmptySlotIndex = FindFirstEmptySlotForManifest(Manifest);
		if (EmptySlotIndex == INDEX_NONE) break;

		const int32 NewStackCount = FMath::Min(SafeMaxStackSize, Remaining);
		FNI_ItemManifest NewManifest = Manifest;
		if (FNI_StackableFragment* Stackable = NewManifest.GetMutableFragment<FNI_StackableFragment>())
		{
			Stackable->SetStackCount(NewStackCount);
		}

		if (!NewManifest.GetInstanceId().IsValid() || FindItemByInstanceId(NewManifest.GetInstanceId()))
		{
			NewManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
		}

		UNI_InventoryItem* NewItem = NewManifest.Manifest(this);
		if (!IsValid(NewItem)) break;

		NewItem->SetTotalStackCount(NewStackCount);
		NewItem->SetSlotIndex(EmptySlotIndex);
		InventoryList.AddEntry(NewItem);
		if (SlotToItemCache.IsValidIndex(EmptySlotIndex))
		{
			SlotToItemCache[EmptySlotIndex] = NewItem;
		}
		if (NewItem->GetItemManifest().GetInstanceId().IsValid())
		{
			InstanceToItemCache.Add(NewItem->GetItemManifest().GetInstanceId(), NewItem);
		}
		CachedStackCountByItem.Add(FObjectKey(NewItem), NewStackCount);
		AddToItemCountCache(ItemType, NewStackCount);
		BroadcastItemAdded(NewItem);
		if (EmptySlotIndex == SelectedHotbarIndex) bTouchedSelectedHotbar = true;

		Remaining -= NewStackCount;
		Changed += NewStackCount;
	}

	if (Changed > 0)
	{
		IncrementServerRevision();
		BroadcastInventoryViewChanged();
		Batcher.Commit();
		if (bTouchedSelectedHotbar && !bSuppressItemChangeEvents) BroadcastSelectedHotbarItemChanged();
		if (UNI_ItemRegistrySubsystem* Subsystem = UNI_ItemRegistrySubsystem::Get(this))
		{
			Subsystem->PreloadPickupActorClasses({ItemType});
		}
	}

	return MakeOperationResult(ItemType, Quantity, Changed,
		Remaining > 0 ? ENI_InventoryOperationFailureReason::NoRoom
					  : ENI_InventoryOperationFailureReason::None);
}

FNI_InventoryOperationResult UNI_InventoryBaseComponent::MakeOperationResult(
	FGameplayTag ItemTag, int32 RequestedQuantity, int32 ChangedQuantity,
	ENI_InventoryOperationFailureReason FailureReason) const
{
	FNI_InventoryOperationResult Result;
	Result.ItemTag = ItemTag;
	Result.RequestedQuantity = RequestedQuantity;
	Result.ChangedQuantity = ChangedQuantity;
	Result.RemainingQuantity = FMath::Max(0, RequestedQuantity - ChangedQuantity);
	Result.FailureReason = FailureReason;
	Result.bSuccess = FailureReason == ENI_InventoryOperationFailureReason::None &&
					  Result.RemainingQuantity == 0;
	return Result;
}

bool UNI_InventoryBaseComponent::MatchesInventoryTag(
	const FGameplayTag& CandidateTag, const FGameplayTag& QueryTag,
	ENI_InventoryTagMatch MatchMode) const
{
	if (!CandidateTag.IsValid() || !QueryTag.IsValid()) return false;

	return MatchMode == ENI_InventoryTagMatch::Exact
			   ? CandidateTag.MatchesTagExact(QueryTag)
			   : CandidateTag.MatchesTag(QueryTag);
}

TArray<UNI_InventoryItem*> UNI_InventoryBaseComponent::GetAllInventoryItems() const
{
	return InventoryList.GetAllItems();
}

bool UNI_InventoryBaseComponent::ContainsInventoryItem(const UNI_InventoryItem* Item) const
{
	if (!IsValid(Item)) return false;

	const int32 SlotIndex = Item->GetSlotIndex();
	if (SlotToItemCache.IsValidIndex(SlotIndex) && SlotToItemCache[SlotIndex] == Item) return true;

	for (const FNI_InventoryEntry& Entry : InventoryList.GetEntries())
	{
		if (Entry.Item == Item) return true;
	}
	return false;
}

UNI_InventoryItem* UNI_InventoryBaseComponent::GetItemAtSlot(int32 SlotIndex) const
{
	if (!IsSlotIndexActive(SlotIndex)) return nullptr;

	if (bSlotCacheInitialized && SlotToItemCache.Num() == GetInventorySlotCount()) return IsValid(SlotToItemCache[SlotIndex]) ? SlotToItemCache[SlotIndex].Get() : nullptr;

	if (SlotToItemCache.IsValidIndex(SlotIndex) && IsValid(SlotToItemCache[SlotIndex])) return SlotToItemCache[SlotIndex];

	for (const FNI_InventoryEntry& Entry : InventoryList.GetEntries())
	{
		if (IsValid(Entry.Item) && Entry.Item->GetSlotIndex() == SlotIndex) return Entry.Item;
	}
	return nullptr;
}

int32 UNI_InventoryBaseComponent::GetInventorySlotCount() const
{
	return ClampInventorySlotCount(InventorySlotCount);
}

int32 UNI_InventoryBaseComponent::GetMinInventorySlotCount() const
{
	return FMath::Clamp(MinSlotCount, 1, GetMaxInventorySlotCount());
}

int32 UNI_InventoryBaseComponent::GetMaxInventorySlotCount() const
{
	const int32 GlobalLimit = FMath::Max(1, UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.GlobalMaxSlotCountLimit);
	return FMath::Clamp(MaxSlotCount, 1, GlobalLimit);
}

bool UNI_InventoryBaseComponent::IsInventoryFull() const
{
	if (StorageMode == ENI_InventoryStorageMode::Lightweight) return false;
	return InventoryList.GetEntries().Num() >= GetInventorySlotCount();
}

bool UNI_InventoryBaseComponent::IsSlotIndexActive(int32 SlotIndex) const
{
	return SlotIndex >= 0 && SlotIndex < GetInventorySlotCount();
}

int32 UNI_InventoryBaseComponent::ClampInventorySlotCount(int32 DesiredSlotCount) const
{
	return FMath::Clamp(DesiredSlotCount, GetMinInventorySlotCount(), GetMaxInventorySlotCount());
}

bool UNI_InventoryBaseComponent::SetInventorySlotCount(int32 NewSlotCount)
{
	if (!HasInventoryAuthority()) return false;
	return SetInventorySlotCountInternal(NewSlotCount);
}

void UNI_InventoryBaseComponent::SetMaxInventorySlotCount(int32 NewMaxSlotCount)
{
	if (!HasInventoryAuthority()) return;
	const int32 GlobalLimit = FMath::Max(1, UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.GlobalMaxSlotCountLimit);
	MaxSlotCount = FMath::Clamp(NewMaxSlotCount, FMath::Max(1, MinSlotCount), GlobalLimit);
	InitialSlotCount = FMath::Clamp(InitialSlotCount, FMath::Max(1, MinSlotCount), MaxSlotCount);
	if (InventorySlotCount > MaxSlotCount)
	{
		SetInventorySlotCountInternal(MaxSlotCount);
	}
}

bool UNI_InventoryBaseComponent::AddInventorySlots(int32 Delta)
{
	if (!HasInventoryAuthority()) return false;
	if (Delta == 0) return true;

	return SetInventorySlotCountInternal(SaturatingAddInt32(InventorySlotCount, Delta));
}

bool UNI_InventoryBaseComponent::SetInventorySlotCountInternal(int32 NewSlotCount)
{
	const int32 ClampedSlotCount = ClampInventorySlotCount(NewSlotCount);
	if (ClampedSlotCount < InventoryList.GetEntries().Num()) return false;

	if (InventorySlotCount == ClampedSlotCount)
	{
		BroadcastInventorySlotCountChanged();
		BroadcastInventoryViewChanged();
		return true;
	}

	FScopedRevisionBatcher Batcher(this);

	// 缩容预演（Preflight）：若槽位缩减，检验所有 slot >= ClampedSlotCount 的溢出物品是否都能在前部合法安放
	if (ClampedSlotCount < InventorySlotCount)
	{
		TArray<UNI_InventoryItem*> OverflowItems;
		TSet<int32> OccupiedSlots;
		for (const FNI_InventoryEntry& Entry : InventoryList.GetEntries())
		{
			UNI_InventoryItem* Item = Entry.Item;
			if (!IsValid(Item)) continue;
			if (Item->GetSlotIndex() >= ClampedSlotCount)
			{
				OverflowItems.Add(Item);
			}
			else if (Item->GetSlotIndex() >= 0)
			{
				OccupiedSlots.Add(Item->GetSlotIndex());
			}
		}

		OverflowItems.Sort([](const UNI_InventoryItem& A, const UNI_InventoryItem& B)
		{
			return A.GetSlotIndex() < B.GetSlotIndex();
		});

		TMap<UNI_InventoryItem*, int32> PlannedRelocations;
		for (UNI_InventoryItem* OverflowItem : OverflowItems)
		{
			int32 FoundSlot = INDEX_NONE;
			if (CanAcceptManifestAsItem(OverflowItem->GetItemManifest()))
			{
				for (int32 CandidateSlot = 0; CandidateSlot < ClampedSlotCount; ++CandidateSlot)
				{
					if (!OccupiedSlots.Contains(CandidateSlot) &&
						CanSlotAcceptManifestAssumingContainerAccepted(CandidateSlot, OverflowItem->GetItemManifest()))
					{
						FoundSlot = CandidateSlot;
						break;
					}
				}
			}

			if (FoundSlot == INDEX_NONE) return false;

			OccupiedSlots.Add(FoundSlot);
			PlannedRelocations.Add(OverflowItem, FoundSlot);
		}

		for (const auto& Pair : PlannedRelocations)
		{
			SetInventoryItemSlotIndex(Pair.Key, Pair.Value, false);
		}
	}

	InventorySlotCount = ClampedSlotCount;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, InventorySlotCount, this);
	RebuildSlotAndInstanceIndex();
	CompactItemsIntoActiveSlots();
	IncrementServerRevision();
	Batcher.Commit();
	BroadcastInventorySlotCountChanged();
	BroadcastSelectedHotbarItemChanged();
	BroadcastInventoryViewChanged();
	ForceInventoryReplicationUpdate(this);
	return true;
}

void UNI_InventoryBaseComponent::CompactItemsIntoActiveSlots()
{
	const int32 ActiveLimit = GetInventorySlotCount();
	TArray<UNI_InventoryItem*> OverflowItems;

	for (const FNI_InventoryEntry& Entry : InventoryList.GetEntries())
	{
		UNI_InventoryItem* Item = Entry.Item;
		if (IsValid(Item) && Item->GetSlotIndex() >= ActiveLimit)
		{
			OverflowItems.Add(Item);
		}
	}

	if (OverflowItems.IsEmpty()) return;

	OverflowItems.Sort([](const UNI_InventoryItem& A, const UNI_InventoryItem& B)
	{
		return A.GetSlotIndex() < B.GetSlotIndex();
	});

	for (UNI_InventoryItem* OverflowItem : OverflowItems)
	{
		const int32 NewEmptySlot = FindFirstEmptySlotForManifest(OverflowItem->GetItemManifest());
		if (NewEmptySlot != INDEX_NONE && NewEmptySlot < ActiveLimit)
		{
			SetInventoryItemSlotIndex(OverflowItem, NewEmptySlot, false);
		}
	}

	BroadcastInventoryViewChanged();
}

int32 UNI_InventoryBaseComponent::FindFirstEmptySlot() const
{
	const int32 TotalSlots = GetInventorySlotCount();
	for (int32 SlotIndex = 0; SlotIndex < TotalSlots; ++SlotIndex)
	{
		if (!IsValid(GetItemAtSlot(SlotIndex))) return SlotIndex;
	}
	return INDEX_NONE;
}

UNI_InventoryItem* UNI_InventoryBaseComponent::CreateItemCopyAtSlot(
	const FNI_ItemManifest& Manifest, int32 StackCount, int32 SlotIndex)
{
	const FNI_StackableFragment* Stackable = Manifest.GetFragment<FNI_StackableFragment>();
	const int32 MaxStackSize = FMath::Max(1, Stackable ? Stackable->GetMaxStackSize() : 1);
	if (StackCount < 1 || StackCount > MaxStackSize) return nullptr;
	if (!CanSlotAcceptManifest(SlotIndex, Manifest) || IsValid(GetItemAtSlot(SlotIndex)) || !IsValidSingleInstanceState(Manifest, StackCount, MaxStackSize)) return nullptr;

	FNI_ItemManifest MutableManifest = Manifest;
	if (FNI_StackableFragment* MutableStackable = MutableManifest.GetMutableFragment<FNI_StackableFragment>())
	{
		MutableStackable->SetStackCount(StackCount);
	}

	// 实例 ID 保障：若无 ID 或与当前库存内现有物品发生 ID 碰撞，则分配全新 ID
	if (!MutableManifest.GetInstanceId().IsValid() || FindItemByInstanceId(MutableManifest.GetInstanceId()))
	{
		MutableManifest.SetInstanceId(FNI_ItemInstanceId::GenerateNew());
	}

	UNI_InventoryItem* NewItem = MutableManifest.Manifest(this);
	if (!IsValid(NewItem)) return nullptr;

	if (!bSlotCacheInitialized || SlotToItemCache.Num() != GetInventorySlotCount())
	{
		RebuildSlotAndInstanceIndex();
	}

	NewItem->SetTotalStackCount(StackCount);
	NewItem->SetSlotIndex(SlotIndex);
	InventoryList.AddEntry(NewItem);
	if (SlotToItemCache.IsValidIndex(SlotIndex))
	{
		SlotToItemCache[SlotIndex] = NewItem;
	}
	if (NewItem->GetItemManifest().GetInstanceId().IsValid())
	{
		InstanceToItemCache.Add(NewItem->GetItemManifest().GetInstanceId(), NewItem);
	}
	CachedStackCountByItem.Add(FObjectKey(NewItem), StackCount);
	IncrementServerRevision();
	if (UNI_ItemRegistrySubsystem* Subsystem = UNI_ItemRegistrySubsystem::Get(this))
	{
		Subsystem->PreloadPickupActorClasses({MutableManifest.GetItemTypeTag()});
	}
	AddToItemCountCache(NewItem->GetItemManifest().GetItemTypeTag(), NewItem->GetTotalStackCount());
	BroadcastItemAdded(NewItem);
	BroadcastInventoryViewChanged();
	if (SlotIndex == SelectedHotbarIndex && !bSuppressItemChangeEvents) BroadcastSelectedHotbarItemChanged();
	return NewItem;
}

UNI_InventoryItem* UNI_InventoryBaseComponent::FindItemByInstanceId(
	const FNI_ItemInstanceId& InstanceId) const
{
	if (!InstanceId.IsValid()) return nullptr;
	if (const TObjectPtr<UNI_InventoryItem>* Found = InstanceToItemCache.Find(InstanceId))
	{
		if (IsValid(Found->Get())) return Found->Get();
	}
	for (const FNI_InventoryEntry& Entry : InventoryList.GetEntries())
	{
		UNI_InventoryItem* Item = Entry.Item;
		if (IsValid(Item) && Item->GetItemInstanceId() == InstanceId) return Item;
	}
	return nullptr;
}

int32 UNI_InventoryBaseComponent::FindSlotByInstanceId(
	const FNI_ItemInstanceId& InstanceId) const
{
	const UNI_InventoryItem* Item = FindItemByInstanceId(InstanceId);
	return IsValid(Item) ? Item->GetSlotIndex() : INDEX_NONE;
}

void UNI_InventoryBaseComponent::RemoveInventoryItem(UNI_InventoryItem* Item)
{
	if (!IsValid(Item)) return;

	FlushAndClosePortableContainersForItem(Item);

	const bool bRemovedSelectedHotbarItem = GetSelectedHotbarItem() == Item;
	const int32 OldSlotIndex = Item->GetSlotIndex();
	if (SlotToItemCache.IsValidIndex(OldSlotIndex) && SlotToItemCache[OldSlotIndex] == Item)
	{
		SlotToItemCache[OldSlotIndex] = nullptr;
	}
	const FNI_ItemInstanceId InstanceId = Item->GetItemManifest().GetInstanceId();
	if (InstanceId.IsValid())
	{
		InstanceToItemCache.Remove(InstanceId);
	}
	CachedStackCountByItem.Remove(FObjectKey(Item));

	AddToItemCountCache(Item->GetItemManifest().GetItemTypeTag(), -Item->GetTotalStackCount());
	RemoveRepSubObj(Item);
	InventoryList.RemoveEntry(Item);
	BroadcastItemRemoved(Item);
	BroadcastInventoryViewChanged();
	if (bRemovedSelectedHotbarItem && !bSuppressItemChangeEvents)
	{
		BroadcastSelectedHotbarItemChanged();
	}
	IncrementServerRevision();
}

void UNI_InventoryBaseComponent::RebuildSlotAndInstanceIndex()
{
	SlotToItemCache.Init(nullptr, FMath::Max(0, GetInventorySlotCount()));
	InstanceToItemCache.Reset();
	bSlotCacheInitialized = true;

	for (const FNI_InventoryEntry& Entry : InventoryList.GetEntries())
	{
		UNI_InventoryItem* Item = Entry.Item;
		if (IsValid(Item))
		{
			const int32 SlotIndex = Item->GetSlotIndex();
			if (SlotToItemCache.IsValidIndex(SlotIndex))
			{
				SlotToItemCache[SlotIndex] = Item;
			}
			const FNI_ItemInstanceId InstanceId = Item->GetItemManifest().GetInstanceId();
			if (InstanceId.IsValid())
			{
				InstanceToItemCache.Add(InstanceId, Item);
			}
		}
	}
}

void UNI_InventoryBaseComponent::RebuildItemCountCache()
{
	ItemCountCache.Reset();
	CachedStackCountByItem.Reset();
	RebuildSlotAndInstanceIndex();

	if (StorageMode == ENI_InventoryStorageMode::Lightweight)
	{
		for (const FNI_LightweightItemEntry& Entry : LightweightItems)
		{
			AddToItemCountCache(Entry.ItemTag, Entry.Count);
		}
		return;
	}

	for (const FNI_InventoryEntry& Entry : InventoryList.GetEntries())
	{
		UNI_InventoryItem* Item = Entry.Item;
		if (IsValid(Item))
		{
			const int32 StackCount = Item->GetTotalStackCount();
			CachedStackCountByItem.Add(FObjectKey(Item), StackCount);
			AddToItemCountCache(Item->GetItemManifest().GetItemTypeTag(), StackCount);
		}
	}
}

void UNI_InventoryBaseComponent::AddToItemCountCache(
	const FGameplayTag& ItemTag, int32 Delta)
{
	if (!ItemTag.IsValid() || Delta == 0) return;

	int32& Count = ItemCountCache.FindOrAdd(ItemTag);
	const int64 Updated = static_cast<int64>(Count) + static_cast<int64>(Delta);
	if (Updated <= 0)
	{
		ItemCountCache.Remove(ItemTag);
	}
	else
	{
		Count = static_cast<int32>(FMath::Min<int64>(Updated, MAX_int32));
	}
}

void UNI_InventoryBaseComponent::SetInventoryItemStackCount(
	UNI_InventoryItem* Item, int32 NewCount, bool bBroadcastStackChange)
{
	if (!IsValid(Item)) return;

	const int32 OldCount = Item->GetTotalStackCount();
	const int32 SafeNewCount = FMath::Max(0, NewCount);
	if (OldCount == SafeNewCount) return;

	Item->SetTotalStackCount(SafeNewCount);
	CachedStackCountByItem.Add(FObjectKey(Item), SafeNewCount);
	AddToItemCountCache(Item->GetItemManifest().GetItemTypeTag(), SafeNewCount - OldCount);

	if (bBroadcastStackChange)
	{
		BroadcastStackChanged(Item);
	}
	BroadcastInventoryViewChanged();

	IncrementServerRevision();
}

void UNI_InventoryBaseComponent::SetInventoryItemSlotIndex(
	UNI_InventoryItem* Item, int32 NewSlotIndex, bool bBroadcastViewChange)
{
	if (!IsValid(Item) || Item->GetSlotIndex() == NewSlotIndex) return;

	if (!bSlotCacheInitialized || SlotToItemCache.Num() != GetInventorySlotCount())
	{
		RebuildSlotAndInstanceIndex();
	}

	const int32 OldSlot = Item->GetSlotIndex();
	if (SlotToItemCache.IsValidIndex(OldSlot) && SlotToItemCache[OldSlot] == Item)
	{
		SlotToItemCache[OldSlot] = nullptr;
	}
	if (SlotToItemCache.IsValidIndex(NewSlotIndex))
	{
		SlotToItemCache[NewSlotIndex] = Item;
	}

	Item->SetSlotIndex(NewSlotIndex);
	IncrementServerRevision();
	if (!bSuppressItemChangeEvents && (OldSlot == SelectedHotbarIndex || NewSlotIndex == SelectedHotbarIndex))
	{
		BroadcastSelectedHotbarItemChanged();
	}
	if (bBroadcastViewChange)
	{
		BroadcastInventoryViewChanged();
	}
}

void UNI_InventoryBaseComponent::HandleReplicatedItemManifestChanged(UNI_InventoryItem* Item)
{
	if (!IsValid(Item)) return;

	RebuildItemCountCache();
	BroadcastSelectedHotbarItemChanged();
	BroadcastInventoryViewChanged();
}

void UNI_InventoryBaseComponent::HandleReplicatedItemStackCountChanged(
	UNI_InventoryItem* Item, int32 OldStackCount)
{
	(void)OldStackCount;
	if (!IsValid(Item)) return;

	const FObjectKey ItemKey(Item);
	const int32 CurrentCount = Item->GetTotalStackCount();
	if (int32* LastAccountedCount = CachedStackCountByItem.Find(ItemKey))
	{
		const int32 Delta = CurrentCount - *LastAccountedCount;
		if (Delta != 0)
		{
			AddToItemCountCache(Item->GetItemManifest().GetItemTypeTag(), Delta);
			*LastAccountedCount = CurrentCount;
		}
	}
	else
	{
		RebuildItemCountCache();
	}

	ReconcilePendingPredictions();
	OnStackChange.Broadcast(Item);
	BroadcastInventoryViewChanged();
}

void UNI_InventoryBaseComponent::HandleReplicatedItemSlotChanged(
	UNI_InventoryItem* Item, int32 OldSlotIndex)
{
	if (!IsValid(Item) || OldSlotIndex == Item->GetSlotIndex()) return;

	if (!bSlotCacheInitialized || SlotToItemCache.Num() != GetInventorySlotCount())
	{
		RebuildSlotAndInstanceIndex();
	}
	else
	{
		if (SlotToItemCache.IsValidIndex(OldSlotIndex) && SlotToItemCache[OldSlotIndex] == Item)
		{
			SlotToItemCache[OldSlotIndex] = nullptr;
		}
		const int32 NewSlotIndex = Item->GetSlotIndex();
		if (SlotToItemCache.IsValidIndex(NewSlotIndex))
		{
			SlotToItemCache[NewSlotIndex] = Item;
		}
		else
		{
			RebuildSlotAndInstanceIndex();
		}
	}

	if (OldSlotIndex == SelectedHotbarIndex || Item->GetSlotIndex() == SelectedHotbarIndex)
	{
		BroadcastSelectedHotbarItemChanged();
	}
	ReconcilePendingPredictions();
	BroadcastInventoryViewChanged();
}

void UNI_InventoryBaseComponent::HandleReplicatedInventoryListChanged()
{
	RebuildItemCountCache();
	ReconcilePendingPredictions();
	BroadcastInventoryViewChanged();
	BroadcastSelectedHotbarItemChanged();
}

void UNI_InventoryBaseComponent::ApplyDefaultSeedItems()
{
	if (!HasInventoryAuthority() || DefaultSeedItems.IsEmpty() || !InventoryList.GetEntries().IsEmpty() || !LightweightItems.IsEmpty()) return;

	TArray<FGameplayTag> SeededItemTags;
	for (const FNI_DefaultInventorySeedItem& SeedItem : DefaultSeedItems)
	{
		if (SeedItem.ItemDefinition.IsNull()) continue;
		const UNI_ItemDefinition* Definition = SeedItem.ItemDefinition.LoadSynchronous();
		if (!IsValid(Definition)) continue;

		const FGameplayTag ItemTag = Definition->GetItemTag();
		if (!ItemTag.IsValid()) continue;
		SeededItemTags.AddUnique(ItemTag);

		const int32 DesiredCount = FMath::Max(1, SeedItem.StackCount);
		const int32 SafeMaxStackSize = FMath::Max(1, Definition->GetMaxStackSize());
		if (StorageMode == ENI_InventoryStorageMode::Lightweight)
		{
			AddLightweightItem(ItemTag, DesiredCount);
			continue;
		}

		const FNI_ItemManifest ProbeManifest = Definition->BuildManifest(1);
		if (RequiresSingleInstanceStack(ProbeManifest))
		{
			for (int32 CountIdx = 0; CountIdx < DesiredCount; ++CountIdx)
			{
				const FNI_ItemManifest InstanceManifest = Definition->BuildManifest(1);
				if (CountIdx == 0 && SeedItem.SlotIndex >= 0 && IsSlotIndexActive(SeedItem.SlotIndex) &&
					!IsValid(GetItemAtSlot(SeedItem.SlotIndex)) &&
					CanSlotAcceptManifest(SeedItem.SlotIndex, InstanceManifest))
				{
					CreateItemCopyAtSlot(InstanceManifest, 1, SeedItem.SlotIndex);
					continue;
				}
				AddItemizedManifest(InstanceManifest, 1, 1);
			}
			continue;
		}

		if (SeedItem.SlotIndex >= 0 && IsSlotIndexActive(SeedItem.SlotIndex) &&
			!IsValid(GetItemAtSlot(SeedItem.SlotIndex)))
		{
			const int32 PlacedCount = FMath::Min(DesiredCount, SafeMaxStackSize);
			const FNI_ItemManifest SlotManifest = Definition->BuildManifest(PlacedCount);
			if (CanSlotAcceptManifest(SeedItem.SlotIndex, SlotManifest) &&
				CreateItemCopyAtSlot(SlotManifest, PlacedCount, SeedItem.SlotIndex))
			{
				const int32 Remaining = DesiredCount - PlacedCount;
				if (Remaining > 0)
				{
					AddItemizedManifest(Definition->BuildManifest(Remaining), Remaining, SafeMaxStackSize);
				}
				continue;
			}
		}

		AddItemizedManifest(Definition->BuildManifest(DesiredCount), DesiredCount, SafeMaxStackSize);
	}

	if (!SeededItemTags.IsEmpty())
	{
		if (UNI_ItemRegistrySubsystem* Subsystem = UNI_ItemRegistrySubsystem::Get(this))
		{
			Subsystem->PreloadPickupActorClasses(SeededItemTags);
		}
	}
}

bool UNI_InventoryBaseComponent::PassesContainerTagLists(const FGameplayTag& ItemTag) const
{
	if (!ItemTag.IsValid()) return false;
	if (!UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableSlotAndContainerFiltering) return true;
	if (!ContainerBlockedItemTags.IsEmpty() && ItemTag.MatchesAny(ContainerBlockedItemTags)) return false;
	if (!ContainerAllowedItemTags.IsEmpty() && !ItemTag.MatchesAny(ContainerAllowedItemTags)) return false;
	return true;
}

bool UNI_InventoryBaseComponent::CanAcceptManifestAsItem(
	const FNI_ItemManifest& Manifest) const
{
	if (!Manifest.GetItemTypeTag().IsValid()) return false;

	// 1. 自包含与传递闭环检测：严防将容器物品放入该容器自身或其嵌套子容器中
	if (WouldViolateContainerCycle(Manifest)) return false;

	// 2. 嵌套容器限制：若不允许嵌套容器且物品带有 Container 标签或容器碎片
	if (!bAllowNestedContainers && (Manifest.GetItemTypeTag().MatchesTag(GameItems::Container.GetTag()) || Manifest.GetFragment<FNI_ContainerFragment>() != nullptr)) return false;

	// 3. 容器黑白名单准入过滤
	if (!UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableSlotAndContainerFiltering) return true;
	if (!PassesContainerTagLists(Manifest.GetItemTypeTag())) return false;

	// 4. 高级准入过滤：基于完整 {ItemTypeTag + FragmentTags} 仅执行一次校验
	if (!ItemAdmissionFilter.IsEmpty())
	{
		FGameplayTagContainer ItemTags;
		ItemTags.AddTag(Manifest.GetItemTypeTag());
		for (const TInstancedStruct<FNI_ItemFragment>& Fragment : Manifest.GetFragments())
		{
			if (const FNI_ItemFragment* FragmentPtr = Fragment.GetPtr<FNI_ItemFragment>())
			{
				if (FragmentPtr->GetFragmentTag().IsValid())
				{
					ItemTags.AddTag(FragmentPtr->GetFragmentTag());
				}
			}
		}
		if (!ItemAdmissionFilter.Matches(ItemTags)) return false;
	}

	return true;
}

bool UNI_InventoryBaseComponent::CanAcceptItemTag(
	FGameplayTag ItemTag, ENI_ItemCategory Category) const
{
	(void)Category;
	if (!ItemTag.IsValid()) return false;
	if (!UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableSlotAndContainerFiltering) return true;
	if (!PassesContainerTagLists(ItemTag)) return false;

	if (!ItemAdmissionFilter.IsEmpty())
	{
		FGameplayTagContainer ItemTags;
		ItemTags.AddTag(ItemTag);
		if (!ItemAdmissionFilter.Matches(ItemTags)) return false;
	}
	return true;
}

bool UNI_InventoryBaseComponent::CanSlotAcceptManifestAssumingContainerAccepted(
	int32 SlotIndex, const FNI_ItemManifest& Manifest) const
{
	if (!IsSlotIndexActive(SlotIndex)) return false;
	if (!UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableSlotAndContainerFiltering) return true;

	for (const FNI_SlotFilterRule& Rule : SlotFilterRules)
	{
		if (Rule.AppliesToSlot(SlotIndex) && !Rule.Matches(Manifest.GetItemTypeTag(), Manifest.GetItemCategory())) return false;
	}
	return true;
}

bool UNI_InventoryBaseComponent::CanSlotAcceptManifest(
	int32 SlotIndex, const FNI_ItemManifest& Manifest) const
{
	if (!IsSlotIndexActive(SlotIndex) || !CanAcceptManifestAsItem(Manifest)) return false;
	return CanSlotAcceptManifestAssumingContainerAccepted(SlotIndex, Manifest);
}

bool UNI_InventoryBaseComponent::CanSlotAcceptTag(
	int32 SlotIndex, const FGameplayTag& ItemTag) const
{
	if (!IsSlotIndexActive(SlotIndex) || !ItemTag.IsValid()) return false;

	ENI_ItemCategory ResolvedCategory = ENI_ItemCategory::None;
	if (const UNI_ItemDefinition* Def = UNI_ItemRegistrySubsystem::FindDefinition(this, ItemTag))
	{
		ResolvedCategory = Def->GetItemCategory();
	}

	if (!CanAcceptItemTag(ItemTag, ResolvedCategory)) return false;
	if (!UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableSlotAndContainerFiltering) return true;

	for (const FNI_SlotFilterRule& Rule : SlotFilterRules)
	{
		if (Rule.AppliesToSlot(SlotIndex) && !Rule.Matches(ItemTag, ResolvedCategory)) return false;
	}
	return true;
}

bool UNI_InventoryBaseComponent::CanAcceptDraggedItemAtSlot(
	const UNI_InventoryBaseComponent* DragSourceInventory,
	const UNI_InventoryItem* DraggedItem,
	int32 TargetSlotIndex) const
{
	if (!IsValid(DraggedItem) || !IsSlotIndexActive(TargetSlotIndex)) return false;

	const bool bSourceIsShop = IsValid(DragSourceInventory) && DragSourceInventory->IsShopInventory();
	const bool bTargetIsShop = IsShopInventory();
	if (bSourceIsShop && bTargetIsShop) return false;

	if (bTargetIsShop)
	{
		if (!CanShopBuyFromPlayers() || !IsItemSellableToShop(DraggedItem)) return false;
		if (!DoesShopStorePurchasedItems()) return true;
	}

	const FNI_ItemManifest& DraggedManifest = DraggedItem->GetItemManifest();
	if (!CanSlotAcceptManifest(TargetSlotIndex, DraggedManifest)) return false;

	UNI_InventoryItem* TargetItem = nullptr;
	int32 TargetCount = 0;
	if (!GetEffectiveSlotState(TargetSlotIndex, TargetItem, TargetCount) || !IsValid(TargetItem)) return true;
	if (TargetItem == DraggedItem) return true;

	// 同类可堆叠且目标未满：允许合并
	if (DraggedItem->IsStackable() && TargetItem->IsStackable() && DraggedManifest.IsStackCompatibleWith(TargetItem->GetItemManifest()) && TargetCount < TargetItem->GetMaxStackSize()) return true;

	// 商店不允许直接以物换物 Swap
	if (bSourceIsShop || bTargetIsShop) return false;

	// 目标格已被其他物品占用：校验反向交换合法性
	if (IsValid(DragSourceInventory))
	{
		const int32 SourceSlotIndex = DraggedItem->GetSlotIndex();
		if (DragSourceInventory->IsSlotIndexActive(SourceSlotIndex)) return DragSourceInventory->CanSlotAcceptManifest(SourceSlotIndex, TargetItem->GetItemManifest());
		return DragSourceInventory->CanAcceptManifestAsItem(TargetItem->GetItemManifest());
	}

	return true;
}

bool UNI_InventoryBaseComponent::CanAcceptDraggedManifestAtSlot(
	const UNI_InventoryBaseComponent* DragSourceInventory,
	const FNI_ItemManifest& DraggedManifest,
	int32 TargetSlotIndex) const
{
	(void)DragSourceInventory;
	if (!DraggedManifest.GetItemTypeTag().IsValid() || !IsSlotIndexActive(TargetSlotIndex)) return false;
	if (IsShopInventory()) return false;
	if (!CanSlotAcceptManifest(TargetSlotIndex, DraggedManifest)) return false;

	UNI_InventoryItem* TargetItem = nullptr;
	int32 TargetCount = 0;
	if (!GetEffectiveSlotState(TargetSlotIndex, TargetItem, TargetCount) || !IsValid(TargetItem)) return true;

	// 装备卸下拖入已占用槽位时，若该背包仍有其他可容纳空槽也允许落放（服务端自动回退至首个空槽）
	return FindFirstEmptySlotForManifest(DraggedManifest) != INDEX_NONE;
}

int32 UNI_InventoryBaseComponent::FindFirstEmptySlotForManifest(
	const FNI_ItemManifest& Manifest, int32 SearchStartSlot) const
{
	if (!CanAcceptManifestAsItem(Manifest)) return INDEX_NONE;

	const int32 Total = GetInventorySlotCount();
	if (Total <= 0) return INDEX_NONE;

	const int32 Start = FMath::Clamp(SearchStartSlot, 0, Total - 1);
	for (int32 SlotIndex = Start; SlotIndex < Total; ++SlotIndex)
	{
		if (!IsValid(GetItemAtSlot(SlotIndex)) && CanSlotAcceptManifestAssumingContainerAccepted(SlotIndex, Manifest)) return SlotIndex;
	}
	return INDEX_NONE;
}

void UNI_InventoryBaseComponent::SortInventory(ENI_InventorySortRule SortRule)
{
	RequestSortInventory(this, SortRule, true);
}

bool UNI_InventoryBaseComponent::Server_SortInventory_Validate(ENI_InventorySortRule SortRule)
{
	return static_cast<uint8>(SortRule) <= static_cast<uint8>(ENI_InventorySortRule::ByStackCount);
}

void UNI_InventoryBaseComponent::Server_SortInventory_Implementation(ENI_InventorySortRule SortRule)
{
	if (!ValidatePlayerOwnedServerRpcCaller()) return;
	if (!CheckServerRpcRateLimit(true)) return;

	FNI_InventoryCommand Command;
	Command.CommandId = FNI_InventoryCommandId::GenerateNew(static_cast<int64>(NextClientCommandSequence++));
	Command.CommandType = ENI_InventoryCommandType::Sort;
	Command.SortRule = SortRule;
	Command.bIncludeHotbarInSort = true;
	Command.TargetInventory = this;
	Command.SourceSide = ResolveInteractionSide(this);
	Command.TargetSide = Command.SourceSide;
	Command.SourceInventoryId = GetResolvedInventoryPersistentId();
	Command.TargetInventoryId = GetResolvedInventoryPersistentId();
	Command.ClientViewRevision = ServerRevision;
	ExecuteInventoryCommand(Command);
}

bool UNI_InventoryBaseComponent::RequestSortInventory(
	UNI_InventoryBaseComponent* TargetInventory,
	ENI_InventorySortRule SortRule,
	bool bIncludeHotbar)
{
	if (!UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableInventorySorting) return false;
	UNI_InventoryBaseComponent* Target = TargetInventory ? TargetInventory : this;
	if (!IsValid(Target)) return false;

	const bool bEffectiveIncludeHotbar = (Target != this) ? true : bIncludeHotbar;
	if (HasInventoryAuthority()) return Target->ExecuteSortInventory(SortRule, bEffectiveIncludeHotbar);

	FNI_InventoryCommand Command;
	Command.CommandId = FNI_InventoryCommandId::GenerateNew(static_cast<int64>(NextClientCommandSequence++));
	Command.CommandType = ENI_InventoryCommandType::Sort;
	Command.SortRule = SortRule;
	Command.bIncludeHotbarInSort = bEffectiveIncludeHotbar;
	Command.TargetInventory = Target;
	Command.SourceSide = ResolveInteractionSide(Target);
	Command.TargetSide = Command.SourceSide;
	Command.SourceInventoryId = Target->GetResolvedInventoryPersistentId();
	Command.TargetInventoryId = Target->GetResolvedInventoryPersistentId();
	return SubmitInventoryCommand(Command);
}

bool UNI_InventoryBaseComponent::ExecuteSortInventory(
	ENI_InventorySortRule SortRule, bool bIncludeHotbar)
{
	if (!HasInventoryAuthority()) return false;
	if (!UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableInventorySorting) return false;
	if (IsShopInventory()) return false;

	if (StorageMode == ENI_InventoryStorageMode::Lightweight)
	{
		TMap<FGameplayTag, int32> MergedMap;
		for (const FNI_LightweightItemEntry& Entry : LightweightItems)
		{
			if (Entry.ItemTag.IsValid() && Entry.Count > 0)
			{
				int32& Accumulated = MergedMap.FindOrAdd(Entry.ItemTag);
				Accumulated = SaturatingAddInt32(Accumulated, Entry.Count);
			}
		}
		LightweightItems.Reset();
		for (const auto& Pair : MergedMap)
		{
			LightweightItems.Emplace(Pair.Key, Pair.Value);
		}

		Algo::StableSort(LightweightItems, [SortRule](const FNI_LightweightItemEntry& A, const FNI_LightweightItemEntry& B)
		{
			switch (SortRule)
			{
			case ENI_InventorySortRule::StackCountDesc:
			case ENI_InventorySortRule::ByStackCount:
				if (A.Count != B.Count) return A.Count > B.Count;
				break;

			case ENI_InventorySortRule::TagAlphabetical:
			case ENI_InventorySortRule::ByTag:
			case ENI_InventorySortRule::CategoryThenTag:
			case ENI_InventorySortRule::QualityDescending:
			case ENI_InventorySortRule::Default:
			default:
				break;
			}
			if (A.ItemTag != B.ItemTag) return A.ItemTag.GetTagName().LexicalLess(B.ItemTag.GetTagName());
			return A.Count > B.Count;
		});

		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, LightweightItems, this);
		RebuildItemCountCache();
		IncrementServerRevision();
		ForceInventoryReplicationUpdate(this);
		BroadcastInventoryViewChanged();
		return true;
	}

	if (StorageMode != ENI_InventoryStorageMode::Itemized) return false;

	const int32 TotalSlots = GetInventorySlotCount();
	const int32 SortStartSlot = bIncludeHotbar ? 0 : FMath::Min(GetHotbarSlotCount(), TotalSlots);
	if (TotalSlots <= 0) return false;
	if (SortStartSlot >= TotalSlots && (bIncludeHotbar || SortStartSlot <= 0)) return false;

	FScopedRevisionBatcher Transaction(this);
	const bool bPrevSuppress = bSuppressItemChangeEvents;
	bSuppressItemChangeEvents = true;

	// 阶段 0：若锁定快捷栏（!bIncludeHotbar），先合并快捷栏内部同类堆叠，再从主背包补充进快捷栏未满堆叠
	if (!bIncludeHotbar && SortStartSlot > 0)
	{
		for (int32 EarlierHotbarSlot = 0; EarlierHotbarSlot < SortStartSlot; ++EarlierHotbarSlot)
		{
			UNI_InventoryItem* EarlierItem = GetItemAtSlot(EarlierHotbarSlot);
			if (!IsValid(EarlierItem) || !EarlierItem->IsStackable()) continue;

			int32 Room = EarlierItem->GetMaxStackSize() - EarlierItem->GetTotalStackCount();
			if (Room <= 0) continue;

			for (int32 LaterHotbarSlot = EarlierHotbarSlot + 1; LaterHotbarSlot < SortStartSlot && Room > 0; ++LaterHotbarSlot)
			{
				UNI_InventoryItem* LaterItem = GetItemAtSlot(LaterHotbarSlot);
				if (!IsValid(LaterItem) || !LaterItem->IsStackable()) continue;
				if (!EarlierItem->GetItemManifest().IsStackCompatibleWith(LaterItem->GetItemManifest())) continue;

				const int32 Transfer = FMath::Min(Room, LaterItem->GetTotalStackCount());
				SetInventoryItemStackCount(EarlierItem, EarlierItem->GetTotalStackCount() + Transfer, true);
				Room -= Transfer;

				if (LaterItem->GetTotalStackCount() - Transfer > 0)
				{
					SetInventoryItemStackCount(LaterItem, LaterItem->GetTotalStackCount() - Transfer, true);
				}
				else
				{
					RemoveInventoryItem(LaterItem);
				}
			}
		}

		for (int32 HotbarSlot = 0; HotbarSlot < SortStartSlot; ++HotbarSlot)
		{
			UNI_InventoryItem* HotbarItem = GetItemAtSlot(HotbarSlot);
			if (!IsValid(HotbarItem) || !HotbarItem->IsStackable()) continue;

			int32 Room = HotbarItem->GetMaxStackSize() - HotbarItem->GetTotalStackCount();
			if (Room <= 0) continue;

			for (int32 BagSlot = SortStartSlot; BagSlot < TotalSlots && Room > 0; ++BagSlot)
			{
				UNI_InventoryItem* BagItem = GetItemAtSlot(BagSlot);
				if (!IsValid(BagItem) || !BagItem->IsStackable()) continue;
				if (!HotbarItem->GetItemManifest().IsStackCompatibleWith(BagItem->GetItemManifest())) continue;

				const int32 Transfer = FMath::Min(Room, BagItem->GetTotalStackCount());
				SetInventoryItemStackCount(HotbarItem, HotbarItem->GetTotalStackCount() + Transfer, true);
				Room -= Transfer;

				if (BagItem->GetTotalStackCount() - Transfer > 0)
				{
					SetInventoryItemStackCount(BagItem, BagItem->GetTotalStackCount() - Transfer, true);
				}
				else
				{
					RemoveInventoryItem(BagItem);
				}
			}
		}
	}

	// 阶段 1：收集整理区间 [SortStartSlot, TotalSlots) 内的所有物品，基于 BuildStackCompatibilityKey() 哈希分桶合堆 O(N)
	TArray<UNI_InventoryItem*> ItemsToSort;
	TMap<FNI_StackCompatibilityKey, TArray<UNI_InventoryItem*>> StackBuckets;
	for (int32 SlotIdx = SortStartSlot; SlotIdx < TotalSlots; ++SlotIdx)
	{
		UNI_InventoryItem* Item = GetItemAtSlot(SlotIdx);
		if (!IsValid(Item)) continue;

		if (!Item->IsStackable())
		{
			ItemsToSort.Add(Item);
			continue;
		}

		const FNI_StackCompatibilityKey Key = Item->GetItemManifest().BuildStackCompatibilityKey();
		TArray<UNI_InventoryItem*>& Bucket = StackBuckets.FindOrAdd(Key);

		bool bFullyConsumed = false;
		for (UNI_InventoryItem* Primary : Bucket)
		{
			if (!IsValid(Primary)) continue;
			const int32 MaxStack = Primary->GetMaxStackSize();
			const int32 Room = MaxStack - Primary->GetTotalStackCount();
			if (Room <= 0) continue;
			if (!Primary->GetItemManifest().IsStackCompatibleWith(Item->GetItemManifest())) continue;

			const int32 Transfer = FMath::Min(Room, Item->GetTotalStackCount());
			SetInventoryItemStackCount(Primary, Primary->GetTotalStackCount() + Transfer, true);

			const int32 Remaining = Item->GetTotalStackCount() - Transfer;
			if (Remaining > 0)
			{
				SetInventoryItemStackCount(Item, Remaining, true);
			}
			else
			{
				RemoveInventoryItem(Item);
				bFullyConsumed = true;
				break;
			}
		}

		if (!bFullyConsumed)
		{
			Bucket.Add(Item);
			ItemsToSort.Add(Item);
		}
	}

	// 阶段 2：按严格弱序比较器进行确定性排序（StableSort）
	Algo::StableSort(ItemsToSort, [SortRule](const UNI_InventoryItem* A, const UNI_InventoryItem* B)
	{
		const FNI_ItemManifest& MA = A->GetItemManifest();
		const FNI_ItemManifest& MB = B->GetItemManifest();

		switch (SortRule)
		{
		case ENI_InventorySortRule::StackCountDesc:
		case ENI_InventorySortRule::ByStackCount:
			if (A->GetTotalStackCount() != B->GetTotalStackCount()) return A->GetTotalStackCount() > B->GetTotalStackCount();
			break;

		case ENI_InventorySortRule::TagAlphabetical:
		case ENI_InventorySortRule::ByTag:
			if (MA.GetItemTypeTag() != MB.GetItemTypeTag()) return MA.GetItemTypeTag().GetTagName().LexicalLess(MB.GetItemTypeTag().GetTagName());
			break;

		case ENI_InventorySortRule::QualityDescending:
		{
			auto GetItemPrice = [](const FNI_ItemManifest& M) -> int32
			{
				if (const FNI_PriceFragment* SellPrice = M.GetFragmentByTag<FNI_PriceFragment>(FragmentTags::SellPriceFragment.GetTag())) return SellPrice->GetPrice();
				if (const FNI_PriceFragment* BuyPrice = M.GetFragmentByTag<FNI_PriceFragment>(FragmentTags::BuyPriceFragment.GetTag())) return BuyPrice->GetPrice();
				if (const FNI_PriceFragment* AnyPrice = M.GetFragment<FNI_PriceFragment>()) return AnyPrice->GetPrice();
				return 0;
			};
			const int32 PriceA = GetItemPrice(MA);
			const int32 PriceB = GetItemPrice(MB);
			if (PriceA != PriceB) return PriceA > PriceB;
			break;
		}

		case ENI_InventorySortRule::CategoryThenTag:
		case ENI_InventorySortRule::Default:
		default:
			if (MA.GetItemCategory() != MB.GetItemCategory()) return static_cast<uint8>(MA.GetItemCategory()) < static_cast<uint8>(MB.GetItemCategory());
			break;
		}

		if (MA.GetItemTypeTag() != MB.GetItemTypeTag()) return MA.GetItemTypeTag().GetTagName().LexicalLess(MB.GetItemTypeTag().GetTagName());
		if (A->GetTotalStackCount() != B->GetTotalStackCount()) return A->GetTotalStackCount() > B->GetTotalStackCount();

		const FNI_DurabilityFragment* DurA = MA.GetFragment<FNI_DurabilityFragment>();
		const FNI_DurabilityFragment* DurB = MB.GetFragment<FNI_DurabilityFragment>();
		const int32 QuantizedDurA = DurA ? FMath::RoundToInt(DurA->GetCurrentDurability() * 100.0f) : -1;
		const int32 QuantizedDurB = DurB ? FMath::RoundToInt(DurB->GetCurrentDurability() * 100.0f) : -1;
		if (QuantizedDurA != QuantizedDurB) return QuantizedDurA > QuantizedDurB;

		return MA.GetInstanceId().GetGuid() < MB.GetInstanceId().GetGuid();
	});

	// 阶段 3：严格遵循槽位准入过滤规则重排（增广路二分图匹配，严禁绕过 CanSlotAcceptManifest）
	const bool bFilteringEnabled = UNI_DeveloperSettings::GetActiveConfig().StorageAndOrganization.bEnableSlotAndContainerFiltering;
	const bool bHasSlotRules = bFilteringEnabled && !SlotFilterRules.IsEmpty();

	if (!bHasSlotRules)
	{
		int32 NextSlot = SortStartSlot;
		for (UNI_InventoryItem* Item : ItemsToSort)
		{
			if (!IsValid(Item)) continue;
			if (NextSlot < TotalSlots)
			{
				Item->SetSlotIndex(NextSlot++);
			}
		}
	}
	else
	{
		const int32 NumItems = ItemsToSort.Num();
		const int32 NumSortableSlots = TotalSlots - SortStartSlot;
		TArray<TArray<int32>> EligibleSlotsPerItem;
		EligibleSlotsPerItem.SetNum(NumItems);

		for (int32 ItemIdx = 0; ItemIdx < NumItems; ++ItemIdx)
		{
			UNI_InventoryItem* Item = ItemsToSort[ItemIdx];
			if (!IsValid(Item)) continue;
			const FNI_ItemManifest& Manifest = Item->GetItemManifest();
			if (!CanAcceptManifestAsItem(Manifest)) continue;

			for (int32 LocalSlot = 0; LocalSlot < NumSortableSlots; ++LocalSlot)
			{
				if (CanSlotAcceptManifestAssumingContainerAccepted(SortStartSlot + LocalSlot, Manifest))
				{
					EligibleSlotsPerItem[ItemIdx].Add(LocalSlot);
				}
			}
		}

		TArray<int32> SlotOwnerItem;
		SlotOwnerItem.Init(INDEX_NONE, NumSortableSlots);
		TArray<int32> ItemAssignedLocalSlot;
		ItemAssignedLocalSlot.Init(INDEX_NONE, NumItems);

		TFunction<bool(int32, TArray<bool>&)> TryMatchItem =
			[&](int32 ItemIdx, TArray<bool>& VisitedSlots) -> bool
		{
			for (const int32 LocalSlot : EligibleSlotsPerItem[ItemIdx])
			{
				if (VisitedSlots[LocalSlot]) continue;
				VisitedSlots[LocalSlot] = true;

				const int32 ExistingOwner = SlotOwnerItem[LocalSlot];
				if (ExistingOwner == INDEX_NONE || TryMatchItem(ExistingOwner, VisitedSlots))
				{
					SlotOwnerItem[LocalSlot] = ItemIdx;
					ItemAssignedLocalSlot[ItemIdx] = LocalSlot;
					return true;
				}
			}
			return false;
		};

		TArray<bool> VisitedSlots;
		for (int32 ItemIdx = 0; ItemIdx < NumItems; ++ItemIdx)
		{
			if (EligibleSlotsPerItem[ItemIdx].IsEmpty()) continue;
			VisitedSlots.Init(false, NumSortableSlots);
			TryMatchItem(ItemIdx, VisitedSlots);
		}

		for (int32 ItemIdx = 0; ItemIdx < NumItems; ++ItemIdx)
		{
			UNI_InventoryItem* Item = ItemsToSort[ItemIdx];
			if (!IsValid(Item)) continue;
			if (ItemAssignedLocalSlot[ItemIdx] != INDEX_NONE)
			{
				Item->SetSlotIndex(SortStartSlot + ItemAssignedLocalSlot[ItemIdx]);
			}
		}
	}

	bSuppressItemChangeEvents = bPrevSuppress;

	RebuildItemCountCache();
	BroadcastSelectedHotbarItemChanged();
	BroadcastInventoryViewChanged();
	IncrementServerRevision();
	Transaction.Commit();
	ForceInventoryReplicationUpdate(this);
	return true;
}
