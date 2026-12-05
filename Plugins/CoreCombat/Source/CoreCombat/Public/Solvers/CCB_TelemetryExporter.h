// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "CCB_TelemetryExporter.generated.h"

/**
 * 单局武器遥测脱敏快照 (WP6.8 / D36: 仅写本地文件，不含个人标识)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MatchTelemetryRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telemetry")
	FString WeaponId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telemetry")
	int32 TotalShotsFired = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telemetry")
	int32 TotalHitsConfirmed = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telemetry")
	int32 Kills = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telemetry")
	float FirstShotTimeToHitMs = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telemetry")
	float AverageRewindDistanceMs = 0.0f;
};

/**
 * 战斗遥测数据序列化库
 */
UCLASS()
class CORECOMBAT_API UCCB_TelemetryExporter : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 将遥测快照序列化为单行脱敏 JSONL 字符串
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Telemetry")
	static FString FormatRecordToJsonLine(const FCCB_MatchTelemetryRecord& Record);

	/**
	 * 计算命中率 (0.0f ~ 1.0f)
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Telemetry")
	static float CalculateHitAccuracy(const FCCB_MatchTelemetryRecord& Record);
};
