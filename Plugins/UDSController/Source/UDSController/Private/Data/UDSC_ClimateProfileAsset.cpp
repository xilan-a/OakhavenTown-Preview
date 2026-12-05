// Copyright @Cooker Dev

#include "Data/UDSC_ClimateProfileAsset.h"
#include "Solvers/UDSC_WeatherProbabilityEngine.h"
#include "Misc/Paths.h"

const FUDSC_WeatherPaletteEntry* UUDSC_ClimateProfileAsset::FindPaletteEntry(FName WeatherPresetId) const
{
	if (WeatherPresetId.IsNone()) return nullptr;

	for (const FUDSC_WeatherPaletteEntry& Entry : WeatherPalette)
	{
		if (Entry.WeatherPresetId == WeatherPresetId) return &Entry;
	}
	return nullptr;
}

EUDSC_WeatherFamily UUDSC_ClimateProfileAsset::FindFamily(FName WeatherPresetId) const
{
	const FUDSC_WeatherPaletteEntry* Entry = FindPaletteEntry(WeatherPresetId);
	if (!Entry) return EUDSC_WeatherFamily::Clear;
	return Entry->Family;
}

bool UUDSC_ClimateProfileAsset::IsRainyWeatherPreset(FName WeatherPresetId) const
{
	const FUDSC_WeatherPaletteEntry* Entry = FindPaletteEntry(WeatherPresetId);
	if (!Entry) return false;
	return Entry->bCountsAsRainForGameplay || Entry->Family == EUDSC_WeatherFamily::Rain || Entry->Family == EUDSC_WeatherFamily::Storm;
}

FName UUDSC_ClimateProfileAsset::GetDefaultWeatherPresetId() const
{
	for (const FUDSC_WeatherPaletteEntry& Entry : WeatherPalette)
	{
		if (Entry.IsValid()) return Entry.WeatherPresetId;
	}
	return NAME_None;
}

int32 UUDSC_ClimateProfileAsset::GetPaletteIndex(FName WeatherPresetId) const
{
	if (WeatherPresetId.IsNone()) return INDEX_NONE;

	for (int32 Index = 0; Index < WeatherPalette.Num(); ++Index)
	{
		if (WeatherPalette[Index].WeatherPresetId == WeatherPresetId) return Index;
	}
	return INDEX_NONE;
}

bool UUDSC_ClimateProfileAsset::HasCompiledData() const
{
	return !CompiledEntries.IsEmpty();
}

const FUDSC_CompiledClimateDayEntry* UUDSC_ClimateProfileAsset::FindCompiledDay(int32 Month, int32 Day) const
{
	if (CompiledEntries.IsEmpty() || UUDSC_WeatherProbabilityEngine::GetCalendarDayIndex(Month, Day) == INDEX_NONE) return nullptr;

	for (const FUDSC_CompiledClimateDayEntry& Entry : CompiledEntries)
	{
		if (Entry.Month == Month && Entry.Day == Day) return &Entry;
	}

	// Fallback for Feb 29 to Feb 28 if Feb 29 is not explicitly compiled
	if (Month == 2 && Day == 29) return FindCompiledDay(2, 28);
	return nullptr;
}

FText UUDSC_ClimateProfileAsset::GetWeatherDisplayName(FName WeatherPresetId) const
{
	const FUDSC_WeatherPaletteEntry* Entry = FindPaletteEntry(WeatherPresetId);
	if (Entry && !Entry->DisplayName.IsEmpty()) return Entry->DisplayName;

	return FUDSC_WeatherDisplayInfo::GetDefaultDisplayName(WeatherPresetId);
}

TSoftObjectPtr<UObject> UUDSC_ClimateProfileAsset::GetUDWWeatherPreset(FName WeatherPresetId) const
{
	const FUDSC_WeatherPaletteEntry* Entry = FindPaletteEntry(WeatherPresetId);
	if (!Entry) return nullptr;
	return Entry->UDWWeatherPreset;
}

FPrimaryAssetId UUDSC_ClimateProfileAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(TEXT("UDSC_ClimateProfile"), GetFName());
}

#if WITH_EDITOR
bool UUDSC_ClimateProfileAsset::Compile(FString& OutErrorMessage)
{
	OutErrorMessage.Reset();

	if (GetDefaultWeatherPresetId().IsNone())
	{
		OutErrorMessage = TEXT("Compile failed: WeatherPalette is empty or contains no valid preset IDs.");
		return false;
	}

	TArray<FUDSC_CompiledClimateDayEntry> StagedEntries;
	if (SourceType == EUDSC_ClimateSourceType::DataTableCSV)
	{
		if (!IsValid(ProbabilityDataTable))
		{
			OutErrorMessage = TEXT("Compile failed: ProbabilityDataTable is null.");
			return false;
		}
		if (!UUDSC_WeatherProbabilityEngine::CompileDataTableToCompiledEntries(
			ProbabilityDataTable, WeatherPalette, Granularity, StagedEntries, OutErrorMessage)) return false;
	}
	else if (SourceType == EUDSC_ClimateSourceType::ExternalJson)
	{
		FString FullPath = ExternalJsonRelativePath;
		if (FullPath.IsEmpty())
		{
			OutErrorMessage = TEXT("Compile failed: ExternalJsonRelativePath is empty.");
			return false;
		}
		if (FPaths::IsRelative(FullPath)) FullPath = FPaths::Combine(FPaths::ProjectContentDir(), FullPath);
		FullPath = FPaths::ConvertRelativePathToFull(FullPath);

		FUDSC_ParsedClimateData ParsedData;
		if (!UUDSC_WeatherProbabilityEngine::LoadJsonClimateFile(FullPath, ParsedData, OutErrorMessage)) return false;
		UUDSC_WeatherProbabilityEngine::RemapParsedDaysToPalette(ParsedData, WeatherPalette, StagedEntries);
		if (StagedEntries.IsEmpty())
		{
			OutErrorMessage = TEXT("Compile failed: Remapped JSON produced no compiled day entries.");
			return false;
		}
	}
	else if (SourceType == EUDSC_ClimateSourceType::BakedAssetData)
	{
		if (CompiledEntries.IsEmpty())
		{
			OutErrorMessage = TEXT("Compile failed: SourceType is BakedAssetData but CompiledEntries is empty.");
			return false;
		}
		return true;
	}

	Modify();
	PreEditChange(nullptr);
	CompiledEntries = MoveTemp(StagedEntries);
	PostEditChange();
	MarkPackageDirty();
	return true;
}
#endif
