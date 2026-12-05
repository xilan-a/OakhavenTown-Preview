// Copyright @Cooker Dev

#include "Data/UDSC_SkyWeatherProfile.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Solvers/UDSC_ProfileBindings.h"
#include "Solvers/UDSC_ReflectionCache.h"
#include "Data/UDSC_UserSettings.h"
#include "GameFramework/Actor.h"

namespace
{
	// UDS 蓝图 CDO 默认值（默认 Profile 等于“不改变天空”）。
	constexpr double GWispsOpacityClearBase = 0.2;
	constexpr double GWispsOpacityCloudyBase = 0.5;
	constexpr double GAbsorptionSunsetBase = 0.002;
	constexpr double GAbsorptionTwilightBase = 0.004;
	constexpr double GDefaultUDSCloudCoverage = 3.8;

	/** 收集一次 Apply 里需要调用的刷新函数，去重后统一调用。 */
	struct FRefreshSet
	{
		TArray<FName> Functions;

		void Add(const TCHAR* FunctionName) { if (FunctionName) Functions.AddUnique(FName(FunctionName)); }

		void Flush(AActor* Actor, const TCHAR* FinalFunction) const
		{
			for (const FName& Fn : Functions) FUDSC_ReflectionCache::Invoke(Actor, Fn, { *Fn.ToString() });
			if (FinalFunction) FUDSC_ReflectionCache::Invoke(Actor, FName(FinalFunction), { FinalFunction });
		}
	};

	/** 写数值变量；成功才登记刷新函数。 */
	bool WriteFloat(AActor* Actor, const TCHAR* Name, double Value, const TCHAR* RefreshFunction, FRefreshSet& Refresh)
	{
		if (!FUDSC_ReflectionCache::SetFloat(Actor, FName(Name), { Name }, Value)) return false;
		Refresh.Add(RefreshFunction);
		return true;
	}

	bool WriteBool(AActor* Actor, const TCHAR* Name, bool bValue, const TCHAR* RefreshFunction, FRefreshSet& Refresh)
	{
		if (!FUDSC_ReflectionCache::SetBool(Actor, FName(Name), { Name }, bValue)) return false;
		Refresh.Add(RefreshFunction);
		return true;
	}
}

bool UUDSC_SkyWeatherProfile::ApplyToUDS(AActor* SkyActor, const UUDSC_UserSettings* UserSettings) const
{
	if (!IsValid(SkyActor)) return false;

	using namespace UDSC_Names;
	const UUDSC_UserSettings* Settings = UserSettings ? UserSettings : UUDSC_UserSettings::Get();
	FRefreshSet Pending;
	bool bAppliedAny = false;

	// 1. 云
	bAppliedAny |= WriteFloat(SkyActor, Sky::CloudSpeed, Clouds.CloudSpeed * (Settings ? Settings->CloudSpeedScale : 1.0f), Refresh::StaticCloudMovement, Pending);
	bAppliedAny |= WriteFloat(SkyActor, Sky::CloudDirection, Clouds.CloudDirectionDegrees, Refresh::StaticCloudMovement, Pending);
	bAppliedAny |= WriteFloat(SkyActor, Sky::BottomAltitude, Clouds.BottomAltitudeKm, Refresh::StaticVolumetricCloudsAltitude, Pending);
	bAppliedAny |= WriteFloat(SkyActor, Sky::LayerHeightScale, Clouds.LayerHeightScale, Refresh::StaticVolumetricClouds, Pending);
	bAppliedAny |= WriteFloat(SkyActor, Sky::WispsOpacityClear, FMath::Clamp(GWispsOpacityClearBase * Clouds.WispsOpacityScale, 0.0, 1.0), Refresh::StaticSkySphereAndMaterial, Pending);
	bAppliedAny |= WriteFloat(SkyActor, Sky::WispsOpacityCloudy, FMath::Clamp(GWispsOpacityCloudyBase * Clouds.WispsOpacityScale, 0.0, 1.0), Refresh::StaticSkySphereAndMaterial, Pending);

	// 云量：场景里有 UDW 时 UDS 上的云量会被忽略，由 ApplyToUDW 写 UDW；只有没有 UDW 时才写 UDS。
	// 当无 UDW 且切回跟随天气云量时，将 UDS 云量恢复为 CDO 默认值，避免残留手动覆盖。
	const UUDSC_ControlSubsystem* Control = UUDSC_ControlSubsystem::Get(SkyActor);
	const bool bHasWeatherActor = Control && Control->GetWeatherActor(false) != nullptr;
	if (!bHasWeatherActor)
	{
		if (!Clouds.bFollowWeatherCloudCoverage)
		{
			bAppliedAny |= WriteFloat(SkyActor, Sky::CloudCoverage, Clouds.CloudCoverage, nullptr, Pending);
		}
		else
		{
			double DefaultCoverage = GDefaultUDSCloudCoverage;
			if (const UObject* SkyCDO = SkyActor->GetClass() ? SkyActor->GetClass()->GetDefaultObject() : nullptr)
			{
				FUDSC_ReflectionCache::GetFloat(SkyCDO, FName(Sky::CloudCoverage), { Sky::CloudCoverage }, DefaultCoverage);
			}
			bAppliedAny |= WriteFloat(SkyActor, Sky::CloudCoverage, DefaultCoverage, nullptr, Pending);
		}
	}

	// 2. 日月星空
	bAppliedAny |= WriteFloat(SkyActor, Sky::MoonScale, Celestial.MoonScale, Refresh::StaticMoon, Pending);
	bAppliedAny |= WriteFloat(SkyActor, Sky::MoonLightIntensity, Celestial.MoonLightIntensity, Refresh::StaticMoon, Pending);
	bAppliedAny |= WriteFloat(SkyActor, Sky::StarsIntensity, Celestial.StarsIntensity, Refresh::StaticStars, Pending);
	bAppliedAny |= WriteFloat(SkyActor, Sky::TwinkleSpeed, Celestial.StarTwinkleSpeed, Refresh::StaticStars, Pending);
	bAppliedAny |= WriteFloat(SkyActor, Sky::AuroraIntensity, Celestial.AuroraIntensity, Refresh::StaticAurora, Pending);

	// 3. 大气与雾
	bAppliedAny |= WriteFloat(SkyActor, Sky::MieAnisotropyMultiplier, AtmosphereAndFog.MieAnisotropyMultiplier, Refresh::StaticSkyAtmosphere, Pending);
	bAppliedAny |= WriteFloat(SkyActor, Sky::AbsorptionSunset, GAbsorptionSunsetBase * AtmosphereAndFog.AbsorptionScale, Refresh::StaticSkyAtmosphere, Pending);
	bAppliedAny |= WriteFloat(SkyActor, Sky::AbsorptionTwilight, GAbsorptionTwilightBase * AtmosphereAndFog.AbsorptionScale, Refresh::StaticSkyAtmosphere, Pending);
	const bool bFogEnabled = AtmosphereAndFog.bEnableVolumetricFog && (!Settings || Settings->bEnableVolumetricFog);
	bAppliedAny |= WriteBool(SkyActor, Sky::UseVolumetricFog, bFogEnabled, Refresh::StaticHeightFog, Pending);
	bAppliedAny |= WriteFloat(SkyActor, Sky::VolumetricFogExtinction, AtmosphereAndFog.VolumetricFogExtinction * (Settings ? Settings->VolumetricFogIntensity : 1.0f), Refresh::StaticHeightFog, Pending);
	bAppliedAny |= WriteFloat(SkyActor, Sky::VolumetricFogDistance, AtmosphereAndFog.VolumetricFogDistance, Refresh::StaticHeightFog, Pending);

	if (bAppliedAny) Pending.Flush(SkyActor, Refresh::SkyActiveVariables);
	return bAppliedAny;
}

bool UUDSC_SkyWeatherProfile::ApplyToUDW(AActor* WeatherActor, const UUDSC_UserSettings* UserSettings) const
{
	if (!IsValid(WeatherActor)) return false;

	using namespace UDSC_Names;
	const UUDSC_UserSettings* Settings = UserSettings ? UserSettings : UUDSC_UserSettings::Get();
	FRefreshSet Pending;
	bool bAppliedAny = false;

	// 1. 云量：UDW 的 Cloud Coverage + Manual Override。跟随天气时关闭覆盖，让天气预设接管。
	bAppliedAny |= WriteBool(WeatherActor, Weather::CloudCoverageManualOverride, !Clouds.bFollowWeatherCloudCoverage, Refresh::WeatherForceTick, Pending);
	if (!Clouds.bFollowWeatherCloudCoverage) bAppliedAny |= WriteFloat(WeatherActor, Weather::CloudCoverage, Clouds.CloudCoverage, Refresh::WeatherForceTick, Pending);

	// 2. 风
	bAppliedAny |= WriteFloat(WeatherActor, Weather::WindDirection, SurfaceAndWind.WindDirectionDegrees, Refresh::WeatherForceTick, Pending);
	bAppliedAny |= WriteFloat(WeatherActor, Weather::WindIntensity, SurfaceAndWind.WindIntensity, Refresh::WeatherForceTick, Pending);

	// 3. 闪电（白天、夜晚同时写；光敏保护生效时压低）
	const float BaseFlash = SurfaceAndWind.LightningFlashIntensityScale;
	const float EffectiveFlash = Settings ? Settings->GetEffectiveLightningFlashScale(BaseFlash) : BaseFlash;
	bAppliedAny |= WriteFloat(WeatherActor, Weather::LightningFlashDay, EffectiveFlash, Refresh::WeatherForceTick, Pending);
	bAppliedAny |= WriteFloat(WeatherActor, Weather::LightningFlashNight, EffectiveFlash, Refresh::WeatherForceTick, Pending);

	// 4. 地表
	const bool bMatEffectsEnabled = (!Settings || Settings->bEnableMaterialWeatherEffects);
	const float WetnessScale = bMatEffectsEnabled ? SurfaceAndWind.MaxMaterialWetness * (Settings ? Settings->MaterialWetnessIntensity : 1.0f) : 0.0f;
	const float SnowScale = bMatEffectsEnabled ? SurfaceAndWind.MaxMaterialSnowCoverage : 0.0f;
	const float DustScale = bMatEffectsEnabled ? SurfaceAndWind.MaxMaterialDustCoverage : 0.0f;
	bAppliedAny |= WriteFloat(WeatherActor, Weather::MaxMaterialWetness, WetnessScale, Refresh::WeatherForceTick, Pending);
	bAppliedAny |= WriteFloat(WeatherActor, Weather::MaxMaterialSnowCoverage, SnowScale, Refresh::WeatherForceTick, Pending);
	bAppliedAny |= WriteFloat(WeatherActor, Weather::MaxDustCoverage, DustScale, Refresh::WeatherForceTick, Pending);

	if (bAppliedAny) Pending.Flush(WeatherActor, nullptr);
	return bAppliedAny;
}
