// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UWorld;

/**
 * 试验场配色工具：为运行时生成的原型网格提供分区配色，
 * 替代 /Engine/BasicShapes 默认灰材质。所有 MID 按颜色缓存复用，
 * 双端（服务端/客户端）各自本地应用——材质设置不经网络复制。
 */
struct FCCB_LevelVisualUtils
{
	/** 按颜色取/建 DefaultColorway 平色 MID（道具/机台/假人）。 */
	static UMaterialInstanceDynamic* GetColorwayMID(const FLinearColor& Color);

	/** 按表面色取/建 PrototypeGrid MID（保留网格线，用于地板/墙体）。 */
	static UMaterialInstanceDynamic* GetGridMID(const FLinearColor& SurfaceColor);

	/** 给单个网格组件上平色（槽位 0）。 */
	static void ApplyMeshColor(UStaticMeshComponent* MeshComp, const FLinearColor& Color);

	/**
	 * 全场景配色洗涤：把仍使用引擎默认材质（None / BasicShapeMaterial /
	 * WorldGridMaterial / 默认表面材质）的静态网格按 Actor 类别上色。
	 * 幂等——已非默认材质的组件自动跳过；客户端重复调用可覆盖后到达的复制 Actor。
	 * @return 本次实际着色的组件数。
	 */
	static int32 ColorWashWorld(UWorld* World);

	/** 类别 → 语义色（Dummy 橙红 / 机台青 / 展台蓝…），未命中时按名称哈希取调色板。 */
	static FLinearColor GetCategoryColor(const FString& ActorClassName, const FString& ActorName);

	/** 五翼地板分区主色（中央/北/东/南/西）。 */
	static FLinearColor GetWingFloorColor(const FString& DebugName);
};
