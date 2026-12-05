// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Types/CCB_ThrowableTypes.h"
#include "Data/CCB_ThrowableDefinition.h"
#include "CCB_ThrowableSolver.generated.h"

/**
 * 投掷物运动学与引信纯函数解算器 (R11 确定性纯函数)
 */
UCLASS()
class CORECOMBAT_API UCCB_ThrowableSolver : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** 计算发射初速度 (综合模式基准速度与释放时刻移动速度继承) */
	UFUNCTION(BlueprintPure, Category = "CCB|Throwable")
	static FVector ComputeLaunchVelocity(
		const FVector& AimDirection,
		ECCB_ThrowMode ThrowMode,
		const UCCB_ThrowableDefinition* Def,
		const FVector& ThrowerVelocity);

	/** 计算捏雷后投出时的剩余引信时长 (若超时则返回 <= 0.0f) */
	UFUNCTION(BlueprintPure, Category = "CCB|Throwable")
	static float ComputeRemainingFuse(
		const UCCB_ThrowableDefinition* Def,
		float CookDurationSeconds);

	/** 确定性轨迹弧线预测 (客户端预览与服务器物理校验共用) */
	UFUNCTION(BlueprintCallable, Category = "CCB|Throwable")
	static void PredictThrowArc(
		const FVector& StartLocation,
		const FVector& LaunchVelocity,
		float GravityScale,
		float StepDeltaTime,
		float MaxSimTime,
		TArray<FVector>& OutTrajectoryPoints);
};
