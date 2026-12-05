// Copyright @Cooker Dev

#include "Types/UDSC_ClimateTypes.h"

#define LOCTEXT_NAMESPACE "UDSC_ClimateTypes"

namespace
{
	float SanitizeClimateWeight(float RawWeight)
	{
		return (FMath::IsFinite(RawWeight) && RawWeight > 0.0f) ? RawWeight : 0.0f;
	}

	FVector2D SanitizeClimateRange(const FVector2D& RawRange, const FVector2D& DefaultRange)
	{
		const double MinVal = FMath::IsFinite(RawRange.X) ? RawRange.X : DefaultRange.X;
		const double MaxVal = FMath::IsFinite(RawRange.Y) ? RawRange.Y : DefaultRange.Y;
		return FVector2D(FMath::Min(MinVal, MaxVal), FMath::Max(MinVal, MaxVal));
	}
}

int32 FUDSC_CompiledClimateSlot::PickWeatherIndex(float Roll0To1) const
{
	if (NormalizedWeights.IsEmpty()) return 0;

	float TotalWeight = 0.0f;
	for (const float RawW : NormalizedWeights)
	{
		TotalWeight += SanitizeClimateWeight(RawW);
	}
	if (TotalWeight <= KINDA_SMALL_NUMBER) return 0;

	const float SafeRoll = FMath::IsFinite(Roll0To1) ? FMath::Clamp(Roll0To1, 0.0f, 1.0f) : 0.0f;
	const float Target = SafeRoll * TotalWeight;
	float Accumulator = 0.0f;
	int32 LastPositiveIndex = INDEX_NONE;
	for (int32 Index = 0; Index < NormalizedWeights.Num(); ++Index)
	{
		const float Weight = SanitizeClimateWeight(NormalizedWeights[Index]);
		if (Weight <= 0.0f) continue;

		LastPositiveIndex = Index;
		Accumulator += Weight;
		if (Target <= Accumulator) return Index;
	}
	return LastPositiveIndex != INDEX_NONE ? LastPositiveIndex : 0;
}

bool FUDSC_CompiledClimateSlot::IsValid(int32 ExpectedPaletteCount) const
{
	if (ExpectedPaletteCount <= 0 || NormalizedWeights.Num() != ExpectedPaletteCount) return false;

	float Sum = 0.0f;
	for (const float W : NormalizedWeights)
	{
		if (!FMath::IsFinite(W) || W < 0.0f) return false;
		Sum += W;
	}
	return FMath::IsNearlyEqual(Sum, 1.0f, 0.01f);
}

const FUDSC_CompiledClimateSlot* FUDSC_CompiledClimateDayEntry::FindSlot(int32 SlotIndex) const
{
	for (const FUDSC_CompiledClimateSlot& Slot : Slots)
	{
		if (Slot.SlotIndex == SlotIndex) return &Slot;
	}
	return nullptr;
}

bool FUDSC_CompiledClimateDayEntry::ComputeDayAverageWeights(int32 PaletteCount, TArray<float>& OutAverageWeights) const
{
	OutAverageWeights.Reset();
	if (Slots.IsEmpty() || PaletteCount <= 0) return false;

	OutAverageWeights.SetNumZeroed(PaletteCount);
	float TotalAccumulated = 0.0f;
	for (const FUDSC_CompiledClimateSlot& Slot : Slots)
	{
		for (int32 Idx = 0; Idx < PaletteCount && Idx < Slot.NormalizedWeights.Num(); ++Idx)
		{
			const float W = SanitizeClimateWeight(Slot.NormalizedWeights[Idx]);
			OutAverageWeights[Idx] += W;
			TotalAccumulated += W;
		}
	}

	if (TotalAccumulated <= KINDA_SMALL_NUMBER)
	{
		OutAverageWeights.Reset();
		return false;
	}

	for (float& W : OutAverageWeights) W /= TotalAccumulated;
	return true;
}

bool FUDSC_CompiledClimateDayEntry::ComputeSlotRangeAverage(
	int32 MinSlotIndex,
	int32 MaxSlotIndex,
	int32 PaletteCount,
	TArray<float>& OutAverageWeights,
	FVector2D& OutTempMinMax,
	FVector2D& OutHumidityMinMax) const
{
	OutAverageWeights.Reset();
	if (Slots.IsEmpty() || PaletteCount <= 0 || MaxSlotIndex < MinSlotIndex) return false;

	OutAverageWeights.SetNumZeroed(PaletteCount);
	float TotalAccumulated = 0.0f;
	bool bHasRange = false;
	double MinTemp = 0.0;
	double MaxTemp = 0.0;
	double MinHum = 0.0;
	double MaxHum = 0.0;

	for (const FUDSC_CompiledClimateSlot& Slot : Slots)
	{
		if (Slot.SlotIndex < MinSlotIndex || Slot.SlotIndex > MaxSlotIndex) continue;

		for (int32 Idx = 0; Idx < PaletteCount && Idx < Slot.NormalizedWeights.Num(); ++Idx)
		{
			const float W = SanitizeClimateWeight(Slot.NormalizedWeights[Idx]);
			OutAverageWeights[Idx] += W;
			TotalAccumulated += W;
		}

		const FVector2D SafeTemp = SanitizeClimateRange(Slot.TemperatureRangeCelsius, TemperatureRangeCelsius);
		const FVector2D SafeHum = SanitizeClimateRange(Slot.HumidityRangePercent, HumidityRangePercent);
		if (!bHasRange)
		{
			MinTemp = SafeTemp.X;
			MaxTemp = SafeTemp.Y;
			MinHum = SafeHum.X;
			MaxHum = SafeHum.Y;
			bHasRange = true;
		}
		else
		{
			MinTemp = FMath::Min(MinTemp, SafeTemp.X);
			MaxTemp = FMath::Max(MaxTemp, SafeTemp.Y);
			MinHum = FMath::Min(MinHum, SafeHum.X);
			MaxHum = FMath::Max(MaxHum, SafeHum.Y);
		}
	}

	if (!bHasRange || TotalAccumulated <= KINDA_SMALL_NUMBER)
	{
		OutAverageWeights.Reset();
		return false;
	}

	for (float& W : OutAverageWeights) W /= TotalAccumulated;
	OutTempMinMax = FVector2D(MinTemp, MaxTemp);
	OutHumidityMinMax = FVector2D(MinHum, MaxHum);
	return true;
}

void FUDSC_CompiledClimateDayEntry::GetTemperatureAndHumidityExtremes(FVector2D& OutTempMinMax, FVector2D& OutHumidityMinMax) const
{
	const FVector2D FallbackTemp = SanitizeClimateRange(TemperatureRangeCelsius, FVector2D(10.0f, 22.0f));
	const FVector2D FallbackHum = SanitizeClimateRange(HumidityRangePercent, FVector2D(50.0f, 75.0f));

	if (Slots.IsEmpty())
	{
		OutTempMinMax = FallbackTemp;
		OutHumidityMinMax = FallbackHum;
		return;
	}

	const FVector2D FirstTemp = SanitizeClimateRange(Slots[0].TemperatureRangeCelsius, FallbackTemp);
	const FVector2D FirstHum = SanitizeClimateRange(Slots[0].HumidityRangePercent, FallbackHum);
	double MinTemp = FirstTemp.X;
	double MaxTemp = FirstTemp.Y;
	double MinHum = FirstHum.X;
	double MaxHum = FirstHum.Y;

	for (int32 Idx = 1; Idx < Slots.Num(); ++Idx)
	{
		const FVector2D SafeTemp = SanitizeClimateRange(Slots[Idx].TemperatureRangeCelsius, FallbackTemp);
		const FVector2D SafeHum = SanitizeClimateRange(Slots[Idx].HumidityRangePercent, FallbackHum);
		MinTemp = FMath::Min(MinTemp, SafeTemp.X);
		MaxTemp = FMath::Max(MaxTemp, SafeTemp.Y);
		MinHum = FMath::Min(MinHum, SafeHum.X);
		MaxHum = FMath::Max(MaxHum, SafeHum.Y);
	}

	OutTempMinMax = FVector2D(MinTemp, MaxTemp);
	OutHumidityMinMax = FVector2D(MinHum, MaxHum);
}

FText FUDSC_WeatherDisplayInfo::GetDefaultDisplayName(FName WeatherPresetId)
{
	if (WeatherPresetId.IsNone()) return LOCTEXT("Weather_Clear_Skies", "晴");

	const FString Name = WeatherPresetId.ToString();
	if (Name.Equals(TEXT("Clear_Skies"), ESearchCase::IgnoreCase)) return LOCTEXT("Weather_Clear_Skies", "晴");
	if (Name.Equals(TEXT("Partly_Cloudy"), ESearchCase::IgnoreCase)) return LOCTEXT("Weather_Partly_Cloudy", "晴间多云");
	if (Name.Equals(TEXT("Cloudy"), ESearchCase::IgnoreCase)) return LOCTEXT("Weather_Cloudy", "多云");
	if (Name.Equals(TEXT("Overcast"), ESearchCase::IgnoreCase)) return LOCTEXT("Weather_Overcast", "阴");
	if (Name.Equals(TEXT("Foggy"), ESearchCase::IgnoreCase)) return LOCTEXT("Weather_Foggy", "雾");
	if (Name.Equals(TEXT("Rain_Light"), ESearchCase::IgnoreCase)) return LOCTEXT("Weather_Rain_Light", "小雨");
	if (Name.Equals(TEXT("Rain"), ESearchCase::IgnoreCase)) return LOCTEXT("Weather_Rain", "中雨");
	if (Name.Equals(TEXT("Rain_Thunderstorm"), ESearchCase::IgnoreCase) || Name.Equals(TEXT("Thunderstorm"), ESearchCase::IgnoreCase)) return LOCTEXT("Weather_Rain_Thunderstorm", "雷阵雨");
	if (Name.Equals(TEXT("Snow_Light"), ESearchCase::IgnoreCase)) return LOCTEXT("Weather_Snow_Light", "小雪");
	if (Name.Equals(TEXT("Snow"), ESearchCase::IgnoreCase)) return LOCTEXT("Weather_Snow", "中雪");
	if (Name.Equals(TEXT("Snow_Blizzard"), ESearchCase::IgnoreCase) || Name.Equals(TEXT("Blizzard"), ESearchCase::IgnoreCase)) return LOCTEXT("Weather_Snow_Blizzard", "暴雪");
	if (Name.Equals(TEXT("Sand_Dust_Calm"), ESearchCase::IgnoreCase)) return LOCTEXT("Weather_Sand_Dust_Calm", "浮尘");
	if (Name.Equals(TEXT("Sand_Dust_Storm"), ESearchCase::IgnoreCase)) return LOCTEXT("Weather_Sand_Dust_Storm", "沙尘暴");

	return FText::FromName(WeatherPresetId);
}

FText FUDSC_WeatherDisplayInfo::GetShortGlyph(FName WeatherPresetId, EUDSC_WeatherFamily Family)
{
	const FString Id = WeatherPresetId.ToString();
	if (!WeatherPresetId.IsNone())
	{
		if (Id.Equals(TEXT("Clear_Skies"), ESearchCase::IgnoreCase)) return LOCTEXT("GlyphClear", "晴");
		if (Id.Equals(TEXT("Partly_Cloudy"), ESearchCase::IgnoreCase)) return LOCTEXT("GlyphPartlyCloudy", "少云");
		if (Id.Equals(TEXT("Cloudy"), ESearchCase::IgnoreCase)) return LOCTEXT("GlyphCloud", "多云");
		if (Id.Equals(TEXT("Overcast"), ESearchCase::IgnoreCase)) return LOCTEXT("GlyphOvercast", "阴");
		if (Id.Equals(TEXT("Foggy"), ESearchCase::IgnoreCase)) return LOCTEXT("GlyphFog", "雾");
		if (Id.Equals(TEXT("Rain_Light"), ESearchCase::IgnoreCase)) return LOCTEXT("GlyphRainLight", "小雨");
		if (Id.Equals(TEXT("Rain"), ESearchCase::IgnoreCase)) return LOCTEXT("GlyphRain", "中雨");
		if (Id.Equals(TEXT("Rain_Thunderstorm"), ESearchCase::IgnoreCase) || Id.Equals(TEXT("Thunderstorm"), ESearchCase::IgnoreCase)) return LOCTEXT("GlyphStorm", "雷雨");
		if (Id.Equals(TEXT("Snow_Light"), ESearchCase::IgnoreCase)) return LOCTEXT("GlyphSnowLight", "小雪");
		if (Id.Equals(TEXT("Snow"), ESearchCase::IgnoreCase)) return LOCTEXT("GlyphSnow", "雪");
		if (Id.Equals(TEXT("Snow_Blizzard"), ESearchCase::IgnoreCase) || Id.Equals(TEXT("Blizzard"), ESearchCase::IgnoreCase)) return LOCTEXT("GlyphBlizzard", "暴雪");
		if (Id.Equals(TEXT("Sand_Dust_Calm"), ESearchCase::IgnoreCase)) return LOCTEXT("GlyphDust", "浮尘");
		if (Id.Equals(TEXT("Sand_Dust_Storm"), ESearchCase::IgnoreCase)) return LOCTEXT("GlyphSandStorm", "沙尘");
	}

	switch (Family)
	{
		case EUDSC_WeatherFamily::Clear: return LOCTEXT("GlyphClear", "晴");
		case EUDSC_WeatherFamily::Cloudy: return LOCTEXT("GlyphCloud", "多云");
		case EUDSC_WeatherFamily::Fog: return LOCTEXT("GlyphFog", "雾");
		case EUDSC_WeatherFamily::Rain: return LOCTEXT("GlyphRainFamily", "雨");
		case EUDSC_WeatherFamily::Snow: return LOCTEXT("GlyphSnow", "雪");
		case EUDSC_WeatherFamily::Storm: return LOCTEXT("GlyphStorm", "雷雨");
		case EUDSC_WeatherFamily::Dust: return LOCTEXT("GlyphDust", "浮尘");
		default: break;
	}

	if (Id.Contains(TEXT("Dust")) || Id.Contains(TEXT("Sand"))) return LOCTEXT("GlyphDust", "浮尘");
	if (Id.Contains(TEXT("Snow")) || Id.Contains(TEXT("Blizzard"))) return LOCTEXT("GlyphSnow", "雪");
	if (Id.Contains(TEXT("Thunder")) || Id.Contains(TEXT("Storm"))) return LOCTEXT("GlyphStorm", "雷雨");
	if (Id.Contains(TEXT("Rain"))) return LOCTEXT("GlyphRainFamily", "雨");
	if (Id.Contains(TEXT("Fog"))) return LOCTEXT("GlyphFog", "雾");
	return LOCTEXT("GlyphClear", "晴");
}

FLinearColor FUDSC_WeatherDisplayInfo::GetAccentColor(FName WeatherPresetId, EUDSC_WeatherFamily Family)
{
	if (WeatherPresetId == FName(TEXT("Partly_Cloudy"))) return FLinearColor(0.84f, 0.88f, 0.66f, 1.0f);
	if (WeatherPresetId == FName(TEXT("Overcast"))) return FLinearColor(0.50f, 0.58f, 0.68f, 1.0f);
	if (WeatherPresetId == FName(TEXT("Rain_Light"))) return FLinearColor(0.45f, 0.76f, 1.0f, 1.0f);

	switch (Family)
	{
		case EUDSC_WeatherFamily::Clear: return FLinearColor(1.0f, 0.76f, 0.28f, 1.0f);
		case EUDSC_WeatherFamily::Cloudy: return FLinearColor(0.64f, 0.74f, 0.82f, 1.0f);
		case EUDSC_WeatherFamily::Fog: return FLinearColor(0.72f, 0.78f, 0.78f, 1.0f);
		case EUDSC_WeatherFamily::Rain: return FLinearColor(0.30f, 0.62f, 0.98f, 1.0f);
		case EUDSC_WeatherFamily::Snow: return FLinearColor(0.72f, 0.91f, 1.0f, 1.0f);
		case EUDSC_WeatherFamily::Storm: return FLinearColor(0.75f, 0.52f, 0.98f, 1.0f);
		case EUDSC_WeatherFamily::Dust: return FLinearColor(0.92f, 0.67f, 0.34f, 1.0f);
		default: return FLinearColor(0.35f, 0.85f, 0.75f, 1.0f);
	}
}

#undef LOCTEXT_NAMESPACE
