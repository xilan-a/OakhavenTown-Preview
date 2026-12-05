// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Data/UDSC_SkyWeatherProfile.h"
#include "Data/UDSC_UserSettings.h"
#include "Solvers/UDSC_ReflectionCache.h"
#include "Components/UDSC_WeatherSensorComponent.h"
#include "Engine/World.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "UObject/Package.h"

namespace UDSC_AutomationTestHelpers
{
	struct FTestWorldScope
	{
		UWorld* World = nullptr;
		explicit FTestWorldScope(UWorld* InWorld) : World(InWorld) {}
		~FTestWorldScope() { if (World) World->DestroyWorld(false); }
		FTestWorldScope(const FTestWorldScope&) = delete;
		FTestWorldScope& operator=(const FTestWorldScope&) = delete;
	};

	struct FScopedUserSettingsRestore
	{
		float ParticleDensityScale = 1.0f;
		bool bEnableVolumetricFog = true;
		float VolumetricFogIntensity = 1.0f;
		float CloudSpeedScale = 1.0f;
		bool bReduceLightningFlashes = false;
		float ScreenShakeScale = 1.0f;
		bool bEnableMaterialWeatherEffects = true;
		float MaterialWetnessIntensity = 1.0f;
		bool bEnableTemperatureVisualEffects = true;
		int32 CollisionQuality = 2;
		float MaxThermalScreenFrostContribution = 0.35f;
		float MaxThermalHeatDistortionContribution = 0.12f;
		bool bCaptured = false;

		FScopedUserSettingsRestore()
		{
			if (const UUDSC_UserSettings* S = GetDefault<UUDSC_UserSettings>())
			{
				ParticleDensityScale = S->ParticleDensityScale;
				bEnableVolumetricFog = S->bEnableVolumetricFog;
				VolumetricFogIntensity = S->VolumetricFogIntensity;
				CloudSpeedScale = S->CloudSpeedScale;
				bReduceLightningFlashes = S->bReduceLightningFlashes;
				ScreenShakeScale = S->ScreenShakeScale;
				bEnableMaterialWeatherEffects = S->bEnableMaterialWeatherEffects;
				MaterialWetnessIntensity = S->MaterialWetnessIntensity;
				bEnableTemperatureVisualEffects = S->bEnableTemperatureVisualEffects;
				CollisionQuality = S->CollisionQuality;
				MaxThermalScreenFrostContribution = S->MaxThermalScreenFrostContribution;
				MaxThermalHeatDistortionContribution = S->MaxThermalHeatDistortionContribution;
				bCaptured = true;
			}
		}

		~FScopedUserSettingsRestore()
		{
			if (!bCaptured) return;
			if (UUDSC_UserSettings* S = GetMutableDefault<UUDSC_UserSettings>())
			{
				S->ParticleDensityScale = ParticleDensityScale;
				S->bEnableVolumetricFog = bEnableVolumetricFog;
				S->VolumetricFogIntensity = VolumetricFogIntensity;
				S->CloudSpeedScale = CloudSpeedScale;
				S->bReduceLightningFlashes = bReduceLightningFlashes;
				S->ScreenShakeScale = ScreenShakeScale;
				S->bEnableMaterialWeatherEffects = bEnableMaterialWeatherEffects;
				S->MaterialWetnessIntensity = MaterialWetnessIntensity;
				S->bEnableTemperatureVisualEffects = bEnableTemperatureVisualEffects;
				S->CollisionQuality = CollisionQuality;
				S->MaxThermalScreenFrostContribution = MaxThermalScreenFrostContribution;
				S->MaxThermalHeatDistortionContribution = MaxThermalHeatDistortionContribution;
			}
		}

		FScopedUserSettingsRestore(const FScopedUserSettingsRestore&) = delete;
		FScopedUserSettingsRestore& operator=(const FScopedUserSettingsRestore&) = delete;
	};

	static UWorld* CreateTestWorld()
	{
		return UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false);
	}
}

// ================================================================================================
// Control Subsystem Tests (UDSController.Control.*)
// ================================================================================================

// ------------------------------------------------------------------------------------------------
// Test 1: Control Subsystem Lifecycle, Static Accessor, and Actor Discovery
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ControlSubsystem_LifecycleAndDiscoveryTest,
	"UDSController.Control.LifecycleAndDiscovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ControlSubsystem_LifecycleAndDiscoveryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_AutomationTestHelpers::CreateTestWorld();
	UDSC_AutomationTestHelpers::FTestWorldScope WorldScope(World);
	TestNotNull(TEXT("Created test game world"), World);
	if (!World) return false;

	UUDSC_ControlSubsystem* Subsystem = World->GetSubsystem<UUDSC_ControlSubsystem>();
	TestNotNull(TEXT("UUDSC_ControlSubsystem auto-initialized on World"), Subsystem);
	if (!Subsystem) return false;

	// 1. Static Accessor Verification
	UUDSC_ControlSubsystem* RetrievedSubsystem = UUDSC_ControlSubsystem::Get(World);
	TestEqual(TEXT("UUDSC_ControlSubsystem::Get matches world subsystem instance"), RetrievedSubsystem, Subsystem);

	// 2. Default state: actors are null when world is empty
	TestNull(TEXT("SkyActor is null in fresh empty world"), Subsystem->GetSkyActor());
	TestNull(TEXT("WeatherActor is null in fresh empty world"), Subsystem->GetWeatherActor());

	// 3. Mock actor discovery
	FActorSpawnParameters SpawnParams;
	AActor* MockSkyActor = World->SpawnActor<AActor>(SpawnParams);
	TestNotNull(TEXT("Spawned mock sky actor"), MockSkyActor);
	if (MockSkyActor)
	{
		MockSkyActor->Tags.Add(FName(TEXT("Ultra_Dynamic_Sky")));
		Subsystem->RescanEnvironmentActors();
		TestEqual(TEXT("Subsystem discovered tagged SkyActor"), Subsystem->GetSkyActor(), MockSkyActor);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 2: Conflicting Environment Lighting Disabling
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ControlSubsystem_ConflictingLightsDisablingTest,
	"UDSController.Control.ConflictingLightsDisabling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ControlSubsystem_ConflictingLightsDisablingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_AutomationTestHelpers::CreateTestWorld();
	UDSC_AutomationTestHelpers::FTestWorldScope WorldScope(World);
	TestNotNull(TEXT("Created test game world"), World);
	if (!World) return false;

	UUDSC_ControlSubsystem* Subsystem = World->GetSubsystem<UUDSC_ControlSubsystem>();
	TestNotNull(TEXT("UUDSC_ControlSubsystem valid"), Subsystem);
	if (!Subsystem) return false;

	// 1. Spawn a standard directional light (should be disabled)
	ADirectionalLight* StandardLight = World->SpawnActor<ADirectionalLight>();
	TestNotNull(TEXT("Spawned standard directional light"), StandardLight);
	if (StandardLight && StandardLight->GetComponent()) StandardLight->GetComponent()->SetVisibility(true);

	// 2. Spawn an exempt directional light tagged UDSC_Sun (should NOT be disabled; also acts as sky light capability provider)
	ADirectionalLight* ExemptLight = World->SpawnActor<ADirectionalLight>();
	TestNotNull(TEXT("Spawned exempt directional light"), ExemptLight);
	if (ExemptLight)
	{
		ExemptLight->Tags.Add(FName(TEXT("UDSC_Sun")));
		if (ExemptLight->GetComponent()) ExemptLight->GetComponent()->SetVisibility(true);
	}

	// 3. Spawn an exponential height fog actor (should be disabled)
	AExponentialHeightFog* FogActor = World->SpawnActor<AExponentialHeightFog>();
	TestNotNull(TEXT("Spawned exponential height fog"), FogActor);
	if (FogActor && FogActor->GetComponent()) FogActor->GetComponent()->SetVisibility(true);

	// 4. Execute conflicting lighting scan
	Subsystem->DisableConflictingEnvironmentActors(ExemptLight);

	// 5. Verify results
	if (StandardLight && StandardLight->GetComponent())
	{
		TestFalse(TEXT("Standard directional light was hidden/disabled"), StandardLight->GetComponent()->IsVisible());
	}
	if (ExemptLight && ExemptLight->GetComponent())
	{
		TestTrue(TEXT("Exempt directional light remains enabled/visible"), ExemptLight->GetComponent()->IsVisible());
	}
	if (FogActor && FogActor->GetComponent())
	{
		TestFalse(TEXT("Exponential height fog was hidden/disabled"), FogActor->GetComponent()->IsVisible());
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 3: Secondary Profile Application & Values Retention
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ControlSubsystem_ProfileApplicationTest,
	"UDSController.Control.ProfileApplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ControlSubsystem_ProfileApplicationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_AutomationTestHelpers::CreateTestWorld();
	UDSC_AutomationTestHelpers::FTestWorldScope WorldScope(World);
	TestNotNull(TEXT("Created test game world"), World);
	if (!World) return false;

	UUDSC_ControlSubsystem* Subsystem = World->GetSubsystem<UUDSC_ControlSubsystem>();
	TestNotNull(TEXT("UUDSC_ControlSubsystem valid"), Subsystem);
	if (!Subsystem) return false;

	// 1. Create and configure UUDSC_SkyWeatherProfile
	UUDSC_SkyWeatherProfile* TestProfile = NewObject<UUDSC_SkyWeatherProfile>(GetTransientPackage());
	TestNotNull(TEXT("Created transient UUDSC_SkyWeatherProfile"), TestProfile);
	if (!TestProfile) return false;

	TestProfile->Clouds.CloudSpeed = 2.5f;
	TestProfile->Clouds.LayerHeightScale = 1.5f;
	TestProfile->Celestial.MoonScale = 1.8f;
	TestProfile->Celestial.AuroraIntensity = 0.75f;
	TestProfile->AtmosphereAndFog.VolumetricFogDistance = 15000.0f;
	TestProfile->SurfaceAndWind.WindIntensity = 6.0f;
	TestProfile->SurfaceAndWind.WindDirectionDegrees = 270.0f;

	// 2. Apply profile
	Subsystem->ApplySkyWeatherProfile(TestProfile, 0.0f);

	// 3. Verify active profile retention
	TestEqual(TEXT("Subsystem holds applied profile"), Subsystem->GetActiveProfile(), static_cast<const UUDSC_SkyWeatherProfile*>(TestProfile));
	TestEqual(TEXT("Applied cloud speed is 2.5"), Subsystem->GetActiveProfile()->Clouds.CloudSpeed, 2.5f);
	TestEqual(TEXT("Applied wind intensity is 6.0"), Subsystem->GetActiveProfile()->SurfaceAndWind.WindIntensity, 6.0f);
	TestEqual(TEXT("Applied aurora intensity is 0.75"), Subsystem->GetActiveProfile()->Celestial.AuroraIntensity, 0.75f);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 4: User Settings Clamping and Photosensitive Accessibility (RAII CDO restore)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ControlSubsystem_UserSettingsClampingAndAccessibilityTest,
	"UDSController.Control.UserSettingsClampingAndAccessibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ControlSubsystem_UserSettingsClampingAndAccessibilityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UDSC_AutomationTestHelpers::FScopedUserSettingsRestore SettingsGuard;

	UUDSC_UserSettings* UserSettings = GetMutableDefault<UUDSC_UserSettings>();
	TestNotNull(TEXT("Retrieved mutable UUDSC_UserSettings CDO"), UserSettings);
	if (!UserSettings) return false;

	// 1. Clamping verification on ParticleDensityScale [0.0, 1.0]
	UserSettings->ParticleDensityScale = -0.5f;
	UserSettings->ValidateAndClampSettings();
	TestEqual(TEXT("Negative particle density clamped to 0.0"), UserSettings->ParticleDensityScale, 0.0f);

	UserSettings->ParticleDensityScale = 2.5f;
	UserSettings->ValidateAndClampSettings();
	TestEqual(TEXT("Excessive particle density clamped to 1.0"), UserSettings->ParticleDensityScale, 1.0f);

	// 2. Clamping verification on ScreenShakeScale [0.0, 2.0]
	UserSettings->ScreenShakeScale = 5.0f;
	UserSettings->ValidateAndClampSettings();
	TestEqual(TEXT("Excessive screen shake clamped to 2.0"), UserSettings->ScreenShakeScale, 2.0f);

	// 3. Photosensitive Accessibility Check: bReduceLightningFlashes
	UserSettings->bReduceLightningFlashes = true;
	const float BaseFlashIntensity = 1.0f;
	const float ScaledFlashIntensity = UserSettings->GetEffectiveLightningFlashScale(BaseFlashIntensity);
	TestTrue(TEXT("Photosensitive mode dampens lightning flash intensity by at least 90%"), ScaledFlashIntensity <= 0.10f);

	UserSettings->bReduceLightningFlashes = false;
	const float FullFlashIntensity = UserSettings->GetEffectiveLightningFlashScale(BaseFlashIntensity);
	TestEqual(TEXT("Normal mode preserves full lightning flash intensity"), FullFlashIntensity, BaseFlashIntensity);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 5: Directional Light Sun Rotation Calculation from TimeOfDay
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ControlSubsystem_DirectionalLightSunSyncTest,
	"UDSController.Control.DirectionalLightSunSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ControlSubsystem_DirectionalLightSunSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Solar Noon (12:00 = 1200.0f): Sun altitude should be high (positive pitch)
	const FRotator NoonRotation = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(1200.0f, 48.8566f, 2.3522f);
	TestTrue(TEXT("Solar noon sun pitch is positive and high (zenith angle)"), NoonRotation.Pitch > 40.0f);

	// 2. Solar Midnight (00:00 = 0.0f): Sun altitude should be below horizon (negative pitch)
	const FRotator MidnightRotation = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(0.0f, 48.8566f, 2.3522f);
	TestTrue(TEXT("Solar midnight sun pitch is negative (below horizon)"), MidnightRotation.Pitch < -30.0f);

	// 3. Sunrise (~06:00 = 600.0f): Sun pitch near horizon (-15 to +20 deg)
	const FRotator SunriseRotation = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(600.0f, 48.8566f, 2.3522f);
	TestTrue(TEXT("Sunrise pitch is within horizon transition window [-15, +20]"),
		SunriseRotation.Pitch >= -15.0f && SunriseRotation.Pitch <= 20.0f);

	// 4. Sunset (~18:00 = 1800.0f): Sun heading West
	const FRotator SunsetRotation = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(1800.0f, 48.8566f, 2.3522f);
	TestTrue(TEXT("Sunset pitch is within horizon transition window [-15, +20]"),
		SunsetRotation.Pitch >= -15.0f && SunsetRotation.Pitch <= 20.0f);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 6: Weather Transition Snapshot Equality and Resumable State
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ControlSubsystem_WeatherTransitionSnapshotTest,
	"UDSController.Control.WeatherTransitionSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ControlSubsystem_WeatherTransitionSnapshotTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	FUDSC_UDWWeatherStateSnapshot SnapshotA;
	SnapshotA.CloudCoverage = 0.75;
	SnapshotA.Rain = 0.50;
	SnapshotA.Snow = 0.0;
	SnapshotA.ThunderLightning = 0.25;
	SnapshotA.WindIntensity = 0.60;
	SnapshotA.Fog = 0.10;
	SnapshotA.Dust = 0.05;
	SnapshotA.MaterialWetness = 0.80;
	SnapshotA.MaterialSnowCoverage = 0.0;
	SnapshotA.MaterialDustCoverage = 0.10;

	FUDSC_UDWWeatherStateSnapshot SnapshotB = SnapshotA;
	TestTrue(TEXT("Snapshots with identical values are equal"), SnapshotA == SnapshotB);

	SnapshotB.Rain = 0.90;
	TestTrue(TEXT("Snapshots with differing values are not equal"), SnapshotA != SnapshotB);

	FUDSC_WeatherTransitionSaveState SaveState;
	SaveState.bTransitionActive = true;
	SaveState.bHasOldWeatherState = true;
	SaveState.TransitionDuration = 20.0;
	SaveState.TransitionTimer = 5.0;
	SaveState.OldWeatherState = SnapshotA;
	TestTrue(TEXT("SaveState with valid parameters is resumable"), SaveState.IsResumable());

	SaveState.TransitionTimer = 25.0; // timer exceeds duration
	TestFalse(TEXT("SaveState with expired timer is not resumable"), SaveState.IsResumable());

	return true;
}

// ================================================================================================
// Weather Sensor Component Tests (UDSController.Sensor.*)
// ================================================================================================

// ------------------------------------------------------------------------------------------------
// Test 7: Weather Sensor Component Initialization and Default Fallbacks
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Sensor_InitializationAndDefaultsTest,
	"UDSController.Sensor.InitializationAndDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Sensor_InitializationAndDefaultsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_WeatherSensorComponent* Sensor = NewObject<UUDSC_WeatherSensorComponent>(GetTransientPackage());
	TestNotNull(TEXT("Created transient UUDSC_WeatherSensorComponent"), Sensor);
	if (!Sensor) return false;

	// 1. Initial configuration checks
	TestTrue(TEXT("Default bAutoDiscoverSensorTarget is true"), Sensor->bAutoDiscoverSensorTarget);
	TestEqual(TEXT("Default SampleThrottleInterval is 0.10s"), Sensor->SampleThrottleInterval, 0.10f);

	// 2. Fallback sample defaults
	TestEqual(TEXT("Default fallback temperature is 20.0 C"), Sensor->FallbackSample.TemperatureCelsius, 20.0f);
	TestEqual(TEXT("Default fallback wetness is 0.0"), Sensor->FallbackSample.Wetness, 0.0f);
	TestEqual(TEXT("Default fallback rain hit is 0.0"), Sensor->FallbackSample.DirectRainHit, 0.0f);
	TestEqual(TEXT("Default fallback wind exposure is 0.0"), Sensor->FallbackSample.WindExposure, 0.0f);
	TestEqual(TEXT("Default fallback interior alpha is 0.0"), Sensor->FallbackSample.InteriorAlpha, 0.0f);
	TestFalse(TEXT("Default fallback bValid is false"), Sensor->FallbackSample.bValid);

	// 3. Initial last sample is invalid
	TestFalse(TEXT("Initial GetLastSample().bValid is false"), Sensor->GetLastSample().bValid);
	TestFalse(TEXT("HasValidSensorTarget is false before registration"), Sensor->HasValidSensorTarget());

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 8: Safe Fallback when UDS/UDW Target is Missing
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Sensor_SafeFallbackWhenTargetMissingTest,
	"UDSController.Sensor.SafeFallbackWhenTargetMissing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Sensor_SafeFallbackWhenTargetMissingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_AutomationTestHelpers::CreateTestWorld();
	UDSC_AutomationTestHelpers::FTestWorldScope WorldScope(World);
	TestNotNull(TEXT("Created test game world"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	AActor* DummyActor = World->SpawnActor<AActor>(SpawnParams);
	TestNotNull(TEXT("Spawned dummy actor"), DummyActor);
	if (!DummyActor) return false;

	UUDSC_WeatherSensorComponent* Sensor = NewObject<UUDSC_WeatherSensorComponent>(DummyActor);
	TestNotNull(TEXT("Created sensor component on actor"), Sensor);
	if (!Sensor) return false;

	DummyActor->AddInstanceComponent(Sensor);
	Sensor->RegisterComponent();

	// 1. Sample with no target present
	FUDSC_LocalWeatherSample OutSample;
	const bool bSampleResult = Sensor->SampleLocalWeather(OutSample);

	TestFalse(TEXT("SampleLocalWeather returns false when no sensor target exists"), bSampleResult);
	TestFalse(TEXT("OutSample.bValid is false"), OutSample.bValid);
	TestEqual(TEXT("OutSample.TemperatureCelsius equals fallback (20.0 C)"), OutSample.TemperatureCelsius, 20.0f);

	// 2. Modify fallback temperature and re-query
	Sensor->SetFallbackTemperature(-12.5f);
	Sensor->SampleLocalWeather(OutSample, /*bForceRefresh*/ true);

	TestEqual(TEXT("OutSample reflects updated fallback temperature (-12.5 C)"), OutSample.TemperatureCelsius, -12.5f);
	TestFalse(TEXT("bValid remains false"), OutSample.bValid);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 9: Mock Sampling and Property Query
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Sensor_MockSamplingAndPropertyQueryTest,
	"UDSController.Sensor.MockSamplingAndPropertyQuery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Sensor_MockSamplingAndPropertyQueryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_WeatherSensorComponent* Sensor = NewObject<UUDSC_WeatherSensorComponent>(GetTransientPackage());
	TestNotNull(TEXT("Created sensor component"), Sensor);
	if (!Sensor) return false;

	// 1. Configure mock sample
	FUDSC_LocalWeatherSample MockSample;
	MockSample.TemperatureCelsius = -5.5f;
	MockSample.Wetness = 0.85f;
	MockSample.DirectRainHit = 0.95f;
	MockSample.WindExposure = 0.65f;
	MockSample.InteriorAlpha = 0.15f;
	MockSample.bValid = true;

	Sensor->SetMockMode(true, MockSample);
	TestTrue(TEXT("HasValidSensorTarget is true in mock mode"), Sensor->HasValidSensorTarget());

	// 2. Perform sample query
	FUDSC_LocalWeatherSample GatheredSample;
	const bool bSampleSuccess = Sensor->SampleLocalWeather(GatheredSample);

	TestTrue(TEXT("SampleLocalWeather returned true"), bSampleSuccess);
	TestTrue(TEXT("GatheredSample.bValid is true"), GatheredSample.bValid);
	TestEqual(TEXT("TemperatureCelsius matches mock (-5.5 C)"), GatheredSample.TemperatureCelsius, -5.5f);
	TestEqual(TEXT("Wetness matches mock (0.85)"), GatheredSample.Wetness, 0.85f);
	TestEqual(TEXT("DirectRainHit matches mock (0.95)"), GatheredSample.DirectRainHit, 0.95f);
	TestEqual(TEXT("WindExposure matches mock (0.65)"), GatheredSample.WindExposure, 0.65f);
	TestEqual(TEXT("InteriorAlpha matches mock (0.15)"), GatheredSample.InteriorAlpha, 0.15f);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 10: Query Throttling and Cache Bypass
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Sensor_ThrottlingAndCacheBypassTest,
	"UDSController.Sensor.ThrottlingAndCacheBypass",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Sensor_ThrottlingAndCacheBypassTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_AutomationTestHelpers::CreateTestWorld();
	UDSC_AutomationTestHelpers::FTestWorldScope WorldScope(World);
	TestNotNull(TEXT("Created test game world"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	AActor* DummyActor = World->SpawnActor<AActor>(SpawnParams);
	TestNotNull(TEXT("Spawned dummy actor"), DummyActor);
	if (!DummyActor) return false;

	UUDSC_WeatherSensorComponent* Sensor = NewObject<UUDSC_WeatherSensorComponent>(DummyActor);
	TestNotNull(TEXT("Created sensor component"), Sensor);
	if (!Sensor) return false;
	DummyActor->AddInstanceComponent(Sensor);
	Sensor->RegisterComponent();

	// 1. Set throttle window to 1.0 second
	Sensor->SetSampleThrottleInterval(1.0f);

	// 2. Set initial mock sample (Temp = 10.0 C)
	FUDSC_LocalWeatherSample InitialMock;
	InitialMock.TemperatureCelsius = 10.0f;
	InitialMock.bValid = true;
	Sensor->SetMockMode(true, InitialMock);

	FUDSC_LocalWeatherSample Sample1;
	Sensor->SampleLocalWeather(Sample1, /*bForceRefresh*/ true);
	TestEqual(TEXT("First sample gathered 10.0 C"), Sample1.TemperatureCelsius, 10.0f);

	// 3. Mutate mock data to Temp = 35.0 C without force refresh
	FUDSC_LocalWeatherSample UpdatedMock;
	UpdatedMock.TemperatureCelsius = 35.0f;
	UpdatedMock.bValid = true;
	Sensor->SetMockMode(true, UpdatedMock);

	FUDSC_LocalWeatherSample Sample2;
	Sensor->SampleLocalWeather(Sample2, /*bForceRefresh*/ false);
	TestEqual(TEXT("Throttled query returns cached sample (still 10.0 C)"), Sample2.TemperatureCelsius, 10.0f);

	// 4. Force refresh to bypass throttle window
	FUDSC_LocalWeatherSample Sample3;
	Sensor->SampleLocalWeather(Sample3, /*bForceRefresh*/ true);
	TestEqual(TEXT("Force refresh immediately reads updated temperature (35.0 C)"), Sample3.TemperatureCelsius, 35.0f);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 11: Screen Thermal Feedback Clamping and Multiplayer Safety Guard
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Sensor_ScreenThermalFeedbackClampingAndMultiplayerSafetyTest,
	"UDSController.Sensor.ScreenThermalFeedbackClampingAndMultiplayerSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Sensor_ScreenThermalFeedbackClampingAndMultiplayerSafetyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_AutomationTestHelpers::CreateTestWorld();
	UDSC_AutomationTestHelpers::FTestWorldScope WorldScope(World);
	TestNotNull(TEXT("Created test game world"), World);
	if (!World) return false;

	// 1. Non-Pawn Actor Safety Guard: calling on a generic AActor must safely return early without mutating alpha
	FActorSpawnParameters SpawnParams;
	AActor* StaticActor = World->SpawnActor<AActor>(SpawnParams);
	TestNotNull(TEXT("Spawned static actor"), StaticActor);
	if (!StaticActor) return false;

	UUDSC_WeatherSensorComponent* StaticSensor = NewObject<UUDSC_WeatherSensorComponent>(StaticActor);
	StaticActor->AddInstanceComponent(StaticSensor);
	StaticSensor->RegisterComponent();

	StaticSensor->SetLocalScreenThermalFeedback(0.75f, 0.50f);
	TestEqual(TEXT("Non-pawn frost alpha remains 0.0"), StaticSensor->GetCurrentFrostAlpha(), 0.0f);
	TestEqual(TEXT("Non-pawn heat distortion alpha remains 0.0"), StaticSensor->GetCurrentHeatDistortionAlpha(), 0.0f);
	StaticSensor->ClearLocalScreenThermalFeedback();

	// 2. Non-Locally Controlled Pawn Safety Guard
	APawn* RemotePawn = World->SpawnActor<APawn>(SpawnParams);
	TestNotNull(TEXT("Spawned remote pawn"), RemotePawn);
	if (!RemotePawn) return false;

	UUDSC_WeatherSensorComponent* PawnSensor = NewObject<UUDSC_WeatherSensorComponent>(RemotePawn);
	RemotePawn->AddInstanceComponent(PawnSensor);
	PawnSensor->RegisterComponent();

	TestFalse(TEXT("Remote pawn has no controller and is not locally controlled"), RemotePawn->IsLocallyControlled());

	PawnSensor->SetLocalScreenThermalFeedback(1.5f, -0.5f);
	TestEqual(TEXT("Remote pawn frost alpha remains 0.0"), PawnSensor->GetCurrentFrostAlpha(), 0.0f);
	TestEqual(TEXT("Remote pawn heat distortion alpha remains 0.0"), PawnSensor->GetCurrentHeatDistortionAlpha(), 0.0f);
	PawnSensor->ClearLocalScreenThermalFeedback();

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
