// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "GameplayTagContainer.h"
#include "CCB_ThrowableContentSolvers.generated.h"

/**
 * 闪光弹受影响结果
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_FlashbangResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flashbang")
	float BlindDurationSeconds = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flashbang")
	float Intensity = 0.0f; // 0.0 ~ 1.0

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flashbang")
	bool bDirectView = false;
};

/**
 * 动态烟雾体积结构
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_SmokeVolume
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smoke")
	FVector Center = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smoke")
	float Radius = 300.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smoke")
	float SpawnTimeSeconds = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smoke")
	float TotalDurationSeconds = 15.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smoke")
	float ExpandDurationSeconds = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Smoke")
	float DissipateDurationSeconds = 3.0f;

	/** 计算指定时刻下的不透明度 (0.0 ~ 1.0) */
	float GetOpacityAtTime(float CurrentTimeSeconds) const;
};

/**
 * 投掷物批次纯逻辑解算器集合 (WP5.2)
 */
UCLASS()
class CORECOMBAT_API UCCB_ThrowableContentSolvers : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 闪光弹强度与致盲时长评估
	 * @param ViewerLocation 观察者眼睛位置
	 * @param ViewerForward 观察者视线朝向向量
	 * @param FlashOrigin 爆心位置
	 * @param MaxFlashDistance 最大生效距离 (cm)
	 * @param MaxDuration 最大致盲时长 (秒)
	 * @param bHasLineOfSight 是否具有视线通路 (无静态几何遮挡)
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Throwable|Flashbang")
	static FCCB_FlashbangResult EvaluateFlashbang(
		const FVector& ViewerLocation,
		const FVector& ViewerForward,
		const FVector& FlashOrigin,
		float MaxFlashDistance,
		float MaxDuration,
		bool bHasLineOfSight);

	/**
	 * 烟雾体积视线遮挡检测
	 * @param Start 视线起点 (如射手眼睛)
	 * @param End 视线终点 (如目标中心)
	 * @param ActiveVolumes 活跃的烟雾弹体积列表
	 * @param CurrentTimeSeconds 当前世界时间
	 * @param MinBlockingOpacity 认定为完全阻挡的最小不透明度阈值
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Throwable|Smoke")
	static bool IsSegmentBlockedBySmoke(
		const FVector& Start,
		const FVector& End,
		const TArray<FCCB_SmokeVolume>& ActiveVolumes,
		float CurrentTimeSeconds,
		float MinBlockingOpacity = 0.5f);

	/**
	 * 径向爆炸多采样点视线连通度计算 (输出 0.0 ~ 1.0 的未被完全遮挡比例)
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Throwable|Explosion")
	static float CalculateRadialCoverage(
		int32 UnoccludedSamplePoints,
		int32 TotalSamplePoints);
};
