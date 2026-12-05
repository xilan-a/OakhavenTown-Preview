// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "CCB_ThrowableTypes.generated.h"

/**
 * 投掷动作模式
 */
UENUM(BlueprintType)
enum class ECCB_ThrowMode : uint8
{
	Overhand UMETA(DisplayName = "Overhand (High Arc)"),
	Underhand UMETA(DisplayName = "Underhand (Low Toss)"),
	Drop UMETA(DisplayName = "Drop (Release At Feet)")
};

/**
 * 触发模块类型
 */
UENUM(BlueprintType)
enum class ECCB_ThrowableTriggerType : uint8
{
	Timer UMETA(DisplayName = "Timer (Fuse)"),
	Impact UMETA(DisplayName = "Impact (On Hit Surface)"),
	Proximity UMETA(DisplayName = "Proximity (Sensor Radius)"),
	Remote UMETA(DisplayName = "Remote (Detonator Signal)"),
	Tripwire UMETA(DisplayName = "Tripwire (Laser / Wire Cut)")
};

/**
 * 效果模块类型
 */
UENUM(BlueprintType)
enum class ECCB_ThrowableEffectType : uint8
{
	RadialDamage UMETA(DisplayName = "Radial Damage"),
	Flashbang UMETA(DisplayName = "Flashbang Blind / Deaf"),
	Smoke UMETA(DisplayName = "Smoke Screen Volume"),
	FireZone UMETA(DisplayName = "Fire Zone (Incendiary)"),
	EMP UMETA(DisplayName = "EMP Pulse"),
	Gas UMETA(DisplayName = "Gas Cloud")
};

/**
 * 触发模块配置
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ThrowableTriggerConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable|Trigger")
	ECCB_ThrowableTriggerType TriggerType = ECCB_ThrowableTriggerType::Timer;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable|Trigger", meta = (ClampMin = "0.0", ClampMax = "5000.0", Units = "cm"))
	float ProximityRadius = 150.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable|Trigger", meta = (ClampMin = "0.0", ClampMax = "30.0", Units = "s"))
	float ArmingDelaySeconds = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable|Trigger")
	bool bRequireHostileTeam = true;
};

/**
 * 效果模块配置
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ThrowableEffectConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable|Effect")
	ECCB_ThrowableEffectType EffectType = ECCB_ThrowableEffectType::RadialDamage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable|Effect", meta = (ClampMin = "0.0", ClampMax = "100000.0"))
	float BaseDamage = 100.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable|Effect", meta = (ClampMin = "0.0", ClampMax = "10000.0", Units = "cm"))
	float InnerRadius = 150.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable|Effect", meta = (ClampMin = "0.0", ClampMax = "10000.0", Units = "cm"))
	float OuterRadius = 600.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable|Effect", meta = (ClampMin = "0.0", ClampMax = "600.0", Units = "s"))
	float DurationSeconds = 5.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable|Effect", meta = (Categories = "CCB.Damage"))
	FGameplayTag DamageTag;
};

/**
 * 投掷物发射初值参数
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_ThrowLaunchParams
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable")
	FVector Origin = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable")
	FVector InitialVelocity = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable", meta = (ClampMin = "0.0", ClampMax = "120.0", Units = "s"))
	float RemainingFuseSeconds = 3.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable", meta = (ClampMin = "0.0", Units = "s"))
	float LaunchTimeSeconds = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CCB|Throwable")
	int32 ProjectileId = 0;
};
