// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "CCB_MeleeTypes.generated.h"

/** 近战追踪形状类型 */
UENUM(BlueprintType)
enum class ECCB_MeleeShapeType : uint8
{
	Sphere,
	Capsule,
	Box
};

/** 单个近战判定时间窗口配置 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MeleeTraceWindow
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee", meta=(ClampMin="0.0", Units="s"))
	float StartTimeSeconds = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee", meta=(ClampMin="0.0", Units="s"))
	float EndTimeSeconds = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee")
	ECCB_MeleeShapeType ShapeType = ECCB_MeleeShapeType::Sphere;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee", meta=(ClampMin="1.0", Units="cm"))
	float Radius = 30.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee", meta=(ClampMin="1.0", Units="cm"))
	float HalfHeight = 50.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee")
	FVector BoxExtents = FVector(20.0f, 20.0f, 20.0f);

	/** 同一目标在单次挥击中被允许命中的最大次数 (默认 1) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee", meta=(ClampMin="1"))
	int32 MaxHitsPerTarget = 1;

	/** 单次挥击允许命中的总目标数上限 (0 为无上限) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee", meta=(ClampMin="0"))
	int32 MaxTargetsPerSwing = 0;

	/** 端口 F-2 移动联动：出招前冲 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee|Movement")
	bool bApplyLunge = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee|Movement", meta=(EditCondition="bApplyLunge", Units="cm/s"))
	float LungeStrength = 400.0f;

	/** 端口 F-2 移动联动：挥击出招减速 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee|Movement")
	bool bApplySlow = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee|Movement", meta=(EditCondition="bApplySlow", ClampMin="0.0", ClampMax="1.0"))
	float SlowMultiplier = 0.5f;

	bool IsTimeWithinWindow(float CurrentTime) const
	{
		return CurrentTime >= StartTimeSeconds && CurrentTime <= EndTimeSeconds;
	}
};

/** 烘焙的单帧近战轨迹采样 (相对角色根空间) */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MeleeTrajectorySample
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee")
	FTransform RelativeTransform = FTransform::Identity;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee", meta=(Units="s"))
	float TimestampSeconds = 0.0f;
};

/** 近战攻击配置 Profile */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_MeleeAttackProfile
{
	GENERATED_BODY()

	/** 包含的攻击窗口列表 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee")
	TArray<FCCB_MeleeTraceWindow> Windows;

	/** 预先烘焙的相对轨迹采样点序列 (60Hz 采样) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee")
	TArray<FCCB_MeleeTrajectorySample> BakedTrajectory;

	/** 回溯最大时限 (默认 0.15s，比枪械更严格) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee", meta=(ClampMin="0.0", ClampMax="0.5", Units="s"))
	float MaxRewindSeconds = 0.15f;

	/** 是否受静态世界几何阻挡 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee")
	bool bBlockByStaticWorld = true;

	/** 武器插槽名称 (仅当回退到实时骨骼 socket 时使用) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Melee")
	FName SocketName = FName("Weapon_MeleeTrace");

	/**
	 * 从烘焙轨迹按时间插值获取相对 Transform
	 */
	bool EvaluateTrajectoryTransform(float InTimeSeconds, FTransform& OutTransform) const
	{
		if (BakedTrajectory.IsEmpty()) return false;
		if (InTimeSeconds <= BakedTrajectory[0].TimestampSeconds)
		{
			OutTransform = BakedTrajectory[0].RelativeTransform;
			return true;
		}
		if (InTimeSeconds >= BakedTrajectory.Last().TimestampSeconds)
		{
			OutTransform = BakedTrajectory.Last().RelativeTransform;
			return true;
		}

		for (int32 i = 0; i < BakedTrajectory.Num() - 1; ++i)
		{
			const FCCB_MeleeTrajectorySample& A = BakedTrajectory[i];
			const FCCB_MeleeTrajectorySample& B = BakedTrajectory[i + 1];
			if (InTimeSeconds >= A.TimestampSeconds && InTimeSeconds <= B.TimestampSeconds)
			{
				const float Duration = B.TimestampSeconds - A.TimestampSeconds;
				const float Alpha = Duration > KINDA_SMALL_NUMBER ? (InTimeSeconds - A.TimestampSeconds) / Duration : 0.0f;
				OutTransform.Blend(A.RelativeTransform, B.RelativeTransform, Alpha);
				return true;
			}
		}
		OutTransform = BakedTrajectory.Last().RelativeTransform;
		return true;
	}
};

/**
 * 单次近战挥击的命中登记表与去重管理器
 */
struct CORECOMBAT_API FCCB_MeleeSwingRegistry
{
	TMap<TWeakObjectPtr<AActor>, int32> TargetHitCounts;
	int32 TotalUniqueTargetsHit = 0;

	bool CanHitTarget(const AActor* Target, int32 MaxHitsPerTarget, int32 MaxTargetsPerSwing) const
	{
		if (!Target) return false;
		if (MaxTargetsPerSwing > 0 && TotalUniqueTargetsHit >= MaxTargetsPerSwing && !TargetHitCounts.Contains(Target))
		{
			return false;
		}
		if (const int32* Count = TargetHitCounts.Find(Target))
		{
			if (MaxHitsPerTarget > 0 && *Count >= MaxHitsPerTarget) return false;
		}
		return true;
	}

	void RecordHit(AActor* Target)
	{
		if (!Target) return;
		int32& Count = TargetHitCounts.FindOrAdd(Target, 0);
		if (Count == 0) TotalUniqueTargetsHit++;
		Count++;
	}

	void Reset()
	{
		TargetHitCounts.Reset();
		TotalUniqueTargetsHit = 0;
	}
};
