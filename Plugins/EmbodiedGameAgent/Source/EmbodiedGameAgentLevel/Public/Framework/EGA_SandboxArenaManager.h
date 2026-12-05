// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AI/EGA_MassCrowdRepresentation.h"
#include "Actors/EGA_ProvingGroundsBuilder.h"
#include "Actors/EGA_TavernSandboxActors.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "Ports/EGA_CorePorts.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Solvers/EGA_InputSanitizer.h"
#include "Solvers/EGA_SovereigntyGateSolver.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "EGA_SandboxArenaManager.generated.h"

class AController;
class AEGA_SandboxArenaManager;
class UEGA_AgyCliBackendModule;
class UEGA_CharacterCardDataAsset;
class UEGA_ConfigDataAsset;
class UEGA_LorebookDataAsset;
class UEGA_ScenarioSimBackendModule;
class UEGA_SkillDataAsset;
class USceneComponent;
struct FEGA_ConsolidationApplyResult;
struct FEGA_InferenceCompletionResult;
struct FEGA_System1LiveDiagnosticSnapshot;

/**
 * Runtime-switchable System 2 LLM inference backend modes for `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds`.
 */
UENUM(BlueprintType)
enum class EEGA_ShowcaseBackendMode : uint8
{
	AgyCliSubscription			UMETA(DisplayName = "AGY CLI 订阅免Key (手动备选)"),
	CloudOrLocalHttpEndpoint	UMETA(DisplayName = "Colab / 本地开源 35B + System 1 (默认)"),
	ScenarioSimulator			UMETA(DisplayName = "离线高拟真情境仿真")
};

/**
 * Live Sovereignty Gate arbitration audit entry displayed in the Brain X-Ray HUD panel.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENTLEVEL_API FEGA_ShowcaseSovereigntyLogEntry
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	double TimestampSeconds = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	FName NPCId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	FString ToolName;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	FString TargetId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	float ProposedPriceRatio = 1.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	float ClampedUnitPrice = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	EEGA_SovereigntyVerdict Verdict = EEGA_SovereigntyVerdict::Approved;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	bool bApproved = true;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	FString FormattedLine;
};

/**
 * Timed 3D glowing gossip arc rendered by `AEGA_LevelDebugHUD` when zero-LLM rumors propagate between NPCs.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENTLEVEL_API FEGA_GossipVisualArc
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	FName SenderNPCId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	FName ReceiverNPCId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	FVector StartWorldLocation = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	FVector EndWorldLocation = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	FLinearColor ArcColor = FLinearColor(0.14f, 0.88f, 0.96f, 1.0f);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	FString LabelText;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	double SpawnWorldSeconds = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Visuals")
	float DurationSeconds = 6.0f;
};

/**
 * Timed localized Chinese toast notification displayed in `AEGA_LevelDebugHUD` and `SEGA_BrainInspectorOverlay`.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENTLEVEL_API FEGA_ShowcaseToastMessage
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|UI")
	FString MessageText;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|UI")
	FLinearColor AccentColor = FLinearColor(0.20f, 0.82f, 0.98f, 1.0f);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|UI")
	double SpawnWorldSeconds = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|UI")
	float DurationSeconds = 5.0f;
};

/**
 * Per-NPC real-time Brain X-Ray snapshot capturing quarantined `<think>`, `Subtext`, early embodiment,
 * streaming speech preview, and System 0/1 interception metrics for `SEGA_BrainInspectorOverlay`.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENTLEVEL_API FEGA_NPCLiveBrainXRaySnapshot
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	FName NPCId = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	FGuid LastRequestId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	FString ThinkTraceText;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	FString Subtext;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	EEGA_FaceEmotion FaceEmotion = EEGA_FaceEmotion::Neutral;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	EEGA_MicroLeakEmotion LeakEmotion = EEGA_MicroLeakEmotion::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	EEGA_GestureIntent Gesture = EEGA_GestureIntent::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	FEGA_MCPToolCallPayload ProposedToolCall;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	FString StreamingSpeechText;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	float LastSystem1JailbreakScore = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	EEGA_InputSanitizeVerdict LastSanitizeVerdict = EEGA_InputSanitizeVerdict::Normal;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	double LastEmbodimentFlashWorldSeconds = -100.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	double LastSpeechSentenceWorldSeconds = -100.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	double LastLatencyTTFTMs = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	double LastLatencyTotalMs = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	bool bIsStreaming = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	FString LastErrorMessage;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	FString System1SourceLabel;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	float System1LatencyMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	float System1JailbreakScore = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	EEGA_FaceEmotion System1ReflexEmotion = EEGA_FaceEmotion::Neutral;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	EEGA_GestureIntent System1ReflexGesture = EEGA_GestureIntent::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay", meta = (Categories = "EGA,StateTreeEvent.EGA"))
	FGameplayTag System1SkillIntentTag;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay", meta = (Categories = "EGA.Skill"))
	FGameplayTag System1MountedSkillTag;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	float System1OffenseScore = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	bool bSystem1TriggeredPreTTFT = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	bool bSystem1InjectedOffenseBias = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	bool bHasSystem1Snapshot = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	bool bSystem2Healthy = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	bool bSystem1Healthy = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|XRay")
	bool bHasSystem2Embodiment = false;
};

/**
 * Server-owned backend endpoint profile selectable by authorized admins.
 * Credentials are stored separately on the server and NEVER replicated to clients.
 */
USTRUCT(BlueprintType)
struct EMBODIEDGAMEAGENTLEVEL_API FEGA_ShowcaseBackendProfile
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	FName ProfileId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	EEGA_ShowcaseBackendMode Mode = EEGA_ShowcaseBackendMode::ScenarioSimulator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	FString ApiBaseUrl;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	FString ModelName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	bool bAllowEmptyApiKey = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	float System1TimeoutMs = 2500.0f;
};

/**
 * In-level Hexagonal World Port Provider implementing `IEGA_InventoryPort`, `IEGA_QuestGuardPort`,
 * `IEGA_TimeWeatherPort`, and `IEGA_AppearancePort` with zero sibling plugin dependencies.
 *
 * Supplies real authoritative item stock (`Item_AgedOakAle` x5 @ 20G, `Iron_Shield` x2 @ 100G,
 * quest-locked `MainQuest_RoyalSeal` x1, and `Dragon_Blade` x0), live player disguise signature
 * (`MaskHood + RedCloak`), held `Bloody_Silver_Dagger` courtroom evidence, and live Day/Weather clock.
 */
UCLASS(BlueprintType)
class EMBODIEDGAMEAGENTLEVEL_API UEGA_ShowcaseWorldPortProvider
	: public UObject
	, public IEGA_InventoryPort
	, public IEGA_QuestGuardPort
	, public IEGA_TimeWeatherPort
	, public IEGA_AppearancePort
{
	GENERATED_BODY()

public:
	UEGA_ShowcaseWorldPortProvider();

	/** Resets NPC item stock, quest-lock table, and `Day 1 21:30 | HeavyRain` clock to showcase defaults. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|ShowcasePorts")
	void InitializeDefaultShowcaseState();

	/** Resets to showcase defaults and merges additional manifest entries from `AEGA_ProvingGroundsBuilder`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|ShowcasePorts")
	void SeedFromShowcaseManifest(const TArray<FEGA_ShowcaseStockItemEntry>& ExtraManifestEntries);

	/** Updates or inserts an authoritative stock item record. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|ShowcasePorts")
	void SetStockItemRecord(FName ItemId, int32 Quantity, float BaseUnitCost, bool bQuestLocked = false);

	/** Toggles fallback world-port player disguise state (`MaskHood + RedCloak`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|ShowcasePorts")
	void SetPlayerDisguiseActive(bool bActive);

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|ShowcasePorts")
	bool IsPlayerDisguiseActive() const { return bPlayerDisguiseEquipped; }

	/** Toggles fallback world-port held `Bloody_Silver_Dagger` courtroom physical evidence. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|ShowcasePorts")
	void SetPlayerBloodyDaggerActive(bool bActive);

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|ShowcasePorts")
	bool IsPlayerBloodyDaggerActive() const { return bPlayerHoldingBloodyDagger; }

	/** Advances the authoritative showcase calendar day and cycles time/weather atmosphere. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|ShowcasePorts")
	int32 AdvanceShowcaseDay(int32 DaysToAdd = 1);

	/** Sets explicit Day/Hour/Weather values on the showcase clock. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|ShowcasePorts")
	void SetShowcaseClock(int32 InDayIndex, float InHourOfDay, const FString& InWeatherSummary);

	/** Optional owner arena manager notified when `TriggerFallbackStaticDialogue` executes under Tier 0 / disabled engine. */
	void SetOwningArenaManager(AEGA_SandboxArenaManager* InArenaManager);

	// --------------------------------------------------------------------------------------------
	// IEGA_InventoryPort
	// --------------------------------------------------------------------------------------------
	virtual bool HasItem(FName ItemId, int32 MinQuantity = 1) const override;
	virtual int32 GetItemQuantity(FName ItemId) const override;
	virtual bool TransferOrGiftItem(AActor* TargetRecipient, FName ItemId, int32 Quantity) override;
	virtual float QueryItemBaseCost(FName ItemId) const override;
	virtual bool GetHeldEvidenceDescriptor(FEGA_HeldEvidenceDescriptor& OutDescriptor) const override;

	// --------------------------------------------------------------------------------------------
	// IEGA_QuestGuardPort
	// --------------------------------------------------------------------------------------------
	virtual bool IsQuestProtectedItem(FName ItemId) const override;
	virtual bool TriggerFallbackStaticDialogue(AActor* InitiatorActor, FName NpcId) override;

	// --------------------------------------------------------------------------------------------
	// IEGA_TimeWeatherPort
	// --------------------------------------------------------------------------------------------
	virtual int32 GetCurrentDayIndex() const override { return ClockSnapshot.DayIndex; }
	virtual FEGA_TimeWeatherSnapshot GetTimeWeatherSnapshot() const override { return ClockSnapshot; }

	// --------------------------------------------------------------------------------------------
	// IEGA_AppearancePort
	// --------------------------------------------------------------------------------------------
	virtual void GetActiveAppearanceTags(FGameplayTagContainer& OutAppearanceTags) const override;
	virtual bool IsCurrentlyDisguised() const override { return bPlayerDisguiseEquipped; }

	/** Builds the standard `Bloody_Silver_Dagger` descriptor shared with `AEGA_ProvingGroundsCharacter`. */
	static FEGA_HeldEvidenceDescriptor MakeBloodySilverDaggerDescriptor();

private:
	struct FStockRecord
	{
		int32 Quantity = 0;
		float BaseUnitCost = 0.0f;
		bool bQuestLocked = false;
	};

	TMap<FName, FStockRecord> StockTable;
	FEGA_TimeWeatherSnapshot ClockSnapshot;
	bool bPlayerDisguiseEquipped = false;
	bool bPlayerHoldingBloodyDagger = false;
	int32 StaticFallbackTriggerCount = 0;
	TWeakObjectPtr<AEGA_SandboxArenaManager> OwningArenaManager;
};

/**
 * Server-authoritative Tavern, 4-NPC Murder-Mystery & 5-Zone Proving Grounds Showcase Orchestrator
 * supporting both `/Game/ThirdPerson/Lvl_ThirdPerson` and `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds`.
 *
 * Preserves 100% of Phase 6/7 sandbox APIs while adding:
 * - Runtime Triple-Backend Switcher (`AgyCliSubscription`, `CloudOrLocalHttpEndpoint`, `ScenarioSimulator`)
 * - `UEGA_ShowcaseWorldPortProvider` hexagonal wiring onto `UEGA_MCPBridgeSubsystem` & `UEGA_HarnessWorldSubsystem`
 * - Interactive Pedestal execution for all 7 Proving Grounds experiments + live Brain X-Ray telemetry snapshots.
 */
UCLASS(BlueprintType, Blueprintable)
class EMBODIEDGAMEAGENTLEVEL_API AEGA_SandboxArenaManager : public AActor
{
	GENERATED_BODY()

public:
	AEGA_SandboxArenaManager();

	/** Resolves the active `AEGA_SandboxArenaManager` instance in `WorldContextObject`'s world (or `nullptr`). */
	static AEGA_SandboxArenaManager* Get(const UObject* WorldContextObject);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Canonical primary test map path where this sandbox arena is intended to be placed (`AGENTS.md` rule). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Arena")
	FString TargetSandboxMapPath = TEXT("/Game/ThirdPerson/Lvl_ThirdPerson");

	/** When true, automatically spawns/binds any unassigned tavern station, cellar door, and 4-NPC cast on Server `BeginPlay`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Arena")
	bool bAutoSpawnSandboxRigOnBeginPlay = false;

	/** When true, automatically binds to any `AEGA_ProvingGroundsBuilder` present in the level on `BeginPlay`. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	bool bAutoBindProvingGroundsBuilderOnBeginPlay = true;

	/** Geographic tag for the tavern interior. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Arena", meta = (Categories = "EGA.Location"))
	FGameplayTag TavernLocationTag;

	/** Geographic tag for the back alley crime scene. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Arena", meta = (Categories = "EGA.Location"))
	FGameplayTag AlleyCrimeSceneLocationTag;

	/** Optional authored Bartender Skill DataAsset (auto-generates a valid transient 2-tool asset if unset). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Arena")
	TObjectPtr<UEGA_SkillDataAsset> BartenderSkillAsset = nullptr;

	/** Optional authored Merchant Haggle Skill DataAsset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	TObjectPtr<UEGA_SkillDataAsset> MerchantHaggleSkillAsset = nullptr;

	/** Optional authored Guard Interrogation Skill DataAsset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	TObjectPtr<UEGA_SkillDataAsset> GuardInterrogationSkillAsset = nullptr;

	/** Optional authored Oakhaven Tavern Lorebook DataAsset injected onto showcase NPCs when set. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	TObjectPtr<UEGA_LorebookDataAsset> TavernLorebookAsset = nullptr;

	/** Optional authored default preset Config DataAsset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	TObjectPtr<UEGA_ConfigDataAsset> ShowcaseConfigAsset = nullptr;

	/** Tavern bar counter SmartObject station. */
	UPROPERTY(Replicated, EditInstanceOnly, BlueprintReadWrite, Category = "EmbodiedAgent|Arena")
	TObjectPtr<AEGA_SandboxSmartObjectStation> TavernBarStation = nullptr;

	/** Locked cellar door connected to the tavern storage room. */
	UPROPERTY(Replicated, EditInstanceOnly, BlueprintReadWrite, Category = "EmbodiedAgent|Arena")
	TObjectPtr<AEGA_SandboxLockableCellarDoor> CellarDoor = nullptr;

	/** NPC A: Back-alley eyewitness who observes the disguised perpetrator (`FirstHandWitnessed = 1.0`). */
	UPROPERTY(Replicated, EditInstanceOnly, BlueprintReadWrite, Category = "EmbodiedAgent|Arena")
	TObjectPtr<AEGA_TavernNPCCharacter> WitnessNPC = nullptr;

	/** NPC B: Tavern innkeeper occupying `TavernBarStation` and receiving proximity gossip. */
	UPROPERTY(Replicated, EditInstanceOnly, BlueprintReadWrite, Category = "EmbodiedAgent|Arena")
	TObjectPtr<AEGA_TavernNPCCharacter> InnkeeperNPC = nullptr;

	/** NPC C: Town rumor carrier / bard spreading/contesting tavern gossip. */
	UPROPERTY(Replicated, EditInstanceOnly, BlueprintReadWrite, Category = "EmbodiedAgent|Arena")
	TObjectPtr<AEGA_TavernNPCCharacter> RumorCarrierNPC = nullptr;

	/** NPC D: Town guard who discovers the alley corpse after the culprit has fled (`CorpseOrSceneDiscovered = 0.85`). */
	UPROPERTY(Replicated, EditInstanceOnly, BlueprintReadWrite, Category = "EmbodiedAgent|Arena")
	TObjectPtr<AEGA_TavernNPCCharacter> GuardDiscovererNPC = nullptr;

	/** Zone 4 Merchant & Blacksmith NPC (`NPC_MerchantGarrick`) mounted with `MerchantHaggle` (`TradeOffer` + `GiftItem`). */
	UPROPERTY(Replicated, EditInstanceOnly, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	TObjectPtr<AEGA_TavernNPCCharacter> MerchantGarrickNPC = nullptr;

	/** Zone 6 Certified Master Craftsman NPC (`NPC_CraftsmanOwen`, authorized for `Workbench_Craft_01`). */
	UPROPERTY(Replicated, EditInstanceOnly, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	TObjectPtr<AEGA_TavernNPCCharacter> CraftsmanOwenNPC = nullptr;

	/** Zone 6 Apprentice NPC (`NPC_ApprenticeLeo`, public knowledge only — unauthorized for `Workbench_Craft_01`). */
	UPROPERTY(Replicated, EditInstanceOnly, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	TObjectPtr<AEGA_TavernNPCCharacter> ApprenticeLeoNPC = nullptr;

	/** Optional Universal Embodied 4-verb MCP skill asset (`/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_UniversalEmbodied`). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	TObjectPtr<UEGA_SkillDataAsset> UniversalEmbodiedSkillAsset = nullptr;

public:
	// --------------------------------------------------------------------------------------------
	// Phase 6/7 Preserved Sandbox APIs (100% Backward Compatible)
	// --------------------------------------------------------------------------------------------

	/** Returns true when this arena manager has server authority (`HasAuthority()` and not `NM_Client`). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Arena")
	bool HasArenaAuthority() const;

	/**
	 * Server-trusted caller authorization gate for backend configuration, showcase toggles, and global arena interactions.
	 * Policy: allows standalone local operator, listen-server host local controller, or controllers explicitly authorized
	 * on the server via `AuthorizeAdminController` / `AuthorizeAdminPlayerId`. Rejects unprivileged multiplayer clients.
	 */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Security")
	bool IsCallerAuthorizedForAdminConfig(const AController* CallerController) const;

	/** Grants server-side showcase admin authorization to `Controller`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Security")
	void AuthorizeAdminController(AController* Controller);

	/** Revokes server-side showcase admin authorization from `Controller`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Security")
	void RevokeAdminController(AController* Controller);

	/** Grants server-side showcase admin authorization to a persistent player ID string (`PlayerState->GetUniqueId()`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Security")
	void AuthorizeAdminPlayerId(const FString& PlayerIdString);

	/** Registers or updates a server-owned allowed backend profile with its server-side credential (never replicated). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Security")
	void RegisterAllowedBackendProfile(const FEGA_ShowcaseBackendProfile& Profile, const FString& ServerSideApiKey = TEXT(""));

	/** Authorizes `CallerController` and applies the server-owned `ProfileId` (with its server-side credential bound to origin). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Security")
	bool SelectAllowedBackendProfileForCaller(const AController* CallerController, FName ProfileId, bool bTriggerHealthProbe = false);

	/** Returns metadata for all server-registered allowed backend profiles (credentials omitted). */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Security")
	TArray<FEGA_ShowcaseBackendProfile> GetAllowedBackendProfiles() const;

#if WITH_DEV_AUTOMATION_TESTS
	void SetNetModeOverrideForTesting(TOptional<ENetMode> InNetModeOverride);
#endif

	/** Spawns or binds the complete tavern station, locked cellar door, and 4-NPC cast on the authoritative server. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Arena")
	bool SpawnOrBindTavernRig();

	/**
	 * Stages the physical alley murder event & activates the violent corpse prop so `WitnessNPC` and `GuardDiscovererNPC`
	 * perceive the crime organically via EGA's sensory/perception pipeline using the culprit's ACTUAL live appearance/disguise
	 * (never hardcoding disguise tags, dialogue barks, or scripted flee overrides).
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Arena")
	bool TriggerAlleyMurderAndCorpseDiscoveryScenario(
		FName TrueCulpritId = TEXT("Player_NetId_77"),
		FName VictimId = TEXT("Merchant_Vance"),
		int32 WorldDayIndex = 1,
		AActor* OptionalCulpritActor = nullptr);

	/** Moves `WitnessNPC`, `InnkeeperNPC`, and `RumorCarrierNPC` into tavern gossip range and triggers 0-LLM proximity gossip. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Arena")
	int32 TriggerTavernProximityGossipRound(int32 WorldDayIndex = 1, float EncounterRadiusCm = 450.0f);

	/** Commands `InnkeeperNPC` to attempt `ActionName` through `CellarDoor` (grounding locked failure into `@Depth 0` when locked). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Arena")
	bool TriggerLockedCellarFetchAttempt(FName ActionName = TEXT("Fetch_Ale"));

	/** Destroys any actors dynamically spawned by `SpawnOrBindTavernRig()` during teardown. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Arena")
	void TeardownSpawnedSandboxActors();

	/** Updates 5-level Cognitive LOD tiers (`>6200cm` LOD3 dehydrate, `<5800cm` LOD3 hydrate) and steps `FEGA_LOD3CrowdPool`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase|LOD")
	void UpdateWorldCognitiveLODs(float DeltaSeconds, const TArray<FVector>& PlayerLocations);

	/** Convenience wrapper collecting active PlayerController Pawn positions in world and invoking `UpdateWorldCognitiveLODs`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase|LOD")
	void UpdateWorldCognitiveLODsFromWorld(float DeltaSeconds);

	/** Returns current number of zero-Actor citizens active in `FEGA_LOD3CrowdPool`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Showcase|LOD")
	int32 GetLOD3CrowdPoolCount() const { return LOD3CrowdPool.Num(); }

	/** Returns true when `NPCId` is currently dehydrated inside `FEGA_LOD3CrowdPool`. */
	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Showcase|LOD")
	bool IsNPCInLOD3CrowdPool(FName NPCId) const { return LOD3CrowdPool.FindRecordByNPCId(NPCId) != nullptr; }

	const FEGA_LOD3CrowdPool& GetLOD3CrowdPool() const { return LOD3CrowdPool; }

	// --------------------------------------------------------------------------------------------
	// Triple-Backend Live Switcher & Hexagonal World Port Wiring
	// --------------------------------------------------------------------------------------------

	/**
	 * Hot-switches the active System 2 LLM backend on `UEGA_InferencePoolSubsystem` without restarting PIE:
	 * - `AgyCliSubscription`: mounts `UEGA_AgyCliBackendModule` (`agy.exe` subscription session, zero API key).
	 * - `CloudOrLocalHttpEndpoint`: clears custom backend so built-in OpenAI-compatible HTTP SSE transport is used.
	 * - `ScenarioSimulator`: mounts deterministic context-aware `UEGA_ScenarioSimBackendModule`.
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	bool SwitchActiveLLMBackendMode(
		EEGA_ShowcaseBackendMode NewMode,
		const FString& OptionalEndpointUrl = TEXT(""),
		const FString& OptionalModelName = TEXT(""),
		const FString& OptionalTransientApiKey = TEXT(""));

	/** Cycles `CloudOrLocalHttpEndpoint -> ScenarioSimulator -> AgyCliSubscription` in 1 click. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	EEGA_ShowcaseBackendMode CycleActiveLLMBackendMode();

	/**
	 * Defaults to `CloudOrLocalHttpEndpoint` and launches an async `/v1/models` + `/system1/health` probe
	 * when `CloudEndpoint.ApiBaseUrl` is a valid configured Colab/local/keyed URL; falls back gracefully
	 * to `ScenarioSimulator` with an actionable Toast when unconfigured or when the health probe fails (Option 3A).
	 */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	EEGA_ShowcaseBackendMode AutoDetectAndApplyDefaultBackendMode();

	/** Evaluates whether `Config.CloudEndpoint.ApiBaseUrl` is a valid configured Colab/local/keyed endpoint (excluding blank or unconfigured commercial placeholders). */
	static bool IsConfiguredCloudOrLocalEndpoint(
		const FEGA_FeatureConfig& Config,
		const UEGA_InferencePoolSubsystem* InferencePool,
		FString* OutFallbackReason = nullptr);

	/** Launches an async `/v1/models` + `/system1/health` health probe against the active `CloudEndpoint` configuration. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	void ProbeActiveEndpointHealth(bool bFallbackToSimulatorOnFailure = false);

	/** Persists `ApiBaseUrl`, `ModelName`, `bAllowEmptyApiKey`, `System1BackendMode`, and optional `System1HttpTimeoutMs` cleanly onto `UEGA_DeveloperSettings` (never writes API keys). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	bool SaveCloudEndpointSettingsPersistent(
		const FString& InApiBaseUrl,
		const FString& InModelName,
		bool bInAllowEmptyApiKey = true,
		EEGA_System1BackendMode InSystem1BackendMode = EEGA_System1BackendMode::AutoColabOrLocalRule,
		float InSystem1HttpTimeoutMs = -1.0f);

	/** Updates `CloudEndpoint.bAllowEmptyApiKey` at runtime without writing `.ini` files. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	void SetCloudAllowEmptyApiKeyEnabled(bool bEnable);

	/** Updates `SensoryAndAntiAbuse.System1BackendMode` at runtime without writing `.ini` files. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	void SetSystem1BackendModeRuntime(EEGA_System1BackendMode NewMode);

	/** Cycles `AutoColabOrLocalRule -> ColabRemoteHttp -> LocalHeuristicRule -> AutoColabOrLocalRule` at runtime. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	EEGA_System1BackendMode CycleSystem1BackendModeRuntime();

	/** Updates `SensoryAndAntiAbuse.System1HttpTimeoutMs` (clamped `50..10000ms`) at runtime without writing `.ini` files. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	void SetSystem1HttpTimeoutMsRuntime(float NewTimeoutMs);

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Showcase")
	const FEGA_EndpointHealthStatus& GetLastEndpointHealthStatus() const { return LastEndpointHealthStatus; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Showcase")
	bool IsEndpointHealthProbeInProgress() const { return bHealthProbeInProgress; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Showcase")
	bool HasCompletedEndpointHealthProbe() const { return bHasCompletedHealthProbe; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Showcase")
	EEGA_ShowcaseBackendMode GetActiveBackendMode() const { return ActiveBackendMode; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Showcase")
	FString GetActiveBackendDisplayString() const;

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Showcase")
	bool IsAgyCliAvailableOnHost() const;

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Showcase")
	UEGA_AgyCliBackendModule* GetAgyCliBackendModule() const { return ActiveAgyCliBackend; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Showcase")
	UEGA_ScenarioSimBackendModule* GetScenarioSimBackendModule() const { return ActiveScenarioSimBackend; }

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Showcase")
	UEGA_ShowcaseWorldPortProvider* GetWorldPortProvider() const { return WorldPortProvider; }

	/** Ensures `WorldPortProvider` is created and registered onto `UEGA_MCPBridgeSubsystem` and `UEGA_HarnessWorldSubsystem`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	UEGA_ShowcaseWorldPortProvider* EnsureShowcaseWorldPortsBound();

	/** Binds all 5 zones, NPCs, stations, cellar door, stock manifest, and interactive pedestals from `InBuilder`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	bool BindToProvingGroundsBuilder(AEGA_ProvingGroundsBuilder* InBuilder);

	UFUNCTION(BlueprintPure, Category = "EmbodiedAgent|Showcase")
	AEGA_ProvingGroundsBuilder* GetBoundProvingGroundsBuilder() const { return BoundProvingGroundsBuilder.Get(); }

	// --------------------------------------------------------------------------------------------
	// 7 Proving Grounds Experiments, Runtime Config Toggles & Brain X-Ray Diagnostics
	// --------------------------------------------------------------------------------------------

	/** Executes the showcase experiment mapped to `ActionType` and pushes a localized HUD toast notification. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	bool ExecuteShowcasePedestalAction(EEGA_PedestalActionType ActionType, AActor* OptionalInteractor = nullptr);

	/** Executes 1-based showcase experiment hotkey (`1..7` corresponding to `F1..F7`). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	bool ExecuteShowcaseExperimentByIndex(int32 ExperimentIndex1To7, AActor* OptionalInteractor = nullptr);

	/** Updates master `bEnableEmergentAgentEngine` toggle at runtime (proving instant 0-LLM StateTree fallback when false). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	void SetMasterEmergentEngineEnabled(bool bEnable);

	/** Updates `bUseStructuredOutputsJsonSchema` (and `AgyCliBackend->bEnforceJsonSchemaFlag`) at runtime. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	void SetStructuredOutputsJsonSchemaEnabled(bool bEnable);

	/** Updates `ApiBaseUrl`, `ModelName`, and optional in-memory `TransientApiKey` without touching `.ini` files. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	void ApplyEndpointConnectionParameters(
		const FString& InApiBaseUrl,
		const FString& InModelName,
		const FString& InTransientApiKey = TEXT(""));

	/** Syncs player disguise & bloody-dagger presentation flags onto `WorldPortProvider` and Zone 2 pedestals. */
	void SyncPlayerShowcaseState(bool bDisguised, bool bBloodyDaggerPresented, AActor* PlayerCharacterActor = nullptr);

	/** Records the focal NPC currently targeted by the player's dialogue UI so streaming chunks map onto X-Ray panels. */
	void NotifyPlayerFocusedDialogueNPC(FName InNPCId);

	/** Marks an active/pending dialogue inference turn for `NPCId` (and binds `RequestId` when available). */
	void NotifyDialogueTurnSubmitted(FName InNPCId, const FGuid& RequestId = FGuid());

	/** Clears streaming wait state for `NPCId` when blocked/ended before completion. */
	void NotifyDialogueTurnResolvedOrBlocked(FName InNPCId, const FString& OptionalErrorOrStatus = TEXT(""));

	/** Pushes a timed Chinese event toast notification to `AEGA_LevelDebugHUD` and `SEGA_BrainInspectorOverlay`. */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	void PushShowcaseToast(
		const FString& InMessage,
		const FLinearColor& InAccentColor = FLinearColor(0.20f, 0.82f, 0.98f, 1.0f),
		float DurationSeconds = 5.0f);

	const TArray<FEGA_ShowcaseToastMessage>& GetToastMessages() const { return RecentToastMessages; }
	const TArray<FEGA_GossipVisualArc>& GetActiveGossipArcs() const { return ActiveGossipArcs; }
	const TArray<FEGA_ShowcaseSovereigntyLogEntry>& GetRecentSovereigntyLogs() const { return RecentSovereigntyLogs; }

	bool GetLiveBrainXRaySnapshot(FName NPCId, FEGA_NPCLiveBrainXRaySnapshot& OutSnapshot) const;
	void RecordLocalTurnDiagnostics(
		FName NPCId,
		float InSystem1JailbreakScore,
		EEGA_InputSanitizeVerdict InSanitizeVerdict,
		const FString& OptionalStatusNote = TEXT(""));

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "EmbodiedAgent|Components")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

private:
	UEGA_SkillDataAsset* EnsureBartenderSkillAsset();
	UEGA_CharacterCardDataAsset* BuildTransientCharacterCard(
		FName InNPCId,
		const FString& InDisplayName,
		const FString& InCorePersona,
		const FGameplayTagContainer& InKnowledgePermissions);
	AEGA_TavernNPCCharacter* SpawnSandboxNPCIfNeeded(
		AEGA_TavernNPCCharacter* ExistingNPC,
		FName InNPCId,
		const FString& InDisplayName,
		const FString& InCorePersona,
		FGameplayTag InLocationTag,
		const FGameplayTagContainer& InKnowledgePermissions,
		const FVector& RelativeOffset);

	void BindSubsystemDiagnosticDelegates();
	void UnbindSubsystemDiagnosticDelegates();
	void UnbindPedestalDelegates();

	void HandlePedestalTriggered(
		AEGA_InteractivePedestalActor* Pedestal,
		EEGA_PedestalActionType ActionType,
		AActor* Interactor);
	void HandleMCPIntentApproved(FName NPCId, FGameplayTag EventTag, const FInstancedStruct& Payload);
	void HandleMCPToolCallRejected(
		FName NPCId,
		const FEGA_MCPToolCallPayload& RejectedCall,
		const FEGA_SovereigntyArbitrationResult& ArbResult);
	void HandlePoolEarlyFieldReady(
		FGuid RequestId,
		FName FieldName,
		const FString& RawValue,
		const FEGA_ActorStreamOutput& PartialOutput);
	void HandlePoolPreSpeechEmbodimentReady(FGuid RequestId, const FEGA_ActorStreamOutput& EmbodimentSnapshot);
	void HandlePoolSpeechSentenceChunk(FGuid RequestId, const FString& SentenceChunk, int32 SentenceIndex, bool bIsFinalFlush);
	void HandlePoolInferenceCompleted(const FEGA_InferenceCompletionResult& Result);
	void HandleMemoryConsolidationCompleted(
		FName NPCId,
		FName SubjectKey,
		bool bSuccess,
		const FEGA_MemoryConsolidationOutput& Output,
		const FEGA_ConsolidationApplyResult& ApplyResult);
	void HandleSystem1DiagnosticUpdated(const FEGA_System1LiveDiagnosticSnapshot& DiagnosticSnapshot);
	void HandleHarnessActorTurnDispatched(FName NPCId, const FGuid& TurnId, bool bIsProactiveFollowup);
	FName ResolveActiveStreamNPCId(const FGuid& RequestId);

	bool ApplyLLMBackendModeInternal(
		EEGA_ShowcaseBackendMode NewMode,
		const FString& OptionalEndpointUrl,
		const FString& OptionalModelName,
		const FString& OptionalTransientApiKey,
		bool bPushSwitchToast);
	void ApplyShowcaseConfigAssetPreservingSavedEndpoint();
	void PopulateXRaySnapshotFromSystem1Diag(
		const FEGA_System1LiveDiagnosticSnapshot& Diag,
		FEGA_NPCLiveBrainXRaySnapshot& InOutSnap) const;

	void AppendSovereigntyLog(const FEGA_ShowcaseSovereigntyLogEntry& Entry);
	void PruneExpiredVisualOverlays();
	double GetWorldSecondsSafe() const;
	void TickAuthoritativeCognitiveLODs();
	bool DehydrateNPCToLOD3(AEGA_TavernNPCCharacter* NPC);
	bool HydrateNPCFromLOD3(AEGA_TavernNPCCharacter* NPC);

private:
	UPROPERTY(Transient)
	TObjectPtr<UEGA_SkillDataAsset> TransientBartenderSkill = nullptr;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UEGA_CharacterCardDataAsset>> TransientCharacterCards;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> DynamicallySpawnedActors;

	UPROPERTY(Transient)
	TObjectPtr<UEGA_AgyCliBackendModule> ActiveAgyCliBackend = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UEGA_ScenarioSimBackendModule> ActiveScenarioSimBackend = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UEGA_ShowcaseWorldPortProvider> WorldPortProvider = nullptr;

	TWeakObjectPtr<AEGA_ProvingGroundsBuilder> BoundProvingGroundsBuilder;

	UPROPERTY(Replicated)
	EEGA_ShowcaseBackendMode ActiveBackendMode = EEGA_ShowcaseBackendMode::ScenarioSimulator;
	bool bBackendExplicitlyInitialized = false;
	bool bBardConflictRumorSeeded = false;
	bool bAppliedShowcaseConfigAssetOverride = false;
	bool bAppliedRuntimeConfigOverride = false;
	FName LastFocusedDialogueNPCId = NAME_None;

	FEGA_EndpointHealthStatus LastEndpointHealthStatus;
	bool bHealthProbeInProgress = false;
	bool bHasCompletedHealthProbe = false;
	uint64 HealthProbeGeneration = 0;

	TMap<FName, FEGA_NPCLiveBrainXRaySnapshot> LiveXRayByNPC;
	TMap<FGuid, FName> ActiveRequestNPCMap;
	TArray<FEGA_ShowcaseSovereigntyLogEntry> RecentSovereigntyLogs;
	TArray<FEGA_GossipVisualArc> ActiveGossipArcs;
	TArray<FEGA_ShowcaseToastMessage> RecentToastMessages;

	TMap<TWeakObjectPtr<AEGA_InteractivePedestalActor>, FDelegateHandle> BoundPedestalHandles;
	FDelegateHandle MCPApprovedDelegateHandle;
	FDelegateHandle MCPRejectedDelegateHandle;
	FDelegateHandle PoolEarlyFieldHandle;
	FDelegateHandle PoolEmbodimentHandle;
	FDelegateHandle PoolSentenceHandle;
	FDelegateHandle PoolCompletedHandle;
	FDelegateHandle HarnessConsolidationHandle;
	FDelegateHandle HarnessSystem1DiagnosticHandle;
	FDelegateHandle HarnessActorTurnDispatchedHandle;

	UPROPERTY(Transient)
	FEGA_LOD3CrowdPool LOD3CrowdPool;

	TSet<FName> DehydratedLOD3NPCIds;
	TMap<FName, TPair<FVector, FVector>> LOD3PatrolEndpoints;
	FTimerHandle CognitiveLODTimerHandle;
	double LastCognitiveLODUpdateSeconds = -1.0;
	double LastLOD3GossipUpdateSeconds = -1.0;

	// Server-side admin authorization & allowed endpoint profiles (NEVER replicated to clients)
	TSet<TWeakObjectPtr<const AController>> AuthorizedAdminControllers;
	TSet<FString> AuthorizedAdminPlayerIds;
	TMap<FName, FEGA_ShowcaseBackendProfile> AllowedBackendProfiles;
	TMap<FName, FString> ProfileCredentialsById;

#if WITH_DEV_AUTOMATION_TESTS
	TOptional<ENetMode> NetModeOverrideForTesting;
#endif
};
