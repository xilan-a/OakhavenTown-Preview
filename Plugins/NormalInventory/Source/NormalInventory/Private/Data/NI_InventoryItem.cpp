// Copyright @Xilan

#include "Data/NI_InventoryItem.h"
#include "Components/NI_InventoryBaseComponent.h"
#include "Data/NI_ItemDefinition.h"
#include "Subsystems/NI_ItemRegistrySubsystem.h"
#include "Types/NI_GameplayTags.h"
#include "Net/UnrealNetwork.h"
#include "GameFramework/Actor.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
void ScheduleDeferredRefreshIfUnlisted(UNI_InventoryBaseComponent* Inventory, const UNI_InventoryItem* Item)
{
	if (!IsValid(Inventory) || !IsValid(Item) || Inventory->ContainsInventoryItem(Item)) return;

	if (UWorld* World = Inventory->GetWorld())
	{
		TWeakObjectPtr<UNI_InventoryBaseComponent> WeakInventory(Inventory);
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateLambda([WeakInventory]()
		{
			if (UNI_InventoryBaseComponent* ResolvedInventory = WeakInventory.Get())
			{
				ResolvedInventory->HandleReplicatedInventoryListChanged();
			}
		}));
	}
}
}

UNI_InventoryItem::UNI_InventoryItem()
{
	ItemManifest = FInstancedStruct::Make<FNI_ItemManifest>();
}

void UNI_InventoryItem::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ThisClass, ItemManifest);
	DOREPLIFETIME(ThisClass, TotalStackCount);
	DOREPLIFETIME(ThisClass, SlotIndex);
}

const FNI_ItemManifest& UNI_InventoryItem::GetItemManifest() const
{
	if (const FNI_ItemManifest* ManifestPtr = ItemManifest.GetPtr<FNI_ItemManifest>()) return *ManifestPtr;
	static const FNI_ItemManifest EmptyFallbackManifest;
	return EmptyFallbackManifest;
}

FNI_ItemManifest& UNI_InventoryItem::GetItemManifestMutable()
{
	if (FNI_ItemManifest* ManifestPtr = ItemManifest.GetMutablePtr<FNI_ItemManifest>()) return *ManifestPtr;
	ItemManifest = FInstancedStruct::Make<FNI_ItemManifest>();
	return *ItemManifest.GetMutablePtr<FNI_ItemManifest>();
}

FNI_ItemManifest UNI_InventoryItem::GetItemManifestSnapshotWithStackCount() const
{
	FNI_ItemManifest Snapshot = GetItemManifest();
	const int32 SafeCount = FMath::Max(0, TotalStackCount);
	if (FNI_StackableFragment* Stackable = Snapshot.GetMutableFragmentNoMutationMark<FNI_StackableFragment>())
	{
		Stackable->SetStackCount(SafeCount);
	}
	else if (SafeCount > 1)
	{
		FNI_StackableFragment StackableFragment;
		StackableFragment.SetFragmentTag(FragmentTags::StackableFragment.GetTag());
		StackableFragment.SetMaxStackSize(FMath::Max(GetMaxStackSize(), SafeCount));
		StackableFragment.SetStackCount(SafeCount);
		Snapshot.GetFragmentsMutable().Add(
			TInstancedStruct<FNI_ItemFragment>::Make<FNI_StackableFragment>(StackableFragment));
	}
	return Snapshot;
}

void UNI_InventoryItem::SetItemManifest(const FNI_ItemManifest& Manifest)
{
	ItemManifest = FInstancedStruct::Make<FNI_ItemManifest>(Manifest);
	OnItemManifestChanged.Broadcast(this);
}

void UNI_InventoryItem::OnRep_ItemManifest()
{
	OnItemManifestChanged.Broadcast(this);

	if (UNI_InventoryBaseComponent* Inventory = ResolveOwnerInventory())
	{
		Inventory->HandleReplicatedItemManifestChanged(this);
		ScheduleDeferredRefreshIfUnlisted(Inventory, this);
	}
}

bool UNI_InventoryItem::IsStackable() const
{
	return GetMaxStackSize() > 1;
}

const UNI_ItemDefinition* UNI_InventoryItem::GetItemDefinition() const
{
	const TSoftObjectPtr<UNI_ItemDefinition>& DefPtr = GetItemManifest().GetItemDefinition();
	return DefPtr.IsValid() ? DefPtr.Get() : DefPtr.LoadSynchronous();
}

int32 UNI_InventoryItem::GetMaxStackSize() const
{
	const FNI_ItemManifest& Manifest = GetItemManifest();
	if (Manifest.RequiresSingleInstanceStack()) return 1;
	if (const FNI_StackableFragment* SF = Manifest.GetFragment<FNI_StackableFragment>()) return SF->GetMaxStackSize();
	if (const UNI_ItemDefinition* DirectDefinition = GetItemDefinition()) return DirectDefinition->GetMaxStackSize();

	if (const UNI_ItemDefinition* Definition =
		UNI_ItemRegistrySubsystem::FindDefinition(this, Manifest.GetItemTypeTag()))
	{
		return Definition->GetMaxStackSize();
	}

	return 1;
}

void UNI_InventoryItem::SetTotalStackCount(const int32 Count)
{
	// 仅修改权威标量 TotalStackCount，避免触脏整个 ItemManifest 触发全量网络重传与双 RepNotify 重复记账。
	// 需要携带实时 StackCount 的 Manifest 快照（存档/丢弃/导出）请调用 GetItemManifestSnapshotWithStackCount()。
	TotalStackCount = FMath::Max(0, Count);
}

void UNI_InventoryItem::OnRep_TotalStackCount(int32 OldStackCount)
{
	if (UNI_InventoryBaseComponent* Inventory = ResolveOwnerInventory())
	{
		Inventory->HandleReplicatedItemStackCountChanged(this, OldStackCount);
		ScheduleDeferredRefreshIfUnlisted(Inventory, this);
	}
}

void UNI_InventoryItem::OnRep_SlotIndex(int32 OldSlotIndex)
{
	if (UNI_InventoryBaseComponent* Inventory = ResolveOwnerInventory())
	{
		Inventory->HandleReplicatedItemSlotChanged(this, OldSlotIndex);
		ScheduleDeferredRefreshIfUnlisted(Inventory, this);
	}
}

UNI_InventoryBaseComponent* UNI_InventoryItem::ResolveOwnerInventory() const
{
	// 1) Outer 直接是库存组件（首选：在多库存 Actor 上天然精确定位，不产生歧义）。
	if (UNI_InventoryBaseComponent* InventoryComponent = Cast<UNI_InventoryBaseComponent>(GetOuter())) return InventoryComponent;

	// 2) Outer 是 Actor（兼容旧创建路径）：在该 Actor 上所有 UNI_InventoryBaseComponent 中找出真正包含本 Item 的组件。
	if (AActor* OuterActor = Cast<AActor>(GetOuter()))
	{
		TArray<UNI_InventoryBaseComponent*> Components;
		OuterActor->GetComponents<UNI_InventoryBaseComponent>(Components);
		for (UNI_InventoryBaseComponent* Comp : Components)
		{
			if (IsValid(Comp) && Comp->ContainsInventoryItem(this)) return Comp;
		}

		// 2b) 仅当 Actor 上存在唯一库存组件时允许复制竞态兜底；多库存 Actor 绝不回退到可能错误的自动解析目标。
		if (Components.Num() == 1 && IsValid(Components[0])) return Components[0];
	}

	return nullptr;
}
