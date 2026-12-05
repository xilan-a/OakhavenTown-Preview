// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "UObject/SoftObjectPath.h"
#include "UDSC_ConfigDataAsset.generated.h"

class UUDSC_CalendarConfigAsset;
class UUDSC_ClimateProfileAsset;
class UUDSC_SkyWeatherProfile;

/**
 * UDSController 全局功能开关与环境参数配置结构体（由 UUDSC_DeveloperSettings 与 UUDSC_ConfigDataAsset 共享）
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_FeatureConfig
{
	GENERATED_BODY()

	/** 权威时间与天气系统总开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_Features")
	bool bEnableTimeWeatherSystem = true;

	/** 玩家局部体感温度与热应力传感器开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_Features")
	bool bEnablePlayerThermalSystem = true;

	/** UDS/UDW 反射视觉桥接总开关 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="01_Features")
	bool bEnableWeatherVisualBridge = true;

	/** 找不到场景内 UDS/UDW Actor 时是否自动生成 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_Actors")
	bool bAutoSpawnUDSActors = true;

	/** UDS 生效后是否自动隐藏冲突的关卡自带方向光、天光、高度雾与体积云 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_Actors")
	bool bDisableConflictingLevelEnvironmentActors = true;

	/** Ultra Dynamic Sky Actor 蓝图类路径 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_Actors", meta=(MetaClass="/Script/Engine.Actor"))
	FSoftClassPath UDSActorClass;

	/** Ultra Dynamic Weather Actor 蓝图类路径 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_Actors", meta=(MetaClass="/Script/Engine.Actor"))
	FSoftClassPath UDWActorClass;

	/** 关卡内查找 UDS 天空 Actor 的 Tag（插件默认中立标签，宿主可在 DefaultGame.ini 覆盖） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_Actors")
	FName UDSActorTag = FName(TEXT("UDSC.Sky"));

	/** 关卡内查找 UDW 天气 Actor 的 Tag（插件默认中立标签，宿主可在 DefaultGame.ini 覆盖） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_Actors")
	FName UDWActorTag = FName(TEXT("UDSC.Weather"));

	/** 豁免环境冲突隐藏的保护 Actor Tag（内置始终额外保护 UDSC_KeepEnvironment / UDSC.KeepEnvironment） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="02_Actors")
	FName UDSConflictKeepActorTag = FName(TEXT("UDSC.KeepEnvironment"));

	/** 日历配置数据资产 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_Calendar")
	TSoftObjectPtr<UUDSC_CalendarConfigAsset> CalendarConfig;

	/** 初始年份 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_Calendar", meta=(ClampMin="1"))
	int32 InitialYear = 2026;

	/** 初始月份 (1..12) */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_Calendar", meta=(ClampMin="1", ClampMax="12"))
	int32 InitialMonth = 1;

	/** 稀疏事件日历未配置规则时的默认每月随机日数 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="03_Calendar", meta=(ClampMin="0"))
	int32 DefaultRandomTownDaysWithoutEvents = 3;

	/** 气候与天气概率引擎配置资产 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_ClimateAndWeather")
	TSoftObjectPtr<UUDSC_ClimateProfileAsset> ClimateProfile;

	/** 默认天空与天气二级视觉控制 Profile */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_ClimateAndWeather")
	TSoftObjectPtr<UUDSC_SkyWeatherProfile> DefaultSkyWeatherProfile;

	/** 是否启用服务端概率天气日程掷骰 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_ClimateAndWeather")
	bool bEnableWeatherProbabilitySchedule = true;

	/** 相对 Content 目录的天气概率 JSON 路径（默认空，由气候资产或宿主 DefaultGame.ini 配置） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_ClimateAndWeather")
	FString WeatherProbabilityJsonPath;

	/** 概率天气切换过渡秒数 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_ClimateAndWeather", meta=(ClampMin="0.0"))
	float WeatherProbabilityTransitionSeconds = 20.0f;

	/** 确定性天气掷骰随机盐值 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_ClimateAndWeather")
	int32 WeatherProbabilitySeedSalt = 20260707;

	/** 是否启用马尔可夫天气连续性平滑（回退默认值；激活的 UUDSC_ClimateProfileAsset 规则优先） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_ClimateAndWeather")
	bool bEnableWeatherContinuity = true;

	/** 晴雨跳变是否要求经过多云/阴天过渡（回退默认值；激活的 UUDSC_ClimateProfileAsset 规则优先） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="04_ClimateAndWeather")
	bool bRequireCloudTransitionForPrecipitation = true;

	/** 地理纬度（回退默认值，激活的 UUDSC_ClimateProfileAsset::Geography 优先） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_SolarSimulation", meta=(ClampMin="-90.0", ClampMax="90.0"))
	float Latitude = 48.8566f;

	/** 地理经度（回退默认值，激活的 UUDSC_ClimateProfileAsset::Geography 优先） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_SolarSimulation", meta=(ClampMin="-180.0", ClampMax="180.0"))
	float Longitude = 2.3522f;

	/** 时区偏移（回退默认值，激活的 UUDSC_ClimateProfileAsset::Geography 优先） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_SolarSimulation", meta=(ClampMin="-12.0", ClampMax="14.0"))
	float TimeZone = 1.0f;

	/** 是否启用真实太阳轨迹计算（回退默认值，激活的 UUDSC_ClimateProfileAsset::Geography 优先） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_SolarSimulation")
	bool bSimulateRealSun = true;

	/** 是否启用真实月亮轨迹计算（回退默认值，激活的 UUDSC_ClimateProfileAsset::Geography 优先） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_SolarSimulation")
	bool bSimulateRealMoon = false;

	/** 是否启用真实星空轨迹计算（回退默认值，激活的 UUDSC_ClimateProfileAsset::Geography 优先） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_SolarSimulation")
	bool bSimulateRealStars = true;

	/** 是否应用夏令时规则（回退默认值，激活的 UUDSC_ClimateProfileAsset::Geography 优先） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="05_SolarSimulation")
	bool bApplyDaylightSavingTime = true;

	/** 服务端接受床睡眠交互绑定的最大距离（厘米） */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(ClampMin="0.0"))
	float BedInteractionBindingMaxDistance = 500.0f;

	// ============================================================================
	// Server-Authoritative Player Thermal Balance Parameters (Single Source of Truth)
	// ============================================================================

	/** 服务端体感温度与热压迫评估周期（秒）。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(DisplayName="体感温度评估间隔 (s)", ClampMin="0.1", Units="s"))
	float PlayerThermalEvaluationPeriodSeconds = 1.0f;

	/** 室内或传感器缺省时的基准环境温度（摄氏度）。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(DisplayName="室内默认温度 (C)", Units="Celsius"))
	float InteriorTemperatureCelsius = 20.0f;

	/** 多个局部空间热源叠加后允许施加到体感温度的最大增量（摄氏度）。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(DisplayName="局部热源最大升温上限 (C)", ClampMin="0.0", Units="Celsius"))
	float MaxLocalHeatTemperatureDeltaCelsius = 25.0f;

	/** 开始产生寒冷热压迫的体感温度阈值（摄氏度）。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(DisplayName="寒冷压迫起始温度 (C)", Units="Celsius"))
	float ColdStressStartCelsius = 5.0f;

	/** 达到满额寒冷热压迫（-1.0）的严寒温度阈值（摄氏度）。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(DisplayName="严寒满压迫温度 (C)", Units="Celsius"))
	float SevereColdCelsius = -5.0f;

	/** 开始产生高温热压迫的体感温度阈值（摄氏度）。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(DisplayName="高温压迫起始温度 (C)", Units="Celsius"))
	float HeatStressStartCelsius = 27.0f;

	/** 达到满额高温热压迫（+1.0）的酷暑温度阈值（摄氏度）。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(DisplayName="酷暑满压迫温度 (C)", Units="Celsius"))
	float SevereHeatCelsius = 36.0f;

	/** 100% 潮湿对体感温度造成的最大降温惩罚（摄氏度）。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(DisplayName="潮湿最大降温惩罚 (C)", ClampMin="0.0", Units="Celsius"))
	float WetColdPenaltyCelsius = 6.0f;

	/** 100% 风力暴露对体感温度造成的最大风寒降温惩罚（摄氏度）。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(DisplayName="风寒最大降温惩罚 (C)", ClampMin="0.0", Units="Celsius"))
	float WindColdPenaltyCelsius = 3.0f;

	/** 热压迫（ThermalStress）从 0 累积至满额（1.0）所需的秒数。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(DisplayName="热压迫满额累积时长 (s)", ClampMin="1.0", Units="s"))
	float ThermalStressBuildSeconds = 180.0f;

	/** 回到舒适温度后热压迫从满额消退回 0 所需的秒数。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(DisplayName="热压迫完全恢复时长 (s)", ClampMin="1.0", Units="s"))
	float ThermalStressRecoverySeconds = 90.0f;

	/** 触发 Cold / Hot 预警状态的热压迫绝对值阈值 [0, 1]。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(DisplayName="冷热预警压迫阈值", ClampMin="0.0", ClampMax="1.0"))
	float ThermalWarningThreshold = 0.35f;

	/** 触发 Hypothermia（失温）/ Heatstroke（中暑）状态的热压迫绝对值阈值 [0, 1]。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(DisplayName="失温/中暑触发压迫阈值", ClampMin="0.0", ClampMax="1.0"))
	float ThermalDebuffThreshold = 0.70f;

	/** 解除 Hypothermia（失温）/ Heatstroke（中暑）状态的迟滞回退阈值 [0, 1]。 */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="06_SleepAndThermal", meta=(DisplayName="失温/中暑解除迟滞阈值", ClampMin="0.0", ClampMax="1.0"))
	float ThermalDebuffRecoveryThreshold = 0.50f;

	/** Sanitizes non-finite floats, clamps parameter ranges, and enforces monotonic thermal thresholds. */
	void ValidateAndClamp();

	const UUDSC_CalendarConfigAsset* LoadCalendarConfigAsset() const;
	const UUDSC_ClimateProfileAsset* LoadClimateProfileAsset() const;
	const UUDSC_SkyWeatherProfile* LoadDefaultSkyWeatherProfile() const;
};

/**
 * UDSController 预设配置数据资产 (UPrimaryDataAsset)
 */
UCLASS(BlueprintType, meta=(DisplayName="UDSController Config Data Asset"))
class UDSCONTROLLER_API UUDSC_ConfigDataAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	virtual void PostLoad() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Preset")
	FText PresetDisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Settings", meta=(ShowOnlyInnerProperties))
	FUDSC_FeatureConfig Config;

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("UDSC_ConfigDataAsset"), GetFName());
	}

	UFUNCTION(BlueprintCallable, Category="UDSController|Settings")
	static UUDSC_ConfigDataAsset* MakeRealisticPreset(UObject* Outer = nullptr);

	UFUNCTION(BlueprintCallable, Category="UDSController|Settings")
	static UUDSC_ConfigDataAsset* MakeCreativeSandboxPreset(UObject* Outer = nullptr);

	UFUNCTION(BlueprintCallable, Category="UDSController|Settings")
	static UUDSC_ConfigDataAsset* MakeMinimalPerformancePreset(UObject* Outer = nullptr);
};
