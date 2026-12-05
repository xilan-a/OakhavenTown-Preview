// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "HAL/CriticalSection.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Ports/EGA_CorePorts.h"
#include "Solvers/EGA_HardwareGuardSolver.h"
#include "Types/EGA_CoreTypes.h"
#include "UObject/Object.h"
#include "EGA_LocalInferenceModules.generated.h"

class UEGA_InferencePoolSubsystem;
struct FEGA_FeatureConfig;

/**
 * Active LoRA adapter slot mounted onto the single shared frozen `.gguf` base model (Master TDD v3.0 §2.2 & §10.1).
 * Switching between `LoRA_Output_Actor` (front-stage dialogue) and `LoRA_Input_Memory` (background consolidation)
 * executes via 0ms pointer swap without reloading base weights.
 */
UENUM(BlueprintType)
enum class EEGA_ActiveLoRASlot : uint8
{
	None_BaseOnly		UMETA(DisplayName = "None - Frozen Base Model Only"),
	LoRA_Output_Actor	UMETA(DisplayName = "LoRA_Output_Actor - Front-Stage Embodiment & Speech"),
	LoRA_Input_Memory	UMETA(DisplayName = "LoRA_Input_Memory - Background Hippocampus Consolidation")
};

/**
 * Lightweight descriptor for a pre-allocated LoRA adapter slot pointed to by `UEGA_LocalDualLoRABackendModule`.
 */
struct EMBODIEDGAMEAGENT_API FEGA_LoRASlotDescriptor
{
	EEGA_ActiveLoRASlot Slot = EEGA_ActiveLoRASlot::None_BaseOnly;
	FString AdapterFilePath;
	bool bAdapterWeightsMounted = false;
};

/**
 * Lightweight context passed into `UEGA_System1LayaModule::EvaluatePlayerTurnAsync` / `EvaluatePlayerTurnLocalSync`.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_System1EvaluationContext
{
	GENERATED_BODY()

	/** Sanitized player utterance for this turn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1")
	FString PlayerText;

	/** Target NPC identifier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1")
	FName NPCId = NAME_None;

	/** Current geographic location tag for the focal NPC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1", meta = (Categories = "EGA.Location"))
	FGameplayTag LocationTag;

	/** True when the player is holding or presenting physical evidence. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1")
	bool bHasHeldEvidence = false;

	/** Registered candidate skill or intent tags available for Slot 4 matching. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1", meta = (Categories = "EGA,StateTreeEvent.EGA"))
	TArray<FGameplayTag> CandidateSkillGameplayTags;

	/** Optional explicit string tags forwarded to `/system1/evaluate` alongside `CandidateSkillGameplayTags`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1")
	TArray<FString> CandidateSkillTags;
};

/**
 * Unified fast decision packet returned by `UEGA_System1LayaModule` (LocalHeuristicRule or ColabRemoteHttp).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_System1EvaluationResult
{
	GENERATED_BODY()

	/** True when input clears System 1 prompt-injection / jailbreak threshold (or System 1 is disabled). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	bool bIsSafe = true;

	/** Calibrated prompt-injection / jailbreak probability in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	float JailbreakScore = 0.0f;

	/** Speculative Pre-TTFT facial emotion prediction applied before System 2 streams. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	EEGA_FaceEmotion ReflexEmotion = EEGA_FaceEmotion::Neutral;

	/** Speculative Pre-TTFT upper-body gesture prediction applied before System 2 streams. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	EEGA_GestureIntent ReflexGesture = EEGA_GestureIntent::None;

	/** Fast downstream progressive skill or StateTree intent tag classified by System 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1", meta = (Categories = "EGA,StateTreeEvent.EGA"))
	FGameplayTag SkillIntentTag;

	/** Perceived hostility / offense score in [0.0, 1.0] (>= 0.6 injects `@Depth 0` instant mood bias). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	float OffenseScore = 0.0f;

	/** End-to-end System 1 classification latency in milliseconds. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	float LatencyMs = 0.0f;

	/** Execution source mode label ("ColabRemoteHttp", "LocalHeuristicRule", "ColabFallbackRule", "CircuitBreakerFallbackRule", "Disabled"). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	FString SourceModeLabel;
};

DECLARE_DELEGATE_OneParam(FOnEGASystem1Evaluated, const FEGA_System1EvaluationResult& /*Result*/);

/**
 * Stage-3 System 1 (`Laya` / NNE ONNX) non-autoregressive fast intent & prompt-injection gate module (Master TDD v3.0 §2.1 & §8.1).
 * Evaluates calibrated jailbreak/spam probability against `SensoryAndAntiAbuse.System1JailbreakThreshold` (`0.85f` default)
 * and classifies fast downstream intent/skill tags in `< 1ms` (deterministic fallback) or `< 25ms` (local ONNX forward pass).
 */
UCLASS(BlueprintType, EditInlineNew, DefaultToInstanced)
class EMBODIEDGAMEAGENT_API UEGA_System1LayaModule : public UObject
{
	GENERATED_BODY()

public:
	UEGA_System1LayaModule();

	/** Optional file path to calibrated INT8/FP16 `.onnx` Laya System-1 classifier weights. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1")
	FString ModelOnnxFilePath;

	/** Post-logit temperature scaling factor calibrated during Stage-4 distillation (`1.0` = identity). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|System1", meta = (ClampMin = "0.1", ClampMax = "5.0"))
	float TemperatureScaling = 1.0f;

	/** True when `ModelOnnxFilePath` points to an existing `.onnx` artifact mounted on disk. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|System1")
	bool bIsOnnxModelMounted = false;

	/** Validates and mounts `OptionalModelOnnxFilePath` (or current `ModelOnnxFilePath`) if present on disk. */
	UFUNCTION(BlueprintCallable, Category = "EGA|System1")
	bool MountOnnxModel(const FString& OptionalModelOnnxFilePath = TEXT(""));

	/**
	 * Evaluates prompt-injection/jailbreak probability in `[0.0 .. 1.0]` and resolves a registered fast intent tag.
	 * - Enforces `Config.SensoryAndAntiAbuse.System1JailbreakThreshold` (default `0.85f`).
	 * - Returns `true` when input is SAFE (`OutJailbreakScore < Threshold` and engine enabled).
	 * - Returns `false` and assigns `OutFastIntentTag = EGA_Tags::StateTreeEvent_System_IgnorePlayer` when intercepted as jailbreak/disabled.
	 */
	bool EvaluateJailbreakScoreAndIntent(
		const FString& PlayerText,
		const FEGA_FeatureConfig& Config,
		float& OutJailbreakScore,
		FGameplayTag& OutFastIntentTag) const;

	/** Convenience overload reading `UEGA_DeveloperSettings::GetActiveConfig()`. */
	bool EvaluateJailbreakScoreAndIntent(
		const FString& PlayerText,
		float& OutJailbreakScore,
		FGameplayTag& OutFastIntentTag) const;

	/** Blueprint helper returning the calibrated System-1 jailbreak probability in [0.0 .. 1.0]. */
	UFUNCTION(BlueprintPure, Category = "EGA|System1")
	float EvaluateJailbreakProbability(const FString& PlayerText) const;

	/** Returns true when `JailbreakScore >= Clamp(Config.SensoryAndAntiAbuse.System1JailbreakThreshold, 0.1f, 1.0f)`. */
	static bool IsScoreBlockedByJailbreakThreshold(float JailbreakScore, const FEGA_FeatureConfig& Config);

	/** Number of consecutive remote System 1 HTTP failures before tripping the cooldown circuit breaker. */
	static constexpr int32 CircuitBreakerFailureThreshold = 3;

	/** Cooldown duration in seconds while the remote System 1 circuit breaker skips HTTP in favor of local rules. */
	static constexpr double CircuitBreakerCooldownSeconds = 15.0;

	/**
	 * Evaluates a player turn synchronously using local deterministic rules (preserving `EvaluateJailbreakScoreAndIntent`
	 * plus speculative `ReflexEmotion`, `ReflexGesture`, and `OffenseScore`).
	 */
	FEGA_System1EvaluationResult EvaluatePlayerTurnLocalSync(
		const FEGA_System1EvaluationContext& Context,
		const FEGA_FeatureConfig& Config) const;

	/**
	 * Evaluates a player turn according to `Config.SensoryAndAntiAbuse.System1BackendMode`:
	 * - `LocalHeuristicRule` / `LocalNNEOnnxReserved`: evaluates synchronously and invokes `OnCompleted` immediately.
	 * - `ColabRemoteHttp`: dispatches `InferencePool->EvaluateSystem1HttpAsync` with bounded timeout and cooldown circuit breaker,
	 *   transparently falling back to local heuristic rules on failure/timeout.
	 * - `AutoColabOrLocalRule`: routes to remote HTTP when a Colab/local HTTP endpoint is active without mock/custom LLM backend,
	 *   otherwise runs local heuristic rules synchronously.
	 * @return Valid HTTP tracking `FGuid` when an async HTTP request is in-flight, or invalid `FGuid()` when completed synchronously.
	 */
	FGuid EvaluatePlayerTurnAsync(
		const FEGA_System1EvaluationContext& Context,
		const FEGA_FeatureConfig& Config,
		UEGA_InferencePoolSubsystem* InferencePool,
		FOnEGASystem1Evaluated OnCompleted);

	/** Resolves a registered `EGA.Skill.*` or `StateTreeEvent.EGA.*` GameplayTag from static/candidate native tags without dynamic string lookup. */
	static FGameplayTag ResolveRegisteredSkillOrIntentTag(
		const FString& TagString,
		const TArray<FGameplayTag>& CandidateTags = TArray<FGameplayTag>());

	/** Resets the remote System 1 HTTP consecutive-failure circuit breaker immediately. */
	UFUNCTION(BlueprintCallable, Category = "EGA|System1")
	void ResetRemoteCircuitBreaker();

	/** Returns true while the remote System 1 HTTP circuit breaker is currently open in cooldown. */
	UFUNCTION(BlueprintPure, Category = "EGA|System1")
	bool IsRemoteCircuitBreakerOpen() const;

	/** Returns the count of consecutive remote System 1 HTTP failures recorded against the current endpoint. */
	UFUNCTION(BlueprintPure, Category = "EGA|System1")
	int32 GetConsecutiveRemoteFailureCount() const { return ConsecutiveRemoteFailureCount; }

private:
	bool ShouldDispatchRemoteHttp(
		const FEGA_FeatureConfig& Config,
		const UEGA_InferencePoolSubsystem* InferencePool,
		FString& OutResolvedUrl,
		bool& OutBlockedByCircuitBreaker) const;
	void SyncCircuitBreakerEndpoint(const FString& EndpointUrl);
	void RecordRemoteHttpSuccess(const FString& EndpointUrl);
	void RecordRemoteHttpFailure(const FString& EndpointUrl);

private:
	FString LastRemoteCircuitBreakerUrl;
	int32 ConsecutiveRemoteFailureCount = 0;
	double RemoteCircuitBreakerOpenUntilSeconds = 0.0;
};

/**
 * Local System 2 single-base `.gguf` + 0ms pointer-swapped Dual-LoRA backend implementing `IEGA_LLMBackendPort` (Master TDD v3.0 §2.2, §5.3, §10.1 & §10.3).
 *
 * Responsibilities:
 * 1. Maintains a single base `.gguf` model descriptor (`BaseWeightsLoadGeneration`) and swaps `ActiveAdapterSlotPtr` in 0ms
 *    via `SwitchActiveLoRASlot` without reloading base weights.
 * 2. Compiles and caches `.gbnf` context-free grammars from `FEGA_ActorStreamOutput::StaticStruct()` and
 *    `FEGA_MemoryConsolidationOutput::StaticStruct()` via `FEGA_SchemaCompiler::CompileGBNFGrammar`.
 * 3. Runs `FEGA_HardwareGuardSolver` VRAM safety cushion pre-flight checks and computes isolated worker CPU affinity masks.
 * 4. Serves deterministic schema-valid UTF-8 streaming responses when external `.gguf` weights are not mounted on disk.
 */
UCLASS(BlueprintType, EditInlineNew, DefaultToInstanced)
class EMBODIEDGAMEAGENT_API UEGA_LocalDualLoRABackendModule : public UObject, public IEGA_LLMBackendPort
{
	GENERATED_BODY()

public:
	UEGA_LocalDualLoRABackendModule();

	/** File path to the shared frozen `.gguf` base model (e.g. Gemma 4 E4B Q4_K_M). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|LocalLLM")
	FString BaseModelGgufPath;

	/** File path to the ~20MB front-stage `LoRA_Output_Actor` adapter weights. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|LocalLLM")
	FString ActorOutputLoRAPath;

	/** File path to the ~20MB background hippocampus `LoRA_Input_Memory` adapter weights. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|LocalLLM")
	FString MemoryInputLoRAPath;

	/** Estimated footprint of the base `.gguf` model in megabytes used for GPU layer offload ratio calculation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|LocalLLM", meta = (ClampMin = "256", ClampMax = "32768"))
	int32 EstimatedBaseWeightsMB = 2662;

	/** Currently active LoRA adapter slot pointer-selected onto the shared base model. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|LocalLLM")
	EEGA_ActiveLoRASlot ActiveLoRASlot = EEGA_ActiveLoRASlot::None_BaseOnly;

	// --------------------------------------------------------------------------------------------
	// Base Model Lifecycle & 0ms Pointer-Swapped Dual-LoRA Slot Control
	// --------------------------------------------------------------------------------------------

	/** Mounts/initializes the base `.gguf` descriptor (incrementing `BaseWeightsLoadGeneration`) and pre-compiles GBNF grammars. */
	UFUNCTION(BlueprintCallable, Category = "EGA|LocalLLM")
	bool InitializeBaseModel(const FString& OptionalBaseGgufPath = TEXT(""));

	/**
	 * Performs an O(1) 0ms pointer swap (`ActiveAdapterSlotPtr`) to `NewSlot` WITHOUT reloading base `.gguf` weights
	 * (`BaseWeightsLoadGeneration` remains strictly unchanged).
	 */
	UFUNCTION(BlueprintCallable, Category = "EGA|LocalLLM")
	bool SwitchActiveLoRASlot(EEGA_ActiveLoRASlot NewSlot);

	/** Returns the currently active LoRA slot enum. */
	UFUNCTION(BlueprintPure, Category = "EGA|LocalLLM")
	EEGA_ActiveLoRASlot GetActiveLoRASlot() const { return ActiveLoRASlot; }

	/** Returns the raw immutable descriptor pointer for the currently active LoRA slot (verifies O(1) pointer swap). */
	const FEGA_LoRASlotDescriptor* GetActiveAdapterDescriptorPtr() const { return ActiveAdapterSlotPtr; }

	/** Returns the monotonic base-model load counter (proves `SwitchActiveLoRASlot` performs zero base reloads). */
	uint64 GetBaseWeightsLoadGeneration() const { return BaseWeightsLoadGeneration; }

	/** Returns the total number of 0ms LoRA slot pointer swaps performed. */
	uint64 GetLoRAPointerSwapCount() const { return LoRAPointerSwapCount; }

	/** True when `BaseModelGgufPath` resolves to a mounted `.gguf` file on disk (false when running deterministic simulation). */
	UFUNCTION(BlueprintPure, Category = "EGA|LocalLLM")
	bool AreExternalBaseWeightsMounted() const { return bBaseGgufMounted; }

	// --------------------------------------------------------------------------------------------
	// Cached Single-Source-of-Truth GBNF Grammars (`FEGA_SchemaCompiler`)
	// --------------------------------------------------------------------------------------------

	/** Compiles and caches `.gbnf` grammars for `FEGA_ActorStreamOutput`, `FEGA_MemoryConsolidationOutput`, and `FEGA_DirectorBatchOutput`. */
	void EnsureCompiledGrammarsCached() const;

	/** Returns the cached `.gbnf` grammar associated with `Slot`. */
	const FString& GetCachedGrammarForSlot(EEGA_ActiveLoRASlot Slot) const;

	/** Returns the cached `.gbnf` grammar compiled from `FEGA_ActorStreamOutput::StaticStruct()`. */
	const FString& GetCachedActorGBNFGrammar() const;

	/** Returns the cached `.gbnf` grammar compiled from `FEGA_MemoryConsolidationOutput::StaticStruct()`. */
	const FString& GetCachedMemoryGBNFGrammar() const;

	// --------------------------------------------------------------------------------------------
	// Hardware Guard Pre-Flight & Deterministic Test Overrides
	// --------------------------------------------------------------------------------------------

	/** Executes `FEGA_HardwareGuardSolver` VRAM snapshot evaluation + worker CPU affinity mask computation against `Config`. */
	bool RunHardwarePreflightCheck(const FEGA_FeatureConfig& Config);

	/** Injects a deterministic `FEGA_VRAMSnapshot` override for headless unit tests verifying VRAM cushion tier downgrades. */
	void SetSimulatedVRAMSnapshotForTesting(TOptional<FEGA_VRAMSnapshot> InSnapshotOverride);

	/** Injects a deterministic logical CPU core count override for worker thread affinity unit tests. */
	void SetLogicalCoreCountOverrideForTesting(TOptional<int32> InCoreCountOverride);

	const FEGA_VRAMSnapshot& GetLastPreflightVRAMSnapshot() const { return LastPreflightVRAMSnapshot; }
	EEGA_HardwareTier GetLastEvaluatedSafeTier() const { return LastEvaluatedSafeTier; }
	uint64 GetLastWorkerAffinityMask() const { return LastWorkerAffinityMask; }
	float GetLastSafeGPULayerOffloadRatio() const { return LastSafeGPULayerOffloadRatio; }

	// --------------------------------------------------------------------------------------------
	// IEGA_LLMBackendPort Interface
	// --------------------------------------------------------------------------------------------

	virtual FGuid SubmitStreamingChatRequest(
		const FEGA_LLMChatRequest& Request,
		FEGA_OnLLMStreamChunk OnChunk,
		FEGA_OnLLMRequestCompleted OnCompleted) override;

	virtual bool CancelChatRequest(const FGuid& RequestId) override;
	virtual bool IsBackendAvailable() const override;

private:
	void RefreshSlotDescriptors();
	static int32 MapSlotToDescriptorIndex(EEGA_ActiveLoRASlot Slot);
	FString BuildDeterministicSimulationPayload(const FEGA_LLMChatRequest& Request, EEGA_ActiveLoRASlot SlotUsed) const;

private:
	FEGA_LoRASlotDescriptor SlotDescriptors[3];
	const FEGA_LoRASlotDescriptor* ActiveAdapterSlotPtr = nullptr;
	uint64 BaseWeightsLoadGeneration = 1;
	uint64 LoRAPointerSwapCount = 0;
	bool bBaseGgufMounted = false;

	mutable bool bGrammarsCompiled = false;
	mutable FString CachedActorGBNFGrammar;
	mutable FString CachedMemoryGBNFGrammar;

	FEGA_VRAMSnapshot LastPreflightVRAMSnapshot;
	EEGA_HardwareTier LastEvaluatedSafeTier = EEGA_HardwareTier::Tier3_CloudEndpoint;
	uint64 LastWorkerAffinityMask = ~0ULL;
	float LastSafeGPULayerOffloadRatio = 0.0f;

	TOptional<FEGA_VRAMSnapshot> SimulatedVRAMOverride;
	TOptional<int32> LogicalCoreCountOverride;

	mutable FCriticalSection ActiveRequestsMutex;
	TSet<FGuid> ActiveSimulatedRequestIds;
};
