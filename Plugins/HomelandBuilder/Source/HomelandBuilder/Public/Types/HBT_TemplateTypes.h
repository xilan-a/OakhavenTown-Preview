// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Types/HB_CoreTypes.h"
#include "GameplayTagContainer.h"
#include "UObject/PrimaryAssetId.h"
#include "HBT_TemplateTypes.generated.h"

/**
 * HomelandBuilder Templates - 模板订单状态机。
 *
 * 流程：None -> Building (DaysRemaining > 0) -> Completed
 *      取消订单：Building/Completed -> None（带部分退款）
 */
UENUM(BlueprintType)
enum class EHBT_OrderState : uint8
{
	/** 空地皮，没有进行中的或已完成的模板订单。 */
	None		UMETA(DisplayName="空地皮"),

	/** 已下单，剩余 DaysRemaining 天后交付。 */
	Building	UMETA(DisplayName="建造中"),

	/** 已交付，模板实体已 Spawn / Stream，玩家可以使用。 */
	Completed	UMETA(DisplayName="已交付"),

	/** 实体丢失或流送异常，需重建修复 (HB-WP3.3) */
	RepairNeeded UMETA(DisplayName="需修复"),
};

/**
 * 模板订单操作类型（显式标记回执动作，消除客户端易变数组映射竞态）。
 */
UENUM(BlueprintType)
enum class EHBT_OrderActionType : uint8
{
	Unknown = 0 UMETA(DisplayName="Unknown"),
	Place       UMETA(DisplayName="Place"),
	Cancel      UMETA(DisplayName="Cancel"),
	Repair      UMETA(DisplayName="Repair")
};

/**
 * 单条模板下单时需要的物品资源（除 Money 外）。
 * Server 在落单时经 IHB_InventoryAdapter 按 Tag 扣除；取消时按 RefundRatio 部分退款。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBT_ResourceRequirement
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template",
		meta=(Categories="GameItems",
			ToolTip="所需物品 Tag（建议与 IHB_ItemDefinition 资产的 ItemTag 完全一致；Exact 匹配）。"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template",
		meta=(ClampMin=1, ToolTip="所需数量。下单时按此从主背包扣除。"))
	int32 Count = 1;

	bool operator==(const FHBT_ResourceRequirement& Other) const
	{
		return ItemTag == Other.ItemTag && Count == Other.Count;
	}

	bool operator!=(const FHBT_ResourceRequirement& Other) const
	{
		return !(*this == Other);
	}
};

/**
 * 单地皮的模板订单状态。Replicated（OnRep_Order）+ SaveGame 序列化。
 *
 * Empty State 用 EHBT_OrderState::None 表示（其它字段为 default）。
 * 一个 AHBT_TemplateParcelActor 同一时间最多 1 个订单。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBT_TemplateOrder
{
	GENERATED_BODY()

	/** 订单全局唯一标识符 (HB-WP3.3) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	FGuid OrderId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	FParcelId ParcelId;

	/** 模板资产 PrimaryAssetId（指向 UHBT_TemplateAssetDefinition）。State==None 时无效。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	FPrimaryAssetId TemplateAssetId;

	/** 下单玩家的标识（来自 PlayerController->PlayerState->GetPlayerName()）。保留以支持旧版存档迁移。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	FName OwnerPlayerId = NAME_None;

	/** 稳定玩家持久化 ID (HB-WP3.3) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	FGuid PlayerPersistentId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	EHBT_OrderState State = EHBT_OrderState::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template",
		meta=(ToolTip="剩余天数；每次 HBF AdvanceDay 减少；归零进入 Completed。"))
	int32 DaysRemaining = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template",
		meta=(ToolTip="下单时的总天数（来自模板资产 DaysToBuild）。"))
	int32 DaysTotal = 0;

	/** 服务端记录已 Spawn 的完成实体 Guid，用于切换/清理。客户端不一定能解析。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	FGuid CompletedActorId;

	/** 订单版本结构号 (HB-WP3.3) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	int32 SchemaVersion = 1;

	/** 下单时的游戏日索引 (HB-WP3.3) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	int32 CreationDayIndex = 0;

	/** 资源扣除凭证 (HB-WP3.3) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	FGuid PaymentToken;

	/** 取消/退款凭证 (HB-WP3.3) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	FGuid RefundToken;

	/** 是否已完成退款补偿 (HB-WP3.3) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	bool bRefundProcessed = false;

	/** 是否已通过应急修复兜底交付（当原 CompletedActorClass 缺失时生成兜底建筑并保持 Completed 态） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	bool bRepairedFallback = false;

	/** 下单时实付金币快照（取消退款按实付快照计算，避免配置倍率切换刷资源）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	int32 PaidMoney = 0;

	/** 下单时实付材料快照（已按 ItemTag 聚合）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	TArray<FHBT_ResourceRequirement> PaidResources;

	/** 是否存在有效实付快照（用于区分新订单与旧版无快照存档）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	bool bHasPaidSnapshot = false;

	bool IsActive() const
	{
		return State != EHBT_OrderState::None && ParcelId.IsValid();
	}

	bool operator==(const FHBT_TemplateOrder& Other) const
	{
		return OrderId == Other.OrderId
			&& ParcelId.Value == Other.ParcelId.Value
			&& TemplateAssetId == Other.TemplateAssetId
			&& OwnerPlayerId == Other.OwnerPlayerId
			&& PlayerPersistentId == Other.PlayerPersistentId
			&& State == Other.State
			&& DaysRemaining == Other.DaysRemaining
			&& DaysTotal == Other.DaysTotal
			&& CompletedActorId == Other.CompletedActorId
			&& SchemaVersion == Other.SchemaVersion
			&& CreationDayIndex == Other.CreationDayIndex
			&& PaymentToken == Other.PaymentToken
			&& RefundToken == Other.RefundToken
			&& bRefundProcessed == Other.bRefundProcessed
			&& bRepairedFallback == Other.bRepairedFallback
			&& PaidMoney == Other.PaidMoney
			&& PaidResources == Other.PaidResources
			&& bHasPaidSnapshot == Other.bHasPaidSnapshot;
	}

	bool operator!=(const FHBT_TemplateOrder& Other) const
	{
		return !(*this == Other);
	}
};

/**
 * 模板订单的请求结果（Authority 路径返回，UI 用其翻译失败原因）。
 *
 * 与 FBuildResult 平行；仅用于模板系统，不复用 EBuildValidationResult。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBT_TemplateResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	bool bSuccess = false;

	/** 结果分类 Tag（见 HBT_Tags::Result::*）。Success 时为 Success。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template",
		meta=(Categories="HomelandBuilder.Template.Result"))
	FGameplayTag ResultTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	FText Message;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	FGuid OrderId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	FGuid PaymentToken;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	FGuid RefundToken;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Template")
	bool bFromCache = false;

	UPROPERTY(BlueprintReadOnly, Category="Template")
	EHBT_OrderActionType ActionType = EHBT_OrderActionType::Unknown;
};
