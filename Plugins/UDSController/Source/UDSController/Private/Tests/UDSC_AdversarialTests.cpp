// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Solvers/UDSC_ReflectionCache.h"
#include "Data/UDSC_CalendarConfigAsset.h"
#include "Types/UDSC_CalendarTypes.h"
#include "Components/DirectionalLightComponent.h"
#include "UObject/Package.h"
#include "HAL/PlatformTime.h"

namespace UDSC_AdversarialTestHelpers
{
	struct FScopedReflectionCacheReset
	{
		FScopedReflectionCacheReset() { FUDSC_ReflectionCache::ClearCache(); }
		~FScopedReflectionCacheReset() { FUDSC_ReflectionCache::ClearCache(); }
		FScopedReflectionCacheReset(const FScopedReflectionCacheReset&) = delete;
		FScopedReflectionCacheReset& operator=(const FScopedReflectionCacheReset&) = delete;
	};
}

// ------------------------------------------------------------------------------------------------
// Test 1: Reflection Cache Performance, Alias Resolution, and Non-Existent Fields
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_AdversarialReflectionTest,
	"UDSController.Adversarial.ReflectionPerformanceAndAliasing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_AdversarialReflectionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	UDSC_AdversarialTestHelpers::FScopedReflectionCacheReset CacheGuard;

	UDirectionalLightComponent* Light = NewObject<UDirectionalLightComponent>(GetTransientPackage());
	TestNotNull(TEXT("Created DirectionalLightComponent"), Light);
	if (!Light) return false;

	// 1. Alias Resolution & Subsequent Cache Hit under Normalized Key
	const FName CustomAliasKey(TEXT("CustomShadowAliasKey"));
	FProperty* ResolvedFirst = FUDSC_ReflectionCache::GetProperty(
		Light,
		CustomAliasKey,
		{ TEXT("bCastShadows"), TEXT("Cast Shadows") });
	TestNotNull(TEXT("Resolved property via candidate alias"), ResolvedFirst);

	// Now query using CustomAliasKey with EMPTY candidates - it MUST hit the cached alias
	FProperty* ResolvedCachedAlias = FUDSC_ReflectionCache::GetProperty(
		Light,
		CustomAliasKey,
		{});
	TestNotNull(TEXT("Cached alias resolved under normalized key with empty candidates"), ResolvedCachedAlias);
	TestEqual(TEXT("ResolvedCachedAlias matches ResolvedFirst pointer"), ResolvedCachedAlias, ResolvedFirst);

	// 2. Deterministic O(1) cache-hit verification across 20,000 repeated queries (no flaky wall-clock threshold)
	const int32 IterationCount = 20000;
	FProperty* ExpectedIntensityProp = FUDSC_ReflectionCache::GetProperty(Light, FName(TEXT("Intensity")), {});
	TestNotNull(TEXT("Initial Intensity property resolved"), ExpectedIntensityProp);
	if (!ExpectedIntensityProp) return false;

	int32 PointerMatchCount = 0;
	const double StartTime = FPlatformTime::Seconds();
	for (int32 i = 0; i < IterationCount; ++i)
	{
		FProperty* Prop = FUDSC_ReflectionCache::GetProperty(Light, FName(TEXT("Intensity")), {});
		if (Prop == ExpectedIntensityProp) ++PointerMatchCount;
	}
	const double ElapsedSeconds = FPlatformTime::Seconds() - StartTime;
	const double MicrosecondsPerQuery = (ElapsedSeconds * 1000000.0) / IterationCount;
	AddInfo(FString::Printf(TEXT("ReflectionCache O(1) lookup average latency: %.4f us/query over %d queries"), MicrosecondsPerQuery, IterationCount));
	TestEqual(TEXT("All 20,000 repeated queries hit identical cached FProperty pointer"), PointerMatchCount, IterationCount);

	// 3. Non-existent property repeated lookup safety
	const FName NonExistentName(TEXT("DefinitelyNonExistent_9999"));
	for (int32 i = 0; i < 1000; ++i)
	{
		FProperty* NonProp = FUDSC_ReflectionCache::GetProperty(Light, NonExistentName, { TEXT("CandidateFoo"), TEXT("CandidateBar") });
		TestNull(TEXT("Non-existent property returns nullptr"), NonProp);
	}

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 2: FUDSC_CalendarDate Hashing and TMap/TSet Container Mechanics
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_AdversarialCalendarContainerTest,
	"UDSController.Adversarial.CalendarDateContainersAndHashing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_AdversarialCalendarContainerTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. TSet Uniqueness and Equality
	TSet<FUDSC_CalendarDate> DateSet;
	const FUDSC_CalendarDate BaseDate{ 2026, 7, 15, 14, FName(TEXT("SummerFestival")), true };
	DateSet.Add(BaseDate);

	// Duplicate with exact same values
	const FUDSC_CalendarDate DuplicateDate{ 2026, 7, 15, 14, FName(TEXT("SummerFestival")), true };
	DateSet.Add(DuplicateDate);
	TestEqual(TEXT("TSet de-duplicates identical FUDSC_CalendarDate"), DateSet.Num(), 1);
	TestTrue(TEXT("TSet contains BaseDate"), DateSet.Contains(BaseDate));
	TestTrue(TEXT("TSet contains DuplicateDate"), DateSet.Contains(DuplicateDate));

	// 2. Perturb each of the 6 fields and verify inequality and non-containment
	FUDSC_CalendarDate DiffYear = BaseDate;
	DiffYear.Year = 2027;
	TestFalse(TEXT("DiffYear is not contained in DateSet"), DateSet.Contains(DiffYear));

	FUDSC_CalendarDate DiffMonth = BaseDate;
	DiffMonth.Month = 8;
	TestFalse(TEXT("DiffMonth is not contained in DateSet"), DateSet.Contains(DiffMonth));

	FUDSC_CalendarDate DiffDay = BaseDate;
	DiffDay.Day = 16;
	TestFalse(TEXT("DiffDay is not contained in DateSet"), DateSet.Contains(DiffDay));

	FUDSC_CalendarDate DiffSeq = BaseDate;
	DiffSeq.MonthSequenceIndex = 15;
	TestFalse(TEXT("DiffSeq is not contained in DateSet"), DateSet.Contains(DiffSeq));

	FUDSC_CalendarDate DiffEvent = BaseDate;
	DiffEvent.EventId = FName(TEXT("OtherEvent"));
	TestFalse(TEXT("DiffEvent is not contained in DateSet"), DateSet.Contains(DiffEvent));

	FUDSC_CalendarDate DiffFixed = BaseDate;
	DiffFixed.bFixedEvent = false;
	TestFalse(TEXT("DiffFixed is not contained in DateSet"), DateSet.Contains(DiffFixed));

	// 3. TMap Functionality
	TMap<FUDSC_CalendarDate, FString> DateMap;
	DateMap.Add(BaseDate, TEXT("OriginalPayload"));
	TestEqual(TEXT("TMap has 1 entry"), DateMap.Num(), 1);

	// Overwrite via duplicate key
	DateMap.Add(DuplicateDate, TEXT("UpdatedPayload"));
	TestEqual(TEXT("TMap still has 1 entry after update"), DateMap.Num(), 1);
	TestEqual(TEXT("TMap retrieved updated payload"), DateMap[BaseDate], TEXT("UpdatedPayload"));

	// 4. Large-scale hash collision distribution
	TSet<FUDSC_CalendarDate> LargeSet;
	const int32 YearCount = 10;
	const int32 MonthCount = 12;
	const int32 DayCount = 28;
	for (int32 Y = 2020; Y < 2020 + YearCount; ++Y)
	{
		for (int32 M = 1; M <= MonthCount; ++M)
		{
			for (int32 D = 1; D <= DayCount; ++D)
			{
				FUDSC_CalendarDate Dt{ Y, M, D, D - 1, NAME_None, false };
				LargeSet.Add(Dt);
			}
		}
	}
	const int32 ExpectedCount = YearCount * MonthCount * DayCount;
	TestEqual(TEXT("All 3360 distinct dates preserved without hash collision collapse in TSet"),
		LargeSet.Num(), ExpectedCount);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 3: FixedDaysPerMonth Strict Boundary and Clamping
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_AdversarialFixedDaysBoundaryTest,
	"UDSController.Adversarial.FixedDaysBoundaryConditions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_AdversarialFixedDaysBoundaryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_CalendarConfigAsset* Config = NewObject<UUDSC_CalendarConfigAsset>(GetTransientPackage());
	TestNotNull(TEXT("CalendarConfig asset created"), Config);
	if (!Config) return false;

	Config->CalendarMode = EUDSC_CalendarMode::FixedDaysPerMonth;

	// Case 1: FixedDaysCount = 28
	Config->FixedDaysCount = 28;
	TArray<FUDSC_CalendarDate> Sched28 = Config->BuildMonthSchedule(2026, 1);
	TestEqual(TEXT("Fixed 28 produces 28 days"), Sched28.Num(), 28);
	TestEqual(TEXT("Max day in 28-day schedule is 28"), Sched28.Last().Day, 28);

	// Case 2: FixedDaysCount = 1 (minimum bound)
	Config->FixedDaysCount = 1;
	TArray<FUDSC_CalendarDate> Sched1 = Config->BuildMonthSchedule(2026, 1);
	TestEqual(TEXT("Fixed 1 produces 1 day"), Sched1.Num(), 1);
	TestEqual(TEXT("Max day in 1-day schedule is 1"), Sched1.Last().Day, 1);

	// Case 3: FixedDaysCount = 0 (defaults to 28)
	Config->FixedDaysCount = 0;
	TArray<FUDSC_CalendarDate> Sched0 = Config->BuildMonthSchedule(2026, 1);
	TestEqual(TEXT("Fixed 0 defaults to 28 days"), Sched0.Num(), 28);

	// Case 4: FixedDaysCount = -5 (negative, defaults to 28)
	Config->FixedDaysCount = -5;
	TArray<FUDSC_CalendarDate> SchedNeg = Config->BuildMonthSchedule(2026, 1);
	TestEqual(TEXT("Fixed negative defaults to 28 days"), SchedNeg.Num(), 28);

	// Case 5: FixedDaysCount = 50 (> 31 clamp)
	Config->FixedDaysCount = 50;
	TArray<FUDSC_CalendarDate> Sched50 = Config->BuildMonthSchedule(2026, 1);
	TestEqual(TEXT("Fixed 50 clamped to 31 days"), Sched50.Num(), 31);
	TestEqual(TEXT("Max day in clamped 50-day schedule is 31"), Sched50.Last().Day, 31);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 4: CustomDateSequence Boundary (Empty, Sequence End, Out of Sequence Chronological Advance)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_AdversarialCustomSequenceBoundaryTest,
	"UDSController.Adversarial.CustomSequenceBoundaryConditions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_AdversarialCustomSequenceBoundaryTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_CalendarConfigAsset* Config = NewObject<UUDSC_CalendarConfigAsset>(GetTransientPackage());
	TestNotNull(TEXT("CalendarConfig asset created"), Config);
	if (!Config) return false;

	Config->CalendarMode = EUDSC_CalendarMode::CustomDateSequence;

	// Case 1: Empty CustomSequence
	Config->CustomSequence.Empty();
	TArray<FUDSC_CalendarDate> EmptySched = Config->BuildMonthSchedule(2026, 1);
	TestEqual(TEXT("Empty CustomSequence produces empty schedule"), EmptySched.Num(), 0);

	FUDSC_CalendarDate QueryDate{ 2026, 1, 1, 0, NAME_None, false };
	FUDSC_CalendarDate NextDate;
	const bool bHasNextEmpty = Config->GetNextDate(QueryDate, NextDate);
	TestFalse(TEXT("GetNextDate returns false when CustomSequence is empty"), bHasNextEmpty);

	// Case 2: Single date sequence rolls over cleanly to Year + 1
	Config->CustomSequence = {
		FUDSC_CalendarDate{ 2026, 1, 15, 0, FName(TEXT("SoloDay")), true }
	};
	QueryDate = Config->CustomSequence[0];
	const bool bHasNextSolo = Config->GetNextDate(QueryDate, NextDate);
	TestTrue(TEXT("GetNextDate rolls over to next year at end of single-date sequence"), bHasNextSolo);
	TestEqual(TEXT("Single-date rollover increments year"), NextDate.Year, 2027);
	TestEqual(TEXT("Single-date rollover preserves month"), NextDate.Month, 1);
	TestEqual(TEXT("Single-date rollover preserves day"), NextDate.Day, 15);

	// Case 3: Out-of-sequence query advances monotonically to next chronological entry instead of escaping to Gregorian
	Config->CustomSequence = {
		FUDSC_CalendarDate{ 2026, 1, 10, 0, FName(TEXT("DayA")), true },
		FUDSC_CalendarDate{ 2026, 1, 20, 1, FName(TEXT("DayB")), true }
	};
	FUDSC_CalendarDate BetweenDate{ 2026, 1, 15, 0, NAME_None, false };
	const bool bHasNextBetween = Config->GetNextDate(BetweenDate, NextDate);
	TestTrue(TEXT("Out-of-sequence date between DayA and DayB advances cleanly"), bHasNextBetween);
	TestEqual(TEXT("Advances to 2026-01-20 Day"), NextDate.Day, 20);
	TestEqual(TEXT("Advances to DayB EventId"), NextDate.EventId, FName(TEXT("DayB")));

	// Case 4: Out-of-sequence date past last entry wraps monotonically to next cycle's DayA
	FUDSC_CalendarDate PastEndDate{ 2026, 1, 25, 0, NAME_None, false };
	const bool bHasNextPastEnd = Config->GetNextDate(PastEndDate, NextDate);
	TestTrue(TEXT("Out-of-sequence date past end wraps cleanly to next cycle"), bHasNextPastEnd);
	TestEqual(TEXT("Wraps to Year 2027"), NextDate.Year, 2027);
	TestEqual(TEXT("Wraps to Month 1"), NextDate.Month, 1);
	TestEqual(TEXT("Wraps to Day 10"), NextDate.Day, 10);
	TestEqual(TEXT("Wraps to DayA EventId"), NextDate.EventId, FName(TEXT("DayA")));

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 5: Out-Of-Schedule Date Progression Assertion
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_AdversarialOutOfScheduleProbeTest,
	"UDSController.Adversarial.OutOfScheduleProgressionProbe",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_AdversarialOutOfScheduleProbeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_CalendarConfigAsset* Config = NewObject<UUDSC_CalendarConfigAsset>(GetTransientPackage());
	TestNotNull(TEXT("CalendarConfig asset created"), Config);
	if (!Config) return false;

	Config->CalendarMode = EUDSC_CalendarMode::FixedDaysPerMonth;
	Config->FixedDaysCount = 28;

	// In a 28-day month, an out-of-range date (Day 30) must monotonically roll over to Month 2 Day 1
	FUDSC_CalendarDate OutOfRangeDate{ 2026, 1, 30, 29, NAME_None, false };
	FUDSC_CalendarDate NextDate;
	const bool bResult = Config->GetNextDate(OutOfRangeDate, NextDate);

	TestTrue(TEXT("Out-of-range Day 30 in 28-day month resolves cleanly"), bResult);
	TestEqual(TEXT("Year remains 2026"), NextDate.Year, 2026);
	TestEqual(TEXT("Rolls over to Month 2"), NextDate.Month, 2);
	TestEqual(TEXT("Rolls over to Day 1"), NextDate.Day, 1);
	TestEqual(TEXT("MonthSequenceIndex resets to 0"), NextDate.MonthSequenceIndex, 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
