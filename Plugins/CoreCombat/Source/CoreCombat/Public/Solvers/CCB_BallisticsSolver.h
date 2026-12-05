// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Types/CCB_BallisticsTypes.h"
#include "CCB_BallisticsSolver.generated.h"

/**
 * 确定性弹道微步长数值积分与追赶解算器 (R11 确定性纯函数)
 */
UCLASS()
class CORECOMBAT_API UCCB_BallisticsSolver : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 单步积分子弹状态 (采用二阶中点数值积分，结合重力与空气阻力)
	 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Ballistics")
	static void StepBullet(
		UPARAM(ref) FVector& InOutPosition,
		UPARAM(ref) FVector& InOutVelocity,
		const FCCB_BallisticBulletConfig& Config,
		float DeltaTime);

	/**
	 * 执行开火网络延迟追赶补偿 (微步长展开模拟)
	 * @param InOutPosition 子弹位置
	 * @param InOutVelocity 子弹速度
	 * @param InOutAge 子弹已存活年龄
	 * @param Config 弹道配置
	 * @param CatchUpDurationSeconds 请求追赶时长 (受 ProjectileCatchUpMaxSeconds 限制)
	 * @param MaxSubstepDeltaTime 单步微步长上限 (默认 1/120s)
	 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Ballistics")
	static void SimulateCatchUp(
		UPARAM(ref) FVector& InOutPosition,
		UPARAM(ref) FVector& InOutVelocity,
		UPARAM(ref) float& InOutAge,
		const FCCB_BallisticBulletConfig& Config,
		float CatchUpDurationSeconds,
		float MaxSubstepDeltaTime = 0.0083333f);
};
