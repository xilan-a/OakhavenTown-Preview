// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "Validation/CCB_AssetValidator.h"
#include "CCB_ValidateCommandlet.generated.h"

/**
 * UCCB_ValidateCommandlet
 * 命令行校验工具：-run=CCB_Validate [-Suppressions=path] [-ReportOut=path]
 * 遍历战斗资产并运行规则检测，根据未抑制 Error 数量返回退出码 (0=Pass, 1=Fail)
 */
UCLASS()
class CORECOMBATTESTS_API UCCB_ValidateCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UCCB_ValidateCommandlet();

	virtual int32 Main(const FString& Params) override;

	/** 执行指定批次资产的快速校验并返回退出码 */
	static int32 RunValidationBatch(
		const TArray<FCCB_ValidationIssue>& InIssues,
		const TSet<FString>& InSuppressions,
		FString& OutReportSummary);
};
