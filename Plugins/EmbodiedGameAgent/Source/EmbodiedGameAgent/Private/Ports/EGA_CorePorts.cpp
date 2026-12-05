// Copyright Cooker Project. All Rights Reserved.

#include "Ports/EGA_CorePorts.h"

FString IEGA_TimeWeatherPort::FormatTimeWeatherCompact() const
{
	const FEGA_TimeWeatherSnapshot Snapshot = GetTimeWeatherSnapshot();
	return FString::Printf(
		TEXT("Day %d | %02d:%02d (%s) | Weather=%s"),
		Snapshot.DayIndex,
		FMath::Clamp(FMath::FloorToInt(Snapshot.HourOfDay), 0, 23),
		FMath::Clamp(FMath::FloorToInt(FMath::Frac(Snapshot.HourOfDay) * 60.0f), 0, 59),
		Snapshot.bIsNight ? TEXT("Night") : TEXT("Day"),
		*Snapshot.WeatherSummary);
}

FString IEGA_AppearancePort::BuildAppearanceSignatureKey() const
{
	FGameplayTagContainer ActiveTags;
	GetActiveAppearanceTags(ActiveTags);
	if (ActiveTags.IsEmpty()) return TEXT("Appearance.Default");

	TArray<FString> SortedNames;
	for (const FGameplayTag& Tag : ActiveTags)
	{
		if (Tag.IsValid())
		{
			SortedNames.Add(Tag.ToString());
		}
	}
	if (SortedNames.IsEmpty()) return TEXT("Appearance.Default");

	SortedNames.Sort();
	return FString::Join(SortedNames, TEXT("+"));
}
