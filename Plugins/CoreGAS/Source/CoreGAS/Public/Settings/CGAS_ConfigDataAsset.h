// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "UObject/SoftObjectPtr.h"
#include "CGAS_ConfigDataAsset.generated.h"

class USGAS_StatRegistry;
class USGAS_TagRegistry;

/**
 * CoreGAS 全局功能开关与调节参数结构体 (FCGAS_FeatureConfig)。
 * 由 UCGAS_DeveloperSettings (UDeveloperSettings) 与 UCGAS_ConfigDataAsset (UPrimaryDataAsset) 共享，
 * 按功能域划分为 7 大分类，所有开关与倍率 100% 接入底层组件、子系统、初始化管线与结算器执行入口。
 */
USTRUCT(BlueprintType)
struct COREGAS_API FCGAS_FeatureConfig
{
	GENERATED_BODY()

	// ============================================================================
	// 01_Defaults: SimGAS 全局技术回退注册表
	// ============================================================================

	/** 默认 NPC 属性表（当 CharacterClassInfo / SimProfile 未覆盖时回退使用） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Defaults",
		meta = (DisplayName = "默认 NPC 属性表",
			ToolTip = "Fallback USGAS_StatRegistry used when CharacterClassInfo / SimProfile does not specify one."))
	TSoftObjectPtr<USGAS_StatRegistry> DefaultSimStatRegistry;

	/** 默认 NPC Tag Registry（GameplayTag 到 64 位位图掩码的技术映射表） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "01_Defaults",
		meta = (DisplayName = "默认 NPC Tag Registry",
			ToolTip = "Fallback USGAS_TagRegistry mapping Sim.* GameplayTags to 64-bit mask indices."))
	TSoftObjectPtr<USGAS_TagRegistry> DefaultSimTagRegistry;

	// ============================================================================
	// 02_CombatAndExecution: 伤害/治疗结算管线、暴击、护甲减伤与受击广播
	// ============================================================================

	/** 是否启用伤害结算管线（DamageExecutionCalculation 与 MetaSet IncomingDamage 扣血结算） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_CombatAndExecution",
		meta = (DisplayName = "启用伤害结算管线"))
	bool bEnableDamageCalculation = true;

	/** 是否启用暴击率与暴击伤害倍率判定（CriticalRate / CriticalDamageMultiplier） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_CombatAndExecution",
		meta = (DisplayName = "启用暴击判定", EditCondition = "bEnableDamageCalculation"))
	bool bEnableCriticalHits = true;

	/** 是否启用受击护甲减伤公式 K / (K + Armor) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_CombatAndExecution",
		meta = (DisplayName = "启用护甲减伤公式", EditCondition = "bEnableDamageCalculation"))
	bool bEnableArmorMitigation = true;

	/** 护甲减伤常数 K（默认 100.0，减伤乘数 = K / (K + Armor)） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_CombatAndExecution",
		meta = (DisplayName = "护甲减伤常数 K", EditCondition = "bEnableDamageCalculation && bEnableArmorMitigation", ClampMin = "1.0", ClampMax = "10000.0", UIMin = "10.0", UIMax = "1000.0"))
	float ArmorMitigationConstant = 100.0f;

	/** 是否启用护盾优先吸收伤害（MetaSet Shield 先于 Health 吸收 IncomingDamage） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_CombatAndExecution",
		meta = (DisplayName = "启用护盾伤害吸收", EditCondition = "bEnableDamageCalculation"))
	bool bEnableShieldAbsorption = true;

	/** 全局最终伤害缩放倍率（1.0 = 标准伤害） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_CombatAndExecution",
		meta = (DisplayName = "全局伤害倍率", EditCondition = "bEnableDamageCalculation", ClampMin = "0.0", ClampMax = "100.0", UIMin = "0.0", UIMax = "10.0"))
	float GlobalDamageScale = 1.0f;

	/** 是否启用治疗结算管线（HealingExecutionCalculation 与 MetaSet IncomingHealing 回血结算） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_CombatAndExecution",
		meta = (DisplayName = "启用治疗结算管线"))
	bool bEnableHealingCalculation = true;

	/** 全局最终治疗缩放倍率（1.0 = 标准治疗量） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_CombatAndExecution",
		meta = (DisplayName = "全局治疗倍率", EditCondition = "bEnableHealingCalculation", ClampMin = "0.0", ClampMax = "100.0", UIMin = "0.0", UIMax = "10.0"))
	float GlobalHealingScale = 1.0f;

	/** 是否启用受击网络多播 RPC（Multicast_OnDamageReceived，用于客户端受击飘字与表现） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "02_CombatAndExecution",
		meta = (DisplayName = "启用受击 Multicast RPC"))
	bool bEnableDamageMulticastRPC = true;

	// ============================================================================
	// 03_CharacterAndPromotion: 双后端动态晋升/降级与移动属性同步
	// ============================================================================

	/** 是否允许 SimGAS <-> FullGAS 运行时动态晋升与降级（PromoteSimToFull / DemoteFullToSim） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_CharacterAndPromotion",
		meta = (DisplayName = "启用 Sim<->Full 动态晋升降级"))
	bool bEnableSimToFullPromotion = true;

	/** SimNPC 晋升为 FullGAS 时的 Actor 网络同步频率（Hz，默认 66.0） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_CharacterAndPromotion",
		meta = (DisplayName = "晋升 FullGAS 网络频率 (Hz)", EditCondition = "bEnableSimToFullPromotion", ClampMin = "1.0", ClampMax = "120.0"))
	float PromotedNetUpdateFrequency = 66.0f;

	/** FullGAS 降级回 SimNPC 时的 Actor 网络同步频率（Hz，默认 2.0） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_CharacterAndPromotion",
		meta = (DisplayName = "降级 SimNPC 网络频率 (Hz)", EditCondition = "bEnableSimToFullPromotion", ClampMin = "0.1", ClampMax = "60.0"))
	float DemotedNetUpdateFrequency = 2.0f;

	/** 是否自动将 MoveSpeed 属性同步至 CharacterMovementComponent::MaxWalkSpeed */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "03_CharacterAndPromotion",
		meta = (DisplayName = "启用 MoveSpeed 自动同步移速"))
	bool bEnableMovementSpeedSync = true;

	// ============================================================================
	// 04_SimGASSimulation: 轻量级 NPC 模拟子系统、时间切片、衰减倍率与 SimLOD
	// ============================================================================

	/** 是否启用 SimGAS 全局模拟与属性自然衰减 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_SimGASSimulation",
		meta = (DisplayName = "启用 SimGAS 全局模拟"))
	bool bEnableSimGASSimulation = true;

	/** SimGAS 全量模拟基准周期（秒，默认 1.0s） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_SimGASSimulation",
		meta = (DisplayName = "SimGAS 模拟周期 (s)", EditCondition = "bEnableSimGASSimulation", ClampMin = "0.05", ClampMax = "60.0"))
	float SimSimulationInterval = 1.0f;

	/** SimGAS 时间切片桶数（默认 10 桶） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_SimGASSimulation",
		meta = (DisplayName = "SimGAS 切片桶数量", EditCondition = "bEnableSimGASSimulation", ClampMin = "1", ClampMax = "64"))
	int32 SimNumBuckets = 10;

	/** SimGAS 全局属性自然衰减速率缩放倍率（1.0 = 标准衰减速率，0.0 = 冻结自然衰减） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_SimGASSimulation",
		meta = (DisplayName = "SimGAS 全局衰减速率倍率", EditCondition = "bEnableSimGASSimulation", ClampMin = "0.0", ClampMax = "100.0"))
	float GlobalSimDecayRateScale = 1.0f;

	/** 是否启用 SimGAS 基于玩家视距的 SimLOD 分级更新（LOD0 近距/LOD1 中距/LOD2 远距惰性求值） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_SimGASSimulation",
		meta = (DisplayName = "启用 SimLOD 视距分级"))
	bool bEnableSimLOD = true;

	/** SimGAS LOD0（近距全量更新）最大距离（厘米，默认 2000cm = 20m） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_SimGASSimulation",
		meta = (DisplayName = "SimLOD0 最大距离 (cm)", EditCondition = "bEnableSimLOD", ClampMin = "100.0", ClampMax = "100000.0"))
	float SimLOD0MaxDistance = 2000.0f;

	/** SimGAS LOD1（中距降频切片）最大距离（厘米，默认 6000cm = 60m，超出则为 LOD2） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_SimGASSimulation",
		meta = (DisplayName = "SimLOD1 最大距离 (cm)", EditCondition = "bEnableSimLOD", ClampMin = "200.0", ClampMax = "200000.0"))
	float SimLOD1MaxDistance = 6000.0f;

	/** SimGAS LOD 视距重算周期（秒，默认 1.0s） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_SimGASSimulation",
		meta = (DisplayName = "SimLOD 重算间隔 (s)", EditCondition = "bEnableSimLOD", ClampMin = "0.1", ClampMax = "30.0"))
	float SimLODCheckInterval = 1.0f;

	/** 是否启用 SimGAS 客户端惰性外推快照同步（ExtrapolatedStats 连续插值） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "04_SimGASSimulation",
		meta = (DisplayName = "启用客户端外推快照同步"))
	bool bEnableSimClientExtrapolation = true;

	// ============================================================================
	// 05_TargetValidation: 技能目标数据服务端反作弊校验
	// ============================================================================

	/** 是否启用 WaitTargetDataWithTrace 服务端射线距离、遮挡与包围盒反作弊校验 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_TargetValidation",
		meta = (DisplayName = "启用服务端目标数据反作弊校验"))
	bool bEnableServerTargetDataValidation = true;

	/** 服务端射线最大射程附加容差（厘米，用于补偿网络延迟，默认 100.0cm） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_TargetValidation",
		meta = (DisplayName = "服务端射程容差 (cm)", EditCondition = "bEnableServerTargetDataValidation", ClampMin = "0.0", ClampMax = "2000.0"))
	float ServerTargetDataRangeTolerance = 100.0f;

	/** 服务端移动目标碰撞包围盒外扩容差（厘米，用于补偿目标位移延迟，默认 30.0cm） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "05_TargetValidation",
		meta = (DisplayName = "服务端目标包围盒容差 (cm)", EditCondition = "bEnableServerTargetDataValidation", ClampMin = "0.0", ClampMax = "500.0"))
	float ServerTargetDataBoundsTolerance = 30.0f;

	// ============================================================================
	// 06_Persistence: 存档快照捕获与还原开关
	// ============================================================================

	/** 是否启用 CoreGAS / SimGAS 状态存档快照捕获与恢复（UCGAS_SaveGame / USGAS_SaveGame） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "06_Persistence",
		meta = (DisplayName = "启用属性与状态持久化存档"))
	bool bEnablePersistence = true;

	// ============================================================================
	// 07_SurvivalAndEnergy: 生存属性与每日体力默认参数
	// ============================================================================

	/** 玩家每日体力上限默认值 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_SurvivalAndEnergy",
		meta = (DisplayName = "默认每日体力上限", ClampMin = "0.0"))
	float DefaultMaxDailyEnergy = 100.0f;

	/** 玩家 Temperature 属性初始值（摄氏度） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_SurvivalAndEnergy",
		meta = (DisplayName = "初始体温/体感温度 (C)", Units = "Celsius"))
	float InitialPlayerTemperatureCelsius = 20.0f;

	/** 玩家 Temperature 属性允许的最小值（摄氏度） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_SurvivalAndEnergy",
		meta = (DisplayName = "最低体感温度下限 (C)", Units = "Celsius"))
	float MinPlayerTemperatureCelsius = -100.0f;

	/** 玩家 Temperature 属性允许的最大值（摄氏度） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_SurvivalAndEnergy",
		meta = (DisplayName = "最高体感温度上限 (C)", Units = "Celsius"))
	float MaxPlayerTemperatureCelsius = 100.0f;

	/** 玩家 Humidity 属性初始百分比 [0, 100] */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_SurvivalAndEnergy",
		meta = (DisplayName = "初始潮湿度 (%)", ClampMin = "0.0", ClampMax = "100.0"))
	float InitialPlayerHumidity = 0.0f;

	/** 玩家 Hunger 属性初始百分比 [0, 100]（0 为饱腹，100 为饥饿） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "07_SurvivalAndEnergy",
		meta = (DisplayName = "初始饥饿度 (%)", ClampMin = "0.0", ClampMax = "100.0"))
	float InitialPlayerHunger = 0.0f;
};

/**
 * CoreGAS 全局配置预设数据资产 (UPrimaryDataAsset)。
 * 支持在项目中保存多套角色与能力系统预设（如写实生存预设、街机爽快预设、极简性能预设）并在编译期或运行时动态切换。
 */
UCLASS(BlueprintType, meta = (DisplayName = "CoreGAS Config Data Asset"))
class COREGAS_API UCGAS_ConfigDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** 预设展示名称 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Preset")
	FText PresetDisplayName;

	/** 完整功能开关与全局倍率配置 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (ShowOnlyInnerProperties))
	FCGAS_FeatureConfig Config;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("CGAS_ConfigDataAsset"), GetFName());
	}

	/** 构建硬核写实生存预设（高伤害倍率、更快 SimGAS 饥饿/精力衰减、严格服务端校验） */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Settings")
	static UCGAS_ConfigDataAsset* MakeRealisticPreset(UObject* Outer = nullptr);

	/** 构建街机动作预设（高治疗倍率、慢速背景衰减、宽松目标校验） */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Settings")
	static UCGAS_ConfigDataAsset* MakeArcadePreset(UObject* Outer = nullptr);

	/** 构建极简性能预设（关闭受击多播 RPC、拉长 SimGAS 周期与分桶、收紧 SimLOD0 半径以最小化海量 NPC 开销） */
	UFUNCTION(BlueprintCallable, Category = "CoreGAS|Settings")
	static UCGAS_ConfigDataAsset* MakeMinimalPerformancePreset(UObject* Outer = nullptr);

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
