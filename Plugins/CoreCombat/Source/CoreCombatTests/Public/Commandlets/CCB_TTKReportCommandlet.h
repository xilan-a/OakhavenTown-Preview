// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "Solvers/CCB_SimulationLibrary.h"
#include "CCB_TTKReportCommandlet.generated.h"

/**
 * 目标带范围定义
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_TTKTargetBand
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	FName WeaponCategory = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float DistanceMeters = 25.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float MinAllowedTTK = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float MaxAllowedTTK = 0.60f;
};

/**
 * 武器改装对比结果
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_TTKComparisonResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	FName BaseWeaponName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	FName ModifiedWeaponName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float TTKDelta = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	int32 ShotsToKillDelta = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float RawDPSDelta = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float EffectiveDPSDelta = 0.0f;
};

/**
 * 单条 TTK 报告矩阵条目
 */
USTRUCT(BlueprintType)
struct CORECOMBATTESTS_API FCCB_TTKReportEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	FName WeaponName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	FString ScenarioName = TEXT("Default");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float DistanceMeters = 20.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float TheoreticalTTK = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float ExpectedTTK_Median = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float ExpectedTTK_P90 = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float PreAttackTTK = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	int32 ShotsToKill = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float RawDPS = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float EffectiveDPS = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	bool bTargetBandViolation = false;
};

/**
 * WP3.1 CCB_TTKReport Commandlet (-run=CCB_TTKReport)
 * 命令行工具与 CI 闸门：遍历真实武器资产或标准军火库生成多维 TTK 报告，对比 Golden Table，超限拦截。
 */
UCLASS()
class CORECOMBATTESTS_API UCCB_TTKReportCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UCCB_TTKReportCommandlet();

	virtual int32 Main(const FString& Params) override;

	/** 生成多武器 × 多场景 × 多距离的完整评估矩阵 */
	static TArray<FCCB_TTKReportEntry> GenerateReportMatrix(
		const TArray<FCCB_TTKWeaponStats>& Weapons,
		const TArray<TTuple<FString, FCCB_TargetScenario>>& Scenarios,
		const TArray<float>& Distances,
		const TArray<FCCB_TTKTargetBand>& TargetBands);

	/** 将报告矩阵格式化为标准 CSV 字符串 */
	static FString MatrixToCSV(const TArray<FCCB_TTKReportEntry>& Entries);

	/** 将报告矩阵格式化为 JSON 字符串 (使用 TJsonWriterFactory 正确转义) */
	static FString MatrixToJSON(const TArray<FCCB_TTKReportEntry>& Entries);

	/** 与 Golden Table 对比，校验全行标识与全部指标，返回是否在容差内，并输出差异说明 */
	static bool CompareWithGolden(
		const FString& CurrentCSV,
		const FString& GoldenCSV,
		float RelativeTolerance,
		FString& OutDiffReport);

	/** 对比两把武器或改装前后的 TTK 差异 */
	static FCCB_TTKComparisonResult CompareWeapons(
		const FCCB_TTKWeaponStats& BaseWeapon,
		const FCCB_TTKWeaponStats& ModWeapon,
		const FCCB_TargetScenario& Scenario,
		float DistanceMeters);

	/** 获取标准 8 把武器的测试基准数值 */
	static TArray<FCCB_TTKWeaponStats> GetStandardWeaponArsenal();

	/** 从 AssetRegistry 扫描真实 UCCB_WeaponDefinition 资产构建军火库 */
	static TArray<FCCB_TTKWeaponStats> LoadWeaponArsenalFromAssets();
};
