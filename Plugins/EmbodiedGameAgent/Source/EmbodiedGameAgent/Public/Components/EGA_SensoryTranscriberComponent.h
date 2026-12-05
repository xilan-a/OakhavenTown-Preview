// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Misc/Optional.h"
#include "Ports/EGA_CorePorts.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "UObject/ScriptInterface.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "EGA_SensoryTranscriberComponent.generated.h"

class AActor;
class UEGA_MemorySubsystem;
struct FEGA_FeatureConfig;

/**
 * Anti-omniscience perceived subject identity resolved at observation time (Master TDD v3.0 §3.1 & §9.3).
 *
 * CRITICAL ANTI-OMNISCIENCE INVARIANT:
 * When the observed actor wears `EGA.State.Disguised`, `EGA.Appearance.MaskHood`, or `IEGA_AppearancePort::IsCurrentlyDisguised()`,
 * `PerceivedSubjectKey` MUST NEVER expose the culprit's true `PlayerNetId` / internal actor ID; instead it binds to a deterministic
 * sorted appearance signature key (e.g. `"Disguised_MaskHood_RedCloak"`).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_PerceivedSubjectIdentity
{
	GENERATED_BODY()

	/** Perceived subject key written to memory (`Disguised_<SortedTraits>` when concealed, or `TrueSubjectId` when unconcealed). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sensory")
	FName PerceivedSubjectKey = NAME_None;

	/** Visible `EGA.Appearance.*` tags captured at observation time. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sensory", meta = (Categories = "EGA.Appearance"))
	FGameplayTagContainer ObservableAppearanceTags;

	/** Deterministic sorted `"+"`-joined appearance signature key for `Region_Epithets` lookup. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sensory")
	FString AppearanceSignatureKey;

	/** True when baseline identity was concealed behind a mask/hood or active disguise state. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EGA|Sensory")
	bool bIsIdentityConcealed = false;
};

/** Fired on the authoritative Server whenever a new `FEGA_PhysicalEventAtom` is transcribed by `UEGA_SensoryTranscriberComponent`. */
DECLARE_MULTICAST_DELEGATE_OneParam(
	FOnEGAPhysicalAtomTranscribed,
	const FEGA_PhysicalEventAtom& /*TranscribedAtom*/);

/**
 * Server-authoritative Symbolic Sensory Transcriber Component (Master TDD v3.0 §3.1, §6.3, §6.4, §9.3 & §9.4).
 *
 * Responsibilities:
 * 1. Transcribes world actions into zero-render-overhead `FEGA_PhysicalEventAtom` records gated by `HasSensoryAuthority()`
 *    and Zero-Fake-Switch toggles (`bEnableEmergentAgentEngine && bEnableSymbolicPerception`).
 * 2. Enforces TDD §9.3 Anti-Omniscience Disguise Isolation (`ResolvePerceivedSubjectIdentity`): masked/disguised culprits
 *    are recorded under deterministic appearance keys (`"Disguised_MaskHood_RedCloak"`) rather than true `PlayerNetId`.
 * 3. Separates live witnessing (`TranscribeWitnessedEvent` -> `FirstHandWitnessed = 1.0f`, `LethalAttack = 95.0f` locked)
 *    from aftermath discovery (`TranscribeDiscoveredCorpseOrScene` -> `CorpseOrSceneDiscovered = 0.85f`, `SubjectKey = NAME_None`).
 * 4. Inspects held courtroom evidence via `IEGA_InventoryPort` (`TranscribePresentedEvidence` -> `EGA.Verb.PresentEvidence`).
 */
UCLASS(ClassGroup = (EmbodiedAgent), meta = (BlueprintSpawnableComponent))
class EMBODIEDGAMEAGENT_API UEGA_SensoryTranscriberComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEGA_SensoryTranscriberComponent();

	/** Optional explicit observer NPC identifier (falls back to sibling `UEGA_AgentComponent` or owning Actor `GetFName()`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Sensory")
	FName ObserverNPCId = NAME_None;

	/** Fallback geographic location tag used when an incoming sensory transcription call omits `LocationTag`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Sensory", meta = (Categories = "EGA.Location"))
	FGameplayTag DefaultLocationTag;

	/** Bounded ring capacity of recent `FEGA_PhysicalEventAtom` snapshots retained for Harness Slot #5 context injection. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Sensory", meta = (ClampMin = "1", ClampMax = "64"))
	int32 MaxRecentPerceptionAtoms = 16;

	/** Optional time/weather hexagonal port supplying authoritative `DayIndex` when callers pass `WorldDayIndex <= 0`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Sensory")
	TScriptInterface<IEGA_TimeWeatherPort> TimeWeatherPort;

	/** Broadcast on Server whenever a physical sensory atom is transcribed. */
	FOnEGAPhysicalAtomTranscribed OnPhysicalAtomTranscribed;

public:
	// --------------------------------------------------------------------------------------------
	// Authority, Zero-Fake-Switch Gates & Identity Helpers
	// --------------------------------------------------------------------------------------------

	/** Returns true when running with authoritative server permissions (`World->GetNetMode() != NM_Client` and `Owner->HasAuthority()`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Sensory")
	bool HasSensoryAuthority() const;

	/** Optional authority override for deterministic headless unit tests verifying `NM_Client` mutation rejection. */
	void SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride);

	/** Optional explicit `UEGA_MemorySubsystem` binding for standalone unit tests without an owning `AActor` world chain. */
	void SetMemorySubsystemOverride(UEGA_MemorySubsystem* InMemorySubsystem);

	/** Returns true when `CoreAndTier.bEnableEmergentAgentEngine && SensoryAndAntiAbuse.bEnableSymbolicPerception` are active. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Sensory")
	bool IsSymbolicPerceptionEnabled() const;

	static bool IsSymbolicPerceptionEnabledForConfig(const FEGA_FeatureConfig& Config);

	/** Zero-Fake-Switch gate for optional native microphone audio input routing. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Sensory")
	bool IsMultimodalAudioInputEnabled() const;

	static bool IsMultimodalAudioInputEnabledForConfig(const FEGA_FeatureConfig& Config);

	/** Zero-Fake-Switch gate for optional 384x384 on-demand vision inspection snapshots. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Sensory")
	bool IsOnDemandVisionSnapshotEnabled() const;

	static bool IsOnDemandVisionSnapshotEnabledForConfig(const FEGA_FeatureConfig& Config);

	/** Resolves effective observer `NPCId` (`ObserverNPCId` -> sibling `UEGA_AgentComponent` -> owning Actor `GetFName()`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Sensory")
	FName ResolveObserverNPCId() const;

	/** Resolves defaultinitial importance in `[0, 100]` for a physical `EGA.Verb.*` tag (`Verb.LethalAttack` -> `95.0f`). */
	static float ComputeDefaultImportanceForVerb(FGameplayTag VerbTag);

	/** Builds a canonical symbolic `EventId` enabling O(1) witness-vs-corpse-vs-gossip overlap matching on the same incident. */
	static FString BuildCanonicalEventId(
		FGameplayTag VerbTag,
		FName TargetId,
		FGameplayTag TargetStateTag,
		FGameplayTag LocationTag,
		int32 WorldDayIndex);

	// --------------------------------------------------------------------------------------------
	// Disguise-Aware Anti-Omniscience Subject Key Resolver (TDD §9.3)
	// --------------------------------------------------------------------------------------------

	/** Builds deterministic `"Disguised_<SortedTraitLeaves>"` `FName` from visible `EGA.Appearance.*` tags (never exposing true NetId). */
	static FName BuildDisguiseSubjectKey(const FGameplayTagContainer& AppearanceTags);

	/** Resolves perceived subject identity from explicit `AppearanceTags` + `TargetStateTags` without leaking concealed `TrueSubjectId`. */
	static FEGA_PerceivedSubjectIdentity ResolvePerceivedSubjectIdentity(
		FName TrueSubjectId,
		const FGameplayTagContainer& AppearanceTags,
		const FGameplayTagContainer& TargetStateTags = FGameplayTagContainer(),
		bool bForceDisguised = false);

	/** Queries `IEGA_AppearancePort` (plus optional extra tags) and resolves anti-omniscience `FEGA_PerceivedSubjectIdentity`. */
	static FEGA_PerceivedSubjectIdentity ResolvePerceivedSubjectIdentity(
		FName TrueSubjectId,
		TScriptInterface<IEGA_AppearancePort> AppearancePort,
		const FGameplayTagContainer& AdditionalAppearanceTags = FGameplayTagContainer(),
		const FGameplayTagContainer& TargetStateTags = FGameplayTagContainer());

	/** Convenience resolver inspecting an `AActor` (and its components) for `UEGA_AppearancePort`. */
	static FEGA_PerceivedSubjectIdentity ResolvePerceivedSubjectIdentityFromActor(
		const AActor* SubjectActor,
		FName FallbackTrueSubjectId = NAME_None,
		const FGameplayTagContainer& AdditionalAppearanceTags = FGameplayTagContainer(),
		const FGameplayTagContainer& TargetStateTags = FGameplayTagContainer());

	/** Shared zero-duplication helper gathering `EGA.Appearance.*`, `EGA.State.*`, and `IEGA_AppearancePort` flags from an Actor & its components. */
	static void CollectActorAppearanceAndStateTags(
		const AActor* SubjectActor,
		FGameplayTagContainer& OutAppearanceTags,
		FGameplayTagContainer& OutStateTags,
		bool& bOutPortDisguised,
		bool* OutFoundActorAppearancePort = nullptr);

	// --------------------------------------------------------------------------------------------
	// Authoritative Sensory Transcriptions (Witnessed Action / Corpse Scene / Courtroom Evidence)
	// --------------------------------------------------------------------------------------------

	/**
	 * Live eyewitness transcription (`FirstHandWitnessed = 1.0f`):
	 * - Applies anti-omniscience disguise masking (`EGA.State.Disguised` / `EGA.Appearance.MaskHood` -> disguise signature key).
	 * - Assigns verb importance (`EGA.Verb.LethalAttack` -> `95.0f`, triggering `bPermanentLocked = true` trauma lock).
	 * - Appends `FEGA_PhysicalEventAtom` to recent perception buffer and commits to `UEGA_MemorySubsystem::RecordEpisodicMemory`.
	 */
	bool TranscribeWitnessedEvent(
		FName TrueInstigatorId,
		const FGameplayTagContainer& InstigatorAppearanceTags,
		const FGameplayTagContainer& InstigatorStateTags,
		FGameplayTag VerbTag,
		FName TargetId,
		FGameplayTag TargetStateTag = FGameplayTag(),
		FGameplayTag LocationTag = FGameplayTag(),
		int32 WorldDayIndex = 1,
		const FString& CustomEventId = FString(),
		float OptionalImportanceOverride = -1.0f,
		FEGA_PhysicalEventAtom* OutAtom = nullptr,
		EEGA_EpistemicVerdict* OutMemoryVerdict = nullptr);

	/** Port-driven overload querying `InstigatorAppearancePort` directly for visible disguise/appearance tags. */
	bool TranscribeWitnessedEvent(
		FName TrueInstigatorId,
		TScriptInterface<IEGA_AppearancePort> InstigatorAppearancePort,
		const FGameplayTagContainer& InstigatorStateTags,
		FGameplayTag VerbTag,
		FName TargetId,
		FGameplayTag TargetStateTag = FGameplayTag(),
		FGameplayTag LocationTag = FGameplayTag(),
		int32 WorldDayIndex = 1,
		const FString& CustomEventId = FString(),
		float OptionalImportanceOverride = -1.0f,
		FEGA_PhysicalEventAtom* OutAtom = nullptr,
		EEGA_EpistemicVerdict* OutMemoryVerdict = nullptr);

	/**
	 * Aftermath / corpse scene discovery (`CorpseOrSceneDiscovered = 0.85f`) AFTER perpetrator has left:
	 * - Records `SubjectKey = NAME_None` and `InstigatorId = NAME_None` so the observer knows the victim died violently
	 *   at `LocationTag` without falsely hallucinating or omnisciently knowing who committed the crime!
	 */
	bool TranscribeDiscoveredCorpseOrScene(
		FName VictimOrSceneTargetId,
		FGameplayTag DiscoveredStateTag,
		FGameplayTag LocationTag = FGameplayTag(),
		int32 WorldDayIndex = 1,
		const FString& CustomEventId = FString(),
		float InitialImportance = 85.0f,
		FEGA_PhysicalEventAtom* OutAtom = nullptr,
		EEGA_EpistemicVerdict* OutMemoryVerdict = nullptr);

	/**
	 * Courtroom / face-to-face physical evidence presentation (`TDD §9.4`):
	 * - Queries `PresenterInventoryPort->GetHeldEvidenceDescriptor` and produces a high-priority `EGA.Verb.PresentEvidence`
	 *   `FEGA_PhysicalEventAtom`, caching `LastPresentedEvidence` for Harness Slot #5 injection and committing to memory.
	 */
	bool TranscribePresentedEvidence(
		FName PresenterTrueId,
		TScriptInterface<IEGA_InventoryPort> PresenterInventoryPort,
		FGameplayTag LocationTag = FGameplayTag(),
		int32 WorldDayIndex = 1,
		TScriptInterface<IEGA_AppearancePort> OptionalPresenterAppearancePort = nullptr,
		const FGameplayTagContainer& PresenterStateTags = FGameplayTagContainer(),
		const FString& CustomEventId = FString(),
		FEGA_PhysicalEventAtom* OutAtom = nullptr,
		FEGA_HeldEvidenceDescriptor* OutEvidenceDescriptor = nullptr,
		EEGA_EpistemicVerdict* OutMemoryVerdict = nullptr);

	// --------------------------------------------------------------------------------------------
	// Recent Perception Buffer & Held Evidence Accessors (Harness Slot #5)
	// --------------------------------------------------------------------------------------------

	/** Returns chronological buffer of recent `FEGA_PhysicalEventAtom` perceptions captured by this component. */
	const TArray<FEGA_PhysicalEventAtom>& GetRecentPerceptionAtoms() const { return RecentPerceptionAtoms; }

	/** Filters `Atoms` by `MaxRadiusCm`, retaining unspecified (`DistanceFromObserverCm < 0.0f`) or in-range (`<= MaxRadiusCm`) atoms. */
	static TArray<FEGA_PhysicalEventAtom> FilterPerceptionAtomsByRadius(
		const TArray<FEGA_PhysicalEventAtom>& Atoms,
		float MaxRadiusCm);

	/** Returns recent perception atoms filtered against active `HarnessAndLorebook.LocalSurroundingsRadiusCm`. */
	TArray<FEGA_PhysicalEventAtom> GetRecentPerceptionAtomsWithinConfiguredRadius() const;

	/** Clears cached perception atoms and held evidence snapshot. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Sensory")
	void ClearRecentPerceptionBuffer();

	/** Clears only the cached currently-presented held evidence snapshot (preserving recent perception atoms). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Sensory")
	void ClearLastPresentedEvidence();

	/** Returns true when a valid held evidence descriptor was captured via `TranscribePresentedEvidence`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Sensory")
	bool HasLastPresentedEvidence() const { return bHasPresentedEvidence; }

	/** Returns the most recently inspected `FEGA_HeldEvidenceDescriptor`. */
	const FEGA_HeldEvidenceDescriptor& GetLastPresentedEvidenceDescriptor() const { return LastPresentedEvidence; }

	/** Formats `LastPresentedEvidence` into a compact Harness Slot #5 prompt string (empty if none). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Sensory")
	FString FormatLastPresentedEvidenceSummary() const;

private:
	UEGA_MemorySubsystem* ResolveMemorySubsystem() const;
	FGameplayTag ResolveEffectiveLocationTag(FGameplayTag ExplicitLocationTag) const;
	int32 ResolveEffectiveDayIndex(int32 ExplicitDayIndex) const;
	double ResolveCurrentWorldTimestampSeconds() const;
	void PushRecentAtom(const FEGA_PhysicalEventAtom& Atom);

private:
	UPROPERTY(Transient)
	TArray<FEGA_PhysicalEventAtom> RecentPerceptionAtoms;

	UPROPERTY(Transient)
	FEGA_HeldEvidenceDescriptor LastPresentedEvidence;

	bool bHasPresentedEvidence = false;
	TWeakObjectPtr<UEGA_MemorySubsystem> MemorySubsystemOverride;
	TOptional<bool> AuthorityOverrideForTesting;
};
