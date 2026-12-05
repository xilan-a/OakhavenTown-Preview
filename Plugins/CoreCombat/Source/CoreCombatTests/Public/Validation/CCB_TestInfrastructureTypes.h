// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Sandbox/CCB_ShootingTargetActor.h"
#include "Debug/CCB_NetDebugTypes.h"
#include "CCB_TestInfrastructureTypes.generated.h"

/**
 * 网络仿真矩阵场景配置
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_NetworkMatrixScenario
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|CI")
	float LatencyMs = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|CI")
	float JitterMs = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|CI")
	float PacketLossRate = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|CI")
	ECCB_TargetMovementMode TargetMovement = ECCB_TargetMovementMode::Static;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|CI")
	FName WeaponCategory = TEXT("Rifle");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|CI")
	int32 ShotCount = 200;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|CI")
	int32 RandomSeed = 1337;
};

/**
 * 质量与性能预算门限
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_QualityBudget
{
	GENERATED_BODY()

	// 允许的最大误判率（客户端判中而服务端判失）
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|CI")
	float MaxMispredictionRate = 0.05f;

	// 最低爆头判定一致率
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|CI")
	float MinHeadshotConsistency = 0.95f;

	// 单发射线回溯判定平均 CPU 开销上限 (微秒)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|CI")
	float MaxCpuMicrosecondsPerShot = 150.0f;

	// 最大允许时钟累积漂移 (毫秒)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|CI")
	float MaxClockDriftMs = 1.0f;
};

/**
 * 单个矩阵场景执行的度量统计结果
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_MatrixRunResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	FCCB_NetworkMatrixScenario Scenario;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	int32 TotalShots = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	int32 ClientHits = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	int32 ServerHits = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	int32 ClientHeadshots = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	int32 ServerHeadshots = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	float MispredictionRate = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	float HeadshotConsistency = 1.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	int32 RejectionCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	float AverageCpuMicroseconds = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	float EstimatedBandwidthBps = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	bool bPassBudget = true;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	FString DetailMessage;
};

/**
 * 长期浸泡稳定性仿真结果
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_SoakTestResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	int32 Iterations = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	float FinalClockDriftMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	int32 BufferCapacity = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	int32 OverwriteCycleCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	bool bSuccess = true;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CoreCombat|CI")
	FString Summary;
};

/**
 * CI 夜间网络仿真驱动器与指标导出纯逻辑类
 */
class CORECOMBATTESTS_API FCCB_NightlyMatrixRunner
{
public:
	// 执行单个网络矩阵场景仿真
	static FCCB_MatrixRunResult RunScenario(const FCCB_NetworkMatrixScenario& Scenario, const FCCB_QualityBudget& Budget);

	// 执行标准夜间矩阵全套测试（覆盖延迟/抖动/丢包/运动/武器代表性组合）
	static TArray<FCCB_MatrixRunResult> RunStandardMatrixSuite(const FCCB_QualityBudget& Budget);

	// 导出测试指标为时间序列 JSON 格式字符串
	static FString ExportResultsToJson(const TArray<FCCB_MatrixRunResult>& Results);

	// 执行长时间浸泡稳定性仿真
	static FCCB_SoakTestResult RunSoakSimulation(int32 IterationCount, float StepDeltaSeconds, int32 Seed);
};
