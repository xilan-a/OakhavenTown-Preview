// Copyright @Xilan

#include "Types/NI_InventoryData.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_ItemComponent.h"
#include "Engine/World.h"
#include "Data/NI_InventoryItem.h"
#include "TimerManager.h"

namespace
{
void ScheduleDeferredInventoryRefresh(UNI_InventoryBaseComponent* IC, bool bFallbackImmediateIfNoWorld)
{
	if (!IsValid(IC)) return;

	if (UWorld* World = IC->GetWorld())
	{
		TWeakObjectPtr<UNI_InventoryBaseComponent> WeakInventory(IC);
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateLambda([WeakInventory]()
		{
			if (UNI_InventoryBaseComponent* Inventory = WeakInventory.Get())
			{
				Inventory->HandleReplicatedInventoryListChanged();
			}
		}));
		return;
	}

	if (bFallbackImmediateIfNoWorld)
	{
		IC->HandleReplicatedInventoryListChanged();
	}
}
}

TArray<UNI_InventoryItem*> FNI_InventoryFastArray::GetAllItems() const
{
	// 返回有效条目快照，避免外部依赖空指针元素。
	TArray<UNI_InventoryItem*> Results;
	Results.Reserve(Entries.Num());
	for (const auto& Entry : Entries)
	{
		if (!IsValid(Entry.Item)) continue;

		Results.Add(Entry.Item);
	}
	return Results;
}

void FNI_InventoryFastArray::PreReplicatedRemove(const TArrayView<int32> RemovedIndices, int32 FinalSize)
{
	// 客户端删除同步：广播移除事件，供 UI/音频层解耦响应。
	UNI_InventoryBaseComponent* IC = Cast<UNI_InventoryBaseComponent>(OwnerComponent.Get());
	if (!IsValid(IC)) return;
	for (int32 Index : RemovedIndices)
	{
		if (IsValid(Entries[Index].Item))
		{
			IC->AddToItemCountCache(
				Entries[Index].Item->GetItemManifest().GetItemTypeTag(),
				-Entries[Index].Item->GetTotalStackCount());
			IC->OnItemRemoved.Broadcast(Entries[Index].Item);
		}
	}
	ScheduleDeferredInventoryRefresh(IC, true);
}

void FNI_InventoryFastArray::PostReplicatedAdd(const TArrayView<int32> AddedIndices, int32 FinalSize)
{
	// 客户端新增同步：广播新增事件并刷新整体库存状态。
	UNI_InventoryBaseComponent* IC = Cast<UNI_InventoryBaseComponent>(OwnerComponent.Get());
	if (!IsValid(IC)) return;
	for (int32 Index : AddedIndices)
	{
		if (Entries.IsValidIndex(Index) && IsValid(Entries[Index].Item))
		{
			IC->AddToItemCountCache(
				Entries[Index].Item->GetItemManifest().GetItemTypeTag(),
				Entries[Index].Item->GetTotalStackCount());
			IC->OnItemAdded.Broadcast(Entries[Index].Item);
		}
	}
	IC->HandleReplicatedInventoryListChanged();
	// FastArray 新增回调触发时，Entry.Item 子对象或属性可能尚未完成同帧复制，补一次下一帧全量刷新。
	ScheduleDeferredInventoryRefresh(IC, false);
}

void FNI_InventoryFastArray::PostReplicatedChange(
	const TArrayView<int32> ChangedIndices, int32 FinalSize)
{
	(void)ChangedIndices;
	(void)FinalSize;

	UNI_InventoryBaseComponent* IC =
		Cast<UNI_InventoryBaseComponent>(OwnerComponent.Get());
	if (!IsValid(IC)) return;

	IC->HandleReplicatedInventoryListChanged();
	// 处理如 APawn 容器延迟下发 Entry.Item 时同帧子对象属性滞后复制的情况，确保下一帧同步更新打开中的 UI。
	ScheduleDeferredInventoryRefresh(IC, false);
}

UNI_InventoryItem* FNI_InventoryFastArray::AddEntry(UNI_InventoryItem* Item)
{
	UActorComponent* Owner = OwnerComponent.Get();
	check(Owner);
	AActor* OwningActor = Owner->GetOwner();
	check(!OwningActor || OwningActor->HasAuthority());
	UNI_InventoryBaseComponent* IC = Cast<UNI_InventoryBaseComponent>(Owner);

	FNI_InventoryEntry& NewEntry = Entries.AddDefaulted_GetRef();
	NewEntry.Item = Item;

	if (IsValid(IC))
	{
		IC->AddRepSubObj(Item);
	}

	MarkItemDirty(NewEntry);
	return Item;
}

void FNI_InventoryFastArray::RemoveEntry(UNI_InventoryItem* Item)
{
	UNI_InventoryBaseComponent* IC = Cast<UNI_InventoryBaseComponent>(OwnerComponent.Get());
	for (auto EntryIt = Entries.CreateIterator(); EntryIt; ++EntryIt)
	{
		FNI_InventoryEntry& Entry = *EntryIt;
		if (Entry.Item == Item)
		{
			if (IsValid(IC) && IsValid(Item))
			{
				IC->RemoveRepSubObj(Item);
			}
			EntryIt.RemoveCurrentSwap();
			MarkArrayDirty();
			break;
		}
	}
}

UNI_InventoryItem* FNI_InventoryFastArray::FindFirstItemByType(const FGameplayTag& ItemType) const
{
	auto* FoundItem = Entries.FindByPredicate([ItemType = ItemType](const FNI_InventoryEntry& Entry)
		{
			return IsValid(Entry.Item) && Entry.Item->GetItemManifest().GetItemTypeTag().MatchesTagExact(ItemType);
		});
	return FoundItem ? FoundItem->Item : nullptr;
}
