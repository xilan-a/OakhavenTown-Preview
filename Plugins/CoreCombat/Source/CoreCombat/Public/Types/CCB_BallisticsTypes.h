// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CCB_BallisticsTypes.generated.h"

/**
 * 有限弹速子弹物理与弹道配置 (WP5.3)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_BallisticBulletConfig
{
	GENERATED_BODY()

	/** 枪口初速 (cm/s，例如 85000 cm/s = 850 m/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Ballistics")
	float MuzzleVelocity = 85000.0f;

	/** 重力缩放倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Ballistics")
	float GravityScale = 1.0f;

	/** 空气阻力系数 (0 = 无空气阻力，> 0 时根据速度平方减速) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Ballistics")
	float DragCoefficient = 0.00005f;

	/** 子弹存活最长生命周期 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Ballistics")
	float MaxLifetimeSeconds = 8.0f;

	/** 允许最大连续穿透次数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Ballistics")
	int32 MaxPenetrationCount = 2;

	/** 每次穿透后的速度折损比例 (0.2 表示损失 20% 速度) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Ballistics")
	float VelocityLossPerPenetration = 0.25f;

	/** 最大追赶补偿时长 (秒，防止极端高延迟拉扯，0 = 关闭追赶) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Ballistics")
	float ProjectileCatchUpMaxSeconds = 0.20f;

	/** 基础伤害 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Ballistics")
	float BaseDamage = 25.0f;

	/** 视为爆头的骨骼名列表（对命中骨骼名做大小写不敏感的包含匹配）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Ballistics")
	TArray<FName> HeadshotBoneNames;

	/** 爆头伤害倍率（默认 2.0 = 旧硬编码行为）。 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Ballistics", meta = (ClampMin = "0.0"))
	float HeadshotDamageMultiplier = 2.0f;

	FCCB_BallisticBulletConfig()
	{
		HeadshotBoneNames.Add(TEXT("head"));
	}
};

/**
 * 活跃子弹实例结构体 (纯数据，供池化数组高效遍历)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ActiveBallisticBullet
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|Ballistics")
	int32 BulletId = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|Ballistics")
	int32 ShooterId = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|Ballistics")
	FVector Position = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|Ballistics")
	FVector Velocity = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|Ballistics")
	float AgeSeconds = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|Ballistics")
	int32 PenetrationsRemaining = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|Ballistics")
	FCCB_BallisticBulletConfig Config;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|Ballistics")
	bool bIsActive = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|Ballistics")
	TWeakObjectPtr<AActor> ShooterActor;

	TArray<TWeakObjectPtr<AActor>, TInlineAllocator<4>> IgnoredActors;
};
