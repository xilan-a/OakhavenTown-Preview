// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Misc/Guid.h"
#include "Templates/Function.h"
#include "EGA_ToolsetTypes.generated.h"

class AActor;
class UWorld;

/**
 * Explicit side-effect classification for tools registered in `UEGA_ToolsetRegistrySubsystem`
 * (inspired by UE 5.9 ToolsetRegistry without any experimental NoRedist plugin dependency).
 */
UENUM(BlueprintType)
enum class EEGA_ToolAccessMode : uint8
{
	Read		UMETA(DisplayName = "Read (Pure Query, Side-Effect Free)"),
	Write		UMETA(DisplayName = "Write (Authoritative State Mutation)"),
	Execute		UMETA(DisplayName = "Execute (Dispatches Embodied World Action)")
};

/**
 * Which of the two EGA v3/v4 cognitive brains is invoking tools.
 */
UENUM(BlueprintType)
enum class EEGA_BrainMode : uint8
{
	Interactive		UMETA(DisplayName = "Interactive Brain (Unified Player & Peer Dialogue, <=5 ReAct steps)"),
	Autonomous		UMETA(DisplayName = "Autonomous Brain (Lightweight Planning, <=3 ReAct steps, Zero Speech)")
};

/**
 * 3-Tier Orthogonal Toolset classification (EGA v4 Charter Rule #9 — O(1) scaling to 100+ NPCs / 500+ SmartObjects):
 * - Tier1_Universal: 5 universal citizen base toolsets (Player & NPC 100% equal, zero profession privilege).
 * - Tier2_Profession: Profession / authority toolsets hard-pruned at Directory level via PermissionCheckFunc.
 * - Tier3_SmartObjectStation: Dynamic spatial/claim station toolsets mounted ONLY while near or occupying a SmartObject.
 */
UENUM(BlueprintType)
enum class EEGA_ToolsetTier : uint8
{
	Tier1_Universal				UMETA(DisplayName = "Tier 1 — Universal Citizen Base"),
	Tier2_Profession			UMETA(DisplayName = "Tier 2 — Profession / Authority (Directory-Pruned)"),
	Tier3_SmartObjectStation	UMETA(DisplayName = "Tier 3 — Dynamic SmartObject Station (O(1) Hot-Mount)")
};

/**
 * Lossless parameter schema descriptor exposed to the LLM without truncation.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ToolParamSchema
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	FString ParamName;

	/** JSON schema primitive type ("string", "integer", "number", "boolean", "array", "object"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	FString ParamType = TEXT("string");

	/** Full lossless parameter description (NEVER truncated). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	FString Description;

	/** Optional closed set of allowed string literal values. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	TArray<FString> EnumValues;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	bool bRequired = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	FString DefaultValue;
};

/**
 * Lossless tool schema descriptor registered inside a domain Toolset.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ToolSchema
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	FString ToolName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	FName ToolsetName = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	EEGA_ToolAccessMode AccessMode = EEGA_ToolAccessMode::Read;

	/** Full lossless tool description (NEVER truncated to 44 chars). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	FString Description;

	/** Optional explicit precondition or authoritative side-effect hint shown to the model. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	FString PreconditionHint;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	TArray<FEGA_ToolParamSchema> Parameters;

	/** Optional StateTree intent event tag dispatched if this tool triggers embodied execution. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset", meta = (Categories = "StateTreeEvent.EGA"))
	FGameplayTag IntentEventTag;

	/**
	 * EGA v4.1: Optional per-tool knowledge/profession permission tags (e.g. `EGA.Knowledge.TownGuard`).
	 * Empty = universal to all callers permitted into the owning Toolset. Non-empty = physically pruned from
	 * manifests, `describe_toolset`, and `ExecuteToolCall` (`ToolPermissionDenied`) for callers lacking any required tag.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset", meta = (Categories = "EGA.Knowledge"))
	FGameplayTagContainer RequiredKnowledgeTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	bool bAllowedInInteractive = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	bool bAllowedInAutonomous = true;
};

/**
 * Caller-bound immutable execution context passed into every Toolset permission check & invocation.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ToolCallContext
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TWeakObjectPtr<UWorld> World;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	FName CallerNPCId = NAME_None;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> CallerActor;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	FName InterlocutorEntityId = NAME_None;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> InterlocutorActor;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	EEGA_BrainMode BrainMode = EEGA_BrainMode::Interactive;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	FGuid ActiveConversationId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset", meta = (Categories = "EGA.Knowledge"))
	FGameplayTagContainer CallerKnowledgeTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset", meta = (Categories = "EGA"))
	FGameplayTagContainer CallerStateTags;

	/** Raw sanitized player/interlocutor utterance for the current interactive turn (used for deterministic consent/offer checks). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	FString CurrentUtteranceText;

	/** Compact sliding recent dialogue turns (player + NPC) for deterministic multi-turn offer/context verification. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Toolset")
	FString RecentDialogueContext;
};

/**
 * Authoritative C++ tool execution outcome (`TValueOrError`-style truth packet returned to ReAct Step k+1).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ToolExecutionOutcome
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Toolset")
	bool bSuccess = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Toolset")
	FString ErrorCode;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Toolset")
	FString ResultJson = TEXT("{}");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Toolset")
	bool bTriggersEmbodiedAction = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EGA|Toolset", meta = (Categories = "StateTreeEvent.EGA"))
	FGameplayTag ResolvedStateTreeEventTag;

	static FEGA_ToolExecutionOutcome MakeSuccess(
		const FString& InResultJson,
		bool bInTriggersEmbodiedAction = false,
		FGameplayTag InResolvedEventTag = FGameplayTag())
	{
		FEGA_ToolExecutionOutcome Out;
		Out.bSuccess = true;
		Out.ResultJson = InResultJson.IsEmpty() ? TEXT("{\"ok\":true}") : InResultJson;
		Out.bTriggersEmbodiedAction = bInTriggersEmbodiedAction;
		Out.ResolvedStateTreeEventTag = InResolvedEventTag;
		return Out;
	}

	static FEGA_ToolExecutionOutcome MakeError(
		const FString& InErrorCode,
		const FString& InErrorDetail,
		const FString& OptionalExtraJsonFields = FString())
	{
		FEGA_ToolExecutionOutcome Out;
		Out.bSuccess = false;
		Out.ErrorCode = InErrorCode;

		FString EscapedCode = InErrorCode;
		EscapedCode.ReplaceInline(TEXT("\\"), TEXT("\\\\"));
		EscapedCode.ReplaceInline(TEXT("\""), TEXT("\\\""));

		FString EscapedDetail = InErrorDetail;
		EscapedDetail.ReplaceInline(TEXT("\\"), TEXT("\\\\"));
		EscapedDetail.ReplaceInline(TEXT("\""), TEXT("\\\""));
		EscapedDetail.ReplaceInline(TEXT("\r"), TEXT(" "));
		EscapedDetail.ReplaceInline(TEXT("\n"), TEXT(" "));

		if (OptionalExtraJsonFields.TrimStartAndEnd().IsEmpty())
		{
			Out.ResultJson = FString::Printf(
				TEXT("{\"ok\":false,\"error\":\"%s\",\"detail\":\"%s\"}"),
				*EscapedCode,
				*EscapedDetail);
		}
		else
		{
			Out.ResultJson = FString::Printf(
				TEXT("{\"ok\":false,\"error\":\"%s\",\"detail\":\"%s\",%s}"),
				*EscapedCode,
				*EscapedDetail,
				*OptionalExtraJsonFields);
		}
		return Out;
	}
};

/**
 * Additive extension slice attached to an existing registered Toolset (e.g. `CookerBridge` appending Write/Scout/Peer
 * tools into EGA Core's `SocialAndMemory` or `WorldAndStealth` Tier-1 Toolsets without clobbering core Read tools).
 */
struct EMBODIEDGAMEAGENT_API FEGA_ToolsetExtension
{
	FName ExtensionId = NAME_None;
	TArray<FEGA_ToolSchema> Tools;
	TFunction<FEGA_ToolExecutionOutcome(
		const FEGA_ToolCallContext& /*Context*/,
		const FString& /*ToolName*/,
		const FString& /*ArgsJson*/)> ExecuteToolFunc;
};

/**
 * Native C++ Toolset registration packet (PermissionProvider + Executor + lossless tool schemas).
 */
struct EMBODIEDGAMEAGENT_API FEGA_RegisteredToolset
{
	FName ToolsetName = NAME_None;

	/** 3-Tier Orthogonal Toolset tier (Tier 1 Universal / Tier 2 Profession / Tier 3 SmartObject Station). */
	EEGA_ToolsetTier Tier = EEGA_ToolsetTier::Tier1_Universal;

	/** True for transient Tier-3 SmartObject station toolsets dynamically hot-mounted for proximate/occupying callers. */
	bool bIsTransientStationToolset = false;

	/** One-line domain summary displayed in the Level-1 progressive disclosure directory. */
	FString DisplaySummary;

	/** When true, full lossless schemas are always expanded in the base manifest (e.g. CoreDiscovery / SelfAndSocial). */
	bool bAlwaysExpanded = false;

	/** When true, automatically expands full lossless schemas on Step 1 of Interactive Brain turns when permitted. */
	bool bAutoExpandInInteractive = false;

	/** When true, automatically expands full lossless schemas on Step 1 of Autonomous Brain turns when permitted. */
	bool bAutoExpandInAutonomous = false;

	/** Optional dynamic context-sensitive auto-expansion predicate (overrides static bAutoExpandIn* when bound). */
	TFunction<bool(const FEGA_ToolCallContext& /*Context*/)> AutoExpandCheckFunc;

	bool bAllowedInInteractive = true;
	bool bAllowedInAutonomous = true;

	TArray<FEGA_ToolSchema> Tools;

	/** Optional additive extension slices contributed by host bridge modules without overwriting core tools. */
	TArray<FEGA_ToolsetExtension> Extensions;

	/** Optional dynamic permission gate evaluated per caller (returns false to hide & deny execution). */
	TFunction<bool(const FEGA_ToolCallContext& /*Context*/, FString& /*OutDenyReason*/)> PermissionCheckFunc;

	/** Authoritative executor invoked on the server GameThread. */
	TFunction<FEGA_ToolExecutionOutcome(
		const FEGA_ToolCallContext& /*Context*/,
		const FString& /*ToolName*/,
		const FString& /*ArgsJson*/)> ExecuteToolFunc;
};
