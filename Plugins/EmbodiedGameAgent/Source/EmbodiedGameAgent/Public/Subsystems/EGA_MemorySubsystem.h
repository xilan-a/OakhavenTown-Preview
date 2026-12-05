// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Math/NumericLimits.h"
#include "Misc/Guid.h"
#include "SaveGame/EGA_MemorySessionStore.h"
#include "Solvers/EGA_MemoryRetentionSolver.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Types/EGA_EpistemicContractTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "EGA_MemorySubsystem.generated.h"

class UEGA_MemorySaveGame;

/**
 * Server-authoritative GameInstance Subsystem orchestrating SQLite WAL session working memory (`FEGA_MemorySessionStore`),
 * SaveGame timeline snapshot isolation (`UEGA_MemorySaveGame`), 8-slot Ebbinghaus retention & >=90 trauma locking,
 * epistemic anti-gaslighting (`1.0` vs `0.85` vs `0.2`), multiplayer per-subject impression/quarantine isolation,
 * and zero-compute background gossip transfer (Master TDD v3.0 §6.1 - §6.5, §8.2 & §9.2 - §9.3).
 */
UCLASS()
class EMBODIEDGAMEAGENT_API UEGA_MemorySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	UEGA_MemorySubsystem();

	/** Resolves `UEGA_MemorySubsystem` from any `UGameInstance` or world-context `UObject`. */
	static UEGA_MemorySubsystem* Get(const UObject* WorldContextObject);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// --------------------------------------------------------------------------------------------
	// Authority & Zero-Fake-Switch Feature Gates
	// --------------------------------------------------------------------------------------------

	/**
	 * Returns false when the resolved `UWorld` runs as `NM_Client`.
	 * Returns true on `NM_Standalone`, `NM_ListenServer`, `NM_DedicatedServer`, and headless unit-test `UGameInstance` contexts.
	 */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Memory")
	bool HasMemoryAuthority(const UObject* WorldContextObject = nullptr) const;

	/** Returns true when both `CoreAndTier.bEnableEmergentAgentEngine` and `MemoryAndGossip.bEnableSQLiteWorkingMemory` are active. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Memory")
	bool IsMemorySystemEnabled() const;

	// --------------------------------------------------------------------------------------------
	// Session Lifecycle & SaveGame Timeline Rollback (TDD §0 Rule #8 & §6.5)
	// --------------------------------------------------------------------------------------------

	/**
	 * Opens an isolated SQLite WAL working session database.
	 * - If `OptionalTemplateDbPath` is provided and exists, copies it into the target working DB without mutating the template.
	 * - If `OptionalCustomDbPath` is empty, allocates a per-instance isolated working DB under `Saved/EGA/Sessions/`.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool StartIsolatedSession(const FString& OptionalCustomDbPath = TEXT(""), const FString& OptionalTemplateDbPath = TEXT(""));

	/** Closes the active working SQLite session cleanly. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	void CloseSession();

	/** Returns true when the underlying `FEGA_MemorySessionStore` currently holds an open SQLite handle. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Memory")
	bool IsSessionOpen() const;

	/** Returns the file path of the currently open working session database (empty when closed). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Memory")
	FString GetActiveSessionDatabasePath() const;

	/** Checkpoints WAL (`TRUNCATE`) and exports a CRC32-sealed binary snapshot into `OutSaveGame` (creating one if null). */
	bool CaptureToSaveGame(UEGA_MemorySaveGame*& OutSaveGame);

	/** Checkpoints WAL (`TRUNCATE`) and exports a CRC32-sealed binary snapshot into `OutBlob` without interrupting live play. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool CaptureSnapshotBlob(FEGA_SaveGameMemoryBlob& OutBlob);

	/** Discards current timeline mutations (including `-wal`/`-shm` sidecars) and restores exact SQLite state from `InSaveGame`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool RestoreFromSaveGame(const UEGA_MemorySaveGame* InSaveGame);

	/** Discards current timeline mutations (including `-wal`/`-shm` sidecars) and restores exact SQLite state from `InBlob`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool RestoreSnapshotBlob(const FEGA_SaveGameMemoryBlob& InBlob);

	// --------------------------------------------------------------------------------------------
	// Episodic Memory (8-Slot Bounded + Epistemic Anti-Gaslighting + >=90 Trauma Lock)
	// --------------------------------------------------------------------------------------------

	/**
	 * Evaluates `CandidateEvent` against epistemic provenance rules and 8-slot retention bounds, writing to SQLite or routing
	 * conflicts to `NPC_Pending_Inbox`. Contradicting low-weight claims against `FirstHandWitnessed` return `false` with `LieDetected_RejectOverwrite`.
	 */
	bool RecordEpisodicMemory(FName NPCId, const FEGA_EpisodicMemorySlot& CandidateEvent, EEGA_EpistemicVerdict* OutVerdict = nullptr);

	/** Reads all active episodic memory slots `[0..7]` for `NPCId` ordered by `SlotIndex`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool GetEpisodicMemories(FName NPCId, TArray<FEGA_EpisodicMemorySlot>& OutSlots) const;

	// --------------------------------------------------------------------------------------------
	// Multiplayer Subject Impression & 3-Strike Repeat Quarantine (TDD §6.1 & §8.2)
	// --------------------------------------------------------------------------------------------

	/** Reads the isolated `(NPCId, SubjectKey)` impression, Fear/Respect/Disgust reflex cache, and repeat quarantine row. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool GetSubjectRelation(FName NPCId, FName SubjectKey, FEGA_NPCSubjectRelationRow& OutRelation) const;

	/** Sanitizes (`<=80` chars, `[0..100]` scores) and upserts the `(NPCId, SubjectKey)` relational row. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool UpsertSubjectRelation(const FEGA_NPCSubjectRelationRow& InRelation);

	/**
	 * Tracks consecutive repeated utterances per `(NPCId, SubjectKey)`. Reaching `RepeatIgnoreCount` (default 3) activates
	 * `IgnoreUntilWorldSeconds` (`CurrentWorldSeconds + IgnoreCooldownSeconds`, default 180s) for that subject alone.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool RecordSubjectDialogueAttempt(FName NPCId, FName SubjectKey, bool bIsRepeatedInput, double CurrentWorldSeconds, bool& bOutNowIgnored);

	/** Returns true when `SubjectKey` is currently quarantined by `NPCId` at `CurrentWorldSeconds`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Memory")
	bool IsSubjectCurrentlyIgnored(FName NPCId, FName SubjectKey, double CurrentWorldSeconds) const;

	/**
	 * Clears anti-spam cold-shoulder quarantine (`IgnoreUntilWorldSeconds` & `ConsecutiveRepeatCount`) for `(NPCId, SubjectKey)`,
	 * or across all subjects of `NPCId` when `SubjectKey.IsNone()` (e.g. after witnessing a major crime or trauma).
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool ClearSubjectQuarantine(FName NPCId, FName SubjectKey = NAME_None);

	// --------------------------------------------------------------------------------------------
	// Cognitive Profile, Zero-Compute Gossip & Lazy Hippocampus Consolidation (TDD §6.4 & §9.2)
	// --------------------------------------------------------------------------------------------

	/** Reads the NPC's cognitive profile (`TomorrowAutonomousGoalTag`, `bNeedsConsolidation`, `LastConsolidatedDay`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool GetCognitiveProfile(FName NPCId, FEGA_NPCCognitiveProfileRow& OutProfile) const;

	/** Upserts the NPC's cognitive profile row. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool UpsertCognitiveProfile(const FEGA_NPCCognitiveProfileRow& InProfile);

	/**
	 * Propagates eligible (`>= GossipMinImportance`) episodic memories from `SenderNPCId` to `ReceiverNPCId` with zero LLM calls,
	 * writing attenuated `SecondHandGossip (0.5f)` slots or staging conflicts into `NPC_Pending_Inbox` + `bNeedsConsolidation = true`.
	 */
	bool PropagateEncounterGossip(
		FName SenderNPCId,
		FName ReceiverNPCId,
		int32 CurrentDay,
		int32* OutTransferredCount = nullptr,
		int32* OutConflictInboxCount = nullptr);

	/** Reads all pending rumor/conflict inbox entries staged for `NPCId`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool GetPendingInbox(FName NPCId, TArray<FEGA_PendingInboxEntry>& OutInbox) const;

	/** Returns the count of pending rumor/conflict inbox entries currently staged for `NPCId`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Memory")
	int32 GetPendingInboxCount(FName NPCId) const;

	/**
	 * Applies background `FEGA_MemoryConsolidationOutput` (`Add`, `Overwrite`, `Ignore`, `LieDetected`) onto SQLite,
	 * enforcing C++ Engine Sovereignty so hallucinated overwrites NEVER erase locked `FirstHandWitnessed` trauma memories.
	 * Deletes ONLY staged inbox rows with `Inbox_ID <= MaxConsumedInboxRowId` and preserves `bNeedsConsolidation = true`
	 * whenever newer concurrent inbox rows (`Inbox_ID > MaxConsumedInboxRowId`) remain unconsumed.
	 */
	bool ApplyLazyConsolidation(
		FName NPCId,
		FName SubjectKey,
		const FEGA_MemoryConsolidationOutput& ConsolidationOutput,
		int32 CurrentDay,
		FEGA_ConsolidationApplyResult* OutResult = nullptr,
		int64 MaxConsumedInboxRowId = MAX_int64,
		bool bIsSleepRumination = false);

	/** Broadcast whenever SQLite working memory is rolled back via `RestoreSnapshotBlob` / `RestoreFromSaveGame`. */
	FSimpleMulticastDelegate OnMemoryTimelineRestored;

	/** Broadcast whenever rows in `NPC_Commitments` are inserted, fulfilled, ready-to-claim, broken, or restored. */
	FSimpleMulticastDelegate OnCommitmentsChanged;

	/** Broadcast whenever rows in `NPC_Debt_Ledger` are inserted, repaid, marked overdue, or restored. */
	FSimpleMulticastDelegate OnDebtsChanged;

	// --------------------------------------------------------------------------------------------
	// Persona-Biased Gossip & Rumor Correction (EGA V2)
	// --------------------------------------------------------------------------------------------

	/**
	 * Corrects a distorted hearsay episodic slot (`HearsayHopCount > 0`) for `(NPCId, EventId)`,
	 * replacing its summary, tagging `RumorDistortionTag = "VerifiedCorrected"`, and raising credibility to `0.85f`.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool CorrectRumorDiscrepancy(FName NPCId, const FString& EventId, const FString& CorrectedSummary, int32 CurrentDay);

	/**
	 * Propagates eligible episodic memories from `SenderNPCId` to `ReceiverNPCId` with zero LLM tokens using
	 * deterministic persona-biased rumor mutation and hop-attenuated credibility weights.
	 */
	bool PropagateEncounterGossipWithPersonaBias(
		FName SenderNPCId,
		FGameplayTag SenderArchetypeTag,
		FName ReceiverNPCId,
		int32 CurrentDay,
		int32* OutTransferredCount = nullptr,
		int32* OutConflictInboxCount = nullptr);

	// --------------------------------------------------------------------------------------------
	// Structured Cross-Day Commitments Ledger (`NPC_Commitments` — EGA V2 M3)
	// --------------------------------------------------------------------------------------------

	/** Upserts a validated commitment row into `NPC_Commitments` and broadcasts `OnCommitmentsChanged`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool UpsertCommitment(const FEGA_CommitmentRow& CommitmentRow);

	/** Loads commitments promised by `PromisorId` (optionally restricted to `Active`/`ReadyToClaim` rows). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	TArray<FEGA_CommitmentRow> GetCommitmentsForPromisor(FName PromisorId, bool bOnlyOpen = true) const;

	/** Loads commitments promised to `PromiseeKey` (optionally restricted to `Active`/`ReadyToClaim` rows). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	TArray<FEGA_CommitmentRow> GetCommitmentsForPromisee(FName PromiseeKey, bool bOnlyOpen = true) const;

	/** Loads all currently open (`Active` / `ReadyToClaim`) commitments across all actors. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	TArray<FEGA_CommitmentRow> GetAllOpenCommitments() const;

	/** Transitions an open commitment to `ReadyToClaim` and broadcasts `OnCommitmentsChanged`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool MarkCommitmentReadyToClaim(const FString& CommitmentId);

	/**
	 * Marks an open commitment as `Fulfilled`, boosts Respect (+12), writes a `Verb_FulfillCommitment` episodic memory,
	 * and broadcasts `OnCommitmentsChanged`.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool FulfillCommitment(const FString& CommitmentId, int32 CurrentDay);

	/**
	 * Scans all open commitments overdue at `(CurrentDay, CurrentHour)`, marks them `Broken`,
	 * writes high-importance (`82.0f`) `Verb_BreachCommitment` episodic memories, drops `RespectScore` by 25
	 * for the breaching party, and broadcasts `OnCommitmentsChanged` when any breach occurred.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	int32 EvaluateOverdueCommitments(int32 CurrentDay, float CurrentHour, TArray<FEGA_CommitmentRow>& OutNewlyBroken);

	// --------------------------------------------------------------------------------------------
	// Debt & Credit IOU Ledger (`NPC_Debt_Ledger` — EGA V2 M3)
	// --------------------------------------------------------------------------------------------

	/** Upserts an IOU / tab debt row into `NPC_Debt_Ledger` and broadcasts `OnDebtsChanged`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool RecordDebt(const FEGA_DebtLedgerRow& DebtRow);

	/** Loads debt ledger rows owed by `DebtorId` (optionally restricted to unpaid `Open`/`Overdue` rows). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	TArray<FEGA_DebtLedgerRow> GetDebtsForDebtor(FName DebtorId, bool bOnlyUnpaid = true) const;

	/** Loads debt ledger rows owed to `CreditorId` (optionally restricted to unpaid `Open`/`Overdue` rows). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	TArray<FEGA_DebtLedgerRow> GetDebtsForCreditor(FName CreditorId, bool bOnlyUnpaid = true) const;

	/** Marks an unpaid debt as `Paid`, records repayment context, and broadcasts `OnDebtsChanged`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool RepayDebt(const FString& DebtId, int32 CurrentDay);

	/**
	 * Transitions `Open` debts with `CurrentDay >= DueDay` to `Overdue`, writes a `Verb_UnpaidDebt` episodic memory
	 * on the creditor, and broadcasts `OnDebtsChanged` when any debt becomes overdue.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	int32 EvaluateOverdueDebts(int32 CurrentDay, TArray<FEGA_DebtLedgerRow>& OutNewlyOverdue);

	// --------------------------------------------------------------------------------------------
	// Daily Ebbinghaus Decay & Regional Emergent Epithets (TDD §6.5 & §9.3)
	// --------------------------------------------------------------------------------------------

	/** Advances `DaysElapsed` across all NPCs, decaying unlocked slots and purging those `< RetentionPurgeThreshold`. */
	bool AdvanceDayAndDecayMemories(int32 DaysElapsed, int32 NewDayIndex, int32* OutPurgedSlotsCount = nullptr);

	/** Upserts a regional social epithet / disguise reputation record into `Region_Epithets`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool UpsertRegionEpithet(const FEGA_RegionEpithetRow& InEpithet);

	/** Queries the regional social epithet for `(RegionTag, SubjectKey)`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Memory")
	bool GetRegionEpithetForSubject(
		UPARAM(meta = (Categories = "EGA.Location")) FGameplayTag RegionTag,
		FName SubjectKey,
		FEGA_RegionEpithetRow& OutEpithet) const;

	/** Returns the authoritative cached day index tracked by this memory session. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Memory")
	int32 GetCurrentDayIndex() const { return CurrentDayIndex; }

	/** Direct store accessor for deterministic diagnostics and low-level table inspection. */
	FEGA_MemorySessionStore& GetSessionStore() { return SessionStore; }
	const FEGA_MemorySessionStore& GetSessionStore() const { return SessionStore; }

	// --------------------------------------------------------------------------------------------
	// EGA v5 Seam 1: 3-Tier Subjective Epistemic Ledger (LRU cap 48 facts / NPC)
	// --------------------------------------------------------------------------------------------

	static constexpr int32 MaxPerceivedFactsPerNPC = 48;

	/** Records or refreshes a subjective world fact for `ObserverNPCId` (LRU cap 48; protects fresher direct 1.0 sight). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Epistemic")
	bool RecordPerceivedWorldFact(FName ObserverNPCId, const FEGA_PerceivedWorldFact& Fact);

	/** Returns subjective epistemic facts known by `ObserverNPCId` sorted most-recent first. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Epistemic")
	TArray<FEGA_PerceivedWorldFact> GetPerceivedWorldFacts(
		FName ObserverNPCId,
		FName OptionalSubjectFilter = NAME_None,
		int32 MaxCount = 48) const;

	/** Looks up the latest subjective fact matching `(ObserverNPCId, SubjectId, FactKey)`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Epistemic")
	bool FindPerceivedWorldFact(
		FName ObserverNPCId,
		FName SubjectId,
		FName FactKey,
		FEGA_PerceivedWorldFact& OutFact) const;

	/**
	 * Ingests a hearsay/dialogue claim with trust-weighted confidence (`Clamp(0.15 + SpeakerTrust01 * 0.75, 0.15, 0.90)`).
	 * NEVER overwrites a fresher direct sensory sighting (`Confidence01 >= 0.99f`).
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Epistemic")
	bool IngestDialogueRumorFact(
		FName ListenerNPCId,
		FName SpeakerEntityId,
		FName SubjectId,
		FName FactKey,
		const FString& ClaimedValue,
		double CurrentSimHours,
		float SpeakerTrust01);

	/** Exports all per-NPC subjective epistemic facts for SaveGame v3 serialization. */
	void ExportAllPerceivedFactsForSaveGame(TArray<FEGA_SavedPerceivedFactsRecord>& OutRecords) const;

	/** Restores all per-NPC subjective epistemic facts from SaveGame v3 (replacing live in-memory state cleanly). */
	void RestoreAllPerceivedFactsFromSaveGame(const TArray<FEGA_SavedPerceivedFactsRecord>& InRecords);

	/** Clears all in-memory subjective epistemic facts (e.g. session reset / test isolation). */
	void ClearAllPerceivedWorldFacts();

private:
	bool CheckMutationAuthority(const TCHAR* OperationName, const UObject* WorldContextObject = nullptr) const;
	bool EnsureSessionOpen();
	void EnsureCognitiveProfileExists(FName NPCId);
	FString BuildDefaultSessionDatabasePath() const;
	void CleanupAutoTransientFiles();

	FEGA_MemorySessionStore SessionStore;
	TMap<FName, TArray<FEGA_PerceivedWorldFact>> PerceivedFactsByNPC;
	FGuid SessionInstanceGuid;
	FString ActiveSessionDbPath;
	FString LastCustomSessionDbPath;
	FString OwnedTransientDbPath;
	int32 CurrentDayIndex = 1;
	bool bSessionExplicitlyClosed = false;
};
