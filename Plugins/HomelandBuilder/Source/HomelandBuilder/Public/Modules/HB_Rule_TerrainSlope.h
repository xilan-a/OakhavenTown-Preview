// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "Modules/HB_PlacementRule.h"
#include "HB_Rule_TerrainSlope.generated.h"

/**
 * 地形坡度与最小间距规则 (HB-WP2.2)
 * 检查放置点地面的法线坡度是否超过阈值，以及是否与已有对象距离过近。
 * 拒绝时输出结构化 ResultTag 与详细 FailureDetails。
 */
UCLASS(Blueprintable, EditInlineNew, DefaultToInstanced)
class HOMELANDBUILDER_API UHB_Rule_TerrainSlope : public UBuildPlacementRuleBase
{
	GENERATED_BODY()

public:
	/** 允许的最大坡度（度，0 表示完全水平，90 表示垂直） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Rules", meta=(ClampMin="0.0", ClampMax="89.0"))
	float MaxSlopeDegrees = 35.0f;

	/** 是否检测坡度（默认开启） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Rules")
	bool bCheckSlope = true;

	/** 与同地皮其他对象的最小间距（厘米，0 表示不限制间距） */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Rules", meta=(ClampMin="0.0"))
	float MinSpacingDistance = 0.0f;

	/** 表面检测通道 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="HomelandBuilder|Rules")
	TEnumAsByte<ECollisionChannel> GroundTraceChannel = ECC_WorldStatic;

	/**
	 * 纯几何评估函数（便于单测直接指定地面法线或已有对象列表）
	 */
	FBuildResult EvaluateWithNormalAndNeighbors(
		const FBuildPlacementRequest& Request,
		const FVector& GroundNormal,
		const TArray<FVector>& NeighborLocations,
		const TArray<FPlacedObjectId>& NeighborIds = {}) const;

	virtual FBuildResult Evaluate(
		const FBuildPlacementContext& Context,
		const FBuildPlacementRequest& Request,
		const UBuildingAssetDefinition* AssetDefinition) const override;
};
