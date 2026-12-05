// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"
#include "UObject/PrimaryAssetId.h"
#include "Types/HB_CoreTypes.h"
#include "IHB_InventoryAdapter.generated.h"

class APlayerController;
class UBuildingAssetDefinition;

/**
 * 建造背包资产与数量条目（解耦后的通用数据结构）。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_InventoryBackpackEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Inventory")
	TObjectPtr<UBuildingAssetDefinition> AssetDefinition = nullptr;

	UPROPERTY(BlueprintReadOnly, Category="HomelandBuilder|Inventory")
	int32 Quantity = 0;
};

/**
 * 模板系统通用的资源扣除与退款需求项（解耦后的通用结构）。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_InventoryResourceRequirement
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Inventory", meta=(Categories="GameItems"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Inventory", meta=(ClampMin=1))
	int32 Count = 1;
};

UINTERFACE(MinimalAPI, BlueprintType)
class UHB_InventoryAdapter : public UInterface
{
	GENERATED_BODY()
};

/**
 * HomelandBuilder 通用库存/背包抽象接口。
 * 解耦 Core 与外部库存系统的直接依赖。
 */
class HOMELANDBUILDER_API IHB_InventoryAdapter
{
	GENERATED_BODY()

public:
	/** 检查玩家是否拥有指定数量的物品 Tag */
	virtual bool HasItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) const = 0;

	/** 扣除指定数量的物品 Tag（服务端权威） */
	virtual bool ConsumeItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) = 0;

	/** 发放指定数量的物品 Tag（如农场作物收获） */
	virtual bool GrantItem(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1) = 0;

	/**
	 * 发放指定数量的物品 Tag（支持部分发放）。
	 * 返回实际成功放入背包的数量（0 表示完全无法容纳）。
	 * 默认实现为全额成功返回 Quantity，失败返回 0。
	 */
	virtual int32 GrantItemCount(APlayerController* PC, const FGameplayTag& ItemTag, int32 Quantity = 1)
	{
		return GrantItem(PC, ItemTag, Quantity) ? Quantity : 0;
	}

	/** 检查是否能完全容纳给定的产出物品映射 */
	virtual bool CanAddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& Items) const = 0;

	/** 批量添加物品（若有一项失败则回滚） */
	virtual bool AddItems(APlayerController* PC, const TMap<FGameplayTag, int32>& Items) = 0;

	/** 建造放置前检查是否有足够资源/物品 */
	virtual bool CanAffordBuildingPlacement(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) const = 0;

	/** 服务端建造放置成功后扣除资源 */
	virtual void OnBuildingPlacementCommitted(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) = 0;

	/** 服务端建造放置成功后扣除资源并返回是否扣费成功（兼容现有实现，默认委托 OnBuildingPlacementCommitted 并返回 true） */
	virtual bool TryCommitBuildingPlacement(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag)
	{
		OnBuildingPlacementCommitted(PC, AssetId, ItemTag);
		return true;
	}

	/** 服务端拆除成功后退还资源 */
	virtual void OnBuildingRemovalCommitted(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag) = 0;

	/** 枚举玩家建造背包中拥有的所有建筑资产及数量 */
	virtual TArray<FHB_InventoryBackpackEntry> EnumerateOwnedBuildingAssets(APlayerController* PC) const = 0;

	/** 检查指定玩家是否绑定了有效的建造背包（区分"背包为空"与"未挂载建造背包的纯沙盒环境"） */
	virtual bool HasBuildingInventory(APlayerController* PC) const { (void)PC; return false; }

	/** 检查是否满足模板建造资源需求 */
	virtual bool HasTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money) const = 0;

	/** 扣除模板建造所需资源与金钱（服务端权威） */
	virtual bool ConsumeTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money) = 0;

	/** 取消模板订单时退还部分资源与金钱（若背包已满放不下则返回 false，事务整体回滚） */
	virtual bool RefundTemplateResources(APlayerController* PC, const TArray<FHB_InventoryResourceRequirement>& Requirements, int32 Money, float RefundRatio) = 0;

	/** 获取指定玩家当前金钱数量 */
	virtual int32 GetPlayerMoney(APlayerController* PC) const = 0;

	/** 建造放置前检查是否有足够资源/物品（支持批量数量校验） */
	virtual bool CanAffordBuildingPlacementCount(APlayerController* PC, const FPrimaryAssetId& AssetId, const FGameplayTag& ItemTag, int32 Quantity = 1) const = 0;

	/** 注册指定玩家的背包变动监听（主背包/建造背包发生增删改或视图同步时触发） */
	virtual FDelegateHandle BindOnInventoryChanged(APlayerController* PC, const FSimpleDelegate& Callback) = 0;
	virtual void UnbindOnInventoryChanged(APlayerController* PC, FDelegateHandle Handle) = 0;

	/** 注册指定玩家的金钱变动监听 */
	virtual FDelegateHandle BindOnMoneyChanged(APlayerController* PC, const FSimpleDelegate& Callback) = 0;
	virtual void UnbindOnMoneyChanged(APlayerController* PC, FDelegateHandle Handle) = 0;

	/**
	 * 解析手持物品的肥料属性（肥料类型 Tag 与持续天数）。
	 * 若未实现或找不到对应配置，返回 false。
	 */
	virtual bool ResolveFertilizerItem(APlayerController* PC, const FGameplayTag& HeldItemTag, FGameplayTag& OutFertilizerTypeTag, int32& OutDurationDays) const { return false; }

	/** 获取指定玩家当前手持的物品 Tag（若有手持组件/物品）。若未实现或空手，返回 EmptyTag。 */
	virtual FGameplayTag GetPlayerHeldItemTag(APlayerController* PC) const { return FGameplayTag(); }
};
