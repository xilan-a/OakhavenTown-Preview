// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Types/CCB_ThrowableTypes.h"
#include "CCB_ThrowableDefinition.generated.h"

/**
 * 投掷物与发射物主数据资产定义 (WP5.1)
 */
UCLASS(BlueprintType, Const)
class CORECOMBAT_API UCCB_ThrowableDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** 基础引信时长 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Fuse", meta = (ClampMin = "0.0", ClampMax = "120.0", Units = "s"))
	float FuseTimeSeconds = 3.5f;

	/** 是否允许捏雷 (Cooking) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Fuse")
	bool bAllowCooking = true;

	/** 捏雷最大允许持握时长 (超过此时间若 bExplodeInHand 则在手中爆炸) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Fuse", meta = (EditCondition = "bAllowCooking", ClampMin = "0.0", ClampMax = "120.0", Units = "s"))
	float MaxCookingTimeSeconds = 3.5f;

	/** 捏雷超时是否在手中爆炸 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Fuse", meta = (EditCondition = "bAllowCooking"))
	bool bExplodeInHandOnCookingTimeout = true;

	/** 过手高抛初速度 (cm/s) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Kinematics", meta = (ClampMin = "0.0", ClampMax = "20000.0", Units = "cm/s"))
	float OverhandSpeed = 1500.0f;

	/** 欠手低抛初速度 (cm/s) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Kinematics", meta = (ClampMin = "0.0", ClampMax = "20000.0", Units = "cm/s"))
	float UnderhandSpeed = 800.0f;

	/** 地面丢掷初速度 (cm/s) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Kinematics", meta = (ClampMin = "0.0", ClampMax = "20000.0", Units = "cm/s"))
	float DropSpeed = 200.0f;

	/** 投掷者移动速度继承系数 (0.0 ~ 1.0) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Kinematics", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float VelocityInheritanceScale = 1.0f;

	/** 弹性恢复系数 (0 = 不反弹, 1 = 完全弹性反弹) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Physics", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Bounciness = 0.4f;

	/** 地面摩擦系数 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Physics", meta = (ClampMin = "0.0", ClampMax = "10.0"))
	float Friction = 0.6f;

	/** 重力缩放倍率 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Physics", meta = (ClampMin = "0.0", ClampMax = "10.0"))
	float GravityScale = 1.0f;

	/** 碰撞即粘附 (粘性雷标志) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Physics")
	bool bStickOnImpact = false;

	/** 触发模块配置列表 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Modules")
	TArray<FCCB_ThrowableTriggerConfig> TriggerModules;

	/** 效果模块配置列表 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Modules")
	TArray<FCCB_ThrowableEffectConfig> EffectModules;

	/** 对应弹药池 Tag */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Ammo", meta = (Categories = "CCB.Ammo,CoreCombat.Resource"))
	FGameplayTag AmmoPoolTag;

	/** 动作烘焙时序: 拔针时长 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Timing", meta = (ClampMin = "0.0", ClampMax = "10.0", Units = "s"))
	float PinPullDuration = 0.35f;

	/** 动作烘焙时序: 投掷出手延迟 (秒) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Timing", meta = (ClampMin = "0.0", ClampMax = "10.0", Units = "s"))
	float ThrowReleaseDelay = 0.25f;

	/** 同一所有者最大存活数量上限 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Limits", meta = (ClampMin = "1", ClampMax = "100"))
	int32 MaxActivePerOwner = 5;

	/** 投掷物绝对生命期清理时间 (防泄漏兜底) */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CCB|Limits", meta = (ClampMin = "0.1", ClampMax = "600.0", Units = "s"))
	float LifespanSeconds = 30.0f;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
