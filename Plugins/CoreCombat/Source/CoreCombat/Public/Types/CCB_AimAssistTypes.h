// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CCB_AimAssistTypes.generated.h"

/**
 * 屏幕空间候选目标快照 (由本地已有 Pawn 坐标映射，不新增复制数据)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_AimAssistCandidate
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "AimAssist")
	FVector2D ScreenPosition = FVector2D::ZeroVector; // 归一化屏幕坐标 (-1.0 ~ 1.0, 0,0 为屏幕正中准星)

	UPROPERTY(BlueprintReadWrite, Category = "AimAssist")
	float DistanceToTarget = 0.0f; // 空间绝对距离 (cm)

	UPROPERTY(BlueprintReadWrite, Category = "AimAssist")
	FVector2D ScreenVelocity = FVector2D::ZeroVector; // 目标在屏幕空间的投影移动速度向量

	UPROPERTY(BlueprintReadWrite, Category = "AimAssist")
	bool bIsOccluded = false; // 是否被障碍物遮挡
};

/**
 * 瞄准辅助参数 (受 Ruleset 控制，可区分 PvE 与 PvP)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_AimAssistParams
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AimAssist")
	bool bEnableAimAssist = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AimAssist")
	float FrictionRadius = 0.25f; // 归一化屏幕摩擦生效半径

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AimAssist")
	float FrictionStrength = 0.40f; // 减速摩擦阻尼强度 (0.0f ~ 0.8f)

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AimAssist")
	float TrackingStrength = 0.30f; // 移动追踪补偿倍率

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AimAssist")
	bool bEnableSnapToTarget = false; // ADS 瞬间吸附 (默认关闭保证竞技公平性)

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AimAssist")
	float SnapStrength = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "AimAssist")
	float PvPScaleFactor = 0.5f; // 在 PvP 规则下的辅助整体削弱系数
};

/**
 * 手柄输入手感配置 (死区、响应曲线、ADS 灵敏度)
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_InputFeelSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InputFeel")
	float InnerDeadzone = 0.08f; // 内死区

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InputFeel")
	float OuterDeadzone = 0.95f; // 外死区

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InputFeel")
	float ResponseCurveExponent = 1.4f; // 响应曲线指数 (>1.0 提供更细腻的微调)

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InputFeel")
	float AdsSensitivityMultiplier = 0.75f; // ADS 状态下旋转灵敏度折减
};
