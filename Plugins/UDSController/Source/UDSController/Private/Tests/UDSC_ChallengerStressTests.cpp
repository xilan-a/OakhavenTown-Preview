// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/UDSC_CalendarConfigAsset.h"
#include "Types/UDSC_CalendarTypes.h"
#include "Solvers/UDSC_ReflectionCache.h"
#include "Components/DirectionalLightComponent.h"
#include "UObject/Package.h"
#include "Async/ParallelFor.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "Types/UDSC_ClimateTypes.h"
#include "Solvers/UDSC_WeatherProbabilityEngine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/DataTable.h"
#include <atomic>
#include <limits>
#include "Components/UDSC_WeatherSensorComponent.h"
#include "Components/SceneComponent.h"
#include "Subsystems/UDSC_ControlSubsystem.h"
#include "Data/UDSC_SkyWeatherProfile.h"
#include "Data/UDSC_UserSettings.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/VolumetricCloudComponent.h"
#include "Components/PointLightComponent.h"

namespace UDSC_ChallengerTestHelpers
{
	struct FTestWorldScope
	{
		UWorld* World = nullptr;
		explicit FTestWorldScope(UWorld* InWorld) : World(InWorld) {}
		~FTestWorldScope() { if (World) World->DestroyWorld(false); }
		FTestWorldScope(const FTestWorldScope&) = delete;
		FTestWorldScope& operator=(const FTestWorldScope&) = delete;
	};

	struct FScopedReflectionCacheReset
	{
		FScopedReflectionCacheReset() { FUDSC_ReflectionCache::ClearCache(); }
		~FScopedReflectionCacheReset() { FUDSC_ReflectionCache::ClearCache(); }
		FScopedReflectionCacheReset(const FScopedReflectionCacheReset&) = delete;
		FScopedReflectionCacheReset& operator=(const FScopedReflectionCacheReset&) = delete;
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
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 1: Century Leap Years and Rollover Rules
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerCenturyLeapStressTest,
	"UDSController.Challenger.CenturyLeapYears",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerCenturyLeapStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_CalendarConfigAsset* Config = NewObject<UUDSC_CalendarConfigAsset>(GetTransientPackage());
	TestNotNull(TEXT("Config asset created"), Config);
	if (!Config) return false;

	Config->CalendarMode = EUDSC_CalendarMode::ContinuousGregorian;

	// 1900: Century non-leap year (divisible by 100, not 400 -> 28 days)
	TestFalse(TEXT("1900 is NOT a leap year"), UUDSC_CalendarConfigAsset::IsLeapYear(1900));
	TestEqual(TEXT("1900 February has 28 days"), Config->GetDaysInMonth(1900, 2), 28);
	const TArray<FUDSC_CalendarDate> Sched1900 = Config->BuildMonthSchedule(1900, 2);
	TestEqual(TEXT("1900 Feb schedule has 28 dates"), Sched1900.Num(), 28);

	// 2100: Century non-leap year (divisible by 100, not 400 -> 28 days)
	TestFalse(TEXT("2100 is NOT a leap year"), UUDSC_CalendarConfigAsset::IsLeapYear(2100));
	TestEqual(TEXT("2100 February has 28 days"), Config->GetDaysInMonth(2100, 2), 28);
	const TArray<FUDSC_CalendarDate> Sched2100 = Config->BuildMonthSchedule(2100, 2);
	TestEqual(TEXT("2100 Feb schedule has 28 dates"), Sched2100.Num(), 28);

	// 2000: Century leap year (divisible by 400 -> 29 days)
	TestTrue(TEXT("2000 IS a leap year"), UUDSC_CalendarConfigAsset::IsLeapYear(2000));
	TestEqual(TEXT("2000 February has 29 days"), Config->GetDaysInMonth(2000, 2), 29);
	const TArray<FUDSC_CalendarDate> Sched2000 = Config->BuildMonthSchedule(2000, 2);
	TestEqual(TEXT("2000 Feb schedule has 29 dates"), Sched2000.Num(), 29);

	// 2400: Century leap year (divisible by 400 -> 29 days)
	TestTrue(TEXT("2400 IS a leap year"), UUDSC_CalendarConfigAsset::IsLeapYear(2400));
	TestEqual(TEXT("2400 February has 29 days"), Config->GetDaysInMonth(2400, 2), 29);
	const TArray<FUDSC_CalendarDate> Sched2400 = Config->BuildMonthSchedule(2400, 2);
	TestEqual(TEXT("2400 Feb schedule has 29 dates"), Sched2400.Num(), 29);

	// Rollover verification: 1900-02-28 advances directly to 1900-03-01
	FUDSC_CalendarDate Current{ 1900, 2, 28, 27, NAME_None, false };
	FUDSC_CalendarDate Next;
	TestTrue(TEXT("GetNextDate on 1900-02-28"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Advances to Month 3 in 1900"), Next.Month, 3);
	TestEqual(TEXT("Advances to Day 1 in 1900"), Next.Day, 1);

	// Rollover verification: 2000-02-28 advances to 2000-02-29
	Current = FUDSC_CalendarDate{ 2000, 2, 28, 27, NAME_None, false };
	TestTrue(TEXT("GetNextDate on 2000-02-28"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Advances to Month 2 in 2000"), Next.Month, 2);
	TestEqual(TEXT("Advances to Day 29 in 2000"), Next.Day, 29);

	// Rollover verification: 2000-02-29 advances to 2000-03-01
	Current = Next;
	TestTrue(TEXT("GetNextDate on 2000-02-29"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Advances to Month 3 in 2000"), Next.Month, 3);
	TestEqual(TEXT("Advances to Day 1 in 2000"), Next.Day, 1);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 2: Sparse Event-Driven Boundary and Ordering Scenarios
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerSparseEventBoundaryStressTest,
	"UDSController.Challenger.SparseEventBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerSparseEventBoundaryStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_CalendarConfigAsset* Config = NewObject<UUDSC_CalendarConfigAsset>(GetTransientPackage());
	TestNotNull(TEXT("Config asset created"), Config);
	if (!Config) return false;

	Config->CalendarMode = EUDSC_CalendarMode::SparseEventDriven;

	// Scenario 1: Event on Day 1 with RandomTownDaysBefore = 5
	{
		Config->MonthRules.Empty();
		FUDSC_MonthCalendarRule Rule;
		Rule.Year = 2026;
		Rule.Month = 5;
		Rule.RandomSeed = 12345;

		FUDSC_CalendarEventRule Day1Event;
		Day1Event.Day = 1;
		Day1Event.EventId = FName(TEXT("MayDay"));
		Day1Event.RandomTownDaysBefore = 5; // Impossible to place 5 days before Day 1
		Day1Event.RandomTownDaysAfter = 2;
		Rule.FixedEvents.Add(Day1Event);
		Config->MonthRules.Add(Rule);

		const TArray<FUDSC_CalendarDate> Schedule = Config->BuildMonthSchedule(2026, 5);

		TestTrue(TEXT("Schedule has dates"), Schedule.Num() > 0);
		if (Schedule.Num() > 0)
		{
			TestEqual(TEXT("First date is Day 1 fixed event"), Schedule[0].Day, 1);
			TestTrue(TEXT("First date has bFixedEvent"), Schedule[0].bFixedEvent);
			TestEqual(TEXT("EventId is MayDay"), Schedule[0].EventId, FName(TEXT("MayDay")));

			for (const FUDSC_CalendarDate& D : Schedule)
			{
				TestTrue(TEXT("Day is within valid month range (1..31)"), D.Day >= 1 && D.Day <= 31);
				TestTrue(TEXT("No negative days generated"), D.Day > 0);
			}

			// Verify strictly sorted
			for (int32 i = 1; i < Schedule.Num(); ++i)
			{
				TestTrue(TEXT("Schedule is strictly ascending"), Schedule[i - 1].Day < Schedule[i].Day);
				TestEqual(TEXT("MonthSequenceIndex matches"), Schedule[i].MonthSequenceIndex, i);
			}
		}
	}

	// Scenario 2: Two consecutive fixed event days (Day 10 and Day 11)
	{
		Config->MonthRules.Empty();
		FUDSC_MonthCalendarRule Rule;
		Rule.Year = 2026;
		Rule.Month = 6;
		Rule.RandomSeed = 54321;

		FUDSC_CalendarEventRule Event10;
		Event10.Day = 10;
		Event10.EventId = FName(TEXT("Event_Day10"));
		Event10.RandomTownDaysBefore = 2;
		Event10.RandomTownDaysAfter = 2; // Notice: gap to next event is 0!
		Rule.FixedEvents.Add(Event10);

		FUDSC_CalendarEventRule Event11;
		Event11.Day = 11;
		Event11.EventId = FName(TEXT("Event_Day11"));
		Event11.RandomTownDaysBefore = 2;
		Event11.RandomTownDaysAfter = 2;
		Rule.FixedEvents.Add(Event11);

		Config->MonthRules.Add(Rule);

		const TArray<FUDSC_CalendarDate> Schedule = Config->BuildMonthSchedule(2026, 6);

		bool bFound10 = false;
		bool bFound11 = false;
		for (int32 i = 0; i < Schedule.Num(); ++i)
		{
			if (Schedule[i].Day == 10)
			{
				bFound10 = true;
				TestEqual(TEXT("Day 10 EventId"), Schedule[i].EventId, FName(TEXT("Event_Day10")));
			}
			if (Schedule[i].Day == 11)
			{
				bFound11 = true;
				TestEqual(TEXT("Day 11 EventId"), Schedule[i].EventId, FName(TEXT("Event_Day11")));
			}
			if (i > 0)
			{
				TestTrue(TEXT("Strictly ascending, no duplicates"), Schedule[i - 1].Day < Schedule[i].Day);
			}
		}

		TestTrue(TEXT("Found Event on Day 10"), bFound10);
		TestTrue(TEXT("Found Event on Day 11"), bFound11);
	}

	// Scenario 3: Event on Day 1 with bEndMonthAfterEvent = true
	{
		Config->MonthRules.Empty();
		FUDSC_MonthCalendarRule Rule;
		Rule.Year = 2026;
		Rule.Month = 7;
		Rule.RandomSeed = 999;

		FUDSC_CalendarEventRule Day1EndMonthEvent;
		Day1EndMonthEvent.Day = 1;
		Day1EndMonthEvent.EventId = FName(TEXT("Day1Closing"));
		Day1EndMonthEvent.RandomTownDaysBefore = 5;
		Day1EndMonthEvent.RandomTownDaysAfter = 5;
		Day1EndMonthEvent.bEndMonthAfterEvent = true;
		Rule.FixedEvents.Add(Day1EndMonthEvent);

		Config->MonthRules.Add(Rule);

		const TArray<FUDSC_CalendarDate> Schedule = Config->BuildMonthSchedule(2026, 7);

		TestEqual(TEXT("Day 1 bEndMonthAfterEvent produces exactly 1 day"), Schedule.Num(), 1);
		if (Schedule.Num() == 1)
		{
			TestEqual(TEXT("Sole day is Day 1"), Schedule[0].Day, 1);
			TestEqual(TEXT("EventId is Day1Closing"), Schedule[0].EventId, FName(TEXT("Day1Closing")));
			TestTrue(TEXT("bFixedEvent is true"), Schedule[0].bFixedEvent);
			TestEqual(TEXT("MonthSequenceIndex is 0"), Schedule[0].MonthSequenceIndex, 0);
		}
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 3: GetNextDate Out-Of-Schedule Probe (Empirical Bug Hunter)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerGetNextDateOutOfScheduleStressTest,
	"UDSController.Challenger.GetNextDateOutOfSchedule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerGetNextDateOutOfScheduleStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_CalendarConfigAsset* Config = NewObject<UUDSC_CalendarConfigAsset>(GetTransientPackage());
	TestNotNull(TEXT("Config asset created"), Config);
	if (!Config) return false;

	Config->CalendarMode = EUDSC_CalendarMode::SparseEventDriven;

	// Configure month 1 with explicit events at Day 5, Day 15, Day 25
	Config->MonthRules.Empty();
	FUDSC_MonthCalendarRule Rule;
	Rule.Year = 2026;
	Rule.Month = 1;
	Rule.RandomTownDaysWithoutEvents = 0;
	Rule.AdditionalRandomTownDays = 0;

	FUDSC_CalendarEventRule Ev5; Ev5.Day = 5; Ev5.EventId = FName(TEXT("Ev5")); Ev5.RandomTownDaysBefore = 0; Ev5.RandomTownDaysAfter = 0;
	FUDSC_CalendarEventRule Ev15; Ev15.Day = 15; Ev15.EventId = FName(TEXT("Ev15")); Ev15.RandomTownDaysBefore = 0; Ev15.RandomTownDaysAfter = 0;
	FUDSC_CalendarEventRule Ev25; Ev25.Day = 25; Ev25.EventId = FName(TEXT("Ev25")); Ev25.RandomTownDaysBefore = 0; Ev25.RandomTownDaysAfter = 0;
	Rule.FixedEvents.Add(Ev5);
	Rule.FixedEvents.Add(Ev15);
	Rule.FixedEvents.Add(Ev25);
	Config->MonthRules.Add(Rule);

	const TArray<FUDSC_CalendarDate> Sched = Config->BuildMonthSchedule(2026, 1);
	TestEqual(TEXT("Schedule has 3 dates: 5, 15, 25"), Sched.Num(), 3);

	// Case 1: Query a date between events (Day 10) not present in the schedule
	// Current Date = Day 10 -> should monotonically advance to Day 15 in same month
	FUDSC_CalendarDate UnscheduledDate{ 2026, 1, 10, 0, NAME_None, false };
	FUDSC_CalendarDate NextDate;
	const bool bSuccess = Config->GetNextDate(UnscheduledDate, NextDate);

	// Record what happens empirically:
	AddInfo(FString::Printf(TEXT("Empirical Result: GetNextDate on unscheduled Day 10 returned %s, NextDate.Day = %d"),
		bSuccess ? TEXT("true") : TEXT("false"), NextDate.Day));

	TestTrue(TEXT("GetNextDate on unscheduled Day 10 succeeded"), bSuccess);
	TestEqual(TEXT("Advances to Day 15"), NextDate.Day, 15);
	TestEqual(TEXT("Remains in Month 1"), NextDate.Month, 1);
	TestEqual(TEXT("Remains in Year 2026"), NextDate.Year, 2026);

	if (bSuccess && NextDate.Day < UnscheduledDate.Day)
	{
		AddError(FString::Printf(
			TEXT("VULNERABILITY DETECTED: Time moved backwards! Queried unscheduled Day %d, but GetNextDate returned earlier Day %d (Month %d)"),
			UnscheduledDate.Day, NextDate.Day, NextDate.Month));
	}

	// Case 2: Query Day 30 when schedule has [5, 15, 25] in month 1 and month 2 also has [5, 15, 25].
	// Verify it rolls over to Day 5 of the next month (2026-02-05).
	FUDSC_MonthCalendarRule Rule2 = Rule;
	Rule2.Month = 2;
	Config->MonthRules.Add(Rule2);

	FUDSC_CalendarDate Day30Date{ 2026, 1, 30, 0, NAME_None, false };
	FUDSC_CalendarDate RolloverNextDate;
	const bool bRolloverSuccess = Config->GetNextDate(Day30Date, RolloverNextDate);

	AddInfo(FString::Printf(TEXT("Empirical Result: GetNextDate on Day 30 returned %s, NextDate=(%d-%02d-%02d)"),
		bRolloverSuccess ? TEXT("true") : TEXT("false"),
		RolloverNextDate.Year, RolloverNextDate.Month, RolloverNextDate.Day));

	TestTrue(TEXT("GetNextDate on Day 30 returns true"), bRolloverSuccess);
	TestEqual(TEXT("Rolls over to Month 2"), RolloverNextDate.Month, 2);
	TestEqual(TEXT("Rolls over to Day 5"), RolloverNextDate.Day, 5);
	TestEqual(TEXT("Rolls over to Year 2026"), RolloverNextDate.Year, 2026);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 4: Reflection Cache Extremes and Multithread Concurrency
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerReflectionCacheExtremeStressTest,
	"UDSController.Challenger.ReflectionCacheExtremesAndConcurrency",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerReflectionCacheExtremeStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UDSC_ChallengerTestHelpers::FScopedReflectionCacheReset CacheGuard;

	UDirectionalLightComponent* Light = NewObject<UDirectionalLightComponent>(GetTransientPackage());
	UUDSC_CalendarConfigAsset* Config = NewObject<UUDSC_CalendarConfigAsset>(GetTransientPackage());
	TestNotNull(TEXT("Light created"), Light);
	TestNotNull(TEXT("Config created"), Config);
	if (!Light || !Config) return false;

	// 1. Stress testing nullptr target across all functions
	TestNull(TEXT("GetProperty nullptr"), FUDSC_ReflectionCache::GetProperty(nullptr, FName(TEXT("Intensity")), { TEXT("Intensity") }));
	TestNull(TEXT("GetFunction nullptr"), FUDSC_ReflectionCache::GetFunction(nullptr, FName(TEXT("SetIntensity")), { TEXT("SetIntensity") }));
	TestFalse(TEXT("SetFloat nullptr"), FUDSC_ReflectionCache::SetFloat(nullptr, FName(TEXT("Intensity")), { TEXT("Intensity") }, 1.0));
	double OutFloat = 0.0;
	TestFalse(TEXT("GetFloat nullptr"), FUDSC_ReflectionCache::GetFloat(nullptr, FName(TEXT("Intensity")), { TEXT("Intensity") }, OutFloat));
	TestFalse(TEXT("SetBool nullptr"), FUDSC_ReflectionCache::SetBool(nullptr, FName(TEXT("CastShadows")), { TEXT("CastShadows") }, true));
	bool OutBool = false;
	TestFalse(TEXT("GetBool nullptr"), FUDSC_ReflectionCache::GetBool(nullptr, FName(TEXT("CastShadows")), { TEXT("CastShadows") }, OutBool));
	TestFalse(TEXT("SetEnum nullptr"), FUDSC_ReflectionCache::SetEnum(nullptr, FName(TEXT("CalendarMode")), { TEXT("CalendarMode") }, 1));
	TestFalse(TEXT("SetObject nullptr"), FUDSC_ReflectionCache::SetObject(nullptr, FName(TEXT("None")), { TEXT("None") }, nullptr));
	TestFalse(TEXT("Invoke nullptr"), FUDSC_ReflectionCache::Invoke(nullptr, FName(TEXT("SetIntensity")), { TEXT("SetIntensity") }, nullptr));

	// 2. Non-alphanumeric, whitespace, and null candidate strings
	TestNull(TEXT("Empty FName and empty candidates"),
		FUDSC_ReflectionCache::GetProperty(Light, FName(TEXT("")), { TEXT(""), nullptr, TEXT("   \t\n  "), TEXT("!@#$%^&*()_+=-[]{}|;':,./<>?") }));

	TestNull(TEXT("Gibberish candidate symbols"),
		FUDSC_ReflectionCache::GetProperty(Light, FName(TEXT("~~~!!!@@@###")), { TEXT("$$$%%%^^^"), TEXT("***((()))") }));

	// Valid property with strange candidate list containing nullptrs and garbage alongside valid name
	FProperty* PropWithMessyCandidates = FUDSC_ReflectionCache::GetProperty(
		Light,
		FName(TEXT("NonExistentKey")),
		{ nullptr, TEXT(""), TEXT("!@#$%"), TEXT("Cast Shadows"), nullptr, TEXT("bCastShadows") });
	TestNotNull(TEXT("Successfully resolves valid candidate despite nullptrs and garbage in list"), PropWithMessyCandidates);

	// 3. Multi-threaded Concurrent Lookups Stress Test
	// Launch 200 parallel queries across worker threads hammering GetProperty and GetFunction
	std::atomic<int32> SuccessCount{ 0 };
	std::atomic<int32> ErrorCount{ 0 };

	ParallelFor(200, [&](int32 Index)
	{
		if (Index % 3 == 0)
		{
			FProperty* Prop = FUDSC_ReflectionCache::GetProperty(Light, FName(TEXT("Intensity")), { TEXT("Intensity"), TEXT("Light Intensity") });
			if (Prop)
			{
				SuccessCount.fetch_add(1, std::memory_order_relaxed);
			}
			else
			{
				ErrorCount.fetch_add(1, std::memory_order_relaxed);
			}
		}
		else if (Index % 3 == 1)
		{
			FProperty* Prop = FUDSC_ReflectionCache::GetProperty(Config, FName(TEXT("CalendarMode")), { TEXT("CalendarMode") });
			if (Prop)
			{
				SuccessCount.fetch_add(1, std::memory_order_relaxed);
			}
			else
			{
				ErrorCount.fetch_add(1, std::memory_order_relaxed);
			}
		}
		else
		{
			UFunction* Func = FUDSC_ReflectionCache::GetFunction(Light, FName(TEXT("SetIntensity")), { TEXT("SetIntensity") });
			if (Func)
			{
				SuccessCount.fetch_add(1, std::memory_order_relaxed);
			}
			else
			{
				ErrorCount.fetch_add(1, std::memory_order_relaxed);
			}
		}
	});

	TestEqual(TEXT("All 200 concurrent lookups succeeded without error"), SuccessCount.load(), 200);
	TestEqual(TEXT("Zero concurrent lookup errors occurred"), ErrorCount.load(), 0);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 5: Duration Lock Invariance Under Extreme PRNG & Distribution Pressure
// "Verify that when 0 < ConsecutiveSlots < MinStableSlots, the engine strictly preserves current
// preset with 0% chance of transition, regardless of PRNG seed or underlying distribution desires."
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerDurationLockStressTest,
	"UDSController.Challenger.DurationLockMassiveSeedStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerDurationLockStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Profile = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created Profile asset"), Profile);
	if (!Profile) return false;

	Profile->SourceType = EUDSC_ClimateSourceType::BakedAssetData;
	Profile->ContinuityRules.bEnableWeatherContinuity = true;
	Profile->ContinuityRules.DryMinSlots = 5;
	Profile->ContinuityRules.PrecipitationMinSlots = 4;
	Profile->ContinuityRules.SoftMaxSlots = 16;
	Profile->ContinuityRules.AbruptChangeChance = 0.5f; // High abrupt chance to tempt transition
	Profile->ContinuityRules.bRequireCloudTransitionForPrecipitation = false;

	// Palette: Clear (0), Rain (1), Snow (2), Storm (3), Cloudy (4)
	FUDSC_WeatherPaletteEntry EntryClear;
	EntryClear.WeatherPresetId = FName(TEXT("Clear_Skies"));
	EntryClear.Family = EUDSC_WeatherFamily::Clear;
	Profile->WeatherPalette.Add(EntryClear);

	FUDSC_WeatherPaletteEntry EntryRain;
	EntryRain.WeatherPresetId = FName(TEXT("Rain_Heavy"));
	EntryRain.Family = EUDSC_WeatherFamily::Rain;
	EntryRain.bCountsAsRainForGameplay = true;
	Profile->WeatherPalette.Add(EntryRain);

	FUDSC_WeatherPaletteEntry EntrySnow;
	EntrySnow.WeatherPresetId = FName(TEXT("Snow_Blizzard"));
	EntrySnow.Family = EUDSC_WeatherFamily::Snow;
	EntrySnow.bCountsAsRainForGameplay = true;
	Profile->WeatherPalette.Add(EntrySnow);

	FUDSC_WeatherPaletteEntry EntryStorm;
	EntryStorm.WeatherPresetId = FName(TEXT("Thunderstorm"));
	EntryStorm.Family = EUDSC_WeatherFamily::Storm;
	EntryStorm.bCountsAsRainForGameplay = true;
	Profile->WeatherPalette.Add(EntryStorm);

	FUDSC_WeatherPaletteEntry EntryCloudy;
	EntryCloudy.WeatherPresetId = FName(TEXT("Cloudy"));
	EntryCloudy.Family = EUDSC_WeatherFamily::Cloudy;
	Profile->WeatherPalette.Add(EntryCloudy);

	// Setup day with 100% Rain desire
	FUDSC_CompiledClimateDayEntry DayEntry100Rain;
	DayEntry100Rain.Month = 7;
	DayEntry100Rain.Day = 15;
	FUDSC_CompiledClimateSlot Slot100Rain;
	Slot100Rain.SlotIndex = 0;
	Slot100Rain.NormalizedWeights = { 0.0f, 1.0f, 0.0f, 0.0f, 0.0f }; // 100% Rain
	DayEntry100Rain.Slots.Add(Slot100Rain);
	Profile->CompiledEntries.Add(DayEntry100Rain);

	// 1. Stress test Dry Duration Lock: Current = Clear_Skies, MinStableSlots = 5
	// Under 10,000 distinct PRNG seeds across consecutive slots 1..4
	int32 TotalDryLockedRolls = 0;
	int32 DryViolations = 0;

	for (int32 SlotDuration = 1; SlotDuration < 5; ++SlotDuration)
	{
		for (int32 Iter = 0; Iter < 2500; ++Iter)
		{
			const int32 SeedSalt = 100000 + Iter * 17 + SlotDuration;
			FName RolledWeather = NAME_None;
			float Temp = 0.0f;
			float Hum = 0.0f;

			const bool bOk = FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
				Profile,
				2026, 7, 15, 0,
				SeedSalt,
				FName(TEXT("Clear_Skies")),
				SlotDuration,
				false,
				RolledWeather,
				Temp,
				Hum);

			TotalDryLockedRolls++;
			if (!bOk || RolledWeather != FName(TEXT("Clear_Skies")))
			{
				DryViolations++;
			}
		}
	}

	TestEqual(TEXT("Total dry duration lock rolls tested"), TotalDryLockedRolls, 10000);
	TestEqual(TEXT("Strict 0% transition rate under Dry Duration Lock (DryViolations == 0)"), DryViolations, 0);

	// 2. Stress test Precipitation Duration Lock: Current = Rain_Heavy, MinStableSlots = 4
	// Day desires 100% Clear_Skies
	Profile->CompiledEntries[0].Slots[0].NormalizedWeights = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f }; // 100% Clear
	int32 TotalRainLockedRolls = 0;
	int32 RainViolations = 0;

	for (int32 SlotDuration = 1; SlotDuration < 4; ++SlotDuration)
	{
		for (int32 Iter = 0; Iter < 3333; ++Iter)
		{
			const int32 SeedSalt = 500000 + Iter * 31 + SlotDuration;
			FName RolledWeather = NAME_None;
			float Temp = 0.0f;
			float Hum = 0.0f;

			const bool bOk = FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
				Profile,
				2026, 7, 15, 0,
				SeedSalt,
				FName(TEXT("Rain_Heavy")),
				SlotDuration,
				false,
				RolledWeather,
				Temp,
				Hum);

			TotalRainLockedRolls++;
			if (!bOk || RolledWeather != FName(TEXT("Rain_Heavy")))
			{
				RainViolations++;
			}
		}
	}

	TestTrue(TEXT("Total rain duration lock rolls tested >= 9999"), TotalRainLockedRolls >= 9999);
	TestEqual(TEXT("Strict 0% transition rate under Rain Duration Lock (RainViolations == 0)"), RainViolations, 0);

	// 3. Boundary check: ConsecutiveSlots == MinStableSlots allows transition
	{
		FName RolledWeather = NAME_None;
		float Temp = 0.0f;
		float Hum = 0.0f;

		const bool bOk = FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
			Profile,
			2026, 7, 15, 0,
			12345,
			FName(TEXT("Rain_Heavy")),
			4, // ConsecutiveSlots == PrecipitationMinSlots (4)
			false,
			RolledWeather,
			Temp,
			Hum);

		TestTrue(TEXT("Sample succeeded when duration lock expired"), bOk);
		TestEqual(TEXT("Transitions to desired Clear_Skies when ConsecutiveSlots == MinStableSlots"),
			RolledWeather, FName(TEXT("Clear_Skies")));
	}

	// 4. Boundary check: ConsecutiveSlots <= 0 allows transition
	{
		FName RolledWeather = NAME_None;
		float Temp = 0.0f;
		float Hum = 0.0f;

		const bool bOk = FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
			Profile,
			2026, 7, 15, 0,
			12345,
			FName(TEXT("Rain_Heavy")),
			0, // ConsecutiveSlots == 0
			false,
			RolledWeather,
			Temp,
			Hum);

		TestTrue(TEXT("Sample succeeded for ConsecutiveSlots=0"), bOk);
		TestEqual(TEXT("Transitions to desired Clear_Skies when ConsecutiveSlots == 0"),
			RolledWeather, FName(TEXT("Clear_Skies")));
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 6: Cloud Bridging Enforcement Across All Precipitation Families
// "When transitioning from Clear to Rain/Storm/Snow, verify that cloud bridging strictly intercepts
// and substitutes Cloudy or Fog when bRequireCloudTransitionForPrecipitation = true and
// AbruptChangeChance = 0.0f. Verify that rain never directly follows clear skies under zero abrupt tolerance."
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerCloudBridgingEnforcementStressTest,
	"UDSController.Challenger.CloudBridgingEnforcementStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerCloudBridgingEnforcementStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Profile = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created Profile asset"), Profile);
	if (!Profile) return false;

	Profile->SourceType = EUDSC_ClimateSourceType::BakedAssetData;
	Profile->ContinuityRules.bEnableWeatherContinuity = true;
	Profile->ContinuityRules.DryMinSlots = 1;
	Profile->ContinuityRules.PrecipitationMinSlots = 1;
	Profile->ContinuityRules.bRequireCloudTransitionForPrecipitation = true;
	Profile->ContinuityRules.AbruptChangeChance = 0.0f; // Zero abrupt tolerance
	Profile->ContinuityRules.CloudBridgeWeightMultiplier = 10.0f;

	// Palette: Clear (0), Rain (1), Snow (2), Storm (3), Cloudy (4), Fog (5)
	FUDSC_WeatherPaletteEntry EntryClear;
	EntryClear.WeatherPresetId = FName(TEXT("Clear_Skies"));
	EntryClear.Family = EUDSC_WeatherFamily::Clear;
	Profile->WeatherPalette.Add(EntryClear);

	FUDSC_WeatherPaletteEntry EntryRain;
	EntryRain.WeatherPresetId = FName(TEXT("Rain"));
	EntryRain.Family = EUDSC_WeatherFamily::Rain;
	EntryRain.bCountsAsRainForGameplay = true;
	Profile->WeatherPalette.Add(EntryRain);

	FUDSC_WeatherPaletteEntry EntrySnow;
	EntrySnow.WeatherPresetId = FName(TEXT("Snow"));
	EntrySnow.Family = EUDSC_WeatherFamily::Snow;
	EntrySnow.bCountsAsRainForGameplay = true;
	Profile->WeatherPalette.Add(EntrySnow);

	FUDSC_WeatherPaletteEntry EntryStorm;
	EntryStorm.WeatherPresetId = FName(TEXT("Storm"));
	EntryStorm.Family = EUDSC_WeatherFamily::Storm;
	EntryStorm.bCountsAsRainForGameplay = true;
	Profile->WeatherPalette.Add(EntryStorm);

	FUDSC_WeatherPaletteEntry EntryCloudy;
	EntryCloudy.WeatherPresetId = FName(TEXT("Cloudy"));
	EntryCloudy.Family = EUDSC_WeatherFamily::Cloudy;
	Profile->WeatherPalette.Add(EntryCloudy);

	FUDSC_WeatherPaletteEntry EntryFog;
	EntryFog.WeatherPresetId = FName(TEXT("Fog"));
	EntryFog.Family = EUDSC_WeatherFamily::Fog;
	Profile->WeatherPalette.Add(EntryFog);

	// Test 1: Clear -> 100% Rain desire across 2000 seeds
	{
		FUDSC_CompiledClimateDayEntry DayRain;
		DayRain.Month = 4;
		DayRain.Day = 10;
		FUDSC_CompiledClimateSlot SlotRain;
		SlotRain.SlotIndex = 0;
		SlotRain.NormalizedWeights = { 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f }; // 100% Rain
		DayRain.Slots.Add(SlotRain);
		Profile->CompiledEntries = { DayRain };

		int32 DirectRainLeaked = 0;
		int32 ValidCloudBridgeCount = 0;

		for (int32 Seed = 1; Seed <= 2000; ++Seed)
		{
			FName RolledWeather = NAME_None;
			float Temp = 0.0f;
			float Hum = 0.0f;

			FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
				Profile, 2026, 4, 10, 0, Seed,
				FName(TEXT("Clear_Skies")), 1, false,
				RolledWeather, Temp, Hum);

			const EUDSC_WeatherFamily Fam = Profile->FindFamily(RolledWeather);
			if (Fam == EUDSC_WeatherFamily::Rain || Fam == EUDSC_WeatherFamily::Snow || Fam == EUDSC_WeatherFamily::Storm)
			{
				DirectRainLeaked++;
			}
			if (Fam == EUDSC_WeatherFamily::Cloudy || Fam == EUDSC_WeatherFamily::Fog)
			{
				ValidCloudBridgeCount++;
			}
		}

		TestEqual(TEXT("Clear->Rain: Direct precipitation leak count is 0"), DirectRainLeaked, 0);
		TestEqual(TEXT("Clear->Rain: 100% of transitions bridged via Cloudy or Fog"), ValidCloudBridgeCount, 2000);
	}

	// Test 2: Clear -> 100% Snow desire across 2000 seeds
	{
		Profile->CompiledEntries[0].Slots[0].NormalizedWeights = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f }; // 100% Snow

		int32 DirectSnowLeaked = 0;
		int32 ValidCloudBridgeCount = 0;

		for (int32 Seed = 1; Seed <= 2000; ++Seed)
		{
			FName RolledWeather = NAME_None;
			float Temp = 0.0f;
			float Hum = 0.0f;

			FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
				Profile, 2026, 4, 10, 0, Seed * 7,
				FName(TEXT("Clear_Skies")), 1, false,
				RolledWeather, Temp, Hum);

			const EUDSC_WeatherFamily Fam = Profile->FindFamily(RolledWeather);
			if (Fam == EUDSC_WeatherFamily::Rain || Fam == EUDSC_WeatherFamily::Snow || Fam == EUDSC_WeatherFamily::Storm)
			{
				DirectSnowLeaked++;
			}
			if (Fam == EUDSC_WeatherFamily::Cloudy || Fam == EUDSC_WeatherFamily::Fog)
			{
				ValidCloudBridgeCount++;
			}
		}

		TestEqual(TEXT("Clear->Snow: Direct precipitation leak count is 0"), DirectSnowLeaked, 0);
		TestEqual(TEXT("Clear->Snow: 100% of transitions bridged via Cloudy or Fog"), ValidCloudBridgeCount, 2000);
	}

	// Test 3: Clear -> 100% Storm desire across 2000 seeds
	{
		Profile->CompiledEntries[0].Slots[0].NormalizedWeights = { 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f }; // 100% Storm

		int32 DirectStormLeaked = 0;
		int32 ValidCloudBridgeCount = 0;

		for (int32 Seed = 1; Seed <= 2000; ++Seed)
		{
			FName RolledWeather = NAME_None;
			float Temp = 0.0f;
			float Hum = 0.0f;

			FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
				Profile, 2026, 4, 10, 0, Seed * 13,
				FName(TEXT("Clear_Skies")), 1, false,
				RolledWeather, Temp, Hum);

			const EUDSC_WeatherFamily Fam = Profile->FindFamily(RolledWeather);
			if (Fam == EUDSC_WeatherFamily::Rain || Fam == EUDSC_WeatherFamily::Snow || Fam == EUDSC_WeatherFamily::Storm)
			{
				DirectStormLeaked++;
			}
			if (Fam == EUDSC_WeatherFamily::Cloudy || Fam == EUDSC_WeatherFamily::Fog)
			{
				ValidCloudBridgeCount++;
			}
		}

		TestEqual(TEXT("Clear->Storm: Direct precipitation leak count is 0"), DirectStormLeaked, 0);
		TestEqual(TEXT("Clear->Storm: 100% of transitions bridged via Cloudy or Fog"), ValidCloudBridgeCount, 2000);
	}

	// Test 4: Rain -> 100% Clear desire across 2000 seeds
	{
		Profile->CompiledEntries[0].Slots[0].NormalizedWeights = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f }; // 100% Clear

		int32 DirectClearLeaked = 0;
		int32 ValidCloudBridgeCount = 0;

		for (int32 Seed = 1; Seed <= 2000; ++Seed)
		{
			FName RolledWeather = NAME_None;
			float Temp = 0.0f;
			float Hum = 0.0f;

			FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
				Profile, 2026, 4, 10, 0, Seed * 19,
				FName(TEXT("Rain")), 1, false,
				RolledWeather, Temp, Hum);

			const EUDSC_WeatherFamily Fam = Profile->FindFamily(RolledWeather);
			if (Fam == EUDSC_WeatherFamily::Clear)
			{
				DirectClearLeaked++;
			}
			if (Fam == EUDSC_WeatherFamily::Cloudy || Fam == EUDSC_WeatherFamily::Fog)
			{
				ValidCloudBridgeCount++;
			}
		}

		TestEqual(TEXT("Rain->Clear: Direct Clear leak count is 0"), DirectClearLeaked, 0);
		TestEqual(TEXT("Rain->Clear: 100% of transitions bridged via Cloudy or Fog"), ValidCloudBridgeCount, 2000);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 7: Legacy Paris Dataset Comprehensive Ingestion & Integrity Stress
// "Check Content/0_Cooker/Data/Time/Weather/Paris_WeatherProbabilities_1996_2025.runtime.json.
// Does ParseJSON_LegacyV1 properly ingest all 366 days and 13 weather IDs without crashing or missing days?"
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerParisDatasetIngestionStressTest,
	"UDSController.Challenger.ParisDatasetIngestionStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerParisDatasetIngestionStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString JsonRelativePath = TEXT("0_Cooker/Data/Time/Weather/Paris_WeatherProbabilities_1996_2025.runtime.json");
	const FString JsonAbsolutePath = FPaths::ProjectContentDir() / JsonRelativePath;

	TestTrue(TEXT("Legacy Paris JSON exists on disk"), FPaths::FileExists(JsonAbsolutePath));
	if (!FPaths::FileExists(JsonAbsolutePath)) return false;

	FString JsonContent;
	TestTrue(TEXT("Loaded JSON content to string"), FFileHelper::LoadFileToString(JsonContent, *JsonAbsolutePath));
	if (JsonContent.IsEmpty()) return false;

	TArray<FName> WeatherIds;
	TArray<FUDSC_CompiledClimateDayEntry> CompiledDays;
	FString ErrorMessage;

	const bool bParsed = FUDSC_WeatherProbabilityEngine::ParseJSON_LegacyV1(
		JsonContent, WeatherIds, CompiledDays, ErrorMessage);

	TestTrue(TEXT("ParseJSON_LegacyV1 returns true"), bParsed);
	TestTrue(TEXT("ErrorMessage is empty"), ErrorMessage.IsEmpty());

	// 1. Verify exactly 13 Paris weather presets
	const TArray<FName> ExpectedIds = {
		FName(TEXT("Clear_Skies")),
		FName(TEXT("Partly_Cloudy")),
		FName(TEXT("Cloudy")),
		FName(TEXT("Overcast")),
		FName(TEXT("Foggy")),
		FName(TEXT("Rain_Light")),
		FName(TEXT("Rain")),
		FName(TEXT("Rain_Thunderstorm")),
		FName(TEXT("Snow_Light")),
		FName(TEXT("Snow")),
		FName(TEXT("Snow_Blizzard")),
		FName(TEXT("Sand_Dust_Calm")),
		FName(TEXT("Sand_Dust_Storm"))
	};

	TestEqual(TEXT("Weather IDs count is exactly 13"), WeatherIds.Num(), 13);
	TestEqual(TEXT("Weather IDs match expected list exactly"), WeatherIds, ExpectedIds);

	// 2. Verify all 366 days are accounted for
	TestEqual(TEXT("CompiledDays count is exactly 366"), CompiledDays.Num(), 366);

	// Check calendar matrix: Every month and day must exist exactly once
	static const int32 DaysPerMonthLeap[] = { 0, 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	TSet<int32> SeenDayCodes;

	int32 TotalSlotsInspected = 0;
	int32 MalformedSlotsCount = 0;

	for (int32 Month = 1; Month <= 12; ++Month)
	{
		for (int32 Day = 1; Day <= DaysPerMonthLeap[Month]; ++Day)
		{
			const int32 DayCode = Month * 100 + Day;
			const FUDSC_CompiledClimateDayEntry* DayEntry = CompiledDays.FindByPredicate(
				[Month, Day](const FUDSC_CompiledClimateDayEntry& Entry)
				{
					return Entry.Month == Month && Entry.Day == Day;
				});

			if (!DayEntry)
			{
				AddError(FString::Printf(TEXT("Missing day in parsed dataset: Month %d, Day %d"), Month, Day));
				continue;
			}

			SeenDayCodes.Add(DayCode);

			// Check leap year Feb 29 specifically
			if (Month == 2 && Day == 29)
			{
				TestEqual(TEXT("Feb 29 has 8 sample years"), DayEntry->SampleYears, 8);
			}
			else
			{
				TestEqual(*FString::Printf(TEXT("Month %d Day %d has 30 sample years"), Month, Day), DayEntry->SampleYears, 30);
			}

			// Validate slots (Paris dataset has 24 hourly slots)
			if (DayEntry->Slots.Num() != 24)
			{
				AddError(FString::Printf(TEXT("Month %d Day %d does not have 24 slots (found %d)"), Month, Day, DayEntry->Slots.Num()));
			}

			for (int32 S = 0; S < DayEntry->Slots.Num(); ++S)
			{
				TotalSlotsInspected++;
				const FUDSC_CompiledClimateSlot& Slot = DayEntry->Slots[S];

				if (Slot.NormalizedWeights.Num() != 13)
				{
					MalformedSlotsCount++;
					continue;
				}

				float Sum = 0.0f;
				for (float W : Slot.NormalizedWeights)
				{
					if (FMath::IsNaN(W) || !FMath::IsFinite(W) || W < 0.0f)
					{
						MalformedSlotsCount++;
					}
					Sum += W;
				}

				if (!FMath::IsNearlyEqual(Sum, 1.0f, 0.01f))
				{
					MalformedSlotsCount++;
				}
			}
		}
	}

	TestEqual(TEXT("All 366 unique calendar days are present without missing days"), SeenDayCodes.Num(), 366);
	TestEqual(TEXT("Total hourly slots inspected across year is 366 * 24 = 8784"), TotalSlotsInspected, 8784);
	TestEqual(TEXT("Zero malformed slots found across all 8784 slots"), MalformedSlotsCount, 0);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 8: Probability Distribution Boundary Conditions
// (All zeros, single 1.0, negative weights, NaN values, divide-by-zero resilience)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerProbabilityBoundariesTest,
	"UDSController.Challenger.ProbabilityDistributionBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerProbabilityBoundariesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. All Zeros in DataTable Row Weights (Divide-by-zero avoidance & Equal weight fallback)
	{
		UDataTable* DataTable = NewObject<UDataTable>(GetTransientPackage());
		TestNotNull(TEXT("Created test DataTable"), DataTable);
		if (!DataTable) return false;

		DataTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();

		FUDSC_ClimateProbabilityRow ZeroRow;
		ZeroRow.Month = 1;
		ZeroRow.Day = 1;
		ZeroRow.TimeSlot = -1;
		ZeroRow.TemperatureRangeCelsius = FVector2D(5.0f, 15.0f);
		ZeroRow.HumidityRangePercent = FVector2D(40.0f, 60.0f);
		ZeroRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 0.0f);
		ZeroRow.WeatherWeights.Add(FName(TEXT("Rain_Light")), 0.0f);
		DataTable->AddRow(FName(TEXT("Jan1Zeroes")), ZeroRow);

		TArray<FUDSC_WeatherPaletteEntry> Palette;
		FUDSC_WeatherPaletteEntry EntryClear;
		EntryClear.WeatherPresetId = FName(TEXT("Clear_Skies"));
		Palette.Add(EntryClear);

		FUDSC_WeatherPaletteEntry EntryRain;
		EntryRain.WeatherPresetId = FName(TEXT("Rain_Light"));
		Palette.Add(EntryRain);

		FUDSC_ResolvedClimateSlotData SlotData;
		const bool bResolved = FUDSC_WeatherProbabilityEngine::ResolveFromDataTable(
			DataTable, Palette, 1, 1, 0, SlotData);

		TestTrue(TEXT("ResolveFromDataTable handles all-zero row gracefully"), bResolved);
		TestEqual(TEXT("Resolved slot has 2 weights"), SlotData.BaseWeights.Num(), 2);
		if (SlotData.BaseWeights.Num() == 2)
		{
			TestEqual(TEXT("Weight 0 is 0.5"), SlotData.BaseWeights[0], 0.5f);
			TestEqual(TEXT("Weight 1 is 0.5"), SlotData.BaseWeights[1], 0.5f);
			const float Sum = SlotData.BaseWeights[0] + SlotData.BaseWeights[1];
			TestTrue(TEXT("Equal fallback weights sum to 1.0"), FMath::IsNearlyEqual(Sum, 1.0f, KINDA_SMALL_NUMBER));
		}
	}

	// 2. All Zeros in Compiled Slot NormalizedWeights (Crash Resilience)
	{
		FUDSC_CompiledClimateSlot ZeroSlot;
		ZeroSlot.SlotIndex = 0;
		ZeroSlot.NormalizedWeights = { 0.0f, 0.0f, 0.0f };

		const int32 Pick0 = ZeroSlot.PickWeatherIndex(0.0f);
		const int32 PickMid = ZeroSlot.PickWeatherIndex(0.5f);
		const int32 Pick1 = ZeroSlot.PickWeatherIndex(1.0f);

		TestTrue(TEXT("PickWeatherIndex(0.0) on all-zero slot within range"), Pick0 >= 0 && Pick0 < 3);
		TestTrue(TEXT("PickWeatherIndex(0.5) on all-zero slot within range"), PickMid >= 0 && PickMid < 3);
		TestTrue(TEXT("PickWeatherIndex(1.0) on all-zero slot within range"), Pick1 >= 0 && Pick1 < 3);
	}

	// 3. Single 1.0 Weight With All Others 0.0 (Zero-Weight Boundary Probe)
	{
		FUDSC_CompiledClimateSlot SingleSlot;
		SingleSlot.SlotIndex = 0;
		SingleSlot.NormalizedWeights = { 0.0f, 1.0f, 0.0f };

		const int32 PickMid = SingleSlot.PickWeatherIndex(0.5f);
		TestEqual(TEXT("PickWeatherIndex(0.5) selects index 1 (weight 1.0)"), PickMid, 1);

		const int32 PickMax = SingleSlot.PickWeatherIndex(1.0f);
		TestEqual(TEXT("PickWeatherIndex(1.0) selects index 1 (weight 1.0)"), PickMax, 1);

		const int32 PickZero = SingleSlot.PickWeatherIndex(0.0f);
		AddInfo(FString::Printf(TEXT("Empirical Boundary Check: PickWeatherIndex(0.0f) returned Index %d (weight=%f)"),
			PickZero, SingleSlot.NormalizedWeights[PickZero]));
		TestTrue(TEXT("PickWeatherIndex(0.0f) returns valid index"), PickZero >= 0 && PickZero < 3);
	}

	// 4. Negative Values in DataTable Weights (Clamping to 0.0 & Normalization)
	{
		UDataTable* DataTable = NewObject<UDataTable>(GetTransientPackage());
		DataTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();

		FUDSC_ClimateProbabilityRow NegRow;
		NegRow.Month = 2;
		NegRow.Day = 10;
		NegRow.TimeSlot = -1;
		NegRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), -50.0f);
		NegRow.WeatherWeights.Add(FName(TEXT("Rain_Light")), 10.0f);
		DataTable->AddRow(FName(TEXT("Feb10Neg")), NegRow);

		TArray<FUDSC_WeatherPaletteEntry> Palette;
		FUDSC_WeatherPaletteEntry EntryClear; EntryClear.WeatherPresetId = FName(TEXT("Clear_Skies"));
		FUDSC_WeatherPaletteEntry EntryRain; EntryRain.WeatherPresetId = FName(TEXT("Rain_Light"));
		Palette.Add(EntryClear);
		Palette.Add(EntryRain);

		FUDSC_ResolvedClimateSlotData SlotData;
		const bool bResolved = FUDSC_WeatherProbabilityEngine::ResolveFromDataTable(
			DataTable, Palette, 2, 10, 0, SlotData);

		TestTrue(TEXT("Resolved row with negative weight"), bResolved);
		if (SlotData.BaseWeights.Num() == 2)
		{
			TestEqual(TEXT("Negative weight clamped to 0.0"), SlotData.BaseWeights[0], 0.0f);
			TestEqual(TEXT("Positive weight normalized to 1.0"), SlotData.BaseWeights[1], 1.0f);
		}
	}

	// 5. All Negative Values in DataTable Weights (Zero sum fallback)
	{
		UDataTable* DataTable = NewObject<UDataTable>(GetTransientPackage());
		DataTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();

		FUDSC_ClimateProbabilityRow AllNegRow;
		AllNegRow.Month = 3;
		AllNegRow.Day = 5;
		AllNegRow.TimeSlot = -1;
		AllNegRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), -20.0f);
		AllNegRow.WeatherWeights.Add(FName(TEXT("Rain_Light")), -100.0f);
		DataTable->AddRow(FName(TEXT("Mar5AllNeg")), AllNegRow);

		TArray<FUDSC_WeatherPaletteEntry> Palette;
		FUDSC_WeatherPaletteEntry EntryClear; EntryClear.WeatherPresetId = FName(TEXT("Clear_Skies"));
		FUDSC_WeatherPaletteEntry EntryRain; EntryRain.WeatherPresetId = FName(TEXT("Rain_Light"));
		Palette.Add(EntryClear);
		Palette.Add(EntryRain);

		FUDSC_ResolvedClimateSlotData SlotData;
		const bool bResolved = FUDSC_WeatherProbabilityEngine::ResolveFromDataTable(
			DataTable, Palette, 3, 5, 0, SlotData);

		TestTrue(TEXT("Resolved all-negative row without crashing"), bResolved);
		if (SlotData.BaseWeights.Num() == 2)
		{
			TestEqual(TEXT("All-negative weight falls back to equal 0.5"), SlotData.BaseWeights[0], 0.5f);
			TestEqual(TEXT("All-negative weight falls back to equal 0.5"), SlotData.BaseWeights[1], 0.5f);
		}
	}

	// 6. NaN Values in Input Weights (IEEE 754 Arithmetic Safety)
	{
		const float NaNValue = std::numeric_limits<float>::quiet_NaN();

		UDataTable* DataTable = NewObject<UDataTable>(GetTransientPackage());
		DataTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();

		FUDSC_ClimateProbabilityRow NaNRow;
		NaNRow.Month = 4;
		NaNRow.Day = 12;
		NaNRow.TimeSlot = -1;
		NaNRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), NaNValue);
		NaNRow.WeatherWeights.Add(FName(TEXT("Rain_Light")), 10.0f);
		DataTable->AddRow(FName(TEXT("Apr12NaN")), NaNRow);

		TArray<FUDSC_WeatherPaletteEntry> Palette;
		FUDSC_WeatherPaletteEntry EntryClear; EntryClear.WeatherPresetId = FName(TEXT("Clear_Skies"));
		FUDSC_WeatherPaletteEntry EntryRain; EntryRain.WeatherPresetId = FName(TEXT("Rain_Light"));
		Palette.Add(EntryClear);
		Palette.Add(EntryRain);

		FUDSC_ResolvedClimateSlotData SlotData;
		const bool bResolved = FUDSC_WeatherProbabilityEngine::ResolveFromDataTable(
			DataTable, Palette, 4, 12, 0, SlotData);

		TestTrue(TEXT("Resolved row with NaN weight without crash"), bResolved);
		if (SlotData.BaseWeights.Num() == 2)
		{
			TestTrue(TEXT("NaN weight sanitized to finite 0.0"), FMath::IsFinite(SlotData.BaseWeights[0]) && FMath::IsNearlyEqual(SlotData.BaseWeights[0], 0.0f));
			TestTrue(TEXT("Valid sibling weight normalized to 1.0"), FMath::IsFinite(SlotData.BaseWeights[1]) && FMath::IsNearlyEqual(SlotData.BaseWeights[1], 1.0f));
		}

		FUDSC_CompiledClimateSlot Slot;
		Slot.NormalizedWeights = { 0.5f, 0.5f };
		const int32 PickNaN = Slot.PickWeatherIndex(NaNValue);
		TestTrue(TEXT("PickWeatherIndex(NaN) returns safe index without crashing"), PickNaN >= 0 && PickNaN < 2);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 9: Mode A DataTable Hierarchical Fallback, Leap Days & Slots
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerModeAFallbackAndLeapDaysTest,
	"UDSController.Challenger.ModeAFallbackAndLeapDays",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerModeAFallbackAndLeapDaysTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UDataTable* DataTable = NewObject<UDataTable>(GetTransientPackage());
	DataTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();

	// Global Default: Month=0, Day=0, TimeSlot=-1
	FUDSC_ClimateProbabilityRow GlobalDefaultRow;
	GlobalDefaultRow.Month = 0;
	GlobalDefaultRow.Day = 0;
	GlobalDefaultRow.TimeSlot = -1;
	GlobalDefaultRow.WeatherWeights.Add(FName(TEXT("GlobalWeather")), 1.0f);
	DataTable->AddRow(FName(TEXT("GlobalDefault")), GlobalDefaultRow);

	// February Month Wildcard: Month=2, Day=0, TimeSlot=-1
	FUDSC_ClimateProbabilityRow FebWildcardRow;
	FebWildcardRow.Month = 2;
	FebWildcardRow.Day = 0;
	FebWildcardRow.TimeSlot = -1;
	FebWildcardRow.WeatherWeights.Add(FName(TEXT("FebWildcardWeather")), 1.0f);
	DataTable->AddRow(FName(TEXT("FebWildcard")), FebWildcardRow);

	// Explicit Feb 28 Day Wildcard: Month=2, Day=28, TimeSlot=-1
	FUDSC_ClimateProbabilityRow Feb28Row;
	Feb28Row.Month = 2;
	Feb28Row.Day = 28;
	Feb28Row.TimeSlot = -1;
	Feb28Row.WeatherWeights.Add(FName(TEXT("Feb28Weather")), 1.0f);
	DataTable->AddRow(FName(TEXT("Feb28")), Feb28Row);

	// Month 8 Day 15 Exact Slot 12
	FUDSC_ClimateProbabilityRow ExactSlotRow;
	ExactSlotRow.Month = 8;
	ExactSlotRow.Day = 15;
	ExactSlotRow.TimeSlot = 12;
	ExactSlotRow.WeatherWeights.Add(FName(TEXT("ExactSlotWeather")), 1.0f);
	DataTable->AddRow(FName(TEXT("Aug15Slot12")), ExactSlotRow);

	// Month 8 Day 15 Day Wildcard: Month=8, Day=15, TimeSlot=-1
	FUDSC_ClimateProbabilityRow DayWildcardRow;
	DayWildcardRow.Month = 8;
	DayWildcardRow.Day = 15;
	DayWildcardRow.TimeSlot = -1;
	DayWildcardRow.WeatherWeights.Add(FName(TEXT("DayWildcardWeather")), 1.0f);
	DataTable->AddRow(FName(TEXT("Aug15DayWildcard")), DayWildcardRow);

	TMap<FName, float> OutWeights;
	FVector2D TempRange;
	FVector2D HumRange;

	// A. Missing Month Fallback: Query Month 11
	OutWeights.Empty();
	bool bFound = FUDSC_WeatherProbabilityEngine::ResolveModeA_DataTable(
		DataTable, 11, 20, 5, OutWeights, TempRange, HumRange);
	TestTrue(TEXT("Missing month falls back to Global Default (Tier 4)"), bFound);
	TestTrue(TEXT("Contains GlobalWeather"), OutWeights.Contains(FName(TEXT("GlobalWeather"))));

	// B. Out-of-Range Slot Values (>24 and negative)
	OutWeights.Empty();
	bFound = FUDSC_WeatherProbabilityEngine::ResolveModeA_DataTable(
		DataTable, 8, 15, 99, OutWeights, TempRange, HumRange);
	TestTrue(TEXT("Out-of-range slot 99 resolved"), bFound);
	TestTrue(TEXT("Slot 99 falls back to Day Wildcard (TimeSlot=-1)"), OutWeights.Contains(FName(TEXT("DayWildcardWeather"))));

	OutWeights.Empty();
	bFound = FUDSC_WeatherProbabilityEngine::ResolveModeA_DataTable(
		DataTable, 8, 15, -5, OutWeights, TempRange, HumRange);
	TestTrue(TEXT("Negative slot -5 resolved"), bFound);
	TestTrue(TEXT("Slot -5 falls back to Day Wildcard (TimeSlot=-1)"), OutWeights.Contains(FName(TEXT("DayWildcardWeather"))));

	// C. Leap Day (Feb 29) Hierarchy Probe
	OutWeights.Empty();
	bFound = FUDSC_WeatherProbabilityEngine::ResolveModeA_DataTable(
		DataTable, 2, 29, 0, OutWeights, TempRange, HumRange);
	TestTrue(TEXT("Feb 29 resolved"), bFound);
	TestTrue(TEXT("Feb 29 matched Month 2 wildcard row"), OutWeights.Contains(FName(TEXT("FebWildcardWeather"))));

	// D. Compiled Day Entry Leap Day Fallback (UUDSC_ClimateProfileAsset::FindCompiledDay)
	UUDSC_ClimateProfileAsset* Profile = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	FUDSC_CompiledClimateDayEntry Feb28Compiled;
	Feb28Compiled.Month = 2;
	Feb28Compiled.Day = 28;
	Feb28Compiled.SampleYears = 30;
	Profile->CompiledEntries.Add(Feb28Compiled);

	const FUDSC_CompiledClimateDayEntry* FoundFeb29 = Profile->FindCompiledDay(2, 29);
	TestNotNull(TEXT("FindCompiledDay(2, 29) resolves to Feb 28 fallback"), FoundFeb29);
	if (FoundFeb29)
	{
		TestEqual(TEXT("Found entry is Month 2"), FoundFeb29->Month, 2);
		TestEqual(TEXT("Found entry Day is 28"), FoundFeb29->Day, 28);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 10: Seed Determinism and Concurrency
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerSeedDeterminismTest,
	"UDSController.Challenger.SeedDeterminismAndMultithreading",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerSeedDeterminismTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. BuildRollSeed Sequential Determinism Across 10,000 Invocations
	const uint32 BaselineSeed = UUDSC_WeatherProbabilityEngine::BuildRollSeed(
		12345, 2026, 7, 15, 14, 999);

	for (int32 Iter = 0; Iter < 10000; ++Iter)
	{
		const uint32 TestSeed = UUDSC_WeatherProbabilityEngine::BuildRollSeed(
			12345, 2026, 7, 15, 14, 999);
		if (TestSeed != BaselineSeed)
		{
			AddError(FString::Printf(TEXT("Seed divergence at iteration %d: expected %u, got %u"), Iter, BaselineSeed, TestSeed));
			return false;
		}
	}
	TestEqual(TEXT("10,000 sequential BuildRollSeed calls produced identical seed"), BaselineSeed,
		UUDSC_WeatherProbabilityEngine::BuildRollSeed(12345, 2026, 7, 15, 14, 999));

	// 2. Perturbation Sensitivity
	const uint32 DiffSalt = UUDSC_WeatherProbabilityEngine::BuildRollSeed(12346, 2026, 7, 15, 14, 999);
	const uint32 DiffYear = UUDSC_WeatherProbabilityEngine::BuildRollSeed(12345, 2027, 7, 15, 14, 999);
	const uint32 DiffMonth = UUDSC_WeatherProbabilityEngine::BuildRollSeed(12345, 2026, 8, 15, 14, 999);
	const uint32 DiffDay = UUDSC_WeatherProbabilityEngine::BuildRollSeed(12345, 2026, 7, 16, 14, 999);
	const uint32 DiffSlot = UUDSC_WeatherProbabilityEngine::BuildRollSeed(12345, 2026, 7, 15, 15, 999);
	const uint32 DiffStream = UUDSC_WeatherProbabilityEngine::BuildRollSeed(12345, 2026, 7, 15, 14, 1000);

	TestNotEqual(TEXT("SeedSalt perturbation changes seed"), DiffSalt, BaselineSeed);
	TestNotEqual(TEXT("Year perturbation changes seed"), DiffYear, BaselineSeed);
	TestNotEqual(TEXT("Month perturbation changes seed"), DiffMonth, BaselineSeed);
	TestNotEqual(TEXT("Day perturbation changes seed"), DiffDay, BaselineSeed);
	TestNotEqual(TEXT("SlotIndex perturbation changes seed"), DiffSlot, BaselineSeed);
	TestNotEqual(TEXT("StreamSalt perturbation changes seed"), DiffStream, BaselineSeed);

	// 3. Multi-Threaded ParallelFor Concurrency
	std::atomic<int32> FailureCount{ 0 };
	ParallelFor(500, [&](int32 Index)
	{
		const uint32 ParSeed = UUDSC_WeatherProbabilityEngine::BuildRollSeed(
			12345, 2026, 7, 15, 14, 999);
		if (ParSeed != BaselineSeed)
		{
			FailureCount.fetch_add(1, std::memory_order_relaxed);
		}
	});

	TestEqual(TEXT("500 concurrent threads generated identical seed with zero failures"), FailureCount.load(), 0);

	// 4. End-to-End Evaluation Determinism (EvaluateWeather 500 Runs)
	UUDSC_ClimateProfileAsset* Profile = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	Profile->SourceType = EUDSC_ClimateSourceType::BakedAssetData;
	Profile->ContinuityRules.bEnableWeatherContinuity = true;

	FUDSC_WeatherPaletteEntry EntryClear; EntryClear.WeatherPresetId = FName(TEXT("Clear_Skies")); EntryClear.Family = EUDSC_WeatherFamily::Clear;
	FUDSC_WeatherPaletteEntry EntryCloudy; EntryCloudy.WeatherPresetId = FName(TEXT("Cloudy")); EntryCloudy.Family = EUDSC_WeatherFamily::Cloudy;
	FUDSC_WeatherPaletteEntry EntryRain; EntryRain.WeatherPresetId = FName(TEXT("Rain_Light")); EntryRain.Family = EUDSC_WeatherFamily::Rain;
	Profile->WeatherPalette.Add(EntryClear);
	Profile->WeatherPalette.Add(EntryCloudy);
	Profile->WeatherPalette.Add(EntryRain);

	FUDSC_CompiledClimateDayEntry DayEntry;
	DayEntry.Month = 7;
	DayEntry.Day = 15;
	FUDSC_CompiledClimateSlot Slot;
	Slot.SlotIndex = 0;
	Slot.TemperatureRangeCelsius = FVector2D(18.0f, 28.0f);
	Slot.HumidityRangePercent = FVector2D(50.0f, 70.0f);
	Slot.NormalizedWeights = { 0.5f, 0.3f, 0.2f };
	DayEntry.Slots.Add(Slot);
	Profile->CompiledEntries.Add(DayEntry);

	FName BaselinePreset = NAME_None;
	float BaselineTemp = 0.0f;
	float BaselineHum = 0.0f;

	const bool bBaseOk = UUDSC_WeatherProbabilityEngine::EvaluateWeather(
		Profile, 2026, 7, 15, 0, 77777,
		FName(TEXT("Clear_Skies")), 2, false,
		BaselinePreset, BaselineTemp, BaselineHum);

	TestTrue(TEXT("Baseline EvaluateWeather succeeded"), bBaseOk);

	int32 MismatchCount = 0;
	for (int32 i = 0; i < 500; ++i)
	{
		FName RunPreset = NAME_None;
		float RunTemp = 0.0f;
		float RunHum = 0.0f;

		UUDSC_WeatherProbabilityEngine::EvaluateWeather(
			Profile, 2026, 7, 15, 0, 77777,
			FName(TEXT("Clear_Skies")), 2, false,
			RunPreset, RunTemp, RunHum);

		if (RunPreset != BaselinePreset ||
			!FMath::IsNearlyEqual(RunTemp, BaselineTemp, 1e-4f) ||
			!FMath::IsNearlyEqual(RunHum, BaselineHum, 1e-4f))
		{
			MismatchCount++;
		}
	}

	TestEqual(TEXT("500 EvaluateWeather runs produced 100% deterministic identical outputs"), MismatchCount, 0);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 11: Weather Sensor High-Frequency Query Bombardment & Throttling
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerSensorHighFrequencyStressTest,
	"UDSController.Challenger.WeatherSensorHighFrequencyQueryStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerSensorHighFrequencyStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("Created test game world"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	AActor* TestActor = World->SpawnActor<AActor>(SpawnParams);
	TestNotNull(TEXT("Spawned test actor"), TestActor);
	if (!TestActor)
	{
		World->DestroyWorld(false);
		return false;
	}

	UUDSC_WeatherSensorComponent* Sensor = NewObject<UUDSC_WeatherSensorComponent>(TestActor);
	TestNotNull(TEXT("Created sensor component"), Sensor);
	if (!Sensor)
	{
		World->DestroyWorld(false);
		return false;
	}
	TestActor->AddInstanceComponent(Sensor);
	Sensor->RegisterComponent();

	// 1. Setup mock weather sample and throttle interval
	FUDSC_LocalWeatherSample MockSample;
	MockSample.TemperatureCelsius = 18.5f;
	MockSample.Wetness = 0.40f;
	MockSample.DirectRainHit = 0.25f;
	MockSample.WindExposure = 0.70f;
	MockSample.InteriorAlpha = 0.0f;
	MockSample.bValid = true;

	Sensor->SetMockMode(true, MockSample);
	Sensor->SetSampleThrottleInterval(0.10f); // 100ms throttle

	// Initial query to prime cache
	FUDSC_LocalWeatherSample InitialSample;
	const bool bInitialResult = Sensor->SampleLocalWeather(InitialSample, /*bForceRefresh*/ true);
	TestTrue(TEXT("Initial prime query returned true"), bInitialResult);
	TestEqual(TEXT("Initial prime query temperature is 18.5 C"), InitialSample.TemperatureCelsius, 18.5f);
	const double PrimeTimestamp = InitialSample.SampleTimestamp;

	// 2. High-Frequency Bombardment: 10,000 sequential queries in the same tick (tight loop)
	// Mutate underlying mock sample to 99.0 C: throttled queries MUST return cached 18.5 C!
	FUDSC_LocalWeatherSample MutatedMock = MockSample;
	MutatedMock.TemperatureCelsius = 99.0f;
	Sensor->SetMockMode(true, MutatedMock);

	int32 CacheHitCount = 0;
	for (int32 Iter = 0; Iter < 10000; ++Iter)
	{
		FUDSC_LocalWeatherSample Sample;
		const bool bOk = Sensor->SampleLocalWeather(Sample, /*bForceRefresh*/ false);
		if (bOk && Sample.TemperatureCelsius == 18.5f && Sample.SampleTimestamp == PrimeTimestamp) CacheHitCount++;
	}

	TestEqual(TEXT("All 10,000 sequential queries returned cached sample without leaking or corrupting"), CacheHitCount, 10000);

	// 3. Force refresh bypass verification under bombardment: 1,000 force refreshes
	int32 ForceRefreshCount = 0;
	for (int32 Iter = 0; Iter < 1000; ++Iter)
	{
		FUDSC_LocalWeatherSample Sample;
		const bool bOk = Sensor->SampleLocalWeather(Sample, /*bForceRefresh*/ true);
		if (bOk && Sample.TemperatureCelsius == 99.0f) ForceRefreshCount++;
	}
	TestEqual(TEXT("1,000 force refresh queries successfully bypassed throttle and read 99.0 C"), ForceRefreshCount, 1000);

	// 4. Zero throttle interval (SampleThrottleInterval = 0.0f): every query must run fresh
	Sensor->SetSampleThrottleInterval(0.0f);
	MutatedMock.TemperatureCelsius = -22.0f;
	Sensor->SetMockMode(true, MutatedMock);

	FUDSC_LocalWeatherSample ZeroThrottleSample;
	Sensor->SampleLocalWeather(ZeroThrottleSample, /*bForceRefresh*/ false);
	TestEqual(TEXT("Zero throttle interval (0.0s) immediately returns updated mock value (-22.0 C)"),
		ZeroThrottleSample.TemperatureCelsius, -22.0f);

	World->DestroyWorld(false);
	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 12: Screen Thermal Feedback Adversarial Extremes & Multiplayer Safety
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerSensorScreenThermalSafetyStressTest,
	"UDSController.Challenger.WeatherSensorScreenThermalSafetyStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerSensorScreenThermalSafetyStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UDSC_ChallengerTestHelpers::FScopedUserSettingsRestore SettingsGuard;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	UDSC_ChallengerTestHelpers::FTestWorldScope WorldScope(World);
	TestNotNull(TEXT("Created test game world"), World);
	if (!World) return false;

	// 1. Dangling component (nullptr Owner)
	UUDSC_WeatherSensorComponent* DanglingSensor = NewObject<UUDSC_WeatherSensorComponent>(GetTransientPackage());
	TestNotNull(TEXT("Created dangling sensor"), DanglingSensor);
	if (DanglingSensor)
	{
		DanglingSensor->SetLocalScreenThermalFeedback(0.5f, 0.5f);
		TestEqual(TEXT("Dangling sensor frost alpha stays 0.0"), DanglingSensor->GetCurrentFrostAlpha(), 0.0f);
		TestEqual(TEXT("Dangling sensor heat distortion alpha stays 0.0"), DanglingSensor->GetCurrentHeatDistortionAlpha(), 0.0f);
		DanglingSensor->ClearLocalScreenThermalFeedback();
		FUDSC_LocalWeatherSample DanglingSample;
		TestFalse(TEXT("SampleLocalWeather on dangling sensor returns false"), DanglingSensor->SampleLocalWeather(DanglingSample));
	}

	// 2. Unpossessed Pawn
	FActorSpawnParameters SpawnParams;
	APawn* UnpossessedPawn = World->SpawnActor<APawn>(SpawnParams);
	TestNotNull(TEXT("Spawned unpossessed pawn"), UnpossessedPawn);
	if (UnpossessedPawn)
	{
		UUDSC_WeatherSensorComponent* PawnSensor = NewObject<UUDSC_WeatherSensorComponent>(UnpossessedPawn);
		UnpossessedPawn->AddInstanceComponent(PawnSensor);
		PawnSensor->RegisterComponent();

		TestFalse(TEXT("Unpossessed pawn is not locally controlled"), UnpossessedPawn->IsLocallyControlled());

		const float NaNVal = std::numeric_limits<float>::quiet_NaN();
		const float InfVal = std::numeric_limits<float>::infinity();

		PawnSensor->SetLocalScreenThermalFeedback(NaNVal, NaNVal);
		PawnSensor->SetLocalScreenThermalFeedback(InfVal, -InfVal);
		PawnSensor->SetLocalScreenThermalFeedback(1e8f, -1e8f);
		TestEqual(TEXT("Unpossessed pawn frost alpha remains 0.0"), PawnSensor->GetCurrentFrostAlpha(), 0.0f);
		TestEqual(TEXT("Unpossessed pawn heat alpha remains 0.0"), PawnSensor->GetCurrentHeatDistortionAlpha(), 0.0f);
		PawnSensor->ClearLocalScreenThermalFeedback();
	}

	// 3. Remote puppet pawn (non-local controller)
	APawn* RemotePuppetPawn = World->SpawnActor<APawn>(SpawnParams);
	TestNotNull(TEXT("Spawned remote puppet pawn"), RemotePuppetPawn);
	if (RemotePuppetPawn)
	{
		UUDSC_WeatherSensorComponent* PuppetSensor = NewObject<UUDSC_WeatherSensorComponent>(RemotePuppetPawn);
		RemotePuppetPawn->AddInstanceComponent(PuppetSensor);
		PuppetSensor->RegisterComponent();

		TestFalse(TEXT("Puppet pawn is not locally controlled"), RemotePuppetPawn->IsLocallyControlled());
		PuppetSensor->SetLocalScreenThermalFeedback(0.8f, 0.2f);
		TestEqual(TEXT("Remote puppet pawn frost alpha remains 0.0"), PuppetSensor->GetCurrentFrostAlpha(), 0.0f);
		TestEqual(TEXT("Remote puppet pawn heat alpha remains 0.0"), PuppetSensor->GetCurrentHeatDistortionAlpha(), 0.0f);
		PuppetSensor->ClearLocalScreenThermalFeedback();
	}

	// 4. Locally controlled Pawn: clamping, NaN rejection, and bEnableTemperatureVisualEffects toggle
	APlayerController* LocalPC = World->SpawnActor<APlayerController>(SpawnParams);
	APawn* LocalPawn = World->SpawnActor<APawn>(SpawnParams);
	TestNotNull(TEXT("Spawned local player controller"), LocalPC);
	TestNotNull(TEXT("Spawned local pawn"), LocalPawn);
	if (LocalPC && LocalPawn)
	{
		LocalPC->Possess(LocalPawn);
		UUDSC_WeatherSensorComponent* LocalSensor = NewObject<UUDSC_WeatherSensorComponent>(LocalPawn);
		LocalPawn->AddInstanceComponent(LocalSensor);
		LocalSensor->RegisterComponent();

		if (LocalPawn->IsLocallyControlled())
		{
			UUDSC_UserSettings* Settings = GetMutableDefault<UUDSC_UserSettings>();
			if (Settings) Settings->bEnableTemperatureVisualEffects = true;

			LocalSensor->SetLocalScreenThermalFeedback(0.65f, 0.25f);
			TestNearlyEqual(TEXT("Local pawn applies frost alpha 0.65"), LocalSensor->GetCurrentFrostAlpha(), 0.65f, 1e-4f);
			TestNearlyEqual(TEXT("Local pawn applies heat alpha 0.25"), LocalSensor->GetCurrentHeatDistortionAlpha(), 0.25f, 1e-4f);

			LocalSensor->SetLocalScreenThermalFeedback(1e8f, -1e8f);
			TestNearlyEqual(TEXT("Local pawn clamps extreme positive frost alpha to 1.0"), LocalSensor->GetCurrentFrostAlpha(), 1.0f, 1e-4f);
			TestNearlyEqual(TEXT("Local pawn clamps extreme negative heat alpha to 0.0"), LocalSensor->GetCurrentHeatDistortionAlpha(), 0.0f, 1e-4f);

			const float NaNVal = std::numeric_limits<float>::quiet_NaN();
			LocalSensor->SetLocalScreenThermalFeedback(NaNVal, NaNVal);
			TestTrue(TEXT("Local pawn frost alpha stays finite on NaN input"), FMath::IsFinite(LocalSensor->GetCurrentFrostAlpha()));
			TestTrue(TEXT("Local pawn heat alpha stays finite on NaN input"), FMath::IsFinite(LocalSensor->GetCurrentHeatDistortionAlpha()));

			if (Settings) Settings->bEnableTemperatureVisualEffects = false;
			LocalSensor->SetLocalScreenThermalFeedback(1.0f, 1.0f);
			TestEqual(TEXT("Disabling bEnableTemperatureVisualEffects clears frost alpha to 0.0"), LocalSensor->GetCurrentFrostAlpha(), 0.0f);
			TestEqual(TEXT("Disabling bEnableTemperatureVisualEffects clears heat alpha to 0.0"), LocalSensor->GetCurrentHeatDistortionAlpha(), 0.0f);
		}
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 13: Fallback Defaults Invariance & Component Count Invariance
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerSensorMissingTargetFallbackStressTest,
	"UDSController.Challenger.WeatherSensorMissingTargetFallbackInvariance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerSensorMissingTargetFallbackStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("Created test game world"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	AActor* StandaloneActor = World->SpawnActor<AActor>(SpawnParams);
	TestNotNull(TEXT("Spawned standalone actor in empty world"), StandaloneActor);
	if (!StandaloneActor)
	{
		World->DestroyWorld(false);
		return false;
	}

	UUDSC_WeatherSensorComponent* Sensor = NewObject<UUDSC_WeatherSensorComponent>(StandaloneActor);
	StandaloneActor->AddInstanceComponent(Sensor);
	Sensor->RegisterComponent();

	// Configure sensor with auto-spawn enabled on authority
	Sensor->bAutoSpawnUDWStatusComponent = true;
	Sensor->bAutoDiscoverSensorTarget = true;
	Sensor->SetSampleThrottleInterval(0.0f); // Zero throttle to force execution every time

	// Count components before query barrage
	TInlineComponentArray<UActorComponent*> InitialComps;
	StandaloneActor->GetComponents(InitialComps);
	const int32 InitialComponentCount = InitialComps.Num();

	// 1. Barrage of 1,000 queries on actor in empty world (no UDS/UDW)
	int32 ValidSampleCount = 0;
	int32 CorrectFallbackCount = 0;

	for (int32 i = 0; i < 1000; ++i)
	{
		FUDSC_LocalWeatherSample Sample;
		const bool bResult = Sensor->SampleLocalWeather(Sample, /*bForceRefresh*/ true);
		if (bResult || Sample.bValid) ValidSampleCount++;
		if (Sample.TemperatureCelsius == 20.0f &&
			Sample.Wetness == 0.0f &&
			Sample.DirectRainHit == 0.0f &&
			Sample.WindExposure == 0.0f &&
			Sample.InteriorAlpha == 0.0f)
		{
			CorrectFallbackCount++;
		}
	}

	TestEqual(TEXT("Zero valid samples returned when UDW is absent (ValidSampleCount == 0)"), ValidSampleCount, 0);
	TestEqual(TEXT("All 1,000 queries returned exact default fallback values"), CorrectFallbackCount, 1000);

	// 2. Component Count Invariance: Verify no phantom components were spawned
	TInlineComponentArray<UActorComponent*> PostBarrageComps;
	StandaloneActor->GetComponents(PostBarrageComps);
	TestEqual(TEXT("Component count strictly invariant (no auto-spawn without UDW)"), PostBarrageComps.Num(), InitialComponentCount);

	// 3. Custom Fallback Invariance: Alter fallback properties and verify across 500 queries
	Sensor->FallbackSample.TemperatureCelsius = -45.0f;
	Sensor->FallbackSample.Wetness = 0.75f;
	Sensor->FallbackSample.DirectRainHit = 0.50f;
	Sensor->FallbackSample.WindExposure = 0.90f;
	Sensor->FallbackSample.InteriorAlpha = 0.30f;

	int32 CustomFallbackMatchCount = 0;
	for (int32 i = 0; i < 500; ++i)
	{
		FUDSC_LocalWeatherSample Sample;
		Sensor->SampleLocalWeather(Sample, /*bForceRefresh*/ true);
		if (Sample.TemperatureCelsius == -45.0f &&
			Sample.Wetness == 0.75f &&
			Sample.DirectRainHit == 0.50f &&
			Sample.WindExposure == 0.90f &&
			Sample.InteriorAlpha == 0.30f &&
			!Sample.bValid)
		{
			CustomFallbackMatchCount++;
		}
	}
	TestEqual(TEXT("All 500 queries strictly preserved custom fallback parameters"), CustomFallbackMatchCount, 500);

	World->DestroyWorld(false);
	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 14: Dynamic Target Hot-Plugging, Deactivation & Destruction
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerSensorDynamicTargetLifecycleStressTest,
	"UDSController.Challenger.WeatherSensorDynamicTargetLifecycleStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerSensorDynamicTargetLifecycleStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("Created test game world"), World);
	if (!World) return false;

	FActorSpawnParameters SpawnParams;
	AActor* TestActor = World->SpawnActor<AActor>(SpawnParams);
	TestNotNull(TEXT("Spawned test actor"), TestActor);
	if (!TestActor)
	{
		World->DestroyWorld(false);
		return false;
	}

	UUDSC_WeatherSensorComponent* Sensor = NewObject<UUDSC_WeatherSensorComponent>(TestActor);
	TestActor->AddInstanceComponent(Sensor);
	Sensor->RegisterComponent();
	Sensor->SetSampleThrottleInterval(0.0f);

	// Phase 1: No target -> returns fallback
	FUDSC_LocalWeatherSample Sample1;
	TestFalse(TEXT("Phase 1: No target returns false"), Sensor->SampleLocalWeather(Sample1));
	TestFalse(TEXT("Phase 1: HasValidSensorTarget is false"), Sensor->HasValidSensorTarget());

	// Phase 2: Attach a mock target component
	USceneComponent* MockComp = NewObject<USceneComponent>(TestActor, TEXT("MockStatusComp"));
	MockComp->bAutoActivate = true;
	TestActor->AddInstanceComponent(MockComp);
	MockComp->RegisterComponent();
	MockComp->SetActive(true);

	Sensor->SetSensorTarget(MockComp);
	TestTrue(TEXT("Phase 2: Target assigned and active"), Sensor->HasValidSensorTarget());

	// Phase 3: Deactivate target component -> HasValidSensorTarget becomes false
	MockComp->Deactivate();
	TestFalse(TEXT("Phase 3: HasValidSensorTarget is false after deactivation"), Sensor->HasValidSensorTarget());

	FUDSC_LocalWeatherSample Sample3;
	const bool bResult3 = Sensor->SampleLocalWeather(Sample3);
	TestFalse(TEXT("Phase 3: SampleLocalWeather falls back when target is deactivated"), bResult3);

	// Phase 4: Destroy target component -> weak pointer cleanly resets to null
	MockComp->DestroyComponent();
	TestFalse(TEXT("Phase 4: HasValidSensorTarget remains false after component destroyed"), Sensor->HasValidSensorTarget());

	FUDSC_LocalWeatherSample Sample4;
	const bool bResult4 = Sensor->SampleLocalWeather(Sample4);
	TestFalse(TEXT("Phase 4: SampleLocalWeather executes without crash after target destroyed"), bResult4);
	TestFalse(TEXT("Phase 4: Sample4.bValid is false"), Sample4.bValid);

	World->DestroyWorld(false);
	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 15: Multi-Sensor GameThread Stress & Thread-Safe Engine Concurrency
// (Avoids illegal concurrent mutation of non-thread-safe UActorComponent from worker threads)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerSensorConcurrentQueryStressTest,
	"UDSController.Challenger.WeatherSensorConcurrentQueryStress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerSensorConcurrentQueryStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	UDSC_ChallengerTestHelpers::FTestWorldScope WorldScope(World);
	TestNotNull(TEXT("Created test game world"), World);
	if (!World) return false;

	// Part A: 50 isolated sensors queried 1,000 times on GameThread (no cross-sensor state contamination)
	constexpr int32 NumSensors = 50;
	TArray<UUDSC_WeatherSensorComponent*> Sensors;
	Sensors.Reserve(NumSensors);

	FActorSpawnParameters SpawnParams;
	for (int32 i = 0; i < NumSensors; ++i)
	{
		AActor* Actor = World->SpawnActor<AActor>(SpawnParams);
		if (Actor)
		{
			UUDSC_WeatherSensorComponent* Sensor = NewObject<UUDSC_WeatherSensorComponent>(Actor);
			Actor->AddInstanceComponent(Sensor);
			Sensor->RegisterComponent();

			FUDSC_LocalWeatherSample MockSample;
			MockSample.TemperatureCelsius = static_cast<float>(i);
			MockSample.Wetness = static_cast<float>(i) / static_cast<float>(NumSensors);
			MockSample.bValid = true;
			Sensor->SetMockMode(true, MockSample);
			Sensor->SetSampleThrottleInterval(0.0f);

			Sensors.Add(Sensor);
		}
	}

	TestEqual(TEXT("Successfully spawned 50 sensors"), Sensors.Num(), NumSensors);

	int32 SensorSuccessCount = 0;
	int32 SensorMismatchCount = 0;
	for (int32 QueryIdx = 0; QueryIdx < 1000; ++QueryIdx)
	{
		const int32 SensorIndex = QueryIdx % NumSensors;
		UUDSC_WeatherSensorComponent* Sensor = Sensors[SensorIndex];
		if (!Sensor) continue;

		FUDSC_LocalWeatherSample Sample;
		const bool bOk = Sensor->SampleLocalWeather(Sample, /*bForceRefresh*/ false);
		if (bOk && Sample.bValid && FMath::IsNearlyEqual(Sample.TemperatureCelsius, static_cast<float>(SensorIndex), 1e-3f))
		{
			++SensorSuccessCount;
		}
		else
		{
			++SensorMismatchCount;
		}
	}

	TestEqual(TEXT("All 1,000 GameThread isolated sensor queries succeeded"), SensorSuccessCount, 1000);
	TestEqual(TEXT("Zero sensor contamination mismatches occurred"), SensorMismatchCount, 0);

	// Part B: True multi-threaded concurrency stress on thread-safe ProbabilityEngine + shared JSON cache
	UUDSC_ClimateProfileAsset* SharedProfile = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	SharedProfile->SourceType = EUDSC_ClimateSourceType::BakedAssetData;
	SharedProfile->Granularity = EUDSC_WeatherGranularity::Hourly;
	FUDSC_WeatherPaletteEntry EClear; EClear.WeatherPresetId = FName(TEXT("Clear_Skies")); EClear.Family = EUDSC_WeatherFamily::Clear;
	FUDSC_WeatherPaletteEntry ERain; ERain.WeatherPresetId = FName(TEXT("Rain_Light")); ERain.Family = EUDSC_WeatherFamily::Rain;
	SharedProfile->WeatherPalette = { EClear, ERain };

	FUDSC_CompiledClimateDayEntry SharedDay;
	SharedDay.Month = 6;
	SharedDay.Day = 15;
	FUDSC_CompiledClimateSlot SharedSlot;
	SharedSlot.SlotIndex = 12;
	SharedSlot.NormalizedWeights = { 0.6f, 0.4f };
	SharedDay.Slots.Add(SharedSlot);
	SharedProfile->CompiledEntries.Add(SharedDay);

	FName BaselinePreset = NAME_None;
	float BaselineTemp = 0.0f;
	float BaselineHum = 0.0f;
	TestTrue(TEXT("Baseline EvaluateWeather succeeded"),
		UUDSC_WeatherProbabilityEngine::EvaluateWeather(SharedProfile, 2026, 6, 15, 12, 4242, NAME_None, 0, true, BaselinePreset, BaselineTemp, BaselineHum));

	std::atomic<int32> ConcurrentSuccessCount{ 0 };
	std::atomic<int32> ConcurrentMismatchCount{ 0 };

	ParallelFor(1000, [&](int32 TaskIndex)
	{
		(void)TaskIndex;
		FName OutPreset = NAME_None;
		float OutTemp = 0.0f;
		float OutHum = 0.0f;
		const bool bOk = UUDSC_WeatherProbabilityEngine::EvaluateWeather(
			SharedProfile, 2026, 6, 15, 12, 4242, NAME_None, 0, true, OutPreset, OutTemp, OutHum);
		if (bOk && OutPreset == BaselinePreset
			&& FMath::IsNearlyEqual(OutTemp, BaselineTemp, 1e-4f)
			&& FMath::IsNearlyEqual(OutHum, BaselineHum, 1e-4f))
		{
			ConcurrentSuccessCount.fetch_add(1, std::memory_order_relaxed);
		}
		else
		{
			ConcurrentMismatchCount.fetch_add(1, std::memory_order_relaxed);
		}
	});

	TestEqual(TEXT("All 1,000 concurrent thread-safe probability queries succeeded"), ConcurrentSuccessCount.load(), 1000);
	TestEqual(TEXT("Zero concurrent data race mismatches occurred"), ConcurrentMismatchCount.load(), 0);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 16: Sun Rotation Continuous 24h Cycle, Boundary Clamping & Orbital Extremes
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerSunRotationContinuousAndOutliersStressTest,
	"UDSController.Challenger.SunRotationContinuousCycleAndOutliers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerSunRotationContinuousAndOutliersStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Continuous 24-hour sweep (240 steps of 10.0f units = 6 minute intervals)
	for (int32 Step = 0; Step <= 240; ++Step)
	{
		const float TimeOfDay = static_cast<float>(Step) * 10.0f;
		const FRotator Rot = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(TimeOfDay, 48.8566f, 2.3522f);

		TestTrue(TEXT("Pitch is finite across 24h cycle"), FMath::IsFinite(Rot.Pitch));
		TestTrue(TEXT("Yaw is finite across 24h cycle"), FMath::IsFinite(Rot.Yaw));
		TestEqual(TEXT("Roll is always zero"), Rot.Roll, 0.0);
		TestTrue(TEXT("Yaw is in [0, 360)"), Rot.Yaw >= 0.0f && Rot.Yaw < 360.0f);
	}

	// 2. Solar Zenith & Nadir validation at Paris coordinates (48.8566 N)
	const FRotator Noon = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(1200.0f, 48.8566f);
	TestTrue(TEXT("Solar noon elevation is high (~46.1 deg)"), Noon.Pitch > 45.0f && Noon.Pitch < 47.0f);
	TestNearlyEqual(TEXT("Solar noon azimuth is due South (180 deg)"), static_cast<float>(Noon.Yaw), 180.0f, 0.1f);

	const FRotator Midnight = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(0.0f, 48.8566f);
	TestTrue(TEXT("Solar midnight elevation is below horizon (~-36.1 deg)"), Midnight.Pitch < -35.0f && Midnight.Pitch > -37.0f);
	TestNearlyEqual(TEXT("Solar midnight azimuth is due North (0 deg)"), static_cast<float>(Midnight.Yaw), 0.0f, 0.1f);

	const FRotator Sunrise = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(600.0f, 48.8566f);
	TestNearlyEqual(TEXT("Sunrise azimuth is due East (90 deg)"), static_cast<float>(Sunrise.Yaw), 90.0f, 0.1f);

	const FRotator Sunset = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(1800.0f, 48.8566f);
	TestNearlyEqual(TEXT("Sunset azimuth is due West (270 deg)"), static_cast<float>(Sunset.Yaw), 270.0f, 0.1f);

	// 3. Out-of-Range Hours & Wraparound
	// Negative hours clamped to 0.0f (midnight)
	const FRotator NegHour1 = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(-500.0f, 48.8566f);
	TestEqual(TEXT("Negative time (-500.0) matches midnight pitch"), NegHour1.Pitch, Midnight.Pitch);
	TestEqual(TEXT("Negative time (-500.0) matches midnight yaw"), NegHour1.Yaw, Midnight.Yaw);

	const FRotator NegHour2 = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(-100000.0f, 48.8566f);
	TestEqual(TEXT("Extreme negative time matches midnight pitch"), NegHour2.Pitch, Midnight.Pitch);

	// Overflow hours wrap cleanly around 2400.0f
	const FRotator Day2_Noon = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(3600.0f, 48.8566f);
	TestNearlyEqual(TEXT("36:00 (day 2 noon) pitch matches noon pitch"), static_cast<float>(Day2_Noon.Pitch), static_cast<float>(Noon.Pitch), 0.01f);
	TestNearlyEqual(TEXT("36:00 (day 2 noon) yaw matches noon yaw"), static_cast<float>(Day2_Noon.Yaw), static_cast<float>(Noon.Yaw), 0.01f);

	const FRotator Day40_Noon = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(97200.0f, 48.8566f);
	TestNearlyEqual(TEXT("Day 40 noon pitch matches noon pitch"), static_cast<float>(Day40_Noon.Pitch), static_cast<float>(Noon.Pitch), 0.01f);

	// 4. Extreme Geographical Latitudes
	// Equator (Lat 0.0): Noon pitch = 85.0 deg (90 - 5 declination)
	const FRotator EquatorNoon = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(1200.0f, 0.0f);
	TestNearlyEqual(TEXT("Equator noon pitch is 85 deg"), static_cast<float>(EquatorNoon.Pitch), 85.0f, 0.1f);

	const FRotator EquatorSunrise = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(600.0f, 0.0f);
	TestNearlyEqual(TEXT("Equator sunrise pitch is exactly 0 deg"), static_cast<float>(EquatorSunrise.Pitch), 0.0f, 0.1f);

	// North Pole (Lat 90.0): Constant ~5 deg pitch throughout 24 hours (Midnight Sun / Polar Day)
	for (float Hour = 0.0f; Hour <= 2400.0f; Hour += 300.0f)
	{
		const FRotator PoleRot = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(Hour, 90.0f);
		TestNearlyEqual(TEXT("North Pole sun pitch is constant 5 deg"), static_cast<float>(PoleRot.Pitch), 5.0f, 0.1f);
	}

	// South Pole (Lat -90.0): Constant ~-5 deg pitch throughout 24 hours (Polar Night)
	for (float Hour = 0.0f; Hour <= 2400.0f; Hour += 300.0f)
	{
		const FRotator PoleRot = UUDSC_ControlSubsystem::CalculateSunRotationFromTimeOfDay(Hour, -90.0f);
		TestNearlyEqual(TEXT("South Pole sun pitch is constant -5 deg"), static_cast<float>(PoleRot.Pitch), -5.0f, 0.1f);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 17: User Settings & Profile Parameters Extreme Boundary Clamping
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerUserSettingsAndProfileExtremesStressTest,
	"UDSController.Challenger.UserSettingsAndProfileBoundaryExtremes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerUserSettingsAndProfileExtremesStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UDSC_ChallengerTestHelpers::FScopedUserSettingsRestore SettingsGuard;

	// 1. Extreme User Settings Clamping
	UUDSC_UserSettings* Settings = GetMutableDefault<UUDSC_UserSettings>();
	TestNotNull(TEXT("Retrieved mutable UUDSC_UserSettings CDO"), Settings);
	if (!Settings) return false;

	// Massive negative values
	Settings->ParticleDensityScale = -1e6f;
	Settings->VolumetricFogIntensity = -1e6f;
	Settings->CloudSpeedScale = -1e6f;
	Settings->ScreenShakeScale = -1e6f;
	Settings->MaterialWetnessIntensity = -1e6f;
	Settings->CollisionQuality = -9999;
	Settings->ValidateAndClampSettings();

	TestEqual(TEXT("Negative particle density clamped to 0.0"), Settings->ParticleDensityScale, 0.0f);
	TestEqual(TEXT("Negative fog intensity clamped to 0.0"), Settings->VolumetricFogIntensity, 0.0f);
	TestEqual(TEXT("Negative cloud speed clamped to 0.0"), Settings->CloudSpeedScale, 0.0f);
	TestEqual(TEXT("Negative screen shake clamped to 0.0"), Settings->ScreenShakeScale, 0.0f);
	TestEqual(TEXT("Negative wetness clamped to 0.0"), Settings->MaterialWetnessIntensity, 0.0f);
	TestEqual(TEXT("Negative collision quality clamped to 0"), Settings->CollisionQuality, 0);

	// Massive positive values
	Settings->ParticleDensityScale = 1e6f;
	Settings->VolumetricFogIntensity = 1e6f;
	Settings->CloudSpeedScale = 1e6f;
	Settings->ScreenShakeScale = 1e6f;
	Settings->MaterialWetnessIntensity = 1e6f;
	Settings->CollisionQuality = 9999;
	Settings->ValidateAndClampSettings();

	TestEqual(TEXT("Massive particle density clamped to 1.0"), Settings->ParticleDensityScale, 1.0f);
	TestEqual(TEXT("Massive fog intensity clamped to 2.0"), Settings->VolumetricFogIntensity, 2.0f);
	TestEqual(TEXT("Massive cloud speed clamped to 5.0"), Settings->CloudSpeedScale, 5.0f);
	TestEqual(TEXT("Massive screen shake clamped to 2.0"), Settings->ScreenShakeScale, 2.0f);
	TestEqual(TEXT("Massive wetness clamped to 2.0"), Settings->MaterialWetnessIntensity, 2.0f);
	TestEqual(TEXT("Massive collision quality clamped to 2"), Settings->CollisionQuality, 2);

	// Reset to valid defaults
	Settings->ParticleDensityScale = 1.0f;
	Settings->VolumetricFogIntensity = 1.0f;
	Settings->CloudSpeedScale = 1.0f;
	Settings->ScreenShakeScale = 1.0f;
	Settings->MaterialWetnessIntensity = 1.0f;
	Settings->CollisionQuality = 2;
	Settings->ValidateAndClampSettings();

	// 2. Photosensitive Accessibility Range Checks
	Settings->bReduceLightningFlashes = true;
	TestNearlyEqual(TEXT("Base 0.0 flash is 0.0"), Settings->GetEffectiveLightningFlashScale(0.0f), 0.0f, 1e-4f);
	TestNearlyEqual(TEXT("Base 0.5 flash is 0.05"), Settings->GetEffectiveLightningFlashScale(0.5f), 0.05f, 1e-4f);
	TestNearlyEqual(TEXT("Base 1.0 flash is 0.10"), Settings->GetEffectiveLightningFlashScale(1.0f), 0.10f, 1e-4f);
	TestNearlyEqual(TEXT("Base 5.0 flash is capped at 0.10"), Settings->GetEffectiveLightningFlashScale(5.0f), 0.10f, 1e-4f);
	TestNearlyEqual(TEXT("Base 100.0 flash is capped at 0.10"), Settings->GetEffectiveLightningFlashScale(100.0f), 0.10f, 1e-4f);

	Settings->bReduceLightningFlashes = false;
	TestNearlyEqual(TEXT("Full flash preserved without accessibility reduction"), Settings->GetEffectiveLightningFlashScale(5.0f), 5.0f, 1e-4f);

	// 3. UUDSC_SkyWeatherProfile Resiliency
	UUDSC_SkyWeatherProfile* Profile = NewObject<UUDSC_SkyWeatherProfile>(GetTransientPackage());
	TestNotNull(TEXT("Created transient profile"), Profile);
	if (!Profile) return false;

	// Null target actor calls must safely return false without crashing
	TestFalse(TEXT("ApplyToUDS with nullptr returns false"), Profile->ApplyToUDS(nullptr, Settings));
	TestFalse(TEXT("ApplyToUDW with nullptr returns false"), Profile->ApplyToUDW(nullptr, Settings));
	TestFalse(TEXT("ApplyToUDS with nullptr actor and nullptr settings returns false"), Profile->ApplyToUDS(nullptr, nullptr));
	TestFalse(TEXT("ApplyToUDW with nullptr actor and nullptr settings returns false"), Profile->ApplyToUDW(nullptr, nullptr));

	// Primary Asset ID validation
	TestEqual(TEXT("PrimaryAssetId type is UDSC_SkyWeatherProfile"),
		Profile->GetPrimaryAssetId().PrimaryAssetType, FPrimaryAssetType(TEXT("UDSC_SkyWeatherProfile")));

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 18: Light Suppression in Complex Hierarchies, Exemptions & Destruction
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerLightSuppressionHierarchiesStressTest,
	"UDSController.Challenger.LightSuppressionComplexHierarchiesAndRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerLightSuppressionHierarchiesStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	UDSC_ChallengerTestHelpers::FTestWorldScope WorldScope(World);
	TestNotNull(TEXT("Created test game world"), World);
	if (!World) return false;

	UUDSC_ControlSubsystem* Subsystem = World->GetSubsystem<UUDSC_ControlSubsystem>();
	TestNotNull(TEXT("Subsystem valid"), Subsystem);
	if (!Subsystem) return false;

	FActorSpawnParameters SpawnParams;

	// 1. Complex nested hierarchy actor: Root -> Child DirectionalLight -> Child PointLight -> Grandchild VolumetricCloud
	AActor* NestedActor = World->SpawnActor<AActor>(SpawnParams);
	USceneComponent* RootComp = NewObject<USceneComponent>(NestedActor, TEXT("RootComp"));
	NestedActor->SetRootComponent(RootComp);
	RootComp->RegisterComponent();

	UDirectionalLightComponent* DirLightComp = NewObject<UDirectionalLightComponent>(NestedActor, TEXT("DirLightChild"));
	DirLightComp->AttachToComponent(RootComp, FAttachmentTransformRules::KeepRelativeTransform);
	DirLightComp->RegisterComponent();
	DirLightComp->SetVisibility(true);

	UPointLightComponent* PointLightComp = NewObject<UPointLightComponent>(NestedActor, TEXT("PointLightChild"));
	PointLightComp->AttachToComponent(DirLightComp, FAttachmentTransformRules::KeepRelativeTransform);
	PointLightComp->RegisterComponent();
	PointLightComp->SetVisibility(true);

	UVolumetricCloudComponent* CloudComp = NewObject<UVolumetricCloudComponent>(NestedActor, TEXT("CloudGrandchild"));
	CloudComp->AttachToComponent(PointLightComp, FAttachmentTransformRules::KeepRelativeTransform);
	CloudComp->RegisterComponent();
	CloudComp->SetVisibility(true);

	// 1b. [MAJ-11] Bare SkyActor without sky/light capability must NOT extinguish level lights
	AActor* BareMockSky = World->SpawnActor<AActor>(SpawnParams);
	BareMockSky->Tags.Add(FName(TEXT("Ultra_Dynamic_Sky")));
	Subsystem->DisableConflictingEnvironmentActors(BareMockSky);
	TestTrue(TEXT("[MAJ-11] Bare SkyActor without lighting capability does not disable DirLight"), DirLightComp->IsVisible());

	// 2. Setup capable SkyActor (owns a DirectionalLightComponent so HasRealSkyOrLightCapability is true)
	AActor* SkyActor = World->SpawnActor<AActor>(SpawnParams);
	SkyActor->Tags.Add(FName(TEXT("Ultra_Dynamic_Sky")));
	UDirectionalLightComponent* SkySunComp = NewObject<UDirectionalLightComponent>(SkyActor, TEXT("SkySunComp"));
	SkyActor->SetRootComponent(SkySunComp);
	SkyActor->AddInstanceComponent(SkySunComp);
	SkySunComp->RegisterComponent();
	Subsystem->SetSkyActor(SkyActor);

	// 3. Exempt Actors with various tags
	ADirectionalLight* SunLight = World->SpawnActor<ADirectionalLight>(SpawnParams);
	SunLight->Tags.Add(FName(TEXT("UDSC_Sun")));
	SunLight->GetComponent()->SetVisibility(true);

	ADirectionalLight* MoonLight = World->SpawnActor<ADirectionalLight>(SpawnParams);
	MoonLight->Tags.Add(FName(TEXT("UDSC_Moon")));
	MoonLight->GetComponent()->SetVisibility(true);

	ADirectionalLight* KeepLight = World->SpawnActor<ADirectionalLight>(SpawnParams);
	KeepLight->Tags.Add(FName(TEXT("UDSC_KeepEnvironment")));
	KeepLight->GetComponent()->SetVisibility(true);

	ADirectionalLight* CustomTagLight = World->SpawnActor<ADirectionalLight>(SpawnParams);
	CustomTagLight->Tags.Add(FName(TEXT("MyCustomInteriorLighting")));
	CustomTagLight->GetComponent()->SetVisibility(true);
	Subsystem->ConflictKeepActorTag = FName(TEXT("MyCustomInteriorLighting"));

	// 4. Execute suppression
	Subsystem->DisableConflictingEnvironmentActors(SkyActor);

	// [MAJ-11] Verify component-level suppression on composite actor while preserving collision & non-conflicting PointLight
	TestFalse(TEXT("Nested actor DirectionalLightComponent is hidden"), DirLightComp->IsVisible());
	TestFalse(TEXT("Nested actor VolumetricCloudComponent is hidden"), CloudComp->IsVisible());
	TestTrue(TEXT("[MAJ-11] Composite NestedActor preserves non-conflicting PointLight visibility"), PointLightComp->IsVisible());
	TestTrue(TEXT("[MAJ-11] Composite NestedActor preserves actor collision"), NestedActor->GetActorEnableCollision());

	// Verify exemptions
	TestTrue(TEXT("UDSC_Sun tagged light remains visible"), SunLight->GetComponent()->IsVisible());
	TestTrue(TEXT("UDSC_Moon tagged light remains visible"), MoonLight->GetComponent()->IsVisible());
	TestTrue(TEXT("UDSC_KeepEnvironment tagged light remains visible"), KeepLight->GetComponent()->IsVisible());
	TestTrue(TEXT("Custom ConflictKeepActorTag light remains visible"), CustomTagLight->GetComponent()->IsVisible());

	// 5. Re-entrancy stress: calling DisableConflictingEnvironmentActors again must not cause issues
	Subsystem->DisableConflictingEnvironmentActors(SkyActor);
	TestTrue(TEXT("Re-entrant suppression keeps exempt lights visible"), SunLight->GetComponent()->IsVisible());

	// 6. Spawn a set of conflicting actors, then destroy some before restoration
	TArray<ADirectionalLight*> TempLights;
	for (int32 i = 0; i < 5; ++i)
	{
		ADirectionalLight* Temp = World->SpawnActor<ADirectionalLight>(SpawnParams);
		Temp->GetComponent()->SetVisibility(true);
		TempLights.Add(Temp);
	}

	Subsystem->DisableConflictingEnvironmentActors(SkyActor);

	// Destroy 2 lights while suppressed
	TempLights[0]->Destroy();
	TempLights[1]->Destroy();

	// 7. Restore conflicting actors: must safely skip destroyed actors via weak pointers without crashing
	Subsystem->RestoreConflictingLevelEnvironmentActors();

	TestTrue(TEXT("Nested actor DirectionalLightComponent restored to visible"), DirLightComp->IsVisible());
	TestTrue(TEXT("Nested actor VolumetricCloudComponent restored to visible"), CloudComp->IsVisible());

	for (int32 i = 2; i < 5; ++i)
	{
		TestTrue(TEXT("Surviving temp light restored to visible"), TempLights[i]->GetComponent()->IsVisible());
	}

	// 8. Suppression toggle disabled
	Subsystem->bAutoDisableConflictingLights = false;
	Subsystem->DisableConflictingEnvironmentActors(SkyActor);
	TestTrue(TEXT("When bAutoDisableConflictingLights is false, DirLight remains visible"), DirLightComp->IsVisible());

	return true;
}

// ------------------------------------------------------------------------------------------------
// Challenger Stress Test 19: Weather Transition Resiliency, Snapshot Epsilon & NaN Rejection
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ChallengerWeatherTransitionResiliencyStressTest,
	"UDSController.Challenger.WeatherTransitionResiliencyAndSerialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ChallengerWeatherTransitionResiliencyStressTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Snapshot Equality Epsilon Precision (0.0001 threshold)
	FUDSC_UDWWeatherStateSnapshot BaseSnap;
	BaseSnap.CloudCoverage = 0.50000;
	BaseSnap.Rain = 0.20000;
	BaseSnap.Snow = 0.10000;
	BaseSnap.ThunderLightning = 0.05000;
	BaseSnap.WindIntensity = 0.40000;
	BaseSnap.Fog = 0.30000;
	BaseSnap.Dust = 0.15000;
	BaseSnap.MaterialWetness = 0.60000;
	BaseSnap.MaterialSnowCoverage = 0.00000;
	BaseSnap.MaterialDustCoverage = 0.10000;

	// Epsilon perturbation below 0.0001 -> equal
	FUDSC_UDWWeatherStateSnapshot CloseSnap = BaseSnap;
	CloseSnap.Rain += 0.00005;
	TestTrue(TEXT("Snapshot perturbation below 0.0001 evaluates as equal"), BaseSnap == CloseSnap);

	// Epsilon perturbation above 0.0001 -> not equal
	FUDSC_UDWWeatherStateSnapshot FarSnap = BaseSnap;
	FarSnap.Rain += 0.0005;
	TestTrue(TEXT("Snapshot perturbation above 0.0001 evaluates as not equal"), BaseSnap != FarSnap);

	// Verify all 10 fields participate in equality
	for (int32 FieldIdx = 0; FieldIdx < 10; ++FieldIdx)
	{
		FUDSC_UDWWeatherStateSnapshot FieldDiff = BaseSnap;
		switch (FieldIdx)
		{
		case 0: FieldDiff.CloudCoverage += 0.01; break;
		case 1: FieldDiff.Rain += 0.01; break;
		case 2: FieldDiff.Snow += 0.01; break;
		case 3: FieldDiff.ThunderLightning += 0.01; break;
		case 4: FieldDiff.WindIntensity += 0.01; break;
		case 5: FieldDiff.Fog += 0.01; break;
		case 6: FieldDiff.Dust += 0.01; break;
		case 7: FieldDiff.MaterialWetness += 0.01; break;
		case 8: FieldDiff.MaterialSnowCoverage += 0.01; break;
		case 9: FieldDiff.MaterialDustCoverage += 0.01; break;
		}
		TestTrue(TEXT("Field difference detected in snapshot equality"), BaseSnap != FieldDiff);
	}

	// 2. FUDSC_WeatherTransitionSaveState::IsResumable() Exhaustive Truth Table
	FUDSC_WeatherTransitionSaveState State;
	State.bTransitionActive = true;
	State.bHasOldWeatherState = true;
	State.TransitionDuration = 30.0;
	State.TransitionTimer = 10.0;
	State.OldWeatherState = BaseSnap;
	TestTrue(TEXT("Nominal state is resumable"), State.IsResumable());

	// Boundaries
	State.TransitionTimer = 0.0;
	TestTrue(TEXT("Timer at 0.0 is resumable"), State.IsResumable());

	State.TransitionTimer = 29.999;
	TestTrue(TEXT("Timer near end is resumable"), State.IsResumable());

	// Expired / Invalid
	State.TransitionTimer = 30.0;
	TestFalse(TEXT("Timer equal to duration is NOT resumable"), State.IsResumable());

	State.TransitionTimer = 35.0;
	TestFalse(TEXT("Timer exceeding duration is NOT resumable"), State.IsResumable());

	State.TransitionTimer = -1.0;
	TestFalse(TEXT("Negative timer is NOT resumable"), State.IsResumable());

	State.TransitionTimer = 10.0;
	State.TransitionDuration = 0.0;
	TestFalse(TEXT("Zero duration is NOT resumable"), State.IsResumable());

	State.TransitionDuration = -5.0;
	TestFalse(TEXT("Negative duration is NOT resumable"), State.IsResumable());

	State.TransitionDuration = 30.0;
	State.bTransitionActive = false;
	TestFalse(TEXT("Inactive transition is NOT resumable"), State.IsResumable());

	State.bTransitionActive = true;
	State.bHasOldWeatherState = false;
	TestFalse(TEXT("Missing old state is NOT resumable"), State.IsResumable());

	// Extreme floats: NaN and Infinity
	const double NaNVal = std::numeric_limits<double>::quiet_NaN();
	const double InfVal = std::numeric_limits<double>::infinity();

	State.bHasOldWeatherState = true;
	State.TransitionDuration = NaNVal;
	State.TransitionTimer = 10.0;
	TestFalse(TEXT("NaN duration is NOT resumable"), State.IsResumable());

	State.TransitionDuration = 30.0;
	State.TransitionTimer = NaNVal;
	TestFalse(TEXT("NaN timer is NOT resumable"), State.IsResumable());

	State.TransitionDuration = InfVal;
	State.TransitionTimer = 10.0;
	TestFalse(TEXT("Infinity duration is NOT resumable"), State.IsResumable());

	State.TransitionDuration = 30.0;
	State.TransitionTimer = InfVal;
	TestFalse(TEXT("Infinity timer is NOT resumable"), State.IsResumable());

	// 3. Subsystem Weather Transition APIs Edge Cases
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	TestNotNull(TEXT("Created test game world"), World);
	if (World)
	{
		UUDSC_ControlSubsystem* Subsystem = World->GetSubsystem<UUDSC_ControlSubsystem>();
		if (Subsystem)
		{
			// Resume without weather actor must return false
			TestFalse(TEXT("Resume without weather actor returns false"),
				Subsystem->ResumeWeatherTransition(20.0, 5.0, BaseSnap));

			// Invalid parameter guards
			TestFalse(TEXT("Resume with zero duration returns false"),
				Subsystem->ResumeWeatherTransition(0.0, 0.0, BaseSnap));
			TestFalse(TEXT("Resume with negative timer returns false"),
				Subsystem->ResumeWeatherTransition(20.0, -5.0, BaseSnap));
			TestFalse(TEXT("Resume with expired timer returns false"),
				Subsystem->ResumeWeatherTransition(20.0, 25.0, BaseSnap));

			// Restore non-resumable state returns true (graceful no-op)
			FUDSC_WeatherTransitionSaveState EmptyState;
			TestTrue(TEXT("Restore non-resumable state returns true (graceful no-op)"),
				Subsystem->RestoreWeatherTransitionState(EmptyState));

			// Capture on empty world returns false
			double CapDuration = 0.0;
			double CapTimer = 0.0;
			FUDSC_UDWWeatherStateSnapshot CapSnap;
			TestFalse(TEXT("Capture on empty world returns false"),
				Subsystem->CaptureWeatherTransition(CapDuration, CapTimer, CapSnap));
		}
		World->DestroyWorld(false);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
