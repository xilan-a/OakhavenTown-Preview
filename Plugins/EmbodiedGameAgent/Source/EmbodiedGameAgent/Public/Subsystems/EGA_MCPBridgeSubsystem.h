// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Data/EGA_SkillDataAsset.h"
#include "GameplayTagContainer.h"
#include "Misc/Optional.h"
#include "Ports/EGA_CorePorts.h"
#include "Solvers/EGA_SovereigntyGateSolver.h"
#include "StructUtils/InstancedStruct.h"
#include "Subsystems/WorldSubsystem.h"
#include "Types/EGA_OutputContracts.h"
#include "UObject/ScriptInterface.h"
#include "EGA_MCPBridgeSubsystem.generated.h"

class AActor;
class UEGA_HarnessWorldSubsystem;

/**
 * Zero-copy in-process MCP Read-Only Resource Snapshot gathered directly from Hexagonal C++ Ports
 * without JSON socket/pipe serialization overhead (Master TDD v3.0 §0 Rule #2, §3.1, §5.1 & §9.4).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_MCPResourceSnapshot
{
	GENERATED_BODY()

	/** Target NPC identifier whose local context was sampled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MCP")
	FName NPCId = NAME_None;

	/** Exact authoritative stack counts queried for probed item IDs on the NPC's `IEGA_InventoryPort`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MCP")
	TMap<FName, int32> ProbedInventoryQuantities;

	/** Compact deterministic summary of probed NPC inventory holdings (`"Ale_Mug x2, Iron_Shield x1"`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MCP")
	FString InventorySummary;

	/** Authoritative calendar day, hour, and weather snapshot from `IEGA_TimeWeatherPort`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MCP")
	FEGA_TimeWeatherSnapshot TimeWeather;

	/** Compact deterministic time/weather string ready for Harness Slot 6 injection. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MCP")
	FString FormattedTimeWeather;

	/** Observable appearance / disguise signature tags currently worn by the interlocutor (`IEGA_AppearancePort`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MCP", meta = (Categories = "EGA.Appearance"))
	FGameplayTagContainer PlayerAppearanceTags;

	/** Deterministic sorted `"+"`-joined appearance signature key for `Region_Epithets` lookup. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MCP")
	FString AppearanceSignatureKey;

	/** True when `IEGA_AppearancePort` reports the interlocutor is actively disguised. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MCP")
	bool bIsPlayerDisguised = false;

	/** True when an inspectable courtroom physical evidence item is currently held/presented (`IEGA_InventoryPort`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MCP")
	bool bHasHeldEvidence = false;

	/** Symbolic courtroom physical evidence descriptor (`0.85+` provenance) without socket serialization. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MCP")
	FEGA_HeldEvidenceDescriptor HeldEvidence;

	/** True when Zero-Fake-Switch short-circuited snapshot gathering (`!bEnableEmergentAgentEngine` or `!bEnableInMemoryMCPRouter`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MCP")
	bool bBypassedByDisabledRouter = false;
};

/**
 * Broadcast on the authoritative server when `UEGA_MCPBridgeSubsystem::ExecuteToolCallAuthoritative` approves
 * an MCP tool call and packages its typed `FInstancedStruct` payload for downstream `UStateTreeComponent` dispatch.
 */
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FEGA_OnMCPIntentApproved,
	FName /*NPCId*/,
	FGameplayTag /*StateTreeEventTag*/,
	const FInstancedStruct& /*Payload*/);

/**
 * Broadcast on the authoritative server when `FEGA_SovereigntyGateSolver` rejects an MCP tool call and queues
 * `@Depth 0` rejection feedback into `UEGA_HarnessWorldSubsystem::ReportNPCActionFailure`.
 */
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FEGA_OnMCPToolCallRejected,
	FName /*NPCId*/,
	const FEGA_MCPToolCallPayload& /*RejectedToolCall*/,
	const FEGA_SovereigntyArbitrationResult& /*ArbitrationResult*/);

/**
 * Server-authoritative In-Process Zero-Copy MCP Bridge Subsystem (Master TDD v3.0 §0 Rule #2, §5.1, §5.2 & §7.1).
 *
 * Strictly zero dependency on UE's experimental network `ModelContextProtocol` plugin:
 *  - Exposes zero-copy `ReadNPCResourceSnapshot` across `IEGA_InventoryPort`, `IEGA_TimeWeatherPort`, and `IEGA_AppearancePort`.
 *  - Arbitrates untrusted System 2 `FEGA_MCPToolCallPayload` proposals through `FEGA_SovereigntyGateSolver`.
 *  - Executes real inventory transfers on `IEGA_InventoryPort` and broadcasts `OnMCPIntentApproved` on approval.
 *  - Pushes `DepthZeroRejectionFeedback` directly into `UEGA_HarnessWorldSubsystem::ReportNPCActionFailure` on rejection.
 */
UCLASS()
class EMBODIEDGAMEAGENT_API UEGA_MCPBridgeSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UEGA_MCPBridgeSubsystem();
	virtual ~UEGA_MCPBridgeSubsystem() override;

	/** Resolves `UEGA_MCPBridgeSubsystem` from any `UWorld` or world-context `UObject`. */
	static UEGA_MCPBridgeSubsystem* Get(const UObject* WorldContextObject);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// --------------------------------------------------------------------------------------------
	// Server-Authority & Zero-Fake-Switch Gates (AGENTS.md)
	// --------------------------------------------------------------------------------------------

	/** Returns false on `NM_Client` (or when overridden in authority tests); blocks mutating tool execution on clients! */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|MCP")
	bool HasMCPAuthority() const;

	/** Optional authority override for deterministic headless unit tests verifying `NM_Client` rejection. */
	void SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride);

	/** Returns true when `bEnableEmergentAgentEngine`, non-`Tier0`, and `bEnableInMemoryMCPRouter` are active. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|MCP")
	bool IsMCPRouterEnabled() const;

	// --------------------------------------------------------------------------------------------
	// Hexagonal Port Registration Setters / Getters (Zero Sibling Plugin Dependencies)
	// --------------------------------------------------------------------------------------------

	/** Registers default/world `IEGA_InventoryPort` used when no per-NPC or actor-component inventory port is bound. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void SetInventoryPort(TScriptInterface<IEGA_InventoryPort> InInventoryPort);

	/** Returns the currently registered default `IEGA_InventoryPort`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|MCP")
	TScriptInterface<IEGA_InventoryPort> GetInventoryPort() const { return InventoryPort; }

	/** Clears the default `IEGA_InventoryPort`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void ClearInventoryPort();

	/** Registers a per-NPC `IEGA_InventoryPort` override taking precedence over the world default port. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void RegisterNPCInventoryPort(FName NPCId, TScriptInterface<IEGA_InventoryPort> InInventoryPort);

	/** Removes a per-NPC `IEGA_InventoryPort` override. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void UnregisterNPCInventoryPort(FName NPCId);

	/** Registers `IEGA_QuestGuardPort` used by Gate 2 (`IsQuestProtectedItem`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void SetQuestGuardPort(TScriptInterface<IEGA_QuestGuardPort> InQuestGuardPort);

	/** Returns the currently registered `IEGA_QuestGuardPort`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|MCP")
	TScriptInterface<IEGA_QuestGuardPort> GetQuestGuardPort() const { return QuestGuardPort; }

	/** Clears the registered `IEGA_QuestGuardPort`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void ClearQuestGuardPort();

	/** Registers `IEGA_TimeWeatherPort` used by `ReadNPCResourceSnapshot`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void SetTimeWeatherPort(TScriptInterface<IEGA_TimeWeatherPort> InTimeWeatherPort);

	/** Returns the currently registered `IEGA_TimeWeatherPort`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|MCP")
	TScriptInterface<IEGA_TimeWeatherPort> GetTimeWeatherPort() const { return TimeWeatherPort; }

	/** Clears the registered `IEGA_TimeWeatherPort`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void ClearTimeWeatherPort();

	/** Registers fallback/world `IEGA_AppearancePort` used when `InterlocutorActor` does not carry one directly. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void SetAppearancePort(TScriptInterface<IEGA_AppearancePort> InAppearancePort);

	/** Returns the currently registered `IEGA_AppearancePort`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|MCP")
	TScriptInterface<IEGA_AppearancePort> GetAppearancePort() const { return AppearancePort; }

	/** Clears the registered `IEGA_AppearancePort`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void ClearAppearancePort();

	/** Registers `IEGA_SocialGraphPort` bridging `CoreGAS/SimGAS` unified directed social relationships into EGA. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void SetSocialGraphPort(TScriptInterface<IEGA_SocialGraphPort> InSocialGraphPort);

	/** Returns the currently registered `IEGA_SocialGraphPort`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|MCP")
	TScriptInterface<IEGA_SocialGraphPort> GetSocialGraphPort() const { return SocialGraphPort; }

	/** Clears the registered `IEGA_SocialGraphPort`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void ClearSocialGraphPort();

	/** Optional explicit `UEGA_HarnessWorldSubsystem` override for isolated unit tests. */
	void SetHarnessSubsystemOverride(UEGA_HarnessWorldSubsystem* InHarnessSubsystem);

	/** Clears any explicit `UEGA_HarnessWorldSubsystem` override. */
	void ClearHarnessSubsystemOverride();

	// --------------------------------------------------------------------------------------------
	// Pluggable External MCP Tool Handler & Capability Bundle Registry
	// --------------------------------------------------------------------------------------------

	/** Registers a pluggable domain MCP tool handler (`IEGA_MCPToolHandlerPort`) for external host/plugin capabilities. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void RegisterToolHandler(TScriptInterface<IEGA_MCPToolHandlerPort> InHandler);

	/** Unregisters a previously registered external MCP tool handler. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void UnregisterToolHandler(TScriptInterface<IEGA_MCPToolHandlerPort> InHandler);

	/** Clears all registered external MCP tool handlers. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void ClearToolHandlers();

	/** Returns the number of currently registered valid external MCP tool handlers. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedGameAgent|MCP")
	int32 GetRegisteredToolHandlerCount() const;

	/**
	 * One-call capability bundle registration for host glue (`CookerBridge`) or gameplay features:
	 * registers `OptionalHandler` on this bridge and optionally exposes `SkillAsset` for System 1 dynamic hot-mounting.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	void RegisterCapabilityBundle(
		UEGA_SkillDataAsset* SkillAsset,
		TScriptInterface<IEGA_MCPToolHandlerPort> OptionalHandler,
		bool bRegisterAsGlobalDynamicSkill = true);

	// --------------------------------------------------------------------------------------------
	// Zero-Copy In-Memory MCP Resource Snapshot & Authoritative Tool Router
	// --------------------------------------------------------------------------------------------

	/**
	 * Gathers a zero-copy in-memory MCP resource snapshot combining probed NPC inventory quantities (`IEGA_InventoryPort`),
	 * authoritative time/weather (`IEGA_TimeWeatherPort`), player disguise/appearance tags (`IEGA_AppearancePort`),
	 * and held courtroom physical evidence (`GetHeldEvidenceDescriptor`) with zero JSON/socket overhead.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	FEGA_MCPResourceSnapshot ReadNPCResourceSnapshot(
		FName NPCId,
		const TArray<FName>& ProbeItemIds,
		AActor* NPCActor = nullptr,
		AActor* InterlocutorActor = nullptr) const;

	/** Convenience C++ overload when no explicit `ProbeItemIds` list is needed. */
	FEGA_MCPResourceSnapshot ReadNPCResourceSnapshot(
		FName NPCId,
		AActor* NPCActor = nullptr,
		AActor* InterlocutorActor = nullptr) const;

	/**
	 * Server-authoritative MCP tool router:
	 * 1. Verifies `HasMCPAuthority()` (rejects `NM_Client` with `RejectedNoAuthority`).
	 * 2. Runs `FEGA_SovereigntyGateSolver::ArbitrateToolCall` across Zero-Fake-Switch + Gates 1..4.
	 * 3. On `bPermittedToExecute`: performs authoritative `IEGA_InventoryPort::TransferOrGiftItem` when required and
	 *    broadcasts `OnMCPIntentApproved(NPCId, ResolvedStateTreeEventTag, IntentPayload)`.
	 * 4. On `Rejected*`: automatically pushes `DepthZeroRejectionFeedback` into `UEGA_HarnessWorldSubsystem::ReportNPCActionFailure`
	 *    so the NPC's next cognitive turn improvises an in-character explanation!
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	FEGA_SovereigntyArbitrationResult ExecuteToolCallAuthoritative(
		FName NPCId,
		FName TargetSubjectKey,
		const FEGA_MCPToolCallPayload& ToolCall,
		const TArray<FEGA_MCPToolSignature>& ActiveToolSignatures,
		AActor* TargetRecipientActor = nullptr,
		AActor* NPCActor = nullptr);

	/**
	 * Executes a deferred physical inventory transfer (e.g. after StateTree navigation/fetch succeeds for `ServeDrink`/`TradeOffer`),
	 * verifying server authority and returning false if inventory cannot fulfill the transfer.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedGameAgent|MCP")
	bool CommitDeferredTradeTransferAuthoritative(
		FName NPCId,
		AActor* TargetRecipientActor,
		FName ItemId,
		int32 Quantity,
		AActor* NPCActor = nullptr);

public:
	/** Fired on the authoritative server when an MCP tool call is approved and packaged as an `FInstancedStruct` intent. */
	FEGA_OnMCPIntentApproved OnMCPIntentApproved;

	/** Fired on the authoritative server when an MCP tool call is rejected by the Sovereignty Gate. */
	FEGA_OnMCPToolCallRejected OnMCPToolCallRejected;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	IEGA_InventoryPort* ResolveInventoryPortForNPC(FName NPCId, AActor* NPCActor) const;
	IEGA_AppearancePort* ResolveAppearancePortForActor(AActor* InterlocutorActor) const;
	UEGA_HarnessWorldSubsystem* ResolveHarnessSubsystem() const;

private:
	UPROPERTY(Transient)
	TScriptInterface<IEGA_InventoryPort> InventoryPort;

	UPROPERTY(Transient)
	TMap<FName, TScriptInterface<IEGA_InventoryPort>> PerNPCInventoryPorts;

	UPROPERTY(Transient)
	TScriptInterface<IEGA_QuestGuardPort> QuestGuardPort;

	UPROPERTY(Transient)
	TScriptInterface<IEGA_TimeWeatherPort> TimeWeatherPort;

	UPROPERTY(Transient)
	TScriptInterface<IEGA_AppearancePort> AppearancePort;

	UPROPERTY(Transient)
	TScriptInterface<IEGA_SocialGraphPort> SocialGraphPort;

	UPROPERTY(Transient)
	TArray<TScriptInterface<IEGA_MCPToolHandlerPort>> RegisteredToolHandlers;

	TWeakObjectPtr<UEGA_HarnessWorldSubsystem> HarnessSubsystemOverride;
	TOptional<bool> AuthorityOverrideForTesting;
};
