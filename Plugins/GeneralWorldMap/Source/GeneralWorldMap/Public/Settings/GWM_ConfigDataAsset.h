// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "UObject/SoftObjectPtr.h"
#include "GWM_ConfigDataAsset.generated.h"

class UGWM_MapDataAsset;
class UMaterialInterface;

/**
 * GeneralWorldMap 全量功能开关与全局倍率参数结构。
 * 同时供 UGWM_MapSettings（Project Settings 默认配置）与 UGWM_ConfigDataAsset（外部预设数据资产）复用，
 * 严禁字段分叉，所有字段均在 GWM 子系统、组件、体积、求解器与 UI 控件中真实消费。
 */
USTRUCT(BlueprintType)
struct GENERALWORLDMAP_API FGWM_FeatureConfig
{
	GENERATED_BODY()

	// =========================================================================
	// 01_Defaults — 默认资产与瓦片流式加载
	// =========================================================================

	/** 默认地图配置数据资产。当 UGWM_MapManagerSubsystem::Initialize 时若未由外部预设，将自动同步加载并应用此资产 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Defaults",
		meta = (AllowedClasses = "/Script/GeneralWorldMap.GWM_MapDataAsset"))
	TSoftObjectPtr<UGWM_MapDataAsset> DefaultMapDataAsset =
		TSoftObjectPtr<UGWM_MapDataAsset>(FSoftObjectPath(TEXT("/GeneralWorldMap/Data/DA_GWM_MapConfig.DA_GWM_MapConfig")));

	/** 瓦片迷雾默认材质软引用。当 UGWM_MapTileWidget::TileBaseMaterial 未指定时回退使用此材质 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Defaults",
		meta = (AllowedClasses = "/Script/Engine.MaterialInterface"))
	TSoftObjectPtr<UMaterialInterface> DefaultTileFogMaterial =
		TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/GeneralWorldMap/UI/Materials/M_UI_MapTileFog.M_UI_MapTileFog")));

	/** 是否启用异步流式加载地图瓦片纹理（FStreamableManager::RequestAsyncLoad）。关闭时改为同步加载瓦片纹理 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Defaults")
	bool bEnableAsyncTileTextureStreaming = true;

	// =========================================================================
	// 02_FogOfWar — 战争迷雾与区域解锁
	// =========================================================================

	/** 是否启用战争迷雾（Fog of War）与区域探索遮蔽。关闭时全图区域默认视为已解锁，瓦片迷雾全透明且不隐藏迷雾内 POI */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_FogOfWar")
	bool bEnableFogOfWar = true;

	/** 是否启用场景区域解锁体积（AGWM_RegionUnlockVolume）重叠自动解锁迷雾区域 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_FogOfWar",
		meta = (EditCondition = "bEnableFogOfWar"))
	bool bEnableRegionUnlockVolumes = true;

	/** 瓦片迷雾消散插值速度全局倍率（缩放 UGWM_MapTileWidget::FogFadeSpeed，设为 0 时瞬时切换） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_FogOfWar",
		meta = (ClampMin = "0.0", ClampMax = "10.0", UIMin = "0.0", UIMax = "5.0", EditCondition = "bEnableFogOfWar"))
	float GlobalFogFadeSpeedScale = 1.0f;

	// =========================================================================
	// 03_POIAndClustering — 兴趣点注册、动态轮询、空间聚合与语义缩放
	// =========================================================================

	/** 是否允许场景兴趣点组件（UGWM_MapPOIComponent）向地图管理器注册 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_POIAndClustering")
	bool bEnablePOIRegistration = true;

	/** 动态 POI（bIsDynamic=true）坐标轮询定时器周期全局倍率（缩放 UGWM_MapPOIComponent::TrackingUpdateRate） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_POIAndClustering",
		meta = (ClampMin = "0.1", ClampMax = "10.0", UIMin = "0.25", UIMax = "4.0", EditCondition = "bEnablePOIRegistration"))
	float DynamicPOIUpdateIntervalScale = 1.0f;

	/** 是否启用世界地图缩放时的邻近 POI 空间聚合（Clustering）。关闭时所有可见 POI 独立显示 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_POIAndClustering")
	bool bEnablePOIClustering = true;

	/** 世界地图 POI 空间聚合屏幕像素阈值全局倍率（缩放 UGWM_WorldMapWidget::ClusterDistanceThreshold） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_POIAndClustering",
		meta = (ClampMin = "0.1", ClampMax = "5.0", UIMin = "0.25", UIMax = "3.0", EditCondition = "bEnablePOIClustering"))
	float GlobalClusterDistanceScale = 1.0f;

	/** 是否启用基于缩放层级的语义缩放过滤（Semantic Zoom Filtering）。关闭时忽略 POI 的 MinVisibleZoom/MaxVisibleZoom 限制 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_POIAndClustering")
	bool bEnableSemanticZoomFiltering = true;

	/** POI 最大可见距离全局倍率（缩放 FGWM_POITableRow::MaxVisibleDistance） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_POIAndClustering",
		meta = (ClampMin = "0.1", ClampMax = "5.0", UIMin = "0.25", UIMax = "3.0"))
	float GlobalPOIVisibleDistanceScale = 1.0f;

	// =========================================================================
	// 04_FastTravel — 快速传送与地面安全保护
	// =========================================================================

	/** 是否启用快速传送（Fast Travel）总开关。关闭时拒绝一切客户端与服务端传送请求 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_FastTravel")
	bool bEnableFastTravel = true;

	/** 全局强制允许传送到未解锁迷雾区域（为 true 时覆盖 UGWM_MapDataAsset::bAllowFastTravelToUndiscovered） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_FastTravel",
		meta = (EditCondition = "bEnableFastTravel"))
	bool bAllowFastTravelToUndiscoveredOverride = false;

	/** 快速传送冷却时间全局倍率（缩放 UGWM_MapPlayerProxyComponent::FastTravelCooldownSeconds，设为 0 时无冷却） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_FastTravel",
		meta = (ClampMin = "0.0", ClampMax = "10.0", UIMin = "0.0", UIMax = "5.0", EditCondition = "bEnableFastTravel"))
	float GlobalFastTravelCooldownScale = 1.0f;

	/** 快速传送安全半径校验全局倍率（缩放 UGWM_MapPlayerProxyComponent::FastTravelValidationRadius） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_FastTravel",
		meta = (ClampMin = "0.1", ClampMax = "5.0", UIMin = "0.25", UIMax = "3.0", EditCondition = "bEnableFastTravel"))
	float GlobalFastTravelValidationRadiusScale = 1.0f;

	/** 是否启用快速传送落点地面碰撞扫描修正（防止穿地或卡入建筑） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_FastTravel",
		meta = (EditCondition = "bEnableFastTravel"))
	bool bEnableFastTravelGroundSweep = true;

	/** 是否启用远距离传送流式区块未就绪时的 MOVE_None 冻结保护等待 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_FastTravel",
		meta = (EditCondition = "bEnableFastTravel"))
	bool bEnableFastTravelLatentGroundHold = true;

	// =========================================================================
	// 05_CustomMarkersAndNetwork — 自定义标记与多人位置同步
	// =========================================================================

	/** 是否启用玩家自定义地图标记（Custom Markers）功能。关闭时禁止新增标记且过滤已有自定义标记显示 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_CustomMarkersAndNetwork")
	bool bEnableCustomMarkers = true;

	/** 单玩家最大自定义标记数量上限全局倍率（缩放 UGWM_MapPlayerProxyComponent::MaxCustomMarkersPerPlayer） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_CustomMarkersAndNetwork",
		meta = (ClampMin = "0.1", ClampMax = "10.0", UIMin = "0.25", UIMax = "5.0", EditCondition = "bEnableCustomMarkers"))
	float GlobalMaxCustomMarkersScale = 1.0f;

	/** 新增自定义标记最小间隔冷却全局倍率（缩放 UGWM_MapPlayerProxyComponent::CustomMarkerAddCooldownSeconds） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_CustomMarkersAndNetwork",
		meta = (ClampMin = "0.0", ClampMax = "10.0", UIMin = "0.0", UIMax = "5.0", EditCondition = "bEnableCustomMarkers"))
	float GlobalCustomMarkerCooldownScale = 1.0f;

	/** 玩家位置代理组件（UGWM_MapPlayerProxyComponent）坐标与朝向同步周期全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_CustomMarkersAndNetwork",
		meta = (ClampMin = "0.1", ClampMax = "10.0", UIMin = "0.25", UIMax = "4.0"))
	float PlayerProxySyncIntervalScale = 1.0f;

	/** 是否启用远端队友图标 UV 坐标与朝向平滑插值。关闭时直接跳变到最新同步坐标 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_CustomMarkersAndNetwork")
	bool bEnableRemotePlayerInterpolation = true;

	// =========================================================================
	// 06_TrackingAndUI — 目标追踪、任务桥接、世界地图、小地图与罗盘
	// =========================================================================

	/** 是否启用主追踪目标（UGWM_TrackingSubsystem）屏幕边缘折算与到达自动脱锁功能 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_TrackingAndUI")
	bool bEnablePrimaryTargetTracking = true;

	/** 主追踪系统（UGWM_TrackingSubsystem）刷新周期全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_TrackingAndUI",
		meta = (ClampMin = "0.1", ClampMax = "10.0", UIMin = "0.25", UIMax = "4.0", EditCondition = "bEnablePrimaryTargetTracking"))
	float TrackingTickIntervalScale = 1.0f;

	/** 主追踪目标到达自动脱锁判定半径全局倍率（缩放 ArrivalRadius） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_TrackingAndUI",
		meta = (ClampMin = "0.1", ClampMax = "5.0", UIMin = "0.25", UIMax = "3.0", EditCondition = "bEnablePrimaryTargetTracking"))
	float GlobalArrivalRadiusScale = 1.0f;

	/** 是否启用任务追踪桥接子系统（UGWM_QuestTrackingSubsystem）任务目标高亮投影 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_TrackingAndUI")
	bool bEnableQuestTracking = true;

	/** 任务追踪动态目标（Actor）坐标轮询间隔全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_TrackingAndUI",
		meta = (ClampMin = "0.1", ClampMax = "10.0", UIMin = "0.25", UIMax = "4.0", EditCondition = "bEnableQuestTracking"))
	float QuestDynamicTargetUpdateIntervalScale = 1.0f;

	/** 是否允许小地图（UGWM_MiniMapWidget）绘制摄像机视野扇形锥（FOV Cone） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_TrackingAndUI")
	bool bEnableMiniMapFOVCone = true;

	/** 是否启用小地图（UGWM_MiniMapWidget）超出雷达半径目标的圆周边缘钳制（Edge Clamping） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_TrackingAndUI")
	bool bEnableMiniMapEdgeClamping = true;

	/** 是否启用顶部罗盘条（UGWM_CompassBarWidget）刻度与方位标记渲染 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_TrackingAndUI")
	bool bEnableCompassBar = true;

	/** 顶部罗盘条（UGWM_CompassBarWidget）POI 最大显示距离全局倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_TrackingAndUI",
		meta = (ClampMin = "0.1", ClampMax = "5.0", UIMin = "0.25", UIMax = "3.0", EditCondition = "bEnableCompassBar"))
	float CompassMaxPOIDistanceScale = 1.0f;

	/** 是否启用全屏世界地图（UGWM_WorldMapWidget）鼠标悬停 POI / 聚合簇气泡提示（Tooltip） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_TrackingAndUI")
	bool bEnableWorldMapHoverTooltip = true;
};

/**
 * GeneralWorldMap 可复用预设配置数据资产（UPrimaryDataAsset）。
 * 策划可在 Content Browser 中创建多个预设（如「标准探索模式」「硬核无快速传送模式」「轻量性能模式」），
 * 并挂载到 Project Settings -> Plugins -> GeneralWorldMap 的 OverrideConfigAsset 上实现一键切换。
 */
UCLASS(BlueprintType, Const)
class GENERALWORLDMAP_API UGWM_ConfigDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** 预设配置内容（与 Project Settings 默认配置同构） */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Config", meta = (ShowOnlyInnerProperties))
	FGWM_FeatureConfig Config;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("GWM_ConfigDataAsset"), GetFName());
	}

	/** 构建标准探索模式预设 */
	UFUNCTION(BlueprintPure, Category = "GeneralWorldMap|Settings")
	static FGWM_FeatureConfig MakeDefaultPreset();

	/** 构建硬核探索预设（开启迷雾、禁用快速传送、缩短可见距离） */
	UFUNCTION(BlueprintPure, Category = "GeneralWorldMap|Settings")
	static FGWM_FeatureConfig MakeHardcoreExplorationPreset();

	/** 构建低开销性能预设（拉长轮询间隔、关闭平滑插值与视野锥） */
	UFUNCTION(BlueprintPure, Category = "GeneralWorldMap|Settings")
	static FGWM_FeatureConfig MakeLowOverheadPreset();
};
