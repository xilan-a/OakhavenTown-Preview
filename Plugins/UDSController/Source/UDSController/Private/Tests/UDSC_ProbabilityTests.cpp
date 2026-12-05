// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/UDSC_ClimateProfileAsset.h"
#include "Types/UDSC_ClimateTypes.h"
#include "Solvers/UDSC_WeatherProbabilityEngine.h"
#include "Engine/DataTable.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

// ================================================================================================
// Test 1: Mode A DataTable Hierarchical Fallback Matching
// Priority: (M, D, S) > (M, D, -1) > (M, 0, -1) > (0, 0, -1)
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ProbabilityDataTableFallbackMatchingTest,
	"UDSController.Probability.DataTableFallbackMatching",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ProbabilityDataTableFallbackMatchingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Create transient DataTable with FUDSC_ClimateProbabilityRow
	UDataTable* DataTable = NewObject<UDataTable>(GetTransientPackage());
	TestNotNull(TEXT("Created test DataTable"), DataTable);
	if (!DataTable) return false;

	DataTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();

	// 2. Add 4 test rows representing the 4 hierarchy tiers
	// Tier 4: Global Default (M=0, D=0, S=-1)
	FUDSC_ClimateProbabilityRow GlobalRow;
	GlobalRow.Month = 0;
	GlobalRow.Day = 0;
	GlobalRow.TimeSlot = -1;
	GlobalRow.TemperatureRangeCelsius = FVector2D(10.0f, 20.0f);
	GlobalRow.HumidityRangePercent = FVector2D(50.0f, 60.0f);
	GlobalRow.WeatherWeights.Add(FName(TEXT("GlobalClear")), 10.0f);
	DataTable->AddRow(FName(TEXT("GlobalDefault")), GlobalRow);

	// Tier 3: Month Wildcard (M=7, D=0, S=-1)
	FUDSC_ClimateProbabilityRow MonthRow;
	MonthRow.Month = 7;
	MonthRow.Day = 0;
	MonthRow.TimeSlot = -1;
	MonthRow.TemperatureRangeCelsius = FVector2D(20.0f, 30.0f);
	MonthRow.HumidityRangePercent = FVector2D(40.0f, 50.0f);
	MonthRow.WeatherWeights.Add(FName(TEXT("MonthCloudy")), 20.0f);
	DataTable->AddRow(FName(TEXT("JulyGeneral")), MonthRow);

	// Tier 2: Day Wildcard (M=7, D=15, S=-1)
	FUDSC_ClimateProbabilityRow DayRow;
	DayRow.Month = 7;
	DayRow.Day = 15;
	DayRow.TimeSlot = -1;
	DayRow.TemperatureRangeCelsius = FVector2D(22.0f, 32.0f);
	DayRow.HumidityRangePercent = FVector2D(42.0f, 52.0f);
	DayRow.WeatherWeights.Add(FName(TEXT("DayOvercast")), 30.0f);
	DataTable->AddRow(FName(TEXT("July15General")), DayRow);

	// Tier 1: Exact Slot (M=7, D=15, S=14)
	FUDSC_ClimateProbabilityRow SlotRow;
	SlotRow.Month = 7;
	SlotRow.Day = 15;
	SlotRow.TimeSlot = 14;
	SlotRow.TemperatureRangeCelsius = FVector2D(25.0f, 35.0f);
	SlotRow.HumidityRangePercent = FVector2D(45.0f, 55.0f);
	SlotRow.WeatherWeights.Add(FName(TEXT("SlotRain")), 40.0f);
	DataTable->AddRow(FName(TEXT("July15Slot14")), SlotRow);

	// 3. Test Tier 1: Exact Slot Match (Month 7, Day 15, Slot 14)
	TMap<FName, float> Weights;
	FVector2D TempRange;
	FVector2D HumRange;
	bool bFound = FUDSC_WeatherProbabilityEngine::ResolveModeA_DataTable(
		DataTable, 7, 15, 14, Weights, TempRange, HumRange);
	TestTrue(TEXT("Tier 1 Exact slot resolved"), bFound);
	TestTrue(TEXT("Tier 1 contains SlotRain"), Weights.Contains(FName(TEXT("SlotRain"))));
	TestFalse(TEXT("Tier 1 does not contain DayOvercast"), Weights.Contains(FName(TEXT("DayOvercast"))));
	TestEqual(TEXT("Tier 1 Temperature range matches"), TempRange, FVector2D(25.0f, 35.0f));

	// 4. Test Tier 2: Day Wildcard Fallback (Month 7, Day 15, Slot 8)
	Weights.Empty();
	bFound = FUDSC_WeatherProbabilityEngine::ResolveModeA_DataTable(
		DataTable, 7, 15, 8, Weights, TempRange, HumRange);
	TestTrue(TEXT("Tier 2 Day wildcard resolved"), bFound);
	TestTrue(TEXT("Tier 2 contains DayOvercast"), Weights.Contains(FName(TEXT("DayOvercast"))));
	TestFalse(TEXT("Tier 2 does not contain SlotRain"), Weights.Contains(FName(TEXT("SlotRain"))));
	TestEqual(TEXT("Tier 2 Temperature range matches"), TempRange, FVector2D(22.0f, 32.0f));

	// 5. Test Tier 3: Month Wildcard Fallback (Month 7, Day 20, Slot 14)
	Weights.Empty();
	bFound = FUDSC_WeatherProbabilityEngine::ResolveModeA_DataTable(
		DataTable, 7, 20, 14, Weights, TempRange, HumRange);
	TestTrue(TEXT("Tier 3 Month wildcard resolved"), bFound);
	TestTrue(TEXT("Tier 3 contains MonthCloudy"), Weights.Contains(FName(TEXT("MonthCloudy"))));
	TestFalse(TEXT("Tier 3 does not contain DayOvercast"), Weights.Contains(FName(TEXT("DayOvercast"))));
	TestEqual(TEXT("Tier 3 Temperature range matches"), TempRange, FVector2D(20.0f, 30.0f));

	// 6. Test Tier 4: Global Default Fallback (Month 3, Day 10, Slot 6)
	Weights.Empty();
	bFound = FUDSC_WeatherProbabilityEngine::ResolveModeA_DataTable(
		DataTable, 3, 10, 6, Weights, TempRange, HumRange);
	TestTrue(TEXT("Tier 4 Global default resolved"), bFound);
	TestTrue(TEXT("Tier 4 contains GlobalClear"), Weights.Contains(FName(TEXT("GlobalClear"))));
	TestFalse(TEXT("Tier 4 does not contain MonthCloudy"), Weights.Contains(FName(TEXT("MonthCloudy"))));
	TestEqual(TEXT("Tier 4 Temperature range matches"), TempRange, FVector2D(10.0f, 20.0f));

	// 7. Test Empty / Unresolvable DataTable
	UDataTable* EmptyTable = NewObject<UDataTable>(GetTransientPackage());
	EmptyTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();
	Weights.Empty();
	const bool bEmptyFound = FUDSC_WeatherProbabilityEngine::ResolveModeA_DataTable(
		EmptyTable, 5, 1, 0, Weights, TempRange, HumRange);
	TestFalse(TEXT("Empty DataTable returns false safely"), bEmptyFound);
	TestTrue(TEXT("Empty DataTable weights map is empty"), Weights.IsEmpty());

	return true;
}

// ================================================================================================
// Test 2: Mode B JSON Schema v2 Parsing (Dynamic Palettes, Slots & Ranges)
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ProbabilityJSONSchemaV2ParsingTest,
	"UDSController.Probability.JSONSchemaV2Parsing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ProbabilityJSONSchemaV2ParsingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Construct valid Schema v2 JSON text with 4 custom fantasy weather IDs
	const FString ValidJsonV2 = TEXT(R"json({
		"schema_version": 2,
		"region_name": "Aetheria_Highlands",
		"location": {
			"latitude": 45.5,
			"longitude": 9.2,
			"time_zone": 2.0,
			"use_dst": false
		},
		"granularity": "Period",
		"sample_years": 15,
		"weather_ids": [
			"Aether_Sun",
			"Prismatic_Fog",
			"Mana_Drizzle",
			"Arcane_Storm"
		],
		"entries": [
			{
				"m": 4,
				"d": 1,
				"temp_min": 12.0,
				"temp_max": 24.5,
				"humidity_min": 35.0,
				"humidity_max": 75.0,
				"slots": [
					[0.70, 0.20, 0.10, 0.00],
					[0.50, 0.30, 0.15, 0.05],
					[0.20, 0.20, 0.40, 0.20],
					[0.10, 0.10, 0.30, 0.50]
				]
			},
			{
				"m": 12,
				"d": 25,
				"temp_min": -5.0,
				"temp_max": 3.0,
				"humidity_min": 60.0,
				"humidity_max": 95.0,
				"slots": [
					[0.10, 0.10, 0.20, 0.60]
				]
			}
		]
	})json");

	TArray<FName> WeatherIds;
	TArray<FUDSC_CompiledClimateDayEntry> CompiledDays;
	FString ErrorMessage;

	const bool bParsed = FUDSC_WeatherProbabilityEngine::ParseJSON_SchemaV2(
		ValidJsonV2, WeatherIds, CompiledDays, ErrorMessage);
	TestTrue(TEXT("Schema v2 JSON parsed successfully"), bParsed);
	TestTrue(TEXT("No parse error message"), ErrorMessage.IsEmpty());

	// 2. Verify dynamic weather IDs
	TestEqual(TEXT("Weather IDs count is 4"), WeatherIds.Num(), 4);
	if (WeatherIds.Num() == 4)
	{
		TestEqual(TEXT("Weather 0 is Aether_Sun"), WeatherIds[0], FName(TEXT("Aether_Sun")));
		TestEqual(TEXT("Weather 1 is Prismatic_Fog"), WeatherIds[1], FName(TEXT("Prismatic_Fog")));
		TestEqual(TEXT("Weather 2 is Mana_Drizzle"), WeatherIds[2], FName(TEXT("Mana_Drizzle")));
		TestEqual(TEXT("Weather 3 is Arcane_Storm"), WeatherIds[3], FName(TEXT("Arcane_Storm")));
	}

	// 3. Verify parsed compiled day entries
	TestEqual(TEXT("Compiled days count is 2"), CompiledDays.Num(), 2);
	if (CompiledDays.Num() >= 1)
	{
		const FUDSC_CompiledClimateDayEntry& AprilFirst = CompiledDays[0];
		TestEqual(TEXT("Entry 0 Month is 4"), AprilFirst.Month, 4);
		TestEqual(TEXT("Entry 0 Day is 1"), AprilFirst.Day, 1);
		TestEqual(TEXT("Entry 0 SampleYears is 15"), AprilFirst.SampleYears, 15);
		TestEqual(TEXT("Entry 0 has 4 period slots"), AprilFirst.Slots.Num(), 4);

		if (AprilFirst.Slots.Num() == 4)
		{
			// Slot 0 (Dawn)
			const FUDSC_CompiledClimateSlot& Slot0 = AprilFirst.Slots[0];
			TestEqual(TEXT("Slot 0 Index is 0"), Slot0.SlotIndex, 0);
			TestEqual(TEXT("Slot 0 TemperatureRange is (12, 24.5)"), Slot0.TemperatureRangeCelsius, FVector2D(12.0f, 24.5f));
			TestEqual(TEXT("Slot 0 HumidityRange is (35, 75)"), Slot0.HumidityRangePercent, FVector2D(35.0f, 75.0f));
			TestEqual(TEXT("Slot 0 has 4 normalized weights"), Slot0.NormalizedWeights.Num(), 4);

			float WeightSum = 0.0f;
			for (float W : Slot0.NormalizedWeights) WeightSum += W;
			TestTrue(TEXT("Slot 0 weights normalize to 1.0"), FMath::IsNearlyEqual(WeightSum, 1.0f, KINDA_SMALL_NUMBER));
			TestEqual(TEXT("Slot 0 Aether_Sun weight is 0.70"), Slot0.NormalizedWeights[0], 0.70f);

			// Slot 3 (Night)
			const FUDSC_CompiledClimateSlot& Slot3 = AprilFirst.Slots[3];
			TestEqual(TEXT("Slot 3 Arcane_Storm weight is 0.50"), Slot3.NormalizedWeights[3], 0.50f);
		}
	}

	// 4. Adversarial tests: Invalid JSON, wrong schema version, slot dimension mismatch
	TArray<FName> BadIds;
	TArray<FUDSC_CompiledClimateDayEntry> BadDays;
	FString BadError;

	// Invalid schema version
	const FString BadVersionJson = TEXT(R"json({"schema_version": 99, "weather_ids": ["Sun"], "entries": []})json");
	TestFalse(TEXT("Rejected schema_version 99"),
		FUDSC_WeatherProbabilityEngine::ParseJSON_SchemaV2(BadVersionJson, BadIds, BadDays, BadError));

	// Empty weather IDs
	const FString EmptyIdsJson = TEXT(R"json({"schema_version": 2, "weather_ids": [], "entries": []})json");
	TestFalse(TEXT("Rejected empty weather_ids"),
		FUDSC_WeatherProbabilityEngine::ParseJSON_SchemaV2(EmptyIdsJson, BadIds, BadDays, BadError));

	// Malformed JSON syntax
	const FString BrokenJson = TEXT(R"json({"schema_version": 2, "weather_ids": [)json");
	TestFalse(TEXT("Rejected malformed JSON syntax"),
		FUDSC_WeatherProbabilityEngine::ParseJSON_SchemaV2(BrokenJson, BadIds, BadDays, BadError));

	return true;
}

// ================================================================================================
// Test 3: Mode B Legacy v1 Paris JSON Fallback (13 Weathers, 366 Days, 30 Years)
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ProbabilityLegacyV1ParisJSONFallbackTest,
	"UDSController.Probability.LegacyV1ParisJSONFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ProbabilityLegacyV1ParisJSONFallbackTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Resolve path to Paris_WeatherProbabilities_1996_2025.runtime.json
	const FString JsonRelativePath = TEXT("0_Cooker/Data/Time/Weather/Paris_WeatherProbabilities_1996_2025.runtime.json");
	const FString JsonAbsolutePath = FPaths::ProjectContentDir() / JsonRelativePath;

	TestTrue(TEXT("Legacy Paris JSON file exists on disk"), FPaths::FileExists(JsonAbsolutePath));
	if (!FPaths::FileExists(JsonAbsolutePath)) return false;

	FString JsonContent;
	TestTrue(TEXT("Loaded JSON content to string"), FFileHelper::LoadFileToString(JsonContent, *JsonAbsolutePath));
	TestFalse(TEXT("JSON content is not empty"), JsonContent.IsEmpty());
	if (JsonContent.IsEmpty()) return false;

	// 2. Parse using legacy v1 fallback parser
	TArray<FName> WeatherIds;
	TArray<FUDSC_CompiledClimateDayEntry> CompiledDays;
	FString ErrorMessage;

	const bool bParsed = FUDSC_WeatherProbabilityEngine::ParseJSON_LegacyV1(
		JsonContent, WeatherIds, CompiledDays, ErrorMessage);
	TestTrue(TEXT("Legacy Paris v1 JSON parsed successfully"), bParsed);
	TestTrue(TEXT("No parse error message"), ErrorMessage.IsEmpty());

	// 3. Verify exactly 13 Paris weather presets
	TestEqual(TEXT("Paris dataset exposes exactly 13 weather IDs"), WeatherIds.Num(), 13);
	if (WeatherIds.Num() == 13)
	{
		TestEqual(TEXT("Weather 0 is Clear_Skies"), WeatherIds[0], FName(TEXT("Clear_Skies")));
		TestEqual(TEXT("Weather 1 is Partly_Cloudy"), WeatherIds[1], FName(TEXT("Partly_Cloudy")));
		TestEqual(TEXT("Weather 2 is Cloudy"), WeatherIds[2], FName(TEXT("Cloudy")));
		TestEqual(TEXT("Weather 3 is Overcast"), WeatherIds[3], FName(TEXT("Overcast")));
		TestEqual(TEXT("Weather 4 is Foggy"), WeatherIds[4], FName(TEXT("Foggy")));
		TestEqual(TEXT("Weather 5 is Rain_Light"), WeatherIds[5], FName(TEXT("Rain_Light")));
		TestEqual(TEXT("Weather 6 is Rain"), WeatherIds[6], FName(TEXT("Rain")));
		TestEqual(TEXT("Weather 7 is Rain_Thunderstorm"), WeatherIds[7], FName(TEXT("Rain_Thunderstorm")));
		TestEqual(TEXT("Weather 8 is Snow_Light"), WeatherIds[8], FName(TEXT("Snow_Light")));
		TestEqual(TEXT("Weather 9 is Snow"), WeatherIds[9], FName(TEXT("Snow")));
		TestEqual(TEXT("Weather 10 is Snow_Blizzard"), WeatherIds[10], FName(TEXT("Snow_Blizzard")));
		TestEqual(TEXT("Weather 11 is Sand_Dust_Calm"), WeatherIds[11], FName(TEXT("Sand_Dust_Calm")));
		TestEqual(TEXT("Weather 12 is Sand_Dust_Storm"), WeatherIds[12], FName(TEXT("Sand_Dust_Storm")));
	}

	// 4. Verify 366 total days (full leap year coverage)
	TestEqual(TEXT("Paris dataset contains all 366 days"), CompiledDays.Num(), 366);

	// 5. Verify Leap Year February 29 is present
	const FUDSC_CompiledClimateDayEntry* Feb29Entry = CompiledDays.FindByPredicate(
		[](const FUDSC_CompiledClimateDayEntry& Entry) { return Entry.Month == 2 && Entry.Day == 29; });
	TestNotNull(TEXT("February 29 entry is present"), Feb29Entry);
	if (Feb29Entry)
	{
		TestEqual(TEXT("Feb 29 has 8 sample years (leap years in 1996-2025)"), Feb29Entry->SampleYears, 8);
		TestTrue(TEXT("Feb 29 has slots"), Feb29Entry->Slots.Num() > 0);
	}

	// 6. Verify Midsummer July 7 distribution normalization
	const FUDSC_CompiledClimateDayEntry* July7Entry = CompiledDays.FindByPredicate(
		[](const FUDSC_CompiledClimateDayEntry& Entry) { return Entry.Month == 7 && Entry.Day == 7; });
	TestNotNull(TEXT("July 7 entry is present"), July7Entry);
	if (July7Entry)
	{
		TestEqual(TEXT("July 7 has 30 sample years"), July7Entry->SampleYears, 30);
	}
	if (July7Entry && July7Entry->Slots.Num() > 0)
	{
		for (int32 SlotIdx = 0; SlotIdx < July7Entry->Slots.Num(); ++SlotIdx)
		{
			const FUDSC_CompiledClimateSlot& Slot = July7Entry->Slots[SlotIdx];
			TestEqual(TEXT("Slot contains 13 weather weights"), Slot.NormalizedWeights.Num(), 13);

			float Sum = 0.0f;
			for (float W : Slot.NormalizedWeights) Sum += W;
			TestTrue(*FString::Printf(TEXT("July 7 slot %d weights normalize to 1.0"), SlotIdx),
				FMath::IsNearlyEqual(Sum, 1.0f, KINDA_SMALL_NUMBER));
		}
	}

	return true;
}

// ================================================================================================
// Test 4: Mode C Baked Binary Cache Direct Array Sampling
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ProbabilityCompiledBinaryCacheSamplingTest,
	"UDSController.Probability.CompiledBinaryCacheSampling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ProbabilityCompiledBinaryCacheSamplingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Create transient ClimateProfileAsset with BakedAssetData
	UUDSC_ClimateProfileAsset* Profile = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created test ClimateProfileAsset"), Profile);
	if (!Profile) return false;

	Profile->SourceType = EUDSC_ClimateSourceType::BakedAssetData;
	Profile->Granularity = EUDSC_WeatherGranularity::Hourly;

	// 2. Populate Palette
	FUDSC_WeatherPaletteEntry EntryClear;
	EntryClear.WeatherPresetId = FName(TEXT("Clear_Skies"));
	EntryClear.Family = EUDSC_WeatherFamily::Clear;
	Profile->WeatherPalette.Add(EntryClear);

	FUDSC_WeatherPaletteEntry EntryCloudy;
	EntryCloudy.WeatherPresetId = FName(TEXT("Cloudy"));
	EntryCloudy.Family = EUDSC_WeatherFamily::Cloudy;
	Profile->WeatherPalette.Add(EntryCloudy);

	FUDSC_WeatherPaletteEntry EntryRain;
	EntryRain.WeatherPresetId = FName(TEXT("Rain_Light"));
	EntryRain.Family = EUDSC_WeatherFamily::Rain;
	EntryRain.bCountsAsRainForGameplay = true;
	Profile->WeatherPalette.Add(EntryRain);

	// 3. Populate CompiledEntries
	FUDSC_CompiledClimateDayEntry DayJune15;
	DayJune15.Month = 6;
	DayJune15.Day = 15;
	DayJune15.SampleYears = 25;

	// Slot 0: 100% Clear_Skies
	FUDSC_CompiledClimateSlot Slot0;
	Slot0.SlotIndex = 0;
	Slot0.TemperatureRangeCelsius = FVector2D(15.0f, 22.0f);
	Slot0.HumidityRangePercent = FVector2D(60.0f, 75.0f);
	Slot0.NormalizedWeights = { 1.0f, 0.0f, 0.0f };
	DayJune15.Slots.Add(Slot0);

	// Slot 12: 100% Rain_Light
	FUDSC_CompiledClimateSlot Slot12;
	Slot12.SlotIndex = 12;
	Slot12.TemperatureRangeCelsius = FVector2D(24.0f, 31.0f);
	Slot12.HumidityRangePercent = FVector2D(40.0f, 55.0f);
	Slot12.NormalizedWeights = { 0.0f, 0.0f, 1.0f };
	DayJune15.Slots.Add(Slot12);

	// Slot 18: 80% Cloudy, 20% Clear_Skies
	FUDSC_CompiledClimateSlot Slot18;
	Slot18.SlotIndex = 18;
	Slot18.TemperatureRangeCelsius = FVector2D(20.0f, 26.0f);
	Slot18.HumidityRangePercent = FVector2D(50.0f, 65.0f);
	Slot18.NormalizedWeights = { 0.2f, 0.8f, 0.0f };
	DayJune15.Slots.Add(Slot18);

	Profile->CompiledEntries.Add(DayJune15);

	TestTrue(TEXT("Profile reports HasCompiledData true"), Profile->HasCompiledData());
	TestNotNull(TEXT("FindCompiledDay resolves June 15"), Profile->FindCompiledDay(6, 15));

	// 4. Sample Slot 0 (100% Clear_Skies)
	FName ChosenPreset = NAME_None;
	float OutTemp = 0.0f;
	float OutHum = 0.0f;
	bool bSampled = FUDSC_WeatherProbabilityEngine::SampleWeatherIndependent(
		Profile, 2026, 6, 15, 0, 12345, ChosenPreset, OutTemp, OutHum);
	TestTrue(TEXT("Sampled Slot 0 successfully"), bSampled);
	TestEqual(TEXT("Slot 0 returns Clear_Skies"), ChosenPreset, FName(TEXT("Clear_Skies")));
	TestTrue(TEXT("Slot 0 temperature within range [15, 22]"), OutTemp >= 15.0f && OutTemp <= 22.0f);
	TestTrue(TEXT("Slot 0 humidity within range [60, 75]"), OutHum >= 60.0f && OutHum <= 75.0f);
	TestFalse(TEXT("Slot 0 is not rainy"), Profile->IsRainyWeatherPreset(ChosenPreset));

	// 5. Sample Slot 12 (100% Rain_Light)
	bSampled = FUDSC_WeatherProbabilityEngine::SampleWeatherIndependent(
		Profile, 2026, 6, 15, 12, 12345, ChosenPreset, OutTemp, OutHum);
	TestTrue(TEXT("Sampled Slot 12 successfully"), bSampled);
	TestEqual(TEXT("Slot 12 returns Rain_Light"), ChosenPreset, FName(TEXT("Rain_Light")));
	TestTrue(TEXT("Slot 12 temperature within range [24, 31]"), OutTemp >= 24.0f && OutTemp <= 31.0f);
	TestTrue(TEXT("Slot 12 rainy humidity adjusted into [55, 100]"), OutHum >= 55.0f && OutHum <= 100.0f);
	TestTrue(TEXT("Slot 12 is rainy gameplay weather"), Profile->IsRainyWeatherPreset(ChosenPreset));

	// 6. Test Uncompiled Day Fallback (Month 1, Day 1)
	ChosenPreset = NAME_None;
	bSampled = FUDSC_WeatherProbabilityEngine::SampleWeatherIndependent(
		Profile, 2026, 1, 1, 0, 12345, ChosenPreset, OutTemp, OutHum);
	TestTrue(TEXT("Uncompiled date falls back safely"), bSampled);
	TestEqual(TEXT("Uncompiled date returns default palette preset"), ChosenPreset, Profile->GetDefaultWeatherPresetId());

	// 7. Test Out-of-bounds Slot Index (Slot 99)
	ChosenPreset = NAME_None;
	bSampled = FUDSC_WeatherProbabilityEngine::SampleWeatherIndependent(
		Profile, 2026, 6, 15, 99, 12345, ChosenPreset, OutTemp, OutHum);
	TestTrue(TEXT("Out-of-bounds slot handled safely"), bSampled);
	TestFalse(TEXT("Resolved preset is not None"), ChosenPreset.IsNone());

	return true;
}

// ================================================================================================
// Test 5: Markov Continuity Duration Lock (0 < ConsecutiveSlots < MinStableSlots -> 100% Certainty)
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ProbabilityMarkovDurationLockTest,
	"UDSController.Probability.MarkovDurationLock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ProbabilityMarkovDurationLockTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Create Profile with Continuity Rules
	UUDSC_ClimateProfileAsset* Profile = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created test Profile"), Profile);
	if (!Profile) return false;

	Profile->SourceType = EUDSC_ClimateSourceType::BakedAssetData;
	Profile->ContinuityRules.bEnableWeatherContinuity = true;
	Profile->ContinuityRules.DryMinSlots = 4;
	Profile->ContinuityRules.PrecipitationMinSlots = 4;
	Profile->ContinuityRules.SoftMaxSlots = 12;
	Profile->ContinuityRules.AbruptChangeChance = 0.0f;
	Profile->ContinuityRules.bRequireCloudTransitionForPrecipitation = false;

	// Palette: Clear (0), Rain (1), Cloudy (2)
	FUDSC_WeatherPaletteEntry EntryClear;
	EntryClear.WeatherPresetId = FName(TEXT("Clear_Skies"));
	EntryClear.Family = EUDSC_WeatherFamily::Clear;
	Profile->WeatherPalette.Add(EntryClear);

	FUDSC_WeatherPaletteEntry EntryRain;
	EntryRain.WeatherPresetId = FName(TEXT("Rain_Light"));
	EntryRain.Family = EUDSC_WeatherFamily::Rain;
	Profile->WeatherPalette.Add(EntryRain);

	FUDSC_WeatherPaletteEntry EntryCloudy;
	EntryCloudy.WeatherPresetId = FName(TEXT("Cloudy"));
	EntryCloudy.Family = EUDSC_WeatherFamily::Cloudy;
	Profile->WeatherPalette.Add(EntryCloudy);

	// Setup Date where historical distribution is 100% Rain_Light
	FUDSC_CompiledClimateDayEntry DayEntry;
	DayEntry.Month = 5;
	DayEntry.Day = 10;
	FUDSC_CompiledClimateSlot Slot100Rain;
	Slot100Rain.SlotIndex = 0;
	Slot100Rain.NormalizedWeights = { 0.0f, 1.0f, 0.0f }; // 100% Rain_Light, 0% Clear_Skies
	DayEntry.Slots.Add(Slot100Rain);
	Profile->CompiledEntries.Add(DayEntry);

	// 2. Test Dry Duration Lock (Current = Clear_Skies, MinStableSlots = 4)
	for (int32 Slots = 1; Slots < 4; ++Slots)
	{
		FName RolledWeather = NAME_None;
		float Temp = 0.0f;
		float Hum = 0.0f;

		const bool bOk = FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
			Profile,
			2026, 5, 10, 0,
			9999 + Slots,
			FName(TEXT("Clear_Skies")),
			Slots,
			false, // bForceIndependentRoll = false
			RolledWeather,
			Temp,
			Hum);

		TestTrue(*FString::Printf(TEXT("Sample succeeded for ConsecutiveSlots=%d"), Slots), bOk);
		TestEqual(*FString::Printf(TEXT("Clear weather locked at ConsecutiveSlots=%d (100%% certainty)"), Slots),
			RolledWeather, FName(TEXT("Clear_Skies")));
	}

	// 3. Test Lock Expiry at ConsecutiveSlots = 4 (DryMinSlots reached)
	{
		FName RolledWeather = NAME_None;
		float Temp = 0.0f;
		float Hum = 0.0f;

		const bool bOk = FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
			Profile,
			2026, 5, 10, 0,
			77777,
			FName(TEXT("Clear_Skies")),
			4, // ConsecutiveSlots == DryMinSlots
			false,
			RolledWeather,
			Temp,
			Hum);

		TestTrue(TEXT("Sample succeeded when duration lock expires"), bOk);
		TestEqual(TEXT("Weather transitions to Rain_Light once duration lock expires"),
			RolledWeather, FName(TEXT("Rain_Light")));
	}

	// 4. Test Forced Independent Roll Override
	{
		FName RolledWeather = NAME_None;
		float Temp = 0.0f;
		float Hum = 0.0f;

		const bool bOk = FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
			Profile,
			2026, 5, 10, 0,
			11111,
			FName(TEXT("Clear_Skies")),
			2,
			true, // bForceIndependentRoll = true
			RolledWeather,
			Temp,
			Hum);

		TestTrue(TEXT("Sample succeeded for forced independent roll"), bOk);
		TestEqual(TEXT("Forced independent roll ignores duration lock and selects historical Rain_Light"),
			RolledWeather, FName(TEXT("Rain_Light")));
	}

	return true;
}

// ================================================================================================
// Test 6: Cloud Bridging Transition (Clear <-> Rain Intercepted and Bridged via Cloudy/Fog)
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ProbabilityCloudBridgingTransitionTest,
	"UDSController.Probability.CloudBridgingTransition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ProbabilityCloudBridgingTransitionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Create Profile with Cloud Bridging enabled
	UUDSC_ClimateProfileAsset* Profile = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created test Profile"), Profile);
	if (!Profile) return false;

	Profile->SourceType = EUDSC_ClimateSourceType::BakedAssetData;
	Profile->ContinuityRules.bEnableWeatherContinuity = true;
	Profile->ContinuityRules.DryMinSlots = 1;
	Profile->ContinuityRules.PrecipitationMinSlots = 1;
	Profile->ContinuityRules.bRequireCloudTransitionForPrecipitation = true;
	Profile->ContinuityRules.AbruptChangeChance = 0.0f;
	Profile->ContinuityRules.CloudBridgeWeightMultiplier = 25.0f;

	// Palette: Clear (0), Rain (1), Cloudy (2), Foggy (3), Snow (4)
	FUDSC_WeatherPaletteEntry EntryClear;
	EntryClear.WeatherPresetId = FName(TEXT("Clear_Skies"));
	EntryClear.Family = EUDSC_WeatherFamily::Clear;
	Profile->WeatherPalette.Add(EntryClear);

	FUDSC_WeatherPaletteEntry EntryRain;
	EntryRain.WeatherPresetId = FName(TEXT("Rain_Light"));
	EntryRain.Family = EUDSC_WeatherFamily::Rain;
	EntryRain.bCountsAsRainForGameplay = true;
	Profile->WeatherPalette.Add(EntryRain);

	FUDSC_WeatherPaletteEntry EntryCloudy;
	EntryCloudy.WeatherPresetId = FName(TEXT("Cloudy"));
	EntryCloudy.Family = EUDSC_WeatherFamily::Cloudy;
	Profile->WeatherPalette.Add(EntryCloudy);

	FUDSC_WeatherPaletteEntry EntryFoggy;
	EntryFoggy.WeatherPresetId = FName(TEXT("Foggy"));
	EntryFoggy.Family = EUDSC_WeatherFamily::Fog;
	Profile->WeatherPalette.Add(EntryFoggy);

	FUDSC_WeatherPaletteEntry EntryRainHeavy;
	EntryRainHeavy.WeatherPresetId = FName(TEXT("Rain_Heavy"));
	EntryRainHeavy.Family = EUDSC_WeatherFamily::Rain;
	EntryRainHeavy.bCountsAsRainForGameplay = true;
	Profile->WeatherPalette.Add(EntryRainHeavy);

	// Setup Day: Base distribution wants 90% Rain_Light, 10% Cloudy, 0% Clear
	FUDSC_CompiledClimateDayEntry DayEntry;
	DayEntry.Month = 8;
	DayEntry.Day = 20;

	FUDSC_CompiledClimateSlot SlotClearToRain;
	SlotClearToRain.SlotIndex = 0;
	SlotClearToRain.NormalizedWeights = { 0.0f, 0.90f, 0.10f, 0.0f, 0.0f }; // Heavy Rain desire
	DayEntry.Slots.Add(SlotClearToRain);

	// Slot 1: Base distribution wants 90% Clear_Skies, 10% Cloudy, 0% Rain
	FUDSC_CompiledClimateSlot SlotRainToClear;
	SlotRainToClear.SlotIndex = 1;
	SlotRainToClear.NormalizedWeights = { 0.90f, 0.0f, 0.10f, 0.0f, 0.0f }; // Clear desire
	DayEntry.Slots.Add(SlotRainToClear);

	Profile->CompiledEntries.Add(DayEntry);

	// 2. Test Clear -> Rain Direct Jump Interception
	{
		FName RolledWeather = NAME_None;
		float Temp = 0.0f;
		float Hum = 0.0f;

		const bool bOk = FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
			Profile,
			2026, 8, 20, 0,
			45678,
			FName(TEXT("Clear_Skies")),
			1,
			false,
			RolledWeather,
			Temp,
			Hum);

		TestTrue(TEXT("Sample succeeded for Clear->Rain transition"), bOk);
		TestNotEqual(TEXT("Direct Clear->Rain transition was intercepted"),
			RolledWeather, FName(TEXT("Rain_Light")));

		const EUDSC_WeatherFamily RolledFamily = Profile->FindFamily(RolledWeather);
		TestTrue(TEXT("Bridged weather family is Cloudy or Fog"),
			RolledFamily == EUDSC_WeatherFamily::Cloudy || RolledFamily == EUDSC_WeatherFamily::Fog);
	}

	// 3. Test Rain -> Clear Direct Jump Interception
	{
		FName RolledWeather = NAME_None;
		float Temp = 0.0f;
		float Hum = 0.0f;

		const bool bOk = FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
			Profile,
			2026, 8, 20, 1,
			87654,
			FName(TEXT("Rain_Light")),
			1,
			false,
			RolledWeather,
			Temp,
			Hum);

		TestTrue(TEXT("Sample succeeded for Rain->Clear transition"), bOk);
		TestNotEqual(TEXT("Direct Rain->Clear transition was intercepted"),
			RolledWeather, FName(TEXT("Clear_Skies")));

		const EUDSC_WeatherFamily RolledFamily = Profile->FindFamily(RolledWeather);
		TestTrue(TEXT("Bridged weather family is Cloudy or Fog"),
			RolledFamily == EUDSC_WeatherFamily::Cloudy || RolledFamily == EUDSC_WeatherFamily::Fog);
	}

	// 4. Test Same-Family Non-Interception (Rain_Light -> Rain_Heavy)
	{
		DayEntry.Slots[0].NormalizedWeights = { 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
		Profile->CompiledEntries[0] = DayEntry;

		FName RolledWeather = NAME_None;
		float Temp = 0.0f;
		float Hum = 0.0f;

		const bool bOk = FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
			Profile,
			2026, 8, 20, 0,
			33333,
			FName(TEXT("Rain_Light")),
			1,
			false,
			RolledWeather,
			Temp,
			Hum);

		TestTrue(TEXT("Sample succeeded for same-family transition"), bOk);
		TestEqual(TEXT("Same-family transition (Rain_Light -> Rain_Heavy) is NOT intercepted"),
			RolledWeather, FName(TEXT("Rain_Heavy")));
	}

	// 5. Test Abrupt Chance Bypass (AbruptChangeChance = 1.0f allows direct jump)
	{
		Profile->ContinuityRules.AbruptChangeChance = 1.0f;
		DayEntry.Slots[0].NormalizedWeights = { 0.0f, 1.0f, 0.0f, 0.0f, 0.0f }; // 100% Rain_Light
		Profile->CompiledEntries[0] = DayEntry;

		FName RolledWeather = NAME_None;
		float Temp = 0.0f;
		float Hum = 0.0f;

		const bool bOk = FUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(
			Profile,
			2026, 8, 20, 0,
			55555,
			FName(TEXT("Clear_Skies")),
			1,
			false,
			RolledWeather,
			Temp,
			Hum);

		TestTrue(TEXT("Sample succeeded when abrupt change allowed"), bOk);
		TestEqual(TEXT("Abrupt chance allows direct Clear->Rain transition without bridging"),
			RolledWeather, FName(TEXT("Rain_Light")));
	}

	return true;
}

// ================================================================================================
// Test 7: Regressions for [CRIT-07], [MAJ-13..19], [MIN-11..12], [SUG-06]
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_ProbabilityRegressionsTest,
	"UDSController.Probability.RegressionsCrit07AndMaj13To19",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_ProbabilityRegressionsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. [CRIT-07] Wrong RowStruct DataTable safely rejected without UB/crash
	{
		UDataTable* WrongTable = NewObject<UDataTable>(GetTransientPackage());
		WrongTable->RowStruct = FTableRowBase::StaticStruct();
		FTableRowBase DummyRow;
		WrongTable->AddRow(FName(TEXT("BadRow")), DummyRow);

		TMap<FName, float> Weights;
		FVector2D TempRange, HumRange;
		TestFalse(TEXT("[CRIT-07] ResolveModeA_DataTable rejects non-FUDSC_ClimateProbabilityRow DataTable"),
			UUDSC_WeatherProbabilityEngine::ResolveModeA_DataTable(WrongTable, 1, 1, 0, Weights, TempRange, HumRange));

		TArray<FUDSC_WeatherPaletteEntry> Palette;
		FUDSC_WeatherPaletteEntry E; E.WeatherPresetId = FName(TEXT("Clear_Skies")); Palette.Add(E);
		TArray<FUDSC_CompiledClimateDayEntry> OutEntries;
		FString Err;
		TestFalse(TEXT("[CRIT-07] CompileDataTableToCompiledEntries rejects wrong RowStruct"),
			UUDSC_WeatherProbabilityEngine::CompileDataTableToCompiledEntries(WrongTable, Palette, EUDSC_WeatherGranularity::Daily, OutEntries, Err));
	}

	// 2. [MIN-12] 6-tier DataTable fallback includes (Month, 0, TimeSlot) and (0, 0, TimeSlot)
	{
		UDataTable* Table = NewObject<UDataTable>(GetTransientPackage());
		Table->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();

		FUDSC_ClimateProbabilityRow GlobalAny; GlobalAny.Month = 0; GlobalAny.Day = 0; GlobalAny.TimeSlot = -1;
		GlobalAny.WeatherWeights.Add(FName(TEXT("GlobalAny")), 1.0f);
		Table->AddRow(FName(TEXT("R_GlobalAny")), GlobalAny);

		FUDSC_ClimateProbabilityRow GlobalSlot; GlobalSlot.Month = 0; GlobalSlot.Day = 0; GlobalSlot.TimeSlot = 14;
		GlobalSlot.WeatherWeights.Add(FName(TEXT("GlobalSlot14")), 1.0f);
		Table->AddRow(FName(TEXT("R_GlobalSlot")), GlobalSlot);

		FUDSC_ClimateProbabilityRow MonthAny; MonthAny.Month = 7; MonthAny.Day = 0; MonthAny.TimeSlot = -1;
		MonthAny.WeatherWeights.Add(FName(TEXT("JulyAny")), 1.0f);
		Table->AddRow(FName(TEXT("R_MonthAny")), MonthAny);

		FUDSC_ClimateProbabilityRow MonthSlot; MonthSlot.Month = 7; MonthSlot.Day = 0; MonthSlot.TimeSlot = 14;
		MonthSlot.WeatherWeights.Add(FName(TEXT("JulySlot14")), 1.0f);
		Table->AddRow(FName(TEXT("R_MonthSlot")), MonthSlot);

		TMap<FName, float> Weights;
		FVector2D TempRange, HumRange;
		TestTrue(TEXT("(7, 12, 14) resolves"), UUDSC_WeatherProbabilityEngine::ResolveModeA_DataTable(Table, 7, 12, 14, Weights, TempRange, HumRange));
		TestTrue(TEXT("(7, 12, 14) matches (7, 0, 14) over (7, 0, -1)"), Weights.Contains(FName(TEXT("JulySlot14"))));

		TestTrue(TEXT("(3, 12, 14) resolves"), UUDSC_WeatherProbabilityEngine::ResolveModeA_DataTable(Table, 3, 12, 14, Weights, TempRange, HumRange));
		TestTrue(TEXT("(3, 12, 14) matches (0, 0, 14) over (0, 0, -1)"), Weights.Contains(FName(TEXT("GlobalSlot14"))));
	}

	// 3. [MAJ-14] Late-night 2400..2600 wraps modulo 24
	{
		TestEqual(TEXT("2400 Hourly wraps to slot 0"), UUDSC_WeatherProbabilityEngine::GetSlotIndexForTimeOfDay(2400.0f, EUDSC_WeatherGranularity::Hourly), 0);
		TestEqual(TEXT("2530 Hourly wraps to slot 1"), UUDSC_WeatherProbabilityEngine::GetSlotIndexForTimeOfDay(2530.0f, EUDSC_WeatherGranularity::Hourly), 1);
		TestEqual(TEXT("2600 Hourly wraps to slot 2"), UUDSC_WeatherProbabilityEngine::GetSlotIndexForTimeOfDay(2600.0f, EUDSC_WeatherGranularity::Hourly), 2);
		TestEqual(TEXT("2530 Period wraps to slot 0"), UUDSC_WeatherProbabilityEngine::GetSlotIndexForTimeOfDay(2530.0f, EUDSC_WeatherGranularity::Period), 0);
	}

	// 4. [MAJ-13] Granularity aggregation across Daily / Period / Hourly
	{
		UUDSC_ClimateProfileAsset* Profile = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
		Profile->SourceType = EUDSC_ClimateSourceType::BakedAssetData;
		FUDSC_WeatherPaletteEntry EClear; EClear.WeatherPresetId = FName(TEXT("Clear_Skies")); EClear.Family = EUDSC_WeatherFamily::Clear;
		FUDSC_WeatherPaletteEntry ERain; ERain.WeatherPresetId = FName(TEXT("Rain")); ERain.Family = EUDSC_WeatherFamily::Rain;
		Profile->WeatherPalette = { EClear, ERain };

		// 24 hourly slots: hours 0..5 = 100% Clear, hours 6..11 = 100% Clear, hours 12..17 = 100% Rain, hours 18..23 = 100% Clear
		FUDSC_CompiledClimateDayEntry Day24;
		Day24.Month = 6;
		Day24.Day = 10;
		for (int32 H = 0; H < 24; ++H)
		{
			FUDSC_CompiledClimateSlot S;
			S.SlotIndex = H;
			S.NormalizedWeights = (H >= 12 && H <= 17) ? TArray<float>{ 0.0f, 1.0f } : TArray<float>{ 1.0f, 0.0f };
			Day24.Slots.Add(S);
		}
		Profile->CompiledEntries = { Day24 };

		// Daily query must return 75% Clear / 25% Rain (NOT midnight slot 0's 100% Clear)
		Profile->Granularity = EUDSC_WeatherGranularity::Daily;
		FUDSC_ResolvedClimateSlotData DailySlot;
		TestTrue(TEXT("Daily query resolved"), UUDSC_WeatherProbabilityEngine::ResolveSlotDistribution(Profile, 6, 10, 0, DailySlot));
		TestNearlyEqual(TEXT("Daily aggregates full day Clear=0.75"), DailySlot.BaseWeights[0], 0.75f, 0.001f);
		TestNearlyEqual(TEXT("Daily aggregates full day Rain=0.25"), DailySlot.BaseWeights[1], 0.25f, 0.001f);

		// Period query slot 2 (Afternoon, hours 12..17) must return 100% Rain (NOT hour 2's 100% Clear)
		Profile->Granularity = EUDSC_WeatherGranularity::Period;
		FUDSC_ResolvedClimateSlotData PeriodSlot2;
		TestTrue(TEXT("Period slot 2 resolved"), UUDSC_WeatherProbabilityEngine::ResolveSlotDistribution(Profile, 6, 10, 2, PeriodSlot2));
		TestNearlyEqual(TEXT("Period slot 2 aggregates hours 12..17 Rain=1.0"), PeriodSlot2.BaseWeights[1], 1.0f, 0.001f);

		// 4-period source queried at Hourly hour 14 must map to Period 2 (100% Rain)
		FUDSC_CompiledClimateDayEntry Day4;
		Day4.Month = 6;
		Day4.Day = 11;
		for (int32 P = 0; P < 4; ++P)
		{
			FUDSC_CompiledClimateSlot S;
			S.SlotIndex = P;
			S.NormalizedWeights = (P == 2) ? TArray<float>{ 0.0f, 1.0f } : TArray<float>{ 1.0f, 0.0f };
			Day4.Slots.Add(S);
		}
		Profile->CompiledEntries.Add(Day4);
		Profile->Granularity = EUDSC_WeatherGranularity::Hourly;
		FUDSC_ResolvedClimateSlotData HourlyFromPeriod;
		TestTrue(TEXT("Hourly query against 4-period source resolved"), UUDSC_WeatherProbabilityEngine::ResolveSlotDistribution(Profile, 6, 11, 14, HourlyFromPeriod));
		TestNearlyEqual(TEXT("Hour 14 maps to period 2 Rain=1.0"), HourlyFromPeriod.BaseWeights[1], 1.0f, 0.001f);
	}

	// 5. [MAJ-15] Snow included in PrecipitationTendency + SeedSalt support, [MAJ-16] FixedDays Feb 30 & Feb 29->28, [MAJ-18] Unified Snow temp <= 0.5C across branches & empty compiled fallback, [MIN-11] GetDefaultWeatherPresetId skips NAME_None
	{
		UUDSC_ClimateProfileAsset* Profile = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
		Profile->SourceType = EUDSC_ClimateSourceType::BakedAssetData;
		Profile->Granularity = EUDSC_WeatherGranularity::Hourly;
		Profile->ContinuityRules.bEnableWeatherContinuity = true;
		Profile->ContinuityRules.PrecipitationMinSlots = 4;
		Profile->ContinuityRules.bRequireCloudTransitionForPrecipitation = false;

		FUDSC_WeatherPaletteEntry EmptyLead; EmptyLead.WeatherPresetId = NAME_None;
		FUDSC_WeatherPaletteEntry ESnow; ESnow.WeatherPresetId = FName(TEXT("Snow")); ESnow.Family = EUDSC_WeatherFamily::Snow; ESnow.bCountsAsRainForGameplay = false;
		FUDSC_WeatherPaletteEntry EClear; EClear.WeatherPresetId = FName(TEXT("Clear_Skies")); EClear.Family = EUDSC_WeatherFamily::Clear;
		Profile->WeatherPalette = { EmptyLead, ESnow, EClear };

		TestEqual(TEXT("[MIN-11] GetDefaultWeatherPresetId skips leading NAME_None"), Profile->GetDefaultWeatherPresetId(), FName(TEXT("Snow")));

		FUDSC_CompiledClimateDayEntry Feb28;
		Feb28.Month = 2;
		Feb28.Day = 28;
		FUDSC_CompiledClimateSlot SnowSlot;
		SnowSlot.SlotIndex = 8;
		SnowSlot.TemperatureRangeCelsius = FVector2D(4.0f, 10.0f);
		SnowSlot.HumidityRangePercent = FVector2D(40.0f, 50.0f);
		SnowSlot.NormalizedWeights = { 0.0f, 1.0f, 0.0f }; // 100% Snow
		Feb28.Slots.Add(SnowSlot);

		FUDSC_CompiledClimateDayEntry EmptyDay;
		EmptyDay.Month = 3;
		EmptyDay.Day = 5;
		// EmptyDay has 0 slots -> ResolveFromCompiledEntries must return false!

		Profile->CompiledEntries = { Feb28, EmptyDay };

		// [MAJ-16] Strict Gregorian validation rejects invalid Feb 30 in direct lookups, while Feb 29 -> Feb 28 fallback and FixedDays forecast clamping succeed
		TestNull(TEXT("FindCompiledDay rejects invalid Gregorian Feb 30"), Profile->FindCompiledDay(2, 30));
		TestNotNull(TEXT("FindCompiledDay falls back Feb 29 -> Feb 28"), Profile->FindCompiledDay(2, 29));

		FUDSC_ResolvedClimateSlotData Feb29Dist;
		TestTrue(TEXT("[MAJ-16] ResolveFromCompiledEntries falls back Feb 29 -> Feb 28"),
			UUDSC_WeatherProbabilityEngine::ResolveFromCompiledEntries(Profile->CompiledEntries, Profile->WeatherPalette, 2, 29, 8, Feb29Dist));

		FUDSC_ResolvedClimateSlotData Feb30Dist;
		TestFalse(TEXT("ResolveSlotDistribution rejects invalid Gregorian Feb 30"),
			UUDSC_WeatherProbabilityEngine::ResolveSlotDistribution(Profile, 2, 30, 8, Feb30Dist));
		FName InvalidFeb30Weather = NAME_None;
		float InvalidTemp = 0.0f, InvalidHum = 0.0f;
		TestFalse(TEXT("EvaluateWeatherForTimeOfDay rejects invalid Gregorian Feb 30"),
			UUDSC_WeatherProbabilityEngine::EvaluateWeatherForTimeOfDay(
				Profile, 2026, 2, 30, 800.0f, Profile->Granularity, 123, NAME_None, 0, true, InvalidFeb30Weather, InvalidTemp, InvalidHum));

		const int32 ClampedFeb30 = UUDSC_WeatherProbabilityEngine::ClampDayForClimateLookup(2, 30);
		TestEqual(TEXT("[MAJ-16] ClampDayForClimateLookup(2, 30) returns 29"), ClampedFeb30, 29);
		TestTrue(TEXT("[MAJ-16] Clamped FixedDays Feb 30 resolves via Feb 29 -> Feb 28 fallback"),
			UUDSC_WeatherProbabilityEngine::ResolveSlotDistribution(Profile, 2, ClampedFeb30, 8, Feb30Dist));

		FUDSC_WeatherForecastSummary FixedFeb30Forecast;
		TestTrue(TEXT("[MAJ-16] CalculateForecastSummary supports FixedDaysPerMonth Feb 30 via climate clamp"),
			UUDSC_WeatherProbabilityEngine::CalculateForecastSummary(Profile, FUDSC_CalendarDate{ 2026, 2, 30, 29, NAME_None, false }, false, NAME_None, FixedFeb30Forecast));

		// [MAJ-18] Empty compiled day returns false directly so fallback triggers cleanly
		FUDSC_ResolvedClimateSlotData EmptyDist;
		TestFalse(TEXT("[MAJ-18] ResolveFromCompiledEntries returns false on empty slots"),
			UUDSC_WeatherProbabilityEngine::ResolveFromCompiledEntries(Profile->CompiledEntries, Profile->WeatherPalette, 3, 5, 0, EmptyDist));

		// [MAJ-15] Forecast PrecipitationTendency includes Snow
		FUDSC_WeatherForecastSummary SnowForecast;
		TestTrue(TEXT("CalculateForecastSummary succeeds on Snow day"),
			UUDSC_WeatherProbabilityEngine::CalculateForecastSummary(Profile, FUDSC_CalendarDate{ 2026, 2, 28, 0, NAME_None, false }, false, NAME_None, SnowForecast));
		TestNearlyEqual(TEXT("[MAJ-15] Snow day PrecipitationTendency is 1.0"), SnowForecast.PrecipitationTendency, 1.0f, 0.001f);

		// [MAJ-18] Snow temp cap <= 0.5C holds on independent roll AND duration lock AND continuity roll
		FName OutW; float TempIndep = 99.0f, HumIndep = 0.0f;
		TestTrue(TEXT("Independent Snow roll succeeds"),
			UUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(Profile, 2026, 2, 28, 8, 123, NAME_None, 0, true, OutW, TempIndep, HumIndep));
		TestTrue(TEXT("[MAJ-18] Independent Snow roll caps temp <= 0.5C"), TempIndep <= 0.5f + KINDA_SMALL_NUMBER);
		TestTrue(TEXT("[MAJ-18] Independent Snow roll boosts humidity >= 70%"), HumIndep >= 70.0f - KINDA_SMALL_NUMBER);

		float TempLock = 99.0f, HumLock = 0.0f;
		TestTrue(TEXT("Duration-locked Snow roll succeeds"),
			UUDSC_WeatherProbabilityEngine::SampleWeatherWithContinuity(Profile, 2026, 2, 28, 8, 123, FName(TEXT("Snow")), 2, false, OutW, TempLock, HumLock));
		TestTrue(TEXT("[MAJ-18] Duration-locked Snow roll caps temp <= 0.5C"), TempLock <= 0.5f + KINDA_SMALL_NUMBER);
		TestNearlyEqual(TEXT("[MAJ-18] Independent and Duration-lock produce consistent temp"), TempLock, TempIndep, 1e-4f);
	}

	// 6. [MAJ-19] Safe JSON validation & SampleYears population
	{
		FUDSC_ParsedClimateData Data;
		FString Err;
		const FString UnsupportedV3 = TEXT(R"json({"schema_version": 3, "weather_ids": ["Clear_Skies"], "entries": [{"m": 1, "d": 1, "slots": [[1.0]]}]})json");
		TestFalse(TEXT("[MAJ-19] Rejects schema_version 3"), UUDSC_WeatherProbabilityEngine::ParseJsonClimateData(UnsupportedV3, Data, Err));

		const FString LegacyBadDim = TEXT(R"json({"schema_version": 1, "weather_ids": ["Clear_Skies", "Rain"], "days": [{"m": 1, "d": 1, "hours": [[1.0]]}]})json");
		TestFalse(TEXT("[MAJ-19] LegacyV1 rejects weight dimension mismatch"), UUDSC_WeatherProbabilityEngine::ParseJsonClimateData(LegacyBadDim, Data, Err));

		const FString LegacyBadMonth = TEXT(R"json({"schema_version": 1, "weather_ids": ["Clear_Skies"], "days": [{"m": 13, "d": 1, "hours": [[1.0]]}]})json");
		TestFalse(TEXT("[MAJ-19] LegacyV1 rejects invalid month 13"), UUDSC_WeatherProbabilityEngine::ParseJsonClimateData(LegacyBadMonth, Data, Err));

		const FString ValidV2Years = TEXT(R"json({"schema_version": 2, "sample_years": 42, "granularity": "Period", "weather_ids": ["Clear_Skies"], "entries": [{"m": 1, "d": 1, "slots": [[1.0],[1.0],[1.0],[1.0]]}]})json");
		TestTrue(TEXT("Valid V2 parses"), UUDSC_WeatherProbabilityEngine::ParseJsonClimateData(ValidV2Years, Data, Err));
		TestEqual(TEXT("[MAJ-19] Populates OutData.SampleYears"), Data.SampleYears, 42);
		TestEqual(TEXT("[MAJ-13] Populates OutData.SourceGranularity=Period"), Data.SourceGranularity, EUDSC_WeatherGranularity::Period);
	}

	// 7. [MAJ-17] / [SUG-06] Zero-copy shared JSON cache hit & ClearJsonClimateCache
	{
		const FString ParisRel = TEXT("0_Cooker/Data/Time/Weather/Paris_WeatherProbabilities_1996_2025.runtime.json");
		if (FPaths::FileExists(FPaths::ProjectContentDir() / ParisRel))
		{
			UUDSC_WeatherProbabilityEngine::ClearJsonClimateCache();
			TSharedPtr<const FUDSC_ParsedClimateData> FirstPtr;
			TSharedPtr<const FUDSC_ParsedClimateData> SecondPtr;
			FString Err;
			TestTrue(TEXT("First shared load succeeds"), UUDSC_WeatherProbabilityEngine::LoadJsonClimateFileShared(ParisRel, FirstPtr, Err));
			TestTrue(TEXT("Second shared load succeeds"), UUDSC_WeatherProbabilityEngine::LoadJsonClimateFileShared(ParisRel, SecondPtr, Err));
			TestTrue(TEXT("[MAJ-17] Cache hit returns identical shared pointer (zero-copy)"), FirstPtr.IsValid() && FirstPtr.Get() == SecondPtr.Get());
			UUDSC_WeatherProbabilityEngine::ClearJsonClimateCache();
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
