// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Types/HB_CoreTypes.h"
#include "Types/HB_LayoutTypes.h"
#include "Types/HB_ParcelTypes.h"
#include "GameplayTagContainer.h"
#include "HB_BuildSaveData.generated.h"

/**
 * Persistent snapshot for a single parcel:
 *  - The parcel id used to match the snapshot back to a runtime actor on load.
 *  - The runtime budget / tags so that load can restore the cost-tracking state.
 *  - The full layout (placed objects) at the time of capture.
 *
 * NOTE: ParcelDefinition is intentionally NOT saved. The definition is content-driven
 * (level-placed actor or data-asset spawned at runtime) and must already exist on load.
 * Save/restore only round-trips dynamic state.
 */
USTRUCT(BlueprintType)
struct HOMELANDBUILDER_API FHB_ParcelSaveEntry
{
	GENERATED_BODY()

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="HomelandBuilder|SaveGame")
	FParcelId ParcelId;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="HomelandBuilder|SaveGame")
	int32 BudgetTotal = 0;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="HomelandBuilder|SaveGame")
	int32 BudgetRemaining = 0;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="HomelandBuilder|SaveGame")
	int32 LayoutRevision = 0;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="HomelandBuilder|SaveGame", meta=(Categories="HomelandBuilder.Runtime"))
	FGameplayTagContainer RuntimeTags;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="HomelandBuilder|SaveGame")
	TArray<FPlacedObjectRecord> PlacedObjects;

	/** Deterministic CRC32 checksum of the saved parcel entry (0 = legacy save without checksum). */
	UPROPERTY(SaveGame)
	uint32 LayoutChecksum = 0;
};
