// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Types/HB_CoreTypes.h"
#include "GameplayTagContainer.h"
#include "UObject/PrimaryAssetId.h"
#include "HB_ParcelTypes.generated.h"

UENUM(BlueprintType)
enum class EHB_ParcelLifecycleStage : uint8
{
	Unloaded,
	Loaded,
	Ready,
	AuthorityReady,
	PresentationReady
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FParcelBoundaryPoint
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="地皮边界顶点的 XY 平面坐标（厘米，UE 默认单位）。"))
	FVector2D Position = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="顶点高度，相对地皮原点的 Z 偏移。一般保留默认 0 即可。"))
	float Height = 0.f;
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FParcelBoundaryPolygon
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="按顺序排列的边界顶点列表（顺时针或逆时针均可）。"))
	TArray<FParcelBoundaryPoint> Points;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="是否闭合多边形。一般地皮均闭合；开放仅用于特殊路径状边界。"))
	bool bClosed = true;
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FParcelRoomDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="房间唯一名（在地皮内唯一）。"))
	FName RoomId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="UI 中显示给玩家的房间名（如 客厅、卧室）。"))
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(Categories="HomelandBuilder.Room", ToolTip="房间分类 Tag，可用于规则过滤（如限制特定家具只能进卧室）。"))
	FGameplayTagContainer RoomTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本房间提供的插槽名集合（指向 Sockets 列表中的 SocketName）。"))
	TArray<FName> SocketNames;
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FParcelSocketDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="插槽名（在地皮内唯一）。"))
	FName SocketName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(Categories="HomelandBuilder.Socket", ToolTip="插槽分类 Tag，匹配资产 AllowedSocketTags 决定能否挂载。"))
	FGameplayTag SocketTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="插槽相对地皮原点的局部 Transform。"))
	FBuildTransform LocalTransform;
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FParcelRuntimeState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="地皮当前生命周期阶段。"))
	EHB_ParcelLifecycleStage LifecycleStage = EHB_ParcelLifecycleStage::Loaded;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="所属地皮 Id。"))
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="当前建造阶段：Idle 空闲 / Previewing 预览中 / Committing 提交中 / Placed 已放置 / Removing 移除中。"))
	EBuildState BuildState = EBuildState::Idle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本地皮当前是否允许编辑（false 时所有放置/移除/变体切换会被拒绝）。默认 true，保留 false 给封场或建造冷却等场景。"))
	bool bEditable = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="预算剩余值（按建造成本扣减）。0 表示已用完，无法继续放置。"))
	int32 BudgetRemaining = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="预算上限（一般等于 ParcelDefinition.BudgetLimit，加载后会同步过来）。"))
	int32 BudgetTotal = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="布局修订号，每次成功放置/移除/切变体后自增，用于网络乐观锁。"))
	int32 Revision = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="运行时状态修订号（独立于布局修订号）。"))
	int32 RuntimeStateRevision = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="最新布局快照的校验散列值。"))
	int64 LayoutSnapshotHash = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(Categories="HomelandBuilder.Runtime", ToolTip="运行时打的 Tag（如 临时.封闭、状态.可访客建造）。"))
	FGameplayTagContainer RuntimeTags;
};

USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FParcelDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="稳定地皮持久化字符串/名称，在跨关卡与地图重开后保持恒定。"))
	FName ParcelPersistentId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="所属地图或世界分区分片唯一标识。"))
	FString MapOrPartitionId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="数据 Schema 版本号，便于存档迁移。"))
	int32 SchemaVersion = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="地皮锁定状态，锁定期间禁止普通玩家编辑。"))
	bool bLocked = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="地皮锁定超时时间戳（UTC）。到达后自动解开。"))
	FDateTime LockExpiresAt;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本地皮唯一 Id（在地图配置时分配）。"))
	FParcelId ParcelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="UI 中显示给玩家的地皮名（如 主城-1 号院、海滨小屋）。"))
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(Categories="HomelandBuilder.Parcel", ToolTip="地皮分类 Tag（如 城内、城外、地段.高级）。"))
	FGameplayTagContainer ParcelTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="所有者标识（玩家或角色 FName）。空表示尚未售出。"))
	FName OwnerId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(Categories="HomelandBuilder.Ownership", ToolTip="所有权相关 Tag（如 私有、公会、可访客建造）。"))
	FGameplayTagContainer OwnershipTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="预算上限（建造成本累计上限，用于约束玩家堆叠的物品总量）。0 表示不限。"))
	int32 BudgetLimit = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="地皮边界多边形（决定 Coarse 阶段的可放置范围）。"))
	FParcelBoundaryPolygon Boundary;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="允许放置的模板主资产类型（Primary Asset Type）。空表示不限。"))
	TArray<FPrimaryAssetType> AllowedTemplateTypes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(Categories="HomelandBuilder.Template", ToolTip="允许放置的模板 Tag。空表示不限。"))
	FGameplayTagContainer AllowedTemplateTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本地皮包含的房间列表（每个房间可定义独立的插槽集合与 Tag）。"))
	TArray<FParcelRoomDefinition> Rooms;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder", meta=(ToolTip="本地皮提供的插槽列表（家具吸附用）。"))
	TArray<FParcelSocketDefinition> Sockets;

	/** 地皮当前是否处于有效锁定状态（考虑 LockExpiresAt UTC 自动过期）。 */
	bool IsCurrentlyLocked(const FDateTime& NowUtc = FDateTime::UtcNow()) const
	{
		if (!bLocked) return false;
		if (LockExpiresAt.GetTicks() > 0 && NowUtc >= LockExpiresAt) return false;
		return true;
	}
};
