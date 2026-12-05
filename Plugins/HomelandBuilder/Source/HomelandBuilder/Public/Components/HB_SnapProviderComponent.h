// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "Types/HB_SnapTypes.h"
#include "HB_SnapProviderComponent.generated.h"

class UHB_SnapRegistry;
class UHB_SnapSocketMarkerComponent;

/**
 * UHB_SnapProviderComponent — 把宿主 Actor 标记为「吸附基座」。
 *
 * 设计师在 Actor BP 上挂这个组件，并优先添加可在视口中拖动的 UHB_SnapSocketMarkerComponent；
 * 对旧资产仍兼容 Sockets[] 数组。BeginPlay 自动注册到 UHB_SnapRegistry，
 * 销毁时自动注销。RequireSnap 资产（Plant、装饰品等）的放置规则会查 Registry 命中其 socket。
 *
 * 多 socket：推荐添加多个 Marker 组件并在视口摆放（桌面座位 / 书架挂点）。
 * 只有当宿主不存在 Marker 时才读取旧的 Sockets[] 数组。
 *
 * 命名约定：宿主若是 AHB_PlacedActorBase（建造系统的 placed actor），ProviderId 用其 PlacedObjectId.Value，
 * 这样在 Authority 层（HB_BuildAuthorityService）和客户端 Renderer 之间保持一致；
 * 否则首次 BeginPlay 分配 NewGuid（仅本地 fallback，建议生产用 PlacedActorBase）。
 */
UCLASS(ClassGroup=(HomelandBuilder), meta=(BlueprintSpawnableComponent))
class HOMELANDBUILDER_API UHB_SnapProviderComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHB_SnapProviderComponent();

	/**
	 * 旧版 socket 列表。宿主没有 UHB_SnapSocketMarkerComponent 时才会读取本数组。
	 *
	 * Soil 一般 1 个 socket：LocalOffset=(0,0,SoilHeight), CategoryTag=Surface.Soil。
	 * 桌面通常 4 个 socket：四个角（LocalOffset 不同），CategoryTag=Surface.Table。
	 * 墙挂 socket：LocalRotation=(Pitch=90°)，让 socket Z 轴指向 +X（墙的法线）。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Snap",
		meta=(TitleProperty="CategoryTag", ToolTip="兼容旧资产的坐标数组。若 Actor 上存在 HB Snap Socket Marker 组件，本数组不会参与运行时吸附。"))
	TArray<FHB_SnapSocket> Sockets;

	/**
	 * 解析当前有效 socket。若存在 Marker 组件，则按 SocketOrder/组件名稳定排序并返回 Marker 配置；
	 * 否则返回旧版 Sockets 数组。
	 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Snap",
		meta=(ToolTip="返回运行时实际使用的 Socket。存在 HB Snap Socket Marker 时会覆盖旧坐标数组。"))
	TArray<FHB_SnapSocket> GetResolvedSockets() const;

	/** 当前已注册的 ProviderId（注册前为 invalid）。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Snap")
	const FGuid& GetProviderId() const { return CachedProviderId; }

	/**
	 * 强制刷新本组件在 SnapRegistry 中的注册（重新计算 ProviderId / 上传最新 OwnerTransform / Sockets）。
	 * 在 OnPlacedFromLayoutNative 时调用，处理 Authority 层晚于 BeginPlay 注入 PlacedObjectId 的场景。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	void RefreshRegistration();

	/** 仅刷新世界 transform（高频调用走这个，比 RefreshRegistration 便宜）。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	void RefreshTransform();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	/** 已注册到 Registry 的 ProviderId 缓存。Unregister 时用其反查。 */
	UPROPERTY(Transient)
	FGuid CachedProviderId;

	/**
	 * 解析当前应当使用的 ProviderId：
	 *   - Owner 是 AHB_PlacedActorBase 且 PlacedObjectId 有效 → 用 PlacedObjectId.Value
	 *   - 否则 → 若 CachedProviderId 已有就保留；否则 NewGuid
	 */
	FGuid ResolveDesiredProviderId() const;

	/** 取宿主 Actor 的世界 transform，作为 SnapRegistry.OwnerTransform 入参。 */
	FTransform ResolveOwnerWorldTransform() const;

	UHB_SnapRegistry* GetSnapRegistry() const;

	/**
	 * 监听 Owner 是 PlacedActorBase 时的 OnPlacedFromLayoutNative，
	 * Authority 注入 PlacedObjectId 后立刻 RefreshRegistration（让 SoilId 与 Authority 同步）。
	 */
	void HandleOwnerPlacedFromLayout(const FGuid& InObjectId, int32 InVariantBits, const TArray<uint8>& InRuntimeState);

	FDelegateHandle PlacedFromLayoutHandle;
};
