// Copyright Epic Games, Inc. All Rights Reserved.

#include "Types/HB_ReplicationTypes.h"

#include "Components/HB_BuildReplicationComponent.h"
#include "UObject/CoreNet.h"

namespace
{
	bool NetSerializeNameChecked(FArchive& Ar, UPackageMap* Map, FName& InOutName)
	{
		if (Map)
		{
			if (!Map->SerializeName(Ar, InOutName)) return false;
		}
		else
		{
			Ar << InOutName;
		}
		return !Ar.IsError();
	}

	bool NetSerializePrimaryAssetId(FArchive& Ar, UPackageMap* Map, FPrimaryAssetId& InOutAssetId)
	{
		FName TypeName = InOutAssetId.PrimaryAssetType.GetName();
		if (!NetSerializeNameChecked(Ar, Map, TypeName)) return false;
		if (!NetSerializeNameChecked(Ar, Map, InOutAssetId.PrimaryAssetName)) return false;
		if (Ar.IsLoading())
		{
			InOutAssetId.PrimaryAssetType = FPrimaryAssetType(TypeName);
		}
		return !Ar.IsError();
	}

	bool NetSerializeBuildTransform(FArchive& Ar, FBuildTransform& InOutTransform)
	{
		Ar << InOutTransform.Location;
		Ar << InOutTransform.Rotation;
		Ar << InOutTransform.Scale3D;
		return !Ar.IsError();
	}

	bool NetSerializeCommandId(FArchive& Ar, FHB_BuildCommandId& InOutCommandId)
	{
		Ar << InOutCommandId.PlayerPersistentId;
		Ar << InOutCommandId.CommandGuid;
		Ar << InOutCommandId.SequenceNumber;
		return !Ar.IsError();
	}

	bool NetSerializeSnapHandle(FArchive& Ar, FHB_SnapSocketHandle& InOutHandle)
	{
		Ar << InOutHandle.ProviderId;
		Ar << InOutHandle.SocketIndex;
		return !Ar.IsError();
	}

	bool NetSerializeCascadeArray(FArchive& Ar, UPackageMap* Map, TArray<FPlacedObjectRecord>& InOutChildren)
	{
		uint32 Count = static_cast<uint32>(InOutChildren.Num());
		if (Ar.IsSaving() && Count > static_cast<uint32>(HB_WireLimits::MaxCascadeChildren))
		{
			Ar.SetError();
			return false;
		}

		Ar.SerializeIntPacked(Count);
		if (Ar.IsError() || Count > static_cast<uint32>(HB_WireLimits::MaxCascadeChildren))
		{
			Ar.SetError();
			return false;
		}

		if (Ar.IsLoading())
		{
			InOutChildren.SetNum(static_cast<int32>(Count));
		}

		for (uint32 Index = 0; Index < Count; ++Index)
		{
			bool bChildSuccess = true;
			if (!InOutChildren[static_cast<int32>(Index)].NetSerialize(Ar, Map, bChildSuccess) || !bChildSuccess || Ar.IsError())
			{
				Ar.SetError();
				return false;
			}
		}

		return !Ar.IsError();
	}
}

bool FPlacedObjectRecord::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = false;

	Ar << ParcelId.Value;
	Ar << ObjectId.Value;
	if (!NetSerializePrimaryAssetId(Ar, Map, AssetId)) return false;
	if (!NetSerializeBuildTransform(Ar, Transform)) return false;
	Ar << VariantBits;
	Ar << Flags;
	Ar << Revision;
	if (!NetSerializeSnapHandle(Ar, AttachedSocketHandle)) return false;

	uint32 StateBytes = static_cast<uint32>(RuntimeState.Num());
	if (Ar.IsSaving() && StateBytes > static_cast<uint32>(HB_WireLimits::MaxRuntimeStateBytes))
	{
		Ar.SetError();
		return false;
	}

	Ar.SerializeIntPacked(StateBytes);
	if (Ar.IsError() || StateBytes > static_cast<uint32>(HB_WireLimits::MaxRuntimeStateBytes))
	{
		Ar.SetError();
		return false;
	}

	if (Ar.IsLoading())
	{
		RuntimeState.SetNumUninitialized(static_cast<int32>(StateBytes));
	}

	if (StateBytes > 0)
	{
		Ar.Serialize(RuntimeState.GetData(), static_cast<int64>(StateBytes));
	}

	if (Ar.IsError()) return false;
	bOutSuccess = true;
	return true;
}

bool FBuildAuthorityPlacementRequest::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = false;

	if (!NetSerializeCommandId(Ar, CommandId)) return false;
	Ar << PreviewId.Value;
	Ar << ParcelId.Value;
	Ar << ObjectId.Value;
	if (!NetSerializePrimaryAssetId(Ar, Map, AssetId)) return false;
	if (!NetSerializeBuildTransform(Ar, RequestedTransform)) return false;
	Ar << VariantBits;
	Ar << ClientRevision;
	if (!NetSerializeCascadeArray(Ar, Map, CascadeChildren)) return false;
	if (!NetSerializeSnapHandle(Ar, AttachedSocketHandle)) return false;

	if (Ar.IsError()) return false;
	bOutSuccess = true;
	return true;
}

bool FBuildAuthorityMoveRequest::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = false;

	if (!NetSerializeCommandId(Ar, CommandId)) return false;
	Ar << ParcelId.Value;
	Ar << ObjectId.Value;
	if (!NetSerializeBuildTransform(Ar, PreviousTransform)) return false;
	if (!NetSerializeBuildTransform(Ar, NewTransform)) return false;
	Ar << ClientRevision;
	if (!NetSerializeCascadeArray(Ar, Map, CascadeMovedChildren)) return false;

	if (Ar.IsError()) return false;
	bOutSuccess = true;
	return true;
}

void FPlacedObjectItem::PostReplicatedAdd(const FPlacedObjectArray& InArraySerializer)
{
	if (UHB_BuildReplicationComponent* Component = InArraySerializer.OwnerComponent.Get())
	{
		Component->NotifyClientItemAdded(*this);
	}
}

void FPlacedObjectItem::PostReplicatedChange(const FPlacedObjectArray& InArraySerializer)
{
	if (UHB_BuildReplicationComponent* Component = InArraySerializer.OwnerComponent.Get())
	{
		Component->NotifyClientItemChanged(*this);
	}
}

void FPlacedObjectItem::PreReplicatedRemove(const FPlacedObjectArray& InArraySerializer)
{
	if (UHB_BuildReplicationComponent* Component = InArraySerializer.OwnerComponent.Get())
	{
		Component->NotifyClientItemRemoved(*this);
	}
}

void HB_ReplicationConv::ToItem(const FPlacedObjectRecord& InRecord, FPlacedObjectItem& OutItem)
{
	OutItem.InstanceId = InRecord.ObjectId.Value;
	OutItem.AssetId = InRecord.AssetId;
	OutItem.Location = InRecord.Transform.Location;
	OutItem.Rotation = InRecord.Transform.Rotation;
	OutItem.Scale3D = InRecord.Transform.Scale3D;
	OutItem.VariantBits = static_cast<uint32>(InRecord.VariantBits);
	OutItem.Flags = InRecord.Flags;
	OutItem.Revision = InRecord.Revision;
	OutItem.AttachedSocketHandle = InRecord.AttachedSocketHandle;
	OutItem.RuntimeState = InRecord.RuntimeState;
}

void HB_ReplicationConv::ToRecord(const FPlacedObjectItem& InItem, const FParcelId& InParcelId, FPlacedObjectRecord& OutRecord)
{
	OutRecord.ParcelId = InParcelId;
	OutRecord.ObjectId = FPlacedObjectId(InItem.InstanceId);
	OutRecord.AssetId = InItem.AssetId;
	OutRecord.Transform.Location = InItem.Location;
	OutRecord.Transform.Rotation = InItem.Rotation;
	OutRecord.Transform.Scale3D = InItem.Scale3D;
	OutRecord.VariantBits = static_cast<int32>(InItem.VariantBits);
	OutRecord.Flags = InItem.Flags;
	OutRecord.Revision = InItem.Revision;
	OutRecord.AttachedSocketHandle = InItem.AttachedSocketHandle;
	OutRecord.RuntimeState = InItem.RuntimeState;
}
