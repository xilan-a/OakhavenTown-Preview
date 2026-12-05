// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "Types/EGA_CoreTypes.h"
#include "EGA_ActionPlanTypes.generated.h"

class AActor;

/**
 * Explicit data-driven inventory commit policy declared on `FEGA_MCPToolSignature` (Refactor 1).
 * Eliminates fragile tool-name string matching (`!ToolName.Contains("Sell")`) across Bridge and StateTree tasks.
 */
UENUM(BlueprintType)
enum class EEGA_InventoryCommitTiming : uint8
{
	/** Never transfers inventory (pure quote, navigation, social, or combat tool). */
	None					UMETA(DisplayName = "None (No Stock Transfer)"),
	/** Transfers item immediately inside `UEGA_MCPBridgeSubsystem::ExecuteToolCallAuthoritative` upon Gate approval. */
	ImmediateOnApproval		UMETA(DisplayName = "Immediate On Gate Approval"),
	/** Defers stock transfer until the `CommitInventoryOrTrade` step executes inside `State_ExecuteActionPlan`. */
	DeferredToActionPlanStep UMETA(DisplayName = "Deferred To Action Plan Step")
};

/**
 * Priority tier inside `UEGA_AgentComponent`'s 3-slot pauseable/resumable Action Plan Queue (Refactor 3).
 */
UENUM(BlueprintType)
enum class EEGA_ActionPlanPriority : uint8
{
	Low_Routine			UMETA(DisplayName = "Low — Routine / Gossip"),
	Normal_TomorrowGoal	UMETA(DisplayName = "Normal — Autonomous Tomorrow Goal (Pauseable)"),
	High_MCP_Command	UMETA(DisplayName = "High — LLM MCP Command (Preempts Queue)")
};

/**
 * Reusable physical primitive step types interpreted sequentially by `FEGA_StateTreeTask_ExecuteActionQueue` (Refactor 1).
 * Adding a new NPC tool (e.g. `Forge_Sword`, `Unlock_Chest`, `Tend_Garden`) only composes these primitives in data!
 */
UENUM(BlueprintType)
enum class EEGA_ActionStepType : uint8
{
	ResolveTarget			UMETA(DisplayName = "Resolve Target"),
	MoveTo					UMETA(DisplayName = "Move To Target"),
	InteractPort			UMETA(DisplayName = "Interact World Port"),
	PlayEmoteOrMontage		UMETA(DisplayName = "Play Emote / Gesture"),
	CommitInventoryOrTrade	UMETA(DisplayName = "Commit Inventory / Trade"),
	PropagateGossipOrAlert	UMETA(DisplayName = "Propagate Gossip / Alert Guard"),
	WaitOrHold				UMETA(DisplayName = "Wait / Hold Duration"),
	EngageCombat			UMETA(DisplayName = "Engage Hostile Combat"),
	CompleteTomorrowGoal	UMETA(DisplayName = "Complete Autonomous Tomorrow Goal"),
	ClaimAndUseSmartObject	UMETA(DisplayName = "Claim & Use UE SmartObject"),
	ReleaseSmartObject		UMETA(DisplayName = "Release Claimed UE SmartObject"),
	SetPosture				UMETA(DisplayName = "Set Embodied Body Posture"),
	SpeakToPeerNPC			UMETA(DisplayName = "Speak / Gossip To Peer NPC"),
	ManipulateItem			UMETA(DisplayName = "Manipulate Physical Item (Pickup/Drop/Equip/Stow/Consume/Give)"),
	ObserveOrWait			UMETA(DisplayName = "Observe / Inspect / Patrol / Eavesdrop"),
	FollowEntity			UMETA(DisplayName = "Follow Moving Entity"),
	ReportToEntity			UMETA(DisplayName = "Approach & Proactively Report To Entity")
};

/**
 * Data-driven semantic target selector for `EEGA_ActionStepType::ResolveTarget` (zero hardcoded Chinese/prop string guesses).
 */
UENUM(BlueprintType)
enum class EEGA_ActionTargetSelector : uint8
{
	None					UMETA(DisplayName = "None"),
	InteractablePortTag		UMETA(DisplayName = "World Interactable Port (by EGA.Interactable.* Tag)"),
	AssignedWorkStation		UMETA(DisplayName = "NPC Assigned Work Station"),
	InterlocutorOrSubject	UMETA(DisplayName = "Active Interlocutor / Subject Actor"),
	NearestGuard			UMETA(DisplayName = "Nearest Guard NPC"),
	ThreatActor				UMETA(DisplayName = "Perceived Threat Actor"),
	FleeAwayFromThreat		UMETA(DisplayName = "Safe NavMesh Point Away From Threat"),
	LocationAnchorTag		UMETA(DisplayName = "World Location Anchor (by EGA.Location.* Tag)"),
	GossipPeerNPC			UMETA(DisplayName = "Nearest Valid Gossip Peer NPC"),
	SmartObjectByIdOrTag	UMETA(DisplayName = "UE SmartObject Affordance (by ObjectId or EGA.Interactable.* Tag)"),
	NamedActorOrLocation	UMETA(DisplayName = "Named Actor, SmartObject, or Location Anchor")
};

/**
 * Single atomic physical step inside a data-driven HTN-lite Action Plan (`FEGA_MCPToolSignature::ActionPlanSteps`).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ActionStep
{
	GENERATED_BODY()

	/** Primitive physical operation executed by `FEGA_StateTreeTask_ExecuteActionQueue`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	EEGA_ActionStepType StepType = EEGA_ActionStepType::WaitOrHold;

	/** Semantic target selector used when `StepType == ResolveTarget` (or fallback target resolution for `InteractPort`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	EEGA_ActionTargetSelector TargetSelector = EEGA_ActionTargetSelector::None;

	/** Target interactable port tag under `EGA.Interactable.*` (e.g. `EGA.Interactable.CellarDoor`, `EGA.Interactable.Anvil`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan", meta = (Categories = "EGA.Interactable"))
	FGameplayTag TargetPortTag;

	/** Target geographic location anchor tag under `EGA.Location.*` when `TargetSelector == LocationAnchorTag`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan", meta = (Categories = "EGA.Location"))
	FGameplayTag TargetLocationTag;

	/** Optional logical port/actor ID filter (e.g. `CellarDoor`, `ForgeAnvil`, `NPC_GuardRoderick`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FName TargetActorId = NAME_None;

	/** Search radius in centimeters for `ResolveTarget`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan", meta = (ClampMin = "100.0"))
	float SearchRadiusCm = 4000.0f;

	/** Acceptance radius in centimeters for `MoveTo`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan", meta = (ClampMin = "10.0"))
	float AcceptableRadiusCm = 120.0f;

	/** Maximum interaction reach in centimeters for `InteractPort` (`0.0f` disables reach check). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan", meta = (ClampMin = "0.0"))
	float MaxInteractDistanceCm = 360.0f;

	/** Retreat distance in centimeters when `TargetSelector == FleeAwayFromThreat`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan", meta = (ClampMin = "100.0"))
	float FleeDistanceCm = 1100.0f;

	/** Whether `MoveTo` accepts partial NavMesh paths. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	bool bAllowPartialPath = true;

	/** Whether `MoveTo` dynamically tracks a moving `ResolvedTargetActor`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	bool bTrackMovingGoal = false;

	/** When true, failure on this step skips gracefully to the next step instead of aborting the plan. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	bool bOptionalStep = false;

	/** Outward emotion applied when `StepType == PlayEmoteOrMontage`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	EEGA_FaceEmotion FaceEmotion = EEGA_FaceEmotion::Neutral;

	/** Subconscious micro-expression leak applied when `StepType == PlayEmoteOrMontage`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	EEGA_MicroLeakEmotion LeakEmotion = EEGA_MicroLeakEmotion::None;

	/** Upper-body gesture intent applied when `StepType == PlayEmoteOrMontage`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	EEGA_GestureIntent Gesture = EEGA_GestureIntent::None;

	/** Hold duration in seconds when `StepType == WaitOrHold`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan", meta = (ClampMin = "0.0"))
	float DurationSeconds = 1.5f;

	/** When true, `PropagateGossipOrAlert` applies `EGA.World.MartialLaw` and hands off threat actor to the guard. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	bool bAlertGuardMartialLaw = true;

	/** When true, marks `EGA.State.Panicked` on the NPC during `PlayEmoteOrMontage` (e.g. flee). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	bool bApplyPanickedStateTag = false;

	/** When true, failure on this step immediately triggers proactive NPC speech after pushing `@Depth 0`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	bool bProactiveSpeakOnFailure = false;

	/** Optional fallback reason code if this step fails without a port-provided reason. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FString FallbackFailureReason;

	/** When true, `MoveTo` temporarily switches the NPC's walk speed to `MovementGait` (`Walk` vs `Run`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	bool bOverrideMovementGait = false;

	/** Desired locomotion gait when `bOverrideMovementGait == true`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	EEGA_MovementGait MovementGait = EEGA_MovementGait::Walk;

	/** Desired physical posture applied by `SetPosture` or fallback `ClaimAndUseSmartObject`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	EEGA_NPCPosture TargetPosture = EEGA_NPCPosture::Standing;

	/** Sub-verb passed into `ClaimAndUseSmartObject` (e.g. `sit`, `sleep`, `open`, `close`, `use`, `work`, `stand_up`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FName RequestedSmartObjectAction = NAME_None;

	/** Spoken topic or line passed into `SpeakToPeerNPC`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FString SpokenMessageOrTopic;

	/** Talk mode for upgraded `TalkToNPC`: `chat`, `invite_follow`, `lead_way`, `request_help`, `confront`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FName TalkMode = TEXT("chat");

	/** Maximum alternating LLM turns for real multi-turn NPC-to-NPC conversation (`2..6`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan", meta = (ClampMin = "1", ClampMax = "6"))
	int32 MaxDialogueTurns = 4;

	/** Sub-verb for `ManipulateItem`: `pickup`, `drop`, `equip`, `stow`, `consume`, `give`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FName ItemActionVerb = NAME_None;

	/** Target item identifier for `ManipulateItem`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FName ItemId = NAME_None;

	/** Mode for `ObserveOrWait`: `inspect`, `patrol`, `wait`, `eavesdrop`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FName ObserveMode = TEXT("wait");

	/** Optional AnimStyle hint tag applied during `MoveTo` or `SetPostureOrEmote`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan", meta = (Categories = "EGA.AnimStyle"))
	FGameplayTag StyleHintTag;

	/** EGA v5: Optional recipe or item argument preserved across `ClaimAndUseSmartObject` (e.g. `bake_bread`, `cook_stew`, `forge_dagger`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FName RecipeOrItemArg = NAME_None;
};

/**
 * Stateful queued Action Plan entry managed inside `UEGA_AgentComponent`'s 3-slot Action Queue (Refactors 1 & 3).
 * Preserves exact `CurrentStepIndex` and resolved target across `Pause` / `Resume` interruptions!
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_QueuedActionPlan
{
	GENERATED_BODY()

	/** Unique runtime identifier distinguishing preempted/replaced plans. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FGuid PlanId;

	/** Queue priority (`High_MCP_Command` preempts & clears lower plans; `Normal_TomorrowGoal` pauses during dialogue). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	EEGA_ActionPlanPriority Priority = EEGA_ActionPlanPriority::High_MCP_Command;

	/** Human-readable tool or goal name (e.g. `Fetch_Ale`, `Forge_Sword`, `Goal_ReportCrime`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FString ActionName;

	/** Originating StateTree event tag under `StateTreeEvent.EGA.*` (if dispatched from MCP). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan", meta = (Categories = "StateTreeEvent.EGA"))
	FGameplayTag SourceEventTag;

	/** Optional originating autonomous goal tag under `EGA.Goal.*`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan", meta = (Categories = "EGA.Goal"))
	FGameplayTag SourceGoalTag;

	/** Non-sliced polymorphic payload copied from Sovereignty Gate approval (for downstream inspection). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FInstancedStruct IntentPayload;

	/** Item, actor, or parameter identifier extracted from the command. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FName ItemOrTargetId = NAME_None;

	/** Sanitized stack quantity (`>= 0`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	int32 Quantity = 0;

	/** Explicit inventory commit policy copied from `FEGA_MCPToolSignature`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	EEGA_InventoryCommitTiming InventoryCommitTiming = EEGA_InventoryCommitTiming::None;

	/** Optional serialized JSON payload passed into `IEGA_WorldInteractablePort::ExecutePortInteraction`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FString ExtraArgsJson;

	/** Ordered sequence of atomic primitive steps executed inside `State_ExecuteActionPlan`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	TArray<FEGA_ActionStep> Steps;

	/** Zero-based index of the currently executing or next-to-resume step. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	int32 CurrentStepIndex = 0;

	/** True when paused (e.g. `Normal_TomorrowGoal` interrupted by player opening dialogue) and waiting to resume. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	bool bPaused = false;

	/** True once `FEGA_StateTreeTask_ExecuteActionQueue` has begun executing this plan. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	bool bStarted = false;

	/** When true, a step failure reports to `@Depth 0` + proactively speaks AND walks back to `AssignedWorkStation` before exiting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	bool bReturnToWorkStationOnFailure = false;

	/** When true, any step failure triggers proactive NPC speech by default. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	bool bProactiveSpeakOnFailure = false;

	/** When true, completing a movement/interaction plan immediately fires a high-urgency `GoalArrivalCheckpoint` ignition so Autonomous ReAct continues the next stage. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	bool bContinueReasoningOnArrival = false;

	/** Optional `FEGA_AgentTask::TaskId` owning this physical plan (updates SubStep progress & triggers invariant replanning on failure). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FString LinkedTaskId;

	/** Optional `FEGA_TaskSubStep::StepId` currently executed by this physical plan. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	FString LinkedSubStepId;

	/** When true, committing this outbound Task plan immediately releases `ActiveDialogue` so StateTree transitions out of conversation without stalling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|ActionPlan")
	bool bYieldActiveDialogueOnEnqueue = false;

	/** Runtime target actor resolved by the most recent `ResolveTarget` step (preserved across pause/resume). */
	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> ResolvedTargetActor;

	/** Runtime NavMesh target location resolved by the most recent `ResolveTarget` step (preserved across pause/resume). */
	UPROPERTY(Transient)
	FVector ResolvedTargetLocation = FVector::ZeroVector;

	/** True once `ResolvedTargetLocation` has been populated. */
	UPROPERTY(Transient)
	bool bHasResolvedTargetLocation = false;

	/** Active async PeerDialogue session GUID preserved across StateTree State #3 preemption so resuming `State_ExecuteActionPlan` advances cleanly without restarting PeerDialogue. */
	UPROPERTY(Transient)
	FGuid ActivePeerDialogueSessionId;

	/** True once the current `SpeakToPeerNPC` step launched `ActivePeerDialogueSessionId`. */
	UPROPERTY(Transient)
	bool bPeerDialogueStepLaunched = false;

	bool HasRemainingSteps() const { return Steps.IsValidIndex(CurrentStepIndex); }
};

/**
 * Shared deterministic factory constructing reusable data-driven HTN-lite Action Plans for standard EGA skills,
 * fallback intent tags, and overnight autonomous tomorrow goals (zero duplicated step lists across modules).
 */
struct EMBODIEDGAMEAGENT_API FEGA_ActionPlanBuilder
{
	static FEGA_ActionStep MakeResolveStep(
		EEGA_ActionTargetSelector Selector,
		FGameplayTag PortTag = FGameplayTag(),
		FGameplayTag LocationTag = FGameplayTag(),
		FName TargetActorId = NAME_None,
		float SearchRadiusCm = 4000.0f,
		float FleeDistanceCm = 1100.0f,
		bool bOptional = false);

	static FEGA_ActionStep MakeMoveToStep(
		float AcceptableRadiusCm = 120.0f,
		bool bAllowPartialPath = true,
		bool bTrackMovingGoal = false,
		bool bOptional = false);

	static FEGA_ActionStep MakeInteractPortStep(
		FGameplayTag PortTag,
		float MaxInteractDistanceCm = 360.0f,
		bool bProactiveSpeakOnFailure = true,
		const FString& FallbackReason = TEXT("Interactable_Blocked"));

	static FEGA_ActionStep MakeEmoteStep(
		EEGA_FaceEmotion Emotion,
		EEGA_MicroLeakEmotion Leak,
		EEGA_GestureIntent Gesture,
		bool bPanickedTag = false);

	static FEGA_ActionStep MakeCommitInventoryStep(bool bProactiveSpeakOnFailure = true);

	static FEGA_ActionStep MakePropagateGossipStep(bool bAlertGuardMartialLaw = true);

	static FEGA_ActionStep MakeWaitStep(float DurationSeconds);

	static FEGA_ActionStep MakeEngageCombatStep();

	static FEGA_ActionStep MakeCompleteTomorrowGoalStep();

	static FEGA_ActionStep MakeClaimAndUseSmartObjectStep(
		FName RequestedAction,
		FGameplayTag PortTag = FGameplayTag(),
		FName TargetObjectId = NAME_None,
		float MaxInteractDistanceCm = 360.0f,
		float DurationSeconds = 4.0f,
		bool bProactiveSpeakOnFailure = true);

	static FEGA_ActionStep MakeReleaseSmartObjectStep();

	static FEGA_ActionStep MakeSetPostureStep(
		EEGA_NPCPosture TargetPosture,
		EEGA_FaceEmotion Emotion = EEGA_FaceEmotion::Neutral,
		EEGA_GestureIntent Gesture = EEGA_GestureIntent::None);

	static FEGA_ActionStep MakeSpeakToPeerNPCStep(
		const FString& TopicOrLine,
		FName TalkMode = TEXT("chat"),
		int32 MaxDialogueTurns = 4);

	static FEGA_ActionStep MakeManipulateItemStep(
		FName ItemActionVerb,
		FName ItemId,
		FName OptionalTargetActorId = NAME_None);

	static FEGA_ActionStep MakeObserveOrWaitStep(
		FName ObserveMode,
		FName OptionalTargetId = NAME_None,
		float DurationSeconds = 3.0f);

	/** Universal embodied `MoveTo`: Resolve named actor/SmartObject/location -> MoveTo with explicit Walk/Run/Sneak gait. */
	static TArray<FEGA_ActionStep> BuildUniversalMoveToSteps(
		FName TargetId,
		FGameplayTag TargetLocationTag,
		EEGA_MovementGait Gait,
		FGameplayTag OptionalStyleHintTag = FGameplayTag());

	/** Universal embodied `UseSmartObject`: supports `sit`, `sleep`, `open`, `close`, `lock`, `unlock`, `use`, `work`, `cook`, `warm_up`, `read`, and `stand_up`. */
	static TArray<FEGA_ActionStep> BuildUniversalSmartObjectSteps(
		FName ObjectId,
		FGameplayTag PortTag,
		FName RequestedAction,
		EEGA_MovementGait Gait,
		float DurationSeconds = 4.0f);

	/** Universal embodied `SetPostureOrEmote`: releases SmartObject if standing up, sets posture + emotion/gesture + duration. */
	static TArray<FEGA_ActionStep> BuildSetPostureSteps(
		EEGA_NPCPosture TargetPosture,
		EEGA_FaceEmotion Emotion = EEGA_FaceEmotion::Neutral,
		EEGA_GestureIntent Gesture = EEGA_GestureIntent::None,
		float HoldDurationSeconds = 0.0f);

	/** Universal embodied `TalkToNPC`: Resolve peer NPC -> MoveTo -> SpeakToPeerNPC (real 2-6 turn LLM conversation + mode). */
	static TArray<FEGA_ActionStep> BuildTalkToNPCSteps(
		FName PeerNPCId,
		const FString& TopicOrLine,
		EEGA_MovementGait Gait = EEGA_MovementGait::Walk,
		FName TalkMode = TEXT("chat"),
		int32 MaxDialogueTurns = 4);

	/** Universal embodied `ManipulateItem`: pickup / drop / equip / stow / consume / give physical items. */
	static TArray<FEGA_ActionStep> BuildManipulateItemSteps(
		FName ItemActionVerb,
		FName ItemId,
		FName OptionalTargetId = NAME_None,
		EEGA_MovementGait Gait = EEGA_MovementGait::Walk);

	/** Universal embodied `ObserveOrWait`: inspect / patrol / wait / eavesdrop producing fresh sensory atoms. */
	static TArray<FEGA_ActionStep> BuildObserveOrWaitSteps(
		FName ObserveMode,
		FName OptionalTargetId = NAME_None,
		float DurationSeconds = 3.0f,
		EEGA_MovementGait Gait = EEGA_MovementGait::Walk);

	/** Contextual hot-mounted `TradeOrTransact` commerce steps. */
	static TArray<FEGA_ActionStep> BuildCommerceSteps(
		FName CommerceAction,
		FName TargetId,
		int32 Quantity);

	/** Contextual hot-mounted `CrisisAction` steps (`flee`, `hide`, `threaten`, `attack`, `restrain`, `alert_guard`). */
	static TArray<FEGA_ActionStep> BuildCrisisActionSteps(
		FName CrisisAction,
		FName TargetId);

	/** Standard `Fetch_Ale` plan: Resolve(Interactable_CellarDoor) -> MoveTo -> InteractPort(Interactable_CellarDoor). */
	static TArray<FEGA_ActionStep> BuildFetchCellarAleSteps();

	/** Standard `ServeDrink` plan: PlayEmote(Joy, WaveHand) -> CommitInventoryOrTrade (deferred). */
	static TArray<FEGA_ActionStep> BuildServeDrinkSteps();

	/** Standard `TradeOffer` / `GiftItem` social handover plan: PlayEmote(Joy, WaveHand). */
	static TArray<FEGA_ActionStep> BuildSocialTradeOrGiftSteps();

	/** Standard `AlertGuard` plan: Resolve(NearestGuard) -> MoveTo -> Emote(PointFinger) -> PropagateGossipOrAlert. */
	static TArray<FEGA_ActionStep> BuildAlertGuardSteps();

	/** Standard `Flee` plan: Resolve(FleeAwayFromThreat) -> MoveTo -> Emote(Fear/Panic) -> Wait(3s). */
	static TArray<FEGA_ActionStep> BuildFleeSteps();

	/** Standard `HostileCombat` plan: EngageCombat -> Wait(2s). */
	static TArray<FEGA_ActionStep> BuildCombatSteps();

	/** Standard `Dismiss` plan: Emote(Contempt/CrossArms) -> Wait(1.5s). */
	static TArray<FEGA_ActionStep> BuildDismissSteps();

	/** Builds a pauseable `Normal_TomorrowGoal` plan for `Goal_ReportCrime`, `Goal_RestockGoods`, `Goal_SeekRevenge`, `Goal_HideEvidence`. */
	static FEGA_QueuedActionPlan BuildTomorrowGoalPlan(FGameplayTag GoalTag);

	/**
	 * Builds a `High_MCP_Command` plan from an approved intent payload:
	 * - Uses data-driven `FEGA_IntentPayloadBase::ActionPlanSteps` directly when populated!
	 * - Otherwise builds a clean deterministic fallback plan from `EventTag` (zero hardcoded prop/Chinese string checks).
	 */
	static FEGA_QueuedActionPlan BuildPlanFromDispatchedIntent(
		FGameplayTag EventTag,
		const FInstancedStruct& Payload);

	/** Returns true when `Steps` contains at least one physical embodied world/locomotion step. */
	static bool DoesPlanContainPhysicalEmbodiedSteps(const TArray<FEGA_ActionStep>& Steps);

	/**
	 * Returns true when clean completion of `Plan` should trigger a proactive in-character follow-up report
	 * (true for all physical embodied `High_MCP_Command` plans like `Fetch_Ale`, `UseSmartObject`, `MoveTo`,
	 * `SetPostureOrEmote`, `TalkToNPC`, `AlertGuard`, and custom bridge plans; false for instant social emotes,
	 * `ReturnToWorkStation`, `Flee`/`HostileCombat`/`Dismiss`, and autonomous background goals).
	 */
	static bool ShouldProactivelySpeakOnCompletion(const FEGA_QueuedActionPlan& Plan);
};
