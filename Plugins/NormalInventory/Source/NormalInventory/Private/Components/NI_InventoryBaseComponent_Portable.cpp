// Copyright @Xilan

#include "Components/NI_InventoryBaseComponent.h"
#include "Components/NI_InventoryBaseComponentInternal.h"
#include "Actors/NI_PortableContainerActor.h"
#include "Data/NI_InventoryItem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Net/Core/PushModel/PushModel.h"
#include "SaveGame/NI_InventorySaveData.h"
#include "Types/NI_ItemFragment.h"
#include "Types/NI_ItemManifest.h"

using namespace NI_InventoryInternal;

void UNI_InventoryBaseComponent::SetAncestorContainerItemInstanceIds(
	const TArray<FNI_ItemInstanceId>& InAncestorIds)
{
	if (!HasInventoryAuthority()) return;

	AncestorContainerItemInstanceIds = InAncestorIds;
	MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, AncestorContainerItemInstanceIds, this);
	ForceInventoryReplicationUpdate(this);
}

bool UNI_InventoryBaseComponent::DoesManifestContainInstanceId(
	const FNI_ItemManifest& Manifest,
	const FNI_ItemInstanceId& TargetInstanceId,
	int32 Depth) const
{
	if (!TargetInstanceId.IsValid()) return false;
	if (Manifest.GetInstanceId() == TargetInstanceId) return true;

	// P2-10: 超出递归深度阈值采用 Fail-Closed 策略直接拦截，防止深度套娃绕过环路检测
	if (Depth > 16) return true;

	const FNI_ContainerFragment* ContainerFrag = Manifest.GetFragment<FNI_ContainerFragment>();
	if (!ContainerFrag || !ContainerFrag->HasStoredInventory()) return false;

	const FString& Payload = ContainerFrag->GetStoredInventoryPayload();
	if (Payload.IsEmpty()) return false;

	FNI_InventorySaveData NestedData;
	const TCHAR* Buffer = *Payload;
	const TCHAR* ImportResult = FNI_InventorySaveData::StaticStruct()->ImportText(
		Buffer, &NestedData, nullptr, PPF_None, nullptr, FNI_InventorySaveData::StaticStruct()->GetName());
	// P2-10: ImportText 解析失败采用 Fail-Closed 策略拒绝准入
	if (!ImportResult) return true;

	for (const FNI_InventoryItemSaveData& SavedItem : NestedData.Items)
	{
		if (SavedItem.ItemManifest.GetInstanceId() == TargetInstanceId) return true;
		if (DoesManifestContainInstanceId(SavedItem.ItemManifest, TargetInstanceId, Depth + 1)) return true;
	}
	return false;
}

bool UNI_InventoryBaseComponent::WouldViolateContainerCycle(
	const FNI_ItemManifest& Manifest) const
{
	if (ContainerItemInstanceId.IsValid() && DoesManifestContainInstanceId(Manifest, ContainerItemInstanceId, 0)) return true;

	for (const FNI_ItemInstanceId& AncestorId : AncestorContainerItemInstanceIds)
	{
		if (AncestorId.IsValid() && DoesManifestContainInstanceId(Manifest, AncestorId, 0)) return true;
	}
	return false;
}

bool UNI_InventoryBaseComponent::IsPortableContainerObservedByAnother(
	const UNI_InventoryBaseComponent* ViewerInventory,
	const FNI_ItemInstanceId& BagInstanceId) const
{
	if (!BagInstanceId.IsValid()) return false;

	for (const FNI_PortableContainerObserverEntry& Entry : PortableContainerObservers)
	{
		if (!Entry.ViewerControllerInventory.IsValid()) continue;
		if (Entry.BagItemInstanceId == BagInstanceId && Entry.ViewerControllerInventory.Get() != ViewerInventory) return true;
	}
	return false;
}

bool UNI_InventoryBaseComponent::RequestOpenItemContainer(
	UNI_InventoryBaseComponent* SourceInventory,
	const FNI_ItemInstanceId& BagItemInstanceId)
{
	if (!IsValid(SourceInventory) || !BagItemInstanceId.IsValid()) return false;
	// P0-01: 严禁打开商店货架上的便携容器
	if (SourceInventory->IsShopInventory()) return false;

	// P0-02: 仅允许打开属于当前玩家自身的便携容器，杜绝外部共享箱并发打开刷物
	if (SourceInventory != this)
	{
		const APlayerController* MyPC = ResolvePlayerControllerOwner();
		const APlayerController* SourcePC = SourceInventory->ResolvePlayerControllerOwner();
		const bool bCoOwned = (IsValid(GetOwner()) && GetOwner() == SourceInventory->GetOwner()) ||
			(IsValid(MyPC) && MyPC == SourcePC);
		if (!bCoOwned) return false;
	}

	const UNI_InventoryItem* BagItem = SourceInventory->FindItemByInstanceId(BagItemInstanceId);
	if (!IsValid(BagItem)) return false;
	// P0-03: 强制校验便携容器必须为单实例堆叠
	if (BagItem->GetTotalStackCount() != 1 || BagItem->GetMaxStackSize() != 1) return false;
	if (!BagItem->GetItemManifest().GetFragment<FNI_ContainerFragment>()) return false;

	if (HasInventoryAuthority()) return ExecuteOpenItemContainer(SourceInventory, BagItemInstanceId);

	Server_OpenItemContainer(SourceInventory, BagItemInstanceId);
	return true;
}

bool UNI_InventoryBaseComponent::Server_OpenItemContainer_Validate(
	UNI_InventoryBaseComponent* SourceInventory,
	const FNI_ItemInstanceId& BagItemInstanceId)
{
	return BagItemInstanceId.IsValid();
}

void UNI_InventoryBaseComponent::Server_OpenItemContainer_Implementation(
	UNI_InventoryBaseComponent* SourceInventory,
	const FNI_ItemInstanceId& BagItemInstanceId)
{
	if (!ValidatePlayerOwnedServerRpcCaller()) return;
	if (!CheckServerRpcRateLimit(true)) return;
	if (!IsValid(SourceInventory)) return;

	ExecuteOpenItemContainer(SourceInventory, BagItemInstanceId);
}

bool UNI_InventoryBaseComponent::ExecuteOpenItemContainer(
	UNI_InventoryBaseComponent* SourceInventory,
	const FNI_ItemInstanceId& BagItemInstanceId)
{
	if (!HasInventoryAuthority()) return false;
	if (!IsValid(SourceInventory) || !BagItemInstanceId.IsValid()) return false;

	// P0-01: 服务端强拦商店便携容器零元购与货架污染复制漏洞
	if (SourceInventory->IsShopInventory()) return false;

	// P0-02: 服务端强拦打开外部容器中的便携袋（玩家须先将袋子取入自身背包再打开）
	if (SourceInventory != this)
	{
		const APlayerController* MyPC = ResolvePlayerControllerOwner();
		const APlayerController* SourcePC = SourceInventory->ResolvePlayerControllerOwner();
		const bool bCoOwned = (IsValid(GetOwner()) && GetOwner() == SourceInventory->GetOwner()) ||
			(IsValid(MyPC) && MyPC == SourcePC);
		if (!bCoOwned) return false;
	}

	if (!CanAccessInventoryForInteraction(SourceInventory)) return false;

	UNI_InventoryItem* BagItem = SourceInventory->FindItemByInstanceId(BagItemInstanceId);
	if (!IsValid(BagItem)) return false;

	// P0-03: 防御性断言便携容器严格满足单件不可堆叠不变量
	if (BagItem->GetTotalStackCount() != 1 || BagItem->GetMaxStackSize() != 1) return false;

	const FNI_ContainerFragment* ContainerFrag = BagItem->GetItemManifest().GetFragment<FNI_ContainerFragment>();
	if (!ContainerFrag) return false;

	// P0-02: 额外单观察者互斥守卫（纵深防御）
	if (SourceInventory->IsPortableContainerObservedByAnother(this, BagItemInstanceId)) return false;

	// 若当前已打开同一个便携袋，直接返回成功
	if (IsValid(ActivePortableContainerActor) && ActivePortableContainerSourceInventory.Get() == SourceInventory && ActivePortableContainerBagItemId == BagItemInstanceId) return true;

	// 关闭先前的交互或便携袋会话（会先安全刷盘）
	if (IsValid(ActivePortableContainerActor))
	{
		CloseActivePortableContainer(true);
	}
	if (HasActiveInventoryInteraction())
	{
		EndInventoryInteraction();
	}

	UWorld* World = GetWorld();
	if (!IsValid(World)) return false;

	AActor* AttachTarget = ResolveInteractionActor();
	AActor* OwnerForPortable = ResolvePlayerControllerOwner();
	if (!IsValid(OwnerForPortable)) OwnerForPortable = GetOwner();

	FActorSpawnParameters SpawnParams;
	SpawnParams.Owner = OwnerForPortable;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	const FVector SpawnLoc = IsValid(AttachTarget) ? AttachTarget->GetActorLocation() : FVector::ZeroVector;
	ANI_PortableContainerActor* PortableActor = World->SpawnActor<ANI_PortableContainerActor>(
		ANI_PortableContainerActor::StaticClass(), SpawnLoc, FRotator::ZeroRotator, SpawnParams);
	if (!IsValid(PortableActor)) return false;

	PortableActor->ConfigurePortableContainer(
		AttachTarget, BagItemInstanceId, ContainerFrag->GetGridColumns());

	UNI_InventoryBaseComponent* PortableInv = PortableActor->GetInventoryComponent();
	if (!IsValid(PortableInv))
	{
		PortableActor->Destroy();
		return false;
	}

	PortableInv->SetStorageMode(ENI_InventoryStorageMode::Itemized);
	PortableInv->SetAllowExternalInteraction(true);
	PortableInv->SetInteractionPermissions(true, true, true);
	PortableInv->SetMaxInteractionDistance(0.0f);
	PortableInv->SetRequireInteractionLineOfSight(false);
	PortableInv->SetInteractionLockTimeout(false, 0.0f);
	PortableInv->SetInventorySlotCount(ContainerFrag->GetSlotCount());
	PortableInv->SetAllowNestedContainers(ContainerFrag->GetAllowNestedContainers());
	PortableInv->SetContainerAllowedItemTags(ContainerFrag->GetAllowedItemTags());
	PortableInv->SetContainerBlockedItemTags(ContainerFrag->GetBlockedItemTags());
	PortableInv->SetContainerItemInstanceId(BagItemInstanceId);

	TArray<FNI_ItemInstanceId> AncestorIds = SourceInventory->GetAncestorContainerItemInstanceIds();
	if (SourceInventory->GetContainerItemInstanceId().IsValid())
	{
		AncestorIds.AddUnique(SourceInventory->GetContainerItemInstanceId());
	}
	AncestorIds.AddUnique(BagItemInstanceId);
	PortableInv->SetAncestorContainerItemInstanceIds(AncestorIds);

	// 从 StoredInventoryPayload 恢复袋内物品
	if (ContainerFrag->HasStoredInventory() && !ContainerFrag->GetStoredInventoryPayload().IsEmpty())
	{
		FNI_InventorySaveData StoredData;
		const TCHAR* Buffer = *ContainerFrag->GetStoredInventoryPayload();
		if (FNI_InventorySaveData::StaticStruct()->ImportText(
				Buffer, &StoredData, nullptr, PPF_None, nullptr, FNI_InventorySaveData::StaticStruct()->GetName()))
		{
			StoredData.InventorySlotCount = ContainerFrag->GetSlotCount();
			PortableInv->ApplyInventorySaveData(StoredData);
		}
	}

	ActivePortableContainerActor = PortableActor;
	ActivePortableContainerSourceInventory = SourceInventory;
	ActivePortableContainerBagItemId = BagItemInstanceId;
	SourceInventory->RegisterPortableContainerObserver(this, BagItemInstanceId);

	PortableInv->OnInventoryViewChanged.AddUniqueDynamic(
		this, &UNI_InventoryBaseComponent::HandleActivePortableContainerViewChanged);

	if (!TryBeginInventoryInteraction(PortableActor))
	{
		CloseActivePortableContainer(false);
		return false;
	}

	return true;
}

void UNI_InventoryBaseComponent::HandleActivePortableContainerViewChanged()
{
	if (!HasInventoryAuthority() || bIsSyncingPortableContainer || bIsClosingActivePortableContainer) return;
	// P2-08: 帧末合并防抖，避免整理/批量变更时每步重复 ExportText + ForceNetUpdate
	SchedulePortableContainerSync();
}

void UNI_InventoryBaseComponent::SchedulePortableContainerSync()
{
	if (!HasInventoryAuthority() || !IsValid(ActivePortableContainerActor)) return;
	bPendingPortableContainerSync = true;

	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		FlushPendingPortableContainerSync();
		return;
	}

	if (!World->GetTimerManager().IsTimerActive(PortableContainerSyncDebounceTimerHandle))
	{
		PortableContainerSyncDebounceTimerHandle = World->GetTimerManager().SetTimerForNextTick(
			this, &UNI_InventoryBaseComponent::FlushPendingPortableContainerSync);
	}
}

void UNI_InventoryBaseComponent::FlushPendingPortableContainerSync()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PortableContainerSyncDebounceTimerHandle);
	}
	if (!bPendingPortableContainerSync) return;

	bPendingPortableContainerSync = false;
	SyncActivePortableContainerToSourceItem();
}

bool UNI_InventoryBaseComponent::SyncActivePortableContainerToSourceItem()
{
	if (!HasInventoryAuthority() || bIsSyncingPortableContainer) return false;
	if (!IsValid(ActivePortableContainerActor) || !ActivePortableContainerBagItemId.IsValid()) return false;

	UNI_InventoryBaseComponent* SourceInventory = ActivePortableContainerSourceInventory.Get();
	if (!IsValid(SourceInventory)) return false;

	UNI_InventoryBaseComponent* PortableInv = ActivePortableContainerActor->GetInventoryComponent();
	if (!IsValid(PortableInv)) return false;

	UNI_InventoryItem* BagItem = SourceInventory->FindItemByInstanceId(ActivePortableContainerBagItemId);
	if (!IsValid(BagItem)) return false;

	// P0-03: 回写前再次强校验便携容器必须为单实例堆叠
	if (BagItem->GetTotalStackCount() != 1 || BagItem->GetMaxStackSize() != 1) return false;

	TGuardValue<bool> SyncGuard(bIsSyncingPortableContainer, true);
	bPendingPortableContainerSync = false;

	FNI_ItemManifest UpdatedManifest = BagItem->GetItemManifest();
	FNI_ContainerFragment* ContainerFrag = UpdatedManifest.GetMutableFragment<FNI_ContainerFragment>();
	if (!ContainerFrag) return false;

	const FNI_InventorySaveData CapturedData = PortableInv->CaptureInventorySaveData();
	const bool bHasItems = !CapturedData.Items.IsEmpty() || !CapturedData.LightweightItems.IsEmpty();

	if (bHasItems)
	{
		FString SerializedPayload;
		FNI_InventorySaveData::StaticStruct()->ExportText(
			SerializedPayload, &CapturedData, nullptr, nullptr, PPF_None, nullptr);
		ContainerFrag->SetStoredInventoryPayload(SerializedPayload, true);
	}
	else
	{
		// P1-40: 袋内被取空时清空 HasStoredInventory 标志，使空袋恢复可出售状态
		ContainerFrag->SetStoredInventoryPayload(FString(), false);
	}

	BagItem->SetItemManifest(UpdatedManifest);
	return SourceInventory->NotifyInventoryItemManifestChanged(BagItem);
}

void UNI_InventoryBaseComponent::CloseActivePortableContainer(bool bFlushBeforeClose)
{
	if (!HasInventoryAuthority() || bIsClosingActivePortableContainer) return;
	if (!IsValid(ActivePortableContainerActor) && !ActivePortableContainerSourceInventory.IsValid()) return;

	TGuardValue<bool> CloseGuard(bIsClosingActivePortableContainer, true);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PortableContainerSyncDebounceTimerHandle);
	}

	if (bFlushBeforeClose)
	{
		bPendingPortableContainerSync = false;
		SyncActivePortableContainerToSourceItem();
	}
	else
	{
		bPendingPortableContainerSync = false;
	}

	if (UNI_InventoryBaseComponent* SourceInventory = ActivePortableContainerSourceInventory.Get(); IsValid(SourceInventory))
	{
		SourceInventory->UnregisterPortableContainerObserver(this);
	}

	ANI_PortableContainerActor* ActorToDestroy = ActivePortableContainerActor;
	if (IsValid(ActorToDestroy))
	{
		if (UNI_InventoryBaseComponent* PortableInv = ActorToDestroy->GetInventoryComponent(); IsValid(PortableInv))
		{
			PortableInv->OnInventoryViewChanged.RemoveDynamic(
				this, &UNI_InventoryBaseComponent::HandleActivePortableContainerViewChanged);
			PortableInv->FlushAndCloseAllPortableContainerObservers(bFlushBeforeClose);
		}
	}

	ActivePortableContainerActor = nullptr;
	ActivePortableContainerSourceInventory.Reset();
	ActivePortableContainerBagItemId = FNI_ItemInstanceId();

	if (IsValid(ActorToDestroy))
	{
		if (ActiveInteractionTargetActor == ActorToDestroy)
		{
			EndInventoryInteraction();
		}
		ActorToDestroy->Destroy();
	}
}

void UNI_InventoryBaseComponent::RegisterPortableContainerObserver(
	UNI_InventoryBaseComponent* ViewerControllerInventory,
	const FNI_ItemInstanceId& BagInstanceId)
{
	if (!IsValid(ViewerControllerInventory) || !BagInstanceId.IsValid()) return;

	for (int32 i = PortableContainerObservers.Num() - 1; i >= 0; --i)
	{
		if (!PortableContainerObservers[i].ViewerControllerInventory.IsValid())
		{
			PortableContainerObservers.RemoveAtSwap(i);
		}
	}

	for (FNI_PortableContainerObserverEntry& Entry : PortableContainerObservers)
	{
		if (Entry.ViewerControllerInventory.Get() == ViewerControllerInventory)
		{
			Entry.BagItemInstanceId = BagInstanceId;
			return;
		}
	}

	FNI_PortableContainerObserverEntry NewEntry;
	NewEntry.ViewerControllerInventory = ViewerControllerInventory;
	NewEntry.BagItemInstanceId = BagInstanceId;
	PortableContainerObservers.Add(NewEntry);
}

void UNI_InventoryBaseComponent::UnregisterPortableContainerObserver(
	UNI_InventoryBaseComponent* ViewerControllerInventory)
{
	for (int32 i = PortableContainerObservers.Num() - 1; i >= 0; --i)
	{
		if (!PortableContainerObservers[i].ViewerControllerInventory.IsValid() ||
			PortableContainerObservers[i].ViewerControllerInventory.Get() == ViewerControllerInventory)
		{
			PortableContainerObservers.RemoveAtSwap(i);
		}
	}
}

void UNI_InventoryBaseComponent::FlushPortableContainersForItem(const UNI_InventoryItem* Item)
{
	if (!HasInventoryAuthority() || !IsValid(Item)) return;

	const FNI_ItemInstanceId TargetId = Item->GetItemInstanceId();
	if (!TargetId.IsValid()) return;

	TArray<UNI_InventoryBaseComponent*> ObserversToFlush;
	for (const FNI_PortableContainerObserverEntry& Entry : PortableContainerObservers)
	{
		if (Entry.BagItemInstanceId == TargetId && Entry.ViewerControllerInventory.IsValid())
		{
			ObserversToFlush.AddUnique(Entry.ViewerControllerInventory.Get());
		}
	}

	for (UNI_InventoryBaseComponent* Observer : ObserversToFlush)
	{
		if (IsValid(Observer))
		{
			Observer->SyncActivePortableContainerToSourceItem();
		}
	}
}

void UNI_InventoryBaseComponent::FlushAndClosePortableContainersForItem(const UNI_InventoryItem* Item)
{
	if (!HasInventoryAuthority() || !IsValid(Item)) return;

	const FNI_ItemInstanceId TargetId = Item->GetItemInstanceId();
	if (!TargetId.IsValid()) return;

	TArray<UNI_InventoryBaseComponent*> ObserversToClose;
	for (const FNI_PortableContainerObserverEntry& Entry : PortableContainerObservers)
	{
		if (Entry.BagItemInstanceId == TargetId && Entry.ViewerControllerInventory.IsValid())
		{
			ObserversToClose.AddUnique(Entry.ViewerControllerInventory.Get());
		}
	}

	for (UNI_InventoryBaseComponent* Observer : ObserversToClose)
	{
		if (IsValid(Observer))
		{
			Observer->CloseActivePortableContainer(true);
		}
	}
}

void UNI_InventoryBaseComponent::FlushAndCloseAllPortableContainerObservers(bool bFlushBeforeClose)
{
	if (!HasInventoryAuthority()) return;

	TArray<UNI_InventoryBaseComponent*> ObserversCopy;
	for (const FNI_PortableContainerObserverEntry& Entry : PortableContainerObservers)
	{
		if (Entry.ViewerControllerInventory.IsValid())
		{
			ObserversCopy.AddUnique(Entry.ViewerControllerInventory.Get());
		}
	}
	PortableContainerObservers.Reset();

	for (UNI_InventoryBaseComponent* Observer : ObserversCopy)
	{
		if (IsValid(Observer))
		{
			Observer->CloseActivePortableContainer(bFlushBeforeClose);
		}
	}
}
