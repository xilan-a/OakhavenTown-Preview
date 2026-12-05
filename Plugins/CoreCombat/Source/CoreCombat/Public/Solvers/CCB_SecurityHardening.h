// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CCB_SecurityHardening.generated.h"

/**
 * 安全加固、向量消毒与敌对输入审计解算器 (WP6.6 / R22 铁律)
 */
UCLASS()
class CORECOMBAT_API UCCB_SecurityHardening : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 对客户端传入的三维向量进行统一消毒 (剔除 NaN 与 Inf)
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Security")
	static FVector SanitizeVector(
		const FVector& InVector,
		const FVector& Fallback = FVector::ZeroVector);

	/**
	 * 校验客户端驱动的批次容量硬上限 (R22 铁律: 防御 RPC 洪水)
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Security")
	static bool ValidateBatchSize(int32 RequestedBatchSize, int32 HardLimit = 32);

	/**
	 * 更新可疑度评分 (带时间衰减，平滑聚合拒绝原因)
	 * @param CurrentScore 当前累积可疑分
	 * @param AddedScore 本次新增违规分
	 * @param DeltaTime 经过时间 (秒)
	 * @param DecayRate 每秒衰减分值 (默认 2.0 分/秒)
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Security")
	static float UpdateSuspicionScore(
		float CurrentScore,
		float AddedScore,
		float DeltaTime,
		float DecayRate = 2.0f);

	/**
	 * 判定当前可疑分是否已突破封禁/告警阈值 (默认 100.0)
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Security")
	static bool IsSuspicionThresholdBreached(float Score, float Threshold = 100.0f);
};
