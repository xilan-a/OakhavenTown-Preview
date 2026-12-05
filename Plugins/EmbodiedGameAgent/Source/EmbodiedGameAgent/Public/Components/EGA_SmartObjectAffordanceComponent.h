// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "Ports/EGA_CorePorts.h"
#include "SmartObjectRuntime.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_ToolsetTypes.h"
#include "EGA_SmartObjectAffordanceComponent.generated.h"

class UEGA_SkillDataAsset;
class UEGA_SmartObjectAffordanceComponent;
class USmartObjectComponent;
class USmartObjectDefinition;

/** Native callback allowing host stations to execute custom Tier-3 dynamic SmartObject tools with zero reverse coupling. */
DECLARE_MULTICAST_DELEGATE_FiveParams(
	FOnEGAStationToolInvokedNative,
	AActor* /*CallerActor*/,
	UEGA_SmartObjectAffordanceComponent* /*StationComponent*/,
	const FString& /*ToolName*/,
	const FString& /*ArgsJson*/,
	FEGA_ToolExecutionOutcome& /*InOutOutcome*/);

/**
 * Worldview-agnostic ownership norm declaring whether anyone may freely use/take from this SmartObject,
 * whether taking requires payment, or whether unauthorized use is theft/trespassing.
 */
UENUM(BlueprintType)
enum class EEGA_OwnershipNorm : uint8
{
	PublicFree				UMETA(DisplayName = "Public Free (Open to All)"),
	PrivateOwned			UMETA(DisplayName = "Private Owned (Owner Free, Non-Owner Trespass/Theft)"),
	MerchantStock			UMETA(DisplayName = "Merchant Stock (Purchase Normally, Unpaid Taking = Theft)"),
	RestrictedAuthority		UMETA(DisplayName = "Restricted Authority (Profession / Clearance Required)")
};

/**
 * Data-driven semantic verb specification declared directly on a SmartObject (EGA v3 Pillar 3).
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENT_API FEGA_AffordanceVerbSpec
{
	GENERATED_BODY()

	/** Verb identifier (e.g. `eat`, `buy`, `steal`, `work`, `sleep`, `hack_terminal`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	FName VerbName = NAME_None;

	/** Concise description of what this verb accomplishes or yields. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	FString OutcomeSummary;

	/** Optional knowledge/clearance tags required to perform this verb legally. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject", meta = (Categories = "EGA.Knowledge"))
	FGameplayTagContainer RequiredTags;

	/** True when performing this verb as a non-owner constitutes an observable crime. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	bool bCountsAsCrimeIfNonOwner = false;
};

/**
 * Unified UE 5.9 SmartObject + Semantic Affordance component bridging real `USmartObjectSubsystem` slot lifecycle
 * (`RegisterSmartObject` -> `MarkSlotAsClaimed` -> `MarkSlotAsOccupied` -> `MarkSlotAsFree`) with EGA's
 * `IEGA_WorldInteractablePort`, Slot 6 automatic nearby-affordance discovery, and **profession/knowledge permission gating**.
 *
 * Profession-restricted SmartObjects (e.g. `Workbench_Craft_01` requiring `EGA.Knowledge.MasterCraftsman`) are enforced
 * at BOTH layers:
 * 1. Slot 6 prompt summary marks `[专职受限-无权操作]` for unqualified NPCs.
 * 2. C++ server-authoritative `CanActorUseSmartObject` / `TryClaimAndOccupySlot` hard-rejects unauthorized NPCs with
 *    `Unauthorized_Profession_SmartObject`, routing rejection directly to `@Depth 0`.
 */
UCLASS(ClassGroup = (EmbodiedAgent), meta = (BlueprintSpawnableComponent))
class EMBODIEDGAMEAGENT_API UEGA_SmartObjectAffordanceComponent
	: public UActorComponent
	, public IEGA_WorldInteractablePort
{
	GENERATED_BODY()

public:
	UEGA_SmartObjectAffordanceComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// --------------------------------------------------------------------------------------------
	// Authoring Configuration
	// --------------------------------------------------------------------------------------------

	/** Canonical SmartObject affordance ID (e.g. `Chair_Oak_01`, `Bed_Cot_01`, `Door_Courtyard_01`, `Workbench_Craft_01`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	FName ObjectId = NAME_None;

	/** Human-readable name exposed in Slot 6 prompt affordances and 3D showcase billboards. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	FText DisplayName;

	/** Semantic `EGA.Interactable.*` category tag. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject", meta = (Categories = "EGA.Interactable"))
	FGameplayTag InteractableTag;

	/** Allowed high-level sub-verbs for `UseSmartObject` (e.g. `sit`, `sleep`, `open`, `close`, `use`, `work`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	TArray<FName> SupportedActions;

	/** Physical body posture applied while an NPC occupies this SmartObject slot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	EEGA_NPCPosture TargetPosture = EEGA_NPCPosture::Standing;

	/**
	 * Optional profession/knowledge permission tags required to operate this SmartObject.
	 * Empty = public SmartObject usable by any human NPC (chairs, beds, normal doors).
	 * Non-empty (e.g. `EGA.Knowledge.MasterCraftsman`) = profession-restricted; unauthorized NPCs are hard-rejected!
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject", meta = (Categories = "EGA.Knowledge"))
	FGameplayTagContainer RequiredKnowledgeTags;

	/** Optional human-readable profession qualification label displayed in Slot 6 & 3D status billboards. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	FText RestrictedProfessionLabel;

	/**
	 * When true, reserves an exclusive slot via UE 5.9 `USmartObjectSubsystem` (`MarkSlotAsClaimed` -> `MarkSlotAsOccupied`)
	 * until released (`MarkSlotAsFree`). Set false for stateless toggleable doors (`open` / `close`).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	bool bRequireSmartObjectSlotClaim = true;

	/** Automatically synthesizes & registers a runtime `USmartObjectDefinition` on `BeginPlay` if none is authored on `USmartObjectComponent`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	bool bAutoRegisterSmartObjectOnBeginPlay = true;

	/** Local approach/slot offset relative to the owning actor transform. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	FVector SlotApproachOffset = FVector(95.0f, 0.0f, 0.0f);

	/** Local facing rotation relative to the owning actor transform when occupying the slot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	FRotator SlotApproachRotation = FRotator(0.0f, 180.0f, 0.0f);

	/** Default usage hold duration in seconds when an action omits an explicit duration. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject", meta = (ClampMin = "0.0"))
	float DefaultUseDurationSeconds = 4.0f;

	/** Optional progressive Skill DataAssets hot-mounted onto the occupying NPC while holding this SmartObject slot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	TArray<TObjectPtr<UEGA_SkillDataAsset>> StationProgressiveSkills;

	/** Optional geographic location tag temporarily applied while occupying this SmartObject. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject", meta = (Categories = "EGA.Location"))
	FGameplayTag StationLocationTag;

	// --------------------------------------------------------------------------------------------
	// EGA v3 Pillar 3: Worldview-Agnostic Self-Declaring Semantic Affordances
	// --------------------------------------------------------------------------------------------

	/** Needs or goals satisfied by interacting with this SmartObject (e.g. `Sim.Stat.Hunger`, `EGA.Goal.Rest`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject|Semantics", meta = (Categories = "Sim.Stat,EGA.Goal"))
	FGameplayTagContainer SatisfiesNeedTags;

	/** Ownership norm declaring free public access vs private ownership vs merchant stock vs authority clearance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject|Semantics")
	EEGA_OwnershipNorm OwnershipNorm = EEGA_OwnershipNorm::PublicFree;

	/** Logical owner entity ID (`NAME_None` for public props; NPC or Player ID for owned beds/stalls/vaults). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject|Semantics")
	FName OwnerEntityId = NAME_None;

	/** Optional rich semantic verb descriptors exposed to `search_world_affordances`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject|Semantics")
	TArray<FEGA_AffordanceVerbSpec> SemanticVerbs;

	// --------------------------------------------------------------------------------------------
	// EGA v4 Tier-3 Dynamic SmartObject Station Toolset (O(1) Hot-Mount when Near or Claimed)
	// --------------------------------------------------------------------------------------------

	/** Optional unique Tier-3 station Toolset identifier (e.g. `Station_ForgeAnvil`, `Station_MarketStall`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject|Toolset")
	FName StationToolsetId = NAME_None;

	/** Concise one-line summary shown when this station Toolset is dynamically mounted for a proximate/occupying caller. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject|Toolset")
	FString StationToolsetSummary;

	/** Optional Tier-3 station-specific tools dynamically hot-mounted ONLY while caller is claiming or within `StationToolsetMountRadiusCm`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject|Toolset")
	TArray<FEGA_ToolSchema> StationTools;

	/** Spatial proximity radius in cm within which this SmartObject's Tier-3 `StationTools` hot-mount for qualified callers. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject|Toolset", meta = (ClampMin = "50.0"))
	float StationToolsetMountRadiusCm = 350.0f;

	/** Native delegate fired when a caller invokes one of this SmartObject's Tier-3 `StationTools`. */
	FOnEGAStationToolInvokedNative OnStationToolInvokedNative;

	/** EGA v5: Data-driven crafting/processing recipes exposed symmetrically to Players and NPCs via `IEGA_ParameterizedStationPort`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject|Station")
	TArray<FEGA_StationRecipeSpec> StationRecipes;

	// --------------------------------------------------------------------------------------------
	// Replicated Runtime State
	// --------------------------------------------------------------------------------------------

	/** True when this door/prop is physically locked (blocks `open`/`use`/`work`). */
	UPROPERTY(ReplicatedUsing = OnRep_AffordanceState, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	bool bIsLocked = false;

	/** True when a toggleable door/container prop is currently open. */
	UPROPERTY(ReplicatedUsing = OnRep_AffordanceState, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|SmartObject")
	bool bIsOpen = false;

	/** Replicated logical NPC ID currently occupying this SmartObject slot (`NAME_None` if free). */
	UPROPERTY(ReplicatedUsing = OnRep_AffordanceState, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|SmartObject")
	FName CurrentOccupantId = NAME_None;

	/** Replicated tracked stock count (`-1` = infinite/untracked prop; `>=0` = tracked finite stock). */
	UPROPERTY(ReplicatedUsing = OnRep_AffordanceState, BlueprintReadOnly, Category = "EGA|SmartObject")
	int32 ReplicatedStockCount = -1;

	/** Replicated maximum tracked stock capacity (`0` = untracked prop). */
	UPROPERTY(ReplicatedUsing = OnRep_AffordanceState, BlueprintReadOnly, Category = "EGA|SmartObject")
	int32 ReplicatedMaxStockCount = 0;

	/** True when this shop/stall is permanently closed (e.g. proprietor permanently deceased). */
	UPROPERTY(ReplicatedUsing = OnRep_AffordanceState, BlueprintReadOnly, Category = "EGA|SmartObject")
	bool bShopPermanentlyClosed = false;

	/** Fired on Server & Clients whenever lock/open/occupancy state changes. */
	FSimpleMulticastDelegate OnAffordanceStateChanged;

public:
	/** Ensures the owner's `USmartObjectComponent` has a valid `USmartObjectDefinition` and is registered with `USmartObjectSubsystem`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|SmartObject")
	bool EnsureRuntimeSmartObjectRegistered();

	/** Returns true when `RequestingActor` holds all `RequiredKnowledgeTags` (always true if `RequiredKnowledgeTags` is empty). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|SmartObject")
	bool DoesActorHaveRequiredProfession(const AActor* RequestingActor) const;

	/** EGA v5.0.1: Returns true when `RequestingActor` (NPC or Player) holds an active `FEGA_StandingAuthorization` for this SmartObject. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|SmartObject")
	bool HasActiveStandingAuthorizationForActor(const AActor* RequestingActor, FName RequestedAction = NAME_None) const;

	/** Non-mutating readiness & permission check enforcing profession tags, standing authorizations, lock state, and slot occupancy. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|SmartObject")
	bool CanActorUseSmartObject(const AActor* RequestingActor, FName RequestedAction, FString& OutBlockedReason) const;

	/**
	 * Server-authoritative SmartObject operation:
	 * - Enforces `HasAuthority()`, `RequiredKnowledgeTags` (`Unauthorized_Profession_SmartObject`), and lock state.
	 * - For slot-claimed objects: claims & occupies a real UE 5.9 `USmartObjectSubsystem` slot and returns `OutClaimHandle` + `OutSlotTransform`.
	 * - For toggleable doors (`!bRequireSmartObjectSlotClaim`): mutates `bIsOpen` (`open` / `close`).
	 */
	bool TryClaimAndOccupySlot(
		AActor* UserActor,
		FName RequestedAction,
		FSmartObjectClaimHandle& OutClaimHandle,
		FTransform& OutSlotTransform,
		FString& OutFailureReason);

	/** Server-authoritative slot release calling UE 5.9 `USmartObjectSubsystem::MarkSlotAsFree` (never deprecated `Release`). */
	bool ReleaseClaimedSlot(AActor* UserActor, FSmartObjectClaimHandle& InOutClaimHandle);

	/** Releases any currently held occupant slot on the server (e.g. showcase reset / pedestal toggle). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|SmartObject")
	bool ForceReleaseCurrentOccupant();

	/** Server-authoritative lock toggle for lockable SmartObject doors/props. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|SmartObject")
	void SetLockedAuthoritative(bool bNewLocked);

	/** Server-authoritative open/close toggle for door SmartObjects. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|SmartObject")
	void SetOpenAuthoritative(bool bNewOpen);

	/** Server-authoritative finite stock setter (`NewMaxStockCount == 0` resets to untracked infinite stock). */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "EGA|SmartObject")
	void SetTrackedStockAuthoritative(int32 NewStockCount, int32 NewMaxStockCount);

	/** Server-authoritative permanent shop closure toggle (e.g. proprietor deceased). */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "EGA|SmartObject")
	void SetShopClosedAuthoritative(bool bNewClosed);

	UFUNCTION(BlueprintPure, Category = "EGA|SmartObject")
	bool IsDepletedStock() const { return ReplicatedMaxStockCount > 0 && ReplicatedStockCount <= 0; }

	UFUNCTION(BlueprintPure, Category = "EGA|SmartObject")
	int32 GetTrackedStockCount() const { return ReplicatedStockCount; }

	UFUNCTION(BlueprintPure, Category = "EGA|SmartObject")
	int32 GetTrackedMaxStockCount() const { return ReplicatedMaxStockCount; }

	UFUNCTION(BlueprintPure, Category = "EGA|SmartObject")
	bool IsShopPermanentlyClosed() const { return bShopPermanentlyClosed; }

	/** Returns true when a slot is currently occupied by an actor. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|SmartObject")
	bool IsOccupied() const { return CurrentOccupantActor.IsValid() || !CurrentOccupantId.IsNone(); }

	/** Returns the current occupant actor if valid. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|SmartObject")
	AActor* GetCurrentOccupantActor() const { return CurrentOccupantActor.Get(); }

	/** Formats a concise deterministic Slot 6 affordance summary tailored to `ObserverActor`'s profession permissions. */
	FString DescribeAffordanceForPrompt(const AActor* ObserverActor, float DistanceCm) const;

	/** Returns true when this SmartObject declares a dynamic Tier-3 station toolset (`StationToolsetId` + `StationTools`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|SmartObject|Toolset")
	bool HasDynamicStationToolset() const { return !StationToolsetId.IsNone() && !StationTools.IsEmpty(); }

	/** Materializes a transient `FEGA_RegisteredToolset` (Tier 3) bound to this SmartObject's `StationTools` and `OnStationToolInvokedNative`. */
	bool BuildDynamicStationToolset(FEGA_RegisteredToolset& OutToolset) const;

	/** EGA v5: Finds the `IEGA_ParameterizedStationPort` implemented by the owning Actor or any sibling component (`nullptr` if none). */
	IEGA_ParameterizedStationPort* FindParameterizedStationPort() const;

	// --------------------------------------------------------------------------------------------
	// IEGA_WorldInteractablePort
	// --------------------------------------------------------------------------------------------
	virtual FGameplayTag GetInteractablePortTag() const override { return InteractableTag; }
	virtual FName GetInteractablePortId() const override;
	virtual FVector GetInteractionApproachLocation(const AActor* RequestingActor) const override;
	virtual bool CanInteractWithPort(const AActor* RequestingActor, FName ItemOrParamId, FString& OutBlockedReason) const override;
	virtual bool ExecutePortInteraction(
		AActor* RequestingActor,
		FName ItemOrParamId,
		const FString& ExtraArgsJson,
		FString& OutFailureReason) override;

protected:
	UFUNCTION()
	void OnRep_AffordanceState();

private:
	USmartObjectComponent* FindOwnerSmartObjectComponent() const;
	FName ResolveActorLogicalId(const AActor* Actor) const;
	FTransform ComputeFallbackSlotWorldTransform() const;

private:
	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> CurrentOccupantActor;

	UPROPERTY(Transient)
	FSmartObjectClaimHandle ActiveClaimHandle;

	UPROPERTY(Transient)
	TObjectPtr<USmartObjectDefinition> RuntimeGeneratedDefinition = nullptr;
};
