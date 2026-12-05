// Copyright @Cooker Dev

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/UDSC_ClimateProfileAsset.h"
#include "Types/UDSC_ClimateTypes.h"
#include "Solvers/UDSC_WeatherProbabilityEngine.h"
#include "Dom/JsonObject.h"
#include "Engine/DataTable.h"
#include "HAL/FileManager.h"
#include "Library/UDSC_ClimateDataImporter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include <limits>

// ================================================================================================
// Test 1: ImportJson_SchemaV2_Valid
// Verifies in-memory JSON Schema v2 parsing, rich palette extraction, and entry compilation.
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_ImportJson_SchemaV2_ValidTest,
	"UDSController.Editor.Importer.ImportJson_SchemaV2_Valid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_ImportJson_SchemaV2_ValidTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Asset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created test climate profile asset"), Asset);
	if (!Asset) return false;

	const FString ValidJsonV2 = TEXT(R"json({
		"schema_version": 2,
		"region_name": "Nordic_Fjord",
		"location": {
			"latitude": 60.39,
			"longitude": 5.32,
			"time_zone": 1.0,
			"use_dst": true
		},
		"granularity": "Period",
		"sample_years": 25,
		"weather_palette": [
			{ "preset_name": "Nordic_Sun", "display_name": "Nordic Sun", "family": "Clear", "rain_intensity": 0.0 },
			{ "preset_name": "Fjord_Mist", "display_name": "Fjord Mist", "family": "Fog", "rain_intensity": 0.0 },
			{ "preset_name": "Coastal_Rain", "display_name": "Coastal Rain", "family": "Rain", "rain_intensity": 0.8 },
			{ "preset_name": "Arctic_Blizzard", "display_name": "Arctic Blizzard", "family": "Snow", "rain_intensity": 0.0, "snow_intensity": 1.0 }
		],
		"entries": [
			{
				"m": 6,
				"d": 21,
				"temp_min": 14.0,
				"temp_max": 22.0,
				"humidity_min": 60.0,
				"humidity_max": 85.0,
				"slots": [
					[0.60, 0.20, 0.15, 0.05],
					[0.50, 0.30, 0.15, 0.05],
					[0.40, 0.20, 0.30, 0.10],
					[0.30, 0.30, 0.20, 0.20]
				]
			}
		]
	})json");

	FString ErrorMessage;
	const bool bImported = UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, ValidJsonV2, ErrorMessage);
	TestTrue(TEXT("Schema v2 JSON imported successfully"), bImported);
	TestTrue(TEXT("No import error message"), ErrorMessage.IsEmpty());

	// Verify Geography
	TestEqual(TEXT("Latitude is 60.39"), Asset->Geography.Latitude, 60.39f);
	TestEqual(TEXT("Longitude is 5.32"), Asset->Geography.Longitude, 5.32f);
	TestEqual(TEXT("TimeZone is 1.0"), Asset->Geography.TimeZone, 1.0f);
	TestTrue(TEXT("DST is enabled"), Asset->Geography.bApplyDaylightSavingTime);

	// Verify Weather Palette
	TestEqual(TEXT("Palette has 4 presets"), Asset->WeatherPalette.Num(), 4);
	if (Asset->WeatherPalette.Num() == 4)
	{
		TestEqual(TEXT("Preset 0 is Nordic_Sun"), Asset->WeatherPalette[0].WeatherPresetId, FName(TEXT("Nordic_Sun")));
		TestEqual(TEXT("Preset 0 Family is Clear"), Asset->WeatherPalette[0].Family, EUDSC_WeatherFamily::Clear);
		TestFalse(TEXT("Preset 0 is not rainy"), Asset->WeatherPalette[0].bCountsAsRainForGameplay);

		TestEqual(TEXT("Preset 2 is Coastal_Rain"), Asset->WeatherPalette[2].WeatherPresetId, FName(TEXT("Coastal_Rain")));
		TestEqual(TEXT("Preset 2 Family is Rain"), Asset->WeatherPalette[2].Family, EUDSC_WeatherFamily::Rain);
		TestTrue(TEXT("Preset 2 counts as rain"), Asset->WeatherPalette[2].bCountsAsRainForGameplay);
	}

	// Verify Compiled Entries
	TestEqual(TEXT("Has 1 compiled day entry"), Asset->CompiledEntries.Num(), 1);
	if (Asset->CompiledEntries.Num() == 1)
	{
		const FUDSC_CompiledClimateDayEntry& Day = Asset->CompiledEntries[0];
		TestEqual(TEXT("Day month is 6"), Day.Month, 6);
		TestEqual(TEXT("Day day is 21"), Day.Day, 21);
		TestEqual(TEXT("Day has 4 slots"), Day.Slots.Num(), 4);

		if (Day.Slots.Num() == 4)
		{
			const FUDSC_CompiledClimateSlot& Slot0 = Day.Slots[0];
			TestEqual(TEXT("Slot 0 has 4 normalized weights"), Slot0.NormalizedWeights.Num(), 4);

			float WeightSum = 0.0f;
			for (float W : Slot0.NormalizedWeights) WeightSum += W;
			TestTrue(TEXT("Slot 0 weights sum to 1.0"), FMath::IsNearlyEqual(WeightSum, 1.0f, KINDA_SMALL_NUMBER));
			TestEqual(TEXT("Slot 0 Nordic_Sun weight is 0.60"), Slot0.NormalizedWeights[0], 0.60f);
		}
	}

	TestEqual(TEXT("SourceType is BakedAssetData"), Asset->SourceType, EUDSC_ClimateSourceType::BakedAssetData);
	return true;
}

// ================================================================================================
// Test 2: ImportJson_LegacyV1_Valid
// Verifies Cooker legacy v1 Paris JSON import, 13 presets, leap year Feb 29, and seasonal temps.
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_ImportJson_LegacyV1_ValidTest,
	"UDSController.Editor.Importer.ImportJson_LegacyV1_Valid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_ImportJson_LegacyV1_ValidTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Asset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created test climate profile asset"), Asset);
	if (!Asset) return false;

	const FString JsonRelativePath = TEXT("0_Cooker/Data/Time/Weather/Paris_WeatherProbabilities_1996_2025.runtime.json");
	const FString JsonAbsolutePath = FPaths::ProjectContentDir() / JsonRelativePath;

	TestTrue(TEXT("Legacy Paris JSON exists on disk"), FPaths::FileExists(JsonAbsolutePath));
	if (!FPaths::FileExists(JsonAbsolutePath)) return false;

	FString ErrorMessage;
	const bool bImported = UUDSC_ClimateDataImporter::ImportClimateFromJsonFile(Asset, JsonAbsolutePath, ErrorMessage);
	TestTrue(TEXT("Legacy Paris JSON imported successfully"), bImported);
	TestTrue(TEXT("No import error message"), ErrorMessage.IsEmpty());

	// Verify Palette
	TestEqual(TEXT("Paris palette has 13 presets"), Asset->WeatherPalette.Num(), 13);
	TestTrue(TEXT("Rain_Light counts as rain"), Asset->IsRainyWeatherPreset(FName(TEXT("Rain_Light"))));
	TestTrue(TEXT("Rain counts as rain"), Asset->IsRainyWeatherPreset(FName(TEXT("Rain"))));
	TestTrue(TEXT("Rain_Thunderstorm counts as rain"), Asset->IsRainyWeatherPreset(FName(TEXT("Rain_Thunderstorm"))));
	TestFalse(TEXT("Clear_Skies does not count as rain"), Asset->IsRainyWeatherPreset(FName(TEXT("Clear_Skies"))));

	// Verify Days
	TestEqual(TEXT("Contains 366 compiled days"), Asset->CompiledEntries.Num(), 366);

	// Verify Leap Year Feb 29
	const FUDSC_CompiledClimateDayEntry* Feb29 = Asset->FindCompiledDay(2, 29);
	TestNotNull(TEXT("Feb 29 entry exists"), Feb29);
	if (Feb29)
	{
		TestEqual(TEXT("Feb 29 sample years is 8"), Feb29->SampleYears, 8);
		TestEqual(TEXT("Feb 29 winter temp min is 1.0"), Feb29->TemperatureRangeCelsius.X, 1.0);
		TestEqual(TEXT("Feb 29 winter temp max is 7.0"), Feb29->TemperatureRangeCelsius.Y, 7.0);
	}

	// Verify Summer Day July 7
	const FUDSC_CompiledClimateDayEntry* July7 = Asset->FindCompiledDay(7, 7);
	TestNotNull(TEXT("July 7 entry exists"), July7);
	if (July7)
	{
		TestEqual(TEXT("July 7 sample years is 30"), July7->SampleYears, 30);
		TestEqual(TEXT("July 7 summer temp min is 16.0"), July7->TemperatureRangeCelsius.X, 16.0);
		TestEqual(TEXT("July 7 summer temp max is 28.0"), July7->TemperatureRangeCelsius.Y, 28.0);
	}

	TestEqual(TEXT("SourceType is BakedAssetData"), Asset->SourceType, EUDSC_ClimateSourceType::BakedAssetData);
	return true;
}

// ================================================================================================
// Test 3: ImportJson_MalformedJson_FailsGracefully
// Verifies syntax errors, empty strings, and null pointers fail safely without crashing.
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_ImportJson_MalformedJson_FailsGracefullyTest,
	"UDSController.Editor.Importer.ImportJson_MalformedJson_FailsGracefully",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_ImportJson_MalformedJson_FailsGracefullyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Asset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	FString ErrorMessage;

	// 1. Broken JSON syntax
	const FString BrokenJson = TEXT("{\"schema_version\": 2, \"weather_ids\": [");
	bool bResult = UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, BrokenJson, ErrorMessage);
	TestFalse(TEXT("Broken JSON rejected"), bResult);
	TestFalse(TEXT("Error message non-empty for syntax error"), ErrorMessage.IsEmpty());

	// 2. Empty string
	ErrorMessage.Reset();
	bResult = UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, TEXT(""), ErrorMessage);
	TestFalse(TEXT("Empty string rejected"), bResult);
	TestFalse(TEXT("Error message non-empty for empty string"), ErrorMessage.IsEmpty());

	// 3. Null TargetAsset
	ErrorMessage.Reset();
	bResult = UUDSC_ClimateDataImporter::ImportClimateFromJsonString(nullptr, BrokenJson, ErrorMessage);
	TestFalse(TEXT("Null TargetAsset rejected safely"), bResult);
	TestFalse(TEXT("Error message non-empty for null TargetAsset"), ErrorMessage.IsEmpty());

	// 4. Non-existent file path
	ErrorMessage.Reset();
	bResult = UUDSC_ClimateDataImporter::ImportClimateFromJsonFile(Asset, TEXT("C:/NonExistentPath/File.json"), ErrorMessage);
	TestFalse(TEXT("Missing file path rejected"), bResult);
	TestFalse(TEXT("Error message non-empty for missing file"), ErrorMessage.IsEmpty());

	return true;
}

// ================================================================================================
// Test 4: ImportJson_MissingRequiredFields_FailsGracefully
// Verifies missing version, unsupported schema, missing palette, or slot dimension mismatch.
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_ImportJson_MissingRequiredFields_FailsGracefullyTest,
	"UDSController.Editor.Importer.ImportJson_MissingRequiredFields_FailsGracefully",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_ImportJson_MissingRequiredFields_FailsGracefullyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Asset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	FString ErrorMessage;

	// 1. Unsupported schema version (e.g. 99)
	const FString WrongVersionJson = TEXT("{\"schema_version\": 99, \"weather_ids\": [\"Sun\"], \"entries\": []}");
	bool bResult = UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, WrongVersionJson, ErrorMessage);
	TestFalse(TEXT("Unsupported schema version 99 rejected"), bResult);

	// 2. Missing weather_ids and weather_palette
	ErrorMessage.Reset();
	const FString MissingPaletteJson = TEXT("{\"schema_version\": 2, \"entries\": []}");
	bResult = UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, MissingPaletteJson, ErrorMessage);
	TestFalse(TEXT("Missing weather IDs / palette rejected"), bResult);

	// 3. Missing entries / days
	ErrorMessage.Reset();
	const FString MissingEntriesJson = TEXT("{\"schema_version\": 2, \"weather_ids\": [\"Clear_Skies\"]}");
	bResult = UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, MissingEntriesJson, ErrorMessage);
	TestFalse(TEXT("Missing entries array rejected"), bResult);

	// 4. Slot weight dimension mismatch (3 weather IDs declared, but slot weights array has 2 floats)
	ErrorMessage.Reset();
	const FString DimensionMismatchJson = TEXT(R"json({
		"schema_version": 2,
		"weather_ids": ["A", "B", "C"],
		"entries": [
			{
				"m": 1,
				"d": 1,
				"slots": [
					[0.5, 0.5]
				]
			}
		]
	})json");
	bResult = UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, DimensionMismatchJson, ErrorMessage);
	TestFalse(TEXT("Slot dimension mismatch rejected"), bResult);
	TestFalse(TEXT("Error message non-empty for dimension mismatch"), ErrorMessage.IsEmpty());

	return true;
}

// ================================================================================================
// Test 5: BakeDataTable_ValidRows_CompilesSuccessfully
// Verifies DataTable baking into binary CompiledEntries for all 366 days with hierarchical matching.
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_BakeDataTable_ValidRows_CompilesSuccessfullyTest,
	"UDSController.Editor.Importer.BakeDataTable_ValidRows_CompilesSuccessfully",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_BakeDataTable_ValidRows_CompilesSuccessfullyTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Asset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created test climate profile asset"), Asset);
	if (!Asset) return false;

	// Set up Palette
	FUDSC_WeatherPaletteEntry EntryClear;
	EntryClear.WeatherPresetId = FName(TEXT("Clear_Skies"));
	EntryClear.Family = EUDSC_WeatherFamily::Clear;
	Asset->WeatherPalette.Add(EntryClear);

	FUDSC_WeatherPaletteEntry EntryCloudy;
	EntryCloudy.WeatherPresetId = FName(TEXT("Cloudy"));
	EntryCloudy.Family = EUDSC_WeatherFamily::Cloudy;
	Asset->WeatherPalette.Add(EntryCloudy);

	FUDSC_WeatherPaletteEntry EntryRain;
	EntryRain.WeatherPresetId = FName(TEXT("Rain_Light"));
	EntryRain.Family = EUDSC_WeatherFamily::Rain;
	EntryRain.bCountsAsRainForGameplay = true;
	Asset->WeatherPalette.Add(EntryRain);

	Asset->Granularity = EUDSC_WeatherGranularity::Period; // 4 slots per day

	// Create transient DataTable
	UDataTable* DataTable = NewObject<UDataTable>(GetTransientPackage());
	DataTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();

	// Tier 4: Global Default (M=0, D=0, S=-1)
	FUDSC_ClimateProbabilityRow GlobalRow;
	GlobalRow.Month = 0;
	GlobalRow.Day = 0;
	GlobalRow.TimeSlot = -1;
	GlobalRow.TemperatureRangeCelsius = FVector2D(10.0f, 20.0f);
	GlobalRow.HumidityRangePercent = FVector2D(50.0f, 60.0f);
	GlobalRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 0.70f);
	GlobalRow.WeatherWeights.Add(FName(TEXT("Cloudy")), 0.30f);
	DataTable->AddRow(FName(TEXT("GlobalDefault")), GlobalRow);

	// Tier 3: July Default (M=7, D=0, S=-1)
	FUDSC_ClimateProbabilityRow JulyRow;
	JulyRow.Month = 7;
	JulyRow.Day = 0;
	JulyRow.TimeSlot = -1;
	JulyRow.TemperatureRangeCelsius = FVector2D(20.0f, 30.0f);
	JulyRow.HumidityRangePercent = FVector2D(40.0f, 50.0f);
	JulyRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 0.90f);
	JulyRow.WeatherWeights.Add(FName(TEXT("Cloudy")), 0.10f);
	DataTable->AddRow(FName(TEXT("JulyDefault")), JulyRow);

	// Tier 2: July 15 Rainy Day (M=7, D=15, S=-1)
	FUDSC_ClimateProbabilityRow July15Row;
	July15Row.Month = 7;
	July15Row.Day = 15;
	July15Row.TimeSlot = -1;
	July15Row.TemperatureRangeCelsius = FVector2D(18.0f, 25.0f);
	July15Row.HumidityRangePercent = FVector2D(70.0f, 90.0f);
	July15Row.WeatherWeights.Add(FName(TEXT("Rain_Light")), 0.80f);
	July15Row.WeatherWeights.Add(FName(TEXT("Cloudy")), 0.20f);
	DataTable->AddRow(FName(TEXT("July15Rainy")), July15Row);

	// Tier 1: July 15 Afternoon Slot 2 (M=7, D=15, S=2)
	FUDSC_ClimateProbabilityRow Slot2Row;
	Slot2Row.Month = 7;
	Slot2Row.Day = 15;
	Slot2Row.TimeSlot = 2;
	Slot2Row.TemperatureRangeCelsius = FVector2D(22.0f, 26.0f);
	Slot2Row.HumidityRangePercent = FVector2D(85.0f, 95.0f);
	Slot2Row.WeatherWeights.Add(FName(TEXT("Rain_Light")), 1.0f);
	DataTable->AddRow(FName(TEXT("July15AfternoonRain")), Slot2Row);

	// Bake
	FString ErrorMessage;
	const bool bBaked = UUDSC_ClimateDataImporter::BakeClimateFromDataTable(Asset, DataTable, ErrorMessage);
	TestTrue(TEXT("DataTable baked successfully into profile asset"), bBaked);
	TestTrue(TEXT("No bake error message"), ErrorMessage.IsEmpty());

	// Verify All 366 Days Compiled
	TestEqual(TEXT("Asset has 366 compiled days"), Asset->CompiledEntries.Num(), 366);

	// Check Winter day (Month 1, Day 1) matches GlobalDefault
	const FUDSC_CompiledClimateDayEntry* Jan1 = Asset->FindCompiledDay(1, 1);
	TestNotNull(TEXT("Jan 1 compiled day exists"), Jan1);
	if (Jan1 && Jan1->Slots.Num() > 0)
	{
		TestEqual(TEXT("Jan 1 Clear_Skies weight ~0.70"), Jan1->Slots[0].NormalizedWeights[0], 0.70f);
		TestEqual(TEXT("Jan 1 Cloudy weight ~0.30"), Jan1->Slots[0].NormalizedWeights[1], 0.30f);
		TestEqual(TEXT("Jan 1 Rain_Light weight is 0.0"), Jan1->Slots[0].NormalizedWeights[2], 0.0f);
	}

	// Check July 1 matches JulyDefault
	const FUDSC_CompiledClimateDayEntry* July1 = Asset->FindCompiledDay(7, 1);
	TestNotNull(TEXT("July 1 compiled day exists"), July1);
	if (July1 && July1->Slots.Num() > 0)
	{
		TestEqual(TEXT("July 1 Clear_Skies weight ~0.90"), July1->Slots[0].NormalizedWeights[0], 0.90f);
	}

	// Check July 15 morning slot (Slot 0) matches July15Rainy
	const FUDSC_CompiledClimateDayEntry* July15 = Asset->FindCompiledDay(7, 15);
	TestNotNull(TEXT("July 15 compiled day exists"), July15);
	if (July15 && July15->Slots.Num() == 4)
	{
		TestEqual(TEXT("July 15 slot 0 Rain_Light weight ~0.80"), July15->Slots[0].NormalizedWeights[2], 0.80f);
		TestEqual(TEXT("July 15 slot 2 exact Rain_Light weight is 1.0"), July15->Slots[2].NormalizedWeights[2], 1.0f);
	}

	TestEqual(TEXT("Asset SourceType is BakedAssetData"), Asset->SourceType, EUDSC_ClimateSourceType::BakedAssetData);
	TestEqual(TEXT("Asset ProbabilityDataTable points to source table"), Asset->ProbabilityDataTable.Get(), DataTable);
	return true;
}

// ================================================================================================
// Test 6: BakeDataTable_InvalidRows_ReportsErrors
// Verifies wrong RowStruct, empty table, and null pointers fail safely with descriptive errors.
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_BakeDataTable_InvalidRows_ReportsErrorsTest,
	"UDSController.Editor.Importer.BakeDataTable_InvalidRows_ReportsErrors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_BakeDataTable_InvalidRows_ReportsErrorsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Asset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	FString ErrorMessage;

	// 1. Wrong RowStruct
	UDataTable* BadStructTable = NewObject<UDataTable>(GetTransientPackage());
	BadStructTable->RowStruct = FTableRowBase::StaticStruct();
	bool bResult = UUDSC_ClimateDataImporter::BakeClimateFromDataTable(Asset, BadStructTable, ErrorMessage);
	TestFalse(TEXT("DataTable with wrong RowStruct rejected"), bResult);
	TestFalse(TEXT("Error message non-empty for wrong RowStruct"), ErrorMessage.IsEmpty());

	// 2. Empty DataTable
	ErrorMessage.Reset();
	UDataTable* EmptyTable = NewObject<UDataTable>(GetTransientPackage());
	EmptyTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();
	bResult = UUDSC_ClimateDataImporter::BakeClimateFromDataTable(Asset, EmptyTable, ErrorMessage);
	TestFalse(TEXT("Empty DataTable rejected"), bResult);
	TestFalse(TEXT("Error message non-empty for empty DataTable"), ErrorMessage.IsEmpty());

	// 3. Null TargetAsset
	ErrorMessage.Reset();
	bResult = UUDSC_ClimateDataImporter::BakeClimateFromDataTable(nullptr, EmptyTable, ErrorMessage);
	TestFalse(TEXT("Null TargetAsset rejected"), bResult);

	// 4. Null DataTable
	ErrorMessage.Reset();
	bResult = UUDSC_ClimateDataImporter::BakeClimateFromDataTable(Asset, nullptr, ErrorMessage);
	TestFalse(TEXT("Null DataTable rejected"), bResult);

	return true;
}

// ================================================================================================
// Test 7: ExportTemplates_JsonAndCsv
// Verifies exporting Schema v2 JSON and DataTable CSV templates to disk and validates syntax.
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_ExportTemplates_JsonAndCsvTest,
	"UDSController.Editor.Importer.ExportTemplates_JsonAndCsv",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_ExportTemplates_JsonAndCsvTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const FString TempDir = FPaths::ProjectSavedDir() / TEXT("TempTest_UDSC_Templates_") + FGuid::NewGuid().ToString();
	IFileManager::Get().MakeDirectory(*TempDir, true);
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	};

	const bool bExported = UUDSC_ClimateDataImporter::ExportBlankClimateTemplate(TempDir);
	TestTrue(TEXT("Template export function returned true"), bExported);

	const FString JsonPath = TempDir / TEXT("UDSC_ClimateTemplate_SchemaV2.json");
	const FString CsvPath = TempDir / TEXT("UDSC_ClimateTemplate_DataTable.csv");
	const FString CsvAltPath = TempDir / TEXT("UDSC_ClimateProbabilityTemplate.csv");

	// Verify Files Exist (and no undocumented duplicate CSV written)
	TestTrue(TEXT("JSON template file exists on disk"), FPaths::FileExists(JsonPath));
	TestTrue(TEXT("CSV template file exists on disk"), FPaths::FileExists(CsvPath));
	TestFalse(TEXT("No undocumented duplicate CSV file created"), FPaths::FileExists(CsvAltPath));

	// Verify JSON Template Content
	FString JsonContent;
	if (FFileHelper::LoadFileToString(JsonContent, *JsonPath))
	{
		TestFalse(TEXT("JSON content is not empty"), JsonContent.IsEmpty());

		TSharedPtr<FJsonObject> RootObject;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonContent);
		TestTrue(TEXT("JSON template deserializes into valid object"),
			FJsonSerializer::Deserialize(Reader, RootObject) && RootObject.IsValid());

		if (RootObject.IsValid())
		{
			TestEqual(TEXT("Template schema_version is 2"), RootObject->GetIntegerField(TEXT("schema_version")), 2);
			TestTrue(TEXT("Template has weather_ids or weather_palette"),
				RootObject->HasField(TEXT("weather_ids")) || RootObject->HasField(TEXT("weather_palette")));
			TestTrue(TEXT("Template has entries"), RootObject->HasField(TEXT("entries")));
		}
	}

	// Verify CSV Template Content
	FString CsvContent;
	if (FFileHelper::LoadFileToString(CsvContent, *CsvPath))
	{
		TestFalse(TEXT("CSV content is not empty"), CsvContent.IsEmpty());
		TestTrue(TEXT("CSV contains Month column"), CsvContent.Contains(TEXT("Month")));
		TestTrue(TEXT("CSV contains Day column"), CsvContent.Contains(TEXT("Day")));
		TestTrue(TEXT("CSV contains TimeSlot column"), CsvContent.Contains(TEXT("TimeSlot")));
		TestTrue(TEXT("CSV contains WeatherWeights column"), CsvContent.Contains(TEXT("WeatherWeights")));
	}

	return true;
}

// ================================================================================================
// Test 8: Stress_JsonEdgeCases_NumbersAndProbabilities
// Challenger Stress Test: verifies scientific notation, extreme unnormalized weights, all-zero
// probability fallback, sub-zero temps, extreme humidity, multiple granularities, and null fields.
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_Stress_JsonEdgeCases_NumbersAndProbabilitiesTest,
	"UDSController.Editor.Importer.Stress_JsonEdgeCases_NumbersAndProbabilities",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_Stress_JsonEdgeCases_NumbersAndProbabilitiesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Asset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created test climate profile asset"), Asset);
	if (!Asset) return false;

	// 1. Scientific notation and very large unnormalized weights in Schema v2
	const FString ScientificAndLargeJson = TEXT(R"json({
		"schema_version": 2,
		"region_name": "Scientific_Arctic_Station",
		"location": null,
		"continuity_rules": null,
		"granularity": "Daily",
		"weather_ids": ["Sun", "Cloud", "Rain", "Snow"],
		"entries": [
			{
				"m": 1,
				"d": 1,
				"temp_min": -45.5,
				"temp_max": -15.0,
				"humidity_min": 5.0,
				"humidity_max": 20.0,
				"slots": [
					[1e2, 3e2, 2e2, 4e2]
				]
			},
			{
				"m": 7,
				"d": 15,
				"temp_min": 25.0,
				"temp_max": 48.0,
				"humidity_min": 10.0,
				"humidity_max": 30.0,
				"slots": [
					[0.0, 0.0, 0.0, 0.0]
				]
			}
		]
	})json");

	FString ErrorMessage;
	bool bImported = UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, ScientificAndLargeJson, ErrorMessage);
	TestTrue(TEXT("Scientific notation and null location JSON imported"), bImported);
	TestEqual(TEXT("Granularity is Daily"), Asset->Granularity, EUDSC_WeatherGranularity::Daily);
	TestEqual(TEXT("Compiled 2 days"), Asset->CompiledEntries.Num(), 2);

	if (Asset->CompiledEntries.Num() == 2)
	{
		// Day 1: [100, 300, 200, 400] -> Total = 1000 -> [0.10, 0.30, 0.20, 0.40]
		const FUDSC_CompiledClimateDayEntry* Day1 = Asset->FindCompiledDay(1, 1);
		TestNotNull(TEXT("Day 1 found"), Day1);
		if (Day1 && Day1->Slots.Num() == 1)
		{
			TestEqual(TEXT("Day 1 temp min is -45.5"), static_cast<float>(Day1->TemperatureRangeCelsius.X), -45.5f);
			TestEqual(TEXT("Day 1 temp max is -15.0"), static_cast<float>(Day1->TemperatureRangeCelsius.Y), -15.0f);
			TestEqual(TEXT("Day 1 hum min is 5.0"), static_cast<float>(Day1->HumidityRangePercent.X), 5.0f);
			TestEqual(TEXT("Day 1 hum max is 20.0"), static_cast<float>(Day1->HumidityRangePercent.Y), 20.0f);

			const TArray<float>& W1 = Day1->Slots[0].NormalizedWeights;
			TestEqual(TEXT("W1 slot count is 4"), W1.Num(), 4);
			if (W1.Num() == 4)
			{
				TestTrue(TEXT("W1[0] ~0.10"), FMath::IsNearlyEqual(W1[0], 0.10f, 1e-4f));
				TestTrue(TEXT("W1[1] ~0.30"), FMath::IsNearlyEqual(W1[1], 0.30f, 1e-4f));
				TestTrue(TEXT("W1[2] ~0.20"), FMath::IsNearlyEqual(W1[2], 0.20f, 1e-4f));
				TestTrue(TEXT("W1[3] ~0.40"), FMath::IsNearlyEqual(W1[3], 0.40f, 1e-4f));
				const float SumW = W1[0] + W1[1] + W1[2] + W1[3];
				TestTrue(TEXT("W1 sums to 1.0"), FMath::IsNearlyEqual(SumW, 1.0f, 1e-4f));
			}
		}

		// Day 2: All zeroes [0.0, 0.0, 0.0, 0.0] -> Fallback to equal weights [0.25, 0.25, 0.25, 0.25]
		const FUDSC_CompiledClimateDayEntry* Day2 = Asset->FindCompiledDay(7, 15);
		TestNotNull(TEXT("Day 2 found"), Day2);
		if (Day2 && Day2->Slots.Num() == 1)
		{
			const TArray<float>& W2 = Day2->Slots[0].NormalizedWeights;
			TestEqual(TEXT("W2 slot count is 4"), W2.Num(), 4);
			if (W2.Num() == 4)
			{
				TestTrue(TEXT("W2[0] fallback 0.25"), FMath::IsNearlyEqual(W2[0], 0.25f, 1e-4f));
				TestTrue(TEXT("W2[1] fallback 0.25"), FMath::IsNearlyEqual(W2[1], 0.25f, 1e-4f));
				TestTrue(TEXT("W2[2] fallback 0.25"), FMath::IsNearlyEqual(W2[2], 0.25f, 1e-4f));
				TestTrue(TEXT("W2[3] fallback 0.25"), FMath::IsNearlyEqual(W2[3], 0.25f, 1e-4f));
			}
		}
	}

	// 2. Hourly Granularity with 24 slots
	FString HourlySlotsStr;
	for (int32 i = 0; i < 24; ++i)
	{
		HourlySlotsStr += FString::Printf(TEXT("[0.25, 0.25, 0.25, 0.25]%s"), (i == 23) ? TEXT("") : TEXT(",\n"));
	}
	const FString HourlyJson = FString::Printf(TEXT(R"json({
		"schema_version": 2,
		"region_name": "Hourly_Metropolis",
		"granularity": "Hourly",
		"weather_ids": ["A", "B", "C", "D"],
		"entries": [
			{
				"m": 5,
				"d": 1,
				"temp_min": 12.0,
				"temp_max": 24.0,
				"humidity_min": 40.0,
				"humidity_max": 70.0,
				"slots": [
					%s
				]
			}
		]
	})json"), *HourlySlotsStr);

	ErrorMessage.Reset();
	bImported = UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, HourlyJson, ErrorMessage);
	TestTrue(TEXT("Hourly JSON imported"), bImported);
	TestEqual(TEXT("Granularity is Hourly"), Asset->Granularity, EUDSC_WeatherGranularity::Hourly);
	// [MAJ-26] Re-importing with new weather_ids must rebuild WeatherPalette and drop zombie entries (Sun/Cloud/Rain/Snow).
	TestEqual(TEXT("Re-imported WeatherPalette has exact 4 entries (no zombie entries)"), Asset->WeatherPalette.Num(), 4);
	TestEqual(TEXT("Zombie 'Sun' removed from palette"), Asset->GetPaletteIndex(FName(TEXT("Sun"))), INDEX_NONE);
	TestEqual(TEXT("Zombie 'Snow' removed from palette"), Asset->GetPaletteIndex(FName(TEXT("Snow"))), INDEX_NONE);
	TestTrue(TEXT("New weather 'A' present in palette"), Asset->GetPaletteIndex(FName(TEXT("A"))) != INDEX_NONE);
	if (!Asset->CompiledEntries.IsEmpty())
	{
		TestEqual(TEXT("May 1 entry has 24 slots"), Asset->CompiledEntries[0].Slots.Num(), 24);
		if (!Asset->CompiledEntries[0].Slots.IsEmpty())
		{
			TestEqual(TEXT("Hourly slot normalized weights match rebuilt palette count (4)"), Asset->CompiledEntries[0].Slots[0].NormalizedWeights.Num(), 4);
		}
	}

	return true;
}

// ================================================================================================
// Test 9: Stress_DataTableValidation_DateAndValueBoundaries
// Challenger Stress Test: rigorously probes date boundaries (Feb 30, April 31, leap Feb 29),
// month/day/slot ranges, inverted temp/humidity, out-of-bounds humidity, all-zero and NaN weights.
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_Stress_DataTableValidation_DateAndValueBoundariesTest,
	"UDSController.Editor.Importer.Stress_DataTableValidation_DateAndValueBoundaries",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_Stress_DataTableValidation_DateAndValueBoundariesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Asset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created test climate profile asset"), Asset);
	if (!Asset) return false;

	// Helper lambda to validate a single test row in a transient table
	auto ValidateSingleRow = [&](const FUDSC_ClimateProbabilityRow& Row, TArray<FUDSC_ClimateValidationIssue>& OutIssues, FString& OutSummary) -> bool
	{
		UDataTable* TestTable = NewObject<UDataTable>(GetTransientPackage());
		TestTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();
		TestTable->AddRow(FName(TEXT("TestRow")), Row);
		return UUDSC_ClimateDataImporter::ValidateDataTableForBaking(TestTable, Asset, OutIssues, OutSummary);
	};

	FUDSC_ClimateProbabilityRow BaseValidRow;
	BaseValidRow.Month = 5;
	BaseValidRow.Day = 10;
	BaseValidRow.TimeSlot = -1;
	BaseValidRow.TemperatureRangeCelsius = FVector2D(12.0f, 22.0f);
	BaseValidRow.HumidityRangePercent = FVector2D(50.0f, 70.0f);
	BaseValidRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 100.0f);

	TArray<FUDSC_ClimateValidationIssue> Issues;
	FString Summary;

	// 1. Baseline Valid Row -> must succeed
	bool bValid = ValidateSingleRow(BaseValidRow, Issues, Summary);
	TestTrue(TEXT("Base valid row passes validation"), bValid);
	TestEqual(TEXT("No issues on base row"), Issues.Num(), 0);

	// 2. Feb 30 (Invalid Day in Feb)
	FUDSC_ClimateProbabilityRow Feb30Row = BaseValidRow;
	Feb30Row.Month = 2;
	Feb30Row.Day = 30;
	bValid = ValidateSingleRow(Feb30Row, Issues, Summary);
	TestFalse(TEXT("Feb 30 is rejected"), bValid);
	TestTrue(TEXT("Issues contain max days in month error"), Issues.Num() > 0 && Issues[0].Message.Contains(TEXT("exceeds maximum days in month")));

	// 3. Feb 29 (Valid in Leap Year)
	FUDSC_ClimateProbabilityRow Feb29Row = BaseValidRow;
	Feb29Row.Month = 2;
	Feb29Row.Day = 29;
	bValid = ValidateSingleRow(Feb29Row, Issues, Summary);
	TestTrue(TEXT("Feb 29 is accepted (leap year valid)"), bValid);

	// 4. April 31 (April has only 30 days)
	FUDSC_ClimateProbabilityRow Apr31Row = BaseValidRow;
	Apr31Row.Month = 4;
	Apr31Row.Day = 31;
	bValid = ValidateSingleRow(Apr31Row, Issues, Summary);
	TestFalse(TEXT("April 31 is rejected"), bValid);

	// 5. Month out of range (Month = 13, Month = -1, Month = 0 with Day > 0)
	FUDSC_ClimateProbabilityRow Month13Row = BaseValidRow;
	Month13Row.Month = 13;
	bValid = ValidateSingleRow(Month13Row, Issues, Summary);
	TestFalse(TEXT("Month 13 is rejected cleanly without crashing"), bValid);
	TestTrue(TEXT("Issues contain invalid month error"), Issues.Num() > 0 && Issues[0].Message.Contains(TEXT("Invalid Month")));

	FUDSC_ClimateProbabilityRow MonthNegRow = BaseValidRow;
	MonthNegRow.Month = -1;
	bValid = ValidateSingleRow(MonthNegRow, Issues, Summary);
	TestFalse(TEXT("Month -1 is rejected"), bValid);

	FUDSC_ClimateProbabilityRow Month0WithDayRow = BaseValidRow;
	Month0WithDayRow.Month = 0;
	Month0WithDayRow.Day = 10;
	bValid = ValidateSingleRow(Month0WithDayRow, Issues, Summary);
	TestFalse(TEXT("Month 0 with non-zero Day is rejected"), bValid);

	// 6. Day out of range (Day = 32, Day = -1)
	FUDSC_ClimateProbabilityRow Day32Row = BaseValidRow;
	Day32Row.Day = 32;
	bValid = ValidateSingleRow(Day32Row, Issues, Summary);
	TestFalse(TEXT("Day 32 is rejected"), bValid);

	FUDSC_ClimateProbabilityRow DayNegRow = BaseValidRow;
	DayNegRow.Day = -1;
	bValid = ValidateSingleRow(DayNegRow, Issues, Summary);
	TestFalse(TEXT("Day -1 is rejected"), bValid);

	// 7. TimeSlot out of range (TimeSlot = 24, TimeSlot = -2)
	FUDSC_ClimateProbabilityRow Slot24Row = BaseValidRow;
	Slot24Row.TimeSlot = 24;
	bValid = ValidateSingleRow(Slot24Row, Issues, Summary);
	TestFalse(TEXT("TimeSlot 24 is rejected"), bValid);

	FUDSC_ClimateProbabilityRow SlotNeg2Row = BaseValidRow;
	SlotNeg2Row.TimeSlot = -2;
	bValid = ValidateSingleRow(SlotNeg2Row, Issues, Summary);
	TestFalse(TEXT("TimeSlot -2 is rejected"), bValid);

	// 8. Inverted Temperature (Min 30.0 > Max 10.0)
	FUDSC_ClimateProbabilityRow InvertedTempRow = BaseValidRow;
	InvertedTempRow.TemperatureRangeCelsius = FVector2D(30.0f, 10.0f);
	bValid = ValidateSingleRow(InvertedTempRow, Issues, Summary);
	TestFalse(TEXT("Inverted temperature is rejected"), bValid);
	TestTrue(TEXT("Summary mentions temperature min > max"), Issues.Num() > 0 && Issues[0].Message.Contains(TEXT("Temperature min")));

	// 9. Inverted Humidity (Min 80.0 > Max 30.0)
	FUDSC_ClimateProbabilityRow InvertedHumRow = BaseValidRow;
	InvertedHumRow.HumidityRangePercent = FVector2D(80.0f, 30.0f);
	bValid = ValidateSingleRow(InvertedHumRow, Issues, Summary);
	TestFalse(TEXT("Inverted humidity is rejected"), bValid);
	TestTrue(TEXT("Summary mentions humidity min > max"), Issues.Num() > 0 && Issues[0].Message.Contains(TEXT("Humidity min")));

	// 10. Out of bounds humidity (< 0 or > 100)
	FUDSC_ClimateProbabilityRow HumNegativeRow = BaseValidRow;
	HumNegativeRow.HumidityRangePercent = FVector2D(-10.0f, 50.0f);
	bValid = ValidateSingleRow(HumNegativeRow, Issues, Summary);
	TestFalse(TEXT("Negative humidity is rejected"), bValid);

	FUDSC_ClimateProbabilityRow HumAbove100Row = BaseValidRow;
	HumAbove100Row.HumidityRangePercent = FVector2D(50.0f, 110.0f);
	bValid = ValidateSingleRow(HumAbove100Row, Issues, Summary);
	TestFalse(TEXT("Humidity > 100% is rejected"), bValid);

	// 11. Empty WeatherWeights map
	FUDSC_ClimateProbabilityRow EmptyWeightsRow = BaseValidRow;
	EmptyWeightsRow.WeatherWeights.Empty();
	bValid = ValidateSingleRow(EmptyWeightsRow, Issues, Summary);
	TestFalse(TEXT("Empty WeatherWeights is rejected"), bValid);

	// 12. All non-positive weights (0.0 and -5.0)
	FUDSC_ClimateProbabilityRow ZeroWeightsRow = BaseValidRow;
	ZeroWeightsRow.WeatherWeights.Empty();
	ZeroWeightsRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 0.0f);
	ZeroWeightsRow.WeatherWeights.Add(FName(TEXT("Rain_Light")), -5.0f);
	bValid = ValidateSingleRow(ZeroWeightsRow, Issues, Summary);
	TestFalse(TEXT("All zero/negative weights rejected"), bValid);

	// 13. Non-finite weight (NaN)
	FUDSC_ClimateProbabilityRow NanWeightRow = BaseValidRow;
	NanWeightRow.WeatherWeights.Empty();
	NanWeightRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), std::numeric_limits<float>::quiet_NaN());
	bValid = ValidateSingleRow(NanWeightRow, Issues, Summary);
	TestFalse(TEXT("NaN weight is rejected"), bValid);

	// 14. Verify BakeClimateFromDataTable rejects invalid table
	UDataTable* BadTable = NewObject<UDataTable>(GetTransientPackage());
	BadTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();
	BadTable->AddRow(FName(TEXT("BadFeb30")), Feb30Row);
	FString BakeError;
	const bool bBaked = UUDSC_ClimateDataImporter::BakeClimateFromDataTable(Asset, BadTable, BakeError);
	TestFalse(TEXT("Bake fails when table contains invalid row"), bBaked);
	TestFalse(TEXT("Bake error message is populated"), BakeError.IsEmpty());

	// 15. Granularity-aware TimeSlot warnings (Daily mode TimeSlot > 0 and Period mode TimeSlot > 3)
	{
		UUDSC_ClimateProfileAsset* DailyAsset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
		DailyAsset->Granularity = EUDSC_WeatherGranularity::Daily;

		FUDSC_ClimateProbabilityRow DailySlotWarnRow = BaseValidRow;
		DailySlotWarnRow.TimeSlot = 5;
		UDataTable* DailyTable = NewObject<UDataTable>(GetTransientPackage());
		DailyTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();
		DailyTable->AddRow(FName(TEXT("DailyWarnRow")), DailySlotWarnRow);

		TArray<FUDSC_ClimateValidationIssue> DailyIssues;
		FString DailySummary;
		const bool bDailyValid = UUDSC_ClimateDataImporter::ValidateDataTableForBaking(DailyTable, DailyAsset, DailyIssues, DailySummary);
		TestTrue(TEXT("Daily mode with TimeSlot > 0 passes validation with warning"), bDailyValid);
		TestTrue(TEXT("Warning issue generated for Daily TimeSlot > 0"), DailyIssues.Num() > 0 && !DailyIssues[0].bIsError && DailyIssues[0].Message.Contains(TEXT("unused/ignored in Daily")));

		UUDSC_ClimateProfileAsset* PeriodAsset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
		PeriodAsset->Granularity = EUDSC_WeatherGranularity::Period;

		FUDSC_ClimateProbabilityRow PeriodSlotWarnRow = BaseValidRow;
		PeriodSlotWarnRow.TimeSlot = 6;
		UDataTable* PeriodTable = NewObject<UDataTable>(GetTransientPackage());
		PeriodTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();
		PeriodTable->AddRow(FName(TEXT("PeriodWarnRow")), PeriodSlotWarnRow);

		TArray<FUDSC_ClimateValidationIssue> PeriodIssues;
		FString PeriodSummary;
		const bool bPeriodValid = UUDSC_ClimateDataImporter::ValidateDataTableForBaking(PeriodTable, PeriodAsset, PeriodIssues, PeriodSummary);
		TestTrue(TEXT("Period mode with TimeSlot > 3 passes validation with warning"), bPeriodValid);
		TestTrue(TEXT("Warning issue generated for Period TimeSlot > 3"), PeriodIssues.Num() > 0 && !PeriodIssues[0].bIsError && PeriodIssues[0].Message.Contains(TEXT("4-period")));
	}

	return true;
}

// ================================================================================================
// Test 10: Stress_TemplateExport_OverwriteAndPathHandling
// Challenger Stress Test: verifies empty directory handling, overwrite guards (bOverwrite=false),
// and overwrite capability (bOverwrite=true).
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_Stress_TemplateExport_OverwriteAndPathHandlingTest,
	"UDSController.Editor.Importer.Stress_TemplateExport_OverwriteAndPathHandling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_Stress_TemplateExport_OverwriteAndPathHandlingTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1. Empty Directory string -> must fail gracefully
	FString EmptyDirError;
	bool bExportEmpty = UUDSC_ClimateDataImporter::ExportBlankClimateTemplate(TEXT(""), EmptyDirError);
	TestFalse(TEXT("Empty save directory rejected"), bExportEmpty);
	TestFalse(TEXT("Empty directory error message non-empty"), EmptyDirError.IsEmpty());

	// 2. Initial Export to valid temp dir
	const FString TempDir = FPaths::ProjectSavedDir() / TEXT("TempTest_UDSC_Stress_") + FGuid::NewGuid().ToString();
	IFileManager::Get().MakeDirectory(*TempDir, true);
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*TempDir, false, true);
	};

	FString OutJsonPath;
	FString OutCsvPath;
	FString ErrorMessage;
	bool bExport1 = UUDSC_ClimateDataImporter::ExportBlankClimateTemplateEx(TempDir, true, OutJsonPath, OutCsvPath, ErrorMessage);
	TestTrue(TEXT("Initial export succeeds"), bExport1);
	TestTrue(TEXT("Exported JSON exists"), FPaths::FileExists(OutJsonPath));
	TestTrue(TEXT("Exported CSV exists"), FPaths::FileExists(OutCsvPath));

	// 3. Second Export with bOverwrite = false -> must fail and report already exists
	ErrorMessage.Reset();
	bool bExportNoOverwrite = UUDSC_ClimateDataImporter::ExportBlankClimateTemplateEx(TempDir, false, OutJsonPath, OutCsvPath, ErrorMessage);
	TestFalse(TEXT("Export without overwrite fails when file exists"), bExportNoOverwrite);
	TestTrue(TEXT("Error message reports file already exists"), ErrorMessage.Contains(TEXT("already exists")));

	// 3b. [MIN-18] Pre-flight check: if only CSV exists and bOverwrite = false, JSON must NOT be partially written
	IFileManager::Get().Delete(*(TempDir / TEXT("UDSC_ClimateTemplate_SchemaV2.json")));
	FString PartialJsonOut, PartialCsvOut;
	ErrorMessage = TEXT("StaleError");
	const bool bExportPartial = UUDSC_ClimateDataImporter::ExportBlankClimateTemplateEx(TempDir, false, PartialJsonOut, PartialCsvOut, ErrorMessage);
	TestFalse(TEXT("Export without overwrite fails when CSV already exists"), bExportPartial);
	TestFalse(TEXT("JSON was NOT partially written when CSV pre-flight failed"), FPaths::FileExists(TempDir / TEXT("UDSC_ClimateTemplate_SchemaV2.json")));

	// 4. Third Export with bOverwrite = true -> must succeed
	ErrorMessage.Reset();
	bool bExportOverwrite = UUDSC_ClimateDataImporter::ExportBlankClimateTemplateEx(TempDir, true, OutJsonPath, OutCsvPath, ErrorMessage);
	TestTrue(TEXT("Export with overwrite succeeds"), bExportOverwrite);

	return true;
}

// ================================================================================================
// Challenge Test 11: Challenge2_LeapYearAndHierarchyResolution
// Challenger 2 Empirical Test:
// 1. Full 366-day leap-year generation (verifying Feb 29 behavior, exact days per month, and bounds).
// 2. Mode A 4-tier hierarchy priority resolution ((M, D, S) > (M, D, -1) > (M, 0, -1) > (0, 0, -1)).
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_Challenge2_LeapYearAndHierarchyResolutionTest,
	"UDSController.Editor.Importer.Challenge2_LeapYearAndHierarchyResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_Challenge2_LeapYearAndHierarchyResolutionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Asset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created test climate profile asset"), Asset);
	if (!Asset) return false;

	// Populate Palette
	FUDSC_WeatherPaletteEntry EntryClear;
	EntryClear.WeatherPresetId = FName(TEXT("Clear_Skies"));
	EntryClear.Family = EUDSC_WeatherFamily::Clear;
	Asset->WeatherPalette.Add(EntryClear);

	FUDSC_WeatherPaletteEntry EntryCloudy;
	EntryCloudy.WeatherPresetId = FName(TEXT("Cloudy"));
	EntryCloudy.Family = EUDSC_WeatherFamily::Cloudy;
	Asset->WeatherPalette.Add(EntryCloudy);

	FUDSC_WeatherPaletteEntry EntryRain;
	EntryRain.WeatherPresetId = FName(TEXT("Rain_Light"));
	EntryRain.Family = EUDSC_WeatherFamily::Rain;
	EntryRain.bCountsAsRainForGameplay = true;
	Asset->WeatherPalette.Add(EntryRain);

	FUDSC_WeatherPaletteEntry EntryStorm;
	EntryStorm.WeatherPresetId = FName(TEXT("Rain_Thunderstorm"));
	EntryStorm.Family = EUDSC_WeatherFamily::Storm;
	EntryStorm.bCountsAsRainForGameplay = true;
	Asset->WeatherPalette.Add(EntryStorm);

	FUDSC_WeatherPaletteEntry EntrySnow;
	EntrySnow.WeatherPresetId = FName(TEXT("Snow"));
	EntrySnow.Family = EUDSC_WeatherFamily::Snow;
	Asset->WeatherPalette.Add(EntrySnow);

	Asset->Granularity = EUDSC_WeatherGranularity::Period; // 4 slots: 0=Dawn, 1=Morning, 2=Afternoon, 3=Night

	UDataTable* DataTable = NewObject<UDataTable>(GetTransientPackage());
	DataTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();

	// Insert rows in REVERSE priority order to verify score-based resolution is order-independent:
	// Tier 1: August 15 Afternoon Slot (M=8, D=15, S=2) -> Storm=1.0, Temp=(28, 35), Hum=(80, 95)
	FUDSC_ClimateProbabilityRow Tier1Row;
	Tier1Row.Month = 8;
	Tier1Row.Day = 15;
	Tier1Row.TimeSlot = 2;
	Tier1Row.TemperatureRangeCelsius = FVector2D(28.0f, 35.0f);
	Tier1Row.HumidityRangePercent = FVector2D(80.0f, 95.0f);
	Tier1Row.WeatherWeights.Add(FName(TEXT("Rain_Thunderstorm")), 1.0f);
	DataTable->AddRow(FName(TEXT("Row_Tier1_Aug15Slot2")), Tier1Row);

	// Tier 2a: August 15 Day Wildcard (M=8, D=15, S=-1) -> Rain_Light=1.0, Temp=(22, 28), Hum=(70, 85)
	FUDSC_ClimateProbabilityRow Tier2AugRow;
	Tier2AugRow.Month = 8;
	Tier2AugRow.Day = 15;
	Tier2AugRow.TimeSlot = -1;
	Tier2AugRow.TemperatureRangeCelsius = FVector2D(22.0f, 28.0f);
	Tier2AugRow.HumidityRangePercent = FVector2D(70.0f, 85.0f);
	Tier2AugRow.WeatherWeights.Add(FName(TEXT("Rain_Light")), 1.0f);
	DataTable->AddRow(FName(TEXT("Row_Tier2_Aug15Day")), Tier2AugRow);

	// Tier 2b: Leap Day Feb 29 Specific Override (M=2, D=29, S=-1) -> Snow=1.0, Temp=(-5, 0), Hum=(80, 95)
	FUDSC_ClimateProbabilityRow Feb29Row;
	Feb29Row.Month = 2;
	Feb29Row.Day = 29;
	Feb29Row.TimeSlot = -1;
	Feb29Row.TemperatureRangeCelsius = FVector2D(-5.0f, 0.0f);
	Feb29Row.HumidityRangePercent = FVector2D(80.0f, 95.0f);
	Feb29Row.WeatherWeights.Add(FName(TEXT("Snow")), 1.0f);
	DataTable->AddRow(FName(TEXT("Row_Tier2_Feb29LeapDay")), Feb29Row);

	// Tier 3a: August Month Wildcard (M=8, D=0, S=-1) -> Cloudy=1.0, Temp=(20, 26), Hum=(55, 70)
	FUDSC_ClimateProbabilityRow Tier3AugRow;
	Tier3AugRow.Month = 8;
	Tier3AugRow.Day = 0;
	Tier3AugRow.TimeSlot = -1;
	Tier3AugRow.TemperatureRangeCelsius = FVector2D(20.0f, 26.0f);
	Tier3AugRow.HumidityRangePercent = FVector2D(55.0f, 70.0f);
	Tier3AugRow.WeatherWeights.Add(FName(TEXT("Cloudy")), 1.0f);
	DataTable->AddRow(FName(TEXT("Row_Tier3_AugMonth")), Tier3AugRow);

	// Tier 3b: February Month Wildcard (M=2, D=0, S=-1) -> Rain_Light=1.0, Temp=(2, 8), Hum=(65, 85)
	FUDSC_ClimateProbabilityRow FebMonthRow;
	FebMonthRow.Month = 2;
	FebMonthRow.Day = 0;
	FebMonthRow.TimeSlot = -1;
	FebMonthRow.TemperatureRangeCelsius = FVector2D(2.0f, 8.0f);
	FebMonthRow.HumidityRangePercent = FVector2D(65.0f, 85.0f);
	FebMonthRow.WeatherWeights.Add(FName(TEXT("Rain_Light")), 1.0f);
	DataTable->AddRow(FName(TEXT("Row_Tier3_FebMonth")), FebMonthRow);

	// Tier 4: Global Default (M=0, D=0, S=-1) -> Clear_Skies=1.0, Temp=(10, 20), Hum=(50, 60)
	FUDSC_ClimateProbabilityRow GlobalRow;
	GlobalRow.Month = 0;
	GlobalRow.Day = 0;
	GlobalRow.TimeSlot = -1;
	GlobalRow.TemperatureRangeCelsius = FVector2D(10.0f, 20.0f);
	GlobalRow.HumidityRangePercent = FVector2D(50.0f, 60.0f);
	GlobalRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 1.0f);
	DataTable->AddRow(FName(TEXT("Row_Tier4_GlobalDefault")), GlobalRow);

	FString ErrorMessage;
	const bool bBaked = UUDSC_ClimateDataImporter::BakeClimateFromDataTable(Asset, DataTable, ErrorMessage);
	TestTrue(TEXT("DataTable baked successfully"), bBaked);
	TestTrue(TEXT("No bake error message"), ErrorMessage.IsEmpty());

	// --- 1. Leap Year & 366-Day Verification ---
	TestEqual(TEXT("Full leap year contains exactly 366 compiled days"), Asset->CompiledEntries.Num(), 366);

	static const int32 ExpectedDaysInMonth[] = { 0, 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	for (int32 M = 1; M <= 12; ++M)
	{
		int32 CountForMonth = 0;
		for (const FUDSC_CompiledClimateDayEntry& Entry : Asset->CompiledEntries)
		{
			if (Entry.Month == M) ++CountForMonth;
		}
		TestEqual(*FString::Printf(TEXT("Month %d day count is %d"), M, ExpectedDaysInMonth[M]), CountForMonth, ExpectedDaysInMonth[M]);
	}

	const int32 SnowIdx = Asset->GetPaletteIndex(FName(TEXT("Snow")));
	const int32 RainIdx = Asset->GetPaletteIndex(FName(TEXT("Rain_Light")));
	const int32 StormIdx = Asset->GetPaletteIndex(FName(TEXT("Rain_Thunderstorm")));
	const int32 CloudyIdx = Asset->GetPaletteIndex(FName(TEXT("Cloudy")));
	const int32 ClearIdx = Asset->GetPaletteIndex(FName(TEXT("Clear_Skies")));

	// Verify Feb 28 resolves to Feb Month Wildcard (Tier 3) -> Rain_Light=1.0, Temp=(2, 8)
	const FUDSC_CompiledClimateDayEntry* Feb28 = Asset->FindCompiledDay(2, 28);
	TestNotNull(TEXT("Feb 28 exists"), Feb28);
	if (Feb28 && !Feb28->Slots.IsEmpty())
	{
		TestEqual(TEXT("Feb 28 resolves to Tier 3 Rain_Light"), Feb28->Slots[0].NormalizedWeights[RainIdx], 1.0f);
		TestEqual(TEXT("Feb 28 Temp min is 2.0"), Feb28->TemperatureRangeCelsius.X, 2.0);
		TestEqual(TEXT("Feb 28 Temp max is 8.0"), Feb28->TemperatureRangeCelsius.Y, 8.0);
	}

	// Verify Feb 29 resolves to Leap Day Override (Tier 2) -> Snow=1.0, Temp=(-5, 0)
	const FUDSC_CompiledClimateDayEntry* Feb29 = Asset->FindCompiledDay(2, 29);
	TestNotNull(TEXT("Feb 29 exists"), Feb29);
	if (Feb29 && !Feb29->Slots.IsEmpty())
	{
		TestEqual(TEXT("Feb 29 resolves to Tier 2 Snow"), Feb29->Slots[0].NormalizedWeights[SnowIdx], 1.0f);
		TestEqual(TEXT("Feb 29 Temp min is -5.0"), Feb29->TemperatureRangeCelsius.X, -5.0);
		TestEqual(TEXT("Feb 29 Temp max is 0.0"), Feb29->TemperatureRangeCelsius.Y, 0.0);
	}

	// Verify non-existent Feb 30 returns nullptr
	TestNull(TEXT("Feb 30 returns nullptr"), Asset->FindCompiledDay(2, 30));

	// --- 2. Mode A 4-Tier Hierarchy Resolution Verification ---
	const FUDSC_CompiledClimateDayEntry* Aug15 = Asset->FindCompiledDay(8, 15);
	TestNotNull(TEXT("Aug 15 exists"), Aug15);
	if (Aug15 && Aug15->Slots.Num() == 4)
	{
		// Tier 1: Slot 2 must resolve to Exact Slot (Rain_Thunderstorm, Temp 28~35)
		TestEqual(TEXT("Aug 15 Slot 2 resolves to Tier 1 Storm"), Aug15->Slots[2].NormalizedWeights[StormIdx], 1.0f);
		TestEqual(TEXT("Aug 15 Slot 2 Temp min is 28.0"), Aug15->Slots[2].TemperatureRangeCelsius.X, 28.0);
		TestEqual(TEXT("Aug 15 Slot 2 Temp max is 35.0"), Aug15->Slots[2].TemperatureRangeCelsius.Y, 35.0);

		// Tier 2: Slots 0, 1, 3 must fall back to Day Wildcard (Rain_Light, Temp 22~28)
		for (int32 SIdx : { 0, 1, 3 })
		{
			TestEqual(*FString::Printf(TEXT("Aug 15 Slot %d falls back to Tier 2 Rain_Light"), SIdx), Aug15->Slots[SIdx].NormalizedWeights[RainIdx], 1.0f);
			TestEqual(*FString::Printf(TEXT("Aug 15 Slot %d Temp min is 22.0"), SIdx), Aug15->Slots[SIdx].TemperatureRangeCelsius.X, 22.0);
			TestEqual(*FString::Printf(TEXT("Aug 15 Slot %d Temp max is 28.0"), SIdx), Aug15->Slots[SIdx].TemperatureRangeCelsius.Y, 28.0);
		}
	}

	// Tier 3: Aug 16 has no day row, must fall back to Month Wildcard (Cloudy, Temp 20~26)
	const FUDSC_CompiledClimateDayEntry* Aug16 = Asset->FindCompiledDay(8, 16);
	TestNotNull(TEXT("Aug 16 exists"), Aug16);
	if (Aug16 && !Aug16->Slots.IsEmpty())
	{
		for (int32 SIdx = 0; SIdx < Aug16->Slots.Num(); ++SIdx)
		{
			TestEqual(*FString::Printf(TEXT("Aug 16 Slot %d falls back to Tier 3 Cloudy"), SIdx), Aug16->Slots[SIdx].NormalizedWeights[CloudyIdx], 1.0f);
			TestEqual(*FString::Printf(TEXT("Aug 16 Slot %d Temp min is 20.0"), SIdx), Aug16->Slots[SIdx].TemperatureRangeCelsius.X, 20.0);
			TestEqual(*FString::Printf(TEXT("Aug 16 Slot %d Temp max is 26.0"), SIdx), Aug16->Slots[SIdx].TemperatureRangeCelsius.Y, 26.0);
		}
	}

	// Tier 4: Jan 1 has no month row, must fall back to Global Default (Clear_Skies, Temp 10~20)
	const FUDSC_CompiledClimateDayEntry* Jan1 = Asset->FindCompiledDay(1, 1);
	TestNotNull(TEXT("Jan 1 exists"), Jan1);
	if (Jan1 && !Jan1->Slots.IsEmpty())
	{
		for (int32 SIdx = 0; SIdx < Jan1->Slots.Num(); ++SIdx)
		{
			TestEqual(*FString::Printf(TEXT("Jan 1 Slot %d falls back to Tier 4 Clear_Skies"), SIdx), Jan1->Slots[SIdx].NormalizedWeights[ClearIdx], 1.0f);
			TestEqual(*FString::Printf(TEXT("Jan 1 Slot %d Temp min is 10.0"), SIdx), Jan1->Slots[SIdx].TemperatureRangeCelsius.X, 10.0);
			TestEqual(*FString::Printf(TEXT("Jan 1 Slot %d Temp max is 20.0"), SIdx), Jan1->Slots[SIdx].TemperatureRangeCelsius.Y, 20.0);
		}
	}

	return true;
}

// ================================================================================================
// Challenge Test 12: Challenge2_TemplateExportRoundtrip
// Challenger 2 Empirical Test:
// Stresses full roundtrip parsing and baking of exported templates:
// 1. GenerateBlankJsonTemplateString() imported into UUDSC_ClimateProfileAsset via ImportClimateFromJsonString.
// 2. GenerateBlankCsvTemplateString() imported into UDataTable via CreateTableFromCSVString,
//    validated via ValidateDataTableForBaking, and baked via BakeClimateFromDataTable.
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_Challenge2_TemplateExportRoundtripTest,
	"UDSController.Editor.Importer.Challenge2_TemplateExportRoundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_Challenge2_TemplateExportRoundtripTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// Part 1: JSON Template Roundtrip
	{
		const FString JsonString = UUDSC_ClimateDataImporter::GenerateBlankJsonTemplateString();
		TestFalse(TEXT("Blank JSON template string is non-empty"), JsonString.IsEmpty());

		UUDSC_ClimateProfileAsset* JsonAsset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
		TestNotNull(TEXT("Created test JSON profile asset"), JsonAsset);
		if (!JsonAsset) return false;

		FString ErrorMessage;
		const bool bJsonImported = UUDSC_ClimateDataImporter::ImportClimateFromJsonString(JsonAsset, JsonString, ErrorMessage);
		TestTrue(TEXT("Exported blank JSON template parsed back successfully"), bJsonImported);
		TestTrue(TEXT("No JSON import error message"), ErrorMessage.IsEmpty());

		TestEqual(TEXT("Template granularity is Period"), JsonAsset->Granularity, EUDSC_WeatherGranularity::Period);
		TestEqual(TEXT("Template weather palette count is 8"), JsonAsset->WeatherPalette.Num(), 8);
		TestEqual(TEXT("Template compiled entries count is 2"), JsonAsset->CompiledEntries.Num(), 2);
		TestEqual(TEXT("Template latitude is 48.8566"), JsonAsset->Geography.Latitude, 48.8566f);
		TestEqual(TEXT("Template longitude is 2.3522"), JsonAsset->Geography.Longitude, 2.3522f);
		TestEqual(TEXT("Template time_zone is 1.0"), JsonAsset->Geography.TimeZone, 1.0f);
		TestTrue(TEXT("Template use_dst is true"), JsonAsset->Geography.bApplyDaylightSavingTime);

		// Verify Jan 1 entry
		const FUDSC_CompiledClimateDayEntry* Jan1 = JsonAsset->FindCompiledDay(1, 1);
		TestNotNull(TEXT("Jan 1 entry exists in template"), Jan1);
		if (Jan1)
		{
			TestEqual(TEXT("Jan 1 has 4 slots"), Jan1->Slots.Num(), 4);
			TestEqual(TEXT("Jan 1 temp min is 1.5"), Jan1->TemperatureRangeCelsius.X, 1.5);
			TestEqual(TEXT("Jan 1 temp max is 7.2"), Jan1->TemperatureRangeCelsius.Y, 7.2);
			TestEqual(TEXT("Jan 1 hum min is 70.0"), Jan1->HumidityRangePercent.X, 70.0);
			TestEqual(TEXT("Jan 1 hum max is 92.0"), Jan1->HumidityRangePercent.Y, 92.0);
		}

		// Verify July 15 entry
		const FUDSC_CompiledClimateDayEntry* July15 = JsonAsset->FindCompiledDay(7, 15);
		TestNotNull(TEXT("July 15 entry exists in template"), July15);
		if (July15)
		{
			TestEqual(TEXT("July 15 has 4 slots"), July15->Slots.Num(), 4);
			TestEqual(TEXT("July 15 temp min is 18.0"), July15->TemperatureRangeCelsius.X, 18.0);
			TestEqual(TEXT("July 15 temp max is 32.5"), July15->TemperatureRangeCelsius.Y, 32.5);
		}
	}

	// Part 2: CSV Template Roundtrip
	{
		const FString CsvString = UUDSC_ClimateDataImporter::GenerateBlankCsvTemplateString();
		TestFalse(TEXT("Blank CSV template string is non-empty"), CsvString.IsEmpty());

		UDataTable* ImportedTable = NewObject<UDataTable>(GetTransientPackage());
		ImportedTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();

		const TArray<FString> Problems = ImportedTable->CreateTableFromCSVString(CsvString);
		TestTrue(TEXT("CreateTableFromCSVString produced no fatal problems"), Problems.IsEmpty());
		TestEqual(TEXT("Imported table row count is 4"), ImportedTable->GetRowMap().Num(), 4);

		UUDSC_ClimateProfileAsset* CsvAsset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
		TestNotNull(TEXT("Created test CSV profile asset"), CsvAsset);
		if (!CsvAsset) return false;

		CsvAsset->Granularity = EUDSC_WeatherGranularity::Hourly;

		// Validate imported table
		TArray<FUDSC_ClimateValidationIssue> Issues;
		FString Summary;
		const bool bValid = UUDSC_ClimateDataImporter::ValidateDataTableForBaking(ImportedTable, CsvAsset, Issues, Summary);
		TestTrue(TEXT("Imported CSV table passes validation"), bValid);
		TestTrue(TEXT("Zero validation issues"), Issues.IsEmpty());

		// Bake into profile asset
		FString BakeErrorMessage;
		const bool bBaked = UUDSC_ClimateDataImporter::BakeClimateFromDataTable(CsvAsset, ImportedTable, BakeErrorMessage);
		TestTrue(TEXT("Imported CSV table bakes successfully"), bBaked);
		TestTrue(TEXT("No bake error message"), BakeErrorMessage.IsEmpty());

		// Verify baked asset contains all 366 days
		TestEqual(TEXT("Baked asset contains 366 compiled days"), CsvAsset->CompiledEntries.Num(), 366);

		// Verify July 15 afternoon slot (Slot 14: 14:00) in baked asset
		const FUDSC_CompiledClimateDayEntry* July15 = CsvAsset->FindCompiledDay(7, 15);
		TestNotNull(TEXT("July 15 exists in baked CSV asset"), July15);
		if (July15 && July15->Slots.Num() == 24)
		{
			const int32 ThunderIdx = CsvAsset->GetPaletteIndex(FName(TEXT("Rain_Thunderstorm")));
			TestTrue(TEXT("Thunder preset is in palette"), ThunderIdx != INDEX_NONE);
			if (ThunderIdx != INDEX_NONE)
			{
				TestTrue(TEXT("Slot 14 has Thunder weight > 0"), July15->Slots[14].NormalizedWeights[ThunderIdx] > 0.5f);
				// [MAJ-30] Verify Rain_Thunderstorm auto-classifies as Storm (not Rain) and counts as rain
				TestEqual(TEXT("Rain_Thunderstorm family is Storm"), CsvAsset->WeatherPalette[ThunderIdx].Family, EUDSC_WeatherFamily::Storm);
				TestTrue(TEXT("Rain_Thunderstorm counts as rain"), CsvAsset->WeatherPalette[ThunderIdx].bCountsAsRainForGameplay);
			}
		}

		// [MAJ-30] Verify Sand_Dust_Storm / Snow_Blizzard / Rain_Thunderstorm keyword priority & deterministic palette order
		{
			UDataTable* FamilyTable = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
			FamilyTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();
			FUDSC_ClimateProbabilityRow FamilyRow;
			FamilyRow.Month = 0;
			FamilyRow.Day = 0;
			FamilyRow.TimeSlot = -1;
			FamilyRow.TemperatureRangeCelsius = FVector2D(5.0f, 20.0f);
			FamilyRow.HumidityRangePercent = FVector2D(30.0f, 60.0f);
			FamilyRow.WeatherWeights.Add(FName(TEXT("Sand_Dust_Storm")), 25.0f);
			FamilyRow.WeatherWeights.Add(FName(TEXT("Rain_Thunderstorm")), 25.0f);
			FamilyRow.WeatherWeights.Add(FName(TEXT("Snow_Blizzard")), 25.0f);
			FamilyRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 25.0f);
			FamilyTable->AddRow(FName(TEXT("FamilyRow")), FamilyRow);

			UUDSC_ClimateProfileAsset* FamilyAsset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage(), NAME_None, RF_Transient);
			FamilyAsset->Granularity = EUDSC_WeatherGranularity::Daily;
			FString FamilyBakeError;
			TestTrue(TEXT("Family priority DataTable bakes cleanly"), UUDSC_ClimateDataImporter::BakeClimateFromDataTable(FamilyAsset, FamilyTable, FamilyBakeError));
			TestEqual(TEXT("Auto palette has 4 entries"), FamilyAsset->WeatherPalette.Num(), 4);
			if (FamilyAsset->WeatherPalette.Num() == 4)
			{
				// Deterministic lexical order: Clear_Skies, Rain_Thunderstorm, Sand_Dust_Storm, Snow_Blizzard
				TestEqual(TEXT("Palette[0] deterministic sort"), FamilyAsset->WeatherPalette[0].WeatherPresetId, FName(TEXT("Clear_Skies")));
				TestEqual(TEXT("Palette[1] deterministic sort"), FamilyAsset->WeatherPalette[1].WeatherPresetId, FName(TEXT("Rain_Thunderstorm")));
				TestEqual(TEXT("Palette[2] deterministic sort"), FamilyAsset->WeatherPalette[2].WeatherPresetId, FName(TEXT("Sand_Dust_Storm")));
				TestEqual(TEXT("Palette[3] deterministic sort"), FamilyAsset->WeatherPalette[3].WeatherPresetId, FName(TEXT("Snow_Blizzard")));

				TestEqual(TEXT("Rain_Thunderstorm -> Storm"), FamilyAsset->WeatherPalette[1].Family, EUDSC_WeatherFamily::Storm);
				TestTrue(TEXT("Rain_Thunderstorm -> bCountsAsRainForGameplay=true"), FamilyAsset->WeatherPalette[1].bCountsAsRainForGameplay);
				TestEqual(TEXT("Sand_Dust_Storm -> Dust"), FamilyAsset->WeatherPalette[2].Family, EUDSC_WeatherFamily::Dust);
				TestFalse(TEXT("Sand_Dust_Storm -> bCountsAsRainForGameplay=false"), FamilyAsset->WeatherPalette[2].bCountsAsRainForGameplay);
				TestEqual(TEXT("Snow_Blizzard -> Snow"), FamilyAsset->WeatherPalette[3].Family, EUDSC_WeatherFamily::Snow);
				TestFalse(TEXT("Snow_Blizzard -> bCountsAsRainForGameplay=false"), FamilyAsset->WeatherPalette[3].bCountsAsRainForGameplay);
			}
			FamilyTable->MarkAsGarbage();
			FamilyAsset->MarkAsGarbage();
		}
	}

	return true;
}

// ================================================================================================
// Test 11: ImportJson_SchemaV2_InputSanitization
// Verifies temperature swap (min > max), humidity clamping [0, 100], and non-finite/negative weight handling.
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_ImportJson_SchemaV2_InputSanitizationTest,
	"UDSController.Editor.Importer.ImportJson_SchemaV2_InputSanitization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_ImportJson_SchemaV2_InputSanitizationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Asset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created test climate profile asset"), Asset);
	if (!Asset) return false;

	const FString DirtyJsonV2 = TEXT(R"json({
		"schema_version": 2,
		"region_name": "Sanitization_Test",
		"weather_palette": [
			{ "preset_name": "Sun", "display_name": "Sun", "family": "Clear" },
			{ "preset_name": "Rain", "display_name": "Rain", "family": "Rain" }
		],
		"entries": [
			{
				"m": 7,
				"d": 15,
				"temp_min": 35.0,
				"temp_max": 15.0,
				"humidity_min": -20.0,
				"humidity_max": 150.0,
				"slots": [
					[-0.5, 1.5]
				]
			}
		]
	})json");

	FString ErrorMessage;
	const bool bImported = UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, DirtyJsonV2, ErrorMessage);
	TestTrue(TEXT("Dirty Schema v2 JSON imported successfully with sanitization"), bImported);
	TestTrue(TEXT("No error message on sanitization"), ErrorMessage.IsEmpty());
	TestEqual(TEXT("Compiled entries count is 1"), Asset->CompiledEntries.Num(), 1);

	if (Asset->CompiledEntries.Num() == 1)
	{
		const FUDSC_CompiledClimateDayEntry& Day = Asset->CompiledEntries[0];
		// Temperature was swapped: min <= max
		TestEqual(TEXT("Sanitized TempMin is 15.0"), Day.TemperatureRangeCelsius.X, 15.0);
		TestEqual(TEXT("Sanitized TempMax is 35.0"), Day.TemperatureRangeCelsius.Y, 35.0);

		// Humidity was clamped: [0.0, 100.0]
		TestEqual(TEXT("Sanitized HumMin clamped to 0.0"), Day.HumidityRangePercent.X, 0.0);
		TestEqual(TEXT("Sanitized HumMax clamped to 100.0"), Day.HumidityRangePercent.Y, 100.0);

		if (Day.Slots.Num() == 1)
		{
			const FUDSC_CompiledClimateSlot& Slot = Day.Slots[0];
			TestEqual(TEXT("Slot has 2 weights"), Slot.NormalizedWeights.Num(), 2);
			if (Slot.NormalizedWeights.Num() == 2)
			{
				// Negative weight -0.5 was clamped to 0.0, 1.5 was normalized to 1.0
				TestEqual(TEXT("Negative weight clamped to 0"), Slot.NormalizedWeights[0], 0.0f);
				TestEqual(TEXT("Positive weight normalized to 1.0"), Slot.NormalizedWeights[1], 1.0f);
			}
		}
	}

	return true;
}

// ================================================================================================
// Test 14: Adversarial_MonthDayCombinations_ZeroCrash
// Challenger Stress Test:
// Exhaustively tests all 81 combinations of Month x Day values:
// Months: { -100, -1, 0, 1, 2, 12, 13, 14, 9999 }
// Days:   { -1, 0, 1, 28, 29, 30, 31, 32, 999 }
// Specifically verifies:
// 1. Zero engine crashes / assertions for out-of-range months (e.g. 13, 14, 9999, -1, -100).
// 2. Month 0 with Day 0 accepted as global default (Tier 4).
// 3. Month 0 with Day > 0 rejected as invalid.
// 4. Leap year Feb 29 accepted, Feb 30 rejected.
// 5. Daily TimeSlot > 0 warning emission.
// 6. Period TimeSlot > 3 warning emission.
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_Adversarial_MonthDayCombinations_ZeroCrashTest,
	"UDSController.Editor.Importer.Adversarial_MonthDayCombinations_ZeroCrash",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_Adversarial_MonthDayCombinations_ZeroCrashTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Asset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
	TestNotNull(TEXT("Created test climate profile asset"), Asset);
	if (!Asset) return false;

	Asset->Granularity = EUDSC_WeatherGranularity::Period;

	const TArray<int32> TestMonths = { -100, -1, 0, 1, 2, 12, 13, 14, 9999 };
	const TArray<int32> TestDays = { -1, 0, 1, 28, 29, 30, 31, 32, 999 };

	int32 TotalTestedCombinations = 0;
	int32 TotalExpectedValid = 0;
	int32 TotalExpectedInvalid = 0;

	for (const int32 Month : TestMonths)
	{
		for (const int32 Day : TestDays)
		{
			++TotalTestedCombinations;

			UDataTable* TestTable = NewObject<UDataTable>(GetTransientPackage());
			TestTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();

			FUDSC_ClimateProbabilityRow Row;
			Row.Month = Month;
			Row.Day = Day;
			Row.TimeSlot = -1;
			Row.TemperatureRangeCelsius = FVector2D(10.0f, 20.0f);
			Row.HumidityRangePercent = FVector2D(50.0f, 60.0f);
			Row.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 100.0f);

			TestTable->AddRow(FName(*FString::Printf(TEXT("Row_M%d_D%d"), Month, Day)), Row);

			TArray<FUDSC_ClimateValidationIssue> Issues;
			FString Summary;

			// This MUST NOT crash or assert under any circumstances
			const bool bValid = UUDSC_ClimateDataImporter::ValidateDataTableForBaking(TestTable, Asset, Issues, Summary);

			// Determine mathematical validity oracle
			bool bExpectValid = false;
			if (Month == 0 && Day == 0)
			{
				bExpectValid = true; // Global default
			}
			else if (Month >= 1 && Month <= 12)
			{
				if (Day == 0)
				{
					bExpectValid = true; // Month wildcard
				}
				else if (Day >= 1 && Day <= FDateTime::DaysInMonth(2024, Month))
				{
					bExpectValid = true; // Valid day in month
				}
			}

			if (bExpectValid)
			{
				++TotalExpectedValid;
				TestTrue(*FString::Printf(TEXT("M=%d, D=%d should be valid"), Month, Day), bValid);
				TestEqual(*FString::Printf(TEXT("M=%d, D=%d should have 0 issues"), Month, Day), Issues.Num(), 0);
			}
			else
			{
				++TotalExpectedInvalid;
				TestFalse(*FString::Printf(TEXT("M=%d, D=%d should be invalid"), Month, Day), bValid);
				TestTrue(*FString::Printf(TEXT("M=%d, D=%d should have at least 1 error issue"), Month, Day), Issues.Num() > 0);
			}
		}
	}

	TestEqual(TEXT("Tested exactly 81 Month/Day combinations"), TotalTestedCombinations, 81);
	TestTrue(TEXT("Found valid combinations"), TotalExpectedValid > 0);
	TestTrue(TEXT("Found invalid combinations"), TotalExpectedInvalid > 0);

	// Detailed granularity warning checks
	// Daily mode: TimeSlot == 0 has 0 warnings; TimeSlot > 0 has warning
	{
		UUDSC_ClimateProfileAsset* DailyAsset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
		DailyAsset->Granularity = EUDSC_WeatherGranularity::Daily;

		UDataTable* DailyTable0 = NewObject<UDataTable>(GetTransientPackage());
		DailyTable0->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();
		FUDSC_ClimateProbabilityRow DailyRow0;
		DailyRow0.Month = 5;
		DailyRow0.Day = 10;
		DailyRow0.TimeSlot = 0;
		DailyRow0.TemperatureRangeCelsius = FVector2D(10.0f, 20.0f);
		DailyRow0.HumidityRangePercent = FVector2D(50.0f, 60.0f);
		DailyRow0.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 10.0f);
		DailyTable0->AddRow(FName(TEXT("Daily0")), DailyRow0);

		TArray<FUDSC_ClimateValidationIssue> DailyIssues0;
		FString DailySummary0;
		bool bValid0 = UUDSC_ClimateDataImporter::ValidateDataTableForBaking(DailyTable0, DailyAsset, DailyIssues0, DailySummary0);
		TestTrue(TEXT("Daily TimeSlot 0 is valid"), bValid0);
		TestEqual(TEXT("Daily TimeSlot 0 has 0 issues"), DailyIssues0.Num(), 0);

		for (int32 BadSlot : { 1, 2, 5, 23 })
		{
			UDataTable* DailyTableSlot = NewObject<UDataTable>(GetTransientPackage());
			DailyTableSlot->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();
			FUDSC_ClimateProbabilityRow DailyRowSlot = DailyRow0;
			DailyRowSlot.TimeSlot = BadSlot;
			DailyTableSlot->AddRow(FName(TEXT("DailyBadSlot")), DailyRowSlot);

			TArray<FUDSC_ClimateValidationIssue> SlotIssues;
			FString SlotSummary;
			bool bSlotValid = UUDSC_ClimateDataImporter::ValidateDataTableForBaking(DailyTableSlot, DailyAsset, SlotIssues, SlotSummary);
			TestTrue(*FString::Printf(TEXT("Daily TimeSlot %d remains valid (warning only)"), BadSlot), bSlotValid);
			TestTrue(*FString::Printf(TEXT("Daily TimeSlot %d emitted warning"), BadSlot), SlotIssues.Num() == 1 && !SlotIssues[0].bIsError && SlotIssues[0].Message.Contains(TEXT("unused/ignored in Daily")));
		}
	}

	// Period mode: TimeSlot 0..3 has 0 warnings; TimeSlot > 3 has warning
	{
		UUDSC_ClimateProfileAsset* PeriodAsset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage());
		PeriodAsset->Granularity = EUDSC_WeatherGranularity::Period;

		for (int32 GoodSlot : { 0, 1, 2, 3 })
		{
			UDataTable* PeriodTableGood = NewObject<UDataTable>(GetTransientPackage());
			PeriodTableGood->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();
			FUDSC_ClimateProbabilityRow PeriodRow;
			PeriodRow.Month = 5;
			PeriodRow.Day = 10;
			PeriodRow.TimeSlot = GoodSlot;
			PeriodRow.TemperatureRangeCelsius = FVector2D(10.0f, 20.0f);
			PeriodRow.HumidityRangePercent = FVector2D(50.0f, 60.0f);
			PeriodRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 10.0f);
			PeriodTableGood->AddRow(FName(TEXT("PeriodGood")), PeriodRow);

			TArray<FUDSC_ClimateValidationIssue> GoodIssues;
			FString GoodSummary;
			bool bGoodValid = UUDSC_ClimateDataImporter::ValidateDataTableForBaking(PeriodTableGood, PeriodAsset, GoodIssues, GoodSummary);
			TestTrue(*FString::Printf(TEXT("Period TimeSlot %d is valid"), GoodSlot), bGoodValid);
			TestEqual(*FString::Printf(TEXT("Period TimeSlot %d has 0 issues"), GoodSlot), GoodIssues.Num(), 0);
		}

		for (int32 BadSlot : { 4, 5, 12, 23 })
		{
			UDataTable* PeriodTableBad = NewObject<UDataTable>(GetTransientPackage());
			PeriodTableBad->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();
			FUDSC_ClimateProbabilityRow PeriodRow;
			PeriodRow.Month = 5;
			PeriodRow.Day = 10;
			PeriodRow.TimeSlot = BadSlot;
			PeriodRow.TemperatureRangeCelsius = FVector2D(10.0f, 20.0f);
			PeriodRow.HumidityRangePercent = FVector2D(50.0f, 60.0f);
			PeriodRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 10.0f);
			PeriodTableBad->AddRow(FName(TEXT("PeriodBad")), PeriodRow);

			TArray<FUDSC_ClimateValidationIssue> BadIssues;
			FString BadSummary;
			bool bBadValid = UUDSC_ClimateDataImporter::ValidateDataTableForBaking(PeriodTableBad, PeriodAsset, BadIssues, BadSummary);
			TestTrue(*FString::Printf(TEXT("Period TimeSlot %d remains valid (warning only)"), BadSlot), bBadValid);
			TestTrue(*FString::Printf(TEXT("Period TimeSlot %d emitted warning"), BadSlot), BadIssues.Num() == 1 && !BadIssues[0].bIsError && BadIssues[0].Message.Contains(TEXT("invalid for 4-period mode")));
		}
	}

	return true;
}

// ================================================================================================
// Test 15: NonDestructiveFailure_PreservesTargetAsset
// Verifies malformed or out-of-range JSON (e.g. Month: 13, Feb 30, duplicate/empty weather IDs,
// non-numeric weights) and invalid DataTables leave existing TargetAsset data completely intact.
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_NonDestructiveFailure_PreservesTargetAssetTest,
	"UDSController.Editor.Importer.NonDestructiveFailure_PreservesTargetAsset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_NonDestructiveFailure_PreservesTargetAssetTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	UUDSC_ClimateProfileAsset* Asset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("Created baseline climate profile asset"), Asset);
	if (!Asset) return false;

	Asset->Geography.Latitude = 35.6762f;
	Asset->Geography.Longitude = 139.6503f;
	Asset->Geography.TimeZone = 9.0f;
	Asset->Granularity = EUDSC_WeatherGranularity::Daily;
	Asset->SourceType = EUDSC_ClimateSourceType::BakedAssetData;

	FUDSC_WeatherPaletteEntry OrigSun;
	OrigSun.WeatherPresetId = FName(TEXT("Original_Sun"));
	OrigSun.Family = EUDSC_WeatherFamily::Clear;
	FUDSC_WeatherPaletteEntry OrigRain;
	OrigRain.WeatherPresetId = FName(TEXT("Original_Rain"));
	OrigRain.Family = EUDSC_WeatherFamily::Rain;
	OrigRain.bCountsAsRainForGameplay = true;
	Asset->WeatherPalette = { OrigSun, OrigRain };

	FUDSC_CompiledClimateDayEntry OrigDay;
	OrigDay.Month = 4;
	OrigDay.Day = 10;
	OrigDay.SampleYears = 25;
	OrigDay.TemperatureRangeCelsius = FVector2D(12.0f, 22.0f);
	OrigDay.HumidityRangePercent = FVector2D(45.0f, 65.0f);
	FUDSC_CompiledClimateSlot OrigSlot;
	OrigSlot.SlotIndex = 0;
	OrigSlot.TemperatureRangeCelsius = OrigDay.TemperatureRangeCelsius;
	OrigSlot.HumidityRangePercent = OrigDay.HumidityRangePercent;
	OrigSlot.NormalizedWeights = { 0.75f, 0.25f };
	OrigDay.Slots.Add(OrigSlot);
	Asset->CompiledEntries = { OrigDay };

	auto VerifyAssetUntouched = [this, Asset](const TCHAR* CaseLabel)
	{
		TestNearlyEqual(*FString::Printf(TEXT("[%s] Latitude preserved"), CaseLabel), Asset->Geography.Latitude, 35.6762f);
		TestNearlyEqual(*FString::Printf(TEXT("[%s] Longitude preserved"), CaseLabel), Asset->Geography.Longitude, 139.6503f);
		TestNearlyEqual(*FString::Printf(TEXT("[%s] TimeZone preserved"), CaseLabel), Asset->Geography.TimeZone, 9.0f);
		TestEqual(*FString::Printf(TEXT("[%s] Granularity preserved"), CaseLabel), Asset->Granularity, EUDSC_WeatherGranularity::Daily);
		TestEqual(*FString::Printf(TEXT("[%s] SourceType preserved"), CaseLabel), Asset->SourceType, EUDSC_ClimateSourceType::BakedAssetData);
		TestEqual(*FString::Printf(TEXT("[%s] WeatherPalette count preserved"), CaseLabel), Asset->WeatherPalette.Num(), 2);
		if (Asset->WeatherPalette.Num() == 2)
		{
			TestEqual(*FString::Printf(TEXT("[%s] Palette[0] preserved"), CaseLabel), Asset->WeatherPalette[0].WeatherPresetId, FName(TEXT("Original_Sun")));
			TestEqual(*FString::Printf(TEXT("[%s] Palette[1] preserved"), CaseLabel), Asset->WeatherPalette[1].WeatherPresetId, FName(TEXT("Original_Rain")));
		}
		TestEqual(*FString::Printf(TEXT("[%s] CompiledEntries count preserved"), CaseLabel), Asset->CompiledEntries.Num(), 1);
		if (Asset->CompiledEntries.Num() == 1)
		{
			const FUDSC_CompiledClimateDayEntry& Kept = Asset->CompiledEntries[0];
			TestEqual(*FString::Printf(TEXT("[%s] Day Month preserved"), CaseLabel), Kept.Month, 4);
			TestEqual(*FString::Printf(TEXT("[%s] Day Day preserved"), CaseLabel), Kept.Day, 10);
			TestEqual(*FString::Printf(TEXT("[%s] Day SampleYears preserved"), CaseLabel), Kept.SampleYears, 25);
			TestEqual(*FString::Printf(TEXT("[%s] Day Slots count preserved"), CaseLabel), Kept.Slots.Num(), 1);
			if (Kept.Slots.Num() == 1 && Kept.Slots[0].NormalizedWeights.Num() == 2)
			{
				TestNearlyEqual(*FString::Printf(TEXT("[%s] Slot weight[0] preserved"), CaseLabel), Kept.Slots[0].NormalizedWeights[0], 0.75f);
				TestNearlyEqual(*FString::Printf(TEXT("[%s] Slot weight[1] preserved"), CaseLabel), Kept.Slots[0].NormalizedWeights[1], 0.25f);
			}
		}
	};

	// 1. Schema v2 Month: 13 (even with valid header fields that would otherwise overwrite Geography/Palette/Granularity)
	{
		const FString Month13Json = TEXT(R"json({
			"schema_version": 2,
			"location": { "latitude": -10.0, "longitude": -20.0, "time_zone": -5.0 },
			"granularity": "Hourly",
			"weather_ids": ["New_A", "New_B", "New_C"],
			"entries": [
				{ "m": 1, "d": 1, "slots": [[0.5, 0.3, 0.2]] },
				{ "m": 13, "d": 1, "slots": [[0.5, 0.3, 0.2]] }
			]
		})json");
		FString Error;
		TestFalse(TEXT("Month 13 Schema v2 JSON rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, Month13Json, Error));
		TestFalse(TEXT("Month 13 Schema v2 error message populated"), Error.IsEmpty());
		VerifyAssetUntouched(TEXT("SchemaV2_Month13"));
	}

	// 2. Schema v2 Feb 30 (out-of-range Day for Month 2)
	{
		const FString Feb30Json = TEXT(R"json({
			"schema_version": 2,
			"weather_ids": ["New_A"],
			"entries": [
				{ "m": 2, "d": 30, "slots": [[1.0]] }
			]
		})json");
		FString Error;
		TestFalse(TEXT("Feb 30 Schema v2 JSON rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, Feb30Json, Error));
		TestFalse(TEXT("Feb 30 error message populated"), Error.IsEmpty());
		VerifyAssetUntouched(TEXT("SchemaV2_Feb30"));
	}

	// 3. Empty weather ID & duplicate weather IDs
	{
		const FString EmptyWeatherIdJson = TEXT(R"json({
			"schema_version": 2,
			"weather_ids": ["New_A", "   "],
			"entries": [
				{ "m": 5, "d": 1, "slots": [[0.5, 0.5]] }
			]
		})json");
		FString Error;
		TestFalse(TEXT("Empty weather ID rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, EmptyWeatherIdJson, Error));
		TestFalse(TEXT("Empty weather ID error populated"), Error.IsEmpty());
		VerifyAssetUntouched(TEXT("SchemaV2_EmptyWeatherId"));

		const FString DuplicateWeatherIdJson = TEXT(R"json({
			"schema_version": 2,
			"weather_ids": ["Dup_Weather", "Dup_Weather"],
			"entries": [
				{ "m": 5, "d": 1, "slots": [[0.5, 0.5]] }
			]
		})json");
		Error.Reset();
		TestFalse(TEXT("Duplicate weather ID rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, DuplicateWeatherIdJson, Error));
		TestFalse(TEXT("Duplicate weather ID error populated"), Error.IsEmpty());
		VerifyAssetUntouched(TEXT("SchemaV2_DuplicateWeatherId"));
	}

	// 4. Non-numeric weight in slot array
	{
		const FString BadWeightJson = TEXT(R"json({
			"schema_version": 2,
			"weather_ids": ["New_A", "New_B"],
			"entries": [
				{ "m": 6, "d": 15, "slots": [["invalid_weight", 1.0]] }
			]
		})json");
		FString Error;
		TestFalse(TEXT("Non-numeric weight rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, BadWeightJson, Error));
		TestFalse(TEXT("Non-numeric weight error populated"), Error.IsEmpty());
		VerifyAssetUntouched(TEXT("SchemaV2_BadWeight"));
	}

	// 5. Legacy v1 JSON with Month: 13 (must route schema_version: 1 to LegacyV1 and report Invalid Month)
	{
		const FString LegacyMonth13Json = TEXT(R"json({
			"schema_version": 1,
			"latitude": 12.0,
			"longitude": 34.0,
			"weather_ids": ["Clear_Skies"],
			"days": [
				{ "m": 13, "d": 5, "periods": [[1.0], [1.0], [1.0], [1.0]] }
			]
		})json");
		FString Error;
		TestFalse(TEXT("Legacy v1 Month 13 rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, LegacyMonth13Json, Error));
		TestTrue(TEXT("Legacy v1 Month 13 routed into LegacyV1 and reported 'Invalid Month'"), Error.Contains(TEXT("Invalid Month")));
		VerifyAssetUntouched(TEXT("LegacyV1_Month13"));
	}

	// 6. ImportClimateProfileFromJsonFile with Month: 13 file on disk
	{
		const FString TempJsonPath = FPaths::ProjectSavedDir() / TEXT("TempTest_UDSC_BadMonth13_") + FGuid::NewGuid().ToString() + TEXT(".json");
		ON_SCOPE_EXIT
		{
			if (FPaths::FileExists(TempJsonPath)) IFileManager::Get().Delete(*TempJsonPath);
		};
		const FString BadFileJson = TEXT(R"json({
			"schema_version": 2,
			"weather_ids": ["File_Weather"],
			"entries": [
				{ "m": 13, "d": 1, "slots": [[1.0]] }
			]
		})json");
		FFileHelper::SaveStringToFile(BadFileJson, *TempJsonPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);

		FString Error;
		TestFalse(TEXT("ImportClimateProfileFromJsonFile rejects Month 13 file"), UUDSC_ClimateDataImporter::ImportClimateProfileFromJsonFile(Asset, TempJsonPath, Error));
		TestFalse(TEXT("ImportClimateProfileFromJsonFile populates error"), Error.IsEmpty());
		VerifyAssetUntouched(TEXT("FileImport_Month13"));
	}

	// 7. BakeClimateFromDataTable with out-of-range Month: 13
	{
		UDataTable* BadTable = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
		BadTable->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();
		FUDSC_ClimateProbabilityRow BadRow;
		BadRow.Month = 13;
		BadRow.Day = 1;
		BadRow.TimeSlot = -1;
		BadRow.TemperatureRangeCelsius = FVector2D(10.0f, 20.0f);
		BadRow.HumidityRangePercent = FVector2D(50.0f, 60.0f);
		BadRow.WeatherWeights.Add(FName(TEXT("New_Weather")), 1.0f);
		BadTable->AddRow(FName(TEXT("BadMonth13Row")), BadRow);

		FString Error;
		TestFalse(TEXT("BakeClimateFromDataTable rejects Month 13 row"), UUDSC_ClimateDataImporter::BakeClimateFromDataTable(Asset, BadTable, Error));
		TestFalse(TEXT("BakeClimateFromDataTable populates error"), Error.IsEmpty());
		VerifyAssetUntouched(TEXT("BakeDataTable_Month13"));

		BadTable->MarkAsGarbage();
	}

	Asset->MarkAsGarbage();
	return true;
}

// ================================================================================================
// Test 16: Regression_StrictJsonValidationAndDataTableHardening
// Covers [MAJ-26..30], [MIN-17], and Undo stack cleanliness for transient test assets.
// ================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUDSC_EditorImporter_Regression_StrictJsonAndDataTableHardeningTest,
	"UDSController.Editor.Importer.Regression_StrictJsonAndDataTableHardening",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUDSC_EditorImporter_Regression_StrictJsonAndDataTableHardeningTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	const int32 UndoCountBefore = (GEditor && GEditor->Trans) ? GEditor->Trans->GetQueueLength() : 0;

	UUDSC_ClimateProfileAsset* Asset = NewObject<UUDSC_ClimateProfileAsset>(GetTransientPackage(), NAME_None, RF_Transient);
	TestNotNull(TEXT("Created transient climate asset"), Asset);
	if (!Asset) return false;
	ON_SCOPE_EXIT { Asset->MarkAsGarbage(); };

	FString Error;

	// 1. [MAJ-28] & [MAJ-26] Explicit schema_version: 1 imports cleanly and drops zombie entries while reusing UDWWeatherPreset
	{
		FUDSC_WeatherPaletteEntry Zombie;
		Zombie.WeatherPresetId = FName(TEXT("Obsolete_Zombie"));
		FUDSC_WeatherPaletteEntry Kept;
		Kept.WeatherPresetId = FName(TEXT("Clear_Skies"));
		Kept.DisplayName = FText::FromString(TEXT("Custom Clear Name"));
		Kept.UDWWeatherPreset = TSoftObjectPtr<UObject>(FSoftObjectPath(TEXT("/Game/Fake/UDW_Clear.UDW_Clear")));
		Asset->WeatherPalette = { Zombie, Kept };

		const FString ValidLegacyV1 = TEXT(R"json({
			"schema_version": 1,
			"weather_ids": ["Clear_Skies", "Rain_Light"],
			"days": [
				{ "m": 3, "d": 15, "periods": [[0.7, 0.3], [0.8, 0.2], [0.6, 0.4], [0.5, 0.5]] }
			]
		})json");
		TestTrue(TEXT("Valid schema_version: 1 imports cleanly"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, ValidLegacyV1, Error));
		TestEqual(TEXT("LegacyV1 rebuilt palette size is 2"), Asset->WeatherPalette.Num(), 2);
		TestEqual(TEXT("LegacyV1 dropped Obsolete_Zombie"), Asset->GetPaletteIndex(FName(TEXT("Obsolete_Zombie"))), INDEX_NONE);
		const FUDSC_WeatherPaletteEntry* ClearEntry = Asset->FindPaletteEntry(FName(TEXT("Clear_Skies")));
		TestNotNull(TEXT("Clear_Skies retained in palette"), ClearEntry);
		if (ClearEntry)
		{
			TestEqual(TEXT("Existing UDWWeatherPreset preserved for matching ID"), ClearEntry->UDWWeatherPreset.ToSoftObjectPath().ToString(), FString(TEXT("/Game/Fake/UDW_Clear.UDW_Clear")));
			TestEqual(TEXT("Existing custom DisplayName preserved for matching ID"), ClearEntry->DisplayName.ToString(), FString(TEXT("Custom Clear Name")));
		}
	}

	// 2. [MAJ-27] Type mismatches and out-of-range geography / continuity rules rejected cleanly without LogJson Error
	{
		const FString BadLocType = TEXT(R"json({
			"schema_version": 2,
			"location": 123,
			"weather_ids": ["Clear_Skies"],
			"entries": [{ "m": 1, "d": 1, "slots": [[1.0]] }]
		})json");
		TestFalse(TEXT("Non-object location rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, BadLocType, Error));

		const FString BadLatRange = TEXT(R"json({
			"schema_version": 2,
			"location": { "latitude": 95.0 },
			"weather_ids": ["Clear_Skies"],
			"entries": [{ "m": 1, "d": 1, "slots": [[1.0]] }]
		})json");
		TestFalse(TEXT("Latitude > 90 rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, BadLatRange, Error));

		const FString BadRules = TEXT(R"json({
			"schema_version": 2,
			"continuity_rules": { "dry_min_slots": 0 },
			"weather_ids": ["Clear_Skies"],
			"entries": [{ "m": 1, "d": 1, "slots": [[1.0]] }]
		})json");
		TestFalse(TEXT("dry_min_slots < 1 rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, BadRules, Error));

		const FString NonObjEntry = TEXT(R"json({
			"schema_version": 2,
			"weather_ids": ["Clear_Skies"],
			"entries": [42]
		})json");
		TestFalse(TEXT("Non-object entry rejected cleanly"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, NonObjEntry, Error));
	}

	// 3. [MAJ-29] Reject empty entries/days, 0-slot, duplicate (m,d), LegacyV1 weight mismatch, granularity slot mismatch
	{
		const FString EmptyEntries = TEXT(R"json({ "schema_version": 2, "weather_ids": ["Clear_Skies"], "entries": [] })json");
		TestFalse(TEXT("Empty entries rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, EmptyEntries, Error));

		const FString ZeroSlots = TEXT(R"json({ "schema_version": 2, "granularity": "Daily", "weather_ids": ["Clear_Skies"], "entries": [{ "m": 1, "d": 1, "slots": [] }] })json");
		TestFalse(TEXT("0-slot entry rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, ZeroSlots, Error));

		const FString DupMonthDay = TEXT(R"json({
			"schema_version": 2,
			"granularity": "Daily",
			"weather_ids": ["Clear_Skies"],
			"entries": [
				{ "m": 1, "d": 1, "slots": [[1.0]] },
				{ "m": 1, "d": 1, "slots": [[1.0]] }
			]
		})json");
		TestFalse(TEXT("Duplicate (m, d) rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, DupMonthDay, Error));

		const FString GranMismatch = TEXT(R"json({
			"schema_version": 2,
			"granularity": "Period",
			"weather_ids": ["Clear_Skies"],
			"entries": [{ "m": 1, "d": 1, "slots": [[1.0], [1.0]] }]
		})json");
		TestFalse(TEXT("Slot count mismatch vs Period granularity rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, GranMismatch, Error));

		const FString LegacyWeightMismatch = TEXT(R"json({
			"schema_version": 1,
			"weather_ids": ["Clear_Skies", "Rain_Light"],
			"days": [{ "m": 1, "d": 1, "periods": [[1.0], [1.0], [1.0], [1.0]] }]
		})json");
		TestFalse(TEXT("LegacyV1 weight dimension mismatch rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonString(Asset, LegacyWeightMismatch, Error));
	}

	// 4. [MAJ-30] DataTable NaN temp/humidity & unknown weather keys validation
	{
		UDataTable* Table = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
		Table->RowStruct = FUDSC_ClimateProbabilityRow::StaticStruct();
		ON_SCOPE_EXIT { Table->MarkAsGarbage(); };

		FUDSC_ClimateProbabilityRow NanTempRow;
		NanTempRow.Month = 1;
		NanTempRow.Day = 1;
		NanTempRow.TimeSlot = -1;
		NanTempRow.TemperatureRangeCelsius = FVector2D(std::numeric_limits<float>::quiet_NaN(), 20.0f);
		NanTempRow.HumidityRangePercent = FVector2D(40.0f, 60.0f);
		NanTempRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 1.0f);
		Table->AddRow(FName(TEXT("NanTemp")), NanTempRow);

		TArray<FUDSC_ClimateValidationIssue> Issues;
		FString Summary;
		TestFalse(TEXT("NaN temperature rejected"), UUDSC_ClimateDataImporter::ValidateDataTableForBaking(Table, Asset, Issues, Summary));

		Table->EmptyTable();
		FUDSC_ClimateProbabilityRow NanHumRow = NanTempRow;
		NanHumRow.TemperatureRangeCelsius = FVector2D(10.0f, 20.0f);
		NanHumRow.HumidityRangePercent = FVector2D(40.0f, std::numeric_limits<float>::infinity());
		Table->AddRow(FName(TEXT("InfHum")), NanHumRow);
		TestFalse(TEXT("Inf humidity rejected"), UUDSC_ClimateDataImporter::ValidateDataTableForBaking(Table, Asset, Issues, Summary));

		Table->EmptyTable();
		FUDSC_ClimateProbabilityRow UnknownOnlyRow;
		UnknownOnlyRow.Month = 0;
		UnknownOnlyRow.Day = 0;
		UnknownOnlyRow.TimeSlot = -1;
		UnknownOnlyRow.TemperatureRangeCelsius = FVector2D(10.0f, 20.0f);
		UnknownOnlyRow.HumidityRangePercent = FVector2D(40.0f, 60.0f);
		UnknownOnlyRow.WeatherWeights.Add(FName(TEXT("Completely_Unknown_Weather")), 1.0f);
		Table->AddRow(FName(TEXT("UnknownOnly")), UnknownOnlyRow);
		TestFalse(TEXT("Row with ONLY unknown weather keys rejected when palette is non-empty"), UUDSC_ClimateDataImporter::ValidateDataTableForBaking(Table, Asset, Issues, Summary));

		Table->EmptyTable();
		FUDSC_ClimateProbabilityRow PartialUnknownRow = UnknownOnlyRow;
		PartialUnknownRow.WeatherWeights.Add(FName(TEXT("Clear_Skies")), 1.0f);
		Table->AddRow(FName(TEXT("PartialUnknown")), PartialUnknownRow);
		TestTrue(TEXT("Row with valid + unknown weather key succeeds with warning"), UUDSC_ClimateDataImporter::ValidateDataTableForBaking(Table, Asset, Issues, Summary));
		TestTrue(TEXT("Warning emitted for unknown weather key"), Issues.Num() == 1 && !Issues[0].bIsError);
	}

	// 5. [MIN-17] Relative traversal '..' rejected & OutErrorMessage cleared (even after FPaths::ProjectContentDir() prefix)
	{
		Error = TEXT("StaleErrorBeforeCall");
		TestFalse(TEXT("Relative path with '..' traversal rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonFile(Asset, TEXT("../Config/DefaultGame.ini"), Error));
		TestTrue(TEXT("Error message mentions traversal"), Error.Contains(TEXT("..")));

		Error = TEXT("StaleErrorBeforeCall2");
		const FString ContentEscapePath = FPaths::ProjectContentDir() / TEXT("../Config/DefaultGame.ini");
		TestFalse(TEXT("ProjectContentDir + '..' escape rejected"), UUDSC_ClimateDataImporter::ImportClimateFromJsonFile(Asset, ContentEscapePath, Error));
		TestTrue(TEXT("Error message mentions traversal on Content escape"), Error.Contains(TEXT("..")));
	}

	// 6. Undo stack must not be polluted by transient non-transactional test imports
	if (GEditor && GEditor->Trans)
	{
		TestEqual(TEXT("Transient importer tests did not pollute global Undo stack"), GEditor->Trans->GetQueueLength(), UndoCountBefore);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS

