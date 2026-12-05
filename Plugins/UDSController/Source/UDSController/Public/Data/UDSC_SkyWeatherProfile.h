// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "UDSC_SkyWeatherProfile.generated.h"

class AActor;
class UUDSC_UserSettings;

/*
 * 元数据约定（供环境工作台和 Details 面板使用）：
 *   DisplayName / ToolTip : 中文标签 + 一句话提示（≤ 30 字）
 *   UIMin / UIMax         : 滑块常用范围；ClampMin / ClampMax 是硬上下限
 *   UDSCFocus             : 拖动时视口机位 SkyZenith / SkyHorizon / Sun / Moon / Ground / MidAir / Wide
 *   UDSCHintLow/High      : 滑块两端语义词
 *   UDSCUnit              : 数值单位
 *   UDSCAdvanced="true"   : 折叠进“高级”
 *   UDSCWidget            : 专用控件，例如 Compass
 * 默认值取自真实 UDS / UDW 蓝图 CDO（见 Plan/UDSC_UDS变量名审计.md），默认 Profile 等于“不改变天空”。
 */

/**
 * Cloud layer parameters for Ultra Dynamic Sky.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_CloudParameters
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Clouds",
		meta=(DisplayName="云速", ToolTip="云层飘动的快慢，0 为静止。", ClampMin=0.0, ClampMax=10.0, UIMin=0.0, UIMax=2.0,
			UDSCFocus="SkyZenith", UDSCHintLow="静止", UDSCHintHigh="疾驰"))
	float CloudSpeed = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Clouds",
		meta=(DisplayName="云向", ToolTip="云飘去的方向，单位度。", ClampMin=0.0, ClampMax=360.0,
			UDSCFocus="SkyZenith", UDSCUnit="°", UDSCWidget="Compass"))
	float CloudDirectionDegrees = 180.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Clouds",
		meta=(DisplayName="跟随天气云量", ToolTip="开启后云量由天气预设决定；关闭后使用下面的固定云量。", UDSCFocus="SkyZenith"))
	bool bFollowWeatherCloudCoverage = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Clouds",
		meta=(DisplayName="固定云量", ToolTip="天空被云覆盖的程度，0 无云，10 密布。", EditCondition="!bFollowWeatherCloudCoverage",
			ClampMin=0.0, ClampMax=10.0, UIMin=0.0, UIMax=10.0, UDSCFocus="SkyZenith", UDSCHintLow="晴空", UDSCHintHigh="密布"))
	float CloudCoverage = 3.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Clouds",
		meta=(DisplayName="云底高度", ToolTip="云层底部离地的高度，单位公里。", ClampMin=0.1, ClampMax=20.0, UIMin=0.1, UIMax=5.0,
			UDSCFocus="SkyHorizon", UDSCHintLow="低垂", UDSCHintHigh="高远", UDSCUnit="km", UDSCAdvanced="true"))
	float BottomAltitudeKm = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Clouds",
		meta=(DisplayName="云层厚度倍率", ToolTip="云层的厚薄，1 为 UDS 默认厚度。", ClampMin=0.1, ClampMax=5.0, UIMin=0.2, UIMax=3.0,
			UDSCFocus="SkyHorizon", UDSCHintLow="单薄", UDSCHintHigh="厚重", UDSCUnit="x", UDSCAdvanced="true"))
	float LayerHeightScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Clouds",
		meta=(DisplayName="云丝强度", ToolTip="高空薄云丝的明显程度，1 为 UDS 默认。", ClampMin=0.0, ClampMax=3.0, UIMin=0.0, UIMax=2.0,
			UDSCFocus="SkyZenith", UDSCHintLow="几乎看不见", UDSCHintHigh="明显", UDSCUnit="x", UDSCAdvanced="true"))
	float WispsOpacityScale = 1.0f;
};

/**
 * Celestial body parameters (Sun, Moon, Stars, Aurora) for Ultra Dynamic Sky.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_CelestialParameters
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Celestial",
		meta=(DisplayName="月亮大小", ToolTip="月亮在天空中的视觉大小。", ClampMin=0.1, ClampMax=10.0, UIMin=0.3, UIMax=3.0,
			UDSCFocus="Moon", UDSCHintLow="小", UDSCHintHigh="大", UDSCUnit="x"))
	float MoonScale = 0.95f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Celestial",
		meta=(DisplayName="月光强度", ToolTip="月亮照亮地面的亮度。", ClampMin=0.0, ClampMax=10.0, UIMin=0.0, UIMax=1.0,
			UDSCFocus="Moon", UDSCHintLow="昏暗", UDSCHintHigh="明亮"))
	float MoonLightIntensity = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Celestial",
		meta=(DisplayName="星空亮度", ToolTip="夜空中星星的亮度。", ClampMin=0.0, ClampMax=10.0, UIMin=0.0, UIMax=3.0,
			UDSCFocus="SkyZenith", UDSCHintLow="稀疏", UDSCHintHigh="璀璨"))
	float StarsIntensity = 0.75f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Celestial",
		meta=(DisplayName="极光强度", ToolTip="极光的亮度，0 为关闭。", ClampMin=0.0, ClampMax=5.0, UIMin=0.0, UIMax=2.0,
			UDSCFocus="SkyZenith", UDSCHintLow="无", UDSCHintHigh="绚烂"))
	float AuroraIntensity = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Celestial",
		meta=(DisplayName="星星闪烁速度", ToolTip="星星闪烁的快慢。", ClampMin=0.0, ClampMax=5.0, UIMin=0.0, UIMax=3.0,
			UDSCFocus="SkyZenith", UDSCHintLow="缓慢", UDSCHintHigh="急促", UDSCAdvanced="true"))
	float StarTwinkleSpeed = 1.0f;
};

/**
 * Atmosphere and Volumetric Fog parameters for Ultra Dynamic Sky.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_AtmosphereParameters
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Atmosphere",
		meta=(DisplayName="体积雾", ToolTip="开启光柱和雾体积效果，对性能有一定影响。", UDSCFocus="MidAir"))
	bool bEnableVolumetricFog = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Atmosphere",
		meta=(DisplayName="体积雾浓度", ToolTip="雾的浓密程度。", EditCondition="bEnableVolumetricFog", ClampMin=0.0, ClampMax=20.0, UIMin=0.0, UIMax=10.0,
			UDSCFocus="MidAir", UDSCHintLow="通透", UDSCHintHigh="浓雾"))
	float VolumetricFogExtinction = 2.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Atmosphere",
		meta=(DisplayName="体积雾距离", ToolTip="体积雾向远处延伸的距离，单位厘米。", EditCondition="bEnableVolumetricFog", ClampMin=100.0, ClampMax=100000.0, UIMin=1000.0, UIMax=30000.0,
			UDSCFocus="MidAir", UDSCHintLow="近", UDSCHintHigh="远", UDSCUnit="cm", UDSCAdvanced="true"))
	float VolumetricFogDistance = 8000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Atmosphere",
		meta=(DisplayName="雾气光散射倍率", ToolTip="控制雾里光线散射的集中程度，1 为 UDS 默认。", ClampMin=0.1, ClampMax=3.0, UIMin=0.3, UIMax=2.0,
			UDSCFocus="Sun", UDSCUnit="x", UDSCAdvanced="true"))
	float MieAnisotropyMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Atmosphere",
		meta=(DisplayName="朝霞晚霞浓度", ToolTip="日出日落时天边的色彩浓度，1 为 UDS 默认。", ClampMin=0.0, ClampMax=5.0, UIMin=0.0, UIMax=3.0,
			UDSCFocus="Sun", UDSCHintLow="淡", UDSCHintHigh="浓烈", UDSCUnit="x", UDSCAdvanced="true"))
	float AbsorptionScale = 1.0f;
};

/**
 * Surface and Wind parameters for Ultra Dynamic Weather.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_SurfaceWindParameters
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SurfaceAndWind",
		meta=(DisplayName="风向", ToolTip="风吹来的方向，单位度。", ClampMin=0.0, ClampMax=360.0,
			UDSCFocus="Wide", UDSCUnit="°", UDSCWidget="Compass"))
	float WindDirectionDegrees = 180.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SurfaceAndWind",
		meta=(DisplayName="风力", ToolTip="风的强弱，影响草木摆动和雨雪飘向。", ClampMin=0.0, ClampMax=10.0, UIMin=0.0, UIMax=10.0,
			UDSCFocus="Wide", UDSCHintLow="无风", UDSCHintHigh="狂风"))
	float WindIntensity = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SurfaceAndWind",
		meta=(DisplayName="地面最大湿度", ToolTip="下雨时地面最湿能到多少。", ClampMin=0.0, ClampMax=1.0,
			UDSCFocus="Ground", UDSCHintLow="干燥", UDSCHintHigh="湿透"))
	float MaxMaterialWetness = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SurfaceAndWind",
		meta=(DisplayName="地面最大积雪", ToolTip="下雪时地面积雪最多能到多少。", ClampMin=0.0, ClampMax=1.0,
			UDSCFocus="Ground", UDSCHintLow="无雪", UDSCHintHigh="全覆盖"))
	float MaxMaterialSnowCoverage = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SurfaceAndWind",
		meta=(DisplayName="地面最大积尘", ToolTip="沙尘天气时地面积尘最多能到多少。", ClampMin=0.0, ClampMax=1.0,
			UDSCFocus="Ground", UDSCHintLow="无尘", UDSCHintHigh="全覆盖", UDSCAdvanced="true"))
	float MaxMaterialDustCoverage = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SurfaceAndWind",
		meta=(DisplayName="闪电亮度", ToolTip="雷暴时闪电照亮天空的亮度，同时作用于白天和夜晚。", ClampMin=0.0, ClampMax=5.0, UIMin=0.0, UIMax=3.0,
			UDSCFocus="SkyHorizon", UDSCHintLow="微光", UDSCHintHigh="刺眼", UDSCAdvanced="true"))
	float LightningFlashIntensityScale = 1.0f;
};

/**
 * Primary Data Asset holding secondary control presets for clouds, celestial bodies, atmosphere, and surface/wind.
 */
UCLASS(BlueprintType)
class UDSCONTROLLER_API UUDSC_SkyWeatherProfile : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("UDSC_SkyWeatherProfile"), GetFName());
	}

	/** Applies cloud, celestial, and atmospheric parameters to Ultra Dynamic Sky actor via reflection cache. */
	UFUNCTION(BlueprintCallable, Category="UDSController|Profile")
	bool ApplyToUDS(AActor* SkyActor, const UUDSC_UserSettings* UserSettings = nullptr) const;

	/** Applies surface and wind parameters to Ultra Dynamic Weather actor via reflection cache. */
	UFUNCTION(BlueprintCallable, Category="UDSController|Profile")
	bool ApplyToUDW(AActor* WeatherActor, const UUDSC_UserSettings* UserSettings = nullptr) const;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Clouds", meta=(DisplayName="云层"))
	FUDSC_CloudParameters Clouds;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Celestial", meta=(DisplayName="日月星空"))
	FUDSC_CelestialParameters Celestial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Atmosphere", meta=(DisplayName="大气与雾"))
	FUDSC_AtmosphereParameters AtmosphereAndFog;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="SurfaceAndWind", meta=(DisplayName="地表与风"))
	FUDSC_SurfaceWindParameters SurfaceAndWind;
};
