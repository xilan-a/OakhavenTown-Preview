// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "HB_PlacedActorInterface.generated.h"

class UStaticMesh;

/**
 * Marker interface for actors spawned by UHB_ActorLayoutRendererComponent.
 *
 * Implementing this interface lets the renderer:
 *  - Push the layout context (ObjectId / VariantBits / RuntimeState) into the actor on spawn.
 *  - Notify the actor of variant or runtime-state replication updates.
 *  - Allow the actor to participate in Demolish highlight by exposing its main static mesh.
 *
 * AHB_PlacedActorBase provides a default implementation. Custom actors may also implement
 * this interface directly without inheriting the base class.
 */
UINTERFACE(BlueprintType, MinimalAPI)
class UHB_PlacedActorInterface : public UInterface
{
	GENERATED_BODY()
};

class HOMELANDBUILDER_API IHB_PlacedActorInterface
{
	GENERATED_BODY()

public:
	/**
	 * 客户端 SpawnActor 之后立即调用，向 Actor 注入它在 Layout 中的身份与初始状态。
	 * 通常在此读取 InRuntimeState（不透明字节流）恢复 Actor 的运行时数据。
	 */
	UFUNCTION(BlueprintNativeEvent, Category="HomelandBuilder|PlacedActor")
	void OnPlacedFromLayout(const FGuid& ObjectId, int32 VariantBits, const TArray<uint8>& InRuntimeState);

	/** Layout 同步过来的 RuntimeState 发生变化时调用。 */
	UFUNCTION(BlueprintNativeEvent, Category="HomelandBuilder|PlacedActor")
	void OnRuntimeStateChanged(const TArray<uint8>& InRuntimeState);

	/** Layout 同步过来的 VariantBits 发生变化时调用。 */
	UFUNCTION(BlueprintNativeEvent, Category="HomelandBuilder|PlacedActor")
	void OnVariantChanged(int32 NewVariantBits);

	/** 在 ActorLayoutRenderer 即将销毁本 Actor 之前调用（如保存/扫尾）。 */
	UFUNCTION(BlueprintNativeEvent, Category="HomelandBuilder|PlacedActor")
	void OnRemovedFromLayout();

	/**
	 * 由本 Actor 实现：返回 Demolish 高亮使用的主 StaticMesh。
	 * 返回 nullptr 表示让外部回退到 UBuildingAssetDefinition.PreviewMesh。
	 */
	UFUNCTION(BlueprintNativeEvent, Category="HomelandBuilder|PlacedActor")
	UStaticMesh* GetHighlightStaticMesh() const;

	/**
	 * 由本 Actor 实现：在状态发生变化时由 Actor 自己调用，将当前自定义状态序列化为字节流。
	 * 上层（BuildModeSubsystem 或玩家代码）会把结果通过 RPC 上报给服务端，写回 FastArray，从而进入存档与同步。
	 */
	UFUNCTION(BlueprintNativeEvent, Category="HomelandBuilder|PlacedActor")
	TArray<uint8> CaptureRuntimeStateForSave() const;
};
