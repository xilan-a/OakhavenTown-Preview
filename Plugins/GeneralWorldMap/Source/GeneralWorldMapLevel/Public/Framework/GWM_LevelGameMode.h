// Copyright @Xilan. Showcase Level & QA Testbed GameMode.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GWM_LevelGameMode.generated.h"

class UTexture2D;
class UGWM_MapDataAsset;

/**
 * 演示关卡专属 GameMode，纯 C++ 启动并自动生成内存级运行时地图数据资产与切片纹理。
 */
UCLASS()
class GENERALWORLDMAPLEVEL_API AGWM_LevelGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AGWM_LevelGameMode(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;

	/** 获取由本 GameMode 在内存中生成的运行时地图配置资产 */
	UFUNCTION(BlueprintPure, Category = "MapSystem|Showcase")
	UGWM_MapDataAsset* GetRuntimeMapDataAsset() const { return RuntimeMapDataAsset; }

	/** 保证在任何端 (服务端或联机客户端) 均构建好纯内存级运行时地图配置资产与 4 张切片纹理（DS 跳过纹理创建） */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Showcase")
	static UGWM_MapDataAsset* EnsureRuntimeMapDataAsset(UWorld* World);

	/** 保证在任何端 (服务端或联机客户端) 均注入展区 4 任务源 (凹多边形搜索区与动态 NPC 追踪) */
	UFUNCTION(BlueprintCallable, Category = "MapSystem|Showcase")
	static void EnsureRuntimeQuestSources(UWorld* World);

	/** 创建一块带有网格和边框的程序化切片纹理 */
	static UTexture2D* CreateProceduralTileTexture(int32 Width, int32 Height, const FColor& BaseColor, const FColor& BorderColor);

	/** 创建玩家指向箭头程序化纹理 (64x64 RGBA) */
	static UTexture2D* CreateChevronTexture(int32 Width = 64, int32 Height = 64);

	/** 创建聚类与任务徽章圆形程序化纹理 (64x64 RGBA) */
	static UTexture2D* CreateCircleBadgeTexture(int32 Width = 64, int32 Height = 64);

	/** 创建地标菱形程序化纹理 (64x64 RGBA) */
	static UTexture2D* CreateDiamondPinTexture(int32 Width = 64, int32 Height = 64);

protected:
	/** 运行时内存持有的地图数据资产，防止被 GC */
	UPROPERTY(Transient)
	TObjectPtr<UGWM_MapDataAsset> RuntimeMapDataAsset;

	/** 运行时生成的切片纹理强引用缓存，防止被 GC */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UTexture2D>> ProceduralTileTextures;
};
