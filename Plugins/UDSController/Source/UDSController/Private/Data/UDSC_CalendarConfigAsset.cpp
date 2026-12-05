// Copyright @Cooker Dev

#include "Data/UDSC_CalendarConfigAsset.h"
#include "UDSController.h"
#include "Math/RandomStream.h"

namespace
{
	constexpr int32 GMinCalendarYear = 1;
	constexpr int32 GMaxCalendarYear = 9999;

	bool IsValidYearMonth(int32 Year, int32 Month)
	{
		return Year >= GMinCalendarYear && Year <= GMaxCalendarYear && Month >= 1 && Month <= 12;
	}

	int64 MakeChronologicalKey(int32 Year, int32 Month, int32 Day)
	{
		return static_cast<int64>(Year) * 10000LL + static_cast<int64>(Month) * 100LL + static_cast<int64>(Day);
	}

	bool ComputeCustomSequenceCycleInfo(
		const TArray<FUDSC_CalendarDate>& CustomSequence,
		int32& OutMinYear,
		int32& OutMaxYear,
		int32& OutCycleYears)
	{
		bool bFoundValid = false;
		OutMinYear = GMaxCalendarYear;
		OutMaxYear = GMinCalendarYear;
		FUDSC_CalendarDate FirstValid;
		FUDSC_CalendarDate LastValid;

		for (const FUDSC_CalendarDate& Entry : CustomSequence)
		{
			if (!Entry.IsValid()) continue;
			if (!bFoundValid)
			{
				FirstValid = Entry;
				bFoundValid = true;
			}
			LastValid = Entry;
			OutMinYear = FMath::Min(OutMinYear, Entry.Year);
			OutMaxYear = FMath::Max(OutMaxYear, Entry.Year);
		}

		if (!bFoundValid) return false;

		const int32 RawSpan = OutMaxYear - OutMinYear;
		const bool bNeedsExtraYear = (FirstValid.Month < LastValid.Month)
			|| (FirstValid.Month == LastValid.Month && FirstValid.Day <= LastValid.Day);
		OutCycleYears = FMath::Max(1, RawSpan + (bNeedsExtraYear ? 1 : 0));
		return true;
	}

	void AddCalendarDate(
		TArray<FUDSC_CalendarDate>& Schedule,
		TSet<int32>& UsedDays,
		int32 Year,
		int32 Month,
		int32 Day,
		FName EventId,
		bool bFixedEvent,
		int32 RawRequestedDay = -1)
	{
		if (UsedDays.Contains(Day))
		{
			if (bFixedEvent)
			{
				UE_LOG(
					LogUDSController,
					Warning,
					TEXT("BuildMonthScheduleForRule: Fixed event '%s' on %04d-%02d-%02d (raw day %d) collided with an already scheduled day and was skipped."),
					*EventId.ToString(),
					Year,
					Month,
					Day,
					RawRequestedDay > 0 ? RawRequestedDay : Day);
			}
			return;
		}

		FUDSC_CalendarDate Date;
		Date.Year = Year;
		Date.Month = Month;
		Date.Day = Day;
		Date.EventId = EventId;
		Date.bFixedEvent = bFixedEvent;

		UsedDays.Add(Day);
		Schedule.Add(Date);
	}

	void AddRandomDates(
		TArray<FUDSC_CalendarDate>& Schedule,
		TSet<int32>& UsedDays,
		FRandomStream& RandomStream,
		int32 Year,
		int32 Month,
		int32 StartDay,
		int32 EndDay,
		int32 Count)
	{
		if (Count <= 0 || EndDay < StartDay) return;

		TArray<int32> Candidates;
		for (int32 Day = StartDay; Day <= EndDay; ++Day)
		{
			if (!UsedDays.Contains(Day)) Candidates.Add(Day);
		}

		for (int32 PickIndex = 0; PickIndex < Count && Candidates.Num() > 0; ++PickIndex)
		{
			const int32 CandidateIndex = RandomStream.RandRange(0, Candidates.Num() - 1);
			const int32 Day = Candidates[CandidateIndex];
			Candidates.RemoveAtSwap(CandidateIndex, 1, EAllowShrinking::No);
			AddCalendarDate(Schedule, UsedDays, Year, Month, Day, NAME_None, false);
		}
	}

	void SortSchedule(TArray<FUDSC_CalendarDate>& Schedule)
	{
		Schedule.StableSort([](const FUDSC_CalendarDate& A, const FUDSC_CalendarDate& B)
		{
			if (A.Day != B.Day) return A.Day < B.Day;
			return A.EventId.Compare(B.EventId) < 0;
		});

		for (int32 Index = 0; Index < Schedule.Num(); ++Index)
		{
			Schedule[Index].MonthSequenceIndex = Index;
		}
	}
}

bool UUDSC_CalendarConfigAsset::IsLeapYear(int32 Year)
{
	return (Year % 4 == 0 && Year % 100 != 0) || (Year % 400 == 0);
}

int32 UUDSC_CalendarConfigAsset::GetDaysInMonth(int32 Year, int32 Month) const
{
	const int32 ClampedYear = FMath::Clamp(Year, GMinCalendarYear, GMaxCalendarYear);
	const int32 ClampedMonth = FMath::Clamp(Month, 1, 12);
	if (ClampedMonth == 2) return IsLeapYear(ClampedYear) ? 29 : 28;
	if (ClampedMonth == 4 || ClampedMonth == 6 || ClampedMonth == 9 || ClampedMonth == 11) return 30;
	return 31;
}

const FUDSC_MonthCalendarRule* UUDSC_CalendarConfigAsset::FindMonthRule(int32 Year, int32 Month) const
{
	if (!IsValidYearMonth(Year, Month)) return nullptr;

	const FUDSC_MonthCalendarRule* WildcardRule = nullptr;
	for (const FUDSC_MonthCalendarRule& Rule : MonthRules)
	{
		if (Rule.Month != Month) continue;
		if (Rule.Year == Year) return &Rule;
		if (Rule.Year == 0 && !WildcardRule) WildcardRule = &Rule;
	}
	return WildcardRule;
}

TArray<FUDSC_CalendarDate> UUDSC_CalendarConfigAsset::BuildMonthSchedule(int32 Year, int32 Month) const
{
	TArray<FUDSC_CalendarDate> Schedule;
	if (!IsValidYearMonth(Year, Month)) return Schedule;

	switch (CalendarMode)
	{
	case EUDSC_CalendarMode::ContinuousGregorian:
	{
		const int32 DaysCount = GetDaysInMonth(Year, Month);
		Schedule.Reserve(DaysCount);
		for (int32 Day = 1; Day <= DaysCount; ++Day)
		{
			FUDSC_CalendarDate Date;
			Date.Year = Year;
			Date.Month = Month;
			Date.Day = Day;
			Date.MonthSequenceIndex = Day - 1;
			Date.EventId = NAME_None;
			Date.bFixedEvent = false;
			Schedule.Add(Date);
		}
		break;
	}

	case EUDSC_CalendarMode::FixedDaysPerMonth:
	{
		const int32 DaysCount = FMath::Clamp(FixedDaysCount > 0 ? FixedDaysCount : 28, 1, 31);
		Schedule.Reserve(DaysCount);
		for (int32 Day = 1; Day <= DaysCount; ++Day)
		{
			FUDSC_CalendarDate Date;
			Date.Year = Year;
			Date.Month = Month;
			Date.Day = Day;
			Date.MonthSequenceIndex = Day - 1;
			Date.EventId = NAME_None;
			Date.bFixedEvent = false;
			Schedule.Add(Date);
		}
		break;
	}

	case EUDSC_CalendarMode::SparseEventDriven:
	{
		const FUDSC_MonthCalendarRule* Rule = FindMonthRule(Year, Month);
		Schedule = BuildMonthScheduleForRule(Year, Month, Rule, DefaultRandomDaysWithoutEvents);
		break;
	}

	case EUDSC_CalendarMode::CustomDateSequence:
	{
		int32 MinYear = 0;
		int32 MaxYear = 0;
		int32 CycleYears = 1;
		if (!ComputeCustomSequenceCycleInfo(CustomSequence, MinYear, MaxYear, CycleYears)) break;

		for (const FUDSC_CalendarDate& Date : CustomSequence)
		{
			if (!Date.IsValid() || Date.Month != Month) continue;
			if (Year < Date.Year) continue;
			if (((Year - Date.Year) % CycleYears) != 0) continue;

			FUDSC_CalendarDate Projected = Date;
			Projected.Year = Year;
			Schedule.Add(Projected);
		}

		for (int32 Index = 0; Index < Schedule.Num(); ++Index)
		{
			Schedule[Index].MonthSequenceIndex = Index;
		}
		break;
	}
	}

	return Schedule;
}

bool UUDSC_CalendarConfigAsset::GetNextDate(const FUDSC_CalendarDate& CurrentDate, FUDSC_CalendarDate& OutNextDate) const
{
	if (!IsValidYearMonth(CurrentDate.Year, CurrentDate.Month) || CurrentDate.Day < 1 || CurrentDate.Day > 31) return false;

	if (CalendarMode == EUDSC_CalendarMode::CustomDateSequence)
	{
		int32 MinYear = 0;
		int32 MaxYear = 0;
		int32 CycleYears = 1;
		if (!ComputeCustomSequenceCycleInfo(CustomSequence, MinYear, MaxYear, CycleYears)) return false;

		TArray<FUDSC_CalendarDate> ValidSequence;
		ValidSequence.Reserve(CustomSequence.Num());
		for (const FUDSC_CalendarDate& Entry : CustomSequence)
		{
			if (Entry.IsValid()) ValidSequence.Add(Entry);
		}
		if (ValidSequence.IsEmpty()) return false;

		auto ResolveMonthSequenceIndex = [this](FUDSC_CalendarDate& InOutDate)
		{
			const TArray<FUDSC_CalendarDate> MonthSched = BuildMonthSchedule(InOutDate.Year, InOutDate.Month);
			int32 MatchedMonthIdx = MonthSched.IndexOfByPredicate([&InOutDate](const FUDSC_CalendarDate& Entry)
			{
				return Entry.Day == InOutDate.Day
					&& (InOutDate.EventId.IsNone() || Entry.EventId == InOutDate.EventId);
			});
			if (MatchedMonthIdx == INDEX_NONE)
			{
				MatchedMonthIdx = MonthSched.IndexOfByPredicate([&InOutDate](const FUDSC_CalendarDate& Entry)
				{
					return Entry.Day == InOutDate.Day;
				});
			}
			InOutDate.MonthSequenceIndex = (MatchedMonthIdx != INDEX_NONE) ? MatchedMonthIdx : 0;
		};

		// 1. Exact sequence entry match across cycle k >= 0 (prefer EventId match if specified)
		int32 FoundIdx = INDEX_NONE;
		int32 FoundCycle = 0;
		for (int32 Pass = 0; Pass < 2 && FoundIdx == INDEX_NONE; ++Pass)
		{
			const bool bRequireEventMatch = (Pass == 0 && !CurrentDate.EventId.IsNone());
			if (Pass == 0 && CurrentDate.EventId.IsNone()) continue;

			for (int32 Idx = 0; Idx < ValidSequence.Num(); ++Idx)
			{
				const FUDSC_CalendarDate& Entry = ValidSequence[Idx];
				if (Entry.Month != CurrentDate.Month || Entry.Day != CurrentDate.Day) continue;
				if (CurrentDate.Year < Entry.Year) continue;
				const int32 YearDiff = CurrentDate.Year - Entry.Year;
				if ((YearDiff % CycleYears) != 0) continue;
				if (bRequireEventMatch && Entry.EventId != CurrentDate.EventId) continue;

				FoundIdx = Idx;
				FoundCycle = YearDiff / CycleYears;
				break;
			}
		}

		if (FoundIdx != INDEX_NONE)
		{
			if (ValidSequence.IsValidIndex(FoundIdx + 1))
			{
				OutNextDate = ValidSequence[FoundIdx + 1];
				OutNextDate.Year += FoundCycle * CycleYears;
			}
			else
			{
				OutNextDate = ValidSequence[0];
				OutNextDate.Year += (FoundCycle + 1) * CycleYears;
			}

			if (OutNextDate.Year > GMaxCalendarYear) return false;
			ResolveMonthSequenceIndex(OutNextDate);
			return true;
		}

		// 2. Out-of-sequence date fallback: find earliest chronological projected date strictly after CurrentDate
		const int64 CurrentKey = MakeChronologicalKey(CurrentDate.Year, CurrentDate.Month, CurrentDate.Day);
		const int32 ApproxCycle = (CurrentDate.Year >= MinYear) ? ((CurrentDate.Year - MinYear) / CycleYears) : 0;
		const int32 StartCycle = FMath::Max(0, ApproxCycle - 1);
		const int32 EndCycle = ApproxCycle + 2;

		bool bFoundNext = false;
		int64 BestKey = TNumericLimits<int64>::Max();
		FUDSC_CalendarDate BestCandidate;

		for (int32 Cycle = StartCycle; Cycle <= EndCycle; ++Cycle)
		{
			for (const FUDSC_CalendarDate& Entry : ValidSequence)
			{
				const int32 ProjectedYear = Entry.Year + Cycle * CycleYears;
				if (ProjectedYear < GMinCalendarYear || ProjectedYear > GMaxCalendarYear) continue;

				const int64 CandidateKey = MakeChronologicalKey(ProjectedYear, Entry.Month, Entry.Day);
				if (CandidateKey > CurrentKey && CandidateKey < BestKey)
				{
					BestKey = CandidateKey;
					BestCandidate = Entry;
					BestCandidate.Year = ProjectedYear;
					bFoundNext = true;
				}
			}
		}

		if (!bFoundNext) return false;
		OutNextDate = BestCandidate;
		ResolveMonthSequenceIndex(OutNextDate);
		return true;
	}

	TArray<FUDSC_CalendarDate> Schedule = BuildMonthSchedule(CurrentDate.Year, CurrentDate.Month);
	int32 CurrentIndex = CurrentDate.MonthSequenceIndex;
	if (!Schedule.IsValidIndex(CurrentIndex) || Schedule[CurrentIndex].Day != CurrentDate.Day)
	{
		CurrentIndex = Schedule.IndexOfByPredicate([&CurrentDate](const FUDSC_CalendarDate& Date)
		{
			return Date.Year == CurrentDate.Year
				&& Date.Month == CurrentDate.Month
				&& Date.Day == CurrentDate.Day;
		});
	}

	if (CurrentIndex != INDEX_NONE)
	{
		if (Schedule.IsValidIndex(CurrentIndex + 1))
		{
			OutNextDate = Schedule[CurrentIndex + 1];
			return true;
		}
	}
	else
	{
		for (const FUDSC_CalendarDate& Entry : Schedule)
		{
			if (Entry.Day > CurrentDate.Day)
			{
				OutNextDate = Entry;
				return true;
			}
		}
	}

	int32 NextYear = CurrentDate.Year;
	int32 NextMonth = CurrentDate.Month + 1;
	if (NextMonth > 12)
	{
		NextMonth = 1;
		++NextYear;
	}

	for (int32 MonthOffset = 0; MonthOffset < 12; ++MonthOffset)
	{
		if (NextYear > GMaxCalendarYear) return false;

		Schedule = BuildMonthSchedule(NextYear, NextMonth);
		if (Schedule.Num() > 0)
		{
			OutNextDate = Schedule[0];
			return true;
		}

		++NextMonth;
		if (NextMonth > 12)
		{
			NextMonth = 1;
			++NextYear;
		}
	}

	return false;
}

TArray<FUDSC_CalendarDate> UUDSC_CalendarConfigAsset::BuildMonthScheduleForRule(
	int32 Year,
	int32 Month,
	const FUDSC_MonthCalendarRule* Rule,
	int32 DefaultRandomDays)
{
	TArray<FUDSC_CalendarDate> Schedule;
	if (!IsValidYearMonth(Year, Month)) return Schedule;

	TSet<int32> UsedDays;
	const int32 ClampedMonth = FMath::Clamp(Month, 1, 12);
	int32 DaysInMonth = 31;
	if (ClampedMonth == 2) DaysInMonth = IsLeapYear(Year) ? 29 : 28;
	else if (ClampedMonth == 4 || ClampedMonth == 6 || ClampedMonth == 9 || ClampedMonth == 11) DaysInMonth = 30;

	const int32 Seed = (Rule && Rule->RandomSeed != 0) ? Rule->RandomSeed : (Year * 100 + ClampedMonth);
	FRandomStream RandomStream(Seed);

	if (!Rule || Rule->FixedEvents.Num() <= 0)
	{
		const int32 RandomCount = Rule ? Rule->RandomTownDaysWithoutEvents : DefaultRandomDays;
		AddRandomDates(Schedule, UsedDays, RandomStream, Year, ClampedMonth, 1, DaysInMonth, RandomCount);
		SortSchedule(Schedule);
		if (Schedule.Num() <= 0)
		{
			AddCalendarDate(Schedule, UsedDays, Year, ClampedMonth, 1, NAME_None, false);
			SortSchedule(Schedule);
		}
		return Schedule;
	}

	TArray<FUDSC_CalendarEventRule> SortedRules = Rule->FixedEvents;
	SortedRules.StableSort([](const FUDSC_CalendarEventRule& A, const FUDSC_CalendarEventRule& B)
	{
		return A.Day < B.Day;
	});

	int32 CurrentPreInsertStart = 1;
	bool bMonthTerminated = false;
	for (int32 RuleIndex = 0; RuleIndex < SortedRules.Num(); ++RuleIndex)
	{
		const FUDSC_CalendarEventRule& EventRule = SortedRules[RuleIndex];
		const int32 EventDay = FMath::Clamp(EventRule.Day, 1, DaysInMonth);

		const int32 PreInsertStart = CurrentPreInsertStart;
		const int32 PreInsertEnd = EventDay - 1;
		if (PreInsertEnd >= PreInsertStart)
		{
			AddRandomDates(
				Schedule, UsedDays, RandomStream, Year, ClampedMonth,
				PreInsertStart, PreInsertEnd, EventRule.RandomTownDaysBefore);
		}

		AddCalendarDate(Schedule, UsedDays, Year, ClampedMonth, EventDay, EventRule.EventId, true, EventRule.Day);

		if (EventRule.bEndMonthAfterEvent)
		{
			bMonthTerminated = true;
			break;
		}

		int32 NextPreInsertStart = DaysInMonth + 1;
		int32 PostInsertEnd = DaysInMonth;

		if (RuleIndex + 1 < SortedRules.Num())
		{
			const int32 NextEventDay = FMath::Clamp(SortedRules[RuleIndex + 1].Day, 1, DaysInMonth);
			const int32 TotalGap = NextEventDay - EventDay - 1;
			if (TotalGap > 0)
			{
				PostInsertEnd = EventDay + TotalGap / 2;
				NextPreInsertStart = PostInsertEnd + 1;
			}
			else
			{
				PostInsertEnd = EventDay;
				NextPreInsertStart = NextEventDay;
			}
		}

		const int32 PostInsertStart = EventDay + 1;
		if (PostInsertEnd >= PostInsertStart)
		{
			AddRandomDates(
				Schedule, UsedDays, RandomStream, Year, ClampedMonth,
				PostInsertStart, PostInsertEnd, EventRule.RandomTownDaysAfter);
		}

		CurrentPreInsertStart = NextPreInsertStart;
	}

	if (!bMonthTerminated && Rule->AdditionalRandomTownDays > 0)
	{
		AddRandomDates(Schedule, UsedDays, RandomStream, Year, ClampedMonth, 1, DaysInMonth, Rule->AdditionalRandomTownDays);
	}

	SortSchedule(Schedule);
	return Schedule;
}
