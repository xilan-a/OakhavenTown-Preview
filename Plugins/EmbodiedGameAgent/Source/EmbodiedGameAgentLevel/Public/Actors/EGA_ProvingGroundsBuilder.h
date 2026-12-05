// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Actors/EGA_TavernSandboxActors.h"
#include "GameFramework/Actor.h"
#include "EGA_ProvingGroundsBuilder.generated.h"

class AEGA_SandboxLocationAnchorActor;
class AEGA_SandboxSensoryPropActor;
class ANavMeshBoundsVolume;
class APlayerStart;
class UBoxComponent;
class UEGA_CharacterCardDataAsset;
class UEGA_LorebookDataAsset;
class UEGA_SkillDataAsset;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTextRenderComponent;

/**
 * Default stocked item manifest entry exposed by `AEGA_ProvingGroundsBuilder` so
 * `AEGA_SandboxArenaManager` / `UEGA_ShowcaseWorldPortProvider` can seed authoritative NPC inventories.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENTLEVEL_API FEGA_ShowcaseStockItemEntry
{
	GENERATED_BODY()

	/** Canonical NPC owner identifier (e.g. "NPC_MerchantGarrick", "NPC_InnkeeperTom"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	FName OwnerNPCId = NAME_None;

	/** Canonical item identifier validated by the Sovereignty Gate. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	FString ItemId;

	/** Authoritative stocked quantity (`0` for hallucination-trap items like `Dragon_Blade`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase", meta = (ClampMin = "0"))
	int32 Quantity = 0;

	/** Base unit price in gold before `MinTradePriceFloorRatio` (`0.80`) clamping. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase", meta = (ClampMin = "0.0"))
	float BaseUnitCost = 0.0f;

	/** When true, `IEGA_QuestGuardPort` blocks trading or gifting this item (`Royal_Seal`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	bool bQuestLocked = false;
};

/**
 * Replicated 3D Floating Zone Billboard & Overlap Volume marking each of the 5 Exhibition Zones
 * inside `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds`.
 */
UCLASS(BlueprintType, Blueprintable)
class EMBODIEDGAMEAGENTLEVEL_API AEGA_ExhibitionZoneBillboard : public AActor
{
	GENERATED_BODY()

public:
	AEGA_ExhibitionZoneBillboard();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	/** 1-based zone index (`1..5`, or `0` for Central Hub). */
	UPROPERTY(ReplicatedUsing = OnRep_BillboardData, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Zone")
	int32 ZoneNumber = 1;

	/** Canonical zone identifier (`Zone1_Tavern`, `Zone2_AlleyMurder`, `Zone3_TownSquare`, `Zone4_Sovereignty`, `Zone5_CognitiveLOD`). */
	UPROPERTY(ReplicatedUsing = OnRep_BillboardData, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Zone")
	FName ZoneId = NAME_None;

	/** Localized main zone banner title. */
	UPROPERTY(ReplicatedUsing = OnRep_BillboardData, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Zone")
	FText ZoneTitle;

	/** Concise architectural feature summary shown beneath `ZoneTitle`. */
	UPROPERTY(ReplicatedUsing = OnRep_BillboardData, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Zone")
	FText ZoneSubtitle;

	/** Step-by-step guided playtest instructions rendered with circled numerals (①-④). */
	UPROPERTY(ReplicatedUsing = OnRep_BillboardData, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Zone")
	TArray<FString> TestChecklist;

	/** Zone theme accent color. */
	UPROPERTY(ReplicatedUsing = OnRep_BillboardData, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Zone")
	FLinearColor ZoneAccentColor = FLinearColor(0.20f, 0.68f, 0.96f, 1.0f);

	/** Zone spatial overlap box extent. */
	UPROPERTY(ReplicatedUsing = OnRep_BillboardData, EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Zone")
	FVector ZoneBoxExtent = FVector(1600.0f, 1500.0f, 320.0f);

	/** Configures all zone metadata and refreshes the 3D CJK signboard immediately. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Zone")
	void SetupZoneBillboard(
		int32 InZoneNumber,
		FName InZoneId,
		const FText& InTitle,
		const FText& InSubtitle,
		const TArray<FString>& InChecklist,
		const FLinearColor& InAccentColor,
		const FVector& InBoxExtent = FVector(1600.0f, 1500.0f, 320.0f));

	/** Refreshes header bar tint and 3D CJK text components. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Zone")
	void RefreshBillboardVisuals();

protected:
	UFUNCTION()
	void OnRep_BillboardData();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<USceneComponent> RootScene = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<UBoxComponent> ZoneTriggerBox = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> BackdropPanelMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UStaticMeshComponent> AccentHeaderBarMesh = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UTextRenderComponent> TitleText = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UTextRenderComponent> SubtitleText = nullptr;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	TObjectPtr<UTextRenderComponent> ChecklistText = nullptr;
};

/**
 * Procedural 140m x 100m Embodied AI Proving Grounds Hall & 5-Zone Showcase Assembler.
 *
 * Pure C++ level builder creating Movable lighting (`DirectionalLight`, `SkyLight`, `SkyAtmosphere`,
 * `ExponentialHeightFog`), central `PlayerStart` plaza, 5 color-coded Exhibition Zones, floating CJK
 * zone billboards, visual NPCs, SmartObject stations, lockable cellar door, and interactive pedestals.
 */
UCLASS(BlueprintType, Blueprintable)
class EMBODIEDGAMEAGENTLEVEL_API AEGA_ProvingGroundsBuilder : public AActor
{
	GENERATED_BODY()

public:
	AEGA_ProvingGroundsBuilder();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Automatically builds all 5 Proving Grounds zones on `BeginPlay` when true. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Builder")
	bool bAutoBuildOnBeginPlay = true;

	/** True once `EnsureFloorAndPlayerStarts()` has constructed the 140m x 100m floor, walls, and `PlayerStart`s. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "EmbodiedAgent|Builder")
	bool bFloorAndStartsBuilt = false;

	/** True once `BuildProvingGrounds()` has spawned all 5 Exhibition Zones, NPCs, Stations, and Pedestals. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "EmbodiedAgent|Builder")
	bool bHasBuilt = false;

	/** Ensures Movable `DirectionalLight`, `SkyAtmosphere`, `SkyLight`, and `ExponentialHeightFog` exist and are active. */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "EmbodiedAgent|Builder")
	void EnsureLightingAndEnvironment(bool bSpawnIfMissing = true);

	/** Builds the 140m x 100m hall floor, zone platforms, architectural props, LOD rings, and `PlayerStart`s (safe before `BeginPlay`). */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "EmbodiedAgent|Builder")
	void EnsureFloorAndPlayerStarts();

	/** Assembles the complete 5-Zone Embodied AI Proving Grounds (lighting, geometry, billboards, NPCs, stations, doors, pedestals). */
	UFUNCTION(BlueprintCallable, CallInEditor, Category = "EmbodiedAgent|Builder")
	void BuildProvingGrounds();

	// --------------------------------------------------------------------------------------------
	// Zone Billboard & PlayerStart Accessors
	// --------------------------------------------------------------------------------------------

	/** Returns the 5 Exhibition Zone billboards (`Zone1`..`Zone5`). */
	const TArray<TObjectPtr<AEGA_ExhibitionZoneBillboard>>& GetZoneBillboards() const { return SpawnedZoneBillboards; }

	/** Returns the count of built Exhibition Zones (`5` after `BuildProvingGrounds()`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder")
	int32 GetBuiltZoneCount() const { return SpawnedZoneBillboards.Num(); }

	/** Finds a built Exhibition Zone billboard by `ZoneId` (or `nullptr` if not found). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder")
	AEGA_ExhibitionZoneBillboard* FindZoneBillboardById(FName InZoneId) const;

	/** Returns the Central Hub welcome signboard billboard. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder")
	AEGA_ExhibitionZoneBillboard* GetCentralHubBillboard() const { return CentralHubBillboard; }

	/** Returns all `APlayerStart` actors in the central spawn plaza. */
	const TArray<TObjectPtr<APlayerStart>>& GetSpawnedPlayerStarts() const { return SpawnedPlayerStarts; }

	// --------------------------------------------------------------------------------------------
	// Zone NPCs, Stations & Cellar Door Accessors
	// --------------------------------------------------------------------------------------------

	/** Zone 1: `酒馆老板·老汤姆` (`NPC_InnkeeperTom`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|NPCs")
	AEGA_TavernNPCCharacter* GetInnkeeperTomNPC() const { return InnkeeperTomNPC; }

	/** Zone 2: `后巷目击者·玛拉` (`NPC_WitnessMara`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|NPCs")
	AEGA_TavernNPCCharacter* GetWitnessMaraNPC() const { return WitnessMaraNPC; }

	/** Zone 2: `治安队长·罗德里克` (`NPC_GuardRoderick`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|NPCs")
	AEGA_TavernNPCCharacter* GetGuardRoderickNPC() const { return GuardRoderickNPC; }

	/** Zone 3: `吟游诗人·芬恩 (冲突传闻源)` (`NPC_BardFinn`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|NPCs")
	AEGA_TavernNPCCharacter* GetBardFinnNPC() const { return BardFinnNPC; }

	/** Zone 4: `铁匠行商·加里克` (`NPC_MerchantGarrick`, mounted `MerchantHaggle` skill). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|NPCs")
	AEGA_TavernNPCCharacter* GetMerchantGarrickNPC() const { return MerchantGarrickNPC; }

	/** Zone 6: `通用具身工匠·欧文` (`NPC_CraftsmanOwen`, has `Knowledge_MasterCraftsman` -> authorized for all SmartObjects). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|NPCs")
	AEGA_TavernNPCCharacter* GetCraftsmanOwenNPC() const { return CraftsmanOwenNPC; }

	/** Zone 6: `展区学徒·里奥` (`NPC_ApprenticeLeo`, public knowledge only -> blocked from profession-restricted Workbench). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|NPCs")
	AEGA_TavernNPCCharacter* GetApprenticeLeoNPC() const { return ApprenticeLeoNPC; }

	/** Zone 6: SmartObject Oak Chair (`Chair_Oak_01`, public `sit`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Zone6")
	AEGA_SandboxSmartObjectPropActor* GetZone6ChairProp() const { return Zone6ChairProp; }

	/** Zone 6: SmartObject Rest Bed (`Bed_Cot_01`, public `sleep`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Zone6")
	AEGA_SandboxSmartObjectPropActor* GetZone6BedProp() const { return Zone6BedProp; }

	/** Zone 6: SmartObject Courtyard Door (`Door_Courtyard_01`, public `open`/`close`, lockable). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Zone6")
	AEGA_SandboxSmartObjectPropActor* GetZone6DoorProp() const { return Zone6DoorProp; }

	/** Zone 6: Profession-restricted SmartObject Workbench (`Workbench_Craft_01`, requires `Knowledge_MasterCraftsman`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Zone6")
	AEGA_SandboxSmartObjectPropActor* GetZone6WorkbenchProp() const { return Zone6WorkbenchProp; }

	/** Zone 5: 3 `LOD1` tavern bystanders (`酒客甲/乙/丙`). */
	const TArray<TObjectPtr<AEGA_TavernNPCCharacter>>& GetZone5BystanderNPCs() const { return Zone5BystanderNPCs; }

	/** Zone 5 Outer Promenade (`>65m`): `LOD3` distant crowd lane NPCs. */
	const TArray<TObjectPtr<AEGA_TavernNPCCharacter>>& GetLOD3DistantCrowdNPCs() const { return LOD3DistantCrowdNPCs; }

	/** All showcase NPCs spawned across Zones 1..5. */
	const TArray<TObjectPtr<AEGA_TavernNPCCharacter>>& GetAllSpawnedNPCs() const { return AllSpawnedNPCs; }

	/** Zone 1: Tavern bar counter `AEGA_SandboxSmartObjectStation`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Stations")
	AEGA_SandboxSmartObjectStation* GetTavernBarStation() const { return TavernBarStation; }

	/** Zone 1: Lockable tavern cellar door `AEGA_SandboxLockableCellarDoor`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Stations")
	AEGA_SandboxLockableCellarDoor* GetCellarDoor() const { return CellarDoor; }

	/** Zone 2: Guard interrogation desk `AEGA_SandboxSmartObjectStation`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Stations")
	AEGA_SandboxSmartObjectStation* GetGuardDeskStation() const { return GuardDeskStation; }

	/** Zone 4: Merchant & blacksmith booth `AEGA_SandboxSmartObjectStation` (mounts `MerchantHaggle`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Stations")
	AEGA_SandboxSmartObjectStation* GetMerchantBoothStation() const { return MerchantBoothStation; }

	/** Zone 2: Replicated alley murder corpse sensory prop (`EGA.State.CorpseViolent`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Stations")
	AEGA_SandboxSensoryPropActor* GetAlleyCorpseProp() const { return AlleyCorpseProp; }

	/** NavMesh bounds volume covering the `140m x 100m` proving grounds arena. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder")
	ANavMeshBoundsVolume* GetArenaNavMeshBoundsVolume() const { return ArenaNavMeshBoundsVolume; }

	/** Spawns/sizes the arena `ANavMeshBoundsVolume` (`7200 x 5200 x 500` extent) and optionally runs `UNavigationSystemV1::Build()`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Builder")
	void EnsureNavMeshBoundsAndBuild(bool bTriggerBuild = true);

	// --------------------------------------------------------------------------------------------
	// Interactive Showcase Pedestals & Stock Manifest Accessors
	// --------------------------------------------------------------------------------------------

	/** Finds the interactive pedestal matching `ActionType` (or `nullptr` if not spawned). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Pedestals")
	AEGA_InteractivePedestalActor* GetPedestalByAction(EEGA_PedestalActionType ActionType) const;

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Pedestals")
	AEGA_InteractivePedestalActor* GetToggleCellarLockPedestal() const { return ToggleCellarLockPedestal; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Pedestals")
	AEGA_InteractivePedestalActor* GetToggleDisguisePedestal() const { return ToggleDisguisePedestal; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Pedestals")
	AEGA_InteractivePedestalActor* GetTriggerMurderPedestal() const { return TriggerMurderPedestal; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Pedestals")
	AEGA_InteractivePedestalActor* GetToggleBloodyDaggerPedestal() const { return ToggleBloodyDaggerPedestal; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Pedestals")
	AEGA_InteractivePedestalActor* GetTriggerGossipPedestal() const { return TriggerGossipPedestal; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Pedestals")
	AEGA_InteractivePedestalActor* GetTriggerBystanderBatchPedestal() const { return TriggerBystanderBatchPedestal; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Pedestals")
	AEGA_InteractivePedestalActor* GetSleepRuminationPedestal() const { return SleepRuminationPedestal; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Pedestals")
	AEGA_InteractivePedestalActor* GetSwitchBackendModePedestal() const { return SwitchBackendModePedestal; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Pedestals")
	AEGA_InteractivePedestalActor* GetToggleZone6DoorLockPedestal() const { return ToggleZone6DoorLockPedestal; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder|Pedestals")
	AEGA_InteractivePedestalActor* GetToggleZone6ChairPedestal() const { return ToggleZone6ChairPedestal; }

	/** Returns all spawned `AEGA_InteractivePedestalActor` consoles across Central Hub & Zones 1..5. */
	const TArray<TObjectPtr<AEGA_InteractivePedestalActor>>& GetAllPedestals() const { return AllSpawnedPedestals; }

	/** Returns the default showcase inventory manifest (`Iron_Shield` 100G, `Ale_Mug` 20G, quest-locked `Royal_Seal`, `0` `Dragon_Blade`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Builder")
	const TArray<FEGA_ShowcaseStockItemEntry>& GetDefaultShowcaseStockManifest() const { return DefaultStockManifest; }

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

private:
	void BuildHallGeometryAndZoneProps();
	void BuildWorldTextMarkers();
	void SpawnPlayerStarts();
	void SpawnZoneBillboards();
	void SpawnZonesStationsNPCsAndPedestals();
	void SpawnNavigationAndPatrolAnchors();
	void InitializeDefaultStockManifest();
	void TickClientVisualRefresh();

	UStaticMeshComponent* CreateOrUpdateBoxMesh(
		const FString& DebugName,
		const FVector& WorldLocation,
		const FRotator& WorldRotation,
		const FVector& WorldScale,
		const FLinearColor& Color,
		bool bBlockingCollision = true,
		float Roughness = 0.70f,
		float EmissiveBoost = 0.0f);

	UStaticMeshComponent* CreateOrUpdateCylinderMesh(
		const FString& DebugName,
		const FVector& WorldLocation,
		const FRotator& WorldRotation,
		const FVector& WorldScale,
		const FLinearColor& Color,
		bool bBlockingCollision = true,
		float Roughness = 0.65f,
		float EmissiveBoost = 0.0f);

	UStaticMeshComponent* CreateOrUpdateSphereMesh(
		const FString& DebugName,
		const FVector& WorldLocation,
		const FVector& WorldScale,
		const FLinearColor& Color,
		float EmissiveBoost = 0.60f);

	UTextRenderComponent* CreateOrUpdateWorldSign(
		const FString& DebugName,
		const FVector& WorldLocation,
		const FRotator& WorldRotation,
		const FText& SignText,
		float WorldSize,
		const FColor& Color);

	AEGA_TavernNPCCharacter* SpawnConfiguredZoneNPC(
		FName NPCId,
		const FString& DisplayTitle,
		const FString& FallbackCorePersona,
		const TCHAR* OptionalAssetCardPath,
		FGameplayTag LocationTag,
		const FGameplayTagContainer& KnowledgeTags,
		const FLinearColor& OutfitColor,
		const FVector& WorldLocation,
		const FRotator& WorldRotation,
		EEGA_CognitiveLOD InitialLOD = EEGA_CognitiveLOD::LOD0_HeroFocus);

	AEGA_InteractivePedestalActor* SpawnConfiguredPedestal(
		EEGA_PedestalActionType ActionType,
		const FString& TitleStr,
		const FString& HintStr,
		const FString& InitialStatusStr,
		const FLinearColor& AccentColor,
		const FVector& WorldLocation,
		const FRotator& WorldRotation);

	UEGA_SkillDataAsset* ResolveOrCreateBartenderSkill();
	UEGA_SkillDataAsset* ResolveOrCreateMerchantHaggleSkill();
	UEGA_SkillDataAsset* ResolveOrCreateGuardInterrogationSkill();
	UEGA_SkillDataAsset* ResolveOrCreateWitnessAlertSkill();
	UEGA_SkillDataAsset* ResolveOrCreateUniversalEmbodiedSkill();
	UEGA_LorebookDataAsset* ResolveOptionalTavernLorebook();

private:
	UPROPERTY()
	TObjectPtr<UStaticMesh> BasicCubeMesh = nullptr;

	UPROPERTY()
	TObjectPtr<UStaticMesh> BasicCylinderMesh = nullptr;

	UPROPERTY()
	TObjectPtr<UStaticMesh> BasicSphereMesh = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AEGA_ExhibitionZoneBillboard> CentralHubBillboard = nullptr;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AEGA_ExhibitionZoneBillboard>> SpawnedZoneBillboards;

	UPROPERTY(Transient)
	TArray<TObjectPtr<APlayerStart>> SpawnedPlayerStarts;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_TavernNPCCharacter> InnkeeperTomNPC = nullptr;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_TavernNPCCharacter> WitnessMaraNPC = nullptr;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_TavernNPCCharacter> GuardRoderickNPC = nullptr;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_TavernNPCCharacter> BardFinnNPC = nullptr;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_TavernNPCCharacter> MerchantGarrickNPC = nullptr;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_TavernNPCCharacter> CraftsmanOwenNPC = nullptr;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_TavernNPCCharacter> ApprenticeLeoNPC = nullptr;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_SandboxSmartObjectPropActor> Zone6ChairProp = nullptr;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_SandboxSmartObjectPropActor> Zone6BedProp = nullptr;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_SandboxSmartObjectPropActor> Zone6DoorProp = nullptr;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_SandboxSmartObjectPropActor> Zone6WorkbenchProp = nullptr;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AEGA_TavernNPCCharacter>> Zone5BystanderNPCs;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AEGA_TavernNPCCharacter>> LOD3DistantCrowdNPCs;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AEGA_TavernNPCCharacter>> AllSpawnedNPCs;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_SandboxSmartObjectStation> TavernBarStation = nullptr;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_SandboxSmartObjectStation> GuardDeskStation = nullptr;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_SandboxSmartObjectStation> MerchantBoothStation = nullptr;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_SandboxLockableCellarDoor> CellarDoor = nullptr;

	UPROPERTY(Replicated, Transient)
	TObjectPtr<AEGA_SandboxSensoryPropActor> AlleyCorpseProp = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<ANavMeshBoundsVolume> ArenaNavMeshBoundsVolume = nullptr;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AEGA_SandboxLocationAnchorActor>> SpawnedLocationAnchors;

	UPROPERTY(Transient)
	TObjectPtr<AEGA_InteractivePedestalActor> ToggleCellarLockPedestal = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AEGA_InteractivePedestalActor> ToggleDisguisePedestal = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AEGA_InteractivePedestalActor> TriggerMurderPedestal = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AEGA_InteractivePedestalActor> ToggleBloodyDaggerPedestal = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AEGA_InteractivePedestalActor> TriggerGossipPedestal = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AEGA_InteractivePedestalActor> TriggerBystanderBatchPedestal = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AEGA_InteractivePedestalActor> SleepRuminationPedestal = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AEGA_InteractivePedestalActor> SwitchBackendModePedestal = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AEGA_InteractivePedestalActor> ToggleZone6DoorLockPedestal = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<AEGA_InteractivePedestalActor> ToggleZone6ChairPedestal = nullptr;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AEGA_InteractivePedestalActor>> AllSpawnedPedestals;

	UPROPERTY(Transient)
	TArray<FEGA_ShowcaseStockItemEntry> DefaultStockManifest;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> TransientBuilderAssets;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> OwnedSpawnedActors;

	FTimerHandle VisualRefreshTimerHandle;
	int32 VisualRefreshPassesRemaining = 0;
};
