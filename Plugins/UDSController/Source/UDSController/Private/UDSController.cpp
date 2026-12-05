// Copyright @Cooker Dev

#include "UDSController.h"
#include "Engine/World.h"
#include "Settings/UDSC_DeveloperSettings.h"
#include "Solvers/UDSC_ReflectionCache.h"
#include "Solvers/UDSC_WeatherProbabilityEngine.h"
#if WITH_EDITORONLY_DATA
#include "UObject/CoreRedirects.h"
#endif

DEFINE_LOG_CATEGORY(LogUDSController);

#define LOCTEXT_NAMESPACE "FUDSControllerModule"

namespace
{
	FDelegateHandle GWorldTearDownHandle;

#if WITH_EDITORONLY_DATA
	void RegisterUDSControllerCoreRedirects()
	{
		static bool bRegistered = false;
		if (bRegistered) return;
		bRegistered = true;

		static const TCHAR* const LevelMovedClasses[] =
		{
			TEXT("UDSC_LevelArenaBuilder"),
			TEXT("UDSC_LevelWeatherStatusComponent"),
			TEXT("UDSC_LevelCharacter"),
			TEXT("UDSC_LevelControlCenterWidget"),
			TEXT("UDSC_LevelGameState"),
			TEXT("UDSC_LevelGameMode"),
			TEXT("UDSC_LevelPlayerController"),
			TEXT("UDSC_LevelHUDWidget"),
			TEXT("UDSC_LevelCalendarForecastWidget"),
			TEXT("UDSC_LevelWeatherSettingsWidget"),
			TEXT("UDSC_LevelInteractPedestal"),
			TEXT("UDSC_LevelTeleportPillar"),
			TEXT("UDSC_LevelSignboard"),
			TEXT("UDSC_LevelCalendarForecastActor"),
			TEXT("UDSC_LevelClockEventTower"),
			TEXT("UDSC_LevelShelterPavilion"),
			TEXT("UDSC_LevelCropPlotActor"),
			TEXT("UDSC_LevelThermalPadActor"),
			TEXT("UDSC_LevelMockEnvironmentActor")
		};

		TArray<FCoreRedirect> Redirects;
		Redirects.Reserve(UE_ARRAY_COUNT(LevelMovedClasses) * 2 + 2);

		for (const TCHAR* ClassName : LevelMovedClasses)
		{
			const FString NewPath = FString::Printf(TEXT("/Script/UDSControllerLevel.%s"), ClassName);
			Redirects.Emplace(
				ECoreRedirectFlags::Type_Class,
				FString::Printf(TEXT("/Script/UDSController.%s"), ClassName),
				NewPath);
			Redirects.Emplace(
				ECoreRedirectFlags::Type_Class,
				FString(ClassName),
				NewPath);
		}

		Redirects.Emplace(
			ECoreRedirectFlags::Type_Enum,
			TEXT("/Script/UDSController.EUDSC_PedestalActionType"),
			TEXT("/Script/UDSControllerLevel.EUDSC_PedestalActionType"));
		Redirects.Emplace(
			ECoreRedirectFlags::Type_Enum,
			TEXT("EUDSC_PedestalActionType"),
			TEXT("/Script/UDSControllerLevel.EUDSC_PedestalActionType"));

		FCoreRedirects::AddRedirectList(Redirects, TEXT("UDSController"));
	}
#endif
}

void FUDSControllerModule::StartupModule()
{
#if WITH_EDITORONLY_DATA
	RegisterUDSControllerCoreRedirects();
#endif
	FUDSC_ReflectionCache::RegisterEditorHooks();
	GWorldTearDownHandle = FWorldDelegates::OnWorldBeginTearDown.AddLambda([](UWorld* World)
	{
		if (World) UUDSC_DeveloperSettings::ClearWorldRuntimeConfigOverride(World);
	});
	UE_LOG(LogUDSController, Log, TEXT("UDSController runtime module started."));
}

void FUDSControllerModule::ShutdownModule()
{
	if (GWorldTearDownHandle.IsValid())
	{
		FWorldDelegates::OnWorldBeginTearDown.Remove(GWorldTearDownHandle);
		GWorldTearDownHandle.Reset();
	}
	UUDSC_DeveloperSettings::ShutdownRuntimeOverrides();
	UUDSC_WeatherProbabilityEngine::ClearJsonClimateCache();
	FUDSC_ReflectionCache::UnregisterEditorHooks();
	FUDSC_ReflectionCache::ClearCache();
	UE_LOG(LogUDSController, Log, TEXT("UDSController runtime module shut down."));
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FUDSControllerModule, UDSController)
