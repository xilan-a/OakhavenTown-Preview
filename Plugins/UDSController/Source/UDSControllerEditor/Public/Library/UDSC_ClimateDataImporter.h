// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Types/UDSC_ClimateTypes.h"
#include "Data/UDSC_ClimateProfileAsset.h"
#include "UDSC_ClimateDataImporter.generated.h"

class UDataTable;

/**
 * Diagnostics record produced by DataTable and JSON validation.
 */
USTRUCT(BlueprintType)
struct UDSCONTROLLEREDITOR_API FUDSC_ClimateValidationIssue
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Validation")
	FName RowName = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Validation")
	bool bIsError = true; // true = Fatal Error, false = Warning

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Validation")
	FString Message;
};

/**
 * Editor utility and Blueprint Function Library for climate data importing,
 * validation, binary baking, and template exports.
 */
UCLASS()
class UDSCONTROLLEREDITOR_API UUDSC_ClimateDataImporter : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// ============================================================================================
	// 1. JSON Climate Importers
	// ============================================================================================

	/**
	 * Imports climate data from an external JSON file on disk into a target UUDSC_ClimateProfileAsset.
	 * Automatically detects Schema v2 vs Legacy Cooker Paris v1 format.
	 * Non-destructive: validates all inputs into temporary structures before mutating TargetAsset.
	 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category="UDSC|Importer")
	static bool ImportClimateFromJsonFile(
		UUDSC_ClimateProfileAsset* TargetAsset,
		const FString& AbsoluteJsonFilePath,
		FString& OutErrorMessage);

	/** Alias matching Workbench/Blueprint naming convention. */
	UFUNCTION(BlueprintCallable, CallInEditor, Category="UDSC|Importer")
	static bool ImportClimateProfileFromJsonFile(
		UUDSC_ClimateProfileAsset* TargetAsset,
		const FString& AbsoluteJsonFilePath,
		FString& OutErrorMessage)
	{
		return ImportClimateFromJsonFile(TargetAsset, AbsoluteJsonFilePath, OutErrorMessage);
	}

	/**
	 * Imports climate data from a raw JSON string into a target UUDSC_ClimateProfileAsset.
	 * Non-destructive: if parsing or validation fails, TargetAsset remains untouched.
	 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category="UDSC|Importer")
	static bool ImportClimateFromJsonString(
		UUDSC_ClimateProfileAsset* TargetAsset,
		const FString& JsonContent,
		FString& OutErrorMessage);

	// ============================================================================================
	// 2. DataTable Validation & Baking
	// ============================================================================================

	/**
	 * Validates a UDataTable containing FUDSC_ClimateProbabilityRow rows before baking.
	 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category="UDSC|Importer")
	static bool ValidateDataTableForBaking(
		const UDataTable* SourceDataTable,
		const UUDSC_ClimateProfileAsset* TargetAsset,
		TArray<FUDSC_ClimateValidationIssue>& OutIssues,
		FString& OutSummaryMessage);

	/**
	 * Reads an Excel-imported UDataTable (FUDSC_ClimateProbabilityRow),
	 * validates the hierarchical fallback rules, and bakes a complete calendar year (366 days)
	 * into CompiledEntries inside the TargetAsset.
	 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category="UDSC|Importer")
	static bool BakeClimateFromDataTable(
		UUDSC_ClimateProfileAsset* TargetAsset,
		UDataTable* SourceDataTable,
		FString& OutErrorMessage);

	// ============================================================================================
	// 3. Blank Template Exporters
	// ============================================================================================

	/**
	 * Exports blank template files (Schema v2 JSON and DataTable CSV) to disk for designers.
	 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category="UDSC|Importer")
	static bool ExportBlankClimateTemplate(
		const FString& SaveDirectory,
		FString& OutErrorMessage);

	/** C++ convenience overload without OutErrorMessage parameter. */
	static bool ExportBlankClimateTemplate(const FString& SaveDirectory)
	{
		FString IgnoredError;
		return ExportBlankClimateTemplate(SaveDirectory, IgnoredError);
	}

	/** Extended exporter with explicit overwrite control and output path reporting. */
	UFUNCTION(BlueprintCallable, CallInEditor, Category="UDSC|Importer")
	static bool ExportBlankClimateTemplateEx(
		const FString& SaveDirectory,
		bool bOverwrite,
		FString& OutJsonPath,
		FString& OutCsvPath,
		FString& OutErrorMessage);

	/** Generates standardized Schema v2 JSON template string. */
	UFUNCTION(BlueprintPure, Category="UDSC|Importer")
	static FString GenerateBlankJsonTemplateString();

	/** Alias for GenerateBlankJsonTemplateString. */
	static FString GenerateBlankJsonTemplate() { return GenerateBlankJsonTemplateString(); }

	/** Generates standardized DataTable CSV template string. */
	UFUNCTION(BlueprintPure, Category="UDSC|Importer")
	static FString GenerateBlankCsvTemplateString();

	/** Alias for GenerateBlankCsvTemplateString. */
	static FString GenerateBlankCsvTemplate() { return GenerateBlankCsvTemplateString(); }
};
