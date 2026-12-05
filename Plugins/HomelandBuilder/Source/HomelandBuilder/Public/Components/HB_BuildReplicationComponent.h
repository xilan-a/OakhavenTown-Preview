// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "Types/HB_CoreTypes.h"
#include "Types/HB_LayoutTypes.h"
#include "Types/HB_ReplicationTypes.h"
#include "HB_BuildReplicationComponent.generated.h"

class AParcelRuntimeActor;

/** Authority-side delegate fired after an item has been added/changed/removed in the FastArray. */
DECLARE_MULTICAST_DELEGATE_TwoParams(
	FHB_OnReplicatedItemAdded,
	UHB_BuildReplicationComponent* /*Component*/,
	const FPlacedObjectItem& /*Item*/);

DECLARE_MULTICAST_DELEGATE_TwoParams(
	FHB_OnReplicatedItemChanged,
	UHB_BuildReplicationComponent* /*Component*/,
	const FPlacedObjectItem& /*Item*/);

DECLARE_MULTICAST_DELEGATE_TwoParams(
	FHB_OnReplicatedItemRemoved,
	UHB_BuildReplicationComponent* /*Component*/,
	const FPlacedObjectItem& /*Item*/);

/**
 * Component attached to AParcelRuntimeActor that stores the authoritative,
 * replicated FPlacedObjectArray. Authority writes via ServerAdd/Remove/UpdateVariant;
 * clients receive PostReplicatedAdd/Change/Remove callbacks and surface them as multicasts.
 */
UCLASS(BlueprintType, ClassGroup=("HomelandBuilder"), meta=(BlueprintSpawnableComponent))
class HOMELANDBUILDER_API UHB_BuildReplicationComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHB_BuildReplicationComponent();

	//~ Begin UObject / UActorComponent
	virtual void PostInitProperties() override;
	virtual void GetLifetimeReplicatedProps(TArray<class FLifetimeProperty>& OutLifetimeProps) const override;
	//~ End

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Replication")
	int32 GetLayoutRevision() const { return LayoutRevision; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Replication")
	int32 GetItemCount() const { return PlacedObjects.Items.Num(); }

	const TArray<FPlacedObjectItem>& GetItems() const { return PlacedObjects.Items; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Replication")
	bool ContainsObject(const FPlacedObjectId& ObjectId) const;

	/** Builds an FBuildLayoutState representing the current FastArray contents. */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Replication")
	FBuildLayoutState BuildLayoutSnapshot() const;

	/** Authority-only: append an item, bumps revision. Returns true on success. */
	bool ServerAddItem(const FPlacedObjectRecord& InRecord);

	/** Authority-only: remove by id, bumps revision. */
	bool ServerRemoveItem(const FPlacedObjectId& InObjectId, FPlacedObjectRecord* OutRemovedRecord = nullptr);

	/** Authority-only: change variant bits, bumps revision. */
	bool ServerUpdateVariant(const FPlacedObjectId& InObjectId, int32 InNewVariantBits, FPlacedObjectRecord* OutPreviousRecord = nullptr);

	/** Authority-only: change transform and optional socket handle, bumps revision (P1-1). */
	bool ServerUpdateTransform(const FPlacedObjectId& InObjectId, const FTransform& InNewTransform, FPlacedObjectRecord* OutPreviousRecord = nullptr, const FHB_SnapSocketHandle* InNewSocketHandle = nullptr);

	/**
	 * Authority-only: overwrite the RuntimeState byte stream on a placed item.
	 * Does NOT bump the layout revision (state-only updates should not invalidate placement revisions used as optimistic locks),
	 * but DOES mark the item dirty so clients receive PostReplicatedChange and forward to the spawned actor.
	 * Returns true on success.
	 */
	bool ServerUpdateRuntimeState(const FPlacedObjectId& InObjectId, const TArray<uint8>& InRuntimeState, FPlacedObjectRecord* OutPreviousRecord = nullptr);

	/** Authority-only: replace contents from a fully-formed layout (used for save loading or initial setup). */
	void ServerReplaceLayout(const FBuildLayoutState& InLayout);

	/** Authority/Client: Find record by id. Returns true if found. */
	bool FindRecord(const FPlacedObjectId& InObjectId, FPlacedObjectRecord& OutRecord) const;

	AParcelRuntimeActor* GetOwningParcel() const;

	/** Multicasts (server triggers them after writes; clients trigger them from FPlacedObjectItem::PostReplicated*). */
	FHB_OnReplicatedItemAdded   OnItemAdded;
	FHB_OnReplicatedItemChanged OnItemChanged;
	FHB_OnReplicatedItemRemoved OnItemRemoved;

	/** Internal: invoked by FPlacedObjectItem PostReplicated*/
	void NotifyClientItemAdded(const FPlacedObjectItem& Item);
	void NotifyClientItemChanged(const FPlacedObjectItem& Item);
	void NotifyClientItemRemoved(const FPlacedObjectItem& Item);

protected:
	UPROPERTY(Replicated, Transient)
	FPlacedObjectArray PlacedObjects;

	UPROPERTY(Replicated, Transient)
	int32 LayoutRevision = 0;

private:
	int32 IncrementRevision()
	{
		return ++LayoutRevision;
	}
};
