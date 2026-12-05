// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Data/HB_AssetDefinitions.h"
#include "GameplayTagContainer.h"
#include "Types/HBF_FarmingTypes.h"
#include "HBF_PlantAssetDefinition.generated.h"

class UObject;

/**
 * Defines a single product yielded when harvesting a plant.
 * Supports multiple products (e.g., fruit + seeds) with random drop chances.
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBF_HarvestYield
{
	GENERATED_BODY()

#if WITH_EDITORONLY_DATA
	/**
	 * Preferred authoring link. Selecting an ItemDefinition automatically keeps
	 * ItemTag synchronized; ItemTag remains the lightweight runtime identity.
	 */
	UPROPERTY(EditDefaultsOnly, Category="Farming",
		meta=(DisplayName="产出物品 (ItemDefinition)",
			ToolTip="直接选择产出的 IHB_ItemDefinition 物品资产。系统会自动提取其 ItemTag 同步到底层运行时，无需手动配置 Tag。"))
	TSoftObjectPtr<UObject> ItemDefinition;
#endif

	// The Gameplay Tag representing the harvested item (e.g., Item.Resource.Carrot, Item.Seed.Carrot)
	// 运行时底层标识：由上方 ItemDefinition 自动同步，不再提供手动选择入口，杜绝孤儿 Tag
	UPROPERTY(VisibleDefaultsOnly, BlueprintReadOnly, Category="Farming",
		meta=(Categories="GameItems", DisplayName="产出物品 Tag（只读自动同步）",
			ToolTip="底层运行时标识。由上方选择的 ItemDefinition 自动提取并同步，不可且无需手动修改。"))
	FGameplayTag ItemTag;

	// Minimum amount yielded
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming",
		meta=(ClampMin="0", DisplayName="最少数量", ToolTip="最少产出几个。"))
	int32 MinCount = 1;

	// Maximum amount yielded
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming",
		meta=(ClampMin="0", DisplayName="最多数量", ToolTip="最多产出几个。实际数量在最少~最多之间均匀随机。"))
	int32 MaxCount = 1;

	// Probability of this item dropping (0.0 to 1.0, where 1.0 is 100% guaranteed)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming",
		meta=(ClampMin="0.0", ClampMax="1.0", DisplayName="掉落概率",
			ToolTip="0.0 ~ 1.0。1 = 必掉，0.25 = 四分之一概率。增产类肥料会在这个值上叠加。"))
	float DropChance = 1.0f;
};

/**
 * 一种作物的全部配置。策划只需要新建这个 DataAsset、填完面板、再把它拖进 FarmingRegistry
 * 的 Plants 数组，就完成了一种作物的接入 —— 不需要改任何代码。
 *
 * 面板从上到下的填写顺序：
 *   1. 作物类型   —— 先选 CropCategory，选完之后不相关的分组会自动隐藏；
 *   2. 生长        —— 几个阶段、每阶段几天，然后点「生成生长阶段变体」按钮补齐外观；
 *   3. 需求        —— 要不要浇水/施肥，缺水几天会死；
 *   4. 季节        —— 哪几个季节能种，过季怎么办；
 *   5. 收获        —— 种子 Tag 与产出列表；
 *   6. 分类专属    —— 再生 / 果树 / 蔓延，各自只有选中该类型时才显示。
 *
 * 面板顶部的「配置摘要」会用大白话复述当前这份配置的实际效果，填完对一眼即可。
 * 保存时 Data Validation 会检查所有常见配错并直接报到编辑器里。
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHBF_PlantAssetDefinition : public UBuildingAssetDefinition
{
	GENERATED_BODY()

public:
	UHBF_PlantAssetDefinition(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual const FBuildVariantDefinition* FindMatchingVariant(int32 InVariantBits) const override;

#if WITH_EDITORONLY_DATA
	/**
	 * 当前配置的大白话摘要，随字段修改自动刷新。只读，不参与序列化。
	 * 用来让策划确认「我填的这一堆数字，游戏里到底是什么表现」。
	 */
	UPROPERTY(VisibleAnywhere, Transient, Category="Farming|① 配置摘要",
		meta=(MultiLine=true, DisplayName="配置摘要（自动生成）"))
	FText ConfigSummary;
#endif

#if WITH_EDITOR
	//~ Begin UObject Interface
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostLoad() override;
	//~ End UObject Interface

	/**
	 * 按 NumGrowthStages 补齐 Variants：确保阶段 0 ~ N-1 每一个都有对应 VariantBits 的变体条目
	 * （已有条目的 Mesh / 材质 / 名称不会被覆盖）。DeadVariantBits >= 0 时也会补一个枯萎变体。
	 *
	 * 为什么需要这一步：作物的外观切换靠「VariantBits == 当前阶段序号」去 Variants 里精确匹配。
	 * 少一个阶段的变体，那一阶段的模型就不会变，而且不会有任何报错 —— 这是最容易踩的坑。
	 */
	// BlueprintCallable 不只是给蓝图用的：Python / 编辑器脚本要调用一个 UFUNCTION 也必须有这个标记
	// （CallInEditor 只负责在详情面板上画按钮）。批量修资产的脚本因此能走和策划点按钮完全相同的代码路径。
	UFUNCTION(BlueprintCallable, CallInEditor, Category="Farming|② 一键工具",
		meta=(DisplayName="生成生长阶段变体"))
	void GenerateGrowthStageVariants();

	/**
	 * 按当前 CropCategory 套用一套推荐默认值（浇水需求、过季行为、再生/产果参数等）。
	 * 只改和作物类型强相关的字段，不会动 DisplayName / 网格 / 产出列表这些手工内容。
	 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category="Farming|② 一键工具",
		meta=(DisplayName="套用该类型的推荐默认值"))
	void ApplyCropCategoryPreset();

	/** Assigns the shared data-driven plant Actor; no per-crop Blueprint needed. */
	UFUNCTION(BlueprintCallable, CallInEditor, Category="Farming|② 一键工具",
		meta=(DisplayName="使用通用作物 Actor"))
	void UseGenericPlantActor();

	/** Copies ItemDefinition tags into the lightweight runtime tag fields. */
	UFUNCTION(BlueprintCallable, CallInEditor, Category="Farming|② 一键工具",
		meta=(DisplayName="同步物品 Definition 与 Tag"))
	void SynchronizeItemDefinitionTags();

	/** 重新生成 ConfigSummary。字段变化时会自动调用，一般不需要手点。 */
	void RefreshConfigSummary();
#endif

	// ===== ③ 作物类型（先填这个，它决定下面哪些分组会显示） =====

	/** 作物大类。决定收获、再生、AdvanceDay 的核心逻辑分支。默认 Basic = 旧行为。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|③ 作物类型",
		meta=(DisplayName="作物类型",
			ToolTip="先选这个：\n• Basic 基础作物——种一次收一次，收完植株消失（土豆、小麦）。\n• Regrowable 再生作物——收完退回某个阶段反复收获（番茄、蓝莓）。\n• FruitTree 果树——长期存在，成熟后按周期产果（苹果树）。\n• Wild 野生作物——不用种也不用浇水，可配置自然生成（野莓、蘑菇）。\n• Spreading 蔓延作物——本体是「梗」，会在旁边空地长出独立的果实（西瓜、南瓜）。\n选完之后，下面不相关的分组会自动隐藏。"))
	EHBF_CropCategory CropCategory = EHBF_CropCategory::Basic;

	// ===== ④ 生长 =====

	// Number of in-game days required for the plant to grow to the next variant (stage)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|④ 生长",
		meta=(ClampMin="1", DisplayName="每阶段天数",
			ToolTip="每个生长阶段需要几个游戏日。总成熟天数 = 每阶段天数 ×（阶段总数 - 1）。"))
	int32 GrowthDaysPerStage = 1;

	// Total number of growth stages, including stage 0 (seed). VariantBits 取 [0, NumGrowthStages-1]。
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|④ 生长",
		meta=(ClampMin="1", DisplayName="阶段总数（含种子）",
			ToolTip="生长阶段总数，阶段 0 就是刚种下的种子。\n⚠ 每个阶段都需要 Variants 里有一条 VariantBits 等于该阶段序号的变体来提供外观，填完这个数字请点上面的「生成生长阶段变体」按钮自动补齐。"))
	int32 NumGrowthStages = 3;

	/**
	 * 枯死外观对应的 VariantBits。-1 = 不切换外观（保持枯死前的阶段）。
	 * 设计师应在 Variants 里配一个「枯萎」变体并把它的 VariantBits 填在这里。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|④ 生长",
		meta=(ClampMin="-1", DisplayName="枯萎外观 VariantBits",
			ToolTip="作物枯死时切换到的变体。-1 = 不切换外观。\n⚠ 这也是「枯死」状态传给客户端的唯一渠道：不配的话，客户端看不到枯萎外观，也不会显示「拔除枯萎作物」的提示。会枯死的作物请务必配一个。\n数值不要和 0 ~ (阶段总数-1) 撞车，建议直接填阶段总数（例如 4 阶段就填 4）。"))
	int32 DeadVariantBits = -1;

	// ===== ⑤ 需求 =====

	// Does this plant require water to progress its growth during the daily UDS update?
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑤ 需求",
		meta=(DisplayName="需要浇水",
			ToolTip="勾选后，没浇水的那天不会推进生长进度（也不会推进再生/产果计时）。果树和野生作物一般不勾。"))
	bool bRequiresWater = true;

	/** 连续缺水多少天后枯死。0 = 永不因缺水枯死（旧行为，只是停止生长）。仅在 bRequiresWater=true 时有意义。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑤ 需求",
		meta=(ClampMin="0", EditCondition="bRequiresWater", EditConditionHides,
			DisplayName="连续缺水几天枯死",
			ToolTip="连续多少天没浇水会枯死。0 = 永不枯死，只是停止生长（默认，最宽容）。"))
	int32 MaxDaysWithoutWater = 0;

	// Can this plant accept fertilizer? (The Farming Subsystem will handle various fertilizer buffs like speed/yield)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑤ 需求",
		meta=(DisplayName="可施肥",
			ToolTip="勾选后，地块上的肥料会对本作物生效（加速生长 / 增产 / 提高掉落率）。\n具体每种肥料的效果在 FarmingRegistry 的 FertilizerEffects 里配。"))
	bool bCanBeFertilized = true;

	// ===== ⑥ 季节 =====

	/** 该作物可以生长的季节集合（Bitmask）。为 0 表示全季节可种（如温室作物）。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑥ 季节",
		meta=(Bitmask, BitmaskEnum="/Script/HomelandBuilder.EHBF_Season",
			DisplayName="可生长季节",
			ToolTip="勾选本作物能生长的季节。\n⚠ 一个都不勾 = 全季节都能种（不是「都不能种」）。"))
	int32 GrowSeasons = 0;

	/** 过季行为。默认 Die（立即枯死，星露谷做法）。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑥ 季节",
		meta=(DisplayName="过季行为",
			ToolTip="不在可生长季节时怎么办：\n• Die 立即枯死（星露谷做法，最有压力）\n• StopGrowing 停止生长但不死，回到适宜季节继续长\n• Unaffected 完全不受季节影响（温室 / 果树常用）"))
	EHBF_OutOfSeasonBehavior OutOfSeasonBehavior = EHBF_OutOfSeasonBehavior::Die;

	// ===== ⑦ 收获 =====

	// The Gameplay Tag used as the seed to plant this crop
#if WITH_EDITORONLY_DATA
	/** Preferred authoring link. SeedItemTag is synchronized from this asset. */
	UPROPERTY(EditDefaultsOnly, Category="Farming|⑦ 收获",
		meta=(DisplayName="种子 ItemDefinition",
			ToolTip="直接选择种子的 IHB_ItemDefinition 物品资产。系统会自动同步种子 Tag；纯库存种子不需要配置 Pickup Actor。"))
	TSoftObjectPtr<UObject> SeedItemDefinition;
#endif

	// 运行时使用的轻量 Tag。由种子 ItemDefinition 自动同步，不可且无需手动修改。
	UPROPERTY(VisibleDefaultsOnly, BlueprintReadOnly, Category="Farming|⑦ 收获",
		meta=(Categories="GameItems", DisplayName="种子物品 Tag（只读自动同步）",
			ToolTip="运行时使用的轻量 Tag。由上方种子 ItemDefinition 自动提取并同步，不可且无需手动修改。"))
	FGameplayTag SeedItemTag;

	// The items yielded upon harvest (supports multiple items like fruits + extra seeds)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑦ 收获",
		meta=(DisplayName="收获产出",
			ToolTip="收获时给玩家的物品列表，可以配多条（例如 果实 + 概率掉落的额外种子）。\n⚠ 收获**不会**自动退还种子，想让作物产种子请在这里显式加一条。"))
	TArray<FHBF_HarvestYield> HarvestYields;

	/** 最大收获次数。0 = 无限。仅 Regrowable/FruitTree/Wild 有效。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑦ 收获",
		meta=(ClampMin="0", DisplayName="最大收获次数",
			EditCondition="CropCategory!=EHBF_CropCategory::Basic&&CropCategory!=EHBF_CropCategory::Spreading",
			EditConditionHides,
			ToolTip="这株作物一生最多能被收获几次。0 = 无限。达到上限后就不再产出（可以拔掉重种）。"))
	int32 MaxHarvestCount = 0;

	// ===== ⑧ 再生配置（仅 Regrowable / Wild 显示） =====

	/** 收获后回退到第几阶段（VariantBits）。仅 Regrowable/Wild 有效。
	 *  例：NumGrowthStages=5, RegrowStage=3 → 收获后回到阶段 3，再经过
	 *  (5-1-3)*GrowthDaysPerStage 天后再次成熟。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑧ 再生（再生作物/野生作物）",
		meta=(ClampMin="0", DisplayName="收获后退回到第几阶段",
			EditCondition="CropCategory==EHBF_CropCategory::Regrowable||CropCategory==EHBF_CropCategory::Wild",
			EditConditionHides,
			ToolTip="收获后植株退回到哪个生长阶段（外观也会跟着退）。\n例：阶段总数 5、这里填 3 → 摘完退回阶段 3，再长 2 个阶段就又能摘了。"))
	int32 RegrowStage = 0;

	/** 收获后需要多少天再次成熟。0 = 使用默认公式（从 RegrowStage 按 GrowthDaysPerStage 计算）。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑧ 再生（再生作物/野生作物）",
		meta=(ClampMin="0", DisplayName="再生天数（0=自动）",
			EditCondition="CropCategory==EHBF_CropCategory::Regrowable||CropCategory==EHBF_CropCategory::Wild",
			EditConditionHides,
			ToolTip="摘完之后隔几天能再摘。填 0 = 按「退回阶段到成熟」自动算，通常填 0 就够了。\n想让再生比首次成长更快/更慢时，才需要在这里填具体天数。"))
	int32 RegrowDays = 0;

	// ===== ⑨ 果树配置（仅 FruitTree 显示） =====

	/** 果树成熟后每隔多少天产一次果。仅 FruitTree 有效。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑨ 果树",
		meta=(ClampMin="1", DisplayName="产果间隔天数",
			EditCondition="CropCategory==EHBF_CropCategory::FruitTree", EditConditionHides,
			ToolTip="树长成之后，每隔几天可以摘一次果。"))
	int32 FruitProductionIntervalDays = 3;

	/** 果树产果的季节（Bitmask）。为 0 = 全季产果。仅 FruitTree 有效。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑨ 果树",
		meta=(Bitmask, BitmaskEnum="/Script/HomelandBuilder.EHBF_Season",
			DisplayName="产果季节",
			EditCondition="CropCategory==EHBF_CropCategory::FruitTree", EditConditionHides,
			ToolTip="树只在这些季节结果，其余季节连产果计时都不会推进。\n一个都不勾 = 全年结果。"))
	int32 FruitSeasons = 0;

	// ===== ⑩ 蔓延配置（仅 Spreading 显示） =====

	/**
	 * 梗成熟后产出的「果实」资产。果实是一个独立的 PlacedObject（通常配成
	 * NumGrowthStages=1 的 Basic 作物，放上去即可收获）。
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑩ 蔓延",
		meta=(DisplayName="果实资产",
			EditCondition="CropCategory==EHBF_CropCategory::Spreading", EditConditionHides,
			ToolTip="梗结出来的果实，是另一个独立的 PlantAssetDefinition。\n果实那份资产建议这样配：作物类型 = Basic、阶段总数 = 1、不需要浇水、种子 Tag 留空（玩家不种它，是梗长出来的）。"))
	TSoftObjectPtr<UHBF_PlantAssetDefinition> SpreadFruitDefinition;

	/** 梗成熟后每隔多少天尝试产一次果。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑩ 蔓延",
		meta=(ClampMin="1", DisplayName="产果间隔天数",
			EditCondition="CropCategory==EHBF_CropCategory::Spreading", EditConditionHides,
			ToolTip="梗长成后，每隔几个有效生长日尝试在旁边长一个果。"))
	int32 SpreadIntervalDays = 3;

	/** 在梗周围多大半径（cm）内寻找空闲 socket 放果实。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑩ 蔓延",
		meta=(ClampMin="1.0", DisplayName="蔓延半径（厘米）",
			EditCondition="CropCategory==EHBF_CropCategory::Spreading", EditConditionHides,
			ToolTip="在梗周围多大范围内找空地长果实。一格地大约 100 厘米，250 约等于相邻两格。"))
	float SpreadSearchRadius = 250.f;

	/** 同一根梗同时最多存在几个果实。玩家摘走后才会再长。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑩ 蔓延",
		meta=(ClampMin="1", DisplayName="同时挂果上限",
			EditCondition="CropCategory==EHBF_CropCategory::Spreading", EditConditionHides,
			ToolTip="一根梗最多同时挂几个果。摘走一个之后才会再长新的。"))
	int32 MaxSimultaneousFruits = 3;

	/** 果实要占用的 socket 类别。为空时回落到 HomelandBuilder.Surface.Soil。 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Farming|⑩ 蔓延",
		meta=(Categories="HomelandBuilder.Surface", DisplayName="果实占用的表面类别",
			EditCondition="CropCategory==EHBF_CropCategory::Spreading", EditConditionHides,
			ToolTip="果实要长在什么表面上。留空 = 和普通作物一样长在耕地（Surface.Soil）上。"))
	FGameplayTag SpreadSurfaceCategoryTag;

	// ===== 辅助函数 =====

	/** 该作物在 AdvanceDay 中「长到成熟」需要的有效生长天数（= (NumGrowthStages-1) * GrowthDaysPerStage）。 */
	UFUNCTION(BlueprintPure, Category="Farming|Growth")
	int32 GetDaysToMature() const;

	/** 检查指定季节是否在 GrowSeasons bitmask 中。GrowSeasons==0 视为全季可种。 */
	UFUNCTION(BlueprintPure, Category="Farming|Season")
	bool CanGrowInSeason(EHBF_Season Season) const;

	/** 检查指定季节是否在 FruitSeasons bitmask 中。FruitSeasons==0 视为全季产果。 */
	UFUNCTION(BlueprintPure, Category="Farming|FruitTree")
	bool CanProduceFruitInSeason(EHBF_Season Season) const;

	/** 从 RegrowStage 到成熟需要的天数。优先使用 RegrowDays（若 > 0），否则按公式计算。 */
	UFUNCTION(BlueprintPure, Category="Farming|Regrow")
	int32 GetRegrowDaysToMature() const;
};
