// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Types/CCB_MeleeComboTypes.h"
#include "CCB_MeleeComboSolver.generated.h"

/**
 * 近战连招图纯函数解算器 (WP5.9)
 * 覆盖连招图步进、一格输入缓冲、背刺扇区判定、蓄力增幅与耐久消耗
 */
UCLASS()
class CORECOMBAT_API UCCB_MeleeComboSolver : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 在连招窗口期尝试缓存输入 (一格缓冲)
	 * @param InOutState 运行时状态
	 * @param CurrentNode 当前正在执行的节点
	 * @param NewInput 玩家本次输入
	 * @return 是否成功进入输入缓冲
	 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Melee|Combo")
	static bool TryBufferInput(
		UPARAM(ref) FCCB_MeleeComboRuntimeState& InOutState,
		const FCCB_MeleeComboNode& CurrentNode,
		ECCB_MeleeInputType NewInput);

	/**
	 * 单步步进连招状态机
	 * @param InOutState 运行时状态
	 * @param Nodes 连招图所有节点
	 * @param Edges 连招图所有转换边
	 * @param DeltaTime 步进时间
	 * @param OutNewNodeStarted 若发生状态转移，输出新段落 NodeId
	 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Melee|Combo")
	static void StepCombo(
		UPARAM(ref) FCCB_MeleeComboRuntimeState& InOutState,
		const TArray<FCCB_MeleeComboNode>& Nodes,
		const TArray<FCCB_MeleeComboEdge>& Edges,
		float DeltaTime,
		FName& OutNewNodeStarted);

	/**
	 * 背刺与背后处决扇区判定
	 * @param AttackerLocation 攻击者位置
	 * @param AttackerForward 攻击者视线/朝向
	 * @param TargetLocation 目标位置
	 * @param TargetForward 目标朝向
	 * @param MaxDistance 最大有效距离 (cm)
	 * @param BackAngleToleranceDeg 背后允许的半角偏差 (度，默认 60°)
	 * @return 是否满足背后夹角与距离条件
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Melee|Backstab")
	static bool CheckBackstabEligibility(
		const FVector& AttackerLocation,
		const FVector& AttackerForward,
		const FVector& TargetLocation,
		const FVector& TargetForward,
		float MaxDistance = 150.0f,
		float BackAngleToleranceDeg = 60.0f);

	/**
	 * 蓄力重击伤害增幅倍率
	 * @param HeldDuration 按住蓄力时长 (秒)
	 * @param MaxChargeDuration 满蓄力时长 (秒)
	 * @param MaxMultiplier 满蓄力时的伤害倍率 (默认 2.5)
	 * @return 最终伤害倍率 (1.0 ~ MaxMultiplier)
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|Melee|Charge")
	static float ComputeHeavyChargeMultiplier(
		float HeldDuration,
		float MaxChargeDuration,
		float MaxMultiplier = 2.5f);

	/**
	 * 武器命中消耗耐久度
	 */
	UFUNCTION(BlueprintCallable, Category = "CCB|Melee|Durability")
	static void StepDurability(
		UPARAM(ref) FCCB_MeleeComboRuntimeState& InOutState,
		float Cost);
};
