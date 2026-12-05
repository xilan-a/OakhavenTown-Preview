// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "Misc/Guid.h"
#include "Ports/EGA_CorePorts.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "EGA_AgyCliBackendModule.generated.h"

class UEGA_InferencePoolSubsystem;

namespace EGA_AgyCliInternal
{
	class FAgyCliWorkerJob;
	class FAgyPersistentAcpClient;
	struct FEGA_EphemeralConversationTracker;
}

/**
 * One selectable model entry dynamically reported by the local Antigravity CLI (`agy acp`).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_AgyCliModelOption
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI")
	FString ModelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI")
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI")
	FString Description;
};

/**
 * Live runtime snapshot of the Antigravity CLI backend exposed to player settings UI, HUDs, and Blueprints.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_AgyCliConfigSnapshot
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	bool bPersistentAcpEnabled = true;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	bool bPersistentAcpRunning = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	bool bPersistentAcpReady = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	bool bPersistentAcpWarmingUp = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	FString ActiveModelId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	FString ActiveEffortLevel = TEXT("low");

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	TArray<FEGA_AgyCliModelOption> AvailableModels;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	TArray<FString> AvailableEffortLevels;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	int32 ActiveSessionCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	int32 TotalCompletedAcpTurns = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	int32 DeniedToolPermissionCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	FString LastStatusText;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	FString AuthenticatedAccountEmail;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	FString AuthenticatedTierName;
};

/**
 * Explicit 4-mode player-selectable LLM backend mode presented at PIE startup and via F9 / EGA.AgySettings.
 */
UENUM(BlueprintType)
enum class EEGA_LLMBackendLaunchMode : uint8
{
	/** 1) 无 LLM：离线 ScenarioSim 仿真后端（零外部网络与 CLI 调用） */
	OfflineNoLLM	UMETA(DisplayName = "无 LLM (离线仿真)"),
	/** 2) 本地 agy cli：常驻 `agy acp --stdio` 或单次 `--print` 隔离会话 */
	LocalAgyCli		UMETA(DisplayName = "本地 agy cli"),
	/** 3) 远端 Colab：公网隧道 OpenAI 兼容 + 可选 System 1 HTTP */
	RemoteColab		UMETA(DisplayName = "远端 Colab"),
	/** 4) APIKey：商用 / 自建 OpenAI 兼容接口（API Key 仅内存瞬态绑定，绝不落盘） */
	ApiKeyOpenAI	UMETA(DisplayName = "APIKey (OpenAI 兼容)")
};

/**
 * Non-secret player preferences persisted to `GameUserSettings.ini` so the next PIE launch pre-fills
 * the player's last selections. By construction this struct NEVER stores any plaintext API key.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_PlayerLLMBackendPreferences
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch")
	EEGA_LLMBackendLaunchMode SelectedMode = EEGA_LLMBackendLaunchMode::OfflineNoLLM;

	// --- Mode 2: Local agy cli ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|AgyCLI")
	FString AgyModelId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|AgyCLI")
	FString AgyEffortLevel = TEXT("low");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|AgyCLI")
	bool bAgyUsePersistentAcp = true;

	// --- Mode 3: Remote Colab ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|Colab")
	FString ColabApiBaseUrl;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|Colab")
	FString ColabModelName = TEXT("Qwen/Qwen3.6-35B-A3B");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|Colab")
	bool bColabAllowEmptyApiKey = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|Colab")
	bool bColabInjectNgrokSkipWarningHeader = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|Colab")
	bool bColabUseStructuredOutputsJsonSchema = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|Colab")
	EEGA_System1BackendMode ColabSystem1BackendMode = EEGA_System1BackendMode::AutoColabOrLocalRule;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|Colab")
	float ColabActorTemperature = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|Colab")
	float ColabMemoryTemperature = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|Colab")
	int32 ColabMaxCompletionTokens = 2048;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|Colab")
	float ColabRequestTimeoutSeconds = 45.0f;

	// --- Mode 4: Commercial / Self-hosted OpenAI-compatible APIKey ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|ApiKey")
	FString ApiKeyBaseUrl;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|ApiKey")
	FString ApiKeyModelName = TEXT("gpt-4o-mini");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|ApiKey")
	FString ApiKeyEnvVarName = TEXT("EGA_LLM_API_KEY");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|ApiKey")
	bool bApiKeyUseStructuredOutputsJsonSchema = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|ApiKey")
	float ApiKeyActorTemperature = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|ApiKey")
	float ApiKeyMemoryTemperature = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|ApiKey")
	int32 ApiKeyMaxCompletionTokens = 2048;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Launch|ApiKey")
	float ApiKeyRequestTimeoutSeconds = 45.0f;
};

/**
 * Measured async ping / readiness result for local `agy.exe` CLI (persistent ACP handshake/session or `--version`)
 * as well as instant offline ScenarioSim readiness checks.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_AgyCliPingResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	bool bSuccess = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	bool bExecutableFound = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	bool bPersistentAcpReady = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	double LatencyMs = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	int32 DiscoveredModelCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	FString ResolvedExecutablePath;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	TArray<FEGA_AgyCliModelOption> AvailableModels;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	FString StatusDetail;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	FString AuthenticatedAccountEmail;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EGA|AgyCLI")
	FString AuthenticatedTierName;
};

DECLARE_DELEGATE_OneParam(FOnEGAAgyCliPingCompleted, const FEGA_AgyCliPingResult& /*Result*/);

/**
 * Incremental parser state for consuming `agy.exe --output-format stream-json` NDJSON event lines.
 */
struct EMBODIEDGAMEAGENT_API FEGA_AgyCliStreamParseState
{
	FString AccumulatedModelOutput;
	FString LastCumulativeStepThinking;
	FString LastCumulativeStepText;
	FString DiagnosticErrorText;
	/** Validated canonical UUID captured from `agy --output-format stream-json` (`init`/`step_update`/`result`). */
	FString CapturedConversationId;
	bool bInsideStreamThinkingTag = false;
	bool bEmittedAnyTextDelta = false;
	bool bSawResultErrorEvent = false;
};

/**
 * Sanctioned Antigravity CLI (`agy.exe`) subscription backend implementing `IEGA_LLMBackendPort`.
 *
 * Spawns the official `agy.exe` binary as a hidden child process on an isolated `FEGA_HardwareGuardSolver`
 * background worker thread using ONLY documented public CLI flags (`--print`, `--disable-slash-commands`,
 * `--output-format`, `--input-format`, `--json-schema`, `--model`, `--effort`) so the user's authenticated
 * CLI session serves live NPC cognition at 60FPS without freezing the PIE `GameThread` or touching internal auth files.
 */
UCLASS(BlueprintType, EditInlineNew, DefaultToInstanced)
class EMBODIEDGAMEAGENT_API UEGA_AgyCliBackendModule : public UObject, public IEGA_LLMBackendPort
{
	GENERATED_BODY()

public:
	UEGA_AgyCliBackendModule();
	virtual ~UEGA_AgyCliBackendModule() override;

	/** Executable name or full path to `agy.exe` (auto-resolved across system `PATH` and standard local install paths). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI")
	FString AgyExecutablePath = TEXT("agy.exe");

	/** Optional `--model` override flag (leave empty to use the user's default AGY subscription model). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI")
	FString OptionalModelFlag;

	/** Reasoning `--effort` flag passed to `agy.exe` (`low`, `medium`, or `high`; defaults to `medium`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI")
	FString EffortLevel = TEXT("medium");

	/**
	 * Optional `--json-schema` enforcement toggle.
	 * Defaults to false so `<think>...</think>` reasoning traces can stream freely ahead of the structured JSON object.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI")
	bool bEnforceJsonSchemaFlag = false;

	/**
	 * When true (default), invokes `--output-format stream-json` to forward live `text_delta` token chunks incrementally;
	 * when false, invokes `--output-format text` and streams raw UTF-8 stdout bytes directly.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI")
	bool bUseStreamJsonOutputFormat = true;

	/** Minimum child-process execution timeout floor in seconds so CLI session initialization and reasoning complete cleanly. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI", meta = (ClampMin = "0.5", ClampMax = "600.0"))
	float MinCliTimeoutSeconds = 90.0f;

	/**
	 * Deprecated legacy config toggle kept strictly for Blueprint/INI serialization compatibility.
	 * Oversized prompts (>22KB) ALWAYS stream over the cancellable, timeout-bounded stdin pipe;
	 * `--dangerously-skip-permissions` is NEVER emitted under any configuration.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI")
	bool bAllowDangerousPermissionsForOversizedPrompts = false;

	/**
	 * Dedicated Antigravity `--project` namespace used for isolated EGA runtime turns so ephemeral NPC
	 * requests never pollute the developer's main project conversation list. Leave empty to omit `--project`.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI|Isolation")
	FString IsolatedProjectId = TEXT("EGA_Ephemeral_Runtime");

	/**
	 * When true (default), automatically cleans up each ephemeral `agy.exe` conversation immediately after
	 * the turn finishes (via documented `ConversationService/DeleteConversation` when LS env vars exist,
	 * with safe UUID-scoped scratch artifact cleanup fallback when running standalone).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI|Isolation")
	bool bAutoCleanupEphemeralConversations = true;

	/**
	 * When true (default) and `ANTIGRAVITY_LS_ADDRESS` / `ANTIGRAVITY_CSRF_TOKEN` are unavailable (or HTTP delete fails),
	 * removes ONLY strictly UUID-validated `brain/<uuid>/`, `conversations/<uuid>.db*`, and `presence/<uuid>.lock`
	 * under the agy app data directory without ever touching `conversation_summaries.db` or unrelated sessions.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI|Isolation")
	bool bCleanupDiskArtifactsWhenApiUnavailable = true;

	/**
	 * When true (default), records every captured ephemeral UUID to `Saved/EGA/AgyTemp/ephemeral_conversations.jsonl`
	 * so the companion cleanup script can sweep any leftover index entries via official `DeleteConversation`.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI|Isolation")
	bool bRecordEphemeralLedger = true;

	/**
	 * When true (default), keeps ONE persistent hidden `agy.exe acp --stdio` server alive across NPC turns,
	 * creating a fresh isolated session per turn (`~22ms`) with true concurrent multiplexing and automatic
	 * protocol-level denial of all tool/MCP permission requests. When false, falls back to per-turn `agy --print`.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI|ACP")
	bool bUsePersistentAcpServer = true;

	/**
	 * Isolated `--app-data-dir` folder name under `~/.gemini/` for the persistent ACP server (default `antigravity-ega-ephemeral`).
	 * Keeps all ephemeral sessions and summaries physically separate from `~/.gemini/antigravity-cli` while preserving OAuth login.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI|ACP")
	FString IsolatedAcpAppDataDirName = TEXT("antigravity-ega-ephemeral");

	/**
	 * When true (default), automatically rejects every incoming ACP `session/request_permission` request so NPCs
	 * can NEVER invoke host MCP servers (`blender`, `unreal-mcp`, etc.) or shell/filesystem tools during inference.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|AgyCLI|ACP")
	bool bDenyAllAcpToolPermissionRequests = true;

#if WITH_DEV_AUTOMATION_TESTS
	/** Test-only leading CLI arguments (e.g. `-u "<script.py>"` when invoking a real Python test subprocess via `AgyExecutablePath`). */
	FString TestLeadingArgsPrefix;
	/** Test-only override forcing persistent ACP mode even when `TestLeadingArgsPrefix` is populated (preserves legacy `--print` tests). */
	bool bTestForcePersistentAcpMode = false;
	/** Test-only override for `ANTIGRAVITY_LS_ADDRESS` (e.g. `127.0.0.1:<port>` loopback mock server). */
	FString TestConversationServiceAddressOverride;
	/** Test-only override for `ANTIGRAVITY_CSRF_TOKEN`. */
	FString TestConversationServiceCsrfOverride;
	/** Test-only override for the agy app data directory containing `brain/`, `conversations/`, and `presence/`. */
	FString TestAppDataDirOverride;
	/** Test-only override for the JSONL ledger file path. */
	FString TestLedgerPathOverride;
	/** Test-only switch ignoring process-level `ANTIGRAVITY_LS_ADDRESS`/`ANTIGRAVITY_CSRF_TOKEN` env vars to exercise disk fallback deterministically. */
	bool bTestIgnoreEnvConversationService = false;
#endif

	// --------------------------------------------------------------------------------------------
	// System Discovery & Sanctioned CLI Command Helpers
	// --------------------------------------------------------------------------------------------

	/** Returns true when `AgyExecutablePath` (or `agy.exe` on `PATH`) resolves to a valid executable on disk. */
	bool IsAgyCliAvailableOnSystem(FString* OutResolvedPath = nullptr) const;

	/** Static helper resolving `CandidateExecutable` (default `"agy.exe"`) across explicit paths, `PATH`, and `%LOCALAPPDATA%/agy/bin`. */
	static bool ResolveAgyExecutableOnSystem(
		FString* OutResolvedPath = nullptr,
		const FString& CandidateExecutable = TEXT("agy.exe"));

	/** Blueprint helper querying whether `agy.exe` is installed and discoverable on this machine. */
	UFUNCTION(BlueprintPure, Category = "EGA|AgyCLI")
	static bool IsSystemAgyCliInstalled();

	/** Normalizes `InEffort` onto a sanctioned `agy --effort` literal (`low`, `medium`, `high`, `xhigh`, `max`). */
	static FString NormalizeSanctionedEffortLevel(const FString& InEffort);

	/** Escapes an arbitrary Unicode string for Win32 `CreateProcessW` / `CommandLineToArgvW` quoted argument passing. */
	static FString QuoteWin32CommandLineArg(const FString& UnquotedArg);

	/**
	 * Parses a Windows WinINET `ProxyServer` registry value into normalized `HTTP_PROXY` / `HTTPS_PROXY` URLs.
	 * Supports simple (`127.0.0.1:7897`, `http://127.0.0.1:7897`, `socks5://127.0.0.1:7897` -> applied to both HTTP & HTTPS)
	 * and per-scheme (`http=127.0.0.1:7897;https=127.0.0.1:7898`, `socks=127.0.0.1:7897`) formats.
	 * Returns true if at least one valid proxy URL was parsed.
	 */
	static bool ParseWindowsProxyServerString(
		const FString& RawProxyServer,
		FString& OutHttpProxy,
		FString& OutHttpsProxy);

	/**
	 * On Windows, inspects `HKCU\Software\Microsoft\Windows\CurrentVersion\Internet Settings` (`ProxyEnable` & `ProxyServer`)
	 * and populates `HTTP_PROXY` / `HTTPS_PROXY` (plus `NO_PROXY=127.0.0.1,localhost` if empty) ONLY when those environment
	 * variables are currently unset and system proxy is enabled, so child Go processes (`agy.exe`) inherit Windows system proxy
	 * without ever proxying loopback/VibeUE/test traffic. Thread-safe across concurrent worker launches.
	 */
	static bool EnsureWindowsSystemProxyInheritedForChildProcess();

	/**
	 * Builds the sanctioned CLI argument string for `ChatRequest`, unconditionally routing oversized prompts (>22KB)
	 * onto `OutStdinPromptPayload`, emitting `--project <InIsolatedProjectId>` when non-empty, and NEVER emitting
	 * `--dangerously-skip-permissions` regardless of legacy config flags.
	 */
	static FString BuildSanctionedCliParams(
		const FEGA_LLMChatRequest& ChatRequest,
		bool bUseStreamJson,
		const FString& InEffortLevel,
		const FString& InOptionalModelFlag,
		const FString& SchemaTempFilePath,
		bool bLegacyAllowDangerousPermissionsFlag,
		FString& OutStdinPromptPayload,
		const FString& InIsolatedProjectId = TEXT(""));

	/**
	 * Builds the sanctioned CLI argument string for `agy.exe acp --stdio` persistent multi-session mode.
	 * Uses `--include-default-customizations=false` and strictly sanitized `--app-data-dir=<dir>`.
	 */
	static FString BuildSanctionedAcpServerParams(const FString& InIsolatedAppDataDirName);

	/** Normalizes a requested model ID onto the matching base model ID exposed by ACP `configOptions` (e.g. stripping `-low` suffix if needed). */
	static FString ResolveAcpBaseModelId(
		const FString& RequestedModelId,
		const TArray<FEGA_AgyCliModelOption>& AvailableModels);

	/** Resolves the isolated ACP app data directory (`OptionalOverrideDir` > `~/.gemini/<SanitizedDirName>`). */
	static FString ResolveIsolatedAcpAppDataDirectory(
		const FString& InIsolatedAppDataDirName,
		const FString& OptionalOverrideDir = TEXT(""));

	/** Validates canonical RFC-4122 36-char lowercase/uppercase UUID (`8-4-4-4-12` hex+hyphens) with zero path-traversal risk. */
	static bool IsValidConversationUuid(const FString& CandidateId);

	/** Resolves the Antigravity CLI app data directory (`OptionalOverrideDir` > `ANTIGRAVITY_APP_DATA_DIR` > `~/.gemini/antigravity-cli`). */
	static FString ResolveAgyAppDataDirectory(const FString& OptionalOverrideDir = TEXT(""));

	/** Returns the default persistent JSONL ledger path (`Saved/EGA/AgyTemp/ephemeral_conversations.jsonl`). */
	static FString GetDefaultEphemeralLedgerPath();

	/** Appends one strictly UUID-validated ephemeral conversation record to the thread-safe JSONL ledger. */
	static bool AppendEphemeralConversationToLedger(
		const FString& ConversationId,
		const FString& InIsolatedProjectId,
		const FString& CleanupStatus,
		const FString& OptionalLedgerPathOverride = TEXT(""));

	/**
	 * Safely deletes ONLY strictly UUID-validated per-conversation scratch artifacts (`brain/<uuid>/`,
	 * `conversations/<uuid>.db*`, `presence/<uuid>.lock`) under the agy app data directory.
	 * NEVER modifies `conversation_summaries.db` or any unrelated conversation files.
	 */
	static bool DeleteEphemeralConversationArtifactsOnDisk(
		const FString& ConversationId,
		const FString& OptionalAppDataDirOverride = TEXT(""),
		int32* OutDeletedArtifactCount = nullptr);

	/** Strips Markdown ```json code fences and surrounding prose while preserving any leading `<think>...</think>` trace. */
	static FString StripMarkdownJsonCodeFences(const FString& RawText);

	/**
	 * Parses one `agy.exe --output-format stream-json` NDJSON line into `InOutState` without duplicating cumulative text.
	 * Returns true if the line carried recognized JSON/diagnostic state and populates `OutTextToEmit` with incremental UTF-8 text chunks.
	 */
	static bool ConsumeStreamJsonLine(
		const FString& RawLine,
		FEGA_AgyCliStreamParseState& InOutState,
		FString& OutTextToEmit);

	/** Closes any dangling `<think>` block at end-of-stream and appends `</think>` to `OutTextToEmit`. */
	static void FlushStreamJsonThinkingCloseTag(
		FEGA_AgyCliStreamParseState& InOutState,
		FString& OutTextToEmit);

	/**
	 * Parses the latest authenticated account email from non-secret `agy acp` server log lines
	 * (`OAuth: authenticated successfully as <email>` or `applyAuthResult: email=<email>,`).
	 * NEVER reads credential/token files; returns empty string when absent or malformed.
	 */
	static FString ParseAuthenticatedEmailFromAcpLogText(const FString& LogText);

	/** Pre-warms the persistent `agy.exe acp --stdio` server asynchronously off the GameThread and fetches live account model options. */
	UFUNCTION(BlueprintCallable, Category = "EGA|AgyCLI|ACP")
	void WarmupPersistentAcpServerAsync();

	/** Cleanly restarts the persistent `agy.exe acp --stdio` server and triggers warmup to pick up newly switched accounts & models. */
	UFUNCTION(BlueprintCallable, Category = "EGA|AgyCLI|ACP")
	void RestartPersistentAcpServerAsync();

	/**
	 * Asynchronously pings the local `agy.exe` CLI backend off the GameThread and reports measured round-trip
	 * latency (ms) and discovered account models on the GameThread.
	 * - In persistent ACP mode: performs an isolated `session/new` + `session/close` round-trip and auto-cleans the UUID.
	 * - In legacy `--print` mode: probes `agy.exe --version` with timeout protection.
	 */
	void PingAgyCliAsync(FOnEGAAgyCliPingCompleted OnCompleted, float TimeoutSeconds = 15.0f);

	/** Instant readiness probe helper for Mode 1 (`无 LLM` / Offline ScenarioSim, 0 ms). */
	UFUNCTION(BlueprintPure, Category = "EGA|Launch")
	static FEGA_AgyCliPingResult BuildOfflineScenarioSimPingResult(bool bScenarioSimReady = true);

	/** Converts a 4-mode enum to a stable INI token (`OfflineNoLLM`, `LocalAgyCli`, `RemoteColab`, `ApiKeyOpenAI`). */
	static FString LaunchModeToConfigString(EEGA_LLMBackendLaunchMode Mode);

	/** Parses a persisted INI token back into `EEGA_LLMBackendLaunchMode`. */
	static bool ParseLaunchModeFromConfigString(const FString& InStr, EEGA_LLMBackendLaunchMode& OutMode);

	/** Converts `EEGA_System1BackendMode` to a stable INI token. */
	static FString System1ModeToConfigString(EEGA_System1BackendMode Mode);

	/** Parses a persisted INI token back into `EEGA_System1BackendMode`. */
	static bool ParseSystem1ModeFromConfigString(const FString& InStr, EEGA_System1BackendMode& OutMode);

	/** Builds initial 4-mode launch preferences seeded from `BaseConfig` (before overlaying `GameUserSettings.ini`). */
	static FEGA_PlayerLLMBackendPreferences BuildDefaultLaunchPreferencesFromConfig(const FEGA_FeatureConfig& BaseConfig);

	/** Builds a clean runtime `FEGA_FeatureConfig` snapshot corresponding to `Prefs` (clamping all numeric parameters). */
	static FEGA_FeatureConfig BuildFeatureConfigForLaunchPreferences(
		const FEGA_FeatureConfig& BaseConfig,
		const FEGA_PlayerLLMBackendPreferences& Prefs);

	/**
	 * Applies the origin-scoped transient API key policy for `TargetMode` strictly in memory (never written to disk).
	 * Preserves an existing origin-bound key when re-applying `ApiKeyOpenAI` on the same origin with empty input
	 * (e.g. mid-PIE F9 tuning), while clearing stale overrides on cross-origin or mode switches.
	 * Returns true when an existing same-origin bound key was preserved.
	 */
	static bool ApplyTransientApiKeyPolicyForLaunchMode(
		UEGA_InferencePoolSubsystem* PoolSub,
		EEGA_LLMBackendLaunchMode TargetMode,
		const FString& TargetApiBaseUrl,
		const FString& OptionalTransientApiKey,
		bool bHasPreviousSelection,
		EEGA_LLMBackendLaunchMode PreviousMode,
		const FString& PreviousApiKeyBaseUrl);

	/**
	 * Persists ONLY non-secret 4-mode launch selections to `GameUserSettings.ini` (or `OptionalConfigFilename` in tests).
	 * NEVER accepts or writes any plaintext API key.
	 */
	static void SavePlayerLLMLaunchPreferences(
		const FEGA_PlayerLLMBackendPreferences& InPrefs,
		const FString& OptionalConfigFilename = FString());

	/**
	 * Loads persisted non-secret 4-mode launch selections from `GameUserSettings.ini` (or `OptionalConfigFilename` in tests)
	 * on top of `InOutPrefs`; returns true if any saved key existed.
	 */
	static bool LoadPlayerLLMLaunchPreferences(
		FEGA_PlayerLLMBackendPreferences& InOutPrefs,
		const FString& OptionalConfigFilename = FString());

	/** Returns true if the persistent `agy.exe acp --stdio` background server process is currently alive. */
	UFUNCTION(BlueprintPure, Category = "EGA|AgyCLI|ACP")
	bool IsPersistentAcpServerRunning() const;

	/** Returns true if the persistent `agy.exe acp --stdio` server has completed handshake/warmup and can open sessions in ~22ms. */
	UFUNCTION(BlueprintPure, Category = "EGA|AgyCLI|ACP")
	bool IsPersistentAcpServerReady() const;

	/**
	 * Updates the player's selected model ID (empty = use agy default) and thought effort (`low|medium|high|xhigh`)
	 * live for all subsequent NPC turns without restarting the persistent server, optionally persisting to GameUserSettings.ini.
	 */
	UFUNCTION(BlueprintCallable, Category = "EGA|AgyCLI|Preferences")
	bool SetSelectedModelAndEffort(
		const FString& InModelId,
		const FString& InEffortLevel,
		bool bPersistToUserSettings = true);

	/** Toggles persistent ACP server mode vs legacy per-turn `--print` mode at runtime, optionally saving to GameUserSettings.ini. */
	UFUNCTION(BlueprintCallable, Category = "EGA|AgyCLI|Preferences")
	void SetPersistentAcpModeEnabled(bool bEnablePersistentAcp, bool bPersistToUserSettings = true);

	/** Returns a thread-safe live snapshot of ACP status, active model/effort, and dynamically fetched account model catalog. */
	UFUNCTION(BlueprintPure, Category = "EGA|AgyCLI|Preferences")
	FEGA_AgyCliConfigSnapshot GetLiveConfigSnapshot() const;

	/** Persists player-selected AGY CLI model, effort level, and persistent ACP preference into `GameUserSettings.ini`. */
	UFUNCTION(BlueprintCallable, Category = "EGA|AgyCLI|Preferences")
	static void SavePlayerAgyCliPreferences(
		const FString& InModelId,
		const FString& InEffortLevel,
		bool bInUsePersistentAcp = true);

	/** Loads player-selected AGY CLI preferences from `GameUserSettings.ini`; returns true if any saved preference existed. */
	UFUNCTION(BlueprintCallable, Category = "EGA|AgyCLI|Preferences")
	static bool LoadPlayerAgyCliPreferences(
		FString& OutModelId,
		FString& OutEffortLevel,
		bool& bOutUsePersistentAcp);

	/** Cancels and joins all active `agy.exe` child processes and cleanly shuts down any persistent ACP server. */
	UFUNCTION(BlueprintCallable, Category = "EGA|AgyCLI")
	void CancelAllActiveProcesses();

	/** Flushes cleanup for all tracked ephemeral conversation UUIDs observed by this backend instance. */
	UFUNCTION(BlueprintCallable, Category = "EGA|AgyCLI|Isolation")
	int32 FlushTrackedEphemeralConversationsCleanup();

	/** Returns a snapshot of ephemeral conversation UUIDs observed by this backend instance. */
	UFUNCTION(BlueprintPure, Category = "EGA|AgyCLI|Isolation")
	TArray<FString> GetTrackedEphemeralConversationIds() const;

	/** Returns the number of currently active in-flight `agy.exe` worker jobs / ACP sessions. */
	UFUNCTION(BlueprintPure, Category = "EGA|AgyCLI")
	int32 GetActiveProcessCount() const;

	// --------------------------------------------------------------------------------------------
	// UObject Lifecycle
	// --------------------------------------------------------------------------------------------

	virtual void BeginDestroy() override;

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
	bool ShouldRouteThroughPersistentAcp() const;
	TSharedPtr<EGA_AgyCliInternal::FAgyPersistentAcpClient, ESPMode::ThreadSafe> EnsurePersistentAcpClientRunning(
		const FString& ResolvedExecutable,
		const struct FEGA_FeatureConfig& ConfigSnapshot,
		bool bRequestWarmupSession);
	void ShutdownPersistentAcpClient();
	void ReapFinishedWorkers();
	void ShutdownAndJoinAllWorkers();

private:
	mutable FCriticalSection JobsMutex;
	TMap<FGuid, TSharedPtr<EGA_AgyCliInternal::FAgyCliWorkerJob, ESPMode::ThreadSafe>> ActiveJobs;
	TArray<TSharedPtr<EGA_AgyCliInternal::FAgyCliWorkerJob, ESPMode::ThreadSafe>> AllLaunchedJobs;
	TSharedPtr<EGA_AgyCliInternal::FAgyPersistentAcpClient, ESPMode::ThreadSafe> PersistentAcpClient;
	TSharedPtr<EGA_AgyCliInternal::FEGA_EphemeralConversationTracker, ESPMode::ThreadSafe> EphemeralTracker;
};
