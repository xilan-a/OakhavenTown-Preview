// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/HB_CoreTypes.h"
#include "GameplayTagContainer.h"
#include "UObject/PrimaryAssetId.h"
#include "HBF_FarmingTypes.generated.h"

class AActor;

/** 作物大类，决定 AdvanceDay / Harvest 的核心分支逻辑。 */
UENUM(BlueprintType)
enum class EHBF_CropCategory : uint8
{
	Basic       UMETA(DisplayName="Basic",       ToolTip="基础作物：收获后植物被删除（土豆、胡萝卜、小麦等）。"),
	Regrowable  UMETA(DisplayName="Regrowable",  ToolTip="再生作物：收获后回退到再生阶段，可反复收获（番茄、蓝莓、啤酒花等）。"),
	FruitTree   UMETA(DisplayName="FruitTree",   ToolTip="果树：长期生长，成熟后按周期产果（苹果树、橘子树等）。"),
	Wild        UMETA(DisplayName="Wild",         ToolTip="野生作物：自然再生，不需种植和浇水（野莓、蘑菇等）。"),
	Spreading   UMETA(DisplayName="Spreading",   ToolTip="蔓延作物：本体是「梗」，成熟后按周期在相邻空 socket 上生成独立的果实对象（西瓜、南瓜等）。梗本身不可收获。"),
};

/** 游戏季节。由项目层从日历月份映射后传入插件，插件本身不依赖项目时间系统。 */
UENUM(BlueprintType)
enum class EHBF_Season : uint8
{
	Spring  UMETA(DisplayName="Spring"),
	Summer  UMETA(DisplayName="Summer"),
	Autumn  UMETA(DisplayName="Autumn"),
	Winter  UMETA(DisplayName="Winter"),
};

/** 作物在非生长季节时的行为。 */
UENUM(BlueprintType)
enum class EHBF_OutOfSeasonBehavior : uint8
{
	Die          UMETA(DisplayName="Die",           ToolTip="立即枯死（星露谷做法）。"),
	StopGrowing  UMETA(DisplayName="Stop Growing",  ToolTip="停止生长但不死，回到适宜季节后继续。"),
	Unaffected   UMETA(DisplayName="Unaffected",    ToolTip="不受季节影响（温室/室内作物）。"),
};

/**
 * 农田交互动作类型（统一优先级：拔除枯萎 > 收获成熟 > 播种种子 > 施加肥料 > 浇水润土）。
 */
UENUM(BlueprintType)
enum class EHBF_SoilInteractionAction : uint8
{
	None       UMETA(DisplayName="None"),
	ClearDead  UMETA(DisplayName="Clear Dead Plant"),
	Harvest    UMETA(DisplayName="Harvest"),
	Plant      UMETA(DisplayName="Plant Seed"),
	Fertilize  UMETA(DisplayName="Fertilize"),
	Water      UMETA(DisplayName="Water"),
	Till       UMETA(DisplayName="开垦/锄地")
};

/**
 * 农场时间版本 (HB-WP3.2)
 * 用于实现农场日推进的幂等性裁决，避免同一天多次调用产生重复生长、产果或扣减肥料。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBF_TimeVersion
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Time")
	int32 DayIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Time")
	EHBF_Season Season = EHBF_Season::Spring;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Time")
	int32 WeatherVersion = 0;

	bool operator==(const FHBF_TimeVersion& Other) const
	{
		return DayIndex == Other.DayIndex && Season == Other.Season && WeatherVersion == Other.WeatherVersion;
	}

	bool operator!=(const FHBF_TimeVersion& Other) const
	{
		return !(*this == Other);
	}
};

/**
 * 确定性收获掉落结果 (HB-WP3.2)
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBF_HarvestDropResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Harvest", meta=(Categories="GameItems"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Harvest")
	int32 Quantity = 0;
};

/**
 * 地皮内对象 ID 列表封装 (HB-WP3.2)
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBF_ObjectIdList
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Indexing")
	TArray<FPlacedObjectId> ObjectIds;
};

/**
 * 一种肥料 Tag 对应的实际效果。由 UHBF_FarmingRegistry::FertilizerEffects 配置，
 * FarmingSubsystem 在 AdvanceDay / TryHarvestPlant 时按 Soil 上的 ActiveFertilizerTag 查表生效。
 *
 * 设计：肥料**只加速已经在生长的作物**，不能替代浇水；产量倍率作用在最终数量上（向下取整，至少 1）。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBF_FertilizerEffect
{
	GENERATED_BODY()

	/** 每个生长日额外获得的生长天数。0 = 不加速；1 = 一天当两天。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Fertilizer",
		meta=(ClampMin="0", ToolTip="每个有效生长日额外增加的天数。0=不加速，1=一天当两天用。"))
	int32 BonusGrowthDaysPerDay = 0;

	/** 收获数量倍率。1.0 = 不变；1.5 = 多 50%（向下取整，且至少保留原本会掉落的 1 个）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Fertilizer",
		meta=(ClampMin="0.0", ToolTip="收获数量倍率。1.0=不变；1.5=+50%。"))
	float YieldMultiplier = 1.0f;

	/** 掉落概率加成（加到每条 HarvestYield 的 DropChance 上，最终 clamp 到 [0,1]）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Fertilizer",
		meta=(ClampMin="0.0", ClampMax="1.0", ToolTip="每条产出的掉落概率加成，最终 clamp 到 [0,1]。用于「概率掉落稀有产物」类肥料。"))
	float BonusDropChance = 0.0f;

	/** 跨日结算时是否保持土壤湿润（保水肥/水凝胶效果，在肥料有效期内跨日不重置 bIsWatered）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Fertilizer",
		meta=(ToolTip="为 true 时在肥料有效期内跨日保持土壤湿润，不重置为干燥。"))
	bool bRetainWater = false;
};

/**
 * Dynamic state data for a single piece of soil.
 * Maintained by the Farming Subsystem.
 *
 * 注：Soil↔Plant 占位关系迁移到 UHB_SnapRegistry（占位由 SnapRegistry.OccupyXxx 维护，
 * 这里不再存 OccupyingPlantObjectId）。本结构只保留浇水/肥料/外观这些 Soil 私有状态。
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBF_SoilData
{
	GENERATED_BODY()

	// Has this soil been watered today?
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Soil", meta=(ToolTip="本地块今天是否已浇过水。每天 UDS 跨日时会被重置为 false。"))
	bool bIsWatered = false;

	// Tag representing the active fertilizer applied to this soil (if any)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Soil", meta=(Categories="GameItems", ToolTip="当前施加在土地上的肥料 Tag。空表示未施肥。"))
	FGameplayTag ActiveFertilizerTag;

	// How many days left for the fertilizer effect
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Soil", meta=(ToolTip="肥料剩余生效天数。归零后肥料效果失效。"))
	int32 FertilizerDaysRemaining = 0;

	/** Build-system object id for this soil. Used to write dry/watered VariantBits back to the layout. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Soil", meta=(ToolTip="该 Soil 在 Build 系统中的 PlacedObjectId（仅当通过 BuildSystem 放置时有效）。"))
	FPlacedObjectId OwningObjectId;

	/** Parcel id that owns this soil object. Required when WaterSoil applies the watered VariantBits. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Soil", meta=(ToolTip="Soil 所在地皮 Id。"))
	FParcelId OwningParcel;

	/** VariantBits used when the soil is dry. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Soil")
	int32 DryVariantBits = 0;

	/** VariantBits used when the soil is watered. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Soil")
	int32 WateredVariantBits = 1;

	/** 该 Soil 是否位于室外。雨天自动浇水仅影响 bIsOutdoor == true 的 Soil。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Soil", meta=(ToolTip="该 Soil 是否位于室外。雨天自动浇水仅对室外 Soil 生效。"))
	bool bIsOutdoor = true;

	/** 组件配置的水壶 Tag 覆盖项。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Soil", meta=(Categories="GameItems"))
	FGameplayTag WateringCanTag;
};

/**
 * Dynamic state data for a living plant instance.
 * Maintained by the Farming Subsystem, keyed by FPlacedObjectId.
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBF_PlantInstanceData
{
	GENERATED_BODY()

	// Number of days this plant has grown
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Plant", meta=(ToolTip="该作物已生长的总天数（用于推断当前阶段）。"))
	int32 DaysGrown = 0;

	// Is the plant dead? (e.g. from lack of water or out of season)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Plant", meta=(ToolTip="该作物是否已枯死（缺水、过季等原因）。枯死后只能拔除，不再生长。"))
	bool bIsDead = false;

	/** 已收获次数（Regrowable/FruitTree/Wild 用于统计和限次收获）。旧存档默认 0。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Plant", meta=(ToolTip="该作物已被收获的次数。Basic 作物收获即删除，此值始终为 0。Regrowable/FruitTree/Wild 每次收获 +1。"))
	int32 HarvestCount = 0;

	/**
	 * 自上次收获（Spreading 为「上次产果」）以来经过的**有效生长天数**。旧存档默认 0。
	 *
	 * 这是 Regrowable/Wild 再生、FruitTree 产果间隔、Spreading 产果间隔的**唯一时钟**。
	 * 只在「季节允许 + 浇水条件满足」的日子累加，未浇水的日子不会推进再生进度。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Plant", meta=(ToolTip="自上次收获/产果以来经过的有效生长天数。缺水或过季停长的日子不累加。"))
	int32 DaysSinceLastHarvest = 0;

	/** 连续未浇水的天数。用于 PlantAssetDefinition::MaxDaysWithoutWater 的缺水枯死判定。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Plant", meta=(ToolTip="连续未浇水的天数。达到作物配置的 MaxDaysWithoutWater 时枯死。浇水后归零。"))
	int32 DaysWithoutWater = 0;

	/**
	 * 该作物是否由系统生成（蔓延果实 / 野生自然生成），而非玩家种植。
	 *
	 * 影响两件事：
	 *   1) 拆除时不退还地皮建造预算（系统放置时本来就没扣）；
	 *   2) 拆除时不退还种子（玩家没投入过种子）。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Plant", meta=(ToolTip="是否由系统生成（蔓延果实/野生作物）。系统生成的作物拆除时不退预算也不退种子。"))
	bool bSystemSpawned = false;

	/**
	 * 蔓延作物专用：本果实所属「梗」的 PlacedObjectId。梗据此统计自己当前存活的果实数量，
	 * 以限制同时存在的果实上限。非蔓延果实为无效 Id。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Plant", meta=(ToolTip="蔓延果实所属梗的 PlacedObjectId。梗用它统计当前存活果实数量。"))
	FPlacedObjectId ParentStemObjectId;

	/** 该作物绑定的 Build 系统 PlacedObjectId（FastArray 同步）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Plant", meta=(ToolTip="该作物在 Build 系统中的 PlacedObjectId（与 FastArray 中的 Item 对应）。"))
	FPlacedObjectId OwningObjectId;

	/** 该作物所在 Parcel。AdvanceDay 用于定位 BuildReplicationComponent。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Plant", meta=(ToolTip="该作物所在地皮 Id。AdvanceDay 用其定位 ParcelRuntimeActor。"))
	FParcelId OwningParcel;

	/** 作物使用的 PrimaryAssetId（指向 UHBF_PlantAssetDefinition），便于 AdvanceDay 反查阶段配置。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Plant", meta=(ToolTip="作物 PlantAssetDefinition 的 PrimaryAssetId。AdvanceDay 用其反查 GrowthDaysPerStage 和 NumGrowthStages。"))
	FPrimaryAssetId AssetId;

	/**
	 * 该 Plant 吸附的 SnapProvider Id（通常对应 Soil 的 PlacedObjectId）。
	 * AdvanceDay 用其反查 SoilData 看「这一天 Provider 上有没有浇水」。
	 *
	 * 旧字段 OwningSoilId 含义相同，重命名为 OwningProviderId 以体现 Snap 通用化（任何 Provider 都行）。
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Plant", meta=(ToolTip="该作物吸附的 Snap Provider Id（通常 = Soil 的 PlacedObjectId）。AdvanceDay 用其查 SoilData 浇水状态。"))
	FGuid OwningProviderId;

	/** 该作物当前是否处于可收获状态（果树已挂果、再生作物已成熟或基础作物成熟）。客户端从 VariantBits 解包同步 (P0-4)。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Farming|Plant", meta=(ToolTip="该作物当前是否可收获。"))
	bool bIsReadyToHarvest = false;
};

/**
 * 作物变体位掩码规范 (P0-4)
 * 低 16 位为视觉生长阶段 Stage (0~65535)
 * 第 16 位 (0x10000) 为 ReadyToHarvest 标志
 * 第 17 位 (0x20000) 为 Dead 标志
 * 第 18~19 位 (0xC0000) 为 Season 季节
 */
namespace HBF_CropVariantFlags
{
	constexpr int32 StageMask = 0x0000FFFF;
	constexpr int32 ReadyToHarvest = 0x00010000;
	constexpr int32 Dead = 0x00020000;
	constexpr int32 SeasonShift = 18;
	constexpr int32 SeasonMask = 0x000C0000;

	inline int32 Pack(int32 Stage, bool bReady, bool bDead = false, EHBF_Season Season = EHBF_Season::Spring)
	{
		int32 Bits = (Stage & StageMask);
		if (bReady) Bits |= ReadyToHarvest;
		if (bDead) Bits |= Dead;
		Bits |= ((static_cast<int32>(Season) & 0x3) << SeasonShift);
		return Bits;
	}

	inline int32 GetStage(int32 VariantBits) { return VariantBits & StageMask; }
	inline bool IsReady(int32 VariantBits) { return (VariantBits & ReadyToHarvest) != 0; }
	inline bool IsDead(int32 VariantBits) { return (VariantBits & Dead) != 0; }
	inline EHBF_Season GetSeason(int32 VariantBits) { return static_cast<EHBF_Season>((VariantBits >> SeasonShift) & 0x3); }
}

