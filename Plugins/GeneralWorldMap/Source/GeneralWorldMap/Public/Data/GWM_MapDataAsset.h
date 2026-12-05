// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Styling/SlateBrush.h"
#include "GWM_MapData.h"
#include "GWM_MapDataAsset.generated.h"

class UTexture2D;

USTRUCT(BlueprintType)
struct FGWM_POIIconConfig
{
    GENERATED_BODY()

    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Data")
    FText DisplayName;

    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Data")
    FSlateBrush IconBrush;

    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Data")
    FVector2D IconSize = FVector2D(32.f, 32.f);

    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Data")
    FLinearColor IconColor = FLinearColor::White;

    // 是否在地图图例中显示
    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Data")
    bool bShowInLegend = true;

    // 最小可见缩放层级（<=0 表示不设下限）
    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Data", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "5.0"))
    float MinVisibleZoom = 0.0f;

    // 最大可见缩放层级（<=0 表示不设上限）
    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Data", meta = (ClampMin = "0.0", UIMin = "0.0", UIMax = "5.0"))
    float MaxVisibleZoom = 0.0f;

    // 是否豁免聚类合并（核心地标如主城、关键传送点、核心任务点不被合并进聚合圈）
    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Data")
    bool bNeverCluster = false;

    /** 检查指定缩放层级是否在当前 POI 类型的可见范围内（<=0 表示不设限制） */
    bool IsZoomVisible(float Zoom) const
    {
        if (MinVisibleZoom > 0.0f && Zoom < MinVisibleZoom) return false;
        if (MaxVisibleZoom > 0.0f && Zoom > MaxVisibleZoom) return false;
        return true;
    }
};

/**
 * 
 */
UCLASS(BlueprintType)
class GENERALWORLDMAP_API UGWM_MapDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()
	
public:
    // 地图语义唯一标识（如 Map.World.MainIsland）
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MapSystem|Data", meta = (Categories = "Map.World"))
    FGameplayTag MapId;

    // 数据架构版本号，用于版本兼容与迁移检查
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MapSystem|Data")
    int32 SchemaVersion = 1;

    // 区域标签到本地化显示名称的映射（避免 UI 硬编码特定关卡区域名）
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|Regions", meta = (Categories = "Map.Region"))
    TMap<FGameplayTag, FText> RegionDisplayNames;

    // 所有不规则自定义地图切片配置
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MapSystem|Tiles")
    TArray<FGWM_MapTileConfig> MapTiles;

    // 关卡离线烘焙的静态 POI 底座列表（解决 World Partition 卸载态 POI 丢失与跨区传送）
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MapSystem|WorldPartition")
    TArray<FGWM_BakedPOIEntry> BakedStaticPOIs;

    // 整个大地图的理论边界（用于计算整体缩放、限制拖拽区域）
    // 建议：这个 Bounds 必须能包裹住所有的 MapTiles。
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MapSystem|Tiles")
    FGWM_MapBounds GlobalMapBounds;

    // 切片加载失败或异步加载未就绪时的占位材质/纹理
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MapSystem|Tiles")
    TSoftObjectPtr<UTexture2D> PlaceholderTileTexture;

    // 允许玩家放置的自定义标记列表
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MapSystem|Data", meta = (Categories = "Map.POI"))
    TArray<FGameplayTag> CustomMarkerOptions;

    // POI 标签到图标配置的映射字典
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MapSystem|Data", meta = (Categories = "Map.POI"))
    TMap<FGameplayTag, FGWM_POIIconConfig> POIIconConfigs;

    // 默认回退配置
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MapSystem|Data")
    FGWM_POIIconConfig DefaultIconConfig;

    // 默认玩家箭头 Brush (程序化 Chevron 纹理或项目自定义箭头)
    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Brushes")
    FSlateBrush PlayerArrowBrush;

    // 默认聚类图标 Brush (程序化 CircleBadge 纹理或聚合底图)
    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Brushes")
    FSlateBrush ClusterPOIBrush;

    // 默认回退 POI Brush (程序化 DiamondPin 纹理或默认标记)
    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Brushes")
    FSlateBrush DefaultPOIBrush;

    // 默认任务追踪 POI Brush (程序化 CircleBadge 纹理或任务标记)
    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MapSystem|Brushes")
    FSlateBrush QuestPOIBrush;

    // ---- POI 追踪与导航配置 ----
    // 追踪判定到达距离（厘米），当玩家与目标距离小于此值时，状态推进为 Reached
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MapSystem|Tracking", meta = (ClampMin = "50.0", UIMin = "100.0", UIMax = "5000.0"))
    float TrackingArrivalDistance = 500.0f;

    // HUD 屏幕边缘指示器的安全边缘边距（像素，Left, Top, Right, Bottom）
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MapSystem|Tracking")
    FMargin IndicatorScreenEdgePadding = FMargin(60.0f, 60.0f, 60.0f, 60.0f);

    // 快速传送时的默认安全落地点高度/位置偏移（厘米），防止传送后卡入地面碰撞体
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MapSystem|Tracking")
    FVector FastTravelSafetyOffset = FVector(0.0f, 0.0f, 100.0f);

    // 是否允许未完全探索/未解锁的 POI 快速传送（默认严格只允许已探索/已解锁）
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MapSystem|Tracking")
    bool bAllowFastTravelToUndiscovered = false;

    // 获取配置的便捷函数
    const FGWM_POIIconConfig& GetIconConfig(const FGameplayTag& Tag) const;

    /** 获取指定区域标签对应的本地化展示名称（未配置时返回空 FText） */
    UFUNCTION(BlueprintCallable, BlueprintPure, Category = "MapSystem|Regions")
    FText GetRegionDisplayName(UPARAM(meta = (Categories = "Map.Region")) FGameplayTag RegionTag) const;

    /** 根据当前的 GlobalMapBounds 重新计算所有 BakedStaticPOIs 的 Normalized2D 归一化坐标 */
    UFUNCTION(BlueprintCallable, Category = "MapSystem|Data")
    void UpdateBakedPOIsNormalized2D();

#if WITH_EDITOR
    virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

    /** 校验数据资产的完整性（检查切片、边界、图标及自定义标记配置） */
    UFUNCTION(BlueprintCallable, Category = "MapSystem|Validation")
    bool ValidateDataAsset(TArray<FString>& OutValidationErrors) const;

    /** Batch-load tile textures before UI construction so map widgets never block on LoadSynchronous(). */
    void PreloadTileTextures(const UObject* WorldContextObject = nullptr);

    /** 异步请求加载所有切片纹理 */
    void RequestAsyncLoadTileTextures(TFunction<void()> OnComplete = nullptr, const UObject* WorldContextObject = nullptr);

    /** 判断指定切片纹理是否已加载完毕 */
    UFUNCTION(BlueprintPure, Category = "MapSystem|Tiles", meta = (WorldContext = "WorldContextObject"))
    bool IsTileTextureLoaded(const FGWM_MapTileConfig& TileConfig, const UObject* WorldContextObject = nullptr) const;

    /** 判断是否所有切片均已完成加载 */
    UFUNCTION(BlueprintPure, Category = "MapSystem|Tiles", meta = (WorldContext = "WorldContextObject"))
    bool AreAllTilesLoaded(const UObject* WorldContextObject = nullptr) const;

    /** 获取占位纹理对象（仅返回已加载/子系统强引用托管的纹理，不在纯查询中阻塞同步加载） */
    UFUNCTION(BlueprintPure, Category = "MapSystem|Tiles", meta = (WorldContext = "WorldContextObject"))
    UTexture2D* GetPlaceholderTexture(const UObject* WorldContextObject = nullptr) const;

    /** Returns the already-loaded tile texture for a config, or nullptr if it has not been preloaded yet. */
    UTexture2D* GetLoadedTileTexture(const FGWM_MapTileConfig& TileConfig, const UObject* WorldContextObject = nullptr) const;

    /**
     * 根据全局地图边界和切片网格规格计算指定切片的世界中心与范围（统一烘焙与编辑器切片轴向映射）
     */
    UFUNCTION(BlueprintPure, Category = "MapSystem|Tiles")
    static void CalculateGridTilePlacement(
        const FGWM_MapBounds& Bounds,
        int32 GridX,
        int32 GridY,
        int32 Col,
        int32 Row,
        FVector2D& OutTileCenter,
        FVector2D& OutTileExtent);
};
