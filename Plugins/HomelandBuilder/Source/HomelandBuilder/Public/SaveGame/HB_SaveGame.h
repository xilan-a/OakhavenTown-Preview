// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "SaveGame/HB_BuildSaveData.h"
#include "HB_SaveGame.generated.h"

class AParcelRuntimeActor;

/**
 * Persistent storage for HomelandBuilder dynamic state.
 *
 * Provides a standalone Capture/Apply API plus
 * convenience SaveToSlot / LoadFromSlot helpers. The main project's UC_SaveSubsystem
 * copies the captured TArray into UC_SaveGame so that all systems share a single slot file,
 * but this class can also be used standalone for plugin-level save tests.
 */
UCLASS(BlueprintType)
class HOMELANDBUILDER_API UHB_SaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 LatestSaveVersion = 1;

	UHB_SaveGame();

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="HomelandBuilder|SaveGame",
		meta=(ToolTip="Bumped when the on-disk schema changes. Used by migration code."))
	int32 SaveVersion = 1;

	UPROPERTY(SaveGame, BlueprintReadWrite, Category="HomelandBuilder|SaveGame",
		meta=(ToolTip="One entry per registered parcel; survives across sessions."))
	TArray<FHB_ParcelSaveEntry> Parcels;

	// ==================== Single-parcel operations ====================

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|SaveGame")
	void ResetParcels();

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|SaveGame")
	bool CaptureParcel(AParcelRuntimeActor* Parcel);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|SaveGame")
	bool ApplyToParcel(AParcelRuntimeActor* Parcel) const;

	// ==================== Batch world operations ====================

	/** Captures every registered parcel via UHB_ParcelRegistry. Server-only. Returns count. */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|SaveGame",
		meta=(WorldContext="WorldContextObject"))
	int32 CaptureFromWorld(const UObject* WorldContextObject);

	/** Restores every saved entry into the matching registered parcel. Server-only. Returns count. */
	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|SaveGame",
		meta=(WorldContext="WorldContextObject"))
	int32 ApplyToWorld(const UObject* WorldContextObject) const;

	// ==================== Lookup helpers ====================

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|SaveGame")
	bool FindParcelEntry(FParcelId ParcelId, FHB_ParcelSaveEntry& OutEntry) const;

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|SaveGame")
	bool RemoveParcelEntry(FParcelId ParcelId);

	// ==================== Disk I/O ====================

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|SaveGame")
	bool SaveToSlot(const FString& SlotName, int32 UserIndex = 0);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|SaveGame")
	static UHB_SaveGame* LoadFromSlot(const FString& SlotName, int32 UserIndex = 0, bool bCreateIfMissing = true);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|SaveGame",
		meta=(WorldContext="WorldContextObject"))
	static bool SaveWorldHomelandToSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex = 0);

	UFUNCTION(BlueprintCallable, Category="HomelandBuilder|SaveGame",
		meta=(WorldContext="WorldContextObject"))
	static int32 LoadWorldHomelandFromSlot(const UObject* WorldContextObject, const FString& SlotName, int32 UserIndex = 0);

private:
	int32 FindParcelEntryIndex(const FParcelId& ParcelId) const;
	static UWorld* ResolveWorld(const UObject* WorldContextObject);
};
