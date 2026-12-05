// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Types/EGA_EpistemicContractTypes.h"
#include "EGA_CoreTypes.generated.h"

/**
 * Hardware & commercial DLC inference tier ladder (Master TDD v3.0 §1.2).
 */
UENUM(BlueprintType)
enum class EEGA_HardwareTier : uint8
{
	Tier0_PureStateTree		UMETA(DisplayName = "Tier 0 - Pure StateTree Fallback"),
	Tier1_Local4GB			UMETA(DisplayName = "Tier 1 - 4GB VRAM Local 2B"),
	Tier2_Local8GB			UMETA(DisplayName = "Tier 2 - 8GB+ VRAM Standard Local"),
	Tier3_CloudEndpoint		UMETA(DisplayName = "Tier 3 - Cloud / BYOK Endpoint")
};

/**
 * Five-level Cognitive AI LOD scheduling tiers (Master TDD v3.0 §10.2).
 */
UENUM(BlueprintType)
enum class EEGA_CognitiveLOD : uint8
{
	LOD0_HeroFocus				UMETA(DisplayName = "LOD 0 - Hero Dialogue Focus (<5m)"),
	LOD1_DirectorBystander		UMETA(DisplayName = "LOD 1 - Director Batch Bystander (<15m)"),
	LOD2_SymbolicBackground		UMETA(DisplayName = "LOD 2 - Symbolic Background Citizen (15m-60m)"),
	LOD3_MassCrowd				UMETA(DisplayName = "LOD 3 - Mass Crowd Simulation (>60m)"),
	LOD_SleepIdleQueue			UMETA(DisplayName = "Background - Sleep / Idle Consolidation Queue")
};

/**
 * 12 basic MetaHuman upper-face primary emotions (Master TDD v3.0 §7.2 & §7.3).
 */
UENUM(BlueprintType)
enum class EEGA_FaceEmotion : uint8
{
	Neutral		UMETA(DisplayName = "Neutral"),
	Joy			UMETA(DisplayName = "Joy"),
	Anger		UMETA(DisplayName = "Anger"),
	Sadness		UMETA(DisplayName = "Sadness"),
	Fear		UMETA(DisplayName = "Fear"),
	Disgust		UMETA(DisplayName = "Disgust"),
	Surprise	UMETA(DisplayName = "Surprise"),
	Contempt	UMETA(DisplayName = "Contempt"),
	Suspicion	UMETA(DisplayName = "Suspicion"),
	Guilt		UMETA(DisplayName = "Guilt"),
	Respect		UMETA(DisplayName = "Respect"),
	Amusement	UMETA(DisplayName = "Amusement")
};

/**
 * Subconscious 0.35s micro-expression leak before primary emotion blend (Master TDD v3.0 §7.2 & §9.1).
 */
UENUM(BlueprintType)
enum class EEGA_MicroLeakEmotion : uint8
{
	None		UMETA(DisplayName = "None (Consistent Inner/Outer)"),
	Panic		UMETA(DisplayName = "Panic"),
	Contempt	UMETA(DisplayName = "Contempt"),
	Greed		UMETA(DisplayName = "Greed"),
	FearFlash	UMETA(DisplayName = "Fear Flash"),
	GuiltTwitch	UMETA(DisplayName = "Guilt Twitch"),
	Glee		UMETA(DisplayName = "Glee")
};

/**
 * Upper-body contextual gesture intent routed into Chooser Tables (Master TDD v3.0 §7.2 & §7.3).
 */
UENUM(BlueprintType)
enum class EEGA_GestureIntent : uint8
{
	None		UMETA(DisplayName = "None"),
	PointFinger	UMETA(DisplayName = "Point Finger"),
	Shrug		UMETA(DisplayName = "Shrug"),
	SlamTable	UMETA(DisplayName = "Slam Table"),
	CrossArms	UMETA(DisplayName = "Cross Arms"),
	WaveHand	UMETA(DisplayName = "Wave Hand / Dismiss"),
	StepBack	UMETA(DisplayName = "Step Back"),
	WipeCounter	UMETA(DisplayName = "Wipe Counter"),
	ReachWeapon	UMETA(DisplayName = "Reach For Weapon")
};

/**
 * Replicated physical body posture driven by universal embodied SmartObject & posture actions.
 */
UENUM(BlueprintType)
enum class EEGA_NPCPosture : uint8
{
	Standing	UMETA(DisplayName = "Standing"),
	Sitting		UMETA(DisplayName = "Sitting"),
	Sleeping	UMETA(DisplayName = "Sleeping"),
	Crouching	UMETA(DisplayName = "Crouching"),
	Working		UMETA(DisplayName = "Working"),
	Leaning		UMETA(DisplayName = "Leaning")
};

/**
 * Locomotion gait requested by universal `MoveTo` / `UseSmartObject` embodied MCP actions.
 */
UENUM(BlueprintType)
enum class EEGA_MovementGait : uint8
{
	Walk		UMETA(DisplayName = "Walk"),
	Run			UMETA(DisplayName = "Run"),
	Sneak		UMETA(DisplayName = "Sneak")
};

/**
 * Attention-driven compute quota scheduling mode between ambient world autonomy and active player dialogue.
 */
UENUM(BlueprintType)
enum class EEGA_AttentionFocusMode : uint8
{
	AmbientWorldFocus		UMETA(DisplayName = "Ambient World Focus (Spare KV/TTS -> Town Autonomy)"),
	PlayerDialogueFocus		UMETA(DisplayName = "Player Dialogue Focus (Pause Background -> Hero Burst)")
};

/**
 * Layered hybrid TTS deployment tier (Gateway Opus streaming -> Local lightweight -> Pre-recorded filler).
 */
UENUM(BlueprintType)
enum class EEGA_TTSTier : uint8
{
	GatewayOpus			UMETA(DisplayName = "LOD0 Gateway Streaming Emotion TTS (Opus)"),
	LocalLightweight	UMETA(DisplayName = "LOD1 / Offline Local Lightweight TTS"),
	PreRecordedFiller	UMETA(DisplayName = "Pre-Recorded Vocal Filler / Exclamation")
};

/**
 * System 1 Pre-TTFT (<120ms) instant non-verbal vocal filler categories masking LLM TTFT + TTS first-packet latency.
 */
UENUM(BlueprintType)
enum class EEGA_VocalFillerKind : uint8
{
	None			UMETA(DisplayName = "None"),
	GaspSurprise	UMETA(DisplayName = "Gasp / Surprise Intake"),
	ScoffAnger		UMETA(DisplayName = "Scoff / Angry Snort"),
	SighSadness		UMETA(DisplayName = "Heavy Sigh"),
	CoughGuilt		UMETA(DisplayName = "Nervous Throat Clear / Cough"),
	ThinkHmm		UMETA(DisplayName = "Contemplative Hmm"),
	ChuckleJoy		UMETA(DisplayName = "Warm Chuckle"),
	AlertHuh		UMETA(DisplayName = "Suspicious Huh")
};

/**
 * Lightweight NPC physiological & social vital needs driving high-frequency autonomous town life.
 * Synced optionally from CoreGAS SimGAS attributes via CookerBridge or ticked natively with zero hard dependency.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_NPCVitalNeeds
{
	GENERATED_BODY()

	/** 0.0 = full, 1.0 = starving (triggers autonomous eat/cook/buy food). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Hunger01 = 0.25f;

	/** 1.0 = fully rested, 0.0 = exhausted (triggers sit/sleep rest). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Energy01 = 0.85f;

	/** 1.0 = socially fulfilled, 0.0 = lonely (triggers TalkToNPC peer dialogue). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Social01 = 0.65f;

	/** 0.0 = fresh, 1.0 = physically fatigued (adds EGA.AnimStyle.State.Fatigued overlay). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Fatigue01 = 0.15f;

	/** Authoritative pocket coin count for autonomous commerce & haggling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Autonomy", meta = (ClampMin = "0"))
	int32 GoldCoins = 40;

	/** Produces a concise symbolic summary for autonomous reflection prompts & PIE telemetry. */
	FString FormatNeedsCompact() const;
};

/**
 * Compact bandwidth-safe replicated dual-axis visual motion style contract (`IEGA_MotionStylePort`).
 * Carries semantic locomotion & interaction intent (never skeleton bone matrices) so host `CookerBridge`
 * can feed UE 5.9 `AnimGen` / `SmartObject` / `UEGA_NPCAnimInstance` locally on every client.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ReplicatedMotionStyleState
{
	GENERATED_BODY()

	/** Static character archetype style axis (`EGA.AnimStyle.Archetype.*`, e.g. Drunkard / TownGuard / Elder). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MotionStyle", meta = (Categories = "EGA.AnimStyle.Archetype"))
	FGameplayTag ArchetypeStyleTag;

	/** Dynamic 12-emotion style axis (`EGA.AnimStyle.Mood.*`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MotionStyle", meta = (Categories = "EGA.AnimStyle.Mood"))
	FGameplayTag MoodStyleTag;

	/** Physical/carrying state overlays (`EGA.AnimStyle.State.*`: Fatigued, Injured, Armed, Carrying, Sneaking). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MotionStyle", meta = (Categories = "EGA.AnimStyle.State"))
	FGameplayTagContainer StateOverlayTags;

	/** Active locomotion gait (`Walk`, `Run`, `Sneak`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MotionStyle")
	EEGA_MovementGait MovementGait = EEGA_MovementGait::Walk;

	/** Active physical posture (`Standing`, `Sitting`, `Sleeping`, `Crouching`, `Working`, `Leaning`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MotionStyle")
	EEGA_NPCPosture Posture = EEGA_NPCPosture::Standing;

	/** True when currently approaching a SmartObject slot (`UAnimGenBehavior_TrajectoryInteraction` anticipation). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MotionStyle")
	bool bApproachingSmartObject = false;

	/** True when precision SmartObject / ContextualAnim handoff currently owns limb contacts. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MotionStyle")
	bool bInSmartObjectHandoff = false;

	/** Target SmartObject entry location for trajectory interaction blending. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MotionStyle")
	FVector SmartObjectEntryLocation = FVector::ZeroVector;

	/** Target SmartObject entry yaw (degrees) for trajectory interaction blending. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MotionStyle")
	float SmartObjectEntryYaw = 0.0f;

	/** Semantic SmartObject sub-action (`sit`, `sleep`, `cook`, `work`, `open`, etc.). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MotionStyle")
	FName SmartObjectActionName = NAME_None;

	/** Current Cognitive LOD synchronized for AnimGen `LODLevel` & `EvaluationPeriodInFrames` throttling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MotionStyle")
	EEGA_CognitiveLOD CognitiveLOD = EEGA_CognitiveLOD::LOD1_DirectorBystander;

	/** Optional carried item identifier for right/left hand prop attachment visuals. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|MotionStyle")
	FName CarriedItemId = NAME_None;

	/** Monotonically incremented whenever server updates semantic motion style state. */
	UPROPERTY(EditAnywhere, Category = "EGA|MotionStyle")
	uint32 MotionStyleSequence = 0;
};

/**
 * Deterministic mapping helpers between EGA cognitive emotions, AnimStyle mood tags, and System 1 vocal fillers.
 */
struct EMBODIEDGAMEAGENT_API FEGA_MotionStyleHelpers
{
	/** Maps all 12 `EEGA_FaceEmotion` values onto their canonical `EGA.AnimStyle.Mood.*` tag. */
	static FGameplayTag FaceEmotionToMoodTag(EEGA_FaceEmotion Emotion);

	/** Resolves the matching <120ms System 1 Pre-TTFT non-verbal vocal filler for an emotion & offense level. */
	static EEGA_VocalFillerKind ResolveSystem1VocalFiller(EEGA_FaceEmotion ReflexEmotion, float OffenseScore01);
};

/**
 * Epistemic provenance levels preventing player gaslighting over eyewitness facts (Master TDD v3.0 §6.3).
 */
UENUM(BlueprintType)
enum class EEGA_EpistemicSourceType : uint8
{
	FirstHandWitnessed			UMETA(DisplayName = "First-Hand Witnessed (1.0)"),
	CorpseOrSceneDiscovered		UMETA(DisplayName = "Corpse / Physical Scene Discovered (0.85)"),
	TrustedOfficialReport		UMETA(DisplayName = "Trusted Official / Ally Report (0.75)"),
	SecondHandGossip			UMETA(DisplayName = "Second-Hand Street Gossip (0.50)"),
	UnverifiedPlayerClaim		UMETA(DisplayName = "Unverified Suspect / Player Claim (0.20)")
};

/**
 * Deterministic epistemic source weight table (Master TDD v3.0 §6.3).
 */
struct EMBODIEDGAMEAGENT_API FEGA_EpistemicWeights
{
	/** Returns canonical trust weight in [0.0, 1.0]: 1.0, 0.85, 0.75, 0.5, 0.2. */
	static float GetSourceWeight(EEGA_EpistemicSourceType SourceType);

	/** Returns true if IncomingSource has sufficient epistemic authority to overwrite ExistingSource. */
	static bool CanOverwriteSource(EEGA_EpistemicSourceType ExistingSource, EEGA_EpistemicSourceType IncomingSource);
};

/**
 * Universal Physical Event Atom transcribed from UAIPerception without rendering overhead (Master TDD v3.0 §3.1).
 * Binds observed actions to observable appearance tags rather than omniscient internal actor IDs.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_PhysicalEventAtom
{
	GENERATED_BODY()

	/** Optional symbolic instigator identifier (NAME_None if unseen/unknown perpetrator, e.g., corpse discovery). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sensory")
	FName InstigatorId = NAME_None;

	/** Observable appearance/disguise tags captured at the moment of witnessing (e.g. ScarLeftFace + RedCloak). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sensory", meta = (Categories = "EGA.Appearance"))
	FGameplayTagContainer InstigatorAppearanceTags;

	/** High-level physical verb tag (e.g. EGA.Verb.LethalAttack, EGA.Verb.Steal). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sensory", meta = (Categories = "EGA.Verb"))
	FGameplayTag VerbTag;

	/** Target entity or object identifier (e.g. Victim NPC ID or chest ID). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sensory")
	FName TargetId = NAME_None;

	/** Observed physical state of the target (e.g. EGA.State.CorpseViolent). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sensory", meta = (Categories = "EGA.State"))
	FGameplayTag TargetStateTag;

	/** Geographic location tag where the event occurred (e.g. EGA.Location.AlleyBack). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sensory", meta = (Categories = "EGA.Location"))
	FGameplayTag LocationTag;

	/** Epistemic provenance assigned at capture time. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sensory")
	EEGA_EpistemicSourceType SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;

	/** Authoritative world timestamp in seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sensory")
	double WorldTimestampSeconds = 0.0;

	/** Authoritative game calendar day index. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sensory")
	int32 WorldDayIndex = 1;

	/** Optional physical distance in centimeters from the observer (`< 0.0f` when spatial radius filtering is unspecified). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sensory")
	float DistanceFromObserverCm = -1.0f;

	/** Deterministic compact symbolic string formatter for Harness prompt injection and memory seeding. */
	FString FormatAtomCompact() const;
};

/**
 * Dual-mode dialogue presentation mode decoupled from host UI plugins (EGA V2 M2).
 */
UENUM(BlueprintType)
enum class EEGA_DialoguePresentationMode : uint8
{
	NonBlocking		UMETA(DisplayName = "Non-Blocking Floating Bar (Walk & Talk)"),
	BlockingModal	UMETA(DisplayName = "Blocking Focus Modal (Trade / Evidence / Settlement)")
};

/**
 * Graded System 0 mid-speech / mid-action interruption severity (EGA V2 M2).
 */
UENUM(BlueprintType)
enum class EEGA_InterruptionSeverity : uint8
{
	None			UMETA(DisplayName = "None"),
	Minor			UMETA(DisplayName = "Minor (Thunder / Bump / Stumble -> Brief Pause & Resume)"),
	Crisis			UMETA(DisplayName = "Crisis (Weapon Drawn / Brawl / Theft / Fire -> 80ms Preempt)")
};

/**
 * KCD2-style four-tier conflict escalation state (EGA V2 M4).
 */
UENUM(BlueprintType)
enum class EEGA_CombatEscalationLevel : uint8
{
	Peaceful				UMETA(DisplayName = "Peaceful"),
	L1_VerbalWarning		UMETA(DisplayName = "L1 - Verbal Warning & Fine Demand"),
	L2_UnarmedBrawl			UMETA(DisplayName = "L2 - Unarmed Fistfight Brawl (Non-Lethal)"),
	L3_LethalArmed			UMETA(DisplayName = "L3 - Lethal Armed Combat / Guard Arrest"),
	L4_PostCombatSettlement	UMETA(DisplayName = "L4 - Post-Combat Settlement / Surrender")
};

/**
 * Physical incapacitation outcome for an NPC during/after conflict (EGA V2 M4).
 * Unarmed L2 caps at KnockedOut (30s recovery + grudge); armed L3 allows PermanentlyDead.
 */
UENUM(BlueprintType)
enum class EEGA_CombatIncapacitationState : uint8
{
	Active			UMETA(DisplayName = "Active"),
	Surrendered		UMETA(DisplayName = "Surrendered"),
	KnockedOut		UMETA(DisplayName = "Knocked Out (Non-Lethal 30s Recovery)"),
	PermanentlyDead	UMETA(DisplayName = "Permanently Dead (Shop Halts & Grief Propagates)")
};

/**
 * Dynamic quick-response option rendered on Non-Blocking dialogue bars (keys 1 / 2 / 3).
 * During active conflict (L1/L2/L3), Option #1 is the emergency Surrender / Plea action.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_QuickReplyOption
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Dialogue")
	FName OptionId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Dialogue")
	FText Label;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Dialogue")
	FString SpokenText;

	/** True for Option #1 Emergency Surrender / Plea during active conflict. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Dialogue")
	bool bIsEmergencyOption = false;

	/** True when choosing this option should seamlessly upgrade presentation to BlockingModal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Dialogue")
	bool bUpgradesToModal = false;
};

/**
 * Lifecycle status of a persistent worldview-agnostic multi-stage NPC ActiveGoal (Round 12).
 */
UENUM(BlueprintType)
enum class EEGA_ActiveGoalStatus : uint8
{
	Active				UMETA(DisplayName = "Active"),
	ReturningToReport	UMETA(DisplayName = "Returning To Report"),
	Completed			UMETA(DisplayName = "Completed"),
	Failed				UMETA(DisplayName = "Failed")
};

/**
 * Persistent worldview-agnostic multi-stage goal entry carried on `UEGA_AgentComponent::ActiveGoals`.
 * Survives across movement legs, triggers Wake-On-Arrival checkpoints, and protects open errands from routine clobbering.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ActiveGoalEntry
{
	GENERATED_BODY()

	/** Stable goal identifier (e.g. `Errand_BuyApples_01`, `Inspect_Airlock_A`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Goals")
	FName GoalId = NAME_None;

	/** Entity who commissioned or is the recipient of this goal (Player canonical ID, NPC ID, or Self). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Goals")
	FName PrincipalEntityId = NAME_None;

	/** Concise worldview-agnostic objective description. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Goals")
	FString ObjectiveSummary;

	/** Current target entity or SmartObject ObjectId for the active stage of this goal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Goals")
	FName TargetEntityOrObjectId = NAME_None;

	/** Requested item tag/name or conversation topic associated with this goal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Goals")
	FString RequestedItemOrTopic;

	/** Requested item quantity (0 when non-item goal). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Goals", meta = (ClampMin = "0"))
	int32 RequestedQuantity = 0;

	/** Current multi-stage status (`Active`, `ReturningToReport`, `Completed`, `Failed`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Goals")
	EEGA_ActiveGoalStatus Status = EEGA_ActiveGoalStatus::Active;

	/** Concise running progress note updated across stages (e.g. partial stock, purchased qty, blockage). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Goals")
	FString ProgressNote;

	/** Authoritative simulation day index when this goal was created. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Goals")
	int32 CreatedSimDay = 0;

	/** Relative priority in [0, 1] used to pick the highest-priority open goal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Goals", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Priority01 = 0.85f;

	bool IsOpen() const
	{
		return Status == EEGA_ActiveGoalStatus::Active || Status == EEGA_ActiveGoalStatus::ReturningToReport;
	}
};

// ================================================================================================
// EGA v4 First-Class Harness-Grade Agent Task Graph (Replanning HTN Layer)
// ================================================================================================

/** Provenance / motivational source that created an `FEGA_AgentTask`. */
UENUM(BlueprintType)
enum class EEGA_AgentTaskOrigin : uint8
{
	SelfMotivated		UMETA(DisplayName = "Self Motivated"),
	PlayerCommission	UMETA(DisplayName = "Player Commission"),
	NPCCommission		UMETA(DisplayName = "NPC Commission"),
	LawEnforcement		UMETA(DisplayName = "Law Enforcement"),
	SurvivalUrgency		UMETA(DisplayName = "Survival Urgency")
};

/** Lifecycle state of a first-class `FEGA_AgentTask` managed across ReAct, HTN, and SaveGame. */
UENUM(BlueprintType)
enum class EEGA_AgentTaskStatus : uint8
{
	Pending				UMETA(DisplayName = "Pending"),
	InProgress			UMETA(DisplayName = "In Progress"),
	AwaitingCheckpoint	UMETA(DisplayName = "Awaiting Checkpoint"),
	Blocked				UMETA(DisplayName = "Blocked (Triggers Instant Replan)"),
	ReturningToReport	UMETA(DisplayName = "Returning To Report"),
	Completed			UMETA(DisplayName = "Completed"),
	Failed				UMETA(DisplayName = "Failed"),
	Abandoned			UMETA(DisplayName = "Abandoned")
};

/** Worldview-agnostic physical step kind referenced by `FEGA_TaskSubStep` and `body_execute_action`. */
UENUM(BlueprintType)
enum class EEGA_ActionStepKind : uint8
{
	MoveTo				UMETA(DisplayName = "Move To"),
	UseSmartObject		UMETA(DisplayName = "Use SmartObject"),
	WaitObserve			UMETA(DisplayName = "Wait / Observe"),
	FollowEntity		UMETA(DisplayName = "Follow Entity"),
	SpeakToPeer			UMETA(DisplayName = "Speak To Peer"),
	ReportToEntity		UMETA(DisplayName = "Report To Entity"),
	CustomMilestone		UMETA(DisplayName = "Custom Milestone")
};

/** Execution state of an individual `FEGA_TaskSubStep` inside an `FEGA_AgentTask`. */
UENUM(BlueprintType)
enum class EEGA_TaskSubStepStatus : uint8
{
	Pending				UMETA(DisplayName = "Pending"),
	Active				UMETA(DisplayName = "Active"),
	Done				UMETA(DisplayName = "Done"),
	Failed				UMETA(DisplayName = "Failed"),
	Skipped				UMETA(DisplayName = "Skipped")
};

/** Single checkable tactical sub-step inside an `FEGA_AgentTask` graph. */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_TaskSubStep
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FString StepId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FString Description;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	EEGA_ActionStepKind StepKind = EEGA_ActionStepKind::MoveTo;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FString TargetId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	EEGA_TaskSubStepStatus Status = EEGA_TaskSubStepStatus::Pending;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FString FailureReason;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks", meta = (ClampMin = "0"))
	int32 RetryCount = 0;

	/** EGA v5.0.2 [P1-9]: Optional explicit station recipe ID (distinct from output item tag) for `UseSmartObject` sub-steps. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FName RecipeId = NAME_None;
};

/**
 * First-class worldview-agnostic multi-stage Agent Task (EGA v4 Layer 2).
 * Created/revised by Strategic ReAct, decomposed/guarded by Zero-LLM C++ Invariant Watchers,
 * injected uniformly into Player Dialogue, PeerDialogue & Autonomous ReAct, and persisted in SaveGame.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_AgentTask
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FString TaskId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FString Title;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	EEGA_AgentTaskOrigin Origin = EEGA_AgentTaskOrigin::SelfMotivated;

	/** Immutable on partial update unless explicitly cleared; identifies the commissioning Player/NPC/Self. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FString PrincipalEntityId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Priority01 = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	double CreatedSimTimeHours = 0.0;

	/** Authoritative simulation deadline in hours (`<= 0.0` means no hard deadline). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	double DeadlineSimTimeHours = -1.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	EEGA_AgentTaskStatus Status = EEGA_AgentTaskStatus::Pending;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FString CurrentObjective;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FString BlockedReason;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	TArray<FEGA_TaskSubStep> SubSteps;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	bool bNotifyPrincipalOnResolution = true;

	/** Optional item/topic metadata preserved cleanly across legacy ActiveGoal interop. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FString RequestedItemOrTopic;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks", meta = (ClampMin = "0"))
	int32 RequestedQuantity = 0;

	/** EGA v4.1: Optional external dynamic-quest GUID linked 1:1 to this task (worldview-agnostic; zero SDQ coupling). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FGuid LinkedExternalQuestId;

	/** EGA v5: Machine-checkable objective completion predicate verified solely by C++ world receipts. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FEGA_CompletionPredicate CompletionPredicate;

	/** EGA v5: Already-consumed authoritative `FEGA_WorldActionReceipt::ReceiptId`s preventing double-counting/replay. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	TArray<FGuid> ConsumedReceiptIds;

	/** EGA v5: Optional linked bilateral `FEGA_BilateralProposal::ProposalId`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FGuid LinkedProposalId;

	/** EGA v5: Optional distilled `FEGA_LearnedRoutine::RoutineSignatureKey` for zero-LLM replay. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Tasks")
	FName RoutineSignatureKey = NAME_None;

	bool IsTerminal() const
	{
		return Status == EEGA_AgentTaskStatus::Completed
			|| Status == EEGA_AgentTaskStatus::Failed
			|| Status == EEGA_AgentTaskStatus::Abandoned;
	}

	bool IsOpen() const { return !IsTerminal(); }

	int32 FindActiveSubStepIndex() const
	{
		for (int32 Idx = 0; Idx < SubSteps.Num(); ++Idx)
		{
			if (SubSteps[Idx].Status == EEGA_TaskSubStepStatus::Active) return Idx;
		}
		for (int32 Idx = 0; Idx < SubSteps.Num(); ++Idx)
		{
			if (SubSteps[Idx].Status == EEGA_TaskSubStepStatus::Pending) return Idx;
		}
		return INDEX_NONE;
	}
};

/** Per-NPC SaveGame container persisting first-class `FEGA_AgentTask` lists additively in `UEGA_MemorySaveGame`. */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_SavedAgentTasksRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	FName NPCId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	TArray<FEGA_AgentTask> Tasks;
};

/**
 * EGA v5 Procedural Learned Routine distilled automatically from receipt-verified multi-step `FEGA_AgentTask`s.
 * Replayed zero-LLM through HTN when live preconditions hold; falls back cleanly to Autonomous ReAct on failure.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_LearnedRoutine
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Routines")
	FName RoutineSignatureKey = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Routines")
	FString RoutineTitle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Routines")
	FName TriggerGoalOrNeedTag = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Routines")
	TArray<FEGA_TaskSubStep> TemplateSubSteps;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Routines")
	FEGA_CompletionPredicate ExpectedPredicate;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Routines")
	FName RequiredStationObjectId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Routines")
	FName RequiredRecipeOrItemId = NAME_None;

	/** EGA v5.0.2 [P1-9]: Explicit resolved station recipe ID (`bake_rye_bread`, etc.), separate from output item tag. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Routines")
	FName RequiredRecipeId = NAME_None;

	/** EGA v5.0.2 [P1-9]: Explicit resolved station verb (`bake`, `cook`, `forge`, etc.). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Routines")
	FName RequiredStationVerb = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Routines", meta = (ClampMin = "1"))
	int32 VerifiedSuccessCount = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|Routines")
	double LastSucceededSimTimeHours = 0.0;
};

/** Per-NPC SaveGame container persisting distilled `FEGA_LearnedRoutine` entries (cap 8/NPC). */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_SavedLearnedRoutinesRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	FName NPCId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category = "EGA|SaveGame")
	TArray<FEGA_LearnedRoutine> Routines;
};
