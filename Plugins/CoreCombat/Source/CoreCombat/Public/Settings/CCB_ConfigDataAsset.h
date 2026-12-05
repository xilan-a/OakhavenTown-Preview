// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/EngineTypes.h"
#include "Types/CCB_CombatTypes.h"
#include "Types/CCB_CollisionChannels.h"
#include "CCB_ConfigDataAsset.generated.h"

/**
 * 01. 伤害、部位倍率、护甲减伤与格挡招架全局配置
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_DamageAndDefenseFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用距离伤害衰减 (Falloff Profile) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_DamageAndDefense")
	bool bEnableDamageFalloff = true;

	/** 是否启用命中部位倍率 (爆头/躯干/四肢 ZoneMultipliers) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_DamageAndDefense")
	bool bEnableHitZoneMultipliers = true;

	/** 是否启用目标护甲减伤公式 (100 / (100 + Armor)) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_DamageAndDefense")
	bool bEnableArmorMitigation = true;

	/** 全局最终伤害倍率 (1.0 = 标准) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_DamageAndDefense", meta=(ClampMin="0.0", ClampMax="10.0"))
	float GlobalDamageScale = 1.0f;

	/** 全局爆头额外倍率缩放 (1.0 = 标准) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_DamageAndDefense", meta=(ClampMin="0.0", ClampMax="10.0"))
	float GlobalHeadshotScale = 1.0f;

	/** 全局韧性削减 (Poise Damage) 倍率缩放 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_DamageAndDefense", meta=(ClampMin="0.0", ClampMax="10.0"))
	float GlobalPoiseDamageScale = 1.0f;

	/** 是否启用近战/护盾格挡与完美招架 (Defense & Parry) 判定 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_DamageAndDefense")
	bool bEnableDefenseAndParry = true;

	/** 全局完美招架窗口时长缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_DamageAndDefense", meta=(ClampMin="0.0", ClampMax="5.0"))
	float GlobalParryWindowScale = 1.0f;
};

/**
 * 02. 外弹道物理模拟、穿透与跳弹全局配置
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_BallisticsAndPenetrationFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用有限弹速外弹道子系统模拟 (关闭时拒绝新增飞行弹体) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BallisticsAndPenetration")
	bool bEnableBallisticSimulation = true;

	/** 是否启用外弹道重力下坠与空气阻力衰减 (关闭时子弹沿直线匀速飞行) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BallisticsAndPenetration")
	bool bEnableBallisticGravityAndDrag = true;

	/** 全局外弹道重力倍率缩放 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BallisticsAndPenetration", meta=(ClampMin="0.0", ClampMax="5.0"))
	float GlobalBulletGravityScale = 1.0f;

	/** 全局外弹道初速缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BallisticsAndPenetration", meta=(ClampMin="0.1", ClampMax="5.0"))
	float GlobalBulletSpeedScale = 1.0f;

	/** 弹道子系统最大并发活跃子弹数上限 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BallisticsAndPenetration", meta=(ClampMin="1", ClampMax="2048"))
	int32 MaxConcurrentBallisticBullets = 256;

	/** 是否启用材质/多目标穿透判定 (关闭时子弹命中首个目标即终止) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BallisticsAndPenetration")
	bool bEnablePenetration = true;

	/** 是否启用小角度擦射跳弹 (Ricochet) 判定 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BallisticsAndPenetration")
	bool bEnableRicochet = true;

	/** 全局穿透力 (PenetrationPowerCm) 缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BallisticsAndPenetration", meta=(ClampMin="0.0", ClampMax="5.0"))
	float GlobalPenetrationPowerScale = 1.0f;
};

/**
 * 03. 武器散布、动态扩圈与镜头/枪模后坐力全局配置
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_SpreadAndRecoilFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用武器散布锥角 (关闭时所有射击均为零散布激光精准命中) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SpreadAndRecoil")
	bool bEnableWeaponSpread = true;

	/** 是否启用连射动态扩圈 (Spread Bloom) 累积 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SpreadAndRecoil")
	bool bEnableSpreadBloom = true;

	/** 全局武器散布半角缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SpreadAndRecoil", meta=(ClampMin="0.0", ClampMax="5.0"))
	float GlobalSpreadScale = 1.0f;

	/** 是否启用镜头视角后坐力上跳 (View Recoil Kick) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SpreadAndRecoil")
	bool bEnableCameraRecoil = true;

	/** 是否启用枪模物理弹簧震颤 (GunKick Spring) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SpreadAndRecoil")
	bool bEnableGunKickSpring = true;

	/** 全局垂直后坐力 (Pitch) 缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SpreadAndRecoil", meta=(ClampMin="0.0", ClampMax="5.0"))
	float GlobalVerticalRecoilScale = 1.0f;

	/** 全局水平后坐力 (Yaw) 缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SpreadAndRecoil", meta=(ClampMin="0.0", ClampMax="5.0"))
	float GlobalHorizontalRecoilScale = 1.0f;
};

/**
 * 04. 网络反作弊、碰撞通道与延迟补偿回溯全局配置
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_NetworkAndLagCompFeatureConfig
{
	GENERATED_BODY()

	/** 战斗射线检测默认碰撞通道 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_NetworkAndLagComp")
	TEnumAsByte<ECollisionChannel> CombatTraceChannel = CCB_Collision::DefaultCombatTrace;

	/** 服务端攻击请求反作弊校验容差 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_NetworkAndLagComp")
	FCCB_ValidationTolerances ValidationTolerances;

	/** 是否启用服务端历史快照延迟补偿回溯 (Lag Compensation Rewind) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_NetworkAndLagComp")
	bool bEnableLagCompensation = true;

	/** 全局最大允许历史回溯时长上限 (秒) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_NetworkAndLagComp", meta=(ClampMin="0.0", ClampMax="1.0", Units="s"))
	float GlobalMaxRewindSeconds = 0.25f;

	/** 是否启用客户端上行向量 NaN/Inf 安全消毒与批次硬上限拦截 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_NetworkAndLagComp")
	bool bEnableSecuritySanitization = true;
};

/**
 * 05. 战术机制（近失压制、辅助瞄准、武器过热、屏息、近战连招、投掷物、部署物、倒地战斗、使用动作）全局配置
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_TacticalMechanicsFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用子弹近失火力压制 (Near-Miss Suppression) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_TacticalMechanics")
	bool bEnableSuppression = true;

	/** 全局火力压制强度缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_TacticalMechanics", meta=(ClampMin="0.0", ClampMax="5.0"))
	float GlobalSuppressionScale = 1.0f;

	/** 是否启用手柄/移动端瞄准辅助 (Aim Assist) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_TacticalMechanics")
	bool bEnableAimAssist = true;

	/** 全局瞄准辅助强度缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_TacticalMechanics", meta=(ClampMin="0.0", ClampMax="5.0"))
	float GlobalAimAssistScale = 1.0f;

	/** 是否启用武器持续射击过热锁定机制 (Weapon Overheat) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_TacticalMechanics")
	bool bEnableWeaponOverheat = true;

	/** 是否启用狙击屏息稳瞄机制 (Hold Breath) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_TacticalMechanics")
	bool bEnableHoldBreath = true;

	/** 是否启用近战连招图状态机与背刺/蓄力重击增幅 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_TacticalMechanics")
	bool bEnableMeleeCombo = true;

	/** 全局近战蓄力重击伤害增幅缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_TacticalMechanics", meta=(ClampMin="0.0", ClampMax="5.0"))
	float GlobalMeleeDamageScale = 1.0f;

	/** 是否启用战术投掷物特殊效果 (闪光致盲/烟雾视线遮挡) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_TacticalMechanics")
	bool bEnableThrowables = true;

	/** 是否启用战术部署物系统 (地雷/阔剑触发、掩体吸收与配额放置) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_TacticalMechanics")
	bool bEnableDeployables = true;

	/** 是否启用倒地状态战斗与处决机制 (Downed Combat & Execution) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_TacticalMechanics")
	bool bEnableDownedCombat = true;

	/** 是否启用战术物品使用动作步进 (绷带/医疗包/插板/除颤器 UseAction) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_TacticalMechanics")
	bool bEnableUseActions = true;
};

/**
 * 06. 受击反馈、命中停顿、曳光弹与第一人称视口摆动表现全局配置
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_PresentationAndFeelFeatureConfig
{
	GENERATED_BODY()

	/** 是否启用受击硬直反应与韧性恢复组件逻辑 (HitReaction & Poise) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_PresentationAndFeel")
	bool bEnableHitReactionsAndPoise = true;

	/** 是否启用近战/重击命中肉感微停顿 (HitStop) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_PresentationAndFeel")
	bool bEnableHitStop = true;

	/** 是否启用子弹曳光视觉效果 (Bullet Tracers) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_PresentationAndFeel")
	bool bEnableBulletTracers = true;

	/** 是否启用第一人称武器步态摇晃与落地沉降 (ViewModel Sway & Bob) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_PresentationAndFeel")
	bool bEnableViewModelSwayAndBob = true;

	/** 全局第一人称视口摇晃幅度缩放倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_PresentationAndFeel", meta=(ClampMin="0.0", ClampMax="5.0"))
	float GlobalViewModelSwayScale = 1.0f;

	/** 是否启用开火镜头弹簧抖动与越肩动态机位反馈 (Camera Shake & TPS Stance) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_PresentationAndFeel")
	bool bEnableCameraShakeAndKick = true;

	/** 全局镜头抖动幅度倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_PresentationAndFeel", meta=(ClampMin="0.0", ClampMax="3.0"))
	float GlobalCameraShakeScale = 1.0f;

	/** 是否启用屏幕后处理战斗反馈 (ADS暗角/开火色差/压制失焦/受击红弧) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_PresentationAndFeel")
	bool bEnableScreenPostProcessFX = true;

	/** 全局屏幕后处理强度倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_PresentationAndFeel", meta=(ClampMin="0.0", ClampMax="3.0"))
	float GlobalScreenFXIntensity = 1.0f;

	/** 是否启用开火枪口瞬态动态点光源 (Dynamic Muzzle Point Light) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_PresentationAndFeel")
	bool bEnableDynamicMuzzleLight = true;

	/** 是否启用黄铜弹壳物理抛射表现 (Brass Shell Ejection) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_PresentationAndFeel")
	bool bEnableShellEjection = true;

	/** 是否启用分层枪械与战术操作音效 (Layered Firearm & Foley Audio) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_PresentationAndFeel")
	bool bEnableLayeredWeaponAudio = true;

	/** 是否启用 COD 四级 2D 命中确认音效 (Hitmarker Confirmation Audio) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_PresentationAndFeel")
	bool bEnableHitConfirmationAudio = true;
};

/**
 * CoreCombat 全局功能开关与调节参数总结构体（由 UDeveloperSettings 与 UPrimaryDataAsset 共享）
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_FeatureConfig
{
	GENERATED_BODY()

	/** 01. 伤害、部位倍率、护甲减伤与格挡招架 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_DamageAndDefense")
	FCCB_DamageAndDefenseFeatureConfig DamageAndDefense;

	/** 02. 外弹道物理模拟、穿透与跳弹 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_BallisticsAndPenetration")
	FCCB_BallisticsAndPenetrationFeatureConfig BallisticsAndPenetration;

	/** 03. 武器散布、动态扩圈与后坐力 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_SpreadAndRecoil")
	FCCB_SpreadAndRecoilFeatureConfig SpreadAndRecoil;

	/** 04. 网络反作弊、碰撞通道与延迟补偿回溯 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_NetworkAndLagComp")
	FCCB_NetworkAndLagCompFeatureConfig NetworkAndLagComp;

	/** 05. 战术机制开关与倍率 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_TacticalMechanics")
	FCCB_TacticalMechanicsFeatureConfig TacticalMechanics;

	/** 06. 受击反馈、命中停顿与视口表现 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_PresentationAndFeel")
	FCCB_PresentationAndFeelFeatureConfig PresentationAndFeel;
};

/**
 * CoreCombat 预设配置数据资产 (UPrimaryDataAsset)
 * 支持保存多套战斗风格预设（如写实硬核预设、街机爽快预设、极简性能预设）并在编译期或运行时一键切换。
 */
UCLASS(BlueprintType, meta=(DisplayName="CoreCombat Config Data Asset"))
class CORECOMBAT_API UCCB_ConfigDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** 预设描述信息 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Preset")
	FText PresetDisplayName;

	/** 完整功能开关与全局倍率配置 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(ShowOnlyInnerProperties))
	FCCB_FeatureConfig Config;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("CCB_ConfigDataAsset"), GetFName());
	}

	/** 构建硬核写实预设 (高伤害/高后坐/全物理弹道与压制开启) */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Settings")
	static UCCB_ConfigDataAsset* MakeRealisticPreset(UObject* Outer = nullptr);

	/** 构建街机竞技预设 (低散布/无外弹道下坠/快节奏格挡/高辅助瞄准) */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Settings")
	static UCCB_ConfigDataAsset* MakeArcadePreset(UObject* Outer = nullptr);

	/** 构建极简性能预设 (关闭外弹道模拟、穿透跳弹、压制与视口摇晃以最小化开销) */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Settings")
	static UCCB_ConfigDataAsset* MakeMinimalPerformancePreset(UObject* Outer = nullptr);
};
