// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/UDSC_UserSettings.h"
#include "Settings/UDSC_ConfigDataAsset.h"
#include "Settings/UDSC_DeveloperSettings.h"
#include "Engine/World.h"
#include "UObject/Package.h"
#include <limits>

namespace UDSC_SettingsTestHelpers
{
	struct FScopedDeveloperOverrideReset
	{
		FScopedDeveloperOverrideReset()
		{
			UUDSC_DeveloperSettings::ClearRuntimeConfigOverride();
		}
		~FScopedDeveloperOverrideReset()
		{
			UUDSC_DeveloperSettings::ClearRuntimeConfigOverride();
		}
		FScopedDeveloperOverrideReset(const FScopedDeveloperOverrideReset&) = delete;
		FScopedDeveloperOverrideReset& operator=(const FScopedDeveloperOverrideReset&) = delete;
	};
}

// ------------------------------------------------------------------------------------------------
// Test 1: 画质预设：应用 -> 识别回来；手动改一项 -> 变成 Custom；不动无障碍和云速
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Settings_QualityPresetRoundTripTest,
	"UDSController.Settings.QualityPresetRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Settings_QualityPresetRoundTripTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_UserSettings* Settings = NewObject<UUDSC_UserSettings>(GetTransientPackage());
	TestNotNull(TEXT("Created transient settings"), Settings);
	if (!Settings) return false;

	// 无障碍、云速是“玩家偏好”，预设不应该改它们。
	Settings->bReduceLightningFlashes = true;
	Settings->ScreenShakeScale = 0.4f;
	Settings->CloudSpeedScale = 1.7f;
	Settings->bEnableTemperatureVisualEffects = false;

	const EUDSC_WeatherQualityPreset Presets[] = { EUDSC_WeatherQualityPreset::Low, EUDSC_WeatherQualityPreset::Medium, EUDSC_WeatherQualityPreset::High, EUDSC_WeatherQualityPreset::Epic };
	for (const EUDSC_WeatherQualityPreset Preset : Presets)
	{
		Settings->ApplyQualityPreset(Preset);
		TestEqual(*FString::Printf(TEXT("Preset %d is detected back after applying"), static_cast<int32>(Preset)), Settings->DetectCurrentPreset(), Preset);
		TestTrue(TEXT("Photosensitive protection untouched by presets"), Settings->bReduceLightningFlashes);
		TestNearlyEqual(TEXT("Screen shake untouched by presets"), Settings->ScreenShakeScale, 0.4f);
		TestNearlyEqual(TEXT("Cloud speed scale untouched by presets"), Settings->CloudSpeedScale, 1.7f);
		TestFalse(TEXT("Temperature visual toggle untouched by presets"), Settings->bEnableTemperatureVisualEffects);
	}

	// 预设之间必须互相区分
	Settings->ApplyQualityPreset(EUDSC_WeatherQualityPreset::Low);
	TestFalse(TEXT("Low disables volumetric fog"), Settings->bEnableVolumetricFog);
	TestEqual(TEXT("Low turns particle collision off"), Settings->CollisionQuality, 0);
	Settings->ApplyQualityPreset(EUDSC_WeatherQualityPreset::High);
	TestTrue(TEXT("High enables volumetric fog"), Settings->bEnableVolumetricFog);
	TestEqual(TEXT("High uses high-quality particle collision"), Settings->CollisionQuality, 2);
	TestNearlyEqual(TEXT("High uses full particle density"), Settings->ParticleDensityScale, 1.0f);

	// 手动改一项后变成 Custom
	Settings->ParticleDensityScale = 0.5f;
	TestEqual(TEXT("Tweaking one value switches to Custom"), Settings->DetectCurrentPreset(), EUDSC_WeatherQualityPreset::Custom);

	// 体积雾关闭时，浓度不参与比较（Low 预设的浓度被改了仍然是 Low）
	Settings->ApplyQualityPreset(EUDSC_WeatherQualityPreset::Low);
	Settings->VolumetricFogIntensity = 1.9f;
	TestEqual(TEXT("Fog intensity is ignored while fog is off"), Settings->DetectCurrentPreset(), EUDSC_WeatherQualityPreset::Low);

	// 用 Custom 应用预设不做任何事
	Settings->ParticleDensityScale = 0.5f;
	Settings->ApplyQualityPreset(EUDSC_WeatherQualityPreset::Custom);
	TestNearlyEqual(TEXT("Applying Custom changes nothing"), Settings->ParticleDensityScale, 0.5f);

	// 每个预设都有一句非空说明，且互不相同
	TSet<FString> Summaries;
	for (const EUDSC_WeatherQualityPreset Preset : { EUDSC_WeatherQualityPreset::Low, EUDSC_WeatherQualityPreset::Medium, EUDSC_WeatherQualityPreset::High, EUDSC_WeatherQualityPreset::Epic, EUDSC_WeatherQualityPreset::Custom })
	{
		const FString Summary = UUDSC_UserSettings::GetQualityPresetSummary(Preset).ToString();
		TestFalse(TEXT("Preset summary is not empty"), Summary.IsEmpty());
		Summaries.Add(Summary);
	}
	TestEqual(TEXT("All preset summaries are distinct"), Summaries.Num(), 5);
	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 2: [CRIT-05], [CRIT-06], [MAJ-20], [MAJ-23], [MAJ-53] Config Separation, Presets, Overrides & NaN Clamping
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Settings_DeveloperSettingsAndThermalValidationTest,
	"UDSController.Settings.DeveloperSettingsAndThermalValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Settings_DeveloperSettingsAndThermalValidationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UDSC_SettingsTestHelpers::FScopedDeveloperOverrideReset OverrideGuard;

	// 1. [CRIT-05] UUDSC_UserSettings uses Config=GameUserSettings (never Game.ini)
	TestEqual(TEXT("[CRIT-05] UUDSC_UserSettings ConfigName is GameUserSettings"),
		UUDSC_UserSettings::StaticClass()->ClassConfigName, FName(TEXT("GameUserSettings")));
	TestFalse(TEXT("[CRIT-05] UUDSC_UserSettings is not DefaultConfig"),
		UUDSC_UserSettings::StaticClass()->HasAnyClassFlags(CLASS_DefaultConfig));

	// 2. [MAJ-23] UUDSC_UserSettings NaN / non-finite sanitization
	{
		UUDSC_UserSettings* Settings = NewObject<UUDSC_UserSettings>(GetTransientPackage());
		TestNotNull(TEXT("Created transient settings"), Settings);
		if (!Settings) return false;

		const float NaNVal = std::numeric_limits<float>::quiet_NaN();
		const float InfVal = std::numeric_limits<float>::infinity();
		Settings->ParticleDensityScale = NaNVal;
		Settings->VolumetricFogIntensity = InfVal;
		Settings->CloudSpeedScale = -InfVal;
		Settings->ScreenShakeScale = NaNVal;
		Settings->MaterialWetnessIntensity = NaNVal;
		Settings->MaxThermalScreenFrostContribution = NaNVal;
		Settings->MaxThermalHeatDistortionContribution = InfVal;
		Settings->ValidateAndClampSettings();

		TestTrue(TEXT("ParticleDensityScale sanitized to finite"), FMath::IsFinite(Settings->ParticleDensityScale));
		TestTrue(TEXT("VolumetricFogIntensity sanitized to finite"), FMath::IsFinite(Settings->VolumetricFogIntensity));
		TestTrue(TEXT("CloudSpeedScale sanitized to finite"), FMath::IsFinite(Settings->CloudSpeedScale));
		TestTrue(TEXT("ScreenShakeScale sanitized to finite"), FMath::IsFinite(Settings->ScreenShakeScale));
		TestTrue(TEXT("MaterialWetnessIntensity sanitized to finite"), FMath::IsFinite(Settings->MaterialWetnessIntensity));
		TestTrue(TEXT("MaxThermalScreenFrostContribution sanitized to finite"), FMath::IsFinite(Settings->MaxThermalScreenFrostContribution));
		TestTrue(TEXT("MaxThermalHeatDistortionContribution sanitized to finite"), FMath::IsFinite(Settings->MaxThermalHeatDistortionContribution));
		TestTrue(TEXT("GetEffectiveLightningFlashScale rejects NaN cleanly"), FMath::IsFinite(Settings->GetEffectiveLightningFlashScale(NaNVal)));
		TestTrue(TEXT("GetEffectiveLightningFlashScale clamps negative base to >= 0"), Settings->GetEffectiveLightningFlashScale(-5.0f) >= 0.0f);
	}

	// 3. [MAJ-53] Neutral plugin defaults in FUDSC_FeatureConfig & [MAJ-23] monotonic thermal thresholds
	{
		FUDSC_FeatureConfig DefaultCfg;
		TestEqual(TEXT("[MAJ-53] Neutral default UDSActorTag"), DefaultCfg.UDSActorTag, FName(TEXT("UDSC.Sky")));
		TestEqual(TEXT("[MAJ-53] Neutral default UDWActorTag"), DefaultCfg.UDWActorTag, FName(TEXT("UDSC.Weather")));
		TestEqual(TEXT("[MAJ-53] Neutral default UDSConflictKeepActorTag"), DefaultCfg.UDSConflictKeepActorTag, FName(TEXT("UDSC.KeepEnvironment")));
		TestTrue(TEXT("[MAJ-53] Neutral default WeatherProbabilityJsonPath is empty"), DefaultCfg.WeatherProbabilityJsonPath.IsEmpty());

		// Inverted & NaN thermal thresholds must be sanitized into strictly monotonic order
		FUDSC_FeatureConfig BadThermal;
		BadThermal.SevereColdCelsius = 30.0f;
		BadThermal.ColdStressStartCelsius = 10.0f;
		BadThermal.HeatStressStartCelsius = 5.0f;
		BadThermal.SevereHeatCelsius = -10.0f;
		BadThermal.ThermalWarningThreshold = 0.9f;
		BadThermal.ThermalDebuffThreshold = 0.2f;
		BadThermal.ThermalDebuffRecoveryThreshold = 0.95f;
		BadThermal.PlayerThermalEvaluationPeriodSeconds = std::numeric_limits<float>::quiet_NaN();
		BadThermal.ValidateAndClamp();

		TestTrue(TEXT("SevereCold < ColdStressStart"), BadThermal.SevereColdCelsius < BadThermal.ColdStressStartCelsius);
		TestTrue(TEXT("ColdStressStart < HeatStressStart"), BadThermal.ColdStressStartCelsius < BadThermal.HeatStressStartCelsius);
		TestTrue(TEXT("HeatStressStart < SevereHeat"), BadThermal.HeatStressStartCelsius < BadThermal.SevereHeatCelsius);
		TestTrue(TEXT("ThermalWarningThreshold <= ThermalDebuffThreshold"), BadThermal.ThermalWarningThreshold <= BadThermal.ThermalDebuffThreshold);
		TestTrue(TEXT("ThermalDebuffRecoveryThreshold <= ThermalDebuffThreshold"), BadThermal.ThermalDebuffRecoveryThreshold <= BadThermal.ThermalDebuffThreshold);
		TestTrue(TEXT("PlayerThermalEvaluationPeriodSeconds finite >= 0.1"), FMath::IsFinite(BadThermal.PlayerThermalEvaluationPeriodSeconds) && BadThermal.PlayerThermalEvaluationPeriodSeconds >= 0.1f);
	}

	// 4. UUDSC_ConfigDataAsset preset factories & UUDSC_DeveloperSettings global + world-scoped overrides ([MAJ-20])
	{
		UUDSC_ConfigDataAsset* Realistic = UUDSC_ConfigDataAsset::MakeRealisticPreset(GetTransientPackage());
		UUDSC_ConfigDataAsset* Sandbox = UUDSC_ConfigDataAsset::MakeCreativeSandboxPreset(GetTransientPackage());
		UUDSC_ConfigDataAsset* Minimal = UUDSC_ConfigDataAsset::MakeMinimalPerformancePreset(GetTransientPackage());
		TestNotNull(TEXT("MakeRealisticPreset created"), Realistic);
		TestNotNull(TEXT("MakeCreativeSandboxPreset created"), Sandbox);
		TestNotNull(TEXT("MakeMinimalPerformancePreset created"), Minimal);
		if (!Realistic || !Sandbox || !Minimal) return false;

		TestTrue(TEXT("Realistic enables thermal system"), Realistic->Config.bEnablePlayerThermalSystem);
		TestFalse(TEXT("CreativeSandbox disables thermal system"), Sandbox->Config.bEnablePlayerThermalSystem);
		TestFalse(TEXT("MinimalPerformance disables thermal system"), Minimal->Config.bEnablePlayerThermalSystem);

		UUDSC_DeveloperSettings::SetRuntimeConfigOverride(Sandbox);
		TestFalse(TEXT("Global runtime override switches bEnablePlayerThermalSystem to false"),
			UUDSC_DeveloperSettings::GetActiveConfig().bEnablePlayerThermalSystem);

		// World-scoped isolation between two test worlds (multi-PIE safety)
		UWorld* WorldA = UWorld::CreateWorld(EWorldType::Game, false);
		UWorld* WorldB = UWorld::CreateWorld(EWorldType::Game, false);
		if (WorldA && WorldB)
		{
			UUDSC_DeveloperSettings::SetWorldRuntimeConfigOverride(WorldA, Realistic);
			UUDSC_DeveloperSettings::SetWorldRuntimeConfigOverride(WorldB, Minimal);

			TestTrue(TEXT("WorldA sees Realistic thermal=true"),
				UUDSC_DeveloperSettings::GetActiveConfigForWorld(WorldA).bEnablePlayerThermalSystem);
			TestFalse(TEXT("WorldB sees Minimal thermal=false"),
				UUDSC_DeveloperSettings::GetActiveConfigForWorld(WorldB).bEnablePlayerThermalSystem);

			UUDSC_DeveloperSettings::ClearWorldRuntimeConfigOverride(WorldA);
			UUDSC_DeveloperSettings::ClearWorldRuntimeConfigOverride(WorldB);
		}
		if (WorldA) WorldA->DestroyWorld(false);
		if (WorldB) WorldB->DestroyWorld(false);

		UUDSC_DeveloperSettings::ClearRuntimeConfigOverride();
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
