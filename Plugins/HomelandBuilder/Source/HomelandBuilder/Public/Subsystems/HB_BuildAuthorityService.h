// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Types/HB_CoreTypes.h"
#include "Types/HB_LayoutTypes.h"
#include "Types/HB_ParcelTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "HB_BuildAuthorityService.generated.h"

class APlayerController;
class AParcelRuntimeActor;
class UBuildingAssetDefinition;

DECLARE_MULTICAST_DELEGATE_FourParams(
	FOnAuthorityPlacementCommitted,
	APlayerController* /*Instigator*/,
	const AParcelRuntimeActor* /*Parcel*/,
	const FBuildAuthorityPlacementRequest& /*Request*/,
	int32 /*ServerRevision*/);

DECLARE_MULTICAST_DELEGATE_FourParams(
	FOnAuthorityPlacementRejected,
	APlayerController* /*Instigator*/,
	const FParcelId& /*ParcelId*/,
	const FPlacedObjectId& /*ObjectId*/,
	const FBuildResult& /*Result*/);

DECLARE_MULTICAST_DELEGATE_FiveParams(
	FOnAuthorityRemovalCommitted,
	APlayerController* /*Instigator*/,
	const AParcelRuntimeActor* /*Parcel*/,
	const FPlacedObjectRecord& /*RemovedRecord*/,
	int32 /*ServerRevision*/,
	const TArray<FPlacedObjectId>& /*RemovedAttachments*/);

DECLARE_MULTICAST_DELEGATE_FourParams(
	FOnAuthorityVariantCommitted,
	APlayerController* /*Instigator*/,
	const AParcelRuntimeActor* /*Parcel*/,
	const FBuildAuthorityVariantRequest& /*Request*/,
	int32 /*ServerRevision*/);

DECLARE_MULTICAST_DELEGATE_FourParams(
	FOnAuthorityMoveCommitted,
	APlayerController* /*Instigator*/,
	const AParcelRuntimeActor* /*Parcel*/,
	const FBuildAuthorityMoveRequest& /*Request*/,
	int32 /*ServerRevision*/);

/**
 * Server-side world subsystem responsible for re-validating client requested
 * build commands and applying them to the authoritative parcel state.
 *
 * Expected workflow:
 *   1. Client builds an FBuildAuthorityPlacementRequest from a UPlaceObjectBuildCommand and
 *      sends it via UHB_BuildRequestComponent's reliable Server RPC.
 *   2. Server obtains this subsystem and calls TryApplyPlacement / TryApplyRemoval / TryApplyVariantChange.
 *   3. The subsystem looks up the parcel via UHB_ParcelRegistry, runs ownership / revision /
 *      placement-rule / budget checks, and on success applies the change via the parcel actor.
 *   4. Failures return a FBuildResult; the request component is responsible for sending a
 *      ClientNotifyPlacementResult back to the requester so it can roll back local prediction.
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHB_BuildAuthorityService : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Attempts to apply a placement. Returns the final FBuildResult; OutServerRevision is filled with the parcel revision after the call. */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Authority")
	FBuildResult TryApplyPlacement(const FBuildAuthorityPlacementRequest& Request, APlayerController* Instigator, int32& OutServerRevision);

	/**
	 * 系统驱动的放置（没有玩家发起者）。用于 gameplay 系统自己往布局里塞对象，
	 * 例如 HBF 蔓延作物产果、野生作物自然生成。
	 *
	 * 与 TryApplyPlacement 的区别（其余完全一致，仍然走同一条 ServerAddItem + 事件广播路径）：
	 *   - 跳过 owner 校验（没有 Instigator，parcel 归谁不重要）；
	 *   - 跳过 revision 乐观锁（系统不是客户端预测，没有过期版本的概念）；
	 *   - 跳过建造背包扣费（系统凭空生成，不消耗玩家资源）。
	 * 放置规则（RequireSnap / 碰撞 / 边界）与 parcel 可编辑性检查**仍然执行**。
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Authority")
	FBuildResult TryApplySystemPlacement(const FBuildAuthorityPlacementRequest& Request, int32& OutServerRevision);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Authority")
	FBuildResult TryApplyRemoval(const FBuildAuthorityRemovalRequest& Request, APlayerController* Instigator, int32& OutServerRevision);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Authority")
	FBuildResult TryApplyVariantChange(const FBuildAuthorityVariantRequest& Request, APlayerController* Instigator, int32& OutServerRevision);

	/**
	 * Authority-only: Atomically update the transform of a placed object (Pickup & Move) (P1-1).
	 * Validates authority, instigator, parcel and ownership, updates transform in replication component,
	 * cascades to any attached children, and refreshes snap provider transforms in SnapRegistry.
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Authority")
	FBuildResult TryApplyMove(const FBuildAuthorityMoveRequest& Request, APlayerController* Instigator, int32& OutServerRevision);

	FBuildResult TryApplyMove(const FParcelId& ParcelId, const FPlacedObjectId& ObjectId, const FTransform& NewTransform, APlayerController* Instigator, int32& OutServerRevision);

	/**
	 * 专用服务器/服务端权威 SnapProvider 插槽注册 (P0-1)：解析 CDO 上的 SnapProviderComponent，避免专服无 Actor 导致吸附失效。
	 */
	static void RegisterSnapProviderFromCDO(class UHB_SnapRegistry* SnapReg, const FPrimaryAssetId& AssetId, const FTransform& Transform, const FPlacedObjectId& ObjectId);

	/**
	 * 读档/关卡初始化时恢复地皮所有物体在 SnapRegistry 中的 Provider 注册与 Socket 占用关系（Two-Pass）。
	 * Pass 1: 注册所有 Provider。
	 * Pass 2: 对带有 RequireSnap 的物体恢复 OccupySocket 占用（若为植物则同步绑定 OwningProviderId）。
	 */
	static void RestoreSocketsAndOccupancyForLayout(UWorld* World, const TArray<FPlacedObjectRecord>& PlacedObjects);

	/**
	 * Authority-only: Apply a runtime-state update on a placed object.
	 * Performs Parcel resolution + ownership checks, then writes the new RuntimeState bytes
	 * via UHB_BuildReplicationComponent::ServerUpdateRuntimeState.
	 * Returns Valid on success, OwnershipDenied / NotFound / UnknownParcel otherwise.
	 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Authority")
	FBuildResult TryApplyRuntimeStateUpdate(const FParcelId& ParcelId, const FPlacedObjectId& ObjectId, const TArray<uint8>& InRuntimeState, APlayerController* Instigator);

	FBuildResult TryApplyObjectVariantBits(
		const FParcelId& ParcelId,
		const FPlacedObjectId& ObjectId,
		int32 NewVariantBits,
		APlayerController* Instigator,
		bool bGameplayDriven = false);

	/** Per-world placement budget cost override (-1 = use UHB_BuildModeSettings::PlacementBudgetCost). Avoids CDO mutation in Multi-PIE / Demo worlds. */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Authority")
	void SetWorldPlacementBudgetCostOverride(int32 InCostOverride) { WorldPlacementBudgetCostOverride = InCostOverride; }

	/** Returns effective base placement budget cost for this world (before GlobalPlacementBudgetCostScale). */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Authority")
	int32 GetEffectiveBasePlacementBudgetCost() const;

	/**
	 * @param bSystemDriven 系统驱动移除（枯死作物清理、蔓延果实过期等）。为 true 时跳过 owner 校验，
	 *                      允许 Instigator 为 nullptr。其余流程不变。
	 */
	FBuildResult TryRemovePlacedObject(const FParcelId& ParcelId, const FPlacedObjectId& ObjectId, APlayerController* Instigator, bool bRefundToBackpack, FPlacedObjectRecord* OutRemovedRecord = nullptr, int32* OutServerRevision = nullptr, bool bSystemDriven = false);

	/**
	 * Authority-only access check shared by gameplay interactions that mutate a
	 * placed object without going through a build command (for example harvest).
	 * Resolves the parcel on the server and applies the same owner rule as build.
	 */
	bool CanPlayerModifyParcel(const FParcelId& ParcelId, APlayerController* Instigator) const;

	/** Sets or clears an external build/edit lock reason (e.g. business hours, settlement, mandatory vote). */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Authority")
	void SetExternalBuildEditLock(FName Reason, bool bLocked);

	/** Returns true when one or more external lock reasons currently block player build/edit mutations. */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Authority")
	bool IsExternalBuildEditLocked() const;

	/** Returns a human-readable message describing active external build/edit locks, or empty text if unlocked. */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Authority")
	FText GetExternalBuildEditLockReasonText() const;

	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Authority")
	bool HasAuthority() const;

	/** 尝试从有界缓存中获取此前已执行命令的快照结果（幂等性） */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Authority")
	bool TryGetCachedCommandResult(const FHB_BuildCommandId& CommandId, FHB_BuildCommandResult& OutResult) const;

	/** 存储已执行命令结果到有界缓存中 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Authority")
	void StoreCommandResult(const FHB_BuildCommandResult& Result);

	/** 清理命令结果缓存与审计轨迹 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Authority")
	void ClearCommandResultCache();

	/** 统一的高级命令执行入口，内置幂等缓存与事务补偿 */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Authority")
	FHB_BuildCommandResult ExecuteBuildCommand(const FHB_BuildCommandContext& Context, APlayerController* Instigator);

	/** 获取服务端命令审计流水 */
	const TArray<FHB_CommandAuditRecord>& GetCommandAuditTrail() const { return CommandAuditTrail; }

	static UHB_BuildAuthorityService* Get(const UObject* WorldContext);

	FOnAuthorityPlacementCommitted OnPlacementCommitted;

	/**
	 * 在服务端拆除一个 PlacedObject 之后广播。订阅者用来做级联 cleanup（如 HBF 拆 Soil 时
	 * 移除挂在它上面的 Plant）。
	 *
	 * RemovedAttachments：在 ServerRemoveItem **之前** 由 Authority 从 SnapRegistry 抓取的、被拆对象
	 * 作为 Provider 时挂在它身上的所有 attachment ObjectId 列表（race-free）。
	 *
	 * 重要：广播时被拆 Actor 已经 Destroy、SnapProviderComponent 已 EndPlay、SnapRegistry 上对应
	 * Provider 已被反注册。订阅者**不要**在回调里调 SnapRegistry::GetAttachmentsOfProvider /
	 * IsProviderRegistered 反查 attachments —— 那时数据已不可用。一律使用 payload 里的
	 * RemovedAttachments，必要时配合 subsystem 自己的反向索引兜底。
	 */
	FOnAuthorityRemovalCommitted OnRemovalCommitted;
	FOnAuthorityPlacementRejected OnPlacementRejected;
	FOnAuthorityVariantCommitted OnVariantCommitted;
	FOnAuthorityMoveCommitted OnMoveCommitted;

protected:
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
	AParcelRuntimeActor* FindParcelActor(const FParcelId& ParcelId) const;

	UBuildingAssetDefinition* ResolveAssetDefinition(const FPrimaryAssetId& AssetId) const;

	/** TryApplyPlacement / TryApplySystemPlacement 的共享实现。bSystemDriven 见 TryApplySystemPlacement 注释。 */
	FBuildResult ApplyPlacementInternal(const FBuildAuthorityPlacementRequest& Request, APlayerController* Instigator, bool bSystemDriven, int32& OutServerRevision);

	/** Applies common validation (ownership, revision, placement rules) and returns true if the request can proceed. */
	bool ValidatePlacementCommon(
		AParcelRuntimeActor* ParcelActor,
		APlayerController* Instigator,
		const FParcelId& ParcelId,
		const FPrimaryAssetId& AssetId,
		const FPlacedObjectId& ObjectId,
		const FBuildTransform& RequestedTransform,
		int32 VariantBits,
		int32 ClientRevision,
		bool bCheckRevision,
		bool bRunPlacementRules,
		FBuildResult& OutResult,
		bool bSkipOwnershipCheck = false) const;

	bool CheckOwnership(const FParcelDefinition& ParcelDefinition, APlayerController* Instigator) const;

	bool ValidateVariantBits(
		const UBuildingAssetDefinition* AssetDefinition,
		int32 VariantBits,
		bool bSystemDriven,
		bool bGameplayDriven,
		bool bIsPlacement,
		const FPlacedObjectId& ObjectId,
		FBuildResult& OutResult) const;

	bool ShouldRefundBudgetForRecord(const FPlacedObjectRecord& Record, bool bSystemDriven) const;
	bool ShouldRefundInventoryForRecord(const FPlacedObjectRecord& Record) const;

	struct FCommandCacheKey
	{
		FName PlayerOwnerKey = NAME_None;
		EHB_BuildCommandType CommandType = EHB_BuildCommandType::Place;
		FHB_BuildCommandId CommandId;

		bool operator==(const FCommandCacheKey& Other) const
		{
			return PlayerOwnerKey == Other.PlayerOwnerKey
				&& CommandType == Other.CommandType
				&& CommandId == Other.CommandId;
		}

		friend uint32 GetTypeHash(const FCommandCacheKey& Key)
		{
			return HashCombine(
				HashCombine(GetTypeHash(Key.PlayerOwnerKey), ::GetTypeHash(static_cast<uint8>(Key.CommandType))),
				GetTypeHash(Key.CommandId));
		}
	};

	struct FPlayerCommandCacheBucket
	{
		TMap<FCommandCacheKey, FHB_BuildCommandResult> Results;
		TArray<FCommandCacheKey> Order;
	};

	FName ResolveCommandCacheOwnerKey(APlayerController* Instigator) const;
	bool TryGetPartitionedCommandResult(
		APlayerController* Instigator,
		EHB_BuildCommandType CommandType,
		const FHB_BuildCommandId& CommandId,
		FHB_BuildCommandResult& OutResult) const;
	void StorePartitionedCommandResult(
		APlayerController* Instigator,
		EHB_BuildCommandType CommandType,
		const FHB_BuildCommandResult& Result);

	void RecordAudit(const FHB_BuildCommandId& CommandId, EHB_BuildCommandType CommandType, APlayerController* Instigator, const FParcelId& ParcelId, const FPlacedObjectId& ObjectId, int32 ServerRevision, bool bSuccess);

	TMap<FName, FPlayerCommandCacheBucket> PartitionedCommandCache;
	TArray<FName> PartitionedCommandPlayerOrder;
	TMap<FHB_BuildCommandId, FHB_BuildCommandResult> CommandResultCache;
	TArray<FHB_BuildCommandId> CommandResultOrder;
	TArray<FHB_CommandAuditRecord> CommandAuditTrail;
	TSet<FName> ExternalEditLockReasons;
	int32 WorldPlacementBudgetCostOverride = -1;
	static constexpr int32 MaxCommandResultCachePerPlayer = 64;
	static constexpr int32 MaxTrackedPlayersInCache = 128;
	static constexpr int32 MaxCommandResultCacheSize = 256;
	static constexpr int32 MaxCommandAuditTrailSize = 512;
};
