// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Types/CCB_AimAssistTypes.h"
#include "CCB_AimAssistSolver.generated.h"

/**
 * 瞄准辅助与输入纯函数解算器 (WP6.3)
 * 作用于"输入变视角"前，服务器仍按动态容差校验，权威性不变
 */
UCLASS()
class CORECOMBAT_API UCCB_AimAssistSolver : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 将原始模拟摇杆 2D 输入应用死区切除、非线性平滑曲线与可选 ADS 灵敏度缩放
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|AimAssist")
	static FVector2D ApplyDeadzoneAndCurve(
		const FVector2D& RawStickInput,
		const FCCB_InputFeelSettings& Settings,
		bool bIsAiming = false);

	/**
	 * 综合解算瞄准辅助后的修正视角输入增量
	 * @param FilteredInput 已过死区的输入视角旋转增量 (DeltaPitch, DeltaYaw)
	 * @param Candidates 视口内的候选目标列表
	 * @param Params 辅助参数配置
	 * @param bIsPvP 当前是否为 PvP 规则环境 (若为 true 则应用 PvPScaleFactor)
	 * @param DeltaTime 当前帧时间步长 (秒)，用于将屏幕速度与吸附强度转换为帧率无关的旋转增量
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|AimAssist")
	static FVector2D ComputeAimAssistDelta(
		const FVector2D& FilteredInput,
		const TArray<FCCB_AimAssistCandidate>& Candidates,
		const FCCB_AimAssistParams& Params,
		bool bIsPvP,
		float DeltaTime = 0.016667f);

	/**
	 * 生成默认辅助参数
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|AimAssist")
	static FCCB_AimAssistParams MakeDefaultAimAssistParams();

	/**
	 * 生成默认输入手感配置
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|AimAssist")
	static FCCB_InputFeelSettings MakeDefaultInputFeelSettings();
};
