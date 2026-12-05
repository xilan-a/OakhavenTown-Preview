// Copyright @Cooker Dev

#include "Solvers/UDSC_WeatherProbabilityEngine.h"
#include "Settings/UDSC_DeveloperSettings.h"
#include "Dom/JsonObject.h"
#include "Engine/DataTable.h"
#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeRWLock.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	struct FCachedJsonClimateEntry
	{
		FDateTime FileTimestamp = FDateTime::MinValue();
		TSharedPtr<const FUDSC_ParsedClimateData> ParsedData;
	};

	FRWLock GJsonClimateCacheLock;
	TMap<FString, FCachedJsonClimateEntry> GJsonClimateCache;

	float SanitizePositiveWeight(float RawWeight)
	{
		return (FMath::IsFinite(RawWeight) && RawWeight > 0.0f) ? RawWeight : 0.0f;
	}

	FVector2D SanitizeClimateRange(const FVector2D& RawRange, const FVector2D& DefaultRange)
	{
		const double MinVal = FMath::IsFinite(RawRange.X) ? RawRange.X : DefaultRange.X;
		const double MaxVal = FMath::IsFinite(RawRange.Y) ? RawRange.Y : DefaultRange.Y;
		return FVector2D(FMath::Min(MinVal, MaxVal), FMath::Max(MinVal, MaxVal));
	}

	bool TryGetFiniteFloatField(const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, float DefaultValue, float& OutValue)
	{
		OutValue = DefaultValue;
		if (!Obj.IsValid() || !Obj->HasField(FieldName)) return true;

		double RawDouble = 0.0;
		if (!Obj->TryGetNumberField(FieldName, RawDouble) || !FMath::IsFinite(RawDouble)) return false;
		OutValue = static_cast<float>(RawDouble);
		return true;
	}

	bool TryGetIntFieldStrict(const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, int32& OutValue)
	{
		if (!Obj.IsValid()) return false;
		double RawDouble = 0.0;
		if (!Obj->TryGetNumberField(FieldName, RawDouble) || !FMath::IsFinite(RawDouble)) return false;
		const double Rounded = FMath::RoundToDouble(RawDouble);
		if (!FMath::IsNearlyEqual(RawDouble, Rounded, 1e-6)) return false;
		OutValue = static_cast<int32>(Rounded);
		return true;
	}

	bool TryParseGranularityString(const FString& Str, EUDSC_WeatherGranularity& OutGranularity)
	{
		if (Str.Equals(TEXT("Daily"), ESearchCase::IgnoreCase))
		{
			OutGranularity = EUDSC_WeatherGranularity::Daily;
			return true;
		}
		if (Str.Equals(TEXT("Period"), ESearchCase::IgnoreCase))
		{
			OutGranularity = EUDSC_WeatherGranularity::Period;
			return true;
		}
		if (Str.Equals(TEXT("Hourly"), ESearchCase::IgnoreCase))
		{
			OutGranularity = EUDSC_WeatherGranularity::Hourly;
			return true;
		}
		return false;
	}

	EUDSC_WeatherGranularity InferDaySlotGranularity(
		const FUDSC_CompiledClimateDayEntry& DayEntry,
		TOptional<EUDSC_WeatherGranularity> ExplicitHint)
	{
		if (ExplicitHint.IsSet()) return *ExplicitHint;
		if (DayEntry.Slots.Num() == 1 && DayEntry.Slots[0].SlotIndex == 0) return EUDSC_WeatherGranularity::Daily;

		if (DayEntry.Slots.Num() == 4)
		{
			int32 MaxSlotIndex = -1;
			for (const FUDSC_CompiledClimateSlot& Slot : DayEntry.Slots)
			{
				MaxSlotIndex = FMath::Max(MaxSlotIndex, Slot.SlotIndex);
			}
			if (MaxSlotIndex == 3) return EUDSC_WeatherGranularity::Period;
		}

		return EUDSC_WeatherGranularity::Hourly;
	}

	bool ResolveDayEntrySlotWeights(
		const FUDSC_CompiledClimateDayEntry& DayEntry,
		int32 WeightCount,
		int32 SlotIndex,
		TOptional<EUDSC_WeatherGranularity> SourceGranularityHint,
		TOptional<EUDSC_WeatherGranularity> RequestedGranularity,
		TArray<float>& OutWeights,
		FVector2D& OutTempRange,
		FVector2D& OutHumidityRange)
	{
		OutWeights.Reset();
		if (DayEntry.Slots.IsEmpty() || WeightCount <= 0) return false;

		DayEntry.GetTemperatureAndHumidityExtremes(OutTempRange, OutHumidityRange);
		const EUDSC_WeatherGranularity SourceGranularity = InferDaySlotGranularity(DayEntry, SourceGranularityHint);

		auto CopyNormalizedSlot = [WeightCount, &OutWeights, &OutTempRange, &OutHumidityRange, &DayEntry](const FUDSC_CompiledClimateSlot& Slot) -> bool
		{
			OutWeights.SetNumZeroed(WeightCount);
			float Sum = 0.0f;
			for (int32 Idx = 0; Idx < WeightCount && Idx < Slot.NormalizedWeights.Num(); ++Idx)
			{
				const float W = SanitizePositiveWeight(Slot.NormalizedWeights[Idx]);
				OutWeights[Idx] = W;
				Sum += W;
			}
			if (Sum <= KINDA_SMALL_NUMBER)
			{
				OutWeights.Reset();
				return false;
			}
			for (float& W : OutWeights) W /= Sum;
			OutTempRange = SanitizeClimateRange(Slot.TemperatureRangeCelsius, DayEntry.TemperatureRangeCelsius);
			OutHumidityRange = SanitizeClimateRange(Slot.HumidityRangePercent, DayEntry.HumidityRangePercent);
			return true;
		};

		// Full-day summary or Daily granularity always aggregates the whole day rather than midnight slot 0.
		if (SlotIndex < 0 || (RequestedGranularity.IsSet() && *RequestedGranularity == EUDSC_WeatherGranularity::Daily))
		{
			if (DayEntry.Slots.Num() == 1) return CopyNormalizedSlot(DayEntry.Slots[0]);
			return DayEntry.ComputeDayAverageWeights(WeightCount, OutWeights);
		}

		// Period granularity (0..3)
		if (RequestedGranularity.IsSet() && *RequestedGranularity == EUDSC_WeatherGranularity::Period)
		{
			if (SlotIndex >= 0 && SlotIndex <= 3)
			{
				if (SourceGranularity == EUDSC_WeatherGranularity::Hourly)
				{
					const int32 MinHour = SlotIndex * 6;
					const int32 MaxHour = MinHour + 5;
					if (DayEntry.ComputeSlotRangeAverage(MinHour, MaxHour, WeightCount, OutWeights, OutTempRange, OutHumidityRange)) return true;
				}
				else if (SourceGranularity == EUDSC_WeatherGranularity::Period)
				{
					if (const FUDSC_CompiledClimateSlot* Slot = DayEntry.FindSlot(SlotIndex))
					{
						if (CopyNormalizedSlot(*Slot)) return true;
					}
				}
				else
				{
					if (const FUDSC_CompiledClimateSlot* Slot = DayEntry.FindSlot(0))
					{
						if (CopyNormalizedSlot(*Slot)) return true;
					}
				}
			}
			return DayEntry.ComputeDayAverageWeights(WeightCount, OutWeights);
		}

		// Hourly (or unspecified requested granularity)
		if (SourceGranularity == EUDSC_WeatherGranularity::Period && SlotIndex >= 0 && SlotIndex < 24)
		{
			const int32 MappedPeriod = RequestedGranularity.IsSet()
				? FMath::Clamp(SlotIndex / 6, 0, 3)
				: (SlotIndex < 4 ? SlotIndex : FMath::Clamp(SlotIndex / 6, 0, 3));
			if (const FUDSC_CompiledClimateSlot* Slot = DayEntry.FindSlot(MappedPeriod))
			{
				if (CopyNormalizedSlot(*Slot)) return true;
			}
		}
		else if (SourceGranularity == EUDSC_WeatherGranularity::Daily && SlotIndex >= 0 && SlotIndex < 24)
		{
			if (const FUDSC_CompiledClimateSlot* Slot = DayEntry.FindSlot(0))
			{
				if (CopyNormalizedSlot(*Slot)) return true;
			}
		}
		else if (const FUDSC_CompiledClimateSlot* Slot = DayEntry.FindSlot(SlotIndex))
		{
			if (CopyNormalizedSlot(*Slot)) return true;
		}

		return DayEntry.ComputeDayAverageWeights(WeightCount, OutWeights);
	}

	const FUDSC_CompiledClimateDayEntry* FindCompiledDayEntry(
		const TArray<FUDSC_CompiledClimateDayEntry>& Entries,
		int32 Month,
		int32 Day)
	{
		if (Entries.IsEmpty()) return nullptr;

		// Strict Gregorian calendar day validation (rejects Feb 30, Apr 31, etc.)
		const int32 DirectDayIndex = UUDSC_WeatherProbabilityEngine::GetCalendarDayIndex(Month, Day);
		if (DirectDayIndex == INDEX_NONE) return nullptr;

		// 1. O(1) direct probe for standard Gregorian 366-day layout
		if (DirectDayIndex > 0 && DirectDayIndex <= Entries.Num())
		{
			if (Entries[DirectDayIndex - 1].Month == Month && Entries[DirectDayIndex - 1].Day == Day) return &Entries[DirectDayIndex - 1];
		}

		// 2. Exact linear scan (supports sparse/subset Gregorian datasets)
		if (const FUDSC_CompiledClimateDayEntry* Exact = Entries.FindByPredicate([Month, Day](const FUDSC_CompiledClimateDayEntry& Entry)
		{
			return Entry.Month == Month && Entry.Day == Day;
		}))
		{
			return Exact;
		}

		// 3. Feb 29 -> Feb 28 fallback for 365-day baked datasets
		if (Month == 2 && Day == 29)
		{
			return Entries.FindByPredicate([](const FUDSC_CompiledClimateDayEntry& Entry)
			{
				return Entry.Month == 2 && Entry.Day == 28;
			});
		}

		return nullptr;
	}

	void ComputeWeatherFamilyClimateOutput(
		const UUDSC_ClimateProfileAsset* Profile,
		const FUDSC_ResolvedClimateSlotData& SlotData,
		FName ChosenWeatherPresetId,
		int32 SeedSalt,
		int32 Year,
		int32 Month,
		int32 Day,
		int32 SlotIndex,
		float& OutTemperatureCelsius,
		float& OutHumidityPercent)
	{
		const FVector2D SafeTempRange = SanitizeClimateRange(SlotData.TemperatureRangeCelsius, FVector2D(10.0f, 22.0f));
		const FVector2D SafeHumRange = SanitizeClimateRange(SlotData.HumidityRangePercent, FVector2D(50.0f, 75.0f));

		const uint32 ValSeed = UUDSC_WeatherProbabilityEngine::BuildRollSeed(SeedSalt, Year, Month, Day, SlotIndex, 982451653);
		FRandomStream ValStream(static_cast<int32>(ValSeed));
		const float TempAlpha = ValStream.FRand();
		const float HumAlpha = ValStream.FRand();

		float BaseTemp = FMath::Lerp(static_cast<float>(SafeTempRange.X), static_cast<float>(SafeTempRange.Y), TempAlpha);
		float BaseHumidity = FMath::Lerp(static_cast<float>(SafeHumRange.X), static_cast<float>(SafeHumRange.Y), HumAlpha);

		const EUDSC_WeatherFamily FinalFamily = Profile ? Profile->FindFamily(ChosenWeatherPresetId) : EUDSC_WeatherFamily::Clear;
		if (FinalFamily == EUDSC_WeatherFamily::Rain || FinalFamily == EUDSC_WeatherFamily::Storm)
		{
			BaseHumidity = FMath::Clamp(FMath::Max(BaseHumidity, FMath::Lerp(static_cast<float>(SafeHumRange.Y), 95.0f, 0.5f)), 0.0f, 100.0f);
			BaseTemp = FMath::Lerp(static_cast<float>(SafeTempRange.X), BaseTemp, 0.6f);
		}
		else if (FinalFamily == EUDSC_WeatherFamily::Snow)
		{
			BaseHumidity = FMath::Clamp(FMath::Max(BaseHumidity, 70.0f), 0.0f, 100.0f);
			BaseTemp = FMath::Min(BaseTemp, 0.5f);
		}
		else if (FinalFamily == EUDSC_WeatherFamily::Clear)
		{
			BaseHumidity = FMath::Clamp(FMath::Min(BaseHumidity, static_cast<float>(SafeHumRange.X + (SafeHumRange.Y - SafeHumRange.X) * 0.5)), 0.0f, 100.0f);
		}
		else
		{
			BaseHumidity = FMath::Clamp(BaseHumidity, 0.0f, 100.0f);
		}

		OutTemperatureCelsius = BaseTemp;
		OutHumidityPercent = BaseHumidity;
	}

	bool ParseJSON_SchemaV2_Internal(
		const TSharedPtr<FJsonObject>& RootObject,
		TArray<FName>& OutWeatherIds,
		TArray<FUDSC_CompiledClimateDayEntry>& OutCompiledDays,
		int32& OutSampleYears,
		EUDSC_WeatherGranularity& OutGranularity,
		bool& bOutHasExplicitGranularity,
		FString& OutErrorMessage)
	{
		OutWeatherIds.Reset();
		OutCompiledDays.Reset();
		OutSampleYears = 15;
		OutGranularity = EUDSC_WeatherGranularity::Hourly;
		bOutHasExplicitGranularity = false;
		OutErrorMessage.Reset();

		if (!RootObject.IsValid())
		{
			OutErrorMessage = TEXT("Invalid JSON root object.");
			return false;
		}

		int32 SchemaVersion = 0;
		if (!TryGetIntFieldStrict(RootObject, TEXT("schema_version"), SchemaVersion) || SchemaVersion != 2)
		{
			OutErrorMessage = TEXT("Unsupported schema_version. Expected schema_version 2.");
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* WeatherIdValues = nullptr;
		if (!RootObject->TryGetArrayField(TEXT("weather_ids"), WeatherIdValues) || !WeatherIdValues || WeatherIdValues->IsEmpty())
		{
			OutErrorMessage = TEXT("Missing or empty 'weather_ids' array.");
			return false;
		}

		OutWeatherIds.Reserve(WeatherIdValues->Num());
		for (int32 IdIdx = 0; IdIdx < WeatherIdValues->Num(); ++IdIdx)
		{
			const TSharedPtr<FJsonValue>& Val = (*WeatherIdValues)[IdIdx];
			FString IdStr;
			if (!Val.IsValid() || !Val->TryGetString(IdStr) || IdStr.TrimStartAndEnd().IsEmpty())
			{
				OutErrorMessage = FString::Printf(TEXT("Invalid or empty weather ID at index %d."), IdIdx);
				return false;
			}
			OutWeatherIds.Add(FName(*IdStr));
		}

		if (RootObject->HasField(TEXT("sample_years")))
		{
			int32 ParsedSampleYears = 0;
			if (!TryGetIntFieldStrict(RootObject, TEXT("sample_years"), ParsedSampleYears) || ParsedSampleYears < 0)
			{
				OutErrorMessage = TEXT("Invalid 'sample_years' field.");
				return false;
			}
			OutSampleYears = ParsedSampleYears;
		}

		FString GranularityStr;
		if (RootObject->TryGetStringField(TEXT("granularity"), GranularityStr) && !GranularityStr.IsEmpty())
		{
			if (TryParseGranularityString(GranularityStr, OutGranularity))
			{
				bOutHasExplicitGranularity = true;
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* EntriesArray = nullptr;
		if (!RootObject->TryGetArrayField(TEXT("entries"), EntriesArray) || !EntriesArray || EntriesArray->IsEmpty())
		{
			OutErrorMessage = TEXT("Missing or empty 'entries' array.");
			return false;
		}

		OutCompiledDays.Reserve(EntriesArray->Num());
		for (int32 EntryIdx = 0; EntryIdx < EntriesArray->Num(); ++EntryIdx)
		{
			const TSharedPtr<FJsonValue>& EntryVal = (*EntriesArray)[EntryIdx];
			const TSharedPtr<FJsonObject>* EntryObjPtr = nullptr;
			if (!EntryVal.IsValid() || !EntryVal->TryGetObject(EntryObjPtr) || !EntryObjPtr || !EntryObjPtr->IsValid())
			{
				OutErrorMessage = FString::Printf(TEXT("Entry %d is not a valid JSON object."), EntryIdx);
				return false;
			}
			const TSharedPtr<FJsonObject>& EntryObj = *EntryObjPtr;

			int32 Month = 0;
			int32 Day = 0;
			if (!TryGetIntFieldStrict(EntryObj, TEXT("m"), Month) || Month < 1 || Month > 12)
			{
				OutErrorMessage = FString::Printf(TEXT("Entry %d has invalid Month 'm'."), EntryIdx);
				return false;
			}
			if (!TryGetIntFieldStrict(EntryObj, TEXT("d"), Day) || Day < 1 || Day > 31)
			{
				OutErrorMessage = FString::Printf(TEXT("Entry %d has invalid Day 'd'."), EntryIdx);
				return false;
			}

			int32 DaySampleYears = OutSampleYears;
			if (EntryObj->HasField(TEXT("sample_years")))
			{
				if (!TryGetIntFieldStrict(EntryObj, TEXT("sample_years"), DaySampleYears) || DaySampleYears < 0)
				{
					OutErrorMessage = FString::Printf(TEXT("Entry %d has invalid 'sample_years'."), EntryIdx);
					return false;
				}
			}

			float TempMin = 10.0f;
			float TempMax = 22.0f;
			float HumMin = 50.0f;
			float HumMax = 75.0f;
			if (!TryGetFiniteFloatField(EntryObj, TEXT("temp_min"), 10.0f, TempMin)
				|| !TryGetFiniteFloatField(EntryObj, TEXT("temp_max"), 22.0f, TempMax)
				|| !TryGetFiniteFloatField(EntryObj, TEXT("humidity_min"), 50.0f, HumMin)
				|| !TryGetFiniteFloatField(EntryObj, TEXT("humidity_max"), 75.0f, HumMax))
			{
				OutErrorMessage = FString::Printf(TEXT("Entry %d has invalid non-finite climate range."), EntryIdx);
				return false;
			}

			FUDSC_CompiledClimateDayEntry DayEntry;
			DayEntry.Month = Month;
			DayEntry.Day = Day;
			DayEntry.SampleYears = DaySampleYears;
			DayEntry.TemperatureRangeCelsius = FVector2D(FMath::Min(TempMin, TempMax), FMath::Max(TempMin, TempMax));
			DayEntry.HumidityRangePercent = FVector2D(FMath::Clamp(FMath::Min(HumMin, HumMax), 0.0f, 100.0f), FMath::Clamp(FMath::Max(HumMin, HumMax), 0.0f, 100.0f));

			const TArray<TSharedPtr<FJsonValue>>* SlotsArray = nullptr;
			if (!EntryObj->TryGetArrayField(TEXT("slots"), SlotsArray) || !SlotsArray || SlotsArray->IsEmpty())
			{
				OutErrorMessage = FString::Printf(TEXT("Entry %d is missing or has empty 'slots' array."), EntryIdx);
				return false;
			}

			DayEntry.Slots.Reserve(SlotsArray->Num());
			for (int32 SlotIdx = 0; SlotIdx < SlotsArray->Num(); ++SlotIdx)
			{
				const TSharedPtr<FJsonValue>& SlotVal = (*SlotsArray)[SlotIdx];
				const TArray<TSharedPtr<FJsonValue>>* SlotWeights = nullptr;
				if (!SlotVal.IsValid() || !SlotVal->TryGetArray(SlotWeights) || !SlotWeights)
				{
					OutErrorMessage = FString::Printf(TEXT("Entry %d slot %d is not a valid weight array."), EntryIdx, SlotIdx);
					return false;
				}

				if (SlotWeights->Num() != OutWeatherIds.Num())
				{
					OutErrorMessage = FString::Printf(TEXT("Slot weight count %d does not match weather ID count %d"), SlotWeights->Num(), OutWeatherIds.Num());
					return false;
				}

				FUDSC_CompiledClimateSlot Slot;
				Slot.SlotIndex = SlotIdx;
				Slot.TemperatureRangeCelsius = DayEntry.TemperatureRangeCelsius;
				Slot.HumidityRangePercent = DayEntry.HumidityRangePercent;

				float TotalSlotWeight = 0.0f;
				Slot.NormalizedWeights.Reserve(SlotWeights->Num());
				for (int32 WeightIdx = 0; WeightIdx < SlotWeights->Num(); ++WeightIdx)
				{
					const TSharedPtr<FJsonValue>& WVal = (*SlotWeights)[WeightIdx];
					double RawDouble = 0.0;
					if (!WVal.IsValid() || !WVal->TryGetNumber(RawDouble) || !FMath::IsFinite(RawDouble))
					{
						OutErrorMessage = FString::Printf(TEXT("Entry %d slot %d weight %d is not a finite number."), EntryIdx, SlotIdx, WeightIdx);
						return false;
					}
					const float W = SanitizePositiveWeight(static_cast<float>(RawDouble));
					Slot.NormalizedWeights.Add(W);
					TotalSlotWeight += W;
				}

				if (TotalSlotWeight > KINDA_SMALL_NUMBER)
				{
					for (float& W : Slot.NormalizedWeights) W /= TotalSlotWeight;
				}
				else if (!Slot.NormalizedWeights.IsEmpty())
				{
					const float EqualW = 1.0f / static_cast<float>(Slot.NormalizedWeights.Num());
					for (float& W : Slot.NormalizedWeights) W = EqualW;
				}

				DayEntry.Slots.Add(MoveTemp(Slot));
			}

			OutCompiledDays.Add(MoveTemp(DayEntry));
		}

		if (!bOutHasExplicitGranularity && !OutCompiledDays.IsEmpty())
		{
			OutGranularity = InferDaySlotGranularity(OutCompiledDays[0], TOptional<EUDSC_WeatherGranularity>());
		}

		return !OutCompiledDays.IsEmpty();
	}

	bool ParseJSON_LegacyV1_Internal(
		const TSharedPtr<FJsonObject>& RootObject,
		TArray<FName>& OutWeatherIds,
		TArray<FUDSC_CompiledClimateDayEntry>& OutCompiledDays,
		int32& OutSampleYears,
		EUDSC_WeatherGranularity& OutGranularity,
		bool& bOutHasExplicitGranularity,
		FString& OutErrorMessage)
	{
		OutWeatherIds.Reset();
		OutCompiledDays.Reset();
		OutSampleYears = 30;
		OutGranularity = EUDSC_WeatherGranularity::Hourly;
		bOutHasExplicitGranularity = false;
		OutErrorMessage.Reset();

		if (!RootObject.IsValid())
		{
			OutErrorMessage = TEXT("Legacy v1: Invalid JSON root object.");
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* WeatherIdValues = nullptr;
		if (!RootObject->TryGetArrayField(TEXT("weather_ids"), WeatherIdValues) || !WeatherIdValues || WeatherIdValues->IsEmpty())
		{
			OutErrorMessage = TEXT("Legacy v1: Missing or empty 'weather_ids' array.");
			return false;
		}

		OutWeatherIds.Reserve(WeatherIdValues->Num());
		for (int32 IdIdx = 0; IdIdx < WeatherIdValues->Num(); ++IdIdx)
		{
			const TSharedPtr<FJsonValue>& Val = (*WeatherIdValues)[IdIdx];
			FString IdStr;
			if (!Val.IsValid() || !Val->TryGetString(IdStr) || IdStr.TrimStartAndEnd().IsEmpty())
			{
				OutErrorMessage = FString::Printf(TEXT("Legacy v1: Invalid or empty weather ID at index %d."), IdIdx);
				return false;
			}
			OutWeatherIds.Add(FName(*IdStr));
		}

		int32 SampleYears = 30;
		const TArray<TSharedPtr<FJsonValue>>* SourceYears = nullptr;
		if (RootObject->TryGetArrayField(TEXT("source_years"), SourceYears) && SourceYears && SourceYears->Num() >= 2)
		{
			double StartYear = 0.0;
			double EndYear = 0.0;
			if ((*SourceYears)[0].IsValid() && (*SourceYears)[1].IsValid()
				&& (*SourceYears)[0]->TryGetNumber(StartYear) && (*SourceYears)[1]->TryGetNumber(EndYear)
				&& FMath::IsFinite(StartYear) && FMath::IsFinite(EndYear) && EndYear >= StartYear)
			{
				SampleYears = FMath::Max(1, FMath::RoundToInt(EndYear - StartYear + 1.0));
			}
		}
		OutSampleYears = SampleYears;

		const TArray<TSharedPtr<FJsonValue>>* DaysArray = nullptr;
		if (!RootObject->TryGetArrayField(TEXT("days"), DaysArray) || !DaysArray || DaysArray->IsEmpty())
		{
			OutErrorMessage = TEXT("Legacy v1: Missing or empty 'days' array.");
			return false;
		}

		bool bUsedHours = false;
		bool bUsedPeriods = false;
		OutCompiledDays.Reserve(DaysArray->Num());
		for (int32 DayIdx = 0; DayIdx < DaysArray->Num(); ++DayIdx)
		{
			const TSharedPtr<FJsonValue>& DayVal = (*DaysArray)[DayIdx];
			const TSharedPtr<FJsonObject>* DayObjPtr = nullptr;
			if (!DayVal.IsValid() || !DayVal->TryGetObject(DayObjPtr) || !DayObjPtr || !DayObjPtr->IsValid())
			{
				OutErrorMessage = FString::Printf(TEXT("Legacy v1: Day entry %d is not a valid JSON object."), DayIdx);
				return false;
			}
			const TSharedPtr<FJsonObject>& DayObj = *DayObjPtr;

			int32 Month = 0;
			int32 Day = 0;
			if (!TryGetIntFieldStrict(DayObj, TEXT("m"), Month) || Month < 1 || Month > 12)
			{
				OutErrorMessage = FString::Printf(TEXT("Legacy v1: Day entry %d has invalid Month 'm'."), DayIdx);
				return false;
			}
			if (!TryGetIntFieldStrict(DayObj, TEXT("d"), Day) || UUDSC_WeatherProbabilityEngine::GetCalendarDayIndex(Month, Day) == INDEX_NONE)
			{
				OutErrorMessage = FString::Printf(TEXT("Legacy v1: Day entry %d has invalid Day 'd'."), DayIdx);
				return false;
			}

			int32 DaySampleYears = SampleYears;
			if (DayObj->HasField(TEXT("sample_years")))
			{
				if (!TryGetIntFieldStrict(DayObj, TEXT("sample_years"), DaySampleYears) || DaySampleYears < 0)
				{
					OutErrorMessage = FString::Printf(TEXT("Legacy v1: Day entry %d has invalid 'sample_years'."), DayIdx);
					return false;
				}
			}

			FUDSC_CompiledClimateDayEntry DayEntry;
			DayEntry.Month = Month;
			DayEntry.Day = Day;
			DayEntry.SampleYears = DaySampleYears;

			// Default seasonal temperature and humidity for Paris data
			if (DayEntry.Month == 12 || DayEntry.Month <= 2)
			{
				DayEntry.TemperatureRangeCelsius = FVector2D(1.0f, 7.0f);
				DayEntry.HumidityRangePercent = FVector2D(75.0f, 92.0f);
			}
			else if (DayEntry.Month >= 3 && DayEntry.Month <= 5)
			{
				DayEntry.TemperatureRangeCelsius = FVector2D(8.0f, 18.0f);
				DayEntry.HumidityRangePercent = FVector2D(55.0f, 75.0f);
			}
			else if (DayEntry.Month >= 6 && DayEntry.Month <= 8)
			{
				DayEntry.TemperatureRangeCelsius = FVector2D(16.0f, 28.0f);
				DayEntry.HumidityRangePercent = FVector2D(45.0f, 65.0f);
			}
			else
			{
				DayEntry.TemperatureRangeCelsius = FVector2D(9.0f, 19.0f);
				DayEntry.HumidityRangePercent = FVector2D(65.0f, 85.0f);
			}

			// Read slots: prefer 'hours' (24 slots), fallback to 'periods' (4 slots)
			const TArray<TSharedPtr<FJsonValue>>* SlotsArray = nullptr;
			if (DayObj->TryGetArrayField(TEXT("hours"), SlotsArray) && SlotsArray && !SlotsArray->IsEmpty())
			{
				bUsedHours = true;
			}
			else if (DayObj->TryGetArrayField(TEXT("periods"), SlotsArray) && SlotsArray && !SlotsArray->IsEmpty())
			{
				bUsedPeriods = true;
			}
			else
			{
				OutErrorMessage = FString::Printf(TEXT("Legacy v1: Day entry %d has neither non-empty 'hours' nor 'periods'."), DayIdx);
				return false;
			}

			DayEntry.Slots.Reserve(SlotsArray->Num());
			for (int32 SlotIdx = 0; SlotIdx < SlotsArray->Num(); ++SlotIdx)
			{
				const TSharedPtr<FJsonValue>& SlotVal = (*SlotsArray)[SlotIdx];
				const TArray<TSharedPtr<FJsonValue>>* WeightValues = nullptr;
				if (!SlotVal.IsValid() || !SlotVal->TryGetArray(WeightValues) || !WeightValues)
				{
					OutErrorMessage = FString::Printf(TEXT("Legacy v1: Day %d slot %d is not a valid weight array."), DayIdx, SlotIdx);
					return false;
				}
				if (WeightValues->Num() != OutWeatherIds.Num())
				{
					OutErrorMessage = FString::Printf(TEXT("Legacy v1: Day %d slot %d weight count %d does not match weather ID count %d."),
						DayIdx, SlotIdx, WeightValues->Num(), OutWeatherIds.Num());
					return false;
				}

				FUDSC_CompiledClimateSlot Slot;
				Slot.SlotIndex = SlotIdx;
				Slot.TemperatureRangeCelsius = DayEntry.TemperatureRangeCelsius;
				Slot.HumidityRangePercent = DayEntry.HumidityRangePercent;

				float TotalWeight = 0.0f;
				Slot.NormalizedWeights.Reserve(WeightValues->Num());
				for (int32 WeightIdx = 0; WeightIdx < WeightValues->Num(); ++WeightIdx)
				{
					const TSharedPtr<FJsonValue>& WVal = (*WeightValues)[WeightIdx];
					double RawDouble = 0.0;
					if (!WVal.IsValid() || !WVal->TryGetNumber(RawDouble) || !FMath::IsFinite(RawDouble))
					{
						OutErrorMessage = FString::Printf(TEXT("Legacy v1: Day %d slot %d weight %d is not a finite number."), DayIdx, SlotIdx, WeightIdx);
						return false;
					}
					const float W = SanitizePositiveWeight(static_cast<float>(RawDouble));
					Slot.NormalizedWeights.Add(W);
					TotalWeight += W;
				}

				if (TotalWeight > KINDA_SMALL_NUMBER)
				{
					for (float& W : Slot.NormalizedWeights) W /= TotalWeight;
				}
				else if (!Slot.NormalizedWeights.IsEmpty())
				{
					const float EqualW = 1.0f / static_cast<float>(Slot.NormalizedWeights.Num());
					for (float& W : Slot.NormalizedWeights) W = EqualW;
				}

				DayEntry.Slots.Add(MoveTemp(Slot));
			}

			OutCompiledDays.Add(MoveTemp(DayEntry));
		}

		OutGranularity = (!bUsedHours && bUsedPeriods) ? EUDSC_WeatherGranularity::Period : EUDSC_WeatherGranularity::Hourly;
		bOutHasExplicitGranularity = (bUsedHours || bUsedPeriods);
		return !OutCompiledDays.IsEmpty();
	}
}

int32 UUDSC_WeatherProbabilityEngine::BuildDateSeedSalt(const FUDSC_CalendarDate& Date, int32 BaseSeedSalt)
{
	const int32 DateCode = Date.Year * 10000 + Date.Month * 100 + Date.Day;
	if (BaseSeedSalt == 0) return DateCode;
	return static_cast<int32>(HashCombine(GetTypeHash(BaseSeedSalt), GetTypeHash(DateCode)));
}

uint32 UUDSC_WeatherProbabilityEngine::BuildRollSeed(
	int32 SeedSalt,
	int32 Year,
	int32 Month,
	int32 Day,
	int32 SlotIndex,
	int32 StreamSalt)
{
	uint32 Seed = GetTypeHash(SeedSalt);
	Seed = HashCombine(Seed, GetTypeHash(Year));
	Seed = HashCombine(Seed, GetTypeHash(Month));
	Seed = HashCombine(Seed, GetTypeHash(Day));
	Seed = HashCombine(Seed, GetTypeHash(SlotIndex));
	Seed = HashCombine(Seed, GetTypeHash(StreamSalt));
	return Seed;
}

int32 UUDSC_WeatherProbabilityEngine::GetSlotIndexForTimeOfDay(
	float TimeOfDay,
	EUDSC_WeatherGranularity Granularity)
{
	if (Granularity == EUDSC_WeatherGranularity::Daily) return 0;

	const float SafeTime = FMath::IsFinite(TimeOfDay) ? FMath::Max(0.0f, TimeOfDay) : 0.0f;
	const int32 Hour = FMath::Max(0, FMath::FloorToInt(SafeTime / 100.0f)) % 24;
	if (Granularity == EUDSC_WeatherGranularity::Hourly) return Hour;

	// Period: 4 slots per day (0: Dawn 00-05, 1: Morning 06-11, 2: Afternoon 12-17, 3: Night 18-23)
	return FMath::Clamp(Hour / 6, 0, 3);
}

int32 UUDSC_WeatherProbabilityEngine::GetCalendarDayIndex(int32 Month, int32 Day)
{
	static const int32 MonthOffsets[] = { 0, 0, 31, 60, 91, 121, 152, 182, 213, 244, 274, 305, 335 };
	if (Month < 1 || Month > 12 || Day < 1) return INDEX_NONE;

	const int32 DaysInMonth = FDateTime::DaysInMonth(2024, Month); // Leap year 2024 covers 366 days
	if (Day > DaysInMonth) return INDEX_NONE;

	return MonthOffsets[Month] + Day;
}

int32 UUDSC_WeatherProbabilityEngine::ClampDayForClimateLookup(int32 Month, int32 Day)
{
	if (Month < 1 || Month > 12 || Day < 1 || Day > 31) return 0;
	return FMath::Min(Day, FDateTime::DaysInMonth(2024, Month));
}

bool UUDSC_WeatherProbabilityEngine::ResolveModeA_DataTable(
	const UDataTable* DataTable,
	int32 Month,
	int32 Day,
	int32 TimeSlot,
	TMap<FName, float>& OutWeights,
	FVector2D& OutTemperatureRange,
	FVector2D& OutHumidityRange)
{
	OutWeights.Empty();
	OutTemperatureRange = FVector2D(10.0f, 22.0f);
	OutHumidityRange = FVector2D(50.0f, 75.0f);

	if (GetCalendarDayIndex(Month, Day) == INDEX_NONE) return false;
	if (!IsValid(DataTable)) return false;
	const UScriptStruct* RowStruct = DataTable->GetRowStruct();
	if (!RowStruct || !RowStruct->IsChildOf(FUDSC_ClimateProbabilityRow::StaticStruct())) return false;
	if (DataTable->GetRowMap().IsEmpty()) return false;

	const FUDSC_ClimateProbabilityRow* BestRow = nullptr;
	int32 BestScore = 0;

	// Hierarchical search: (M, D, S) > (M, D, -1) > (M, 0, S) > (M, 0, -1) > (0, 0, S) > (0, 0, -1)
	for (const auto& Pair : DataTable->GetRowMap())
	{
		const FUDSC_ClimateProbabilityRow* Row = reinterpret_cast<const FUDSC_ClimateProbabilityRow*>(Pair.Value);
		if (!Row) continue;

		int32 Score = 0;
		if (TimeSlot >= 0 && Row->Month == Month && Row->Day == Day && Row->TimeSlot == TimeSlot)
		{
			Score = 6; // Tier 1: Exact Slot Match
		}
		else if (Row->Month == Month && Row->Day == Day && Row->TimeSlot == -1)
		{
			Score = 5; // Tier 2: Day Wildcard Match
		}
		else if (TimeSlot >= 0 && Row->Month == Month && Row->Day == 0 && Row->TimeSlot == TimeSlot)
		{
			Score = 4; // Tier 3: Month + Slot Match
		}
		else if (Row->Month == Month && Row->Day == 0 && Row->TimeSlot == -1)
		{
			Score = 3; // Tier 4: Month Wildcard Match
		}
		else if (TimeSlot >= 0 && Row->Month == 0 && Row->Day == 0 && Row->TimeSlot == TimeSlot)
		{
			Score = 2; // Tier 5: Global + Slot Match
		}
		else if (Row->Month == 0 && Row->Day == 0 && Row->TimeSlot == -1)
		{
			Score = 1; // Tier 6: Global Default Match
		}

		if (Score > BestScore)
		{
			BestScore = Score;
			BestRow = Row;
			if (Score == 6) break;
		}
	}

	if (!BestRow) return false;

	OutWeights = BestRow->WeatherWeights;
	OutTemperatureRange = SanitizeClimateRange(BestRow->TemperatureRangeCelsius, FVector2D(10.0f, 22.0f));
	OutHumidityRange = SanitizeClimateRange(BestRow->HumidityRangePercent, FVector2D(50.0f, 75.0f));
	return true;
}

bool UUDSC_WeatherProbabilityEngine::ResolveFromDataTable(
	const UDataTable* DataTable,
	const TArray<FUDSC_WeatherPaletteEntry>& Palette,
	int32 Month,
	int32 Day,
	int32 SlotIndex,
	FUDSC_ResolvedClimateSlotData& OutSlotData)
{
	if (!IsValid(DataTable) || Palette.IsEmpty()) return false;

	TMap<FName, float> RawWeights;
	FVector2D TempRange;
	FVector2D HumRange;
	if (!ResolveModeA_DataTable(DataTable, Month, Day, SlotIndex, RawWeights, TempRange, HumRange)) return false;

	OutSlotData.Month = Month;
	OutSlotData.Day = Day;
	OutSlotData.SlotIndex = SlotIndex;
	OutSlotData.TemperatureRangeCelsius = TempRange;
	OutSlotData.HumidityRangePercent = HumRange;
	OutSlotData.WeatherIds.Reset();
	OutSlotData.BaseWeights.Reset();

	float TotalWeight = 0.0f;
	OutSlotData.WeatherIds.Reserve(Palette.Num());
	OutSlotData.BaseWeights.Reserve(Palette.Num());

	for (const FUDSC_WeatherPaletteEntry& Entry : Palette)
	{
		OutSlotData.WeatherIds.Add(Entry.WeatherPresetId);
		const float* FoundWeight = RawWeights.Find(Entry.WeatherPresetId);
		const float Weight = FoundWeight ? SanitizePositiveWeight(*FoundWeight) : 0.0f;
		OutSlotData.BaseWeights.Add(Weight);
		TotalWeight += Weight;
	}

	if (TotalWeight > KINDA_SMALL_NUMBER)
	{
		for (float& W : OutSlotData.BaseWeights) W /= TotalWeight;
	}
	else if (!OutSlotData.BaseWeights.IsEmpty())
	{
		const float EqualWeight = 1.0f / static_cast<float>(OutSlotData.BaseWeights.Num());
		for (float& W : OutSlotData.BaseWeights) W = EqualWeight;
	}

	return OutSlotData.IsValid();
}

bool UUDSC_WeatherProbabilityEngine::ParseJSON_SchemaV2(
	const FString& JsonContent,
	TArray<FName>& OutWeatherIds,
	TArray<FUDSC_CompiledClimateDayEntry>& OutCompiledDays,
	FString& OutErrorMessage)
{
	OutWeatherIds.Reset();
	OutCompiledDays.Reset();
	OutErrorMessage.Reset();

	TSharedPtr<FJsonObject> RootObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonContent);
	if (!FJsonSerializer::Deserialize(Reader, RootObject) || !RootObject.IsValid())
	{
		OutErrorMessage = TEXT("Failed to parse JSON content.");
		return false;
	}

	int32 SampleYears = 15;
	EUDSC_WeatherGranularity Granularity = EUDSC_WeatherGranularity::Hourly;
	bool bHasExplicitGranularity = false;
	return ParseJSON_SchemaV2_Internal(
		RootObject,
		OutWeatherIds,
		OutCompiledDays,
		SampleYears,
		Granularity,
		bHasExplicitGranularity,
		OutErrorMessage);
}

bool UUDSC_WeatherProbabilityEngine::ParseJSON_LegacyV1(
	const FString& JsonContent,
	TArray<FName>& OutWeatherIds,
	TArray<FUDSC_CompiledClimateDayEntry>& OutCompiledDays,
	FString& OutErrorMessage)
{
	OutWeatherIds.Reset();
	OutCompiledDays.Reset();
	OutErrorMessage.Reset();

	TSharedPtr<FJsonObject> RootObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonContent);
	if (!FJsonSerializer::Deserialize(Reader, RootObject) || !RootObject.IsValid())
	{
		OutErrorMessage = TEXT("Failed to parse Legacy v1 JSON content.");
		return false;
	}

	int32 SampleYears = 30;
	EUDSC_WeatherGranularity Granularity = EUDSC_WeatherGranularity::Hourly;
	bool bHasExplicitGranularity = false;
	return ParseJSON_LegacyV1_Internal(
		RootObject,
		OutWeatherIds,
		OutCompiledDays,
		SampleYears,
		Granularity,
		bHasExplicitGranularity,
		OutErrorMessage);
}

bool UUDSC_WeatherProbabilityEngine::ParseJsonClimateData(
	const FString& JsonContent,
	FUDSC_ParsedClimateData& OutData,
	FString& OutErrorMessage)
{
	OutData = FUDSC_ParsedClimateData();
	OutErrorMessage.Reset();

	TSharedPtr<FJsonObject> RootObject;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonContent);
	if (!FJsonSerializer::Deserialize(Reader, RootObject) || !RootObject.IsValid())
	{
		OutErrorMessage = TEXT("Failed to deserialize JSON content.");
		return false;
	}

	if (RootObject->HasField(TEXT("schema_version")))
	{
		int32 SchemaVersion = 0;
		if (!TryGetIntFieldStrict(RootObject, TEXT("schema_version"), SchemaVersion))
		{
			OutErrorMessage = TEXT("Invalid non-integer 'schema_version' field.");
			return false;
		}

		if (SchemaVersion == 2)
		{
			OutData.SchemaVersion = 2;
			RootObject->TryGetStringField(TEXT("region_name"), OutData.RegionName);
			return ParseJSON_SchemaV2_Internal(
				RootObject,
				OutData.WeatherIds,
				OutData.DayEntries,
				OutData.SampleYears,
				OutData.SourceGranularity,
				OutData.bHasExplicitGranularity,
				OutErrorMessage);
		}
		if (SchemaVersion == 1)
		{
			OutData.SchemaVersion = 1;
			RootObject->TryGetStringField(TEXT("location"), OutData.RegionName);
			return ParseJSON_LegacyV1_Internal(
				RootObject,
				OutData.WeatherIds,
				OutData.DayEntries,
				OutData.SampleYears,
				OutData.SourceGranularity,
				OutData.bHasExplicitGranularity,
				OutErrorMessage);
		}

		OutErrorMessage = FString::Printf(TEXT("Unsupported schema_version %d. Expected 1 or 2."), SchemaVersion);
		return false;
	}

	OutData.SchemaVersion = 1;
	RootObject->TryGetStringField(TEXT("location"), OutData.RegionName);
	return ParseJSON_LegacyV1_Internal(
		RootObject,
		OutData.WeatherIds,
		OutData.DayEntries,
		OutData.SampleYears,
		OutData.SourceGranularity,
		OutData.bHasExplicitGranularity,
		OutErrorMessage);
}

bool UUDSC_WeatherProbabilityEngine::LoadJsonClimateFileShared(
	const FString& RelativeOrAbsolutePath,
	TSharedPtr<const FUDSC_ParsedClimateData>& OutSharedData,
	FString& OutErrorMessage)
{
	OutSharedData.Reset();
	OutErrorMessage.Reset();

	if (RelativeOrAbsolutePath.IsEmpty())
	{
		OutErrorMessage = TEXT("Empty JSON climate path.");
		return false;
	}

	FString ResolvedPath = RelativeOrAbsolutePath;
	if (FPaths::IsRelative(ResolvedPath))
	{
		ResolvedPath = FPaths::Combine(FPaths::ProjectContentDir(), RelativeOrAbsolutePath);
	}
	ResolvedPath = FPaths::ConvertRelativePathToFull(ResolvedPath);
	FString CacheKey = ResolvedPath;
	FPaths::NormalizeFilename(CacheKey);

	// Note: In packaged Pak/IoStore builds, GetTimeStamp() may return FDateTime::MinValue().
	// Allow caching for MinValue() too because packaged files are immutable at runtime.
	const FDateTime DiskTimestamp = IFileManager::Get().GetTimeStamp(*ResolvedPath);
	{
		FRWScopeLock ReadLock(GJsonClimateCacheLock, SLT_ReadOnly);
		if (const FCachedJsonClimateEntry* Cached = GJsonClimateCache.Find(CacheKey))
		{
			if (Cached->ParsedData.IsValid() && Cached->FileTimestamp == DiskTimestamp)
			{
				OutSharedData = Cached->ParsedData;
				return true;
			}
		}
	}

	FString JsonContent;
	if (!FFileHelper::LoadFileToString(JsonContent, *ResolvedPath))
	{
		OutErrorMessage = FString::Printf(TEXT("Failed to load file from disk: %s"), *ResolvedPath);
		return false;
	}

	TSharedPtr<FUDSC_ParsedClimateData> Parsed = MakeShared<FUDSC_ParsedClimateData>();
	if (!ParseJsonClimateData(JsonContent, *Parsed, OutErrorMessage)) return false;

	const TSharedPtr<const FUDSC_ParsedClimateData> ConstParsed = Parsed;
	{
		FRWScopeLock WriteLock(GJsonClimateCacheLock, SLT_Write);
		FCachedJsonClimateEntry& Entry = GJsonClimateCache.FindOrAdd(CacheKey);
		Entry.FileTimestamp = DiskTimestamp;
		Entry.ParsedData = ConstParsed;
	}

	OutSharedData = ConstParsed;
	return true;
}

bool UUDSC_WeatherProbabilityEngine::LoadJsonClimateFile(
	const FString& RelativeOrAbsolutePath,
	FUDSC_ParsedClimateData& OutData,
	FString& OutErrorMessage)
{
	TSharedPtr<const FUDSC_ParsedClimateData> SharedData;
	if (!LoadJsonClimateFileShared(RelativeOrAbsolutePath, SharedData, OutErrorMessage) || !SharedData.IsValid()) return false;

	OutData = *SharedData;
	return true;
}

void UUDSC_WeatherProbabilityEngine::ClearJsonClimateCache()
{
	FRWScopeLock WriteLock(GJsonClimateCacheLock, SLT_Write);
	GJsonClimateCache.Empty();
}

bool UUDSC_WeatherProbabilityEngine::ResolveFromCompiledEntries(
	const TArray<FUDSC_CompiledClimateDayEntry>& CompiledEntries,
	const TArray<FUDSC_WeatherPaletteEntry>& Palette,
	int32 Month,
	int32 Day,
	int32 SlotIndex,
	FUDSC_ResolvedClimateSlotData& OutSlotData)
{
	if (CompiledEntries.IsEmpty() || Palette.IsEmpty()) return false;

	const FUDSC_CompiledClimateDayEntry* MatchedDay = FindCompiledDayEntry(CompiledEntries, Month, Day);
	if (!MatchedDay || MatchedDay->Slots.IsEmpty()) return false;

	TArray<float> ResolvedWeights;
	FVector2D TempRange = MatchedDay->TemperatureRangeCelsius;
	FVector2D HumRange = MatchedDay->HumidityRangePercent;
	if (!ResolveDayEntrySlotWeights(
		*MatchedDay,
		Palette.Num(),
		SlotIndex,
		TOptional<EUDSC_WeatherGranularity>(),
		TOptional<EUDSC_WeatherGranularity>(),
		ResolvedWeights,
		TempRange,
		HumRange))
	{
		return false;
	}

	OutSlotData.Month = Month;
	OutSlotData.Day = Day;
	OutSlotData.SlotIndex = SlotIndex;
	OutSlotData.SampleYears = MatchedDay->SampleYears;
	OutSlotData.TemperatureRangeCelsius = TempRange;
	OutSlotData.HumidityRangePercent = HumRange;
	OutSlotData.WeatherIds.Reset();
	OutSlotData.BaseWeights.Reset();
	OutSlotData.WeatherIds.Reserve(Palette.Num());
	OutSlotData.BaseWeights.Reserve(Palette.Num());

	float TotalWeight = 0.0f;
	for (int32 Idx = 0; Idx < Palette.Num(); ++Idx)
	{
		OutSlotData.WeatherIds.Add(Palette[Idx].WeatherPresetId);
		const float W = ResolvedWeights.IsValidIndex(Idx) ? SanitizePositiveWeight(ResolvedWeights[Idx]) : 0.0f;
		OutSlotData.BaseWeights.Add(W);
		TotalWeight += W;
	}

	if (TotalWeight <= KINDA_SMALL_NUMBER)
	{
		OutSlotData.WeatherIds.Reset();
		OutSlotData.BaseWeights.Reset();
		return false;
	}

	for (float& W : OutSlotData.BaseWeights) W /= TotalWeight;
	return OutSlotData.IsValid();
}

bool UUDSC_WeatherProbabilityEngine::ResolveFromCompiledEntriesForGranularity(
	const TArray<FUDSC_CompiledClimateDayEntry>& CompiledEntries,
	const TArray<FUDSC_WeatherPaletteEntry>& Palette,
	int32 Month,
	int32 Day,
	int32 SlotIndex,
	EUDSC_WeatherGranularity RequestedGranularity,
	FUDSC_ResolvedClimateSlotData& OutSlotData)
{
	if (CompiledEntries.IsEmpty() || Palette.IsEmpty()) return false;

	const FUDSC_CompiledClimateDayEntry* MatchedDay = FindCompiledDayEntry(CompiledEntries, Month, Day);
	if (!MatchedDay || MatchedDay->Slots.IsEmpty()) return false;

	TArray<float> ResolvedWeights;
	FVector2D TempRange = MatchedDay->TemperatureRangeCelsius;
	FVector2D HumRange = MatchedDay->HumidityRangePercent;
	if (!ResolveDayEntrySlotWeights(
		*MatchedDay,
		Palette.Num(),
		SlotIndex,
		TOptional<EUDSC_WeatherGranularity>(),
		RequestedGranularity,
		ResolvedWeights,
		TempRange,
		HumRange))
	{
		return false;
	}

	OutSlotData.Month = Month;
	OutSlotData.Day = Day;
	OutSlotData.SlotIndex = SlotIndex;
	OutSlotData.SampleYears = MatchedDay->SampleYears;
	OutSlotData.TemperatureRangeCelsius = TempRange;
	OutSlotData.HumidityRangePercent = HumRange;
	OutSlotData.WeatherIds.Reset();
	OutSlotData.BaseWeights.Reset();
	OutSlotData.WeatherIds.Reserve(Palette.Num());
	OutSlotData.BaseWeights.Reserve(Palette.Num());

	float TotalWeight = 0.0f;
	for (int32 Idx = 0; Idx < Palette.Num(); ++Idx)
	{
		OutSlotData.WeatherIds.Add(Palette[Idx].WeatherPresetId);
		const float W = ResolvedWeights.IsValidIndex(Idx) ? SanitizePositiveWeight(ResolvedWeights[Idx]) : 0.0f;
		OutSlotData.BaseWeights.Add(W);
		TotalWeight += W;
	}

	if (TotalWeight <= KINDA_SMALL_NUMBER)
	{
		OutSlotData.WeatherIds.Reset();
		OutSlotData.BaseWeights.Reset();
		return false;
	}

	for (float& W : OutSlotData.BaseWeights) W /= TotalWeight;
	return OutSlotData.IsValid();
}

bool UUDSC_WeatherProbabilityEngine::ResolveFromParsedJson(
	const FUDSC_ParsedClimateData& ParsedJson,
	const TArray<FUDSC_WeatherPaletteEntry>& Palette,
	int32 Month,
	int32 Day,
	int32 SlotIndex,
	FUDSC_ResolvedClimateSlotData& OutSlotData)
{
	if (!ParsedJson.IsValid() || Palette.IsEmpty()) return false;

	const FUDSC_CompiledClimateDayEntry* MatchedDay = FindCompiledDayEntry(ParsedJson.DayEntries, Month, Day);
	if (!MatchedDay || MatchedDay->Slots.IsEmpty()) return false;

	const TOptional<EUDSC_WeatherGranularity> SourceHint = ParsedJson.bHasExplicitGranularity
		? TOptional<EUDSC_WeatherGranularity>(ParsedJson.SourceGranularity)
		: TOptional<EUDSC_WeatherGranularity>();

	TArray<float> JsonWeights;
	FVector2D TempRange = MatchedDay->TemperatureRangeCelsius;
	FVector2D HumRange = MatchedDay->HumidityRangePercent;
	if (!ResolveDayEntrySlotWeights(
		*MatchedDay,
		ParsedJson.WeatherIds.Num(),
		SlotIndex,
		SourceHint,
		TOptional<EUDSC_WeatherGranularity>(),
		JsonWeights,
		TempRange,
		HumRange))
	{
		return false;
	}

	OutSlotData.Month = Month;
	OutSlotData.Day = Day;
	OutSlotData.SlotIndex = SlotIndex;
	OutSlotData.SampleYears = MatchedDay->SampleYears;
	OutSlotData.TemperatureRangeCelsius = TempRange;
	OutSlotData.HumidityRangePercent = HumRange;
	OutSlotData.WeatherIds.Reset();
	OutSlotData.BaseWeights.Reset();
	OutSlotData.WeatherIds.Reserve(Palette.Num());
	OutSlotData.BaseWeights.Reserve(Palette.Num());

	float TotalWeight = 0.0f;
	for (const FUDSC_WeatherPaletteEntry& Entry : Palette)
	{
		OutSlotData.WeatherIds.Add(Entry.WeatherPresetId);
		const int32 JsonIdx = ParsedJson.WeatherIds.IndexOfByKey(Entry.WeatherPresetId);
		const float Weight = (JsonIdx != INDEX_NONE && JsonWeights.IsValidIndex(JsonIdx))
			? SanitizePositiveWeight(JsonWeights[JsonIdx])
			: 0.0f;
		OutSlotData.BaseWeights.Add(Weight);
		TotalWeight += Weight;
	}

	if (TotalWeight > KINDA_SMALL_NUMBER)
	{
		for (float& W : OutSlotData.BaseWeights) W /= TotalWeight;
	}
	else if (!OutSlotData.BaseWeights.IsEmpty())
	{
		const float EqualWeight = 1.0f / static_cast<float>(OutSlotData.BaseWeights.Num());
		for (float& W : OutSlotData.BaseWeights) W = EqualWeight;
	}

	return OutSlotData.IsValid();
}

bool UUDSC_WeatherProbabilityEngine::ResolveFromParsedJsonForGranularity(
	const FUDSC_ParsedClimateData& ParsedJson,
	const TArray<FUDSC_WeatherPaletteEntry>& Palette,
	int32 Month,
	int32 Day,
	int32 SlotIndex,
	EUDSC_WeatherGranularity RequestedGranularity,
	FUDSC_ResolvedClimateSlotData& OutSlotData)
{
	if (!ParsedJson.IsValid() || Palette.IsEmpty()) return false;

	const FUDSC_CompiledClimateDayEntry* MatchedDay = FindCompiledDayEntry(ParsedJson.DayEntries, Month, Day);
	if (!MatchedDay || MatchedDay->Slots.IsEmpty()) return false;

	const TOptional<EUDSC_WeatherGranularity> SourceHint = ParsedJson.bHasExplicitGranularity
		? TOptional<EUDSC_WeatherGranularity>(ParsedJson.SourceGranularity)
		: TOptional<EUDSC_WeatherGranularity>();

	TArray<float> JsonWeights;
	FVector2D TempRange = MatchedDay->TemperatureRangeCelsius;
	FVector2D HumRange = MatchedDay->HumidityRangePercent;
	if (!ResolveDayEntrySlotWeights(
		*MatchedDay,
		ParsedJson.WeatherIds.Num(),
		SlotIndex,
		SourceHint,
		RequestedGranularity,
		JsonWeights,
		TempRange,
		HumRange))
	{
		return false;
	}

	OutSlotData.Month = Month;
	OutSlotData.Day = Day;
	OutSlotData.SlotIndex = SlotIndex;
	OutSlotData.SampleYears = MatchedDay->SampleYears;
	OutSlotData.TemperatureRangeCelsius = TempRange;
	OutSlotData.HumidityRangePercent = HumRange;
	OutSlotData.WeatherIds.Reset();
	OutSlotData.BaseWeights.Reset();
	OutSlotData.WeatherIds.Reserve(Palette.Num());
	OutSlotData.BaseWeights.Reserve(Palette.Num());

	float TotalWeight = 0.0f;
	for (const FUDSC_WeatherPaletteEntry& Entry : Palette)
	{
		OutSlotData.WeatherIds.Add(Entry.WeatherPresetId);
		const int32 JsonIdx = ParsedJson.WeatherIds.IndexOfByKey(Entry.WeatherPresetId);
		const float Weight = (JsonIdx != INDEX_NONE && JsonWeights.IsValidIndex(JsonIdx))
			? SanitizePositiveWeight(JsonWeights[JsonIdx])
			: 0.0f;
		OutSlotData.BaseWeights.Add(Weight);
		TotalWeight += Weight;
	}

	if (TotalWeight > KINDA_SMALL_NUMBER)
	{
		for (float& W : OutSlotData.BaseWeights) W /= TotalWeight;
	}
	else if (!OutSlotData.BaseWeights.IsEmpty())
	{
		const float EqualWeight = 1.0f / static_cast<float>(OutSlotData.BaseWeights.Num());
		for (float& W : OutSlotData.BaseWeights) W = EqualWeight;
	}

	return OutSlotData.IsValid();
}

bool UUDSC_WeatherProbabilityEngine::ResolveSlotDistribution(
	const UUDSC_ClimateProfileAsset* Profile,
	int32 Month,
	int32 Day,
	int32 SlotIndex,
	FUDSC_ResolvedClimateSlotData& OutSlotData)
{
	if (!Profile) return false;
	return ResolveSlotDistributionForGranularity(Profile, Month, Day, SlotIndex, Profile->Granularity, OutSlotData);
}

bool UUDSC_WeatherProbabilityEngine::ResolveSlotDistributionForGranularity(
	const UUDSC_ClimateProfileAsset* Profile,
	int32 Month,
	int32 Day,
	int32 SlotIndex,
	EUDSC_WeatherGranularity RequestedGranularity,
	FUDSC_ResolvedClimateSlotData& OutSlotData)
{
	if (!Profile || GetCalendarDayIndex(Month, Day) == INDEX_NONE) return false;

	bool bResolved = false;
	switch (Profile->SourceType)
	{
	case EUDSC_ClimateSourceType::DataTableCSV:
		bResolved = ResolveFromDataTable(
			Profile->ProbabilityDataTable.Get(),
			Profile->WeatherPalette,
			Month,
			Day,
			SlotIndex,
			OutSlotData);
		break;

	case EUDSC_ClimateSourceType::BakedAssetData:
		bResolved = ResolveFromCompiledEntriesForGranularity(
			Profile->CompiledEntries,
			Profile->WeatherPalette,
			Month,
			Day,
			SlotIndex,
			RequestedGranularity,
			OutSlotData);
		break;

	case EUDSC_ClimateSourceType::ExternalJson:
	{
		TSharedPtr<const FUDSC_ParsedClimateData> SharedData;
		FString ErrorMsg;
		if (LoadJsonClimateFileShared(Profile->ExternalJsonRelativePath, SharedData, ErrorMsg) && SharedData.IsValid())
		{
			bResolved = ResolveFromParsedJsonForGranularity(
				*SharedData,
				Profile->WeatherPalette,
				Month,
				Day,
				SlotIndex,
				RequestedGranularity,
				OutSlotData);
		}
		break;
	}
	default:
		break;
	}

	if (bResolved) return true;

	// Safe fallback if day was not compiled or source was empty
	const FName DefaultPresetId = Profile->GetDefaultWeatherPresetId();
	if (!Profile->WeatherPalette.IsEmpty() && !DefaultPresetId.IsNone())
	{
		OutSlotData.Month = Month;
		OutSlotData.Day = Day;
		OutSlotData.SlotIndex = SlotIndex;
		OutSlotData.SampleYears = 30;
		OutSlotData.TemperatureRangeCelsius = FVector2D(10.0f, 22.0f);
		OutSlotData.HumidityRangePercent = FVector2D(50.0f, 75.0f);
		OutSlotData.WeatherIds.Reset();
		OutSlotData.BaseWeights.Reset();

		bool bAssignedDefault = false;
		for (const FUDSC_WeatherPaletteEntry& Entry : Profile->WeatherPalette)
		{
			OutSlotData.WeatherIds.Add(Entry.WeatherPresetId);
			if (!bAssignedDefault && Entry.WeatherPresetId == DefaultPresetId)
			{
				OutSlotData.BaseWeights.Add(1.0f);
				bAssignedDefault = true;
			}
			else
			{
				OutSlotData.BaseWeights.Add(0.0f);
			}
		}
		return true;
	}

	return false;
}

bool UUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
	const UUDSC_ClimateProfileAsset* Profile,
	const FUDSC_ResolvedClimateSlotData& SlotData,
	int32 Year,
	int32 Month,
	int32 Day,
	int32 SlotIndex,
	int32 SeedSalt,
	FName CurrentWeatherPresetId,
	int32 ConsecutiveSlots,
	bool bForceIndependentRoll,
	FName& OutWeatherPresetId,
	float& OutTemperatureCelsius,
	float& OutHumidityPercent)
{
	OutWeatherPresetId = NAME_None;
	OutTemperatureCelsius = 15.0f;
	OutHumidityPercent = 60.0f;

	if (!Profile || !SlotData.IsValid()) return false;

	const FName DefaultWeatherId = Profile->GetDefaultWeatherPresetId();
	const FUDSC_WeatherContinuityRules& Rules = Profile->ContinuityRules;
	const int32 CurrentIndex = SlotData.WeatherIds.IndexOfByKey(CurrentWeatherPresetId);
	const int32 SafeConsecutiveSlots = FMath::Max(0, ConsecutiveSlots);

	// 0. Independent historical roll if continuity disabled or forced
	if (!Rules.bEnableWeatherContinuity
		|| bForceIndependentRoll
		|| CurrentWeatherPresetId.IsNone()
		|| CurrentIndex == INDEX_NONE)
	{
		const uint32 IndepSeed = BuildRollSeed(SeedSalt, Year, Month, Day, SlotIndex, 0);
		FRandomStream IndepStream(static_cast<int32>(IndepSeed));
		OutWeatherPresetId = ChooseWeatherIdFromWeights(
			SlotData.WeatherIds,
			SlotData.BaseWeights,
			IndepStream,
			DefaultWeatherId);

		ComputeWeatherFamilyClimateOutput(
			Profile, SlotData, OutWeatherPresetId, SeedSalt, Year, Month, Day, SlotIndex,
			OutTemperatureCelsius, OutHumidityPercent);
		return !OutWeatherPresetId.IsNone();
	}

	const EUDSC_WeatherFamily CurrentFamily = Profile->FindFamily(CurrentWeatherPresetId);
	const bool bCurrentIsPrecipitation = IsPrecipitationFamily(CurrentFamily);

	// 1. Duration Lock: Minimum Stable Slots Enforcement
	const int32 MinStableSlots = FMath::Max(
		1,
		bCurrentIsPrecipitation ? Rules.PrecipitationMinSlots : Rules.DryMinSlots);

	if (SafeConsecutiveSlots > 0 && SafeConsecutiveSlots < MinStableSlots)
	{
		OutWeatherPresetId = CurrentWeatherPresetId;
		ComputeWeatherFamilyClimateOutput(
			Profile, SlotData, OutWeatherPresetId, SeedSalt, Year, Month, Day, SlotIndex,
			OutTemperatureCelsius, OutHumidityPercent);
		return true;
	}

	// 2. Abrupt Transition Check
	const uint32 AbruptSeed = BuildRollSeed(SeedSalt, Year, Month, Day, SlotIndex, 19349663);
	FRandomStream AbruptStream(static_cast<int32>(AbruptSeed));
	const bool bAllowAbruptTransition = AbruptStream.FRand() < FMath::Clamp(Rules.AbruptChangeChance, 0.0f, 1.0f);

	// 3. Historical Baseline Roll & Cloud Bridging Interception
	const uint32 HistSeed = BuildRollSeed(SeedSalt, Year, Month, Day, SlotIndex, 0);
	FRandomStream HistStream(static_cast<int32>(HistSeed));
	const FName HistoricalPresetId = ChooseWeatherIdFromWeights(
		SlotData.WeatherIds,
		SlotData.BaseWeights,
		HistStream,
		DefaultWeatherId);
	const EUDSC_WeatherFamily HistoricalFamily = Profile->FindFamily(HistoricalPresetId);

	if (ShouldBridgeViaCloud(
		CurrentFamily,
		HistoricalFamily,
		bAllowAbruptTransition,
		Rules.bRequireCloudTransitionForPrecipitation))
	{
		const uint32 BridgeSeed = BuildRollSeed(SeedSalt, Year, Month, Day, SlotIndex, 42101);
		FRandomStream BridgeStream(static_cast<int32>(BridgeSeed));
		OutWeatherPresetId = ChooseCloudBridgeWeather(
			Profile,
			SlotData.WeatherIds,
			SlotData.BaseWeights,
			Rules.CloudBridgeWeightMultiplier,
			BridgeStream,
			CurrentWeatherPresetId);

		ComputeWeatherFamilyClimateOutput(
			Profile, SlotData, OutWeatherPresetId, SeedSalt, Year, Month, Day, SlotIndex,
			OutTemperatureCelsius, OutHumidityPercent);
		return !OutWeatherPresetId.IsNone();
	}

	// 4. Persistence Attenuation (Soft Max Slot Decoupling)
	TArray<float> AdjustedWeights = SlotData.BaseWeights;
	float TotalBaseWeight = 0.0f;
	for (float& W : AdjustedWeights)
	{
		W = SanitizePositiveWeight(W);
		TotalBaseWeight += W;
	}

	const int32 SoftMaxSlots = FMath::Max(MinStableSlots, Rules.SoftMaxSlots);
	float PersistenceAlpha = 1.0f;
	if (SoftMaxSlots > MinStableSlots && SafeConsecutiveSlots > MinStableSlots)
	{
		PersistenceAlpha = 1.0f - FMath::Clamp(
			static_cast<float>(SafeConsecutiveSlots - MinStableSlots) / static_cast<float>(SoftMaxSlots - MinStableSlots),
			0.0f,
			1.0f);
	}

	const float BaseStayMultiplier = bCurrentIsPrecipitation
		? Rules.PrecipitationStayWeightMultiplier
		: Rules.StayWeightMultiplier;

	const float StayMultiplier = FMath::Lerp(1.0f, FMath::Max(1.0f, BaseStayMultiplier), PersistenceAlpha);
	const float FamilyMultiplier = FMath::Max(1.0f, Rules.FamilyWeightMultiplier);

	// 5. Weight Adjustments Across All Candidates
	for (int32 Index = 0; Index < AdjustedWeights.Num(); ++Index)
	{
		float& Weight = AdjustedWeights[Index];
		if (Weight <= 0.0f && Index != CurrentIndex) continue;

		const FName CandidatePresetId = SlotData.WeatherIds[Index];
		const EUDSC_WeatherFamily CandidateFamily = Profile->FindFamily(CandidatePresetId);

		if (Index == CurrentIndex)
		{
			Weight *= StayMultiplier;
			if (TotalBaseWeight > 0.0f && PersistenceAlpha > 0.0f)
			{
				Weight = FMath::Max(Weight, TotalBaseWeight * 0.02f * PersistenceAlpha);
			}
		}
		else if (CandidateFamily == CurrentFamily)
		{
			Weight *= FamilyMultiplier;
		}
		else if (ShouldBridgeViaCloud(
			CurrentFamily,
			CandidateFamily,
			bAllowAbruptTransition,
			Rules.bRequireCloudTransitionForPrecipitation))
		{
			Weight = 0.0f;
		}
		else if (!bAllowAbruptTransition && IsAbruptFamilyTransition(CurrentFamily, CandidateFamily))
		{
			Weight *= 0.12f;
		}
		else if (!bAllowAbruptTransition && bCurrentIsPrecipitation && !IsPrecipitationFamily(CandidateFamily))
		{
			Weight *= 0.35f;
		}
	}

	// 6. Final Sampling
	const uint32 ContinuitySeed = BuildRollSeed(SeedSalt, Year, Month, Day, SlotIndex, 7919);
	FRandomStream ContinuityStream(static_cast<int32>(ContinuitySeed));
	OutWeatherPresetId = ChooseWeatherIdFromWeights(
		SlotData.WeatherIds,
		AdjustedWeights,
		ContinuityStream,
		CurrentWeatherPresetId);

	// Secondary Cloud Bridge Safety Verification
	const EUDSC_WeatherFamily ChosenFamily = Profile->FindFamily(OutWeatherPresetId);
	if (ShouldBridgeViaCloud(
		CurrentFamily,
		ChosenFamily,
		bAllowAbruptTransition,
		Rules.bRequireCloudTransitionForPrecipitation))
	{
		const uint32 BridgeSeed = BuildRollSeed(SeedSalt, Year, Month, Day, SlotIndex, 42103);
		FRandomStream BridgeStream(static_cast<int32>(BridgeSeed));
		OutWeatherPresetId = ChooseCloudBridgeWeather(
			Profile,
			SlotData.WeatherIds,
			SlotData.BaseWeights,
			Rules.CloudBridgeWeightMultiplier,
			BridgeStream,
			CurrentWeatherPresetId);
	}

	// 7. Unified Output Climate Parameter Calculation
	ComputeWeatherFamilyClimateOutput(
		Profile, SlotData, OutWeatherPresetId, SeedSalt, Year, Month, Day, SlotIndex,
		OutTemperatureCelsius, OutHumidityPercent);

	return !OutWeatherPresetId.IsNone();
}

bool UUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
	const UUDSC_ClimateProfileAsset* Profile,
	int32 Year,
	int32 Month,
	int32 Day,
	int32 SlotIndex,
	int32 SeedSalt,
	FName CurrentWeatherPresetId,
	int32 ConsecutiveSlots,
	bool bForceIndependentRoll,
	FName& OutWeatherPresetId,
	float& OutTemperatureCelsius,
	float& OutHumidityPercent)
{
	FUDSC_ResolvedClimateSlotData SlotData;
	if (!ResolveSlotDistribution(Profile, Month, Day, SlotIndex, SlotData)) return false;

	return SampleWeatherWithContinuity(
		Profile,
		SlotData,
		Year,
		Month,
		Day,
		SlotIndex,
		SeedSalt,
		CurrentWeatherPresetId,
		ConsecutiveSlots,
		bForceIndependentRoll,
		OutWeatherPresetId,
		OutTemperatureCelsius,
		OutHumidityPercent);
}

bool UUDSC_WeatherProbabilityEngine::SampleWeatherIndependent(
	const UUDSC_ClimateProfileAsset* Profile,
	int32 Year,
	int32 Month,
	int32 Day,
	int32 SlotIndex,
	int32 SeedSalt,
	FName& OutWeatherPresetId,
	float& OutTemperatureCelsius,
	float& OutHumidityPercent)
{
	return SampleWeatherWithContinuity(
		Profile,
		Year,
		Month,
		Day,
		SlotIndex,
		SeedSalt,
		NAME_None,
		0,
		true,
		OutWeatherPresetId,
		OutTemperatureCelsius,
		OutHumidityPercent);
}

bool UUDSC_WeatherProbabilityEngine::EvaluateWeather(
	const UUDSC_ClimateProfileAsset* Profile,
	int32 Year,
	int32 Month,
	int32 Day,
	int32 SlotIndex,
	int32 SeedSalt,
	FName CurrentWeatherPresetId,
	int32 ConsecutiveSlots,
	bool bForceIndependentRoll,
	FName& OutWeatherPresetId,
	float& OutTemperatureCelsius,
	float& OutHumidityPercent)
{
	return SampleWeatherWithContinuity(
		Profile,
		Year,
		Month,
		Day,
		SlotIndex,
		SeedSalt,
		CurrentWeatherPresetId,
		ConsecutiveSlots,
		bForceIndependentRoll,
		OutWeatherPresetId,
		OutTemperatureCelsius,
		OutHumidityPercent);
}

bool UUDSC_WeatherProbabilityEngine::EvaluateWeatherForTimeOfDay(
	const UUDSC_ClimateProfileAsset* Profile,
	int32 Year,
	int32 Month,
	int32 Day,
	float TimeOfDay,
	EUDSC_WeatherGranularity Granularity,
	int32 SeedSalt,
	FName CurrentWeatherPresetId,
	int32 ConsecutiveSlots,
	bool bForceIndependentRoll,
	FName& OutWeatherPresetId,
	float& OutTemperatureCelsius,
	float& OutHumidityPercent)
{
	const int32 SlotIndex = GetSlotIndexForTimeOfDay(TimeOfDay, Granularity);
	FUDSC_ResolvedClimateSlotData SlotData;
	if (!ResolveSlotDistributionForGranularity(Profile, Month, Day, SlotIndex, Granularity, SlotData)) return false;

	return SampleWeatherWithContinuity(
		Profile,
		SlotData,
		Year,
		Month,
		Day,
		SlotIndex,
		SeedSalt,
		CurrentWeatherPresetId,
		ConsecutiveSlots,
		bForceIndependentRoll,
		OutWeatherPresetId,
		OutTemperatureCelsius,
		OutHumidityPercent);
}

bool UUDSC_WeatherProbabilityEngine::CalculateForecastSummary(
	const UUDSC_ClimateProfileAsset* Profile,
	const FUDSC_CalendarDate& Date,
	bool bUseLiveWeatherIfToday,
	FName LiveCurrentWeatherPresetId,
	FUDSC_WeatherForecastSummary& OutForecast)
{
	const int32 ConfigBaseSalt = UUDSC_DeveloperSettings::GetActiveConfig().WeatherProbabilitySeedSalt;
	return CalculateForecastSummaryWithOptions(
		Profile,
		Date,
		bUseLiveWeatherIfToday,
		LiveCurrentWeatherPresetId,
		800.0f,
		BuildDateSeedSalt(Date, ConfigBaseSalt),
		OutForecast);
}

bool UUDSC_WeatherProbabilityEngine::CalculateForecastSummaryWithOptions(
	const UUDSC_ClimateProfileAsset* Profile,
	const FUDSC_CalendarDate& Date,
	bool bUseLiveWeatherIfToday,
	FName LiveCurrentWeatherPresetId,
	float ReferenceTimeOfDay,
	int32 SeedSalt,
	FUDSC_WeatherForecastSummary& OutForecast)
{
	if (!Profile || !Date.IsValid()) return false;

	// Support FixedDaysPerMonth dates (e.g. Feb 30) by clamping day to leap Gregorian bounds for climate lookup.
	const int32 LookupDay = ClampDayForClimateLookup(Date.Month, Date.Day);
	if (LookupDay <= 0) return false;

	OutForecast = FUDSC_WeatherForecastSummary();
	OutForecast.Date = Date;

	FUDSC_ResolvedClimateSlotData DailyData;
	if (!ResolveSlotDistribution(Profile, Date.Month, LookupDay, -1, DailyData)) return false;

	OutForecast.HistoricalSampleYears = DailyData.SampleYears;
	OutForecast.MinTemperatureCelsius = static_cast<float>(DailyData.TemperatureRangeCelsius.X);
	OutForecast.MaxTemperatureCelsius = static_cast<float>(DailyData.TemperatureRangeCelsius.Y);
	OutForecast.MinHumidityPercent = FMath::Clamp(FMath::RoundToInt(DailyData.HumidityRangePercent.X), 0, 100);
	OutForecast.MaxHumidityPercent = FMath::Clamp(FMath::RoundToInt(DailyData.HumidityRangePercent.Y), 0, 100);

	if (bUseLiveWeatherIfToday && !LiveCurrentWeatherPresetId.IsNone())
	{
		OutForecast.PrimaryWeatherPresetId = LiveCurrentWeatherPresetId;
		OutForecast.bCurrentTownDate = true;
	}
	else
	{
		// Align forecast sampling with day-roll slot semantics at ReferenceTimeOfDay (default 08:00 / ClockStartTime).
		const int32 ForecastSlot = GetSlotIndexForTimeOfDay(ReferenceTimeOfDay, Profile->Granularity);
		FUDSC_ResolvedClimateSlotData ForecastSlotData;
		const bool bHasSlotData = ResolveSlotDistributionForGranularity(
			Profile, Date.Month, LookupDay, ForecastSlot, Profile->Granularity, ForecastSlotData)
			&& ForecastSlotData.IsValid();
		const FUDSC_ResolvedClimateSlotData& SamplingDist = bHasSlotData ? ForecastSlotData : DailyData;

		const int32 EffectiveSalt = (SeedSalt != 0) ? SeedSalt : BuildDateSeedSalt(Date, 0);
		const uint32 ForecastSeed = BuildRollSeed(EffectiveSalt, Date.Year, Date.Month, Date.Day, ForecastSlot, 0);
		FRandomStream ForecastStream(static_cast<int32>(ForecastSeed));

		OutForecast.PrimaryWeatherPresetId = ChooseWeatherIdFromWeights(
			SamplingDist.WeatherIds,
			SamplingDist.BaseWeights,
			ForecastStream,
			Profile->GetDefaultWeatherPresetId());
	}

	OutForecast.WeatherSummary = Profile->GetWeatherDisplayName(OutForecast.PrimaryWeatherPresetId);
	OutForecast.bCountsAsRain = Profile->IsRainyWeatherPreset(OutForecast.PrimaryWeatherPresetId);

	float PrecipWeightSum = 0.0f;
	for (int32 Idx = 0; Idx < DailyData.WeatherIds.Num(); ++Idx)
	{
		const FName WeatherId = DailyData.WeatherIds[Idx];
		const EUDSC_WeatherFamily Family = Profile->FindFamily(WeatherId);
		if (IsPrecipitationFamily(Family) || Profile->IsRainyWeatherPreset(WeatherId))
		{
			PrecipWeightSum += SanitizePositiveWeight(DailyData.BaseWeights[Idx]);
		}
	}
	OutForecast.PrecipitationTendency = FMath::Clamp(PrecipWeightSum, 0.0f, 1.0f);

	return OutForecast.IsValid();
}

FName UUDSC_WeatherProbabilityEngine::ChooseWeatherIdFromWeights(
	const TArray<FName>& WeatherIds,
	const TArray<float>& Weights,
	FRandomStream& RandomStream,
	FName FallbackWeatherId)
{
	if (WeatherIds.IsEmpty() || Weights.Num() != WeatherIds.Num()) return FallbackWeatherId;

	float TotalWeight = 0.0f;
	for (const float RawW : Weights)
	{
		TotalWeight += SanitizePositiveWeight(RawW);
	}

	if (TotalWeight <= KINDA_SMALL_NUMBER) return FallbackWeatherId;

	const float Roll = RandomStream.FRandRange(0.0f, TotalWeight);
	float Accumulator = 0.0f;
	FName LastPositiveId = FallbackWeatherId;
	for (int32 Index = 0; Index < Weights.Num(); ++Index)
	{
		const float Weight = SanitizePositiveWeight(Weights[Index]);
		if (Weight <= 0.0f) continue;

		LastPositiveId = WeatherIds[Index];
		Accumulator += Weight;
		if (Roll <= Accumulator) return WeatherIds[Index];
	}

	return LastPositiveId;
}

FName UUDSC_WeatherProbabilityEngine::ChooseCloudBridgeWeather(
	const UUDSC_ClimateProfileAsset* Profile,
	const TArray<FName>& WeatherIds,
	const TArray<float>& BaseWeights,
	float CloudBridgeMultiplier,
	FRandomStream& RandomStream,
	FName FallbackWeatherId)
{
	if (WeatherIds.IsEmpty()) return FallbackWeatherId;

	TArray<float> BridgeWeights;
	BridgeWeights.SetNumZeroed(WeatherIds.Num());
	const float Multiplier = FMath::IsFinite(CloudBridgeMultiplier) ? FMath::Max(1.0f, CloudBridgeMultiplier) : 1.0f;
	float TotalWeight = 0.0f;

	for (int32 Index = 0; Index < WeatherIds.Num(); ++Index)
	{
		const EUDSC_WeatherFamily Family = Profile ? Profile->FindFamily(WeatherIds[Index]) : EUDSC_WeatherFamily::Clear;
		if (IsCloudBridgeFamily(Family))
		{
			const float BaseW = BaseWeights.IsValidIndex(Index) ? SanitizePositiveWeight(BaseWeights[Index]) : 0.0f;
			BridgeWeights[Index] = BaseW * Multiplier;
			TotalWeight += BridgeWeights[Index];
		}
	}

	// Fallback weights if base bridge weights were zero
	if (TotalWeight <= KINDA_SMALL_NUMBER)
	{
		for (int32 Index = 0; Index < WeatherIds.Num(); ++Index)
		{
			const EUDSC_WeatherFamily Family = Profile ? Profile->FindFamily(WeatherIds[Index]) : EUDSC_WeatherFamily::Clear;
			if (Family == EUDSC_WeatherFamily::Cloudy)
			{
				BridgeWeights[Index] = 2.0f;
				TotalWeight += 2.0f;
			}
			else if (Family == EUDSC_WeatherFamily::Fog)
			{
				BridgeWeights[Index] = 1.0f;
				TotalWeight += 1.0f;
			}
		}
	}

	if (TotalWeight <= KINDA_SMALL_NUMBER) return FallbackWeatherId;

	return ChooseWeatherIdFromWeights(WeatherIds, BridgeWeights, RandomStream, FallbackWeatherId);
}

bool UUDSC_WeatherProbabilityEngine::ShouldBridgeViaCloud(
	EUDSC_WeatherFamily CurrentFamily,
	EUDSC_WeatherFamily TargetFamily,
	bool bAllowAbruptTransition,
	bool bRequireCloudTransition)
{
	if (!bRequireCloudTransition || bAllowAbruptTransition || CurrentFamily == TargetFamily) return false;
	if (CurrentFamily == EUDSC_WeatherFamily::Clear && IsPrecipitationFamily(TargetFamily)) return true;
	if (IsPrecipitationFamily(CurrentFamily) && TargetFamily == EUDSC_WeatherFamily::Clear) return true;
	return false;
}

bool UUDSC_WeatherProbabilityEngine::IsAbruptFamilyTransition(
	EUDSC_WeatherFamily CurrentFamily,
	EUDSC_WeatherFamily TargetFamily)
{
	if (CurrentFamily == TargetFamily) return false;

	if ((CurrentFamily == EUDSC_WeatherFamily::Rain && TargetFamily == EUDSC_WeatherFamily::Snow)
		|| (CurrentFamily == EUDSC_WeatherFamily::Snow && TargetFamily == EUDSC_WeatherFamily::Rain))
	{
		return true;
	}

	return IsPrecipitationFamily(CurrentFamily) && TargetFamily == EUDSC_WeatherFamily::Clear;
}

bool UUDSC_WeatherProbabilityEngine::IsPrecipitationFamily(EUDSC_WeatherFamily Family)
{
	return Family == EUDSC_WeatherFamily::Rain
		|| Family == EUDSC_WeatherFamily::Snow
		|| Family == EUDSC_WeatherFamily::Storm;
}

bool UUDSC_WeatherProbabilityEngine::IsCloudBridgeFamily(EUDSC_WeatherFamily Family)
{
	return Family == EUDSC_WeatherFamily::Cloudy
		|| Family == EUDSC_WeatherFamily::Fog;
}

bool UUDSC_WeatherProbabilityEngine::CompileDataTableToCompiledEntries(
	const UDataTable* DataTable,
	const TArray<FUDSC_WeatherPaletteEntry>& Palette,
	EUDSC_WeatherGranularity Granularity,
	TArray<FUDSC_CompiledClimateDayEntry>& OutCompiledEntries,
	FString& OutErrorMessage)
{
	OutCompiledEntries.Reset();
	OutErrorMessage.Reset();

	if (!IsValid(DataTable) || Palette.IsEmpty())
	{
		OutErrorMessage = TEXT("Invalid DataTable or empty Palette.");
		return false;
	}

	const UScriptStruct* RowStruct = DataTable->GetRowStruct();
	if (!RowStruct || !RowStruct->IsChildOf(FUDSC_ClimateProbabilityRow::StaticStruct()))
	{
		OutErrorMessage = FString::Printf(
			TEXT("Invalid DataTable RowStruct '%s': expected FUDSC_ClimateProbabilityRow."),
			*GetNameSafe(RowStruct));
		return false;
	}

	const int32 NumSlots = (Granularity == EUDSC_WeatherGranularity::Daily) ? 1 : ((Granularity == EUDSC_WeatherGranularity::Period) ? 4 : 24);

	// Iterate through all 366 days
	for (int32 Month = 1; Month <= 12; ++Month)
	{
		const int32 DaysInMonth = FDateTime::DaysInMonth(2024, Month);
		for (int32 Day = 1; Day <= DaysInMonth; ++Day)
		{
			FUDSC_CompiledClimateDayEntry DayEntry;
			DayEntry.Month = Month;
			DayEntry.Day = Day;
			DayEntry.SampleYears = 30;

			for (int32 SlotIdx = 0; SlotIdx < NumSlots; ++SlotIdx)
			{
				FUDSC_ResolvedClimateSlotData SlotData;
				if (ResolveFromDataTable(DataTable, Palette, Month, Day, SlotIdx, SlotData))
				{
					FUDSC_CompiledClimateSlot Slot;
					Slot.SlotIndex = SlotIdx;
					Slot.TemperatureRangeCelsius = SlotData.TemperatureRangeCelsius;
					Slot.HumidityRangePercent = SlotData.HumidityRangePercent;
					Slot.NormalizedWeights = SlotData.BaseWeights;
					DayEntry.Slots.Add(MoveTemp(Slot));
				}
			}

			if (DayEntry.Slots.IsEmpty()) continue;

			DayEntry.GetTemperatureAndHumidityExtremes(DayEntry.TemperatureRangeCelsius, DayEntry.HumidityRangePercent);
			OutCompiledEntries.Add(MoveTemp(DayEntry));
		}
	}

	if (OutCompiledEntries.IsEmpty())
	{
		OutErrorMessage = TEXT("DataTable produced zero valid compiled climate day entries.");
		return false;
	}
	return true;
}

bool UUDSC_WeatherProbabilityEngine::CompileJsonToCompiledEntries(
	const FString& JsonContent,
	const TArray<FUDSC_WeatherPaletteEntry>& Palette,
	TArray<FUDSC_CompiledClimateDayEntry>& OutCompiledEntries,
	FString& OutErrorMessage)
{
	FUDSC_ParsedClimateData ParsedData;
	if (!ParseJsonClimateData(JsonContent, ParsedData, OutErrorMessage)) return false;

	if (!Palette.IsEmpty())
	{
		RemapParsedDaysToPalette(ParsedData, Palette, OutCompiledEntries);
	}
	else
	{
		OutCompiledEntries = MoveTemp(ParsedData.DayEntries);
	}
	return !OutCompiledEntries.IsEmpty();
}

void UUDSC_WeatherProbabilityEngine::RemapParsedDaysToPalette(
	const FUDSC_ParsedClimateData& ParsedData,
	const TArray<FUDSC_WeatherPaletteEntry>& Palette,
	TArray<FUDSC_CompiledClimateDayEntry>& OutRemappedDays)
{
	OutRemappedDays.Reset();
	if (Palette.IsEmpty())
	{
		OutRemappedDays = ParsedData.DayEntries;
		return;
	}

	TArray<int32> PaletteToJsonIndex;
	PaletteToJsonIndex.Reserve(Palette.Num());
	for (const FUDSC_WeatherPaletteEntry& Entry : Palette)
	{
		PaletteToJsonIndex.Add(ParsedData.WeatherIds.IndexOfByKey(Entry.WeatherPresetId));
	}

	OutRemappedDays.Reserve(ParsedData.DayEntries.Num());
	for (const FUDSC_CompiledClimateDayEntry& SrcDay : ParsedData.DayEntries)
	{
		FUDSC_CompiledClimateDayEntry DstDay = SrcDay;
		DstDay.Slots.Reset(SrcDay.Slots.Num());

		for (const FUDSC_CompiledClimateSlot& SrcSlot : SrcDay.Slots)
		{
			FUDSC_CompiledClimateSlot DstSlot;
			DstSlot.SlotIndex = SrcSlot.SlotIndex;
			DstSlot.TemperatureRangeCelsius = SrcSlot.TemperatureRangeCelsius;
			DstSlot.HumidityRangePercent = SrcSlot.HumidityRangePercent;
			DstSlot.NormalizedWeights.Reserve(Palette.Num());

			float TotalWeight = 0.0f;
			for (int32 PaletteIdx = 0; PaletteIdx < Palette.Num(); ++PaletteIdx)
			{
				const int32 JsonIdx = PaletteToJsonIndex[PaletteIdx];
				const float Weight = (JsonIdx != INDEX_NONE && SrcSlot.NormalizedWeights.IsValidIndex(JsonIdx))
					? SanitizePositiveWeight(SrcSlot.NormalizedWeights[JsonIdx])
					: 0.0f;
				DstSlot.NormalizedWeights.Add(Weight);
				TotalWeight += Weight;
			}

			if (TotalWeight > KINDA_SMALL_NUMBER)
			{
				for (float& W : DstSlot.NormalizedWeights) W /= TotalWeight;
			}
			else if (!DstSlot.NormalizedWeights.IsEmpty())
			{
				const float EqualWeight = 1.0f / static_cast<float>(DstSlot.NormalizedWeights.Num());
				for (float& W : DstSlot.NormalizedWeights) W = EqualWeight;
			}

			DstDay.Slots.Add(MoveTemp(DstSlot));
		}

		if (!DstDay.Slots.IsEmpty()) OutRemappedDays.Add(MoveTemp(DstDay));
	}
}
