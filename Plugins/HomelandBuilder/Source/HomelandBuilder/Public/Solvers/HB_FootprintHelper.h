// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UBuildingAssetDefinition;

/**
 * Footprint 解析 helper —— 解决「FootprintSize 在 DataAsset 中盲填很不直观」的问题。
 *
 * 解析优先级：
 *   1) Owner Actor（含蓝图 SimpleConstructionScript 与 CDO）上第一个 ComponentTag="Footprint" 的 UBoxComponent，
 *      使用其 UnscaledBoxExtent * RelativeScale3D * 2
 *      - 设计师在 Actor BP 编辑器里可以直接看到 Box gizmo 并拖拽改大小，所见即所得
 *   2) AssetDefinition.FootprintSize（非零时）
 *      - ISM-only 资产的 fallback；或者用户希望覆盖 BoxComponent 大小时
 *   3) PreviewMesh.Bounds.BoxExtent * 2
 *      - 最后兜底
 *   4) 保底 (100, 100, 100) 立方体（不写入 CachedFootprintSize，避免未加载资源永久污染缓存）
 */
namespace HB_FootprintHelper
{
	/**
	 * 解析资产 footprint 的世界尺寸（cm，AABB 大小）。详见上方优先级注释。
	 */
	HOMELANDBUILDER_API FVector ResolveFootprintSize(const UBuildingAssetDefinition* AssetDefinition);
}
