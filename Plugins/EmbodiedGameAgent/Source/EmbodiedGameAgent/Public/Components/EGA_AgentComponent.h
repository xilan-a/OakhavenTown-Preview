// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Data/EGA_SkillDataAsset.h"
#include "GameplayTagContainer.h"
#include "Misc/Optional.h"
#include "SmartObjectRuntime.h"
#include "StructUtils/InstancedStruct.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "TimerManager.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_CoreTypes.h"
#include "EGA_AgentComponent.generated.h"

class AActor;
class UEGA_CharacterCardDataAsset;
class UEGA_LorebookDataAsset;
class UEGA_PlayerDialogueComponent;
class UEGA_SmartObjectAffordanceComponent;
class USmartObjectDefinition;
class UStateTree;
class UStateTreeComponent;
struct FEGA_NPCSubjectRelationRow;
struct FEGA_PerceivedSubjectIdentity;

/**
 * Compact bandwidth-safe replicated embodiment packet (`MP-3`, Master TDD v3.0 §7.2, §7.3 & §10.3).
 * Replicates ONLY lightweight emotion/gesture enums, active gaze target key, and monotonic turn sequence —
 * NEVER raw `<think>` reasoning traces, hidden `Subtext`, or massive prompt strings!
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ReplicatedEmbodimentState
{
	GENERATED_BODY()

	/** Primary outward MetaHuman upper-face emotion. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Embodiment")
	EEGA_FaceEmotion FaceEmotion = EEGA_FaceEmotion::Neutral;

	/** Subconscious 0.35s micro-expression leak flashed before `FaceEmotion` when bluffing/lying. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Embodiment")
	EEGA_MicroLeakEmotion LeakEmotion = EEGA_MicroLeakEmotion::None;

	/** Contextual upper-body gesture intent routed into UE5 Chooser Tables. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Embodiment")
	EEGA_GestureIntent Gesture = EEGA_GestureIntent::None;

	/** Canonical subject key of the interlocutor currently receiving procedural eye/head gaze focus. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Embodiment")
	FName ActiveTargetSubjectKey = NAME_None;

	/** Monotonically incremented on Server as soon as pre-speech embodiment is ready (before speech finishes!). */
	UPROPERTY(EditAnywhere, Category = "EmbodiedAgent|Embodiment")
	uint32 EmbodimentSequence = 0;
};

/**
 * Compact bandwidth-safe replicated attitude & quarantine snapshot refreshed throttled on Server.
 * Eliminates per-frame SQLite queries in HUD/X-Ray/Evaluator ticks and provides `NM_Client` Fear/Respect/Disgust
 * & `UEGA_NPCAnimInstance` fear eye-gaze aversion parity.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_ReplicatedAttitudeSnapshot
{
	GENERATED_BODY()

	/** Canonical or perceived subject key this attitude snapshot corresponds to. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Attitude")
	FName SubjectKey = NAME_None;

	/** Cached Fear score in `[0..100]`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Attitude")
	float FearScore = 0.0f;

	/** Cached Respect score in `[0..100]`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Attitude")
	float RespectScore = 0.0f;

	/** Cached Disgust score in `[0..100]`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Attitude")
	float DisgustScore = 0.0f;

	/** True when `SubjectKey` is currently quarantined/ignored by this NPC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Attitude")
	bool bIsIgnored = false;
};

/** Broadcast on Server & Clients whenever `ReplicatedEmbodiment` updates via pre-speech callback or `OnRep`. */
DECLARE_MULTICAST_DELEGATE_OneParam(
	FOnEGAEmbodimentUpdated,
	const FEGA_ReplicatedEmbodimentState& /*EmbodimentState*/);

/** Broadcast on Server & Clients whenever dual-axis `ReplicatedMotionStyle` updates (for AnimGen/GASP host adapters). */
DECLARE_MULTICAST_DELEGATE_OneParam(
	FOnEGAMotionStyleUpdated,
	const FEGA_ReplicatedMotionStyleState& /*MotionStyleState*/);

/** Broadcast on Server & Clients when System 1 triggers a <120ms Pre-TTFT non-verbal vocal filler. */
DECLARE_MULTICAST_DELEGATE_TwoParams(
	FOnEGAVocalFillerTriggered,
	EEGA_VocalFillerKind /*FillerKind*/,
	EEGA_FaceEmotion /*EmotionHint*/);

/** Broadcast on Clients when a compressed TTS Opus audio chunk arrives within audible radius. */
DECLARE_MULTICAST_DELEGATE_OneParam(
	FOnEGATTSOpusPacketReceived,
	const FEGA_TTSOpusPacket& /*OpusPacket*/);

/** Broadcast on Server & Clients when active NPC speech audio is interrupted and faded out. */
DECLARE_MULTICAST_DELEGATE_OneParam(
	FOnEGASpeechAudioCancelled,
	float /*FadeOutMs*/);

/** Broadcast on Server & Clients whenever `ReplicatedPosture` or `ReplicatedActiveSmartObjectId` updates. */
DECLARE_MULTICAST_DELEGATE_TwoParams(
	FOnEGAPostureUpdated,
	EEGA_NPCPosture /*NewPosture*/,
	FName /*ActiveSmartObjectId*/);

/** Broadcast on Server & Clients for each punctuation-sliced spoken sentence delivered via `Multicast_BroadcastSpeechSentence`. */
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FOnEGASpeechSentenceReceived,
	const FString& /*SentenceText*/,
	EEGA_FaceEmotion /*Emotion*/,
	uint32 /*TurnSequence*/);

/** Broadcast on the authoritative Server whenever an approved MCP/system intent is dispatched toward `UStateTreeComponent`. */
DECLARE_MULTICAST_DELEGATE_TwoParams(
	FOnEGAStateTreeIntentDispatched,
	FGameplayTag /*EventTag*/,
	const FInstancedStruct& /*Payload*/);

/** Broadcast on the authoritative Server when a physical failure triggers proactive in-character NPC speech. */
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FOnEGAProactiveSpeechTriggered,
	FName /*NPCId*/,
	const FString& /*FailureDirective*/,
	const FString& /*SpokenText*/);

/** Broadcast when System 0 interrupts an active dialogue turn (Minor startled pause or Crisis 80ms preempt). */
DECLARE_MULTICAST_DELEGATE_TwoParams(
	FEGA_OnDialogueInterruptedNative,
	EEGA_InterruptionSeverity /*Severity*/,
	const FString& /*StimulusSummary*/);

/** Broadcast on Server & Clients whenever the NPC emits dynamic LLM suggested player follow-up options. */
DECLARE_MULTICAST_DELEGATE_TwoParams(
	FOnEGASuggestedPlayerOptionsUpdated,
	FName /*NPCId*/,
	const TArray<FString>& /*SuggestedOptions*/);

/** Broadcast on Server & Clients when an NPC self-ends an active player dialogue (e.g. b_end_conversation=true, flee/retreat, or law enforcement). */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FOnEGADialogueSelfEnded,
	FName /*NPCId*/,
	AActor* /*InitiatorActor*/,
	bool /*bImmediateUrgent*/,
	const FString& /*Reason*/);

/** Host-world hook invoked before player-dialogue prompt assembly to inject live shop/backroom/morality context into Slot 6. */
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FOnEGAGatherGlobalDialogueContext,
	AActor* /*NPCActor*/,
	AActor* /*InitiatorActor*/,
	TArray<FString>& /*InOutExtraSlot6Lines*/);

/** Host-world hook invoked during player dialogue to supply priority role-appropriate sovereignty skills (<=8 tool cap). */
DECLARE_MULTICAST_DELEGATE_TwoParams(
	FOnEGAGatherPlayerDialogueSkills,
	const class UEGA_AgentComponent* /*AgentComp*/,
	TArray<const class UEGA_SkillDataAsset*>& /*InOutPrioritySkills*/);

/**
 * Server-authoritative Embodied NPC Agent Component (Master TDD v3.0 §4.3, §5.2, §7.1 - §7.3 & §10.3).
 *
 * Responsibilities:
 * 1. Holds NPC persona (`CharacterCard`, `Lorebook`), `InnateSkills`, and SmartObject slot progressive skills (`<= 8` MCP tools).
 * 2. Replicates compact `FEGA_ReplicatedEmbodimentState` (`DOREPLIFETIME`) immediately on `OnPreSpeechEmbodimentReady`
 *    and multicasts punctuation-sliced speech sentences (`Multicast_BroadcastSpeechSentence`) without replicating `<think>`/`Subtext`.
 * 3. Bridges approved `FInstancedStruct` intents into sibling `UStateTreeComponent::SendStateTreeEvent` and routes physical
 *    execution failures (`ReportActionFailure`) back into `UEGA_HarnessWorldSubsystem` at `@Depth 0`.
 */
UCLASS(ClassGroup = (EmbodiedAgent), meta = (BlueprintSpawnableComponent))
class EMBODIEDGAMEAGENT_API UEGA_AgentComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEGA_AgentComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnRegister() override;
	virtual void OnUnregister() override;

	// --------------------------------------------------------------------------------------------
	// Authoritative Identity, Persona Assets & Dynamic Context Tags
	// --------------------------------------------------------------------------------------------

	/** Canonical NPC identifier (falls back to `CharacterCard->NpcId` or owning Actor FName when None). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Identity")
	FName NPCId = NAME_None;

	/** Four-layer dynamic Character Card asset defining core persona, speech style, and state overlays. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Persona")
	TObjectPtr<UEGA_CharacterCardDataAsset> CharacterCard = nullptr;

	/** Permission-masked Lorebook asset for static Blue-Light region lore & dynamic Green-Light keyword lore. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Persona")
	TObjectPtr<UEGA_LorebookDataAsset> Lorebook = nullptr;

	/** Permanent innate progressive skills always mounted on this NPC regardless of SmartObject station. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Skills")
	TArray<TObjectPtr<UEGA_SkillDataAsset>> InnateSkills;

	/** Optional server-side progressive skill candidates eligible for System 1 Slot 4 dynamic hot-mounting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Skills")
	TArray<TObjectPtr<UEGA_SkillDataAsset>> DynamicSkillCandidates;

	/** Current geographic location tag scoping Blue-Light Lorebook & regional social epithets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Context", meta = (Categories = "EGA.Location"))
	FGameplayTag CurrentLocationTag;

	/** Active physical / persona evolution tags on this NPC (replicated for `NM_Client` AnimInstance parity). */
	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Context", meta = (Categories = "EGA"))
	FGameplayTagContainer ActiveStateTags;

	/** Explicit epistemic knowledge mask tags merged with `CharacterCard->KnowledgePermissionTags`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Context", meta = (Categories = "EGA.Knowledge"))
	FGameplayTagContainer AuthorizedKnowledgeTags;

	/** Optional active macro world situation tags (e.g. `EGA.World.MartialLaw`, `EGA.World.Festival`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Context", meta = (Categories = "EGA"))
	FGameplayTagContainer ActiveWorldTags;

	/** Cognitive LOD tier mapped onto `UEGA_InferencePoolSubsystem` priority scheduling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Context")
	EEGA_CognitiveLOD CognitiveLOD = EEGA_CognitiveLOD::LOD0_HeroFocus;

	/** Default StateTree asset bound by `AEGA_NPCAIController` on possession when no override is set. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|StateTree")
	TSoftObjectPtr<UStateTree> DefaultStateTreeAsset;

	/** Optional runtime/per-instance StateTree override taking precedence over `DefaultStateTreeAsset`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|StateTree")
	TSoftObjectPtr<UStateTree> OverrideStateTreeAsset;

	/** When false, disables autonomous LOD 2 `SocialGossipWalk` roaming for this NPC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Autonomy")
	bool bAllowAutonomousGossipWalk = true;

	/**
	 * Optional tether radius (cm) around `AutonomousHomeLocation` restricting which peers this NPC can walk to
	 * during autonomous `SocialGossipWalk` (`0.0f` = unbounded / default). Prevents cross-zone NPC pollution.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Autonomy", meta = (ClampMin = "0.0", Units = "cm"))
	float AutonomousGossipHomeRadiusCm = 0.0f;

	/** When true, autonomous `SocialGossipWalk` only considers peers sharing `CurrentLocationTag`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Autonomy")
	bool bRestrictGossipPeersToSameLocationTag = false;

	// --------------------------------------------------------------------------------------------
	// Bandwidth-Safe Replicated Embodiment & Sentence Multicast (`MP-3`)
	// --------------------------------------------------------------------------------------------

	/** Compact replicated upper-face emotion, 0.35s micro-leak, Chooser gesture, gaze target, and sequence counter. */
	UPROPERTY(ReplicatedUsing = OnRep_EmbodimentState, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Embodiment")
	FEGA_ReplicatedEmbodimentState ReplicatedEmbodiment;

	/** Lightweight replicated gaze/interlocutor actor pointer so clients drive procedural head/eye LookAt safely without `AIController`. */
	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Embodiment")
	TObjectPtr<AActor> ReplicatedGazeTargetActor = nullptr;

	/** Lightweight replicated deepest active StateTree leaf state name for HUD/X-Ray diagnostics (server-authoritative). */
	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|StateTree")
	FName ReplicatedActiveStateTreeStateName = NAME_None;

	/** Lightweight replicated name of the currently active queued Action Plan for HUD/X-Ray diagnostics. */
	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|ActionQueue")
	FName ReplicatedActiveActionPlanName = NAME_None;

	/** Lightweight replicated count of queued Action Plans (`0..3`) for HUD/X-Ray diagnostics. */
	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|ActionQueue")
	int32 ReplicatedActionQueueDepth = 0;

	/** Compact replicated cached attitude & quarantine snapshot refreshed throttled on Server (0 per-frame SQLite queries). */
	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Attitude")
	FEGA_ReplicatedAttitudeSnapshot ReplicatedAttitudeSnapshot;

	/** Replicated embodied physical body posture (`Standing`, `Sitting`, `Sleeping`, `Crouching`, `Working`). */
	UPROPERTY(ReplicatedUsing = OnRep_PostureState, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Embodiment")
	EEGA_NPCPosture ReplicatedPosture = EEGA_NPCPosture::Standing;

	/** Replicated logical SmartObject ID currently occupied by this NPC (`NAME_None` if none). */
	UPROPERTY(ReplicatedUsing = OnRep_PostureState, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Embodiment")
	FName ReplicatedActiveSmartObjectId = NAME_None;

	/** Compact replicated dual-axis visual motion style state (Archetype + 12 Mood + State overlays + SmartObject handoff). */
	UPROPERTY(ReplicatedUsing = OnRep_MotionStyleState, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|MotionStyle")
	FEGA_ReplicatedMotionStyleState ReplicatedMotionStyle;

	/** Replicated lightweight physiological/social vital needs driving autonomous town behavior. */
	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Autonomy")
	FEGA_NPCVitalNeeds VitalNeeds;

	/** Replicated logical item identifier currently held/carried by this NPC (`NAME_None` if hands free). */
	UPROPERTY(Replicated, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Embodiment")
	FName ReplicatedCarriedItemId = NAME_None;

	/** Replicated KCD2-style four-tier conflict escalation level (L2/L3 suspends all LLM inference). */
	UPROPERTY(ReplicatedUsing = OnRep_CombatState, VisibleAnywhere, BlueprintReadOnly, Category = "EGA|Combat")
	EEGA_CombatEscalationLevel ReplicatedCombatEscalationLevel = EEGA_CombatEscalationLevel::Peaceful;

	/** Replicated physical incapacitation state (`KnockedOut` / `PermanentlyDead` suspends all LLM inference). */
	UPROPERTY(ReplicatedUsing = OnRep_CombatState, VisibleAnywhere, BlueprintReadOnly, Category = "EGA|Combat")
	EEGA_CombatIncapacitationState ReplicatedIncapacitationState = EEGA_CombatIncapacitationState::Active;

	/** Replicated active System 0 interruption severity (`None`, `Minor`, `Crisis`). */
	UPROPERTY(ReplicatedUsing = OnRep_InterruptionState, VisibleAnywhere, BlueprintReadOnly, Category = "EGA|Interruption")
	EEGA_InterruptionSeverity ReplicatedInterruptionSeverity = EEGA_InterruptionSeverity::None;

	/** Replicated 1..3 dynamic follow-up quick options suggested by the NPC LLM on its most recent dialogue turn. */
	UPROPERTY(ReplicatedUsing = OnRep_SuggestedPlayerOptions, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Dialogue")
	TArray<FString> LastSuggestedPlayerOptions;

	/** When true (or when a host dialogue context hook is bound), buffers streamed speech chunks and emits ONE merged Multicast_BroadcastSpeechSentence per turn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Dialogue")
	bool bMergeSpeechChunksPerTurn = false;

	/** Native delegate fired whenever `ReplicatedEmbodiment` updates on Server or Client. */
	FOnEGAEmbodimentUpdated OnEmbodimentUpdated;

	/** Native delegate fired whenever `ReplicatedMotionStyle` updates on Server or Client. */
	FOnEGAMotionStyleUpdated OnMotionStyleUpdated;

	/** Native delegate fired when System 1 triggers an instant Pre-TTFT vocal filler. */
	FOnEGAVocalFillerTriggered OnVocalFillerTriggered;

	/** Native delegate fired when a streaming TTS Opus packet is received. */
	FOnEGATTSOpusPacketReceived OnTTSOpusPacketReceived;

	/** Native delegate fired when speech audio is interrupted/cancelled with fade-out. */
	FOnEGASpeechAudioCancelled OnSpeechAudioCancelled;

	/** Native delegate fired whenever `ReplicatedPosture` or `ReplicatedActiveSmartObjectId` updates on Server or Client. */
	FOnEGAPostureUpdated OnPostureUpdated;

	/** Native delegate fired whenever a spoken sentence chunk arrives via `Multicast_BroadcastSpeechSentence`. */
	FOnEGASpeechSentenceReceived OnSpeechSentenceReceived;

	/** Native delegate fired on Server whenever `DispatchIntentToStateTree` records & sends an intent event. */
	FOnEGAStateTreeIntentDispatched OnStateTreeIntentDispatched;

	/** Native delegate fired on Server when `TriggerProactiveActionFailureSpeak` completes NPC apology speech. */
	FOnEGAProactiveSpeechTriggered OnProactiveSpeechTriggered;

	/** Native delegate fired on Server & Clients whenever replicated combat escalation or incapacitation state changes. */
	FSimpleMulticastDelegate OnCombatStateChanged;

	/** Native delegate fired when System 0 interrupts an active dialogue turn (`Minor` or `Crisis`). */
	FEGA_OnDialogueInterruptedNative OnDialogueInterrupted;

	/** Native delegate fired on Server & Clients whenever `LastSuggestedPlayerOptions` updates after a turn. */
	FOnEGASuggestedPlayerOptionsUpdated OnSuggestedPlayerOptionsUpdated;

	/** Native delegate fired on Server & Clients when the NPC self-ends an active player dialogue (`b_end_conversation=true` or urgent locomotion/combat/enforcement tool). */
	FOnEGADialogueSelfEnded OnDialogueSelfEnded;

	/** Server-authoritative: releases active dialogue session, calls `DismissDialoguePresentation`, and multicasts `OnDialogueSelfEnded`. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "EmbodiedAgent|Dialogue")
	void TriggerDialogueSelfEndAuthoritative(AActor* InitiatorActor, bool bImmediateUrgent, const FString& Reason);

	/** Static host-world hook allowing host modules to inject live shop/backroom/morality lines into Slot 6 without plugin coupling. */
	static FOnEGAGatherGlobalDialogueContext& OnGatherGlobalDialogueContext();

	/** Static host-world hook allowing host modules to provide priority player-dialogue sovereignty skills (<=8 tool cap). */
	static FOnEGAGatherPlayerDialogueSkills& OnGatherPlayerDialogueSkills();

	/** Returns the latest LLM-suggested contextual quick-reply options (empty if none emitted). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Dialogue")
	const TArray<FString>& GetLastSuggestedPlayerOptions() const { return LastSuggestedPlayerOptions; }

	/** Server-authoritative setter for `LastSuggestedPlayerOptions` (sanitizes, caps to 3, broadcasts delegate). */
	void SetSuggestedPlayerOptionsAuthoritative(const TArray<FString>& InOptions);

	/** Returns the most recent System 1 jailbreak/injection score `[0..1]` for sovereignty tool guards. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Dialogue")
	float GetLastSystem1JailbreakScore() const { return LastSystem1JailbreakScore; }

	/** Sets the cached System 1 jailbreak score (also used by deterministic sovereignty unit/sim tests). */
	void SetLastSystem1JailbreakScore(float InScore) { LastSystem1JailbreakScore = FMath::Clamp(InScore, 0.0f, 1.0f); }

	/** Registers optional per-NPC priority sovereignty skills exposed ahead of generic universal tools during player dialogue. */
	void SetPlayerDialoguePrioritySkills(const TArray<const UEGA_SkillDataAsset*>& InSkills);

	/** Gathers effective mounted skills for player dialogue (prioritizing sovereignty skills + eligible candidates, strictly <=8 tools). */
	void GatherPlayerDialogueMountedSkills(TArray<const UEGA_SkillDataAsset*>& OutSkills) const;

	/** Gathers effective player-dialogue MCP tool signatures (<=8 cap, sovereignty tools prioritized before generic idle primitives). */
	void GatherPlayerDialogueToolSignatures(
		TArray<FEGA_MCPToolSignature>& OutTools,
		const UEGA_SkillDataAsset* ExtraTurnSkill = nullptr) const;

public:
	/** Returns true when this component has authoritative server write permission (`HasAuthority()` and not `NM_Client`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent")
	bool HasAgentAuthority() const;

	/** Optional authority override for deterministic headless unit tests verifying `NM_Client` rejection. */
	void SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride);

	/** Resolves effective non-empty `NPCId` (`NPCId` -> `CharacterCard->NPCId` -> owning Actor `GetFName()`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent")
	FName ResolveEffectiveNPCId() const;

	/**
	 * Resolves the anti-omniscience perceived subject key for live player dialogue (Master TDD v3.0 §9.3 & P1-2b):
	 * - Inspects `InitiatorActor` (`IEGA_AppearancePort`, `IGameplayTagAssetInterface`, actor tags) and falls back to
	 *   `UEGA_MCPBridgeSubsystem::GetAppearancePort()`.
	 * - Maps disguised interlocutors (`EGA.State.Disguised` or `EGA.Appearance.MaskHood`) onto the deterministic
	 *   `Disguised_<SortedTraits>` signature used by `UEGA_SensoryTranscriberComponent`; returns `CanonicalPlayerSubjectKey` when undisguised.
	 */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Identity")
	FName ResolveEffectiveDialogueSubjectKey(FName CanonicalPlayerSubjectKey, AActor* InitiatorActor = nullptr) const;

	// --------------------------------------------------------------------------------------------
	// Progressive Skill Mounting (`<= 8` Active MCP Tools Hard Cap)
	// --------------------------------------------------------------------------------------------

	/** Hot-mounts SmartObject station skills and optionally updates `CurrentLocationTag` (server-authoritative). */
	void MountSmartObjectSlotSkills(
		const TArray<const UEGA_SkillDataAsset*>& SlotSkills,
		FGameplayTag NewLocationTag = FGameplayTag());

	/** Convenience helper extracting and mounting progressive skills directly from a `USmartObjectDefinition` slot. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Skills")
	bool MountSkillsFromSmartObjectDefinition(const USmartObjectDefinition* Definition, int32 SlotIndex);

	/** Unmounts all temporary SmartObject slot skills and restores pre-mount `CurrentLocationTag` (server-authoritative). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Skills")
	void UnmountSmartObjectSlotSkills();

	// --------------------------------------------------------------------------------------------
	// Job / Shift Assignment Layer (Refactor 2 — Decoupled from Transient Work Action Execution)
	// --------------------------------------------------------------------------------------------

	/**
	 * Server-authoritative long-lived Job/Shift assignment binding a workstation and mounting its role skills
	 * (`AssignedJobSkills`) independently of transient StateTree `Work_OccupyStation` enter/exit posture cycles.
	 */
	void AssignJobStation(
		AActor* StationActor,
		const TArray<const UEGA_SkillDataAsset*>& JobSkills,
		FGameplayTag JobLocationTag = FGameplayTag());

	/**
	 * Server-authoritative off-shift skill release (unmounts `AssignedJobSkills` and restores location tag while
	 * preserving `AssignedWorkStationActor` as the remembered workplace for future shifts).
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Skills")
	void UnmountAssignedJobSkills();

	/**
	 * Server-authoritative complete Job/Shift clearance: unmounts `AssignedJobSkills`, restores location tag,
	 * and clears `AssignedWorkStationActor` (used when reassigning or removing an NPC's job permanently).
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Skills")
	void ClearJobStation(AActor* ExpectedStationActor = nullptr);

	/** Returns true when this NPC currently holds an active Job/Shift assignment with mounted role skills. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Skills")
	bool HasActiveJobShift() const { return bHasActiveJobShift && AssignedWorkStationActor.IsValid(); }

	/** Collects the NPC's currently mounted Job/Shift role skills (`AssignedJobSkills`). */
	void GatherAssignedJobSkills(TArray<const UEGA_SkillDataAsset*>& OutSkills) const;

	/** Collects deduplicated active skills (`InnateSkills` + `AssignedJobSkills` + `MountedSlotSkills` + `ActiveDynamicTurnSkills`). */
	void GatherActiveMountedSkills(TArray<const UEGA_SkillDataAsset*>& OutSkills) const;

	/** Registers a candidate `UEGA_SkillDataAsset` eligible for System 1 Slot 4 hot-mounting (server-authoritative). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Skills")
	void RegisterDynamicSkillCandidate(UEGA_SkillDataAsset* SkillAsset);

	/** Unregisters a candidate `UEGA_SkillDataAsset` from `DynamicSkillCandidates` (server-authoritative). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Skills")
	void UnregisterDynamicSkillCandidate(UEGA_SkillDataAsset* SkillAsset);

	/** Clears all `DynamicSkillCandidates` registered on this component (server-authoritative). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Skills")
	void ClearDynamicSkillCandidates();

	/** Collects deduplicated candidate skills from `DynamicSkillCandidates`. */
	void GatherCandidateDynamicSkills(TArray<const UEGA_SkillDataAsset*>& OutSkills) const;

	/** Temporarily mounts a System 1 matched dynamic skill for the active dialogue turn (server-authoritative). */
	void SetActiveDynamicTurnSkill(const UEGA_SkillDataAsset* SkillAsset);

	/** Clears all temporarily mounted System 1 dynamic turn skills (server-authoritative). */
	void ClearActiveDynamicTurnSkills();

	/** Turn-scoped dynamic skill registration preventing concurrent async turn clobbering (server-authoritative). */
	void SetActiveDynamicTurnSkillForTurn(const FGuid& TurnToken, const UEGA_SkillDataAsset* SkillAsset);

	/** Removes the turn-scoped dynamic skill associated with `TurnToken` (server-authoritative). */
	void ClearActiveDynamicTurnSkillForTurn(const FGuid& TurnToken);

	/** Collects deduplicated `FEGA_MCPToolSignature` entries capped strictly at `<= MaxActiveMCPTools` (`<= 8`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Skills")
	void GatherActiveToolSignatures(TArray<FEGA_MCPToolSignature>& OutTools) const;

	/** Collects deduplicated active tools including an optional turn-specific dynamic skill snapshot. */
	void GatherActiveToolSignaturesWithExtraSkill(TArray<FEGA_MCPToolSignature>& OutTools, const UEGA_SkillDataAsset* ExtraTurnSkill) const;

	// --------------------------------------------------------------------------------------------
	// Embodiment Replication & Speech Multicast
	// --------------------------------------------------------------------------------------------

	/** Returns the latest replicated embodiment state packet. */
	const FEGA_ReplicatedEmbodimentState& GetReplicatedEmbodiment() const { return ReplicatedEmbodiment; }

	/** Returns the replicated gaze/interlocutor actor safe to query on both server and `NM_Client`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Embodiment")
	AActor* GetReplicatedGazeTargetActor() const { return ReplicatedGazeTargetActor.Get(); }

	/** Server-authoritative embodiment updater incrementing `EmbodimentSequence` immediately before speech finishes. */
	void ApplyAuthoritativeEmbodimentState(
		EEGA_FaceEmotion FaceEmotion,
		EEGA_MicroLeakEmotion LeakEmotion,
		EEGA_GestureIntent Gesture,
		FName TargetSubjectKey);

	/**
	 * Server-authoritative speculative Pre-TTFT micro-expression leap triggered by System 1 before System 2 streams.
	 * Replicates `ReplicatedEmbodiment` immediately without locking `bEmbodimentCommitted`, allowing System 2
	 * `OnPreSpeechEmbodimentReady` to seamlessly override it once generated.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Embodiment")
	void ApplySpeculativePreTTFTEmbodiment(
		EEGA_FaceEmotion ReflexEmotion,
		EEGA_GestureIntent ReflexGesture,
		FName TargetSubjectKey);

	UFUNCTION()
	void OnRep_EmbodimentState();

	UFUNCTION()
	void OnRep_PostureState();

	UFUNCTION()
	void OnRep_MotionStyleState();

	UFUNCTION()
	void OnRep_CombatState();

	UFUNCTION()
	void OnRep_InterruptionState();

	// --------------------------------------------------------------------------------------------
	// System 0 Graded Interruption, Busy Brush-Off Gate & Combat LLM Suspension (EGA V2)
	// --------------------------------------------------------------------------------------------

	/**
	 * Server-authoritative combat & incapacitation state updater.
	 * Syncs `ActiveStateTags` (`State_InCombat`, `State_KnockedOut`, `State_PermanentlyDead`) & injured motion overlay,
	 * and immediately triggers an 80ms Crisis interruption when entering combat (`L2`/`L3`), `KnockedOut`, or `PermanentlyDead`.
	 */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "EGA|Combat")
	void SetCombatStateAuthoritative(EEGA_CombatEscalationLevel NewLevel, EEGA_CombatIncapacitationState NewIncapState);

	/** Returns true when NPC is in active combat (`L2`/`L3`) or incapacitated (`KnockedOut`/`PermanentlyDead`), mandating 0 LLM tokens. */
	UFUNCTION(BlueprintPure, Category = "EGA|Combat")
	bool IsCombatLLMInferenceSuspended() const;

	UFUNCTION(BlueprintPure, Category = "EGA|Combat")
	EEGA_CombatEscalationLevel GetCombatEscalationLevel() const { return ReplicatedCombatEscalationLevel; }

	UFUNCTION(BlueprintPure, Category = "EGA|Combat")
	EEGA_CombatIncapacitationState GetIncapacitationState() const { return ReplicatedIncapacitationState; }

	UFUNCTION(BlueprintPure, Category = "EGA|Interruption")
	EEGA_InterruptionSeverity GetInterruptionSeverity() const { return ReplicatedInterruptionSeverity; }

	UFUNCTION(BlueprintPure, Category = "EGA|Interruption")
	FGuid GetActiveDialogueTurnId() const { return ActiveDialogueTurnId; }

	/**
	 * Server-authoritative System 0 graded interruption:
	 * - Cancels in-flight `ActiveDialogueTurnId` + fades speech audio in `AudioFadeOutMs`.
	 * - `Minor`: startled bark + 2.5s auto-resume preserving dialogue session.
	 * - `Crisis`: clears dialogue session & non-crisis queue, marks `State_Panicked` (if not in combat), and emits crisis reaction if alive.
	 */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "EGA|Interruption")
	bool InterruptActiveDialogueTurn(
		EEGA_InterruptionSeverity Severity,
		AActor* StimulusActor,
		const FVector& StimulusLocation,
		const FString& StimulusSummary,
		float AudioFadeOutMs = 80.0f);

	/** Restores dialogue flow after a 2.5s `Minor` interruption pause without dropping the active dialogue session. */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "EGA|Interruption")
	void ResumeFromMinorInterruption();

	/**
	 * Evaluates whether a busy/fatigued peaceful NPC should keep working and deliver a concise brush-off
	 * instead of pausing their task for idle chit-chat (bypassed for high Respect/Fear or urgent keywords).
	 */
	UFUNCTION(BlueprintPure, Category = "EGA|Interruption")
	bool EvaluateBusyBrushOffDirective(FName SubjectKey, const FString& RawPlayerInput, FString& OutDirective) const;

	/** Returns the latest replicated dual-axis motion style state for host AnimGen/GASP adapters. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|MotionStyle")
	const FEGA_ReplicatedMotionStyleState& GetReplicatedMotionStyle() const { return ReplicatedMotionStyle; }

	/** Rebuilds & replicates dual-axis `ReplicatedMotionStyle` from Card Archetype, Mood, VitalNeeds, Gait, Posture & SmartObject state. */
	void SyncAuthoritativeMotionStyle(
		bool bInApproachingSmartObject = false,
		const FVector& InSmartObjectEntryLoc = FVector::ZeroVector,
		float InSmartObjectEntryYaw = 0.0f,
		FName InSmartObjectActionName = NAME_None);

	/** Updates NPC vital needs on authoritative server (clamped [0..1]) and refreshes Fatigued motion overlay. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Autonomy")
	void AdjustVitalNeedsAuthoritative(float DeltaHunger, float DeltaEnergy, float DeltaSocial, float DeltaFatigue, int32 DeltaGold = 0);

	/** Updates carried/equipped item on authoritative server and refreshes `EGA.AnimStyle.State.Carrying`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Embodiment")
	void SetCarriedItemAuthoritative(FName NewCarriedItemId);

	/** Broadcasts an unreliable <120ms System 1 vocal filler cue to nearby clients. */
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_TriggerPreTTFTVocalFiller(EEGA_VocalFillerKind FillerKind, EEGA_FaceEmotion EmotionHint);

	/** Broadcasts a compressed Opus TTS audio packet to nearby clients. */
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_ReceiveTTSOpusPacket(const FEGA_TTSOpusPacket& OpusPacket);

	/** Cancels active speech audio playback with short fade-out when interrupted. */
	UFUNCTION(NetMulticast, Reliable)
	void Multicast_CancelSpeechAudio(float FadeOutMs = 80.0f);

	/** Returns the replicated physical body posture (`Standing`, `Sitting`, `Sleeping`, `Crouching`, `Working`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Embodiment")
	EEGA_NPCPosture GetReplicatedPosture() const { return ReplicatedPosture; }

	/** Returns the replicated logical SmartObject ID currently occupied by this NPC (`NAME_None` if none). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Embodiment")
	FName GetReplicatedActiveSmartObjectId() const { return ReplicatedActiveSmartObjectId; }

	/** Server-authoritative body posture updater broadcasting `OnPostureUpdated`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Embodiment")
	void SetAuthoritativePosture(EEGA_NPCPosture NewPosture);

	/** Server-authoritative Walk / Run locomotion gait speed override (`Walk=180 cm/s`, `Run=480 cm/s`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Embodiment")
	void SetMovementGaitAuthoritative(EEGA_MovementGait Gait);

	/** Restores the owning character's baseline `MaxWalkSpeed` after a gait-overridden `MoveTo` step finishes. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Embodiment")
	void RestoreDefaultWalkSpeedAuthoritative();

	/** Binds an active UE 5.9 SmartObject claim on the server (auto-releasing any prior held claim first). */
	void BindActiveSmartObjectClaim(
		UEGA_SmartObjectAffordanceComponent* AffordanceComp,
		const FSmartObjectClaimHandle& ClaimHandle,
		EEGA_NPCPosture NewPosture);

	/** Releases the currently held UE 5.9 SmartObject slot via `MarkSlotAsFree` and restores `Standing` posture. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Embodiment")
	bool ReleaseActiveSmartObjectClaim();

	/** Scans nearby `UEGA_SmartObjectAffordanceComponent` props within `SearchRadiusCm` for Slot 6 prompt injection. */
	TArray<FString> GatherNearbySmartObjectAffordances(float SearchRadiusCm = 1800.0f, int32 MaxEntries = 8) const;

	/** Formats a concise human-readable current posture + occupied SmartObject status string for Slot 6. */
	FString FormatCurrentPostureSummary() const;

	/** Broadcasts a punctuation-sliced spoken sentence reliably to nearby clients for local TTS / subtitle playback. */
	UFUNCTION(NetMulticast, Reliable)
	void Multicast_BroadcastSpeechSentence(const FString& SentenceText, EEGA_FaceEmotion Emotion, uint32 TurnSequence);

	/** Broadcasts an NPC-initiated dialogue dismissal to clients so local dialogue UI closes cleanly without waiting for Esc. */
	UFUNCTION(NetMulticast, Reliable)
	void Multicast_NotifyDialogueSelfEnded(FName InNPCId, AActor* InInitiatorActor, bool bImmediateUrgent, const FString& Reason);

	// --------------------------------------------------------------------------------------------
	// Bidirectional StateTree Intent Dispatch, Brain Bridge & `@Depth 0` Action Failure Loop
	// --------------------------------------------------------------------------------------------

	/** Sets `DefaultStateTreeAsset` (typically configured in NPC character constructor/defaults). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void SetDefaultStateTreeAsset(TSoftObjectPtr<UStateTree> InDefaultStateTreeAsset);

	/** Overrides the active StateTree asset on this instance (`OverrideStateTreeAsset`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void SetStateTreeAssetOverride(TSoftObjectPtr<UStateTree> InStateTreeAsset);

	/** Resolves the effective StateTree soft reference (`OverrideStateTreeAsset` -> `DefaultStateTreeAsset` -> `/EmbodiedGameAgent/AI/ST_EGA_NPCMaster`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	TSoftObjectPtr<UStateTree> ResolveDefaultStateTreeAsset() const;

	/** Bidirectionally resolves sibling `UStateTreeComponent` on the Pawn OR `UStateTreeAIComponent` on its owning `AController`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	UStateTreeComponent* ResolveStateTreeComponent() const;

	/** Returns true when a resolved StateTree component exists and is actively running (not stopped or paused). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	bool HasActiveStateTree() const;

	/** Returns the deepest active StateTree leaf state name (live on server; replicated field on clients). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	FString GetActiveStateTreeStateDebugString() const;

	/** Server-authoritative refresher syncing `ReplicatedActiveStateTreeStateName` from `UStateTreeComponent`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void RefreshActiveStateTreeStateName();

	/** Server-authoritative setter invoked by StateTree evaluators/tasks to replicate the active leaf state name. */
	void SetReplicatedActiveStateTreeStateName(FName InStateName);

	/** Stores the latest intent tag + `FInstancedStruct` payload and sends `FStateTreeEvent` to Pawn or Controller `UStateTreeComponent`. */
	void DispatchIntentToStateTree(FGameplayTag EventTag, const FInstancedStruct& Payload);

	/** Server-authoritative physical failure reporter queueing `[ActionFailed: <ActionName>, Reason: <FailureReason>]` into `@Depth 0`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void ReportActionFailure(const FString& ActionName, const FString& FailureReason);

	/**
	 * Server-authoritative physical failure reporter that ALSO immediately runs a proactive NPC follow-up speech turn
	 * via `UEGA_HarnessWorldSubsystem` without waiting for another player message or incrementing repeat-spam counters.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	bool TriggerProactiveActionFailureSpeak(
		const FString& ActionName,
		const FString& FailureReason,
		AActor* TargetInterlocutorActor = nullptr,
		FName OverrideSubjectKey = NAME_None);

	/**
	 * Server-authoritative proactive completion follow-up turn triggered when ANY physical embodied `High_MCP_Command`
	 * ActionPlan completes cleanly (e.g. `Fetch_Ale` after unlocking cellar door, `UseSmartObject`, `MoveTo`, `TalkToNPC`,
	 * or external `IEGA_MCPToolHandlerPort` physical plans). Injects `[ActionSucceeded: ...]` at `@Depth 0` and forbids
	 * redundant tool re-invocation (`mcp_tool_call="none"`).
	 */
	bool TriggerProactiveActionCompletionSpeak(
		const FString& ActionName,
		const FString& OutcomeSummary,
		AActor* TargetInterlocutorActor = nullptr,
		FName OverrideSubjectKey = NAME_None);

	/** Returns the spoken text produced by the most recent proactive action-failure follow-up turn. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	const FString& GetLastProactiveSpeechText() const { return LastProactiveSpeechText; }

	/** Updates authoritative active dialogue interlocutor tracking and replicated gaze target. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void SetActiveDialogueSession(AActor* InterlocutorActor, FName EffectiveSubjectKey, bool bPauseActionPlan = true);

	/** Clears authoritative active dialogue tracking when the player departs or closes conversation. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void ClearActiveDialogueSession(AActor* ExpectedInterlocutorActor = nullptr);

	/** Returns true while an active dialogue turn/session with an interlocutor is open. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	bool IsInActiveDialogue() const { return bInActiveDialogueSession; }

	/** Returns the current dialogue interlocutor actor (if any). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	AActor* GetDialogueInterlocutorActor() const { return ActiveDialogueInterlocutorActor.Get(); }

	/** Returns the perceived `SubjectKey` of the active dialogue interlocutor. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	FName GetActiveDialogueSubjectKey() const { return ActiveDialogueSubjectKey; }

	/** Updates the most recently resolved subject/intent target actor (and replicated gaze target when authoritative). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void SetCurrentSubjectTargetActor(AActor* InTargetActor, FName InSubjectKey = NAME_None);

	/** Resolves the most relevant subject/interlocutor/threat target actor for StateTree tasks and evaluators. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	AActor* GetCurrentSubjectTargetActor() const;

	/** Updates the most recently perceived hostile threat actor from AI Perception or sensory transcription. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void SetLastPerceivedThreatActor(AActor* ThreatActor, bool bVisible = true, FName ThreatSubjectKey = NAME_None);

	/** Clears the tracked threat actor once threat leaves awareness/dies (and clears sticky `State_Panicked` if calm). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void ClearPerceivedThreatActor();

	/** Returns the tracked threat actor (nullptr if none). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	AActor* GetThreatActor() const { return LastPerceivedThreatActor.Get(); }

	/** Returns the perceived subject key associated with the currently tracked threat actor (if any). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	FName GetLastPerceivedThreatSubjectKey() const { return LastPerceivedThreatSubjectKey; }

	/** Returns true when a threat actor is both valid and currently marked visible/sensed. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	bool IsThreatVisible() const { return bHasVisibleThreat && LastPerceivedThreatActor.IsValid(); }

	/** Clears sticky `EGA.State.Panicked` tag on authoritative server when no visible threat remains. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void ClearPanickedStateIfCalm();

	/** Binds or clears the SmartObject workstation actor assigned to this NPC for daily work loops. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void SetAssignedWorkStationActor(AActor* StationActor);

	/** Returns the assigned SmartObject workstation actor (if any). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	AActor* GetAssignedWorkStationActor() const { return AssignedWorkStationActor.Get(); }

	/** Returns the replicated cached attitude snapshot safe on Server & `NM_Client` (zero SQLite overhead). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Attitude")
	const FEGA_ReplicatedAttitudeSnapshot& GetReplicatedAttitudeSnapshot() const { return ReplicatedAttitudeSnapshot; }

	/** Refreshes `ReplicatedAttitudeSnapshot` from SQLite on Server (throttled unless `bForceRefresh == true`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Attitude")
	bool RefreshCachedAttitudeSnapshot(FName OverrideSubjectKey = NAME_None, bool bForceRefresh = false);

	/** Marks the cached attitude snapshot dirty so the next read refreshes immediately from SQLite. */
	void InvalidateCachedAttitudeSnapshot();

	/**
	 * Queries cached SQLite relation scores (`Fear/Respect/Disgust`) and active quarantine status (`bOutIsIgnored`)
	 * for `SubjectKey` (or visible threat / active interlocutor / default player when `NAME_None`).
	 */
	bool QueryCachedSubjectAttitude(
		FName SubjectKey,
		FEGA_NPCSubjectRelationRow& OutRelation,
		bool& bOutIsIgnored,
		bool bUseThrottledCache = false) const;

	/** Queries the persistent autonomous sleep-rumination goal (`EGA.Goal.*`) from `UEGA_MemorySubsystem`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	FGameplayTag QueryAutonomousGoalTag() const;

	/** Executes/finalizes the NPC's autonomous tomorrow goal (`Profile.TomorrowAutonomousGoalTag`) and resets it to `EGA.Goal.Idle`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	bool CompleteAutonomousTomorrowGoal(FGameplayTag& OutCompletedGoalTag);

	// --------------------------------------------------------------------------------------------
	// Pauseable / Resumable 3-Slot Action Plan Queue (Refactors 1 & 3)
	// --------------------------------------------------------------------------------------------

	/** Hard upper capacity of the lightweight Action Plan Queue (`3` slots: active + up to 2 pending). */
	static constexpr int32 MaxActionQueueCapacity = 3;

	/**
	 * Server-authoritative Action Plan enqueue:
	 * - `High_MCP_Command`: clears stale/lower-priority plans and preempts immediately.
	 * - `Normal_TomorrowGoal` / `Low_Routine`: enqueues in priority order within `MaxActionQueueCapacity` (3).
	 */
	bool EnqueueActionPlan(const FEGA_QueuedActionPlan& InPlan, bool bSendStateTreeEvent = true);

	/** Pauses the front plan without discarding its `CurrentStepIndex` (only pauses plans below `High_MCP_Command`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|ActionQueue")
	bool PauseActiveActionPlan();

	/** Resumes a paused front plan from its saved `CurrentStepIndex` and notifies StateTree if requested. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|ActionQueue")
	bool ResumePausedActionPlan(bool bSendStateTreeEvent = true);

	/** Returns true when the queue holds a non-paused plan with remaining steps ready for `State_ExecuteActionPlan`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|ActionQueue")
	bool HasExecutableActionPlan() const;

	/** Returns true when the front plan is currently paused (e.g. `Normal_TomorrowGoal` paused during dialogue). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|ActionQueue")
	bool HasPausedActionPlan() const;

	/** Returns true when the front plan is an unpaused `High_MCP_Command` that dialogue should NOT preempt. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|ActionQueue")
	bool HasRunningHighPriorityActionPlan() const;

	/** Returns current number of queued Action Plans (`0..3`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|ActionQueue")
	int32 GetActionPlanQueueNum() const { return ActionPlanQueue.Num(); }

	/** Read-only access to the front Action Plan (`nullptr` if queue is empty). */
	const FEGA_QueuedActionPlan* GetActiveActionPlan() const { return ActionPlanQueue.IsEmpty() ? nullptr : &ActionPlanQueue[0]; }

	/** Mutable access to the front Action Plan for `FEGA_StateTreeTask_ExecuteActionQueue` step advancement. */
	FEGA_QueuedActionPlan* GetMutableActiveActionPlan() { return ActionPlanQueue.IsEmpty() ? nullptr : &ActionPlanQueue[0]; }

	/** Pops the completed front Action Plan and syncs replicated diagnostics (server-authoritative). */
	void CompleteActiveActionPlan();

	/** Records physical failure reason, pops the failed front Action Plan, and syncs diagnostics (server-authoritative). */
	void FailActiveActionPlan(const FString& Reason);

	/** Empties all queued Action Plans (server-authoritative). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|ActionQueue")
	void ClearActionPlanQueue();

	/** Records completion of a LOD 2 social gossip walk and arms a cooldown so NPCs do not gossip-loop continuously. */
	void MarkGossipWalkCompleted(double CurrentWorldSeconds, float CooldownSeconds = 12.0f);

	/** Returns true while the per-NPC LOD 2 gossip walk cooldown is still active. */
	bool IsGossipWalkOnCooldown(double CurrentWorldSeconds) const;

	/** Arms a short retry cooldown when a TomorrowGoal plan fails or cannot enqueue so Utility never tight-loops. */
	void MarkTomorrowGoalRetryCooldown(double CurrentWorldSeconds, float CooldownSeconds = 5.0f);

	/** Returns true while the TomorrowGoal retry cooldown is still active. */
	bool IsTomorrowGoalOnRetryCooldown(double CurrentWorldSeconds) const;

	/** Reads or updates the throttled peer-availability cache used by `FEGA_StateTreeConsideration_DailyLifeUtility`. */
	bool TryGetCachedGossipPeerAvailable(double CurrentWorldSeconds, bool& bOutHasPeer) const;
	void CacheGossipPeerAvailable(double CurrentWorldSeconds, bool bInHasPeer, float CacheDurationSeconds = 1.0f) const;

	/** Configures autonomous LOD 2 `SocialGossipWalk` spatial tether so NPCs stay within their designated zone. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Autonomy")
	void SetAutonomousGossipZoneConstraint(
		const FVector& InHomeLocation,
		float InMaxRadiusCm,
		bool bInAllowGossipWalk = true,
		bool bInRestrictToSameLocationTag = false);

	/** Returns true when this NPC is allowed to initiate autonomous `SocialGossipWalk`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Autonomy")
	bool IsAutonomousGossipWalkAllowed() const { return bAllowAutonomousGossipWalk; }

	/** Returns the autonomous gossip home tether radius in cm (`0.0f` = unbounded). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Autonomy")
	float GetAutonomousGossipHomeRadiusCm() const { return AutonomousGossipHomeRadiusCm; }

	/** Returns true when autonomous gossip peers must share `CurrentLocationTag`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Autonomy")
	bool ShouldRestrictGossipPeersToSameLocationTag() const { return bRestrictGossipPeersToSameLocationTag; }

	/** Returns the anchor location for autonomous gossip radius checks (captured on BeginPlay or explicitly configured). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Autonomy")
	FVector GetAutonomousHomeLocation() const;

	/** Caches concrete physical failure details (`ActionName`, `FailureReason`) on authoritative server. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void SetLastPhysicalFailureDetails(const FString& ActionName, const FString& FailureReason);

	/** Returns the last cached physical failure action name (e.g. `Fetch_Ale`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	const FString& GetLastPhysicalFailureActionName() const { return LastPhysicalFailureActionName; }

	/** Returns the last cached physical failure reason (e.g. `Cellar_Door_Locked`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	const FString& GetLastPhysicalFailureReason() const { return LastPhysicalFailureReason; }

	// --------------------------------------------------------------------------------------------
	// Worldview-Agnostic Persistent ActiveGoals Stack (Round 12)
	// --------------------------------------------------------------------------------------------

	static constexpr int32 MaxActiveGoals = 4;

	/** Persistent multi-stage goal stack (max 4 entries) surviving across movement/errand legs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Goals")
	TArray<FEGA_ActiveGoalEntry> ActiveGoals;

	/** Creates or updates an entry in `ActiveGoals` by `GoalId` (enforcing `MaxActiveGoals = 4`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Goals")
	bool UpsertActiveGoal(const FEGA_ActiveGoalEntry& InGoal);

	/** Marks an existing `ActiveGoals` entry as `Completed` or `Failed` with an optional progress note. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Goals")
	bool CompleteOrFailActiveGoal(FName GoalId, EEGA_ActiveGoalStatus TerminalStatus, const FString& FinalNote = TEXT(""));

	/** Returns true when this agent has at least one open (`Active` or `ReturningToReport`) goal. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Goals")
	bool HasActiveOpenGoals() const;

	/** Outputs the highest-priority open goal (returns false if none are open). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Goals")
	bool GetHighestPriorityOpenGoal(FEGA_ActiveGoalEntry& OutGoal) const;

	/** Formats open `ActiveGoals` into a concise single-block summary for ReAct / Slot 5-6 prompt injection. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Goals")
	FString FormatActiveGoalsCompact() const;

	// --------------------------------------------------------------------------------------------
	// EGA v4 First-Class Harness-Grade Task Graph & Physical StateTree Bridge (Layer 2 -> Layer 3)
	// --------------------------------------------------------------------------------------------

	static constexpr int32 MaxActiveAgentTasks = 6;
	static constexpr float MaxAwaitingDeliberationSeconds = 25.0f;

	/** First-class persistent multi-stage task graph replacing ad-hoc goals while keeping `ActiveGoals` shims synced. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Tasks")
	TArray<FEGA_AgentTask> ActiveAgentTasks;

	/**
	 * Creates or updates a first-class `FEGA_AgentTask` by `TaskId` (enforcing `MaxActiveAgentTasks = 6`).
	 * Strictly preserves existing `PrincipalEntityId` on partial updates unless `bAllowClearPrincipal == true`.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Tasks")
	bool CreateOrUpdateAgentTask(const FEGA_AgentTask& InTask, bool bAllowClearPrincipal = false);

	/** Transitions an existing `FEGA_AgentTask` to a terminal state (`Completed`, `Failed`, or `Abandoned`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Tasks")
	bool CompleteOrAbandonAgentTask(
		const FString& TaskId,
		EEGA_AgentTaskStatus TerminalStatus,
		const FString& ResolutionNote = TEXT(""));

	/** EGA v4.1: Finds a task linked 1:1 to `ExternalQuestId` (open tasks only unless `bIncludeTerminal == true`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Tasks")
	bool FindAgentTaskByExternalQuestId(
		const FGuid& ExternalQuestId,
		FEGA_AgentTask& OutTask,
		bool bIncludeTerminal = false) const;

	/** EGA v4.1: Resolves (`Completed`/`Failed`/`Abandoned`) any open task linked to `ExternalQuestId`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Tasks")
	bool RemoveOrResolveTaskByExternalQuestId(
		const FGuid& ExternalQuestId,
		EEGA_AgentTaskStatus TerminalStatus = EEGA_AgentTaskStatus::Completed,
		const FString& ResolutionNote = TEXT(""));

	/** Marks an open task `Blocked` with `InBlockedReason` and optionally triggers an immediate 0ms ReAct replan wake. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Tasks")
	bool MarkTaskBlocked(const FString& TaskId, const FString& InBlockedReason, bool bTriggerImmediateWake = true);

	/** Advances or marks failed an individual `FEGA_TaskSubStep`; auto-marks parent task `Blocked` when `RetryCount >= 2`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Tasks")
	bool AdvanceOrFailTaskSubStep(
		const FString& TaskId,
		const FString& StepId,
		bool bSucceeded,
		const FString& FailureReason = TEXT(""));

	/** Returns open (or all if `bIncludeTerminal`) `FEGA_AgentTask` entries sorted by descending `Priority01`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Tasks")
	TArray<FEGA_AgentTask> GetActiveAgentTasks(bool bIncludeTerminal = false) const;

	/** Returns true when this agent has at least one open `FEGA_AgentTask` (or legacy open `ActiveGoal`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Tasks")
	bool HasOpenAgentTasks() const;

	/** Outputs the highest-priority open `FEGA_AgentTask` (returns false if none are open). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Tasks")
	bool GetHighestPriorityOpenTask(FEGA_AgentTask& OutTask) const;

	/** Formats open `FEGA_AgentTask` entries into a compact `<= MaxChars` `[ActiveTasks]` prompt block (Player/Peer/Autonomous). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Tasks")
	FString FormatCompactActiveTasksPrompt(int32 MaxChars = 350) const;

	/**
	 * Zero-LLM C++ runtime invariant watcher (~1Hz): checks every open task for target incapacitation, expired deadline,
	 * or max sub-step retries (`>= 2`), transitioning violated tasks to `Blocked` and firing an immediate 0ms wake!
	 * Returns number of newly blocked tasks.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Tasks")
	int32 EvaluateTaskInvariants(double CurrentSimTimeHours);

	/** Exports current `ActiveAgentTasks` for additive `UEGA_MemorySaveGame` serialization. */
	void ExportTasksForSaveGame(TArray<FEGA_AgentTask>& OutTasks) const;

	/** Restores persisted `ActiveAgentTasks` from `UEGA_MemorySaveGame` and re-syncs legacy `ActiveGoals` shims. */
	void RestoreTasksFromSaveGame(const TArray<FEGA_AgentTask>& InTasks);

	// --------------------------------------------------------------------------------------------
	// EGA v5: Authoritative Receipt Verification & Zero-LLM Procedural Learned Routines (cap 8/NPC)
	// --------------------------------------------------------------------------------------------

	static constexpr int32 MaxLearnedRoutinesPerNPC = 8;

	/**
	 * Matches an authoritative `FEGA_WorldActionReceipt` idempotently (`ConsumedReceiptIds`) against all open tasks'
	 * `CompletionPredicate`s, incrementing `FulfilledQuantity`, completing newly satisfied tasks, and distilling routines.
	 */
	bool TryApplyWorldReceiptToTasks(
		const FEGA_WorldActionReceipt& Receipt,
		TArray<FString>& OutCompletedTaskIds);

	/** Distills a receipt-verified multi-step completed task into `LearnedRoutines` (deduped by signature, LRU cap 8). */
	bool DistillLearnedRoutineFromTask(const FEGA_AgentTask& CompletedTask);

	/**
	 * Attempts zero-LLM HTN replay of a matching distilled `FEGA_LearnedRoutine` after verifying live preconditions
	 * (station exists, non-closed, authorized/owner, target alive). Returns false with `OutFallbackReason` on failure.
	 */
	bool TryReplayLearnedRoutineZeroLLM(
		FName TriggerGoalOrNeedTag,
		FName TargetEntityOrStationId,
		FString& OutReplayedTaskId,
		FString& OutFallbackReason);

	/** Returns all distilled `FEGA_LearnedRoutine` entries currently held by this NPC. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Routines")
	TArray<FEGA_LearnedRoutine> GetLearnedRoutines() const { return LearnedRoutines; }

	/** Exports `LearnedRoutines` for SaveGame v3 persistence. */
	void ExportLearnedRoutinesForSaveGame(TArray<FEGA_LearnedRoutine>& OutRoutines) const;

	/** Restores `LearnedRoutines` from SaveGame v3 cleanly. */
	void RestoreLearnedRoutinesFromSaveGame(const TArray<FEGA_LearnedRoutine>& InRoutines);

	/** Enters or clears `State_AwaitingDeliberation` hold-in-place flag (bounded by `MaxAwaitingDeliberationSeconds = 25s`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void SetAwaitingDeliberation(bool bNewAwaiting, const FString& Reason = TEXT(""));

	/** Returns true while awaiting an async ReAct turn or immediate arrival checkpoint wake (auto-clears after 25s watchdog). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	bool IsAwaitingDeliberation() const;

	/** Sets/clears `bShouldYieldDialogueForTask` so `State_ActiveDialogue` immediately releases on outbound task departure. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void RequestYieldDialogueForTask(bool bNewYield);

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	bool ShouldYieldDialogueForTask() const { return bShouldYieldDialogueForTask; }

	/** Returns true when this NPC is currently participating in an active `PeerDialogue` session on `UEGA_HarnessWorldSubsystem`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	bool IsInPeerDialogueSession() const;

	/** EGA v4.1: Updates authoritative dialogue presentation mode/pause flags on server for `SDQ` conversation control tools. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|StateTree")
	void SetActiveDialogueModeFlagsAuthoritative(bool bNewBlockingMode, bool bNewPaused);

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	bool IsActiveDialogueBlockingMode() const { return bActiveDialogueBlockingMode; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|StateTree")
	bool IsActiveDialoguePaused() const { return bActiveDialoguePaused; }

	/** Native delegate fired when this agent immediately releases conversation lock while keeping its final speech bubble visible. */
	TMulticastDelegate<void(AActor* /*SpeakerActor*/, AActor* /*InterlocutorActor*/, const FString& /*FinalSpeechText*/, float /*BubbleHoldSeconds*/)> OnConversationReleaseRequested;

	// --------------------------------------------------------------------------------------------
	// Server-Authoritative Player Dialogue Turn Entry
	// --------------------------------------------------------------------------------------------

	/**
	 * Server-authoritative dialogue orchestrator:
	 * 1. Submits turn to `UEGA_HarnessWorldSubsystem::SubmitPlayerDialogueTurn` with active mounted skills.
	 * 2. Immediately updates `ReplicatedEmbodiment` (`++EmbodimentSequence`) on `OnPreSpeechEmbodimentReady` BEFORE speech completes!
	 * 3. Multicasts each punctuation-sliced sentence on `OnSpeechSentenceChunk`.
	 * 4. Arbitrates non-empty `McpToolCall` through `UEGA_MCPBridgeSubsystem::ExecuteToolCallAuthoritative` and dispatches approved
	 *    intents to `DispatchIntentToStateTree`, updating `CallingPlayerDialogueComp`'s owner-only session state.
	 */
	EEGA_HarnessTurnStatus HandleServerPlayerDialogue(
		FName SubjectKey,
		const FString& RawPlayerInput,
		AActor* InitiatorActor = nullptr,
		UEGA_PlayerDialogueComponent* CallingPlayerDialogueComp = nullptr,
		FEGA_HarnessTurnResult* OutTurnResult = nullptr);

	/**
	 * Server-authoritative dialogue departure handler (Master TDD v3.0 §6.4 & P0-3b):
	 * Resolves `EffectiveSubjectKey` via `ResolveEffectiveDialogueSubjectKey` and dispatches
	 * `UEGA_HarnessWorldSubsystem::EndPlayerDialogueSession` so conversational impressions & episodic updates persist to SQLite.
	 */
	bool EndServerPlayerDialogue(
		FName RawPlayerSubjectKey,
		AActor* InitiatorActor = nullptr,
		FGuid* OutConsolidationReqId = nullptr);

private:
	UFUNCTION()
	void OnRep_SuggestedPlayerOptions();

	FEGA_PerceivedSubjectIdentity ResolveInterlocutorPerceivedIdentity(
		FName CanonicalPlayerSubjectKey,
		AActor* InitiatorActor) const;
	void HandleBridgeIntentApproved(FName ApprovedNPCId, FGameplayTag EventTag, const FInstancedStruct& Payload);
	FName ResolveDefaultAttitudeSubjectKey(FName ExplicitSubjectKey) const;
	double ResolveCurrentWorldTimeSeconds() const;
	void SyncReplicatedActionQueueTelemetry();
	void SendActionPlanExecuteEventToStateTree(const FInstancedStruct& OptionalPayload);
	FString FormatOpenCommitmentsSummary(FName EffectiveNPCId) const;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<const UEGA_SkillDataAsset>> PlayerDialoguePrioritySkills;

	float LastSystem1JailbreakScore = 0.0f;

	UPROPERTY(Transient)
	TArray<TObjectPtr<const UEGA_SkillDataAsset>> AssignedJobSkills;

	UPROPERTY(Transient)
	TArray<TObjectPtr<const UEGA_SkillDataAsset>> MountedSlotSkills;

	UPROPERTY(Transient)
	TArray<TObjectPtr<const UEGA_SkillDataAsset>> ActiveDynamicTurnSkills;

	TMap<FGuid, TWeakObjectPtr<const UEGA_SkillDataAsset>> DynamicTurnSkillsByToken;

	UPROPERTY(Transient, meta = (Categories = "EGA.Location"))
	FGameplayTag SavedLocationTagBeforeJob;

	UPROPERTY(Transient, meta = (Categories = "EGA.Location"))
	FGameplayTag SavedLocationTagBeforeMount;

	bool bOverrodeLocationTagOnJob = false;
	bool bHasActiveJobShift = false;
	bool bOverrodeLocationTagOnMount = false;

	UPROPERTY(Transient)
	TArray<FEGA_QueuedActionPlan> ActionPlanQueue;

	double GossipWalkCooldownUntilWorldSeconds = -1.0;
	double TomorrowGoalRetryCooldownUntilWorldSeconds = -1.0;
	mutable double CachedGossipPeerValidUntilWorldSeconds = -1.0;
	mutable bool bCachedGossipPeerAvailable = false;

	mutable double LastAttitudeRefreshWorldSeconds = -1000.0;
	mutable FName LastAttitudeRefreshSubjectKey = NAME_None;
	mutable FEGA_ReplicatedAttitudeSnapshot LocalCachedAttitudeSnapshot;
	mutable bool bAttitudeCacheValid = false;

	bool bSuppressMCPBridgeDelegateEcho = false;
	bool bInActiveDialogueSession = false;
	bool bHasVisibleThreat = false;
	bool bHasAutonomousHomeLocation = false;
	FVector AutonomousHomeLocation = FVector::ZeroVector;

	FName ActiveDialogueSubjectKey = NAME_None;
	FName LastDispatchedTargetSubjectKey = NAME_None;
	FName LastPerceivedThreatSubjectKey = NAME_None;
	FString LastPhysicalFailureActionName;
	FString LastPhysicalFailureReason;
	FString LastProactiveSpeechText;

	TWeakObjectPtr<AActor> ActiveDialogueInterlocutorActor;
	TWeakObjectPtr<AActor> LastDispatchedTargetActor;
	TWeakObjectPtr<AActor> LastPerceivedThreatActor;
	TWeakObjectPtr<AActor> AssignedWorkStationActor;
	TWeakObjectPtr<UEGA_SmartObjectAffordanceComponent> ActiveSmartObjectAffordance;
	FSmartObjectClaimHandle ActiveSmartObjectClaimHandle;
	bool bHasSavedBaselineWalkSpeed = false;
	float SavedBaselineWalkSpeed = 300.0f;

	FDelegateHandle MCPBridgeApprovedHandle;
	FGuid ActiveDialogueTurnId;
	FTimerHandle MinorInterruptResumeTimerHandle;
	bool bHasMinorInterruptPendingResume = false;
	TWeakObjectPtr<AActor> PreMinorInterruptGazeTarget;
	TOptional<bool> AuthorityOverrideForTesting;

	// EGA v4 physical StateTree hold-in-place deliberation state (watchdog-bounded <= 25s) & task invariant ticker
	mutable bool bIsAwaitingDeliberation = false;
	mutable double AwaitingDeliberationStartWorldSeconds = -1.0;
	FString AwaitingDeliberationReason;
	bool bShouldYieldDialogueForTask = false;
	bool bActiveDialogueBlockingMode = false;
	bool bActiveDialoguePaused = false;
	bool bSuppressDialogueEndOpenTaskWake = false;
	float TaskInvariantAccumulatedSeconds = 0.0f;

	/** EGA v5 distilled zero-LLM procedural routines (LRU capped at `MaxLearnedRoutinesPerNPC = 8`). */
	UPROPERTY(Transient)
	TArray<FEGA_LearnedRoutine> LearnedRoutines;
};
