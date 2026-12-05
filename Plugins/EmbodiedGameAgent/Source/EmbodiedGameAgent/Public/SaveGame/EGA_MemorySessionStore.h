// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "HAL/CriticalSection.h"
#include "Templates/UniquePtr.h"
#include "Types/EGA_MemoryTypes.h"

class FSQLiteDatabase;

/**
 * Thread-safe SQLiteCore WAL working-memory store backing `UEGA_MemorySubsystem` (Master TDD v3.0 §0 Rule #8, §6.2 & §6.5).
 *
 * Architectural guarantees:
 * - Encapsulates `FSQLiteDatabase` in `Private/` via forward declaration so `SQLiteCore` never leaks into public headers.
 * - Enforces `PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA foreign_keys=ON;` and 5 normalized tables.
 * - Uses 100% parameterized `FSQLitePreparedStatement` bindings (zero SQL string interpolation).
 * - Supports atomic `PRAGMA wal_checkpoint(TRUNCATE)` snapshot export and sidecar-purging (`-wal`/`-shm`) binary restore
 *   to eliminate save-scum timeline memory bleed across `SaveGame` / `LoadGame` cycles.
 */
class EMBODIEDGAMEAGENT_API FEGA_MemorySessionStore final
{
public:
	FEGA_MemorySessionStore();
	~FEGA_MemorySessionStore();

	FEGA_MemorySessionStore(const FEGA_MemorySessionStore&) = delete;
	FEGA_MemorySessionStore& operator=(const FEGA_MemorySessionStore&) = delete;
	FEGA_MemorySessionStore(FEGA_MemorySessionStore&&) = delete;
	FEGA_MemorySessionStore& operator=(FEGA_MemorySessionStore&&) = delete;

	// --------------------------------------------------------------------------------------------
	// Database Lifecycle & Session Timeline Isolation (TDD §6.5)
	// --------------------------------------------------------------------------------------------

	/** Opens or creates the isolated working SQLite database at `SessionDbFilePath`, enabling WAL mode and all 5 tables. */
	bool OpenOrCreateSessionDatabase(const FString& SessionDbFilePath);

	/** Closes the active SQLite handle cleanly (safe to call repeatedly; automatically invoked by destructor). */
	void CloseDatabase();

	/** Returns true when an active SQLite session database handle is open. */
	bool IsOpen() const;

	/** Returns the normalized absolute file path of the currently open session database (empty if closed). */
	FString GetSessionDatabasePath() const;

	/**
	 * Initializes an isolated `Session_Working_Memory.db` at `TargetSessionDbPath` from an optional read-only `TemplateDbPath`.
	 * When `TemplateDbPath` is empty, creates a clean empty schema DB via candidate-file swap.
	 * When `TemplateDbPath` is explicit, validates the template (supporting live WAL databases via `VACUUM INTO` consistent snapshot)
	 * and replaces `TargetSessionDbPath` atomically without touching the existing database or live connection on failure.
	 * Live runtime mutations never modify `TemplateDbPath`.
	 */
	bool InitializeSessionFromTemplateFile(const FString& TemplateDbPath, const FString& TargetSessionDbPath);

	/**
	 * Acquires a write lock, runs `PRAGMA wal_checkpoint(TRUNCATE);`, closes and reads the clean database bytes into `OutBlob`,
	 * seals `OutBlob` with CRC32 + schema version, and seamlessly reopens the session database so live play continues uninterrupted.
	 */
	bool ExportSnapshotToBlob(FEGA_SaveGameMemoryBlob& OutBlob);

	/**
	 * Verifies `InBlob.IsValidSnapshot()` + CRC32 + SQLite header magic, stages and validates a unique candidate DB
	 * (quick_check, outer/inner schema version parity, required tables and columns), checkpoints/closes the live DB,
	 * swaps via same-volume rename with full rollback to the previous DB & connection on any failure.
	 */
	bool RestoreSessionFromBlob(const FEGA_SaveGameMemoryBlob& InBlob, const FString& TargetSessionDbFilePath = FString());

	/** Returns the most recent structured diagnostic error from open/template/restore/consolidation operations. */
	FString GetLastError() const;

	/**
	 * Executes an entire NPC memory consolidation cycle inside a single `BEGIN IMMEDIATE ... COMMIT` SQLite transaction
	 * under one write lock: reads slots, relation, profile, and pending inbox (distinguishing SQL errors from empty results),
	 * invokes `EvaluateDecision`, writes modified slots/relation, deletes inbox rows <= `MaxConsumedInboxRowId`, recomputes
	 * `bNeedsConsolidation`, updates profile, and commits atomically (rolling back ALL tables on any error or rejection).
	 */
	bool ExecuteAtomicConsolidationTransaction(
		FName NPCId,
		FName SubjectKey,
		int64 MaxConsumedInboxRowId,
		TFunctionRef<bool(
			TArray<FEGA_EpisodicMemorySlot>& InOutSlots,
			FEGA_NPCSubjectRelationRow& InOutRelation,
			FEGA_NPCCognitiveProfileRow& InOutProfile,
			const TArray<FEGA_PendingInboxEntry>& AllPendingInbox,
			bool& bOutWriteSlots,
			bool& bOutWriteRelation,
			bool& bOutDeleteConsumedInbox)> EvaluateDecision);

#if WITH_DEV_AUTOMATION_TESTS
	enum class EEGA_StoreFaultPoint : uint8
	{
		None = 0,
		RestoreCandidateWrite,
		RestoreReplaceMove,
		RestoreReopenTarget,
		TemplateCopyToCandidate,
		ConsolidationReadInbox,
		ConsolidationWriteRelation,
		ConsolidationDeleteInbox,
		ConsolidationWriteProfile
	};

	void SetFaultInjectionForTesting(EEGA_StoreFaultPoint InFaultPoint);
#endif

	// --------------------------------------------------------------------------------------------
	// 1. NPC_Cognitive_Profile CRUD
	// --------------------------------------------------------------------------------------------

	bool UpsertCognitiveProfile(const FEGA_NPCCognitiveProfileRow& InRow);
	bool GetCognitiveProfile(FName NPCId, FEGA_NPCCognitiveProfileRow& OutRow) const;
	bool SetNeedsConsolidation(FName NPCId, bool bNeedsConsolidation);
	bool DeleteCognitiveProfile(FName NPCId);

	// --------------------------------------------------------------------------------------------
	// 2. NPC_Subject_Relations CRUD (Multiplayer Per-Subject Isolation)
	// --------------------------------------------------------------------------------------------

	bool UpsertSubjectRelation(const FEGA_NPCSubjectRelationRow& InRow);
	bool GetSubjectRelation(FName NPCId, FName SubjectKey, FEGA_NPCSubjectRelationRow& OutRow) const;
	bool GetAllSubjectRelationsForNPC(FName NPCId, TArray<FEGA_NPCSubjectRelationRow>& OutRows) const;
	bool DeleteSubjectRelation(FName NPCId, FName SubjectKey);

	// --------------------------------------------------------------------------------------------
	// 3. NPC_Episodic_Memory CRUD (Bounded 8 Slots [0..7] per NPC)
	// --------------------------------------------------------------------------------------------

	bool UpsertEpisodicMemorySlot(const FEGA_EpisodicMemorySlot& InSlot);
	bool GetEpisodicMemorySlot(FName NPCId, int32 SlotIndex, FEGA_EpisodicMemorySlot& OutSlot) const;
	bool GetEpisodicMemoriesForNPC(FName NPCId, TArray<FEGA_EpisodicMemorySlot>& OutSlots) const;
	bool GetDistinctEpisodicNPCIds(TArray<FName>& OutNPCIds) const;
	bool ReplaceAllEpisodicMemoriesForNPC(FName NPCId, const TArray<FEGA_EpisodicMemorySlot>& InSlots);
	bool DeleteEpisodicMemorySlot(FName NPCId, int32 SlotIndex);
	bool ClearEpisodicMemoriesForNPC(FName NPCId);

	// --------------------------------------------------------------------------------------------
	// 4. NPC_Pending_Inbox CRUD (Zero-Compute Conflict & Gossip Staging)
	// --------------------------------------------------------------------------------------------

	bool InsertPendingInboxEntry(const FEGA_PendingInboxEntry& InEntry, int64* OutInsertedInboxRowId = nullptr);
	bool GetPendingInboxForNPC(FName NPCId, TArray<FEGA_PendingInboxEntry>& OutEntries) const;
	int32 CountPendingInboxEntries(FName NPCId) const;
	bool DeletePendingInboxEntry(int64 InboxRowId);
	bool DeletePendingInboxEntriesUpToRowId(FName NPCId, int64 MaxConsumedInboxRowId);
	bool ClearPendingInboxForNPC(FName NPCId);

	// --------------------------------------------------------------------------------------------
	// 5. Region_Epithets CRUD (Regional Emergent Nicknames & Disguise Signatures)
	// --------------------------------------------------------------------------------------------

	bool UpsertRegionEpithet(const FEGA_RegionEpithetRow& InRow);
	bool GetRegionEpithet(FGameplayTag RegionTag, FName SubjectKey, FEGA_RegionEpithetRow& OutRow) const;
	bool GetRegionEpithetsByRegion(FGameplayTag RegionTag, TArray<FEGA_RegionEpithetRow>& OutRows) const;
	bool DeleteRegionEpithet(FGameplayTag RegionTag, FName SubjectKey);

	// --------------------------------------------------------------------------------------------
	// 6. NPC_Commitments CRUD (Cross-Day Structured Commitments & Schedules — EGA V2)
	// --------------------------------------------------------------------------------------------

	bool UpsertCommitmentRow(const FEGA_CommitmentRow& Row);
	bool GetCommitmentById(const FString& CommitmentId, FEGA_CommitmentRow& OutRow) const;
	bool LoadCommitmentsByPromisor(FName PromisorId, bool bOnlyOpen, TArray<FEGA_CommitmentRow>& OutRows) const;
	bool LoadCommitmentsByPromisee(FName PromiseeKey, bool bOnlyOpen, TArray<FEGA_CommitmentRow>& OutRows) const;
	bool LoadAllOpenCommitments(TArray<FEGA_CommitmentRow>& OutRows) const;
	bool UpdateCommitmentStatus(const FString& CommitmentId, EEGA_CommitmentStatus NewStatus);

	// --------------------------------------------------------------------------------------------
	// 7. NPC_Debt_Ledger CRUD (Tavern Tabs, Credit IOUs & Unpaid Fines — EGA V2)
	// --------------------------------------------------------------------------------------------

	bool UpsertDebtRow(const FEGA_DebtLedgerRow& Row);
	bool GetDebtById(const FString& DebtId, FEGA_DebtLedgerRow& OutRow) const;
	bool LoadDebtsByDebtor(FName DebtorId, bool bOnlyUnpaid, TArray<FEGA_DebtLedgerRow>& OutRows) const;
	bool LoadDebtsByCreditor(FName CreditorId, bool bOnlyUnpaid, TArray<FEGA_DebtLedgerRow>& OutRows) const;
	bool LoadAllUnpaidDebts(TArray<FEGA_DebtLedgerRow>& OutRows) const;
	bool UpdateDebtStatus(const FString& DebtId, EEGA_DebtStatus NewStatus);

private:
	bool OpenOrCreateSessionDatabaseUnlocked(const FString& ResolvedSessionDbPath, int32 ExpectedOuterVersionOrZero = 0, bool bAllowInitializeEmptyDb = true);
	bool ReplaceTargetWithValidatedCandidateUnlocked(const FString& CandidateDbPath, const FString& ResolvedTargetPath, int32 ExpectedOuterVersionOrZero);
	bool CloseDatabaseUnlocked();
	bool IsOpenUnlocked() const;
	bool ConfigurePragmasAndValidateSchemaUnlocked(FSQLiteDatabase& TargetDb, int32 ExpectedOuterVersionOrZero, bool bAllowInitializeEmptyDb, FString& OutError) const;
	bool UpsertCognitiveProfileUnlocked(const FEGA_NPCCognitiveProfileRow& InRow);
	bool GetCognitiveProfileUnlocked(FName NPCId, FEGA_NPCCognitiveProfileRow& OutRow, bool& bOutFound) const;
	bool UpsertSubjectRelationUnlocked(const FEGA_NPCSubjectRelationRow& InRow);
	bool GetSubjectRelationUnlocked(FName NPCId, FName SubjectKey, FEGA_NPCSubjectRelationRow& OutRow, bool& bOutFound) const;
	bool GetEpisodicMemoriesForNPCUnlocked(FName NPCId, TArray<FEGA_EpisodicMemorySlot>& OutSlots) const;
	bool ReplaceAllEpisodicMemoriesForNPCUnlocked(FName NPCId, const TArray<FEGA_EpisodicMemorySlot>& InSlots);
	bool UpsertEpisodicMemorySlotUnlocked(const FEGA_EpisodicMemorySlot& InSlot);
	bool GetPendingInboxForNPCUnlocked(FName NPCId, TArray<FEGA_PendingInboxEntry>& OutEntries) const;
	bool CountPendingInboxEntriesUnlocked(FName NPCId, int32& OutCount) const;
	bool DeletePendingInboxEntriesUpToRowIdUnlocked(FName NPCId, int64 MaxConsumedInboxRowId);
	static void DeleteSidecarFilesUnlocked(const FString& DbFilePath);

	mutable FRWLock DatabaseLock;
	TUniquePtr<FSQLiteDatabase> Database;
	FString ActiveSessionDbPath;
	FString LastErrorMessage;

#if WITH_DEV_AUTOMATION_TESTS
	EEGA_StoreFaultPoint ActiveFaultPoint = EEGA_StoreFaultPoint::None;
#endif
};
