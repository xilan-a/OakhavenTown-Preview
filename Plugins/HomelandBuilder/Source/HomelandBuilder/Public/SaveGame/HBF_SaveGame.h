// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "SaveGame/HBF_FarmingSaveData.h"
#include "HBF_SaveGame.generated.h"

class UHBF_FarmingSubsystem;

/**
 * Persistent storage for the FarmSystem subsystem state.
 *
 * Mirrors UHB_SaveGame Capture/Apply pattern. The FarmSystem keeps its own
 * runtime tables on UHBF_FarmingSubsystem (PlantInstances / SoilStates); this savegame
 * snapshots them as flat arrays so they can be persisted alongside the rest of the game state.
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHBF_SaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 LatestSaveVersion = 3;

	UHBF_SaveGame();

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Farming|SaveGame",
		meta=(ToolTip="存档版本号。未来 FarmSystem 数据结构升级时使用。"))
	int32 SaveVersion = 1;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Farming|SaveGame")
	TArray<FHBF_PlantSaveEntry> Plants;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Farming|SaveGame")
	TArray<FHBF_SoilSaveEntry> Soils;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Farming|SaveGame")
	TArray<FGuid> WildPreferredSoils;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Farming|SaveGame")
	FHBF_TimeVersion SavedTimeVersion;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Farming|SaveGame")
	EHBF_Season SavedCurrentSeason = EHBF_Season::Spring;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="Farming|SaveGame")
	int64 SavedFarmWorldSeed = 1337;

	UFUNCTION(BlueprintCallable, Category="Farming|SaveGame")
	void ResetFarming();

	/** Captures the current PlantInstances / SoilStates of the supplied subsystem into Plants / Soils. */
	UFUNCTION(BlueprintCallable, Category="Farming|SaveGame")
	bool CaptureFromSubsystem(UHBF_FarmingSubsystem* Subsystem);

	/** Replaces the supplied subsystem's PlantInstances / SoilStates with the saved entries. */
	UFUNCTION(BlueprintCallable, Category="Farming|SaveGame")
	bool ApplyToSubsystem(UHBF_FarmingSubsystem* Subsystem) const;

	/** Walks the world to find UHBF_FarmingSubsystem and captures it. Server-only. */
	UFUNCTION(BlueprintCallable, Category="Farming|SaveGame",
		meta=(WorldContext="WorldContextObject"))
	int32 CaptureFromWorld(const UObject* WorldContextObject);

	/** Walks the world to find UHBF_FarmingSubsystem and applies. Server-only. */
	UFUNCTION(BlueprintCallable, Category="Farming|SaveGame",
		meta=(WorldContext="WorldContextObject"))
	int32 ApplyToWorld(const UObject* WorldContextObject) const;

	UFUNCTION(BlueprintCallable, Category="Farming|SaveGame")
	bool SaveToSlot(const FString& SlotName, int32 UserIndex = 0);

	UFUNCTION(BlueprintCallable, Category="Farming|SaveGame")
	static UHBF_SaveGame* LoadFromSlot(const FString& SlotName, int32 UserIndex = 0, bool bCreateIfMissing = true);

	UFUNCTION(BlueprintCallable, Category="Farming|SaveGame",
		meta=(WorldContext="WorldContextObject"))
	static bool SaveWorldFarmingToSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex = 0);

	UFUNCTION(BlueprintCallable, Category="Farming|SaveGame",
		meta=(WorldContext="WorldContextObject"))
	static int32 LoadWorldFarmingFromSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex = 0);

private:
	static UWorld* ResolveWorld(const UObject* WorldContextObject);
	static UHBF_FarmingSubsystem* ResolveSubsystem(const UObject* WorldContextObject);
};
