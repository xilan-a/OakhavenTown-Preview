// Copyright (c) 2026 Cooker. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Components/DirectionalLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/PackageName.h"
#include "Data/UDSC_CalendarConfigAsset.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "Components/UDSC_TimeWeatherComponent.h"
#include "Components/UDSC_WeatherSensorComponent.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Data/UDSC_UserSettings.h"
#include "Actors/UDSC_LevelArenaBuilder.h"
#include "Framework/UDSC_LevelCharacter.h"
#include "UI/UDSC_LevelControlCenterWidget.h"
#include "Framework/UDSC_LevelGameMode.h"
#include "Framework/UDSC_LevelPlayerController.h"
#include "UI/UDSC_LevelRuntimeWidgets.h"
#include "Actors/UDSC_LevelTestActors.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/CheckBox.h"
#include "Components/ComboBoxString.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Slider.h"
#include "Components/SphereComponent.h"
#include "Components/SpinBox.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextBlock.h"
#include "Components/TextRenderComponent.h"
#include "Components/UniformGridPanel.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/Font.h"
#include "Engine/FontFace.h"
#include "Fonts/FontCache.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "UI/UDSC_CalendarForecastWidget.h"
#include "Utils/UDSC_LevelFontUtils.h"

namespace UDSCLevelTestEnv
{
	static bool ContainsChineseCharacters(const FString& InStr)
	{
		for (TCHAR Ch : InStr)
		{
			if (Ch >= 0x4E00 && Ch <= 0x9FFF) return true;
		}
		return false;
	}

	static FUDSC_CalendarDate MakeDate(int32 Year, int32 Month, int32 Day)
	{
		FUDSC_CalendarDate D;
		D.Year = Year;
		D.Month = Month;
		D.Day = Day;
		D.MonthSequenceIndex = FMath::Max(0, Day - 1);
		D.EventId = NAME_None;
		D.bFixedEvent = false;
		return D;
	}

	struct FScopedLevelTestWorld
	{
		UGameInstance* GameInstance = nullptr;
		UWorld* World = nullptr;
		AUDSC_LevelGameState* GameState = nullptr;

		FScopedLevelTestWorld()
		{
			GameInstance = NewObject<UGameInstance>(GEngine);
			GameInstance->AddToRoot();

			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("UDSCLevelTestWorld"));
			World->SetGameInstance(GameInstance);
			World->AddToRoot();

			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.SetCurrentWorld(World);

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			GameState = World->SpawnActor<AUDSC_LevelGameState>(AUDSC_LevelGameState::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
			World->SetGameState(GameState);

			if (GameState)
			{
				GameState->EnsureRuntimeCalendarAndClimateAssets();
			}
		}

		~FScopedLevelTestWorld()
		{
			if (World && GEngine)
			{
				GEngine->DestroyWorldContext(World);
				World->RemoveFromRoot();
				World->DestroyWorld(false);
			}
			if (GameInstance)
			{
				GameInstance->RemoveFromRoot();
			}
		}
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

		FScopedUserSettingsRestore()
		{
			if (const UUDSC_UserSettings* US = GetDefault<UUDSC_UserSettings>())
			{
				ParticleDensityScale = US->ParticleDensityScale;
				bEnableVolumetricFog = US->bEnableVolumetricFog;
				VolumetricFogIntensity = US->VolumetricFogIntensity;
				CloudSpeedScale = US->CloudSpeedScale;
				bReduceLightningFlashes = US->bReduceLightningFlashes;
				ScreenShakeScale = US->ScreenShakeScale;
				bEnableMaterialWeatherEffects = US->bEnableMaterialWeatherEffects;
				MaterialWetnessIntensity = US->MaterialWetnessIntensity;
				bEnableTemperatureVisualEffects = US->bEnableTemperatureVisualEffects;
				CollisionQuality = US->CollisionQuality;
				MaxThermalScreenFrostContribution = US->MaxThermalScreenFrostContribution;
				MaxThermalHeatDistortionContribution = US->MaxThermalHeatDistortionContribution;
			}
		}

		~FScopedUserSettingsRestore()
		{
			if (UUDSC_UserSettings* US = GetMutableDefault<UUDSC_UserSettings>())
			{
				US->ParticleDensityScale = ParticleDensityScale;
				US->bEnableVolumetricFog = bEnableVolumetricFog;
				US->VolumetricFogIntensity = VolumetricFogIntensity;
				US->CloudSpeedScale = CloudSpeedScale;
				US->bReduceLightningFlashes = bReduceLightningFlashes;
				US->ScreenShakeScale = ScreenShakeScale;
				US->bEnableMaterialWeatherEffects = bEnableMaterialWeatherEffects;
				US->MaterialWetnessIntensity = MaterialWetnessIntensity;
				US->bEnableTemperatureVisualEffects = bEnableTemperatureVisualEffects;
				US->CollisionQuality = CollisionQuality;
				US->MaxThermalScreenFrostContribution = MaxThermalScreenFrostContribution;
				US->MaxThermalHeatDistortionContribution = MaxThermalHeatDistortionContribution;
				US->SaveUserSettings();
			}
		}
	};
}

// ============================================================================
// Test 1: 8-Zone ArenaBuilder Spawning, Bilingual Switch, Idempotency & Cleanup
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_LevelArenaBuilderTest,
	"UDSController.Level.ArenaBuilderAndZones",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FUDSC_LevelArenaBuilderTest::RunTest(const FString& Parameters)
{
	UDSCLevelTestEnv::FScopedLevelTestWorld Env;
	TestNotNull(TEXT("World should be valid"), Env.World);
	TestNotNull(TEXT("LevelGameState should be valid"), Env.GameState);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AUDSC_LevelArenaBuilder* Builder = Env.World->SpawnActor<AUDSC_LevelArenaBuilder>(
		AUDSC_LevelArenaBuilder::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	TestNotNull(TEXT("ArenaBuilder should spawn"), Builder);
	if (!Builder) return false;

	Builder->BuildShowcaseArena();

	const int32 FirstBuildCount = Builder->GetSpawnedActorCount();
	TestTrue(TEXT("ArenaBuilder should spawn > 80 actors across 8 zones"), FirstBuildCount >= 80);
	TestEqual(TEXT("Should spawn exactly 8 Zone Signboards (Zones 0..7)"), Builder->GetSpawnedSignboards().Num(), 8);
	TestEqual(TEXT("Should spawn 59 Interactive Pedestals across Zones 0..7"), Builder->GetSpawnedPedestals().Num(), 59);
	TestEqual(TEXT("Should spawn 16 Teleport Pillars (9 in Hub/Observatory + 7 Return Pillars)"), Builder->GetSpawnedTeleportPillars().Num(), 16);
	TestEqual(TEXT("Should spawn 2 3D Calendar Forecast Notice Boards"), Builder->GetSpawnedForecastBoards().Num(), 2);
	TestEqual(TEXT("Should spawn 2 Bed Exhibit Actors in Zone 1"), Builder->GetSpawnedBeds().Num(), 2);
	TestEqual(TEXT("Should spawn 4 spaced APlayerStart actors in Zone 0"), Builder->GetSpawnedPlayerStarts().Num(), 4);
	TestNotNull(TEXT("Zone 2 Clock Event Tower should be spawned"), Builder->GetSpawnedClockTower());
	TestNotNull(TEXT("Zone 5 Shelter Pavilion should be spawned"), Builder->GetSpawnedShelterPavilion());
	TestNotNull(TEXT("Zone 5 Outdoor Fire Brazier should be spawned"), Builder->GetSpawnedOutdoorBrazier());
	TestNotNull(TEXT("Zone 5 Sheltered Fire Brazier should be spawned"), Builder->GetSpawnedShelteredBrazier());
	TestNotNull(TEXT("Zone 5 Crop Plot Actor should be spawned"), Builder->GetSpawnedCropPlot());
	TestNotNull(TEXT("Zone 5 Frost Step-Pad Actor should be spawned"), Builder->GetSpawnedFrostPad());
	TestNotNull(TEXT("Zone 5 Heat Step-Pad Actor should be spawned"), Builder->GetSpawnedHeatPad());
	TestNotNull(TEXT("Zone 4 Mock Environment Probe should be spawned"), Builder->GetSpawnedMockEnvironmentRig());

	// Verify zero duplicate AUDSC_LevelMockEnvironmentActor spawns (exact count == 1 in Zone 4)
	int32 MockActorCount = 0;
	for (TActorIterator<AUDSC_LevelMockEnvironmentActor> It(Env.World); It; ++It)
	{
		if (IsValid(*It)) ++MockActorCount;
	}
	TestEqual(TEXT("Exactly 1 AUDSC_LevelMockEnvironmentActor should exist in the world (no 4x duplicates)"), MockActorCount, 1);

	// Verify Zone 8 Observatory teleport height clears deck top (1465 + 96 = 1561 -> 1580)
	FString Z8Zh, Z8En;
	const FTransform Z8Transform = AUDSC_LevelArenaBuilder::GetZoneTeleportTransform(8, Z8Zh, Z8En);
	TestTrue(TEXT("Zone 8 Observatory teleport Z should be 1580.0f with clearance above deck top"),
		FMath::IsNearlyEqual(static_cast<float>(Z8Transform.GetLocation().Z), 1580.0f, 0.5f));

	// Verify bilingual toggle across all signboards/pedestals/pillars
	Builder->RefreshArenaLanguage(false);
	Builder->RefreshArenaLanguage(true);

	// Verify idempotent rebuild does not accumulate duplicate actors
	Builder->BuildShowcaseArena();
	TestEqual(TEXT("Rebuilding arena should replace actors cleanly without leaking"), Builder->GetSpawnedActorCount(), FirstBuildCount);

	// Verify clean teardown
	Builder->ClearShowcaseArena();
	TestEqual(TEXT("ClearShowcaseArena should remove all spawned actors"), Builder->GetSpawnedActorCount(), 0);

	return true;
}

// ============================================================================
// Test 2: Pure-C++ Runtime Widgets (BindWidget Verification without Blueprints)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_LevelRuntimeWidgetsTest,
	"UDSController.Level.RuntimeWidgetsAndControlCenter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FUDSC_LevelRuntimeWidgetsTest::RunTest(const FString& Parameters)
{
	UDSCLevelTestEnv::FScopedUserSettingsRestore RestoreSettings;
	UDSCLevelTestEnv::FScopedLevelTestWorld Env;
	TestNotNull(TEXT("World should be valid"), Env.World);

	// 1. Verify UUDSC_LevelCalendarForecastWidget pure-C++ RebuildWidget populates all 22 BindWidget fields & supports repeated open/close
	UUDSC_LevelCalendarForecastWidget* ForecastWidget = NewObject<UUDSC_LevelCalendarForecastWidget>(Env.GameInstance);
	TestNotNull(TEXT("ForecastWidget should be created"), ForecastWidget);
	if (ForecastWidget)
	{
		TSharedRef<SWidget> SlateForecast = ForecastWidget->TakeWidget();
		TestTrue(TEXT("All 22 protected BindWidget pointers in UUDSC_CalendarForecastWidget must be populated in C++"), ForecastWidget->AreAllBoundWidgetsValid());

		int32 ForecastCloseCount = 0;
		ForecastWidget->OnRequestClose.AddLambda([&ForecastCloseCount]() { ++ForecastCloseCount; });
		for (int32 Cycle = 0; Cycle < 3; ++Cycle)
		{
			ForecastWidget->OpenForCurrentDate();
			ForecastWidget->NavigateMonth(1);
			ForecastWidget->NavigateMonth(-1);
			ForecastWidget->CloseForecastWidget();
		}
		TestEqual(TEXT("CalendarForecastWidget should broadcast OnRequestClose across 3 repeated open/close cycles"), ForecastCloseCount, 3);
	}

	// 2. Verify UUDSC_LevelWeatherSettingsWidget pure-C++ RebuildWidget populates all 19 BindWidget fields & supports repeated open/close
	UUDSC_LevelWeatherSettingsWidget* SettingsWidget = NewObject<UUDSC_LevelWeatherSettingsWidget>(Env.GameInstance);
	TestNotNull(TEXT("SettingsWidget should be created"), SettingsWidget);
	if (SettingsWidget)
	{
		TSharedRef<SWidget> SlateSettings = SettingsWidget->TakeWidget();
		TestTrue(TEXT("All 19 protected BindWidget pointers in UUDSC_WeatherSettingsWidget must be populated in C++"), SettingsWidget->AreAllBoundWidgetsValid());

		int32 SettingsCloseCount = 0;
		SettingsWidget->OnRequestClose.AddLambda([&SettingsCloseCount]() { ++SettingsCloseCount; });
		for (int32 Cycle = 0; Cycle < 3; ++Cycle)
		{
			SettingsWidget->LoadSettings();
			SettingsWidget->ApplySettings();
			SettingsWidget->CloseSettingsWidget();
		}
		TestEqual(TEXT("WeatherSettingsWidget should broadcast OnRequestClose across 3 repeated open/close cycles"), SettingsCloseCount, 3);
	}

	// 3. Verify UUDSC_LevelHUDWidget pure-C++ RebuildWidget, crosshair states, and HHMM clock formatting (08:36 & 25:30)
	UUDSC_LevelHUDWidget* HUDWidget = NewObject<UUDSC_LevelHUDWidget>(Env.World);
	TestNotNull(TEXT("HUDWidget should be created"), HUDWidget);
	if (HUDWidget)
	{
		TSharedRef<SWidget> SlateHUD = HUDWidget->TakeWidget();
		HUDWidget->ShowActionToast(TEXT("QA Toast Verification"));
		TestEqual(TEXT("HUD toast should record message"), HUDWidget->GetLastToastMessage(), FString(TEXT("QA Toast Verification")));
		HUDWidget->SetInteractionPrompt(TEXT("Press [F/E] Test"));
		HUDWidget->SetCrosshairVisible(true, true);
		TestTrue(TEXT("HUD crosshair should be visible and highlighted on interactables"), HUDWidget->IsCrosshairVisible() && HUDWidget->IsCrosshairHighlighted());
		HUDWidget->SetCrosshairVisible(false, false);
		TestFalse(TEXT("HUD crosshair should hide when modal is open"), HUDWidget->IsCrosshairVisible());
		HUDWidget->RefreshLanguage(false);
		HUDWidget->RefreshLanguage(true);

		if (Env.GameState && Env.GameState->GetTimeWeatherComponent())
		{
			UUDSC_TimeWeatherComponent* TW = Env.GameState->GetTimeWeatherComponent();
			TW->ServerSetClockWindow(600.0f, 2600.0f, false, 1200.0f, 10.0f);
			TW->ServerSetTimeOfDay(836.0f);
			HUDWidget->RefreshTelemetryNow();
			TestTrue(TEXT("HHMM 836.0f must format as 08:36 using TimeOfDayToMinutes"), HUDWidget->GetTopTelemetryString().Contains(TEXT("08:36")));

			TW->ServerSetTimeOfDay(2530.0f);
			HUDWidget->RefreshTelemetryNow();
			TestTrue(TEXT("Late-night HHMM 2530.0f must format as 25:30 without clamping to 24:00"), HUDWidget->GetTopTelemetryString().Contains(TEXT("25:30")));
		}
	}

	// 4. Verify UUDSC_LevelControlCenterWidget 6-tab full-screen converged UI & OnRequestClose
	UUDSC_LevelControlCenterWidget* ControlCenter = NewObject<UUDSC_LevelControlCenterWidget>(Env.GameInstance);
	TestNotNull(TEXT("ControlCenterWidget should be created"), ControlCenter);
	if (ControlCenter)
	{
		TSharedRef<SWidget> SlateCenter = ControlCenter->TakeWidget();
		for (int32 Tab = 0; Tab < 6; ++Tab)
		{
			ControlCenter->SetActiveTab(Tab);
			TestEqual(TEXT("ControlCenter active tab should match"), ControlCenter->GetActiveTab(), Tab);
		}
		ControlCenter->RefreshControlCenterData();
		ControlCenter->SetStatusFeedback(TEXT("Control Center Verified"));
		TestEqual(TEXT("ControlCenter feedback should match"), ControlCenter->GetLastStatusFeedback(), FString(TEXT("Control Center Verified")));
	}

	return true;
}

// ============================================================================
// Test 3: End-to-End Pedestal Actions, Save/Restore Mid-Transition & All 10 QA Suites
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_LevelPedestalsAndQASuitesTest,
	"UDSController.Level.PedestalsAndAll10QASuites",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FUDSC_LevelPedestalsAndQASuitesTest::RunTest(const FString& Parameters)
{
	UDSCLevelTestEnv::FScopedLevelTestWorld Env;
	AUDSC_LevelGameState* GS = Env.GameState;
	TestNotNull(TEXT("GameState must be valid"), GS);
	if (!GS) return false;

	UUDSC_TimeWeatherComponent* TW = GS->GetTimeWeatherComponent();
	TestNotNull(TEXT("TimeWeatherComponent must be valid"), TW);
	if (!TW) return false;

	// Spawn ArenaBuilder so Zone 4 Mock Rig & Conflicting/Exempt Lights and Zone 5 Actors exist in the world
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AUDSC_LevelArenaBuilder* Builder = Env.World->SpawnActor<AUDSC_LevelArenaBuilder>(
		AUDSC_LevelArenaBuilder::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	if (Builder)
	{
		Builder->BuildShowcaseArena();
	}

	// Test Zone 1 Calendar Mode & Leap Year actions
	GS->ExecuteServerAction(EUDSC_PedestalActionType::Calendar_JumpLeapEve2028);
	TestEqual(TEXT("Should jump to 2028-02-28"), TW->GetCurrentDate().ToDateString(), UDSCLevelTestEnv::MakeDate(2028, 2, 28).ToDateString());
	GS->ExecuteServerAction(EUDSC_PedestalActionType::Calendar_AdvanceNextDay);
	TestEqual(TEXT("Advancing from 2028-02-28 must land on Leap Day 2028-02-29"), TW->GetCurrentDate().ToDateString(), UDSCLevelTestEnv::MakeDate(2028, 2, 29).ToDateString());

	// Test Zone 2 Clock & Pause Token actions
	GS->ExecuteServerAction(EUDSC_PedestalActionType::Clock_TogglePauseTokenUI);
	GS->ExecuteServerAction(EUDSC_PedestalActionType::Clock_TogglePauseTokenCutscene);
	TestTrue(TEXT("Clock should be paused with 2 tokens"), TW->IsClockPaused() && TW->GetActivePauseReasons().Num() == 2);
	GS->ExecuteServerAction(EUDSC_PedestalActionType::Clock_ClearAllPauseTokens);
	TestFalse(TEXT("Clock should resume after ClearAllPauseTokens"), TW->IsClockPaused());

	// Test Zone 4 27-field FUDSC_ProfileBindings reflection audit against Mock Sky/Weather rig
	const FString AuditResult = GS->ExecuteServerAction(EUDSC_PedestalActionType::Profile_Run26FieldBindingAudit);
	TestTrue(TEXT("27-field binding audit must bind all 27 properties with Unbound=0"),
		AuditResult.Contains(TEXT("Bound=27 / 27")) && AuditResult.Contains(TEXT("Unbound=0")));

	// Test Zone 5 Rainy Day Advance & Crop Plot watering/growth reaction
	AUDSC_LevelCropPlotActor* CropPlot = Builder ? Builder->GetSpawnedCropPlot() : nullptr;
	TestNotNull(TEXT("CropPlot must exist in Zone 5"), CropPlot);
	if (CropPlot)
	{
		CropPlot->EnsureBoundToTimeWeather();
	}
	const int32 BeforeDayCount = GS->DayAdvancedCount;
	GS->ExecuteServerAction(EUDSC_PedestalActionType::Sensor_AdvanceRainyDayForCropPlot);
	TestEqual(TEXT("DayAdvanced delegate should fire on rainy day advance"), GS->DayAdvancedCount, BeforeDayCount + 1);
	if (CropPlot)
	{
		TestTrue(TEXT("CropPlot soil should be watered after rainy day advance"), CropPlot->bIsSoilWatered);
		TestTrue(TEXT("CropPlot rainy watered days count should increment"), CropPlot->RainyWateredDaysCount >= 1);
		TestTrue(TEXT("CropPlot growth stage should advance"), CropPlot->CropGrowthStage >= 1);
	}

	// Test Zone 5 Thermal Step-Pads & Live Overhead Raycast Shelter Occlusion on AUDSC_LevelCharacter
	AUDSC_LevelCharacter* TestChar = Env.World->SpawnActor<AUDSC_LevelCharacter>(
		AUDSC_LevelCharacter::StaticClass(),
		FVector(4200.0f, -650.0f, 120.0f),
		FRotator::ZeroRotator,
		SpawnParams);
	TestNotNull(TEXT("TestCharacter should spawn"), TestChar);
	if (TestChar && Builder)
	{
		AUDSC_LevelThermalPadActor* FrostPad = Builder->GetSpawnedFrostPad();
		AUDSC_LevelThermalPadActor* HeatPad = Builder->GetSpawnedHeatPad();
		if (FrostPad && HeatPad)
		{
			FrostPad->ApplyThermalPadToCharacter(TestChar, true);
			TestTrue(TEXT("FrostPad should set ThermalFrostAlpha > 0.7"), TestChar->ThermalFrostAlpha > 0.7f);
			FrostPad->ApplyThermalPadToCharacter(TestChar, false);
			TestTrue(TEXT("Stepping off FrostPad should clear ThermalFrostAlpha"), FMath::IsNearlyZero(TestChar->ThermalFrostAlpha));

			HeatPad->ApplyThermalPadToCharacter(TestChar, true);
			TestTrue(TEXT("HeatPad should set ThermalHeatAlpha > 0.7"), TestChar->ThermalHeatAlpha > 0.7f);
			HeatPad->ApplyThermalPadToCharacter(TestChar, false);
			TestTrue(TEXT("Stepping off HeatPad should clear ThermalHeatAlpha"), FMath::IsNearlyZero(TestChar->ThermalHeatAlpha));
		}

		// Live overhead raycast shelter check with bMockSensorActive == false
		TestChar->bMockSensorActive = false;
		GS->ExecuteServerAction(EUDSC_PedestalActionType::Sensor_ForceRainStormForShelterTest);
		if (AUDSC_LevelShelterPavilion* Pavilion = Builder->GetSpawnedShelterPavilion())
		{
			TestChar->SetActorLocation(Pavilion->GetActorLocation() + FVector(0.0f, 0.0f, 110.0f));
			TestChar->UpdateLiveWeatherSensorStatus();
			FUDSC_LocalWeatherSample ShelteredSample;
			const bool bShelteredOk = TestChar->GetWeatherSensorComponent()->SampleLocalWeather(ShelteredSample, true);
			TestTrue(TEXT("Under pavilion roof, live raycast must report sheltered InteriorAlpha >= 0.9"),
				bShelteredOk && ShelteredSample.bValid && ShelteredSample.InteriorAlpha >= 0.9f && FMath::IsNearlyZero(ShelteredSample.DirectRainHit));

			TestChar->SetActorLocation(Pavilion->GetActorLocation() + FVector(0.0f, 950.0f, 110.0f));
			TestChar->UpdateLiveWeatherSensorStatus();
			FUDSC_LocalWeatherSample ExposedSample;
			const bool bExposedOk = TestChar->GetWeatherSensorComponent()->SampleLocalWeather(ExposedSample, true);
			TestTrue(TEXT("On open sky deck, live raycast must report exposed InteriorAlpha <= 0.1 and DirectRainHit > 0.5"),
				bExposedOk && ExposedSample.bValid && ExposedSample.InteriorAlpha <= 0.1f && ExposedSample.DirectRainHit > 0.5f);
		}
		TestChar->Destroy();
	}

	// Test Zone 5 Outdoor vs Sheltered Fire Brazier Rain-Extinguish & Relight Exhibit
	if (Builder)
	{
		AUDSC_LevelFireBrazierActor* OutdoorBrazier = Builder->GetSpawnedOutdoorBrazier();
		AUDSC_LevelFireBrazierActor* ShelteredBrazier = Builder->GetSpawnedShelteredBrazier();
		TestNotNull(TEXT("OutdoorBrazier must exist"), OutdoorBrazier);
		TestNotNull(TEXT("ShelteredBrazier must exist"), ShelteredBrazier);
		if (OutdoorBrazier && ShelteredBrazier && OutdoorBrazier->GetHeatSourceComponent() && ShelteredBrazier->GetHeatSourceComponent())
		{
			GS->ExecuteServerAction(EUDSC_PedestalActionType::Sensor_ForceColdRainStormContrast);
			OutdoorBrazier->UpdateLiveRainExposureStatus();
			ShelteredBrazier->UpdateLiveRainExposureStatus();

			OutdoorBrazier->GetHeatSourceComponent()->ApplyRainExposure(OutdoorBrazier->WeatherStatusComp->HitByRain, 5.0f);
			ShelteredBrazier->GetHeatSourceComponent()->ApplyRainExposure(ShelteredBrazier->WeatherStatusComp->HitByRain, 5.0f);

			TestTrue(TEXT("Outdoor Fire Brazier must extinguish under Rain_Thunderstorm"),
				OutdoorBrazier->GetHeatSourceComponent()->IsExtinguishedByRain() && !OutdoorBrazier->GetHeatSourceComponent()->IsProducingHeat());
			TestTrue(TEXT("Sheltered Fire Brazier under Pavilion roof must stay lit and produce heat during Rain_Thunderstorm"),
				!ShelteredBrazier->GetHeatSourceComponent()->IsExtinguishedByRain() && ShelteredBrazier->GetHeatSourceComponent()->IsProducingHeat());

			GS->ExecuteServerAction(EUDSC_PedestalActionType::Heat_RelightOutdoorBrazier);
			TestTrue(TEXT("Heat_RelightOutdoorBrazier action must relight Outdoor Fire Brazier"),
				!OutdoorBrazier->GetHeatSourceComponent()->IsExtinguishedByRain() && OutdoorBrazier->GetHeatSourceComponent()->IsProducingHeat());
		}
	}

	// Test Zone 1 Late-Night 25:50 Pass-Out Pedestal setup
	GS->ExecuteServerAction(EUDSC_PedestalActionType::Sleep_FastForwardLateNight2550);
	TestTrue(TEXT("Sleep_FastForwardLateNight2550 should set ClockStopTime=2600 and TimeOfDay=2550"),
		FMath::IsNearlyEqual(TW->GetTimeOfDay(), 2550.0f, 1.0f) && FMath::IsNearlyEqual(TW->GetState().ClockStopTime, 2600.0f, 1.0f));

	// Test Zone 6 Lightning Strike reflection call on Mock Weather rig
	const FString LightningResult = GS->ExecuteServerAction(EUDSC_PedestalActionType::Scalability_TriggerLightningStrike);
	TestTrue(TEXT("Lightning strike pedestal should invoke FlashLightning on mock weather rig"),
		LightningResult.Contains(TEXT("Invoked=TRUE")) && Builder->GetSpawnedMockWeatherRig() && Builder->GetSpawnedMockWeatherRig()->LightningStrikeCallCount > 0);

	// Test Zone 7 Save -> Mutate -> Restore workflow & Mid-Transition Resume reflection call
	GS->JumpToCalendarDateAuthoritative(2026, 5, 10, 1120.0f);
	GS->ExecuteServerAction(EUDSC_PedestalActionType::SaveLoad_CaptureSlot);
	GS->ExecuteServerAction(EUDSC_PedestalActionType::SaveLoad_MutateWorldState);
	TestEqual(TEXT("Mutated date should be 2027-11-19"), TW->GetCurrentDate().ToDateString(), UDSCLevelTestEnv::MakeDate(2027, 11, 19).ToDateString());
	GS->ExecuteServerAction(EUDSC_PedestalActionType::SaveLoad_RestoreSlot);
	TestEqual(TEXT("Restored date should return to 2026-05-10"), TW->GetCurrentDate().ToDateString(), UDSCLevelTestEnv::MakeDate(2026, 5, 10).ToDateString());
	TestTrue(TEXT("Restored time should return to 1120"), FMath::IsNearlyEqual(TW->GetTimeOfDay(), 1120.0f, 1.0f));

	const FString MidTransResult = GS->ExecuteServerAction(EUDSC_PedestalActionType::SaveLoad_InjectMidTransition50Pct);
	TestTrue(TEXT("Mid-transition pedestal should invoke ClientResumeSavedWeatherChange on mock weather rig"),
		MidTransResult.Contains(TEXT("Injected=TRUE")) && Builder->GetSpawnedMockWeatherRig() && Builder->GetSpawnedMockWeatherRig()->ResumeTransitionCallCount > 0);

	// Execute all 9 Automated QA Verification Suites via Suite 10
	bool bAllQASuitesPassed = false;
	const FString FullQAReport = GS->RunQAStressSuite(10, &bAllQASuitesPassed);
	AddInfo(FullQAReport);
	TestTrue(TEXT("All 9 Automated QA Stress Suites must pass (9/9)"), bAllQASuitesPassed);
	TestTrue(TEXT("Report should confirm 9 / 9 SUITES PASSED"), FullQAReport.Contains(TEXT("9 / 9 SUITES PASSED")));

	return true;
}

// ============================================================================
// Test 4: 2-Player Spawn Non-Overlap, Pre-Spawn Floor Collision & Read-Only Map Check
// (Never calls SavePackage so running ProductFilter tests never overwrites L_UDSC_Showcase.umap)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_LevelMultiplayerSpawnAndMapCheckTest,
	"UDSController.Level.MultiplayerSpawnAndMapCheck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FUDSC_LevelMultiplayerSpawnAndMapCheckTest::RunTest(const FString& Parameters)
{
	UDSCLevelTestEnv::FScopedLevelTestWorld Env;
	TestNotNull(TEXT("Transient World should be valid"), Env.World);
	if (!Env.World) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AUDSC_LevelGameMode* GM = Env.World->SpawnActor<AUDSC_LevelGameMode>(
		AUDSC_LevelGameMode::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	TestNotNull(TEXT("AUDSC_LevelGameMode should spawn in transient world"), GM);
	if (!GM) return false;

	AUDSC_LevelPlayerController* PC1 = Env.World->SpawnActor<AUDSC_LevelPlayerController>(
		AUDSC_LevelPlayerController::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	AUDSC_LevelPlayerController* PC2 = Env.World->SpawnActor<AUDSC_LevelPlayerController>(
		AUDSC_LevelPlayerController::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	TestNotNull(TEXT("PC1 should be valid"), PC1);
	TestNotNull(TEXT("PC2 should be valid"), PC2);

	AActor* Start1 = GM->ChoosePlayerStart(PC1);
	TestNotNull(TEXT("ChoosePlayerStart(PC1) must build arena floor & spaced PlayerStarts on demand"), Start1);

	AUDSC_LevelCharacter* Pawn1 = nullptr;
	if (Start1)
	{
		Pawn1 = Env.World->SpawnActor<AUDSC_LevelCharacter>(
			AUDSC_LevelCharacter::StaticClass(),
			Start1->GetActorLocation(),
			Start1->GetActorRotation(),
			SpawnParams);
		TestNotNull(TEXT("Pawn1 should spawn at Start1"), Pawn1);
	}

	AActor* Start2 = GM->ChoosePlayerStart(PC2);
	TestNotNull(TEXT("ChoosePlayerStart(PC2) must select an unoccupied second PlayerStart"), Start2);
	if (Start1 && Start2)
	{
		TestTrue(TEXT("2-Player PIE starts must be distinct actors"), Start1 != Start2);
		const float HorizontalSeparation = FVector::Dist2D(Start1->GetActorLocation(), Start2->GetActorLocation());
		TestTrue(TEXT("2-Player PIE starts must be spaced >= 300 UU apart to prevent capsule collision"), HorizontalSeparation >= 300.0f);

		for (AActor* StartActor : { Start1, Start2 })
		{
			FHitResult FloorHit;
			FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(UDSCSpawnFloorCheck), false, Pawn1);
			const FVector TraceStart = StartActor->GetActorLocation() + FVector(0.0f, 0.0f, 50.0f);
			const FVector TraceEnd = StartActor->GetActorLocation() - FVector(0.0f, 0.0f, 400.0f);
			const bool bHitSolidFloor = Env.World->LineTraceSingleByChannel(FloorHit, TraceStart, TraceEnd, ECC_Visibility, TraceParams);
			TestTrue(TEXT("Every PlayerStart must stand above solid blocking floor geometry before Pawn spawn"), bHitSolidFloor && FloorHit.bBlockingHit);
		}
	}

	if (Pawn1) Pawn1->Destroy();

	// Optional read-only verification if L_UDSC_Showcase.umap already exists on disk (never writes or dirties package)
	if (FPackageName::DoesPackageExist(TEXT("/UDSController/UDSCLevel/L_UDSC_Showcase")))
	{
		UWorld* LoadedWorld = LoadObject<UWorld>(nullptr, TEXT("/UDSController/UDSCLevel/L_UDSC_Showcase.L_UDSC_Showcase"));
		TestNotNull(TEXT("Existing L_UDSC_Showcase.umap should load cleanly in read-only check"), LoadedWorld);
		if (LoadedWorld && LoadedWorld->GetWorldSettings())
		{
			TestEqual(
				TEXT("L_UDSC_Showcase DefaultGameMode should be AUDSC_LevelGameMode"),
				LoadedWorld->GetWorldSettings()->DefaultGameMode.Get(),
				static_cast<UClass*>(AUDSC_LevelGameMode::StaticClass()));
		}
	}

	return true;
}

// ============================================================================
// Test: Font Composite Integrity, Non-LastResort Codepoint Resolution & UI Sizing
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_LevelFontAndUITest,
	"UDSController.Level.FontAndUIReadability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FUDSC_LevelFontAndUITest::RunTest(const FString& Parameters)
{
	const FSlateFontInfo LevelFont = FUDSC_LevelFontUtils::GetLevelFont(16);
	UFont* FontObj = Cast<UFont>(const_cast<UObject*>(LevelFont.FontObject.Get()));
	TestNotNull(TEXT("GetLevelFont(16) must resolve a valid UFont asset"), FontObj);
	if (!FontObj) return false;

	TestEqual(TEXT("Resolved UFont must use EFontCacheType::Runtime"), FontObj->FontCacheType, EFontCacheType::Runtime);
	TestEqual(TEXT("Resolved UFont must use ERuntimeFontSource::Asset"), FontObj->RuntimeFontSource, ERuntimeFontSource::Asset);

	const FCompositeFont* CompFont = FontObj->GetCompositeFont();
	TestNotNull(TEXT("UFont::GetCompositeFont() must not return nullptr (prevents LastResort.ttf fallback)"), CompFont);
	if (!CompFont) return false;

	TestEqual(TEXT("FSlateFontInfo::GetCompositeFont() must resolve directly to UFont composite (not LastResort)"), LevelFont.GetCompositeFont(), CompFont);
	TestTrue(TEXT("DefaultTypeface must contain Default/Regular/Bold entries"), CompFont->DefaultTypeface.Fonts.Num() >= 3);

	bool bHasRegular = false;
	for (const FTypefaceEntry& Entry : CompFont->DefaultTypeface.Fonts)
	{
		const UObject* FaceAsset = Entry.Font.GetFontFaceAsset();
		TestNotNull(*FString::Printf(TEXT("Typeface entry '%s' must have a non-null FontFaceAsset"), *Entry.Name.ToString()), FaceAsset);
		if (Entry.Name == TEXT("Regular")) bHasRegular = true;
	}
	TestTrue(TEXT("DefaultTypeface must expose Regular typeface"), bHasRegular);

	if (FSlateApplication::IsInitialized())
	{
		if (FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer())
		{
			float DummyScale = 1.0f;
			TSharedRef<FSlateFontCache> FontCache = Renderer->GetFontCache();
			const FFontData& ZhData = FontCache->GetFontDataForCodepoint(LevelFont, UTF32CHAR(0x65F6), DummyScale);
			const FFontData& AsciiData = FontCache->GetFontDataForCodepoint(LevelFont, UTF32CHAR('A'), DummyScale);
			TestNotNull(TEXT("Chinese glyph lookup must resolve NotoSansSC FontFaceAsset"), ZhData.GetFontFaceAsset());
			TestNotNull(TEXT("ASCII glyph lookup must resolve NotoSansSC FontFaceAsset"), AsciiData.GetFontFaceAsset());

			TSharedRef<FSlateFontMeasure> FontMeasure = Renderer->GetFontMeasureService();
			const FVector2D ZhMeasured = FontMeasure->Measure(TEXT("时间与天气控制"), LevelFont);
			const FVector2D AsciiMeasured = FontMeasure->Measure(TEXT("UDSC 08:36"), LevelFont);
			TestTrue(TEXT("Measured Chinese string width/height must be positive"), ZhMeasured.X > 60.0f && ZhMeasured.Y > 14.0f);
			TestTrue(TEXT("Measured ASCII string width/height must be positive"), AsciiMeasured.X > 40.0f && AsciiMeasured.Y > 14.0f);
		}
	}

	UDSCLevelTestEnv::FScopedLevelTestWorld Env;
	UUDSC_LevelControlCenterWidget* ControlWidget = CreateWidget<UUDSC_LevelControlCenterWidget>(Env.World);
	TestNotNull(TEXT("ControlCenterWidget should construct cleanly"), ControlWidget);
	if (!ControlWidget) return false;

	ControlWidget->TakeWidget();
	TestNotNull(TEXT("ControlCenterWidget WidgetTree should be built"), ControlWidget->WidgetTree.Get());

	int32 TextCount = 0;
	int32 SliderCount = 0;
	int32 CheckCount = 0;
	int32 ButtonCount = 0;
	int32 MinTextSize = MAX_int32;
	int32 MaxTextSize = 0;

	if (ControlWidget->WidgetTree)
	{
		ControlWidget->WidgetTree->ForEachWidget([&](UWidget* Widget)
		{
			if (const UTextBlock* TB = Cast<UTextBlock>(Widget))
			{
				++TextCount;
				const int32 FontSize = FMath::RoundToInt(TB->GetFont().Size);
				MinTextSize = FMath::Min(MinTextSize, FontSize);
				MaxTextSize = FMath::Max(MaxTextSize, FontSize);
			}
			else if (const USlider* Sl = Cast<USlider>(Widget))
			{
				++SliderCount;
				TestTrue(TEXT("ControlCenter slider track thickness should be >= 6.0f"), Sl->GetWidgetStyle().BarThickness >= 6.0f);
				TestTrue(TEXT("ControlCenter slider thumb height should be >= 28.0f"), Sl->GetWidgetStyle().NormalThumbImage.ImageSize.Y >= 28.0f);
			}
			else if (const UCheckBox* CB = Cast<UCheckBox>(Widget))
			{
				++CheckCount;
				TestTrue(TEXT("ControlCenter checkbox icon size should be >= 24.0f"), CB->GetWidgetStyle().UncheckedImage.ImageSize.X >= 24.0f);
			}
			else if (const UButton* Btn = Cast<UButton>(Widget))
			{
				++ButtonCount;
				TestTrue(TEXT("ControlCenter button padding should be enlarged (>= 4.0f)"), Btn->GetStyle().NormalPadding.Top >= 4.0f);
			}
		});
	}

	TestTrue(TEXT("ControlCenter should populate texts, sliders, checkboxes, and buttons"), TextCount > 20 && SliderCount > 5 && CheckCount > 3 && ButtonCount > 20);
	TestTrue(TEXT("Minimum ControlCenter font size should be >= 15"), MinTextSize >= 15);
	TestTrue(TEXT("ControlCenter header font size should be >= 22"), MaxTextSize >= 22);

	UUDSC_LevelCalendarForecastWidget* ForecastWidget = CreateWidget<UUDSC_LevelCalendarForecastWidget>(Env.World);
	TestNotNull(TEXT("CalendarForecastWidget should construct cleanly"), ForecastWidget);
	if (ForecastWidget)
	{
		ForecastWidget->TakeWidget();
		int32 ForecastMinTextSize = MAX_int32;
		if (ForecastWidget->WidgetTree)
		{
			ForecastWidget->WidgetTree->ForEachWidget([&](UWidget* Widget)
			{
				if (const UTextBlock* TB = Cast<UTextBlock>(Widget))
				{
					ForecastMinTextSize = FMath::Min(ForecastMinTextSize, FMath::RoundToInt(TB->GetFont().Size));
				}
			});
		}
		TestTrue(TEXT("CalendarForecastWidget readable font sizes should be >= 15"), ForecastMinTextSize >= 15);
	}

	return true;
}

// ============================================================================
// Test: Continuous UDS Reflection Progression, Anti-Throttle Guards & Fallback Sky Smoothness
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_LevelContinuousSkyProgressionTest,
	"UDSController.Level.ContinuousSkyProgression",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FUDSC_LevelContinuousSkyProgressionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UDSCLevelTestEnv::FScopedLevelTestWorld Env;
	if (!Env.World || !Env.GameState) return false;

	UUDSC_ControlSubsystem* Subsys = UUDSC_ControlSubsystem::Get(Env.World);
	UUDSC_TimeWeatherComponent* TW = Env.GameState->GetTimeWeatherComponent();
	TestNotNull(TEXT("ControlSubsystem valid"), Subsys);
	TestNotNull(TEXT("TimeWeatherComponent valid"), TW);
	if (!Subsys || !TW) return false;

	// Switch to Pure-C++ Fallback Sky + MockSky reflection driver so tests exercise both deterministically
	if (Env.GameState->IsRealUDSCurrentlyActive() || Env.GameState->IsPreferringRealUDS())
	{
		Env.GameState->ToggleSkyDriverModeAuthoritative();
	}

	AUDSC_LevelMockEnvironmentActor* MockSky = nullptr;
	for (TActorIterator<AUDSC_LevelMockEnvironmentActor> It(Env.World); It; ++It)
	{
		if (IsValid(*It)) { MockSky = *It; break; }
	}
	TestNotNull(TEXT("Zone 4 MockSky actor exists"), MockSky);
	if (!MockSky) return false;

	// Inject throttled TickInterval and bHalfRateTick=true to verify UDSC clears them on sync
	MockSky->SetActorTickInterval(0.5f);
	MockSky->bHalfRateTick = true;
	MockSky->bUsePeriodicLightUpdate = true;
	MockSky->bUseAngleThresholdLightUpdate = true;
	Subsys->SetSkyActor(nullptr);
	Subsys->SetSkyActor(MockSky);

	// Configure 1-hour broadcast interval (ClockUpdateGameMinutes = 60, FullDayRealSeconds = 240 => 10 real sec/hour, 10 UDS units/sec)
	TW->ServerSetClockWindow(800.0f, 2400.0f, false, 240.0f, 60.0f);
	TW->ServerSetTimeOfDay(800.0f);

	TestTrue(TEXT("MockSky bAnimateTimeOfDay enabled by UDSC"), MockSky->bAnimateTimeOfDay);
	TestNearlyEqual(TEXT("MockSky TickInterval cleared to 0.0f"), MockSky->GetActorTickInterval(), 0.0f, 0.0001f);
	TestFalse(TEXT("MockSky bHalfRateTick forced false"), MockSky->bHalfRateTick);
	TestFalse(TEXT("MockSky bUsePeriodicLightUpdate forced false"), MockSky->bUsePeriodicLightUpdate);
	TestFalse(TEXT("MockSky bUseAngleThresholdLightUpdate forced false"), MockSky->bUseAngleThresholdLightUpdate);
	TestNearlyEqual(TEXT("MockSky SimulationSpeed = 86400 / 240 = 360"), MockSky->SimulationSpeed, 360.0f, 0.05f);
	TestNearlyEqual(TEXT("MockSky DayLength = (240/60)*0.5 = 2.0 min"), MockSky->DayLength, 2.0f, 0.01f);
	TestNearlyEqual(TEXT("MockSky NightLength = (240/60)*0.5 = 2.0 min"), MockSky->NightLength, 2.0f, 0.01f);
	TestTrue(TEXT("BindEventsToTick was invoked on MockSky"), MockSky->BindEventsToTickCallCount >= 1);
	TestTrue(TEXT("HardResetCache was invoked on MockSky"), MockSky->HardResetCacheCallCount >= 1);

	int32 HourBroadcasts = 0;
	TW->OnHourChangedNative.AddLambda([&](int32, const FUDSC_TimeWeatherState&) { ++HourBroadcasts; });

	const int32 BindCallsBeforeHour = MockSky->BindEventsToTickCallCount;
	const int32 CacheCallsBeforeHour = MockSky->HardResetCacheCallCount;

	// Simulate 60 frames of 0.1s (= 6.0 real seconds = 0.6 hours => 08:36 visually, still 08:00 authoritative step)
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		MockSky->Tick(0.1f);
		TW->TickComponent(0.1f, LEVELTICK_All, nullptr);
	}
	TestEqual(TEXT("Authoritative TimeOfDay still 800.0f at +6.0s"), TW->GetTimeOfDay(), 800.0f);
	TestEqual(TEXT("Zero OnHourChanged broadcasts before top of hour"), HourBroadcasts, 0);
	TestNearlyEqual(TEXT("Sky TimeOfDay smoothly progressed to 860.0f"), MockSky->TimeOfDay, 860.0f, 0.2f);

	// Simulate remaining 40 frames of 0.1s (= +4.0s => 10.0s total = 09:00 top of hour) with slight +2.5 UDS unit drift
	MockSky->TimeOfDay += 2.5f;
	for (int32 Frame = 0; Frame < 40; ++Frame)
	{
		MockSky->Tick(0.1f);
		TW->TickComponent(0.1f, LEVELTICK_All, nullptr);
	}
	TestEqual(TEXT("Authoritative TimeOfDay stepped to 900.0f at +10.0s"), TW->GetTimeOfDay(), 900.0f);
	TestEqual(TEXT("Exactly one OnHourChanged broadcast at 09:00"), HourBroadcasts, 1);
	// Because 902.5 is within smooth drift tolerance (<= 12.0), UDS was NOT snapped back to 900.0!
	TestNearlyEqual(TEXT("Sky TimeOfDay was NOT snapped/teleported on hourly broadcast (remained ~902.5)"), MockSky->TimeOfDay, 902.5f, 0.3f);
	TestEqual(TEXT("No redundant BindEventsToTick on unchanged hourly broadcast"), MockSky->BindEventsToTickCallCount, BindCallsBeforeHour);
	TestEqual(TEXT("No redundant HardResetCache on unchanged hourly broadcast"), MockSky->HardResetCacheCallCount, CacheCallsBeforeHour);

	// Explicit jump (+15 min -> 09:15 = 925.0 UDS) MUST snap immediately
	TW->ServerSetTimeOfDay(915.0f);
	TestNearlyEqual(TEXT("Explicit ServerSetTimeOfDay snapped Sky TimeOfDay to 925.0f"), MockSky->TimeOfDay, 925.0f, 0.05f);

	// Fallback sky must also rotate sun smoothly mid-hour instead of freezing
	AUDSC_LevelFallbackSkyActor* FallbackSky = nullptr;
	for (TActorIterator<AUDSC_LevelFallbackSkyActor> It(Env.World); It; ++It)
	{
		if (IsValid(*It)) { FallbackSky = *It; break; }
	}
	TestNotNull(TEXT("FallbackSky actor must exist in Pure-C++ sky mode"), FallbackSky);
	if (FallbackSky && TestNotNull(TEXT("FallbackSky SunLightComp must exist"), FallbackSky->SunLightComp.Get()))
	{
		FallbackSky->SyncSkyToCurrentTimeAndWeather(0.0f, true);
		const FRotator StartSunRot = FallbackSky->SunLightComp->GetComponentRotation();
		for (int32 Frame = 0; Frame < 30; ++Frame)
		{
			FallbackSky->Tick(0.1f);
		}
		const FRotator MidHourSunRot = FallbackSky->SunLightComp->GetComponentRotation();
		TestFalse(TEXT("FallbackSky SunLightComp rotates continuously between hourly broadcasts"), StartSunRot.Equals(MidHourSunRot, 0.05f));
	}

	return true;
}

// ============================================================================
// Test: 3D Text Non-Mirrored Facing, Board Sightlines, Dynamic Calendar Fonts & 9-Zone Guidance
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_Level3DTextFacingAndGuidanceTest,
	"UDSController.Level.TextFacingAndZoneGuidance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FUDSC_Level3DTextFacingAndGuidanceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UDSCLevelTestEnv::FScopedLevelTestWorld Env;
	TestNotNull(TEXT("World should be valid"), Env.World);
	if (!Env.World) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 1. Verify Character overhead 3D text faces toward 3rd-person camera by default & billboards 360 degrees without two-sided mirroring
	AUDSC_LevelCharacter* TestChar = Env.World->SpawnActor<AUDSC_LevelCharacter>(
		AUDSC_LevelCharacter::StaticClass(),
		FVector(0.0f, 0.0f, 120.0f),
		FRotator::ZeroRotator,
		SpawnParams);
	TestNotNull(TEXT("AUDSC_LevelCharacter should spawn"), TestChar);
	if (TestChar)
	{
		UTextRenderComponent* OverheadText = TestChar->FindComponentByClass<UTextRenderComponent>();
		TestNotNull(TEXT("Character must have OverheadSensorTextComp"), OverheadText);
		if (OverheadText)
		{
			TestTrue(TEXT("Character default OverheadSensorTextComp +X must face -X toward FollowCamera (never backwards)"),
				FVector::DotProduct(OverheadText->GetForwardVector(), FVector(-1.0f, 0.0f, 0.0f)) > 0.99f);

			UUDSC_LevelWorldTextWidgetComponent* OverheadWidget = FUDSC_LevelFontUtils::SetupChinese3DText(
				OverheadText, TestChar, /*bBillboardToCamera=*/true, /*bForceCreateInTests=*/true);
			TestNotNull(TEXT("SetupChinese3DText(bForceCreateInTests=true) must create UUDSC_LevelWorldTextWidgetComponent"), OverheadWidget);
			if (OverheadWidget)
			{
				TestFalse(TEXT("Floating 3D text must be one-sided (GetTwoSided() == false) to eliminate mirrored rear text"),
					OverheadWidget->GetTwoSided());
				TestTrue(TEXT("Floating 3D text must enable camera billboarding"), OverheadWidget->IsBillboardingToCamera());
				TestEqual(TEXT("Floating 3D text must use Transparent blend mode"), OverheadWidget->GetBlendMode(), EWidgetBlendMode::Transparent);

				const FVector CameraTestPositions[4] = {
					FVector(-380.0f,    0.0f, 260.0f), // Behind character (standard 3rd-person view)
					FVector( 380.0f,    0.0f, 260.0f), // In front of character (orbited 180 deg)
					FVector(   0.0f, -380.0f, 260.0f), // Left orbit
					FVector(   0.0f,  380.0f, 260.0f)  // Right orbit
				};
				for (const FVector& CamLoc : CameraTestPositions)
				{
					OverheadWidget->UpdateBillboardFacingToLocation(CamLoc);
					const FVector ToCamDir = (CamLoc - OverheadWidget->GetComponentLocation()).GetSafeNormal();
					const float FacingDot = FVector::DotProduct(OverheadWidget->GetForwardVector(), ToCamDir);
					TestTrue(TEXT("Billboarded 3D text +X normal must face camera from all 360-degree orbit angles"), FacingDot > 0.92f);
				}
			}
		}
		TestChar->Destroy();
	}

	// 2. Verify all 8 Signboards, 2 Forecast Notice Boards & 59 Pedestals face their zone arrival points and never block sightlines
	AUDSC_LevelArenaBuilder* Builder = Env.World->SpawnActor<AUDSC_LevelArenaBuilder>(
		AUDSC_LevelArenaBuilder::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	TestNotNull(TEXT("ArenaBuilder should spawn"), Builder);
	if (Builder)
	{
		Builder->BuildShowcaseArena();

		for (AUDSC_LevelSignboard* Sign : Builder->GetSpawnedSignboards())
		{
			TestNotNull(TEXT("Signboard should be valid"), Sign);
			if (!Sign) continue;

			FString DummyZh, DummyEn;
			const FVector ArrivalLoc = AUDSC_LevelArenaBuilder::GetZoneTeleportTransform(Sign->ZoneIndex, DummyZh, DummyEn).GetLocation();
			const FVector ToArrival2D = (ArrivalLoc - Sign->GetActorLocation()).GetSafeNormal2D();
			const float SignFacingDot = FVector::DotProduct(Sign->GetActorForwardVector().GetSafeNormal2D(), ToArrival2D);
			TestTrue(*FString::Printf(TEXT("Zone %d Signboard +X normal must face zone arrival point (Dot=%.3f)"), Sign->ZoneIndex, SignFacingDot),
				SignFacingDot > 0.95f);

			if (UTextRenderComponent* SignText = Sign->FindComponentByClass<UTextRenderComponent>())
			{
				UUDSC_LevelWorldTextWidgetComponent* SignWidget = FUDSC_LevelFontUtils::SetupChinese3DText(
					SignText, Sign, /*bBillboardToCamera=*/false, /*bForceCreateInTests=*/true);
				TestNotNull(TEXT("Signboard 3D text widget should be created"), SignWidget);
				if (SignWidget)
				{
					TestFalse(TEXT("Signboard 3D text must disable two-sided rendering (backface culled)"), SignWidget->GetTwoSided());
					TestFalse(TEXT("Signboard 3D text must stay aligned to flat board (bBillboardToCamera == false)"), SignWidget->IsBillboardingToCamera());
				}
			}
		}

		const TArray<TObjectPtr<AUDSC_LevelCalendarForecastActor>>& ForecastBoards = Builder->GetSpawnedForecastBoards();
		TestEqual(TEXT("Should have 2 Forecast Notice Boards"), ForecastBoards.Num(), 2);
		if (ForecastBoards.Num() >= 2 && ForecastBoards[0] && ForecastBoards[1])
		{
			TestTrue(TEXT("Zone 0 Forecast Notice Board must be offset off Y=0 (>= 450 UU) so it never blocks Zone 0 Signboard"),
				FMath::Abs(ForecastBoards[0]->GetActorLocation().Y) >= 450.0f);

			FString DummyZh, DummyEn;
			const FVector Arrival0 = AUDSC_LevelArenaBuilder::GetZoneTeleportTransform(0, DummyZh, DummyEn).GetLocation();
			const float Dot0 = FVector::DotProduct(
				ForecastBoards[0]->GetActorForwardVector().GetSafeNormal2D(),
				(Arrival0 - ForecastBoards[0]->GetActorLocation()).GetSafeNormal2D());
			TestTrue(TEXT("Zone 0 Forecast Notice Board +X must face Zone 0 arrival point"), Dot0 > 0.95f);

			const FVector Arrival1 = AUDSC_LevelArenaBuilder::GetZoneTeleportTransform(1, DummyZh, DummyEn).GetLocation();
			const float Dot1 = FVector::DotProduct(
				ForecastBoards[1]->GetActorForwardVector().GetSafeNormal2D(),
				(Arrival1 - ForecastBoards[1]->GetActorLocation()).GetSafeNormal2D());
			TestTrue(TEXT("Zone 1 Forecast Notice Board +X must face Zone 1 arrival point"), Dot1 > 0.90f);
		}

		for (AUDSC_LevelInteractPedestal* Pedestal : Builder->GetSpawnedPedestals())
		{
			if (!Pedestal) continue;
			const int32 PedZone = UUDSC_LevelHUDWidget::DetectZoneIndexAtLocation(Pedestal->GetActorLocation());
			FString DummyZh, DummyEn;
			const FVector ArrivalLoc = AUDSC_LevelArenaBuilder::GetZoneTeleportTransform(PedZone, DummyZh, DummyEn).GetLocation();
			const FVector ToArrival2D = (ArrivalLoc - Pedestal->GetActorLocation()).GetSafeNormal2D();
			if (!ToArrival2D.IsNearlyZero())
			{
				const float PedDot = FVector::DotProduct(Pedestal->GetActorForwardVector().GetSafeNormal2D(), ToArrival2D);
				TestTrue(TEXT("Pedestal initial +X orientation must face its zone arrival area"), PedDot > 0.85f);
			}
		}
	}

	// 3. Verify 9-Zone spatial detection, bilingual playtest guidance, HUD readability, WeatherSettings CJK controls & Dynamic Calendar Grid fonts
	for (int32 ZoneIdx = 0; ZoneIdx <= 8; ++ZoneIdx)
	{
		FString ZhLabel, EnLabel;
		const FVector ArrivalLoc = AUDSC_LevelArenaBuilder::GetZoneTeleportTransform(ZoneIdx, ZhLabel, EnLabel).GetLocation();
		TestEqual(*FString::Printf(TEXT("DetectZoneIndexAtLocation should resolve Zone %d at arrival point"), ZoneIdx),
			UUDSC_LevelHUDWidget::DetectZoneIndexAtLocation(ArrivalLoc), ZoneIdx);

		const FString GuideZh = UUDSC_LevelHUDWidget::BuildZoneGuideString(ZoneIdx, true);
		const FString GuideEn = UUDSC_LevelHUDWidget::BuildZoneGuideString(ZoneIdx, false);
		TestTrue(TEXT("Chinese zone guide must identify Zone index and instructions"),
			GuideZh.Contains(FString::Printf(TEXT("Zone %d"), ZoneIdx)) && GuideZh.Len() > 24);
		TestTrue(TEXT("English zone guide must identify Zone index and instructions"),
			GuideEn.Contains(FString::Printf(TEXT("Zone %d"), ZoneIdx)) && GuideEn.Len() > 24);
	}

	const FSlateFontInfo ExpectedFont = FUDSC_LevelFontUtils::GetLevelFont(16);

	UUDSC_LevelHUDWidget* HUDWidget = CreateWidget<UUDSC_LevelHUDWidget>(Env.World);
	if (TestNotNull(TEXT("HUDWidget should construct cleanly"), HUDWidget))
	{
		HUDWidget->TakeWidget();
		TestFalse(TEXT("HUD live zone guide must be populated on startup"), HUDWidget->GetCurrentZoneGuideString().IsEmpty());

		int32 HUDMinFontSize = MAX_int32;
		HUDWidget->WidgetTree->ForEachWidget([&](UWidget* Widget)
		{
			if (const UTextBlock* TB = Cast<UTextBlock>(Widget))
			{
				HUDMinFontSize = FMath::Min(HUDMinFontSize, FMath::RoundToInt(TB->GetFont().Size));
				TestEqual(TEXT("HUD TextBlock must use CJK-capable LevelFont"), TB->GetFont().FontObject, ExpectedFont.FontObject);
			}
		});
		TestTrue(TEXT("All HUD font sizes must be >= 14pt"), HUDMinFontSize >= 14);
	}

	UUDSC_LevelWeatherSettingsWidget* SettingsWidget = CreateWidget<UUDSC_LevelWeatherSettingsWidget>(Env.World);
	if (TestNotNull(TEXT("WeatherSettingsWidget should construct cleanly"), SettingsWidget))
	{
		SettingsWidget->TakeWidget();
		int32 SettingsMinFontSize = MAX_int32;
		bool bComboGeneratorBound = false;
		bool bSpinFontMatches = false;

		SettingsWidget->WidgetTree->ForEachWidget([&](UWidget* Widget)
		{
			if (const UTextBlock* TB = Cast<UTextBlock>(Widget))
			{
				SettingsMinFontSize = FMath::Min(SettingsMinFontSize, FMath::RoundToInt(TB->GetFont().Size));
				TestEqual(TEXT("WeatherSettings TextBlock must use CJK-capable LevelFont"), TB->GetFont().FontObject, ExpectedFont.FontObject);
			}
			else if (const UComboBoxString* Combo = Cast<UComboBoxString>(Widget))
			{
				bComboGeneratorBound = Combo->OnGenerateWidgetEvent.IsBound();
			}
			else if (const USpinBox* Spin = Cast<USpinBox>(Widget))
			{
				bSpinFontMatches = (Spin->GetFont().FontObject == ExpectedFont.FontObject) && (FMath::RoundToInt(Spin->GetFont().Size) >= 15);
			}
		});
		TestTrue(TEXT("WeatherSettings readable font sizes must be >= 15pt"), SettingsMinFontSize >= 15);
		TestTrue(TEXT("CollisionQualityComboBox must bind OnGenerateWidgetEvent for CJK items"), bComboGeneratorBound);
		TestTrue(TEXT("ParticleDensitySpinBox must use >= 15pt CJK LevelFont"), bSpinFontMatches);
	}

	UUDSC_LevelCalendarForecastWidget* ForecastWidget = CreateWidget<UUDSC_LevelCalendarForecastWidget>(Env.World);
	if (TestNotNull(TEXT("CalendarForecastWidget should construct cleanly"), ForecastWidget))
	{
		ForecastWidget->TakeWidget();
		ForecastWidget->OpenForCurrentDate();

		int32 DynamicForecastTextCount = 0;
		int32 ForecastMinSize = MAX_int32;
		ForecastWidget->WidgetTree->ForEachWidget([&](UWidget* Widget)
		{
			if (const UTextBlock* TB = Cast<UTextBlock>(Widget))
			{
				++DynamicForecastTextCount;
				ForecastMinSize = FMath::Min(ForecastMinSize, FMath::RoundToInt(TB->GetFont().Size));
				TestEqual(TEXT("CalendarForecast (including dynamic weekday headers & weather glyphs) must use CJK LevelFont"),
					TB->GetFont().FontObject, ExpectedFont.FontObject);
			}
		});
		TestTrue(TEXT("OpenForCurrentDate must populate weekday headers + monthly day/glyph cells (> 50 TextBlocks)"), DynamicForecastTextCount > 50);
		TestTrue(TEXT("All CalendarForecast static & dynamic cell font sizes must be >= 15pt"), ForecastMinSize >= 15);
	}

	return true;
}

// ============================================================================
// TEST 8: Monthly Calendar Forecast Weather Variety & Chinese Localization (Issue 1)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_LevelForecastVarietyAndLocalizationTest,
	"UDSController.Level.ForecastVarietyAndLocalization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FUDSC_LevelForecastVarietyAndLocalizationTest::RunTest(const FString& Parameters)
{
	UDSCLevelTestEnv::FScopedLevelTestWorld LevelEnv;
	if (!TestTrue(TEXT("Level test world & GameState should initialize"), LevelEnv.World != nullptr && LevelEnv.GameState != nullptr)) return false;

	LevelEnv.GameState->EnsureRuntimeCalendarAndClimateAssets();
	UUDSC_TimeWeatherComponent* TW = LevelEnv.GameState->GetTimeWeatherComponent();
	if (!TestNotNull(TEXT("TimeWeatherComponent should exist"), TW)) return false;

	TSet<FName> MarchPresets;
	bool bSawMarchNonClearNonSnow = false;
	FUDSC_WeatherForecastSummary Day12First;

	for (int32 Day = 1; Day <= 28; ++Day)
	{
		FUDSC_WeatherForecastSummary Summary;
		const FUDSC_CalendarDate Date = UDSCLevelTestEnv::MakeDate(2026, 3, Day);
		const bool bOk = TW->BuildWeatherForecastForDate(Date, false, Summary);
		TestTrue(FString::Printf(TEXT("March Day %d forecast must succeed"), Day), bOk);
		if (!bOk) continue;

		MarchPresets.Add(Summary.PrimaryWeatherPresetId);
		if (Summary.PrimaryWeatherPresetId != FName(TEXT("Clear_Skies")) && Summary.PrimaryWeatherPresetId != FName(TEXT("Snow")))
		{
			bSawMarchNonClearNonSnow = true;
		}
		TestFalse(TEXT("WeatherSummary must not be empty"), Summary.WeatherSummary.IsEmpty());
		TestTrue(TEXT("MinTemp <= MaxTemp"), Summary.MinTemperatureCelsius <= Summary.MaxTemperatureCelsius);
		if (Day == 12) Day12First = Summary;
	}

	TestTrue(FString::Printf(TEXT("March 2026 forecast must show genuine multi-weather variety (>= 4 presets, got %d)"), MarchPresets.Num()), MarchPresets.Num() >= 4);
	TestTrue(TEXT("March 2026 forecast must include non-Clear/non-Snow weather"), bSawMarchNonClearNonSnow);

	FUDSC_WeatherForecastSummary Day12Repeat;
	TestTrue(TEXT("Determinism repeat query for March 12"), TW->BuildWeatherForecastForDate(UDSCLevelTestEnv::MakeDate(2026, 3, 12), false, Day12Repeat));
	TestEqual(TEXT("March 12 forecast PresetId must be deterministic"), Day12Repeat.PrimaryWeatherPresetId, Day12First.PrimaryWeatherPresetId);
	TestEqual(TEXT("March 12 forecast WeatherSummary must be deterministic"), Day12Repeat.WeatherSummary.ToString(), Day12First.WeatherSummary.ToString());
	TestEqual(TEXT("March 12 forecast MinTemp must be deterministic"), Day12Repeat.MinTemperatureCelsius, Day12First.MinTemperatureCelsius);

	TSet<FName> JanPresets;
	for (int32 Day = 1; Day <= 20; ++Day)
	{
		FUDSC_WeatherForecastSummary Summary;
		if (TW->BuildWeatherForecastForDate(UDSCLevelTestEnv::MakeDate(2026, 1, Day), false, Summary))
		{
			JanPresets.Add(Summary.PrimaryWeatherPresetId);
		}
	}
	TestTrue(FString::Printf(TEXT("January 2026 forecast must include >= 3 presets (got %d)"), JanPresets.Num()), JanPresets.Num() >= 3);

	const FString GlyphClear = UUDSC_CalendarForecastWidget::ResolveWeatherGlyph(FName(TEXT("Clear_Skies")), EUDSC_WeatherFamily::Clear).ToString();
	const FString GlyphPartly = UUDSC_CalendarForecastWidget::ResolveWeatherGlyph(FName(TEXT("Partly_Cloudy")), EUDSC_WeatherFamily::Cloudy).ToString();
	const FString GlyphOvercast = UUDSC_CalendarForecastWidget::ResolveWeatherGlyph(FName(TEXT("Overcast")), EUDSC_WeatherFamily::Cloudy).ToString();
	const FString GlyphRain = UUDSC_CalendarForecastWidget::ResolveWeatherGlyph(FName(TEXT("Rain_Light")), EUDSC_WeatherFamily::Rain).ToString();
	TestTrue(TEXT("Clear_Skies glyph should contain Chinese char"), UDSCLevelTestEnv::ContainsChineseCharacters(GlyphClear));
	TestTrue(TEXT("Partly_Cloudy glyph should contain Chinese char"), UDSCLevelTestEnv::ContainsChineseCharacters(GlyphPartly));
	TestTrue(TEXT("Overcast glyph should contain Chinese char"), UDSCLevelTestEnv::ContainsChineseCharacters(GlyphOvercast));
	TestTrue(TEXT("Rain_Light glyph should contain Chinese char"), UDSCLevelTestEnv::ContainsChineseCharacters(GlyphRain));

	FUDSC_CalendarDate SpringEvent = UDSCLevelTestEnv::MakeDate(2026, 3, 20);
	SpringEvent.EventId = FName(TEXT("Spring_Opening"));
	SpringEvent.bFixedEvent = true;
	const FString EventZh = TW->ResolveCalendarEventDisplayName(SpringEvent).ToString();
	TestTrue(TEXT("Calendar event Spring_Opening must localize to Chinese"), UDSCLevelTestEnv::ContainsChineseCharacters(EventZh));
	TestNotEqual(TEXT("Localized event name must not stay raw Spring_Opening"), EventZh, FString(TEXT("Spring_Opening")));

	FUDSC_CalendarDate AutumnEvent = UDSCLevelTestEnv::MakeDate(2026, 9, 22);
	AutumnEvent.EventId = FName(TEXT("Autumn_Equinox"));
	AutumnEvent.bFixedEvent = true;
	const FString AutumnEventZh = TW->ResolveCalendarEventDisplayName(AutumnEvent).ToString();
	TestTrue(TEXT("Calendar event Autumn_Equinox must localize to Chinese"), UDSCLevelTestEnv::ContainsChineseCharacters(AutumnEventZh));

	// Verify pedestal/GameState RPC feedback strings localize cleanly while preserving QA assertion tokens
	FActorSpawnParameters PCParams;
	PCParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AUDSC_LevelPlayerController* PC = LevelEnv.World->SpawnActor<AUDSC_LevelPlayerController>(AUDSC_LevelPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, PCParams);
	if (TestNotNull(TEXT("LevelPlayerController should spawn"), PC))
	{
		LevelEnv.World->AddController(PC);
		TestTrue(TEXT("PlayerController must default to Chinese language"), PC->IsUsingChinese());
		const FString AuditZh = LevelEnv.GameState->ExecuteServerAction(EUDSC_PedestalActionType::Climate_Run100RollMarkovAudit);
		TestTrue(TEXT("ExecuteServerAction default feedback should be Chinese"), UDSCLevelTestEnv::ContainsChineseCharacters(AuditZh));
		TestTrue(TEXT("ExecuteServerAction must preserve DirectClear->PrecipViolations= token"), AuditZh.Contains(TEXT("DirectClear->PrecipViolations=")));

		const FString BindZh = LevelEnv.GameState->ExecuteServerAction(EUDSC_PedestalActionType::Profile_Run26FieldBindingAudit);
		TestTrue(TEXT("Binding audit Chinese feedback must preserve Bound=27 / 27"), BindZh.Contains(TEXT("Bound=27 / 27")));

		PC->ToggleDisplayLanguage();
		TestFalse(TEXT("[L] toggle must switch PlayerController to English"), PC->IsUsingChinese());
		const FString AuditEn = LevelEnv.GameState->ExecuteServerAction(EUDSC_PedestalActionType::Climate_Run100RollMarkovAudit);
		TestFalse(TEXT("ExecuteServerAction in English mode should not contain Chinese characters"), UDSCLevelTestEnv::ContainsChineseCharacters(AuditEn));
		TestTrue(TEXT("ExecuteServerAction in English mode must preserve DirectClear->PrecipViolations="), AuditEn.Contains(TEXT("DirectClear->PrecipViolations=")));

		PC->ToggleDisplayLanguage();
		TestTrue(TEXT("Second [L] toggle must restore Chinese mode"), PC->IsUsingChinese());
	}

	return true;
}

// ============================================================================
// TEST 9: Zones 2..8 & Exhibits Default to Chinese + [L] Toggle (Issue 2)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_LevelZones2To8ChineseAndToggleTest,
	"UDSController.Level.Zones2To8ChineseByDefaultAndToggle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FUDSC_LevelZones2To8ChineseAndToggleTest::RunTest(const FString& Parameters)
{
	UDSCLevelTestEnv::FScopedLevelTestWorld LevelEnv;
	if (!TestTrue(TEXT("Level test world & GameState should initialize"), LevelEnv.World != nullptr && LevelEnv.GameState != nullptr)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AUDSC_LevelPlayerController* PC = LevelEnv.World->SpawnActor<AUDSC_LevelPlayerController>(AUDSC_LevelPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	AUDSC_LevelArenaBuilder* Builder = LevelEnv.World->SpawnActor<AUDSC_LevelArenaBuilder>(AUDSC_LevelArenaBuilder::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("PlayerController should spawn"), PC) || !TestNotNull(TEXT("ArenaBuilder should spawn"), Builder)) return false;

	LevelEnv.World->AddController(PC);
	Builder->BuildShowcaseArena();

	// Simulate BeginPlay on spawned exhibits BEFORE any RefreshArenaLanguage call to catch constructor/BeginPlay regressions
	for (AUDSC_LevelSignboard* Sign : Builder->GetSpawnedSignboards()) if (Sign) Sign->DispatchBeginPlay();
	for (AUDSC_LevelInteractPedestal* Ped : Builder->GetSpawnedPedestals()) if (Ped) Ped->DispatchBeginPlay();
	for (AUDSC_LevelTeleportPillar* Pillar : Builder->GetSpawnedTeleportPillars()) if (Pillar) Pillar->DispatchBeginPlay();
	for (AUDSC_LevelBedExhibitActor* Bed : Builder->GetSpawnedBeds()) if (Bed) Bed->DispatchBeginPlay();
	if (AUDSC_LevelClockEventTower* Tower = Builder->GetSpawnedClockTower()) Tower->DispatchBeginPlay();
	if (AUDSC_LevelShelterPavilion* Pavilion = Builder->GetSpawnedShelterPavilion()) { Pavilion->DispatchBeginPlay(); Pavilion->Tick(0.1f); }
	if (AUDSC_LevelCropPlotActor* Crop = Builder->GetSpawnedCropPlot()) Crop->DispatchBeginPlay();
	if (AUDSC_LevelThermalPadActor* Frost = Builder->GetSpawnedFrostPad()) Frost->DispatchBeginPlay();
	if (AUDSC_LevelThermalPadActor* Heat = Builder->GetSpawnedHeatPad()) Heat->DispatchBeginPlay();
	if (AUDSC_LevelFireBrazierActor* OutBrazier = Builder->GetSpawnedOutdoorBrazier()) OutBrazier->DispatchBeginPlay();
	if (AUDSC_LevelFireBrazierActor* InBrazier = Builder->GetSpawnedShelteredBrazier()) InBrazier->DispatchBeginPlay();
	if (AUDSC_LevelMockEnvironmentActor* MockRig = Builder->GetSpawnedMockEnvironmentRig()) MockRig->DispatchBeginPlay();

	// Check Zones 0..8 teleport labels
	for (int32 ZoneIdx = 0; ZoneIdx <= 8; ++ZoneIdx)
	{
		FString Zh, En;
		AUDSC_LevelArenaBuilder::GetZoneTeleportTransform(ZoneIdx, Zh, En);
		TestTrue(FString::Printf(TEXT("Zone %d teleport labelZh must be Chinese"), ZoneIdx), UDSCLevelTestEnv::ContainsChineseCharacters(Zh));
		TestFalse(FString::Printf(TEXT("Zone %d teleport labelEn must not contain Chinese"), ZoneIdx), UDSCLevelTestEnv::ContainsChineseCharacters(En));
	}

	// Check Signboards 2..7 default Chinese
	int32 Zone2PlusSignCount = 0;
	for (AUDSC_LevelSignboard* Sign : Builder->GetSpawnedSignboards())
	{
		if (!Sign || !Sign->HeaderTextComp || !Sign->BodyTextComp) continue;
		if (Sign->ZoneIndex >= 2)
		{
			++Zone2PlusSignCount;
			TestTrue(FString::Printf(TEXT("Zone %d Signboard Header must be Chinese by default"), Sign->ZoneIndex), UDSCLevelTestEnv::ContainsChineseCharacters(Sign->HeaderTextComp->Text.ToString()));
			TestTrue(FString::Printf(TEXT("Zone %d Signboard Body must be Chinese by default"), Sign->ZoneIndex), UDSCLevelTestEnv::ContainsChineseCharacters(Sign->BodyTextComp->Text.ToString()));
		}
	}
	TestEqual(TEXT("Zones 2..7 must have 6 signboards"), Zone2PlusSignCount, 6);

	// Check Pedestals in Zones 2..7 default Chinese
	int32 Zone2PlusPedCount = 0;
	for (AUDSC_LevelInteractPedestal* Ped : Builder->GetSpawnedPedestals())
	{
		if (!Ped || !Ped->TitleTextComp || !Ped->DescTextComp) continue;
		const int32 PedZone = UUDSC_LevelHUDWidget::DetectZoneIndexAtLocation(Ped->GetActorLocation());
		if (PedZone >= 2)
		{
			++Zone2PlusPedCount;
			TestTrue(FString::Printf(TEXT("Zone %d Pedestal Title must be Chinese by default"), PedZone), UDSCLevelTestEnv::ContainsChineseCharacters(Ped->TitleTextComp->Text.ToString()));
			TestTrue(FString::Printf(TEXT("Zone %d Pedestal Desc must be Chinese by default"), PedZone), UDSCLevelTestEnv::ContainsChineseCharacters(Ped->DescTextComp->Text.ToString()));
		}
	}
	TestTrue(TEXT("Zones 2..7 must contain >= 40 pedestals"), Zone2PlusPedCount >= 40);

	// Check TeleportPillars (including Zone 8 observatory return pillar & Zones 2..7 return pillars)
	for (AUDSC_LevelTeleportPillar* Pillar : Builder->GetSpawnedTeleportPillars())
	{
		if (!Pillar || !Pillar->LabelTextComp) continue;
		TestTrue(FString::Printf(TEXT("TeleportPillar (TargetZone=%d) label must be Chinese by default"), Pillar->TargetZoneIndex), UDSCLevelTestEnv::ContainsChineseCharacters(Pillar->LabelTextComp->Text.ToString()));
	}

	// Check Zone 2 ClockTower, Zone 4 MockRig, Zone 5 Pavilion/CropPlot/ThermalPads/Braziers
	if (AUDSC_LevelClockEventTower* Tower = Builder->GetSpawnedClockTower())
	{
		TestTrue(TEXT("Zone 2 ClockTower telemetry must be Chinese by default"), UDSCLevelTestEnv::ContainsChineseCharacters(Tower->TelemetryTextComp->Text.ToString()));
	}
	if (AUDSC_LevelMockEnvironmentActor* MockRig = Builder->GetSpawnedMockEnvironmentRig())
	{
		TestTrue(TEXT("Zone 4 MockEnvironmentRig must be Chinese by default"), UDSCLevelTestEnv::ContainsChineseCharacters(MockRig->InfoTextComp->Text.ToString()));
	}
	if (AUDSC_LevelShelterPavilion* Pavilion = Builder->GetSpawnedShelterPavilion())
	{
		TestTrue(TEXT("Zone 5 ShelterPavilion live label must be Chinese by default"), UDSCLevelTestEnv::ContainsChineseCharacters(Pavilion->PavilionLabelTextComp->Text.ToString()));
	}
	if (AUDSC_LevelCropPlotActor* Crop = Builder->GetSpawnedCropPlot())
	{
		TestTrue(TEXT("Zone 5 CropPlot info must be Chinese by default"), UDSCLevelTestEnv::ContainsChineseCharacters(Crop->PlotInfoTextComp->Text.ToString()));
	}
	if (AUDSC_LevelThermalPadActor* Frost = Builder->GetSpawnedFrostPad())
	{
		TestTrue(TEXT("Zone 5 FrostPad label must be Chinese by default"), UDSCLevelTestEnv::ContainsChineseCharacters(Frost->PadLabelTextComp->Text.ToString()));
	}
	if (AUDSC_LevelThermalPadActor* Heat = Builder->GetSpawnedHeatPad())
	{
		TestTrue(TEXT("Zone 5 HeatPad label must be Chinese by default"), UDSCLevelTestEnv::ContainsChineseCharacters(Heat->PadLabelTextComp->Text.ToString()));
	}
	if (AUDSC_LevelFireBrazierActor* OutBrazier = Builder->GetSpawnedOutdoorBrazier())
	{
		TestTrue(TEXT("Zone 5 OutdoorBrazier label must be Chinese by default"), UDSCLevelTestEnv::ContainsChineseCharacters(OutBrazier->BrazierStatusTextComp->Text.ToString()));
	}
	if (AUDSC_LevelFireBrazierActor* InBrazier = Builder->GetSpawnedShelteredBrazier())
	{
		TestTrue(TEXT("Zone 5 ShelteredBrazier label must be Chinese by default"), UDSCLevelTestEnv::ContainsChineseCharacters(InBrazier->BrazierStatusTextComp->Text.ToString()));
	}

	// Verify [L] Toggle switches Zones 2..8 exhibits cleanly to English and back to Chinese
	PC->ToggleDisplayLanguage();
	TestFalse(TEXT("[L] toggle must put PC into English mode"), PC->IsUsingChinese());
	if (AUDSC_LevelClockEventTower* Tower = Builder->GetSpawnedClockTower())
	{
		TestFalse(TEXT("Zone 2 ClockTower must flip to English on [L]"), UDSCLevelTestEnv::ContainsChineseCharacters(Tower->TelemetryTextComp->Text.ToString()));
	}
	if (AUDSC_LevelShelterPavilion* Pavilion = Builder->GetSpawnedShelterPavilion())
	{
		Pavilion->Tick(0.1f);
		TestFalse(TEXT("Zone 5 ShelterPavilion Tick readout must stay English after [L]"), UDSCLevelTestEnv::ContainsChineseCharacters(Pavilion->PavilionLabelTextComp->Text.ToString()));
	}
	if (AUDSC_LevelCropPlotActor* Crop = Builder->GetSpawnedCropPlot())
	{
		TestFalse(TEXT("Zone 5 CropPlot must flip to English on [L]"), UDSCLevelTestEnv::ContainsChineseCharacters(Crop->PlotInfoTextComp->Text.ToString()));
	}

	PC->ToggleDisplayLanguage();
	TestTrue(TEXT("Second [L] toggle must restore Chinese mode"), PC->IsUsingChinese());
	if (AUDSC_LevelClockEventTower* Tower = Builder->GetSpawnedClockTower())
	{
		TestTrue(TEXT("Zone 2 ClockTower must restore Chinese on second [L]"), UDSCLevelTestEnv::ContainsChineseCharacters(Tower->TelemetryTextComp->Text.ToString()));
	}

	return true;
}

// ============================================================================
// TEST 10: Teleport Pillars & Zone Jump 0..8 + L_UDSC_Showcase Map Check (Issue 3)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_LevelTeleportPillars0To8Test,
	"UDSController.Level.TeleportPillarsAndZoneJump0To8",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FUDSC_LevelTeleportPillars0To8Test::RunTest(const FString& Parameters)
{
	UDSCLevelTestEnv::FScopedLevelTestWorld LevelEnv;
	if (!TestTrue(TEXT("Level test world & GameState should initialize"), LevelEnv.World != nullptr && LevelEnv.GameState != nullptr)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AUDSC_LevelArenaBuilder* Builder = LevelEnv.World->SpawnActor<AUDSC_LevelArenaBuilder>(AUDSC_LevelArenaBuilder::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	AUDSC_LevelPlayerController* PC = LevelEnv.World->SpawnActor<AUDSC_LevelPlayerController>(AUDSC_LevelPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("ArenaBuilder should spawn"), Builder) || !TestNotNull(TEXT("PlayerController should spawn"), PC)) return false;

	Builder->BuildShowcaseArena();
	AUDSC_LevelCharacter* Pawn = LevelEnv.World->SpawnActor<AUDSC_LevelCharacter>(AUDSC_LevelCharacter::StaticClass(), FVector(-220.0f, 0.0f, 120.0f), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("LevelCharacter should spawn"), Pawn)) return false;
	PC->Possess(Pawn);

	const TArray<TObjectPtr<AUDSC_LevelTeleportPillar>>& Pillars = Builder->GetSpawnedTeleportPillars();
	TestEqual(TEXT("Showcase must spawn 16 TeleportPillars"), Pillars.Num(), 16);

	// 1. Verify arrival points 0..8 resolve to Zones 0..8 and have >= 400 UU clearance from ALL 16 TeleportPillars (no return-pillar bounce-back)
	TSet<int32> CoveredTargetZones;
	for (int32 ZoneIdx = 0; ZoneIdx <= 8; ++ZoneIdx)
	{
		FString Zh, En;
		const FTransform Dest = AUDSC_LevelArenaBuilder::GetZoneTeleportTransform(ZoneIdx, Zh, En);
		TestEqual(FString::Printf(TEXT("Arrival transform Zone %d must classify into Zone %d"), ZoneIdx, ZoneIdx),
			UUDSC_LevelHUDWidget::DetectZoneIndexAtLocation(Dest.GetLocation()), ZoneIdx);

		for (AUDSC_LevelTeleportPillar* Pillar : Pillars)
		{
			if (!Pillar) continue;
			CoveredTargetZones.Add(Pillar->TargetZoneIndex);
			const float OverlapRadius = Pillar->OverlapSphere ? Pillar->OverlapSphere->GetScaledSphereRadius() : 110.0f;
			const float MinSafeClearance = OverlapRadius + 290.0f;
			const float Dist = FVector::Dist(Dest.GetLocation(), Pillar->GetActorLocation());
			TestTrue(
				FString::Printf(TEXT("Zone %d arrival must clear TeleportPillar(%d) by >= %.0f UU (actual=%.1f)"), ZoneIdx, Pillar->TargetZoneIndex, MinSafeClearance, Dist),
				Dist >= MinSafeClearance);
		}
	}

	for (int32 ZoneIdx = 0; ZoneIdx <= 8; ++ZoneIdx)
	{
		TestTrue(FString::Printf(TEXT("TeleportPillars must cover Zone %d"), ZoneIdx), CoveredTargetZones.Contains(ZoneIdx));
	}

	// 2. Test TeleportToZoneByIndex for every Zone 1..8 and back to 0
	for (int32 ZoneIdx = 1; ZoneIdx <= 8; ++ZoneIdx)
	{
		FString Zh, En;
		const FVector ExpectedLoc = AUDSC_LevelArenaBuilder::GetZoneTeleportTransform(ZoneIdx, Zh, En).GetLocation();
		PC->TeleportToZoneByIndex(ZoneIdx);
		const float Err = FVector::Dist(Pawn->GetActorLocation(), ExpectedLoc);
		TestTrue(FString::Printf(TEXT("TeleportToZoneByIndex(%d) must move Pawn to Zone %d (err=%.1f)"), ZoneIdx, ZoneIdx, Err), Err < 60.0f);
		TestEqual(FString::Printf(TEXT("After TeleportToZoneByIndex(%d), DetectZoneIndexAtLocation must equal %d"), ZoneIdx, ZoneIdx),
			UUDSC_LevelHUDWidget::DetectZoneIndexAtLocation(Pawn->GetActorLocation()), ZoneIdx);
	}
	PC->TeleportToZoneByIndex(0);
	TestEqual(TEXT("TeleportToZoneByIndex(0) must return Pawn to Zone 0"),
		UUDSC_LevelHUDWidget::DetectZoneIndexAtLocation(Pawn->GetActorLocation()), 0);

	// 3. Simulate Pillar->Interact(PC) on all 16 pillars (outgoing 1..8 and return 0)
	for (AUDSC_LevelTeleportPillar* Pillar : Pillars)
	{
		if (!Pillar) continue;
		const int32 TargetZone = Pillar->TargetZoneIndex;
		// Even if client-side TargetLocation were stale, TargetZoneIndex routes accurately via TeleportToZoneByIndex
		Pillar->TargetLocation = FVector(0.0f, 0.0f, 120.0f);
		Pillar->Interact(PC);
		TestEqual(
			FString::Printf(TEXT("Pillar->Interact targeting Zone %d must land Pawn in Zone %d (not Zone 0 fallback)"), TargetZone, TargetZone),
			UUDSC_LevelHUDWidget::DetectZoneIndexAtLocation(Pawn->GetActorLocation()), TargetZone);
	}

	// 4. Inspect L_UDSC_Showcase.umap on disk read-only to verify ArenaBuilder auto-build wiring stays intact
	const FString MapPkgPath = TEXT("/UDSController/UDSCLevel/L_UDSC_Showcase");
	if (TestTrue(TEXT("L_UDSC_Showcase.umap must exist"), FPackageName::DoesPackageExist(MapPkgPath)))
	{
		UPackage* MapPkg = LoadPackage(nullptr, *MapPkgPath, LOAD_None);
		UWorld* MapWorld = MapPkg ? UWorld::FindWorldInPackage(MapPkg) : nullptr;
		if (TestNotNull(TEXT("L_UDSC_Showcase must load a valid UWorld"), MapWorld))
		{
			int32 BuilderCount = 0;
			bool bBuilderAutoBuilds = false;
			for (TActorIterator<AUDSC_LevelArenaBuilder> It(MapWorld); It; ++It)
			{
				if (IsValid(*It))
				{
					++BuilderCount;
					if (It->bAutoBuildOnBeginPlay) bBuilderAutoBuilds = true;
				}
			}
			TestEqual(TEXT("L_UDSC_Showcase must contain 1 AUDSC_LevelArenaBuilder"), BuilderCount, 1);
			TestTrue(TEXT("Baked L_UDSC_Showcase ArenaBuilder must have bAutoBuildOnBeginPlay=true"), bBuilderAutoBuilds);
			TestFalse(TEXT("Inspecting L_UDSC_Showcase must not dirty the map package"), MapPkg->IsDirty());
		}
	}

	return true;
}

// ============================================================================
// TEST 11: ControlCenter Compact Header/TopBar & 720p Modal Layout (Issue 4)
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_LevelControlCenterCompactLayoutTest,
	"UDSController.Level.ControlCenterCompactTopBarAnd720pLayout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FUDSC_LevelControlCenterCompactLayoutTest::RunTest(const FString& Parameters)
{
	UDSCLevelTestEnv::FScopedLevelTestWorld LevelEnv;
	if (!TestTrue(TEXT("Level test world & GameState should initialize"), LevelEnv.World != nullptr && LevelEnv.GameState != nullptr)) return false;

	UUDSC_LevelControlCenterWidget* CC = CreateWidget<UUDSC_LevelControlCenterWidget>(LevelEnv.GameInstance);
	UUDSC_LevelHUDWidget* HUD = CreateWidget<UUDSC_LevelHUDWidget>(LevelEnv.GameInstance);
	UUDSC_LevelCalendarForecastWidget* ForecastModal = CreateWidget<UUDSC_LevelCalendarForecastWidget>(LevelEnv.GameInstance);
	UUDSC_LevelWeatherSettingsWidget* SettingsModal = CreateWidget<UUDSC_LevelWeatherSettingsWidget>(LevelEnv.GameInstance);
	if (!TestNotNull(TEXT("ControlCenterWidget should construct"), CC)
		|| !TestNotNull(TEXT("HUDWidget should construct"), HUD)
		|| !TestNotNull(TEXT("CalendarForecastModal should construct"), ForecastModal)
		|| !TestNotNull(TEXT("WeatherSettingsModal should construct"), SettingsModal))
	{
		return false;
	}

	CC->TakeWidget();
	HUD->TakeWidget();
	ForecastModal->TakeWidget();
	SettingsModal->TakeWidget();
	CC->RefreshLanguage(true);
	CC->RefreshControlCenterData();
	HUD->RefreshLanguage(true);

	TestTrue(TEXT("ControlCenter must default to Chinese"), CC->IsUsingChinese());

	UTextBlock* HeaderTitle = CC->GetHeaderTitleTextBlock();
	if (TestNotNull(TEXT("HeaderTitleTextBlock must exist"), HeaderTitle))
	{
		TestFalse(TEXT("HeaderTitleText must set AutoWrapText=false so it never wraps vertically"), HeaderTitle->GetAutoWrapText());
		TestTrue(TEXT("HeaderTitleText must display Chinese by default"), UDSCLevelTestEnv::ContainsChineseCharacters(HeaderTitle->GetText().ToString()));
	}

	USizeBox* TopBar = CC->GetTopBarWidget();
	USizeBox* TelemetryBox = CC->GetTelemetryBoxWidget();
	USizeBox* ZoneJumpBar = CC->GetZoneJumpBarWidget();
	USizeBox* TabBar = CC->GetTabBarWidget();
	if (TestNotNull(TEXT("TopBar SizeBox must exist"), TopBar)
		&& TestNotNull(TEXT("Telemetry SizeBox must exist"), TelemetryBox)
		&& TestNotNull(TEXT("ZoneJumpBar SizeBox must exist"), ZoneJumpBar)
		&& TestNotNull(TEXT("TabBar SizeBox must exist"), TabBar))
	{
		TestTrue(FString::Printf(TEXT("TopBar MaxDesiredHeight must be clamped <= 48 (actual=%.1f)"), TopBar->GetMaxDesiredHeight()),
			TopBar->IsMaxDesiredHeightOverride() && TopBar->GetMaxDesiredHeight() > 0.0f && TopBar->GetMaxDesiredHeight() <= 48.0f);
		TestTrue(FString::Printf(TEXT("TelemetryBox MaxDesiredHeight must be clamped <= 112 (actual=%.1f)"), TelemetryBox->GetMaxDesiredHeight()),
			TelemetryBox->IsMaxDesiredHeightOverride() && TelemetryBox->GetMaxDesiredHeight() > 0.0f && TelemetryBox->GetMaxDesiredHeight() <= 112.0f);
		TestTrue(FString::Printf(TEXT("ZoneJumpBar MaxDesiredHeight must be clamped <= 40 (actual=%.1f)"), ZoneJumpBar->GetMaxDesiredHeight()),
			ZoneJumpBar->IsMaxDesiredHeightOverride() && ZoneJumpBar->GetMaxDesiredHeight() > 0.0f && ZoneJumpBar->GetMaxDesiredHeight() <= 40.0f);
		TestTrue(FString::Printf(TEXT("TabBar MaxDesiredHeight must be clamped <= 44 (actual=%.1f)"), TabBar->GetMaxDesiredHeight()),
			TabBar->IsMaxDesiredHeightOverride() && TabBar->GetMaxDesiredHeight() > 0.0f && TabBar->GetMaxDesiredHeight() <= 44.0f);

		const float TotalHeaderChromeHeight =
			TopBar->GetMaxDesiredHeight() + TelemetryBox->GetMaxDesiredHeight() + ZoneJumpBar->GetMaxDesiredHeight() + TabBar->GetMaxDesiredHeight();
		TestTrue(
			FString::Printf(TEXT("Combined upper chrome height must stay <= 240px so lower tabs have >= 480px at 720p (actual=%.1f)"), TotalHeaderChromeHeight),
			TotalHeaderChromeHeight <= 240.0f);
	}

	if (TestNotNull(TEXT("ContentTabSwitcher must exist"), CC->GetContentTabSwitcher()))
	{
		TestTrue(TEXT("ControlCenter must have >= 6 tab pages"), CC->GetContentTabSwitcher()->GetNumWidgets() >= 6);
	}

	// Verify Forecast & Settings ModalCards use stretched responsive anchors so they never clip off-screen at 720p
	UBorder* ForecastCard = ForecastModal->GetModalCard();
	if (TestNotNull(TEXT("Forecast ModalCard must exist"), ForecastCard))
	{
		UCanvasPanelSlot* Slot = Cast<UCanvasPanelSlot>(ForecastCard->Slot);
		if (TestNotNull(TEXT("Forecast ModalCard must reside in a CanvasPanelSlot"), Slot))
		{
			const FAnchors A = Slot->GetAnchors();
			TestTrue(TEXT("Forecast ModalCard must use stretched anchors for 720p responsiveness"),
				A.Minimum.X <= 0.15f && A.Maximum.X >= 0.85f && A.Minimum.Y <= 0.15f && A.Maximum.Y >= 0.85f);
		}
	}
	bool bHasForecastCardsScrollBox = false;
	if (ForecastModal->WidgetTree)
	{
		ForecastModal->WidgetTree->ForEachWidget([&](UWidget* W)
		{
			if (Cast<UScrollBox>(W)) bHasForecastCardsScrollBox = true;
		});
	}
	TestTrue(TEXT("CalendarForecastModal must wrap forecast cards in a UScrollBox for 720p vertical overflow safety"), bHasForecastCardsScrollBox);

	UBorder* SettingsCard = SettingsModal->GetModalCard();
	if (TestNotNull(TEXT("Settings ModalCard must exist"), SettingsCard))
	{
		UCanvasPanelSlot* Slot = Cast<UCanvasPanelSlot>(SettingsCard->Slot);
		if (TestNotNull(TEXT("Settings ModalCard must reside in a CanvasPanelSlot"), Slot))
		{
			const FAnchors A = Slot->GetAnchors();
			TestTrue(TEXT("Settings ModalCard must use stretched anchors for 720p responsiveness"),
				A.Minimum.X <= 0.25f && A.Maximum.X >= 0.75f && A.Minimum.Y <= 0.25f && A.Maximum.Y >= 0.75f);
		}
	}

	// Real Slate Prepass verification at 720p viewport constraints (1280x720)
	if (FSlateApplication::IsInitialized() && TopBar && TelemetryBox && ZoneJumpBar && TabBar)
	{
		TSharedRef<SWidget> CCSlate = CC->TakeWidget();
		CCSlate->SlatePrepass(1.0f);
		const float TopBarH = TopBar->TakeWidget()->GetDesiredSize().Y;
		const float TelemetryH = TelemetryBox->TakeWidget()->GetDesiredSize().Y;
		const float ZoneBarH = ZoneJumpBar->TakeWidget()->GetDesiredSize().Y;
		const float TabBarH = TabBar->TakeWidget()->GetDesiredSize().Y;
		const float MeasuredChromeH = TopBarH + TelemetryH + ZoneBarH + TabBarH;
		TestTrue(
			FString::Printf(TEXT("Measured Slate Prepass chrome height must fit 720p comfortably (<= 240px, actual=%.1f)"), MeasuredChromeH),
			MeasuredChromeH > 0.0f && MeasuredChromeH <= 240.0f);

		TSharedRef<SWidget> ForecastSlate = ForecastModal->TakeWidget();
		ForecastModal->OpenForCurrentDate();
		ForecastSlate->SlatePrepass(1.0f);
		const FVector2D ForecastDesired = ForecastCard ? ForecastCard->TakeWidget()->GetDesiredSize() : ForecastSlate->GetDesiredSize();
		TestTrue(
			FString::Printf(TEXT("ForecastModal card SlatePrepass desired size must be finite and positive (actual=%.1fx%.1f)"), ForecastDesired.X, ForecastDesired.Y),
			FMath::IsFinite(ForecastDesired.X) && FMath::IsFinite(ForecastDesired.Y) && ForecastDesired.X > 0.0f && ForecastDesired.Y > 0.0f);

		TSharedRef<SWidget> SettingsSlate = SettingsModal->TakeWidget();
		SettingsSlate->SlatePrepass(1.0f);
		const FVector2D SettingsDesired = SettingsCard ? SettingsCard->TakeWidget()->GetDesiredSize() : SettingsSlate->GetDesiredSize();
		TestTrue(
			FString::Printf(TEXT("SettingsModal card SlatePrepass desired size must be finite and positive (actual=%.1fx%.1f)"), SettingsDesired.X, SettingsDesired.Y),
			FMath::IsFinite(SettingsDesired.X) && FMath::IsFinite(SettingsDesired.Y) && SettingsDesired.X > 0.0f && SettingsDesired.Y > 0.0f);
	}

	return true;
}

// ============================================================================
// TEST 12: Remediation Regressions ([CRIT-09], [CRIT-10], [CRIT-12], [CRIT-13], [MAJ-35], [MAJ-37])
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_LevelRemediationRegressionsTest,
	"UDSController.Level.RemediationRegressions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FUDSC_LevelRemediationRegressionsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UDSCLevelTestEnv::FScopedLevelTestWorld Env;
	if (!TestNotNull(TEXT("World should be valid"), Env.World) || !TestNotNull(TEXT("GameState should be valid"), Env.GameState)) return false;

	AUDSC_LevelGameState* GS = Env.GameState;
	UUDSC_TimeWeatherComponent* TW = GS->GetTimeWeatherComponent();
	if (!TestNotNull(TEXT("TimeWeatherComponent should be valid"), TW)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AUDSC_LevelArenaBuilder* Builder = Env.World->SpawnActor<AUDSC_LevelArenaBuilder>(
		AUDSC_LevelArenaBuilder::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("ArenaBuilder should spawn"), Builder)) return false;
	Builder->BuildShowcaseArena();

	// 1. [CRIT-09] Fallback Sky: Noon = Day (sun above horizon, light shining downward), Midnight = Night
	if (GS->IsRealUDSCurrentlyActive() || GS->IsPreferringRealUDS())
	{
		GS->ToggleSkyDriverModeAuthoritative();
	}
	AUDSC_LevelFallbackSkyActor* FallbackSky = nullptr;
	for (TActorIterator<AUDSC_LevelFallbackSkyActor> It(Env.World); It; ++It)
	{
		if (IsValid(*It)) { FallbackSky = *It; break; }
	}
	if (TestNotNull(TEXT("[CRIT-09] FallbackSky actor must exist"), FallbackSky)
		&& TestNotNull(TEXT("[CRIT-09] SunLightComp must exist"), FallbackSky->SunLightComp.Get())
		&& TestNotNull(TEXT("[CRIT-09] SunOrbVisualMesh must exist"), FallbackSky->SunOrbVisualMesh.Get()))
	{
		TW->ServerSetWeatherByPresetId(FName(TEXT("Clear_Skies")), 0.0f);
		TW->ServerSetClockWindow(0.0f, 2400.0f, false, 1200.0f, 10.0f);
		TW->ServerSetTimeOfDay(1200.0f);
		FallbackSky->SyncSkyToCurrentTimeAndWeather(0.0f, true);
		TestTrue(
			FString::Printf(TEXT("[CRIT-09] Noon (12:00) must produce daytime SunLight intensity > 5.0 (actual=%.2f)"), FallbackSky->SunLightComp->Intensity),
			FallbackSky->SunLightComp->Intensity > 5.0f);
		TestTrue(TEXT("[CRIT-09] Noon (12:00) must display SunOrbVisualMesh above horizon"),
			FallbackSky->SunOrbVisualMesh->IsVisible() && FallbackSky->SunOrbVisualMesh->GetComponentLocation().Z > 600.0f);
		TestTrue(
			FString::Printf(TEXT("[CRIT-09] Noon SunLight forward vector must point downward (Z=%.3f < -0.1)"), FallbackSky->SunLightComp->GetForwardVector().Z),
			FallbackSky->SunLightComp->GetForwardVector().Z < -0.1f);

		TW->ServerSetTimeOfDay(0.0f);
		FallbackSky->SyncSkyToCurrentTimeAndWeather(0.0f, true);
		TestTrue(
			FString::Printf(TEXT("[CRIT-09] Midnight (00:00) must produce nighttime intensity < 3.0 (actual=%.2f)"), FallbackSky->SunLightComp->Intensity),
			FallbackSky->SunLightComp->Intensity < 3.0f);
		TestFalse(TEXT("[CRIT-09] Midnight (00:00) must hide SunOrbVisualMesh below horizon"), FallbackSky->SunOrbVisualMesh->IsVisible());
	}

	// 2. [CRIT-10] Client Arena Language Refresh via TActorIterator + Per-Caller Feedback Language
	AUDSC_LevelArenaBuilder* EmptyClientBuilder = Env.World->SpawnActor<AUDSC_LevelArenaBuilder>(
		AUDSC_LevelArenaBuilder::StaticClass(), FVector(0.0f, 0.0f, -500.0f), FRotator::ZeroRotator, SpawnParams);
	if (TestNotNull(TEXT("[CRIT-10] Empty client-like ArenaBuilder should spawn"), EmptyClientBuilder))
	{
		EmptyClientBuilder->RefreshArenaLanguage(false);
		if (AUDSC_LevelClockEventTower* Tower = Builder->GetSpawnedClockTower())
		{
			TestFalse(TEXT("[CRIT-10] Empty client ArenaBuilder must still flip world exhibits to English via TActorIterator"),
				UDSCLevelTestEnv::ContainsChineseCharacters(Tower->TelemetryTextComp->Text.ToString()));
		}
		AUDSC_LevelArenaBuilder::RefreshWorldArenaLanguage(Env.World, true);
		if (AUDSC_LevelClockEventTower* Tower = Builder->GetSpawnedClockTower())
		{
			TestTrue(TEXT("[CRIT-10] RefreshWorldArenaLanguage(true) must restore Chinese on world exhibits"),
				UDSCLevelTestEnv::ContainsChineseCharacters(Tower->TelemetryTextComp->Text.ToString()));
		}
		EmptyClientBuilder->Destroy();
	}

	AUDSC_LevelPlayerController* HostPC = Env.World->SpawnActor<AUDSC_LevelPlayerController>(
		AUDSC_LevelPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (TestNotNull(TEXT("HostPC should spawn"), HostPC))
	{
		Env.World->AddController(HostPC);
		TestTrue(TEXT("HostPC defaults to Chinese"), HostPC->IsUsingChinese());
		const FString ExplicitEnglishResult = GS->ExecuteServerAction(EUDSC_PedestalActionType::Climate_Run100RollMarkovAudit, false);
		TestFalse(TEXT("[CRIT-10] Explicit English caller override must return English even while HostPC is Chinese"),
			UDSCLevelTestEnv::ContainsChineseCharacters(ExplicitEnglishResult));
		const FString ExplicitChineseResult = GS->ExecuteServerAction(EUDSC_PedestalActionType::Climate_Run100RollMarkovAudit, true);
		TestTrue(TEXT("[CRIT-10] Explicit Chinese caller override must return Chinese"),
			UDSCLevelTestEnv::ContainsChineseCharacters(ExplicitChineseResult));
	}

	// 3. [MAJ-35] Zone 0 Open Sky: Neither ObservatoryDeck nor Pedestal InteractSphere falsely shelters Zone 0
	GS->ExecuteServerAction(EUDSC_PedestalActionType::Sensor_ForceRainStormForShelterTest);
	AUDSC_LevelCharacter* Zone0Char = Env.World->SpawnActor<AUDSC_LevelCharacter>(
		AUDSC_LevelCharacter::StaticClass(), FVector(-220.0f, 0.0f, 120.0f), FRotator::ZeroRotator, SpawnParams);
	if (TestNotNull(TEXT("[MAJ-35] Zone 0 test character should spawn"), Zone0Char))
	{
		Zone0Char->bMockSensorActive = false;
		TArray<FVector> Zone0SamplePoints;
		Zone0SamplePoints.Add(FVector(-220.0f, 0.0f, 120.0f));
		for (APlayerStart* PS : Builder->GetSpawnedPlayerStarts())
		{
			if (IsValid(PS)) Zone0SamplePoints.Add(PS->GetActorLocation());
		}
		for (const FVector& Pt : Zone0SamplePoints)
		{
			Zone0Char->SetActorLocation(Pt);
			Zone0Char->UpdateLiveWeatherSensorStatus();
			FUDSC_LocalWeatherSample Sample;
			const bool bOk = Zone0Char->GetWeatherSensorComponent()->SampleLocalWeather(Sample, true);
			TestTrue(
				FString::Printf(TEXT("[MAJ-35] Zone 0 open plaza at (%.0f,%.0f,%.0f) must report outdoor InteriorAlpha<=0.05 (actual=%.2f) & DirectRainHit>0.5 (actual=%.2f)"),
					Pt.X, Pt.Y, Pt.Z, Sample.InteriorAlpha, Sample.DirectRainHit),
				bOk && Sample.bValid && Sample.InteriorAlpha <= 0.05f && Sample.DirectRainHit > 0.5f);
		}
		Zone0Char->Destroy();
	}

	// 4. [MAJ-37] Zone 1 Bed Exhibits have distinct valid PlacedObjectIds and BedIndices 1 & 2
	const TArray<TObjectPtr<AUDSC_LevelBedExhibitActor>>& Beds = Builder->GetSpawnedBeds();
	TestEqual(TEXT("[MAJ-37] Zone 1 must spawn 2 Bed exhibits"), Beds.Num(), 2);
	if (Beds.Num() >= 2 && TestNotNull(TEXT("Bed 0 valid"), Beds[0].Get()) && TestNotNull(TEXT("Bed 1 valid"), Beds[1].Get()))
	{
		TestEqual(TEXT("[MAJ-37] Bed 0 index must be 1"), Beds[0]->BedIndex, 1);
		TestEqual(TEXT("[MAJ-37] Bed 1 index must be 2"), Beds[1]->BedIndex, 2);
		TestTrue(TEXT("[MAJ-37] Bed 0 PlacedObjectId must be valid"), Beds[0]->GetPlacedObjectId().IsValid());
		TestTrue(TEXT("[MAJ-37] Bed 1 PlacedObjectId must be valid"), Beds[1]->GetPlacedObjectId().IsValid());
		TestNotEqual(TEXT("[MAJ-37] Bed 0 and Bed 1 PlacedObjectIds must be distinct"), Beds[0]->GetPlacedObjectId(), Beds[1]->GetPlacedObjectId());
	}

	// 5. [CRIT-12] Bed Sleep Validation: Out-of-range and SleepBlocked requests must NOT teleport pawn or advance day
	if (HostPC && Beds.Num() >= 1 && Beds[0])
	{
		AUDSC_LevelPlayerState* HostPS = Env.World->SpawnActor<AUDSC_LevelPlayerState>(
			AUDSC_LevelPlayerState::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		if (TestNotNull(TEXT("[CRIT-12] HostPS should spawn"), HostPS))
		{
			HostPS->SetPlayerId(101);
			HostPC->PlayerState = HostPS;
			GS->AddPlayerState(HostPS);
		}
		AUDSC_LevelCharacter* SleepPawn = Env.World->SpawnActor<AUDSC_LevelCharacter>(
			AUDSC_LevelCharacter::StaticClass(), FVector(0.0f, 0.0f, 120.0f), FRotator::ZeroRotator, SpawnParams);
		if (TestNotNull(TEXT("[CRIT-12] SleepPawn should spawn"), SleepPawn))
		{
			HostPC->Possess(SleepPawn);
			const FVector FarStartLoc = SleepPawn->GetActorLocation();
			const FUDSC_CalendarDate BeforeDate = TW->GetCurrentDate();

			// Out-of-range bed request (> 3000 UU away) must be rejected without teleporting
			HostPC->Server_SetSleepAtBed_Implementation(Beds[0], true);
			TestTrue(TEXT("[CRIT-12] Out-of-range sleep request must NOT teleport pawn to bed"),
				FVector::Dist(SleepPawn->GetActorLocation(), FarStartLoc) < 10.0f);
			TestFalse(TEXT("[CRIT-12] Out-of-range sleep request must NOT register player as waiting to sleep"),
				TW->IsPlayerWaitingForSleep(HostPC->PlayerState));
			TestEqual(TEXT("[CRIT-12] Out-of-range sleep request must NOT advance day"),
				TW->GetCurrentDate().ToDateString(), BeforeDate.ToDateString());

			// In-range but SleepBlocked must also reject without teleporting
			const FVector NearBedLoc = Beds[0]->GetActorLocation() + FVector(120.0f, 0.0f, 95.0f);
			SleepPawn->SetActorLocation(NearBedLoc);
			TW->SetSleepBlockedReason(FName(TEXT("QA_SleepBlock")), true);
			HostPC->Server_SetSleepAtBed_Implementation(Beds[0], true);
			TestTrue(TEXT("[CRIT-12] SleepBlocked request must NOT teleport pawn onto bed"),
				FVector::Dist(SleepPawn->GetActorLocation(), NearBedLoc) < 10.0f);
			TestFalse(TEXT("[CRIT-12] SleepBlocked request must NOT register player as waiting to sleep"),
				TW->IsPlayerWaitingForSleep(HostPC->PlayerState));
			TestEqual(TEXT("[CRIT-12] SleepBlocked request must NOT advance day"),
				TW->GetCurrentDate().ToDateString(), BeforeDate.ToDateString());
			TW->SetSleepBlockedReason(FName(TEXT("QA_SleepBlock")), false);

			SleepPawn->Destroy();
		}
	}

	// 6. [CRIT-13] Per-Player Calendar Pause Token & Logout Auto-Release
	AUDSC_LevelGameMode* GM = Env.World->SpawnActor<AUDSC_LevelGameMode>(
		AUDSC_LevelGameMode::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	AUDSC_LevelPlayerController* PC2 = Env.World->SpawnActor<AUDSC_LevelPlayerController>(
		AUDSC_LevelPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	AUDSC_LevelPlayerState* PS2 = Env.World->SpawnActor<AUDSC_LevelPlayerState>(
		AUDSC_LevelPlayerState::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (TestNotNull(TEXT("[CRIT-13] GameMode should spawn"), GM)
		&& TestNotNull(TEXT("[CRIT-13] HostPC valid"), HostPC)
		&& TestNotNull(TEXT("[CRIT-13] PC2 valid"), PC2)
		&& TestNotNull(TEXT("[CRIT-13] PS2 valid"), PS2))
	{
		PS2->SetPlayerId(202);
		PC2->PlayerState = PS2;
		Env.World->AddController(PC2);
		GS->AddPlayerState(PS2);

		TW->ServerClearAllPauseReasons();
		const FName Tok1 = AUDSC_LevelPlayerController::MakeCalendarPauseTokenForPlayer(HostPC->PlayerState);
		const FName Tok2 = AUDSC_LevelPlayerController::MakeCalendarPauseTokenForPlayer(PC2->PlayerState);
		TestNotEqual(TEXT("[CRIT-13] Distinct players must produce distinct calendar pause tokens"), Tok1, Tok2);

		HostPC->Server_SetPauseToken_Implementation(FName(TEXT("CalendarForecastModal")), true);
		PC2->Server_SetPauseToken_Implementation(FName(TEXT("CalendarForecastModal")), true);
		TestTrue(TEXT("[CRIT-13] Clock must be paused when 2 players have calendar modal open"),
			TW->IsClockPaused() && TW->GetActivePauseReasons().Num() == 2);

		// Player 1 closes calendar -> Player 2's pause token MUST keep clock paused
		HostPC->Server_SetPauseToken_Implementation(FName(TEXT("CalendarForecastModal")), false);
		TestTrue(TEXT("[CRIT-13] Closing Player 1 calendar must NOT release Player 2 calendar pause token"),
			TW->IsClockPaused() && TW->HasPauseReason(Tok2));

		// Player 2 disconnects -> GameMode::Logout MUST auto-release Player 2's calendar pause token
		GM->Logout(PC2);
		TestFalse(TEXT("[CRIT-13] GameMode::Logout must automatically release disconnecting player's calendar pause token"),
			TW->HasPauseReason(Tok2));
		TestFalse(TEXT("[CRIT-13] Clock must resume once last calendar pause holder disconnects"), TW->IsClockPaused());
	}

	return true;
}

#if WITH_EDITOR
// ============================================================================
// Explicit Map Bake Entry (Outside 'UDSController.' prefix so normal test runs stay read-only)
// Run via: -ExecCmds="Automation RunTests UDSCMapBake.RegenerateShowcaseMap; Quit"
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_RegenerateShowcaseMapTest,
	"UDSCMapBake.RegenerateShowcaseMap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_RegenerateShowcaseMapTest::RunTest(const FString& Parameters)
{
	FString BakeError;
	const bool bBaked = AUDSC_LevelArenaBuilder::RegenerateShowcaseMapAsset(&BakeError);
	if (!bBaked) AddError(BakeError);
	TestTrue(TEXT("RegenerateShowcaseMapAsset should save L_UDSC_Showcase.umap cleanly"), bBaked);
	return bBaked;
}
#endif // WITH_EDITOR

#endif // WITH_DEV_AUTOMATION_TESTS
