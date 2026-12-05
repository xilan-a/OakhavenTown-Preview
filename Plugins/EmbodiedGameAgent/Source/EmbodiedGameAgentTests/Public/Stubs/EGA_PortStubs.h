// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "GameFramework/Actor.h"
#include "Ports/EGA_CorePorts.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "UObject/Object.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "EGA_PortStubs.generated.h"

/**
 * RAII test guard saving and restoring UEGA_DeveloperSettings DefaultConfig, OverrideConfigAsset,
 * RuntimeOverrideAsset, and RuntimeOverrideStruct on scope exit so automation tests never leak global state.
 */
class EMBODIEDGAMEAGENTTESTS_API FEGA_ScopedSettingsOverrideGuard final
{
public:
	FEGA_ScopedSettingsOverrideGuard();
	explicit FEGA_ScopedSettingsOverrideGuard(const FEGA_FeatureConfig& InRuntimeStructOverride);
	explicit FEGA_ScopedSettingsOverrideGuard(const UEGA_ConfigDataAsset* InRuntimeAssetOverride);
	~FEGA_ScopedSettingsOverrideGuard();

	FEGA_ScopedSettingsOverrideGuard(const FEGA_ScopedSettingsOverrideGuard&) = delete;
	FEGA_ScopedSettingsOverrideGuard& operator=(const FEGA_ScopedSettingsOverrideGuard&) = delete;

private:
	void CaptureCurrentSettingsSnapshot();

	FEGA_FeatureConfig SavedDefaultConfig;
	TSoftObjectPtr<UEGA_ConfigDataAsset> SavedOverrideConfigAsset;
	TWeakObjectPtr<const UEGA_ConfigDataAsset> SavedRuntimeAsset;
	TOptional<FEGA_FeatureConfig> SavedRuntimeStruct;
};

/**
 * Deterministic mock UObject implementing IEGA_InventoryPort.
 */
UCLASS()
class EMBODIEDGAMEAGENTTESTS_API UEGA_StubInventoryObject : public UObject, public IEGA_InventoryPort
{
	GENERATED_BODY()

public:
	TMap<FName, int32> ItemStacks;
	TMap<FName, float> ItemBaseCosts;
	FEGA_HeldEvidenceDescriptor HeldEvidence;
	bool bHasHeldEvidence = false;
	int32 TransferCallCount = 0;
	FName LastTransferredItemId = NAME_None;
	int32 LastTransferredQuantity = 0;

	void SetItemStock(FName ItemId, int32 Quantity, float BaseCost = 0.0f);

	virtual bool HasItem(FName ItemId, int32 MinQuantity = 1) const override;
	virtual int32 GetItemQuantity(FName ItemId) const override;
	virtual bool TransferOrGiftItem(AActor* TargetRecipient, FName ItemId, int32 Quantity) override;
	virtual float QueryItemBaseCost(FName ItemId) const override;
	virtual bool GetHeldEvidenceDescriptor(FEGA_HeldEvidenceDescriptor& OutDescriptor) const override;
};

/** Phase 4 convenience alias for UEGA_StubInventoryObject. */
using UEGA_StubInventoryPort = UEGA_StubInventoryObject;

/**
 * Deterministic mock UObject implementing IEGA_QuestGuardPort.
 */
UCLASS()
class EMBODIEDGAMEAGENTTESTS_API UEGA_StubQuestGuardObject : public UObject, public IEGA_QuestGuardPort
{
	GENERATED_BODY()

public:
	TSet<FName> QuestProtectedItemIds;
	int32 FallbackDialogueTriggerCount = 0;
	FName LastFallbackNpcId = NAME_None;

	virtual bool IsQuestProtectedItem(FName ItemId) const override;
	virtual bool TriggerFallbackStaticDialogue(AActor* InitiatorActor, FName NpcId) override;
};

/** Phase 4 convenience alias for UEGA_StubQuestGuardObject. */
using UEGA_StubQuestGuardPort = UEGA_StubQuestGuardObject;

/**
 * Deterministic mock UObject implementing IEGA_TimeWeatherPort.
 */
UCLASS()
class EMBODIEDGAMEAGENTTESTS_API UEGA_StubTimeWeatherObject : public UObject, public IEGA_TimeWeatherPort
{
	GENERATED_BODY()

public:
	FEGA_TimeWeatherSnapshot ProgrammableSnapshot;

	virtual int32 GetCurrentDayIndex() const override;
	virtual FEGA_TimeWeatherSnapshot GetTimeWeatherSnapshot() const override;
};

/**
 * Deterministic mock UObject implementing IEGA_AppearancePort.
 */
UCLASS()
class EMBODIEDGAMEAGENTTESTS_API UEGA_StubAppearanceObject : public UObject, public IEGA_AppearancePort
{
	GENERATED_BODY()

public:
	FGameplayTagContainer ProgrammableAppearanceTags;
	bool bDisguised = false;

	virtual void GetActiveAppearanceTags(FGameplayTagContainer& OutAppearanceTags) const override;
	virtual bool IsCurrentlyDisguised() const override;
};

/**
 * Deterministic mock UObject implementing IEGA_LLMBackendPort (supports arbitrary byte-chunk streaming replay
 * and optional deferred slot completion for KV-slot scheduler unit tests).
 */
UCLASS()
class EMBODIEDGAMEAGENTTESTS_API UEGA_StubLLMBackendObject : public UObject, public IEGA_LLMBackendPort
{
	GENERATED_BODY()

public:
	struct FDeferredStreamEntry
	{
		FEGA_LLMChatRequest Request;
		FEGA_OnLLMStreamChunk OnChunk;
		FEGA_OnLLMRequestCompleted OnCompleted;
	};

	FString CannedResponseText;
	int32 StreamChunkByteSize = 0;
	bool bAvailable = true;
	bool bSucceedOnComplete = true;
	bool bDeferCompletion = false;
	TArray<FEGA_LLMChatRequest> RecordedRequests;
	TSet<FGuid> CancelledRequestIds;

	virtual FGuid SubmitStreamingChatRequest(
		const FEGA_LLMChatRequest& Request,
		FEGA_OnLLMStreamChunk OnChunk,
		FEGA_OnLLMRequestCompleted OnCompleted) override;
	virtual bool CancelChatRequest(const FGuid& RequestId) override;
	virtual bool IsBackendAvailable() const override;

	bool HasDeferredRequest(const FGuid& RequestId) const;
	int32 GetDeferredRequestCount() const;
	bool CompleteDeferredRequest(
		const FGuid& RequestId,
		bool bSuccess = true,
		const FString& OptionalResponseOverride = FString());

private:
	void StreamAndFinishResponse(
		const FGuid& AssignedId,
		const FString& PayloadText,
		bool bSuccess,
		const FEGA_OnLLMStreamChunk& OnChunk,
		const FEGA_OnLLMRequestCompleted& OnCompleted);

	TMap<FGuid, FDeferredStreamEntry> DeferredRequests;
};

/** Backward/Phase-3 alias for UEGA_StubLLMBackendObject. */
using UEGA_StubLLMBackendPort = UEGA_StubLLMBackendObject;

/**
 * Deterministic Mock 31B SSE Streaming Backend implementing IEGA_LLMBackendPort (Phase 3).
 *
 * Simulates streaming `<think>...</think>` reasoning followed by strictly ordered 6-field `FEGA_ActorStreamOutput`
 * JSON (`subtext` -> `face_emotion` -> `leak_emotion` -> `gesture` -> `mcp_tool_call` -> `speech`), with optional
 * `bDeferCompletion` mode to hold concurrent KV slots open until explicitly pumped in scheduler tests.
 */
UCLASS()
class EMBODIEDGAMEAGENTTESTS_API UEGA_MockSSEStreamingBackend : public UObject, public IEGA_LLMBackendPort
{
	GENERATED_BODY()

public:
	struct FPendingMockStream
	{
		FEGA_LLMChatRequest Request;
		FEGA_OnLLMStreamChunk OnChunk;
		FEGA_OnLLMRequestCompleted OnCompleted;
	};

	UEGA_MockSSEStreamingBackend();

	/** Reasoning monologue wrapped inside `<think>...</think>` prior to JSON root `{`. */
	FString DefaultThinkTrace;

	/** Structured 6-field Actor output serialized in exact schema declaration order when `OverrideRawModelStreamText` is empty. */
	FEGA_ActorStreamOutput DefaultActorOutput;

	/** Optional raw UTF-8 text override when testing custom/malformed or Consolidation/DirectorBatch payloads. */
	FString OverrideRawModelStreamText;

	/** Optional FIFO queue of raw UTF-8 model responses consumed one-per-request when non-empty. */
	TArray<FString> QueuedRawStreamResponses;

	/** UTF-8 byte slice size per `OnChunk` callback (`<= 0` sends entire stream in one chunk). */
	int32 StreamChunkByteSize = 11;

	/** When true, `SubmitStreamingChatRequest` holds the KV slot open until `PumpAndCompleteRequest` is called. */
	bool bDeferCompletion = false;

	/** Backend availability flag checked by `UEGA_InferencePoolSubsystem`. */
	bool bAvailable = true;

	/** Completion status reported when `bDeferCompletion == false`. */
	bool bSucceedOnComplete = true;

	/** Chronological log of every `FEGA_LLMChatRequest` dispatched into an active KV slot. */
	TArray<FEGA_LLMChatRequest> RecordedRequests;

	/** RequestIds aborted via `CancelChatRequest`. */
	TSet<FGuid> CancelledRequestIds;

	virtual FGuid SubmitStreamingChatRequest(
		const FEGA_LLMChatRequest& Request,
		FEGA_OnLLMStreamChunk OnChunk,
		FEGA_OnLLMRequestCompleted OnCompleted) override;
	virtual bool CancelChatRequest(const FGuid& RequestId) override;
	virtual bool IsBackendAvailable() const override;

	/** Returns true if `RequestId` is currently held open in deferred mode. */
	bool HasPendingRequest(const FGuid& RequestId) const;

	/** Returns the number of in-flight deferred requests currently holding KV slots open. */
	int32 GetPendingRequestCount() const;

	/** Streams UTF-8 chunks and completes a deferred `RequestId`, freeing its KV slot and promoting queued requests. */
	bool PumpAndCompleteRequest(
		const FGuid& RequestId,
		bool bSuccess = true,
		const FString& OptionalCustomStreamPayload = FString());

	/** Completes all currently held deferred requests in FIFO order. */
	int32 PumpAndCompleteAllPending(bool bSuccess = true);

	/** Builds `<think>...</think>` + strictly ordered 6-field `FEGA_ActorStreamOutput` JSON text. */
	static FString BuildActorStreamPayload(const FString& ThinkTrace, const FEGA_ActorStreamOutput& Output);

	/** Builds `<think>...</think>` + `FEGA_MemoryConsolidationOutput` JSON text for lazy/sleep consolidation tests. */
	static FString BuildConsolidationStreamPayload(const FString& ThinkTrace, const FEGA_MemoryConsolidationOutput& Output);

	/** Builds `<think>...</think>` + `FEGA_DirectorBatchOutput` JSON text for LOD 1 Director Batch tests. */
	static FString BuildDirectorBatchStreamPayload(const FString& ThinkTrace, const FEGA_DirectorBatchOutput& Output);

	/**
	 * Wraps raw UTF-8 content bytes directly inside `data: {"choices":[{"delta":{"content":"<raw_bytes>"}}]}\n\n`
	 * without re-encoding, enabling deterministic mid-Chinese-UTF-8 (`1 + 2` byte) split SSE frame tests!
	 */
	static TArray<uint8> BuildOpenAISSEFrameFromRawContentBytes(TConstArrayView<uint8> RawContentUtf8Bytes);

	/** Returns `data: [DONE]\n\n` as raw UTF-8 bytes. */
	static TArray<uint8> BuildOpenAISSEDoneFrameBytes();

private:
	FString ResolveEffectiveStreamPayload(const FString& OptionalCustomPayload) const;
	void ExecuteByteChunkStream(
		const FGuid& AssignedId,
		const FString& FullStreamPayload,
		bool bSuccess,
		const FEGA_OnLLMStreamChunk& OnChunk,
		const FEGA_OnLLMRequestCompleted& OnCompleted);

	TArray<FGuid> PendingOrder;
	TMap<FGuid, FPendingMockStream> PendingStreams;
};

/**
 * Deterministic mock UObject implementing IEGA_TTSPort.
 */
UCLASS()
class EMBODIEDGAMEAGENTTESTS_API UEGA_StubTTSObject : public UObject, public IEGA_TTSPort
{
	GENERATED_BODY()

public:
	TArray<FString> SynthesizedSentences;
	TArray<EEGA_FaceEmotion> RecordedEmotionHints;
	TSet<FGuid> CancelledSynthesisIds;
	int32 OutputSampleRate = 24000;
	int32 SamplesPerChar = 64;

	virtual FGuid SynthesizeSentenceChunk(
		const FString& SentenceText,
		FName VoiceId,
		EEGA_FaceEmotion EmotionHint,
		FEGA_OnTTSSynthesisCompleted OnCompleted) override;
	virtual bool CancelSynthesis(const FGuid& RequestId) override;
};

/**
 * Deterministic mock UObject implementing IEGA_LipSyncPort.
 */
UCLASS()
class EMBODIEDGAMEAGENTTESTS_API UEGA_StubLipSyncObject : public UObject, public IEGA_LipSyncPort
{
	GENERATED_BODY()

public:
	int32 TotalPcmSamplesReceived = 0;
	int32 PushPcmCallCount = 0;
	int32 PushEnvelopeCallCount = 0;
	int32 LastSampleRate = 0;
	float LastEnvelopeValue = 0.0f;
	int32 ResetCallCount = 0;

	virtual void PushPcmSamplesToViseme(TConstArrayView<float> PcmSamples, int32 SampleRate) override;
	virtual void PushAmplitudeEnvelopeToViseme(float NormalizedEnvelope01) override;
	virtual void ResetVisemeState() override;
};

/**
 * Deterministic test Actor implementing unified `IEGA_WorldInteractablePort` (e.g. `EGA.Interactable.Anvil`,
 * `EGA.Interactable.Chest`) to verify zero-StateTree-edit data-driven Action Plans (Refactor 1).
 */
UCLASS()
class EMBODIEDGAMEAGENTTESTS_API AEGA_StubWorldInteractableActor
	: public AActor
	, public IEGA_WorldInteractablePort
{
	GENERATED_BODY()

public:
	AEGA_StubWorldInteractableActor();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Test", meta = (Categories = "EGA.Interactable"))
	FGameplayTag PortTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Test")
	FName PortId = TEXT("ForgeAnvil");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Test")
	bool bBlocked = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Test")
	FString BlockedReason = TEXT("Anvil_Forge_Cold");

	int32 ApprovedInteractionCount = 0;
	int32 RejectedInteractionCount = 0;
	FName LastInteractedItemId = NAME_None;
	FString LastExtraArgsJson;

	virtual FGameplayTag GetInteractablePortTag() const override { return PortTag; }
	virtual FName GetInteractablePortId() const override { return PortId; }
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const override;
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const override;
	virtual bool ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason) override;
};

/**
 * Deterministic test stub implementing `IEGA_MCPToolHandlerPort` to verify pluggable external MCP capability
 * validation rejection (`@Depth 0`), custom `ActionPlanSteps` injection, and synchronous execution.
 */
UCLASS()
class EMBODIEDGAMEAGENTTESTS_API UEGA_StubMCPToolHandler
	: public UObject
	, public IEGA_MCPToolHandlerPort
{
	GENERATED_BODY()

public:
	FString HandledToolName;
	bool bRejectValidation = false;
	FString CustomRejectionReason = TEXT("Custom_Handler_Rejected");
	bool bExecuteSynchronously = false;
	FString SyncFailureReason;
	int32 SyncExecuteCount = 0;
	TArray<FEGA_ActionStep> InjectedCustomSteps;

	virtual bool CanHandleMCPTool(const FString& ToolName, FGameplayTag /*StateTreeEventTag*/) const override
	{
		return !HandledToolName.IsEmpty() && ToolName.Equals(HandledToolName, ESearchCase::IgnoreCase);
	}

	virtual bool ValidateMCPToolCallAuthoritative(
		FName /*NPCId*/,
		AActor* /*NPCActor*/,
		AActor* /*TargetRecipientActor*/,
		const FEGA_MCPToolCallPayload& /*ToolCall*/,
		FString& OutRejectionReason) const override
	{
		if (bRejectValidation)
		{
			OutRejectionReason = CustomRejectionReason;
			return false;
		}
		OutRejectionReason.Reset();
		return true;
	}

	virtual bool BuildCustomActionPlanSteps(
		FName /*NPCId*/,
		AActor* /*NPCActor*/,
		AActor* /*TargetRecipientActor*/,
		const FEGA_MCPToolCallPayload& /*ToolCall*/,
		TArray<FEGA_ActionStep>& OutCustomSteps) const override
	{
		if (InjectedCustomSteps.IsEmpty()) return false;
		OutCustomSteps = InjectedCustomSteps;
		return true;
	}

	virtual bool ExecuteToolCallSynchronously(
		FName /*NPCId*/,
		AActor* /*NPCActor*/,
		AActor* /*TargetRecipientActor*/,
		const FEGA_MCPToolCallPayload& /*ToolCall*/,
		FString& OutFailureReason) override
	{
		if (!SyncFailureReason.IsEmpty())
		{
			OutFailureReason = SyncFailureReason;
			return false;
		}
		if (!bExecuteSynchronously) return false;
		++SyncExecuteCount;
		return true;
	}
};
