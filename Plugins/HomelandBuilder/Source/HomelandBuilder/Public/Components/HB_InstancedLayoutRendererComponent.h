// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "Containers/Map.h"
#include "Types/HB_CoreTypes.h"
#include "UObject/PrimaryAssetId.h"
#include "HB_InstancedLayoutRendererComponent.generated.h"

class AParcelRuntimeActor;
class UBuildingAssetDefinition;
class UHB_BuildReplicationComponent;
class UHierarchicalInstancedStaticMeshComponent;
class UStaticMesh;
struct FPlacedObjectItem;

/**
 * Composite key used to bucket placed objects into separate HISM components.
 * Two items with the same AssetId but different VariantBits will end up in
 * different HISMs because their meshes / materials may differ.
 */
USTRUCT()
struct HOMELANDBUILDER_API FHB_AssetVariantKey
{
	GENERATED_BODY()

	UPROPERTY()
	FPrimaryAssetId AssetId;

	UPROPERTY()
	int32 VariantBits = 0;

	FHB_AssetVariantKey() = default;
	FHB_AssetVariantKey(const FPrimaryAssetId& InAssetId, int32 InVariantBits)
		: AssetId(InAssetId)
		, VariantBits(InVariantBits)
	{
	}

	bool operator==(const FHB_AssetVariantKey& Other) const
	{
		return AssetId == Other.AssetId && VariantBits == Other.VariantBits;
	}
};

FORCEINLINE uint32 GetTypeHash(const FHB_AssetVariantKey& Key)
{
	return HashCombine(GetTypeHash(Key.AssetId), GetTypeHash(Key.VariantBits));
}

/**
 * Per-instance handle that allows the renderer to locate the HISM bucket and
 * the instance index for any placed object referenced by its FGuid.
 */
USTRUCT()
struct FHB_InstanceHandle
{
	GENERATED_BODY()

	UPROPERTY()
	FHB_AssetVariantKey BucketKey;

	UPROPERTY()
	int32 InstanceIndex = INDEX_NONE;
};

/**
 * Client/server-side renderer that converts the FastArray contents of
 * UHB_BuildReplicationComponent into instanced static-mesh draws via
 * UHierarchicalInstancedStaticMeshComponent buckets keyed by (AssetId, VariantBits).
 *
 * Behaviour:
 *  - Skipped on dedicated servers (no rendering work).
 *  - Resolves the static mesh from UBuildingAssetDefinition (variant override -> base PreviewMesh).
 *  - On Remove uses HISM's standard "swap-with-last" semantics and patches our index map.
 *  - Resets all HISMs in EndPlay or when re-bound to a different replication component.
 */
UCLASS(BlueprintType, ClassGroup=("HomelandBuilder"), meta=(BlueprintSpawnableComponent))
class HOMELANDBUILDER_API UHB_InstancedLayoutRendererComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHB_InstancedLayoutRendererComponent();

	//~ Begin UActorComponent
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	//~ End

	/**
	 * Wires this renderer to the given replication component. Idempotent: re-binding
	 * to the same component is a no-op; re-binding to a different one performs a Reset
	 * and re-syncs from the current FastArray contents.
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Rendering")
	void BindToReplicationComponent(UHB_BuildReplicationComponent* InReplicationComponent);

	/** Tears down all buckets and clears tracking. */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Rendering")
	void ResetRendering();

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Rendering")
	int32 GetBucketCount() const { return BucketHISMs.Num(); }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Rendering")
	int32 GetInstanceCount() const { return InstanceHandles.Num(); }

	/** Hides or unhides a specific instance (HB-WP3.1). */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Rendering")
	bool SetInstanceHidden(const FGuid& InstanceId, bool bHidden);

	/** Hides or unhides a specific instance with an explicit target transform when unhiding to avoid 1-frame replication lag flicker. */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Rendering")
	bool SetInstanceTransformAndHidden(const FGuid& InstanceId, const FTransform& NewWorldTransform, bool bHidden);

	/** 根据命中组件与实例下标反查对应 PlacedObjectId 的 GUID（O(1) 精确定位，避免 2D XY 距离误差）。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Rendering")
	bool FindGuidByInstance(const UPrimitiveComponent* Comp, int32 InstanceIndex, FGuid& OutGuid) const;

	/** 根据 PlacedObjectId 查询其在 HISM 桶内的当前实例下标（未找到返回 INDEX_NONE）。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Rendering")
	int32 FindInstanceIndex(const FGuid& InstanceId) const;

protected:
	/** Whether the dedicated-server context should be skipped entirely. Defaults to false so dedicated servers maintain physics collision for build placement validation. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Rendering", meta=(ToolTip="勾选后，专用服务器上不执行任何 HISM 渲染逻辑。默认为 false，保证专用服务器生成 HISM 提供物理碰撞以供摆放防穿插校验。"))
	bool bSkipOnDedicatedServer = false;

	/** Default collision profile applied to newly created HISM buckets. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Rendering", meta=(ToolTip="新建 HISM 桶时使用的默认碰撞预设。默认使用 BlockAllDynamic 以确保碰撞有效。"))
	FName HISMCollisionProfile = FName(TEXT("BlockAllDynamic"));

private:
	UPROPERTY(Transient)
	TMap<FHB_AssetVariantKey, TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> BucketHISMs;

	UPROPERTY(Transient)
	TMap<FGuid, FHB_InstanceHandle> InstanceHandles;

	TMap<FHB_AssetVariantKey, TArray<FGuid>> BucketInstanceToGuidMap;

	TWeakObjectPtr<UHB_BuildReplicationComponent> CachedReplicationComponent;

	FDelegateHandle AddedHandle;
	FDelegateHandle ChangedHandle;
	FDelegateHandle RemovedHandle;

	bool ShouldSkipDueToNetMode() const;

	UBuildingAssetDefinition* ResolveDefinition(const FPrimaryAssetId& AssetId) const;
	UHierarchicalInstancedStaticMeshComponent* EnsureBucket(const FHB_AssetVariantKey& Key, UStaticMesh* Mesh, const UBuildingAssetDefinition* Definition);
	UStaticMesh* ResolveStaticMesh(const FPrimaryAssetId& AssetId, int32 VariantBits, UBuildingAssetDefinition*& OutDefinition) const;

	void HandleItemAdded(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item);
	void HandleItemChanged(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item);
	void HandleItemRemoved(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item);

	void AddInstanceForItem(const FPlacedObjectItem& Item);
	void RemoveInstanceForGuid(const FGuid& InstanceId);
	void UpdateInstanceTransformForItem(const FPlacedObjectItem& Item, const FHB_InstanceHandle& Handle);
	void UnbindReplicationComponent();
};
