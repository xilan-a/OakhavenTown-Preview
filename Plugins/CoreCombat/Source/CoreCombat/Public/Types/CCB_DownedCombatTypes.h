// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "CCB_DownedCombatTypes.generated.h"

/**
 * 倒地战斗行为配置参数 (WP5.8)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_DownedCombatConfig
{
	GENERATED_BODY()

	/** 倒地允许使用的武器类别白名单 (默认手枪/冲锋手枪) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapons", meta = (Categories = "CoreCombat.Weapon"))
	FGameplayTagContainer AllowedWeaponCategories;

	/** 倒地爬行移速系数 (例如 0.25 表示原速度的 25%) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movement")
	float CrawlSpeedMultiplier = 0.25f;

	/** 倒地最大允许转向速率 (度/秒，例如 60.0) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aim")
	float MaxTurnRateDegPerSec = 60.0f;

	/** 倒地俯仰角上限 (度) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aim")
	float MaxPitchDeg = 30.0f;

	/** 倒地俯仰角下限 (度) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aim")
	float MinPitchDeg = -30.0f;

	/** 倒地承受伤害修正倍率 (如 0.80 表示 20% 减伤保护) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage")
	float DownedDamageMultiplier = 0.80f;

	/** 被救援完成后是否自动触发退出倒地状态 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Revive")
	bool bAutoExitOnRevive = true;

	/** 允许被处决的最大距离 (cm) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Execution")
	float MaxExecutionDistance = 150.0f;
};

/**
 * 倒地移动与姿态限制快照 (与端口 F 契约对接)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_DownedMovementRestrictions
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Movement")
	float SpeedMultiplier = 0.25f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Movement")
	bool bAllowSprint = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Movement")
	bool bAllowJump = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Movement")
	bool bAllowAds = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Movement")
	bool bForcedCrawling = true;
};
