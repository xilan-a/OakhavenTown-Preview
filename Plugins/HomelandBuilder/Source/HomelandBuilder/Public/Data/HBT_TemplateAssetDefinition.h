// Copyright @Xilan

#pragma once

#include "Types/HBT_TemplateTypes.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "UObject/SoftObjectPtr.h"
#include "HBT_TemplateAssetDefinition.generated.h"

class AActor;
class APackedLevelActor;
class UTexture2D;
class UWorld;

/**
 * 模板建造（HBT）的资产定义。
 *
 * HBT 模块完全自包含：直接继承 UPrimaryDataAsset，不依赖任何"模板基类"。
 * 一份资产即一种"地皮可下单建筑"（如商店、仓库、住宅模板）。
 *
 * 字段分组：
 *  - UI：DisplayName / Description / Icon / TemplateTags
 *  - 资源消耗：PriceMoney + Items + RefundRatio
 *  - 工期：DaysToBuild
 *  - 可视化（双路径）：CompletedActorClass（推荐 PackedLevelActor，自动复制）
 *                  >  CompletedTemplateLevel（LevelInstance 兜底，每端本地加载）
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHBT_TemplateAssetDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Stable Asset Registry key containing the unique ItemTags in Resources. */
	static const FName ResourceItemTagsAssetRegistryTag;
	virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;

	// ======== UI =========================================================================

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder|Template|UI",
		meta=(ToolTip="UI 中显示给玩家的模板名（如 茅草小屋、二层石屋、商店）。"))
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder|Template|UI",
		meta=(ToolTip="模板的详细描述。"))
	FText Description;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder|Template|UI",
		meta=(AssetBundles="UI", ToolTip="UI 列表/选单使用的图标贴图。"))
	TSoftObjectPtr<UTexture2D> Icon;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder|Template|UI",
		meta=(Categories="HomelandBuilder.Template",
			ToolTip="本模板的分类 Tag 集合（如 HomelandBuilder.Template.Room）。Parcel.AllowedTemplateTags 为非空时按 HasAny 命中过滤。"))
	FGameplayTagContainer TemplateTags;

	// ======== 资源消耗 ===================================================================

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder|Template|Cost",
		meta=(ClampMin=0, ToolTip="下单需消耗的金钱（NI Money）。0 表示免费。"))
	int32 PriceMoney = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder|Template|Cost",
		meta=(ToolTip="下单需消耗的物品列表（按 ItemTag + Count 从主背包扣除）。"))
	TArray<FHBT_ResourceRequirement> Resources;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder|Template|Cost",
		meta=(ClampMin=0.f, ClampMax=1.f,
			ToolTip="取消订单时退款比例（0 ~ 1）。1 = 全额退款；0.5 = 退一半（向下取整）；0 = 不退款。"))
	float RefundRatio = 0.5f;

	// ======== 工期 =======================================================================

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder|Template|Schedule",
		meta=(ClampMin=0, ToolTip="建造工期（游戏内天数）。0 表示下单即交付（用于测试或免工期模板）。"))
	int32 DaysToBuild = 1;

	// ======== 可视化 =====================================================================

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder|Template|Visual",
		meta=(AssetBundles="Game",
			ToolTip="建造期间地皮上呈现的「脚手架/围栏」Actor 类（可选）。空表示沿用 BuildAreaComponent 默认。"))
	TSoftClassPtr<AActor> ConstructionStageActorClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder|Template|Visual",
		meta=(AssetBundles="Game",
			ToolTip="完成态实体 Actor 类（强烈推荐 PackedLevelActor 子类，自动复制）。优先级高于 CompletedTemplateLevel。"))
	TSoftClassPtr<AActor> CompletedActorClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="HomelandBuilder|Template|Visual",
		meta=(AssetBundles="Game",
			ToolTip="完成态使用的 Level Instance 关卡资产（兜底路径）。仅当 CompletedActorClass 为空时使用；客户端各自加载，不走自动复制。"))
	TSoftObjectPtr<UWorld> CompletedTemplateLevel;

	// ======== 资源使用辅助 ===============================================================

	/** 是否声明了 CompletedActorClass（推荐路径）。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template")
	bool HasCompletedActorClass() const { return !CompletedActorClass.IsNull(); }

	/** 是否声明了 CompletedTemplateLevel（兜底路径）。 */
	UFUNCTION(BlueprintPure, Category="HomelandBuilder|Template")
	bool HasCompletedTemplateLevel() const { return !CompletedTemplateLevel.IsNull(); }
};
