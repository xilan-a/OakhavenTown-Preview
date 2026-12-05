// Copyright @Cooker Dev

#include "Solvers/UDSC_ProfileBindings.h"
#include "Solvers/UDSC_ReflectionCache.h"
#include "UObject/UnrealType.h"

namespace
{
	using namespace UDSC_Names;

	const FUDSC_ProfileBinding GBindings[] =
	{
		// ---- UDS: 云 ----
		{ TEXT("Clouds.CloudSpeed"),                false, false, Sky::CloudSpeed,                Refresh::StaticCloudMovement },
		{ TEXT("Clouds.CloudDirectionDegrees"),     false, false, Sky::CloudDirection,            Refresh::StaticCloudMovement },
		{ TEXT("Clouds.BottomAltitudeKm"),          false, false, Sky::BottomAltitude,            Refresh::StaticVolumetricCloudsAltitude },
		{ TEXT("Clouds.LayerHeightScale"),          false, false, Sky::LayerHeightScale,          Refresh::StaticVolumetricClouds },
		{ TEXT("Clouds.WispsOpacityScale(Clear)"),  false, false, Sky::WispsOpacityClear,         Refresh::StaticSkySphereAndMaterial },
		{ TEXT("Clouds.WispsOpacityScale(Cloudy)"), false, false, Sky::WispsOpacityCloudy,        Refresh::StaticSkySphereAndMaterial },
		{ TEXT("Clouds.CloudCoverage(UDS)"),        false, false, Sky::CloudCoverage,             nullptr },
		// ---- UDS: 天体 ----
		{ TEXT("Celestial.MoonScale"),              false, false, Sky::MoonScale,                 Refresh::StaticMoon },
		{ TEXT("Celestial.MoonLightIntensity"),     false, false, Sky::MoonLightIntensity,        Refresh::StaticMoon },
		{ TEXT("Celestial.StarsIntensity"),         false, false, Sky::StarsIntensity,            Refresh::StaticStars },
		{ TEXT("Celestial.StarTwinkleSpeed"),       false, false, Sky::TwinkleSpeed,              Refresh::StaticStars },
		{ TEXT("Celestial.AuroraIntensity"),        false, false, Sky::AuroraIntensity,           Refresh::StaticAurora },
		// ---- UDS: 大气与雾 ----
		{ TEXT("AtmosphereAndFog.MieAnisotropyMultiplier"), false, false, Sky::MieAnisotropyMultiplier, Refresh::StaticSkyAtmosphere },
		{ TEXT("AtmosphereAndFog.AbsorptionScale(Sunset)"), false, false, Sky::AbsorptionSunset,        Refresh::StaticSkyAtmosphere },
		{ TEXT("AtmosphereAndFog.AbsorptionScale(Twilight)"), false, false, Sky::AbsorptionTwilight,    Refresh::StaticSkyAtmosphere },
		{ TEXT("AtmosphereAndFog.bEnableVolumetricFog"),    false, true,  Sky::UseVolumetricFog,        Refresh::StaticHeightFog },
		{ TEXT("AtmosphereAndFog.VolumetricFogExtinction"), false, false, Sky::VolumetricFogExtinction, Refresh::StaticHeightFog },
		{ TEXT("AtmosphereAndFog.VolumetricFogDistance"),   false, false, Sky::VolumetricFogDistance,   Refresh::StaticHeightFog },
		// ---- UDW: 地表与风 ----
		{ TEXT("SurfaceAndWind.WindDirectionDegrees"),       true, false, Weather::WindDirection,         Refresh::WeatherForceTick },
		{ TEXT("SurfaceAndWind.WindIntensity"),              true, false, Weather::WindIntensity,         Refresh::WeatherForceTick },
		{ TEXT("SurfaceAndWind.MaxMaterialWetness"),         true, false, Weather::MaxMaterialWetness,    Refresh::WeatherForceTick },
		{ TEXT("SurfaceAndWind.MaxMaterialSnowCoverage"),    true, false, Weather::MaxMaterialSnowCoverage, Refresh::WeatherForceTick },
		{ TEXT("SurfaceAndWind.MaxMaterialDustCoverage"),    true, false, Weather::MaxDustCoverage,       Refresh::WeatherForceTick },
		{ TEXT("SurfaceAndWind.LightningFlashIntensityScale(Day)"),   true, false, Weather::LightningFlashDay,   Refresh::WeatherForceTick },
		{ TEXT("SurfaceAndWind.LightningFlashIntensityScale(Night)"), true, false, Weather::LightningFlashNight, Refresh::WeatherForceTick },
		{ TEXT("Clouds.CloudCoverage(UDW)"),                 true, false, Weather::CloudCoverage,         Refresh::WeatherForceTick },
		{ TEXT("Clouds.bFollowWeatherCloudCoverage"),        true, true,  Weather::CloudCoverageManualOverride, Refresh::WeatherForceTick },
	};
}

TConstArrayView<FUDSC_ProfileBinding> FUDSC_ProfileBindings::GetAll()
{
	return MakeArrayView(GBindings);
}

int32 FUDSC_ProfileBindings::FindUnbound(UObject* SkyTarget, UObject* WeatherTarget, TArray<FString>& OutUnbound)
{
	OutUnbound.Reset();
	TSet<FName> CheckedSkyRefreshFuncs;
	TSet<FName> CheckedWeatherRefreshFuncs;

	for (const FUDSC_ProfileBinding& Binding : GBindings)
	{
		UObject* Target = Binding.bOnWeatherActor ? WeatherTarget : SkyTarget;
		if (!Target)
		{
			OutUnbound.Add(FString::Printf(TEXT("%s -> %s (%s)"), Binding.ProfileField, Binding.RealName, Binding.bOnWeatherActor ? TEXT("no UDW target") : TEXT("no UDS target")));
			continue;
		}

		FProperty* Prop = FUDSC_ReflectionCache::GetProperty(Target, FName(Binding.RealName), { Binding.RealName });
		if (!Prop)
		{
			OutUnbound.Add(FString::Printf(TEXT("%s -> %s (variable not found)"), Binding.ProfileField, Binding.RealName));
			continue;
		}

		const bool bTypeOk = Binding.bBool ? CastField<FBoolProperty>(Prop) != nullptr : CastField<FNumericProperty>(Prop) != nullptr;
		if (!bTypeOk)
		{
			OutUnbound.Add(FString::Printf(TEXT("%s -> %s (wrong type: %s)"), Binding.ProfileField, Binding.RealName, *Prop->GetClass()->GetName()));
			continue;
		}

		if (Binding.RefreshFunction)
		{
			const FName RefreshKey(Binding.RefreshFunction);
			TSet<FName>& CheckedSet = Binding.bOnWeatherActor ? CheckedWeatherRefreshFuncs : CheckedSkyRefreshFuncs;
			if (!CheckedSet.Contains(RefreshKey))
			{
				CheckedSet.Add(RefreshKey);
				if (!FUDSC_ReflectionCache::GetFunction(Target, RefreshKey, { Binding.RefreshFunction }))
				{
					OutUnbound.Add(FString::Printf(TEXT("%s -> %s (refresh function not found)"), Binding.ProfileField, Binding.RefreshFunction));
				}
			}
		}
	}

	if (SkyTarget)
	{
		static const TCHAR* const CoreSkyRefreshFunctions[] =
		{
			UDSC_Names::Refresh::SkyActiveVariables,
			UDSC_Names::Refresh::SkyHardResetCache,
			UDSC_Names::Refresh::StaticSun
		};
		for (const TCHAR* FuncName : CoreSkyRefreshFunctions)
		{
			const FName FuncKey(FuncName);
			if (CheckedSkyRefreshFuncs.Contains(FuncKey)) continue;
			CheckedSkyRefreshFuncs.Add(FuncKey);
			if (!FUDSC_ReflectionCache::GetFunction(SkyTarget, FuncKey, { FuncName }))
			{
				OutUnbound.Add(FString::Printf(TEXT("Refresh.Sky -> %s (refresh function not found)"), FuncName));
			}
		}
	}

	return OutUnbound.Num();
}
