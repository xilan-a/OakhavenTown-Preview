// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "EGA_MemorySaveGame.generated.h"

/**
 * EGA v5 atomic world-level save payload value struct consumed both by standalone `UEGA_MemorySaveGame`
 * and by host save-bridge participants (e.g. `FCB_EGASaveParticipant` at Order=65).
 * Schema v3 bundles SQLite WAL memory, first-class tasks, epistemic facts, bilateral proposals,
 * standing authorizations, and distilled zero-LLM learned routines.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_WorldSaveData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	int32 SaveSchemaVersion = 3;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	FEGA_SaveGameMemoryBlob SessionMemoryBlob;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	TArray<FEGA_SavedAgentTasksRecord> SavedAgentTasks;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	TArray<FEGA_SavedPerceivedFactsRecord> SavedPerceivedFacts;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	TArray<FEGA_BilateralProposal> SavedProposals;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	TArray<FEGA_StandingAuthorization> SavedAuthorizations;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	TArray<FEGA_SavedLearnedRoutinesRecord> SavedLearnedRoutines;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	int32 SavedDayIndex = 0;
};

/**
 * SaveGame container binding a checkpointed SQLite working-memory binary snapshot (`FEGA_SaveGameMemoryBlob`)
 * and additive EGA v4/v5 persistent tasks, epistemic ledger, bilateral contracts & learned routines to a save slot
 * so `LoadGame` rolls back NPC cognition cleanly without cross-timeline pollution (backward-compatible with v1/v2).
 */
UCLASS(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_MemorySaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentSaveSchemaVersion = 3;

	UEGA_MemorySaveGame();

	/** Additive schema version (`1` = SQLite-only; `2` = +`SavedAgentTasks`; `3` = +Epistemic/Contracts/Routines). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	int32 SaveSchemaVersion = 1;

	/** Checkpointed binary SQLite database image with CRC32 integrity seal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	FEGA_SaveGameMemoryBlob SessionMemoryBlob;

	/** Additive EGA v4 persisted per-NPC `FEGA_AgentTask` graphs (backward compatible with v1 saves). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	TArray<FEGA_SavedAgentTasksRecord> SavedAgentTasks;

	/** Additive EGA v5 persisted per-NPC subjective epistemic facts (LRU 48/NPC). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	TArray<FEGA_SavedPerceivedFactsRecord> SavedPerceivedFacts;

	/** Additive EGA v5 persisted bilateral `FEGA_CommitmentProposal` records. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	TArray<FEGA_BilateralProposal> SavedProposals;

	/** Additive EGA v5 persisted `FEGA_StandingAuthorization` permits. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	TArray<FEGA_StandingAuthorization> SavedAuthorizations;

	/** Additive EGA v5 persisted per-NPC distilled `FEGA_LearnedRoutine` entries (cap 8/NPC). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	TArray<FEGA_SavedLearnedRoutinesRecord> SavedLearnedRoutines;

	/** Authoritative game calendar day index recorded when this snapshot was captured. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	int32 SavedDayIndex = 0;

	/** Optional human-readable save slot label or checkpoint note. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	FString SaveDescription;

	/** Packs flat SaveGame properties into a unified `FEGA_WorldSaveData` struct (v1/v2/v3 safe). */
	FEGA_WorldSaveData ToWorldSaveData() const;

	/** Unpacks a unified `FEGA_WorldSaveData` struct into this SaveGame object's flat v3 properties. */
	void ApplyWorldSaveData(const FEGA_WorldSaveData& InData);

	/** Returns true when `SessionMemoryBlob` contains non-empty bytes passing CRC32 verification. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|SaveGame")
	bool HasValidMemorySnapshot() const;

	/** Returns the byte size of the embedded SQLite database snapshot. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|SaveGame")
	int32 GetSnapshotByteSize() const;
};
