// Copyright @Cooker Dev

#include "Subsystems/UDSC_HeatSourceSubsystem.h"
#include "Components/UDSC_HeatSourceComponent.h"

void UUDSC_HeatSourceSubsystem::RegisterSource(UUDSC_HeatSourceComponent* Source)
{
	if (!IsValid(Source) || Source->GetWorld() != GetWorld()) return;
	HeatSources.AddUnique(Source);
}

void UUDSC_HeatSourceSubsystem::UnregisterSource(UUDSC_HeatSourceComponent* Source)
{
	HeatSources.RemoveAllSwap(
		[Source](const TWeakObjectPtr<UUDSC_HeatSourceComponent>& Entry)
		{
			return !Entry.IsValid() || Entry.GetEvenIfUnreachable() == Source;
		});
}

float UUDSC_HeatSourceSubsystem::GetTemperatureDeltaAtLocation(const FVector& SampleLocation)
{
	float TemperatureDeltaCelsius = 0.0f;
	for (int32 Index = HeatSources.Num() - 1; Index >= 0; --Index)
	{
		UUDSC_HeatSourceComponent* Source = HeatSources[Index].Get();
		if (!IsValid(Source) || Source->GetWorld() != GetWorld())
		{
			HeatSources.RemoveAtSwap(Index);
			continue;
		}

		TemperatureDeltaCelsius += Source->GetTemperatureDeltaAtLocation(SampleLocation);
	}

	return FMath::Max(0.0f, TemperatureDeltaCelsius);
}
