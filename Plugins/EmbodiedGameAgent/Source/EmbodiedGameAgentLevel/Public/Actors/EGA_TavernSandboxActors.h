// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "Misc/Optional.h"
#include "Ports/EGA_CorePorts.h"
#include "Types/EGA_CoreTypes.h"
#include "UObject/SoftObjectPtr.h"
#include "EGA_TavernSandboxActors.generated.h"

class AEGA_InteractivePedestalActor;
class AEGA_SandboxLockableCellarDoor;
class AEGA_SandboxSmartObjectPropActor;
class AEGA_SandboxSmartObjectStation;
class UAIPerceptionStimuliSourceComponent;
class UEGA_AgentComponent;
class UEGA_CharacterCardDataAsset;
class UEGA_SensoryTranscriberComponent;
class UEGA_SkillDataAsset;
class UEGA_SmartObjectAffordanceComponent;
class UNavModifierComponent;
class USceneComponent;
class USkeletalMesh;
class USmartObjectComponent;
class UStateTree;
class UStaticMeshComponent;
class UTextRenderComponent;
struct FEGA_ReplicatedEmbodimentState;
struct FStreamableHandle;

/**
 * Interactive showcase pedestal action types across the 5 Proving Grounds Exhibition Zones.
 */
UENUM(BlueprintType)
enum class EEGA_PedestalActionType : uint8
{
	ToggleCellarDoorLock			UMETA(DisplayName = "Zone 1: Toggle Cellar Door Lock"),
	TogglePlayerDisguise			UMETA(DisplayName = "Zone 2: Toggle Hood & Red Cloak Disguise"),
	TriggerAlleyMurderAndCorpse		UMETA(DisplayName = "Zone 2: Trigger Alley Murder & Corpse Discovery"),
	ToggleHeldBloodyDagger			UMETA(DisplayName = "Zone 2: Present / Stow Bloody Silver Dagger"),
	TriggerGossipWaveAndConflict	UMETA(DisplayName = "Zone 3: Trigger Zero-LLM Gossip Wave & Conflict Rumor"),
	TriggerLOD1BystanderBatch		UMETA(DisplayName = "Zone 5: Trigger LOD1 Bystander Single-Batch Reaction"),
	AdvanceDayAndSleepRumination	UMETA(DisplayName = "Zone 5: Advance Day & Async Sleep Rumination"),
	SwitchLLMBackendMode			UMETA(DisplayName = "Central Hub: Cycle Active LLM Backend Mode"),
	ToggleZone6DoorLock				UMETA(DisplayName = "Zone 6: Toggle Courtyard Door SmartObject Lock"),
	ToggleZone6ChairOccupation		UMETA(DisplayName = "Zone 6: Toggle Apprentice Occupying Oak Chair Slot")
};

/** Visual geometry archetype for `AEGA_SandboxSmartObjectPropActor`. */
UENUM(BlueprintType)
enum class EEGA_ShowcaseSmartObjectKind : uint8
{
	Chair		UMETA(DisplayName = "Oak Chair (Sit)"),
	Bed			UMETA(DisplayName = "Rest Cot Bed (Sleep)"),
	Door		UMETA(DisplayName = "Courtyard Door (Open/Close/Lock)"),
	Workbench	UMETA(DisplayName = "Profession Workbench (Restricted Craft)")
};

/** Native multicast delegate broadcast when a player or test interacts with an `AEGA_InteractivePedestalActor`. */
DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FOnEGAPedestalTriggered,
	AEGA_InteractivePedestalActor* /*Pedestal*/,
	EEGA_PedestalActionType /*ActionType*/,
	AActor* /*Interactor*/);

/** Blueprint-assignable mirror delegate for `AEGA_InteractivePedestalActor` interactions. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
	FOnEGAPedestalTriggeredDynamic,
	AEGA_InteractivePedestalActor*, Pedestal,
	EEGA_PedestalActionType, ActionType,
	AActor*, Interactor);

/**
 * Subobject bridge exposing unified `IEGA_WorldInteractablePort` on `AEGA_SandboxLockableCellarDoor`.
 */
UCLASS(ClassGroup = (EmbodiedAgent), meta = (BlueprintSpawnableComponent))
class EMBODIEDGAMEAGENTLEVEL_API UEGA_InteractableDoorPortBridgeComponent
	: public UActorComponent
	, public IEGA_WorldInteractablePort
{
	GENERATED_BODY()

public:
	// IEGA_WorldInteractablePort
	virtual FGameplayTag GetInteractablePortTag() const override;
	virtual FName GetInteractablePortId() const override;
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const override;
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const override;
	virtual bool ExecutePortInteraction(AActor* RequestingActor, FName ItemOrParamId, const FString& ExtraArgsJson, FString& OutFailureReason) override;
};

/**
 * Subobject bridge exposing `IEGA_SmartObjectStationPort` on `AEGA_SandboxSmartObjectStation`
 * cleanly alongside existing blueprint/test API `bool VacateStation(AActor*)`.
 */
UCLASS(ClassGroup = (EmbodiedAgent), meta = (BlueprintSpawnableComponent))
class EMBODIEDGAMEAGENTLEVEL_API UEGA_SmartObjectStationPortBridgeComponent
	: public UActorComponent
	, public IEGA_SmartObjectStationPort
{
	GENERATED_BODY()

public:
	virtual bool OccupyStation(AActor* WorkerActor) override;
	virtual void VacateStation(AActor* WorkerActor) override;
	virtual bool BeginWorkPostureAtStation(AActor* WorkerActor) override;
	virtual void EndWorkPostureAtStation(AActor* WorkerActor) override;
	virtual bool IsStationOccupied() const override;
	virtual AActor* GetStationOccupantActor() const override;
	virtual FGameplayTag GetStationSkillTag() const override;
	virtual FTransform GetStationWorkTransform() const override;
	virtual FName GetStationAnchorId() const override;
};

/**
 * Pre-wired server-authoritative Tavern / Town NPC Character for `/Game/ThirdPerson/Lvl_ThirdPerson`
 * and `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds`, creating `UEGA_AgentComponent`,
 * `UEGA_SensoryTranscriberComponent`, `UAIPerceptionStimuliSourceComponent`, StateTree AI controller setup,
 * skeletal mesh + `UEGA_NPCAnimInstance`, and reactive primitive fallback embodiment meshes via
 * `CreateDefaultSubobject` in its C++ constructor (`AGENTS.md` & Master TDD v3.0 §4.3, §7.1 & §11.2).
 */
UCLASS(BlueprintType, Blueprintable)
class EMBODIEDGAMEAGENTLEVEL_API AEGA_TavernNPCCharacter
	: public ACharacter
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AEGA_TavernNPCCharacter();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;

	/** Default StateTree asset bound on `AgentComponent` & `AEGA_NPCAIController` (soft/async safe load). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|AI")
	TSoftObjectPtr<UStateTree> DefaultStateTreeAsset;

	/** Optional soft SkeletalMesh asset loaded onto `GetMesh()` (falls back to primitive meshes if unavailable). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Visuals")
	TSoftObjectPtr<USkeletalMesh> CharacterSkeletalMesh;

	/** True while LOD >= LOD1 permits upper/lower facial & micro-leak curve evaluation. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|AI")
	bool bFacialCurvesEnabled = true;

	/** Localized role title shown on 3D nameplate and overhead Brain X-Ray status card (e.g. "酒馆老板·老汤姆"). */
	UPROPERTY(ReplicatedUsing = OnRep_RoleVisuals, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Visuals")
	FText RoleTitleText;

	/** Base outfit/role tint applied to `TorsoMesh` before emotion halo blending. */
	UPROPERTY(ReplicatedUsing = OnRep_RoleVisuals, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Visuals")
	FLinearColor BaseRoleTintColor = FLinearColor(0.24f, 0.44f, 0.70f, 1.0f);

	/** Most recent spoken sentence / bark text captured from `OnSpeechSentenceReceived` or LOD1 batch barks. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	FString LastSpokenBubbleText;

	/** World time (`GetTimeSeconds()`) when `LastSpokenBubbleText` was last updated. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	double LastBubbleTimestamp = -1000.0;

	/** Returns the pre-wired server-authoritative `UEGA_AgentComponent`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Sandbox")
	UEGA_AgentComponent* GetAgentComponent() const { return AgentComponent; }

	/** Returns the pre-wired server-authoritative `UEGA_SensoryTranscriberComponent`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Sandbox")
	UEGA_SensoryTranscriberComponent* GetSensoryTranscriberComponent() const { return SensoryTranscriberComponent; }

	/** Server-authoritative helper configuring identity, CharacterCard, default location tag, and epistemic permissions. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Sandbox")
	void ConfigureSandboxPersona(
		FName InNPCId,
		UEGA_CharacterCardDataAsset* InCharacterCard,
		UPARAM(meta = (Categories = "EGA.Location")) FGameplayTag InLocationTag,
		UPARAM(meta = (Categories = "EGA.Knowledge")) const FGameplayTagContainer& InKnowledgeTags);

	/** Configures localized role display title and torso outfit tint color, refreshing 3D visuals immediately. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Visuals")
	void SetRoleVisualIdentity(const FText& InRoleTitleText, const FLinearColor& InRoleColor);

	/** Pushes this character's authoritative 3D location and persona metadata into `UEGA_HarnessWorldSubsystem`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Sandbox")
	bool SyncSpatialStateToHarness(bool bInActiveDialogue = false);

	/** Returns true when this NPC possesses a valid active StateTree (`UEGA_AgentComponent::HasActiveStateTree()`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|AI")
	bool HasActiveStateTree() const;

	/** Synchronizes `DefaultStateTreeAsset` onto `AgentComponent` and initiates safe async asset load/controller bind. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|AI")
	void EnsureDefaultStateTreeLoadedAndBound();

	/** Applies real Cognitive LOD throttling (`LOD 0/1/2` StateTree tick intervals & facial curve flags). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|AI")
	void ApplyCognitiveLODSettings(EEGA_CognitiveLOD NewLOD, bool bEnableFacialCurves);

	/** Soft/async loads `CharacterSkeletalMesh` (or project `SKM_Manny_Simple`), attaches `UEGA_NPCAnimInstance`, and hides primitive fallback meshes when loaded. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Visuals")
	void RequestLoadAndApplySkeletalMesh();

	/** Directly applies emotion halo tint, upper-body gesture pose, and optional speech bubble bark (e.g. for LOD1 batch reactions). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Visuals")
	void ApplyDirectEmbodimentVisualPose(
		EEGA_FaceEmotion Emotion,
		EEGA_GestureIntent Gesture,
		const FString& OptionalBarkText = TEXT(""));

	/**
	 * Server-authoritative embodied crowd reaction for LOD1 Director Batch events:
	 * turns toward `FocusWorldLocation`, executes a visible gesture movement impulse
	 * (step-back / hop / lunge via replicated `LaunchCharacter`), replicates emotion+gesture+bark,
	 * and displays the reaction badge on the 3D overhead text widget.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Visuals")
	void PerformDirectorBatchEmbodiedReaction(
		const FVector& FocusWorldLocation,
		EEGA_FaceEmotion Emotion,
		EEGA_GestureIntent Gesture,
		const FString& ShortBark);

	/** Re-applies torso/head/halo dynamic materials, upper-body gesture pose, and 3D overhead role nameplate. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Visuals")
	void RefreshEmbodimentVisuals();

	/** Returns localized role title (falling back to `CharacterCard->DisplayName` or `NPCId`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Visuals")
	FText GetEffectiveRoleTitleText() const;

	/** Returns latest speech bubble text. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Visuals")
	const FString& GetLastSpokenBubbleText() const { return LastSpokenBubbleText; }

	/** Returns world timestamp when `LastSpokenBubbleText` was last updated. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Visuals")
	double GetLastBubbleTimestamp() const { return LastBubbleTimestamp; }

protected:
	UFUNCTION()
	void OnRep_RoleVisuals();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<UEGA_AgentComponent> AgentComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<UEGA_SensoryTranscriberComponent> SensoryTranscriberComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<UAIPerceptionStimuliSourceComponent> PerceptionStimuliSource = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> TorsoMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> HeadMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> GestureArmMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> StatusHaloMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UTextRenderComponent> OverheadTitleText = nullptr;

private:
	void EnsureAgentDelegatesBound();
	void HandleEmbodimentUpdated(const FEGA_ReplicatedEmbodimentState& EmbodimentState);
	void HandlePostureUpdated(EEGA_NPCPosture NewPosture, FName ActiveSmartObjectId);
	void HandleSpeechSentenceReceived(const FString& SentenceText, EEGA_FaceEmotion Emotion, uint32 TurnSequence);
	void ApplyGesturePoseTransform(EEGA_GestureIntent Gesture);
	void ApplyPostureVisualTransform(EEGA_NPCPosture Posture);
	void ApplyLoadedSkeletalMesh(USkeletalMesh* LoadedMesh);
	void FinishMicroLeakFlash();
	void HandleOverheadBarkExpired();

	FDelegateHandle EmbodimentUpdatedHandle;
	FDelegateHandle PostureUpdatedHandle;
	FDelegateHandle SpeechSentenceHandle;
	FTimerHandle MicroLeakTimerHandle;
	FTimerHandle OverheadBarkExpireTimerHandle;
	TSharedPtr<FStreamableHandle> StateTreeLoadHandle;
	TSharedPtr<FStreamableHandle> SkeletalMeshLoadHandle;

	static constexpr double OverheadBarkDisplaySeconds = 14.0;

	EEGA_FaceEmotion ActiveVisualEmotion = EEGA_FaceEmotion::Neutral;
	EEGA_MicroLeakEmotion ActiveMicroLeak = EEGA_MicroLeakEmotion::None;
	EEGA_GestureIntent ActiveVisualGesture = EEGA_GestureIntent::None;
	bool bMicroLeakFlashActive = false;
	uint32 LastBubbleTurnSequence = 0;
};

/**
 * Server-authoritative SmartObject Station Actor (tavern bar counter, blacksmith booth, guard desk)
 * hot-mounting progressive `UEGA_SkillDataAsset` SOPs + MCP tool signatures (`<= 8` cap) and updating
 * `StationLocationTag` on `UEGA_AgentComponent` while occupied (Master TDD v3.0 §4.3 & §7.1).
 */
UCLASS(BlueprintType, Blueprintable)
class EMBODIEDGAMEAGENTLEVEL_API AEGA_SandboxSmartObjectStation : public AActor
{
	GENERATED_BODY()

public:
	AEGA_SandboxSmartObjectStation();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	/** Progressive Skill DataAssets mounted onto `UEGA_AgentComponent` when an NPC occupies this station. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Station")
	TArray<TObjectPtr<UEGA_SkillDataAsset>> StationSkills;

	/** Geographic station location tag applied to `UEGA_AgentComponent::CurrentLocationTag` while occupied. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Station", meta = (Categories = "EGA.Location"))
	FGameplayTag StationLocationTag;

	/** Logical station identifier exposed to StateTree `ResolveIntentTarget` & `WorkSmartObjectStation`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Station")
	FName StationAnchorId = NAME_None;

	/** Slot index queried on `SmartObjectComponent->GetDefinition()` when `StationSkills` is left empty. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Station", meta = (ClampMin = "0"))
	int32 DefaultSmartObjectSlotIndex = 0;

	/** Floating 3D station signboard title (e.g. "橡木桶酒馆吧台 [SmartObject 工位]"). */
	UPROPERTY(ReplicatedUsing = OnRep_StationVisuals, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Station")
	FText StationTitleText;

	/** Primary wooden/stone counter tint color. */
	UPROPERTY(ReplicatedUsing = OnRep_StationVisuals, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Station")
	FLinearColor CounterBodyColor = FLinearColor(0.36f, 0.21f, 0.10f, 1.0f);

	/** Counter top trim slab tint color. */
	UPROPERTY(ReplicatedUsing = OnRep_StationVisuals, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Station")
	FLinearColor CounterTopColor = FLinearColor(0.52f, 0.34f, 0.16f, 1.0f);

	/** Configures station display title and counter colors, refreshing 3D visuals immediately. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Station")
	void ConfigureStationVisuals(
		const FText& InTitleText,
		const FLinearColor& InBodyColor,
		const FLinearColor& InTopColor);

	/** Refreshes counter dynamic materials and 3D CJK station label. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Station")
	void RefreshStationVisuals();

	/** Returns true when this station has server authority (`HasAuthority()` and not `NM_Client`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Station")
	bool HasStationAuthority() const;

	/** Optional authority override for deterministic headless unit tests verifying `NM_Client` rejection. */
	void SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride);

	/** Server-authoritative station claim assigning Job/Shift (`StationSkills` + `StationLocationTag`) and physical occupation. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Station")
	bool OccupyStation(AActor* OccupantNPC);

	/** Server-authoritative explicit off-shift release unmounting job/slot skills and clearing physical occupation. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Station")
	bool VacateStation(AActor* OccupantNPC = nullptr);

	/**
	 * Server-authoritative transient work posture entry (Refactor 2 — called by StateTree `Work_OccupyStation::EnterState`).
	 * Claims physical presence at the counter and ensures job skills are assigned without duplicating/leaking skills.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Station")
	bool BeginWorkPosture(AActor* WorkerNPC);

	/**
	 * Server-authoritative transient work posture exit (Refactor 2 — called by StateTree `Work_OccupyStation::ExitState`).
	 * Releases physical counter presence ONLY — preserves long-lived Job/Shift skills during dialogue or cellar walks!
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Station")
	bool EndWorkPosture(AActor* WorkerNPC = nullptr);

	/** Returns the NPC actor currently physically standing at this station (`nullptr` if vacant). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Station")
	AActor* GetCurrentOccupant() const { return CurrentOccupant.Get(); }

	/** Returns the NPC actor currently assigned the Job/Shift for this station (preserved across transient departures). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Station")
	AActor* GetAssignedJobWorker() const { return AssignedJobWorker.Get(); }

	/** Returns true when a valid NPC currently physically occupies this station. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Station")
	bool IsOccupied() const { return CurrentOccupant.IsValid(); }

	/** Returns the underlying `USmartObjectComponent` created in constructor. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Station")
	USmartObjectComponent* GetSmartObjectComponent() const { return SmartObjectComponent; }

	/** Resolves the primary `EGA.Skill.*` or domain tag advertised via `IEGA_SmartObjectStationPort`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Station")
	FGameplayTag ResolvePrimarySkillTag() const;

	/** Computes navigable standing transform behind the counter for `IEGA_SmartObjectStationPort`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Station")
	FTransform GetStationWorkTransform() const;

protected:
	UFUNCTION()
	void OnRep_StationVisuals();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<UAIPerceptionStimuliSourceComponent> PerceptionStimuliSource = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<UEGA_SmartObjectStationPortBridgeComponent> StationPortBridge = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> CounterBaseMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> CounterTopMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UTextRenderComponent> StationSignText = nullptr;

private:
	UPROPERTY(Replicated)
	TWeakObjectPtr<AActor> CurrentOccupant;

	UPROPERTY(Replicated)
	TWeakObjectPtr<AActor> AssignedJobWorker;

	TOptional<bool> AuthorityOverrideForTesting;
};

/**
 * Replicated server-authoritative Lockable Cellar Door Actor (Master TDD v3.0 §4.4 & §7.1).
 *
 * Exposes unified `IEGA_WorldInteractablePort` (`EGA.Interactable.CellarDoor`) via `DoorPortBridge`.
 * When `bIsCellarLocked == true` on the Server, `ExecutePortInteraction` rejects physical traversal
 * returning `"Cellar_Door_Locked"` so `State_ExecuteActionPlan` reports `@Depth 0` failure feedback!
 */
UCLASS(BlueprintType, Blueprintable)
class EMBODIEDGAMEAGENTLEVEL_API AEGA_SandboxLockableCellarDoor : public AActor
{
	GENERATED_BODY()

public:
	AEGA_SandboxLockableCellarDoor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Replicated lock state (`true` = locked; blocks NPC cellar traversal and triggers `@Depth 0` failure feedback). */
	UPROPERTY(ReplicatedUsing = OnRep_IsCellarLocked, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|CellarDoor")
	bool bIsCellarLocked = true;

	/** Symbolic failure reason reported when locked. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|CellarDoor")
	FString LockedFailureReason = TEXT("Cellar_Door_Locked");

	/** Logical door identifier returned by `IEGA_WorldInteractablePort::GetInteractablePortId`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|CellarDoor")
	FName DoorPortId = TEXT("CellarDoor");

	/** Returns true when this door has server authority (`HasAuthority()` and not `NM_Client`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|CellarDoor")
	bool HasDoorAuthority() const;

	/** Optional authority override for deterministic headless unit tests verifying `NM_Client` rejection. */
	void SetAuthorityOverrideForTesting(TOptional<bool> InAuthorityOverride);

	/** Server-authoritative setter toggling `bIsCellarLocked`, updating 3D lock status orb, and forcing replication. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|CellarDoor")
	void SetCellarLocked(bool bInLocked);

	/** Returns current lock state. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|CellarDoor")
	bool IsCellarLocked() const { return bIsCellarLocked; }

	/** Pulses the glowing Red/Green lock status orb across server & clients when an NPC attempts door traversal. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|CellarDoor")
	void TriggerDoorAttemptFlash(bool bApproved);

	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_TriggerDoorAttemptFlash(bool bApproved);

	/** Refreshes stone doorframe, wooden door leaf ajar angle, and Red/Green glowing lock status orb. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|CellarDoor")
	void RefreshDoorVisuals();

	/** Diagnostic counter of rejected locked-door attempts on this server instance. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|CellarDoor")
	int32 GetRejectedTraversalCount() const { return RejectedTraversalCount; }

	/** Diagnostic counter of approved unlocked-door traversals on this server instance. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|CellarDoor")
	int32 GetApprovedTraversalCount() const { return ApprovedTraversalCount; }

	/** Port helper used by `UEGA_InteractableDoorPortBridgeComponent` returning `OutFailureReason` without duplicate failure emission. */
	bool HandleDoorTraversalForPort(AActor* RequestingActor, FName RequestedItemId, FString& OutFailureReason);

	/** Computes navigable front/back approach point relative to `RequestingActor`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|CellarDoor")
	FVector ComputeDoorApproachLocation(const AActor* RequestingActor) const;

	/** Syncs `DoorLeafMesh` nav relevance + `UNavModifierComponent` (`UNavArea_Null` vs `UNavArea_Default`) and updates NavOctree. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|CellarDoor")
	void RefreshDoorNavigationState();

protected:
	UFUNCTION()
	void OnRep_IsCellarLocked();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<UNavModifierComponent> NavModifierComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<UAIPerceptionStimuliSourceComponent> PerceptionStimuliSource = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<UEGA_InteractableDoorPortBridgeComponent> DoorPortBridge = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> LeftFrameMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> RightFrameMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> TopLintelMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> DoorLeafMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> LockStatusOrbMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UTextRenderComponent> DoorStatusText = nullptr;

private:
	void EndAttemptFlash();

	int32 RejectedTraversalCount = 0;
	int32 ApprovedTraversalCount = 0;
	bool bAttemptFlashActive = false;
	FTimerHandle AttemptFlashTimerHandle;
	TOptional<bool> AuthorityOverrideForTesting;
};

/**
 * Interactive 3D Kiosk Pedestal Actor placed across the 5 Proving Grounds Exhibition Zones.
 * Renders a glowing pillar, angled console deck, status beacon orb, and 3D CJK floating prompt sign,
 * broadcasting `OnPedestalTriggered` when triggered via `[F]` interaction or automated tests.
 */
UCLASS(BlueprintType, Blueprintable)
class EMBODIEDGAMEAGENTLEVEL_API AEGA_InteractivePedestalActor : public AActor
{
	GENERATED_BODY()

public:
	AEGA_InteractivePedestalActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Semantic showcase experiment action triggered by this pedestal. */
	UPROPERTY(ReplicatedUsing = OnRep_PedestalVisualState, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Pedestal")
	EEGA_PedestalActionType ActionType = EEGA_PedestalActionType::ToggleCellarDoorLock;

	/** Primary localized title displayed above the pedestal (e.g. "[开关酒窖门锁]"). */
	UPROPERTY(ReplicatedUsing = OnRep_PedestalVisualState, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Pedestal")
	FText PedestalTitle;

	/** Concise interaction prompt hint (e.g. "按 [F] 切换酒窖铁门 上锁 / 解锁"). */
	UPROPERTY(ReplicatedUsing = OnRep_PedestalVisualState, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Pedestal")
	FText PromptHint;

	/** Optional live status badge line (e.g. "当前状态: 已上锁 (红灯)"). */
	UPROPERTY(ReplicatedUsing = OnRep_PedestalVisualState, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Pedestal")
	FText CurrentStatusText;

	/** Accent color applied to the console deck and glowing beacon orb. */
	UPROPERTY(ReplicatedUsing = OnRep_PedestalVisualState, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Pedestal")
	FLinearColor AccentColor = FLinearColor(0.14f, 0.74f, 0.94f, 1.0f);

	/** Replicated active/toggle state reflected on the glowing status beacon. */
	UPROPERTY(ReplicatedUsing = OnRep_PedestalVisualState, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Pedestal")
	bool bIsActiveToggleState = false;

	/** Diagnostic counter incremented each time `InteractWithPedestal` executes. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Pedestal")
	int32 TriggerCount = 0;

	/** Native C++ multicast delegate broadcast when `InteractWithPedestal` is invoked. */
	FOnEGAPedestalTriggered OnPedestalTriggered;

	/** Blueprint-assignable event broadcast alongside `OnPedestalTriggered`. */
	UPROPERTY(BlueprintAssignable, Category = "EmbodiedAgent|Pedestal")
	FOnEGAPedestalTriggeredDynamic OnPedestalTriggeredBP;

	/** Configures pedestal action type, localized titles, accent color, and initial status badge. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Pedestal")
	void ConfigurePedestal(
		EEGA_PedestalActionType InActionType,
		const FText& InTitle,
		const FText& InPromptHint,
		const FLinearColor& InAccentColor,
		const FText& InInitialStatusText = FText::GetEmpty());

	/** Invokes this pedestal's experiment action on authoritative server, pulsing the status beacon and broadcasting `OnPedestalTriggered`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Pedestal")
	bool InteractWithPedestal(AActor* Interactor);

	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_PulseBeacon();

	/** Updates toggle/active state and optional status line (called by `AEGA_SandboxArenaManager` after executing the action). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Pedestal")
	void SetPedestalActiveState(bool bInActive, const FText& OptionalStatusText = FText::GetEmpty());

	/** Refreshes kiosk pillar, beacon orb emissive tint, and 3D CJK floating signboard. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Pedestal")
	void RefreshPedestalVisuals();

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Pedestal")
	EEGA_PedestalActionType GetActionType() const { return ActionType; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Pedestal")
	const FText& GetPedestalTitle() const { return PedestalTitle; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Pedestal")
	const FText& GetPromptHint() const { return PromptHint; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Pedestal")
	const FText& GetCurrentStatusText() const { return CurrentStatusText; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Pedestal")
	int32 GetTriggerCount() const { return TriggerCount; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Pedestal")
	bool IsActiveToggleState() const { return bIsActiveToggleState; }

protected:
	UFUNCTION()
	void OnRep_PedestalVisualState();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> BasePlinthMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> PillarColumnMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> ConsoleDeckMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> StatusBeaconMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UTextRenderComponent> TitleSignText = nullptr;

private:
	void EndBeaconPulse();

	bool bPulseBeaconActive = false;
	FTimerHandle BeaconPulseTimerHandle;
};

/**
 * Lightweight navigable anchor / patrol waypoint Actor resolved by `FEGA_StateTreeTask_ResolveIntentTarget`
 * via `IGameplayTagAssetInterface` and `Actor->Tags` (`TavernTable`, `AlleyBack`, `AlleyPatrol_1`, `TownSquare`, etc.).
 */
UCLASS(BlueprintType, Blueprintable)
class EMBODIEDGAMEAGENTLEVEL_API AEGA_SandboxLocationAnchorActor
	: public AActor
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AEGA_SandboxLocationAnchorActor();

	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;

	/** Logical anchor/waypoint identifier matched by `TargetLookupKey` (e.g. `AlleyPatrol_1`, `TavernTable`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Anchor")
	FName AnchorId = NAME_None;

	/** Authoritative `EGA.Location.*` tags exposing this anchor to `ResolveIntentTarget`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Anchor", meta = (Categories = "EGA.Location"))
	FGameplayTagContainer AnchorLocationTags;

	/** Configures `AnchorId`, `AnchorLocationTags`, and Actor `Tags` cleanly. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Anchor")
	void ConfigureLocationAnchor(
		FName InAnchorId,
		UPARAM(meta = (Categories = "EGA.Location")) const FGameplayTagContainer& InLocationTags,
		const FString& OptionalAdditionalTag = TEXT(""));

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;
};

/**
 * World sensory prop / crime-scene Actor (Zone 2 Alley Corpse / dropped bloody dagger) exposing
 * `IEGA_SensoryEventSourcePort`, `IGameplayTagAssetInterface`, and `UAIPerceptionStimuliSourceComponent`
 * so `AEGA_NPCAIController` Sight perception detects corpses/evidence autonomously without LLM prompts.
 */
UCLASS(BlueprintType, Blueprintable)
class EMBODIEDGAMEAGENTLEVEL_API AEGA_SandboxSensoryPropActor
	: public AActor
	, public IGameplayTagAssetInterface
	, public IEGA_SensoryEventSourcePort
{
	GENERATED_BODY()

public:
	AEGA_SandboxSensoryPropActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	virtual bool DescribePerceivedSensoryCue(const AActor* ObserverActor, FEGA_PerceivedSensoryCue& OutCue) const override;

	/** Symbolic sensory cue emitted to `UEGA_SensoryTranscriberComponent` (e.g. `EGA.State.CorpseViolent`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SensoryProp", meta = (Categories = "EGA.Verb,EGA.State"))
	FGameplayTag CueTag;

	/** Logical actor/suspect subject key associated with this cue (optional). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SensoryProp")
	FName SubjectId = NAME_None;

	/** Victim identifier when `bIsCorpseOrCrimeScene == true` (e.g. `Merchant_Vance`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SensoryProp")
	FName VictimId = NAME_None;

	/** Logical location key (`AlleyBack`, `TownSquare`, `Tavern`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SensoryProp")
	FName LocationId = NAME_None;

	/** Severity scale `[0..1]` used for Fear/Disgust appraisal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SensoryProp", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BaseSeverity01 = 0.85f;

	/** True when this prop represents a corpse/aftermath (`TranscribeDiscoveredCorpseOrScene`) instead of live verb. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SensoryProp")
	bool bIsCorpseOrCrimeScene = true;

	/** Replicated active visibility & perception state (`true` once the Zone 2 murder scene is revealed). */
	UPROPERTY(ReplicatedUsing = OnRep_SensoryCueActive, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SensoryProp")
	bool bSensoryCueActive = false;

	/** Gameplay tags advertised when active (`EGA.State.*`, `EGA.Location.*`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SensoryProp", meta = (Categories = "EGA"))
	FGameplayTagContainer PropTags;

	/** Configures semantic identity, cue payload, and initial visual tint. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|SensoryProp")
	void ConfigureSensoryProp(
		UPARAM(meta = (Categories = "EGA.Verb,EGA.State")) FGameplayTag InCueTag,
		FName InVictimId,
		FName InLocationId,
		bool bInIsCorpseOrCrimeScene,
		float InSeverity01,
		const FText& InSignText,
		const FLinearColor& InTintColor,
		bool bStartActive = false);

	/** Enables or hides this sensory prop and registers/unregisters `UAISense_Sight` perception stimuli. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|SensoryProp")
	void SetSensoryCueActive(bool bInActive);

protected:
	UFUNCTION()
	void OnRep_SensoryCueActive();

	void RefreshPropVisualAndPerceptionState();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> PropBodyMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> PropAccentMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UTextRenderComponent> PropSignText = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<UAIPerceptionStimuliSourceComponent> PerceptionStimuliSource = nullptr;

private:
	UPROPERTY(ReplicatedUsing = OnRep_SensoryCueActive)
	FLinearColor PropTintColor = FLinearColor(0.62f, 0.12f, 0.14f, 1.0f);

	UPROPERTY(ReplicatedUsing = OnRep_SensoryCueActive)
	FText PropSignLabelText;
};

/**
 * Zone 6 Replicated Real UE 5.9 SmartObject Showcase Prop Actor (Oak Chair, Rest Bed, Courtyard Door, Profession Workbench).
 * Combines `USmartObjectComponent` + `UEGA_SmartObjectAffordanceComponent` with reactive 3D geometry (swinging door leaf,
 * glowing lock/occupancy/profession status beacon, and live 3D CJK status text).
 */
UCLASS(BlueprintType, Blueprintable)
class EMBODIEDGAMEAGENTLEVEL_API AEGA_SandboxSmartObjectPropActor : public AActor
{
	GENERATED_BODY()

public:
	AEGA_SandboxSmartObjectPropActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Visual archetype determining procedural prop mesh layout (`Chair`, `Bed`, `Door`, `Workbench`). */
	UPROPERTY(ReplicatedUsing = OnRep_PropConfig, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	EEGA_ShowcaseSmartObjectKind PropKind = EEGA_ShowcaseSmartObjectKind::Chair;

	/** Base prop tint color applied to the primary prop mesh. */
	UPROPERTY(ReplicatedUsing = OnRep_PropConfig, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	FLinearColor PropTintColor = FLinearColor(0.42f, 0.28f, 0.16f, 1.0f);

	/** Returns the real UE 5.9 `USmartObjectComponent` created in C++ constructor. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|SmartObject")
	USmartObjectComponent* GetSmartObjectComponent() const { return SmartObjectComponent; }

	/** Returns the semantic + profession-gated `UEGA_SmartObjectAffordanceComponent`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|SmartObject")
	UEGA_SmartObjectAffordanceComponent* GetAffordanceComponent() const { return AffordanceComponent; }

	/** Server-authoritative configurator wiring SmartObject identity, actions, posture, profession permissions, and visuals. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|SmartObject")
	void ConfigureSmartObjectProp(
		EEGA_ShowcaseSmartObjectKind InKind,
		FName InObjectId,
		const FText& InDisplayName,
		UPARAM(meta = (Categories = "EGA.Interactable")) FGameplayTag InInteractableTag,
		const TArray<FName>& InSupportedActions,
		EEGA_NPCPosture InTargetPosture,
		UPARAM(meta = (Categories = "EGA.Knowledge")) const FGameplayTagContainer& InRequiredKnowledgeTags,
		const FText& InRestrictedProfessionLabel,
		bool bInRequireSlotClaim,
		const FLinearColor& InTintColor);

	/** Refreshes procedural meshes, swinging door leaf angle, status beacon tint, and 3D CJK text. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|SmartObject")
	void RefreshPropVisuals();

protected:
	UFUNCTION()
	void OnRep_PropConfig();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<UEGA_SmartObjectAffordanceComponent> AffordanceComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> BasePropMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> AccentPropMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> StatusBeaconMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UTextRenderComponent> StatusLabelText = nullptr;

private:
	FDelegateHandle AffordanceStateHandle;
};
