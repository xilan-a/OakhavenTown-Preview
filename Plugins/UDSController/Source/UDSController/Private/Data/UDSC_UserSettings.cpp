// Copyright @Cooker Dev

#include "Data/UDSC_UserSettings.h"
#include "CoreGlobals.h"

UUDSC_UserSettings::UUDSC_UserSettings()
{
	ValidateAndClampSettings();
}

const UUDSC_UserSettings* UUDSC_UserSettings::Get()
{
	return GetDefault<UUDSC_UserSettings>();
}

void UUDSC_UserSettings::PostInitProperties()
{
	Super::PostInitProperties();
	ValidateAndClampSettings();
}

#if WITH_EDITOR
void UUDSC_UserSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	ValidateAndClampSettings();
}
#endif

void UUDSC_UserSettings::ValidateAndClampSettings()
{
	auto SanitizeClamp = [](float& Value, float DefaultValue, float MinVal, float MaxVal)
	{
		if (!FMath::IsFinite(Value)) Value = DefaultValue;
		Value = FMath::Clamp(Value, MinVal, MaxVal);
	};

	SanitizeClamp(ParticleDensityScale, 1.0f, 0.0f, 1.0f);
	SanitizeClamp(VolumetricFogIntensity, 1.0f, 0.0f, 2.0f);
	SanitizeClamp(CloudSpeedScale, 1.0f, 0.0f, 5.0f);
	SanitizeClamp(ScreenShakeScale, 1.0f, 0.0f, 2.0f);
	SanitizeClamp(MaterialWetnessIntensity, 1.0f, 0.0f, 2.0f);
	CollisionQuality = FMath::Clamp(CollisionQuality, 0, 2);

	SanitizeClamp(MaxThermalScreenFrostContribution, 0.35f, 0.0f, 1.0f);
	SanitizeClamp(MaxThermalHeatDistortionContribution, 0.12f, 0.0f, 1.0f);
}

void UUDSC_UserSettings::SaveUserSettings()
{
	ValidateAndClampSettings();
	SaveConfig(CPF_Config, *GGameUserSettingsIni);
}

float UUDSC_UserSettings::GetEffectiveLightningFlashScale(float BaseIntensity) const
{
	if (!FMath::IsFinite(BaseIntensity)) return 0.0f;
	const float SafeBase = FMath::Max(0.0f, BaseIntensity);
	if (bReduceLightningFlashes) return FMath::Min(SafeBase * 0.10f, 0.10f);
	return SafeBase;
}

namespace
{
	struct FQualityValues
	{
		float ParticleDensity;
		bool bVolumetricFog;
		float FogIntensity;
		int32 CollisionQuality;
		bool bMaterialEffects;
	};

	// 顺序与 EUDSC_WeatherQualityPreset 的 Low / Medium / High / Epic 一致。
	constexpr FQualityValues GQualityPresets[] =
	{
		{ 0.35f, false, 0.6f, 0, true },
		{ 0.65f, true,  0.8f, 1, true },
		{ 1.00f, true,  1.0f, 2, true },
		{ 1.00f, true,  1.3f, 2, true },
	};
}

void UUDSC_UserSettings::ApplyQualityPreset(EUDSC_WeatherQualityPreset Preset)
{
	const int32 Index = static_cast<int32>(Preset);
	if (Index < 0 || Index >= static_cast<int32>(UE_ARRAY_COUNT(GQualityPresets))) return;

	const FQualityValues& Values = GQualityPresets[Index];
	ParticleDensityScale = Values.ParticleDensity;
	bEnableVolumetricFog = Values.bVolumetricFog;
	VolumetricFogIntensity = Values.FogIntensity;
	CollisionQuality = Values.CollisionQuality;
	bEnableMaterialWeatherEffects = Values.bMaterialEffects;
	ValidateAndClampSettings();
}

EUDSC_WeatherQualityPreset UUDSC_UserSettings::DetectPresetFromValues(float InParticleDensity, bool bInVolumetricFog, float InFogIntensity, int32 InCollisionQuality, bool bInMaterialEffects)
{
	for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(GQualityPresets)); ++Index)
	{
		const FQualityValues& Values = GQualityPresets[Index];
		// 体积雾关闭时，浓度不影响画面，不参与比较。
		const bool bFogMatches = Values.bVolumetricFog == bInVolumetricFog && (!bInVolumetricFog || FMath::IsNearlyEqual(Values.FogIntensity, InFogIntensity, 0.02f));
		const bool bMatchesPreset = FMath::IsNearlyEqual(Values.ParticleDensity, InParticleDensity, 0.02f) && bFogMatches && Values.CollisionQuality == InCollisionQuality && Values.bMaterialEffects == bInMaterialEffects;
		if (bMatchesPreset) return static_cast<EUDSC_WeatherQualityPreset>(Index);
	}
	return EUDSC_WeatherQualityPreset::Custom;
}

EUDSC_WeatherQualityPreset UUDSC_UserSettings::DetectCurrentPreset() const
{
	return DetectPresetFromValues(ParticleDensityScale, bEnableVolumetricFog, VolumetricFogIntensity, CollisionQuality, bEnableMaterialWeatherEffects);
}

FText UUDSC_UserSettings::GetQualityPresetSummary(EUDSC_WeatherQualityPreset Preset)
{
	switch (Preset)
	{
	case EUDSC_WeatherQualityPreset::Low:    return NSLOCTEXT("UDSCSettings", "PresetLow", "低：关闭体积雾，粒子 35%，不计算粒子碰撞，最省性能。");
	case EUDSC_WeatherQualityPreset::Medium: return NSLOCTEXT("UDSCSettings", "PresetMedium", "中：体积雾开启（偏淡），粒子 65%，低质量粒子碰撞。");
	case EUDSC_WeatherQualityPreset::High:   return NSLOCTEXT("UDSCSettings", "PresetHigh", "高：体积雾开启，粒子 100%，高质量粒子碰撞。");
	case EUDSC_WeatherQualityPreset::Epic:   return NSLOCTEXT("UDSCSettings", "PresetEpic", "极致：体积雾加浓，粒子 100%，高质量粒子碰撞，画面效果最佳。");
	default:                                 return NSLOCTEXT("UDSCSettings", "PresetCustom", "自定义：你手动调整了高级设置。");
	}
}
