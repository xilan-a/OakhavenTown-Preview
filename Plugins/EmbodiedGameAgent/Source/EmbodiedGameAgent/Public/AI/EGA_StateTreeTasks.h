// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "StateTreeConditionBase.h"
#include "StateTreeConsiderationBase.h"
#include "StateTreeEvaluatorBase.h"
#include "StateTreeTaskBase.h"
#include "EGA_StateTreeTasks.generated.h"

class AActor;

/** Brain numeric metric selector for `FEGA_StateTreeCondition_CheckBrainFloat`. */
UENUM(BlueprintType)
enum class EEGA_BrainFloatMetric : uint8
{
	FearScore UMETA(DisplayName = "Fear Score"),
	RespectScore UMETA(DisplayName = "Respect Score"),
	DisgustScore UMETA(DisplayName = "Disgust Score"),
	ParameterValue UMETA(DisplayName = "Parameter / Bound Left Value")
};

/** Float comparison operator for `FEGA_StateTreeCondition_CheckBrainFloat`. */
UENUM(BlueprintType)
enum class EEGA_FloatCompareOperator : uint8
{
	Greater UMETA(DisplayName = ">"),
	GreaterOrEqual UMETA(DisplayName = ">="),
	Less UMETA(DisplayName = "<"),
	LessOrEqual UMETA(DisplayName = "<=")
};

/** Utility axis selector for UE 5.9 native `FEGA_StateTreeConsideration_DailyLifeUtility` (Refactor 4). */
UENUM(BlueprintType)
enum class EEGA_DailyUtilityAxis : uint8
{
	AutonomousTomorrowGoal UMETA(DisplayName = "Autonomous Tomorrow Goal Urge"),
	WorkAtAssignedStation UMETA(DisplayName = "Work At Assigned Station (Day/Evening Shift)"),
	SocialGossipWalk UMETA(DisplayName = "Offline Social Gossip Walk Urge"),
	RestOrIdleWatch UMETA(DisplayName = "Rest / Idle Watch (Late Night Priority & Baseline)")
};

/** Execution mode selector for `FEGA_StateTreeTask_ExecuteSocialOrCombatAction` (Thin-Spine panic & quarantine stances). */
UENUM(BlueprintType)
enum class EEGA_SocialOrCombatActionMode : uint8
{
	FleeFromThreat UMETA(DisplayName = "Flee From Threat"),
	IgnorePlayerColdShoulder UMETA(DisplayName = "Ignore Player (Cold Shoulder)")
};

// ================================================================================================
// 1. Evaluators (Step 2 Brain Bridge)
// ================================================================================================

/**
 * Instance data for `FEGA_StateTreeEvaluator_AgentBrainBridge`.
 * Uses `Actor` (`Category = "Context"`) so `UStateTreeAIComponentSchema` binds Pawn cleanly (Levenshtein 1.0).
 */
USTRUCT()
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeEvaluator_AgentBrainBridgeInstanceData
{
	GENERATED_BODY()

	/** Controlled NPC Pawn carrying `UEGA_AgentComponent`. */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** Optional explicit SubjectKey fallback when no live interlocutor is active. */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	FName DefaultSubjectKey = NAME_None;

	/** True while the NPC has an active player dialogue session open. */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsInActiveDialogue = false;

	/** Active player / interlocutor actor driving dialogue attention. */
	UPROPERTY(EditAnywhere, Category = "Output")
	TObjectPtr<AActor> DialogueInterlocutorActor = nullptr;

	/** True when the current subject is quarantined / cold-shouldered (`RepeatIgnore3` / SQLite ignore). */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsSubjectIgnored = false;

	/** True when AI perception / sensory system currently sees a hostile threat actor. */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bHasVisibleThreat = false;

	/** Current cached Fear score [0..100] toward the active/default subject. */
	UPROPERTY(EditAnywhere, Category = "Output")
	float FearScore = 0.0f;

	/** Current cached Respect score [0..100] toward the active/default subject. */
	UPROPERTY(EditAnywhere, Category = "Output")
	float RespectScore = 0.0f;

	/** Current cached Disgust score [0..100] toward the active/default subject. */
	UPROPERTY(EditAnywhere, Category = "Output")
	float DisgustScore = 0.0f;

	/** Persistent autonomous tomorrow goal (`EGA.Goal.*`) produced by overnight sleep rumination. */
	UPROPERTY(EditAnywhere, Category = "Output", meta = (Categories = "EGA.Goal"))
	FGameplayTag AutonomousGoalTag;

	/** Active hostile threat actor perceived in the world. */
	UPROPERTY(EditAnywhere, Category = "Output")
	TObjectPtr<AActor> ThreatActor = nullptr;

	/** Best current subject target actor (interlocutor -> dispatched target -> threat). */
	UPROPERTY(EditAnywhere, Category = "Output")
	TObjectPtr<AActor> SubjectTargetActor = nullptr;

	/** Assigned SmartObject workstation actor (if configured). */
	UPROPERTY(EditAnywhere, Category = "Output")
	TObjectPtr<AActor> AssignedWorkStationActor = nullptr;

	/** Last cached physical failure action name (e.g. `Fetch_Ale`). */
	UPROPERTY(EditAnywhere, Category = "Output")
	FString LastFailureActionName;

	/** Last cached physical failure reason (e.g. `Cellar_Door_Locked`). */
	UPROPERTY(EditAnywhere, Category = "Output")
	FString LastFailureReason;

	/** True when `UEGA_AgentComponent`'s 3-slot Action Queue has an unpaused executable plan ready. */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bHasExecutableActionPlan = false;

	/** True when the front Action Plan is a `High_MCP_Command` that dialogue should NOT preempt. */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bHasRunningHighPriorityActionPlan = false;

	/** True when this NPC has a valid assigned SmartObject workstation. */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bHasAssignedWorkStation = false;

	/** True when this NPC is actively engaged in L2/L3 combat (gates PanicFlee off active fighters!). */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsInCombat = false;

	/** True when this NPC holds `EGA.Knowledge.TownGuard` authority (Town Guards confront instead of PanicFlee!). */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsTownGuard = false;

	/** True when this NPC is KnockedOut or PermanentlyDead (suppresses work/social/panic loops!). */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsIncapacitated = false;

	/** True during late-night rest hours (`>= 23:00` or `< 06:00`) from `IEGA_TimeWeatherPort`. */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsLateNightRestHours = false;

	/** Current world hour-of-day `[0..24)` sampled zero-copy from `IEGA_TimeWeatherPort`. */
	UPROPERTY(EditAnywhere, Category = "Output")
	float CurrentHourOfDay = 12.0f;

	// --- EGA v4 6-State Pure Physical StateTree Evaluator Flags ---

	/** Combined State #3 entry flag: `(bIsInPlayerDialogue || bIsInPeerDialogue) && !bShouldYieldDialogueForTask`. */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsInActiveConversation = false;

	/** True while in an active Player conversation (`bIsInActiveDialogue && !bShouldYieldDialogueForTask`). */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsInPlayerDialogue = false;

	/** True while participating in an active NPC-to-NPC `PeerDialogue` session (prevents chair-yanking mid-chat!). */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsInPeerDialogue = false;

	/** True when an outbound `FEGA_AgentTask` or `b_end_conversation=true` requested immediate dialogue release. */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bShouldYieldDialogueForTask = false;

	/** True while an async ReAct turn or immediate arrival checkpoint wake is in-flight (bounded by 25s watchdog). */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsAwaitingDeliberation = false;

	/** Clean EGA v4 alias matching `bHasExecutableActionPlan` for `State_ExecuteActionPlan` selection. */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bHasPendingActionPlan = false;

	/** True when this agent has at least one open `FEGA_AgentTask` (suppresses `DailyLivingUtility` idle clobbering!). */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bHasOpenAgentTask = false;
};

/**
 * StateTree evaluator polling `UEGA_AgentComponent` and throttled/cached SQLite attitudes onto `Output` pins
 * with zero per-frame LLM or SQLite disk query thrashing.
 */
USTRUCT(meta = (DisplayName = "EGA Agent Brain Bridge Evaluator", Category = "EmbodiedAgent"))
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeEvaluator_AgentBrainBridge : public FStateTreeEvaluatorCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEGA_StateTreeEvaluator_AgentBrainBridgeInstanceData;

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual void TreeStart(FStateTreeExecutionContext& Context) const override;
	virtual void Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;

	/** Direct programmatic helper populating `InOutData` for `TargetActor`. */
	static bool EvaluateForActor(
		const AActor* TargetActor,
		FName DefaultSubjectKey,
		FEGA_StateTreeEvaluator_AgentBrainBridgeInstanceData& InOutData,
		bool bUseThrottledCache = false);
};

// ================================================================================================
// 2. Conditions
// ================================================================================================

/** Instance data for `FEGA_StateTreeCondition_CheckBrainFloat`. */
USTRUCT()
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeCondition_CheckBrainFloatInstanceData
{
	GENERATED_BODY()

	/** Controlled NPC Pawn carrying `UEGA_AgentComponent`. */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** Which attitude score (`FearScore`, `RespectScore`, `DisgustScore`) or `ParameterValue` to test. */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	EEGA_BrainFloatMetric Metric = EEGA_BrainFloatMetric::FearScore;

	/** Optional bound/explicit left operand used when `Metric == ParameterValue`. */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	float LeftValue = 0.0f;

	/** Comparison operator against `Threshold`. */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	EEGA_FloatCompareOperator Operator = EEGA_FloatCompareOperator::GreaterOrEqual;

	/** Threshold to compare against in [0..100] (e.g. `70.0f` - `85.0f` for panic/flee). */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	float Threshold = 70.0f;

	/** Optional explicit SubjectKey (defaults to visible threat / active interlocutor / active embodiment subject). */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	FName SubjectKey = NAME_None;

	/** Inverts the final boolean result when true. */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bInvert = false;
};

/** Evaluates normalized NPC attitude floats (`FearScore`, `RespectScore`, `DisgustScore`) cleanly in C++. */
USTRUCT(meta = (DisplayName = "EGA Check Brain Float", Category = "EmbodiedAgent"))
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeCondition_CheckBrainFloat : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEGA_StateTreeCondition_CheckBrainFloatInstanceData;

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	static bool EvaluateForActor(
		const AActor* TargetActor,
		EEGA_BrainFloatMetric Metric,
		float LeftValue,
		EEGA_FloatCompareOperator Operator,
		float Threshold,
		FName SubjectKey = NAME_None,
		bool bInvert = false);
};

/** Instance data for `FEGA_StateTreeCondition_HasAutonomousGoal`. */
USTRUCT()
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeCondition_HasAutonomousGoalInstanceData
{
	GENERATED_BODY()

	/** Controlled NPC Pawn carrying `UEGA_AgentComponent`. */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** Expected autonomous goal tag under `EGA.Goal.*` (matches any non-Idle goal when unset). */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (Categories = "EGA.Goal"))
	FGameplayTag ExpectedGoalTag;

	/** Optional bound/override goal tag (queries `UEGA_AgentComponent::QueryAutonomousGoalTag()` when unset). */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (Categories = "EGA.Goal"))
	FGameplayTag BoundGoalTag;

	/** Inverts the match when true. */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bInvert = false;
};

/** Evaluates whether the NPC's persistent `TomorrowAutonomousGoalTag` matches `ExpectedGoalTag`. */
USTRUCT(meta = (DisplayName = "EGA Has Autonomous Goal", Category = "EmbodiedAgent"))
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeCondition_HasAutonomousGoal : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEGA_StateTreeCondition_HasAutonomousGoalInstanceData;

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	static bool EvaluateForActor(
		const AActor* TargetActor,
		FGameplayTag ExpectedGoalTag,
		FGameplayTag BoundGoalTag = FGameplayTag(),
		bool bInvert = false);
};

// ================================================================================================
// 3. Tasks (Thin-Spine Local Target Resolution, SmartObject Workstation, Panic/Quarantine Stance, UE5.9 Utility Gaps)
// ================================================================================================

/** Instance data for `FEGA_StateTreeTask_ResolveIntentTarget` (Thin-Spine `Flee` & `WorkStation` modes). */
USTRUCT()
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_ResolveIntentTargetInstanceData
{
	GENERATED_BODY()

	/** Controlled NPC Pawn carrying `UEGA_AgentComponent`. */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** Thin-Spine semantic lookup key (`"Flee"` or `"WorkStation"`). */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	FName TargetLookupKey = NAME_None;

	/** Search radius in centimeters (retained for parameter parity). */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "100.0"))
	float SearchRadiusCm = 4000.0f;

	/** Desired flee displacement radius in centimeters when resolving safe retreat destinations. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "100.0"))
	float FleeDistanceCm = 1100.0f;

	/** Resolved world actor (assigned workstation when resolving `WorkStation`, null for `Flee`). */
	UPROPERTY(EditAnywhere, Category = "Output")
	TObjectPtr<AActor> ResolvedTargetActor = nullptr;

	/** NavMesh-projected world destination suitable for `FStateTreeMoveToTask::Destination`. */
	UPROPERTY(EditAnywhere, Category = "Output")
	FVector ResolvedTargetLocation = FVector::ZeroVector;

	/** True when a valid target actor or world location was resolved. */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bFoundTarget = false;
};

/**
 * Lightweight Thin-Spine target resolver supporting `Flee` retreat vectors and `WorkStation` work transforms
 * for `ST_EGA_NPCMaster::Panic_ResolveAndMove` and `Work_MoveToStation`.
 */
USTRUCT(meta = (DisplayName = "EGA Resolve Spine Target (Flee / WorkStation)", Category = "EmbodiedAgent"))
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_ResolveIntentTarget : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEGA_StateTreeTask_ResolveIntentTargetInstanceData;

	FEGA_StateTreeTask_ResolveIntentTarget();

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

	/** Direct programmatic target resolver testable outside a running `UStateTreeComponent`. */
	static EStateTreeRunStatus ResolveForActor(
		AActor* PawnActor,
		FEGA_StateTreeTask_ResolveIntentTargetInstanceData& InOutData);
};

/** Instance data for `FEGA_StateTreeTask_WorkSmartObjectStation`. */
USTRUCT()
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_WorkSmartObjectStationInstanceData
{
	GENERATED_BODY()

	/** Controlled NPC Pawn operating the workstation. */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** Target station actor implementing `IEGA_SmartObjectStationPort` (falls back to `AssignedWorkStationActor` or nearest free station). */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	TObjectPtr<AActor> StationActor = nullptr;

	/** Optional preferred station anchor id / tag filter when auto-discovering stations. */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	FName PreferredStationId = NAME_None;

	/** Maximum distance in centimeters from station work transform allowed to begin work posture (`0.0f` disables check). */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float MaxOccupyDistanceCm = 350.0f;

	/** Duration in seconds to stay working (`<= 0.0f` works indefinitely until interrupted by StateTree transition). */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	float WorkDurationSeconds = 4.0f;

	/** When true, occupies station cleanly and returns `Succeeded` on `EnterState` instead of staying `Running`. */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bCompleteImmediately = false;

	/** Station actor actually occupied by this task (auto-vacated on `ExitState`). */
	UPROPERTY(EditAnywhere, Category = "Output")
	TObjectPtr<AActor> OccupiedStationActor = nullptr;

	/** True while this NPC holds an active occupation claim on `OccupiedStationActor`. */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bIsOccupyingStation = false;

	float ElapsedWorkSeconds = 0.0f;
};

/**
 * Claims and works at a physical `IEGA_SmartObjectStationPort`, facing its work transform and
 * guaranteeing clean `EndWorkPostureAtStation` release on completion or transition exit (`ExitState`).
 */
USTRUCT(meta = (DisplayName = "EGA Work SmartObject Station", Category = "EmbodiedAgent"))
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_WorkSmartObjectStation : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEGA_StateTreeTask_WorkSmartObjectStationInstanceData;

	FEGA_StateTreeTask_WorkSmartObjectStation();

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

	/** Resolves & occupies a station synchronously for programmatic tests. */
	static bool EnterStationForActor(
		AActor* PawnActor,
		FEGA_StateTreeTask_WorkSmartObjectStationInstanceData& InOutData);

	/** Vacates `InOutData.OccupiedStationActor` synchronously. */
	static void ExitStationForActor(
		AActor* PawnActor,
		FEGA_StateTreeTask_WorkSmartObjectStationInstanceData& InOutData);
};

/** Instance data for `FEGA_StateTreeTask_ExecuteSocialOrCombatAction` (Thin-Spine panic & quarantine stances). */
USTRUCT()
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_ExecuteSocialOrCombatActionInstanceData
{
	GENERATED_BODY()

	/** Controlled NPC Pawn carrying `UEGA_AgentComponent`. */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** Stance mode (`FleeFromThreat` or `IgnorePlayerColdShoulder`). */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	EEGA_SocialOrCombatActionMode ActionMode = EEGA_SocialOrCombatActionMode::FleeFromThreat;

	/** Optional explicit target actor (interlocutor or threat). */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	TObjectPtr<AActor> TargetActor = nullptr;

	/** Human-readable action summary produced during execution. */
	UPROPERTY(EditAnywhere, Category = "Output")
	FString ExecutedActionSummary;

	/** True when the embodied stance applied cleanly. */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bActionSucceeded = false;
};

/**
 * Applies Thin-Spine embodied panic (`FleeFromThreat`) or quarantine cold-shoulder (`IgnorePlayerColdShoulder`)
 * stances on the authoritative server and clears sticky `State_Panicked` cleanly when panic ends calmly.
 */
USTRUCT(meta = (DisplayName = "EGA Apply Panic Or Quarantine Stance", Category = "EmbodiedAgent"))
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_ExecuteSocialOrCombatAction : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEGA_StateTreeTask_ExecuteSocialOrCombatActionInstanceData;

	FEGA_StateTreeTask_ExecuteSocialOrCombatAction();

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

	/** Direct programmatic executor for headless tests and StateTree verification. */
	static EStateTreeRunStatus ExecuteForActor(
		AActor* PawnActor,
		FEGA_StateTreeTask_ExecuteSocialOrCombatActionInstanceData& InOutData);
};

/** Instance data for `FEGA_StateTreeTask_SetFocusAndStop`. */
USTRUCT()
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_SetFocusAndStopInstanceData
{
	GENERATED_BODY()

	/** Controlled NPC Pawn (`AController::StopMovement` / `SetFocus` resolved from Pawn->Controller). */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** Explicit target actor to look at / track with AI Focus. */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	TObjectPtr<AActor> FocusTargetActor = nullptr;

	/** When `FocusTargetActor` is null, resolves `UEGA_AgentComponent::GetCurrentSubjectTargetActor()`. */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bAutoResolveFocusTarget = true;

	/** Immediately halts active AI pathfinding movement on `EnterState`. */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bStopMovement = true;

	/** Clears Gameplay AI focus cleanly when leaving this state (`ExitState`). */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bClearFocusOnExit = true;

	/** When true, returns `Succeeded` immediately in `EnterState`; when false, holds stance (`Running`). */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	bool bFinishImmediately = false;
};

/**
 * Stops active AI movement and focuses `AAIController` onto the dialogue interlocutor or threat target.
 * Bridges the UE 5.9 `GameplayStateTreeModule` gap (which ships neither `SetFocus` nor `StopMovement` tasks).
 */
USTRUCT(meta = (DisplayName = "EGA Set Focus And Stop Movement", Category = "EmbodiedAgent"))
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_SetFocusAndStop : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEGA_StateTreeTask_SetFocusAndStopInstanceData;

	FEGA_StateTreeTask_SetFocusAndStop();

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/** Instance data for `FEGA_StateTreeTask_WaitDuration`. */
USTRUCT()
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_WaitDurationInstanceData
{
	GENERATED_BODY()

	/** Base wait duration in seconds (`<= 0.0f` finishes immediately). */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float DurationSeconds = 2.0f;

	/** Optional uniform +/- random jitter around `DurationSeconds`. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float RandomDeviationSeconds = 0.0f;

	float RemainingSeconds = 0.0f;
};

/**
 * Public timed-wait StateTree task replacing UE 5.9's internal/private `FStateTreeDelayTask`.
 */
USTRUCT(meta = (DisplayName = "EGA Wait Duration", Category = "EmbodiedAgent"))
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_WaitDuration : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEGA_StateTreeTask_WaitDurationInstanceData;

	FEGA_StateTreeTask_WaitDuration();

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
};

// ================================================================================================
// 4. Thin-Spine HTN-lite Action Queue Tasks & Native UE 5.9 Utility Considerations (Refactors 1, 3, 4)
// ================================================================================================

/** Instance data for `FEGA_StateTreeTask_ExecuteActionQueue`. */
USTRUCT()
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_ExecuteActionQueueInstanceData
{
	GENERATED_BODY()

	/** Controlled NPC Pawn carrying `UEGA_AgentComponent`. */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** Name of the most recently completed Action Plan. */
	UPROPERTY(EditAnywhere, Category = "Output")
	FString LastCompletedActionName;

	/** Machine-readable failure reason if the active Action Plan failed a physical step. */
	UPROPERTY(EditAnywhere, Category = "Output")
	FString LastFailureReason;

	/** True when the active Action Plan completed all steps cleanly. */
	UPROPERTY(EditAnywhere, Category = "Output")
	bool bPlanSucceeded = false;

	FGuid TrackedPlanId;
	bool bStepMoveIssued = false;
	bool bStepWaitStarted = false;
	float ActiveWaitRemainingSeconds = 0.0f;
	float ActiveMoveElapsedSeconds = 0.0f;

	/** Async PeerDialogue wait tracking so `SpeakToPeerNPC` stays Running until the session actually finishes (zero chair-yank!). */
	FGuid PendingPeerDialogueSessionId;
	bool bWaitingForPeerDialogueCompletion = false;
	float PeerDialogueWaitElapsedSeconds = 0.0f;

	/** EGA v4.1.1: Bounded pawn-blocker pass-through retry state (ALWAYS cleared on arrival, step failure, plan switch, and ExitState). */
	int32 MoveBlockRetryCount = 0;
	float MoveStallAccumSeconds = 0.0f;
	FVector MoveStallAnchorLoc = FVector::ZeroVector;
	TArray<TWeakObjectPtr<AActor>> TempIgnoredBlockingPawns;
};

/**
 * Single universal data-driven HTN-lite Action Plan executor powering `ST_EGA_NPCMaster::State_ExecuteActionPlan`
 * (Refactors 1 & 3). Executes `FEGA_ActionStep` sequences sequentially from `UEGA_AgentComponent`'s 3-slot queue,
 * supports mid-plan Pause/Resume preserving `CurrentStepIndex`, and pushes step failures cleanly to `@Depth 0`.
 */
USTRUCT(meta = (DisplayName = "EGA Execute Action Plan Queue", Category = "EmbodiedAgent"))
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_ExecuteActionQueue : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEGA_StateTreeTask_ExecuteActionQueueInstanceData;

	FEGA_StateTreeTask_ExecuteActionQueue();

	/** Symmetrically restores any temporary pawn-blocker collision ignores and resets retry/stall state (zero leaked ignores). */
	static void ClearTemporaryIgnoredBlockingPawns(AActor* PawnActor, FEGA_StateTreeTask_ExecuteActionQueueInstanceData& InstanceData);

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/** Instance data for `FEGA_StateTreeTask_AwaitDeliberation` (EGA v4 State #4 hold-in-place while ReAct deliberates). */
USTRUCT()
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_AwaitDeliberationInstanceData
{
	GENERATED_BODY()

	/** Controlled NPC Pawn carrying `UEGA_AgentComponent`. */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** Maximum local safety watchdog duration in seconds (`<= 25s`) preventing soft-locks if an async turn drops. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "1.0", ClampMax = "60.0"))
	float MaxWatchdogSeconds = 25.0f;

	float ElapsedSeconds = 0.0f;
};

/**
 * Pure physical hold-in-place task powering `ST_EGA_NPCMaster::State_AwaitingDeliberation` (EGA v4):
 * halts locomotion and holds the NPC smoothly in place during in-flight ReAct deliberation or arrival checkpoint wake
 * without yanking the NPC back to a default chair or workstation, exiting immediately when deliberation completes or watchdog fires.
 */
USTRUCT(meta = (DisplayName = "EGA Await Deliberation In Place", Category = "EmbodiedAgent"))
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_AwaitDeliberation : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEGA_StateTreeTask_AwaitDeliberationInstanceData;

	FEGA_StateTreeTask_AwaitDeliberation();

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/** Instance data for `FEGA_StateTreeTask_EnqueueTomorrowGoalPlan`. */
USTRUCT()
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_EnqueueTomorrowGoalPlanInstanceData
{
	GENERATED_BODY()

	/** Controlled NPC Pawn carrying `UEGA_AgentComponent`. */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** Autonomous tomorrow goal tag packaged into a pauseable `Normal_TomorrowGoal` Action Plan. */
	UPROPERTY(EditAnywhere, Category = "Output", meta = (Categories = "EGA.Goal"))
	FGameplayTag EnqueuedGoalTag;
};

/**
 * Converts the NPC's persistent `TomorrowAutonomousGoalTag` into a pauseable `Normal_TomorrowGoal` Action Plan
 * on `UEGA_AgentComponent`'s 3-slot queue so `State_ExecuteActionPlan` executes it with full dialogue Pause/Resume!
 */
USTRUCT(meta = (DisplayName = "EGA Enqueue Tomorrow Goal Plan", Category = "EmbodiedAgent"))
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_EnqueueTomorrowGoalPlan : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEGA_StateTreeTask_EnqueueTomorrowGoalPlanInstanceData;

	FEGA_StateTreeTask_EnqueueTomorrowGoalPlan();

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/** Instance data for `FEGA_StateTreeTask_SocialGossipWalk`. */
USTRUCT()
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_SocialGossipWalkInstanceData
{
	GENERATED_BODY()

	/** Controlled NPC Pawn initiating offline LOD 2 social gossip walk. */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** Minimum episodic memory importance `[0..100]` required to share gossip. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float MinGossipImportance = 60.0f;

	/** Maximum search radius in centimeters to discover a peer NPC. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "100.0"))
	float PeerSearchRadiusCm = 5000.0f;

	/** Arrival distance in centimeters to trigger zero-LLM `PropagateEncounterGossip`. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "50.0"))
	float AcceptableRadiusCm = 180.0f;

	/** Cooldown in seconds before this NPC initiates another autonomous gossip walk. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0"))
	float CooldownSeconds = 12.0f;

	/** Resolved peer NPC actor receiving gossip. */
	UPROPERTY(EditAnywhere, Category = "Output")
	TObjectPtr<AActor> TargetPeerActor = nullptr;

	/** Number of episodic memories transferred on arrival. */
	UPROPERTY(EditAnywhere, Category = "Output")
	int32 TransferredMemoryCount = 0;

	bool bMoveIssued = false;
	float ElapsedWalkSeconds = 0.0f;
};

/**
 * Offline LOD 2 autonomous social gossip task (Refactor 4): walks an idle/free NPC over to a nearby peer NPC
 * via NavMesh and transfers high-importance unshared rumors via `UEGA_MemorySubsystem::PropagateEncounterGossip` (0 LLM calls).
 */
USTRUCT(meta = (DisplayName = "EGA Social Gossip Walk (Offline LOD2)", Category = "EmbodiedAgent"))
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeTask_SocialGossipWalk : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEGA_StateTreeTask_SocialGossipWalkInstanceData;

	FEGA_StateTreeTask_SocialGossipWalk();

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/** Instance data for UE 5.9 native Utility Consideration `FEGA_StateTreeConsideration_DailyLifeUtility`. */
USTRUCT()
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeConsideration_DailyLifeUtilityInstanceData
{
	GENERATED_BODY()

	/** Controlled NPC Pawn evaluated by `State_DailyAutonomousLife`'s Utility Selector. */
	UPROPERTY(EditAnywhere, Category = "Context")
	TObjectPtr<AActor> Actor = nullptr;

	/** Which daily-life utility axis this child state scores (`AutonomousTomorrowGoal`, `WorkAtAssignedStation`, `SocialGossipWalk`, `RestOrIdleWatch`). */
	UPROPERTY(EditAnywhere, Category = "Parameter")
	EEGA_DailyUtilityAxis Axis = EEGA_DailyUtilityAxis::RestOrIdleWatch;

	/** Minimum episodic memory importance `[0..100]` required for `SocialGossipWalk` to score > 0. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "0.0", ClampMax = "100.0"))
	float MinGossipMemoryImportance = 60.0f;

	/** Maximum peer search radius in centimeters for `SocialGossipWalk`. */
	UPROPERTY(EditAnywhere, Category = "Parameter", meta = (ClampMin = "100.0"))
	float GossipPeerSearchRadiusCm = 5000.0f;
};

/**
 * Native UE 5.9 StateTree Utility Consideration scoring `State_DailyAutonomousLife` children under
 * `EStateTreeStateSelectionBehavior::TrySelectChildrenWithHighestUtility` (Refactor 4).
 */
USTRUCT(meta = (DisplayName = "EGA Daily Life Utility Consideration", Category = "EmbodiedAgent"))
struct EMBODIEDGAMEAGENT_API FEGA_StateTreeConsideration_DailyLifeUtility : public FStateTreeConsiderationCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FEGA_StateTreeConsideration_DailyLifeUtilityInstanceData;

	FEGA_StateTreeConsideration_DailyLifeUtility() = default;

	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual float GetScore(FStateTreeExecutionContext& Context) const override;

	/** Direct programmatic utility scorer returning a normalized score in `[0.0f, 1.0f]`. */
	static float EvaluateScoreForActor(
		const AActor* TargetActor,
		EEGA_DailyUtilityAxis Axis,
		float MinGossipMemoryImportance = 60.0f,
		float GossipPeerSearchRadiusCm = 5000.0f,
		bool bUseThrottleCache = false);
};
