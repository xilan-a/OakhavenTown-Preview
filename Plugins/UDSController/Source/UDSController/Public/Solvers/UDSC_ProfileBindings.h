// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"

class UObject;

/**
 * 真实 Ultra Dynamic Sky / Ultra Dynamic Weather 蓝图变量与函数名。
 * 已与 /Game/UltraDynamicSky/Blueprints 下真实蓝图核对，并由 UDSC_BindingAuditTests 自动守护全部 27 项属性绑定及刷新函数。
 * 这是反射写入名字的唯一来源，ApplyToUDS / ApplyToUDW、绑定审计测试、环境工作台都读这里。
 */
namespace UDSC_Names
{
	namespace Sky
	{
		inline constexpr const TCHAR* TimeOfDay = TEXT("Time of Day");
		inline constexpr const TCHAR* AnimateTimeOfDay = TEXT("Animate Time of Day");
		inline constexpr const TCHAR* Latitude = TEXT("Latitude");
		inline constexpr const TCHAR* Longitude = TEXT("Longitude");
		inline constexpr const TCHAR* TimeZone = TEXT("Time Zone");
		inline constexpr const TCHAR* SimulateRealSun = TEXT("Simulate Real Sun");
		inline constexpr const TCHAR* SimulateRealMoon = TEXT("Simulate Real Moon");
		inline constexpr const TCHAR* SimulateRealStars = TEXT("Simulate Real Stars");
		inline constexpr const TCHAR* DaylightSavingTime = TEXT("Daylight Saving Time");
		inline constexpr const TCHAR* CloudSpeed = TEXT("Cloud Speed");
		inline constexpr const TCHAR* CloudDirection = TEXT("Cloud Direction");
		inline constexpr const TCHAR* BottomAltitude = TEXT("Bottom Altitude");
		inline constexpr const TCHAR* LayerHeightScale = TEXT("Layer Height Scale");
		inline constexpr const TCHAR* CloudCoverage = TEXT("Cloud Coverage");
		inline constexpr const TCHAR* WispsOpacityClear = TEXT("Cloud Wisps Opacity (Clear)");
		inline constexpr const TCHAR* WispsOpacityCloudy = TEXT("Cloud Wisps Opacity (Cloudy)");
		inline constexpr const TCHAR* MoonScale = TEXT("Moon Scale");
		inline constexpr const TCHAR* MoonLightIntensity = TEXT("Moon Light Intensity");
		inline constexpr const TCHAR* StarsIntensity = TEXT("Stars Intensity");
		inline constexpr const TCHAR* TwinkleSpeed = TEXT("Twinkle Speed");
		inline constexpr const TCHAR* AuroraIntensity = TEXT("Aurora Intensity");
		inline constexpr const TCHAR* MieAnisotropyMultiplier = TEXT("Mie Anisotropy Multiplier");
		inline constexpr const TCHAR* AbsorptionSunset = TEXT("Sunset/Sunrise Color Intensity (Absorption Scale)");
		inline constexpr const TCHAR* AbsorptionTwilight = TEXT("Twilight Color Intensity (Absorption Scale)");
		inline constexpr const TCHAR* UseVolumetricFog = TEXT("Use Volumetric Fog");
		inline constexpr const TCHAR* VolumetricFogExtinction = TEXT("Volumetric Fog Extinction");
		inline constexpr const TCHAR* VolumetricFogDistance = TEXT("Volumetric Fog Distance");
	}

	namespace Weather
	{
		inline constexpr const TCHAR* WindDirection = TEXT("Wind Direction");
		inline constexpr const TCHAR* WindIntensity = TEXT("Wind Intensity");
		inline constexpr const TCHAR* MaxMaterialWetness = TEXT("Max Material Wetness");
		inline constexpr const TCHAR* MaxMaterialSnowCoverage = TEXT("Max Material Snow Coverage");
		inline constexpr const TCHAR* MaxDustCoverage = TEXT("Max Dust Coverage");
		inline constexpr const TCHAR* LightningFlashDay = TEXT("Daytime Lightning Flash Intensity");
		inline constexpr const TCHAR* LightningFlashNight = TEXT("Nighttime Lightning Flash Intensity");
		inline constexpr const TCHAR* CloudCoverage = TEXT("Cloud Coverage");
		inline constexpr const TCHAR* CloudCoverageManualOverride = TEXT("Cloud Coverage - Manual Override");
	}

	namespace Refresh
	{
		// UDS 运行时改变量后的刷新函数（均为无参数）。
		inline constexpr const TCHAR* SkyActiveVariables = TEXT("Update Active Variables");
		inline constexpr const TCHAR* SkyHardResetCache = TEXT("Hard Reset Cache");
		inline constexpr const TCHAR* StaticCloudMovement = TEXT("Static Properties - Cloud Movement");
		inline constexpr const TCHAR* StaticVolumetricClouds = TEXT("Static Properties - Volumetric Clouds");
		inline constexpr const TCHAR* StaticVolumetricCloudsAltitude = TEXT("Static Properties - Volumetric Clouds Altitude");
		inline constexpr const TCHAR* StaticSkySphereAndMaterial = TEXT("Static Properties - Sky Sphere and Material");
		inline constexpr const TCHAR* StaticSun = TEXT("Static Properties - Sun");
		inline constexpr const TCHAR* StaticMoon = TEXT("Static Properties - Moon");
		inline constexpr const TCHAR* StaticStars = TEXT("Static Properties - Stars");
		inline constexpr const TCHAR* StaticAurora = TEXT("Static Properties - Aurora");
		inline constexpr const TCHAR* StaticSkyAtmosphere = TEXT("Static Properties - Sky Atmosphere");
		inline constexpr const TCHAR* StaticHeightFog = TEXT("Static Properties - Height Fog");
		inline constexpr const TCHAR* StaticSimulation = TEXT("Static Properties - Simulation");
		// UDW
		inline constexpr const TCHAR* WeatherForceTick = TEXT("Force Tick");
	}
}

/** 一条“Profile 字段 → 真实 UDS/UDW 变量”的绑定记录。 */
struct UDSCONTROLLER_API FUDSC_ProfileBinding
{
	/** Profile 里的字段路径，例如 "Clouds.CloudSpeed"（仅用于诊断输出）。 */
	const TCHAR* ProfileField = nullptr;

	/** true = 写到 UDW，false = 写到 UDS。 */
	bool bOnWeatherActor = false;

	/** true = bool 变量，false = 数值变量。 */
	bool bBool = false;

	/** 真实蓝图变量名。 */
	const TCHAR* RealName = nullptr;

	/** 写入后需要调用的刷新函数；没有则为 nullptr。 */
	const TCHAR* RefreshFunction = nullptr;
};

struct UDSCONTROLLER_API FUDSC_ProfileBindings
{
	/** 全部绑定记录。 */
	static TConstArrayView<FUDSC_ProfileBinding> GetAll();

	/**
	 * 检查每条绑定能否在目标上解析到类型正确的属性，并同步验证关联刷新函数存在。
	 * SkyTarget / WeatherTarget 可以是关卡里的 Actor，也可以是蓝图类的 CDO。
	 * 目标为空时，对应一侧的绑定全部算作未绑定。
	 * @return 未绑定的数量；OutUnbound 里是 "Profile 字段 -> 变量名 (原因)"。
	 */
	static int32 FindUnbound(UObject* SkyTarget, UObject* WeatherTarget, TArray<FString>& OutUnbound);
};
