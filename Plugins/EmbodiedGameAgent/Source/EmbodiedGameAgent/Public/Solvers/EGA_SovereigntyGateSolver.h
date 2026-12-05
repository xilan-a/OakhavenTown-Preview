// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Data/EGA_SkillDataAsset.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "EGA_SovereigntyGateSolver.generated.h"

class IEGA_InventoryPort;
class IEGA_QuestGuardPort;
struct FEGA_FeatureConfig;

/**
 * Authoritative C++ Engine Sovereignty Gate verdict for LLM-proposed MCP tool calls (Master TDD v3.0 §0 Rule #7, §5.1 & §5.2).
 */
UENUM(BlueprintType)
enum class EEGA_SovereigntyVerdict : uint8
{
	Approved						UMETA(DisplayName = "Approved"),
	ApprovedPriceClamped			UMETA(DisplayName = "Approved - Trade Price Clamped to Floor"),
	RejectedHallucinatedInventory	UMETA(DisplayName = "Rejected - Hallucinated Missing Inventory"),
	RejectedQuestProtectedItem		UMETA(DisplayName = "Rejected - Main-Quest Protected Item"),
	RejectedInvalidQuantity			UMETA(DisplayName = "Rejected - Invalid or Excessive Quantity"),
	RejectedUnauthorizedTool		UMETA(DisplayName = "Rejected - Unmounted or Unauthorized Tool"),
	BypassedRouterOrEngineDisabled	UMETA(DisplayName = "Bypassed - Engine or MCP Router Disabled"),
	RejectedNoAuthority				UMETA(DisplayName = "Rejected - Non-Authoritative Client (NM_Client)")
};

/**
 * Polymorphic base struct carried inside `FInstancedStruct` / `FStateTreeEvent` from `UEGA_MCPBridgeSubsystem`
 * down into `UStateTreeComponent` tasks (Master TDD v3.0 §5.2 & §7.1).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_IntentPayloadBase
{
	GENERATED_BODY()

	/** Authoritative NPC identifier executing the physical intent. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	FName NPCId = NAME_None;

	/** Target player or interlocutor subject key associated with the intent. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	FName TargetSubjectKey = NAME_None;

	/** Validated canonical MCP tool name from the NPC's active whitelist. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	FString ToolName;

	/** Symbolic target item, entity, or destination identifier (`NAME_None` if omitted). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	FName ItemOrTargetId = NAME_None;

	/** C++ sanitized stack quantity (`>= 0`, capped by `MaxSingleGiftQuantity` for gifts). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	int32 Quantity = 0;

	/** Final unit price after C++ `MinTradePriceFloorRatio` floor clamping (`0.0f` for pure gifts/non-trade actions). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	float FinalUnitPrice = 0.0f;

	/** Optional serialized JSON payload carrying extended tool-specific arguments. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	FString ExtraPayloadJson;

	/** Explicit resolved inventory commit timing carried from `FEGA_MCPToolSignature` (Refactor 1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	EEGA_InventoryCommitTiming InventoryCommitTiming = EEGA_InventoryCommitTiming::None;

	/** Data-driven HTN-lite atomic step plan copied from `FEGA_MCPToolSignature::ActionPlanSteps` (Refactor 1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	TArray<FEGA_ActionStep> ActionPlanSteps;

	/** Carried from `FEGA_MCPToolSignature::bReturnToWorkStationOnFailure`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	bool bReturnToWorkStationOnFailure = false;

	/** Carried from `FEGA_MCPToolSignature::bProactiveSpeakOnFailure`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	bool bProactiveSpeakOnFailure = false;
};

/**
 * Derived `FInstancedStruct` payload for authoritative item gifts, bartering, shop opening, and price haggling (Master TDD v3.0 §5.2 & §7.1).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_TradeOrGiftIntentPayload : public FEGA_IntentPayloadBase
{
	GENERATED_BODY()

	/** True when the NPC is gifting/handing over an owned item at zero coin charge rather than trading/haggling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	bool bIsGift = false;

	/** True when C++ clamped an LLM-proposed sub-floor discount up to `BaseUnitCost * MinTradePriceFloorRatio`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	bool bWasPriceClamped = false;

	/** Authoritative item base unit cost queried via `IEGA_InventoryPort::QueryItemBaseCost`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	float BaseUnitCost = 0.0f;
};

/**
 * Derived `FInstancedStruct` payload for locomotion, guiding, combat alert, fleeing, and SmartObject station actions (Master TDD v3.0 §5.1 & §7.1).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_NavigationOrActionIntentPayload : public FEGA_IntentPayloadBase
{
	GENERATED_BODY()

	/** Symbolic destination location or semantic action tag under `EGA.*` (resolved solely from registered native tags). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty", meta = (Categories = "EGA"))
	FGameplayTag DestinationOrActionTag;
};

/**
 * Constructs a type-safe `TInstancedStruct<FEGA_IntentPayloadBase>` explicitly parameterized on `TDerived`
 * so derived intent payloads are never sliced down to `FEGA_IntentPayloadBase` (`AGENTS.md` Pitfall #6).
 */
template <typename TDerived>
inline TInstancedStruct<FEGA_IntentPayloadBase> MakeIntentPayloadTyped(const TDerived& Payload)
{
	static_assert(TIsDerivedFrom<TDerived, FEGA_IntentPayloadBase>::IsDerived, "TDerived must derive from FEGA_IntentPayloadBase.");
	return TInstancedStruct<FEGA_IntentPayloadBase>::Make<TDerived>(Payload);
}

/**
 * Constructs an `FInstancedStruct` via `TInstancedStruct<FEGA_IntentPayloadBase>::Make<TDerived>(Payload)`
 * guaranteeing `GetPtr<TDerived>()` remains valid without base-struct slicing (`AGENTS.md` Pitfall #6).
 */
template <typename TDerived>
inline FInstancedStruct MakeIntentPayloadInstanced(const TDerived& Payload)
{
	const TInstancedStruct<FEGA_IntentPayloadBase> TypedPayload = MakeIntentPayloadTyped<TDerived>(Payload);
	return FInstancedStruct(static_cast<const FInstancedStruct&>(TypedPayload));
}

/**
 * Complete C++ Sovereignty Gate arbitration output returned by `FEGA_SovereigntyGateSolver::ArbitrateToolCall`.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_SovereigntyArbitrationResult
{
	GENERATED_BODY()

	/** Final sovereignty verdict after Zero-Fake-Switch and 4-stage C++ gate inspection. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	EEGA_SovereigntyVerdict Verdict = EEGA_SovereigntyVerdict::BypassedRouterOrEngineDisabled;

	/** True ONLY when Verdict is `Approved` or `ApprovedPriceClamped`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	bool bPermittedToExecute = false;

	/** Sanitized stack quantity (`>= 0`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	int32 SanitizedQuantity = 0;

	/** Authoritative unit price after `MinTradePriceFloorRatio` floor enforcement. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	float ClampedUnitPrice = 0.0f;

	/** Downstream StateTree event tag under `StateTreeEvent.EGA.*` resolved from the approved tool signature. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty", meta = (Categories = "StateTreeEvent.EGA"))
	FGameplayTag ResolvedStateTreeEventTag;

	/** Polymorphic intent payload (`FEGA_TradeOrGiftIntentPayload` or `FEGA_NavigationOrActionIntentPayload`) built without slicing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty", meta = (BaseStruct = "/Script/EmbodiedGameAgent.EGA_IntentPayloadBase"))
	FInstancedStruct IntentPayload;

	/** Formatted `[SovereigntyRejected: <Tool>, Reason: <Code>]` directive queued into `@Depth 0` when rejected. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sovereignty")
	FString DepthZeroRejectionFeedback;

	/** Returns true when the tool call was actively rejected by a sovereignty, whitelist, or authority gate. */
	bool IsRejected() const;
};

/**
 * Stateless, deterministic C++ Triple Sovereignty Gate Solver (Master TDD v3.0 §0 Rule #7, §5.1, §5.2 & §8.1).
 *
 * Enforces:
 *  - Zero-Fake-Switch (`bEnableEmergentAgentEngine`, `bEnableInMemoryMCPRouter`, `bEnableSovereigntyGate`, `bEnforceQuestItemProtection`)
 *  - Gate 1: Mounted Active Tool Whitelist (`<= MaxActiveMCPTools`, hard-capped at 8)
 *  - Gate 2: Main-Quest Protected Item Lock (`IEGA_QuestGuardPort::IsQuestProtectedItem`)
 *  - Gate 3: Anti-Hallucination Real NPC Inventory Existence & `MaxSingleGiftQuantity` Cap (`IEGA_InventoryPort`)
 *  - Gate 4: Anti-Exploit Trade Price Floor Clamp (`MinTradePriceFloorRatio`, default `0.80f`)
 */
struct EMBODIEDGAMEAGENT_API FEGA_SovereigntyGateSolver
{
	/** Hard architectural upper limit on active MCP tools exposed or accepted per NPC turn (Master TDD v3.0 §5.1). */
	static constexpr int32 HardMaxActiveMCPTools = 8;

	/** Arbitrates an LLM-proposed MCP tool call using `UEGA_DeveloperSettings::GetActiveConfig()`. */
	static FEGA_SovereigntyArbitrationResult ArbitrateToolCall(
		FName NPCId,
		FName TargetSubjectKey,
		const FEGA_MCPToolCallPayload& Payload,
		TConstArrayView<FEGA_MCPToolSignature> ActiveToolSignatures,
		const IEGA_InventoryPort* InventoryPort = nullptr,
		const IEGA_QuestGuardPort* QuestGuardPort = nullptr);

	/** Arbitrates an LLM-proposed MCP tool call against an explicit `FEGA_FeatureConfig`. */
	static FEGA_SovereigntyArbitrationResult ArbitrateToolCall(
		FName NPCId,
		FName TargetSubjectKey,
		const FEGA_MCPToolCallPayload& Payload,
		TConstArrayView<FEGA_MCPToolSignature> ActiveToolSignatures,
		const IEGA_InventoryPort* InventoryPort,
		const IEGA_QuestGuardPort* QuestGuardPort,
		const FEGA_FeatureConfig& Config);

	/** Maps standard built-in semantic verb names (`GiftItem`, `OpenTrade`, `LeadWay`, `AlertGuard`, etc.) onto registered `EGA_Tags::StateTreeEvent_*` tags. */
	static FGameplayTag ResolveBuiltInIntentEventTag(const FString& ToolName);

	/** Builds a canonical gift/serve item `FEGA_MCPToolSignature` (`StateTreeEvent.EGA.Intent.GiftItem`, `bRequiresInventoryOwnershipCheck = true`). */
	static FEGA_MCPToolSignature MakeGiftToolSignature(
		const FString& InToolName = TEXT("GiftItem"),
		const FString& InDescription = TEXT("Gift or serve an owned inventory item to the interlocutor."));

	/** Builds a canonical trade/haggle `FEGA_MCPToolSignature` (`StateTreeEvent.EGA.Intent.Trade`, `bRequiresPriceFloorClamp = true`). */
	static FEGA_MCPToolSignature MakeTradeToolSignature(
		const FString& InToolName = TEXT("OpenTrade"),
		bool bRequireInventoryStockCheck = false,
		const FString& InDescription = TEXT("Quote a clamped unit price or initiate item trade with the interlocutor."));

	/**
	 * Validates an LLM/dialogue-proposed cross-day commitment against deterministic C++ sovereignty rules:
	 * distinct non-empty Promisor/Promisee, Quantity in [1..99], AgreedPrice >= 0, DueHour in [0..24],
	 * DueDay in [CurrentDay..CurrentDay+14] (with DueHour > CurrentHour when DueDay == CurrentDay),
	 * and `Knowledge_MasterCraftsman` + non-empty `ItemId` for `CraftOrder`.
	 * Generates a deterministic unique `CommitmentId`, sets `Status = Active` and `CreatedDay = CurrentDay`.
	 */
	static bool ValidateCommitmentProposal(
		const FEGA_CommitmentProposal& Proposal,
		int32 CurrentDay,
		float CurrentHour,
		const FGameplayTagContainer& PromisorKnowledgeTags,
		FEGA_CommitmentRow& OutValidatedRow,
		FString& OutRejectionReason);
};
