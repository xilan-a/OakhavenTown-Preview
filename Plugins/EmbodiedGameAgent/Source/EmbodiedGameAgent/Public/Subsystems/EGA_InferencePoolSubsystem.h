// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "HAL/CriticalSection.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Ports/EGA_CorePorts.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Solvers/EGA_StreamingFieldParser.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Templates/SharedPointer.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "UObject/ScriptInterface.h"

#include <atomic>

#include "EGA_InferencePoolSubsystem.generated.h"

class IHttpRequest;
class IConsoleObject;

/**
 * Priority tiers for the global multiplayer fair KV-slot scheduler (Master TDD v3.0 §4.2, §10.1 & §10.2).
 * Strict priority order: LOD0_HeroFocus > LOD1_DirectorBystander > BackgroundConsolidation.
 */
UENUM(BlueprintType)
enum class EEGA_InferencePriority : uint8
{
	LOD0_HeroFocus				UMETA(DisplayName = "LOD 0 - Hero Dialogue Focus (Highest)"),
	LOD1_DirectorBystander		UMETA(DisplayName = "LOD 1 - Director Bystander Batch"),
	BackgroundConsolidation		UMETA(DisplayName = "Background - Hippocampus Memory Consolidation")
};

/**
 * Output schema contract selected for a pooled System 2 inference request.
 */
UENUM(BlueprintType)
enum class EEGA_InferenceTaskKind : uint8
{
	ActorStream				UMETA(DisplayName = "Actor Front-Stage Stream (FEGA_ActorStreamOutput)"),
	DirectorBatch			UMETA(DisplayName = "LOD 1 Director Batch (FEGA_DirectorBatchOutput)"),
	MemoryConsolidation		UMETA(DisplayName = "Hippocampus Consolidation (FEGA_MemoryConsolidationOutput)"),
	AutonomousPlan			UMETA(DisplayName = "Autonomous Reflection Plan (FEGA_AutonomousPlanOutput)"),
	PeerDialogueTurn		UMETA(DisplayName = "Real Multi-Turn NPC-to-NPC Dialogue (FEGA_PeerDialogueTurnOutput)"),
	ReActStep				UMETA(DisplayName = "EGA v3 Multi-Step ReAct Step (FEGA_ReActStepOutput)")
};

/**
 * Structured completion packet delivered on GameThread when an inference slot completes, errors, or cancels.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_InferenceCompletionResult
{
	GENERATED_BODY()

	/** Unique tracking identifier for this inference request. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FGuid RequestId;

	/** Owning NPC identifier associated with the request. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FName NPCId = NAME_None;

	/** Multiplayer subject key used for fair per-player round-robin scheduling. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FName SubjectKey = NAME_None;

	/** Schema contract kind executed by this request. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	EEGA_InferenceTaskKind TaskKind = EEGA_InferenceTaskKind::ActorStream;

	/** True when the request completed and decoded its target structured contract without error. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	bool bSuccess = false;

	/** True when aborted via CancelInferenceRequest or subsystem shutdown. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	bool bWasCancelled = false;

	/** Diagnostic message populated when bSuccess is false. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FString ErrorMessage;

	/** Populated when TaskKind == ActorStream. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FEGA_ActorStreamOutput ActorOutput;

	/** Populated when TaskKind == MemoryConsolidation. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FEGA_MemoryConsolidationOutput ConsolidationOutput;

	/** Populated when TaskKind == DirectorBatch. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FEGA_DirectorBatchOutput DirectorBatchOutput;

	/** Populated when TaskKind == AutonomousPlan. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FEGA_AutonomousPlanOutput AutonomousPlanOutput;

	/** Populated when TaskKind == PeerDialogueTurn. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FEGA_PeerDialogueTurnOutput PeerDialogueOutput;

	/** Populated when TaskKind == ReActStep. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FEGA_ReActStepOutput ReActStepOutput;

	/** Quarantined <think>...</think> or reasoning_content trace stripped during streaming. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FString ExtractedThinkTrace;

	/** Clean structured JSON payload (with <think> stripped) for telemetry persistence. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FString RawStructuredJson;

	/** Measured Time-To-First-Token latency in milliseconds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	double LatencyTTFTMs = 0.0;

	/** Measured total request latency in milliseconds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	double LatencyTotalMs = 0.0;
};

/**
 * Submission descriptor for `UEGA_InferencePoolSubsystem::SubmitInferenceRequest`.
 */
struct EMBODIEDGAMEAGENT_API FEGA_InferencePoolRequest
{
	/** Optional caller-supplied tracking ID (auto-assigned if invalid). */
	FGuid RequestId;

	/** Focal NPC identifier. */
	FName NPCId = NAME_None;

	/** Multiplayer subject/player key used by per-SubjectKey round-robin fair queueing. */
	FName SubjectKey = NAME_None;

	/** Queue priority tier (`LOD0_HeroFocus` > `LOD1_DirectorBystander` > `BackgroundConsolidation`). */
	EEGA_InferencePriority Priority = EEGA_InferencePriority::LOD0_HeroFocus;

	/** Output UStruct schema contract kind. */
	EEGA_InferenceTaskKind TaskKind = EEGA_InferenceTaskKind::ActorStream;

	/** System-role prompt (Slots 1-3 static KV-cache prefix). */
	FString SystemPrompt;

	/** User-role prompt (Slots 4-8 dynamic turn suffix). */
	FString UserPrompt;

	/** Optional explicit JSON Schema string (auto-compiled via FEGA_SchemaCompiler::CompileJsonSchema when empty). */
	FString JsonSchemaOverride;

	/** Optional explicit GBNF grammar string (auto-compiled via FEGA_SchemaCompiler::CompileGBNFGrammar when empty). */
	FString GbnfGrammarOverride;

	/** Optional sampling temperature (< 0.0f selects CloudEndpoint.ActorTemperature or MemoryTemperature). */
	float Temperature = -1.0f;

	/** Maximum generated tokens (<= 0 selects Config.CloudEndpoint.MaxCompletionTokens). */
	int32 MaxTokens = 0;

	/** Optional HTTP / backend timeout in seconds (<= 0.0f selects CloudEndpoint.RequestTimeoutSeconds). */
	float TimeoutSeconds = -1.0f;

	/** Enables incremental SSE / chunk streaming. */
	bool bStream = true;
};

/** Per-request callback bundle invoked exclusively on the GameThread. */
DECLARE_DELEGATE_TwoParams(FEGA_OnRequestQueuedCallback, FGuid /*RequestId*/, int32 /*QueuePosition*/);
DECLARE_DELEGATE_OneParam(FEGA_OnInferenceRequestCompletedCallback, const FEGA_InferenceCompletionResult& /*Result*/);

struct EMBODIEDGAMEAGENT_API FEGA_InferencePoolCallbacks
{
	FEGA_OnRequestQueuedCallback OnQueuedWaitingForSlot;
	FEGA_OnEarlyFieldReady OnEarlyFieldReady;
	FEGA_OnPreSpeechEmbodimentReady OnPreSpeechEmbodimentReady;
	FEGA_OnSpeechSentenceChunk OnSpeechSentenceChunk;
	FEGA_OnInferenceRequestCompletedCallback OnCompleted;
};

/** Subsystem-wide multicast delegates invoked on the GameThread. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FEGA_OnRequestQueuedWaitingForSlot, FGuid /*RequestId*/, int32 /*QueuePosition*/);
DECLARE_MULTICAST_DELEGATE_FourParams(
	FEGA_OnPoolEarlyFieldReady,
	FGuid /*RequestId*/,
	FName /*CanonicalFieldName*/,
	const FString& /*RawFieldValue*/,
	const FEGA_ActorStreamOutput& /*PartialOutput*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(
	FEGA_OnPoolPreSpeechEmbodimentReady,
	FGuid /*RequestId*/,
	const FEGA_ActorStreamOutput& /*EmbodimentSnapshot*/);
DECLARE_MULTICAST_DELEGATE_FourParams(
	FEGA_OnPoolSpeechSentenceChunk,
	FGuid /*RequestId*/,
	const FString& /*SentenceChunk*/,
	int32 /*SentenceIndex*/,
	bool /*bIsFinalFlush*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FEGA_OnPoolInferenceCompleted, const FEGA_InferenceCompletionResult& /*Result*/);

/**
 * Optional C++ mock dispatch hook allowing unit tests to intercept slot activation (e.g. hold KV slots open
 * or feed raw multi-packet SSE frames via `ProcessRawSSEChunk` without touching external sockets).
 * Return true when the mock accepted ownership of the active slot; return false to fail dispatch.
 */
DECLARE_DELEGATE_RetVal_TwoParams(
	bool,
	FOnMockInferenceDispatch,
	const FEGA_InferencePoolRequest& /*PoolRequest*/,
	const FEGA_LLMChatRequest& /*CompiledBackendRequest*/);

/**
 * Lightweight System 1 HTTP request payload sent to `/system1/evaluate` without consuming System 2 KV slots.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_System1HttpRequest
{
	GENERATED_BODY()

	/** Optional caller-supplied tracking identifier (auto-assigned if invalid). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1")
	FGuid RequestId;

	/** Sanitized player dialogue utterance to classify. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1")
	FString PlayerText;

	/** Target NPC identifier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1")
	FName NPCId = NAME_None;

	/** Current geographic location tag string (e.g. "EGA.Location.Tavern"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1")
	FString LocationTag;

	/** True when the player is holding or presenting physical evidence. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1")
	bool bHasHeldEvidence = false;

	/** Candidate progressive skill / intent tag strings (e.g. "EGA.Skill.Bartender"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1")
	TArray<FString> CandidateSkills;

	/** Jailbreak interception threshold in [0.1, 1.0] (<= 0 uses Config.SensoryAndAntiAbuse.System1JailbreakThreshold). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1")
	float Threshold = -1.0f;

	/** Optional HTTP timeout override in milliseconds (<= 0 uses Config.SensoryAndAntiAbuse.System1HttpTimeoutMs). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1")
	float TimeoutMs = -1.0f;

	/** Optional explicit URL override (when empty, derived via DeriveSystem1EvaluateUrl). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1")
	FString EndpointUrlOverride;
};

/**
 * Structured completion response delivered on GameThread for `UEGA_InferencePoolSubsystem::EvaluateSystem1HttpAsync`.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_System1HttpResponse
{
	GENERATED_BODY()

	/** Correlation identifier matching the submitted request. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	FGuid RequestId;

	/** True when HTTP 2xx returned valid System 1 classification JSON. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	bool bSuccess = false;

	/** True when the request failed due to timeout. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	bool bTimedOut = false;

	/** HTTP status code (0 on transport or pre-flight validation failure). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	int32 HttpStatusCode = 0;

	/** Calibrated prompt-injection / jailbreak probability in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	float JailbreakProb = 0.0f;

	/** Speculative pre-TTFT facial emotion name (`EEGA_FaceEmotion` literal). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	FString ReflexEmotion = TEXT("Neutral");

	/** Speculative pre-TTFT gesture intent name (`EEGA_GestureIntent` literal). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	FString ReflexGesture = TEXT("None");

	/** Parsed `EEGA_FaceEmotion` enum value (defaults to `Neutral` if unrecognized). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	EEGA_FaceEmotion ParsedReflexEmotion = EEGA_FaceEmotion::Neutral;

	/** Parsed `EEGA_GestureIntent` enum value (defaults to `None` if unrecognized). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	EEGA_GestureIntent ParsedReflexGesture = EEGA_GestureIntent::None;

	/** Classified skill or StateTree intent tag string (e.g. "EGA.Skill.Bartender", "StateTreeEvent.EGA.Intent.Trade", or "None"). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	FString SkillIntentTag;

	/** Perceived player hostility / offense score in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	float OffenseScore = 0.0f;

	/** Classifier inference latency reported by the System 1 server in milliseconds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	float ServerLatencyMs = 0.0f;

	/** Client-measured HTTP round-trip latency in milliseconds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	double RoundTripLatencyMs = 0.0;

	/** System 1 classifier model identifier reported by the server. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	FString ModelId;

	/** Raw JSON response body captured on HTTP 2xx. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	FString RawResponseBody;

	/** Diagnostic message populated when `bSuccess` is false. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	FString ErrorMessage;
};

DECLARE_DELEGATE_OneParam(FOnEGASystem1HttpCompleted, const FEGA_System1HttpResponse& /*Response*/);

/**
 * Combined asynchronous endpoint probe result covering System 2 (`/v1/models`) and System 1 (`/system1/health`).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_EndpointHealthStatus
{
	GENERATED_BODY()

	/** True when `/v1/models` probe succeeded with valid JSON response. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	bool bSystem2Healthy = false;

	/** True when `/system1/health` probe succeeded and did not report `ready=false`. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	bool bSystem1Healthy = false;

	/** Target System 2 `/v1/models` URL probed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FString System2ModelsUrl;

	/** Target System 1 `/system1/health` URL probed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FString System1HealthUrl;

	/** HTTP status code returned by `/v1/models` (0 on failure before response). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	int32 System2HttpStatusCode = 0;

	/** HTTP status code returned by `/system1/health` (0 on failure before response). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	int32 System1HttpStatusCode = 0;

	/** First active model ID returned by `/v1/models` (empty if absent). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FString DiscoveredSystem2ModelId;

	/** All model IDs returned by `/v1/models`. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	TArray<FString> AvailableSystem2ModelIds;

	/** Model ID reported by `/system1/health` (empty if absent). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FString System1ModelId;

	/** Measured `/v1/models` round-trip latency in milliseconds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	double System2LatencyMs = 0.0;

	/** Measured `/system1/health` round-trip latency in milliseconds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	double System1LatencyMs = 0.0;

	/** Diagnostic message when `bSystem2Healthy` is false. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FString System2ErrorMessage;

	/** Diagnostic message when `bSystem1Healthy` is false. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FString System1ErrorMessage;
};

DECLARE_DELEGATE_OneParam(FOnEGAEndpointHealthProbed, const FEGA_EndpointHealthStatus& /*Status*/);

/**
 * Classified transport/connectivity fault category for live LLM backends (`Agy CLI`, `Colab`, `API Key`).
 * `None` indicates non-transport outcomes (OfflineNoLLM/ScenarioSim, intentional cancel, or pure JSON parse errors).
 */
UENUM(BlueprintType)
enum class EEGA_BackendConnectionFaultKind : uint8
{
	None					UMETA(DisplayName = "None (Non-Transport / Ignored)"),
	ConnectionLost			UMETA(DisplayName = "Connection Lost / Disconnected"),
	AuthOrApiKeyError		UMETA(DisplayName = "Auth / API Key Invalid or Expired"),
	QuotaOrRateLimit		UMETA(DisplayName = "Quota Exhausted / Rate Limited"),
	Timeout					UMETA(DisplayName = "Request Timeout"),
	ProcessCrashed			UMETA(DisplayName = "Backend Process Crashed / Launch Failed"),
	EndpointUnavailable		UMETA(DisplayName = "Endpoint Unavailable (5xx / Tunnel Closed)")
};

/**
 * Sanitized transport fault event broadcast on the GameThread when a live LLM backend disconnects or errors.
 * `SanitizedErrorDetail` is strictly scrubbed via `FEGA_PromptInspectorRecorder::SanitizeNoSecrets` prior to delivery.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_BackendConnectionFaultEvent
{
	GENERATED_BODY()

	/** Human-readable backend label (e.g. "Agy CLI", "Colab", "API Key"). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FString BackendLabel;

	/** Classified transport fault kind. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	EEGA_BackendConnectionFaultKind FaultKind = EEGA_BackendConnectionFaultKind::None;

	/** HTTP status code if available (0 for pipe/socket/process faults). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	int32 HttpStatusCode = 0;

	/** Secret-redacted diagnostic detail safe to display in modal UI and logs. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FString SanitizedErrorDetail;

	/** NPC whose inference turn encountered the fault (NAME_None if global/unknown). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FName AffectedNPCId = NAME_None;

	/** ISO-8601 UTC timestamp when the fault was recorded. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Inference")
	FString TimestampUtc;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnEGABackendConnectionFault, const FEGA_BackendConnectionFaultEvent& /*FaultEvent*/);

/**
 * Global GameInstance-scoped System 2 Inference Pool Singleton (Master TDD v3.0 §4.2, §5.3 & §10.1).
 *
 * Responsibilities:
 * 1. Enforces `MaxConcurrentKVSlots` (1..8, default 3) across map travels with priority + per-SubjectKey
 *    round-robin fair scheduling so one spamming player can never starve other players' dialogue turns.
 * 2. Accumulates OpenAI-compatible HTTP SSE frames (`SetResponseBodyReceiveStreamDelegateV2`) at the raw UTF-8
 *    byte level so arbitrary TCP packet boundaries and split 3-byte Chinese UTF-8 sequences never corrupt.
 * 3. Drives `FEGA_StreamingFieldParser` for pre-speech embodiment (`Subtext` -> `FaceEmotion` -> `LeakEmotion`
 *    -> `Gesture` -> `McpToolCall`) and punctuation-split `Speech` chunks, marshaling all callbacks safely onto GameThread.
 * 4. Supports pluggable `IEGA_LLMBackendPort`, C++ `FOnMockInferenceDispatch`, and default Cloud HTTP SSE
 *    reading API credentials strictly from OS environment variables (never saved to `.ini`/disk).
 */
UCLASS()
class EMBODIEDGAMEAGENT_API UEGA_InferencePoolSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	UEGA_InferencePoolSubsystem();
	virtual ~UEGA_InferencePoolSubsystem() override;

	/** Resolves `UEGA_InferencePoolSubsystem` from any `UGameInstance` or world-context `UObject`. */
	static UEGA_InferencePoolSubsystem* Get(const UObject* WorldContextObject);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// --------------------------------------------------------------------------------------------
	// Pluggable Backend & Transient Credential Overrides
	// --------------------------------------------------------------------------------------------

	/** Registers a custom hexagonal `IEGA_LLMBackendPort` implementation (mock, local llama.cpp, or custom proxy). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Inference")
	void SetCustomLLMBackend(TScriptInterface<IEGA_LLMBackendPort> InBackend);

	/** Clears any custom `IEGA_LLMBackendPort`, reverting to the built-in OpenAI-compatible HTTP SSE transport. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Inference")
	void ClearCustomLLMBackend();

	/** Returns the currently registered custom `IEGA_LLMBackendPort` (empty if using built-in HTTP SSE). */
	TScriptInterface<IEGA_LLMBackendPort> GetCustomLLMBackend() const { return CustomLLMBackend; }

	/** Registers an optional C++ mock inference responder delegate for deterministic slot/SSE tests. */
	void SetMockInferenceDispatch(FOnMockInferenceDispatch InMockDispatch);

	/** Clears any C++ mock inference responder delegate. */
	void ClearMockInferenceDispatch();

	/** Returns true when a C++ mock inference responder delegate is currently bound. */
	bool HasMockInferenceDispatch() const;

	/** Returns true when this subsystem is running on an authoritative context (not `NM_Client`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	bool HasPoolAuthority() const;

	/** Optional authority override for deterministic headless unit tests verifying `NM_Client` rejection. */
	void SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride);

	/**
	 * Normalizes an HTTP/HTTPS URL to canonical `scheme://host:port` origin form (lowercased scheme & host,
	 * default ports `:80` / `:443` explicit, path/query/userinfo stripped; returns empty string for invalid URLs).
	 */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Inference")
	static FString NormalizeEndpointOrigin(const FString& InUrl);

	/**
	 * Binds a transient in-memory API key strictly to the normalized `scheme://host:port` origin of `EndpointUrl`
	 * (NEVER persisted to disk or `.ini`). Passing an empty key explicitly binds empty credentials to that origin,
	 * preventing credentials from previous endpoints or OS environment variables from leaking across origin switches.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Inference")
	void SetRuntimeApiKeyOverrideForEndpoint(const FString& EndpointUrl, const FString& InTransientApiKey);

	/** Sets a transient in-memory API key bound to the currently configured `CloudEndpoint.ApiBaseUrl` origin (NEVER persisted). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Inference")
	void SetRuntimeApiKeyOverride(const FString& InTransientApiKey);

	/** Clears all origin-bound transient in-memory API key overrides. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Inference")
	void ClearRuntimeApiKeyOverride();

	/** Resolves the API key bound specifically to `TargetUrl`'s normalized `scheme://host:port` origin (unified across chat, System 1, and health probes). */
	FString ResolveEffectiveApiKeyForUrl(const FString& TargetUrl, const FEGA_FeatureConfig& Config) const;

	/** Resolves the active API key for `Config.CloudEndpoint.ApiBaseUrl`'s normalized origin. */
	FString ResolveEffectiveApiKey(const FEGA_FeatureConfig& Config) const;

	// --------------------------------------------------------------------------------------------
	// Fair KV-Slot Scheduler & Request Lifecycle
	// --------------------------------------------------------------------------------------------

	/**
	 * Submits an inference request to the fair KV-slot pool.
	 * - Returns invalid `FGuid()` with 0 network/backend calls when engine is disabled or `Tier0_PureStateTree`.
	 * - Launches immediately if `< MaxConcurrentKVSlots` are busy; otherwise enqueues and broadcasts `OnRequestQueuedWaitingForSlot`.
	 */
	FGuid SubmitInferenceRequest(
		const FEGA_InferencePoolRequest& Request,
		const FEGA_InferencePoolCallbacks& Callbacks = FEGA_InferencePoolCallbacks());

	/**
	 * Cancels a queued or active inference request immediately:
	 * - If queued: removes cleanly from the fair queue.
	 * - If active: aborts `IHttpRequest::CancelRequest()` / `IEGA_LLMBackendPort::CancelChatRequest()`, frees the KV slot,
	 *   and promotes the next highest-priority round-robin queued request!
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Inference")
	bool CancelInferenceRequest(FGuid RequestId);

	/** Cancels all queued and active inference requests. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Inference")
	void CancelAllRequests();

	/** Cancels all queued and in-flight inference requests belonging to `NPCId` (e.g. immediately on NPC death). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Inference")
	int32 CancelRequestsForNPC(FName NPCId);

	/** Returns the effective concurrent KV-slot cap (`Clamp(Config.CoreAndTier.MaxConcurrentKVSlots, 1, 8)`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	int32 GetEffectiveMaxKVSlots() const;

	/** Returns the number of currently occupied active KV slots (`0 .. GetEffectiveMaxKVSlots()`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	int32 GetActiveSlotCount() const;

	/** Returns the number of requests currently waiting in the fair queue for a free KV slot. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	int32 GetQueuedRequestCount() const;

	/** Returns true if `RequestId` currently occupies an active KV slot. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	bool IsRequestActive(FGuid RequestId) const;

	/** Returns true if `RequestId` is currently waiting in the fair queue. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	bool IsRequestQueued(FGuid RequestId) const;

	/** Total number of requests actually launched into a backend/HTTP slot since subsystem initialization. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	int32 GetTotalDispatchedRequestCount() const;

	/**
	 * Switches dynamic KV compute quota between `AmbientWorldFocus` (full spare KV allocated to autonomous town
	 * reflections & NPC-to-NPC chats) and `PlayerDialogueFocus` (losslessly pauses background dequeue so player
	 * LOD0 responses receive 100% priority). Resuming `AmbientWorldFocus` immediately pumps queued background tasks.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Inference")
	void SetAttentionFocusMode(EEGA_AttentionFocusMode NewMode);

	/** Returns the active attention-driven compute quota mode. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	EEGA_AttentionFocusMode GetAttentionFocusMode() const;

	/** Returns how many queued background autonomous/consolidation requests are currently parked while in `PlayerDialogueFocus`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	int32 GetPausedBackgroundQueueCount() const;

	/** Maps a 5-tier `EEGA_CognitiveLOD` onto the 3-tier `EEGA_InferencePriority` ladder. */
	static EEGA_InferencePriority MapCognitiveLODToPriority(EEGA_CognitiveLOD LOD);

	// --------------------------------------------------------------------------------------------
	// Colab / OpenAI URL Derivation, Lightweight System 1 HTTP & Async Endpoint Health Probe
	// --------------------------------------------------------------------------------------------

	/** Derives OpenAI-compatible `/models` endpoint URL from `ApiBaseUrl`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	static FString BuildModelsUrl(const FString& ApiBaseUrl);

	/** Derives System 1 `/system1/evaluate` URL from `SensoryAndAntiAbuse.System1EndpointUrlOverride` or `CloudEndpoint.ApiBaseUrl`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	static FString DeriveSystem1EvaluateUrl(const FEGA_FeatureConfig& Config);

	/** Derives System 1 `/system1/health` URL from `SensoryAndAntiAbuse.System1EndpointUrlOverride` or `CloudEndpoint.ApiBaseUrl`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	static FString DeriveSystem1HealthUrl(const FEGA_FeatureConfig& Config);

	/**
	 * Dispatches a lightweight asynchronous System 1 HTTP classification request to `/system1/evaluate`.
	 * - NEVER occupies `MaxConcurrentKVSlots` or `WaitingQueue`.
	 * - Safe against `NM_Client` (`!HasPoolAuthority()`), empty URLs, missing keys, timeouts, and subsystem teardown.
	 * - Always invokes `OnCompleted` on the GameThread (including pre-flight validation errors); returns a valid `FGuid`
	 *   when the HTTP request is in-flight, or an invalid `FGuid()` if rejected pre-flight.
	 */
	FGuid EvaluateSystem1HttpAsync(
		const FEGA_System1HttpRequest& Request,
		FOnEGASystem1HttpCompleted OnCompleted);

	/** Cancels an in-flight auxiliary System 1 HTTP request if still active. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Inference")
	bool CancelSystem1HttpRequest(FGuid RequestId);

	/**
	 * Asynchronously probes both System 2 (`/v1/models`) and System 1 (`/system1/health`) endpoints using `Config`.
	 * Does not occupy `MaxConcurrentKVSlots`; delivers `FEGA_EndpointHealthStatus` once on the GameThread.
	 */
	void ProbeCloudEndpointHealthAsync(
		const FEGA_FeatureConfig& Config,
		FOnEGAEndpointHealthProbed OnCompleted);

	/** Convenience overload reading `UEGA_DeveloperSettings::GetActiveConfig()`. */
	void ProbeCloudEndpointHealthAsync(FOnEGAEndpointHealthProbed OnCompleted);

	/** Returns the number of currently in-flight auxiliary HTTP requests (System 1 + health probes). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	int32 GetActiveAuxiliaryHttpRequestCount() const;

	// --------------------------------------------------------------------------------------------
	// Thread-Safe SSE Frame Accumulator & Deterministic GameThread Callback Pump
	// --------------------------------------------------------------------------------------------

	/**
	 * Thread-safe SSE byte-stream processor used by BOTH `SetResponseBodyReceiveStreamDelegateV2` on the HTTP worker thread
	 * AND deterministic unit tests feeding multi-packet UTF-8 SSE chunks (`data: {...}\n\n` / `\r\n` / `data: [DONE]`).
	 *
	 * Preserves split multi-byte UTF-8 sequences (e.g. 3-byte Chinese characters split `1 + 2` bytes across chunks),
	 * wraps `delta.reasoning_content` or inline `<think>` cleanly into `FEGA_StreamingFieldParser`, and marshals all
	 * embodiment / sentence / completion callbacks onto the GameThread.
	 */
	bool ProcessRawSSEChunk(FGuid RequestId, TConstArrayView<uint8> RawSSEBytes);

	/** Convenience UTF-8 string view overload for `ProcessRawSSEChunk`. */
	bool ProcessRawSSEChunkUtf8(FGuid RequestId, FAnsiStringView RawSSEUtf8);

	/** Feeds decoded model output UTF-8 bytes directly (used by `IEGA_LLMBackendPort` chunk callbacks & mock responders). */
	bool PushDecodedModelUtf8Chunk(FGuid RequestId, TConstArrayView<uint8> DecodedUtf8Bytes);

	/** Explicitly finalizes an active manual/mock stream slot (`data: [DONE]` also finalizes automatically). */
	bool FinishManualInferenceRequest(FGuid RequestId, bool bSuccess = true, const FString& OptionalErrorOrFinalPayload = FString());

	/** Drains all pending worker-thread callbacks synchronously on the calling thread (deterministic for headless unit tests). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Inference")
	int32 FlushPendingGameThreadCallbacks();

	/** Looks up the `NPCId` and `TaskKind` of an active (or queued) inference request safely under `StateMutex`. */
	bool TryGetActiveSlotNPCInfo(const FGuid& RequestId, FName& OutNPCId, EEGA_InferenceTaskKind& OutTaskKind) const;

	// --------------------------------------------------------------------------------------------
	// Live LLM Connection Fault Detection, Classification & Debounced Broadcast
	// --------------------------------------------------------------------------------------------

	/** GameThread multicast delegate fired ONCE per fault incident until `AcknowledgeBackendConnectionFault()` is called. */
	FOnEGABackendConnectionFault& OnBackendConnectionFault();

	/**
	 * Classifies an inference failure into a transport fault kind.
	 * Returns `None` for `OfflineNoLLM`/`ScenarioSim`, intentional cancellations, or pure JSON schema parse errors.
	 */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	static EEGA_BackendConnectionFaultKind ClassifyTransportFault(
		const FString& BackendLabel,
		const FString& ErrorMessage,
		int32 HttpStatusCode,
		bool bWasCancelled);

	/**
	 * Records and broadcasts a live backend connection fault on the GameThread.
	 * Debounced via `bBackendConnectionFaultActive` so burst failures only trigger once until acknowledged;
	 * automatically sanitizes `SanitizedErrorDetail` via `FEGA_PromptInspectorRecorder::SanitizeNoSecrets`.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Inference")
	void ReportBackendConnectionFault(const FEGA_BackendConnectionFaultEvent& FaultEvent);

	/** Clears the active connection fault latch so future incidents can trigger again after recovery. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|Inference")
	void AcknowledgeBackendConnectionFault();

	/** Returns true while an unacknowledged backend connection fault is active. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	bool IsBackendConnectionFaultActive() const;

	/** Returns the most recently latched sanitized connection fault event. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|Inference")
	const FEGA_BackendConnectionFaultEvent& GetLastBackendConnectionFault() const;

	/** Resolves a concise backend label ("Agy CLI", "Colab", "API Key", "OfflineNoLLM", etc.) for diagnostics/fault classification. */
	static FString ResolveBackendDisplayLabel(
		const FEGA_FeatureConfig& Config,
		const TScriptInterface<IEGA_LLMBackendPort>& ActiveCustomBackend);

public:
	/** Fired when all KV slots are busy and a newly submitted request enters the waiting queue. */
	FEGA_OnRequestQueuedWaitingForSlot OnRequestQueuedWaitingForSlot;

	/** Fired on GameThread as each pre-speech field (`Subtext`, `FaceEmotion`, `LeakEmotion`, `Gesture`, `McpToolCall`) completes. */
	FEGA_OnPoolEarlyFieldReady OnEarlyFieldReady;

	/** Fired on GameThread once pre-speech embodiment header is ready — BEFORE `Speech` finishes streaming. */
	FEGA_OnPoolPreSpeechEmbodimentReady OnPreSpeechEmbodimentReady;

	/** Fired on GameThread for each punctuation-sliced sentence chunk inside `Speech`. */
	FEGA_OnPoolSpeechSentenceChunk OnSpeechSentenceChunk;

	/** Fired on GameThread when an inference slot completes, errors, or cancels. */
	FEGA_OnPoolInferenceCompleted OnInferenceCompleted;

private:
	struct FQueuedInferenceEntry
	{
		FEGA_InferencePoolRequest Request;
		FEGA_InferencePoolCallbacks Callbacks;
		uint64 EnqueueSequence = 0;
	};

	struct FActiveInferenceSlot
	{
		static constexpr int32 MaxHttpDiagnosticPrefixBytes = 2048;
		static constexpr int32 MaxNonSSEFallbackBytes = 262144;

		FActiveInferenceSlot();
		~FActiveInferenceSlot();

		FEGA_InferencePoolRequest Request;
		FEGA_InferencePoolCallbacks Callbacks;
		FEGA_LLMChatRequest CompiledChatRequest;
		FGuid BackendRequestId;
		TScriptInterface<IEGA_LLMBackendPort> LaunchingCustomBackend;
		TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> HttpRequest;
		FEGA_StreamingFieldParser StreamParser;
		TArray<uint8> PendingSSELineBytes;
		TArray<uint8> PendingMultiLineSSEDataBytes;
		TArray<uint8> NonSSEFallbackRawBytes;
		TArray<uint8> RawContentUtf8Buffer;
		TArray<uint8> RawHttpDiagnosticPrefixBytes;
		TArray<uint8> ExplicitReasoningUtf8Buffer;
		double StartTimeSeconds = 0.0;
		double FirstTokenTimeSeconds = -1.0;
		bool bEngineActiveSnapshot = true;
		bool bReceivedAnyChunk = false;
		bool bSawAnySSEFrame = false;
		bool bInSyntheticReasoningThinkBlock = false;
		bool bUsedCustomBackend = false;
		bool bUsedMockDispatch = false;
		bool bFinalized = false;
	};

	struct FHttpStreamWorkerBridge
	{
		FCriticalSection Mutex;
		UEGA_InferencePoolSubsystem* OwningSubsystem = nullptr;
	};

	FEGA_LLMChatRequest BuildCompiledChatRequest(
		const FEGA_InferencePoolRequest& PoolRequest,
		const FEGA_FeatureConfig& Config) const;

	static FName NormalizeSubjectScheduleKey(FName RawSubjectKey);
	static int32 GetPriorityTierIndex(EEGA_InferencePriority Priority);

	int32 SelectNextQueuedEntryIndexLocked() const;
	void RecordSubjectDispatchedLocked(EEGA_InferencePriority Priority, FName NormalizedSubjectKey);
	void MarkRequestFinishedIdLocked(const FGuid& RequestId);
	bool WasRequestRecentlyFinishedLocked(const FGuid& RequestId) const;

	void PumpFairScheduler(TArray<TFunction<void()>>& OutDeferredCallbacks);

	void FeedSlotContentBytesLocked(
		FActiveInferenceSlot& Slot,
		TConstArrayView<uint8> ContentBytes,
		TArray<TFunction<void()>>& OutDeferredCallbacks);
	void FeedOpenAIDeltaOrMessageFieldsLocked(
		FActiveInferenceSlot& Slot,
		const TArray<uint8>& ReasoningUtf8,
		const TArray<uint8>& ContentUtf8,
		bool bCloseReasoningImmediately,
		TArray<TFunction<void()>>& OutDeferredCallbacks);
	void ProcessSingleSSEDataEventBytesLocked(
		FActiveInferenceSlot& Slot,
		TConstArrayView<uint8> DataPayloadBytes,
		bool& bOutHitDoneSentinel,
		TArray<TFunction<void()>>& OutDeferredCallbacks);
	bool ProcessNonStreamingHttpResponseBytes(const FGuid& RequestId, TConstArrayView<uint8> RawResponseBytes);
	void BindParserCallbacksForSlot(FActiveInferenceSlot& Slot, TArray<TFunction<void()>>*& ActiveCallbackCollectorPtr);

	FEGA_InferenceCompletionResult BuildCompletionResultLocked(
		FActiveInferenceSlot& Slot,
		bool bSuccess,
		bool bCancelled,
		const FString& ErrorOrFinalPayload);

	void CompleteSlotAndPromoteNext(
		const FGuid& RequestId,
		bool bSuccess,
		bool bCancelled,
		const FString& ErrorOrFinalPayload,
		int32 HttpStatusCode = 0);

	void DispatchOrQueueCallbacks(TArray<TFunction<void()>>&& CallbacksToDispatch);
	bool DispatchBuiltInHttpSSERequest(
		const FGuid& RequestId,
		EEGA_InferenceTaskKind TaskKind,
		const FEGA_LLMChatRequest& ChatRequest,
		const FEGA_FeatureConfig& Config,
		TSharedPtr<IHttpRequest, ESPMode::ThreadSafe>& OutHttpRequest,
		FString& OutImmediateError);

private:
	mutable FCriticalSection StateMutex;
	TMap<FGuid, TUniquePtr<FActiveInferenceSlot>> ActiveSlots;
	TArray<FQueuedInferenceEntry> WaitingQueue;
	TArray<FName> SubjectDispatchOrderByPriority[3];
	TArray<FGuid> RecentlyFinishedRequestIds;
	uint64 NextEnqueueSequence = 1;
	int32 TotalDispatchedCount = 0;

	mutable FCriticalSection CallbackQueueMutex;
	TArray<TFunction<void()>> PendingGameThreadCallbacks;

	UPROPERTY(Transient)
	TScriptInterface<IEGA_LLMBackendPort> CustomLLMBackend;

	FOnMockInferenceDispatch MockInferenceDispatch;
	TMap<FString, FString> OriginBoundApiKeys;
	TOptional<bool> AuthorityOverrideForTesting;
	TMap<FGuid, TSharedPtr<IHttpRequest, ESPMode::ThreadSafe>> ActiveAuxHttpRequests;
	TSharedPtr<FHttpStreamWorkerBridge, ESPMode::ThreadSafe> WorkerBridge;
	TWeakObjectPtr<UEGA_InferencePoolSubsystem> CachedWeakSelf;
	std::atomic<bool> bShuttingDown{ false };
	bool bIsPumpingScheduler = false;
	EEGA_AttentionFocusMode AttentionFocusMode = EEGA_AttentionFocusMode::AmbientWorldFocus;

	FOnEGABackendConnectionFault BackendConnectionFaultDelegate;
	bool bBackendConnectionFaultActive = false;
	FEGA_BackendConnectionFaultEvent LastBackendConnectionFault;
	IConsoleObject* SimulateConnectionFaultConsoleCmd = nullptr;

	TArray<TFunction<void()>>* CurrentLockedCallbackSink = nullptr;
};
