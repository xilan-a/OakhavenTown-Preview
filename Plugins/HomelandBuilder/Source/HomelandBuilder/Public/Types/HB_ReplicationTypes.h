// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Types/HB_CoreTypes.h"
#include "Types/HB_LayoutTypes.h"
#include "Engine/NetSerialization.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "UObject/PrimaryAssetId.h"
#include "UObject/WeakObjectPtr.h"
#include "HB_ReplicationTypes.generated.h"

class UHB_BuildReplicationComponent;
struct FPlacedObjectArray;

/**
 * Replicated representation of a single placed object inside a parcel.
 * Mirrors FPlacedObjectRecord but uses NetQuantize types to minimise bandwidth.
 *
 * IMPORTANT: This is the authoritative wire-format. The "game" representation
 * (FPlacedObjectRecord / FBuildLayoutState) is composed from this struct via
 * UHB_BuildReplicationComponent::BuildLayoutSnapshot().
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FPlacedObjectItem : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid InstanceId;

	UPROPERTY()
	FPrimaryAssetId AssetId;

	UPROPERTY()
	FVector_NetQuantize10 Location = FVector::ZeroVector;

	UPROPERTY()
	FRotator Rotation = FRotator::ZeroRotator;

	UPROPERTY()
	FVector_NetQuantize100 Scale3D = FVector::OneVector;

	UPROPERTY()
	uint32 VariantBits = 0;

	/** Authoritative bitflags (see HB_PlacedObjectFlags: SystemPlaced / ConsumedParcelBudget). */
	UPROPERTY()
	uint8 Flags = HB_PlacedObjectFlags::None;

	UPROPERTY()
	int32 Revision = 0;

	UPROPERTY()
	FHB_SnapSocketHandle AttachedSocketHandle;

	UPROPERTY()
	TArray<uint8> RuntimeState;

	/** Called on clients after this item is added/changed/removed by the FastArray serialiser. */
	void PostReplicatedAdd(const FPlacedObjectArray& InArraySerializer);
	void PostReplicatedChange(const FPlacedObjectArray& InArraySerializer);
	void PreReplicatedRemove(const FPlacedObjectArray& InArraySerializer);

	FPlacedObjectId GetObjectId() const { return FPlacedObjectId(InstanceId); }

	FBuildTransform ToBuildTransform() const
	{
		FBuildTransform OutTransform;
		OutTransform.Location = Location;
		OutTransform.Rotation = Rotation;
		OutTransform.Scale3D = Scale3D;
		return OutTransform;
	}
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FPlacedObjectArray : public FFastArraySerializer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FPlacedObjectItem> Items;

	/** Owning component (server + client mirror). Set in UHB_BuildReplicationComponent::PostInitProperties. */
	UPROPERTY(NotReplicated, Transient)
	TWeakObjectPtr<UHB_BuildReplicationComponent> OwnerComponent;

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FPlacedObjectItem, FPlacedObjectArray>(Items, DeltaParms, *this);
	}

	int32 IndexOfItem(const FPlacedObjectId& InObjectId) const
	{
		return Items.IndexOfByPredicate(
			[InObjectId](const FPlacedObjectItem& Item)
			{
				return Item.InstanceId == InObjectId.Value;
			});
	}

	const FPlacedObjectItem* FindItem(const FPlacedObjectId& InObjectId) const
	{
		const int32 Index = IndexOfItem(InObjectId);
		return Index == INDEX_NONE ? nullptr : &Items[Index];
	}

	FPlacedObjectItem* FindMutableItem(const FPlacedObjectId& InObjectId)
	{
		const int32 Index = IndexOfItem(InObjectId);
		return Index == INDEX_NONE ? nullptr : &Items[Index];
	}
};

template<>
struct TStructOpsTypeTraits<FPlacedObjectArray> : public TStructOpsTypeTraitsBase2<FPlacedObjectArray>
{
	enum
	{
		WithNetDeltaSerializer = true
	};
};

/** Helpers to convert between the "game" record and the replicated item. */
namespace HB_ReplicationConv
{
	HOMELANDBUILDER_API void ToItem(const FPlacedObjectRecord& InRecord, FPlacedObjectItem& OutItem);
	HOMELANDBUILDER_API void ToRecord(const FPlacedObjectItem& InItem, const FParcelId& InParcelId, FPlacedObjectRecord& OutRecord);
}
