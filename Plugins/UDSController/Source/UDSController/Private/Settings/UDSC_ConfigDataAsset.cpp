// Copyright @Cooker Dev

#include "Settings/UDSC_ConfigDataAsset.h"
#include "Data/UDSC_CalendarConfigAsset.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "Data/UDSC_SkyWeatherProfile.h"
#include "UObject/Package.h"

void FUDSC_FeatureConfig::ValidateAndClamp()
{
	auto SanitizeFloat = [](float& Value, float DefaultValue)
	{
		if (!FMath::IsFinite(Value)) Value = DefaultValue;
	};

	SanitizeFloat(WeatherProbabilityTransitionSeconds, 20.0f);
	SanitizeFloat(Latitude, 48.8566f);
	SanitizeFloat(Longitude, 2.3522f);
	SanitizeFloat(TimeZone, 1.0f);
	SanitizeFloat(BedInteractionBindingMaxDistance, 500.0f);

	SanitizeFloat(PlayerThermalEvaluationPeriodSeconds, 1.0f);
	SanitizeFloat(InteriorTemperatureCelsius, 20.0f);
	SanitizeFloat(MaxLocalHeatTemperatureDeltaCelsius, 25.0f);
	SanitizeFloat(ColdStressStartCelsius, 5.0f);
	SanitizeFloat(SevereColdCelsius, -5.0f);
	SanitizeFloat(HeatStressStartCelsius, 27.0f);
	SanitizeFloat(SevereHeatCelsius, 36.0f);
	SanitizeFloat(WetColdPenaltyCelsius, 6.0f);
	SanitizeFloat(WindColdPenaltyCelsius, 3.0f);
	SanitizeFloat(ThermalStressBuildSeconds, 180.0f);
	SanitizeFloat(ThermalStressRecoverySeconds, 90.0f);
	SanitizeFloat(ThermalWarningThreshold, 0.35f);
	SanitizeFloat(ThermalDebuffThreshold, 0.70f);
	SanitizeFloat(ThermalDebuffRecoveryThreshold, 0.50f);

	InitialYear = FMath::Max(1, InitialYear);
	InitialMonth = FMath::Clamp(InitialMonth, 1, 12);
	DefaultRandomTownDaysWithoutEvents = FMath::Max(0, DefaultRandomTownDaysWithoutEvents);
	WeatherProbabilityTransitionSeconds = FMath::Max(0.0f, WeatherProbabilityTransitionSeconds);
	Latitude = FMath::Clamp(Latitude, -90.0f, 90.0f);
	Longitude = FMath::Clamp(Longitude, -180.0f, 180.0f);
	TimeZone = FMath::Clamp(TimeZone, -12.0f, 14.0f);
	BedInteractionBindingMaxDistance = FMath::Max(0.0f, BedInteractionBindingMaxDistance);

	PlayerThermalEvaluationPeriodSeconds = FMath::Max(0.1f, PlayerThermalEvaluationPeriodSeconds);
	MaxLocalHeatTemperatureDeltaCelsius = FMath::Max(0.0f, MaxLocalHeatTemperatureDeltaCelsius);
	WetColdPenaltyCelsius = FMath::Max(0.0f, WetColdPenaltyCelsius);
	WindColdPenaltyCelsius = FMath::Max(0.0f, WindColdPenaltyCelsius);
	ThermalStressBuildSeconds = FMath::Max(1.0f, ThermalStressBuildSeconds);
	ThermalStressRecoverySeconds = FMath::Max(1.0f, ThermalStressRecoverySeconds);

	constexpr float MinTemperatureGapCelsius = 0.5f;
	if (ColdStressStartCelsius <= SevereColdCelsius) ColdStressStartCelsius = SevereColdCelsius + MinTemperatureGapCelsius;
	if (HeatStressStartCelsius <= ColdStressStartCelsius) HeatStressStartCelsius = ColdStressStartCelsius + MinTemperatureGapCelsius;
	if (SevereHeatCelsius <= HeatStressStartCelsius) SevereHeatCelsius = HeatStressStartCelsius + MinTemperatureGapCelsius;

	ThermalWarningThreshold = FMath::Clamp(ThermalWarningThreshold, 0.0f, 0.99f);
	ThermalDebuffThreshold = FMath::Clamp(ThermalDebuffThreshold, ThermalWarningThreshold, 1.0f);
	ThermalDebuffRecoveryThreshold = FMath::Clamp(ThermalDebuffRecoveryThreshold, 0.0f, ThermalDebuffThreshold);
}

const UUDSC_CalendarConfigAsset* FUDSC_FeatureConfig::LoadCalendarConfigAsset() const
{
	if (CalendarConfig.IsNull()) return nullptr;
	return CalendarConfig.LoadSynchronous();
}

const UUDSC_ClimateProfileAsset* FUDSC_FeatureConfig::LoadClimateProfileAsset() const
{
	if (ClimateProfile.IsNull()) return nullptr;
	return ClimateProfile.LoadSynchronous();
}

const UUDSC_SkyWeatherProfile* FUDSC_FeatureConfig::LoadDefaultSkyWeatherProfile() const
{
	if (DefaultSkyWeatherProfile.IsNull()) return nullptr;
	return DefaultSkyWeatherProfile.LoadSynchronous();
}

void UUDSC_ConfigDataAsset::PostLoad()
{
	Super::PostLoad();
	Config.ValidateAndClamp();
}

#if WITH_EDITOR
void UUDSC_ConfigDataAsset::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	Config.ValidateAndClamp();
}
#endif

UUDSC_ConfigDataAsset* UUDSC_ConfigDataAsset::MakeRealisticPreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UUDSC_ConfigDataAsset* Asset = NewObject<UUDSC_ConfigDataAsset>(ResolvedOuter);
	Asset->PresetDisplayName = NSLOCTEXT("UDSCConfig", "PresetRealistic", "写实生存天气");
	Asset->Config = FUDSC_FeatureConfig();
	Asset->Config.ValidateAndClamp();
	return Asset;
}

UUDSC_ConfigDataAsset* UUDSC_ConfigDataAsset::MakeCreativeSandboxPreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UUDSC_ConfigDataAsset* Asset = NewObject<UUDSC_ConfigDataAsset>(ResolvedOuter);
	Asset->PresetDisplayName = NSLOCTEXT("UDSCConfig", "PresetCreativeSandbox", "创造沙盒天气");
	Asset->Config = FUDSC_FeatureConfig();
	Asset->Config.bEnablePlayerThermalSystem = false;
	Asset->Config.ValidateAndClamp();
	return Asset;
}

UUDSC_ConfigDataAsset* UUDSC_ConfigDataAsset::MakeMinimalPerformancePreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UUDSC_ConfigDataAsset* Asset = NewObject<UUDSC_ConfigDataAsset>(ResolvedOuter);
	Asset->PresetDisplayName = NSLOCTEXT("UDSCConfig", "PresetMinimalPerformance", "极简性能天气");
	Asset->Config = FUDSC_FeatureConfig();
	Asset->Config.bEnablePlayerThermalSystem = false;
	Asset->Config.bAutoSpawnUDSActors = false;
	Asset->Config.ValidateAndClamp();
	return Asset;
}
