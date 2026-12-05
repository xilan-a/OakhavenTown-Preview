// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "EGA_TelemetryLogger.generated.h"

struct FEGA_FeatureConfig;

/**
 * System 2 cognitive task category recorded in `.jsonl` telemetry trajectories (Master TDD v3.0 §4.5 & §11.1).
 */
UENUM(BlueprintType)
enum class EEGA_TelemetryTaskType : uint8
{
	ActorStream				UMETA(DisplayName = "Actor Front-Stage Stream"),
	MemoryConsolidation		UMETA(DisplayName = "Hippocampus Memory Consolidation"),
	DirectorBatch			UMETA(DisplayName = "LOD 1 Director Bystander Batch")
};

/**
 * In-game developer quality rating tag used to curate SFT/DPO golden seed trajectories (Master TDD v3.0 §1.3 & §4.5).
 */
UENUM(BlueprintType)
enum class EEGA_TelemetryQualityLabel : uint8
{
	Unlabeled	UMETA(DisplayName = "Unlabeled"),
	GoodSample	UMETA(DisplayName = "Good Sample (Golden Seed)"),
	BadSample	UMETA(DisplayName = "Bad Sample (OOC / Defect)")
};

/**
 * Single training-ready interaction trajectory persisted as one compact JSON object line in `.jsonl` (Master TDD v3.0 §11.1).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_TelemetryRecord
{
	GENERATED_BODY()

	/** Unique identifier for this inference turn (enables real-time hotkey quality re-labeling). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	FGuid TurnId;

	/** Logical playthrough or test session identifier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	FString SessionId;

	/** Focal NPC identifier (or primary anchor for DirectorBatch). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	FName NPCId = NAME_None;

	/** Speaking player / subject identifier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	FName SubjectKey = NAME_None;

	/** Pipeline stage that generated this record (`ActorStream`, `MemoryConsolidation`, `DirectorBatch`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	EEGA_TelemetryTaskType TaskType = EEGA_TelemetryTaskType::ActorStream;

	/** Assembled Slots 1–3 KV-cache static prefix prompt. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	FString StaticPrefixPrompt;

	/** Assembled Slots 4–8 dynamic turn suffix prompt. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	FString DynamicSuffixPrompt;

	/** Quarantined `<think>...</think>` reasoning trace stripped during streaming. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	FString ExtractedThinkTrace;

	/** Final structured JSON output payload matching the task's output UStruct contract. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	FString StructuredOutputJson;

	/** Time-To-First-Token latency in milliseconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	double LatencyTTFTMs = 0.0;

	/** End-to-end stream completion latency in milliseconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	double LatencyTotalMs = 0.0;

	/** Developer quality label (`Unlabeled`, `GoodSample`, `BadSample`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	EEGA_TelemetryQualityLabel QualityLabel = EEGA_TelemetryQualityLabel::Unlabeled;

	/** UTC timestamp when the turn completed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	FDateTime RecordedUtc;

	/** Optional System 1 source mode label for dual-model distillation ("ColabRemoteHttp", "LocalHeuristicRule", etc.). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	FString System1SourceLabel;

	/** Optional calibrated System 1 prompt-injection/jailbreak probability in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	float System1JailbreakScore = 0.0f;

	/** Optional speculative System 1 facial emotion prediction literal (e.g. "Suspicion", "Anger"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	FString System1PredictedEmotion;

	/** Optional System 1 predicted skill or StateTree intent tag string (e.g. "EGA.Skill.Bartender"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	FString System1PredictedIntentTag;

	/** Optional perceived player hostility/offense score predicted by System 1 in [0.0, 1.0]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	float System1OffenseScore = 0.0f;

	/** Optional System 1 evaluation latency in milliseconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Telemetry")
	float System1LatencyMs = 0.0f;
};

/**
 * Thread-safe `.jsonl` telemetry trajectory recorder for Phase 2/3 31B zero-shot seed collection (Master TDD v3.0 §4.5 & §11.1).
 */
class EMBODIEDGAMEAGENT_API FEGA_TelemetryLogger
{
public:
	FEGA_TelemetryLogger() = default;
	~FEGA_TelemetryLogger() = default;

	FEGA_TelemetryLogger(const FEGA_TelemetryLogger&) = delete;
	FEGA_TelemetryLogger& operator=(const FEGA_TelemetryLogger&) = delete;

	/** Returns true only when both `bEnableEmergentAgentEngine` and `bEnableTelemetryJsonlLogger` are active. */
	static bool IsTelemetryEnabled();
	static bool IsTelemetryEnabled(const FEGA_FeatureConfig& Config);

	/** Computes a default `.jsonl` file path under `Saved/EGA/Telemetry/` with zero filesystem side effects. */
	static FString BuildDefaultJsonlFilePath(const FString& SessionName = TEXT("DefaultSession"));

	/** Appends a compact single-line JSON record (`\r\n` terminated) using `UEGA_DeveloperSettings::GetActiveConfig()`. */
	bool AppendRecord(const FEGA_TelemetryRecord& Record, const FString& TargetJsonlFilePath) const;

	/**
	 * Appends a compact single-line JSON record (`\r\n` terminated) atomically under mutex.
	 * Zero-Fake-Switch: returns `false` with ZERO file creation or disk I/O when engine or telemetry toggle is disabled!
	 */
	bool AppendRecord(
		const FEGA_TelemetryRecord& Record,
		const FString& TargetJsonlFilePath,
		const FEGA_FeatureConfig& Config) const;

	/** Rewrites the matching `TurnId` entry's `quality_label` (`GoodSample` / `BadSample`) in-place inside `TargetJsonlFilePath`. */
	bool UpdateTurnQualityLabel(
		const FGuid& TurnId,
		EEGA_TelemetryQualityLabel NewLabel,
		const FString& TargetJsonlFilePath) const;

	/** Reads and parses all `.jsonl` trajectory lines from `TargetJsonlFilePath` into `OutRecords`. */
	bool ReadAllRecords(const FString& TargetJsonlFilePath, TArray<FEGA_TelemetryRecord>& OutRecords) const;

	/** Serializes a single `FEGA_TelemetryRecord` into a compact, single-line JSON string (without trailing newline). */
	static FString SerializeRecordToJsonLine(const FEGA_TelemetryRecord& Record);

	/** Parses a single JSON line back into `FEGA_TelemetryRecord`. */
	static bool DeserializeRecordFromJsonLine(const FString& JsonLine, FEGA_TelemetryRecord& OutRecord);

	static FString TaskTypeToString(EEGA_TelemetryTaskType TaskType);
	static EEGA_TelemetryTaskType ParseTaskType(const FString& Value);

	static FString QualityLabelToString(EEGA_TelemetryQualityLabel Label);
	static EEGA_TelemetryQualityLabel ParseQualityLabel(const FString& Value);

private:
	mutable FCriticalSection FileMutex;
};
