// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "EGA_MemoryRetentionSolver.generated.h"

struct FEGA_FeatureConfig;

/**
 * Execution report returned by `FEGA_MemoryRetentionSolver::ApplyConsolidationOutput`.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ConsolidationApplyResult
{
	GENERATED_BODY()

	/** False when short-circuited by `bEnableEmergentAgentEngine`, `bEnableSQLiteWorkingMemory`, or `bEnableLazyMemoryConsolidation`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	bool bExecuted = false;

	/** True when an episodic slot in `InOutSlots` was inserted or overwritten. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	bool bSlotsModified = false;

	/** True when `InOutSubjectRelation` impression and [0, 100] reflex scores were sanitized and updated. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	bool bRelationUpdated = false;

	/** True when C++ Engine Sovereignty hard-blocked an LLM `Overwrite` attempt against a locked/first-hand eyewitness slot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	bool bSovereigntyBlockedOverwrite = false;

	/** Target slot index [0..7] modified or protected during consolidation (`INDEX_NONE` for Ignore/LieDetected). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	int32 AffectedSlotIndex = INDEX_NONE;

	/** Epistemic verdict explaining how the slot operation was resolved. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	EEGA_EpistemicVerdict SlotVerdict = EEGA_EpistemicVerdict::AcceptInsertOrUpdate;
};

/**
 * Stateless, deterministic System 0 C++ solver governing 8-slot episodic retention, Ebbinghaus daily decay,
 * >= 90 permanent trauma locking, epistemic anti-gaslighting (`1.0` vs `0.85` vs `0.2`), zero-LLM gossip transfer,
 * `Pending_Inbox` conflict staging, and sovereign consolidation enforcement (Master TDD v3.0 §6.1 - §6.5).
 */
struct EMBODIEDGAMEAGENT_API FEGA_MemoryRetentionSolver
{
	/** Importance attenuation multiplier applied when a memory spreads as second-hand street gossip (TDD §6.4). */
	static constexpr float GossipImportanceAttenuation = 0.80f;

	/** Hard upper limit of episodic memory slots per NPC mandated by Master TDD v3.0 §6.2. */
	static constexpr int32 HardMaxEpisodicSlots = 8;

	// --------------------------------------------------------------------------------------------
	// Zero-Fake-Switch Feature Gate Queries
	// --------------------------------------------------------------------------------------------

	/** Returns true when both `bEnableEmergentAgentEngine` and `bEnableSQLiteWorkingMemory` are enabled. */
	static bool IsWorkingMemoryEnabled();
	static bool IsWorkingMemoryEnabled(const FEGA_FeatureConfig& Config);

	/** Returns true when working memory and `bEnableZeroComputeGossip` are enabled. */
	static bool IsZeroComputeGossipEnabled();
	static bool IsZeroComputeGossipEnabled(const FEGA_FeatureConfig& Config);

	/** Returns true when working memory and `bEnableLazyMemoryConsolidation` are enabled. */
	static bool IsLazyConsolidationEnabled();
	static bool IsLazyConsolidationEnabled(const FEGA_FeatureConfig& Config);

	// --------------------------------------------------------------------------------------------
	// Slot Normalization & Provenance Hygiene
	// --------------------------------------------------------------------------------------------

	/** Normalizes importance/retention bounds, syncs `SourceCredibilityWeight`, applies `>= PermanentLockImportance` lock, and clears `SubjectKey` on corpse-only discovery. */
	static void NormalizeEpisodicSlot(FEGA_EpisodicMemorySlot& InOutSlot);
	static void NormalizeEpisodicSlot(FEGA_EpisodicMemorySlot& InOutSlot, const FEGA_FeatureConfig& Config);

	// --------------------------------------------------------------------------------------------
	// 8-Slot Selection & Permanent Trauma Lock
	// --------------------------------------------------------------------------------------------

	/**
	 * Selects the target `SlotIndex` in `[0 .. clamp(MaxEpisodicSlotsPerNPC, 1, 8) - 1]` for a new episodic memory.
	 * Permanently locked slots (`bPermanentLocked || InitialImportance >= PermanentLockImportance`) are NEVER evicted.
	 * When all allowed slots are occupied, evicts the lowest `CurrentRetentionScore` unlocked slot ONLY if `IncomingImportance` strictly exceeds it; otherwise returns `INDEX_NONE`.
	 */
	static int32 SelectSlotForEpisodicInsert(
		const TArray<FEGA_EpisodicMemorySlot>& ExistingSlots,
		float IncomingImportance);

	static int32 SelectSlotForEpisodicInsert(
		const TArray<FEGA_EpisodicMemorySlot>& ExistingSlots,
		float IncomingImportance,
		const FEGA_FeatureConfig& Config);

	// --------------------------------------------------------------------------------------------
	// Ebbinghaus Daily Decay & Low-Retention Purge
	// --------------------------------------------------------------------------------------------

	/**
	 * Advances `DaysElapsed` across `InOutSlots`:
	 * - Locked slots (`bPermanentLocked || InitialImportance >= PermanentLockImportance`) suffer `0.0f` decay.
	 * - Unlocked slots decay by `DailyDecayRate * DaysElapsed`.
	 * - Unlocked slots dropping `< RetentionPurgeThreshold` (`15.0f`) are removed from `InOutSlots` and their `SlotIndex` values are appended to `OutPurgedSlotIndices`.
	 * @return Number of purged slots removed.
	 */
	static int32 ApplyDailyDecayToSlots(
		TArray<FEGA_EpisodicMemorySlot>& InOutSlots,
		int32 DaysElapsed,
		TArray<int32>& OutPurgedSlotIndices);

	static int32 ApplyDailyDecayToSlots(
		TArray<FEGA_EpisodicMemorySlot>& InOutSlots,
		int32 DaysElapsed,
		TArray<int32>& OutPurgedSlotIndices,
		const FEGA_FeatureConfig& Config);

	// --------------------------------------------------------------------------------------------
	// Epistemic Anti-Gaslighting & Corpse-vs-Witness Challenge
	// --------------------------------------------------------------------------------------------

	/**
	 * Evaluates an incoming claim/memory against an existing slot sharing the same `EventId` using `FEGA_EpistemicWeights::GetSourceWeight`:
	 * - `FirstHandWitnessed (1.0f)` challenged by contradicting `UnverifiedPlayerClaim (0.2f)` -> `LieDetected_RejectOverwrite`.
	 * - `CorpseOrSceneDiscovered (0.85f, SubjectKey=None)` upgraded by `FirstHandWitnessed (1.0f)` -> `AcceptInsertOrUpdate`, or complemented by gossip culprit -> `ConflictRouteToInbox`.
	 */
	static EEGA_EpistemicVerdict EvaluateEpistemicChallenge(
		const FEGA_EpisodicMemorySlot& ExistingSlot,
		const FEGA_EpisodicMemorySlot& IncomingClaim);

	static EEGA_EpistemicVerdict EvaluateEpistemicChallenge(
		const FEGA_EpisodicMemorySlot& ExistingSlot,
		const FEGA_EpisodicMemorySlot& IncomingClaim,
		const FEGA_FeatureConfig& Config);

	/** Finds the array index in `Slots` matching `EventId` (`INDEX_NONE` if absent). */
	static int32 FindSlotArrayIndexByEventId(
		const TArray<FEGA_EpisodicMemorySlot>& Slots,
		const FString& EventId);

	/** Finds the array index in `Slots` whose `Slot.SlotIndex == TargetSlotIndex` (`INDEX_NONE` if absent). */
	static int32 FindSlotArrayIndexBySlotNumber(
		const TArray<FEGA_EpisodicMemorySlot>& Slots,
		int32 TargetSlotIndex);

	// --------------------------------------------------------------------------------------------
	// Zero-Compute Gossip & Pending_Inbox Conflict Routing
	// --------------------------------------------------------------------------------------------

	/**
	 * Evaluates `SenderSlots` (`CurrentRetentionScore >= GossipMinImportance`, default `60.0f`) against `ReceiverSlots` & `ReceiverInbox`:
	 * - Skips if `Receiver` already holds `EventId` with `>=` source weight without conflict, holds a complete `FirstHandWitnessed` record, or already staged a duplicate `EventId + RumorSummary` in `ReceiverInbox`.
	 * - Routes conflicting `SubjectKey`/`SummaryText` (when `bEnableLazyMemoryConsolidation` is enabled) into `FEGA_PendingInboxEntry` (`bConflictsWithExistingMemory = true`, `bMarkNeedsConsolidation = true`, zero LLM cost).
	 * - Otherwise builds an attenuated `SecondHandGossip (0.5f)` payload (`InitialImportance * 0.8f`, `bPermanentLocked = false`) targeting an available or evictable slot on `Receiver`.
	 */
	/**
	 * Rewrites first-person eyewitness phrasing (e.g. `"I personally witnessed ..."`, `"我亲眼看见..."`) into
	 * third-person hearsay (`"听说（据 <Sender> 转述，非本人亲眼所见）：..."`) when transferring memory as `SecondHandGossip`.
	 */
	static FString RewriteSummaryAsSecondHandHearsay(
		FName SenderNPCId,
		const FString& SenderSummary);

	static TArray<FEGA_GossipTransferDecision> EvaluateZeroComputeGossip(
		FName SenderNPCId,
		const TArray<FEGA_EpisodicMemorySlot>& SenderSlots,
		FName ReceiverNPCId,
		const TArray<FEGA_EpisodicMemorySlot>& ReceiverSlots,
		const TArray<FEGA_PendingInboxEntry>& ReceiverInbox,
		int32 CurrentDay);

	static TArray<FEGA_GossipTransferDecision> EvaluateZeroComputeGossip(
		FName SenderNPCId,
		const TArray<FEGA_EpisodicMemorySlot>& SenderSlots,
		FName ReceiverNPCId,
		const TArray<FEGA_EpisodicMemorySlot>& ReceiverSlots,
		const TArray<FEGA_PendingInboxEntry>& ReceiverInbox,
		int32 CurrentDay,
		const FEGA_FeatureConfig& Config);

	/** Returns deterministic epistemic credibility weight by hearsay propagation hop count (`<=0 -> 1.0`, `1 -> 0.72`, `>=2 -> 0.48`). */
	static float GetCredibilityWeightForHearsayHop(int32 HopCount);

	/**
	 * Applies deterministic zero-token persona-biased rumor mutation during gossip relay:
	 * drunkard exaggeration, hostile/fearful aggressor flip, high-respect blame softening, multi-hop vagueness,
	 * or neutral first-hop delegation to `RewriteSummaryAsSecondHandHearsay`.
	 */
	static FString ApplyPersonaBiasedRumorMutation(
		FName SenderNPCId,
		FGameplayTag SenderArchetypeTag,
		const FEGA_NPCSubjectRelationRow* SenderRelationToSubject,
		const FString& OriginalSummary,
		int32 NewHopCount,
		FName& OutDistortionTag);

	/**
	 * Evaluates zero-compute gossip propagation with deterministic persona-biased rumor mutation and hop-attenuated credibility.
	 * Sets `DirectSlotPayload.HearsayHopCount`, `DirectSlotPayload.RumorDistortionTag`, and `SourceCredibilityWeight`.
	 */
	static TArray<FEGA_GossipTransferDecision> EvaluatePersonaBiasedZeroComputeGossip(
		FName SenderNPCId,
		FGameplayTag SenderArchetypeTag,
		const TMap<FName, FEGA_NPCSubjectRelationRow>& SenderRelations,
		const TArray<FEGA_EpisodicMemorySlot>& SenderSlots,
		FName ReceiverNPCId,
		const TArray<FEGA_EpisodicMemorySlot>& ReceiverSlots,
		const TArray<FEGA_PendingInboxEntry>& ReceiverInbox,
		int32 CurrentDay);

	static TArray<FEGA_GossipTransferDecision> EvaluatePersonaBiasedZeroComputeGossip(
		FName SenderNPCId,
		FGameplayTag SenderArchetypeTag,
		const TMap<FName, FEGA_NPCSubjectRelationRow>& SenderRelations,
		const TArray<FEGA_EpisodicMemorySlot>& SenderSlots,
		FName ReceiverNPCId,
		const TArray<FEGA_EpisodicMemorySlot>& ReceiverSlots,
		const TArray<FEGA_PendingInboxEntry>& ReceiverInbox,
		int32 CurrentDay,
		const FEGA_FeatureConfig& Config);

	// --------------------------------------------------------------------------------------------
	// Sovereign Consolidation Applier & Multiplayer Anti-Repeat Quarantine Helper
	// --------------------------------------------------------------------------------------------

	/**
	 * Applies `FEGA_MemoryConsolidationOutput` (`Add`, `Overwrite`, `Ignore`, `LieDetected`) onto `InOutSlots` and `InOutSubjectRelation`
	 * (writing `EpisodicSummary60` `<= 60` chars + `EpisodicImportance` onto added/overwritten slots with legacy fallback when empty,
	 * clamping `ImpressionSummary80` to 80 chars and `Fear/Respect/Disgust` to `[0, 100]`), while hard-blocking any `Overwrite`
	 * against a `bPermanentLocked` / `FirstHandWitnessed` slot when challenged by lower-credibility claims.
	 */
	static FEGA_ConsolidationApplyResult ApplyConsolidationOutput(
		const FEGA_MemoryConsolidationOutput& ConsolidationOutput,
		TArray<FEGA_EpisodicMemorySlot>& InOutSlots,
		FEGA_NPCSubjectRelationRow& InOutSubjectRelation,
		int32 CurrentDay,
		const FEGA_EpisodicMemorySlot* OptionalCandidateSlot = nullptr,
		EEGA_EpistemicSourceType ChallengingSourceType = EEGA_EpistemicSourceType::UnverifiedPlayerClaim,
		FEGA_NPCCognitiveProfileRow* OptionalInOutProfile = nullptr);

	static FEGA_ConsolidationApplyResult ApplyConsolidationOutput(
		const FEGA_MemoryConsolidationOutput& ConsolidationOutput,
		TArray<FEGA_EpisodicMemorySlot>& InOutSlots,
		FEGA_NPCSubjectRelationRow& InOutSubjectRelation,
		int32 CurrentDay,
		const FEGA_FeatureConfig& Config,
		const FEGA_EpisodicMemorySlot* OptionalCandidateSlot = nullptr,
		EEGA_EpistemicSourceType ChallengingSourceType = EEGA_EpistemicSourceType::UnverifiedPlayerClaim,
		FEGA_NPCCognitiveProfileRow* OptionalInOutProfile = nullptr);

	/**
	 * Updates per-subject consecutive repeat count and `IgnoreUntilWorldSeconds` quarantine window (`RepeatIgnoreCount`, `IgnoreCooldownSeconds`).
	 * @return True if `InOutRelation` is now (or already was) in the ignore quarantine window at `CurrentWorldSeconds`.
	 */
	static bool UpdateSubjectRepeatQuarantine(
		FEGA_NPCSubjectRelationRow& InOutRelation,
		bool bIsRepeatedInput,
		double CurrentWorldSeconds);

	static bool UpdateSubjectRepeatQuarantine(
		FEGA_NPCSubjectRelationRow& InOutRelation,
		bool bIsRepeatedInput,
		double CurrentWorldSeconds,
		const FEGA_FeatureConfig& Config);
};
