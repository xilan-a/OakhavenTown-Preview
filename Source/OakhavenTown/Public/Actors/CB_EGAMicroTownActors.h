// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Ports/EGA_CorePorts.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_EpistemicContractTypes.h"
#include "CB_EGAMicroTownActors.generated.h"

class ACB_EGAMicroTownSmartPropActor;
class ACB_EGATownNPCCharacter;
class UBoxComponent;
class UEGA_CharacterCardDataAsset;
class UEGA_SkillDataAsset;
class UEGA_SmartObjectAffordanceComponent;
class UEI_InteractableComponent;
class UEI_InteractorComponent;
class UNI_InventoryBaseComponent;
class UPrimitiveComponent;
class USceneComponent;
class USmartObjectComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTextRenderComponent;
struct FCB_EGADoorOperationResult;
struct FEGA_ToolExecutionOutcome;

DECLARE_MULTICAST_DELEGATE_FiveParams(
	FCB_OnEGASmartPropStockMutated,
	ACB_EGAMicroTownSmartPropActor* /*PropActor*/,
	int32 /*NewStockCount*/,
	int32 /*MaxStockCount*/,
	AActor* /*Actor*/,
	bool /*bIsTheft*/);

/**
 * Miniature Town Living World SmartObject Prop Actor (chairs, beds, stoves, dining tables, market stalls,
 * craft workbenches, doors, well, and edible food pickup tables) using already-downloaded project StaticMeshes.
 *
 * Dual-interface design:
 * - NPCs interact via `USmartObjectComponent` + `UEGA_SmartObjectAffordanceComponent`.
 * - Players interact in PIE via `ExampleInteraction` (`UEI_InteractableComponent` + `InteractionBox` blocking
 *   `ECC_GameTraceChannel2`), with server-authoritative state updates and player toast feedback.
 */
UCLASS(BlueprintType, Blueprintable)
class OAKHAVENTOWN_API ACB_EGAMicroTownSmartPropActor
	: public AActor
	, public IEGA_ParameterizedStationPort
{
	GENERATED_BODY()

public:
	ACB_EGAMicroTownSmartPropActor();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	// ~Begin IEGA_ParameterizedStationPort
	virtual FName GetStationObjectId() const override;
	virtual FText GetStationDisplayName() const override;
	virtual FName GetStationOwnerEntityId() const override;
	virtual void GetStationRecipes(TArray<FEGA_StationRecipeSpec>& OutRecipes) const override;
	virtual bool CanActorExecuteStationRecipe(
		const AActor* Actor,
		FName ActorEntityId,
		FName RecipeId,
		FString& OutErrorCode,
		FString& OutBlockedReason) const override;
	virtual FEGA_StationExecutionResult ExecuteStationRecipeAuthoritative(
		AActor* Actor,
		FName ActorEntityId,
		FName RecipeId,
		int32 BatchCount = 1) override;
	// ~End IEGA_ParameterizedStationPort

	/** Configures this prop as a parameterized Actor-parity production station (recipes, ownership, Tier-3 toolset). */
	void ConfigureParameterizedStation(
		FName InToolsetId,
		FName InOwnerEntityId,
		bool bPrivateOwned,
		const TArray<FEGA_StationRecipeSpec>& InRecipes);

	/** Enables SimTime perishability on visible stock (e.g. `Pantry_PerishableCrate_01`). */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA|Stock")
	void ConfigurePerishableStock(float InPerishAfterSimHours = 16.0f);

	/** Evaluates perishable deadline against current SimTime and spoils remaining stock to 0 once expired. */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|EGA|Stock")
	bool EvaluatePerishableSpoilageAuthoritative(double ExplicitSimHours = -1.0);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|Stock")
	bool IsStockSpoiled() const { return bStockSpoiled; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|Stock")
	float GetRemainingFreshnessSimHours() const;

	static constexpr int32 MaxStockSlotMeshPool = 6;
	static const FName DefaultTownNoticeBoardId;
	static const FName LegacyGuardWatchPostId;

	FCB_OnEGASmartPropStockMutated OnStockMutated;

	/** Returns true when this prop acts as a public Town Notice & Bounty Board (`TownNoticeBoard_01` or alias `GuardPost_Watch_01`). */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|NoticeBoard")
	bool IsTownNoticeBoardProp() const;

	/** Returns the canonical BoardId for this notice board prop (`TownNoticeBoard_01` by default). */
	UFUNCTION(BlueprintPure, Category = "OakhavenTown|NoticeBoard")
	FName GetTownNoticeBoardId() const;

	/** Upgrades this prop into a public-access Notice & Bounty Board (Public ownership, `read_board`/`post_quest`, F-key Slate UI). */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|NoticeBoard")
	void ConfigureAsPublicTownNoticeBoard(FName InBoardId = NAME_None);

	/** Opens the Town Notice Board UI for the interacting player actor (server-safe, triggers owning Client RPC). */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|NoticeBoard")
	bool OpenNoticeBoardForInteractor(AActor* InteractorActor);

	/** Executes authoritative physical door/container operations (`open`/`close`/`unlock`/`lock`) for EGA `world_operate_door_or_container`. */
	bool ExecuteAuthoritativeDoorOperation(
		AActor* CallerActor,
		FName CallerEntityId,
		FName Operation,
		FCB_EGADoorOperationResult& InOutResult);

	/** Synchronizes display prop `VisualStockCount` and `AffordanceComponent` tracked stock strictly from live owner merchant NI inventory. */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|EGA|Stock")
	void SyncVisibleStockFromOwnerNI();

	/** Configures visible countable stock, item mesh slots, pricing, and shop ownership. */
	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA|Stock")
	void ConfigureVisibleStock(
		FName InItemId,
		FGameplayTag InItemTag,
		int32 InInitialStock,
		int32 InMaxStock,
		int32 InUnitPriceCoins,
		FName InOwnerShopNPCId,
		UStaticMesh* InItemMesh,
		const TArray<FVector>& InLocalOffsets,
		FVector InMeshScale = FVector(1.0f));

	/** Server-authoritative stock consumption with optional inventory grant and theft flag. */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|EGA|Stock")
	bool TryConsumeStockAuthoritative(int32 Quantity, AActor* ConsumerActor, bool bGrantToConsumerInventory = true, bool bIsTheft = false);

	/** Server-authoritative stock replenishment clamped to MaxVisualStock. */
	UFUNCTION(BlueprintAuthorityOnly, BlueprintCallable, Category = "OakhavenTown|EGA|Stock")
	bool TryAddStockAuthoritative(int32 Quantity, AActor* ProducerActor);

	/**
	 * Server-authoritative real NI purchase for an NPC (or actor) interacting with a `MerchantStock` SmartObject:
	 * debits Buyer NI wallet, credits living Owner NI wallet, decrements stock, and grants real `StockItemTag` into Buyer NI inventory.
	 */
	bool TryPurchaseStockForNPCAuthoritative(
		AActor* BuyerActor,
		int32 RequestedQuantity,
		int32& OutPurchasedQty,
		int32& OutTotalCost,
		FString& OutReason);

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|Stock")
	int32 GetVisualStockCount() const { return VisualStockCount; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|Stock")
	int32 GetMaxVisualStock() const { return MaxVisualStock; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|Stock")
	bool IsSoldOutOrEmpty() const { return bEnableVisibleStock && MaxVisualStock > 0 && VisualStockCount <= 0; }

	UFUNCTION(BlueprintPure, Category = "OakhavenTown|EGA|Stock")
	int32 GetVisibleStockSlotMeshCount() const;

	UFUNCTION(BlueprintCallable, Category = "OakhavenTown|EGA|Stock")
	void SyncStockSlotMeshVisibility();

	/** Configures mesh, SmartObject ObjectId, semantic interactable tag, allowed actions, posture, & optional label. */
	void ConfigureSmartProp(
		FName InObjectId,
		const FText& InDisplayName,
		FGameplayTag InInteractableTag,
		const TArray<FName>& InSupportedActions,
		EEGA_NPCPosture InTargetPosture,
		bool bInRequireSlotClaim,
		UStaticMesh* InMeshAsset,
		const FVector& InMeshScale = FVector::OneVector,
		const FVector& InApproachOffset = FVector(110.0f, 0.0f, 0.0f));

	/** Recomputes mesh grounding offset, EI interaction box bounds, prompt height, and overhead label height from mesh bounds. */
	UFUNCTION(BlueprintCallable, Category = "MicroTown|SmartObject")
	void RefreshPropGeometryAndInteractionBounds();

	/** Synchronizes `PropInteractable` display/tooltip text with current affordance tag, lock/open state, and occupancy. */
	UFUNCTION(BlueprintCallable, Category = "MicroTown|SmartObject")
	void RefreshInteractionPrompt();

	UFUNCTION(BlueprintPure, Category = "MicroTown|SmartObject")
	UEGA_SmartObjectAffordanceComponent* GetAffordanceComponent() const { return AffordanceComponent; }

	UFUNCTION(BlueprintPure, Category = "MicroTown|SmartObject")
	UStaticMeshComponent* GetPropMeshComponent() const { return PropMeshComponent; }

	UFUNCTION(BlueprintPure, Category = "MicroTown|SmartObject")
	UEI_InteractableComponent* GetInteractableComponent() const { return PropInteractable; }

	UFUNCTION(BlueprintPure, Category = "MicroTown|SmartObject")
	UBoxComponent* GetInteractionBox() const { return InteractionBox; }

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MicroTown|SmartObject")
	FText OverheadLabelText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MicroTown|SmartObject")
	bool bShowOverheadLabel = true;

	/** When true, compensates `PropMeshComponent` relative Z from local mesh `Min.Z` so the bottom rests flush on actor Z=0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MicroTown|SmartObject")
	bool bAutoGroundPropMeshToRoot = true;

	/** Door swing angle in degrees when opened by a player or NPC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MicroTown|SmartObject", meta = (ClampMin = "-160.0", ClampMax = "160.0"))
	float DoorOpenYawDegrees = -95.0f;

	/** When true, player F-interaction advances the authoritative UDSC time-of-day across daily life phases. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MicroTown|SmartObject")
	bool bEnableTimePeriodSkip = false;

	/** When true, this SmartProp acts as the public Town Notice & Bounty Board (`F` opens Player Notice Board Slate UI). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|NoticeBoard")
	bool bIsTownNoticeBoard = false;

	/** Optional explicit BoardId used by SDQ dynamic quests posted on this board (defaults to `TownNoticeBoard_01`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|NoticeBoard")
	FName NoticeBoardId = TEXT("TownNoticeBoard_01");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Stock")
	bool bEnableVisibleStock = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Stock")
	FName StockItemId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Stock", meta = (Categories = "GameItems"))
	FGameplayTag StockItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_VisualStockCount, Category = "OakhavenTown|EGA|Stock", meta = (ClampMin = "0"))
	int32 MaxVisualStock = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_VisualStockCount, Category = "OakhavenTown|EGA|Stock", meta = (ClampMin = "0"))
	int32 VisualStockCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Stock", meta = (ClampMin = "0"))
	int32 UnitPriceCoins = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Stock")
	FName OwnerShopNPCId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Stock")
	TSoftObjectPtr<UStaticMesh> StockSlotItemMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Stock")
	TArray<FVector> StockSlotLocalOffsets;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Stock")
	FVector StockSlotMeshScale = FVector(1.0f);

	/** When true (standalone food props without plate/table base), hides PropMeshComponent when VisualStockCount == 0. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Stock")
	bool bHideBasePropMeshWhenSoldOut = false;

	/** When true, uncollected stock spoils after `PerishAfterSimHours` simulated hours (`Pantry_PerishableCrate_01`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Stock")
	bool bPerishableStock = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Stock", meta = (ClampMin = "0.5"))
	float PerishAfterSimHours = 16.0f;

	UPROPERTY(ReplicatedUsing = OnRep_VisualStockCount, VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|EGA|Stock")
	bool bStockSpoiled = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|EGA|Stock")
	double PerishDeadlineSimHours = -1.0;

	/** Declarative recipes supported by this Actor-parity production station (synced to `AffordanceComponent->StationRecipes`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Station")
	TArray<FEGA_StationRecipeSpec> StationRecipes;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|EGA|Stock")
	TObjectPtr<UNI_InventoryBaseComponent> PropStockInventoryComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|EGA|Stock")
	TArray<TObjectPtr<UStaticMeshComponent>> StockSlotMeshComponents;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OakhavenTown|EGA|Door")
	FName DoorOwnerNPCId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "OakhavenTown|EGA|Door")
	TObjectPtr<UBoxComponent> AutoNPCDoorSensorBox = nullptr;

protected:
	UFUNCTION()
	void HandlePropInteracted(UEI_InteractorComponent* Interactor, UEI_InteractableComponent* Interactable, bool bIsLocal);

	UFUNCTION()
	void OnRep_PropVisualState();

	UFUNCTION()
	void OnRep_VisualStockCount();

	UFUNCTION()
	void HandleOwnerShopInventoryChanged();

	UFUNCTION()
	void HandleAutoNPCDoorBeginOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex,
		bool bFromSweep,
		const FHitResult& SweepResult);

	UFUNCTION()
	void HandleAutoNPCDoorEndOverlap(
		UPrimitiveComponent* OverlappedComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex);

	void ConfigureAutoNPCDoorSensor(bool bUpdateRuntimeBindings = false);
	void PopulateSemanticAffordanceMetadata();
	/** Configures EGA v4 Tier-3 dynamic spatial/claim station toolsets (`Station_MarketStall`, `Station_ForgeAnvil`, `Station_TavernCounter`). */
	void ConfigureTier3StationToolsetMetadata();
	void TryAutoCloseDoorAfterNPCExit();
	void HandleAffordanceStateChanged();
	void HandleStationToolInvoked(
		AActor* CallerActor,
		UEGA_SmartObjectAffordanceComponent* StationComponent,
		const FString& ToolName,
		const FString& ArgsJson,
		FEGA_ToolExecutionOutcome& InOutOutcome);
	void HandleObservedHourChanged(int32 NewHour, const struct FUDSC_TimeWeatherState& State);
	void ApplyPropVisualState(bool bSnapDoorImmediate = false);

	UPROPERTY(ReplicatedUsing = OnRep_PropVisualState, VisibleAnywhere, BlueprintReadOnly, Category = "MicroTown|SmartObject")
	bool bDoorSwungOpen = false;

	UPROPERTY(ReplicatedUsing = OnRep_PropVisualState, VisibleAnywhere, BlueprintReadOnly, Category = "MicroTown|SmartObject")
	bool bPropActivated = false;

	UPROPERTY(ReplicatedUsing = OnRep_PropVisualState, VisibleAnywhere, BlueprintReadOnly, Category = "MicroTown|SmartObject")
	int32 PlayerInteractionCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MicroTown|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MicroTown|Components")
	TObjectPtr<UStaticMeshComponent> PropMeshComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MicroTown|Components")
	TObjectPtr<UBoxComponent> InteractionBox = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MicroTown|Components")
	TObjectPtr<UEI_InteractableComponent> PropInteractable = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MicroTown|Components")
	TObjectPtr<USmartObjectComponent> SmartObjectComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MicroTown|Components")
	TObjectPtr<UEGA_SmartObjectAffordanceComponent> AffordanceComponent = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MicroTown|Components")
	TObjectPtr<UTextRenderComponent> LabelTextComponent = nullptr;

private:
	FDelegateHandle AffordanceStateChangedHandle;
	FDelegateHandle StationToolInvokedHandle;
	FDelegateHandle TimeHourChangedHandle;
	TWeakObjectPtr<class UUDSC_TimeWeatherComponent> BoundTimeWeatherComponent;
	TWeakObjectPtr<UNI_InventoryBaseComponent> BoundOwnerShopInventory;
	FTimerHandle AutoCloseDoorTimerHandle;
	FName LastAutoDoorNPCId = NAME_None;
	float CurrentDoorYawDeg = 0.0f;
	bool bUnlockedForActiveVisit = false;
	bool bSyncingVisibleStock = false;
};

/**
 * Miniature Town Living Simulation Director placed in `/Game/0_Cooker/Maps/L_EGA_MicroTown`.
 *
 * Server-authoritative BeginPlay bootstrap:
 * 1. Ensures `UEGA_MemorySubsystem` isolated session & `UCB_EmbodiedAgentBridgeWiring::BindHostPortsToWorld`.
 * 2. Attaches Core 6 permanent primitives (`DA_EGA_Skill_UniversalEmbodied`) + Context 2 hot-mount candidates
 *    (`DA_EGA_Skill_Commerce` / `DA_EGA_Skill_CrisisResponse`) to every `ACB_EGATownNPCCharacter` in the micro-town,
 *    strictly preserving `<= 8` active MCP tools!
 * 3. Seeds diverse initial physiological needs (`Hunger / Energy / Social / Fatigue`) and `ArchetypeStyleTag` + `VoiceId`
 *    so within the first 10-30s of PIE the village exhibits living reflections, eating, resting, patrolling, and
 *    real multi-turn NPC-to-NPC conversations — all streamed live to `Saved/EGA/LivePIE/pie_live_latest.jsonl`.
 */
UCLASS(BlueprintType, Blueprintable)
class OAKHAVENTOWN_API ACB_EGAMicroTownDirectorActor : public AActor
{
	GENERATED_BODY()

public:
	ACB_EGAMicroTownDirectorActor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Optional override interval (seconds) for driving `UEGA_HarnessWorldSubsystem::TickAutonomousWorldSimulation`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MicroTown|Autonomy", meta = (ClampMin = "0.25", ClampMax = "5.0"))
	float AutonomyTickIntervalSeconds = 1.0f;

	/** When true, schedules an organic starter peer conversation 6 seconds into PIE so testers see multi-turn dialogue promptly. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MicroTown|Autonomy")
	bool bScheduleInitialTownBanter = true;

	/** When true, spawns non-replicated Ultra_Dynamic_Sky & Ultra_Dynamic_Weather on render worlds and binds them to UDSC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MicroTown|UDSC")
	bool bEnableUDSVisualSkyAndWeather = true;

	/** Interval (seconds) for smoothly updating MicroTown night lanterns & fallback sun lighting against UDSC time-of-day. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MicroTown|UDSC", meta = (ClampMin = "0.1", ClampMax = "5.0"))
	float LightingSyncIntervalSeconds = 0.5f;

	/** Immediately synchronizes MicroTown night lanterns & fallback sun lighting with the current UDSC time-of-day. */
	UFUNCTION(BlueprintCallable, Category = "MicroTown|UDSC")
	void RefreshMicroTownLightingNow();

private:
	void EnsureMicroTownUDSVisualRig();
	void HandleTimeWeatherStateChanged(const struct FUDSC_TimeWeatherState& NewState);
	void BootstrapMicroTownNPCs();
	void TickMicroTownAutonomy();
	void TriggerInitialTownBanter();
	UEGA_SkillDataAsset* ResolveOrBuildCore6UniversalSkill();
	UEGA_SkillDataAsset* ResolveOrBuildCommerceSkill();
	UEGA_SkillDataAsset* ResolveOrBuildCrisisSkill();

	FTimerHandle AutonomyTimerHandle;
	FTimerHandle InitialBanterTimerHandle;
	FTimerHandle LightingSyncTimerHandle;
	FDelegateHandle TimeWeatherStateChangedHandle;
	TWeakObjectPtr<class UUDSC_TimeWeatherComponent> BoundTimeWeatherComponent;
	TWeakObjectPtr<AActor> SpawnedUDSSkyActor;
	TWeakObjectPtr<AActor> SpawnedUDWWeatherActor;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> RuntimeTransientAssets;
};
