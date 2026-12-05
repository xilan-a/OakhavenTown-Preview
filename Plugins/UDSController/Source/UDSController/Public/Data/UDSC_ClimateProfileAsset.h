// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Types/UDSC_ClimateTypes.h"
#include "UDSC_ClimateProfileAsset.generated.h"

class UDataTable;

/**
 * Universal climate and weather probability profile asset.
 * Bundles geography, weather palettes, data source bindings, continuity rules,
 * and pre-baked binary distributions into a single modular PrimaryDataAsset.
 */
UCLASS(BlueprintType)
class UDSCONTROLLER_API UUDSC_ClimateProfileAsset : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Geographic coordinates and solar simulation parameters for UDS reflection. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Geography", meta=(DisplayName="地理与太阳"))
	FUDSC_SolarSimulationSettings Geography;

	/** Complete palette of weather presets supported by this climate region. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Weather Palette", meta=(DisplayName="天气调色板", ToolTip="这个气候区会出现的全部天气。"))
	TArray<FUDSC_WeatherPaletteEntry> WeatherPalette;

	/** Selection of data source (DataTable, External JSON, or Baked Asset Data). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Data Source", meta=(DisplayName="数据来源", ToolTip="天气概率从哪里来。"))
	EUDSC_ClimateSourceType SourceType = EUDSC_ClimateSourceType::DataTableCSV;

	/** Slot granularity for weather rolls (Hourly, Period, Daily). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Data Source", meta=(DisplayName="掷骰粒度", ToolTip="天气多久重新决定一次。"))
	EUDSC_WeatherGranularity Granularity = EUDSC_WeatherGranularity::Hourly;

	/** UDataTable containing FUDSC_ClimateProbabilityRow rows (Mode A). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Data Source",
		meta=(DisplayName="概率数据表", ToolTip="Excel / CSV 导入后的数据表。", EditCondition="SourceType==EUDSC_ClimateSourceType::DataTableCSV", RowType="/Script/UDSController.UDSC_ClimateProbabilityRow"))
	TObjectPtr<UDataTable> ProbabilityDataTable;

	/** Content-relative path to external JSON climate file (Mode B). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Data Source",
		meta=(DisplayName="JSON 路径", ToolTip="相对 Content 目录的 JSON 文件路径。", EditCondition="SourceType==EUDSC_ClimateSourceType::ExternalJson"))
	FString ExternalJsonRelativePath = TEXT("0_Cooker/Data/Time/Weather/Paris_WeatherProbabilities_1996_2025.runtime.json");

	/** Markov chain continuity rules. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Continuity", meta=(DisplayName="连续性规则", ToolTip="控制天气成段持续、平滑衔接。"))
	FUDSC_WeatherContinuityRules ContinuityRules;

	/** Pre-baked compact binary climate day entries (Mode C). Packaged directly in the asset. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Baked Data", meta=(DisplayName="已烘焙数据", ToolTip="烘焙后的每日概率，通常不用手动编辑。", UDSCAdvanced="true"))
	TArray<FUDSC_CompiledClimateDayEntry> CompiledEntries;

	// --------------------------------------------------------------------------------------------
	// Public Query APIs
	// --------------------------------------------------------------------------------------------

	/** Finds the palette entry matching WeatherPresetId. Returns nullptr if not found. */
	const FUDSC_WeatherPaletteEntry* FindPaletteEntry(FName WeatherPresetId) const;

	/** Returns the weather family for the given preset ID (falls back to Clear). */
	UFUNCTION(BlueprintPure, Category="UDSC|Climate")
	EUDSC_WeatherFamily FindFamily(FName WeatherPresetId) const;

	/** Returns true if the preset activates rain gameplay (farming soil watering). */
	UFUNCTION(BlueprintPure, Category="UDSC|Climate")
	bool IsRainyWeatherPreset(FName WeatherPresetId) const;

	/** Returns the default / fallback weather preset ID (first valid entry in palette). */
	UFUNCTION(BlueprintPure, Category="UDSC|Climate")
	FName GetDefaultWeatherPresetId() const;

	/** Returns the 0-based palette index for the preset ID (INDEX_NONE if not found). */
	UFUNCTION(BlueprintPure, Category="UDSC|Climate")
	int32 GetPaletteIndex(FName WeatherPresetId) const;

	/** Returns true if CompiledEntries contains baked daily data. */
	UFUNCTION(BlueprintPure, Category="UDSC|Climate")
	bool HasCompiledData() const;

	/** Finds pre-compiled day entry for the specified Month (1~12) and Day (1~31). */
	const FUDSC_CompiledClimateDayEntry* FindCompiledDay(int32 Month, int32 Day) const;

	/** Returns localized display name for the preset ID. */
	UFUNCTION(BlueprintPure, Category="UDSC|Climate")
	FText GetWeatherDisplayName(FName WeatherPresetId) const;

	/** Returns the soft UDW weather preset object for the preset ID. */
	UFUNCTION(BlueprintPure, Category="UDSC|Climate")
	TSoftObjectPtr<UObject> GetUDWWeatherPreset(FName WeatherPresetId) const;

	/** Primary Asset ID for AssetManager chunking / cooking. */
	virtual FPrimaryAssetId GetPrimaryAssetId() const override;

#if WITH_EDITOR
	/**
	 * Compiles the currently configured data source (DataTable or External JSON) into CompiledEntries.
	 * Marks package dirty and triggers asset update in editor context.
	 */
	UFUNCTION(BlueprintCallable, CallInEditor, Category="UDSC|Baking")
	bool Compile(FString& OutErrorMessage);
#endif
};
