// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Types/HBF_FarmingTypes.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "HBF_FarmingRegistry.generated.h"

/**
 * 一条野生作物自然生成规则。
 *
 * FarmingSubsystem 每次 AdvanceDay 会遍历所有规则：季节匹配 + 当前存活数量未达上限 +
 * 概率命中 → 在世界中随机挑一个「类别匹配且空闲」的 snap socket 生成该作物。
 *
 * 注意：生成走的是 UHB_BuildAuthorityService::TryApplySystemPlacement，因此目标 socket
 * 所在的 Provider 必须属于某个 Parcel（野外采集区也需要一块 Parcel 承载布局）。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBF_WildSpawnRule
{
	GENERATED_BODY()

	/** 要生成的野生作物定义。应当把 CropCategory 配成 Wild。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|Wild",
		meta=(DisplayName="野生作物资产",
			ToolTip="要自然生成的作物。这份资产的「作物类型」应该配成 Wild。"))
	TSoftObjectPtr<UHBF_PlantAssetDefinition> PlantDefinition;

	/** 生成到哪一类 snap socket 上。留空则使用 HomelandBuilder.Surface.Soil。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|Wild",
		meta=(Categories="HomelandBuilder.Surface", DisplayName="生成在哪种表面上",
			ToolTip="野生作物会长在这一类 snap socket 上。留空 = 和普通作物一样长在耕地（Surface.Soil）。\n想让它长在野外，需要在野外区域放带对应 socket 的 Provider（且这些 Provider 要属于某块 Parcel）。"))
	FGameplayTag SurfaceCategoryTag;

	/** 允许自然生成的季节（Bitmask）。0 = 全季节。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|Wild",
		meta=(Bitmask, BitmaskEnum="/Script/HomelandBuilder.EHBF_Season", DisplayName="生成季节",
			ToolTip="哪些季节会自然长出来。一个都不勾 = 全年都会长。"))
	int32 SpawnSeasons = 0;

	/** 每天尝试生成一株的概率（0~1）。多天一次推进（睡觉跳过 N 天）时按天独立判定。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|Wild",
		meta=(ClampMin="0.0", ClampMax="1.0", DisplayName="每天生成概率",
			ToolTip="每过一天，有多大概率长出一株。0.25 = 平均四天长一株。\n玩家睡觉一次跳过多天时，会按天各判定一次。"))
	float DailySpawnChance = 0.25f;

	/** 本规则允许同时存在的最大株数。0 = 不限（不建议）。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|Wild",
		meta=(ClampMin="0", DisplayName="同时存在上限",
			ToolTip="世界里最多同时存在几株。玩家采走之后才会再长新的。\n⚠ 填 0 = 不限量，会一直刷满整张地图，基本不要这么填。"))
	int32 MaxAlive = 8;
};

/**
 * 种田系统的总注册表：一个项目里所有作物、肥料效果、野生生成规则都登记在这里。
 *
 * 策划加一种作物只需要两步：
 *   1. 新建一个 PlantAssetDefinition 并填完面板；
 *   2. 把它拖进下面的 Plants 数组。
 * 种子 Tag 会自动从作物资产的 SeedItemTag 读取，不需要在这里再填一遍。
 *
 * 注册表本身要在 Project Settings → Game → HB Farming 里登记，游戏启动时自动加载。
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHBF_FarmingRegistry : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/**
	 * 本项目的全部作物。把 PlantAssetDefinition 拖进来就算接入完成 ——
	 * 种子 Tag 由系统自动从每份资产的「种子物品 Tag」读取。
	 *
	 * 没有种子 Tag 的作物（野生作物、蔓延果实）也应该放进来，这样 AdvanceDay 才能反查到它们的配置。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|① 作物",
		meta=(DisplayName="作物列表",
			ToolTip="项目里所有的作物资产。拖进来即可，种子 Tag 会自动从资产上读取。\n野生作物和蔓延果实虽然没有种子 Tag，也要放进来，否则系统找不到它们的配置。"))
	TArray<TObjectPtr<UHBF_PlantAssetDefinition>> Plants;

	/**
	 * 肥料类型 Tag → 实际效果。Tag 由 IHB_InventoryAdapter::ResolveFertilizerItem 从手持肥料物品解析，
	 * 施肥时被写进 FHBF_SoilData::ActiveFertilizerTag。表里查不到的 Tag 视为「无效果」。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|② 肥料",
		meta=(Categories="Farming.Fertilizer", DisplayName="肥料效果表",
			ToolTip="每种肥料 Tag 对应什么效果（加速生长 / 增产 / 提高掉落率）。\nKey 要和库存桥接解析出的肥料类型 Tag（FertilizerTypeTag）一致。\n表里没有的肥料 = 只能施上去但没有任何效果。"))
	TMap<FGameplayTag, FHBF_FertilizerEffect> FertilizerEffects;

	/** 野生作物自然生成规则表。为空表示本注册表不产生野生作物。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|③ 野生生成",
		meta=(DisplayName="野生生成规则",
			ToolTip="配置哪些野生作物会在世界里自然长出来、什么季节长、多大概率、最多同时存在几株。\n留空 = 不会有任何自然生成。"))
	TArray<FHBF_WildSpawnRule> WildSpawnRules;

	/**
	 * 通过 PrimaryAssetId 反查 PlantDefinition。AdvanceDay 在遍历 FastArray 时把每个 Item.AssetId 反查回 PlantDef，
	 * 以判定是否为植物以及取阶段配置。注册表小（O(N) 即可），无需预建索引。
	 */
	UFUNCTION(BlueprintPure, Category="Farming|Registry")
	UHBF_PlantAssetDefinition* FindPlantDefinitionByAssetId(const FPrimaryAssetId& InAssetId) const;

	/** 查询某个肥料 Tag 的效果。未配置时返回 nullptr（= 无效果）。 */
	const FHBF_FertilizerEffect* FindFertilizerEffect(const FGameplayTag& FertilizerTag) const;

	/**
	 * 汇总本注册表里所有作物定义：Plants 数组 + 旧版 SeedToPlantMap + 野生规则引用的作物。
	 * 不含蔓延果实（那层引用由 FarmingSubsystem 建索引时递归展开）。
	 */
	void CollectAllPlantDefinitions(TArray<UHBF_PlantAssetDefinition*>& OutPlants) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
