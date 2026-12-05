// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/EGA_CoreTypes.h"
#include "EGA_OutputContracts.generated.h"

/**
 * In-memory MCP tool invocation payload emitted inline during System 2 streaming generation (Master TDD v3.0 §5.1 & §5.2).
 * Subject to C++ Engine Sovereignty Gate validation (inventory ownership, trade price floor clamp, quest lock).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_MCPToolCallPayload
{
	GENERATED_BODY()

	/** Registered MCP tool identifier (empty or "none" when no physical tool action is requested). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Output")
	FString ToolName;

	/** Target item, entity, or location identifier argument. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Output")
	FString TargetId;

	/** Stack count or integer quantity parameter (clamped by sovereignty gate). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Output")
	int32 Quantity = 0;

	/** Proposed unit price ratio relative to base cost (e.g. 1.0 = full price; sovereignty gate clamps >= MinTradePriceFloorRatio). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Output")
	float UnitPriceRatio = 1.0f;

	/** Optional serialized JSON object for extended tool-specific arguments. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Output")
	FString PayloadJson;

	/** Returns true when a non-empty, non-"none" MCP tool call was requested. */
	bool HasToolCall() const;
};

/**
 * Single Source of Truth for System 2 Actor front-stage streaming output (Master TDD v3.0 §2.3, §5.3 & §7.2).
 *
 * CRITICAL INVARIANT: Property declaration order is strictly locked (1..6) for UStruct -> JSON Schema / GBNF compilation.
 * Early embodiment fields (Subtext, FaceEmotion, LeakEmotion, Gesture, McpToolCall) MUST precede Speech so MetaHuman
 * facial micro-expressions and Chooser gestures fire within the first ~15 tokens before TTS begins speaking!
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ActorStreamOutput
{
	GENERATED_BODY()

	/** 1) Hidden inner motive / unspoken thought (<= 15 chars, never spoken via TTS). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Output")
	FString Subtext;

	/** 2) Primary outward facial emotion blended onto MetaHuman upper face. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Output")
	EEGA_FaceEmotion FaceEmotion = EEGA_FaceEmotion::Neutral;

	/** 3) 0.35s subconscious micro-expression leak flashed before FaceEmotion when bluffing/lying. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Output")
	EEGA_MicroLeakEmotion LeakEmotion = EEGA_MicroLeakEmotion::None;

	/** 4) Upper-body contextual gesture intent routed into UE5 Chooser Table. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Output")
	EEGA_GestureIntent Gesture = EEGA_GestureIntent::None;

	/** 5) Optional high-level MCP semantic action intent validated by Engine Sovereignty Gate. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Output")
	FEGA_MCPToolCallPayload McpToolCall;

	/** 6) Actual spoken dialogue line (MUST REMAIN THE VERY LAST PROPERTY IN THIS USTRUCT!). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Output")
	FString Speech;

	/**
	 * Optional post-speech flag (`"b_end_conversation": true`) parsed by `FEGA_StreamingFieldParser` and declared in
	 * `EGA_ReActInteractivePlayerStep` JSON Schema when the NPC explicitly chooses to end the conversation (e.g.
	 * outbound Task departure, retreat/flee, dismissal) so dialogue UI releases immediately while keeping the final bubble visible.
	 * Intentionally non-UPROPERTY to preserve the strict 6-field UStruct reflection order (Speech 6th and last).
	 */
	bool bEndConversation = false;

	/**
	 * Optional 1..3 concise quick follow-up reply suggestions (`"suggested_options": [...]`) declared in
	 * `EGA_ReActInteractivePlayerStep` JSON Schema and parsed post-speech for the Shift+1/2/3 non-blocking bar.
	 * Intentionally non-UPROPERTY to preserve the strict 6-field UStruct reflection order (Speech 6th and last).
	 */
	TArray<FString> SuggestedOptions;

	static constexpr int32 MaxSubtextChars = 15;

	/** Validates that Subtext adheres to the <= 15 character budget. */
	bool IsSubtextWithinBudget() const;

	/** Returns true if LeakEmotion indicates inner/outer emotional incongruence. */
	bool HasMicroLeak() const;
};

/**
 * Background hippocampus memory consolidation operations (Master TDD v3.0 §6.4 & §11.2).
 */
UENUM(BlueprintType)
enum class EEGA_MemoryOperation : uint8
{
	Add			UMETA(DisplayName = "Add New Memory Slot"),
	Overwrite	UMETA(DisplayName = "Overwrite / Upgrade Existing Slot"),
	Ignore		UMETA(DisplayName = "Ignore Trivial Chatter"),
	LieDetected	UMETA(DisplayName = "Reject Low-Weight Lie & Penalize Impression")
};

/**
 * Structured output contract for System 2 background memory consolidation & sleep rumination (Master TDD v3.0 §6.1, §6.4 & §9.2).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_MemoryConsolidationOutput
{
	GENERATED_BODY()

	/** Selected database slot operation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	EEGA_MemoryOperation Operation = EEGA_MemoryOperation::Ignore;

	/** Target episodic memory slot index [0..7] when Operation == Overwrite (-1 otherwise). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "-1", ClampMax = "7"))
	int32 TargetSlotIndex = -1;

	/** Merged episodic event narrative (<= 60 chars) written into the new/target episodic slot when Operation is Add or Overwrite. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FString EpisodicSummary60;

	/** Importance score [0..100] assigned to the added or merged episodic event slot (defaults to 65.0). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float EpisodicImportance = 65.0f;

	/** Rewritten <= 80-character qualitative impression of the subject/player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory")
	FString RewrittenImpression80;

	/** Refreshed System 0 reflex Fear score [0..100]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float FearScore = 0.0f;

	/** Refreshed System 0 reflex Respect score [0..100]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float RespectScore = 0.0f;

	/** Refreshed System 0 reflex Disgust score [0..100]. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float DisgustScore = 0.0f;

	/** Optional autonomous goal incubated during overnight sleep rumination (e.g. EGA.Goal.SeekRevenge). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Memory", meta = (Categories = "EGA.Goal"))
	FGameplayTag TomorrowAutonomousGoalTag;

	static constexpr int32 MaxEpisodicSummaryChars = 60;
	static constexpr int32 MaxImpressionChars = 80;

	/** Clamps EpisodicImportance & Fear/Respect/Disgust into [0, 100] and truncates EpisodicSummary60 (<= 60) & RewrittenImpression80 (<= 80) in-place. */
	void SanitizeInPlace();
};

/**
 * Single bystander one-liner reaction entry inside an LOD 1 Director Batch response (Master TDD v3.0 §10.2).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_DirectorBystanderReaction
{
	GENERATED_BODY()

	/** Bystander NPC identifier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Director")
	FString NpcId;

	/** Bystander facial reaction emotion. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Director")
	EEGA_FaceEmotion FaceEmotion = EEGA_FaceEmotion::Neutral;

	/** Bystander upper-body reaction gesture. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Director")
	EEGA_GestureIntent Gesture = EEGA_GestureIntent::None;

	/** Short ambient bystander bark line. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Director")
	FString ShortBark;
};

/**
 * Batched LOD 1 bystander reaction output allowing 2-4 witnesses to react via a single LLM request (Master TDD v3.0 §10.2).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_DirectorBatchOutput
{
	GENERATED_BODY()

	/** Ordered bystander reaction assignments for surrounding LOD 1 witnesses. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Director")
	TArray<FEGA_DirectorBystanderReaction> Reactions;
};

/**
 * Single autonomous action step proposed inside `FEGA_AutonomousPlanOutput` (independent reflection contract;
 * does NOT consume any of the 8 real-time dialogue MCP tool slots).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_AutonomousPlanStepOutput
{
	GENERATED_BODY()

	/** Core primitive tool name (`MoveTo`, `UseSmartObject`, `SetPostureOrEmote`, `TalkToNPC`, `ManipulateItem`, `ObserveOrWait`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	FString PrimitiveTool;

	/** Logical target NPC, SmartObject, item, or location ID. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	FString TargetId;

	/** Sub-verb / mode / topic argument (`sit`, `sleep`, `consume`, `chat`, `inspect`, etc.). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	FString ActionArg;

	/** Desired gait (`walk`, `run`, `sneak`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	FString Gait = TEXT("walk");

	/** Expected duration in seconds (`[0.5..30.0]`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy", meta = (ClampMin = "0.5", ClampMax = "30.0"))
	float ExpectedDuration = 4.0f;
};

/**
 * Independent high-frequency periodic reflection & replanning output contract (Town-Sim / Generative Agents style).
 * Compiles directly into a `FEGA_QueuedActionPlan` without consuming any of the 8 dialogue tool slots.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_AutonomousPlanOutput
{
	GENERATED_BODY()

	/** Concise current motivation explaining why the NPC chose this life plan (<= 80 chars). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	FString CurrentMotivation;

	/** Resulting emotional shift after reflection. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	EEGA_FaceEmotion EmotionalShift = EEGA_FaceEmotion::Neutral;

	/** Ordered 1..3 primitive life steps compiled onto the 3-slot pauseable Action Queue. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	TArray<FEGA_AutonomousPlanStepOutput> PlanSteps;

	/** Conditions that should immediately interrupt or replan this routine (e.g. `PlayerApproaches`, `RainStarts`, `SmartObjectBlocked`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy")
	TArray<FString> InterruptTriggers;

	/** Clamps array lengths & durations safely. */
	void SanitizeInPlace();
};

/**
 * Structured output contract for real multi-turn NPC-to-NPC autonomous conversations (`2..6` turns)
 * with explicit topic convergence (`bEndConversation`) and emergent follow-up intent.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_PeerDialogueTurnOutput
{
	GENERATED_BODY()

	/** Brief hidden inner thought (<= 15 chars, never spoken). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|PeerDialogue")
	FString Subtext;

	/** Outward facial emotion while speaking to peer NPC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|PeerDialogue")
	EEGA_FaceEmotion FaceEmotion = EEGA_FaceEmotion::Neutral;

	/** Upper-body gesture while addressing peer NPC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|PeerDialogue")
	EEGA_GestureIntent Gesture = EEGA_GestureIntent::None;

	/** Explicit convergence flag ending the multi-turn exchange cleanly to prevent greeting loops. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|PeerDialogue")
	bool bEndConversation = false;

	/** Optional emergent follow-up action after chat (`none`, `invite_follow`, `lead_way`, `alert_guard`, `go_tavern`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|PeerDialogue")
	FString FollowUpAction = TEXT("none");

	/** Optional target for `FollowUpAction`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|PeerDialogue")
	FString FollowUpTargetId;

	/** Spoken dialogue line addressed to peer NPC (strictly last for streaming). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|PeerDialogue")
	FString Speech;
};

/**
 * Single tool invocation proposed inside an EGA v3 Multi-Step ReAct intermediate step (`step_type == "tool_calls"`).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ReActToolCallSpec
{
	GENERATED_BODY()

	/** Exact tool name registered in `UEGA_ToolsetRegistrySubsystem`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ReAct")
	FString Tool;

	/** Compact JSON object string carrying tool arguments (e.g. `{"target_entity_id":"Player_Local"}`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ReAct")
	FString ArgsJson = TEXT("{}");
};

/**
 * Unified EGA v3 ReAct step output contract shared across Interactive (`<=5` steps) and Autonomous (`<=3` steps) brains.
 * When `StepType == "tool_calls"`, C++ executes every entry in `Calls` authoritatively and feeds real `tool_results` JSON
 * into Step `k+1`; when `StepType == "final"`, the brain commits final speech (Interactive) or final embodied plan (Autonomous).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ReActStepOutput
{
	GENERATED_BODY()

	/** `"tool_calls"` to invoke C++ tools before speaking/deciding, or `"final"` to conclude this ReAct loop. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ReAct")
	FString StepType = TEXT("final");

	/** Brief hidden reasoning trace for this step (never spoken; recorded to PromptInspector). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ReAct")
	FString Thought;

	/** 1..4 tool calls executed authoritatively when `StepType == "tool_calls"`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ReAct")
	TArray<FEGA_ReActToolCallSpec> Calls;

	/** Populated on `StepType == "final"` for Interactive Brain turns (Player or Peer dialogue). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ReAct")
	FEGA_ActorStreamOutput FinalActorOutput;

	/** Populated on `StepType == "final"` for Autonomous Brain planning turns (zero speech). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ReAct")
	FEGA_AutonomousPlanOutput FinalAutonomousPlan;

	/** Populated on `StepType == "final"` when concluding a multi-turn peer dialogue. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ReAct")
	FEGA_PeerDialogueTurnOutput FinalPeerOutput;

	bool IsToolCallsStep() const
	{
		return StepType.Equals(TEXT("tool_calls"), ESearchCase::IgnoreCase) && !Calls.IsEmpty();
	}
};
