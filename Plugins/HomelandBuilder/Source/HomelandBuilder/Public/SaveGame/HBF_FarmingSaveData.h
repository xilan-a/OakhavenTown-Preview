// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/HBF_FarmingTypes.h"
#include "HBF_FarmingSaveData.generated.h"

/**
 * Persistent record for a single plant instance.
 * Pairs the FGuid (sourced from the placed object id used by HomelandBuilder core)
 * with the dynamic plant data (DaysGrown / bIsDead).
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBF_PlantSaveEntry
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Farming|SaveGame")
	FGuid PlacedObjectId;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Farming|SaveGame")
	FHBF_PlantInstanceData Data;
};

/**
 * Persistent record for a single soil tile.
 * SoilId is whatever stable FGuid the soil component carries (component owned).
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHBF_SoilSaveEntry
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Farming|SaveGame")
	FGuid SoilId;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Farming|SaveGame")
	FHBF_SoilData Data;
};
