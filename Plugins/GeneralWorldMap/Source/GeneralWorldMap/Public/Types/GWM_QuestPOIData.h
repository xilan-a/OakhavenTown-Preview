// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "GWM_QuestPOIData.generated.h"

/**
 * 单个任务追踪 POI 的轻量渲染数据。
 * 由 GWM_QuestTrackingSubsystem 构建，供 WorldMapWidget / MiniMapWidget 的 NativePaint 使用。
 */
USTRUCT(BlueprintType)
struct GENERALWORLDMAP_API FGWM_QuestPOIEntry
{

	GENERATED_BODY()

	/** 归一化 2D 坐标 (UV [0-1])，由 MapManagerSubsystem 投影计算 */
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|QuestTracking")
	FVector2D Normalized2D = FVector2D(0.5f, 0.5f);

	/** 三维世界坐标，保留高精度 3D 定位与 Z 轴高度 */
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|QuestTracking")
	FVector WorldLocation = FVector::ZeroVector;

	/** 该任务的分配颜色（KCD2 风格：同一任务共享颜色） */
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|QuestTracking")
	FLinearColor QuestColor = FLinearColor::White;

	/** 当前阶段编号（按阶段顺序，从 1 开始；同一任务的不同阶段会显示不同数字） */
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|QuestTracking")
	int32 QuestNumber = 0;

	/** 来源任务的 QuestTag（用于点击跳转/高亮/关联 Journal） */
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|QuestTracking", meta = (Categories = "Quest"))
	FGameplayTag QuestTag;

	/** 是否基于 NPC 位置动态追踪（需要每帧查询 NPC 世界坐标） */
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|QuestTracking")
	bool bIsDynamicNPCTarget = false;

	/** 是否为区域搜索（连线围成多边形） */
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|QuestTracking")
	bool bIsSearchArea = false;

	/** 如果是区域搜索，包含构成多边形的顶点序列 (UV) */
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|QuestTracking")
	TArray<FVector2D> AreaVertices;

	/** 如果是区域搜索，缓存耳切法（Ear-Clipping）多边形三角剖分的索引列表 */
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|QuestTracking")
	TArray<int32> AreaTriangleIndices;

	/** 如果是 NPC 追踪，存储 NPC 标签用于运行时查找位置 */
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|QuestTracking", meta = (Categories = "NPC"))
	FGameplayTag NPCTag;

	/** 针对同一任务存在多个目标点或搜索区时的唯一子目标 GUID */
	UPROPERTY(BlueprintReadOnly, Category = "MapSystem|QuestTracking")
	FGuid SubTargetId;

	/** 任务本地化显示标题 (可选，大地图悬停提示时显示) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|QuestTracking")
	FText QuestTitle;

	/** 任务目标/阶段描述文本 (可选) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|QuestTracking")
	FText ObjectiveText;
};

/**
 * 外部任务系统向地图提供的通用任务源数据
 */
USTRUCT(BlueprintType)
struct GENERALWORLDMAP_API FGWM_QuestSourceData
{
	GENERATED_BODY()

	/** 任务唯一标识 Tag */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|QuestTracking", meta = (Categories = "Quest"))
	FGameplayTag QuestTag;

	/** 任务本地化标题 (可选) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|QuestTracking")
	FText QuestTitle;

	/** 当前阶段目标文本 (可选) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|QuestTracking")
	FText ObjectiveText;

	/** 当前阶段编号（1-indexed，用于地图上显示的数字） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|QuestTracking")
	int32 StageOrdinal = 1;

	/** 静态世界位置列表（如果 bIsSearchArea 为 true 且点数 >= 3，则构成区域搜索多边形） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|QuestTracking")
	TArray<FVector> WorldLocations;

	/** 是否为区域搜索 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|QuestTracking")
	bool bIsSearchArea = false;

	/** 动态追踪的目标标签列表（如 NPC 标签，将在场景中动态解析对应 Actor 坐标） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MapSystem|QuestTracking", meta = (Categories = "NPC"))
	TArray<FGameplayTag> DynamicTargetTags;
};
