// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CCB_SuppressionTypes.generated.h"

/**
 * 近失与压制配置参数 (WP6.2)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_SuppressionConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suppression")
	float NearMissRadius = 150.0f; // 触发近失判定的最大空间半径 (cm)

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suppression")
	float FalloffExponent = 1.5f; // 压制强度随距离衰减的指数曲线

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suppression")
	float WeaponSuppressionScale = 1.0f; // 武器特定的压制权重倍率

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Suppression")
	float MaxSuppressionAccumulation = 1.0f; // 单次最大压制强度上限 (0.0f ~ 1.0f)
};

/**
 * 近失压制事件数据包 (经不可靠 RPC 仅发给近失受害者客户端)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_SuppressionEvent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Suppression")
	FVector BulletTraceStart = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Suppression")
	FVector BulletTraceEnd = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Suppression")
	float ClosestDistanceToHead = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Suppression")
	float CalculatedIntensity = 0.0f; // 0.0f ~ 1.0f 归一化压制强度
};
