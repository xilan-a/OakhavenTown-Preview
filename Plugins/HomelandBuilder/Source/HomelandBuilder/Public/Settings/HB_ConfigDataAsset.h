// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "HB_ConfigDataAsset.generated.h"

/**
 * 01. 自由建造放置、碰撞检测、插槽吸附与预算控制全局配置
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_BuildPlacementFeatureConfig
{
	GENERATED_BODY()

	/** 全局自由建造放置总开关（关闭时拒绝所有新增放置请求） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_BuildPlacement")
	bool bEnableBuildingPlacement = true;

	/** 是否启用放置精细阶段物理碰撞扫描与重叠校验 (Fine Collision Check) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_BuildPlacement")
	bool bEnablePlacementCollisionCheck = true;

	/** 是否启用建筑资产自定义放置规则校验 (如地形坡度限制、必选插槽吸附等 PlacementRules) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_BuildPlacement")
	bool bEnablePlacementAssetRules = true;

	/** 是否启用插槽吸附解析 (Snap Socket Resolution) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_BuildPlacement")
	bool bEnableSnapSockets = true;

	/** 是否启用地皮预算上限扣减与校验 (BudgetRemaining) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_BuildPlacement")
	bool bEnablePlacementBudget = true;

	/** 全局放置预算消耗缩放倍率 (1.0 = 标准，0.0 = 免预算消耗) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_BuildPlacement", meta=(ClampMin="0.0", ClampMax="10.0"))
	float GlobalPlacementBudgetCostScale = 1.0f;

	/** 全局吸附插槽搜索半径缩放倍率 (1.0 = 标准) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_BuildPlacement", meta=(ClampMin="0.1", ClampMax="10.0"))
	float GlobalSnapSearchDistanceScale = 1.0f;
};

/**
 * 02. 拆除、拾起移动、外观变体切换与撤销/重做全局配置
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_BuildEditingFeatureConfig
{
	GENERATED_BODY()

	/** 是否允许拆除已放置建筑 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BuildEditing")
	bool bEnableDemolish = true;

	/** 拆除建筑时是否返还物品至背包或生成地面掉落物 (AHB_PickupActor) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BuildEditing")
	bool bEnableDemolishRefundOrDrop = true;

	/** 是否允许拾起并移动已放置建筑 (TryApplyMove / TryPickupHoveredObject) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BuildEditing")
	bool bEnablePickupAndMove = true;

	/** 是否允许切换建筑外观变体 (TryApplyVariantChange / CyclePreviewVariant) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BuildEditing")
	bool bEnableVariantCycling = true;

	/** 是否允许在建造会话中使用撤销/重做 (UndoLastCommand / RedoLastCommand) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BuildEditing")
	bool bEnableUndoRedo = true;

	/** 全局拆除与编辑悬停容差距离缩放倍率 (1.0 = 标准) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BuildEditing", meta=(ClampMin="0.1", ClampMax="10.0"))
	float GlobalDemolishDistanceScale = 1.0f;
};

/**
 * 03. 俯视建造会话、相机控制、预览射线与天花板剖切表现全局配置
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_SessionAndPresentationFeatureConfig
{
	GENERATED_BODY()

	/** 是否允许开启俯视建造会话 (StartBuildSession) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SessionAndPresentation")
	bool bEnableTopDownBuildSession = true;

	/** 是否启用俯视建造会话中的天花板与外墙自动剖切隐藏 (UpdateCeilingCutaway) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SessionAndPresentation")
	bool bEnableCeilingCutaway = true;

	/** 是否允许网格对齐吸附（关闭时全局禁用网格吸附） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SessionAndPresentation")
	bool bEnableGridSnapping = true;

	/** 是否强制开启网格对齐吸附（即使 UHB_BuildModeSettings::bEnableGridSnapping 未勾选也生效） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SessionAndPresentation")
	bool bForceGridSnapping = false;

	/** 全局建造俯视相机平移速度缩放倍率 (1.0 = 标准) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SessionAndPresentation", meta=(ClampMin="0.1", ClampMax="10.0"))
	float GlobalCameraMoveSpeedScale = 1.0f;

	/** 全局建造俯视相机滚轮缩放步长倍率 (1.0 = 标准) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SessionAndPresentation", meta=(ClampMin="0.1", ClampMax="10.0"))
	float GlobalCameraZoomStepScale = 1.0f;

	/** 全局放置预览射线检测距离缩放倍率 (1.0 = 标准) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SessionAndPresentation", meta=(ClampMin="0.1", ClampMax="10.0"))
	float GlobalPreviewTraceDistanceScale = 1.0f;
};

/**
 * 04. 网络安全、地皮归属权校验与服务端请求限流全局配置
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_NetworkAndSecurityFeatureConfig
{
	GENERATED_BODY()

	/** 是否强制校验地皮归属权（关闭时允许多人跨地皮合建/耕作/下单） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_NetworkAndSecurity")
	bool bRequireParcelOwnership = true;

	/** 是否启用服务端令牌桶 RPC 请求限流防洪闸门 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_NetworkAndSecurity")
	bool bEnableServerRateLimiting = true;

	/** 全局服务端每秒最大请求数 (MaxServerRequestsPerSecond) 缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_NetworkAndSecurity", meta=(ClampMin="0.1", ClampMax="10.0"))
	float GlobalServerRateLimitScale = 1.0f;

	/** 是否启用客户端未确认预测命令软上限检查 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_NetworkAndSecurity")
	bool bEnableClientInFlightCap = true;

	/** 客户端未确认预测命令上限覆盖值（0 表示使用 UHB_BuildModeSettings::MaxInFlightCommands） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_NetworkAndSecurity", meta=(ClampMin="0", ClampMax="1024"))
	int32 MaxInFlightCommandsOverride = 0;
};

/**
 * 05. 耕作系统 (FarmSystem / HBF) 全局功能开关与倍率配置
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBF_FarmingFeatureConfig
{
	GENERATED_BODY()

	/** 耕作系统全局总开关（关闭时拒绝土壤交互、作物收获与自然日作物结算） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_Farming")
	bool bEnableFarmingSystem = true;

	/** 是否启用作物季节限制（关闭时跨季作物在日结算中不会枯萎，全季均可生长） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_Farming")
	bool bEnableSeasonalRestrictions = true;

	/** 是否启用干旱枯萎机制（关闭时未浇水作物仅暂停当日生长而不会枯死） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_Farming")
	bool bEnableDroughtWither = true;

	/** 是否启用施肥及肥料加成（保水 WaterRetain、加速 SpeedGrow、增产 QualityBoost） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_Farming")
	bool bEnableFertilizerSystem = true;

	/** 是否启用蔓延类作物在日结算时向相邻空土壤蔓延 (ProcessSpreadRequests) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_Farming")
	bool bEnableCropSpreading = true;

	/** 是否启用野生作物在日结算时随机自然生成 (ProcessWildSpawn) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_Farming")
	bool bEnableWildCropSpawn = true;

	/** 是否启用雨天自动浇灌室外耕作土壤 (AutoWaterAllSoil) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_Farming")
	bool bEnableWeatherAutoWatering = true;

	/** 全局作物收获产量缩放倍率 (1.0 = 标准) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_Farming", meta=(ClampMin="0.0", ClampMax="10.0"))
	float GlobalHarvestYieldScale = 1.0f;

	/** 全局作物每日生长步进缩放倍率 (1.0 = 标准) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_Farming", meta=(ClampMin="0.0", ClampMax="10.0"))
	float GlobalGrowthSpeedScale = 1.0f;

	/** 全局服务端农耕交互最大校验距离缩放倍率 (1.0 = 标准) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_Farming", meta=(ClampMin="0.1", ClampMax="10.0"))
	float GlobalPlantInteractionDistanceScale = 1.0f;
};

/**
 * 06. 模板建造系统 (TemplateSystem / HBT) 全局功能开关与倍率配置
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBT_TemplateFeatureConfig
{
	GENERATED_BODY()

	/** 模板建造系统全局总开关（关闭时拒绝下单、取消、修复与工期推进） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_TemplateConstruction")
	bool bEnableTemplateSystem = true;

	/** 是否启用模板建造资源与货币消耗（关闭时免材料免金币直接下单，取消亦不退款） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_TemplateConstruction")
	bool bEnableTemplateResourceCost = true;

	/** 是否允许取消施工中的模板订单 (TryCancelOrderWithToken) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_TemplateConstruction")
	bool bEnableTemplateOrderCancellation = true;

	/** 是否允许修复受损或异常的模板订单 (TryRepairOrder) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_TemplateConstruction")
	bool bEnableTemplateOrderRepair = true;

	/** 全局模板建造金币与物品材料消耗缩放倍率 (1.0 = 标准，0.0 = 免费) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_TemplateConstruction", meta=(ClampMin="0.0", ClampMax="10.0"))
	float GlobalTemplateCostScale = 1.0f;

	/** 全局模板建造所需工期天数 (DaysToBuild) 缩放倍率 (1.0 = 标准，0.0 = 立即竣工) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_TemplateConstruction", meta=(ClampMin="0.0", ClampMax="10.0"))
	float GlobalTemplateBuildDaysScale = 1.0f;

	/** 全局取消模板订单时的材料与金币退还比例缩放倍率 (1.0 = 标准) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_TemplateConstruction", meta=(ClampMin="0.0", ClampMax="2.0"))
	float GlobalTemplateRefundRatioScale = 1.0f;

	/** 全局模板地皮交互最大校验距离缩放倍率 (基准 1500cm，1.0 = 标准) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_TemplateConstruction", meta=(ClampMin="0.1", ClampMax="10.0"))
	float GlobalTemplateInteractionDistanceScale = 1.0f;
};

/**
 * HomelandBuilder (HB / HBF / HBT) 全局功能开关与调节参数总结构体（由 UHB_DeveloperSettings 与 UHB_ConfigDataAsset 共享）
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_FeatureConfig
{
	GENERATED_BODY()

	/** 01. 自由建造放置、碰撞检测、插槽吸附与预算控制 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_BuildPlacement")
	FHB_BuildPlacementFeatureConfig BuildPlacement;

	/** 02. 拆除、拾起移动、外观变体切换与撤销/重做 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BuildEditing")
	FHB_BuildEditingFeatureConfig BuildEditing;

	/** 03. 俯视建造会话、相机控制、预览射线与天花板剖切表现 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SessionAndPresentation")
	FHB_SessionAndPresentationFeatureConfig SessionAndPresentation;

	/** 04. 网络安全、地皮归属权校验与服务端请求限流 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_NetworkAndSecurity")
	FHB_NetworkAndSecurityFeatureConfig NetworkAndSecurity;

	/** 05. 耕作系统 (FarmSystem / HBF) 开关与倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_Farming")
	FHBF_FarmingFeatureConfig Farming;

	/** 06. 模板建造系统 (TemplateSystem / HBT) 开关与倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_TemplateConstruction")
	FHBT_TemplateFeatureConfig TemplateConstruction;
};

/**
 * HomelandBuilder 预设配置数据资产 (UPrimaryDataAsset)
 * 支持保存多套建造/农耕/模板风格预设（如写实生存预设、创造沙盒预设、极简性能预设）并在编译期或运行时一键切换。
 */
UCLASS(BlueprintType, meta=(DisplayName="HomelandBuilder Config Data Asset"))
class HOMELANDBUILDER_API UHB_ConfigDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** 预设描述名称 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Preset")
	FText PresetDisplayName;

	/** 完整功能开关与全局倍率配置 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(ShowOnlyInnerProperties))
	FHB_FeatureConfig Config;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("HB_ConfigDataAsset"), GetFName());
	}

	/** 构建写实生存预设（开启完整碰撞、规则校验、季节限制、干旱枯死与标准资源消耗） */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Settings")
	static UHB_ConfigDataAsset* MakeRealisticPreset(UObject* Outer = nullptr);

	/** 构建创造沙盒预设（免地皮归属限制、免预算与模板资源消耗、即刻完工、无季节/干旱死亡、双倍产量） */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Settings")
	static UHB_ConfigDataAsset* MakeCreativeSandboxPreset(UObject* Outer = nullptr);

	/** 构建极简性能预设（关闭精细碰撞扫描、关闭天花板剖切、关闭野生生成与蔓延以最小化 CPU/物理开销） */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|Settings")
	static UHB_ConfigDataAsset* MakeMinimalPerformancePreset(UObject* Outer = nullptr);
};
