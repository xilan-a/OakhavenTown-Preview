// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "Containers/Map.h"
#include "Types/HB_CoreTypes.h"
#include "UObject/PrimaryAssetId.h"
#include "HB_ActorLayoutRendererComponent.generated.h"

class AActor;
class UBuildingAssetDefinition;
class UHB_BuildReplicationComponent;
class UMaterialInterface;
class UStaticMesh;
struct FPlacedObjectItem;

/**
 * Companion to UHB_InstancedLayoutRendererComponent that handles assets whose
 * UBuildingAssetDefinition.RenderMode == Actor.
 *
 * Behaviour:
 *  - Skipped on dedicated servers by default (no client-side actor proxies on the server).
 *  - Listens to the same UHB_BuildReplicationComponent FastArray events as the ISM renderer
 *    but only acts on items whose definition is Actor-mode.
 *  - On Add: SpawnActor<ActorClass> at the item transform, push (ObjectId, VariantBits, RuntimeState)
 *    via IHB_PlacedActorInterface::OnPlacedFromLayout.
 *  - On Change: forwards transform / variant / runtime-state updates to the spawned actor.
 *  - On Remove: notifies the actor via OnRemovedFromLayout, then Destroy().
 */
UCLASS(BlueprintType, ClassGroup=("HomelandBuilder"), meta=(BlueprintSpawnableComponent))
class HOMELANDBUILDER_API UHB_ActorLayoutRendererComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHB_ActorLayoutRendererComponent();

	//~ Begin UActorComponent
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	//~ End

	/** Wires this renderer to the given replication component. Idempotent. */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Rendering")
	void BindToReplicationComponent(UHB_BuildReplicationComponent* InReplicationComponent);

	/** Destroys all spawned actors and resets the index map. */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Rendering")
	void ResetRendering();

	/** Returns the spawned actor for a given placed-object id, or nullptr if none. */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Rendering")
	AActor* FindSpawnedActor(const FGuid& PlacedObjectId) const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Rendering")
	int32 GetSpawnedActorCount() const { return SpawnedActors.Num(); }

#if WITH_DEV_AUTOMATION_TESTS
	/** 测试专用：跳过 AssetManager 解析路径，直接用给定 Definition + Item 触发 Spawn。 */
	void TestSpawnActorForItemWithDefinition(class UBuildingAssetDefinition* InDefinition, const FPlacedObjectItem& Item);
	/** 测试专用：跳过 AssetManager 解析路径，直接更新已 Spawn 的 Actor。 */
	void TestUpdateActorForItem(const FPlacedObjectItem& Item, bool bForceNotifyVariant, bool bForceNotifyRuntimeState);
	/** 测试专用：调用内部 Despawn 逻辑。 */
	void TestDespawnActor(const FGuid& InstanceId);
#endif

protected:
	/** Whether dedicated-server contexts should be skipped entirely. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="HomelandBuilder|Rendering", meta=(ToolTip="勾选后，专用服务器上不 SpawnActor（节省资源；状态同步仍走 FastArray）。一般保持默认勾选。"))
	bool bSkipOnDedicatedServer = true;

private:
	struct FHB_CachedRenderedItemState
	{
		FTransform Transform = FTransform::Identity;
		FHB_SnapSocketHandle AttachedSocketHandle;
		uint32 VariantBits = 0;
		TArray<uint8> RuntimeState;
		TWeakObjectPtr<UStaticMesh> BaselineMesh;
		TArray<TWeakObjectPtr<UMaterialInterface>> BaselineOverrideMaterials;
		bool bBaselineCaptured = false;
		bool bValid = false;
	};

	/** Map InstanceId -> spawned actor weak pointer. */
	UPROPERTY(Transient)
	TMap<FGuid, TWeakObjectPtr<AActor>> SpawnedActors;

	/** 一次性索引关卡预摆 PlacedActor，避免 SpawnActorForItem 每次全图 O(N^2) TActorIterator (P1-18)。 */
	TMap<FGuid, TWeakObjectPtr<AActor>> UnclaimedLevelActors;
	bool bLevelActorIndexBuilt = false;

	/** 缓存每个已生成对象的上一次 Transform / AttachedSocketHandle / Variant / RuntimeState，避免无变更时重跑 Snap/MID 分配 (P1-18)。 */
	TMap<FGuid, FHB_CachedRenderedItemState> CachedItemStates;

	TWeakObjectPtr<UHB_BuildReplicationComponent> CachedReplicationComponent;

	FDelegateHandle AddedHandle;
	FDelegateHandle ChangedHandle;
	FDelegateHandle RemovedHandle;

	bool ShouldSkipDueToNetMode() const;
	void EnsureLevelActorIndex(UWorld* World);

	UBuildingAssetDefinition* ResolveDefinition(const FPrimaryAssetId& AssetId) const;
	UClass* ResolveActorClass(const UBuildingAssetDefinition& Definition) const;

	void HandleItemAdded(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item);
	void HandleItemChanged(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item);
	void HandleItemRemoved(UHB_BuildReplicationComponent* InComponent, const FPlacedObjectItem& Item);

	void SpawnActorForItem(const FPlacedObjectItem& Item);
	void UpdateActorForItem(const FPlacedObjectItem& Item, AActor* SpawnedActor, bool bForceNotifyVariant, bool bForceNotifyRuntimeState);
	void DespawnActorForGuid(const FGuid& InstanceId);
	void UnbindReplicationComponent();

	/** Dispatches IHB_PlacedActorInterface events to a spawned actor while tolerating UHT
	 * registration quirks (when the implementing class only provides a `_Implementation` override
	 * via plain C++ inheritance, the standard Execute_* path can fail to reach the override). */
	static void NotifyOnPlacedFromLayout(AActor* Actor, const FPlacedObjectItem& Item);
	static void NotifyOnRuntimeStateChanged(AActor* Actor, const TArray<uint8>& RuntimeState);
	static void NotifyOnVariantChanged(AActor* Actor, int32 VariantBits);
	static void NotifyOnRemovedFromLayout(AActor* Actor);

	/**
	 * 把 Definition 中匹配 VariantBits 的变体的 MeshOverride / MaterialOverride / Tint 应用到 AHB_PlacedActorBase
	 * 子类的 RootMeshComponent（或首个 StaticMeshComponent）上。供 Spawn / Variant 变化时调用。
	 *  - 如果变体没有 MeshOverride，回落到 Definition.PreviewMesh（仅当 Actor 当前没有 Mesh 时设置，避免覆盖蓝图默认）。
	 *  - 切换离开 MaterialOverride 时先还原 CDO / Mesh 默认材质槽；若变体指定了非白色 Tint，则创建动态材质实例施加染色。
	 */
	static void ApplyVariantOverridesToActor(
		AActor* Actor,
		const UBuildingAssetDefinition* Definition,
		int32 VariantBits,
		const FHB_CachedRenderedItemState* BaselineState = nullptr);
};
