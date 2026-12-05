// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Misc/DateTime.h"
#include "Types/EGA_CoreTypes.h"
#include "EGA_MemoryTypes.generated.h"

/**
 * Epistemic provenance gate verdict when an incoming memory or claim challenges an NPC's episodic memory (Master TDD v3.0 §6.3 & §6.4).
 */
UENUM(BlueprintType)
enum class EEGA_EpistemicVerdict : uint8
{
	AcceptInsertOrUpdate		UMETA(DisplayName = "Accept - Insert or Upgrade Memory Slot"),
	RejectLowerCredibility		UMETA(DisplayName = "Reject - Lower Epistemic Credibility"),
	LieDetected_RejectOverwrite	UMETA(DisplayName = "Lie Detected - Contradicts Eyewitness Fact"),
	ConflictRouteToInbox		UMETA(DisplayName = "Conflict - Route to Pending Inbox for Consolidation"),
	BypassedByFeatureToggle		UMETA(DisplayName = "Bypassed - Memory Feature Toggle Disabled")
};

/**
 * Row model for SQLite table `NPC_Cognitive_Profile` (Master TDD v3.0 §6.2 & §9.2).
 * Per-player qualitative impressions are split into `FEGA_NPCSubjectRelationRow` for strict multiplayer isolation.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_NPCCognitiveProfileRow
{
	GENERATED_BODY()

	/** Primary key identifying the owning NPC (e.g. "NPC_Bartender"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FName NPCId = NAME_None;

	/** Autonomous next-day goal incubated during overnight sleep rumination (e.g. EGA.Goal.SeekRevenge). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (Categories = "EGA.Goal"))
	FGameplayTag TomorrowAutonomousGoalTag;

	/** Dirty flag set when conflicting gossip lands in `NPC_Pending_Inbox` awaiting lazy hippocampus consolidation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	bool bNeedsConsolidation = false;

	/** Last authoritative game day index on which background memory consolidation ran for this NPC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	int32 LastConsolidatedDay = 0;

	/** Returns true when NPCId is non-empty. */
	bool IsValidRow() const;
};

/**
 * Multiplayer-safe per-subject qualitative impression and System 0 reflex cache row for SQLite table `NPC_Subject_Relations` (Master TDD v3.0 §6.1, §8.2 & §9.3).
 * Keyed by `(NPCId, SubjectKey)` so Player B spamming or offending an NPC never overwrites Player A's impression or quarantine timer.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_NPCSubjectRelationRow
{
	GENERATED_BODY()

	/** Owning NPC identifier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FName NPCId = NAME_None;

	/** Target subject key (player NetId string key or observable disguise signature key). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FName SubjectKey = NAME_None;

	/** Rewritten <= 80-character qualitative impression driving nuanced dialogue tone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FString ImpressionSummary80;

	/** System 0 reflex Fear score in [0.0, 100.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float FearScore = 0.0f;

	/** System 0 reflex Respect score in [0.0, 100.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float RespectScore = 0.0f;

	/** System 0 reflex Disgust score in [0.0, 100.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float DisgustScore = 0.0f;

	/** Consecutive repeated player utterances observed from this subject (escalates @Depth 0 irritation and triggers ignore quarantine). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "0"))
	int32 ConsecutiveRepeatCount = 0;

	/** Authoritative world time in seconds until which this NPC refuses dialogue with SubjectKey (0.0 = not ignored). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	double IgnoreUntilWorldSeconds = 0.0;

	static constexpr int32 MaxImpressionChars = 80;

	/** Clamps Fear/Respect/Disgust to [0, 100], ConsecutiveRepeatCount >= 0, and truncates ImpressionSummary80 to 80 chars. */
	void SanitizeInPlace();

	/** Returns true when SubjectKey is still inside the anti-spam ignore cooldown window at CurrentWorldSeconds. */
	bool IsIgnoredAt(double CurrentWorldSeconds) const;
};

/**
 * Fixed 8-slot (`0..7`) episodic event memory record for SQLite table `NPC_Episodic_Memory` (Master TDD v3.0 §6.2, §6.3 & §6.5).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_EpisodicMemorySlot
{
	GENERATED_BODY()

	/** Owning NPC identifier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FName NPCId = NAME_None;

	/** Bounded slot index in [0..7] within the NPC's 8-slot episodic working table. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "0", ClampMax = "7"))
	int32 SlotIndex = 0;

	/** Canonical symbolic event identifier (e.g. "Murder_Alley_Day1_NPC_A") enabling O(1) overlap & contradiction checks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FString EventId;

	/** Witnessed culprit/subject identifier (MUST remain NAME_None for CorpseOrSceneDiscovered when culprit was unseen!). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FName SubjectKey = NAME_None;

	/** Concise first-person episodic summary injected into Harness Slot #3. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FString SummaryText;

	/** Initial event importance in [0.0, 100.0]; >= PermanentLockImportance (90.0) triggers permanent trauma lock. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float InitialImportance = 0.0f;

	/** Ebbinghaus retention score in [0.0, 100.0]; purged when unlocked and decayed below RetentionPurgeThreshold (15.0). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float CurrentRetentionScore = 0.0f;

	/** True when locked against daily Ebbinghaus decay and slot eviction (trauma/milestone memory). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	bool bPermanentLocked = false;

	/** Epistemic provenance level assigned when this memory was acquired. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	EEGA_EpistemicSourceType SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;

	/** Cached credibility weight corresponding to SourceType in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SourceCredibilityWeight = 1.0f;

	/** Upstream speaker NPC identifier when acquired via gossip/report (NAME_None for direct sensory observation). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FName SourceNPCId = NAME_None;

	/** Symbolic physical verb tag associated with the event (e.g. EGA.Verb.LethalAttack). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (Categories = "EGA.Verb"))
	FGameplayTag VerbTag;

	/** Geographic region/location tag where the event occurred (e.g. EGA.Location.AlleyBack). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (Categories = "EGA.Location"))
	FGameplayTag LocationTag;

	/** Observable appearance/disguise tags recorded for SubjectKey at witness time. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (Categories = "EGA.Appearance"))
	FGameplayTagContainer SubjectAppearanceTags;

	/** Game calendar day index when this memory was originally created. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	int32 CreatedDay = 0;

	/** Game calendar day index when this memory was most recently reinforced or recalled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	int32 LastReinforcedDay = 0;

	/** Hearsay propagation hop count (`0 = FirstHandWitnessed`, `1 = First-hop hearsay`, `2+ = Multi-hop rumor`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "0"))
	int32 HearsayHopCount = 0;

	/** Deterministic persona-bias distortion tag applied during zero-token gossip relay (e.g. `ExaggeratedByDrunkard`, `HostileAggressorFlip`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FName RumorDistortionTag = NAME_None;

	/** Returns true when neither EventId nor SummaryText is populated. */
	bool IsEmptySlot() const;

	/** Returns true if bPermanentLocked is set or InitialImportance >= PermanentLockImportanceThreshold. */
	bool IsEffectivelyLocked(float PermanentLockImportanceThreshold = 90.0f) const;

	/** Builds a normalized episodic memory candidate from a physical sensory atom (enforcing empty SubjectKey on corpse-only discovery). */
	static FEGA_EpisodicMemorySlot MakeFromPhysicalAtom(
		FName InObserverNPCId,
		const FString& InEventId,
		const FEGA_PhysicalEventAtom& Atom,
		float InInitialImportance,
		const FString& InSummaryText = FString(),
		float PermanentLockImportanceThreshold = 90.0f);
};

/**
 * Staging row for SQLite table `NPC_Pending_Inbox` storing conflicting or complementary rumors for lazy consolidation (Master TDD v3.0 §6.2 & §6.4).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_PendingInboxEntry
{
	GENERATED_BODY()

	/** Auto-increment SQLite primary key (`Inbox_ID`, 0 before insertion). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	int64 InboxRowId = 0;

	/** NPC receiving the conflicting or complementary rumor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FName ReceiverNPCId = NAME_None;

	/** NPC who uttered the rumor during a background encounter. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FName SenderNPCId = NAME_None;

	/** Canonical event identifier matching or overlapping an existing episodic memory. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FString EventId;

	/** Claimed culprit/subject identifier inside the incoming rumor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FName SubjectKey = NAME_None;

	/** Incoming statement text staged for background hippocampus arbitration. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FString RumorSummary;

	/** Perceived importance of the incoming rumor in [0.0, 100.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float PerceivedImportance = 0.0f;

	/** Epistemic provenance of the staged rumor (defaults to SecondHandGossip = 0.50). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	EEGA_EpistemicSourceType SourceType = EEGA_EpistemicSourceType::SecondHandGossip;

	/** Symbolic action verb tag carried by the rumor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (Categories = "EGA.Verb"))
	FGameplayTag VerbTag;

	/** Geographic region/location tag carried by the rumor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (Categories = "EGA.Location"))
	FGameplayTag LocationTag;

	/** Observable appearance/disguise tags carried by the rumor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (Categories = "EGA.Appearance"))
	FGameplayTagContainer SubjectAppearanceTags;

	/** True when staged specifically due to conflicting SubjectKey/SummaryText against an existing episodic slot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	bool bConflictsWithExistingMemory = false;

	/** Game calendar day index when the rumor arrived in the inbox. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	int32 ReceivedDay = 0;

	/** Converts this staged inbox entry into a candidate episodic slot for lazy consolidation. */
	FEGA_EpisodicMemorySlot ToCandidateMemorySlot() const;
};

/**
 * Regional emergent nickname/reputation row for SQLite table `Region_Epithets` bound to appearance/subject signatures (Master TDD v3.0 §6.2 & §9.3).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_RegionEpithetRow
{
	GENERATED_BODY()

	/** Geographic region tag scoping where this epithet circulates (e.g. EGA.Location.Tavern). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (Categories = "EGA.Location"))
	FGameplayTag RegionTag;

	/** Subject or disguise-signature key to whom the regional epithet applies. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FName SubjectKey = NAME_None;

	/** Concise rumored nickname and social reputation title (<= 30 chars recommended). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FString EpithetTitle;

	/** Aggregate regional reputation score (negative = notorious, positive = celebrated). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	float ReputationScore = 0.0f;

	/** Observable appearance signature tags tied to this regional rumor (enables disguise isolation). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (Categories = "EGA.Appearance"))
	FGameplayTagContainer AssociatedAppearanceTags;

	/** Game calendar day index when this epithet was last updated. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	int32 UpdatedDay = 0;
};

/**
 * Binary SQLite database snapshot bound to `USaveGame` slots to prevent timeline save-scum memory pollution (Master TDD v3.0 §0 Rule #8 & §6.5).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_SaveGameMemoryBlob
{
	GENERATED_BODY()

	static constexpr int32 MinSupportedSchemaVersion = 1;
	static constexpr int32 CurrentSchemaVersion = 2;

	/** SQLite schema version recorded when the snapshot was exported. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	int32 SchemaVersion = CurrentSchemaVersion;

	/** CRC32 integrity checksum computed over `DatabaseBytes` via `FCrc::MemCrc32`. */
	UPROPERTY(EditAnywhere, SaveGame, Category = "EGA|SaveGame")
	uint32 ChecksumCrc32 = 0;

	/** UTC timestamp when the SQLite checkpoint snapshot was captured. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	FDateTime CapturedUtc;

	/** Raw checkpointed SQLite database file bytes (`Session_Working_Memory.db` after WAL truncate checkpoint). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	TArray<uint8> DatabaseBytes;

	/** Computes and returns CRC32 over `DatabaseBytes` (returns 0 when empty). */
	uint32 ComputeCrc32() const;

	/** Updates SchemaVersion, CapturedUtc, and ChecksumCrc32 in-place from current `DatabaseBytes` and returns ChecksumCrc32. */
	uint32 SealSnapshot(int32 InSchemaVersion = CurrentSchemaVersion);

	/** Returns true if `SchemaVersion > 0`, `DatabaseBytes` is non-empty, and `ChecksumCrc32 == ComputeCrc32()`. */
	bool IsValidSnapshot() const;
};

/**
 * Deterministic zero-LLM transfer decision emitted by `FEGA_MemoryRetentionSolver::EvaluateZeroComputeGossip` (Master TDD v3.0 §6.4).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_GossipTransferDecision
{
	GENERATED_BODY()

	/** True when this sender memory triggers either a direct receiver slot write or a conflict inbox insert. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Gossip")
	bool bShouldTransfer = false;

	/** True when routed to `NPC_Pending_Inbox` instead of overwriting/inserting directly into `NPC_Episodic_Memory`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Gossip")
	bool bRouteToPendingInbox = false;

	/** True when the receiver's `NPC_Cognitive_Profile.bNeedsConsolidation` dirty flag must be set to true. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Gossip")
	bool bMarkNeedsConsolidation = false;

	/** Target slot index [0..7] on the receiver when `bShouldTransfer && !bRouteToPendingInbox` (`INDEX_NONE` otherwise). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Gossip")
	int32 DirectTargetSlotIndex = INDEX_NONE;

	/** Attenuated `SecondHandGossip` episodic slot payload ready for SQLite upsert when `!bRouteToPendingInbox`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Gossip")
	FEGA_EpisodicMemorySlot DirectSlotPayload;

	/** Conflict staging payload ready for `NPC_Pending_Inbox` insertion when `bRouteToPendingInbox` is true. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Gossip")
	FEGA_PendingInboxEntry InboxPayload;
};

/**
 * Structured cross-day commitment category for SQLite table `NPC_Commitments` (EGA V2 M3).
 */
UENUM(BlueprintType)
enum class EEGA_CommitmentKind : uint8
{
	DeliverItem		UMETA(DisplayName = "Deliver Item"),
	CraftOrder		UMETA(DisplayName = "Craft Order"),
	MeetAtLocation	UMETA(DisplayName = "Meet At Location"),
	RepayDebt		UMETA(DisplayName = "Repay Debt"),
	Escort			UMETA(DisplayName = "Escort")
};

/**
 * Lifecycle state of a structured commitment row in `NPC_Commitments` (EGA V2 M3).
 */
UENUM(BlueprintType)
enum class EEGA_CommitmentStatus : uint8
{
	Active			UMETA(DisplayName = "Active"),
	ReadyToClaim	UMETA(DisplayName = "Ready To Claim"),
	Fulfilled		UMETA(DisplayName = "Fulfilled"),
	Broken			UMETA(DisplayName = "Broken")
};

/**
 * Row model for SQLite table `NPC_Commitments`, projected to GWM map/compass & autonomous NPC schedules (EGA V2 M3).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_CommitmentRow
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	FString CommitmentId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	FName PromisorId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	FName PromiseeKey = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	EEGA_CommitmentKind Kind = EEGA_CommitmentKind::DeliverItem;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	FName ItemId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments", meta = (ClampMin = "1"))
	int32 Quantity = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments", meta = (ClampMin = "0"))
	int32 AgreedPrice = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments", meta = (Categories = "EGA.Location"))
	FGameplayTag LocationTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments", meta = (ClampMin = "1"))
	int32 DueDay = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments", meta = (ClampMin = "0.0", ClampMax = "24.0"))
	float DueHour = 12.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	EEGA_CommitmentStatus Status = EEGA_CommitmentStatus::Active;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	FString Notes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	int32 CreatedDay = 1;

	bool IsValidRow() const { return !CommitmentId.IsEmpty() && !PromisorId.IsNone() && !PromiseeKey.IsNone(); }
	bool IsOpenCommitment() const { return Status == EEGA_CommitmentStatus::Active || Status == EEGA_CommitmentStatus::ReadyToClaim; }
	bool IsOverdueAt(int32 CurrentDay, float CurrentHour) const
	{
		if (!IsOpenCommitment()) return false;
		if (CurrentDay > DueDay) return true;
		return CurrentDay == DueDay && CurrentHour > DueHour;
	}
};

/**
 * Unvalidated commitment proposal emitted by dialogue / LLM before C++ Sovereignty Gate arbitration (EGA V2 M3).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_CommitmentProposal
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	FName PromisorId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	FName PromiseeKey = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	EEGA_CommitmentKind Kind = EEGA_CommitmentKind::DeliverItem;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	FName ItemId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	int32 Quantity = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	int32 AgreedPrice = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments", meta = (Categories = "EGA.Location"))
	FGameplayTag LocationTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	int32 DueDay = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	float DueHour = 12.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Commitments")
	FString Notes;
};

/**
 * Lifecycle state of an IOU / tab debt in SQLite table `NPC_Debt_Ledger` (EGA V2 M3).
 */
UENUM(BlueprintType)
enum class EEGA_DebtStatus : uint8
{
	Open		UMETA(DisplayName = "Open"),
	Overdue		UMETA(DisplayName = "Overdue"),
	Paid		UMETA(DisplayName = "Paid"),
	Defaulted	UMETA(DisplayName = "Defaulted")
};

/**
 * Row model for SQLite table `NPC_Debt_Ledger` tracking tavern tabs, credit purchases, and unpaid fines (EGA V2 M3).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_DebtLedgerRow
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	FString DebtId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	FName DebtorId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	FName CreditorId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy", meta = (ClampMin = "1"))
	int32 AmountCoins = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	FString ItemReason;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	int32 CreatedDay = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	int32 DueDay = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	EEGA_DebtStatus Status = EEGA_DebtStatus::Open;

	bool IsValidRow() const { return !DebtId.IsEmpty() && !DebtorId.IsNone() && !CreditorId.IsNone() && AmountCoins > 0; }
	bool IsUnpaid() const { return Status == EEGA_DebtStatus::Open || Status == EEGA_DebtStatus::Overdue; }
};

/**
 * Registered-tag-safe SQLite TEXT round-trip serializer using UE5 native `ExportText`/`ImportText` (`FromExportString`),
 * guaranteeing unregistered strings never pollute `UGameplayTagsManager`.
 */
struct EMBODIEDGAMEAGENT_API FEGA_MemoryTagSerializer
{
	/** Serializes a single valid `FGameplayTag` to its canonical tag string (empty string if invalid). */
	static FString SerializeTag(const FGameplayTag& Tag);

	/** Restores a registered `FGameplayTag` from a stored SQLite string via `FGameplayTag::FromExportString` (returns EmptyTag if unregistered/empty). */
	static FGameplayTag DeserializeTag(const FString& StoredTagString);

	/** Serializes an `FGameplayTagContainer` to UE export text (empty string if container is empty). */
	static FString SerializeTagContainer(const FGameplayTagContainer& Container);

	/** Restores registered tags into an `FGameplayTagContainer` from UE export text or comma-delimited tag names. */
	static FGameplayTagContainer DeserializeTagContainer(const FString& StoredContainerString);
};
