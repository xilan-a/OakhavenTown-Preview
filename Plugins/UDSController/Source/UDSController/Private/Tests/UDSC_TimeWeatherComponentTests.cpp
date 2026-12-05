// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/UDSC_TimeWeatherComponent.h"
#include "Components/UDSC_WeatherSensorComponent.h"
#include "Components/UDSC_HeatSourceComponent.h"
#include "Data/UDSC_CalendarConfigAsset.h"
#include "Types/UDSC_CalendarTypes.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "Types/UDSC_ClimateTypes.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Solvers/UDSC_WeatherProbabilityEngine.h"
#include "Solvers/UDSC_ReflectionCache.h"
#include "Data/UDSC_UserSettings.h"
#include "Settings/UDSC_ConfigDataAsset.h"
#include "Settings/UDSC_DeveloperSettings.h"
#include "UI/UDSC_CalendarForecastWidget.h"
#include "Actors/UDSC_CalendarForecastActor.h"
#include "UI/UDSC_WeatherSettingsWidget.h"
#include "Actors/UDSC_BedActor.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/ComboBoxString.h"
#include "Components/ExpandableArea.h"
#include "Components/SceneComponent.h"
#include "Components/Slider.h"
#include "Components/SpinBox.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "StructUtils/UserDefinedStruct.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include <limits>

namespace UDSC_TimeWeatherTestHelpers
{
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
		bool bSaveOnRestore = false;
		bool bCaptured = false;

		explicit FScopedUserSettingsRestore(bool bInSaveOnRestore = false)
			: bSaveOnRestore(bInSaveOnRestore)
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
				if (bSaveOnRestore) S->SaveUserSettings();
			}
		}

		FScopedUserSettingsRestore(const FScopedUserSettingsRestore&) = delete;
		FScopedUserSettingsRestore& operator=(const FScopedUserSettingsRestore&) = delete;
	};

	struct FTestWorldScope
	{
		UWorld* World = nullptr;

		explicit FTestWorldScope(UWorld* InWorld)
			: World(InWorld)
		{
		}

		~FTestWorldScope()
		{
			if (World) World->DestroyWorld(false);
		}

		FTestWorldScope(const FTestWorldScope&) = delete;
		FTestWorldScope& operator=(const FTestWorldScope&) = delete;
	};

	static UWorld* CreateTestWorld()
	{
		return UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false);
	}

	static AActor* CreateAuthorityActor(UWorld* World)
	{
		check(World);
		AActor* Actor = World->SpawnActor<AActor>();
		check(Actor);
		Actor->SetRole(ROLE_Authority);
		return Actor;
	}

	static AActor* CreateClientProxyActor(UWorld* World)
	{
		check(World);
		AActor* Actor = World->SpawnActor<AActor>();
		check(Actor);
		Actor->SetRole(ROLE_SimulatedProxy);
		return Actor;
	}

	static UUDSC_ClimateProfileAsset* CreateTestClimateProfile(UObject* Outer)
	{
		UUDSC_ClimateProfileAsset* Profile = NewObject<UUDSC_ClimateProfileAsset>(Outer);
		Profile->SourceType = EUDSC_ClimateSourceType::BakedAssetData;
		Profile->Granularity = EUDSC_WeatherGranularity::Hourly;

		FUDSC_WeatherPaletteEntry ClearEntry;
		ClearEntry.WeatherPresetId = FName(TEXT("Clear_Skies"));
		ClearEntry.DisplayName = NSLOCTEXT("UDSC", "Clear", "晴空");
		ClearEntry.Family = EUDSC_WeatherFamily::Clear;
		ClearEntry.bCountsAsRainForGameplay = false;
		Profile->WeatherPalette.Add(ClearEntry);

		FUDSC_WeatherPaletteEntry RainEntry;
		RainEntry.WeatherPresetId = FName(TEXT("Rain_Light"));
		RainEntry.DisplayName = NSLOCTEXT("UDSC", "Rain", "小雨");
		RainEntry.Family = EUDSC_WeatherFamily::Rain;
		RainEntry.bCountsAsRainForGameplay = true;
		Profile->WeatherPalette.Add(RainEntry);

		FUDSC_WeatherPaletteEntry StormEntry;
		StormEntry.WeatherPresetId = FName(TEXT("Thunderstorm"));
		StormEntry.DisplayName = NSLOCTEXT("UDSC", "Storm", "雷阵雨");
		StormEntry.Family = EUDSC_WeatherFamily::Storm;
		StormEntry.bCountsAsRainForGameplay = true;
		Profile->WeatherPalette.Add(StormEntry);

		return Profile;
	}
}

// ------------------------------------------------------------------------------------------------
// Test 1: Component Initialization & Defaults
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_ComponentInitializationTest,
	"UDSController.TimeWeather.ComponentInitialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_ComponentInitializationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	TestNotNull(TEXT("World created"), World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	const FUDSC_TimeWeatherState& State = Comp->GetState();
	TestEqual(TEXT("Default Year"), State.CurrentDate.Year, 2026);
	TestEqual(TEXT("Default Month"), State.CurrentDate.Month, 1);
	TestEqual(TEXT("Default Day"), State.CurrentDate.Day, 1);
	TestEqual(TEXT("Default TimeOfDay"), State.TimeOfDay, 800.0f);
	TestEqual(TEXT("Default ClockStartTime"), State.ClockStartTime, 800.0f);
	TestEqual(TEXT("Default ClockStopTime"), State.ClockStopTime, 2400.0f);
	TestEqual(TEXT("Default FullDayRealSeconds"), State.FullDayRealSeconds, 240.0f);
	TestFalse(TEXT("Default bClockPaused"), State.bClockPaused);
	TestFalse(TEXT("Default bClockStopReached"), State.bClockStopReached);
	TestTrue(TEXT("Default HasAuthority"), Comp->HasAuthority());

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 2: ServerSetCalendarConfig & Mode Integration
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_ServerSetCalendarConfigTest,
	"UDSController.TimeWeather.ServerSetCalendarConfig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_ServerSetCalendarConfigTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	UUDSC_CalendarConfigAsset* FixedConfig = NewObject<UUDSC_CalendarConfigAsset>(Actor);
	FixedConfig->CalendarMode = EUDSC_CalendarMode::FixedDaysPerMonth;
	FixedConfig->FixedDaysCount = 28;

	Comp->ServerSetCalendarConfig(FixedConfig, true);
	TArray<FUDSC_CalendarDate> Sched = Comp->GetMonthSchedule(2026, 2);
	TestEqual(TEXT("Fixed 28 days schedule count"), Sched.Num(), 28);

	UUDSC_CalendarConfigAsset* GregConfig = NewObject<UUDSC_CalendarConfigAsset>(Actor);
	GregConfig->CalendarMode = EUDSC_CalendarMode::ContinuousGregorian;
	Comp->ServerSetCalendarConfig(GregConfig, true);
	Sched = Comp->GetMonthSchedule(2026, 1);
	TestEqual(TEXT("Gregorian January schedule count"), Sched.Num(), 31);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 3: ServerInitializeCalendar with Leap Year
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_ServerInitializeCalendarTest,
	"UDSController.TimeWeather.ServerInitializeCalendar",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_ServerInitializeCalendarTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	UUDSC_CalendarConfigAsset* GregConfig = NewObject<UUDSC_CalendarConfigAsset>(Actor);
	GregConfig->CalendarMode = EUDSC_CalendarMode::ContinuousGregorian;
	Comp->ServerSetCalendarConfig(GregConfig, false);

	const bool bInitOk = Comp->ServerInitializeCalendar(2028, 2);
	TestTrue(TEXT("Initialize calendar succeeded"), bInitOk);

	const FUDSC_TimeWeatherState& State = Comp->GetState();
	TestEqual(TEXT("Year is 2028"), State.CurrentDate.Year, 2028);
	TestEqual(TEXT("Month is 2"), State.CurrentDate.Month, 2);
	TestEqual(TEXT("Day is 1"), State.CurrentDate.Day, 1);
	TestEqual(TEXT("MonthDayCount in Leap Feb is 29"), State.MonthDayCount, 29);
	TestEqual(TEXT("TimeOfDay reset to ClockStartTime"), State.TimeOfDay, State.ClockStartTime);

	// Invalid month should fail
	TestFalse(TEXT("Month 0 rejected"), Comp->ServerInitializeCalendar(2026, 0));
	TestFalse(TEXT("Month 13 rejected"), Comp->ServerInitializeCalendar(2026, 13));

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 4: Clock Ticking and Accumulator Progression Rate
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_ClockTickingAndProgressionRateTest,
	"UDSController.TimeWeather.ClockTickingAndProgressionRate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_ClockTickingAndProgressionRateTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	// Configure: 240.0 real seconds for full day (1440 min) => 1 real sec = 6 game minutes.
	// Step = 10.0 game minutes => StepRealSeconds = (240 / 1440) * 10 = 1.66667 seconds.
	Comp->ServerSetClockWindow(800.0f, 2400.0f, false, 240.0f, 10.0f);
	TestEqual(TEXT("Start Time is 800.0f"), Comp->GetTimeOfDay(), 800.0f);

	// Tick 5.0 seconds => Steps = Floor(5.0 / 1.66667) = 3 steps = 30 game minutes.
	Comp->TickComponent(5.0f, LEVELTICK_All, nullptr);

	// 800 (8:00) + 30 min = 830 (8:30)
	TestEqual(TEXT("TimeOfDay advanced to 830.0f"), Comp->GetTimeOfDay(), 830.0f);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 5: OnHourChanged Broadcast
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_OnHourChangedBroadcastTest,
	"UDSController.TimeWeather.OnHourChangedBroadcast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_OnHourChangedBroadcastTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	Comp->ServerSetClockWindow(800.0f, 2400.0f, false, 240.0f, 10.0f);

	int32 BroadcastHour = -1;
	int32 BroadcastCount = 0;
	Comp->OnHourChangedNative.AddLambda([&](int32 NewHour, const FUDSC_TimeWeatherState& State)
	{
		BroadcastHour = NewHour;
		BroadcastCount++;
	});

	// Tick enough real seconds to cross the 9:00 mark (60 game minutes)
	// 60 game minutes / 6 min per real sec = 10.0 real seconds.
	Comp->TickComponent(11.0f, LEVELTICK_All, nullptr);

	TestEqual(TEXT("OnHourChanged broadcast once for hour 9"), BroadcastCount, 1);
	TestEqual(TEXT("BroadcastHour is 9"), BroadcastHour, 9);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 6: Clock Window Stop Reached and Clamping
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_ClockWindowStopReachedTest,
	"UDSController.TimeWeather.ClockWindowStopReached",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_ClockWindowStopReachedTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	// Stop time at 900.0f (9:00)
	Comp->ServerSetClockWindow(800.0f, 900.0f, false, 240.0f, 10.0f);

	bool bStopReachedEventFired = false;
	Comp->OnClockStopTimeReachedNative.AddLambda([&](const FUDSC_TimeWeatherState& State)
	{
		bStopReachedEventFired = true;
	});

	// Advance past 9:00 (tick 30.0 real seconds = 180 game minutes)
	Comp->TickComponent(30.0f, LEVELTICK_All, nullptr);

	TestEqual(TEXT("Time clamped at stop time 900.0f"), Comp->GetTimeOfDay(), 900.0f);
	TestTrue(TEXT("bClockStopReached is true"), Comp->GetState().bClockStopReached);
	TestTrue(TEXT("OnClockStopTimeReached delegate fired"), bStopReachedEventFired);

	// Ticking again should not advance or refire
	bStopReachedEventFired = false;
	Comp->TickComponent(10.0f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("Time remains clamped at 900.0f"), Comp->GetTimeOfDay(), 900.0f);
	TestFalse(TEXT("OnClockStopTimeReached does not re-fire once reached"), bStopReachedEventFired);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 7: Multi-Source Pause Tokens
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_MultiSourcePauseTokensTest,
	"UDSController.TimeWeather.MultiSourcePauseTokens",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_MultiSourcePauseTokensTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	Comp->ServerSetClockWindow(800.0f, 2400.0f, false, 240.0f, 10.0f);
	TestFalse(TEXT("Initially not paused"), Comp->IsClockPaused());

	// Source 1 pause
	Comp->ServerSetClockPaused(FName(TEXT("Dialogue")), true);
	TestTrue(TEXT("Paused with Dialogue"), Comp->IsClockPaused());
	TestTrue(TEXT("Has Dialogue token"), Comp->HasPauseReason(FName(TEXT("Dialogue"))));

	// Ticking while paused should not advance
	Comp->TickComponent(10.0f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("Time did not advance while paused"), Comp->GetTimeOfDay(), 800.0f);

	// Source 2 pause
	Comp->ServerSetClockPaused(FName(TEXT("Menu")), true);
	TestTrue(TEXT("Still paused with Menu"), Comp->IsClockPaused());

	// Unpause Source 1: should still be paused due to Source 2
	Comp->ServerSetClockPaused(FName(TEXT("Dialogue")), false);
	TestTrue(TEXT("Still paused because Menu is active"), Comp->IsClockPaused());
	TestFalse(TEXT("Dialogue token removed"), Comp->HasPauseReason(FName(TEXT("Dialogue"))));

	// Unpause non-existent token: no crash, remains paused
	Comp->ServerSetClockPaused(FName(TEXT("NonExistent")), false);
	TestTrue(TEXT("Still paused after dummy unpause"), Comp->IsClockPaused());

	// Unpause Source 2: should resume
	Comp->ServerSetClockPaused(FName(TEXT("Menu")), false);
	TestFalse(TEXT("Fully unpaused"), Comp->IsClockPaused());

	// Now ticking advances time
	Comp->TickComponent(5.0f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("Time advanced after unpause"), Comp->GetTimeOfDay(), 830.0f);

	// Clear all tokens
	Comp->ServerSetClockPaused(FName(TEXT("A")), true);
	Comp->ServerSetClockPaused(FName(TEXT("B")), true);
	Comp->ServerClearAllPauseReasons();
	TestFalse(TEXT("Unpaused after ClearAllPauseReasons"), Comp->IsClockPaused());

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 8: ServerAdvanceToNextDay and Delegate
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_ServerAdvanceToNextDayTest,
	"UDSController.TimeWeather.ServerAdvanceToNextDay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_ServerAdvanceToNextDayTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	Comp->ServerInitializeCalendar(2026, 1);
	Comp->ServerSetTimeOfDay(1400.0f);

	int32 AdvancedDelta = 0;
	FName AdvancedSeason = NAME_None;
	bool bAdvancedRain = false;
	Comp->OnDayAdvancedNative.AddLambda([&](int32 Delta, FName Season, bool bRain)
	{
		AdvancedDelta = Delta;
		AdvancedSeason = Season;
		bAdvancedRain = bRain;
	});

	const bool bAdvOk = Comp->ServerAdvanceToNextDay();
	TestTrue(TEXT("ServerAdvanceToNextDay succeeded"), bAdvOk);

	const FUDSC_TimeWeatherState& State = Comp->GetState();
	TestEqual(TEXT("Day advanced to 2"), State.CurrentDate.Day, 2);
	TestEqual(TEXT("TotalDaysAdvanced incremented"), State.TotalDaysAdvanced, 1);
	TestEqual(TEXT("TimeOfDay reset to ClockStartTime"), State.TimeOfDay, State.ClockStartTime);
	TestEqual(TEXT("OnDayAdvanced Delta"), AdvancedDelta, 1);
	TestEqual(TEXT("Season is Winter for January"), AdvancedSeason, FName(TEXT("Winter")));

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 9: Calendar Month Rollover
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_CalendarMonthRolloverTest,
	"UDSController.TimeWeather.CalendarMonthRollover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_CalendarMonthRolloverTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	Comp->ServerInitializeCalendar(2026, 1);
	// Manually set to Jan 31
	FUDSC_TimeWeatherSaveData Save;
	Comp->CaptureSaveState(Save);
	Save.State.CurrentDate.Day = 31;
	Save.State.Day = 31;
	Comp->ApplySaveState(Save);

	TestEqual(TEXT("Set to Jan 31"), Comp->GetCurrentDate().Day, 31);

	Comp->ServerAdvanceToNextDay();
	TestEqual(TEXT("Rolled to Feb 1 Month"), Comp->GetCurrentDate().Month, 2);
	TestEqual(TEXT("Rolled to Feb 1 Day"), Comp->GetCurrentDate().Day, 1);
	TestEqual(TEXT("CompletedDaysInMonth reset"), Comp->GetState().CompletedDaysInMonth, 0);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 10: Calendar Year Rollover
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_CalendarYearRolloverTest,
	"UDSController.TimeWeather.CalendarYearRollover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_CalendarYearRolloverTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	Comp->ServerInitializeCalendar(2026, 12);
	FUDSC_TimeWeatherSaveData Save;
	Comp->CaptureSaveState(Save);
	Save.State.CurrentDate.Day = 31;
	Save.State.Day = 31;
	Comp->ApplySaveState(Save);

	Comp->ServerAdvanceToNextDay();
	TestEqual(TEXT("Rolled to Year 2027"), Comp->GetCurrentDate().Year, 2027);
	TestEqual(TEXT("Rolled to Month 1"), Comp->GetCurrentDate().Month, 1);
	TestEqual(TEXT("Rolled to Day 1"), Comp->GetCurrentDate().Day, 1);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 11: Weather Roll on Day Advance with Climate Profile
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_WeatherRollOnDayAdvanceTest,
	"UDSController.TimeWeather.WeatherRollOnDayAdvance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_WeatherRollOnDayAdvanceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	UUDSC_ClimateProfileAsset* Climate = UDSC_TimeWeatherTestHelpers::CreateTestClimateProfile(Actor);
	Comp->ServerSetClimateProfile(Climate);

	Comp->ServerInitializeCalendar(2026, 1);
	TestFalse(TEXT("Preset is selected"), Comp->GetWeatherPresetId().IsNone());

	Comp->ServerAdvanceToNextDay();
	const FName PresetAfterAdvance = Comp->GetWeatherPresetId();
	TestTrue(TEXT("Preset belongs to palette"), Climate->FindPaletteEntry(PresetAfterAdvance) != nullptr);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 12: Manual Weather Preset Override
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_ManualWeatherPresetOverrideTest,
	"UDSController.TimeWeather.ManualWeatherPresetOverride",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_ManualWeatherPresetOverrideTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	UUDSC_ClimateProfileAsset* Climate = UDSC_TimeWeatherTestHelpers::CreateTestClimateProfile(Actor);
	Comp->ServerSetClimateProfile(Climate);

	const bool bOverrideOk = Comp->ServerSetWeatherByPresetId(FName(TEXT("Rain_Light")), 15.0f);
	TestTrue(TEXT("Override valid preset succeeded"), bOverrideOk);
	TestEqual(TEXT("Weather preset is Rain_Light"), Comp->GetWeatherPresetId(), FName(TEXT("Rain_Light")));
	TestEqual(TEXT("Weather transition seconds"), Comp->GetState().WeatherTransitionSeconds, 15.0f);
	TestTrue(TEXT("Counts as rain"), Comp->GetState().bCountsAsRain);

	const bool bInvalidOk = Comp->ServerSetWeatherByPresetId(FName(TEXT("Unknown_Weather_XYZ")), 10.0f);
	TestFalse(TEXT("Override unknown preset rejected"), bInvalidOk);
	TestEqual(TEXT("Weather preset remains Rain_Light"), Comp->GetWeatherPresetId(), FName(TEXT("Rain_Light")));

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 13: Weather Forecast Generation
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_WeatherForecastGenerationTest,
	"UDSController.TimeWeather.WeatherForecastGeneration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_WeatherForecastGenerationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	Comp->ServerInitializeCalendar(2026, 1);

	FUDSC_CalendarDate TargetDate;
	TargetDate.Year = 2026;
	TargetDate.Month = 1;
	TargetDate.Day = 5;

	FUDSC_WeatherForecastSummary Forecast;
	const bool bForecastOk = Comp->BuildWeatherForecastForDate(TargetDate, false, Forecast);
	TestTrue(TEXT("Forecast calculation succeeded"), bForecastOk);
	TestTrue(TEXT("Forecast is valid"), Forecast.IsValid());
	TestTrue(TEXT("Min temp <= Max temp"), Forecast.MinTemperatureCelsius <= Forecast.MaxTemperatureCelsius);
	TestTrue(TEXT("Precipitation tendency in [0, 1]"), Forecast.PrecipitationTendency >= 0.0f && Forecast.PrecipitationTendency <= 1.0f);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 14: Save State Capture and Restoration
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_SaveStateCaptureAndRestorationTest,
	"UDSController.TimeWeather.SaveStateCaptureAndRestoration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_SaveStateCaptureAndRestorationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* ActorA = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* CompA = NewObject<UUDSC_TimeWeatherComponent>(ActorA);
	CompA->RegisterComponent();

	CompA->ServerInitializeCalendar(2027, 5);
	CompA->ServerSetTimeOfDay(1430.0f);
	CompA->ServerSetClockPaused(FName(TEXT("ShopMenu")), true);
	CompA->ServerSetWeatherByPresetId(FName(TEXT("Clear_Skies")), 25.0f);

	FUDSC_TimeWeatherSaveData SaveData;
	CompA->CaptureSaveState(SaveData);
	TestTrue(TEXT("SaveData is valid"), SaveData.IsValid());
	TestEqual(TEXT("Saved TimeOfDay"), SaveData.State.TimeOfDay, 1430.0f);
	TestEqual(TEXT("Saved Year"), SaveData.State.CurrentDate.Year, 2027);
	TestEqual(TEXT("Saved Month"), SaveData.State.CurrentDate.Month, 5);

	AActor* ActorB = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* CompB = NewObject<UUDSC_TimeWeatherComponent>(ActorB);
	CompB->RegisterComponent();

	const bool bRestoreOk = CompB->ApplySaveState(SaveData);
	TestTrue(TEXT("ApplySaveState succeeded"), bRestoreOk);
	TestEqual(TEXT("Restored TimeOfDay"), CompB->GetTimeOfDay(), 1430.0f);
	TestEqual(TEXT("Restored Year"), CompB->GetCurrentDate().Year, 2027);
	TestEqual(TEXT("Restored Month"), CompB->GetCurrentDate().Month, 5);
	TestTrue(TEXT("Restored pause state"), CompB->IsClockPaused());
	TestTrue(TEXT("Restored pause reason"), CompB->HasPauseReason(FName(TEXT("ShopMenu"))));

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 15: Client OnRep_State Sync
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_OnRepStateClientSyncTest,
	"UDSController.TimeWeather.OnRepStateClientSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_OnRepStateClientSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* ClientActor = UDSC_TimeWeatherTestHelpers::CreateClientProxyActor(World);
	UUDSC_TimeWeatherComponent* ClientComp = NewObject<UUDSC_TimeWeatherComponent>(ClientActor);
	ClientComp->RegisterComponent();

	UUDSC_ClimateProfileAsset* Climate = UDSC_TimeWeatherTestHelpers::CreateTestClimateProfile(ClientActor);
	UUDSC_CalendarConfigAsset* DummyRainPreset = NewObject<UUDSC_CalendarConfigAsset>(
		GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UUDSC_CalendarConfigAsset::StaticClass(), TEXT("UDSC_TestClientRainPreset")));
	for (FUDSC_WeatherPaletteEntry& Entry : Climate->WeatherPalette)
	{
		if (Entry.WeatherPresetId == FName(TEXT("Rain_Light")))
		{
			Entry.UDWWeatherPreset = DummyRainPreset;
			break;
		}
	}
	ClientComp->ClimateProfile = Climate;

	FUDSC_TimeWeatherState OldState = ClientComp->GetState();
	FUDSC_TimeWeatherState NewState = OldState;
	NewState.CurrentDate.Month = 3;
	NewState.Month = 3;
	NewState.CurrentDate.Day = 3;
	NewState.Day = 3;
	NewState.TotalDaysAdvanced = OldState.TotalDaysAdvanced + 2;
	NewState.TimeOfDay = 2530.0f;
	NewState.CurrentTimeOfDay = 2530.0f;
	NewState.WeatherPresetId = FName(TEXT("Rain_Light"));
	NewState.WeatherFamily = EUDSC_WeatherFamily::Rain;
	NewState.bCountsAsRain = true;
	NewState.bClockStopReached = true;
	ClientComp->State = NewState;

	bool bStateChangedFired = false;
	bool bHourChangedFired = false;
	int32 ObservedHour = -1;
	bool bStopReachedFired = false;
	bool bDayAdvancedFired = false;
	int32 ObservedDeltaDays = 0;
	FName ObservedSeason = NAME_None;
	bool bObservedRain = false;
	bool bSubsystemDayAdvancedFired = false;
	int32 SubsystemDeltaDays = 0;

	ClientComp->OnTimeStateChangedNative.AddLambda([&](const FUDSC_TimeWeatherState& S)
	{
		(void)S;
		bStateChangedFired = true;
	});

	ClientComp->OnHourChangedNative.AddLambda([&](int32 H, const FUDSC_TimeWeatherState& S)
	{
		(void)S;
		bHourChangedFired = true;
		ObservedHour = H;
	});

	ClientComp->OnClockStopTimeReachedNative.AddLambda([&](const FUDSC_TimeWeatherState& S)
	{
		(void)S;
		bStopReachedFired = true;
	});

	ClientComp->OnDayAdvancedNative.AddLambda([&](int32 Delta, FName Season, bool bRain)
	{
		bDayAdvancedFired = true;
		ObservedDeltaDays = Delta;
		ObservedSeason = Season;
		bObservedRain = bRain;
	});

	UUDSC_ControlSubsystem* ControlSub = UUDSC_ControlSubsystem::Get(World);
	TestNotNull(TEXT("ControlSubsystem available on client world"), ControlSub);
	if (ControlSub)
	{
		ControlSub->OnDayAdvancedNative.AddLambda([&](int32 Delta, FName Season, bool bRain)
		{
			(void)Season;
			(void)bRain;
			bSubsystemDayAdvancedFired = true;
			SubsystemDeltaDays = Delta;
		});
	}

	// Trigger 1st OnRep_State (late-joiner initial sync): must sync visuals & OnTimeStateChanged while suppressing spurious delta events ([MAJ-01])
	FUDSC_TimeWeatherState InitialServerState = OldState;
	InitialServerState.CurrentDate.Month = 3;
	InitialServerState.Month = 3;
	InitialServerState.CurrentDate.Day = 1;
	InitialServerState.Day = 1;
	InitialServerState.TotalDaysAdvanced = OldState.TotalDaysAdvanced + 5;
	InitialServerState.TimeOfDay = 1200.0f;
	InitialServerState.CurrentTimeOfDay = 1200.0f;
	InitialServerState.WeatherPresetId = FName(TEXT("Clear_Skies"));
	ClientComp->State = InitialServerState;
	ClientComp->OnRep_State(OldState);

	TestTrue(TEXT("[MAJ-01] Late-joiner initial OnRep_State fires OnTimeStateChanged"), bStateChangedFired);
	TestFalse(TEXT("[MAJ-01] Late-joiner initial OnRep_State suppresses spurious OnHourChanged"), bHourChangedFired);
	TestFalse(TEXT("[MAJ-01] Late-joiner initial OnRep_State suppresses spurious OnClockStopTimeReached"), bStopReachedFired);
	TestFalse(TEXT("[MAJ-01] Late-joiner initial OnRep_State suppresses spurious OnDayAdvanced"), bDayAdvancedFired);
	TestFalse(TEXT("[MAJ-01] Late-joiner initial OnRep_State suppresses spurious Subsystem BroadcastDayAdvanced"), bSubsystemDayAdvancedFired);

	// Reset counters and trigger 2nd OnRep_State (live delta update from server)
	bStateChangedFired = false;
	bHourChangedFired = false;
	ObservedHour = -1;
	bStopReachedFired = false;
	bDayAdvancedFired = false;
	ObservedDeltaDays = 0;
	ObservedSeason = NAME_None;
	bObservedRain = false;
	bSubsystemDayAdvancedFired = false;
	SubsystemDeltaDays = 0;

	NewState.TotalDaysAdvanced = InitialServerState.TotalDaysAdvanced + 2;
	ClientComp->State = NewState;
	ClientComp->OnRep_State(InitialServerState);

	TestTrue(TEXT("Client OnTimeStateChanged fired"), bStateChangedFired);
	TestTrue(TEXT("Client OnHourChanged fired"), bHourChangedFired);
	TestEqual(TEXT("Client OnHourChanged wrapped hour 25 -> 1"), ObservedHour, 1);
	TestTrue(TEXT("Client OnClockStopTimeReached fired"), bStopReachedFired);
	TestEqual(TEXT("Client TimeOfDay preserved at 2530.0f"), ClientComp->GetTimeOfDay(), 2530.0f);
	TestEqual(TEXT("Client WeatherPresetId synced to Rain_Light"), ClientComp->GetWeatherPresetId(), FName(TEXT("Rain_Light")));
	TestTrue(TEXT("Client OnDayAdvanced fired"), bDayAdvancedFired);
	TestEqual(TEXT("Client OnDayAdvanced delta days is 2"), ObservedDeltaDays, 2);
	TestEqual(TEXT("Client OnDayAdvanced season is Spring"), ObservedSeason, FName(TEXT("Spring")));
	TestTrue(TEXT("Client OnDayAdvanced rainy flag is true"), bObservedRain);
	if (ControlSub)
	{
		TestNearlyEqual(TEXT("ControlSubsystem UDS time scale wrapped 2530 -> 150.0f"), ControlSub->GetCurrentTimeOfDay(), 150.0f, 0.01f);
		TestEqual(TEXT("ControlSubsystem applied Rain_Light preset on client"), ControlSub->GetCurrentWeatherPreset(), static_cast<UObject*>(DummyRainPreset));
		TestTrue(TEXT("ControlSubsystem BroadcastDayAdvanced fired on client"), bSubsystemDayAdvancedFired);
		TestEqual(TEXT("ControlSubsystem BroadcastDayAdvanced delta days is 2"), SubsystemDeltaDays, 2);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 16: Authority Guards
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_AuthorityGuardsTest,
	"UDSController.TimeWeather.AuthorityGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_AuthorityGuardsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* ClientActor = UDSC_TimeWeatherTestHelpers::CreateClientProxyActor(World);
	UUDSC_TimeWeatherComponent* ClientComp = NewObject<UUDSC_TimeWeatherComponent>(ClientActor);
	ClientComp->RegisterComponent();

	TestFalse(TEXT("Client has no authority"), ClientComp->HasAuthority());

	// All mutating calls must fail on non-authority
	TestFalse(TEXT("Client ServerInitializeCalendar rejected"), ClientComp->ServerInitializeCalendar(2026, 5));
	TestFalse(TEXT("Client ServerAdvanceToNextDay rejected"), ClientComp->ServerAdvanceToNextDay());
	TestFalse(TEXT("Client ServerSetTimeOfDay rejected"), ClientComp->ServerSetTimeOfDay(1200.0f));
	TestFalse(TEXT("Client ServerSetWeatherByPresetId rejected"), ClientComp->ServerSetWeatherByPresetId(FName(TEXT("Rain_Light"))));

	FUDSC_TimeWeatherSaveData Save;
	TestFalse(TEXT("Client ApplySaveState rejected"), ClientComp->ApplySaveState(Save));

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 17: Sparse Calendar Event Month-End Termination
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_SparseCalendarEventTerminationTest,
	"UDSController.TimeWeather.SparseCalendarEventTermination",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_SparseCalendarEventTerminationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	UUDSC_CalendarConfigAsset* SparseConfig = NewObject<UUDSC_CalendarConfigAsset>(Actor);
	SparseConfig->CalendarMode = EUDSC_CalendarMode::SparseEventDriven;
	SparseConfig->DefaultRandomDaysWithoutEvents = 2;

	FUDSC_MonthCalendarRule MonthRule;
	MonthRule.Month = 3;
	FUDSC_CalendarEventRule EventRule;
	EventRule.EventId = FName(TEXT("SpringFestival"));
	EventRule.Day = 10;
	EventRule.bEndMonthAfterEvent = true;
	MonthRule.FixedEvents.Add(EventRule);
	SparseConfig->MonthRules.Add(MonthRule);

	Comp->ServerSetCalendarConfig(SparseConfig, false);
	Comp->ServerInitializeCalendar(2026, 3);

	// Advance to event day
	FUDSC_TimeWeatherSaveData Save;
	Comp->CaptureSaveState(Save);
	Save.State.CurrentDate.Day = 10;
	Save.State.CurrentDate.EventId = FName(TEXT("SpringFestival"));
	Save.State.CurrentDate.bFixedEvent = true;
	Comp->ApplySaveState(Save);

	// Advancing past event with bEndMonthAfterEvent=true should advance to month 4
	Comp->ServerAdvanceToNextDay();
	TestEqual(TEXT("Advanced past terminating event into month 4"), Comp->GetCurrentDate().Month, 4);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 18: UI Widget and Actor Navigation & Resolution
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_UIWidgetAndActorIntegrationTest,
	"UDSController.TimeWeather.UIWidgetAndActorIntegration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_UIWidgetAndActorIntegrationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	// 1. Test Weather Glyph & Accent Resolution (via unified FUDSC_WeatherDisplayInfo)
	const FText ClearGlyph = UUDSC_CalendarForecastWidget::ResolveWeatherGlyph(FName(TEXT("Clear_Skies")), EUDSC_WeatherFamily::Clear);
	TestTrue(TEXT("Clear glyph contains 晴"), ClearGlyph.ToString().Contains(TEXT("晴")));

	const FLinearColor RainAccent = UUDSC_CalendarForecastWidget::ResolveWeatherAccent(FName(TEXT("Rain_Light")), EUDSC_WeatherFamily::Rain);
	TestTrue(TEXT("Rain accent has blue component"), RainAccent.B > 0.5f);

	// 2. Test Calendar Actor instantiation
	AUDSC_CalendarForecastActor* BoardActor = World->SpawnActor<AUDSC_CalendarForecastActor>();
	TestNotNull(TEXT("CalendarForecastActor spawned"), BoardActor);
	if (BoardActor)
	{
		TestNotNull(TEXT("InteractableComponent exists"), BoardActor->GetInteractableComponent());
		TestNotNull(TEXT("MeshComponent exists"), BoardActor->GetMeshComponent());
		TestFalse(TEXT("Initially UI is closed"), BoardActor->IsForecastUIOpen());
	}

	// 3. Real UUDSC_CalendarForecastWidget lifecycle: [MAJ-16], [MAJ-17], [MAJ-21]
	AActor* HostActor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* TimeComp = NewObject<UUDSC_TimeWeatherComponent>(HostActor);
	TimeComp->RegisterComponent();

	UUDSC_CalendarConfigAsset* Fixed30Config = NewObject<UUDSC_CalendarConfigAsset>(HostActor);
	Fixed30Config->CalendarMode = EUDSC_CalendarMode::FixedDaysPerMonth;
	Fixed30Config->FixedDaysCount = 30;
	TimeComp->ServerSetCalendarConfig(Fixed30Config, true);
	TimeComp->ServerInitializeCalendar(2026, 2);

	UUDSC_CalendarForecastWidget* CalWidget = NewObject<UUDSC_CalendarForecastWidget>(World);
	TestNotNull(TEXT("Real UUDSC_CalendarForecastWidget created"), CalWidget);
	if (CalWidget)
	{
		if (!CalWidget->WidgetTree) CalWidget->WidgetTree = NewObject<UWidgetTree>(CalWidget, TEXT("TestCalendarWidgetTree"));
		TSharedRef<SWidget> SlateRef = CalWidget->TakeWidget();
		CalWidget->RefreshView(true);

		// [MAJ-21] Resolved via ControlSubsystem even without GameState holding TimeComp
		TestEqual(TEXT("[MAJ-21] CalendarForecastWidget resolves registered TimeWeatherComponent"), CalWidget->BoundTimeComponent.Get(), TimeComp);

		// [MAJ-21] Year formatting has no grouping comma
		TestNotNull(TEXT("CalendarForecastWidget built MonthTitleTextBlock"), CalWidget->MonthTitleTextBlock.Get());
		if (CalWidget->MonthTitleTextBlock)
		{
			const FString HeaderStr = CalWidget->MonthTitleTextBlock->GetText().ToString();
			TestTrue(TEXT("[MAJ-21] Month title formats year without comma (2026)"), HeaderStr.Contains(TEXT("2026")));
			TestFalse(TEXT("[MAJ-21] Month title has no comma grouping"), HeaderStr.Contains(TEXT(",")));
		}

		// [MAJ-16] FixedDaysPerMonth(30) in February renders 7 weekday headers + 30 day cells = 37 children
		TestNotNull(TEXT("CalendarForecastWidget built CalendarDayGrid"), CalWidget->CalendarDayGrid.Get());
		if (CalWidget->CalendarDayGrid)
		{
			TestEqual(TEXT("[MAJ-16] Fixed 30-day Feb grid renders 7 headers + 30 day cells"), CalWidget->CalendarDayGrid->GetChildrenCount(), 37);
		}

		// [MAJ-21] Year/Month bounds clamping & integer-math NavigateMonth (no crash on extreme inputs)
		CalWidget->SetViewedMonth(0, 13);
		TestEqual(TEXT("[MAJ-21] Year 0 clamped to 1"), CalWidget->GetViewedYear(), 1);
		TestEqual(TEXT("[MAJ-21] Month 13 clamped to 12"), CalWidget->GetViewedMonth(), 12);

		CalWidget->NavigateMonth(-500);
		TestEqual(TEXT("[MAJ-21] NavigateMonth underflow clamps to Year 1"), CalWidget->GetViewedYear(), 1);
		TestEqual(TEXT("[MAJ-21] NavigateMonth underflow clamps to Month 1"), CalWidget->GetViewedMonth(), 1);

		CalWidget->SetViewedMonth(2026, 1);
		CalWidget->NavigateMonth(-1);
		TestEqual(TEXT("NavigateMonth(-1) from 2026-01 reaches 2025"), CalWidget->GetViewedYear(), 2025);
		TestEqual(TEXT("NavigateMonth(-1) from 2026-01 reaches Month 12"), CalWidget->GetViewedMonth(), 12);

		CalWidget->NavigateMonth(500000);
		TestEqual(TEXT("[MAJ-21] NavigateMonth overflow clamps to Year 9999"), CalWidget->GetViewedYear(), 9999);
		TestEqual(TEXT("[MAJ-21] NavigateMonth overflow clamps to Month 12"), CalWidget->GetViewedMonth(), 12);

		// [MAJ-17] Hidden/Collapsed widget skips HandleTimeStateChanged rebuild
		CalWidget->SetViewedMonth(2026, 2);
		CalWidget->SetVisibility(ESlateVisibility::Collapsed);
		CalWidget->HandleTimeStateChanged(TimeComp->GetState());
		TestTrue(TEXT("[MAJ-17] Collapsed widget defers refresh instead of rebuilding immediately"), CalWidget->bPendingRefreshWhenVisible);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 19: Real Weather Settings Widget Lifecycle, Slider Ranges, Preset Preservation & Close Delegates
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_WeatherSettingsWidgetSyncTest,
	"UDSController.TimeWeather.WeatherSettingsWidgetSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_WeatherSettingsWidgetSyncTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UDSC_TimeWeatherTestHelpers::FScopedUserSettingsRestore SettingsGuard(/*bInSaveOnRestore=*/ true);

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	UUDSC_UserSettings* Settings = GetMutableDefault<UUDSC_UserSettings>();
	TestNotNull(TEXT("UUDSC_UserSettings exists"), Settings);
	if (!Settings) return false;

	// Seed settings with >1.0 values to verify slider Max initialization ([MAJ-22])
	Settings->ParticleDensityScale = 0.8f;
	Settings->bEnableVolumetricFog = true;
	Settings->VolumetricFogIntensity = 1.6f;
	Settings->CloudSpeedScale = 3.5f;
	Settings->bReduceLightningFlashes = false;
	Settings->ScreenShakeScale = 1.4f;
	Settings->bEnableMaterialWeatherEffects = true;
	Settings->MaterialWetnessIntensity = 1.7f;
	Settings->bEnableTemperatureVisualEffects = true;
	Settings->CollisionQuality = 2;
	Settings->ValidateAndClampSettings();

	// Instantiate real UUDSC_WeatherSettingsWidget and populate all BindWidget controls
	UUDSC_WeatherSettingsWidget* Widget = NewObject<UUDSC_WeatherSettingsWidget>(World);
	TestNotNull(TEXT("Real UUDSC_WeatherSettingsWidget created"), Widget);
	if (!Widget) return false;

	Widget->WidgetTree = NewObject<UWidgetTree>(Widget, TEXT("TestWeatherSettingsTree"));
	Widget->QualityLowButton = Widget->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("QualityLowButton"));
	Widget->QualityMediumButton = Widget->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("QualityMediumButton"));
	Widget->QualityHighButton = Widget->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("QualityHighButton"));
	Widget->QualityEpicButton = Widget->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("QualityEpicButton"));
	Widget->QualitySummaryText = Widget->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("QualitySummaryText"));
	Widget->AdvancedExpandableArea = Widget->WidgetTree->ConstructWidget<UExpandableArea>(UExpandableArea::StaticClass(), TEXT("AdvancedExpandableArea"));
	Widget->ParticleDensitySlider = Widget->WidgetTree->ConstructWidget<USlider>(USlider::StaticClass(), TEXT("ParticleDensitySlider"));
	Widget->ParticleDensitySpinBox = Widget->WidgetTree->ConstructWidget<USpinBox>(USpinBox::StaticClass(), TEXT("ParticleDensitySpinBox"));
	Widget->CollisionQualityComboBox = Widget->WidgetTree->ConstructWidget<UComboBoxString>(UComboBoxString::StaticClass(), TEXT("CollisionQualityComboBox"));
	Widget->EnableVolumetricFogCheckBox = Widget->WidgetTree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(), TEXT("EnableVolumetricFogCheckBox"));
	Widget->VolumetricFogIntensitySlider = Widget->WidgetTree->ConstructWidget<USlider>(USlider::StaticClass(), TEXT("VolumetricFogIntensitySlider"));
	Widget->CloudSpeedSlider = Widget->WidgetTree->ConstructWidget<USlider>(USlider::StaticClass(), TEXT("CloudSpeedSlider"));
	Widget->ReduceLightningFlashesCheckBox = Widget->WidgetTree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(), TEXT("ReduceLightningFlashesCheckBox"));
	Widget->ScreenShakeSlider = Widget->WidgetTree->ConstructWidget<USlider>(USlider::StaticClass(), TEXT("ScreenShakeSlider"));
	Widget->EnableMaterialWeatherCheckBox = Widget->WidgetTree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(), TEXT("EnableMaterialWeatherCheckBox"));
	Widget->MaterialWetnessSlider = Widget->WidgetTree->ConstructWidget<USlider>(USlider::StaticClass(), TEXT("MaterialWetnessSlider"));
	Widget->EnableTemperatureVisualsCheckBox = Widget->WidgetTree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(), TEXT("EnableTemperatureVisualsCheckBox"));
	Widget->ApplyButton = Widget->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ApplyButton"));
	Widget->ResetDefaultsButton = Widget->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ResetDefaultsButton"));
	Widget->CloseButton = Widget->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("CloseButton"));

	Widget->BindWidgetControlEvents();
	Widget->LoadSettings();

	// 1. [MAJ-22] Slider Max ranges initialized so >1.0 values are NEVER truncated to 1.0
	TestNearlyEqual(TEXT("[MAJ-22] VolumetricFogIntensitySlider keeps 1.6 (Max 2.0)"), Widget->VolumetricFogIntensitySlider->GetValue(), 1.6f, 0.01f);
	TestNearlyEqual(TEXT("[MAJ-22] CloudSpeedSlider keeps 3.5 (Max 5.0)"), Widget->CloudSpeedSlider->GetValue(), 3.5f, 0.01f);
	TestNearlyEqual(TEXT("[MAJ-22] ScreenShakeSlider keeps 1.4 (Max 2.0)"), Widget->ScreenShakeSlider->GetValue(), 1.4f, 0.01f);
	TestNearlyEqual(TEXT("[MAJ-22] MaterialWetnessSlider keeps 1.7 (Max 2.0)"), Widget->MaterialWetnessSlider->GetValue(), 1.7f, 0.01f);

	// 2. [MAJ-22] Slider <-> SpinBox cross-updates stay synchronized under bUpdatingControls guard
	Widget->HandleParticleDensitySliderChanged(0.42f);
	TestNearlyEqual(TEXT("[MAJ-22] SpinBox synced from Slider"), Widget->ParticleDensitySpinBox->GetValue(), 0.42f, 0.01f);
	Widget->HandleParticleDensitySpinBoxChanged(0.77f);
	TestNearlyEqual(TEXT("[MAJ-22] Slider synced from SpinBox"), Widget->ParticleDensitySlider->GetValue(), 0.77f, 0.01f);

	// 3. [MAJ-22] ApplyPresetFromUI updates ONLY the 5 graphics preset controls, preserving unsaved accessibility/cloud/wetness edits!
	Widget->CloudSpeedSlider->SetValue(4.25f);
	Widget->ReduceLightningFlashesCheckBox->SetIsChecked(true);
	Widget->ScreenShakeSlider->SetValue(0.35f);
	Widget->MaterialWetnessSlider->SetValue(1.85f);
	Widget->EnableTemperatureVisualsCheckBox->SetIsChecked(false);

	Widget->ApplyPresetFromUI(EUDSC_WeatherQualityPreset::Low);
	TestFalse(TEXT("Low preset disabled volumetric fog"), Settings->bEnableVolumetricFog);
	TestEqual(TEXT("Low preset set collision quality to 0"), Settings->CollisionQuality, 0);
	TestNearlyEqual(TEXT("[MAJ-22] Unsaved CloudSpeed 4.25 preserved across preset click"), Settings->CloudSpeedScale, 4.25f, 0.01f);
	TestTrue(TEXT("[MAJ-22] Unsaved ReduceLightningFlashes preserved across preset click"), Settings->bReduceLightningFlashes);
	TestNearlyEqual(TEXT("[MAJ-22] Unsaved ScreenShake 0.35 preserved across preset click"), Settings->ScreenShakeScale, 0.35f, 0.01f);
	TestNearlyEqual(TEXT("[MAJ-22] Unsaved MaterialWetness 1.85 preserved across preset click"), Settings->MaterialWetnessIntensity, 1.85f, 0.01f);
	TestFalse(TEXT("[MAJ-22] Unsaved EnableTemperatureVisualEffects preserved across preset click"), Settings->bEnableTemperatureVisualEffects);

	// 4. [MAJ-22] OnRequestClose vs OnClosed separation (single broadcast, no re-entrant loop)
	int32 RequestCloseCount = 0;
	Widget->OnRequestClose.AddLambda([&RequestCloseCount]() { ++RequestCloseCount; });
	Widget->CloseSettingsWidget();
	TestEqual(TEXT("[MAJ-22] OnRequestClose fired exactly once"), RequestCloseCount, 1);

	// 5. ResetToDefaults restores defaults cleanly
	Widget->ResetToDefaults();
	TestNearlyEqual(TEXT("ResetToDefaults restored ParticleDensityScale=1.0"), Settings->ParticleDensityScale, 1.0f, 0.01f);
	TestFalse(TEXT("ResetToDefaults restored bReduceLightningFlashes=false"), Settings->bReduceLightningFlashes);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 20: Stress Time Windowing & Parameter Bounds
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_StressTimeWindowingTest,
	"UDSController.TimeWeather.StressTimeWindowing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_StressTimeWindowingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	// 1. StartTimeOfDay == StopTimeOfDay
	Comp->ServerSetClockWindow(1200.0f, 1200.0f, false, 240.0f, 10.0f);
	TestEqual(TEXT("ClockStartTime is 1200.0f"), Comp->GetState().ClockStartTime, 1200.0f);
	TestEqual(TEXT("ClockStopTime is 1200.0f"), Comp->GetState().ClockStopTime, 1200.0f);
	TestEqual(TEXT("Initial TimeOfDay is 1200.0f"), Comp->GetTimeOfDay(), 1200.0f);

	bool bStopReachedEventFired = false;
	int32 StopEventFireCount = 0;
	Comp->OnClockStopTimeReachedNative.AddLambda([&](const FUDSC_TimeWeatherState& State)
	{
		bStopReachedEventFired = true;
		StopEventFireCount++;
	});

	// Tick once: since StartTime == StopTime, stop deadline is reached immediately on tick
	Comp->TickComponent(1.0f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("bClockStopReached latched immediately"), Comp->GetState().bClockStopReached);
	TestTrue(TEXT("OnClockStopTimeReached fired on tick"), bStopReachedEventFired);
	TestEqual(TEXT("Stop event fired exactly once"), StopEventFireCount, 1);
	TestEqual(TEXT("Time remains at 1200.0f"), Comp->GetTimeOfDay(), 1200.0f);

	// Ticking again must be safe, no infinite loops, no extra events
	Comp->TickComponent(10.0f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("Stop event not refired"), StopEventFireCount, 1);
	TestEqual(TEXT("Time remains at 1200.0f after repeated tick"), Comp->GetTimeOfDay(), 1200.0f);

	// 2. StartTimeOfDay > StopTimeOfDay (Inverted window)
	Comp->ServerSetClockWindow(1800.0f, 600.0f, false, 240.0f, 10.0f);
	TestTrue(TEXT("ClockStopTime clamped to at least ClockStartTime"), Comp->GetState().ClockStopTime >= Comp->GetState().ClockStartTime);
	TestEqual(TEXT("TimeOfDay clamped to start time 1800.0f"), Comp->GetTimeOfDay(), 1800.0f);

	// 3. Extremely small FullDayRealSeconds (clamped to >= 1.0f)
	Comp->ServerSetClockWindow(800.0f, 2400.0f, false, 0.0001f, 10.0f);
	TestTrue(TEXT("FullDayRealSeconds clamped to >= 1.0f"), Comp->GetState().FullDayRealSeconds >= 1.0f);
	Comp->TickComponent(0.016f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("TimeOfDay is valid and finite"), !FMath::IsNaN(Comp->GetTimeOfDay()) && Comp->GetTimeOfDay() >= 800.0f);

	// 4. Massive FullDayRealSeconds (1,000,000s)
	Comp->ServerSetClockWindow(800.0f, 2400.0f, false, 1000000.0f, 10.0f);
	TestEqual(TEXT("Massive FullDayRealSeconds accepted"), Comp->GetState().FullDayRealSeconds, 1000000.0f);
	Comp->TickComponent(1.0f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("TimeOfDay did not step prematurely under 1s delta"), Comp->GetTimeOfDay(), 800.0f);
	// StepRealSeconds = (1000000 / 1440) * 10 = 6944.44s. Tick 7000s to step exactly 10 game minutes.
	Comp->TickComponent(7000.0f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("TimeOfDay stepped by 10 minutes to 810.0f"), Comp->GetTimeOfDay(), 810.0f);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 21: Stress Delta Times, Large Jumps & Accumulator Drift
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_StressDeltaTimesAndPrecisionTest,
	"UDSController.TimeWeather.StressDeltaTimesAndPrecision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_StressDeltaTimesAndPrecisionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	// Baseline window: 8:00 to 24:00, 240.0s full day, 10.0 min step.
	// StepRealSeconds = (240 / 1440) * 10 = 1.666667s.
	Comp->ServerSetClockWindow(800.0f, 2400.0f, false, 240.0f, 10.0f);

	// 1. Wild tiny delta times: 100 frames of 0.0001s (total 0.01s)
	for (int32 Frame = 0; Frame < 100; ++Frame)
	{
		Comp->TickComponent(0.0001f, LEVELTICK_All, nullptr);
	}
	TestEqual(TEXT("Accumulator did not prematurely step on tiny deltas"), Comp->GetTimeOfDay(), 800.0f);

	// 2. Wild massive delta time: 500.0s in a single frame
	TArray<int32> BroadcastHours;
	Comp->OnHourChangedNative.AddLambda([&](int32 NewHour, const FUDSC_TimeWeatherState& State)
	{
		BroadcastHours.Add(NewHour);
	});

	bool bStopReached = false;
	Comp->OnClockStopTimeReachedNative.AddLambda([&](const FUDSC_TimeWeatherState& State)
	{
		bStopReached = true;
	});

	// 500.0s at 6 game min/sec = 3000 game minutes. 800 (480 min) + 3000 min = 3480 min > 1440 min (24:00).
	Comp->TickComponent(500.0f, LEVELTICK_All, nullptr);

	TestEqual(TEXT("Clamped to stop time 2400.0f"), Comp->GetTimeOfDay(), 2400.0f);
	TestTrue(TEXT("Stop reached on massive frame"), bStopReached);
	TestTrue(TEXT("Broadcasted multiple hour changes"), BroadcastHours.Num() >= 15);
	TestTrue(TEXT("Final broadcast hour is 0 (24:00)"), BroadcastHours.Contains(0));

	// 3. Precision & zero drift stress test across 6,000 jittered frames
	// Reset window to 800.0f
	Comp->ServerSetClockWindow(800.0f, 2400.0f, false, 240.0f, 10.0f);
	// Total real seconds: 100.0s. 100.0s * (1440 / 240) = 600.0 game minutes = 10.0 hours.
	// 800 (8:00) + 10:00 = 1800 (18:00).
	// We run 6,000 frames using cycling deltas: { 0.010f, 0.015f, 0.025f } (sum = 0.050f per triplet).
	// 2,000 triplets = 6,000 frames, exactly 100.0 seconds.
	constexpr float JitterDeltas[3] = { 0.010f, 0.015f, 0.025f };
	for (int32 Step = 0; Step < 6000; ++Step)
	{
		Comp->TickComponent(JitterDeltas[Step % 3], LEVELTICK_All, nullptr);
	}

	// Step size is 10 game minutes. Total 600 minutes / 10 = exactly 60 steps.
	TestEqual(TEXT("Exact clock time with zero drift after 6000 jittered frames"), Comp->GetTimeOfDay(), 1800.0f);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 22: Stress Multi-Source Pause Tokens
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_StressMultiSourcePauseTokensTest,
	"UDSController.TimeWeather.StressMultiSourcePauseTokens",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_StressMultiSourcePauseTokensTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	Comp->ServerSetClockWindow(800.0f, 2400.0f, false, 240.0f, 10.0f);

	// 1. Repeated pause calls with same token name (idempotency check)
	Comp->ServerSetClockPaused(FName(TEXT("Dialogue")), true);
	Comp->ServerSetClockPaused(FName(TEXT("Dialogue")), true);
	Comp->ServerSetClockPaused(FName(TEXT("Dialogue")), true);
	TestTrue(TEXT("Clock is paused"), Comp->IsClockPaused());
	TestEqual(TEXT("Token count is exactly 1"), Comp->GetActivePauseReasons().Num(), 1);
	TestTrue(TEXT("Has Dialogue token"), Comp->HasPauseReason(FName(TEXT("Dialogue"))));

	// 2. Unpausing a non-existent token does not unpause or corrupt set
	Comp->ServerSetClockPaused(FName(TEXT("GhostToken_XYZ")), false);
	TestTrue(TEXT("Still paused after non-existent unpause"), Comp->IsClockPaused());
	TestEqual(TEXT("Token count remains 1"), Comp->GetActivePauseReasons().Num(), 1);

	// 3. Rapid interleaved pausing from 5 distinct sources
	const FName SourceTokens[5] = {
		FName(TEXT("Menu")),
		FName(TEXT("Inventory")),
		FName(TEXT("Cutscene")),
		FName(TEXT("Minigame")),
		FName(TEXT("PhotoMode"))
	};
	for (int32 Idx = 0; Idx < 5; ++Idx)
	{
		Comp->ServerSetClockPaused(SourceTokens[Idx], true);
	}
	// Dialogue + 5 sources = 6 tokens
	TestEqual(TEXT("Total tokens is 6"), Comp->GetActivePauseReasons().Num(), 6);
	TestTrue(TEXT("Clock paused"), Comp->IsClockPaused());

	// Ticking while paused must not advance
	for (int32 TickIdx = 0; TickIdx < 20; ++TickIdx)
	{
		Comp->TickComponent(1.0f, LEVELTICK_All, nullptr);
	}
	TestEqual(TEXT("Clock strictly halted during multi-pause"), Comp->GetTimeOfDay(), 800.0f);

	// Interleaved unpausing: remove Dialogue, Menu, Inventory (3 removed, 3 remain)
	Comp->ServerSetClockPaused(FName(TEXT("Dialogue")), false);
	Comp->ServerSetClockPaused(FName(TEXT("Menu")), false);
	Comp->ServerSetClockPaused(FName(TEXT("Inventory")), false);
	TestTrue(TEXT("Still paused with 3 remaining tokens"), Comp->IsClockPaused());
	TestEqual(TEXT("Token count is 3"), Comp->GetActivePauseReasons().Num(), 3);

	// Remove Cutscene, Minigame (1 remains: PhotoMode)
	Comp->ServerSetClockPaused(FName(TEXT("Cutscene")), false);
	Comp->ServerSetClockPaused(FName(TEXT("Minigame")), false);
	TestTrue(TEXT("Still paused with PhotoMode"), Comp->IsClockPaused());
	TestEqual(TEXT("Token count is 1"), Comp->GetActivePauseReasons().Num(), 1);

	// Remove last token PhotoMode
	Comp->ServerSetClockPaused(FName(TEXT("PhotoMode")), false);
	TestFalse(TEXT("Fully resumed when all tokens cleared"), Comp->IsClockPaused());
	TestEqual(TEXT("Token count is 0"), Comp->GetActivePauseReasons().Num(), 0);

	// Now ticking must advance normally
	Comp->TickComponent(5.0f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("Clock advanced after full resumption"), Comp->GetTimeOfDay(), 830.0f);

	// 4. ServerClearAllPauseReasons stress test
	for (int32 Idx = 0; Idx < 5; ++Idx)
	{
		Comp->ServerSetClockPaused(SourceTokens[Idx], true);
	}
	TestTrue(TEXT("Clock paused before clear"), Comp->IsClockPaused());
	Comp->ServerClearAllPauseReasons();
	TestFalse(TEXT("Clock unpaused after ServerClearAllPauseReasons"), Comp->IsClockPaused());
	TestEqual(TEXT("Active tokens empty after clear"), Comp->GetActivePauseReasons().Num(), 0);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 23: Stress Calendar Leap Years & Month/Year Rollover
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_StressCalendarLeapYearsAndRolloverTest,
	"UDSController.TimeWeather.StressCalendarLeapYearsAndRollover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_StressCalendarLeapYearsAndRolloverTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	UUDSC_CalendarConfigAsset* GregConfig = NewObject<UUDSC_CalendarConfigAsset>(Actor);
	GregConfig->CalendarMode = EUDSC_CalendarMode::ContinuousGregorian;
	Comp->ServerSetCalendarConfig(GregConfig, false);

	// 1. Leap year 2028 (divisible by 4): Feb 28 -> Feb 29 -> March 1
	Comp->ServerInitializeCalendar(2028, 2);
	FUDSC_TimeWeatherSaveData Save;
	Comp->CaptureSaveState(Save);
	Save.State.CurrentDate.Day = 28;
	Save.State.Day = 28;
	Comp->ApplySaveState(Save);
	TestEqual(TEXT("Set to 2028-02-28"), Comp->GetCurrentDate().Day, 28);

	Comp->ServerAdvanceToNextDay();
	TestEqual(TEXT("2028 Feb 28 advances to Feb 29 (Leap Day)"), Comp->GetCurrentDate().Day, 29);
	TestEqual(TEXT("Month is still 2"), Comp->GetCurrentDate().Month, 2);
	TestEqual(TEXT("Year is still 2028"), Comp->GetCurrentDate().Year, 2028);

	Comp->ServerAdvanceToNextDay();
	TestEqual(TEXT("2028 Feb 29 advances to March 1"), Comp->GetCurrentDate().Day, 1);
	TestEqual(TEXT("Month is 3"), Comp->GetCurrentDate().Month, 3);
	TestEqual(TEXT("Year is 2028"), Comp->GetCurrentDate().Year, 2028);

	// 2. Non-leap year 2027: Feb 28 -> March 1
	Comp->ServerInitializeCalendar(2027, 2);
	Comp->CaptureSaveState(Save);
	Save.State.CurrentDate.Day = 28;
	Save.State.Day = 28;
	Comp->ApplySaveState(Save);

	Comp->ServerAdvanceToNextDay();
	TestEqual(TEXT("2027 Feb 28 advances directly to March 1"), Comp->GetCurrentDate().Day, 1);
	TestEqual(TEXT("Month is 3"), Comp->GetCurrentDate().Month, 3);

	// 3. Century leap year 2000 (divisible by 400): Feb 28 -> Feb 29 -> March 1
	Comp->ServerInitializeCalendar(2000, 2);
	Comp->CaptureSaveState(Save);
	Save.State.CurrentDate.Day = 28;
	Save.State.Day = 28;
	Comp->ApplySaveState(Save);

	Comp->ServerAdvanceToNextDay();
	TestEqual(TEXT("2000 Feb 28 advances to Feb 29"), Comp->GetCurrentDate().Day, 29);
	Comp->ServerAdvanceToNextDay();
	TestEqual(TEXT("2000 Feb 29 advances to March 1"), Comp->GetCurrentDate().Day, 1);

	// 4. Century non-leap year 2100 (divisible by 100, not 400): Feb 28 -> March 1
	Comp->ServerInitializeCalendar(2100, 2);
	Comp->CaptureSaveState(Save);
	Save.State.CurrentDate.Day = 28;
	Save.State.Day = 28;
	Comp->ApplySaveState(Save);

	Comp->ServerAdvanceToNextDay();
	TestEqual(TEXT("2100 Feb 28 advances directly to March 1"), Comp->GetCurrentDate().Day, 1);

	// 5. Default fallback leap year without CalendarConfig
	Comp->ServerSetCalendarConfig(nullptr, false);
	Comp->ServerInitializeCalendar(2028, 2);
	Comp->CaptureSaveState(Save);
	Save.State.CurrentDate.Day = 28;
	Save.State.Day = 28;
	Comp->ApplySaveState(Save);

	Comp->ServerAdvanceToNextDay();
	TestEqual(TEXT("Fallback: 2028 Feb 28 advances to Feb 29"), Comp->GetCurrentDate().Day, 29);
	Comp->ServerAdvanceToNextDay();
	TestEqual(TEXT("Fallback: 2028 Feb 29 advances to March 1"), Comp->GetCurrentDate().Day, 1);

	// 6. Year rollover: 2026-12-31 -> 2027-01-01
	Comp->ServerSetCalendarConfig(GregConfig, false);
	Comp->ServerInitializeCalendar(2026, 12);
	Comp->CaptureSaveState(Save);
	Save.State.CurrentDate.Day = 31;
	Save.State.Day = 31;
	Comp->ApplySaveState(Save);

	Comp->ServerAdvanceToNextDay();
	TestEqual(TEXT("Year rolled to 2027"), Comp->GetCurrentDate().Year, 2027);
	TestEqual(TEXT("Month rolled to 1"), Comp->GetCurrentDate().Month, 1);
	TestEqual(TEXT("Day rolled to 1"), Comp->GetCurrentDate().Day, 1);
	TestEqual(TEXT("DayOfWeek is 4 (Friday)"), Comp->GetState().DayOfWeek, 4);
	TestEqual(TEXT("MonthDayCount is 31 for January"), Comp->GetState().MonthDayCount, 31);
	TestEqual(TEXT("CompletedDaysInMonth reset to 0"), Comp->GetState().CompletedDaysInMonth, 0);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 24: Stress Sparse Calendar Event Month-End Termination
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_StressSparseCalendarTerminationTest,
	"UDSController.TimeWeather.StressSparseCalendarTermination",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_StressSparseCalendarTerminationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	UUDSC_CalendarConfigAsset* SparseConfig = NewObject<UUDSC_CalendarConfigAsset>(Actor);
	SparseConfig->CalendarMode = EUDSC_CalendarMode::SparseEventDriven;
	SparseConfig->DefaultRandomDaysWithoutEvents = 2;

	// Month 5 rule with terminating event on Day 15
	FUDSC_MonthCalendarRule RuleMay;
	RuleMay.Month = 5;
	FUDSC_CalendarEventRule EventMay;
	EventMay.EventId = FName(TEXT("SpringFlowerFestival"));
	EventMay.Day = 15;
	EventMay.bEndMonthAfterEvent = true;
	EventMay.RandomTownDaysBefore = 1;
	EventMay.RandomTownDaysAfter = 2; // Should be ignored because bEndMonthAfterEvent is true
	RuleMay.FixedEvents.Add(EventMay);
	SparseConfig->MonthRules.Add(RuleMay);

	// Month 12 rule with terminating event on Day 20
	FUDSC_MonthCalendarRule RuleDec;
	RuleDec.Month = 12;
	FUDSC_CalendarEventRule EventDec;
	EventDec.EventId = FName(TEXT("EndYearGala"));
	EventDec.Day = 20;
	EventDec.bEndMonthAfterEvent = true;
	EventDec.RandomTownDaysBefore = 1;
	RuleDec.FixedEvents.Add(EventDec);
	SparseConfig->MonthRules.Add(RuleDec);

	Comp->ServerSetCalendarConfig(SparseConfig, false);

	// 1. Verify May schedule ends strictly on Day 15
	const TArray<FUDSC_CalendarDate> MaySchedule = Comp->GetMonthSchedule(2026, 5);
	TestTrue(TEXT("May schedule has entries"), MaySchedule.Num() > 0);
	int32 MaxDayInMay = 0;
	for (const FUDSC_CalendarDate& D : MaySchedule)
	{
		MaxDayInMay = FMath::Max(MaxDayInMay, D.Day);
	}
	TestEqual(TEXT("Max scheduled day in May is 15"), MaxDayInMay, 15);
	TestEqual(TEXT("Last scheduled day in May is 15"), MaySchedule.Last().Day, 15);
	TestEqual(TEXT("Last entry is SpringFlowerFestival"), MaySchedule.Last().EventId, FName(TEXT("SpringFlowerFestival")));

	// 2. Advance from Day 15 -> Must roll into Month 6
	Comp->ServerInitializeCalendar(2026, 5);
	FUDSC_TimeWeatherSaveData Save;
	Comp->CaptureSaveState(Save);
	Save.State.CurrentDate = MaySchedule.Last();
	Save.State.Day = 15;
	Comp->ApplySaveState(Save);

	Comp->ServerAdvanceToNextDay();
	TestEqual(TEXT("Advanced past terminating event into Month 6"), Comp->GetCurrentDate().Month, 6);
	TestEqual(TEXT("CompletedDaysInMonth reset to 0 in new month"), Comp->GetState().CompletedDaysInMonth, 0);

	// 3. Month 12 terminating event rolls over to Year + 1, Month 1
	Comp->ServerInitializeCalendar(2026, 12);
	const TArray<FUDSC_CalendarDate> DecSchedule = Comp->GetMonthSchedule(2026, 12);
	Comp->CaptureSaveState(Save);
	Save.State.CurrentDate = DecSchedule.Last();
	Save.State.Day = DecSchedule.Last().Day;
	Comp->ApplySaveState(Save);

	Comp->ServerAdvanceToNextDay();
	TestEqual(TEXT("Advanced past Dec terminating event into Year 2027"), Comp->GetCurrentDate().Year, 2027);
	TestEqual(TEXT("Advanced past Dec terminating event into Month 1"), Comp->GetCurrentDate().Month, 1);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 25: Forecast Adversarial Stress (Past, Today, Tomorrow, Future, Unscheduled, Consistency, Fallbacks)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_ForecastAdversarialStressTest,
	"UDSController.TimeWeather.ForecastAdversarialStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_ForecastAdversarialStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* Actor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* Comp = NewObject<UUDSC_TimeWeatherComponent>(Actor);
	Comp->RegisterComponent();

	UUDSC_ClimateProfileAsset* Climate = UDSC_TimeWeatherTestHelpers::CreateTestClimateProfile(Actor);
	Comp->ServerSetClimateProfile(Climate);

	// Setup Calendar to 2026-06-15
	Comp->ServerInitializeCalendar(2026, 6);
	FUDSC_TimeWeatherSaveData Save;
	Comp->CaptureSaveState(Save);
	Save.State.CurrentDate.Day = 15;
	Save.State.Day = 15;
	Comp->ApplySaveState(Save);

	// Set active live weather to Rain_Light
	Comp->ServerSetWeatherByPresetId(FName(TEXT("Rain_Light")), 10.0f);
	TestEqual(TEXT("Live weather is Rain_Light"), Comp->GetWeatherPresetId(), FName(TEXT("Rain_Light")));

	// 1. Forecast for Past Date (e.g. 2025-11-20)
	FUDSC_CalendarDate DatePast;
	DatePast.Year = 2025;
	DatePast.Month = 11;
	DatePast.Day = 20;
	FUDSC_WeatherForecastSummary ForecastPast;
	const bool bPastOk = Comp->BuildWeatherForecastForDate(DatePast, false, ForecastPast);
	TestTrue(TEXT("Past date forecast succeeded"), bPastOk);
	TestTrue(TEXT("Past date forecast is valid"), ForecastPast.IsValid());
	TestFalse(TEXT("Past date is not current town date"), ForecastPast.bCurrentTownDate);
	TestTrue(TEXT("Past date temp range valid"), ForecastPast.MinTemperatureCelsius <= ForecastPast.MaxTemperatureCelsius);

	// 2. Forecast for Today (2026-06-15) with bUseCurrentLiveWeather = true
	FUDSC_CalendarDate DateToday;
	DateToday.Year = 2026;
	DateToday.Month = 6;
	DateToday.Day = 15;
	FUDSC_WeatherForecastSummary ForecastToday;
	const bool bTodayOk = Comp->BuildWeatherForecastForDate(DateToday, true, ForecastToday);
	TestTrue(TEXT("Today forecast succeeded"), bTodayOk);
	TestTrue(TEXT("Today forecast is marked as current town date"), ForecastToday.bCurrentTownDate);
	TestEqual(TEXT("Today forecast reflects active live weather Rain_Light"), ForecastToday.PrimaryWeatherPresetId, FName(TEXT("Rain_Light")));
	TestTrue(TEXT("Today forecast reflects rain gameplay flag"), ForecastToday.bCountsAsRain);

	// 3. Forecast for Tomorrow (2026-06-16)
	FUDSC_CalendarDate DateTomorrow;
	DateTomorrow.Year = 2026;
	DateTomorrow.Month = 6;
	DateTomorrow.Day = 16;
	FUDSC_WeatherForecastSummary ForecastTomorrow;
	const bool bTomorrowOk = Comp->BuildWeatherForecastForDate(DateTomorrow, false, ForecastTomorrow);
	TestTrue(TEXT("Tomorrow forecast succeeded"), bTomorrowOk);
	TestTrue(TEXT("Tomorrow forecast is valid"), ForecastTomorrow.IsValid());
	TestFalse(TEXT("Tomorrow forecast is not current town date"), ForecastTomorrow.bCurrentTownDate);

	// 4. Forecast for 1 Year into the Future (2027-06-15)
	FUDSC_CalendarDate DateFuture;
	DateFuture.Year = 2027;
	DateFuture.Month = 6;
	DateFuture.Day = 15;
	FUDSC_WeatherForecastSummary ForecastFuture;
	const bool bFutureOk = Comp->BuildWeatherForecastForDate(DateFuture, false, ForecastFuture);
	TestTrue(TEXT("1 year future forecast succeeded"), bFutureOk);
	TestTrue(TEXT("Future forecast is valid"), ForecastFuture.IsValid());
	TestFalse(TEXT("Future date is not current town date"), ForecastFuture.bCurrentTownDate);

	// 5. Forecast for Unscheduled Dates in Fixed Days Calendar (Month 2, Day 29 in a 28-day month)
	UUDSC_CalendarConfigAsset* FixedConfig = NewObject<UUDSC_CalendarConfigAsset>(Actor);
	FixedConfig->CalendarMode = EUDSC_CalendarMode::FixedDaysPerMonth;
	FixedConfig->FixedDaysCount = 28;
	Comp->ServerSetCalendarConfig(FixedConfig, false);

	FUDSC_CalendarDate DateUnscheduled;
	DateUnscheduled.Year = 2026;
	DateUnscheduled.Month = 2;
	DateUnscheduled.Day = 29; // Valid calendar date outside 28 scheduled days
	FUDSC_WeatherForecastSummary ForecastUnscheduled;
	const bool bUnscheduledOk = Comp->BuildWeatherForecastForDate(DateUnscheduled, false, ForecastUnscheduled);
	TestTrue(TEXT("Unscheduled date forecast succeeded"), bUnscheduledOk);
	TestTrue(TEXT("Unscheduled date forecast is valid"), ForecastUnscheduled.IsValid());

	// 6. Deterministic Consistency Stress Test (Calling forecast 10 times for same date yields identical results)
	FUDSC_WeatherForecastSummary BaselineForecast;
	Comp->BuildWeatherForecastForDate(DateFuture, false, BaselineForecast);
	for (int32 Iter = 0; Iter < 10; ++Iter)
	{
		FUDSC_WeatherForecastSummary IterForecast;
		const bool bIterOk = Comp->BuildWeatherForecastForDate(DateFuture, false, IterForecast);
		TestTrue(TEXT("Deterministic iteration succeeded"), bIterOk);
		TestEqual(TEXT("Identical PrimaryWeatherPresetId"), IterForecast.PrimaryWeatherPresetId, BaselineForecast.PrimaryWeatherPresetId);
		TestEqual(TEXT("Identical MinTemperatureCelsius"), IterForecast.MinTemperatureCelsius, BaselineForecast.MinTemperatureCelsius);
		TestEqual(TEXT("Identical MaxTemperatureCelsius"), IterForecast.MaxTemperatureCelsius, BaselineForecast.MaxTemperatureCelsius);
		TestEqual(TEXT("Identical MinHumidityPercent"), IterForecast.MinHumidityPercent, BaselineForecast.MinHumidityPercent);
		TestEqual(TEXT("Identical MaxHumidityPercent"), IterForecast.MaxHumidityPercent, BaselineForecast.MaxHumidityPercent);
		TestEqual(TEXT("Identical PrecipitationTendency"), IterForecast.PrecipitationTendency, BaselineForecast.PrecipitationTendency);
		TestEqual(TEXT("Identical bCountsAsRain"), IterForecast.bCountsAsRain, BaselineForecast.bCountsAsRain);
		TestEqual(TEXT("Identical HistoricalSampleYears"), IterForecast.HistoricalSampleYears, BaselineForecast.HistoricalSampleYears);
	}

	// 7. Fallback when ClimateProfile is null
	Comp->ServerSetClimateProfile(nullptr);
	FUDSC_WeatherForecastSummary NullFallbackForecast;
	const bool bNullProfileOk = Comp->BuildWeatherForecastForDate(DateToday, false, NullFallbackForecast);
	TestTrue(TEXT("Null ClimateProfile fallback succeeded"), bNullProfileOk);
	TestTrue(TEXT("Null ClimateProfile fallback is valid"), NullFallbackForecast.IsValid());
	TestEqual(TEXT("Null fallback preset is Clear_Skies"), NullFallbackForecast.PrimaryWeatherPresetId, FName(TEXT("Clear_Skies")));
	TestEqual(TEXT("Null fallback min temp is 15.0"), NullFallbackForecast.MinTemperatureCelsius, 15.0f);
	TestEqual(TEXT("Null fallback max temp is 22.0"), NullFallbackForecast.MaxTemperatureCelsius, 22.0f);
	TestFalse(TEXT("Null fallback does not count as rain"), NullFallbackForecast.bCountsAsRain);

	// 8. Fallback when ClimateProfile is unconfigured (empty palette)
	UUDSC_ClimateProfileAsset* UnconfiguredClimate = NewObject<UUDSC_ClimateProfileAsset>(Actor);
	Comp->ServerSetClimateProfile(UnconfiguredClimate);
	FUDSC_WeatherForecastSummary UnconfiguredForecast;
	Comp->BuildWeatherForecastForDate(DateToday, false, UnconfiguredForecast);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 26: Save/Load Adversarial Stress (Mid-Clock, 3 Pause Tokens, Transition Snapshot, Corrupt Data Rejection)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_SaveLoadAdversarialStressTest,
	"UDSController.TimeWeather.SaveLoadAdversarialStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_SaveLoadAdversarialStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* ActorA = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* CompA = NewObject<UUDSC_TimeWeatherComponent>(ActorA);
	CompA->RegisterComponent();

	UUDSC_ClimateProfileAsset* Climate = UDSC_TimeWeatherTestHelpers::CreateTestClimateProfile(ActorA);
	CompA->ServerSetClimateProfile(Climate);

	// 1. Setup Component A: custom calendar (2028-09-21), mid-clock 1430.0f
	CompA->ServerInitializeCalendar(2028, 9);
	CompA->ServerSetTimeOfDay(1430.0f);
	FUDSC_TimeWeatherSaveData InitSave;
	CompA->CaptureSaveState(InitSave);
	InitSave.State.CurrentDate.Day = 21;
	InitSave.State.Day = 21;
	CompA->ApplySaveState(InitSave);

	// 2. Add 3 active pause tokens from different systems
	CompA->ServerSetClockPaused(FName(TEXT("Dialogue")), true);
	CompA->ServerSetClockPaused(FName(TEXT("MiniGameVoting")), true);
	CompA->ServerSetClockPaused(FName(TEXT("InventoryMenu")), true);
	TestTrue(TEXT("CompA is paused"), CompA->IsClockPaused());
	TestEqual(TEXT("CompA has 3 pause tokens"), CompA->GetActivePauseReasons().Num(), 3);

	// 3. Set weather preset
	CompA->ServerSetWeatherByPresetId(FName(TEXT("Rain_Light")), 25.0f);

	// 4. Capture Save State
	FUDSC_TimeWeatherSaveData SaveData;
	CompA->CaptureSaveState(SaveData);
	TestTrue(TEXT("SaveData is valid"), SaveData.IsValid());
	TestEqual(TEXT("Captured TimeOfDay is 1430.0f"), SaveData.State.TimeOfDay, 1430.0f);
	TestEqual(TEXT("Captured Year is 2028"), SaveData.State.CurrentDate.Year, 2028);
	TestEqual(TEXT("Captured Month is 9"), SaveData.State.CurrentDate.Month, 9);
	TestEqual(TEXT("Captured Day is 21"), SaveData.State.CurrentDate.Day, 21);
	TestEqual(TEXT("Captured pause reason count is 3"), SaveData.ActivePauseReasons.Num(), 3);

	// 5. Inject active UDW mid-transition snapshot
	SaveData.WeatherTransition.bTransitionActive = true;
	SaveData.WeatherTransition.bHasOldWeatherState = true;
	SaveData.WeatherTransition.TransitionDuration = 60.0;
	SaveData.WeatherTransition.TransitionTimer = 22.5;
	SaveData.WeatherTransition.OldWeatherState.CloudCoverage = 0.85;
	SaveData.WeatherTransition.OldWeatherState.Rain = 0.6;
	SaveData.WeatherTransitionState = SaveData.WeatherTransition;
	TestTrue(TEXT("WeatherTransition is resumable"), SaveData.WeatherTransition.IsResumable());

	// 6. Instantiate fresh Component B on fresh Actor B
	AActor* ActorB = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* CompB = NewObject<UUDSC_TimeWeatherComponent>(ActorB);
	CompB->RegisterComponent();

	// Verify CompB starts with clean defaults
	TestEqual(TEXT("CompB default Year"), CompB->GetCurrentDate().Year, 2026);
	TestEqual(TEXT("CompB default TimeOfDay"), CompB->GetTimeOfDay(), 800.0f);
	TestFalse(TEXT("CompB default paused is false"), CompB->IsClockPaused());
	TestEqual(TEXT("CompB default pause tokens is 0"), CompB->GetActivePauseReasons().Num(), 0);

	// 7. Apply Save State to CompB
	const bool bApplyOk = CompB->ApplySaveState(SaveData);
	TestTrue(TEXT("ApplySaveState succeeded on CompB"), bApplyOk);

	// Verify 100% faithful restoration
	TestEqual(TEXT("Restored Year is 2028"), CompB->GetCurrentDate().Year, 2028);
	TestEqual(TEXT("Restored Month is 9"), CompB->GetCurrentDate().Month, 9);
	TestEqual(TEXT("Restored Day is 21"), CompB->GetCurrentDate().Day, 21);
	TestEqual(TEXT("Restored TimeOfDay is 1430.0f"), CompB->GetTimeOfDay(), 1430.0f);
	TestTrue(TEXT("Restored clock is paused"), CompB->IsClockPaused());
	TestEqual(TEXT("Restored pause token count is 3"), CompB->GetActivePauseReasons().Num(), 3);
	TestTrue(TEXT("Restored Dialogue token"), CompB->HasPauseReason(FName(TEXT("Dialogue"))));
	TestTrue(TEXT("Restored MiniGameVoting token"), CompB->HasPauseReason(FName(TEXT("MiniGameVoting"))));
	TestTrue(TEXT("Restored InventoryMenu token"), CompB->HasPauseReason(FName(TEXT("InventoryMenu"))));
	TestEqual(TEXT("Restored WeatherPresetId is Rain_Light"), CompB->GetWeatherPresetId(), FName(TEXT("Rain_Light")));

	// Stepwise unpausing: remove one by one
	CompB->ServerSetClockPaused(FName(TEXT("Dialogue")), false);
	TestTrue(TEXT("Still paused with 2 tokens remaining"), CompB->IsClockPaused());
	CompB->ServerSetClockPaused(FName(TEXT("MiniGameVoting")), false);
	TestTrue(TEXT("Still paused with 1 token remaining"), CompB->IsClockPaused());
	CompB->ServerSetClockPaused(FName(TEXT("InventoryMenu")), false);
	TestFalse(TEXT("Unpaused when all 3 tokens removed"), CompB->IsClockPaused());

	// 8. Corrupt Save Data Stress Testing (Ensure ApplySaveState gracefully rejects and does not corrupt state)
	// Subcase A: Negative Clock
	FUDSC_TimeWeatherSaveData CorruptNegativeClock = SaveData;
	CorruptNegativeClock.State.TimeOfDay = -100.0f;
	TestFalse(TEXT("Negative clock save is invalid"), CorruptNegativeClock.IsValid());
	const bool bRejectNegative = CompB->ApplySaveState(CorruptNegativeClock);
	TestFalse(TEXT("ApplySaveState rejected negative clock"), bRejectNegative);
	TestEqual(TEXT("CompB TimeOfDay uncorrupted"), CompB->GetTimeOfDay(), 1430.0f);

	// Subcase B: Invalid Month (Month = 13)
	FUDSC_TimeWeatherSaveData CorruptMonth = SaveData;
	CorruptMonth.State.CurrentDate.Month = 13;
	TestFalse(TEXT("Month 13 save is invalid"), CorruptMonth.IsValid());
	const bool bRejectMonth = CompB->ApplySaveState(CorruptMonth);
	TestFalse(TEXT("ApplySaveState rejected month 13"), bRejectMonth);
	TestEqual(TEXT("CompB Month uncorrupted"), CompB->GetCurrentDate().Month, 9);

	// Subcase C: Invalid Day (Day = 0)
	FUDSC_TimeWeatherSaveData CorruptDay = SaveData;
	CorruptDay.State.CurrentDate.Day = 0;
	TestFalse(TEXT("Day 0 save is invalid"), CorruptDay.IsValid());
	const bool bRejectDay = CompB->ApplySaveState(CorruptDay);
	TestFalse(TEXT("ApplySaveState rejected day 0"), bRejectDay);
	TestEqual(TEXT("CompB Day uncorrupted"), CompB->GetCurrentDate().Day, 21);

	// Subcase D: Invalid Year (Year = -5)
	FUDSC_TimeWeatherSaveData CorruptYear = SaveData;
	CorruptYear.State.CurrentDate.Year = -5;
	TestFalse(TEXT("Year -5 save is invalid"), CorruptYear.IsValid());
	const bool bRejectYear = CompB->ApplySaveState(CorruptYear);
	TestFalse(TEXT("ApplySaveState rejected year -5"), bRejectYear);
	TestEqual(TEXT("CompB Year uncorrupted"), CompB->GetCurrentDate().Year, 2028);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 27: Authority Enforcement Adversarial Stress (Client RPC simulation & state corruption guards)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_AuthorityAdversarialStressTest,
	"UDSController.TimeWeather.AuthorityAdversarialStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_AuthorityAdversarialStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* ClientActor = UDSC_TimeWeatherTestHelpers::CreateClientProxyActor(World);
	UUDSC_TimeWeatherComponent* ClientComp = NewObject<UUDSC_TimeWeatherComponent>(ClientActor);
	ClientComp->RegisterComponent();

	TestFalse(TEXT("Client component has no authority"), ClientComp->HasAuthority());

	// Baseline state on client
	const FUDSC_TimeWeatherState BaselineState = ClientComp->GetState();
	TestEqual(TEXT("Baseline TimeOfDay is 800.0f"), BaselineState.TimeOfDay, 800.0f);
	TestEqual(TEXT("Baseline ClockStartTime is 800.0f"), BaselineState.ClockStartTime, 800.0f);
	TestEqual(TEXT("Baseline ClockStopTime is 2400.0f"), BaselineState.ClockStopTime, 2400.0f);
	TestEqual(TEXT("Baseline Year is 2026"), BaselineState.CurrentDate.Year, 2026);
	TestEqual(TEXT("Baseline Month is 1"), BaselineState.CurrentDate.Month, 1);
	TestEqual(TEXT("Baseline Day is 1"), BaselineState.CurrentDate.Day, 1);
	TestFalse(TEXT("Baseline not paused"), BaselineState.bClockPaused);

	// 1. Adversarial Call: ServerSetClockWindow from Client
	ClientComp->ServerSetClockWindow(1200.0f, 1600.0f, false, 60.0f, 2.0f);
	TestEqual(TEXT("TimeOfDay untouched after client ServerSetClockWindow"), ClientComp->GetTimeOfDay(), 800.0f);
	TestEqual(TEXT("ClockStartTime untouched"), ClientComp->GetState().ClockStartTime, 800.0f);
	TestEqual(TEXT("ClockStopTime untouched"), ClientComp->GetState().ClockStopTime, 2400.0f);
	TestEqual(TEXT("FullDayRealSeconds untouched"), ClientComp->GetState().FullDayRealSeconds, 240.0f);
	TestEqual(TEXT("ClockUpdateGameMinutes untouched"), ClientComp->GetState().ClockUpdateGameMinutes, 10.0f);

	// 2. Adversarial Call: ServerAdvanceToNextDay from Client
	const bool bAdvanceOk = ClientComp->ServerAdvanceToNextDay();
	TestFalse(TEXT("Client ServerAdvanceToNextDay returned false"), bAdvanceOk);
	TestEqual(TEXT("Day untouched"), ClientComp->GetCurrentDate().Day, 1);
	TestEqual(TEXT("TotalDaysAdvanced untouched"), ClientComp->GetState().TotalDaysAdvanced, 0);

	// 3. Adversarial Call: ServerSetClockPaused from Client
	ClientComp->ServerSetClockPaused(FName(TEXT("ExploitPauseToken")), true);
	TestFalse(TEXT("Clock remains unpaused on client"), ClientComp->IsClockPaused());
	TestFalse(TEXT("ExploitPauseToken not present"), ClientComp->HasPauseReason(FName(TEXT("ExploitPauseToken"))));
	TestEqual(TEXT("Active pause reasons empty"), ClientComp->GetActivePauseReasons().Num(), 0);

	// 4. Adversarial Call: ApplySaveState from Client
	FUDSC_TimeWeatherSaveData MaliciousSave;
	MaliciousSave.State.CurrentDate.Year = 2099;
	MaliciousSave.State.CurrentDate.Month = 12;
	MaliciousSave.State.CurrentDate.Day = 31;
	MaliciousSave.State.TimeOfDay = 2300.0f;
	const bool bApplyOk = ClientComp->ApplySaveState(MaliciousSave);
	TestFalse(TEXT("Client ApplySaveState returned false"), bApplyOk);
	TestEqual(TEXT("Year remained 2026"), ClientComp->GetCurrentDate().Year, 2026);
	TestEqual(TEXT("TimeOfDay remained 800.0f"), ClientComp->GetTimeOfDay(), 800.0f);

	// 5. Additional Mutating Calls on Non-Authority
	TestFalse(TEXT("Client ServerSetTimeOfDay rejected"), ClientComp->ServerSetTimeOfDay(1800.0f));
	TestEqual(TEXT("TimeOfDay remained 800.0f"), ClientComp->GetTimeOfDay(), 800.0f);

	ClientComp->ServerSetTimeSpeed(100.0f);
	TestEqual(TEXT("TimeSpeed remained 1.0f"), ClientComp->GetState().TimeSpeed, 1.0f);

	ClientComp->ServerSetClockAdvancementEnabled(false);
	ClientComp->TickComponent(10.0f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("TimeOfDay remained 800.0f after client tick"), ClientComp->GetTimeOfDay(), 800.0f);

	TestFalse(TEXT("Client ServerSetWeatherByPresetId rejected"), ClientComp->ServerSetWeatherByPresetId(FName(TEXT("Rain_Light"))));
	TestEqual(TEXT("Weather preset remained Clear_Skies"), ClientComp->GetWeatherPresetId(), FName(TEXT("Clear_Skies")));

	ClientComp->ServerClearAllPauseReasons();
	TestFalse(TEXT("Client remains unpaused"), ClientComp->IsClockPaused());

	TestFalse(TEXT("Client ServerInitializeCalendar rejected"), ClientComp->ServerInitializeCalendar(2035, 8));
	TestEqual(TEXT("Date remained 2026-01-01"), ClientComp->GetCurrentDate().Year, 2026);

	// Final check: Complete state integrity on client matches initial baseline
	TestTrue(TEXT("Client state perfectly uncorrupted"), ClientComp->GetState() == BaselineState);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 28: Batch 1 Regressions (TimeOfDayToUDSScale, GetAuthoredNameForField, Zero-Weight Guard, JSON Palette Remapping)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_Batch1RegressionsTest,
	"UDSController.TimeWeather.Batch1Regressions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_Batch1RegressionsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. TimeOfDayToUDSScale HHMM -> [0..2400) UDS decimal hour scale with >=2400 late-night wrap
	TestNearlyEqual(TEXT("0000 -> 0.0"), UUDSC_TimeWeatherComponent::TimeOfDayToUDSScale(0.0f), 0.0f, 0.01f);
	TestNearlyEqual(TEXT("0830 -> 850.0"), UUDSC_TimeWeatherComponent::TimeOfDayToUDSScale(830.0f), 850.0f, 0.01f);
	TestNearlyEqual(TEXT("1245 -> 1275.0"), UUDSC_TimeWeatherComponent::TimeOfDayToUDSScale(1245.0f), 1275.0f, 0.01f);
	TestNearlyEqual(TEXT("2400 -> 0.0 wrap"), UUDSC_TimeWeatherComponent::TimeOfDayToUDSScale(2400.0f), 0.0f, 0.01f);
	TestNearlyEqual(TEXT("2530 -> 150.0 wrap"), UUDSC_TimeWeatherComponent::TimeOfDayToUDSScale(2530.0f), 150.0f, 0.01f);
	TestNearlyEqual(TEXT("2600 -> 200.0 wrap"), UUDSC_TimeWeatherComponent::TimeOfDayToUDSScale(2600.0f), 200.0f, 0.01f);

	// 2. UUserDefinedStruct GetAuthoredNameForField lookup without DisplayName metadata (Cooked/Shipping safe)
	UUserDefinedStruct* MockUDStruct = NewObject<UUserDefinedStruct>(
		GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UUserDefinedStruct::StaticClass(), TEXT("UDSC_MockUDWStruct")));
	FDoubleProperty* CloudProp = new FDoubleProperty(
		MockUDStruct,
		FName(TEXT("CloudCoverage_12_0123456789ABCDEF0123456789ABCDEF")));
	CloudProp->SetPropertyFlags(CPF_Edit | CPF_BlueprintVisible);
	FBoolProperty* ActiveProp = new FBoolProperty(
		MockUDStruct,
		FName(TEXT("TransitionActive_3_FEDCBA9876543210FEDCBA9876543210")));
	ActiveProp->SetPropertyFlags(CPF_Edit | CPF_BlueprintVisible);
	ActiveProp->SetBoolSize(sizeof(bool), true);
	MockUDStruct->AddCppProperty(ActiveProp);
	MockUDStruct->AddCppProperty(CloudProp);
	MockUDStruct->Bind();
	MockUDStruct->StaticLink(true);

	TArray<uint8> StructBuffer;
	StructBuffer.SetNumZeroed(FMath::Max(16, MockUDStruct->GetStructureSize()));
	ActiveProp->SetPropertyValue_InContainer(StructBuffer.GetData(), true);

	TestTrue(
		TEXT("SetNumericStructProperty resolves GUID-suffixed UUserDefinedStruct field via GetAuthoredNameForField"),
		UUDSC_ControlSubsystem::SetNumericStructProperty(MockUDStruct, StructBuffer.GetData(), TEXT("Cloud Coverage"), 0.825));

	double ReadCloud = 0.0;
	TestTrue(
		TEXT("GetNumericStructProperty reads GUID-suffixed UUserDefinedStruct field via GetAuthoredNameForField"),
		UUDSC_ControlSubsystem::GetNumericStructProperty(MockUDStruct, StructBuffer.GetData(), TEXT("Cloud Coverage"), ReadCloud));
	TestNearlyEqual(TEXT("ReadCloud matches written 0.825"), ReadCloud, 0.825, 0.0001);

	bool bReadActive = false;
	TestTrue(
		TEXT("GetBoolStructProperty reads GUID-suffixed UUserDefinedStruct field via GetAuthoredNameForField"),
		UUDSC_ControlSubsystem::GetBoolStructProperty(MockUDStruct, StructBuffer.GetData(), TEXT("Transition Active"), bReadActive));
	TestTrue(TEXT("bReadActive is true"), bReadActive);

	// 3. PickWeatherIndex & ChooseWeatherIdFromWeights zero-weight guard + FindSlot miss returns nullptr
	FUDSC_CompiledClimateSlot ZeroLeadSlot;
	ZeroLeadSlot.SlotIndex = 0;
	ZeroLeadSlot.NormalizedWeights = { 0.0f, 0.0f, 1.0f };
	TestEqual(TEXT("PickWeatherIndex(0.0f) skips 0.0-weight entries at indices 0 and 1"), ZeroLeadSlot.PickWeatherIndex(0.0f), 2);

	FUDSC_CompiledClimateDayEntry SingleSlotDay;
	SingleSlotDay.Slots.Add(ZeroLeadSlot);
	TestNull(TEXT("FindSlot returns nullptr for missing slot index"), SingleSlotDay.FindSlot(15));
	TestNotNull(TEXT("FindSlot returns slot 0 when present"), SingleSlotDay.FindSlot(0));

	const TArray<FName> GuardIds = { FName(TEXT("Clear_Skies")), FName(TEXT("Foggy")), FName(TEXT("Rain_Light")) };
	const TArray<float> GuardWeights = { 0.0f, 0.0f, 1.0f };
	for (int32 Seed = 0; Seed < 16; ++Seed)
	{
		FRandomStream Stream(Seed);
		const FName Chosen = UUDSC_WeatherProbabilityEngine::ChooseWeatherIdFromWeights(
			GuardIds,
			GuardWeights,
			Stream,
			FName(TEXT("Clear_Skies")));
		TestEqual(TEXT("ChooseWeatherIdFromWeights never selects 0-weight entries"), Chosen, FName(TEXT("Rain_Light")));
	}

	// 4. JSON palette remapping & re-normalization (ResolveFromParsedJson & CompileJsonToCompiledEntries)
	const FString SchemaV2Json = TEXT(
		"{\n"
		"  \"schema_version\": 2,\n"
		"  \"sample_years\": 25,\n"
		"  \"weather_ids\": [\"Rain_Light\", \"Clear_Skies\", \"Obsolete_Preset\"],\n"
		"  \"entries\": [\n"
		"    {\n"
		"      \"m\": 1,\n"
		"      \"d\": 1,\n"
		"      \"temp_min\": 6.0,\n"
		"      \"temp_max\": 14.0,\n"
		"      \"humidity_min\": 55.0,\n"
		"      \"humidity_max\": 85.0,\n"
		"      \"slots\": [[0.6, 0.2, 0.2]]\n"
		"    }\n"
		"  ]\n"
		"}");

	TArray<FUDSC_WeatherPaletteEntry> TargetPalette;
	{
		FUDSC_WeatherPaletteEntry P0;
		P0.WeatherPresetId = FName(TEXT("Clear_Skies"));
		P0.Family = EUDSC_WeatherFamily::Clear;
		TargetPalette.Add(P0);

		FUDSC_WeatherPaletteEntry P1;
		P1.WeatherPresetId = FName(TEXT("Thunderstorm"));
		P1.Family = EUDSC_WeatherFamily::Storm;
		TargetPalette.Add(P1);

		FUDSC_WeatherPaletteEntry P2;
		P2.WeatherPresetId = FName(TEXT("Rain_Light"));
		P2.Family = EUDSC_WeatherFamily::Rain;
		TargetPalette.Add(P2);
	}

	FUDSC_ParsedClimateData ParsedJson;
	FString ParseError;
	TestTrue(TEXT("ParseJsonClimateData succeeded"), UUDSC_WeatherProbabilityEngine::ParseJsonClimateData(SchemaV2Json, ParsedJson, ParseError));

	FUDSC_ResolvedClimateSlotData ResolvedSlot;
	TestTrue(
		TEXT("ResolveFromParsedJson succeeded"),
		UUDSC_WeatherProbabilityEngine::ResolveFromParsedJson(ParsedJson, TargetPalette, 1, 1, 0, ResolvedSlot));
	if (ResolvedSlot.BaseWeights.Num() == 3)
	{
		TestEqual(TEXT("Palette[0] is Clear_Skies"), ResolvedSlot.WeatherIds[0], FName(TEXT("Clear_Skies")));
		TestEqual(TEXT("Palette[1] is Thunderstorm"), ResolvedSlot.WeatherIds[1], FName(TEXT("Thunderstorm")));
		TestEqual(TEXT("Palette[2] is Rain_Light"), ResolvedSlot.WeatherIds[2], FName(TEXT("Rain_Light")));
		TestNearlyEqual(TEXT("Clear_Skies remapped & renormalized to 0.25"), ResolvedSlot.BaseWeights[0], 0.25f, 0.001f);
		TestNearlyEqual(TEXT("Thunderstorm absent in JSON -> 0.0"), ResolvedSlot.BaseWeights[1], 0.0f, 0.001f);
		TestNearlyEqual(TEXT("Rain_Light remapped & renormalized to 0.75"), ResolvedSlot.BaseWeights[2], 0.75f, 0.001f);
	}
	else
	{
		AddError(TEXT("ResolvedSlot.BaseWeights did not match TargetPalette count (3)"));
	}

	TArray<FUDSC_CompiledClimateDayEntry> CompiledDays;
	FString CompileError;
	TestTrue(
		TEXT("CompileJsonToCompiledEntries succeeded"),
		UUDSC_WeatherProbabilityEngine::CompileJsonToCompiledEntries(SchemaV2Json, TargetPalette, CompiledDays, CompileError));
	if (CompiledDays.Num() == 1 && CompiledDays[0].Slots.Num() == 1 && CompiledDays[0].Slots[0].NormalizedWeights.Num() == 3)
	{
		const TArray<float>& W = CompiledDays[0].Slots[0].NormalizedWeights;
		TestNearlyEqual(TEXT("Compiled Clear_Skies weight is 0.25"), W[0], 0.25f, 0.001f);
		TestNearlyEqual(TEXT("Compiled Thunderstorm weight is 0.0"), W[1], 0.0f, 0.001f);
		TestNearlyEqual(TEXT("Compiled Rain_Light weight is 0.75"), W[2], 0.75f, 0.001f);
	}
	else
	{
		AddError(TEXT("CompiledDays did not contain expected 1 day / 1 slot / 3 palette-aligned weights"));
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 29: Continuous UDS Time Animation, Hourly Broadcast Compression & Client Drift Guard
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_ContinuousUDSAnimationTest,
	"UDSController.TimeWeather.ContinuousUDSAnimation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_ContinuousUDSAnimationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	AActor* ServerActor = UDSC_TimeWeatherTestHelpers::CreateAuthorityActor(World);
	UUDSC_TimeWeatherComponent* ServerComp = NewObject<UUDSC_TimeWeatherComponent>(ServerActor);
	ServerComp->RegisterComponent();

	AActor* ClientActor = UDSC_TimeWeatherTestHelpers::CreateClientProxyActor(World);
	UUDSC_TimeWeatherComponent* ClientComp = NewObject<UUDSC_TimeWeatherComponent>(ClientActor);
	ClientComp->RegisterComponent();

	// 1. Configure Cooker-style 1-hour step window: 08:00 -> 26:00 (02:00), FullDay = 240s, Step = 60 game min (10 real sec/hour)
	ServerComp->ServerSetClockWindow(800.0f, 2600.0f, false, 240.0f, 60.0f);
	TestTrue(TEXT("ShouldAnimateUDSTimeOfDay is true when running"), ServerComp->ShouldAnimateUDSTimeOfDay());

	int32 StateBroadcastCount = 0;
	int32 HourBroadcastCount = 0;
	int32 LastHour = -1;
	ServerComp->OnTimeStateChangedNative.AddLambda([&](const FUDSC_TimeWeatherState&) { ++StateBroadcastCount; });
	ServerComp->OnHourChangedNative.AddLambda([&](int32 H, const FUDSC_TimeWeatherState&) { ++HourBroadcastCount; LastHour = H; });

	// 2. Tick 5.0 real seconds (half an hour => 08:30 continuous, while authoritative step stays 08:00)
	ServerComp->TickComponent(5.0f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("Authoritative step TimeOfDay stays at 800.0f mid-hour"), ServerComp->GetTimeOfDay(), 800.0f);
	TestEqual(TEXT("Zero OnTimeStateChanged broadcasts mid-hour"), StateBroadcastCount, 0);
	TestEqual(TEXT("Zero OnHourChanged broadcasts mid-hour"), HourBroadcastCount, 0);
	TestNearlyEqual(TEXT("Continuous UDS time is 850.0f (08:30) mid-hour"), ServerComp->CalculateContinuousUDSTimeOfDay(), 850.0f, 0.05f);

	// 3. Pause mid-hour: UDS animation must stop immediately without resetting sub-hour accumulator
	ServerComp->ServerSetClockPaused(FName(TEXT("StartVote")), true);
	TestFalse(TEXT("ShouldAnimateUDSTimeOfDay is false while paused"), ServerComp->ShouldAnimateUDSTimeOfDay());
	TestNearlyEqual(TEXT("Paused continuous UDS time preserved at 850.0f"), ServerComp->CalculateContinuousUDSTimeOfDay(), 850.0f, 0.05f);

	ServerComp->ServerSetClockPaused(FName(TEXT("StartVote")), false);
	TestTrue(TEXT("ShouldAnimateUDSTimeOfDay resumes when unpaused"), ServerComp->ShouldAnimateUDSTimeOfDay());

	// 4. Tick remaining 5.0 real seconds to reach 09:00 => exactly 1 hourly broadcast!
	StateBroadcastCount = 0;
	HourBroadcastCount = 0;
	ServerComp->TickComponent(5.0f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("Authoritative TimeOfDay stepped to 900.0f on the hour"), ServerComp->GetTimeOfDay(), 900.0f);
	TestEqual(TEXT("OnHourChanged broadcast exactly once at 09:00"), HourBroadcastCount, 1);
	TestEqual(TEXT("Broadcast hour is 9"), LastHour, 9);
	TestEqual(TEXT("OnTimeStateChanged broadcast exactly once at 09:00"), StateBroadcastCount, 1);

	// 5. Wrap-aware circular difference across midnight (2398.0 vs 2.0 == 4.0 UDS units, not 2396.0)
	TestNearlyEqual(
		TEXT("Midnight wrap circular diff 2398 vs 2 is 4.0"),
		UUDSC_TimeWeatherComponent::CalculateUDSCircularDifference(2398.0f, 2.0f),
		4.0f,
		0.01f);

	// 6. Client replication: bClockAdvancementEnabled & TimeJumpSerial
	FUDSC_TimeWeatherState PrevClientState = ClientComp->GetState();
	ClientComp->State = ServerComp->GetState();
	ClientComp->OnRep_State(PrevClientState);
	TestTrue(TEXT("Client ShouldAnimateUDSTimeOfDay is true"), ClientComp->ShouldAnimateUDSTimeOfDay());

	ServerComp->ServerSetClockAdvancementEnabled(false);
	TestFalse(TEXT("Server ShouldAnimateUDSTimeOfDay false when advancement disabled"), ServerComp->ShouldAnimateUDSTimeOfDay());
	PrevClientState = ClientComp->GetState();
	ClientComp->State = ServerComp->GetState();
	ClientComp->OnRep_State(PrevClientState);
	TestFalse(TEXT("Client ShouldAnimateUDSTimeOfDay false via replicated bClockAdvancementEnabled"), ClientComp->ShouldAnimateUDSTimeOfDay());

	ServerComp->ServerSetClockAdvancementEnabled(true);
	const uint32 PreJumpSerial = ServerComp->GetState().TimeJumpSerial;
	ServerComp->ServerSetTimeOfDay(915.0f); // Small +15m explicit jump must increment TimeJumpSerial
	TestTrue(TEXT("Explicit ServerSetTimeOfDay increments TimeJumpSerial"), ServerComp->GetState().TimeJumpSerial > PreJumpSerial);

	// 7. Stop deadline reached stops UDS animation
	ServerComp->ServerSetTimeOfDay(2600.0f);
	TestTrue(TEXT("Setting time to ClockStopTime latches bClockStopReached"), ServerComp->GetState().bClockStopReached);
	TestFalse(TEXT("ShouldAnimateUDSTimeOfDay is false at ClockStopTime"), ServerComp->ShouldAnimateUDSTimeOfDay());

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 30: Sleep Blocking, Spectator/Delegate Exclusion, and Bed PlacedObjectId Resolution
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_SleepBlockAndSpectatorExclusionTest,
	"UDSController.TimeWeather.SleepBlockAndSpectatorExclusion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_SleepBlockAndSpectatorExclusionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AGameStateBase* GS = World->SpawnActor<AGameStateBase>(AGameStateBase::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("GameStateBase spawned"), GS);
	if (!GS) return false;
	World->SetGameState(GS);

	UUDSC_TimeWeatherComponent* TimeComp = NewObject<UUDSC_TimeWeatherComponent>(GS);
	TimeComp->RegisterComponent();
	TimeComp->ServerInitializeCalendar(2026, 1);

	APlayerController* ActivePC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, SpawnParams);
	APawn* ActivePawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform::Identity, SpawnParams);
	APlayerState* ActivePS = World->SpawnActor<APlayerState>(APlayerState::StaticClass(), FTransform::Identity, SpawnParams);
	APlayerState* SpectatorPS = World->SpawnActor<APlayerState>(APlayerState::StaticClass(), FTransform::Identity, SpawnParams);
	APlayerState* ExternalExcludedPS = World->SpawnActor<APlayerState>(APlayerState::StaticClass(), FTransform::Identity, SpawnParams);
	if (!ActivePC || !ActivePawn || !ActivePS || !SpectatorPS || !ExternalExcludedPS) return false;

	if (!ActivePawn->GetRootComponent())
	{
		USceneComponent* RootComp = NewObject<USceneComponent>(ActivePawn, TEXT("ActivePawnRoot"));
		ActivePawn->SetRootComponent(RootComp);
		ActivePawn->AddInstanceComponent(RootComp);
		RootComp->RegisterComponent();
	}
	ActivePC->PlayerState = ActivePS;
	ActivePS->SetOwner(ActivePC);
	ActivePC->Possess(ActivePawn);
	SpectatorPS->SetIsOnlyASpectator(true);
	ExternalExcludedPS->SetPlayerName(TEXT("MNASpectatorProxy"));

	GS->AddPlayerState(ActivePS);
	GS->AddPlayerState(SpectatorPS);
	GS->AddPlayerState(ExternalExcludedPS);

	// 1. Active headcount excludes IsOnlyASpectator and OnShouldExcludePlayerFromSleepNative
	TimeComp->OnShouldExcludePlayerFromSleepNative.BindLambda([ExternalExcludedPS](const APlayerState* Candidate)
	{
		return Candidate == ExternalExcludedPS;
	});
	TestEqual(TEXT("GetActivePlayerCount excludes spectator and external delegate-excluded PS"), TimeComp->GetActivePlayerCount(), 1);

	// 2. Bed PlacedObjectId local resolution
	AUDSC_BedActor* Bed = World->SpawnActor<AUDSC_BedActor>(AUDSC_BedActor::StaticClass(), FTransform::Identity, SpawnParams);
	TestNotNull(TEXT("Bed spawned"), Bed);
	if (!Bed) return false;
	const FGuid BedId = FGuid::NewGuid();
	Bed->SetPlacedObjectId(BedId);
	TestEqual(TEXT("ResolvePlacedObjectId returns local PlacedObjectId"), Bed->ResolvePlacedObjectId(), BedId);

	// 3. Sleep block prevents entering sleep or advancing day, while permitting cancel/wake (!bWantsToSleep)
	TimeComp->SetSleepBlockedReason(FName(TEXT("RestaurantService")), true);
	TestTrue(TEXT("IsSleepBlocked is true"), TimeComp->IsSleepBlocked());

	const FBoolProperty* RepProp = FindFProperty<FBoolProperty>(UUDSC_TimeWeatherComponent::StaticClass(), TEXT("bSleepBlockedByExternalRule"));
	TestNotNull(TEXT("bSleepBlockedByExternalRule property reflected"), RepProp);
	if (RepProp)
	{
		TestTrue(TEXT("bSleepBlockedByExternalRule mirrors SleepBlockedReasons"), RepProp->GetPropertyValue_InContainer(TimeComp));
	}

	TestFalse(TEXT("ServerSetPlayerWantsToSleep(true) blocked"), TimeComp->ServerSetPlayerWantsToSleep(ActivePC, true));
	TestFalse(TEXT("ServerSetPlayerWantsToSleepAtBed(true) blocked"), TimeComp->ServerSetPlayerWantsToSleepAtBed(ActivePC, true, BedId, Bed));
	TestFalse(TEXT("ServerSetPlayerWantsToSleepByPlacedId(true) blocked"),
		TimeComp->ServerSetPlayerWantsToSleepByPlacedId(ActivePC, true, BedId, Bed->GetWakeUpWorldTransform()));
	TestFalse(TEXT("ServerSleepAndAdvanceToNextDay blocked"), TimeComp->ServerSleepAndAdvanceToNextDay(true, false));
	TestTrue(TEXT("ServerSetPlayerWantsToSleep(false) still allowed while blocked"), TimeComp->ServerSetPlayerWantsToSleep(ActivePC, false));

	// 4. Clearing sleep block allows sleep & day advance
	TimeComp->SetSleepBlockedReason(FName(TEXT("RestaurantService")), false);
	TestFalse(TEXT("IsSleepBlocked cleared"), TimeComp->IsSleepBlocked());
	const int32 DaysBeforeSleep = TimeComp->GetState().TotalDaysAdvanced;
	TestTrue(TEXT("ServerSetPlayerWantsToSleepByPlacedId(true) succeeds after unblock"),
		TimeComp->ServerSetPlayerWantsToSleepByPlacedId(ActivePC, true, BedId, Bed->GetWakeUpWorldTransform()));
	TestTrue(TEXT("Sleep cycle advances day when all eligible non-excluded active players sleep"),
		TimeComp->GetState().TotalDaysAdvanced > DaysBeforeSleep);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 31: Core Remediation Regressions ([CRIT-01..04], [MAJ-02], [MAJ-06], [MAJ-08])
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_TimeWeather_CoreRemediationRegressionsTest,
	"UDSController.TimeWeather.CoreRemediationRegressions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_TimeWeather_CoreRemediationRegressionsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UDSC_TimeWeatherTestHelpers::CreateTestWorld();
	UDSC_TimeWeatherTestHelpers::FTestWorldScope WorldScope(World);
	if (!World) return false;

	// 1. [CRIT-03] FUDSC_TimeWeatherState::TimeJumpSerial must NOT be CPF_Transient and must participate in operator==
	{
		const FProperty* SerialProp = FUDSC_TimeWeatherState::StaticStruct()->FindPropertyByName(TEXT("TimeJumpSerial"));
		TestNotNull(TEXT("[CRIT-03] TimeJumpSerial reflected property exists"), SerialProp);
		if (SerialProp)
		{
			TestFalse(TEXT("[CRIT-03] TimeJumpSerial is NOT Transient (eligible for UE 5.9 RepLayout)"), SerialProp->HasAnyPropertyFlags(CPF_Transient));
		}

		FUDSC_TimeWeatherState StateA;
		FUDSC_TimeWeatherState StateB = StateA;
		StateB.TimeJumpSerial = StateA.TimeJumpSerial + 1;
		TestTrue(TEXT("[CRIT-03] FUDSC_TimeWeatherState::operator== compares TimeJumpSerial"), StateA != StateB);
	}

	// 2. [CRIT-01] ServerSetPlayerWantsToSleepByPlacedId rejects NaN WakeTransform
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		AGameStateBase* GS = World->SpawnActor<AGameStateBase>(AGameStateBase::StaticClass(), FTransform::Identity, SpawnParams);
		World->SetGameState(GS);
		UUDSC_TimeWeatherComponent* TimeComp = NewObject<UUDSC_TimeWeatherComponent>(GS);
		TimeComp->RegisterComponent();

		APlayerController* PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, SpawnParams);
		APawn* Pawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform::Identity, SpawnParams);
		APlayerState* PS = World->SpawnActor<APlayerState>(APlayerState::StaticClass(), FTransform::Identity, SpawnParams);
		APlayerState* ExitingPS = World->SpawnActor<APlayerState>(APlayerState::StaticClass(), FTransform::Identity, SpawnParams);
		if (PC && Pawn && PS && ExitingPS)
		{
			USceneComponent* Root = NewObject<USceneComponent>(Pawn, TEXT("Root"));
			Pawn->SetRootComponent(Root);
			Pawn->AddInstanceComponent(Root);
			Root->RegisterComponent();
			PC->PlayerState = PS;
			PS->SetOwner(PC);
			PC->Possess(Pawn);
			GS->AddPlayerState(PS);
			GS->AddPlayerState(ExitingPS);

			FTransform NaNTransform = FTransform::Identity;
			const double NaNVal = std::numeric_limits<double>::quiet_NaN();
			NaNTransform.SetLocation(FVector(NaNVal, 0.0, 0.0));
			TestFalse(TEXT("[CRIT-01] ServerSetPlayerWantsToSleepByPlacedId rejects NaN WakeTransform"),
				TimeComp->ServerSetPlayerWantsToSleepByPlacedId(PC, true, FGuid::NewGuid(), NaNTransform));

			// [MAJ-02] GetActivePlayerCount(ExcludedPlayerState) excludes exiting player before Super::Logout
			TestEqual(TEXT("[MAJ-02] Both players active before exclusion"), TimeComp->GetActivePlayerCount(), 2);
			TestEqual(TEXT("[MAJ-02] Excluded exiting PlayerState reduces active count to 1"), TimeComp->GetActivePlayerCount(ExitingPS), 1);
		}
	}

	// 3. [MAJ-06] WeatherSensorComponent 2-step thermal sync hooks (OnSynchronizeWetness + OnSynchronizeEffectiveTemperature) run once each without double-stacking
	{
		FActorSpawnParameters SpawnParams;
		APawn* Pawn = World->SpawnActor<APawn>(APawn::StaticClass(), FTransform::Identity, SpawnParams);
		if (Pawn)
		{
			Pawn->SetRole(ROLE_Authority);
			UUDSC_WeatherSensorComponent* Sensor = NewObject<UUDSC_WeatherSensorComponent>(Pawn);
			Pawn->AddInstanceComponent(Sensor);
			Sensor->RegisterComponent();

			FUDSC_LocalWeatherSample Mock;
			Mock.TemperatureCelsius = 10.0f;
			Mock.Wetness = 0.5f;
			Mock.WindExposure = 0.0f;
			Mock.bValid = true;
			Sensor->SetMockMode(true, Mock);

			int32 WetnessCallCount = 0;
			int32 TempCallCount = 0;
			Sensor->OnSynchronizeWetness = [&WetnessCallCount](float& InOutWetness)
			{
				++WetnessCallCount;
				InOutWetness = FMath::Clamp(InOutWetness + 0.2f, 0.0f, 1.0f); // 0.5 -> 0.7 (must NOT be called twice -> 0.9!)
			};
			Sensor->OnSynchronizeEffectiveTemperature = [&TempCallCount](float& InOutTemp)
			{
				++TempCallCount;
				(void)InOutTemp;
			};

			Sensor->EvaluateThermalState();
			TestEqual(TEXT("[MAJ-06] OnSynchronizeWetness invoked exactly once"), WetnessCallCount, 1);
			TestEqual(TEXT("[MAJ-06] OnSynchronizeEffectiveTemperature invoked exactly once"), TempCallCount, 1);
			TestNearlyEqual(TEXT("[MAJ-06] Synced wetness is 0.7 (not double-stacked to 0.9)"), Sensor->GetThermalSnapshot().Wetness, 0.7f, 0.01f);
		}
	}

	// 4. [MAJ-08] UUDSC_HeatSourceComponent atomic NetState & extinguishment zeroes output multiplier cleanly
	{
		FActorSpawnParameters SpawnParams;
		AActor* Brazier = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
		if (Brazier)
		{
			Brazier->SetRole(ROLE_Authority);
			UUDSC_HeatSourceComponent* HeatComp = NewObject<UUDSC_HeatSourceComponent>(Brazier);
			Brazier->AddInstanceComponent(HeatComp);
			HeatComp->RegisterComponent();
			HeatComp->SetHeatSourceEnabled(true);
			TestTrue(TEXT("Heat source initially active with multiplier > 0"), HeatComp->GetHeatOutputMultiplier() > 0.0f);

			// Default SecondsToExtinguishAtFullRain is 8.0s and threshold is 0.65; applying 1.0 rain for 10.0s extinguishes it
			HeatComp->ApplyRainExposure(1.0f, 10.0f);
			TestTrue(TEXT("[MAJ-08] Heat source extinguished by heavy rain"), HeatComp->IsExtinguishedByRain());
			TestTrue(TEXT("[MAJ-08] Atomic NetState reflects bExtinguishedByRain"), HeatComp->GetNetState().bExtinguishedByRain);
			TestEqual(TEXT("[MAJ-08] Atomic NetState OutputPercent is 0"), static_cast<int32>(HeatComp->GetNetState().OutputPercent), 0);
			TestNearlyEqual(TEXT("[MAJ-08] Extinguished heat source multiplier is 0.0"), HeatComp->GetHeatOutputMultiplier(), 0.0f, 1e-4f);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

