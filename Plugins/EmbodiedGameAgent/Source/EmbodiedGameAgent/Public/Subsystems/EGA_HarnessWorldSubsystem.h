// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "GameplayTagContainer.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Modules/EGA_LocalInferenceModules.h"
#include "Ports/EGA_CorePorts.h"
#include "SaveGame/EGA_MemorySaveGame.h"
#include "Solvers/EGA_InputSanitizer.h"
#include "Solvers/EGA_MemoryRetentionSolver.h"
#include "Solvers/EGA_PromptAssembler.h"
#include "Solvers/EGA_TelemetryLogger.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/WorldSubsystem.h"
#include "TimerManager.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_ToolsetTypes.h"
#include "UObject/ScriptInterface.h"
#include "EGA_HarnessWorldSubsystem.generated.h"

class AActor;
class UEGA_CharacterCardDataAsset;
class UEGA_LorebookDataAsset;
class UEGA_MemorySubsystem;
class UEGA_SkillDataAsset;

/**
 * Authoritative outcome of `UEGA_HarnessWorldSubsystem::SubmitPlayerDialogueTurn` (Master TDD v3.0 §4, §8 & §10).
 */
UENUM(BlueprintType)
enum class EEGA_HarnessTurnStatus : uint8
{
	Accepted					UMETA(DisplayName = "Accepted & Dispatched to Inference Pool"),
	FallbackStaticDialogue		UMETA(DisplayName = "Zero-LLM Static Dialogue Fallback (Engine Disabled / Tier 0)"),
	QuarantinedIgnored			UMETA(DisplayName = "Zero-LLM Per-Subject Quarantine (State_IgnorePlayer)"),
	RejectedSanitizerSpam		UMETA(DisplayName = "Zero-LLM System 0/1 Spam or Prompt-Injection Rejected"),
	RejectedNoAuthority			UMETA(DisplayName = "Blocked - Non-Authoritative Client (NM_Client)"),
	RejectedInvalidArguments	UMETA(DisplayName = "Rejected - Missing NPCId or Invalid Request"),
	SuspendedInCombat			UMETA(DisplayName = "Zero-LLM Suspended - NPC In Combat or Incapacitated"),
	FailedInferenceDispatch		UMETA(DisplayName = "Failed - Inference Pool Unavailable or Rejected")
};

/**
 * Queued physical action failure reported by downstream StateTree tasks (`ReportNPCActionFailure`)
 * to be drained into `@Depth 0` on the NPC's next cognitive turn (Master TDD v3.0 §4.4 & §7.1).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_PendingActionFailure
{
	GENERATED_BODY()

	/** Symbolic action or MCP tool name that failed (e.g. "Fetch_Ale"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString ActionName;

	/** Physical or sovereignty failure reason (e.g. "Cellar_Door_Locked"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString FailureReason;

	/** Authoritative world timestamp when the failure occurred. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	double ReportedWorldSeconds = 0.0;

	/** Optional multiplayer subject scope (`NAME_None` applies to the next speaking subject). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FName SubjectKey = NAME_None;

	/** Formats `ActionName: FailureReason` for `@Depth 0` prompt injection. */
	FString FormatDirectiveToken() const;
};

/**
 * Input descriptor for a server-authoritative player -> NPC dialogue turn orchestrated by `UEGA_HarnessWorldSubsystem`.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_DialogueTurnRequest
{
	GENERATED_BODY()

	/** Authoritative target NPC identifier (required). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FName NPCId = NAME_None;

	/** Multiplayer speaking player / subject key (auto-resolved from InitiatorActor or "Player_Default" if None). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FName SubjectKey = NAME_None;

	/** Raw untrusted player text utterance prior to System 0 sanitization. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString RawPlayerInput;

	/** Optional initiating player pawn/character actor (queried for IEGA_AppearancePort / IEGA_InventoryPort & static fallback). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	TObjectPtr<AActor> InitiatorActor = nullptr;

	/** Optional four-layer dynamic character card asset for the target NPC. */
	const UEGA_CharacterCardDataAsset* CharacterCard = nullptr;

	/** Optional permission-masked Lorebook asset for static Blue-Light & dynamic Green-Light lore injection. */
	const UEGA_LorebookDataAsset* Lorebook = nullptr;

	/** Optional dynamically mounted progressive-disclosure Skill assets (<=8 total MCP tools). */
	TArray<const UEGA_SkillDataAsset*> MountedSkills;

	/** Optional candidate Skill assets eligible for System 1 Slot 4 dynamic hot-mounting (<=8 total MCP tools). */
	TArray<const UEGA_SkillDataAsset*> CandidateDynamicSkills;

	/** Active persona evolution / physical state tags on this NPC (e.g. EGA.State.Bankrupt). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness", meta = (Categories = "EGA"))
	FGameplayTagContainer ActiveNPCStateTags;

	/** Active macro world situation tags (e.g. EGA.World.MartialLaw). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness", meta = (Categories = "EGA"))
	FGameplayTagContainer ActiveWorldTags;

	/** Current geographic location tag scoping Blue-Light Lorebook & Region Epithets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness", meta = (Categories = "EGA.Location"))
	FGameplayTag CurrentLocationTag;

	/** Explicit epistemic knowledge mask tags merged with CharacterCard->KnowledgePermissionTags. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness", meta = (Categories = "EGA.Knowledge"))
	FGameplayTagContainer AuthorizedKnowledgeTags;

	/** Observable appearance / disguise tags worn by the speaking player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness", meta = (Categories = "EGA.Appearance"))
	FGameplayTagContainer PlayerAppearanceTags;

	/** Recent symbolic physical event atoms observed in local surroundings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	TArray<FEGA_PhysicalEventAtom> RecentPerceptionAtoms;

	/** Optional forensic/symbolic description of held physical evidence (auto-queried from IEGA_InventoryPort if empty). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString HeldEvidenceDescription;

	/** Optional current embodied posture & claimed SmartObject summary injected into Slot 6. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString CurrentPostureSummary;

	/** Optional UDSC daily life phase & vital needs summary injected into Slot 6. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString DailyRhythmAndNeedsSummary;

	/** Optional nearby UE SmartObject affordance summaries injected into Slot 6 (`<= 8` closest objects). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	TArray<FString> NearbyAffordanceSummaries;

	/** Optional symbolic time/weather override (queries IEGA_TimeWeatherPort if empty). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString TimeWeatherSnapshotOverride;

	/** Optional additional C++ @Depth 0 imperatives merged with drained action failures & anti-repeat state. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FEGA_DepthZeroImperative AdditionalDepthZero;

	/** Cognitive LOD tier mapped onto the fair KV-slot scheduler priority ladder. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	EEGA_CognitiveLOD CognitiveLOD = EEGA_CognitiveLOD::LOD0_HeroFocus;

	/** Optional explicit world timestamp in seconds (< 0.0 reads authoritative World->GetTimeSeconds()). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	double ExplicitWorldTimeSeconds = -1.0;

	/** True when triggered proactively by NPC physical/StateTree outcome (skips player anti-spam counters). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	bool bIsProactiveSystemFollowup = false;

	/** Optional System 0 busy/fatigued brush-off directive injected into Slot 8 @Depth 0 when non-empty. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString BusyBrushOffDirective;

	/** Optional formatted summary of open cross-day commitments injected into Slot 5 when non-empty. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Harness")
	FString ActiveCommitmentsSummary;
};

/**
 * Detailed orchestration output returned synchronously by `UEGA_HarnessWorldSubsystem::SubmitPlayerDialogueTurn`.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_HarnessTurnResult
{
	GENERATED_BODY()

	/** Authoritative gate / dispatch verdict for this turn. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	EEGA_HarnessTurnStatus Status = EEGA_HarnessTurnStatus::RejectedInvalidArguments;

	/** Unique TurnId (matches `FEGA_InferencePoolRequest::RequestId` and `FEGA_TelemetryRecord::TurnId`). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	FGuid TurnId;

	/** Optional background request ID if `bNeedsConsolidation` triggered lazy Hippocampus consolidation. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	FGuid LazyConsolidationRequestId;

	/** System 0 sanitizer & repeat-escalation analysis for this utterance. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	FEGA_InputSanitizeResult SanitizeResult;

	/** Calibrated System 1 (`UEGA_System1LayaModule`) prompt-injection / jailbreak probability in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	float System1JailbreakScore = 0.0f;

	/** Fast intent or progressive skill tag classified by System 1 (`UEGA_System1LayaModule`). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness", meta = (Categories = "EGA,StateTreeEvent.EGA"))
	FGameplayTag System1FastIntentTag;

	/** Source label reported by System 1 for this turn ("ColabRemoteHttp", "LocalHeuristicRule", "Disabled", etc.). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	FString System1SourceLabel;

	/** Speculative Pre-TTFT facial emotion predicted by System 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	EEGA_FaceEmotion System1ReflexEmotion = EEGA_FaceEmotion::Neutral;

	/** Speculative Pre-TTFT upper-body gesture predicted by System 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	EEGA_GestureIntent System1ReflexGesture = EEGA_GestureIntent::None;

	/** Perceived player hostility / offense score predicted by System 1 in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	float System1OffenseScore = 0.0f;

	/** System 1 evaluation latency in milliseconds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	float System1LatencyMs = 0.0f;

	/** Skill tag hot-mounted into Slot 4 for this turn when matched by System 1 (empty if none mounted). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness", meta = (Categories = "EGA.Skill"))
	FGameplayTag System1MountedSkillTag;

	/** Downstream StateTree event tag emitted on 0-LLM quarantine (e.g. StateTreeEvent.EGA.System.IgnorePlayer). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness", meta = (Categories = "StateTreeEvent.EGA"))
	FGameplayTag TriggeredStateTreeEventTag;

	/** Local 0-LLM fallback NPC bark populated when spam-rejected or repeat-quarantined. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	FString LocalFallbackBark;

	/** Exact 8-slot prefix-cached prompt bundle assembled for this turn (empty if short-circuited before LLM). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	FEGA_AssembledPromptBundle AssembledPrompt;

	/** True when `IEGA_QuestGuardPort::TriggerFallbackStaticDialogue` executed under Zero-Fake-Switch fallback. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	bool bStaticFallbackTriggered = false;

	/** True when a synchronous mock/in-memory backend completed streaming before `SubmitPlayerDialogueTurn` returned. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	bool bCompletedSynchronously = false;

	/** Populated immediately when `bCompletedSynchronously` is true. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	FEGA_ActorStreamOutput CompletedActorOutput;

	/** Quarantined `<think>` trace stripped during completion when `bCompletedSynchronously` is true. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Harness")
	FString ExtractedThinkTrace;
};

/**
 * Latest per-NPC System 1 diagnostic telemetry snapshot exposed for Brain X-Ray HUD inspection.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_System1LiveDiagnosticSnapshot
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	FName NPCId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	FGuid TurnId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	FString System1SourceLabel;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	float LatencyMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	float JailbreakScore = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	EEGA_FaceEmotion ReflexEmotion = EEGA_FaceEmotion::Neutral;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	EEGA_GestureIntent ReflexGesture = EEGA_GestureIntent::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|System1", meta = (Categories = "EGA,StateTreeEvent.EGA"))
	FGameplayTag SkillIntentTag;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|System1", meta = (Categories = "EGA.Skill"))
	FGameplayTag MountedSkillTag;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	float OffenseScore = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	bool bIsSafe = true;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	bool bTriggeredPreTTFTEmbodiment = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	bool bInjectedOffenseBias = false;
};

/** Fired on GameThread as soon as System 1 completes evaluation for an async turn (before System 2 TTFT). */
DECLARE_DELEGATE_TwoParams(
	FOnEGASystem1TurnEvaluated,
	const FEGA_System1EvaluationResult& /*EvaluationResult*/,
	const UEGA_SkillDataAsset* /*HotMountedDynamicSkill*/);

/** Fired on GameThread once System 1 finishes and the turn is either dispatched to System 2 or rejected/quarantined. */
DECLARE_DELEGATE_TwoParams(
	FOnEGAAsyncTurnDispatched,
	EEGA_HarnessTurnStatus /*FinalStatus*/,
	const FEGA_HarnessTurnResult& /*TurnResult*/);

/** Callback bundle accepted by `UEGA_HarnessWorldSubsystem::BeginAsyncPlayerDialogueTurn`. */
struct EMBODIEDGAMEAGENT_API FEGA_AsyncDialogueTurnCallbacks
{
	FOnEGASystem1TurnEvaluated OnSystem1Evaluated;
	FOnEGAAsyncTurnDispatched OnTurnDispatched;
	FEGA_InferencePoolCallbacks StreamCallbacks;
};

/** Broadcast on GameThread whenever a per-NPC `FEGA_System1LiveDiagnosticSnapshot` updates. */
DECLARE_MULTICAST_DELEGATE_OneParam(
	FEGA_OnHarnessSystem1DiagnosticUpdated,
	const FEGA_System1LiveDiagnosticSnapshot& /*Snapshot*/);

/**
 * Server-authoritative spatial & dialogue focus state tracked per NPC for 5-level Cognitive LOD scheduling
 * and LOD 2 proximity zero-compute gossip scanning (Master TDD v3.0 §6.4 & §10.2).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_NPCSpatialState
{
	GENERATED_BODY()

	/** Canonical NPC identifier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|LOD")
	FName NPCId = NAME_None;

	/** Authoritative 3D world position in centimeters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|LOD")
	FVector WorldLocation = FVector::ZeroVector;

	/** True when this NPC is actively engaged in focal dialogue with a player (promotes immediately to LOD0_HeroFocus). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|LOD")
	bool bInActiveDialogue = false;

	/** Most recently evaluated 5-level Cognitive LOD tier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|LOD")
	EEGA_CognitiveLOD AssignedLOD = EEGA_CognitiveLOD::LOD2_SymbolicBackground;

	/** Optional geographic location tag associated with this NPC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|LOD", meta = (Categories = "EGA.Location"))
	FGameplayTag CurrentLocationTag;

	/** Optional `EGA.AnimStyle.Archetype.*` tag enabling persona-biased proximity gossip (invalid = standard unbiased gossip). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|LOD", meta = (Categories = "EGA.AnimStyle.Archetype"))
	FGameplayTag ArchetypeStyleTag;

	/** Optional short persona summary fallback used when assembling LOD 1 Director Batch prompts without a CharacterCard. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|LOD")
	FString ShortPersonaSummary;

	/** Optional non-owning weak reference to Character Card asset for richer LOD 1 / consolidation persona grounding (GC-safe). */
	TWeakObjectPtr<const UEGA_CharacterCardDataAsset> CharacterCard;

	/** Last authoritative world timestamp in seconds when non-focal LOD logic evaluated this NPC (`< 0.0` = never evaluated). */
	double LastLODEvalWorldSeconds = -1.0;
};

/** Per-batch completion callback invoked on GameThread when an LOD 1 Director Bystander Batch completes. */
DECLARE_DELEGATE_TwoParams(
	FOnEGADirectorBatchCompleted,
	bool /*bSuccess*/,
	const FEGA_DirectorBatchOutput& /*BatchOutput*/);

/** Per-NPC completion callback invoked on GameThread when explicit/lazy Hippocampus memory consolidation finishes (bSuccess is true when inference decoded and ApplyLazyConsolidation committed cleanly without sovereignty block). */
DECLARE_DELEGATE_ThreeParams(
	FOnEGAConsolidationCompleted,
	bool /*bSuccess*/,
	const FEGA_MemoryConsolidationOutput& /*ConsolidationOutput*/,
	const FEGA_ConsolidationApplyResult& /*ApplyResult*/);

/** Broadcast when Harness triggers an immediate downstream StateTree event (e.g. `StateTreeEvent.EGA.System.IgnorePlayer`). */
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FEGA_OnHarnessStateTreeEvent,
	FName /*NPCId*/,
	FName /*SubjectKey*/,
	FGameplayTag /*StateTreeEventTag*/);

/** Broadcast on GameThread when an orchestrated Actor dialogue turn finishes streaming and updates sliding context + telemetry. */
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FEGA_OnHarnessDialogueTurnCompleted,
	FName /*NPCId*/,
	FName /*SubjectKey*/,
	const FEGA_InferenceCompletionResult& /*CompletionResult*/);

/** Broadcast on GameThread when an LOD 1 Director Bystander Batch finishes. */
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FEGA_OnHarnessDirectorBatchCompleted,
	FGuid /*RequestId*/,
	bool /*bSuccess*/,
	const FEGA_DirectorBatchOutput& /*BatchOutput*/);

/** Broadcast on GameThread when lazy or overnight sleep memory consolidation finishes for an NPC. */
DECLARE_MULTICAST_DELEGATE_FiveParams(
	FEGA_OnHarnessMemoryConsolidationCompleted,
	FName /*NPCId*/,
	FName /*SubjectKey*/,
	bool /*bSuccess*/,
	const FEGA_MemoryConsolidationOutput& /*ConsolidationOutput*/,
	const FEGA_ConsolidationApplyResult& /*ApplyResult*/);

/**
 * Broadcast on GameThread when a multi-turn NPC-to-NPC dialogue session concludes with an actionable
 * world follow-up (`start_brawl`, `call_guard`, `trade_exchange`, `attempt_petty_theft`, `spread_rumor`,
 * `announce_promo`, `go_tavern`, `invite_follow`, `storm_off`).
 */
DECLARE_MULTICAST_DELEGATE_FiveParams(
	FEGA_OnPeerDialogueFollowUpAction,
	FName /*SpeakerNPCId*/,
	FName /*ListenerNPCId*/,
	const FString& /*FollowUpAction*/,
	const FString& /*TargetId*/,
	const FString& /*Topic*/);

/**
 * Broadcast on GameThread whenever an interactive multi-step ReAct loop executes an intermediate tool step
 * so non-blocking dialogue UI can display a subtle thinking/verifying cue until `final.speech` arrives.
 */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FEGA_OnReActStepProgress,
	FName /*NPCId*/,
	FGuid /*ConversationId*/,
	int32 /*StepIndex*/,
	const FString& /*StatusLabel*/);

/**
 * Decoupled hook fired when `ClaimAndUseSmartObject` executes action `"buy"` on a SmartObject prop,
 * allowing host bridges / town actors to debit buyer NI gold, credit proprietor, decrement stock, and grant real items.
 */
DECLARE_MULTICAST_DELEGATE_FiveParams(
	FOnEGASmartObjectBuyRequestedNative,
	AActor* /*BuyerActor*/,
	AActor* /*TargetSmartObjectActor*/,
	int32 /*RequestedQuantity*/,
	bool& /*bOutHandled*/,
	FString& /*OutResultSummary*/);

/**
 * Decoupled hook fired when an NPC proactively reports back to a nearby player (e.g. completing/failing an ActiveGoal errand)
 * so host UI (`CB_EGAPlayerSessionComponent`) can open/update the non-blocking dialogue panel cleanly.
 */
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FOnEGANPCProactiveReportToPlayerNative,
	AActor* /*SpeakerActor*/,
	AActor* /*PlayerActor*/,
	const FString& /*SpeechText*/);

/**
 * EGA v4 RC-5: Fired between ReAct steps after any Write/Execute tool succeeds so host bridges can refresh
 * live Slot 6 self vitals/wallet/inventory/equipment lines without stale step-1 snapshots.
 */
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FOnEGALiveSlot6RefreshRequestedNative,
	AActor* /*NPCActor*/,
	AActor* /*InterlocutorActor*/,
	TArray<FString>& /*InOutAffordanceAndStateSummaries*/);

/**
 * EGA v4 RC-1: Fired when an NPC immediately releases its conversation lock (`b_end_conversation=true` or
 * outbound Task commit with `b_end_conversation_now=true`) so host UI unlocks movement while holding the last bubble (~4s).
 */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FOnEGAConversationReleaseRequestedNative,
	AActor* /*SpeakerActor*/,
	AActor* /*InterlocutorActor*/,
	const FString& /*FinalSpeechText*/,
	float /*BubbleHoldSeconds*/);

/** EGA v4.1: Fired when runtime quick-reply options (`Shift+1/2/3`) are injected into an active dialogue session. */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FOnEGADialogueOptionsInjectedNative,
	AActor* /*SpeakerActor*/,
	AActor* /*TargetPlayer*/,
	const TArray<FString>& /*Options*/,
	const FString& /*PromptHint*/);

/** EGA v4.1.2: Fired when structured quick-reply options (carrying OptionId + Label) are injected into an active dialogue session. */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FOnEGAStructuredDialogueOptionsInjectedNative,
	AActor* /*SpeakerActor*/,
	AActor* /*TargetPlayer*/,
	const TArray<FEGA_QuickReplyOption>& /*StructuredOptions*/,
	const FString& /*PromptHint*/);

/** EGA v4.1: Fired when an active dialogue switches between non-blocking/blocking mode or paused/resumed state. */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FOnEGADialogueModeChangedNative,
	AActor* /*SpeakerActor*/,
	AActor* /*TargetPlayer*/,
	bool /*bBlockingMode*/,
	bool /*bPaused*/);

/** EGA v4.1: Fired when a Guard force-starts an authoritative blocking interrogation session (`ForceInterrupt`). */
DECLARE_MULTICAST_DELEGATE_FiveParams(
	FOnEGAForcedInterrogationStartedNative,
	AActor* /*GuardActor*/,
	AActor* /*TargetActor*/,
	const FString& /*OpeningLine*/,
	const TArray<FString>& /*Options*/,
	bool /*bBlockingMode*/);

/**
 * EGA v4.1: Authoritative conversation runtime state snapshot returned by `UEGA_HarnessWorldSubsystem::QueryConversationStateForActor`.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ConversationStateSnapshot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Dialogue")
	bool bInDialogue = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Dialogue")
	bool bIsPeerDialogue = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Dialogue")
	FGuid ActiveSessionId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Dialogue")
	FName InterlocutorId = NAME_None;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> InterlocutorActor;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Dialogue")
	bool bBlockingMode = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Dialogue")
	bool bPaused = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Dialogue")
	TArray<FString> InjectedOptions;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Dialogue")
	int32 TurnCount = 0;
};

/**
 * Worldview-agnostic spatial & semantic affordance search query (EGA v3 Pillar 3).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_AffordanceSearchQuery
{
	GENERATED_BODY()

	/** Optional need/goal tag matched against `UEGA_SmartObjectAffordanceComponent::SatisfiesNeedTags`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Affordance", meta = (Categories = "Sim.Stat,EGA.Goal"))
	FGameplayTag GoalTag;

	/** Optional substring keyword matched against ObjectId, DisplayName, SupportedActions, or SemanticVerbs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Affordance")
	FString KeywordFilter;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Affordance")
	FVector OriginLocation = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Affordance", meta = (ClampMin = "100.0"))
	float MaxDistanceCm = 6000.0f;

	/** When true, only returns SmartObjects with zero awake nearby witnesses (`NearbyAwakeWitnessCount == 0`) and free occupancy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Affordance")
	bool bOnlyUnattended = false;

	/** When false, filters out `PrivateOwned` / `MerchantStock` belonging to someone other than `QueryingEntityId`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Affordance")
	bool bIncludeOwned = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Affordance")
	FName QueryingEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Affordance", meta = (ClampMin = "1", ClampMax = "32"))
	int32 MaxResults = 8;

	/** EGA v5 Seam 1: Enforces 3-tier sensory fog-of-war (auto-bypassed ONLY when `QueryingEntityId.IsNone()`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Affordance")
	bool bEnforceEpistemicFogOfWar = true;
};

/**
 * Single ranked SmartObject candidate returned by `UEGA_HarnessWorldSubsystem::SearchWorldAffordances`.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_AffordanceSearchCandidate
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	FName ObjectId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	float DistanceCm = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	EEGA_OwnershipNorm OwnershipNorm = EEGA_OwnershipNorm::PublicFree;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	FName OwnerEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	int32 TrackedStock = -1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	int32 NearbyAwakeWitnessCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	bool bIsCurrentlyOccupied = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	TArray<FName> SupportedActions;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	FString SemanticSummary;

	/** EGA v5: True when the querying actor currently has direct sensory sight (same room or <=1500cm LOS). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	bool bWithinSensorySight = true;

	/** EGA v5: Subjective ledger summary or `"unknown_until_visited_or_asked"` when out of sight. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	FString ObservedStateSummary;

	/** EGA v5: SimTime hours when this fact was last directly seen or heard (`< 0.0` if never observed). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	double LastObservedSimHours = -1.0;

	/** EGA v5: Source entity ID (`QueryingEntityId` for direct sight, speaker ID for rumor, `NAME_None` if unknown). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	FName ObservationSourceEntityId = NAME_None;

	/** EGA v5: Confidence in `[0..1]` (`1.0` direct sight, `0.15..0.90` rumor, `0.0` unknown). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Affordance")
	float ObservationConfidence01 = 0.0f;
};

/** Native delegate fired whenever an authoritative C++ `FEGA_WorldActionReceipt` is emitted. */
DECLARE_MULTICAST_DELEGATE_OneParam(
	FOnEGAWorldActionReceiptEmittedNative,
	const FEGA_WorldActionReceipt& /*Receipt*/);

/** Native delegate fired whenever a bilateral `FEGA_BilateralProposal` is created or updated. */
DECLARE_MULTICAST_DELEGATE_TwoParams(
	FOnEGACommitmentProposalUpdatedNative,
	const FEGA_BilateralProposal& /*Proposal*/,
	const FGuid& /*GrantedAuthId*/);

/**
 * Queued bottom-up motivation ignition packet prioritized in the budgeted LOD autonomous attention queue.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_MotivationIgnitionEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	FName NPCId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	FName TriggerCategory = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	FString TriggerDetail;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Urgency01 = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Autonomy")
	double EnqueuedWorldSeconds = 0.0;
};

/**
 * Single recorded tool execution trace entry from a multi-step ReAct loop (Interactive or Autonomous).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ReActTraceEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|ReAct")
	int32 StepIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|ReAct")
	FString Thought;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|ReAct")
	FString ToolName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|ReAct")
	FString ArgsJson;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|ReAct")
	FEGA_ToolExecutionOutcome Outcome;
};

/**
 * Server-authoritative WorldSubsystem orchestrating System 0 anti-abuse gates, SQLite memory & lazy consolidation hooks,
 * 8-slot SillyTavern prompt assembly, per-NPC sliding context isolation, `@Depth 0` StateTree action-failure feedback,
 * and `.jsonl` telemetry recording (Master TDD v3.0 §4.1 - §4.5, §8.1 - §8.3 & §11.1).
 */
UCLASS()
class EMBODIEDGAMEAGENT_API UEGA_HarnessWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UEGA_HarnessWorldSubsystem();
	virtual ~UEGA_HarnessWorldSubsystem() override;

	/** Resolves `UEGA_HarnessWorldSubsystem` from any `UWorld` or world-context `UObject`. */
	static UEGA_HarnessWorldSubsystem* Get(const UObject* WorldContextObject);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// --------------------------------------------------------------------------------------------
	// Multiplayer Authority Gate (AGENTS.md)
	// --------------------------------------------------------------------------------------------

	/** Returns false on `NM_Client` (or when overridden for authority unit tests); blocks unauthorized client mutations. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Harness")
	bool HasHarnessAuthority() const;

	/** Optional authority override for deterministic headless unit tests verifying `NM_Client` rejection. */
	void SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride);

	/** Optional deterministic world-clock override in seconds (unset uses `World->GetTimeSeconds()`). */
	void SetMockWorldTimeSeconds(TOptional<double> InMockWorldSeconds);

	/** Resolves current authoritative world seconds (explicit request > mock override > `World->GetTimeSeconds()`). */
	double ResolveWorldTimeSeconds(double ExplicitRequestTimeSeconds = -1.0) const;

	// --------------------------------------------------------------------------------------------
	// Hexagonal Ports & Explicit Subsystem Wiring (Zero Sibling Plugin Dependencies)
	// --------------------------------------------------------------------------------------------

	/** Registers `IEGA_QuestGuardPort` used for Zero-Fake-Switch static dialogue fallback & quest item protection. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void SetQuestGuardPort(TScriptInterface<IEGA_QuestGuardPort> InQuestGuardPort);

	/** Clears any registered `IEGA_QuestGuardPort`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void ClearQuestGuardPort();

	/** Registers `IEGA_TimeWeatherPort` used to populate Slot 6 symbolic time/weather snapshots. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void SetTimeWeatherPort(TScriptInterface<IEGA_TimeWeatherPort> InTimeWeatherPort);

	/** Clears any registered `IEGA_TimeWeatherPort`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void ClearTimeWeatherPort();

	/** Registers `IEGA_DialoguePresentationPort` used to render non-blocking floating bars & modal upgrades. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void SetDialoguePresentationPort(TScriptInterface<IEGA_DialoguePresentationPort> InPort);

	/** Returns the currently registered `IEGA_DialoguePresentationPort` (if any). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Harness")
	TScriptInterface<IEGA_DialoguePresentationPort> GetDialoguePresentationPort() const { return DialoguePresentationPort; }

	/** Registers `IEGA_WorldEconomyPort` used to query/mutate real stock counts and actor coin balances. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void SetWorldEconomyPort(TScriptInterface<IEGA_WorldEconomyPort> InPort);

	/** Returns the currently registered `IEGA_WorldEconomyPort` (if any). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Harness")
	TScriptInterface<IEGA_WorldEconomyPort> GetWorldEconomyPort() const { return WorldEconomyPort; }

	/** Registers `IEGA_CombatEscalationPort` used for combat escalation and 0-token LLM suspension during combat. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void SetCombatEscalationPort(TScriptInterface<IEGA_CombatEscalationPort> InPort);

	/** Returns the currently registered `IEGA_CombatEscalationPort` (if any). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Harness")
	TScriptInterface<IEGA_CombatEscalationPort> GetCombatEscalationPort() const { return CombatEscalationPort; }

	/** Returns true when `NPCId` / `OptionalNPCActor` is in active combat or incapacitated (`0` LLM tokens allowed). */
	bool IsNPCCombatLLMSuspended(
		FName NPCId,
		const AActor* OptionalNPCActor = nullptr,
		const class UEGA_AgentComponent* OptionalAgentComp = nullptr) const;

	/** Resolves the active `UEGA_MemorySubsystem` (test override or GameInstance) for agent-side queries. */
	UEGA_MemorySubsystem* GetActiveMemorySubsystem() const { return ResolveMemorySubsystem(); }

	/** Resolves the active `UEGA_InferencePoolSubsystem` (test override or GameInstance) for request cancellation. */
	UEGA_InferencePoolSubsystem* GetActiveInferencePoolSubsystem() const { return ResolveInferencePoolSubsystem(); }

	/** When true, senders with a valid `ArchetypeStyleTag` use persona-biased proximity gossip distortion. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedGameAgent|Harness")
	bool bUsePersonaBiasedGossip = true;

	/** Injects explicit GameInstance-scoped Memory & InferencePool subsystems (useful for transient headless test worlds). */
	void SetSubsystemOverrides(UEGA_MemorySubsystem* InMemorySubsystem, UEGA_InferencePoolSubsystem* InInferencePoolSubsystem);

	/** Clears explicit subsystem overrides so `GetWorld()->GetGameInstance()` resolution is used. */
	void ClearSubsystemOverrides();

	/** Returns the active System 1 Laya fast intent & prompt-injection gate module (`System1LayaModuleOverride` if valid, else `System1LayaModule`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Harness")
	UEGA_System1LayaModule* GetSystem1LayaModule() const;

	/** Injects an optional custom/calibrated `UEGA_System1LayaModule` instance (pass `nullptr` to revert to the built-in module). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void SetSystem1LayaModuleOverride(UEGA_System1LayaModule* InSystem1Module);

	/** Clears any custom `UEGA_System1LayaModule` override, reverting to the built-in module created in `Initialize()`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void ClearSystem1LayaModuleOverride();

	/** Registers a candidate `UEGA_SkillDataAsset` eligible for System 1 Slot 4 dynamic hot-mounting (server-authoritative). */
	void RegisterDynamicSkillCandidate(const UEGA_SkillDataAsset* SkillAsset);

	/** Blueprint-callable wrapper registering a candidate dynamic skill asset (server-authoritative). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void RegisterDynamicSkillAsset(UEGA_SkillDataAsset* SkillAsset);

	/** Unregisters a candidate dynamic skill asset from the world registry (server-authoritative). */
	void UnregisterDynamicSkillCandidate(const UEGA_SkillDataAsset* SkillAsset);

	/** Clears all world-registered candidate dynamic skill assets (server-authoritative). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void ClearDynamicSkillCandidates();

	/** Returns the latest System 1 live diagnostic snapshot recorded for `NPCId` (false when no turn evaluated yet). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Harness")
	bool GetLastSystem1DiagnosticsForNPC(FName NPCId, FEGA_System1LiveDiagnosticSnapshot& OutSnapshot) const;

	/**
	 * Returns true when System 1 is allowed to emit Pre-TTFT speculative embodiment to hide real async HTTP TTFT latency.
	 * Intentionally returns false for synchronous `CustomLLMBackend` / `HasMockInferenceDispatch()` test/sim backends.
	 */
	bool ShouldTriggerSpeculativePreTTFTEmbodiment(
		const FEGA_FeatureConfig& Config,
		const FEGA_System1EvaluationResult& S1Eval) const;

	// --------------------------------------------------------------------------------------------
	// Per-NPC Runtime Context State, @Depth 0 Failure Feedback & Telemetry Quality Labeling
	// --------------------------------------------------------------------------------------------

	/**
	 * Queues a physical/StateTree execution failure for `NPCId` so the next `SubmitPlayerDialogueTurn` drains it into
	 * Slot 8 (`@Depth 0 ActionFailure`) and forces the NPC to improvise an in-character explanation!
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void ReportNPCActionFailure(FName NPCId, FString ActionName, FString FailureReason);

	/** Returns the number of undrained `@Depth 0` action failures currently queued for `NPCId`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Harness")
	int32 GetPendingActionFailureCount(FName NPCId) const;

	/** Returns a copy of `NPCId`'s sanitized sliding dialogue history (`<= MaxSlidingContextTurns`, zero `<think>`/`Subtext`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	TArray<FEGA_DialogueTurnRecord> GetSlidingHistoryForNPC(FName NPCId) const;

	/** Returns a copy of `NPCId`'s sliding dialogue history isolated strictly to `SubjectKey` (`P0-1` anti-leak). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	TArray<FEGA_DialogueTurnRecord> GetSlidingHistoryForNPCSubject(FName NPCId, FName SubjectKey) const;

	/** Returns the most recent `FEGA_AssembledPromptBundle` built for `NPCId` (for diagnostics & unit test inspection). */
	FEGA_AssembledPromptBundle GetLastAssembledPromptForNPC(FName NPCId) const;

	/** Clears sliding dialogue history, pending `@Depth 0` failures, and repeat-tracking state for `NPCId`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void ClearNPCContextState(FName NPCId);

	/**
	 * Clears active petty cold-shoulder quarantine (both SQLite `IgnoreUntilWorldSeconds` and in-memory fallback/repeat buffers)
	 * for `(NPCId, OptionalSubjectKey)`, or for all subjects of `NPCId` when `OptionalSubjectKey.IsNone()`.
	 * Called automatically when a high-salience crisis (witnessed crime, violent corpse discovery, physical evidence) supersedes annoyance.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void ClearNPCQuarantineState(FName NPCId, FName OptionalSubjectKey = NAME_None);

	/** Clears runtime context state across all tracked NPCs. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void ClearAllNPCContextState();

	/** Overrides the target `.jsonl` telemetry output file path (lazy — creates 0 files until an enabled turn logs). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void SetActiveTelemetryFilePath(const FString& InJsonlFilePath);

	/** Returns the active `.jsonl` telemetry output file path (resolving the default path in-memory if unset). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Harness")
	FString GetActiveTelemetryFilePath() const;

	/** Sets the logical playthrough/test `SessionId` stamped onto recorded `.jsonl` telemetry lines. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void SetTelemetrySessionId(const FString& InSessionId);

	/** Re-labels a recorded `.jsonl` turn (`GoodSample` / `BadSample`) in-place on disk for SFT/DPO curation. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	bool MarkTurnTelemetryQuality(FGuid TurnId, EEGA_TelemetryQualityLabel Label);

	// --------------------------------------------------------------------------------------------
	// Full Server-Authoritative Turn Orchestration
	// --------------------------------------------------------------------------------------------

	/**
	 * Orchestrates a complete authoritative player dialogue turn:
	 * 1. Authority & Zero-Fake-Switch gate (`FallbackStaticDialogue` via `IEGA_QuestGuardPort` with 0 LLM calls when off / Tier 0).
	 * 2. Per-`SubjectKey` quarantine gate (`IsSubjectCurrentlyIgnored` -> `QuarantinedIgnored` with 0 LLM calls).
	 * 3. `FEGA_InputSanitizer` + `RecordSubjectDialogueAttempt` -> rejects spam; locks 180s SQLite quarantine + `IgnorePlayer` tag on 3rd repeat with 0 LLM calls.
	 * 4. Lazy Hippocampus consolidation hook when `bNeedsConsolidation && bEnableLazyMemoryConsolidation`.
	 * 5. Reads 8 episodic slots + `SubjectRelation` + `RegionEpithet`, drains `@Depth 0` action failures, assembles 8-slot prompt, and submits to `UEGA_InferencePoolSubsystem`.
	 * 6. On completion: appends sanitized visible turn to sliding history (never `<think>` or `Subtext`) and logs `FEGA_TelemetryRecord` when `bEnableTelemetryJsonlLogger` is active.
	 */
	EEGA_HarnessTurnStatus SubmitPlayerDialogueTurn(
		const FEGA_DialogueTurnRequest& Request,
		FEGA_HarnessTurnResult* OutResult = nullptr,
		const FEGA_InferencePoolCallbacks& OptionalCallbacks = FEGA_InferencePoolCallbacks());

	/** Blueprint/convenience reference overload for `SubmitPlayerDialogueTurn`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	EEGA_HarnessTurnStatus SubmitDialogueTurn(const FEGA_DialogueTurnRequest& Request, FEGA_HarnessTurnResult& OutResult);

	/**
	 * Asynchronous System 1 + System 2 joint turn orchestrator:
	 * - Runs Gate 0/1/2 + System 0 synchronously (<1ms).
	 * - Dispatches System 1 (`LocalHeuristicRule` synchronously, or `ColabRemoteHttp` asynchronously without blocking GameThread).
	 * - Invokes `AsyncCallbacks.OnSystem1Evaluated` on GameThread for Pre-TTFT speculative embodiment & dynamic skill tracking.
	 * - Hot-mounts matching dynamic Skill into Slot 4 (`<= MaxActiveMCPTools <= 8`), injects `@Depth 0` offense bias (`>= 0.6f`),
	 *   and dispatches System 2 (or runs System 1 + System 2 in parallel when `bAllowSpeculativeParallelDispatch` is enabled, cancelling
	 *   System 2 immediately if System 1 detects jailbreak).
	 */
	EEGA_HarnessTurnStatus BeginAsyncPlayerDialogueTurn(
		const FEGA_DialogueTurnRequest& Request,
		const FEGA_AsyncDialogueTurnCallbacks& AsyncCallbacks = FEGA_AsyncDialogueTurnCallbacks(),
		FEGA_HarnessTurnResult* OutImmediateResult = nullptr);

	/** Checks `Profile.bNeedsConsolidation` on `UEGA_MemorySubsystem` and dispatches background consolidation if needed. */
	FGuid TriggerLazyConsolidationIfNeeded(
		FName NPCId,
		FName SubjectKey,
		const UEGA_CharacterCardDataAsset* CharacterCard = nullptr);

	/**
	 * Departure Hippocampus consolidation trigger invoked when a player closes dialogue UI or leaves focal range (Master TDD v3.0 §6.4 & P0-3b):
	 * - Requires `HasHarnessAuthority()`, `bEnableEmergentAgentEngine`, `bEnableSQLiteWorkingMemory`, and `bEnableLazyMemoryConsolidation`.
	 * - When `NPCId` has recorded dialogue turns with `EffectiveSubjectKey` (or non-empty `SlidingHistory` / `Pending_Inbox`), snapshots
	 *   `SlidingHistory` + `Pending_Inbox` (preserving `MaxConsumedInboxRowId`) and dispatches a `BackgroundConsolidation`-priority
	 *   `MemoryConsolidation` request so `ImpressionSummary80`, `Fear/Respect/Disgust`, and `EpisodicSummary60` persist to SQLite.
	 */
	bool EndPlayerDialogueSession(
		FName NPCId,
		FName EffectiveSubjectKey,
		int32 CurrentDay = -1,
		FOnEGAConsolidationCompleted OnCompleted = FOnEGAConsolidationCompleted(),
		FGuid* OutConsolidationRequestId = nullptr);

	/** Queues an epistemic lie-confrontation flag for `(NPCId, SubjectKey)` drained into `@Depth 0` on the next dialogue turn. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Harness")
	void ReportEpistemicLieDetected(FName NPCId, FName SubjectKey);

	// --------------------------------------------------------------------------------------------
	// Phase 5: NPC Spatial Registry & 5-Level Cognitive LOD Scheduler (Master TDD v3.0 §10.2)
	// --------------------------------------------------------------------------------------------

	/** Hard upper limit on surrounding LOD 1 bystanders packed into a single Director Batch LLM request. */
	static constexpr int32 MaxDirectorBatchBystanders = 4;

	/** Registers or updates `NPCId`'s authoritative 3D world position and focal dialogue state (server-authoritative). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|LOD")
	bool RegisterNPCSpatialState(FName NPCId, const FVector& WorldLocation, bool bInActiveDialogue = false);

	/** Attaches optional persona metadata (`CharacterCard`, `ShortPersonaSummary`, `CurrentLocationTag`) to a registered NPC. */
	bool SetNPCSpatialPersonaMetadata(
		FName NPCId,
		const UEGA_CharacterCardDataAsset* CharacterCard,
		const FString& ShortPersonaSummary = FString(),
		FGameplayTag CurrentLocationTag = FGameplayTag());

	// --------------------------------------------------------------------------------------------
	// M2: High-Frequency Autonomous Reflection, Multi-Turn NPC Dialogue & Attention Quota Scheduler
	// --------------------------------------------------------------------------------------------

	/** Active server-coordinated multi-turn NPC-to-NPC conversation session (2..6 alternating LLM turns). */
	struct FEGA_NPCDialogueSession
	{
		FGuid SessionId;
		TWeakObjectPtr<AActor> InitiatorActor;
		TWeakObjectPtr<AActor> ListenerActor;
		FName InitiatorNPCId = NAME_None;
		FName ListenerNPCId = NAME_None;
		FString Topic;
		FName TalkMode = TEXT("chat");
		int32 MaxTurns = 4;
		int32 CurrentTurnIndex = 0;
		bool bInitiatorSpeaksNext = true;
		bool bAwaitingTurnResponse = false;
		bool bEnded = false;
		TArray<FString> TranscriptLines;
		FString LastUtteranceNormalized;
		double StartedWorldSeconds = 0.0;
	};

	/** Compiles a `FEGA_AutonomousPlanOutput` into a `FEGA_QueuedActionPlan` ready for the 3-slot pauseable Action Queue. */
	static FEGA_QueuedActionPlan CompileAutonomousPlanOutput(const FEGA_AutonomousPlanOutput& PlanOutput);

	/** Triggers a single staggered high-frequency autonomous reflection & replanning call (`FEGA_AutonomousPlanOutput`). */
	FGuid TriggerAutonomousReflectionForNPC(class UEGA_AgentComponent* AgentComp, const FString& OptionalTriggerReason = TEXT("PeriodicReflection"));

	/** Advances physiological vital needs & fires jittered autonomous reflections for all registered NPCs. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Autonomy")
	int32 TickAutonomousWorldSimulation(float DeltaSeconds);

	/**
	 * Data-driven rest-day check reading `UEGA_CharacterCardDataAsset::WeeklyRestDays` (`0=Monday .. 6=Sunday`).
	 * Zero hardcoded NPC IDs or worldview-specific schedules inside EGA Core!
	 */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Autonomy")
	static bool IsNPCRestDay(FName NPCId, int32 DayOfWeek);

	/** Direct CharacterCard overload for data-driven weekly rest-day checks. */
	static bool IsNPCRestDayForCard(const UEGA_CharacterCardDataAsset* Card, int32 DayOfWeek);

	/** Formats concise weekday/rest-day guidance purely from `CharacterCard->WeeklyRestDays` & `WeeklyScheduleSummary`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Autonomy")
	static FString DescribeWeeklyScheduleNote(FName NPCId, int32 DayOfWeek, float HourOfDay);

	/** Registers an NPC's `UEGA_CharacterCardDataAsset` for data-driven schedule/station/drive queries. */
	void RegisterCharacterCardForNPC(FName NPCId, const UEGA_CharacterCardDataAsset* CharacterCard);

	/** Worldview-agnostic spatial + semantic SmartObject index returning Top-K candidates with live awake witness counts. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Autonomy")
	TArray<FEGA_AffordanceSearchCandidate> SearchWorldAffordances(const FEGA_AffordanceSearchQuery& Query) const;

	// --------------------------------------------------------------------------------------------
	// EGA v3 Pillar 4 & 2B: Pure Bottom-Up Motivation Ignition + Multi-Step ReAct Two-Brain Engine
	// --------------------------------------------------------------------------------------------

	/**
	 * Event-driven bottom-up motivation ignition entry point (SimGAS stat/relation thresholds, perception shock,
	 * or staggered curiosity). Deduplicates by NPCId, enforces cooldown, and prioritizes in the budgeted LOD queue.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Autonomy")
	bool NotifyMotivationIgnition(
		FName NPCId,
		FName TriggerCategory,
		const FString& TriggerDetail,
		float Urgency01 = 0.7f);

	/** Pumps up to `MaxConcurrentAutonomousDeliberations` highest-urgency queued bottom-up ignitions (LOD0/LOD1 only). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Autonomy")
	int32 ProcessAutonomousAttentionQueue(int32 MaxDispatchOverride = -1);

	/**
	 * EGA v4 RC-3 0ms Wake Contract: enqueues a high-urgency (`>=0.92`) checkpoint ignition, puts `NPCId` into
	 * `State_AwaitingDeliberation` hold-in-place, and dispatches Autonomous ReAct immediately with zero tick delay
	 * so StateTree NEVER drops back into `DailyLivingUtility` (chair-yanking eliminated).
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Autonomy")
	bool NotifyTaskCheckpointImmediate(
		FName NPCId,
		FName TriggerCategory,
		const FString& TriggerDetail,
		float Urgency01 = 0.95f);

	/** Immediately dispatches a pending autonomous wake for `NPCId` (sets `AwaitingDeliberation` + bypasses tick lag). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Autonomy")
	bool DispatchImmediateAutonomousWake(FName NPCId);

	/** Returns true while the specified multi-turn PeerDialogue session is still running (used by waiting `SpeakToPeerNPC`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Autonomy")
	bool IsPeerDialogueSessionActive(const FGuid& SessionId) const;

	/** Returns the live peer partner `AActor*` if `NPCId` is currently in an active PeerDialogue session (supports Listener focus in State #3). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Autonomy")
	AActor* GetActivePeerDialoguePartner(FName NPCId) const;

	/**
	 * EGA v4 RC-5: Re-samples live Slot 6 self vitals/wallet/inventory/equipment + `[ActiveTasks]` between ReAct steps
	 * after any `Write`/`Execute` tool succeeds so Step k+1 never reads stale Step 1 state.
	 */
	void RefreshLiveSlot6ContextForReActStep(
		class UEGA_AgentComponent* AgentComp,
		AActor* InterlocutorActor,
		FEGA_PromptAssemblyContext& InOutPromptCtx) const;

	/**
	 * EGA v4 Branch 4: Broadcasts a Player `KnockedOut` event to nearby living NPCs within `PerceptionRadiusCm`,
	 * recording symbolic perception and igniting emergent greedy/guard/friendly reactions (100% worldview-agnostic).
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Autonomy")
	int32 NotifyPlayerKnockedOutInWorld(
		AActor* DownedPlayerActor,
		AActor* AttackerActor = nullptr,
		float PerceptionRadiusCm = 1800.0f);

	/**
	 * Symmetric Player↔NPC incapacitation state resolver: queries `IEGA_CombatEscalationPort::GetIncapacitationState(Actor)`
	 * first (which bridges `ICB_EGAPlayerIncapacitationPort` for Players), falling back to `UEGA_AgentComponent::GetIncapacitationState()`.
	 */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Autonomy")
	EEGA_CombatIncapacitationState ResolveActorIncapacitationState(const AActor* Actor) const;

	/** Captures all living NPCs' `ActiveAgentTasks` into `SaveGameObj->SavedAgentTasks` (schema v2 additive). */
	void CaptureAllAgentTasksToSaveGame(class UEGA_MemorySaveGame* SaveGameObj) const;

	/** Restores persisted `SavedAgentTasks` onto matching NPCs in this world (no-op for legacy v1 saves). */
	void RestoreAllAgentTasksFromSaveGame(const class UEGA_MemorySaveGame* SaveGameObj);

	// --------------------------------------------------------------------------------------------
	// EGA v4.1: Unified Dialogue Control & Public Notice Board Ignition Dispatchers (Zero SDQ Coupling)
	// --------------------------------------------------------------------------------------------

	/** Queries authoritative live conversation state (Player or Peer session, mode, pause, options, turn count) for `Actor`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Dialogue")
	bool QueryConversationStateForActor(const AActor* Actor, FEGA_ConversationStateSnapshot& OutState) const;

	/** Authoritatively ends any active Player or Peer conversation for `SpeakerActor` while optionally holding the last bubble. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Dialogue")
	bool EndActiveConversationForActor(
		AActor* SpeakerActor,
		const FString& FarewellNote = FString(),
		float BubbleHoldSeconds = 4.0f);

	/** Injects 1..3 concise quick-reply options (`Shift+1/2/3`) into `SpeakerActor`/`TargetPlayer`'s active dialogue presentation. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Dialogue")
	bool InjectDialogueOptionsForActor(
		AActor* SpeakerActor,
		AActor* TargetPlayer,
		const TArray<FString>& Options,
		const FString& PromptHint = FString());

	/** EGA v4.1.2: Injects 1..3 structured quick-reply options (`OptionId` + `Label`) into `SpeakerActor`/`TargetPlayer`'s active dialogue presentation. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Dialogue")
	bool InjectStructuredDialogueOptionsForActor(
		AActor* SpeakerActor,
		AActor* TargetPlayer,
		const TArray<FEGA_QuickReplyOption>& StructuredOptions,
		const FString& PromptHint = FString());

	/** Switches `SpeakerActor`'s active Player dialogue between non-blocking/blocking mode or paused/resumed state. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Dialogue")
	bool SetActiveDialogueModeForActor(
		AActor* SpeakerActor,
		AActor* TargetPlayer,
		bool bBlockingMode,
		bool bPaused = false);

	/**
	 * Authoritatively force-starts a blocking Guard interrogation session against `TargetActor` (Player OR NPC, `<=600cm`),
	 * preempting active movement or unrelated conversations, setting active dialogue focus, and injecting legal choices.
	 */
	bool ForceStartInterrogationForActor(
		AActor* GuardActor,
		AActor* TargetActor,
		const FString& OpeningLine,
		const TArray<FString>& Options,
		bool bBlockingMode = true,
		FString* OutErrorCode = nullptr);

	/**
	 * Bottom-up Notice Board ignition: notifies nearby awake idle NPCs within `PerceptionRadiusCm` that a new public
	 * quest/bounty was posted on `BoardId` via lightweight `MotivationIgnition("NoticeBoardUpdated")` (never scripted!).
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Autonomy")
	int32 NotifyNoticeBoardQuestPublishedInWorld(
		FName BoardId,
		const FVector& BoardLocation,
		const FString& QuestSummary,
		int32 PromisedRewardGold,
		bool bIsOfficialBounty,
		float PerceptionRadiusCm = 2400.0f);

	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Autonomy")
	int32 GetPendingMotivationIgnitionCount() const { return PendingMotivationIgnitions.Num(); }

	/**
	 * Executes the Lightweight Autonomous ReAct Brain (`<= MaxAutonomousReActSteps`, zero speech prose):
	 * runs `Read` tool queries (`query_self_state`, `query_top_relations`, `search_world_affordances`, `locate_entity`)
	 * and commits an embodied `FEGA_AutonomousPlanOutput` to the NPC's StateTree Action Queue.
	 */
	FGuid RunAutonomousReActDeliberation(
		class UEGA_AgentComponent* AgentComp,
		FName TriggerCategory,
		const FString& TriggerDetail,
		TFunction<void(bool /*bSuccess*/, const FEGA_AutonomousPlanOutput& /*Plan*/, const TArray<FEGA_ReActTraceEntry>& /*Trace*/)> OnCompleted = nullptr);

	/**
	 * Executes the Unified Interactive ReAct Brain (`<= MaxInteractiveReActSteps`, shared by Player & Peer dialogue):
	 * calls `Read`/`Write`/`Execute` tools via `UEGA_ToolsetRegistrySubsystem`, feeds authoritative C++ `tool_results` JSON
	 * into step `k+1`, records all ReAct steps to `PromptInspectorRecorder`, and produces final grounded speech.
	 */
	FGuid RunInteractiveReActTurn(
		const FEGA_ToolCallContext& ToolContext,
		const FEGA_PromptAssemblyContext& PromptContext,
		TFunction<void(bool /*bSuccess*/, const FEGA_ActorStreamOutput& /*FinalOutput*/, const TArray<FEGA_ReActTraceEntry>& /*Trace*/)> OnCompleted);

	/** Starts a real 2..6 turn NPC-to-NPC LLM conversation with convergence, anti-loop guard & audible TTS culling. */
	FGuid StartMultiTurnNPCDialogue(
		AActor* InitiatorActor,
		AActor* ListenerActor,
		const FString& Topic,
		FName TalkMode = TEXT("chat"),
		int32 RequestedMaxTurns = 4);

	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Autonomy")
	int32 GetActiveNPCDialogueSessionCount() const { return ActiveNPCDialogueSessions.Num(); }

	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Autonomy")
	bool IsNPCInPeerDialogue(FName NPCId) const;

	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Autonomy")
	void NotifyPlayerDialogueFocusEntered(FName FocalNPCId);

	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Autonomy")
	void NotifyPlayerDialogueFocusExited(FName FocalNPCId, bool bImmediate = false);

	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Autonomy")
	EEGA_AttentionFocusMode GetAttentionFocusMode() const { return CurrentAttentionFocusMode; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Autonomy")
	bool IsLocationWithinPlayerAudibleRadius(const FVector& WorldLocation, float OverrideRadiusCm = -1.0f) const;

	static bool IsRepetitiveDialogueLoop(const FString& PreviousLine, const FString& CandidateLine);

	/** Removes `NPCId` from the authoritative spatial Cognitive LOD registry. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|LOD")
	bool UnregisterNPC(FName NPCId);

	/** Clears all tracked NPC spatial states from the registry (server-authoritative). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|LOD")
	void ClearAllRegisteredNPCs();

	/** Reads the cached spatial & Cognitive LOD state for `NPCId` (returns false when unregistered). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|LOD")
	bool GetNPCSpatialState(FName NPCId, FEGA_NPCSpatialState& OutState) const;

	/** Returns the number of NPCs currently registered in the spatial LOD scheduler. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|LOD")
	int32 GetRegisteredNPCCount() const { return RegisteredNPCSpatialStates.Num(); }

	/**
	 * Evaluates the 5-level Cognitive LOD tier for an NPC at `MinDistanceToAnyPlayerCm` (Master TDD v3.0 §10.2):
	 * - `bInActiveDialogue || Distance <= LOD0MaxDistanceCm (500cm)` -> `LOD0_HeroFocus`
	 * - `Distance <= LOD1MaxDistanceCm (1500cm)` -> `LOD1_DirectorBystander` (or `LOD2_SymbolicBackground` if `!bEnableDirectorBatchLOD1`!)
	 * - `Distance <= LOD2MaxDistanceCm (6000cm)` -> `LOD2_SymbolicBackground` (`0` LLM calls; symbolic perception & C++ gossip active)
	 * - `Distance > LOD2MaxDistanceCm` -> `LOD3_MassCrowd` (`0` Actor tick / `0` LLM calls)
	 */
	EEGA_CognitiveLOD EvaluateCognitiveLODForDistance(
		float MinDistanceToAnyPlayerCm,
		bool bInActiveDialogue,
		const FEGA_FeatureConfig& Config) const;

	/** Convenience overload evaluating `EvaluateCognitiveLODForDistance` against `UEGA_DeveloperSettings::GetActiveConfig()`. */
	EEGA_CognitiveLOD EvaluateCognitiveLODForDistance(
		float MinDistanceToAnyPlayerCm,
		bool bInActiveDialogue = false) const;

	/**
	 * Recomputes 5-level Cognitive LOD assignments across all registered NPCs against `PlayerLocations` (server-authoritative),
	 * updating each NPC's cached `AssignedLOD` and writing `(NPCId -> AssignedLOD)` into `OutAssignments`.
	 */
	int32 RecomputeAllNPCCognitiveLODs(
		const TArray<FVector>& PlayerLocations,
		TMap<FName, EEGA_CognitiveLOD>& OutAssignments);

	/**
	 * Checks (and advances when due) whether `NPCId` should execute non-focal AI/sensory/gossip logic at `CurrentWorldSeconds`
	 * according to `EmbodimentAndLOD.LOD1TickInterval` / `LOD2TickInterval` (`LOD0` always true, `LOD3`/`SleepIdleQueue` always false).
	 */
	bool ShouldEvaluateNPCLogicAtLOD(FName NPCId, double CurrentWorldSeconds = -1.0);

	/** Resets cached per-NPC LOD evaluation timestamps across all registered NPCs. */
	void ResetNPCLODTickTimers();

	/**
	 * Collects all registered NPCs within `LocalSurroundingsRadiusCm` (or `RadiusOverrideCm` when `>= 0.0f`) of `ObserverNPCId`,
	 * ordered nearest-first.
	 */
	int32 GatherNearbyNPCsWithinSurroundingsRadius(
		FName ObserverNPCId,
		TArray<FEGA_NPCSpatialState>& OutNearbyNPCs,
		float RadiusOverrideCm = -1.0f) const;

	/**
	 * Throttled cadence wrapper over `ScanAndPropagateProximityGossip` gating eligible `LOD0..LOD2` NPCs via
	 * `ShouldEvaluateNPCLogicAtLOD` and defaulting `EncounterRadiusCm < 0.0f` to `HarnessAndLorebook.LocalSurroundingsRadiusCm`.
	 */
	int32 TickAndPropagateThrottledProximityGossip(
		int32 CurrentDay,
		float EncounterRadiusCm = -1.0f,
		double CurrentWorldSeconds = -1.0);

	// --------------------------------------------------------------------------------------------
	// Phase 5: LOD 1 Director Bystander Single-Call Batch Dispatcher (Master TDD v3.0 §10.2)
	// --------------------------------------------------------------------------------------------

	/**
	 * Packs up to `MaxDirectorBatchBystanders` (`2..4`) LOD 1 witnesses into **1 single** `LOD1_DirectorBystander`-priority
	 * LLM call compiled against `FEGA_DirectorBatchOutput` (`FEGA_SchemaCompiler`), saving 75% inference slots & tokens.
	 * Short-circuits with `FGuid()` (`0` LLM calls) on `NM_Client`, disabled engine, or `!bEnableDirectorBatchLOD1`.
	 */
	FGuid DispatchLOD1DirectorBatch(
		const FString& TriggeringWorldEventSummary,
		const TArray<FName>& BystanderNPCIds,
		FOnEGADirectorBatchCompleted OnCompleted = FOnEGADirectorBatchCompleted(),
		FName OptionalFocalSubjectKey = NAME_None,
		FGameplayTag OptionalLocationTag = FGameplayTag());

	// --------------------------------------------------------------------------------------------
	// Phase 5: LOD 2 Proximity Zero-Compute Gossip Scanner (Master TDD v3.0 §6.4 & §10.2)
	// --------------------------------------------------------------------------------------------

	/**
	 * Scans all registered NPCs in `LOD0..LOD2` within `EncounterRadiusCm` of one another and executes
	 * bidirectional `UEGA_MemorySubsystem::PropagateEncounterGossip` with strictly `0` LLM tokens!
	 * @return Total number of direct gossip slot transfers + `Pending_Inbox` conflict stagings triggered.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Gossip")
	int32 ScanAndPropagateProximityGossip(int32 CurrentDay, float EncounterRadiusCm = 350.0f);

	// --------------------------------------------------------------------------------------------
	// Phase 5: Multiplayer-Safe Non-Blocking Sleep Rumination & Explicit Lazy Consolidation (TDD §6.4 & §9.2)
	// --------------------------------------------------------------------------------------------

	/**
	 * Advances daily Ebbinghaus decay (`AdvanceDayAndDecayMemories(DaysElapsed, NewDayIndex)`) and, when `bEnableSleepRumination` is active,
	 * selects at most `MaxSleepRuminationNPCs` (`3`) highest-tension / pending-consolidation NPCs and enqueues non-blocking
	 * `BackgroundConsolidation`-priority requests applying `FEGA_MemoryConsolidationOutput` (`TomorrowAutonomousGoalTag`,
	 * `EpisodicSummary60`, `RewrittenImpression80`, `Fear/Respect/Disgust`) into `UEGA_MemorySubsystem::ApplyLazyConsolidation`.
	 */
	bool TriggerAuthoritativeDayAdvanceAndSleepRumination(
		int32 NewDayIndex,
		const TArray<TPair<FName, FName>>& CandidateNPCSubjectPairs,
		int32* OutQueuedRuminations = nullptr);

	/** Returns the `BackgroundConsolidation` request IDs queued by the most recent `TriggerAuthoritativeDayAdvanceAndSleepRumination` call. */
	const TArray<FGuid>& GetLastSleepRuminationRequestIds() const { return LastSleepRuminationRequestIds; }

	/**
	 * Explicit / synchronous-mock-friendly Hippocampus consolidation executor resolving `NPCId`'s `Pending_Inbox`
	 * via `FEGA_MemoryConsolidationOutput` -> `UEGA_MemorySubsystem::ApplyLazyConsolidation` and invoking `OnCompleted`.
	 */
	FGuid ExecuteLazyConsolidationForNPC(
		FName NPCId,
		FName SubjectKey,
		int32 CurrentDay,
		FOnEGAConsolidationCompleted OnCompleted = FOnEGAConsolidationCompleted(),
		const UEGA_CharacterCardDataAsset* CharacterCard = nullptr);

public:
	/** Fired whenever Harness emits a StateTree event tag (such as `StateTreeEvent.EGA.System.IgnorePlayer`). */
	FEGA_OnHarnessStateTreeEvent OnNPCStateTreeEventTriggered;

	/** Fired on GameThread when an Actor dialogue turn completes streaming. */
	FEGA_OnHarnessDialogueTurnCompleted OnDialogueTurnCompleted;

	/** Fired on GameThread when an LOD 1 Director Bystander Batch completes. */
	FEGA_OnHarnessDirectorBatchCompleted OnDirectorBatchCompleted;

	/** Fired on GameThread when lazy or overnight sleep memory consolidation completes for an NPC. */
	FEGA_OnHarnessMemoryConsolidationCompleted OnMemoryConsolidationCompleted;

	/** Fired on GameThread whenever per-NPC System 1 diagnostic telemetry updates (Pre-TTFT or Gate 3 intercept). */
	FEGA_OnHarnessSystem1DiagnosticUpdated OnSystem1DiagnosticUpdated;

	/** Fired on GameThread whenever an `ActorStream` turn (player-initiated or proactive system followup) is dispatched to the pool. */
	TMulticastDelegate<void(FName /*NPCId*/, const FGuid& /*TurnId*/, bool /*bIsProactiveFollowup*/)> OnActorTurnDispatched;

	/** Fired on GameThread when a PeerDialogue session ends with an actionable world follow-up for host directors to execute. */
	FEGA_OnPeerDialogueFollowUpAction OnPeerDialogueFollowUpAction;

	/** Fired on GameThread on intermediate ReAct tool steps so dialogue UI can show a subtle non-blocking verifying cue. */
	FEGA_OnReActStepProgress OnReActStepProgress;

	/** Fired when an NPC executes `UseSmartObject(action="buy")` so host bridges/actors can perform authoritative NI purchases. */
	FOnEGASmartObjectBuyRequestedNative OnSmartObjectBuyRequestedNative;

	/** Fired when an NPC proactively reports back to a nearby player after completing/failing a multi-stage goal. */
	FOnEGANPCProactiveReportToPlayerNative OnNPCProactiveReportToPlayerNative;

	/** Fired between ReAct steps after a Write/Execute tool succeeds to refresh live Slot 6 vitals/wallet/inventory state. */
	FOnEGALiveSlot6RefreshRequestedNative OnLiveSlot6RefreshRequestedNative;

	/** Fired when an NPC releases conversation lock immediately (`b_end_conversation` / outbound Task) while keeping bubble visible (~4s). */
	FOnEGAConversationReleaseRequestedNative OnConversationReleaseRequestedNative;

	/** EGA v4.1: Fired when runtime quick-reply options are injected into an active dialogue session. */
	FOnEGADialogueOptionsInjectedNative OnDialogueOptionsInjectedNative;

	/** EGA v4.1.2: Fired when structured quick-reply options (`OptionId` + `Label`) are injected into an active dialogue session. */
	FOnEGAStructuredDialogueOptionsInjectedNative OnStructuredDialogueOptionsInjectedNative;

	/** EGA v4.1: Fired when an active dialogue switches blocking/non-blocking or paused/resumed mode. */
	FOnEGADialogueModeChangedNative OnDialogueModeChangedNative;

	/** EGA v4.1: Fired when a Guard force-starts a blocking interrogation session (`ForceInterrupt`). */
	FOnEGAForcedInterrogationStartedNative OnForcedInterrogationStartedNative;

	/** Dispatches `OnSmartObjectBuyRequestedNative` and returns true if a host listener authoritatively handled the purchase. */
	bool TryDispatchSmartObjectBuyRequest(
		AActor* BuyerActor,
		AActor* TargetSmartObjectActor,
		int32 RequestedQuantity,
		FString& OutResultSummary);

	/**
	 * Authoritatively delivers a proactive spoken report from `SpeakerActor` to `TargetEntityId` (Player or NPC)
	 * when physically within `450cm` (otherwise returns false with `OutErrorCode = "TooFarFromTarget"` and `OutDistanceCm`).
	 */
	bool TriggerProactiveReportToEntity(
		AActor* SpeakerActor,
		FName TargetEntityId,
		const FString& SpeechText,
		FString& OutErrorCode,
		FString& OutErrorMessage,
		float& OutDistanceCm);

	// --------------------------------------------------------------------------------------------
	// EGA v5 Seams 1–4: Epistemic Sight, World Action Receipts, Bilateral Proposals,
	// Standing Authorizations, Pending Observations, LOD2+ Symbolic Stepper & SaveGame v3
	// --------------------------------------------------------------------------------------------

	/** Broadcast whenever an authoritative C++ world mutation emits a `FEGA_WorldActionReceipt`. */
	FOnEGAWorldActionReceiptEmittedNative OnWorldActionReceiptEmittedNative;

	/** Broadcast whenever a bilateral `FEGA_BilateralProposal` is created, accepted, countered, or rejected. */
	FOnEGACommitmentProposalUpdatedNative OnCommitmentProposalUpdatedNative;

	/** Returns current authoritative simulation time in continuous hours (`Day * 24 + HourOfDay`). */
	double GetCurrentAuthoritativeSimTimeHours() const;

	/**
	 * Authoritatively checks whether `TargetActor`/`TargetLocation` is within direct sensory sight of `ObserverActor`:
	 * same non-generic interior `StationLocationTag` OR outdoor distance `<= 1500cm` without solid obstacle/closed door LOS block.
	 */
	bool IsTargetWithinSensorySight(
		const AActor* ObserverActor,
		FName ObserverEntityId,
		const AActor* TargetActor,
		const FVector& TargetLocation,
		FGameplayTag TargetLocationTag = FGameplayTag()) const;

	/**
	 * Authoritative World Action Receipt Bus (EGA v5 Seam 2):
	 * Broadcasts `Receipt`, updates matching open `FEGA_AgentTask::CompletionPredicate`s idempotently via
	 * `ConsumedReceiptIds`, auto-completes satisfied tasks, distills `FEGA_LearnedRoutine`s, and settles linked proposals.
	 */
	bool EmitWorldActionReceipt(const FEGA_WorldActionReceipt& Receipt);

	/** Registers a bilateral `FEGA_BilateralProposal` between any two entities (Player <-> NPC or NPC <-> NPC). */
	bool SubmitCommitmentProposal(FEGA_BilateralProposal& InOutProposal, FString& OutErrorCode);

	/**
	 * Responds to an open `FEGA_BilateralProposal` with strict responder identity validation.
	 * On `Accepted`, atomically grants `FEGA_StandingAuthorization` (when applicable) and links reciprocal tasks/predicates.
	 */
	bool RespondToCommitmentProposal(
		const FGuid& ProposalId,
		FName ResponderEntityId,
		EEGA_ProposalStatus Decision,
		const FString& CounterTerms,
		FGuid& OutGrantedAuthId,
		FString& OutErrorCode);

	/** Returns true when an active, non-revoked, unexpired, non-exhausted standing authorization covers the requested operation. */
	bool HasActiveStandingAuthorization(
		FName GranteeEntityId,
		FName GrantorEntityId,
		FName TargetObjectOrScopeId,
		FName AllowedVerb,
		double CurrentSimTimeHours,
		FGuid* OutAuthId = nullptr) const;

	/** Consumes one use of a finite-use standing authorization (unlimited `-1` authorizations remain unchanged). */
	bool ConsumeStandingAuthorizationUse(
		FName GranteeEntityId,
		FName GrantorEntityId,
		FName TargetObjectOrScopeId,
		FName AllowedVerb = NAME_None);

	/** EGA v5.0.2 [P0-1/P0-5]: Consumes one use of an exact validated standing authorization by its `AuthorizationId`. */
	bool ConsumeStandingAuthorizationById(const FGuid& AuthorizationId);

	/** Queries bilateral proposals where `EntityId` is proposer or target (`NAME_None` returns all). */
	TArray<FEGA_BilateralProposal> QueryCommitmentProposalsForEntity(FName EntityId, bool bOnlyOpen = true) const;

	/** Queries active standing authorizations where `EntityId` is grantor or grantee (`NAME_None` returns all active). */
	TArray<FEGA_StandingAuthorization> QueryStandingAuthorizationsForEntity(FName EntityId) const;

	/** Finds a single commitment proposal by `ProposalId`. */
	bool FindCommitmentProposalById(const FGuid& ProposalId, FEGA_BilateralProposal& OutProposal) const;

	/** Enqueues a bounded per-NPC observation (cap 6/NPC, replaces single-slot motivation overwrite). */
	void EnqueuePendingObservation(FName NPCId, const FEGA_PendingObservationEntry& Entry);

	/** Pops up to `MaxCount` highest-urgency pending observations for `NPCId`. */
	TArray<FEGA_PendingObservationEntry> ConsumePendingObservations(FName NPCId, int32 MaxCount = 4);

	/**
	 * Zero-LLM LOD2+ Symbolic Background Task Stepper (EGA v5 Seam 4):
	 * Advances open `FEGA_AgentTask` substeps for `LOD2_SymbolicBackground` NPCs using `DeltaSimHours`,
	 * invoking real authoritative C++ station/receipt hooks and waking Autonomous ReAct ONLY on `Blocked`.
	 */
	int32 TickLOD2SymbolicTaskStepper(float DeltaSimHours);

	/** Captures complete EGA v5 Schema v3 world state (SQLite WAL + Tasks + Epistemic Ledger + Proposals + Auths + Routines). */
	bool CaptureWorldStateToSaveData(FEGA_WorldSaveData& OutSaveData) const;

	/** Restores complete EGA v5 Schema v3 world state (v1/v2/v3 backward-compatible, zero cross-timeline leaks). */
	bool RestoreWorldStateFromSaveData(const FEGA_WorldSaveData& InSaveData);

	/** Thin wrapper capturing world state directly into a `UEGA_MemorySaveGame` instance. */
	bool CaptureWorldStateToSaveGame(UEGA_MemorySaveGame*& OutSaveGame) const;

	/** Thin wrapper restoring world state directly from a `UEGA_MemorySaveGame` instance. */
	bool RestoreWorldStateFromSaveGame(const UEGA_MemorySaveGame* InSaveGame);

	/** Clears runtime proposals, authorizations, and pending observation queues (e.g. session reset / test isolation). */
	void ClearEpistemicContractRuntimeState();

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FNPCContextRuntimeState
	{
		TMap<FName, TArray<FEGA_DialogueTurnRecord>> SlidingHistoryBySubject;
		TMap<FName, int32> LastConsolidatedTurnIndexBySubject;
		TArray<FEGA_PendingActionFailure> PendingActionFailures;
		TSet<FName> PendingEpistemicLieSubjects;
		TMap<FName, TArray<FString>> RecentPlayerInputsBySubject;
		TMap<FName, double> FallbackIgnoreUntilBySubject;
		TWeakObjectPtr<const UEGA_CharacterCardDataAsset> LastKnownCharacterCard;
		FEGA_AssembledPromptBundle LastAssembledPrompt;
		FEGA_System1LiveDiagnosticSnapshot LastSystem1Diagnostics;
		bool bHasSystem1Diagnostics = false;
		int32 CompletedTurnCounter = 0;
	};

	struct FAsyncDialogueTurnRequestSnapshot
	{
		FEGA_DialogueTurnRequest ValueFieldsOnly;
		TWeakObjectPtr<AActor> WeakInitiatorActor;
		TWeakObjectPtr<const UEGA_CharacterCardDataAsset> WeakCharacterCard;
		TWeakObjectPtr<const UEGA_LorebookDataAsset> WeakLorebook;
		TArray<TWeakObjectPtr<const UEGA_SkillDataAsset>> WeakMountedSkills;
		TArray<TWeakObjectPtr<const UEGA_SkillDataAsset>> WeakCandidateDynamicSkills;

		static FAsyncDialogueTurnRequestSnapshot Capture(const FEGA_DialogueTurnRequest& Source);
		FEGA_DialogueTurnRequest ResolveLiveRequest() const;
	};

	struct FDepthZeroPendingConsumption
	{
		FName EffectiveSubjectKey = NAME_None;
		TArray<FEGA_PendingActionFailure> MatchedFailures;
		bool bMatchedEpistemicLie = false;
	};

	struct FParallelDialogueTurnState
	{
		FGuid TurnId;
		FName NPCId = NAME_None;
		FName SubjectKey = NAME_None;
		double WorldSeconds = 0.0;
		FString PersonaName;
		FString SanitizedVisiblePlayerInput;
		FEGA_AssembledPromptBundle AssembledPromptSnapshot;
		FEGA_System1EvaluationResult System1Result;
		FEGA_InferenceCompletionResult System2Completion;
		bool bHasSystem1Result = false;
		bool bHasSystem2Completion = false;
		bool bSystem2Dispatched = false;
		bool bSystem2DispatchFailed = false;
		bool bAbortedBySystem1 = false;
		bool bCommittedCompletion = false;
	};

	UEGA_MemorySubsystem* ResolveMemorySubsystem() const;
	UEGA_InferencePoolSubsystem* ResolveInferencePoolSubsystem() const;
	const UEGA_CharacterCardDataAsset* ResolveRegisteredCharacterCard(
		FName NPCId,
		const UEGA_CharacterCardDataAsset* ExplicitCard) const;
	static FName ResolveEffectiveSubjectKey(const FEGA_DialogueTurnRequest& Request);
	static FString ResolvePersonaNameForRequest(const FEGA_DialogueTurnRequest& Request);
	bool ShouldBypassPettyQuarantineForCrisisOrEvidence(
		const FEGA_DialogueTurnRequest& Request,
		FName EffectiveSubjectKey,
		const UEGA_MemorySubsystem* MemorySub,
		const FEGA_NPCSubjectRelationRow* OptionalPreloadedRelation = nullptr) const;

	bool RunPreSystem1DialogueGates(
		const FEGA_DialogueTurnRequest& Request,
		const FEGA_FeatureConfig& Config,
		FEGA_HarnessTurnResult& OutResult,
		EEGA_HarnessTurnStatus& OutRejectedStatus,
		FName& OutEffectiveSubjectKey,
		double& OutWorldSeconds,
		FString& OutPersonaName);

	FEGA_System1EvaluationContext BuildSystem1EvaluationContext(
		const FEGA_DialogueTurnRequest& Request,
		const FString& SanitizedInput,
		const FEGA_FeatureConfig& Config) const;

	const UEGA_SkillDataAsset* ResolveDynamicSkillForSlot4(
		FGameplayTag SkillIntentTag,
		const FEGA_DialogueTurnRequest& Request,
		const FEGA_FeatureConfig& Config,
		TArray<const UEGA_SkillDataAsset*>& InOutMountedSkills,
		FGameplayTag& OutEffectiveSkillTag) const;

	bool EvaluateGate3PostSystem1Check(
		const FEGA_DialogueTurnRequest& Request,
		FName EffectiveSubjectKey,
		double WorldSeconds,
		const FString& PersonaName,
		const FEGA_FeatureConfig& Config,
		const FEGA_System1EvaluationResult& S1Eval,
		FEGA_HarnessTurnResult& InOutResult,
		EEGA_HarnessTurnStatus& OutRejectedStatus);

	FEGA_AssembledPromptBundle AssembleActorTurnPromptBundle(
		const FEGA_DialogueTurnRequest& Request,
		FName EffectiveSubjectKey,
		const FEGA_InputSanitizeResult& SanitizeResult,
		const TArray<const UEGA_SkillDataAsset*>& EffectiveMountedSkills,
		float System1OffenseScore,
		const FEGA_FeatureConfig& Config,
		bool& bOutInjectedOffenseBias,
		FDepthZeroPendingConsumption* OutPendingConsumption = nullptr,
		FEGA_PromptAssemblyContext* OutAssemblyContext = nullptr);

	void CommitPendingDepthZeroConsumption(FName NPCId, const FDepthZeroPendingConsumption& Consumption);
	void RestorePendingDepthZeroConsumption(FName NPCId, const FDepthZeroPendingConsumption& Consumption);
	void BindMemoryTimelineRollbackDelegate();
	void UnbindMemoryTimelineRollbackDelegate();
	void HandleMemoryTimelineRestored();

	FEGA_System1LiveDiagnosticSnapshot RecordAndBroadcastSystem1Diagnostics(
		FName NPCId,
		const FGuid& TurnId,
		const FEGA_System1EvaluationResult& S1Eval,
		FGameplayTag MountedSkillTag,
		bool bTriggeredPreTTFT,
		bool bInjectedOffenseBias);

	EEGA_HarnessTurnStatus DispatchAssembledActorTurnToPool(
		const FGuid& TurnGuid,
		const FEGA_DialogueTurnRequest& Request,
		FName EffectiveSubjectKey,
		const FEGA_FeatureConfig& Config,
		const FEGA_System1EvaluationResult& S1Eval,
		const FEGA_InferencePoolCallbacks& StreamCallbacks,
		const TSharedPtr<FParallelDialogueTurnState>& ParallelState,
		FEGA_HarnessTurnResult& InOutResult,
		const FDepthZeroPendingConsumption* OptionalPendingConsumption = nullptr,
		const FEGA_PromptAssemblyContext* OptionalAssemblyContext = nullptr);

	FGuid RunInteractiveReActTurnInternal(
		const FGuid& LoopIdOverride,
		const FEGA_ToolCallContext& ToolContext,
		const FEGA_PromptAssemblyContext& PromptContext,
		TFunction<void(bool /*bSuccess*/, const FEGA_ActorStreamOutput& /*FinalOutput*/, const TArray<FEGA_ReActTraceEntry>& /*Trace*/, const FString& /*ExtractedThink*/, const FString& /*RawStructuredJson*/, const FString& /*ErrorMessage*/)> OnCompleted,
		const FEGA_InferencePoolCallbacks* OptionalStreamForwardCallbacks = nullptr);

	static void PopulateTurnResultSystem1Fields(
		FEGA_HarnessTurnResult& InOutResult,
		const FEGA_System1EvaluationResult& S1Eval,
		FGameplayTag MountedSkillTag);

	static void PopulateTelemetrySystem1Fields(
		FEGA_TelemetryRecord& InOutRecord,
		const FEGA_System1EvaluationResult& S1Eval);

	FGuid DispatchConsolidationRequestInternal(
		FName NPCId,
		FName SubjectKey,
		int32 EffectiveDay,
		bool bIsSleepRumination,
		const UEGA_CharacterCardDataAsset* CharacterCard,
		FOnEGAConsolidationCompleted OnCompleted);

	void HandleConsolidationRequestCompleted(
		FName NPCId,
		FName SubjectKey,
		int32 EffectiveDay,
		bool bIsSleepRumination,
		int64 MaxConsumedInboxRowId,
		FEGA_AssembledPromptBundle ConsolidationBundleSnapshot,
		FOnEGAConsolidationCompleted CallerCompleted,
		const FEGA_InferenceCompletionResult& Result);

	void CommitActorTurnHistoryAndTelemetry(
		FName NPCId,
		FName SubjectKey,
		const FString& SanitizedVisiblePlayerInput,
		const FEGA_AssembledPromptBundle& AssembledPromptSnapshot,
		const FEGA_System1EvaluationResult& System1EvalSnapshot,
		const FEGA_InferenceCompletionResult& Result);

	void HandleActorTurnStreamCompleted(
		FName NPCId,
		FName SubjectKey,
		FString SanitizedVisiblePlayerInput,
		FEGA_AssembledPromptBundle AssembledPromptSnapshot,
		FEGA_System1EvaluationResult System1EvalSnapshot,
		FEGA_OnInferenceRequestCompletedCallback CallerCompletedCallback,
		TSharedPtr<FEGA_InferenceCompletionResult> SyncCaptureCell,
		const FEGA_InferenceCompletionResult& Result);

	void AdvanceNPCDialogueSessionTurn(const FGuid& SessionId);
	void FinalizeNPCDialogueSession(const FGuid& SessionId, const FString& EndReason, const FString& FollowUpAction, const FString& FollowUpTargetId);
	void RestoreAmbientWorldFocusAfterDelay();

private:
	TMap<FName, FNPCContextRuntimeState> NPCContextStates;
	TMap<FName, FEGA_NPCSpatialState> RegisteredNPCSpatialStates;
	TMap<FName, double> NextReflectionWorldSecondsByNPC;
	TMap<FName, uint8> LastDailyPhaseByNPC;
	TSet<FName> InFlightReflectionNPCIds;
	TArray<FEGA_MotivationIgnitionEntry> PendingMotivationIgnitions;
	TMap<FName, double> LastAutonomousDeliberationWorldSecondsByNPC;
	TSet<FName> InFlightAutonomousDeliberationNPCIds;
	TMap<FGuid, FEGA_NPCDialogueSession> ActiveNPCDialogueSessions;
	TMap<TPair<FName, FName>, double> PairNPCDialogueCooldownUntil;
	TSet<FName> ActivePlayerFocusedNPCIds;
	EEGA_AttentionFocusMode CurrentAttentionFocusMode = EEGA_AttentionFocusMode::AmbientWorldFocus;
	FTimerHandle AttentionFocusReleaseTimerHandle;
	TArray<FGuid> LastSleepRuminationRequestIds;
	TSet<FGuid> ActiveWorldSystem1RequestIds;
	TSet<FGuid> ActiveWorldSystem2RequestIds;
	TSet<FName> InFlightConsolidationNPCIds;
	TMap<TPair<FName, FName>, double> LastGossipPairWorldSeconds;
	TWeakObjectPtr<UEGA_MemorySubsystem> BoundMemoryTimelineSub;
	FDelegateHandle MemoryTimelineRestoredHandle;

	UPROPERTY(Transient)
	TArray<TObjectPtr<const UEGA_SkillDataAsset>> RegisteredDynamicSkillCandidates;

	UPROPERTY(Transient)
	TScriptInterface<IEGA_QuestGuardPort> QuestGuardPort;

	UPROPERTY(Transient)
	TScriptInterface<IEGA_TimeWeatherPort> TimeWeatherPort;

	UPROPERTY(Transient)
	TScriptInterface<IEGA_DialoguePresentationPort> DialoguePresentationPort;

	UPROPERTY(Transient)
	TScriptInterface<IEGA_WorldEconomyPort> WorldEconomyPort;

	UPROPERTY(Transient)
	TScriptInterface<IEGA_CombatEscalationPort> CombatEscalationPort;

	UPROPERTY(Transient)
	TObjectPtr<UEGA_System1LayaModule> System1LayaModule = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UEGA_System1LayaModule> System1LayaModuleOverride = nullptr;

	TWeakObjectPtr<UEGA_MemorySubsystem> MemorySubsystemOverride;
	TWeakObjectPtr<UEGA_InferencePoolSubsystem> InferencePoolOverride;

	FEGA_TelemetryLogger TelemetryLogger;
	FString ActiveTelemetryFilePath;
	FString TelemetrySessionId = TEXT("DefaultSession");

	TOptional<bool> AuthorityOverrideForTesting;
	TOptional<double> MockWorldTimeSeconds;
	uint64 ActiveWorldSessionEpoch = 1;

	// EGA v5 runtime state (persisted in SaveGame v3 via `CaptureWorldStateToSaveData` / `RestoreWorldStateFromSaveData`)
	static constexpr int32 MaxPendingObservationsPerNPC = 6;
	TArray<FEGA_BilateralProposal> ActiveCommitmentProposals;
	TArray<FEGA_StandingAuthorization> ActiveStandingAuthorizations;
	TMap<FName, TArray<FEGA_PendingObservationEntry>> PendingObservationsByNPC;
	double LastLOD2SymbolicTickWorldSeconds = -1.0;
	double LastLOD2SymbolicTickSimHours = -1.0;
	float LOD2FallbackAccumSimHours = 0.0f;
	/** EGA v5.0.2 [P1-6]: Monotonic timeline generation incremented on SaveGame SL restore to discard stale pre-load async callbacks. */
	uint64 TimelineGeneration = 1;
};
