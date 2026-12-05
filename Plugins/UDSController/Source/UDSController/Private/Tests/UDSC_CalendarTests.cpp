// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/UDSC_CalendarConfigAsset.h"
#include "Types/UDSC_CalendarTypes.h"
#include "UObject/Package.h"

// ------------------------------------------------------------------------------------------------
// Test 1: Continuous Gregorian Scheduling (28/29/30/31 days, leap years, month/year rollovers)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_CalendarContinuousGregorianTest,
	"UDSController.Calendar.ContinuousGregorianScheduling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_CalendarContinuousGregorianTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_CalendarConfigAsset* Config = NewObject<UUDSC_CalendarConfigAsset>(GetTransientPackage());
	TestNotNull(TEXT("CalendarConfig asset created"), Config);
	if (!Config) return false;

	Config->CalendarMode = EUDSC_CalendarMode::ContinuousGregorian;

	// 1. Verify 31-day months (January, March, May, July, August, October, December)
	const TArray<int32> Months31 = { 1, 3, 5, 7, 8, 10, 12 };
	for (int32 Month : Months31)
	{
		const TArray<FUDSC_CalendarDate> Sched = Config->BuildMonthSchedule(2025, Month);
		TestEqual(*FString::Printf(TEXT("Month %d in 2025 has 31 days"), Month), Sched.Num(), 31);
		if (Sched.Num() == 31)
		{
			TestEqual(TEXT("First day is 1"), Sched[0].Day, 1);
			TestEqual(TEXT("Last day is 31"), Sched.Last().Day, 31);
			TestEqual(TEXT("First sequence index is 0"), Sched[0].MonthSequenceIndex, 0);
			TestEqual(TEXT("Last sequence index is 30"), Sched.Last().MonthSequenceIndex, 30);
		}
	}

	// 2. Verify 30-day months (April, June, September, November)
	const TArray<int32> Months30 = { 4, 6, 9, 11 };
	for (int32 Month : Months30)
	{
		const TArray<FUDSC_CalendarDate> Sched = Config->BuildMonthSchedule(2025, Month);
		TestEqual(*FString::Printf(TEXT("Month %d in 2025 has 30 days"), Month), Sched.Num(), 30);
		if (Sched.Num() == 30)
		{
			TestEqual(TEXT("Last day is 30"), Sched.Last().Day, 30);
		}
	}

	// 3. Verify Leap Year rules for February
	// 2024 is a leap year (29 days)
	const TArray<FUDSC_CalendarDate> Feb2024 = Config->BuildMonthSchedule(2024, 2);
	TestEqual(TEXT("Feb 2024 (Leap Year) has 29 days"), Feb2024.Num(), 29);
	if (Feb2024.Num() == 29)
	{
		TestEqual(TEXT("Feb 2024 last day is 29"), Feb2024.Last().Day, 29);
	}

	// 2025 is a common year (28 days)
	const TArray<FUDSC_CalendarDate> Feb2025 = Config->BuildMonthSchedule(2025, 2);
	TestEqual(TEXT("Feb 2025 (Common Year) has 28 days"), Feb2025.Num(), 28);
	if (Feb2025.Num() == 28)
	{
		TestEqual(TEXT("Feb 2025 last day is 28"), Feb2025.Last().Day, 28);
	}

	// 2000 is a leap century year (divisible by 400 -> 29 days)
	const TArray<FUDSC_CalendarDate> Feb2000 = Config->BuildMonthSchedule(2000, 2);
	TestEqual(TEXT("Feb 2000 (Divisible by 400) has 29 days"), Feb2000.Num(), 29);

	// 2100 is a common century year (divisible by 100 but not 400 -> 28 days)
	const TArray<FUDSC_CalendarDate> Feb2100 = Config->BuildMonthSchedule(2100, 2);
	TestEqual(TEXT("Feb 2100 (Divisible by 100, not 400) has 28 days"), Feb2100.Num(), 28);

	// 4. Verify Day Advancement & Rollovers (GetNextDate)
	FUDSC_CalendarDate Current;
	FUDSC_CalendarDate Next;

	// Regular advancement
	Current = FUDSC_CalendarDate{ 2024, 1, 15, 14, NAME_None, false };
	TestTrue(TEXT("GetNextDate returns true for 2024-01-15"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Advances to Day 16"), Next.Day, 16);
	TestEqual(TEXT("Same month 1"), Next.Month, 1);

	// Leap year Feb 28 -> Feb 29
	Current = FUDSC_CalendarDate{ 2024, 2, 28, 27, NAME_None, false };
	TestTrue(TEXT("GetNextDate returns true for 2024-02-28"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Advances to Feb 29 in leap year"), Next.Day, 29);
	TestEqual(TEXT("Remains in February"), Next.Month, 2);

	// Leap year Feb 29 -> Mar 1
	Current = FUDSC_CalendarDate{ 2024, 2, 29, 28, NAME_None, false };
	TestTrue(TEXT("GetNextDate returns true for 2024-02-29"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Advances to Day 1"), Next.Day, 1);
	TestEqual(TEXT("Rolls over to March"), Next.Month, 3);
	TestEqual(TEXT("Resets sequence index to 0"), Next.MonthSequenceIndex, 0);

	// Common year Feb 28 -> Mar 1
	Current = FUDSC_CalendarDate{ 2025, 2, 28, 27, NAME_None, false };
	TestTrue(TEXT("GetNextDate returns true for 2025-02-28"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Advances directly to Mar 1 in common year"), Next.Day, 1);
	TestEqual(TEXT("Rolls over to March"), Next.Month, 3);

	// Month rollover on 30-day month (April 30 -> May 1)
	Current = FUDSC_CalendarDate{ 2024, 4, 30, 29, NAME_None, false };
	TestTrue(TEXT("GetNextDate returns true for 2024-04-30"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Day 1"), Next.Day, 1);
	TestEqual(TEXT("Month 5"), Next.Month, 5);

	// Year rollover (Dec 31 -> Jan 1)
	Current = FUDSC_CalendarDate{ 2026, 12, 31, 30, NAME_None, false };
	TestTrue(TEXT("GetNextDate returns true for 2026-12-31"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Rolls to Year 2027"), Next.Year, 2027);
	TestEqual(TEXT("Rolls to Month 1"), Next.Month, 1);
	TestEqual(TEXT("Rolls to Day 1"), Next.Day, 1);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 2: Fixed Days Scheduling (Fixed N days, e.g. 28, rollover on day 28)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_CalendarFixedDaysTest,
	"UDSController.Calendar.FixedDaysScheduling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_CalendarFixedDaysTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_CalendarConfigAsset* Config = NewObject<UUDSC_CalendarConfigAsset>(GetTransientPackage());
	TestNotNull(TEXT("CalendarConfig asset created"), Config);
	if (!Config) return false;

	Config->CalendarMode = EUDSC_CalendarMode::FixedDaysPerMonth;
	Config->FixedDaysCount = 28;

	// 1. Verify every month produces exactly 28 days regardless of month or leap year
	const TArray<FUDSC_CalendarDate> JanSched = Config->BuildMonthSchedule(2026, 1);
	TestEqual(TEXT("January has exactly 28 fixed days"), JanSched.Num(), 28);

	const TArray<FUDSC_CalendarDate> Feb2024Sched = Config->BuildMonthSchedule(2024, 2);
	TestEqual(TEXT("February 2024 in fixed mode has exactly 28 days (not 29)"), Feb2024Sched.Num(), 28);

	const TArray<FUDSC_CalendarDate> DecSched = Config->BuildMonthSchedule(2026, 12);
	TestEqual(TEXT("December in fixed mode has exactly 28 days (not 31)"), DecSched.Num(), 28);

	if (JanSched.Num() == 28)
	{
		TestEqual(TEXT("First fixed day is 1"), JanSched[0].Day, 1);
		TestEqual(TEXT("Last fixed day is 28"), JanSched.Last().Day, 28);
	}

	// 2. Custom FixedDaysCount (e.g. 14 days per month)
	Config->FixedDaysCount = 14;
	const TArray<FUDSC_CalendarDate> ShortSched = Config->BuildMonthSchedule(2026, 1);
	TestEqual(TEXT("Fixed 14 days produces 14 days"), ShortSched.Num(), 14);
	if (ShortSched.Num() == 14)
	{
		TestEqual(TEXT("Last day is 14"), ShortSched.Last().Day, 14);
	}

	// Reset to 28 for rollover tests
	Config->FixedDaysCount = 28;

	// 3. Day 27 -> Day 28 progression (same month)
	FUDSC_CalendarDate Current{ 2026, 1, 27, 26, NAME_None, false };
	FUDSC_CalendarDate Next;
	TestTrue(TEXT("GetNextDate on Day 27"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Advances to Day 28"), Next.Day, 28);
	TestEqual(TEXT("Remains in Month 1"), Next.Month, 1);

	// 4. Month rollover on Day 28 (Day 28 -> Month 2 Day 1)
	Current = FUDSC_CalendarDate{ 2026, 1, 28, 27, NAME_None, false };
	TestTrue(TEXT("GetNextDate on Day 28"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Rolls over to Day 1"), Next.Day, 1);
	TestEqual(TEXT("Rolls over to Month 2"), Next.Month, 2);
	TestEqual(TEXT("Resets sequence index to 0"), Next.MonthSequenceIndex, 0);

	// 5. Year rollover on Month 12 Day 28
	Current = FUDSC_CalendarDate{ 2026, 12, 28, 27, NAME_None, false };
	TestTrue(TEXT("GetNextDate on Dec 28"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Rolls over to Year 2027"), Next.Year, 2027);
	TestEqual(TEXT("Rolls over to Month 1"), Next.Month, 1);
	TestEqual(TEXT("Rolls over to Day 1"), Next.Day, 1);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 3: Sparse Event-Driven Scheduling (Deterministic seed, fixed events, pre/post random days, truncation)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_CalendarSparseEventDrivenTest,
	"UDSController.Calendar.SparseEventDrivenScheduling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_CalendarSparseEventDrivenTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_CalendarConfigAsset* Config = NewObject<UUDSC_CalendarConfigAsset>(GetTransientPackage());
	TestNotNull(TEXT("CalendarConfig asset created"), Config);
	if (!Config) return false;

	Config->CalendarMode = EUDSC_CalendarMode::SparseEventDriven;
	Config->DefaultRandomDaysWithoutEvents = 3;

	// 1. Deterministic PRNG Seed Reproducibility
	FUDSC_MonthCalendarRule DeterministicRule;
	DeterministicRule.Year = 2026;
	DeterministicRule.Month = 1;
	DeterministicRule.RandomSeed = 202601;
	DeterministicRule.RandomTownDaysWithoutEvents = 4;
	Config->MonthRules.Add(DeterministicRule);

	const TArray<FUDSC_CalendarDate> RunA = Config->BuildMonthSchedule(2026, 1);
	const TArray<FUDSC_CalendarDate> RunB = Config->BuildMonthSchedule(2026, 1);

	TestEqual(TEXT("Run A count equals Run B count"), RunA.Num(), RunB.Num());
	TestEqual(TEXT("Generated 4 random town days"), RunA.Num(), 4);
	for (int32 i = 0; i < RunA.Num(); ++i)
	{
		TestEqual(*FString::Printf(TEXT("Day at index %d is reproducible"), i), RunA[i].Day, RunB[i].Day);
		TestEqual(*FString::Printf(TEXT("Sequence index %d is reproducible"), i), RunA[i].MonthSequenceIndex, RunB[i].MonthSequenceIndex);
		TestFalse(TEXT("Default random days are not fixed events"), RunA[i].bFixedEvent);
		if (i > 0)
		{
			TestTrue(TEXT("Schedule is strictly sorted"), RunA[i - 1].Day < RunA[i].Day);
		}
	}

	// 2. Fixed Events & Pre/Post Random Days & Month End Truncation (bEndMonthAfterEvent)
	Config->MonthRules.Empty();

	FUDSC_MonthCalendarRule JanuaryEventRule;
	JanuaryEventRule.Year = 2026;
	JanuaryEventRule.Month = 1;
	JanuaryEventRule.RandomSeed = 202601;

	// Festival on Day 18 (1 pre-event day, 1 post-event day)
	FUDSC_CalendarEventRule Festival18;
	Festival18.Day = 18;
	Festival18.EventId = FName(TEXT("Festival.January18"));
	Festival18.RandomTownDaysBefore = 1;
	Festival18.RandomTownDaysAfter = 1;
	JanuaryEventRule.FixedEvents.Add(Festival18);

	// Event on Day 27 (2 pre-event days, ends month after event)
	FUDSC_CalendarEventRule Event27;
	Event27.Day = 27;
	Event27.EventId = FName(TEXT("Event.January27"));
	Event27.RandomTownDaysBefore = 2;
	Event27.bEndMonthAfterEvent = true;
	JanuaryEventRule.FixedEvents.Add(Event27);

	Config->MonthRules.Add(JanuaryEventRule);

	const TArray<FUDSC_CalendarDate> Schedule = Config->BuildMonthSchedule(2026, 1);

	// Expected: 1 pre + 1 event18 + 1 post + 2 pre-27 + 1 event27 = 6 dates
	TestEqual(TEXT("January schedule has exactly 6 dates"), Schedule.Num(), 6);
	if (Schedule.Num() != 6) return false;

	bool bFoundFestival18 = false;
	bool bFoundEvent27 = false;

	for (int32 Index = 0; Index < Schedule.Num(); ++Index)
	{
		TestEqual(TEXT("MonthSequenceIndex matches array index"), Schedule[Index].MonthSequenceIndex, Index);
		TestTrue(TEXT("Day is within 1..31"), Schedule[Index].Day >= 1 && Schedule[Index].Day <= 31);

		if (Index > 0)
		{
			TestTrue(TEXT("Schedule dates are strictly ascending"), Schedule[Index - 1].Day < Schedule[Index].Day);
		}

		if (Schedule[Index].Day == 18)
		{
			bFoundFestival18 = true;
			TestTrue(TEXT("Day 18 is fixed event"), Schedule[Index].bFixedEvent);
			TestEqual(TEXT("Day 18 EventId matches"), Schedule[Index].EventId, FName(TEXT("Festival.January18")));
		}
		else if (Schedule[Index].Day == 27)
		{
			bFoundEvent27 = true;
			TestTrue(TEXT("Day 27 is fixed event"), Schedule[Index].bFixedEvent);
			TestEqual(TEXT("Day 27 EventId matches"), Schedule[Index].EventId, FName(TEXT("Event.January27")));
		}
	}

	TestTrue(TEXT("Found Festival on Jan 18"), bFoundFestival18);
	TestTrue(TEXT("Found Event on Jan 27"), bFoundEvent27);

	// Verify truncation: Event 27 is bEndMonthAfterEvent, so it MUST be the final date in schedule
	TestEqual(TEXT("bEndMonthAfterEvent causes Day 27 to be the final date in the schedule"), Schedule.Last().Day, 27);

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 4: Custom Date Sequence Scheduling (Explicit sequence, monthly slice, clean campaign end)
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_CalendarCustomDateSequenceTest,
	"UDSController.Calendar.CustomDateSequenceScheduling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_CalendarCustomDateSequenceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_CalendarConfigAsset* Config = NewObject<UUDSC_CalendarConfigAsset>(GetTransientPackage());
	TestNotNull(TEXT("CalendarConfig asset created"), Config);
	if (!Config) return false;

	Config->CalendarMode = EUDSC_CalendarMode::CustomDateSequence;

	Config->CustomSequence = {
		FUDSC_CalendarDate{ 2026, 1, 10, 0, FName(TEXT("Chapter1_Start")), true },
		FUDSC_CalendarDate{ 2026, 1, 25, 1, FName(TEXT("Chapter1_Boss")), true },
		FUDSC_CalendarDate{ 2026, 2, 5,  0, FName(TEXT("Chapter2_Start")), true },
		FUDSC_CalendarDate{ 2026, 3, 1,  0, FName(TEXT("Epilogue")), true }
	};

	// 1. BuildMonthSchedule slices correctly by month
	const TArray<FUDSC_CalendarDate> JanDates = Config->BuildMonthSchedule(2026, 1);
	TestEqual(TEXT("January has 2 dates in custom sequence"), JanDates.Num(), 2);
	if (JanDates.Num() == 2)
	{
		TestEqual(TEXT("First date is Jan 10"), JanDates[0].Day, 10);
		TestEqual(TEXT("Second date is Jan 25"), JanDates[1].Day, 25);
	}

	const TArray<FUDSC_CalendarDate> FebDates = Config->BuildMonthSchedule(2026, 2);
	TestEqual(TEXT("February has 1 date in custom sequence"), FebDates.Num(), 1);
	if (FebDates.Num() == 1)
	{
		TestEqual(TEXT("Feb date is Feb 5"), FebDates[0].Day, 5);
	}

	const TArray<FUDSC_CalendarDate> AprDates = Config->BuildMonthSchedule(2026, 4);
	TestEqual(TEXT("April has 0 dates in custom sequence"), AprDates.Num(), 0);

	// 2. Sequential Progression (GetNextDate)
	FUDSC_CalendarDate Current = Config->CustomSequence[0];
	FUDSC_CalendarDate Next;

	// Jan 10 -> Jan 25
	TestTrue(TEXT("Advances from Jan 10"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Next date is Jan 25"), Next.Day, 25);
	TestEqual(TEXT("Next event is Chapter1_Boss"), Next.EventId, FName(TEXT("Chapter1_Boss")));

	// Jan 25 -> Feb 5 (cross-month transition)
	Current = Next;
	TestTrue(TEXT("Advances from Jan 25"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Next month is February"), Next.Month, 2);
	TestEqual(TEXT("Next date is Feb 5"), Next.Day, 5);

	// Feb 5 -> Mar 1
	Current = Next;
	TestTrue(TEXT("Advances from Feb 5"), Config->GetNextDate(Current, Next));
	TestEqual(TEXT("Next month is March"), Next.Month, 3);
	TestEqual(TEXT("Next date is Mar 1"), Next.Day, 1);

	// Mar 1 (end of sequence) -> rolls over cleanly to Year + 1 onto CustomSequence[0]
	Current = Next;
	const bool bHasNext = Config->GetNextDate(Current, Next);
	TestTrue(TEXT("End of custom sequence rolls over to next year"), bHasNext);
	TestEqual(TEXT("Rollover year is 2027"), Next.Year, 2027);
	TestEqual(TEXT("Rollover month matches CustomSequence[0]"), Next.Month, 1);
	TestEqual(TEXT("Rollover day matches CustomSequence[0]"), Next.Day, 10);
	TestEqual(TEXT("Rollover event matches CustomSequence[0]"), Next.EventId, FName(TEXT("Chapter1_Start")));

	return true;
}

// ------------------------------------------------------------------------------------------------
// Test 5: Regressions for [MAJ-24] (Bounds, Multi-Year CustomSequence, StableSort) & [MIN-16]
// ------------------------------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_CalendarRegressionsTest,
	"UDSController.Calendar.RegressionsMaj24AndMin16",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_CalendarRegressionsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_CalendarConfigAsset* Config = NewObject<UUDSC_CalendarConfigAsset>(GetTransientPackage());
	TestNotNull(TEXT("CalendarConfig asset created"), Config);
	if (!Config) return false;

	// 1. Invalid year/month returns empty schedule across modes
	for (const EUDSC_CalendarMode Mode : { EUDSC_CalendarMode::ContinuousGregorian, EUDSC_CalendarMode::FixedDaysPerMonth, EUDSC_CalendarMode::SparseEventDriven, EUDSC_CalendarMode::CustomDateSequence })
	{
		Config->CalendarMode = Mode;
		TestEqual(TEXT("Year 0 produces empty schedule"), Config->BuildMonthSchedule(0, 1).Num(), 0);
		TestEqual(TEXT("Negative year produces empty schedule"), Config->BuildMonthSchedule(-5, 6).Num(), 0);
		TestEqual(TEXT("Month 0 produces empty schedule"), Config->BuildMonthSchedule(2026, 0).Num(), 0);
		TestEqual(TEXT("Month 13 produces empty schedule"), Config->BuildMonthSchedule(2026, 13).Num(), 0);
	}

	// 2. Multi-year CustomDateSequence does not compress years or skip years on rollover
	Config->CalendarMode = EUDSC_CalendarMode::CustomDateSequence;
	Config->CustomSequence = {
		FUDSC_CalendarDate{ 2026, 1, 10, 0, FName(TEXT("Year1_Jan")), true },
		FUDSC_CalendarDate{ 2027, 1, 20, 0, FName(TEXT("Year2_Jan")), true }
	};
	const TArray<FUDSC_CalendarDate> Proj2028 = Config->BuildMonthSchedule(2028, 1);
	TestEqual(TEXT("Projected 2028-01 has exactly 1 date (no multi-year compression)"), Proj2028.Num(), 1);
	if (Proj2028.Num() == 1) TestEqual(TEXT("Projected 2028-01 matches Year1_Jan"), Proj2028[0].EventId, FName(TEXT("Year1_Jan")));

	const TArray<FUDSC_CalendarDate> Proj2029 = Config->BuildMonthSchedule(2029, 1);
	TestEqual(TEXT("Projected 2029-01 has exactly 1 date"), Proj2029.Num(), 1);
	if (Proj2029.Num() == 1) TestEqual(TEXT("Projected 2029-01 matches Year2_Jan"), Proj2029[0].EventId, FName(TEXT("Year2_Jan")));

	FUDSC_CalendarDate Next;
	TestTrue(TEXT("2026-01-10 advances to 2027-01-20"), Config->GetNextDate(Config->CustomSequence[0], Next));
	TestEqual(TEXT("Year is 2027"), Next.Year, 2027);
	TestEqual(TEXT("Day is 20"), Next.Day, 20);
	TestEqual(TEXT("MonthSequenceIndex is month-local 0"), Next.MonthSequenceIndex, 0);

	TestTrue(TEXT("2027-01-20 wraps to 2028-01-10"), Config->GetNextDate(Next, Next));
	TestEqual(TEXT("Wrapped Year is 2028"), Next.Year, 2028);
	TestEqual(TEXT("Wrapped Day is 10"), Next.Day, 10);

	// 3. Cross-year sequence (Dec -> Jan) wraps to next Dec without skipping a whole year
	Config->CustomSequence = {
		FUDSC_CalendarDate{ 2026, 12, 20, 0, FName(TEXT("WinterSolstice")), true },
		FUDSC_CalendarDate{ 2027, 1, 10, 0, FName(TEXT("NewYearMarket")), true }
	};
	TestTrue(TEXT("2027-01-10 wraps to 2027-12-20 without skipping a year"), Config->GetNextDate(Config->CustomSequence[1], Next));
	TestEqual(TEXT("Rollover year is 2027 (not 2028)"), Next.Year, 2027);
	TestEqual(TEXT("Rollover month is 12"), Next.Month, 12);
	TestEqual(TEXT("Rollover day is 20"), Next.Day, 20);

	// 4. Same-day fixed event collision preserves first authored event via StableSort
	Config->CalendarMode = EUDSC_CalendarMode::SparseEventDriven;
	Config->MonthRules.Empty();
	FUDSC_MonthCalendarRule CollisionRule;
	CollisionRule.Year = 2026;
	CollisionRule.Month = 2;
	CollisionRule.RandomTownDaysWithoutEvents = 0;
	FUDSC_CalendarEventRule EvA; EvA.Day = 15; EvA.EventId = FName(TEXT("FirstAuthored"));
	FUDSC_CalendarEventRule EvB; EvB.Day = 15; EvB.EventId = FName(TEXT("SecondCollision"));
	CollisionRule.FixedEvents = { EvA, EvB };
	Config->MonthRules.Add(CollisionRule);

	const TArray<FUDSC_CalendarDate> CollisionSched = Config->BuildMonthSchedule(2026, 2);
	TestEqual(TEXT("Same-day collision yields 1 deterministic event"), CollisionSched.Num(), 1);
	if (CollisionSched.Num() == 1) TestEqual(TEXT("First authored event wins deterministically"), CollisionSched[0].EventId, FName(TEXT("FirstAuthored")));

	// 5. [MIN-16] FUDSC_CalendarDate::operator< consistent with operator==
	const FUDSC_CalendarDate DateA{ 2026, 5, 10, 0, FName(TEXT("Alpha")), false };
	const FUDSC_CalendarDate DateB{ 2026, 5, 10, 0, FName(TEXT("Alpha")), true };
	const FUDSC_CalendarDate DateC{ 2026, 5, 10, 0, FName(TEXT("Beta")), true };
	TestTrue(TEXT("operator< distinguishes bFixedEvent"), DateA < DateB);
	TestFalse(TEXT("operator< antisymmetry on bFixedEvent"), DateB < DateA);
	TestTrue(TEXT("operator< distinguishes EventId"), DateB < DateC);
	TestFalse(TEXT("operator< antisymmetry on EventId"), DateC < DateB);
	TestFalse(TEXT("Equal dates are not less"), DateC < DateC);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
