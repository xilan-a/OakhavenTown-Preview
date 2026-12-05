// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "Misc/Guid.h"

/**
 * Complete, secret-redacted inspection snapshot of a single LLM turn captured locally
 * without weakening `--app-data-dir=antigravity-ega-ephemeral` session isolation.
 */
struct EMBODIEDGAMEAGENT_API FEGA_PromptInspectRecord
{
	int32 TurnNumber = 0;
	FString TimestampUtc;
	FString SessionId;
	FString BackendName;
	FString ModelName;
	FString AccountLabel;
	FString IsolatedAcpSessionId;
	FString IsolationDirName = TEXT("antigravity-ega-ephemeral");
	bool bSessionIsolated = true;

	FName NPCId = NAME_None;
	FName SubjectKey = NAME_None;
	FString TaskType;

	FString SystemPrompt;
	FString UserPrompt;
	FString ExactWirePrompt;
	FString RawResponse;
	FString ParsedSpeech;
	FString ParsedToolName;
	FString ParsedToolArgsJson;

	float TTFTMs = 0.0f;
	float TotalLatencyMs = 0.0f;
	bool bSucceeded = false;
	FString ErrorMessage;

	/** Combines SystemPrompt and UserPrompt (Slots 1-8) into a clean readable block for the Inspector tab. */
	FString FormatFullSlotPrompt() const;

	/** Total character count across SystemPrompt and UserPrompt. */
	int32 EstimatePromptChars() const;

	/** Rough estimated token count (mixed CJK/Latin heuristic) across SystemPrompt and UserPrompt. */
	int32 EstimatePromptTokens() const;
};

/**
 * Per-request wire metadata stashed by backend modules (e.g. `UEGA_AgyCliBackendModule`)
 * and merged into `FEGA_PromptInspectRecord` on turn completion in `UEGA_InferencePoolSubsystem`.
 */
struct EMBODIEDGAMEAGENT_API FEGA_PromptWireMetadata
{
	FString BackendName;
	FString ModelName;
	FString AccountLabel;
	FString IsolatedAcpSessionId;
	FString IsolationDirName = TEXT("antigravity-ega-ephemeral");
	bool bSessionIsolated = true;
	FString ExactWirePrompt;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FOnEGAPromptRecordCaptured, const FEGA_PromptInspectRecord& /*Record*/);

/**
 * Thread-safe singleton prompt & session inspector recorder (`EmbodiedGameAgent` runtime).
 *
 * Persists in memory across PIE end so the UE Editor dockable Inspector tab can still inspect
 * a just-finished PIE session, while simultaneously mirroring unescaped human-readable Markdown
 * (`latest_session.md`, `latest_by_npc/<NPCId>.md`, `session_<Id>.md`) and structured JSONL
 * (`latest_session.jsonl`, `session_<Id>.jsonl`) under `Saved/EGA/PromptInspector/` with strict
 * secret redaction (`SanitizeNoSecrets`).
 */
class EMBODIEDGAMEAGENT_API FEGA_PromptInspectorRecorder
{
public:
	static constexpr int32 DefaultMaxInMemoryRecords = 300;

	/** Global singleton accessor. */
	static FEGA_PromptInspectorRecorder& Get();

	/** Multicast delegate dispatched on GameThread whenever a new turn is recorded. */
	FOnEGAPromptRecordCaptured& OnPromptRecordCaptured();

	/** Starts a new recording session (resets `latest_session.*` and `latest_by_npc/` cleanly). */
	void BeginNewSession(const FString& InSessionId, const FString& InMapName = FString());

	/** Redacts secrets, stores in memory ring buffer, mirrors to Markdown + JSONL on disk, and notifies GameThread listeners. */
	void RecordTurn(FEGA_PromptInspectRecord Record);

	/** Thread-safe snapshot copy of all in-memory records (oldest to newest). */
	void GetInMemoryRecords(TArray<FEGA_PromptInspectRecord>& OutRecords) const;

	/** Returns current in-memory record count. */
	int32 GetInMemoryRecordCount() const;

	/** Returns the currently active session ID. */
	FString GetActiveSessionId() const;

	/** Clears in-memory records (useful for tests or manual Inspector reset). */
	void ClearInMemoryRecords();

	/** Stashes backend wire prompt & isolated ACP metadata keyed by inference `RequestId`. */
	void StashWireMetadataForRequest(const FGuid& RequestId, const FEGA_PromptWireMetadata& Metadata);

	/** Updates the isolated ACP session / conversation ID once observed mid-stream for `RequestId`. */
	void UpdateAcpSessionIdForRequest(const FGuid& RequestId, const FString& AcpSessionId);

	/** Pops and returns stashed wire metadata for `RequestId` if present. */
	bool ConsumeWireMetadataForRequest(const FGuid& RequestId, FEGA_PromptWireMetadata& OutMetadata);

	/**
	 * Loads historical prompt records from either a `Saved/EGA/PromptInspector/*.jsonl` file
	 * OR a legacy `Saved/EGA/Telemetry/World_*.jsonl` file.
	 */
	static bool LoadRecordsFromJsonlFile(const FString& FilePath, TArray<FEGA_PromptInspectRecord>& OutRecords);

	/** Discovers available historical JSONL files across `PromptInspector/` and legacy `Telemetry/` (newest first). */
	void ListAvailableSessionJsonlFiles(TArray<FString>& OutFilePaths) const;

	/** Returns the active output directory (`Saved/EGA/PromptInspector` unless overridden for tests). */
	FString GetPromptInspectorDirectory() const;

	/** Returns full path to `latest_session.md`. */
	FString GetLatestSessionMarkdownPath() const;

	/** Returns full path to `latest_session.jsonl`. */
	FString GetLatestSessionJsonlPath() const;

	/** Returns full path to `latest_by_npc/` directory. */
	FString GetLatestByNpcDirectory() const;

	/** Opens `Saved/EGA/PromptInspector/` in OS file explorer (creates directory first if missing). */
	void OpenPromptInspectorFolderInOS() const;

	/** Opens `latest_session.md` in default OS Markdown/text viewer if present (falls back to opening folder). */
	void OpenLatestMarkdownInOS() const;

	/** Test-only override redirecting all disk writes away from real PIE logs (pass empty string to restore default). */
	void SetOutputDirectoryOverrideForTesting(const FString& InOverrideDir);

	/** Redacts bearer tokens, API keys (`sk-...`, `AIza...`), cookies, and `oauth_creds` secrets before logging or display. */
	static FString SanitizeNoSecrets(const FString& Input);

	/** Formats a single turn into clean, unescaped Markdown with Slot 1-8 prompts & response. */
	static FString FormatRecordAsMarkdownSection(const FEGA_PromptInspectRecord& Record);

	/** Formats the session banner header written at the top of `latest_session.md` & `session_<Id>.md`. */
	static FString FormatSessionHeaderMarkdown(
		const FString& SessionId,
		const FString& MapName,
		const FString& IsolationDirName);

private:
	FEGA_PromptInspectorRecorder() = default;

	static FString SanitizeFilenameToken(const FString& RawToken);
	static FString SerializeRecordToJsonlLine(const FEGA_PromptInspectRecord& Record);
	static void AppendUtf8StringToFile(const FString& FilePath, const FString& Content);
	void EnsureOutputDirectoriesLocked(const FString& RootDir) const;

	mutable FCriticalSection DataMutex;
	FOnEGAPromptRecordCaptured PromptRecordCapturedDelegate;

	FString ActiveSessionId;
	FString ActiveMapName;
	FString OutputDirOverride;
	int32 TurnCounter = 0;

	TArray<FEGA_PromptInspectRecord> InMemoryRecords;
	TMap<FGuid, FEGA_PromptWireMetadata> StashedWireMetadataByRequest;
};
