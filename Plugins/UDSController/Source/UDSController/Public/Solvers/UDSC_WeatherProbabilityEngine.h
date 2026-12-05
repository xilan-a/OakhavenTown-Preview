// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Types/UDSC_ClimateTypes.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "UDSC_WeatherProbabilityEngine.generated.h"

class UDataTable;

/**
 * Resolved probability slot data representing a unified snapshot across any input source.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_ResolvedClimateSlotData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	int32 Month = 1;

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	int32 Day = 1;

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	int32 SlotIndex = -1; // -1 represents full-day average

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	int32 SampleYears = 30;

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	FVector2D TemperatureRangeCelsius = FVector2D(10.0f, 22.0f);

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	FVector2D HumidityRangePercent = FVector2D(50.0f, 75.0f);

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	TArray<FName> WeatherIds;

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	TArray<float> BaseWeights;

	bool IsValid() const { return !WeatherIds.IsEmpty() && WeatherIds.Num() == BaseWeights.Num(); }
};

/**
 * Container holding parsed JSON climate data (Schema v2 or Legacy v1).
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLER_API FUDSC_ParsedClimateData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	FString RegionName;

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	int32 SchemaVersion = 2;

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	int32 SampleYears = 30;

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	EUDSC_WeatherGranularity SourceGranularity = EUDSC_WeatherGranularity::Hourly;

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	bool bHasExplicitGranularity = false;

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	TArray<FName> WeatherIds;

	UPROPERTY(BlueprintReadOnly, Category="Climate")
	TArray<FUDSC_CompiledClimateDayEntry> DayEntries;

	bool IsValid() const { return !WeatherIds.IsEmpty() && !DayEntries.IsEmpty(); }
};

/**
 * Universal Climate and Weather Probability Calculation Engine.
 * Resolves climate data across 3 sources (DataTable, JSON v2/v1, Baked Cache)
 * and executes deterministic Markov Chain probability sampling with continuity constraints.
 */
UCLASS()
class UDSCONTROLLER_API UUDSC_WeatherProbabilityEngine : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// ============================================================================================
	// 1. High-Level Weather Selection APIs
	// ============================================================================================

	/**
	 * Evaluates and samples the weather preset, temperature, and humidity for a date and slot
	 * with full Markov chain continuity constraints.
	 */
	UFUNCTION(BlueprintCallable, Category="UDSC|Probability")
	static bool EvaluateWeather(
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
		float& OutHumidityPercent);

	/**
	 * Evaluates weather for a date and continuous time of day (0.0~2600.0f; >=2400 wraps modulo 24h).
	 */
	UFUNCTION(BlueprintCallable, Category="UDSC|Probability")
	static bool EvaluateWeatherForTimeOfDay(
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
		float& OutHumidityPercent);

	/**
	 * Generates a forward-looking weather forecast summary for a calendar date.
	 */
	UFUNCTION(BlueprintCallable, Category="UDSC|Probability")
	static bool CalculateForecastSummary(
		const UUDSC_ClimateProfileAsset* Profile,
		const FUDSC_CalendarDate& Date,
		bool bUseLiveWeatherIfToday,
		FName LiveCurrentWeatherPresetId,
		FUDSC_WeatherForecastSummary& OutForecast);

	/**
	 * Generates a forward-looking weather forecast summary with explicit day-start reference time and seed salt.
	 */
	UFUNCTION(BlueprintCallable, Category="UDSC|Probability")
	static bool CalculateForecastSummaryWithOptions(
		const UUDSC_ClimateProfileAsset* Profile,
		const FUDSC_CalendarDate& Date,
		bool bUseLiveWeatherIfToday,
		FName LiveCurrentWeatherPresetId,
		float ReferenceTimeOfDay,
		int32 SeedSalt,
		FUDSC_WeatherForecastSummary& OutForecast);

	// ============================================================================================
	// 2. Input Source Resolvers (Modes A, B, C)
	// ============================================================================================

	/**
	 * Unified resolver: determines distribution based on Profile->SourceType and Profile->Granularity.
	 */
	UFUNCTION(BlueprintCallable, Category="UDSC|Probability|Resolvers")
	static bool ResolveSlotDistribution(
		const UUDSC_ClimateProfileAsset* Profile,
		int32 Month,
		int32 Day,
		int32 SlotIndex,
		FUDSC_ResolvedClimateSlotData& OutSlotData);

	/**
	 * Unified resolver with explicit granularity override (used when evaluating with an explicit Granularity).
	 */
	static bool ResolveSlotDistributionForGranularity(
		const UUDSC_ClimateProfileAsset* Profile,
		int32 Month,
		int32 Day,
		int32 SlotIndex,
		EUDSC_WeatherGranularity RequestedGranularity,
		FUDSC_ResolvedClimateSlotData& OutSlotData);

	/**
	 * Mode A (DataTable): Resolves distribution using hierarchical priority:
	 * (M, D, S) > (M, D, -1) > (M, 0, S) > (M, 0, -1) > (0, 0, S) > (0, 0, -1) into palette-aligned weights.
	 */
	UFUNCTION(BlueprintCallable, Category="UDSC|Probability|Resolvers")
	static bool ResolveFromDataTable(
		const UDataTable* DataTable,
		const TArray<FUDSC_WeatherPaletteEntry>& Palette,
		int32 Month,
		int32 Day,
		int32 SlotIndex,
		FUDSC_ResolvedClimateSlotData& OutSlotData);

	/**
	 * Mode A (DataTable) Direct Row Query: Hierarchical matching returning raw weights map and climate ranges.
	 */
	static bool ResolveModeA_DataTable(
		const UDataTable* DataTable,
		int32 Month,
		int32 Day,
		int32 TimeSlot,
		TMap<FName, float>& OutWeights,
		FVector2D& OutTemperatureRange,
		FVector2D& OutHumidityRange);

	/**
	 * Mode B (JSON): Resolves distribution from parsed JSON climate data.
	 */
	UFUNCTION(BlueprintCallable, Category="UDSC|Probability|Resolvers")
	static bool ResolveFromParsedJson(
		const FUDSC_ParsedClimateData& ParsedJson,
		const TArray<FUDSC_WeatherPaletteEntry>& Palette,
		int32 Month,
		int32 Day,
		int32 SlotIndex,
		FUDSC_ResolvedClimateSlotData& OutSlotData);

	/**
	 * Mode B (JSON) with explicit requested granularity mapping/aggregation.
	 */
	static bool ResolveFromParsedJsonForGranularity(
		const FUDSC_ParsedClimateData& ParsedJson,
		const TArray<FUDSC_WeatherPaletteEntry>& Palette,
		int32 Month,
		int32 Day,
		int32 SlotIndex,
		EUDSC_WeatherGranularity RequestedGranularity,
		FUDSC_ResolvedClimateSlotData& OutSlotData);

	/**
	 * Mode C (Binary Cache): Direct lookup in CompiledEntries array.
	 */
	UFUNCTION(BlueprintCallable, Category="UDSC|Probability|Resolvers")
	static bool ResolveFromCompiledEntries(
		const TArray<FUDSC_CompiledClimateDayEntry>& CompiledEntries,
		const TArray<FUDSC_WeatherPaletteEntry>& Palette,
		int32 Month,
		int32 Day,
		int32 SlotIndex,
		FUDSC_ResolvedClimateSlotData& OutSlotData);

	/**
	 * Mode C (Binary Cache) with explicit requested granularity mapping/aggregation.
	 */
	static bool ResolveFromCompiledEntriesForGranularity(
		const TArray<FUDSC_CompiledClimateDayEntry>& CompiledEntries,
		const TArray<FUDSC_WeatherPaletteEntry>& Palette,
		int32 Month,
		int32 Day,
		int32 SlotIndex,
		EUDSC_WeatherGranularity RequestedGranularity,
		FUDSC_ResolvedClimateSlotData& OutSlotData);

	// ============================================================================================
	// 3. JSON Parsers (Schema v2 & Legacy v1 Fallback)
	// ============================================================================================

	/**
	 * Parses JSON climate data from string (Schema v2 or Legacy v1 fallback) into parsed data container.
	 */
	UFUNCTION(BlueprintCallable, Category="UDSC|Probability|JSON")
	static bool ParseJsonClimateData(
		const FString& JsonContent,
		FUDSC_ParsedClimateData& OutData,
		FString& OutErrorMessage);

	/**
	 * Parses JSON Schema v2 content specifically into weather IDs and compiled day entries.
	 */
	static bool ParseJSON_SchemaV2(
		const FString& JsonContent,
		TArray<FName>& OutWeatherIds,
		TArray<FUDSC_CompiledClimateDayEntry>& OutCompiledDays,
		FString& OutErrorMessage);

	/**
	 * Parses Legacy v1 JSON content (e.g. Paris 30-year dataset) into weather IDs and compiled day entries.
	 */
	static bool ParseJSON_LegacyV1(
		const FString& JsonContent,
		TArray<FName>& OutWeatherIds,
		TArray<FUDSC_CompiledClimateDayEntry>& OutCompiledDays,
		FString& OutErrorMessage);

	/**
	 * Loads and parses JSON climate data from disk (content-relative or absolute).
	 */
	UFUNCTION(BlueprintCallable, Category="UDSC|Probability|JSON")
	static bool LoadJsonClimateFile(
		const FString& RelativeOrAbsolutePath,
		FUDSC_ParsedClimateData& OutData,
		FString& OutErrorMessage);

	/**
	 * Zero-copy cached loader returning a shared immutable pointer to parsed JSON climate data.
	 */
	static bool LoadJsonClimateFileShared(
		const FString& RelativeOrAbsolutePath,
		TSharedPtr<const FUDSC_ParsedClimateData>& OutSharedData,
		FString& OutErrorMessage);

	/** Clears the process-wide parsed JSON climate cache (safe to call on ShutdownModule or in tests). */
	static void ClearJsonClimateCache();

	// ============================================================================================
	// 4. Markov Chain Probability Sampling Engine
	// ============================================================================================

	/**
	 * Core Markov chain continuity sampler operating on resolved slot distribution.
	 */
	UFUNCTION(BlueprintCallable, Category="UDSC|Probability|Markov")
	static bool SampleWeatherWithContinuity(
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
		float& OutHumidityPercent);

	/**
	 * Convenience overload resolving distribution directly from Profile before Markov sampling.
	 */
	static bool SampleWeatherWithContinuity(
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
		float& OutHumidityPercent);

	/**
	 * Samples weather independently without continuity lock or history.
	 */
	static bool SampleWeatherIndependent(
		const UUDSC_ClimateProfileAsset* Profile,
		int32 Year,
		int32 Month,
		int32 Day,
		int32 SlotIndex,
		int32 SeedSalt,
		FName& OutWeatherPresetId,
		float& OutTemperatureCelsius,
		float& OutHumidityPercent);

	// ============================================================================================
	// 5. Utility & Helper Functions
	// ============================================================================================

	/** Combines an optional world/config base salt with a calendar date into a deterministic per-date seed salt. */
	static int32 BuildDateSeedSalt(const FUDSC_CalendarDate& Date, int32 BaseSeedSalt = 0);

	/** PRNG seed generation formula combining coordinates and stream salt. */
	static uint32 BuildRollSeed(
		int32 SeedSalt,
		int32 Year,
		int32 Month,
		int32 Day,
		int32 SlotIndex,
		int32 StreamSalt);

	/** Converts TimeOfDay (0~2600; >=2400 wraps modulo 24h) and Granularity to a slot index. */
	static int32 GetSlotIndexForTimeOfDay(
		float TimeOfDay,
		EUDSC_WeatherGranularity Granularity);

	/** Converts Month and Day to Gregorian calendar day index (1~366), or INDEX_NONE for invalid Gregorian dates (e.g. Feb 30). */
	static int32 GetCalendarDayIndex(int32 Month, int32 Day);

	/** Clamps a FixedDaysPerMonth calendar day (1~31) to the leap-year Gregorian month maximum (1~29/30/31), or 0 if out of range. */
	static int32 ClampDayForClimateLookup(int32 Month, int32 Day);

	/** Helper to choose a weather ID from an array of IDs and weights. */
	static FName ChooseWeatherIdFromWeights(
		const TArray<FName>& WeatherIds,
		const TArray<float>& Weights,
		FRandomStream& RandomStream,
		FName FallbackWeatherId);

	/** Helper to select a cloudy/foggy bridge weather preset. */
	static FName ChooseCloudBridgeWeather(
		const UUDSC_ClimateProfileAsset* Profile,
		const TArray<FName>& WeatherIds,
		const TArray<float>& BaseWeights,
		float CloudBridgeMultiplier,
		FRandomStream& RandomStream,
		FName FallbackWeatherId);

	/** Checks whether a transition between two families must be bridged via clouds. */
	static bool ShouldBridgeViaCloud(
		EUDSC_WeatherFamily CurrentFamily,
		EUDSC_WeatherFamily TargetFamily,
		bool bAllowAbruptTransition,
		bool bRequireCloudTransition);

	/** Checks if a transition between two families is considered abrupt (e.g. Rain <-> Snow). */
	static bool IsAbruptFamilyTransition(
		EUDSC_WeatherFamily CurrentFamily,
		EUDSC_WeatherFamily TargetFamily);

	/** Returns true if the family is classified as precipitation (Rain, Snow, Storm). */
	static bool IsPrecipitationFamily(EUDSC_WeatherFamily Family);

	/** Returns true if the family is classified as cloud bridge (Cloudy, Fog). */
	static bool IsCloudBridgeFamily(EUDSC_WeatherFamily Family);

	/** Compiles DataTable rows into binary cache entries (used by Editor importer). */
	static bool CompileDataTableToCompiledEntries(
		const UDataTable* DataTable,
		const TArray<FUDSC_WeatherPaletteEntry>& Palette,
		EUDSC_WeatherGranularity Granularity,
		TArray<FUDSC_CompiledClimateDayEntry>& OutCompiledEntries,
		FString& OutErrorMessage);

	/** Compiles JSON text into binary cache entries (used by Editor importer). */
	static bool CompileJsonToCompiledEntries(
		const FString& JsonContent,
		const TArray<FUDSC_WeatherPaletteEntry>& Palette,
		TArray<FUDSC_CompiledClimateDayEntry>& OutCompiledEntries,
		FString& OutErrorMessage);

	/** Remaps parsed JSON day/slot weight arrays from ParsedData.WeatherIds order into Palette order and re-normalizes. */
	static void RemapParsedDaysToPalette(
		const FUDSC_ParsedClimateData& ParsedData,
		const TArray<FUDSC_WeatherPaletteEntry>& Palette,
		TArray<FUDSC_CompiledClimateDayEntry>& OutRemappedDays);
};

typedef UUDSC_WeatherProbabilityEngine FUDSC_WeatherProbabilityEngine;
