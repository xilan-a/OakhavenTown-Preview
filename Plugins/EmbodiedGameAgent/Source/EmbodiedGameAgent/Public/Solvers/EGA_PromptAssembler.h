// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Data/EGA_SkillDataAsset.h"
#include "GameplayTagContainer.h"
#include "Solvers/EGA_InputSanitizer.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "EGA_PromptAssembler.generated.h"

class UEGA_CharacterCardDataAsset;
class UEGA_LorebookDataAsset;
struct FEGA_FeatureConfig;

/**
 * Single sanitized visible turn in the NPC's short-term sliding context window (Master TDD v3.0 §4.4 & §8.3).
 *
 * CONTEXT ISOLATION WALL: NEVER stores <think> reasoning traces or hidden inner Subtext so private
 * internal monologues never leak across turns or pollute future generation context!
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_DialogueTurnRecord
{
	GENERATED_BODY()

	/** Symbolic speaker identifier (e.g. Player SubjectKey or NPCId). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FName SpeakerId = NAME_None;

	/** Externally audible/visible spoken utterance ONLY (stripped of <think> and hidden Subtext). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString VisibleSpeech;

	/** Optional observable physical gesture or action tag performed alongside speech. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness", meta = (Categories = "EGA"))
	FGameplayTag GestureOrActionTag;

	/** Monotonic turn sequence index within the dialogue session. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	int32 TurnIndex = 0;

	/** Returns a copy whose VisibleSpeech is stripped of any accidental <think>...</think> or [Subtext:...] leaks. */
	FEGA_DialogueTurnRecord MakeSanitizedCopy() const;
};

/**
 * C++ deterministic @Depth 0 Author's Note / Director Imperative payload injected immediately before
 * assistant token generation to overcome Lost-in-the-Middle attention decay (Master TDD v3.0 §4.4, §7.1 & §8.2).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_DepthZeroImperative
{
	GENERATED_BODY()

	/** Upstream StateTree physical execution failure report (e.g. "Fetch_Ale: Cellar_Door_Locked"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString ActionFailureTagOrReason;

	/** System 0 anti-repeat escalation classification (RepeatWarning1 / RepeatIrritated2). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	EEGA_InputSanitizeVerdict RepeatState = EEGA_InputSanitizeVerdict::Normal;

	/** True when player's claim contradicted a high-weight FirstHandWitnessed / physical-evidence memory. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	bool bEpistemicLieDetected = false;

	/** Engine Sovereignty Gate rejection note (e.g. missing inventory item, price floor violation, quest item lock). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString SovereigntyRejectionNote;

	/** Optional custom C++ director imperative appended at @Depth 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString CustomImperativeText;

	/** Returns true when at least one @Depth 0 imperative condition is active. */
	bool HasAnyImperative() const;
};

/**
 * Full input context for 8-slot Prefix-Cached Actor Dialogue Prompt Assembly (Master TDD v3.0 §4.1 - §4.5).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_PromptAssemblyContext
{
	GENERATED_BODY()

	/** Four-layer dynamic character card asset defining NPC persona & baseline knowledge mask. */
	const UEGA_CharacterCardDataAsset* CharacterCard = nullptr;

	/** Deterministic regional blue-light & keyword green-light Lorebook asset. */
	const UEGA_LorebookDataAsset* Lorebook = nullptr;

	/** Dynamically mounted job / SmartObject skill assets (<=200-char SOP + 2..4 MCP tools each). */
	TArray<const UEGA_SkillDataAsset*> MountedSkills;

	/** Active persona evolution / physical state tags on this NPC (e.g. EGA.State.Bankrupt, EGA.State.Bereaved). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness", meta = (Categories = "EGA"))
	FGameplayTagContainer ActiveNPCStateTags;

	/** Active macro world situation broadcast tags (e.g. EGA.World.MartialLaw). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness", meta = (Categories = "EGA"))
	FGameplayTagContainer ActiveWorldTags;

	/** Current geographic location tag scoping Blue-Light Lorebook & Region Epithets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness", meta = (Categories = "EGA.Location"))
	FGameplayTag CurrentLocationTag;

	/** Authorized epistemic knowledge mask tags controlling anti-spoiler Lorebook access. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness", meta = (Categories = "EGA.Knowledge"))
	FGameplayTagContainer AuthorizedKnowledgeTags;

	/** Up to 8 SQLite episodic memory slots read for this NPC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	TArray<FEGA_EpisodicMemorySlot> EpisodicSlots;

	/** Multiplayer-isolated qualitative impression (<=80 chars) & Fear/Respect/Disgust scores for the speaking subject. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FEGA_NPCSubjectRelationRow SubjectRelation;

	/** Regional social epithet / disguise rumor bound to the speaking subject's appearance in CurrentLocationTag. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FEGA_RegionEpithetRow RegionEpithet;

	/** Compact symbolic time-of-day and weather description. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString TimeWeatherSnapshot;

	/** Recent symbolic physical event atoms observed in local surroundings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	TArray<FEGA_PhysicalEventAtom> RecentPerceptionAtoms;

	/** Observable appearance / disguise tags worn by the interlocutor right now. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness", meta = (Categories = "EGA.Appearance"))
	FGameplayTagContainer PlayerAppearanceTags;

	/** Forensic/symbolic description of physical evidence currently held up by the player (empty if none). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString HeldEvidenceDescription;

	/** Compact description of the NPC's current embodied posture & claimed SmartObject (e.g. "Sitting on Chair_Oak_01"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString CurrentPostureSummary;

	/** Compact UDSC-driven daily life rhythm phase & physiological need summary injected into Slot 6. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString DailyRhythmAndNeedsSummary;

	/** Deterministic Slot 6 list of nearby UE SmartObjects / interactables with live status & profession access tags. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	TArray<FString> NearbyAffordanceSummaries;

	/** Sliding short-term dialogue history (FIFO trimmed to MaxSlidingContextTurns, default 4). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	TArray<FEGA_DialogueTurnRecord> SlidingHistory;

	/** Sanitized, fictional-world sandwich-wrapped current player utterance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString SanitizedSandwichPlayerInput;

	/** Optional EGA v3 lossless ToolsetRegistry progressive disclosure manifest injected into Slot 4. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString ToolsetManifestSection;

	/** Optional authoritative SimGAS directed social graph summary injected into Slot 5. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString SocialGraphSummary;

	/** Optional EGA v3 ReAct multi-step tool execution scratchpad appended into Slot 8 for Step k+1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString ReActScratchpadSection;

	/** Immediate C++ @Depth 0 overrides positioned right before generation start. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FEGA_DepthZeroImperative DepthZero;

	/** Optional formatted summary of open cross-day commitments (injected into Slot 5 ONLY when non-empty). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString ActiveCommitmentsSummary;

	/** Optional formatted summary of open persistent multi-stage ActiveGoals (legacy shim; injected into Slot 5 ONLY when non-empty). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString ActiveGoalsSummary;

	/** Optional EGA v4 compact `[ActiveTasks]` summary (max ~350c, injected into Slot 6 across Player, Peer & Autonomous ReAct). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString ActiveTasksSummary;

	/** Optional System 0 busy/fatigued brush-off directive (injected into Slot 8 @Depth 0 ONLY when non-empty). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString BusyBrushOffDirective;

	/** Optional EGA v5 bounded `[ObservedWorld]` epistemic summary (combined with `PendingProposalsSummary` <= 280c; omitted when empty). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString ObservedWorldSummary;

	/** Optional EGA v5 bounded `[PendingProposals]` bilateral contract summary (combined with `ObservedWorldSummary` <= 280c; omitted when empty). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString PendingProposalsSummary;
};

/**
 * Input context for Hippocampus (`LoRA_Input_Memory`, Temp=0.1) lazy memory consolidation & sleep rumination (Master TDD v3.0 §6.4 & §9.2).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_MemoryConsolidationPromptContext
{
	GENERATED_BODY()

	/** Optional NPC character card providing core persona grounding. */
	const UEGA_CharacterCardDataAsset* CharacterCard = nullptr;

	/** Target NPC identifier undergoing background memory consolidation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FName NPCId = NAME_None;

	/** Target subject key whose qualitative impression & reflex scores are being refreshed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FName SubjectKey = NAME_None;

	/** Full set of existing 8 episodic memory slots (`0..7`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	TArray<FEGA_EpisodicMemorySlot> ExistingEpisodicSlots;

	/** Current <=80-char qualitative impression & Fear/Respect/Disgust scores for SubjectKey. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FEGA_NPCSubjectRelationRow CurrentSubjectRelation;

	/** Conflicting or complementary gossip staged in `NPC_Pending_Inbox`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	TArray<FEGA_PendingInboxEntry> PendingInboxEntries;

	/** Recently concluded visible dialogue turns (stripped of <think> and hidden Subtext). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	TArray<FEGA_DialogueTurnRecord> RecentDialogueTurns;

	/** True when invoked during overnight sleep rumination to incubate `TomorrowAutonomousGoalTag`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	bool bIsSleepRumination = false;

	/** Current authoritative calendar day index. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	int32 CurrentDayIndex = 1;
};

/**
 * Compact per-bystander descriptor inside an LOD 1 Director Batch prompt (Master TDD v3.0 §10.2).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_DirectorBystanderContext
{
	GENERATED_BODY()

	/** Optional character card asset for this bystander. */
	const UEGA_CharacterCardDataAsset* CharacterCard = nullptr;

	/** Bystander NPC identifier returned in `FEGA_DirectorBystanderReaction::NpcId`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FName NPCId = NAME_None;

	/** Compact fallback persona description when CharacterCard is omitted. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString ShortPersonaSummary;

	/** Optional bystander relation/attitude toward the focal actor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FEGA_NPCSubjectRelationRow SubjectRelation;
};

/**
 * Input context for single-call LOD 1 bystander batch reaction prompt assembly (Master TDD v3.0 §10.2).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_DirectorBatchPromptContext
{
	GENERATED_BODY()

	/** Surrounding LOD 1 bystander witnesses (<15m, typically 2..4 NPCs packed into 1 LLM call). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	TArray<FEGA_DirectorBystanderContext> Bystanders;

	/** Shared physical event atom witnessed by the surrounding bystanders. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FEGA_PhysicalEventAtom TriggeringEvent;

	/** Optional focal dialogue line or commotion summary overheard by bystanders. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString FocalDialogueSnippet;

	/** Symbolic time & weather context. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString TimeWeatherSnapshot;

	/** Geographic location tag where the commotion occurred. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness", meta = (Categories = "EGA.Location"))
	FGameplayTag CurrentLocationTag;
};

/**
 * Assembled prompt output strictly separating KV-cacheable static prefix (Slots 1–3) from per-turn dynamic suffix (Slots 4–8).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_AssembledPromptBundle
{
	GENERATED_BODY()

	/** Slots 1–3: Byte-identical across turns within a dialogue session to maximize Prefix KV-Cache hits. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString StaticCachePrefix;

	/** Slots 4–8: Dynamic skills, episodic memories, surroundings, sliding N-turn history, @Depth 0 & player speech. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString DynamicTurnSuffix;

	/** Complete system-role prompt payload mapped from StaticCachePrefix for chat-completion backends. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString FullSystemPrompt;

	/** Complete user-role turn payload mapped from DynamicTurnSuffix for chat-completion backends. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString FullUserPrompt;

	/** Mounted MCP tool signatures strictly hard-capped to `MaxActiveMCPTools` (<= 8). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	TArray<FEGA_MCPToolSignature> ActiveToolSignatures;

	/** True when Zero-Fake-Switch short-circuited prompt assembly (e.g. engine disabled or Tier0_PureStateTree). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	bool bBypassedByDisabledEngine = false;

	/** Number of static Blue-Light Lorebook entries injected into Slot 3. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	int32 StaticLoreEntryCount = 0;

	/** Number of dynamic Green-Light keyword Lorebook entries injected into Slot 4. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	int32 DynamicLoreEntryCount = 0;

	/** Number of sanitized sliding dialogue turns retained in Slot 7 (<= MaxSlidingContextTurns). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	int32 RetainedSlidingTurnCount = 0;
};

/**
 * Stateless, deterministic 8-Slot Prefix-Cached SillyTavern Harness Prompt Assembler (Master TDD v3.0 §4.3 - §4.5, §8.2 & §10.2).
 */
struct EMBODIEDGAMEAGENT_API FEGA_PromptAssembler
{
	/** Hard architectural upper limit on simultaneously active MCP tools per turn (Master TDD v3.0 §5.1). */
	static constexpr int32 HardMaxActiveMCPTools = 8;

	/** Assembles the 8-slot Actor dialogue prompt using `UEGA_DeveloperSettings::GetActiveConfig()`. */
	static FEGA_AssembledPromptBundle AssembleActorDialoguePrompt(const FEGA_PromptAssemblyContext& Context);

	/** Assembles the 8-slot Actor dialogue prompt honoring all Zero-Fake-Switch toggles in `Config` (embedding static enum & MCP subfield contracts in Slot 1). */
	static FEGA_AssembledPromptBundle AssembleActorDialoguePrompt(
		const FEGA_PromptAssemblyContext& Context,
		const FEGA_FeatureConfig& Config);

	/** Assembles the background Hippocampus consolidation prompt outputting `FEGA_MemoryConsolidationOutput` (`episodic_summary_60`, `episodic_importance`, impression & reflex scores) across inbox conflict, dialogue-departure, and sleep rumination modes. */
	static FEGA_AssembledPromptBundle AssembleMemoryConsolidationPrompt(const FEGA_MemoryConsolidationPromptContext& Context);

	/** Assembles the background Hippocampus consolidation prompt against an explicit `FEGA_FeatureConfig`. */
	static FEGA_AssembledPromptBundle AssembleMemoryConsolidationPrompt(
		const FEGA_MemoryConsolidationPromptContext& Context,
		const FEGA_FeatureConfig& Config);

	/** Assembles the LOD 1 single-call bystander batch reaction prompt outputting `FEGA_DirectorBatchOutput` schema. */
	static FEGA_AssembledPromptBundle AssembleDirectorBatchPrompt(const FEGA_DirectorBatchPromptContext& Context);

	/** Assembles the LOD 1 single-call bystander batch reaction prompt against an explicit `FEGA_FeatureConfig`. */
	static FEGA_AssembledPromptBundle AssembleDirectorBatchPrompt(
		const FEGA_DirectorBatchPromptContext& Context,
		const FEGA_FeatureConfig& Config);

	/** Strips `<think>...</think>` blocks (including unclosed `<think>`) and hidden `[Subtext:...]` markers for Context Isolation Wall safety. */
	static FString StripThinkAndHiddenTraces(const FString& RawText);

	/**
	 * Cleans NPC spoken output for bubble/TTS display: strips hidden reasoning/subtext/stage-direction markers
	 * (`*...*`, `[Action:...]`, `[动作:...]`), collapses newlines, and optionally trims extreme runaway essays
	 * at a natural sentence boundary when `MaxSoftChars > 0`.
	 */
	static FString SanitizeSpokenSpeech(const FString& RawSpeech, int32 MaxSoftChars = 0);

	/** Formats the localized epistemic provenance badge (`[亲眼目击 1.0]`, `[发现现场 0.85]`, `[道听途说 0.5]`, etc.). */
	static FString FormatEpistemicProvenanceBadge(EEGA_EpistemicSourceType SourceType);
};
