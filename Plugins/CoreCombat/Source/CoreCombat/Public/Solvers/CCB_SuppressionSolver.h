// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Types/CCB_SuppressionTypes.h"
#include "CCB_SuppressionSolver.generated.h"

/**
 * 压制与近失纯函数解算器 (WP6.2)
 * 两端确定性数学解算，无状态、无环境随机数漂移
 */
UCLASS()
class CORECOMBAT_API UCCB_SuppressionSolver : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 计算空间中一点到 3D 线段的最短欧式距离
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Suppression")
	static float ComputePointToSegmentDistance(
		const FVector& Point,
		const FVector& SegmentStart,
		const FVector& SegmentEnd);

	/**
	 * 基于最近距离与配置计算压制强度 (0.0f ~ 1.0f)
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Suppression")
	static float ComputeSuppressionIntensity(
		float ClosestDistance,
		const FCCB_SuppressionConfig& Config);

	/**
	 * 评估子弹弹道对特定目标的近失有效性并生成事件
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Suppression")
	static bool CheckNearMiss(
		const FVector& TargetHeadLocation,
		const FVector& BulletStart,
		const FVector& BulletEnd,
		const FCCB_SuppressionConfig& Config,
		FCCB_SuppressionEvent& OutEvent);

	/**
	 * 生成默认近失压制配置
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Suppression")
	static FCCB_SuppressionConfig MakeDefaultSuppressionConfig();
};
