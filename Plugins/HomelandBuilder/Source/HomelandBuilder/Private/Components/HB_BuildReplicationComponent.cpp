// Copyright Epic Games, Inc. All Rights Reserved.

#include "Components/HB_BuildReplicationComponent.h"

#include "HomelandBuilderLog.h"
#include "Net/UnrealNetwork.h"
#include "Subsystems/HB_BuildAuthorityService.h"
#include "Actors/HB_ParcelRuntimeActor.h"
#include "Subsystems/HB_SnapRegistry.h"

UHB_BuildReplicationComponent::UHB_BuildReplicationComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UHB_BuildReplicationComponent::PostInitProperties()
{
	Super::PostInitProperties();
	PlacedObjects.OwnerComponent = this;
}

void UHB_BuildReplicationComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UHB_BuildReplicationComponent, PlacedObjects);
	DOREPLIFETIME(UHB_BuildReplicationComponent, LayoutRevision);
}

AParcelRuntimeActor* UHB_BuildReplicationComponent::GetOwningParcel() const
{
	return Cast<AParcelRuntimeActor>(GetOwner());
}

bool UHB_BuildReplicationComponent::ContainsObject(const FPlacedObjectId& ObjectId) const
{
	return PlacedObjects.FindItem(ObjectId) != nullptr;
}

FBuildLayoutState UHB_BuildReplicationComponent::BuildLayoutSnapshot() const
{
	FBuildLayoutState Snapshot;
	Snapshot.Revision = LayoutRevision;

	if (const AParcelRuntimeActor* Parcel = GetOwningParcel())
	{
		Snapshot.ParcelId = Parcel->GetParcelDefinition().ParcelId;
	}

	Snapshot.PlacedObjects.Reset(PlacedObjects.Items.Num());
	for (const FPlacedObjectItem& Item : PlacedObjects.Items)
	{
		FPlacedObjectRecord Record;
		HB_ReplicationConv::ToRecord(Item, Snapshot.ParcelId, Record);
		Snapshot.PlacedObjects.Add(Record);
	}

	return Snapshot;
}

bool UHB_BuildReplicationComponent::ServerAddItem(const FPlacedObjectRecord& InRecord)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("ServerAddItem called without authority on '%s'."), *GetNameSafe(GetOwner()));
		return false;
	}

	if (!InRecord.ObjectId.IsValid() || !InRecord.AssetId.IsValid())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("ServerAddItem rejected an invalid record (object=%s asset=%s)."),
			*InRecord.ObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
			*InRecord.AssetId.ToString());
		return false;
	}

	if (PlacedObjects.FindItem(InRecord.ObjectId))
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("ServerAddItem rejected a duplicate object %s."),
			*InRecord.ObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces));
		return false;
	}

	FPlacedObjectItem NewItem;
	HB_ReplicationConv::ToItem(InRecord, NewItem);
	NewItem.Revision = IncrementRevision();

	const int32 NewIndex = PlacedObjects.Items.Add(NewItem);
	PlacedObjects.MarkItemDirty(PlacedObjects.Items[NewIndex]);
	PlacedObjects.MarkArrayDirty();
	if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("Replication: server added item object=%s asset=%s revision=%d (count=%d)."),
		*InRecord.ObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		*InRecord.AssetId.ToString(),
		LayoutRevision,
		PlacedObjects.Items.Num());

	OnItemAdded.Broadcast(this, PlacedObjects.Items[NewIndex]);
	return true;
}

bool UHB_BuildReplicationComponent::ServerRemoveItem(const FPlacedObjectId& InObjectId, FPlacedObjectRecord* OutRemovedRecord)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("ServerRemoveItem called without authority on '%s'."), *GetNameSafe(GetOwner()));
		return false;
	}

	const int32 Index = PlacedObjects.IndexOfItem(InObjectId);
	if (Index == INDEX_NONE) return false;

	const FPlacedObjectItem RemovedItem = PlacedObjects.Items[Index];
	if (OutRemovedRecord)
	{
		FParcelId ParcelId;
		if (const AParcelRuntimeActor* Parcel = GetOwningParcel())
		{
			ParcelId = Parcel->GetParcelDefinition().ParcelId;
		}
		HB_ReplicationConv::ToRecord(RemovedItem, ParcelId, *OutRemovedRecord);
	}

	PlacedObjects.Items.RemoveAt(Index);
	IncrementRevision();
	PlacedObjects.MarkArrayDirty();
	if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("Replication: server removed item object=%s revision=%d (count=%d)."),
		*InObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		LayoutRevision,
		PlacedObjects.Items.Num());

	OnItemRemoved.Broadcast(this, RemovedItem);
	return true;
}

bool UHB_BuildReplicationComponent::ServerUpdateVariant(const FPlacedObjectId& InObjectId, int32 InNewVariantBits, FPlacedObjectRecord* OutPreviousRecord)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("ServerUpdateVariant called without authority on '%s'."), *GetNameSafe(GetOwner()));
		return false;
	}

	FPlacedObjectItem* Mutable = PlacedObjects.FindMutableItem(InObjectId);
	if (!Mutable) return false;

	if (OutPreviousRecord)
	{
		FParcelId ParcelId;
		if (const AParcelRuntimeActor* Parcel = GetOwningParcel())
		{
			ParcelId = Parcel->GetParcelDefinition().ParcelId;
		}
		HB_ReplicationConv::ToRecord(*Mutable, ParcelId, *OutPreviousRecord);
	}

	Mutable->VariantBits = static_cast<uint32>(InNewVariantBits);
	Mutable->Revision = IncrementRevision();
	PlacedObjects.MarkItemDirty(*Mutable);
	if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("Replication: server updated variant object=%s newBits=%d revision=%d."),
		*InObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		InNewVariantBits,
		LayoutRevision);

	OnItemChanged.Broadcast(this, *Mutable);
	return true;
}

bool UHB_BuildReplicationComponent::ServerUpdateTransform(
	const FPlacedObjectId& InObjectId,
	const FTransform& InNewTransform,
	FPlacedObjectRecord* OutPreviousRecord,
	const FHB_SnapSocketHandle* InNewSocketHandle)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return false;

	FPlacedObjectItem* Mutable = PlacedObjects.FindMutableItem(InObjectId);
	if (!Mutable) return false;

	if (OutPreviousRecord)
	{
		FParcelId ParcelId;
		if (const AParcelRuntimeActor* Parcel = GetOwningParcel()) ParcelId = Parcel->GetParcelDefinition().ParcelId;
		HB_ReplicationConv::ToRecord(*Mutable, ParcelId, *OutPreviousRecord);
	}

	Mutable->Location = InNewTransform.GetLocation();
	Mutable->Rotation = InNewTransform.Rotator();
	Mutable->Scale3D = InNewTransform.GetScale3D();
	if (InNewSocketHandle) Mutable->AttachedSocketHandle = *InNewSocketHandle;
	Mutable->Revision = IncrementRevision();
	PlacedObjects.MarkItemDirty(*Mutable);
	if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("Replication: server updated transform object=%s revision=%d."),
		*InObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		LayoutRevision);

	OnItemChanged.Broadcast(this, *Mutable);
	return true;
}

bool UHB_BuildReplicationComponent::ServerUpdateRuntimeState(const FPlacedObjectId& InObjectId, const TArray<uint8>& InRuntimeState, FPlacedObjectRecord* OutPreviousRecord)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("ServerUpdateRuntimeState called without authority on '%s'."), *GetNameSafe(GetOwner()));
		return false;
	}

	FPlacedObjectItem* Mutable = PlacedObjects.FindMutableItem(InObjectId);
	if (!Mutable) return false;

	if (OutPreviousRecord)
	{
		FParcelId ParcelId;
		if (const AParcelRuntimeActor* Parcel = GetOwningParcel())
		{
			ParcelId = Parcel->GetParcelDefinition().ParcelId;
		}
		HB_ReplicationConv::ToRecord(*Mutable, ParcelId, *OutPreviousRecord);
	}

	Mutable->RuntimeState = InRuntimeState;
	// State-only update; do NOT bump layout revision (used as optimistic lock for placements).
	PlacedObjects.MarkItemDirty(*Mutable);
	if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();

	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("Replication: server updated runtime state object=%s bytes=%d revision=%d."),
		*InObjectId.Value.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		InRuntimeState.Num(),
		LayoutRevision);

	OnItemChanged.Broadcast(this, *Mutable);
	return true;
}

void UHB_BuildReplicationComponent::ServerReplaceLayout(const FBuildLayoutState& InLayout)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		UE_LOG(LogHomelandBuilder, Warning, TEXT("ServerReplaceLayout called without authority on '%s'."), *GetNameSafe(GetOwner()));
		return;
	}

	TArray<FPlacedObjectId> OldObjectIds;
	OldObjectIds.Reserve(PlacedObjects.Items.Num());
	for (const FPlacedObjectItem& OldItem : PlacedObjects.Items)
	{
		if (OldItem.InstanceId.IsValid()) OldObjectIds.Add(FPlacedObjectId(OldItem.InstanceId));
	}

	// Notify removal of all current items first so client renderers can clean up.
	for (const FPlacedObjectItem& OldItem : PlacedObjects.Items)
	{
		OnItemRemoved.Broadcast(this, OldItem);
	}

	// DedicatedServer skips ActorLayoutRenderer, so explicitly unregister old SnapProviders & attachments before clearing.
	if (OldObjectIds.Num() > 0)
	{
		if (UWorld* World = GetWorld())
		{
			if (UHB_SnapRegistry* SnapRegistry = World->GetSubsystem<UHB_SnapRegistry>())
			{
				SnapRegistry->UnregisterParcelObjects(OldObjectIds);
			}
		}
	}

	PlacedObjects.Items.Reset();
	LayoutRevision = FMath::Max(LayoutRevision + 1, InLayout.Revision);

	// Pass 1 & Pass 2: 先在 SnapRegistry 中注册所有 Provider 并恢复所有 Socket 占用关系（专服与读档一致）
	UHB_BuildAuthorityService::RestoreSocketsAndOccupancyForLayout(GetWorld(), InLayout.PlacedObjects);

	// Pass 3: 触发视觉表现生成（OnItemAdded）
	for (const FPlacedObjectRecord& Record : InLayout.PlacedObjects)
	{
		if (!Record.IsValid()) continue;

		FPlacedObjectItem NewItem;
		HB_ReplicationConv::ToItem(Record, NewItem);
		NewItem.Revision = Record.Revision > 0 ? Record.Revision : LayoutRevision;
		const int32 Index = PlacedObjects.Items.Add(NewItem);
		PlacedObjects.MarkItemDirty(PlacedObjects.Items[Index]);
		OnItemAdded.Broadcast(this, PlacedObjects.Items[Index]);
	}
	PlacedObjects.MarkArrayDirty();
	if (AActor* Owner = GetOwner()) Owner->ForceNetUpdate();

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("Replication: server replaced layout count=%d revision=%d."),
		PlacedObjects.Items.Num(),
		LayoutRevision);
}

bool UHB_BuildReplicationComponent::FindRecord(const FPlacedObjectId& InObjectId, FPlacedObjectRecord& OutRecord) const
{
	const FPlacedObjectItem* Item = PlacedObjects.FindItem(InObjectId);
	if (Item)
	{
		FParcelId ParcelId;
		if (const AParcelRuntimeActor* Parcel = GetOwningParcel())
		{
			ParcelId = Parcel->GetParcelDefinition().ParcelId;
		}
		HB_ReplicationConv::ToRecord(*Item, ParcelId, OutRecord);
		return true;
	}
	return false;
}

void UHB_BuildReplicationComponent::NotifyClientItemAdded(const FPlacedObjectItem& Item)
{
	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("Replication: client received PostReplicatedAdd object=%s revision=%d."),
		*Item.InstanceId.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		Item.Revision);
	OnItemAdded.Broadcast(this, Item);
}

void UHB_BuildReplicationComponent::NotifyClientItemChanged(const FPlacedObjectItem& Item)
{
	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("Replication: client received PostReplicatedChange object=%s revision=%d."),
		*Item.InstanceId.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		Item.Revision);
	OnItemChanged.Broadcast(this, Item);
}

void UHB_BuildReplicationComponent::NotifyClientItemRemoved(const FPlacedObjectItem& Item)
{
	UE_LOG(LogHomelandBuilder, Verbose,
		TEXT("Replication: client received PreReplicatedRemove object=%s revision=%d."),
		*Item.InstanceId.ToString(EGuidFormats::DigitsWithHyphensInBraces),
		Item.Revision);
	OnItemRemoved.Broadcast(this, Item);
}
