// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GameplayTagAssetInterface.h"
#include "GameplayTagContainer.h"
#include "Ports/EGA_CorePorts.h"
#include "EGA_ProvingGroundsCharacter.generated.h"

class AEGA_InteractivePedestalActor;
class AEGA_TavernNPCCharacter;
class UAIPerceptionStimuliSourceComponent;
class UCameraComponent;
class USpringArmComponent;
class UStaticMeshComponent;
struct FStreamableHandle;

/**
 * Playable Showcase Character for `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds`.
 *
 * Provides:
 * - Smooth 3rd-person exploration camera + close-up over-the-shoulder NPC dialogue camera
 * - Visible humanoid player body + toggleable **Red Cloak & Mask Hood** disguise meshes (`MaskHood + RedCloak`)
 * - Toggleable **Held Bloody Silver Dagger** (`Bloody_Silver_Dagger`) courtroom physical evidence mesh
 * - Direct implementation of `IEGA_AppearancePort`, `IEGA_InventoryPort`, `IEGA_SensoryEventSourcePort`, and `IGameplayTagAssetInterface`
 * - `UAIPerceptionStimuliSourceComponent` so `AEGA_NPCAIController` sight/hearing perceives the player reliably
 * - `380cm` nearest-interactable scanner targeting `AEGA_TavernNPCCharacter` and `AEGA_InteractivePedestalActor`.
 */
UCLASS(BlueprintType, Blueprintable)
class EMBODIEDGAMEAGENTLEVEL_API AEGA_ProvingGroundsCharacter
	: public ACharacter
	, public IEGA_AppearancePort
	, public IEGA_InventoryPort
	, public IEGA_SensoryEventSourcePort
	, public IGameplayTagAssetInterface
{
	GENERATED_BODY()

public:
	AEGA_ProvingGroundsCharacter();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Maximum interaction scan distance in centimeters (defaults to `380cm`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Interaction", meta = (ClampMin = "100.0", ClampMax = "1000.0"))
	float InteractionScanRadiusCm = 380.0f;

	/** Active observable appearance/disguise tags (`EGA.Appearance.MaskHood` + `EGA.Appearance.RedCloak` when disguised). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Disguise", meta = (Categories = "EGA.Appearance"))
	FGameplayTagContainer ActiveAppearanceTags;

	/** Active physical/persona state tags (`EGA.State.Disguised`, `EGA.State.Bloodstained`). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Disguise", meta = (Categories = "EGA.State"))
	FGameplayTagContainer ActiveStateTags;

	/** Replicated disguise toggle state (`MaskHood + RedCloak`). */
	UPROPERTY(ReplicatedUsing = OnRep_DisguiseEquipped, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Disguise")
	bool bIsDisguiseEquipped = false;

	/** Replicated held courtroom physical evidence state (`Bloody_Silver_Dagger`). */
	UPROPERTY(ReplicatedUsing = OnRep_BloodyDaggerPresented, VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Evidence")
	bool bIsBloodyDaggerPresented = false;

	/** True when camera boom is zoomed into close-up NPC dialogue framing. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Camera")
	bool bDialogueCloseUpView = false;

	// --------------------------------------------------------------------------------------------
	// Disguise, Physical Evidence & Camera Controls
	// --------------------------------------------------------------------------------------------

	/** Equips or removes the Red Cloak & Mask Hood disguise, updating `ActiveAppearanceTags`, `ActiveStateTags`, and 3D meshes. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Disguise")
	void SetDisguiseEquipped(bool bEquip);

	UFUNCTION(Server, Reliable)
	void Server_SetDisguiseEquipped(bool bEquip);

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Disguise")
	bool IsDisguiseEquipped() const { return bIsDisguiseEquipped; }

	/** Presents or stows the held `Bloody_Silver_Dagger` courtroom evidence, updating `ActiveStateTags` and 3D blade mesh. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Evidence")
	void SetBloodyDaggerPresented(bool bPresent);

	UFUNCTION(Server, Reliable)
	void Server_SetBloodyDaggerPresented(bool bPresent);

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Evidence")
	bool IsBloodyDaggerPresented() const { return bIsBloodyDaggerPresented; }

	/** Resolves the anti-omniscience perceived identity key (`"Disguised_MaskHood_RedCloak"` when disguised, else `BaseSubjectKey`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Disguise")
	FName ResolvePerceivedIdentityKey(FName BaseSubjectKey = TEXT("Player")) const;

	/** Switches between 3rd-person exploration camera (`290cm`) and close-up dialogue view (`155cm`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Camera")
	void SetDialogueCloseUpView(bool bEnableCloseUp);

	/** Toggles 3rd-person vs close-up dialogue camera (`[V]` key). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Camera")
	void ToggleCameraView();

	/** Refreshes player tunic, Red Cloak, Mask Hood, and Bloody Silver Dagger dynamic materials and visibility. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Visuals")
	void RefreshPlayerVisualMeshes();

	// --------------------------------------------------------------------------------------------
	// 380cm Nearest-Interactable Scanner
	// --------------------------------------------------------------------------------------------

	/** Scans the level for the best `AEGA_TavernNPCCharacter` or `AEGA_InteractivePedestalActor` within `InteractionScanRadiusCm`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Interaction")
	AActor* ScanNearestInteractable();

	/** Returns the currently focused interactable actor (`nullptr` if none within `380cm`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Interaction")
	AActor* GetFocusedInteractable() const { return FocusedInteractableActor.Get(); }

	/** Returns the currently focused `AEGA_TavernNPCCharacter` (or `nullptr`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Interaction")
	AEGA_TavernNPCCharacter* GetFocusedNPC() const;

	/** Returns the currently focused `AEGA_InteractivePedestalActor` (or `nullptr`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Interaction")
	AEGA_InteractivePedestalActor* GetFocusedPedestal() const;

	/** Builds localized center-screen `[F]` interaction prompt text for `AEGA_LevelDebugHUD`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Interaction")
	FText GetInteractionPromptText() const;

	// --------------------------------------------------------------------------------------------
	// Component Accessors
	// --------------------------------------------------------------------------------------------

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Components")
	USpringArmComponent* GetCameraBoom() const { return CameraBoom; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Components")
	UCameraComponent* GetFollowCamera() const { return FollowCamera; }

	UStaticMeshComponent* GetRedCloakMesh() const { return RedCloakMesh; }
	UStaticMeshComponent* GetMaskHoodMesh() const { return MaskHoodMesh; }
	UStaticMeshComponent* GetBloodyDaggerMesh() const { return BloodyDaggerMesh; }

	// --------------------------------------------------------------------------------------------
	// IEGA_AppearancePort, IEGA_InventoryPort & IGameplayTagAssetInterface
	// --------------------------------------------------------------------------------------------

	virtual void GetActiveAppearanceTags(FGameplayTagContainer& OutAppearanceTags) const override;
	virtual bool IsCurrentlyDisguised() const override { return bIsDisguiseEquipped; }

	virtual bool HasItem(FName ItemId, int32 MinQuantity = 1) const override;
	virtual int32 GetItemQuantity(FName ItemId) const override;
	virtual bool TransferOrGiftItem(AActor* TargetRecipient, FName ItemId, int32 Quantity) override;
	virtual float QueryItemBaseCost(FName ItemId) const override;
	virtual bool GetHeldEvidenceDescriptor(FEGA_HeldEvidenceDescriptor& OutDescriptor) const override;

	/** Server-authoritative helper for granting player inventory stacks (used by sandbox/tests). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Inventory")
	bool AddPlayerItemAuthoritative(FName ItemId, int32 Quantity);

	virtual void GetOwnedGameplayTags(FGameplayTagContainer& TagContainer) const override;
	virtual bool DescribePerceivedSensoryCue(const AActor* ObserverActor, FEGA_PerceivedSensoryCue& OutCue) const override;

	/** Temporarily broadcasts a witnessable verb cue (e.g. `EGA.Verb.LethalAttack`) to nearby `AEGA_NPCAIController` sight/hearing. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Sensory")
	void BroadcastWitnessableVerbStimulus(
		UPARAM(meta = (Categories = "EGA.Verb")) FGameplayTag VerbTag,
		float DurationSeconds = 1.5f,
		FName VictimId = NAME_None,
		float NoiseRangeCm = 2800.0f,
		UPARAM(meta = (Categories = "EGA.Location")) FGameplayTag OptionalLocationTag = FGameplayTag());

	/** Clears the active witnessable verb stimulus immediately. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Sensory")
	void ClearActiveWitnessableVerbStimulus();

protected:
	UFUNCTION()
	void OnRep_DisguiseEquipped();

	UFUNCTION()
	void OnRep_BloodyDaggerPresented();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<UAIPerceptionStimuliSourceComponent> PerceptionStimuliSource = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<USpringArmComponent> CameraBoom = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<UCameraComponent> FollowCamera = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> PlayerTorsoMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> PlayerHeadMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> RedCloakMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> MaskHoodMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> BloodyDaggerMesh = nullptr;

private:
	void RebuildGameplayTagContainers();

	UPROPERTY(Transient, meta = (Categories = "EGA.Verb"))
	FGameplayTag ActiveWitnessableVerbTag;

	UPROPERTY(Transient, meta = (Categories = "EGA.Location"))
	FGameplayTag ActiveWitnessableLocationTag;

	FName ActiveWitnessableVictimId = NAME_None;
	bool bHasActiveWitnessableVerb = false;
	FTimerHandle VerbStimulusTimerHandle;

	TWeakObjectPtr<AActor> FocusedInteractableActor;
	TMap<FName, int32> ReceivedPlayerItems;
	TSharedPtr<FStreamableHandle> MannyMeshLoadHandle;
};
