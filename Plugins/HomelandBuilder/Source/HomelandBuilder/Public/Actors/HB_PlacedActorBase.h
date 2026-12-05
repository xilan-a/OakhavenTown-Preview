// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "GameFramework/Actor.h"
#include "Ports/HB_PlacedActorInterface.h"
#include "UObject/ScriptInterface.h"
#include "HB_PlacedActorBase.generated.h"

class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;

DECLARE_MULTICAST_DELEGATE_ThreeParams(FHB_OnPlacedFromLayoutNative, const FGuid& /*ObjectId*/, int32 /*VariantBits*/, const TArray<uint8>& /*RuntimeState*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FHB_OnVariantChangedNative, int32 /*NewVariantBits*/);

/**
 * 所有「可建造可交互」家具/物体的 C++ 基类。
 *
 * 和 AParcelRuntimeActor 类似：在 C++ 层提供一组通用组件与默认实现，BP 子类只需关心自定义业务逻辑。
 *  - SceneRoot：根组件，所有子组件挂接点。
 *  - RootMeshComponent：默认显示用 StaticMeshComponent，碰撞预设由资产 CollisionProfileName 注入。
 *
 * 默认实现 IHB_PlacedActorInterface：
 *  - OnPlacedFromLayout：缓存 ObjectId/VariantBits/RuntimeState 并广播 BP 事件。
 *  - OnRuntimeStateChanged / OnVariantChanged / OnRemovedFromLayout：缓存最新值后广播 BP 事件，子类按需覆盖。
 *  - GetHighlightStaticMesh：返回 RootMeshComponent->GetStaticMesh()，便于 Demolish 高亮直接复用主 Mesh。
 *  - CaptureRuntimeStateForSave：默认返回当前缓存 RuntimeState，子类应覆盖以序列化业务状态。
 *
 * 客户端本地 Spawn 模式：本 Actor 默认不开启 Replicates；若需要服务端复制状态，请在子类设置 SetReplicates(true)。
 */
UCLASS(BlueprintType, Blueprintable, ClassGroup=("HomelandBuilder"))
class HOMELANDBUILDER_API AHB_PlacedActorBase : public AActor, public IHB_PlacedActorInterface
{
	GENERATED_BODY()

public:
	AHB_PlacedActorBase();

	//~ Begin IHB_PlacedActorInterface
	virtual void OnPlacedFromLayout_Implementation(const FGuid& InObjectId, int32 InVariantBits, const TArray<uint8>& InRuntimeState) override;
	virtual void OnRuntimeStateChanged_Implementation(const TArray<uint8>& InRuntimeState) override;
	virtual void OnVariantChanged_Implementation(int32 InNewVariantBits) override;
	virtual void OnRemovedFromLayout_Implementation() override;
	virtual UStaticMesh* GetHighlightStaticMesh_Implementation() const override;
	virtual TArray<uint8> CaptureRuntimeStateForSave_Implementation() const override;
	//~ End IHB_PlacedActorInterface

	virtual void OnConstruction(const FTransform& Transform) override;

#if WITH_EDITOR
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;
#endif

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|PlacedActor")
	const FGuid& GetPlacedObjectId() const { return PlacedObjectId; }

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|PlacedActor")
	void SetPlacedObjectId(const FGuid& InId) { PlacedObjectId = InId; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|PlacedActor")
	int32 GetCachedVariantBits() const { return CachedVariantBits; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|PlacedActor")
	const TArray<uint8>& GetCachedRuntimeState() const { return CachedRuntimeState; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|PlacedActor")
	USceneComponent* GetSceneRoot() const { return SceneRoot; }

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|PlacedActor")
	UStaticMeshComponent* GetRootMeshComponent() const { return RootMeshComponent; }

	FHB_OnPlacedFromLayoutNative OnPlacedFromLayoutNative;
	FHB_OnVariantChangedNative OnVariantChangedNative;

	/** BP 事件：OnPlacedFromLayout 触发后调用。 */
	UFUNCTION(BlueprintImplementableEvent, Category="HomelandBuilder|PlacedActor", meta=(DisplayName="On Placed From Layout"))
	void K2_OnPlacedFromLayout(const FGuid& InObjectId, int32 InVariantBits, const TArray<uint8>& InRuntimeState);

	/** BP 事件：OnRuntimeStateChanged 触发后调用。 */
	UFUNCTION(BlueprintImplementableEvent, Category="HomelandBuilder|PlacedActor", meta=(DisplayName="On Runtime State Changed"))
	void K2_OnRuntimeStateChanged(const TArray<uint8>& InRuntimeState);

	/** BP 事件：OnVariantChanged 触发后调用。 */
	UFUNCTION(BlueprintImplementableEvent, Category="HomelandBuilder|PlacedActor", meta=(DisplayName="On Variant Changed"))
	void K2_OnVariantChanged(int32 InNewVariantBits);

	/** BP 事件：OnRemovedFromLayout 触发后调用。 */
	UFUNCTION(BlueprintImplementableEvent, Category="HomelandBuilder|PlacedActor", meta=(DisplayName="On Removed From Layout"))
	void K2_OnRemovedFromLayout();

protected:
	/** 根 SceneComponent，所有子组件的挂接点。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|PlacedActor")
	TObjectPtr<USceneComponent> SceneRoot;

	/** 主显示用 StaticMeshComponent，Demolish 高亮也以此为基准。 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="HomelandBuilder|PlacedActor")
	TObjectPtr<UStaticMeshComponent> RootMeshComponent;

	/** 在 Layout 中的 ObjectId（来自 FastArray Item.InstanceId；关卡直接摆放时由编辑器自动生成并随关卡持久化）。 */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="HomelandBuilder|PlacedActor")
	FGuid PlacedObjectId;

	/** 最近一次同步的 VariantBits。 */
	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|PlacedActor")
	int32 CachedVariantBits = 0;

	/** 最近一次同步的 RuntimeState 字节流。 */
	UPROPERTY(Transient, BlueprintReadOnly, Category="HomelandBuilder|PlacedActor")
	TArray<uint8> CachedRuntimeState;
};
