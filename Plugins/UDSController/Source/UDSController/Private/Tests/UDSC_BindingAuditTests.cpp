// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Solvers/UDSC_ProfileBindings.h"
#include "Solvers/UDSC_ReflectionCache.h"
#include "Data/UDSC_SkyWeatherProfile.h"
#include "Data/UDSC_UserSettings.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "UObject/Package.h"

namespace UDSC_BindingAuditHelpers
{
	static UClass* LoadRealSkyClass()
	{
		return LoadClass<AActor>(nullptr, TEXT("/Game/UltraDynamicSky/Blueprints/Ultra_Dynamic_Sky.Ultra_Dynamic_Sky_C"));
	}

	static UClass* LoadRealWeatherClass()
	{
		return LoadClass<AActor>(nullptr, TEXT("/Game/UltraDynamicSky/Blueprints/Ultra_Dynamic_Weather.Ultra_Dynamic_Weather_C"));
	}

	static bool ReadFloat(AActor* Actor, const TCHAR* Name, double& OutValue)
	{
		return FUDSC_ReflectionCache::GetFloat(Actor, FName(Name), { Name }, OutValue);
	}

	static bool ReadBool(AActor* Actor, const TCHAR* Name, bool& bOutValue)
	{
		return FUDSC_ReflectionCache::GetBool(Actor, FName(Name), { Name }, bOutValue);
	}
}

// ------------------------------------------------------------------------------------------------
// Test 1: Every profile binding and refresh function exists on the REAL UDS / UDW blueprints
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Binding_RealVariablesExistTest,
	"UDSController.Binding.RealVariablesExist",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Binding_RealVariablesExistTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UClass* SkyClass = UDSC_BindingAuditHelpers::LoadRealSkyClass();
	UClass* WeatherClass = UDSC_BindingAuditHelpers::LoadRealWeatherClass();
	TestNotNull(TEXT("Real Ultra_Dynamic_Sky blueprint class loads"), SkyClass);
	TestNotNull(TEXT("Real Ultra_Dynamic_Weather blueprint class loads"), WeatherClass);
	if (!SkyClass || !WeatherClass) return false;

	UObject* SkyCDO = SkyClass->GetDefaultObject();
	UObject* WeatherCDO = WeatherClass->GetDefaultObject();

	// 1. Variables: name exists and type matches (numeric vs bool)
	TArray<FString> Unbound;
	const int32 UnboundCount = FUDSC_ProfileBindings::FindUnbound(SkyCDO, WeatherCDO, Unbound);
	for (const FString& Entry : Unbound) AddError(FString::Printf(TEXT("Unbound profile field: %s"), *Entry));
	TestEqual(TEXT("All profile bindings resolve on the real UDS/UDW"), UnboundCount, 0);

	// 2. Refresh functions: every referenced function exists on the right actor
	int32 CheckedRefreshFunctions = 0;
	for (const FUDSC_ProfileBinding& Binding : FUDSC_ProfileBindings::GetAll())
	{
		if (!Binding.RefreshFunction) continue;
		UObject* Target = Binding.bOnWeatherActor ? WeatherCDO : SkyCDO;
		UFunction* Func = FUDSC_ReflectionCache::GetFunction(Target, FName(Binding.RefreshFunction), { Binding.RefreshFunction });
		TestNotNull(*FString::Printf(TEXT("Refresh function '%s' exists (for %s)"), Binding.RefreshFunction, Binding.ProfileField), Func);
		if (Func) TestEqual(*FString::Printf(TEXT("Refresh function '%s' takes no parameters"), Binding.RefreshFunction), static_cast<int32>(Func->ParmsSize), 0);
		++CheckedRefreshFunctions;
	}
	TestTrue(TEXT("At least one refresh function was checked"), CheckedRefreshFunctions > 0);

	// 3. Final refresh function used by ApplyToUDS
	const TCHAR* FinalRefresh = UDSC_Names::Refresh::SkyActiveVariables;
	TestNotNull(TEXT("UDS final refresh function 'Update Active Variables' exists"),
		FUDSC_ReflectionCache::GetFunction(SkyCDO, FName(FinalRefresh), { FinalRefresh }));
	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 2: ApplyToUDS / ApplyToUDW really change values on spawned REAL UDS / UDW actors
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Binding_ApplyProfileToRealActorsTest,
	"UDSController.Binding.ApplyProfileToRealActors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_Binding_ApplyProfileToRealActorsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace UDSC_Names;

	UClass* SkyClass = UDSC_BindingAuditHelpers::LoadRealSkyClass();
	UClass* WeatherClass = UDSC_BindingAuditHelpers::LoadRealWeatherClass();
	if (!SkyClass || !WeatherClass)
	{
		AddError(TEXT("Real UDS / UDW blueprint classes could not be loaded"));
		return false;
	}

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false);
	TestNotNull(TEXT("Created test game world"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* SkyActor = World->SpawnActor<AActor>(SkyClass, FTransform::Identity, SpawnParams);
	AActor* WeatherActor = World->SpawnActor<AActor>(WeatherClass, FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("Spawned real UDS actor"), SkyActor);
	TestNotNull(TEXT("Spawned real UDW actor"), WeatherActor);
	if (!SkyActor || !WeatherActor)
	{
		World->DestroyWorld(false);
		return false;
	}

	// Deterministic user settings: transient defaults (no scaling, fog allowed, no photosensitive dampening).
	UUDSC_UserSettings* Settings = NewObject<UUDSC_UserSettings>(GetTransientPackage());
	UUDSC_SkyWeatherProfile* Profile = NewObject<UUDSC_SkyWeatherProfile>(GetTransientPackage());
	if (!Settings || !Profile)
	{
		AddError(TEXT("Failed to create transient settings / profile"));
		World->DestroyWorld(false);
		return false;
	}

	Profile->Clouds.CloudSpeed = 1.25f;
	Profile->Clouds.CloudDirectionDegrees = 90.0f;
	Profile->Clouds.BottomAltitudeKm = 1.1f;
	Profile->Clouds.LayerHeightScale = 1.5f;
	Profile->Clouds.WispsOpacityScale = 2.0f;
	Profile->Clouds.bFollowWeatherCloudCoverage = false;
	Profile->Clouds.CloudCoverage = 6.5f;
	Profile->Celestial.MoonScale = 1.4f;
	Profile->Celestial.MoonLightIntensity = 0.4f;
	Profile->Celestial.StarsIntensity = 1.5f;
	Profile->Celestial.StarTwinkleSpeed = 2.0f;
	Profile->Celestial.AuroraIntensity = 0.5f;
	Profile->AtmosphereAndFog.MieAnisotropyMultiplier = 1.3f;
	Profile->AtmosphereAndFog.AbsorptionScale = 2.0f;
	Profile->AtmosphereAndFog.bEnableVolumetricFog = true;
	Profile->AtmosphereAndFog.VolumetricFogExtinction = 4.0f;
	Profile->AtmosphereAndFog.VolumetricFogDistance = 12000.0f;
	Profile->SurfaceAndWind.WindDirectionDegrees = 270.0f;
	Profile->SurfaceAndWind.WindIntensity = 6.0f;
	Profile->SurfaceAndWind.MaxMaterialWetness = 0.8f;
	Profile->SurfaceAndWind.MaxMaterialSnowCoverage = 0.7f;
	Profile->SurfaceAndWind.MaxMaterialDustCoverage = 0.3f;
	Profile->SurfaceAndWind.LightningFlashIntensityScale = 2.0f;

	TestTrue(TEXT("ApplyToUDS returned true"), Profile->ApplyToUDS(SkyActor, Settings));
	TestTrue(TEXT("ApplyToUDW returned true"), Profile->ApplyToUDW(WeatherActor, Settings));

	auto ExpectFloat = [this](AActor* Actor, const TCHAR* Name, double Expected)
	{
		double Actual = 0.0;
		const bool bRead = UDSC_BindingAuditHelpers::ReadFloat(Actor, Name, Actual);
		TestTrue(*FString::Printf(TEXT("Can read '%s'"), Name), bRead);
		if (bRead) TestNearlyEqual(*FString::Printf(TEXT("'%s' holds the applied value"), Name), Actual, Expected, 1.0e-3);
	};
	auto ExpectBool = [this](AActor* Actor, const TCHAR* Name, bool bExpected)
	{
		bool bActual = !bExpected;
		const bool bRead = UDSC_BindingAuditHelpers::ReadBool(Actor, Name, bActual);
		TestTrue(*FString::Printf(TEXT("Can read '%s'"), Name), bRead);
		if (bRead) TestEqual(*FString::Printf(TEXT("'%s' holds the applied value"), Name), bActual, bExpected);
	};

	// UDS
	ExpectFloat(SkyActor, Sky::CloudSpeed, 1.25);
	ExpectFloat(SkyActor, Sky::CloudDirection, 90.0);
	ExpectFloat(SkyActor, Sky::BottomAltitude, 1.1);
	ExpectFloat(SkyActor, Sky::LayerHeightScale, 1.5);
	ExpectFloat(SkyActor, Sky::WispsOpacityClear, 0.4);
	ExpectFloat(SkyActor, Sky::WispsOpacityCloudy, 1.0); // 0.5 * 2.0 = 1.0 (clamped to [0,1])
	ExpectFloat(SkyActor, Sky::MoonScale, 1.4);
	ExpectFloat(SkyActor, Sky::MoonLightIntensity, 0.4);
	ExpectFloat(SkyActor, Sky::StarsIntensity, 1.5);
	ExpectFloat(SkyActor, Sky::TwinkleSpeed, 2.0);
	ExpectFloat(SkyActor, Sky::AuroraIntensity, 0.5);
	ExpectFloat(SkyActor, Sky::MieAnisotropyMultiplier, 1.3);
	ExpectFloat(SkyActor, Sky::AbsorptionSunset, 0.004);
	ExpectFloat(SkyActor, Sky::AbsorptionTwilight, 0.008);
	ExpectFloat(SkyActor, Sky::VolumetricFogExtinction, 4.0);
	ExpectFloat(SkyActor, Sky::VolumetricFogDistance, 12000.0);
	ExpectBool(SkyActor, Sky::UseVolumetricFog, true);

	// UDW (the cloud coverage override goes to UDW because UDW is present in the level)
	ExpectFloat(WeatherActor, Weather::WindDirection, 270.0);
	ExpectFloat(WeatherActor, Weather::WindIntensity, 6.0);
	ExpectFloat(WeatherActor, Weather::MaxMaterialWetness, 0.8);
	ExpectFloat(WeatherActor, Weather::MaxMaterialSnowCoverage, 0.7);
	ExpectFloat(WeatherActor, Weather::MaxDustCoverage, 0.3);
	ExpectFloat(WeatherActor, Weather::LightningFlashDay, 2.0);
	ExpectFloat(WeatherActor, Weather::LightningFlashNight, 2.0);
	ExpectFloat(WeatherActor, Weather::CloudCoverage, 6.5);
	ExpectBool(WeatherActor, Weather::CloudCoverageManualOverride, true);

	// Following the weather turns the manual override back off.
	Profile->Clouds.bFollowWeatherCloudCoverage = true;
	TestTrue(TEXT("ApplyToUDW (follow weather) returned true"), Profile->ApplyToUDW(WeatherActor, Settings));
	ExpectBool(WeatherActor, Weather::CloudCoverageManualOverride, false);

	// [MIN-10] Applying to a plain AActor with no UDS/UDW properties must return false instead of misleading true.
	AActor* PlainActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
	if (PlainActor)
	{
		TestFalse(TEXT("[MIN-10] ApplyToUDS returns false on non-UDS actor"), Profile->ApplyToUDS(PlainActor, Settings));
		TestFalse(TEXT("[MIN-10] ApplyToUDW returns false on non-UDW actor"), Profile->ApplyToUDW(PlainActor, Settings));
	}

	World->DestroyWorld(false);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
