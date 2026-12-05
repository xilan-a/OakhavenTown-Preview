// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Types/GWM_MapData.h"
#include "GWM_MapBakeBounds.generated.h"

class UBoxComponent;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class UMaterialParameterCollection;

UENUM(BlueprintType)
enum class EWorldMapBakePass : uint8
{
    BaseColor       UMETA(DisplayName="BaseColor"),
    Height          UMETA(DisplayName="Height"),
    RoadMask        UMETA(DisplayName="RoadMask"),
    WaterMask       UMETA(DisplayName="WaterMask"),
    BuildingMask    UMETA(DisplayName="BuildingMask"),
    ForestMask      UMETA(DisplayName="ForestMask"),
    ExplorableMask  UMETA(DisplayName="ExplorableMask")
};

/**
 * 地图烘焙与边界定义工具 Actor
 * 放置在关卡中以定义小地图/世界地图的物理边界，并可通过 SceneCaptureComponent 烘焙底图
 */
UCLASS(Blueprintable)
class GENERALWORLDMAP_API AGWM_MapBakeBounds : public AActor
{
	GENERATED_BODY()
	
public:	
	AGWM_MapBakeBounds();

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

public:
	// 用于定义烘焙区域的边界框
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapBake|Components")
	TObjectPtr<UBoxComponent> BoundsBox;

#if WITH_EDITORONLY_DATA
	// 用于捕获地图正交俯视图的摄像机组件（仅编辑器烘焙使用，打包至 Shipping/DS 时自动裁剪）
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MapBake|Components")
	TObjectPtr<USceneCaptureComponent2D> SceneCapture;

	// --- 渲染目标 (Render Targets，仅编辑器数据) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapBake|Settings")
	TObjectPtr<UTextureRenderTarget2D> RT_BaseColor;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapBake|Settings")
	TObjectPtr<UTextureRenderTarget2D> RT_Height;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapBake|Settings")
	TObjectPtr<UTextureRenderTarget2D> RT_Mask;

	// --- 材质参数集 (MPC，仅编辑器数据) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapBake|Settings")
	TObjectPtr<UMaterialParameterCollection> BakeMPC;
#endif // WITH_EDITORONLY_DATA

	// 获取地图包围盒数据 (面向对象的封装)
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "MapBake|Bounds")
	FGWM_MapBounds GetMapBounds() const;

	// 获取世界的最小 X 坐标
	UFUNCTION(BlueprintPure, Category = "MapBake|Bounds")
	float GetWorldMinX() const;

	// 获取世界的最大 X 坐标
	UFUNCTION(BlueprintPure, Category = "MapBake|Bounds")
	float GetWorldMaxX() const;

	// 获取世界的最小 Y 坐标
	UFUNCTION(BlueprintPure, Category = "MapBake|Bounds")
	float GetWorldMinY() const;

	// 获取世界的最大 Y 坐标
	UFUNCTION(BlueprintPure, Category = "MapBake|Bounds")
	float GetWorldMaxY() const;

	// --- 切片网格烘焙配置 (Tile Grid Baking) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapBake|Tiling", meta = (ClampMin = "1", ClampMax = "16"))
	int32 TileGridX = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapBake|Tiling", meta = (ClampMin = "1", ClampMax = "16"))
	int32 TileGridY = 2;

#if WITH_EDITOR
	// 编辑器工具：点击按钮触发手动捕获。
	// 整套烘焙流程依赖磁盘 IO、FlushRenderingCommands、SceneCapture 等仅在编辑器环境合理的操作，
	// 在 Shipping 构建里没有任何业务意义，因此用 WITH_EDITOR 包裹避免被打包到运行时。
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "MapBake|Actions")
	void CaptureMap();

	// 导出渲染目标到本地磁盘文件 (自动处理 Alpha 问题)。仅编辑器。
	UFUNCTION(BlueprintCallable, Category = "MapBake|Actions")
	void ExportMap(UTextureRenderTarget2D* TargetRT, const FString& FilePath, const FString& FileName);

	// --- 多通道分层烘焙支持 (Multi-Pass Baking) ---。仅编辑器。
	UFUNCTION(BlueprintCallable, Category = "MapBake|Actions")
	void SetBakePass(EWorldMapBakePass Pass);

	UFUNCTION(BlueprintCallable, Category = "MapBake|Actions")
	bool BakeAllPassesForCurrentBounds(float CaptureHeight, const FString& OutputFolder, const FString& BaseFileName);

	// 自动按 GridX * GridY 分块烘焙切片并可选更新 MapDataAsset->MapTiles。仅编辑器。
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "MapBake|Actions")
	int32 BakeGridTiles(class UGWM_MapDataAsset* InDataAsset, float CaptureHeight, const FString& OutputFolder, const FString& BaseFileName);
#endif // WITH_EDITOR
};
