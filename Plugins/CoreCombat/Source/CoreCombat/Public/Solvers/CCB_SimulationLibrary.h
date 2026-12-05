// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Types/CCB_FireModeTypes.h"
#include "Types/CCB_CombatTypes.h"
#include "Solvers/CCB_SpreadModel.h"
#include "Solvers/CCB_DamageCalculation.h"
#include "CCB_SimulationLibrary.generated.h"

class ACharacter;
class UCCB_WeaponDefinition;
class UCCB_CombatComponent;
class UCameraComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class UTextRenderComponent;

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_TTKTargetScenario
{
	GENERATED_BODY()

	/** Target maximum / initial health */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float TargetHealth = 100.0f;

	/** Armor value (0 = unarmored, 100 = 50% damage reduction) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float TargetArmor = 0.0f;

	/** Ratio of headshots to total hits [0.0, 1.0] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float HeadshotRatio = 0.0f;

	/** Distance from shooter to target in centimeters */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float DistanceCentimeters = 1000.0f;

	/** Hit accuracy ratio [0.0, 1.0] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float AccuracyRatio = 1.0f;
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_TTKWeaponStats
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	FName WeaponName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float BaseDamage = 25.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float RoundsPerMinute = 600.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	int32 PelletsPerShot = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float HeadshotMultiplier = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	int32 MagazineCapacity = 30;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float ReloadTimeSeconds = 2.0f;
};

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_TTKResult
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	FName WeaponName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	int32 ShotsToKill = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float TimeToKillSeconds = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float RawDPS = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	float EffectiveDPS = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|TTK")
	bool bRequiresReload = false;
};

/**
 * 目标场景定义（生命值、简化护甲、部位命中分布、移动状态与投影尺寸）。
 * 护甲模型为简化估算模型，仅供 TTK 评估与对比，与外部 GAS 真实结算公式解耦。
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_TargetScenario
{
	GENERATED_BODY()

	/** 目标基础生命值 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float Health = 100.0f;

	/** 目标护甲值 (0 = 无护甲) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float Armor = 0.0f;

	/** 护甲伤害减免/吸收比例 [0.0, 1.0]，默认 0.5 (即护甲承受一半伤害) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float ArmorAbsorptionRatio = 0.5f;

	/** 规则集目标类别 (VsPlayer: false, VsAI: true) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	bool bIsAI = false;

	/** 头部受击权重比例 [0.0, 1.0] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float HeadRatio = 0.15f;

	/** 躯干受击权重比例 [0.0, 1.0] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float TorsoRatio = 0.70f;

	/** 四肢受击权重比例 [0.0, 1.0] */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float LimbsRatio = 0.15f;

	/** 目标横向投影宽度 (cm)，默认成年人体 50cm */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float TargetWidthCm = 50.0f;

	/** 目标纵向投影高度 (cm)，默认成年人体 180cm */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float TargetHeightCm = 180.0f;

	/** 头部投影半径 (cm)，默认约 12cm */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float HeadRadiusCm = 12.0f;

	/** 目标是否在移动 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	bool bIsMoving = false;

	/** 目标横移速度 (cm/s) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float MovementSpeed = 300.0f;
};

/**
 * TTK 仿真求解结果
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_SimTTKResult
{
	GENERATED_BODY()

	/** 理论 TTK (秒)：全中目标首发到致死一发射击耗时 (N-1)*Interval + Burst/SpinUp */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float TheoreticalTTK = 0.0f;

	/** 期望 TTK 中位数 (秒)：基于散布、距离与部位命中概率的蒙特卡洛抽样中位数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float ExpectedTTK_Median = 0.0f;

	/** 期望 TTK 90 分位数 (秒)：较恶劣工况下的击杀耗时 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float ExpectedTTK_P90 = 0.0f;

	/** 含前置 TTK (秒)：理论 TTK + 开镜耗时 + 冲刺转开火延迟 + 切枪延迟 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float PreAttackTTK = 0.0f;

	/** 致死所需弹丸/击中发数 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	int32 ShotsToKill = 0;

	/** 是否中途需要换弹 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	bool bRequiresReload = false;

	/** 理论瞬时 DPS */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float RawDPS = 0.0f;

	/** 包含重装填与命中惩罚的有效战斗 DPS */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "CoreCombat|Simulation")
	float EffectiveDPS = 0.0f;
};

/**
 * WP3.0 模拟与分析纯函数库
 * 遵循 R10/R11：脱离 World 与 Editor 模块，仅执行确定性数学与仿真算法，供自动化测试、Commandlet 及 GUI 复用。
 */
UCLASS()
class CORECOMBAT_API UCCB_SimulationLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Calculates TTK for a given weapon configuration against a target scenario */
	UFUNCTION(BlueprintPure, Category="CoreCombat|TTK")
	static FCCB_TTKResult CalculateTTK(const FCCB_TTKWeaponStats& Weapon, const FCCB_TTKTargetScenario& Scenario);

	/** Generates CSV format table for an array of TTK results */
	UFUNCTION(BlueprintPure, Category="CoreCombat|TTK")
	static FString ExportTTKReportToCSV(const TArray<FCCB_TTKResult>& Results);

	/** Returns default stats for the baseline 8 guns plus melee weapon */
	UFUNCTION(BlueprintPure, Category="CoreCombat|TTK")
	static TArray<FCCB_TTKWeaponStats> GetDefaultWeaponsStats();

	/**
	 * Sim_TTK：综合已解析属性、弹种、目标场景、交战距离与部位分布求解 TTK 指标
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Simulation")
	static FCCB_SimTTKResult Sim_TTK(
		const FCCB_TTKWeaponStats& Weapon,
		const FCCB_TargetScenario& Scenario,
		float DistanceMeters,
		float AdsTimeSeconds = 0.25f,
		float SprintToFireSeconds = 0.15f,
		float EquipTimeSeconds = 0.5f,
		int32 MonteCarloIterations = 500,
		int32 RandomSeed = 1337);

	/**
	 * Sim_ShotTimeline：调用开火模式规则生成 N 发射击的相对发射时间序列 (秒)
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Simulation")
	static TArray<float> Sim_ShotTimeline(
		float RoundsPerMinute,
		int32 ShotCount,
		ECCB_FireModeType Mode = ECCB_FireModeType::Auto,
		int32 BurstCount = 3,
		float BurstInterval = 0.05f,
		float SpinUpTime = 0.0f,
		float ChargeHoldTime = 0.0f);

	/**
	 * Sim_RecoilPattern：调用后坐模型生成 N 发后坐力累积轨迹 (X=Yaw, Y=Pitch)，与 CCB_ComputeRecoilStep 约定一致，支持固定种子与压枪补偿
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Simulation")
	static TArray<FVector2D> Sim_RecoilPattern(
		const FCCB_RecoilModelConfiguration& RecoilConfig,
		int32 ShotCount,
		int32 RandomSeed = 1337,
		float UserCompensationPitch = 0.0f);

	/**
	 * Sim_SpreadCone：给定当前姿态、瞄准度与 Bloom 状态，计算指定交战距离处的垂直截面散布半径 (cm)
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Simulation")
	static float Sim_SpreadCone(
		const FCCB_SpreadModelConfiguration& SpreadConfig,
		const FCCB_SpreadState& SpreadState,
		float DistanceMeters);

	/**
	 * Sim_HitProbability：按给定散布圆盘半径与目标投影尺寸，估算单发命中概率 [0.0, 1.0]
	 */
	UFUNCTION(BlueprintPure, Category = "CoreCombat|Simulation")
	static float Sim_HitProbability(
		float SpreadRadiusCm,
		float TargetWidthCm,
		float TargetHeightCm);

	/**
	 * 解析角色武器枪口发射点与准星汇聚瞄准方向 (支持第三人称越肩准星校准与弹道原点对齐)
	 */
	UFUNCTION(BlueprintCallable, Category = "CoreCombat|Combat")
	static void ResolveCharacterAimParameters(
		AActor* OwnerActor,
		UCameraComponent* Camera,
		FVector& OutOrigin,
		FVector& OutDirection);
};

using UCCB_TTKCalculator = UCCB_SimulationLibrary;
