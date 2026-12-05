// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Types/CCB_UseActionTypes.h"
#include "CCB_UseActionSolver.generated.h"

/**
 * 使用动作纯函数解算器 (WP5.7)
 * 驱动使用动作时序步进、提交点检测、打断评估
 */
UCLASS()
class CORECOMBAT_API UCCB_UseActionSolver : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * 单步步进使用动作时序
	 * @param InOutState 运行时状态
	 * @param Def 动作配置
	 * @param DeltaTime 步进时间 (秒)
	 * @param OutJustCommitted 本帧是否刚越过提交点 (触发消耗与生效)
	 * @param OutJustFinished 本帧是否完整执行完毕 (触发退出 Using 状态)
	 */
	UFUNCTION(BlueprintCallable, Category = "CCB|UseAction|Step")
	static void StepUseAction(
		UPARAM(ref) FCCB_UseActionState& InOutState,
		const FCCB_UseActionDefinition& Def,
		float DeltaTime,
		bool& OutJustCommitted,
		bool& OutJustFinished);

	/**
	 * 评估当前输入与环境是否触发打断
	 * @param Def 动作配置
	 * @param CurrentSpeed 当前移动速度 (cm/s)
	 * @param DamageTaken 本帧受到的伤害量
	 * @param bWantsSwitchWeapon 玩家是否有切枪意图
	 * @param bWantsFire 玩家是否有开火意图
	 * @return 是否触发动作打断
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|UseAction|Interrupt")
	static bool CheckInterrupt(
		const FCCB_UseActionDefinition& Def,
		float CurrentSpeed,
		float DamageTaken,
		bool bWantsSwitchWeapon,
		bool bWantsFire);

	/**
	 * 快速生成标准预设配置 (供测试或数据缺省回退)
	 * @param PresetName 预设名称 ("Bandage", "Medkit", "ArmorPlate", "Defibrillator")
	 * @return 初始化的配置结构
	 */
	UFUNCTION(BlueprintPure, Category = "CCB|UseAction|Presets")
	static FCCB_UseActionDefinition MakePresetDefinition(const FString& PresetName);
};
