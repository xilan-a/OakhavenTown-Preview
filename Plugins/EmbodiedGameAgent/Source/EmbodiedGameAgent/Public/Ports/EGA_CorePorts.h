// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"
#include "Types/EGA_CoreTypes.h"
#include "EGA_CorePorts.generated.h"

class AActor;
struct FEGA_ActionStep;
struct FEGA_MCPToolCallPayload;

/**
 * Symbolic descriptor of a physical item or piece of evidence currently held/presented by an actor (Master TDD v3.0 §3.1 & §9.4).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_HeldEvidenceDescriptor
{
	GENERATED_BODY()

	/** Symbolic item identifier (NAME_None if hands are empty). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	FName ItemId = NAME_None;

	/** Human-readable item display name. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	FText DisplayName;

	/** Hidden forensic/narrative metadata injected into Harness when presented as physical evidence. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	FString HiddenMetadataSummary;

	/** Symbolic tags associated with the held object (e.g. EGA.State.Bloodstained, EGA.Knowledge.MurderClue). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports", meta = (Categories = "EGA"))
	FGameplayTagContainer EvidenceTags;

	/** True when this held item counts as high-weight (0.85+) physical evidence. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	bool bIsPhysicalEvidence = false;
};

/**
 * Symbolic time-of-day and weather snapshot for Harness sensory context (Master TDD v3.0 §3.1).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_TimeWeatherSnapshot
{
	GENERATED_BODY()

	/** Authoritative game calendar day index (>= 1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	int32 DayIndex = 1;

	/** Calendar year from UDSC (e.g. 2026). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	int32 Year = 2026;

	/** Calendar month in [1..12]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports", meta = (ClampMin = "1", ClampMax = "12"))
	int32 Month = 1;

	/** Calendar day of month in [1..31]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports", meta = (ClampMin = "1", ClampMax = "31"))
	int32 DayOfMonth = 1;

	/** Day of week in [0..6] (0 = Monday .. 6 = Sunday). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports", meta = (ClampMin = "0", ClampMax = "6"))
	int32 DayOfWeek = 0;

	/** Active season identifier from UDSC (e.g. Spring / Summer / Autumn / Winter). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	FName SeasonId = NAME_None;

	/** Active calendar holiday/market/festival name if any (empty on ordinary days). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	FString CalendarEventName;

	/** Normalized 24-hour clock [0.0 .. 24.0). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	float HourOfDay = 12.0f;

	/** Concise symbolic weather label (e.g. "Clear", "HeavyRain", "Fog"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	FString WeatherSummary = TEXT("Clear");

	/** True during nighttime hours. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	bool bIsNight = false;

	/** Optional active macro environment tags under EGA.*. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports", meta = (Categories = "EGA"))
	FGameplayTagContainer EnvironmentTags;

	/** Formats compact calendar date + weekday + season + event label for prompts & telemetry. */
	FString FormatDateCompact() const
	{
		static const TCHAR* WeekdayNames[7] = {
			TEXT("周一"), TEXT("周二"), TEXT("周三"), TEXT("周四"), TEXT("周五"), TEXT("周六"), TEXT("周日")
		};
		const int32 ClampedDow = FMath::Clamp(DayOfWeek, 0, 6);
		FString Out = FString::Printf(
			TEXT("%04d-%02d-%02d(%s)"),
			Year,
			FMath::Clamp(Month, 1, 12),
			FMath::Clamp(DayOfMonth, 1, 31),
			WeekdayNames[ClampedDow]);
		if (!SeasonId.IsNone())
		{
			Out += FString::Printf(TEXT(" %s"), *SeasonId.ToString());
		}
		if (!CalendarEventName.IsEmpty())
		{
			Out += FString::Printf(TEXT(" [%s]"), *CalendarEventName);
		}
		return Out;
	}
};

/**
 * Unified System 2 streaming structured-output chat request passed to IEGA_LLMBackendPort (Master TDD v3.0 §1.2 & §5.3).
 */
struct EMBODIEDGAMEAGENT_API FEGA_LLMChatRequest
{
	FGuid RequestId = FGuid::NewGuid();
	FString SystemPrompt;
	FString UserPrompt;
	FString JsonSchemaString;
	FString GbnfGrammarString;
	FString SchemaName = TEXT("EGA_ActorStreamOutput");
	float Temperature = 0.7f;
	int32 MaxTokens = 256;
	float TimeoutSeconds = 15.0f;
	bool bStream = true;
};

/** Fired as raw UTF-8 stream bytes/characters arrive from the LLM backend. */
DECLARE_DELEGATE_TwoParams(FEGA_OnLLMStreamChunk, const FGuid& /*RequestId*/, FAnsiStringView /*Utf8Chunk*/);

/** Fired once on the GameThread when the LLM request finishes or errors out. */
DECLARE_DELEGATE_ThreeParams(FEGA_OnLLMRequestCompleted, const FGuid& /*RequestId*/, bool /*bSuccess*/, const FString& /*FullResponseOrError*/);

/** Fired when a sentence TTS synthesis request completes with mono PCM float samples [-1.0..1.0]. */
DECLARE_DELEGATE_FourParams(FEGA_OnTTSSynthesisCompleted, const FGuid& /*RequestId*/, bool /*bSuccess*/, const TArray<float>& /*PcmSamples*/, int32 /*SampleRate*/);

/**
 * Compact Opus-compressed audio chunk payload distributed by server to players within an NPC's hearing radius.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_TTSOpusPacket
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio")
	FGuid RequestId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio")
	FName NPCId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio")
	int32 SequenceIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio")
	int32 SampleRate = 24000;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio")
	int32 Channels = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio")
	EEGA_TTSTier SynthesisTier = EEGA_TTSTier::GatewayOpus;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio")
	bool bIsFinalPacket = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio")
	float EstimatedDurationMs = 0.0f;

	/** Encoded Opus packet bytes (or raw PCM16 fallback when Opus codec unavailable in headless stubs). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio")
	TArray<uint8> PayloadBytes;
};

/**
 * Extended streaming emotion TTS request supporting voice profile, speech rate, tier preference & audible culling.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_TTSSynthesisRequest
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio")
	FName NPCId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio")
	FString SentenceText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio")
	FName VoiceId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio")
	EEGA_FaceEmotion EmotionHint = EEGA_FaceEmotion::Neutral;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio", meta = (ClampMin = "0.7", ClampMax = "1.4"))
	float SpeechRate = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio")
	EEGA_TTSTier PreferredTier = EEGA_TTSTier::GatewayOpus;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Audio", meta = (ClampMin = "100.0"))
	float AudibleRadiusCm = 1500.0f;
};

/** Fired as streaming Opus audio chunks arrive for multiplayer spatial broadcast. */
DECLARE_DELEGATE_OneParam(FEGA_OnTTSOpusPacketReady, const FEGA_TTSOpusPacket& /*Packet*/);

// ------------------------------------------------------------------------------------------------
// 1. Inventory & Physical Evidence Hexagonal Port (Zero NormalInventory hard dependency)
// ------------------------------------------------------------------------------------------------

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_InventoryPort : public UInterface
{
	GENERATED_BODY()
};

class EMBODIEDGAMEAGENT_API IEGA_InventoryPort
{
	GENERATED_BODY()

public:
	/** Authoritative check whether this inventory holds at least MinQuantity of ItemId. */
	virtual bool HasItem(FName ItemId, int32 MinQuantity = 1) const = 0;

	/** Queries exact available stack quantity of ItemId. */
	virtual int32 GetItemQuantity(FName ItemId) const = 0;

	/** Executes authoritative item transfer/gift to TargetRecipient; returns false if rejected. */
	virtual bool TransferOrGiftItem(AActor* TargetRecipient, FName ItemId, int32 Quantity) = 0;

	/** Returns authoritative base unit cost for ItemId used by Sovereignty Gate price-floor clamping. */
	virtual float QueryItemBaseCost(FName ItemId) const = 0;

	/** Populates OutDescriptor if the actor is currently holding/presenting an inspectable item or evidence. */
	virtual bool GetHeldEvidenceDescriptor(FEGA_HeldEvidenceDescriptor& OutDescriptor) const = 0;
};

// ------------------------------------------------------------------------------------------------
// 2. Quest Sovereignty Guard & Static Dialogue Fallback Port (Zero SimpleDialogue_Quest hard dependency)
// ------------------------------------------------------------------------------------------------

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_QuestGuardPort : public UInterface
{
	GENERATED_BODY()
};

class EMBODIEDGAMEAGENT_API IEGA_QuestGuardPort
{
	GENERATED_BODY()

public:
	/** Returns true if ItemId is currently protected by main-quest progression locks and cannot be destroyed/gifted. */
	virtual bool IsQuestProtectedItem(FName ItemId) const = 0;

	/** Invoked when bEnableEmergentAgentEngine == false to route interaction cleanly into legacy static dialogue trees. */
	virtual bool TriggerFallbackStaticDialogue(AActor* InitiatorActor, FName NpcId) = 0;
};

// ------------------------------------------------------------------------------------------------
// 3. Authoritative Time & Weather Port (Zero UDSController hard dependency)
// ------------------------------------------------------------------------------------------------

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_TimeWeatherPort : public UInterface
{
	GENERATED_BODY()
};

class EMBODIEDGAMEAGENT_API IEGA_TimeWeatherPort
{
	GENERATED_BODY()

public:
	/** Returns current authoritative calendar day index used for episodic memory decay. */
	virtual int32 GetCurrentDayIndex() const = 0;

	/** Captures symbolic time and weather state for Harness slot #5 injection. */
	virtual FEGA_TimeWeatherSnapshot GetTimeWeatherSnapshot() const = 0;

	/** Formats a deterministic compact string from GetTimeWeatherSnapshot(). */
	virtual FString FormatTimeWeatherCompact() const;
};

// ------------------------------------------------------------------------------------------------
// 4. Observable Appearance & Disguise Port (Master TDD v3.0 §9.3)
// ------------------------------------------------------------------------------------------------

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_AppearancePort : public UInterface
{
	GENERATED_BODY()
};

class EMBODIEDGAMEAGENT_API IEGA_AppearancePort
{
	GENERATED_BODY()

public:
	/** Writes currently visible appearance/disguise tags (EGA.Appearance.*) into OutAppearanceTags. */
	virtual void GetActiveAppearanceTags(FGameplayTagContainer& OutAppearanceTags) const = 0;

	/** Returns true if the actor is actively wearing a disguise concealing baseline identity. */
	virtual bool IsCurrentlyDisguised() const { return false; }

	/** Builds a deterministic sorted "+"-joined appearance signature key for Region_Social_Epithets lookup. */
	virtual FString BuildAppearanceSignatureKey() const;
};

// ------------------------------------------------------------------------------------------------
// 5. System 2 LLM Inference Backend Port (Cloud Tier 3 / Mock / Future Local llama.cpp)
// ------------------------------------------------------------------------------------------------

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_LLMBackendPort : public UInterface
{
	GENERATED_BODY()
};

class EMBODIEDGAMEAGENT_API IEGA_LLMBackendPort
{
	GENERATED_BODY()

public:
	/** Submits an asynchronous structured chat request and returns its tracking RequestId. */
	virtual FGuid SubmitStreamingChatRequest(
		const FEGA_LLMChatRequest& Request,
		FEGA_OnLLMStreamChunk OnChunk,
		FEGA_OnLLMRequestCompleted OnCompleted) = 0;

	/** Cancels an in-flight request if still active. */
	virtual bool CancelChatRequest(const FGuid& RequestId) = 0;

	/** Returns true when backend credentials/weights are ready to serve requests. */
	virtual bool IsBackendAvailable() const { return true; }
};

// ------------------------------------------------------------------------------------------------
// 6. Streaming Sentence-Chunk TTS Port (Master TDD v3.0 §7.3 Track 1)
// ------------------------------------------------------------------------------------------------

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_TTSPort : public UInterface
{
	GENERATED_BODY()
};

class EMBODIEDGAMEAGENT_API IEGA_TTSPort
{
	GENERATED_BODY()

public:
	/** Synthesizes a single punctuation-split sentence chunk into mono PCM audio asynchronously. */
	virtual FGuid SynthesizeSentenceChunk(
		const FString& SentenceText,
		FName VoiceId,
		EEGA_FaceEmotion EmotionHint,
		FEGA_OnTTSSynthesisCompleted OnCompleted) = 0;

	/** Extended streaming emotion TTS synthesis supporting speech rate, tier fallback & Opus chunk callback. */
	virtual FGuid SynthesizeSentenceChunkEx(
		const FEGA_TTSSynthesisRequest& Request,
		FEGA_OnTTSSynthesisCompleted OnCompleted,
		FEGA_OnTTSOpusPacketReady OnOpusPacket = FEGA_OnTTSOpusPacketReady())
	{
		return SynthesizeSentenceChunk(Request.SentenceText, Request.VoiceId, Request.EmotionHint, OnCompleted);
	}

	/**
	 * System 1 Pre-TTFT (<120ms) instant non-verbal vocal filler hook (gasp/scoff/sigh/hmm) masking LLM+TTS first-packet latency.
	 * Returns true when a spatialized vocal filler cue was triggered.
	 */
	virtual bool TriggerPreTTFTVocalFiller(
		AActor* SpeakerActor,
		EEGA_VocalFillerKind FillerKind,
		EEGA_FaceEmotion EmotionHint)
	{
		return false;
	}

	/** Cancels an active synthesis task (e.g. when dialogue is interrupted). */
	virtual bool CancelSynthesis(const FGuid& RequestId) = 0;

	/** Cancels all active audio & in-flight TTS requests for SpeakerActor with short fade-out (default 80ms). */
	virtual void CancelAllForActor(AActor* SpeakerActor, float FadeOutMs = 80.0f) {}

	/** Returns the currently active TTS deployment tier (GatewayOpus / LocalLightweight / PreRecordedFiller). */
	virtual EEGA_TTSTier GetActiveTTSTier() const { return EEGA_TTSTier::LocalLightweight; }
};

// ------------------------------------------------------------------------------------------------
// 6B. Dual-Axis Visual Motion Style Port (Zero AnimGen Hard Coupling inside EGA Plugin)
// ------------------------------------------------------------------------------------------------

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_MotionStylePort : public UInterface
{
	GENERATED_BODY()
};

/**
 * Hexagonal output port decoupling EGA's semantic locomotion/emotion/SmartObject style intent from
 * host animation backends (e.g. UE 5.9 `AnimGen` in `CookerBridge`, GASP, or BlendSpace fallbacks).
 */
class EMBODIEDGAMEAGENT_API IEGA_MotionStylePort
{
	GENERATED_BODY()

public:
	/** Applies updated dual-axis Archetype + 12-Mood + StateOverlay & SmartObject anticipation style to TargetNPC. */
	virtual void ApplyMotionStyleState(AActor* TargetNPC, const FEGA_ReplicatedMotionStyleState& MotionStyleState) = 0;

	/** Notifies host motion backend when precision SmartObject/ContextualAnim takes over or releases limb contacts. */
	virtual void NotifySmartObjectHandoff(
		AActor* TargetNPC,
		bool bEnteringSmartObject,
		FName SmartObjectId,
		const FTransform& SlotTransform) = 0;

	/** Maps EGA Cognitive LOD to AnimGen LODLevel & EvaluationPeriodInFrames budget (LOD0=0/0f, LOD1=1/2.5f, LOD2+=fallback). */
	virtual void UpdateCognitiveLODMotionBudget(
		AActor* TargetNPC,
		EEGA_CognitiveLOD CognitiveLOD,
		int32& OutAnimGenLODLevel,
		float& OutEvalPeriodInFrames) = 0;
};

// ------------------------------------------------------------------------------------------------
// 7. 60FPS Audio-to-Viseme LipSync Port (Master TDD v3.0 §7.3 Track 2)
// ------------------------------------------------------------------------------------------------

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_LipSyncPort : public UInterface
{
	GENERATED_BODY()
};

class EMBODIEDGAMEAGENT_API IEGA_LipSyncPort
{
	GENERATED_BODY()

public:
	/** Feeds decoded mono PCM waveform samples into the lower-face viseme solver. */
	virtual void PushPcmSamplesToViseme(TConstArrayView<float> PcmSamples, int32 SampleRate) = 0;

	/** Lightweight procedural fallback: drives jaw/lip curves from normalized [0..1] audio envelope. */
	virtual void PushAmplitudeEnvelopeToViseme(float NormalizedEnvelope01) = 0;

	/** Resets lower-face viseme curves to neutral rest pose when speech stops. */
	virtual void ResetVisemeState() = 0;
};

// ------------------------------------------------------------------------------------------------
// 8. SmartObject Workstation Port (Decouples StateTree Work Tasks from Level Stations)
// ------------------------------------------------------------------------------------------------

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_SmartObjectStationPort : public UInterface
{
	GENERATED_BODY()
};

class EMBODIEDGAMEAGENT_API IEGA_SmartObjectStationPort
{
	GENERATED_BODY()

public:
	/** Attempts to claim and occupy this physical station for `WorkerActor`; returns false if already occupied by another worker. */
	virtual bool OccupyStation(AActor* WorkerActor) = 0;

	/** Releases occupation held by `WorkerActor` (or cleans up stale claim). */
	virtual void VacateStation(AActor* WorkerActor) = 0;

	/**
	 * Transient physical work posture entry called by StateTree `Work_OccupyStation` `EnterState`.
	 * Attaches physical station presence (and ensures job skills are assigned) without duplicating/leaking job ownership.
	 */
	virtual bool BeginWorkPostureAtStation(AActor* WorkerActor) { return OccupyStation(WorkerActor); }

	/**
	 * Transient physical work posture exit called by StateTree `Work_OccupyStation` `ExitState`.
	 * Clears physical station presence ONLY — preserves the NPC's long-lived Job/Shift assignment and job skills!
	 */
	virtual void EndWorkPostureAtStation(AActor* WorkerActor) { VacateStation(WorkerActor); }

	/** Returns true when a worker currently occupies this station. */
	virtual bool IsStationOccupied() const { return false; }

	/** Returns the current occupant actor (nullptr if free). */
	virtual AActor* GetStationOccupantActor() const { return nullptr; }

	/** Returns the primary `EGA.Skill.*` or domain role tag associated with this station. */
	virtual FGameplayTag GetStationSkillTag() const { return FGameplayTag(); }

	/** Returns the world transform where a worker should stand/face while operating this station. */
	virtual FTransform GetStationWorkTransform() const { return FTransform::Identity; }

	/** Returns the logical anchor/station identifier (e.g. `TavernBarStation`, `GuardDeskStation`). */
	virtual FName GetStationAnchorId() const { return NAME_None; }
};

// ------------------------------------------------------------------------------------------------
// 10. Sensory Event Source Port (Structured Crime / Corpse / Witnessed Action Discovery)
// ------------------------------------------------------------------------------------------------

/** Structured sensory descriptor returned by perceived actors/props implementing `IEGA_SensoryEventSourcePort`. */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_PerceivedSensoryCue
{
	GENERATED_BODY()

	/** Symbolic verb (`EGA.Verb.*`) or corpse/crime state (`EGA.State.*`) conveyed to `SensoryTranscriberComponent`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports", meta = (Categories = "EGA.Verb,EGA.State"))
	FGameplayTag CueTag;

	/** Optional actor/subject key associated with the witnessed action (falls back to transcriber identity resolution if None). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	FName SubjectId = NAME_None;

	/** Victim identifier when `bIsCorpseOrCrimeScene` is true (e.g. `BardFinn`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	FName VictimId = NAME_None;

	/** Logical location key (`Tavern`, `AlleyBack`, etc.). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	FName LocationId = NAME_None;

	/** Normalized shock/severity weight in [0, 1] used to scale Fear/Disgust appraisal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	float BaseSeverity01 = 0.0f;

	/** True when this cue represents a corpse or aftermath scene (`TranscribeDiscoveredCorpseOrScene`) rather than a live action (`TranscribeWitnessedEvent`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Ports")
	bool bIsCorpseOrCrimeScene = false;
};

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_SensoryEventSourcePort : public UInterface
{
	GENERATED_BODY()
};

class EMBODIEDGAMEAGENT_API IEGA_SensoryEventSourcePort
{
	GENERATED_BODY()

public:
	/** Inspects the source actor and fills `OutCue` if it currently projects a witnessable verb or corpse/crime scene state. */
	virtual bool DescribePerceivedSensoryCue(const AActor* ObserverActor, FEGA_PerceivedSensoryCue& OutCue) const = 0;
};

// ------------------------------------------------------------------------------------------------
// 11. Unified World Interactable Port (Decouples Generic HTN-lite Action Plans from Specific Props)
// ------------------------------------------------------------------------------------------------

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_WorldInteractablePort : public UInterface
{
	GENERATED_BODY()
};

/**
 * Generic physical world object interaction port implemented by doors, anvils, chests, counters, beds, etc.
 * Allows data-driven `FEGA_ActionStep` plans (`ResolveTarget` -> `MoveTo` -> `InteractPort`) to execute any
 * new prop/tool in `ST_EGA_NPCMaster::State_ExecuteActionPlan` without modifying the StateTree asset!
 */
class EMBODIEDGAMEAGENT_API IEGA_WorldInteractablePort
{
	GENERATED_BODY()

public:
	/** Returns the semantic `EGA.Interactable.*` tag categorizing this world interactable. */
	virtual FGameplayTag GetInteractablePortTag() const = 0;

	/** Returns the canonical logical identifier (e.g. `CellarDoor`, `ForgeAnvil`, `LootChest`). */
	virtual FName GetInteractablePortId() const { return NAME_None; }

	/** Returns the navigable world approach point for AI movement toward this interactable. */
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const { return FVector::ZeroVector; }

	/** Non-mutating readiness check; returns false and populates `OutBlockedReason` when currently blocked. */
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const
	{
		OutBlockedReason.Reset();
		return true;
	}

	/**
	 * Server-authoritative physical interaction execution.
	 * Returns false and writes a concise machine-readable `OutFailureReason` (e.g. `Cellar_Door_Locked`, `Anvil_Cold`)
	 * on failure so `State_ExecuteActionPlan` pushes `[ActionFailed: <Action>, Reason: <Reason>]` directly to `@Depth 0`.
	 */
	virtual bool ExecutePortInteraction(
		AActor* RequestingActor,
		FName ItemOrParamId,
		const FString& ExtraArgsJson,
		FString& OutFailureReason) = 0;
};

// ------------------------------------------------------------------------------------------------
// 12. Pluggable External MCP Tool Handler Port (Host / Bridge Extensibility without Core Coupling)
// ------------------------------------------------------------------------------------------------

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_MCPToolHandlerPort : public UInterface
{
	GENERATED_BODY()
};

/**
 * Hexagonal extension port allowing host modules (e.g. `CookerBridge` for cooking, farming, building, or mini-games)
 * to plug custom domain MCP tool validation, synchronous execution, or custom `FEGA_ActionStep` synthesis into
 * `UEGA_MCPBridgeSubsystem` without adding sibling plugin dependencies inside `EmbodiedGameAgent`.
 */
class EMBODIEDGAMEAGENT_API IEGA_MCPToolHandlerPort
{
	GENERATED_BODY()

public:
	/** Returns true when this handler owns `ToolName` (or `StateTreeEventTag`). */
	virtual bool CanHandleMCPTool(const FString& ToolName, FGameplayTag StateTreeEventTag) const = 0;

	/**
	 * Optional authoritative domain validation invoked after built-in `FEGA_SovereigntyGateSolver` approval.
	 * Returning false rejects the call and pushes `OutRejectionReason` into `@Depth 0` feedback.
	 */
	virtual bool ValidateMCPToolCallAuthoritative(
		FName NPCId,
		AActor* NPCActor,
		AActor* TargetRecipientActor,
		const FEGA_MCPToolCallPayload& ToolCall,
		FString& OutRejectionReason) const
	{
		OutRejectionReason.Reset();
		return true;
	}

	/**
	 * Optional custom `FEGA_ActionStep` generator overriding default intent steps before `OnMCPIntentApproved` dispatch.
	 * Return true when `OutCustomSteps` was populated.
	 */
	virtual bool BuildCustomActionPlanSteps(
		FName NPCId,
		AActor* NPCActor,
		AActor* TargetRecipientActor,
		const FEGA_MCPToolCallPayload& ToolCall,
		TArray<FEGA_ActionStep>& OutCustomSteps) const
	{
		return false;
	}

	/**
	 * Optional immediate server-authoritative execution hook.
	 * - Return `true` when the handler fully handled execution synchronously.
	 * - Return `false` with a non-empty `OutFailureReason` to report a synchronous execution failure to `@Depth 0`.
	 * - Return `false` with an empty `OutFailureReason` to fall through to normal StateTree ActionPlan dispatch.
	 */
	virtual bool ExecuteToolCallSynchronously(
		FName NPCId,
		AActor* NPCActor,
		AActor* TargetRecipientActor,
		const FEGA_MCPToolCallPayload& ToolCall,
		FString& OutFailureReason)
	{
		OutFailureReason.Reset();
		return false;
	}
};

// ------------------------------------------------------------------------------------------------
// 13. Dual-Mode Dialogue Presentation Port (Zero SDQ Hard Coupling inside EGA Plugin — V2 M2)
// ------------------------------------------------------------------------------------------------

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_DialoguePresentationPort : public UInterface
{
	GENERATED_BODY()
};

class EMBODIEDGAMEAGENT_API IEGA_DialoguePresentationPort
{
	GENERATED_BODY()

public:
	/** Displays a non-blocking floating bar utterance with 1..3 quick options without locking movement. */
	virtual bool ShowNonBlockingUtterance(
		AActor* SpeakerActor,
		AActor* TargetPlayer,
		const FString& LineText,
		const TArray<FEGA_QuickReplyOption>& QuickOptions,
		float BreakDistanceCm = 450.0f)
	{
		return false;
	}

	/** Seamlessly upgrades an active non-blocking session to a focused blocking modal (trade/evidence/fine). */
	virtual bool UpgradeToBlockingModal(AActor* SpeakerActor, AActor* TargetPlayer, FName UpgradeReasonTag)
	{
		return false;
	}

	/** Dismisses any active dialogue UI presentation for the given speaker/player pair. */
	virtual void DismissDialoguePresentation(AActor* SpeakerActor, AActor* TargetPlayer) {}

	/**
	 * EGA v4 RC-1: Immediately releases active conversation lock when an NPC exits dialogue or departs on a Task,
	 * while keeping the NPC's final spoken line visible in the non-blocking bar for `BubbleHoldSeconds` (~4s).
	 */
	virtual void ReleaseConversationLockKeepBubble(
		AActor* SpeakerActor,
		AActor* TargetPlayer,
		const FString& FinalSpeechText,
		float BubbleHoldSeconds = 4.0f)
	{
		DismissDialoguePresentation(SpeakerActor, TargetPlayer);
	}

	/**
	 * EGA v4.1: Dynamically injects or replaces 1..3 concise quick-reply options (`Shift+1/2/3`)
	 * in the active Player dialogue UI (e.g. accept/negotiate/decline quest or interrogation choices).
	 */
	virtual bool InjectRuntimeDialogueOptions(
		AActor* SpeakerActor,
		AActor* TargetPlayer,
		const TArray<FString>& Options,
		const FString& PromptHint = FString())
	{
		return false;
	}

	/**
	 * EGA v4.1.2: Injects 1..3 structured quick-reply options carrying stable machine-readable `OptionId`s
	 * (e.g. `SDQ_AcceptQuest:<Guid>`, `SDQ_DeclineQuest:<Guid>`) alongside player-visible `Label`s.
	 * Default fallback extracts display labels and delegates to `InjectRuntimeDialogueOptions`.
	 */
	virtual bool InjectStructuredDialogueOptions(
		AActor* SpeakerActor,
		AActor* TargetPlayer,
		const TArray<FEGA_QuickReplyOption>& StructuredOptions,
		const FString& PromptHint = FString())
	{
		TArray<FString> Labels;
		Labels.Reserve(StructuredOptions.Num());
		for (const FEGA_QuickReplyOption& Opt : StructuredOptions)
		{
			const FString LabelStr = Opt.Label.ToString().TrimStartAndEnd();
			if (!LabelStr.IsEmpty()) Labels.Add(LabelStr);
		}
		return InjectRuntimeDialogueOptions(SpeakerActor, TargetPlayer, Labels, PromptHint);
	}

	/**
	 * EGA v4.1: Switches an active Player dialogue presentation between non-blocking walk-and-talk
	 * and blocking focus mode, or toggles paused state cleanly.
	 */
	virtual bool SetActiveDialogueMode(
		AActor* SpeakerActor,
		AActor* TargetPlayer,
		bool bBlockingMode,
		bool bPaused = false)
	{
		if (bBlockingMode) return UpgradeToBlockingModal(SpeakerActor, TargetPlayer, FName(TEXT("SetActiveDialogueMode")));
		return false;
	}

	/**
	 * EGA v4.1: Authoritatively forces a Guard interrogation / confrontation session (`ForceInterrupt`),
	 * preempting movement/other chats and displaying `OpeningLine` with legal `Options` (`Shift+1/2/3`).
	 */
	virtual bool ForceStartInterrogationSession(
		AActor* GuardActor,
		AActor* TargetActor,
		const FString& OpeningLine,
		const TArray<FString>& Options,
		bool bBlockingMode = true)
	{
		return false;
	}
};

// ------------------------------------------------------------------------------------------------
// 14. World Economy & Real Stock Port (Zero NormalInventory Coupling inside EGA Plugin — V2 M1/M3)
// ------------------------------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_EconomyStockQuery
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	FName StationId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	FName ItemId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	int32 AvailableStock = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	int32 MaxStock = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	int32 UnitPriceCoins = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	bool bSoldOut = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	bool bOwnerDeceasedOrClosed = false;
};

/** Public open-shelf shop catalog entry readable by any customer (never exposes private backroom stock). */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_PublicShopCatalogEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	FName ItemId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	int32 AvailableStock = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	int32 UnitPriceCoins = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Economy")
	bool bInfiniteStock = false;
};

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_WorldEconomyPort : public UInterface
{
	GENERATED_BODY()
};

class EMBODIEDGAMEAGENT_API IEGA_WorldEconomyPort
{
	GENERATED_BODY()

public:
	virtual bool QueryStationStock(FName StationId, FName ItemId, FEGA_EconomyStockQuery& OutStock) const
	{
		OutStock = FEGA_EconomyStockQuery();
		return false;
	}

	virtual bool ConsumeStationStock(FName StationId, FName ItemId, int32 Quantity, AActor* ConsumerActor)
	{
		return false;
	}

	virtual bool ProduceStationStock(FName StationId, FName ItemId, int32 Quantity, AActor* ProducerActor)
	{
		return false;
	}

	virtual int32 GetActorCoinBalance(const AActor* Actor) const { return 0; }

	virtual bool TransferCoins(AActor* FromActor, AActor* ToActor, int32 Amount, FString& OutFailureReason)
	{
		OutFailureReason = TEXT("EconomyPortNotBound");
		return false;
	}

	virtual bool ConsumeActorInventoryItem(AActor* Actor, FName ItemId, int32 Quantity) { return false; }
	virtual bool GrantActorInventoryItem(AActor* Actor, FName ItemId, int32 Quantity) { return false; }
	virtual bool IsShopClosedOrOwnerDeceased(FName ShopLocationOrNPCId) const { return false; }

	// --- EGA v4 Worldview-Agnostic Parity Operations (Public Catalog, Body Loot, Pickup/Drop, Equip/Consume, Law Fine) ---

	/** Returns open public goods/stock/prices for `MerchantActor` (visible to any customer; excludes private backroom). */
	virtual bool QueryPublicShopCatalog(const AActor* MerchantActor, TArray<FEGA_PublicShopCatalogEntry>& OutCatalog) const
	{
		OutCatalog.Reset();
		return false;
	}

	/** Executes authoritative body/unconscious looting (<=350cm, <=40% living KO gold cap, quest-item lock, witness crime). */
	virtual bool ExecuteLootBody(
		AActor* LooterActor,
		AActor* DownedTargetActor,
		int32 RequestedMaxGold,
		const FString& RequestedItemQuery,
		FString& OutResultJson,
		FString& OutErrorCode)
	{
		OutErrorCode = TEXT("LootBodyPortNotBound");
		return false;
	}

	/** Executes authoritative world item pickup or drop (<=350cm). */
	virtual bool ExecutePickupOrDropWorldItem(
		AActor* Actor,
		const FString& Action,
		const FString& ItemQuery,
		int32 Quantity,
		FString& OutResultJson,
		FString& OutErrorCode)
	{
		OutErrorCode = TEXT("PickupDropPortNotBound");
		return false;
	}

	/** Executes authoritative NI equip or consume restoring SimGAS vitals. */
	virtual bool ExecuteEquipOrConsumeItem(
		AActor* Actor,
		const FString& Action,
		const FString& ItemQuery,
		FString& OutResultJson,
		FString& OutErrorCode)
	{
		OutErrorCode = TEXT("EquipConsumePortNotBound");
		return false;
	}

	/** Executes Guard fine collection / stolen item confiscation on surrendered or KnockedOut wanted suspects (clears hostility). */
	virtual bool ExecuteConfiscateOrFine(
		AActor* GuardActor,
		AActor* SuspectActor,
		int32 FineCoins,
		bool bConfiscateStolenItems,
		FString& OutResultJson,
		FString& OutErrorCode)
	{
		OutErrorCode = TEXT("ConfiscateOrFinePortNotBound");
		return false;
	}
};

// ------------------------------------------------------------------------------------------------
// 15. Graded Combat Escalation Port (Zero CGAS/CCB Hard Coupling inside EGA Plugin — V2 M4)
// ------------------------------------------------------------------------------------------------

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_CombatEscalationPort : public UInterface
{
	GENERATED_BODY()
};

class EMBODIEDGAMEAGENT_API IEGA_CombatEscalationPort
{
	GENERATED_BODY()

public:
	virtual EEGA_CombatEscalationLevel GetCombatEscalationLevel(const AActor* NPCActor) const
	{
		return EEGA_CombatEscalationLevel::Peaceful;
	}

	virtual EEGA_CombatIncapacitationState GetIncapacitationState(const AActor* NPCActor) const
	{
		return EEGA_CombatIncapacitationState::Active;
	}

	virtual bool RequestEscalateConflict(
		AActor* NPCActor,
		AActor* TargetActor,
		EEGA_CombatEscalationLevel DesiredLevel,
		FName OffenseReason,
		int32 DemandedFineCoins = 0)
	{
		return false;
	}

	virtual bool HandlePlayerSurrenderPlea(AActor* NPCActor, AActor* PlayerActor, FString& OutOutcomeSummary)
	{
		OutOutcomeSummary.Reset();
		return false;
	}

	virtual bool ReportCrimeToGuard(AActor* ReporterNPC, AActor* OffenderActor, FName OffenseReason, FVector CrimeLocation)
	{
		return false;
	}

	virtual bool IsCombatActiveForActor(const AActor* NPCActor) const
	{
		const EEGA_CombatEscalationLevel Level = GetCombatEscalationLevel(NPCActor);
		return Level == EEGA_CombatEscalationLevel::L2_UnarmedBrawl || Level == EEGA_CombatEscalationLevel::L3_LethalArmed;
	}

	/** Symmetric Player↔NPC incapacitation query (true when `Actor` is `KnockedOut` or `PermanentlyDead`). */
	virtual bool IsActorKnockedOutOrDead(const AActor* Actor) const
	{
		const EEGA_CombatIncapacitationState State = GetIncapacitationState(Actor);
		return State == EEGA_CombatIncapacitationState::KnockedOut || State == EEGA_CombatIncapacitationState::PermanentlyDead;
	}

	/** Notifies host combat/escalation layer when a Player or NPC enters `KnockedOut` in-place. */
	virtual bool NotifyActorKnockedOut(AActor* DownedActor, AActor* AttackerActor, FName ReasonTag)
	{
		return false;
	}

	/** Clears active combat aggro locks against `TargetActor` (used on Guard fine resolution and Player wake-up anti-spawn-camp). */
	virtual bool ClearCombatHostilityForActor(AActor* TargetActor, FName ResolutionReason)
	{
		return false;
	}
};

// ------------------------------------------------------------------------------------------------
// 16. Unified Directed Social Relationship Graph Port (Zero CoreGAS Hard Coupling — EGA v3 Pillar 1)
// ------------------------------------------------------------------------------------------------

/**
 * Worldview-agnostic directed social edge snapshot (`SourceEntityId -> TargetEntityId`, Player & NPC 100% equal).
 * Authoritative values live in `CoreGAS/SimGAS` (`USGAS_SocialGraphSubsystem`); EGA reads/mutates only via this port.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_SocialRelationSnapshot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Social")
	FName SourceEntityId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Social")
	FName TargetEntityId = NAME_None;

	/** Signed affinity in [-100.0, +100.0] (negative = grudge/hostility, positive = friendship/warmth). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Social", meta = (ClampMin = "-100.0", ClampMax = "100.0"))
	float Affinity = 0.0f;

	/** Trust level in [0.0, 100.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Social", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float Trust = 50.0f;

	/** Fear / intimidation level in [0.0, 100.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Social", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float Fear = 0.0f;

	/** Signed monetary debt (`> 0` means TargetEntityId owes SourceEntityId; `< 0` means Source owes Target). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Social")
	int32 DebtCoins = 0;

	/** Semantic relationship tags (`Sim.Relation.*`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Social", meta = (Categories = "Sim.Relation"))
	FGameplayTagContainer RelationTags;

	/** True when an explicit persisted edge exists in the underlying social graph. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Social")
	bool bHasPersistedEdge = false;

	float ComputeTensionScore() const
	{
		return FMath::Abs(Affinity) + Fear * 0.8f + FMath::Abs(50.0f - Trust) * 0.5f + FMath::Min(100.0f, static_cast<float>(FMath::Abs(DebtCoins)));
	}

	FString FormatCompact() const
	{
		FString TagText;
		if (!RelationTags.IsEmpty())
		{
			TArray<FString> TagNames;
			for (const FGameplayTag& Tag : RelationTags)
			{
				TagNames.Add(Tag.ToString());
			}
			TagText = FString::Printf(TEXT(" Tags=[%s]"), *FString::Join(TagNames, TEXT(",")));
		}
		return FString::Printf(
			TEXT("%s->%s(Affinity=%.0f,Trust=%.0f,Fear=%.0f,Debt=%dg%s)"),
			*SourceEntityId.ToString(),
			*TargetEntityId.ToString(),
			Affinity,
			Trust,
			Fear,
			DebtCoins,
			*TagText);
	}
};

/**
 * Signed mutation delta applied to a directed social edge via `IEGA_SocialGraphPort::ModifyRelation`.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_SocialRelationDelta
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Social")
	float AffinityDelta = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Social")
	float TrustDelta = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Social")
	float FearDelta = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Social")
	int32 DebtCoinsDelta = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Social", meta = (Categories = "Sim.Relation"))
	FGameplayTagContainer TagsToAdd;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Social", meta = (Categories = "Sim.Relation"))
	FGameplayTagContainer TagsToRemove;
};

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_SocialGraphPort : public UInterface
{
	GENERATED_BODY()
};

class EMBODIEDGAMEAGENT_API IEGA_SocialGraphPort
{
	GENERATED_BODY()

public:
	virtual FEGA_SocialRelationSnapshot GetRelation(FName SourceEntityId, FName TargetEntityId) const
	{
		FEGA_SocialRelationSnapshot DefaultSnap;
		DefaultSnap.SourceEntityId = SourceEntityId;
		DefaultSnap.TargetEntityId = TargetEntityId;
		return DefaultSnap;
	}

	virtual TArray<FEGA_SocialRelationSnapshot> GetTopRelations(
		FName SourceEntityId,
		int32 MaxCount = 8,
		bool bSortByTension = true) const
	{
		(void)SourceEntityId;
		(void)MaxCount;
		(void)bSortByTension;
		return TArray<FEGA_SocialRelationSnapshot>();
	}

	virtual FEGA_SocialRelationSnapshot ModifyRelation(
		FName SourceEntityId,
		FName TargetEntityId,
		const FEGA_SocialRelationDelta& Delta,
		FName Reason = NAME_None)
	{
		(void)Delta;
		(void)Reason;
		return GetRelation(SourceEntityId, TargetEntityId);
	}

	virtual bool HasAnyRelations(FName SourceEntityId) const
	{
		(void)SourceEntityId;
		return false;
	}
};

// ------------------------------------------------------------------------------------------------
// 13. Parameterized SmartObject Station Protocol (EGA v5 Seam 3 — 100% Player/NPC Parity)
// ------------------------------------------------------------------------------------------------

UINTERFACE(BlueprintType)
class EMBODIEDGAMEAGENT_API UEGA_ParameterizedStationPort : public UInterface
{
	GENERATED_BODY()
};

/**
 * Worldview-agnostic hexagonal port implemented by interactive crafting/processing stations
 * (stoves, ovens, anvils, mills, alchemy tables) so Players and NPCs execute identical authoritative
 * recipes, input consumption, output grants, ownership/standing-authorization checks, and CraftOutput receipts.
 *
 * ZERO DOUBLE-RECEIPT RULE: `ExecuteStationRecipeAuthoritative` exclusively emits the `CraftOutput`
 * `FEGA_WorldActionReceipt` and returns its GUID in `FEGA_StationExecutionResult::EmittedReceiptId`.
 */
class EMBODIEDGAMEAGENT_API IEGA_ParameterizedStationPort
{
	GENERATED_BODY()

public:
	virtual FName GetStationObjectId() const = 0;
	virtual FText GetStationDisplayName() const = 0;
	virtual FName GetStationOwnerEntityId() const = 0;
	virtual void GetStationRecipes(TArray<FEGA_StationRecipeSpec>& OutRecipes) const = 0;
	virtual bool CanActorExecuteStationRecipe(
		const AActor* Actor,
		FName ActorEntityId,
		FName RecipeId,
		FString& OutErrorCode,
		FString& OutBlockedReason) const = 0;
	virtual FEGA_StationExecutionResult ExecuteStationRecipeAuthoritative(
		AActor* Actor,
		FName ActorEntityId,
		FName RecipeId,
		int32 BatchCount = 1) = 0;
};
