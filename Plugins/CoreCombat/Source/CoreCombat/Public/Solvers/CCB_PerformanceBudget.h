// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CCB_PerformanceBudget.generated.h"

/**
 * 战斗模块单帧性能耗时快照 (WP6.4)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_PerformanceSnapshot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Budget")
	float LagCompensationMs = 0.0f; // 延迟补偿对象采样耗时

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Budget")
	float FireControllerMs = 0.0f; // 开火逻辑与弹道解算耗时

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Budget")
	float PresentationMs = 0.0f; // 客户端表现层派发耗时

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Budget")
	int32 SteadyStateAllocationsPerShot = 0; // 稳态射击堆分配次数 (必须为 0)
};

/**
 * 性能预算规则与校验器 (R23 铁律: 超预算按失败处理)
 */
UCLASS()
class CORECOMBAT_API UCCB_PerformanceBudget : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// 初始性能预算标准 (待 R12 校验后冻结)
	static constexpr float MaxServerBudgetMs = 0.50f;
	static constexpr float MaxLagCompBudgetMs = 0.20f;
	static constexpr float MaxClientPresentationMs = 0.30f;

	/**
	 * 校验指定性能快照是否完全符合 CI 门禁预算
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Budget")
	static bool ValidatePerformanceBudget(
		const FCCB_PerformanceSnapshot& Snapshot,
		FString& OutViolationReason);
};
