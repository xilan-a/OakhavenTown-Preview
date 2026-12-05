// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/HB_CoreTypes.h"
#include "Types/HB_SnapTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "HB_SnapRegistry.generated.h"

class AActor;

/**
 * 单个 SnapProvider 在 SnapRegistry 中的状态记录。
 *
 * - SocketLocalDefs：设计师在 BP 上配置的 socket 列表（局部坐标）。
 * - OwnerTransform：Provider Owner Actor 当前 World transform；用于把 SocketLocalDefs
 *   映射到世界坐标供查询。Provider 移动时可调用 RefreshProviderTransform 更新。
 * - OccupiedBy[i]：第 i 个 socket 当前占用者的 PlacedObjectId（无效 GUID 表示空闲）。
 * - OwnerActor：弱引用 Provider Actor，便于 cascade remove 时反查。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_SnapSocketOccupants
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FPlacedObjectId> Occupants;
};

USTRUCT()
struct HOMELANDBUILDER_API FHB_SnapProviderEntry
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FHB_SnapSocket> SocketLocalDefs;

	UPROPERTY()
	FTransform OwnerTransform = FTransform::Identity;

	UPROPERTY()
	TArray<FHB_SnapSocketOccupants> OccupiedBy;

	UPROPERTY()
	TMap<int32, FDateTime> SocketLocks;

	UPROPERTY()
	TMap<int32, FGuid> SocketLockOwners;

	UPROPERTY()
	TArray<FTransform> CachedSocketWorldTransforms;

	UPROPERTY()
	TArray<FVector> CachedSocketWorldNormals;

	UPROPERTY()
	float MaxSocketRadius = 0.0f;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> OwnerActor;
};

/**
 * UHB_SnapRegistry — 全局吸附+占位中心。
 *
 * 这是 Soil/桌子/书架/Parcel 等基座资产的中心注册表。所有 RequireSnap 的附件资产
 * (Plant、装饰品、花盆) 通过查 Registry 解析「我应该贴附到哪个具体的 socket」。
 *
 * 设计要点：
 *   1) 一基座 N 槽位：通过 FHB_SnapProviderEntry::SocketLocalDefs[] 表达多 socket。
 *   2) 8 方向匹配：FindCompatibleSocket 接收 EHB_AttachDirection，仅当 socket LocalRotation
 *      投出的「面法线」与 RequiredDirection 匹配时命中（简化实现：仅按 ±Z/±X/±Y 6 方向 + 2 local）。
 *   3) Tag 过滤：socket.CategoryTag 必须等于 RequiredCategoryTag 才能匹配。
 *   4) 占位：OccupySocket / ReleaseSocket 由 SnapTargetComponent 或 Authority 路径管理。
 *
 * Provider 注册时机：
 *   - Actor 上挂 UHB_SnapProviderComponent，BeginPlay/OnPlacedFromLayoutNative 时注册。
 *   - 服务端 Authority 路径下也由 HandleAuthorityPlacementCommitted 调用 (后续 Task 5)。
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHB_SnapRegistry : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** 静态访问辅助：通过任意 WorldContextObject 获取本世界的 SnapRegistry。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Snap", meta=(WorldContext="WorldContextObject"))
	static UHB_SnapRegistry* Get(const UObject* WorldContextObject);

	// ==================== Provider 注册 ====================

	/**
	 * 注册一个 SnapProvider。重复注册同一 ProviderId 会覆盖旧记录（保留 OccupiedBy 数组对应位）。
	 * @param ProviderId      Provider 全局唯一 GUID（建议用 Actor 的 PlacedObjectId）。
	 * @param OwnerTransform  Provider Owner 的当前世界 Transform，用于 socket local→world 映射。
	 * @param Sockets         设计师在 Provider 上配置的 socket 列表。
	 * @param OwnerActor      Provider Owner Actor（仅做弱引用，不影响生命周期）。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	void RegisterProvider(const FGuid& ProviderId, const FTransform& OwnerTransform, const TArray<FHB_SnapSocket>& Sockets, AActor* OwnerActor = nullptr);

	/** Provider 位置/朝向变化时刷新缓存的 OwnerTransform，不动 OccupiedBy。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	void RefreshProviderTransform(const FGuid& ProviderId, const FTransform& NewOwnerTransform);

	/** 注销 Provider。所有 socket 上的 OccupiedBy 一并清空（调用方自行处理 cascade remove）。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	bool UnregisterProvider(const FGuid& ProviderId);

	/** 批量注销地皮内所有对象的吸附占用与 Provider 记录（用于 ServerReplaceLayout 与 AParcelRuntimeActor::EndPlay）。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	void UnregisterParcelObjects(const TArray<FPlacedObjectId>& ObjectIds);

	/** Provider 是否已注册。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Snap")
	bool IsProviderRegistered(const FGuid& ProviderId) const;

	// ==================== Socket 查询 ====================

	/**
	 * 查找最近的兼容 socket（满足 CategoryTag + AttachDirection）。
	 *
	 * 算法：遍历所有 Provider，对每个 socket：
	 *   1) socket.CategoryTag != RequiredCategoryTag → 跳过
	 *   2) socket 在世界中的 attach normal（=「附件应贴附的方向」）必须等于 RequiredDirection
	 *      （Down/Up/N/S/E/W：world space 静态向量；Forward/Back：用 socket WorldRotation.Vector()）
	 *   3) 把放置点 WorldLocation 沿 -RequiredDirection 投影到 socket 平面后距离 ≤ SearchDistance
	 *   4) 在所有候选中选距离最小的
	 *
	 * @return 命中则填充 OutHandle 与 OutSocketWorldTransform，返回 true。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	bool FindCompatibleSocket(
		const FVector& WorldLocation,
		EHB_AttachDirection RequiredDirection,
		FGameplayTag RequiredCategoryTag,
		float SearchDistance,
		FHB_SnapSocketHandle& OutHandle,
		FTransform& OutSocketWorldTransform) const;

	/**
	 * 查找最近的空闲且兼容的 socket。
	 * 在遍历时跳过被其他对象占用的 socket，但允许同一个 AllowedExistingAttacher 命中（编辑重放置场景）。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	bool FindCompatibleFreeSocket(
		const FVector& WorldLocation,
		EHB_AttachDirection RequiredDirection,
		FGameplayTag RequiredCategoryTag,
		float SearchDistance,
		const FPlacedObjectId& AllowedExistingAttacher,
		FHB_SnapSocketHandle& OutHandle,
		FTransform& OutSocketWorldTransform) const;

	/**
	 * 在指定 Provider 上查找第一个空闲且匹配指定 CategoryTag 的插槽。
	 * 用于多槽位花盆/种植箱在播种时定位具体空闲插槽 (P1-3)。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	bool FindCompatibleFreeSocketOnProvider(
		const FGuid& ProviderId,
		EHB_AttachDirection RequiredDirection,
		FGameplayTag RequiredCategoryTag,
		const FPlacedObjectId& AllowedExistingAttacher,
		FHB_SnapSocketHandle& OutHandle,
		FTransform& OutSocketWorldTransform) const;

	/**
	 * 收集所有「类别匹配 + 方向匹配 + 当前空闲」的 socket 句柄。
	 *
	 * 与 FindCompatibleFreeSocket 的区别：后者只返回**最近的一个**，本函数返回**全部候选**，
	 * 供调用方自行随机/加权挑选。用例：蔓延作物在相邻空 Soil 上产果、野生作物自然生成。
	 *
	 * @param RequiredCategoryTag 必填。socket.CategoryTag 必须精确匹配。
	 * @param RequiredDirection   附件期望基座所在方向（Plant on Soil = Down）。
	 * @param Center              半径查询中心。Radius <= 0 时忽略。
	 * @param Radius              查询半径（cm）。<= 0 表示不限距离（全世界）。
	 * @param OutHandles          输出，按与 Center 的距离升序排列。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	void QueryFreeSockets(
		FGameplayTag RequiredCategoryTag,
		EHB_AttachDirection RequiredDirection,
		const FVector& Center,
		float Radius,
		TArray<FHB_SnapSocketHandle>& OutHandles) const;

	/** 获取指定 socket 的当前占用者。若已被占用且有效，返回 true 并填充 OutOccupant。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Snap")
	bool GetSocketOccupant(const FHB_SnapSocketHandle& Handle, FPlacedObjectId& OutOccupant) const;

	/** 获取指定 socket 的全部占用者（适用于 SharedMultiple 插槽）。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Snap")
	bool GetSocketOccupants(const FHB_SnapSocketHandle& Handle, TArray<FPlacedObjectId>& OutOccupants) const;

	/** 取 socket 的当前世界 transform。失败返回 false（句柄无效或 Provider 已注销）。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Snap")
	bool GetSocketWorldTransform(const FHB_SnapSocketHandle& Handle, FTransform& OutWorldTransform) const;

	/** 获取指定 socket 的局部定义配置（包含 bConstrainYaw 等）。失败返回 false。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Snap")
	bool GetSocketDefinition(const FHB_SnapSocketHandle& Handle, FHB_SnapSocket& OutSocket) const;

	// ==================== 占位 ====================

	/** 是否被占用（非空 PlacedObjectId）。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Snap")
	bool IsSocketOccupied(const FHB_SnapSocketHandle& Handle) const;

	/** 占用 socket。已被 *其他* PlacedObjectId 占用时返回 false；已被同 PlacedObjectId 占用视为成功（幂等）。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	bool OccupySocket(const FHB_SnapSocketHandle& Handle, const FPlacedObjectId& AttachedObjectId);

	/** 登记待绑定占用（客户端 FastArray 乱序到达、子物体先于父 Provider 注册时缓存，待父 Provider 注册后自动重放）。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	void RegisterPendingOccupancy(const FHB_SnapSocketHandle& Handle, const FPlacedObjectId& AttachedObjectId);

	/**
	 * 释放 socket。AttachedObjectId 不匹配占用者时返回 false（防止误释放）。
	 * 传入 invalid PlacedObjectId 表示无视占用者强制释放（cascade remove 用）。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	bool ReleaseSocket(const FHB_SnapSocketHandle& Handle, const FPlacedObjectId& AttachedObjectId);

	/** 全局释放指定 AttachedObjectId 所占用的任意 Socket。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	bool ReleaseAttachment(const FPlacedObjectId& AttachedObjectId);

	/** 短事务锁定 Socket（秒级短锁），超时自动释放。仅服务端执行。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	bool TryAcquireSocketLock(const FHB_SnapSocketHandle& Handle, const FGuid& LockOwnerId, float LockDurationSeconds = 1.0f);

	/** 显式释放 Socket 事务锁。 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	bool ReleaseSocketLock(const FHB_SnapSocketHandle& Handle, const FGuid& LockOwnerId);

	/** Socket 当前是否处于有效事务锁定状态。若传入 IgnoredOwnerId，则持有锁的该 Owner 不会被判定为被锁定。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Snap")
	bool IsSocketLocked(const FHB_SnapSocketHandle& Handle, const FGuid& IgnoredOwnerId = FGuid()) const;

	/** 服务端与 Ghost 预览共用的纯候选查询逻辑 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	void QuerySnapCandidates(const FHB_SnapQuery& Query, TArray<FHB_SnapCandidate>& OutCandidates) const;

	/** 纯静态函数查询接口，接收 Provider 列表并按严格准则排序输出候选 */
	static void QuerySnapCandidatesPure(
		const FHB_SnapQuery& Query,
		const TMap<FGuid, FHB_SnapProviderEntry>& InProviders,
		TArray<FHB_SnapCandidate>& OutCandidates);

	/**
	 * 取 Provider 当前所有占用者的 PlacedObjectId（用于运行时业务，例如 hover prompt、收获判断、
	 * 放置规则校验等）。
	 *
	 * !! 反面警告 !!
	 * **不要**在 UHB_BuildAuthorityService::OnRemovalCommitted 回调里调用这个接口！
	 *
	 * 拆除路径的真实事件链：
	 *   ServerRemoveItem
	 *     └─ OnItemRemoved.Broadcast (sync)
	 *          └─ ActorLayoutRenderer::HandleItemRemoved
	 *               └─ DespawnActor → Actor::EndPlay
	 *                    └─ UHB_SnapProviderComponent::EndPlay
	 *                         └─ SnapRegistry::UnregisterProvider   ← attachments 在这里就丢了
	 *   OnRemovalCommitted.Broadcast                                  ← 此时 GetAttachmentsOfProvider 返回空
	 *
	 * 正确做法：使用 OnRemovalCommitted payload 里的 RemovedAttachments 参数（由 Authority 在
	 * ServerRemoveItem 之前 snapshot 写入），它是 race-free 的。
	 *
	 * 这个接口返回的是 SnapRegistry 的**实时状态**，只在 Provider 仍然存活的时刻调用才有意义。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	void GetAttachmentsOfProvider(const FGuid& ProviderId, TArray<FPlacedObjectId>& OutAttached) const;

	/** 获取指定 Provider 上直接挂载在匹配 CategoryTag 槽位（仅直接子节点，不递归结构邻居）的占用者。 */
	void GetDirectAttachmentsByCategoryTags(
		const FGuid& ProviderId,
		const FGameplayTagContainer& AllowedCategoryTags,
		TArray<FPlacedObjectId>& OutAttached) const;

	/**
	 * 按附件对象 id 反查并释放它在 Provider 上的占用槽位。
	 *
	 * 使用场景：Plant cascade remove 时只知道 PlantObjectId（= AttachedId）和 OwningProviderId，
	 * 不知道具体 SocketIndex；本 helper 在 ProviderEntries[ProviderId].OccupiedBy 数组里
	 * 扫描 == AttachedId 的项并清空。
	 *
	 * @return 释放成功（找到并清空了一个或多个 socket）返回 true。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Snap")
	bool ReleaseSocketByAttachment(const FGuid& ProviderId, const FPlacedObjectId& AttachedObjectId);

	/** 取 Provider 的 Owner Actor 弱引用（如果还活着）。Plant 的 Fine 物理 sweep ignore Provider Actor 时使用。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Snap")
	AActor* GetProviderOwnerActor(const FGuid& ProviderId) const;

	/** 获取 Provider 的当前世界 Transform。在无 Actor 实体（如专服环境）时依然有效 (P0-1)。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Snap")
	bool TryGetProviderTransform(const FGuid& ProviderId, FTransform& OutTransform) const;

	/** Provider 数量（测试与调试用）。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Snap")
	int32 GetProviderCount() const { return ProviderEntries.Num(); }

protected:
	//~ Begin USubsystem Interface
	virtual void Deinitialize() override;
	//~ End USubsystem Interface

private:
	/** Provider 总表，键为 ProviderId GUID。 */
	UPROPERTY(Transient)
	TMap<FGuid, FHB_SnapProviderEntry> ProviderEntries;

	/** 待绑定占用队列：键为尚未注册的 ProviderId，值为 (SocketIndex, AttachedObjectId) 列表。 */
	TMap<FGuid, TArray<TPair<int32, FPlacedObjectId>>> PendingOccupancies;

	/** 统一的 Socket 查找逻辑，支持可选的占用校验 */
	bool FindBestCompatibleSocket(
		const FVector& WorldLocation,
		EHB_AttachDirection RequiredDirection,
		FGameplayTag RequiredCategoryTag,
		float SearchDistance,
		bool bCheckOccupancy,
		const FPlacedObjectId& AllowedExistingAttacher,
		FHB_SnapSocketHandle& OutHandle,
		FTransform& OutSocketWorldTransform,
		const FRotator& QueryRotation = FRotator::ZeroRotator) const;
};
