// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "SaveGame/EGA_MemorySessionStore.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_MemoryRetentionSolver.h"
#include "Solvers/EGA_PromptAssembler.h"
#include "Solvers/EGA_SovereigntyGateSolver.h"
#include "Stubs/EGA_PortStubs.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace EGA_V2LivingWorldCoreTestUtils
{
	static constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

	static FEGA_FeatureConfig MakeDeterministicV2Config()
	{
		FEGA_FeatureConfig Config;
		Config.CoreAndTier.bEnableEmergentAgentEngine = true;
		Config.CoreAndTier.ActiveTier = EEGA_HardwareTier::Tier3_CloudEndpoint;
		Config.MemoryAndGossip.bEnableSQLiteWorkingMemory = true;
		Config.MemoryAndGossip.bEnableZeroComputeGossip = true;
		Config.MemoryAndGossip.GossipMinImportance = 60.0f;
		Config.bEnableAutonomousReflectionLoop = true;
		Config.bEnableMultiTurnNPCDialogue = true;
		return Config;
	}

	/**
	 * RAII test fixture honoring AGENTS.md Pitfall #1:
	 * - UGameInstanceSubsystem (UEGA_MemorySubsystem, UEGA_InferencePoolSubsystem) uses UGameInstance* as Outer.
	 * - UWorldSubsystem (UEGA_HarnessWorldSubsystem) uses a transient UWorld* (EWorldType::Game) linked via SetGameInstance.
	 * - Isolated per-test SQLite DB & telemetry files under Saved/EGA/Tests_V2Core_<Guid>/ are purged on scope exit.
	 */
	struct FEGA_ScopedV2CoreTestRig final
	{
		FEGA_ScopedSettingsOverrideGuard SettingsGuard;
		TStrongObjectPtr<UGameInstance> TestGI;
		UWorld* TestWorld = nullptr;
		UEGA_MemorySubsystem* MemSub = nullptr;
		UEGA_InferencePoolSubsystem* PoolSub = nullptr;
		UEGA_HarnessWorldSubsystem* HarnessSub = nullptr;
		FString TempTestDir;
		FString SessionDbPath;
		FString TelemetryJsonlPath;
		bool bRegisteredWorldContext = false;

		FEGA_ScopedV2CoreTestRig()
			: SettingsGuard(MakeDeterministicV2Config())
		{
		}

		FEGA_ScopedV2CoreTestRig(const FEGA_ScopedV2CoreTestRig&) = delete;
		FEGA_ScopedV2CoreTestRig& operator=(const FEGA_ScopedV2CoreTestRig&) = delete;

		bool Initialize(bool bCreateWorld = true, bool bOpenIsolatedMemoryDb = true)
		{
			if (!GEngine) return false;

			const FString GuidToken = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			TempTestDir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / (TEXT("EGA/Tests_V2Core_") + GuidToken));
			SessionDbPath = TempTestDir / TEXT("DB/Session_Working_Memory.db");
			TelemetryJsonlPath = TempTestDir / TEXT("Telemetry/V2Core_Trajectory.jsonl");

			UGameInstance* CreatedGI = NewObject<UGameInstance>(GEngine);
			if (!CreatedGI) return false;

			TestGI.Reset(CreatedGI);
			TestGI->Init();

			MemSub = UEGA_MemorySubsystem::Get(TestGI.Get());
			PoolSub = UEGA_InferencePoolSubsystem::Get(TestGI.Get());
			if (!MemSub || !PoolSub) return false;

			if (bOpenIsolatedMemoryDb)
			{
				IFileManager::Get().MakeDirectory(*(TempTestDir / TEXT("DB")), true);
				if (!MemSub->StartIsolatedSession(SessionDbPath)) return false;
			}

			if (!bCreateWorld) return true;

			const FName UniqueWorldName(*FString::Printf(TEXT("EGA_V2CoreWorld_%s"), *GuidToken));
			TestWorld = UWorld::CreateWorld(EWorldType::Game, false, UniqueWorldName, GetTransientPackage());
			if (!TestWorld) return false;

			TestWorld->SetGameInstance(TestGI.Get());
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.OwningGameInstance = TestGI.Get();
			WorldContext.SetCurrentWorld(TestWorld);
			bRegisteredWorldContext = true;
			TestWorld->InitializeActorsForPlay(FURL());
			TestWorld->BeginPlay();

			HarnessSub = TestWorld->GetSubsystem<UEGA_HarnessWorldSubsystem>();
			if (!HarnessSub) return false;

			HarnessSub->SetActiveTelemetryFilePath(TelemetryJsonlPath);
			HarnessSub->SetTelemetrySessionId(FString::Printf(TEXT("V2Core_%s"), *GuidToken));
			return true;
		}

		AActor* SpawnAgentActor(
			FName InNPCId,
			UEGA_AgentComponent*& OutAgentComp,
			const FVector& Location = FVector::ZeroVector) const
		{
			OutAgentComp = nullptr;
			if (!TestWorld) return nullptr;

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Actor = TestWorld->SpawnActor<AActor>(AActor::StaticClass(), Location, FRotator::ZeroRotator, SpawnParams);
			if (!Actor) return nullptr;

			UEGA_AgentComponent* AgentComp = NewObject<UEGA_AgentComponent>(Actor);
			if (!AgentComp) return nullptr;

			AgentComp->NPCId = InNPCId;
			Actor->AddInstanceComponent(AgentComp);
			AgentComp->RegisterComponent();
			OutAgentComp = AgentComp;
			return Actor;
		}

		AActor* SpawnAffordanceActor(
			FName InObjectId,
			const FText& InDisplayName,
			FGameplayTag InInteractableTag,
			const TArray<FName>& InSupportedActions,
			UEGA_SmartObjectAffordanceComponent*& OutAffordanceComp,
			const FVector& Location = FVector::ZeroVector) const
		{
			OutAffordanceComp = nullptr;
			if (!TestWorld) return nullptr;

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Actor = TestWorld->SpawnActor<AActor>(AActor::StaticClass(), Location, FRotator::ZeroRotator, SpawnParams);
			if (!Actor) return nullptr;

			UEGA_SmartObjectAffordanceComponent* AffComp = NewObject<UEGA_SmartObjectAffordanceComponent>(Actor);
			if (!AffComp) return nullptr;

			AffComp->ObjectId = InObjectId;
			AffComp->DisplayName = InDisplayName;
			AffComp->InteractableTag = InInteractableTag;
			AffComp->SupportedActions = InSupportedActions;
			AffComp->bRequireSmartObjectSlotClaim = false;
			AffComp->bAutoRegisterSmartObjectOnBeginPlay = false;
			Actor->AddInstanceComponent(AffComp);
			AffComp->RegisterComponent();
			OutAffordanceComp = AffComp;
			return Actor;
		}

		~FEGA_ScopedV2CoreTestRig()
		{
			if (HarnessSub)
			{
				HarnessSub->OnNPCStateTreeEventTriggered.Clear();
				HarnessSub->OnDialogueTurnCompleted.Clear();
				HarnessSub->ClearQuestGuardPort();
				HarnessSub->ClearTimeWeatherPort();
				HarnessSub->ClearSubsystemOverrides();
				HarnessSub->ClearAllNPCContextState();
				HarnessSub = nullptr;
			}

			if (PoolSub)
			{
				PoolSub->OnRequestQueuedWaitingForSlot.Clear();
				PoolSub->OnEarlyFieldReady.Clear();
				PoolSub->OnPreSpeechEmbodimentReady.Clear();
				PoolSub->OnSpeechSentenceChunk.Clear();
				PoolSub->OnInferenceCompleted.Clear();
				PoolSub->CancelAllRequests();
				PoolSub->ClearCustomLLMBackend();
				PoolSub->ClearMockInferenceDispatch();
				PoolSub->ClearRuntimeApiKeyOverride();
				PoolSub->FlushPendingGameThreadCallbacks();
				PoolSub = nullptr;
			}

			if (TestWorld)
			{
				if (bRegisteredWorldContext && GEngine)
				{
					GEngine->DestroyWorldContext(TestWorld);
					bRegisteredWorldContext = false;
				}
				TestWorld->SetGameInstance(nullptr);
				TestWorld->DestroyWorld(false);
				TestWorld = nullptr;
			}

			if (MemSub)
			{
				MemSub->CloseSession();
				MemSub = nullptr;
			}

			if (TestGI.IsValid())
			{
				TestGI->Shutdown();
				TestGI->MarkAsGarbage();
				TestGI.Reset();
			}

			if (!TempTestDir.IsEmpty())
			{
				IFileManager::Get().DeleteDirectory(*TempTestDir, false, true);
			}
		}
	};

	static UEGA_CharacterCardDataAsset* CreateTestCard(
		FName InNpcId,
		const FString& InDisplayName,
		const FString& InCorePersona,
		FGameplayTag InArchetypeTag)
	{
		UEGA_CharacterCardDataAsset* Card = NewObject<UEGA_CharacterCardDataAsset>(GetTransientPackage());
		if (!Card) return nullptr;

		Card->NpcId = InNpcId;
		Card->DisplayName = FText::FromString(InDisplayName);
		Card->CorePersona = InCorePersona;
		Card->ArchetypeStyleTag = InArchetypeTag;
		Card->KnowledgePermissionTags.AddTag(EGA_Tags::Knowledge_Public);
		return Card;
	}

	static FEGA_QueuedActionPlan MakeSimpleActionPlan(const FString& InActionName, EEGA_ActionPlanPriority InPriority)
	{
		FEGA_QueuedActionPlan Plan;
		Plan.PlanId = FGuid::NewGuid();
		Plan.Priority = InPriority;
		Plan.ActionName = InActionName;

		FEGA_ActionStep Step;
		Step.StepType = EEGA_ActionStepType::WaitOrHold;
		Step.DurationSeconds = 2.0f;
		Plan.Steps.Add(Step);
		return Plan;
	}

	static const FEGA_EpisodicMemorySlot* FindSlotByEventId(
		const TArray<FEGA_EpisodicMemorySlot>& Slots,
		const FString& EventId)
	{
		for (const FEGA_EpisodicMemorySlot& Slot : Slots)
		{
			if (Slot.EventId == EventId) return &Slot;
		}
		return nullptr;
	}

	static bool HasSlotWithVerb(
		const TArray<FEGA_EpisodicMemorySlot>& Slots,
		FGameplayTag ExpectedVerbTag,
		FName OptionalSubjectKey = NAME_None)
	{
		for (const FEGA_EpisodicMemorySlot& Slot : Slots)
		{
			if (Slot.VerbTag != ExpectedVerbTag) continue;
			if (!OptionalSubjectKey.IsNone() && Slot.SubjectKey != OptionalSubjectKey) continue;
			return true;
		}
		return false;
	}
}

// ================================================================================================
// 1. EGA.V2.M1.AffordanceStockEmptyAndClosed
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V2M1AffordanceStockEmptyAndClosedTest,
	"EGA.V2.M1.AffordanceStockEmptyAndClosed",
	EGA_V2LivingWorldCoreTestUtils::TestFlags)

bool FEGA_V2M1AffordanceStockEmptyAndClosedTest::RunTest(const FString& Parameters)
{
	EGA_V2LivingWorldCoreTestUtils::FEGA_ScopedV2CoreTestRig Rig;
	TestTrue(TEXT("V2 core test rig initialized"), Rig.Initialize(/*bCreateWorld=*/true, /*bOpenIsolatedMemoryDb=*/false));
	if (!Rig.TestWorld) return false;

	UEGA_AgentComponent* CustomerAgent = nullptr;
	AActor* CustomerActor = Rig.SpawnAgentActor(TEXT("NPC_Villager_M1"), CustomerAgent, FVector(100.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("Customer actor spawned"), CustomerActor);
	TestNotNull(TEXT("Customer agent component valid"), CustomerAgent);
	if (!CustomerActor || !CustomerAgent) return false;

	const TArray<FName> ConsumeActions = { FName(TEXT("eat")), FName(TEXT("buy")), FName(TEXT("use")) };
	UEGA_SmartObjectAffordanceComponent* FoodAff = nullptr;
	AActor* FoodStallActor = Rig.SpawnAffordanceActor(
		TEXT("Stall_BreadBasket_01"),
		FText::FromString(TEXT("热面包篮")),
		EGA_Tags::Interactable_FoodPickup,
		ConsumeActions,
		FoodAff,
		FVector::ZeroVector);
	TestNotNull(TEXT("Food affordance actor spawned"), FoodStallActor);
	TestNotNull(TEXT("Food affordance component valid"), FoodAff);
	if (!FoodStallActor || !FoodAff) return false;

	// Untracked baseline: infinite stock, never depleted, actions allowed
	TestEqual(TEXT("Default ReplicatedStockCount is -1 (untracked)"), FoodAff->GetTrackedStockCount(), -1);
	TestEqual(TEXT("Default ReplicatedMaxStockCount is 0"), FoodAff->GetTrackedMaxStockCount(), 0);
	TestFalse(TEXT("Untracked affordance is not depleted"), FoodAff->IsDepletedStock());
	TestFalse(TEXT("Shop is open by default"), FoodAff->IsShopPermanentlyClosed());

	FString BlockedReason;
	TestTrue(TEXT("Untracked eat allowed"), FoodAff->CanActorUseSmartObject(CustomerActor, TEXT("eat"), BlockedReason));
	TestTrue(TEXT("Untracked buy allowed"), FoodAff->CanActorUseSmartObject(CustomerActor, TEXT("buy"), BlockedReason));
	TestTrue(TEXT("Untracked use allowed"), FoodAff->CanActorUseSmartObject(CustomerActor, TEXT("use"), BlockedReason));

	// Finite tracked stock: 2/4 -> prompt includes [余量:2/4], eat/buy/use remain allowed
	int32 StateChangeBroadcasts = 0;
	FoodAff->OnAffordanceStateChanged.AddLambda([&StateChangeBroadcasts]() { ++StateChangeBroadcasts; });

	FoodAff->SetTrackedStockAuthoritative(2, 4);
	TestEqual(TEXT("Tracked stock count is 2"), FoodAff->GetTrackedStockCount(), 2);
	TestEqual(TEXT("Tracked max stock count is 4"), FoodAff->GetTrackedMaxStockCount(), 4);
	TestFalse(TEXT("Stock 2/4 is not depleted"), FoodAff->IsDepletedStock());
	TestEqual(TEXT("State changed delegate fired once"), StateChangeBroadcasts, 1);

	const FString PartialStockPrompt = FoodAff->DescribeAffordanceForPrompt(CustomerActor, 200.0f);
	TestTrue(TEXT("Prompt displays [余量:2/4]"), PartialStockPrompt.Contains(TEXT("[余量:2/4]")));
	TestFalse(TEXT("Prompt does not display depleted marker when 2/4"), PartialStockPrompt.Contains(TEXT("[已售罄/空盘]")));
	TestTrue(TEXT("eat allowed at stock 2/4"), FoodAff->CanActorUseSmartObject(CustomerActor, TEXT("eat"), BlockedReason));
	TestTrue(TEXT("buy allowed at stock 2/4"), FoodAff->CanActorUseSmartObject(CustomerActor, TEXT("buy"), BlockedReason));
	TestTrue(TEXT("use allowed at stock 2/4"), FoodAff->CanActorUseSmartObject(CustomerActor, TEXT("use"), BlockedReason));

	// Depleted stock: 0/4 -> IsDepletedStock == true, prompt includes [已售罄/空盘], blocks eat/buy/use
	FoodAff->SetTrackedStockAuthoritative(0, 4);
	TestEqual(TEXT("Tracked stock count is 0"), FoodAff->GetTrackedStockCount(), 0);
	TestTrue(TEXT("Stock 0/4 reports IsDepletedStock == true"), FoodAff->IsDepletedStock());

	const FString EmptyStockPrompt = FoodAff->DescribeAffordanceForPrompt(CustomerActor, 200.0f);
	TestTrue(TEXT("Prompt displays [已售罄/空盘]"), EmptyStockPrompt.Contains(TEXT("[已售罄/空盘]")));

	TestFalse(TEXT("Depleted stock blocks eat"), FoodAff->CanActorUseSmartObject(CustomerActor, TEXT("eat"), BlockedReason));
	TestEqual(TEXT("Blocked reason for eat is 已售罄/空盘"), BlockedReason, FString(TEXT("已售罄/空盘")));
	TestFalse(TEXT("Depleted stock blocks buy"), FoodAff->CanActorUseSmartObject(CustomerActor, TEXT("buy"), BlockedReason));
	TestEqual(TEXT("Blocked reason for buy is 已售罄/空盘"), BlockedReason, FString(TEXT("已售罄/空盘")));
	TestFalse(TEXT("Depleted stock blocks use"), FoodAff->CanActorUseSmartObject(CustomerActor, TEXT("use"), BlockedReason));
	TestEqual(TEXT("Blocked reason for use is 已售罄/空盘"), BlockedReason, FString(TEXT("已售罄/空盘")));

	// Permanently closed shop (even with non-zero stock) -> prompt includes [停业/店主已故], blocks eat/buy/use
	FoodAff->SetTrackedStockAuthoritative(3, 4);
	TestFalse(TEXT("Restocked 3/4 is no longer depleted"), FoodAff->IsDepletedStock());

	FoodAff->SetShopClosedAuthoritative(true);
	TestTrue(TEXT("IsShopPermanentlyClosed == true"), FoodAff->IsShopPermanentlyClosed());

	const FString ClosedShopPrompt = FoodAff->DescribeAffordanceForPrompt(CustomerActor, 200.0f);
	TestTrue(TEXT("Prompt displays [停业/店主已故]"), ClosedShopPrompt.Contains(TEXT("[停业/店主已故]")));
	TestFalse(TEXT("Closed shop marker overrides remaining stock suffix"), ClosedShopPrompt.Contains(TEXT("[余量:3/4]")));

	TestFalse(TEXT("Closed shop blocks eat"), FoodAff->CanActorUseSmartObject(CustomerActor, TEXT("eat"), BlockedReason));
	TestEqual(TEXT("Closed shop eat reason is ShopPermanentlyClosed"), BlockedReason, FString(TEXT("ShopPermanentlyClosed")));
	TestFalse(TEXT("Closed shop blocks buy"), FoodAff->CanActorUseSmartObject(CustomerActor, TEXT("buy"), BlockedReason));
	TestEqual(TEXT("Closed shop buy reason is ShopPermanentlyClosed"), BlockedReason, FString(TEXT("ShopPermanentlyClosed")));
	TestFalse(TEXT("Closed shop blocks use"), FoodAff->CanActorUseSmartObject(CustomerActor, TEXT("use"), BlockedReason));
	TestEqual(TEXT("Closed shop use reason is ShopPermanentlyClosed"), BlockedReason, FString(TEXT("ShopPermanentlyClosed")));

	// Verify Interactable_MarketStall also blocks buy/use when depleted
	UEGA_SmartObjectAffordanceComponent* MarketAff = nullptr;
	AActor* MarketActor = Rig.SpawnAffordanceActor(
		TEXT("Market_SpiceStall_01"),
		FText::FromString(TEXT("香料货摊")),
		EGA_Tags::Interactable_MarketStall,
		ConsumeActions,
		MarketAff,
		FVector(250.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("Market stall actor spawned"), MarketActor);
	TestNotNull(TEXT("Market stall affordance valid"), MarketAff);
	if (!MarketActor || !MarketAff) return false;

	MarketAff->SetTrackedStockAuthoritative(0, 5);
	TestTrue(TEXT("Market stall reports depleted stock"), MarketAff->IsDepletedStock());
	TestFalse(TEXT("Depleted market stall blocks buy"), MarketAff->CanActorUseSmartObject(CustomerActor, TEXT("buy"), BlockedReason));
	TestEqual(TEXT("Depleted market stall reason is 已售罄/空盘"), BlockedReason, FString(TEXT("已售罄/空盘")));

	// Resetting max stock to 0 restores untracked infinite state
	FoodAff->SetShopClosedAuthoritative(false);
	FoodAff->SetTrackedStockAuthoritative(0, 0);
	TestEqual(TEXT("Reset stock returns -1"), FoodAff->GetTrackedStockCount(), -1);
	TestEqual(TEXT("Reset max stock returns 0"), FoodAff->GetTrackedMaxStockCount(), 0);
	TestFalse(TEXT("Reset affordance is not depleted"), FoodAff->IsDepletedStock());
	TestTrue(TEXT("Reopened untracked affordance allows use"), FoodAff->CanActorUseSmartObject(CustomerActor, TEXT("use"), BlockedReason));

	return true;
}

// ================================================================================================
// 2. EGA.V2.M2.System0GradedInterruptionAndBusyBrushOff
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V2M2System0GradedInterruptionAndBusyBrushOffTest,
	"EGA.V2.M2.System0GradedInterruptionAndBusyBrushOff",
	EGA_V2LivingWorldCoreTestUtils::TestFlags)

bool FEGA_V2M2System0GradedInterruptionAndBusyBrushOffTest::RunTest(const FString& Parameters)
{
	EGA_V2LivingWorldCoreTestUtils::FEGA_ScopedV2CoreTestRig Rig;
	TestTrue(TEXT("V2 core test rig initialized"), Rig.Initialize(/*bCreateWorld=*/true, /*bOpenIsolatedMemoryDb=*/true));
	if (!Rig.TestWorld || !Rig.MemSub) return false;

	UEGA_AgentComponent* BlacksmithAgent = nullptr;
	AActor* BlacksmithActor = Rig.SpawnAgentActor(TEXT("NPC_Blacksmith_M2"), BlacksmithAgent, FVector::ZeroVector);
	TestNotNull(TEXT("Blacksmith actor spawned"), BlacksmithActor);
	TestNotNull(TEXT("Blacksmith agent valid"), BlacksmithAgent);
	if (!BlacksmithActor || !BlacksmithAgent) return false;

	UEGA_CharacterCardDataAsset* BlacksmithCard = EGA_V2LivingWorldCoreTestUtils::CreateTestCard(
		TEXT("NPC_Blacksmith_M2"),
		TEXT("铁匠巴顿"),
		TEXT("巴顿是镇上脾气火爆但手艺精湛的老铁匠，干活时最烦游手好闲之人搭讪。"),
		EGA_Tags::AnimStyle_Archetype_Blacksmith);
	TestNotNull(TEXT("Blacksmith character card created"), BlacksmithCard);
	if (!BlacksmithCard) return false;

	BlacksmithAgent->CharacterCard = BlacksmithCard;
	BlacksmithAgent->CurrentLocationTag = EGA_Tags::Location_Blacksmith;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* PlayerActor = Rig.TestWorld->SpawnActor<AActor>(AActor::StaticClass(), FVector(180.0f, 0.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	AActor* StimulusActor = Rig.TestWorld->SpawnActor<AActor>(AActor::StaticClass(), FVector(0.0f, 400.0f, 0.0f), FRotator::ZeroRotator, SpawnParams);
	TestNotNull(TEXT("Player actor spawned"), PlayerActor);
	TestNotNull(TEXT("Stimulus actor spawned"), StimulusActor);
	if (!PlayerActor || !StimulusActor) return false;

	// --- Part A: System 0 Graded Interruption (Minor vs Crisis) & ResumeFromMinorInterruption ---
	int32 AudioCancelCount = 0;
	float LastFadeOutMs = -1.0f;
	int32 InterruptEventCount = 0;
	EEGA_InterruptionSeverity LastInterruptSeverity = EEGA_InterruptionSeverity::None;
	FString LastSpokenSentence;

	BlacksmithAgent->OnSpeechAudioCancelled.AddLambda([&AudioCancelCount, &LastFadeOutMs](float FadeMs)
	{
		++AudioCancelCount;
		LastFadeOutMs = FadeMs;
	});
	BlacksmithAgent->OnDialogueInterrupted.AddLambda([&InterruptEventCount, &LastInterruptSeverity](EEGA_InterruptionSeverity Sev, const FString&)
	{
		++InterruptEventCount;
		LastInterruptSeverity = Sev;
	});
	BlacksmithAgent->OnSpeechSentenceReceived.AddLambda([&LastSpokenSentence](const FString& Sentence, EEGA_FaceEmotion, uint32)
	{
		LastSpokenSentence = Sentence;
	});

	BlacksmithAgent->SetActiveDialogueSession(PlayerActor, TEXT("Player_M2"), /*bPauseActionPlan=*/true);
	TestTrue(TEXT("Active dialogue session established"), BlacksmithAgent->IsInActiveDialogue());

	// Queue one routine plan and one crisis plan to verify Crisis clears only non-crisis entries
	TestTrue(
		TEXT("Enqueued routine forge plan"),
		BlacksmithAgent->EnqueueActionPlan(
			EGA_V2LivingWorldCoreTestUtils::MakeSimpleActionPlan(TEXT("Forge_IronSword"), EEGA_ActionPlanPriority::Normal_TomorrowGoal),
			/*bSendStateTreeEvent=*/false));
	TestTrue(
		TEXT("Enqueued crisis guard alert plan"),
		BlacksmithAgent->EnqueueActionPlan(
			EGA_V2LivingWorldCoreTestUtils::MakeSimpleActionPlan(TEXT("Crisis_AlertGuard"), EEGA_ActionPlanPriority::Normal_TomorrowGoal),
			/*bSendStateTreeEvent=*/false));
	TestEqual(TEXT("Action queue has 2 plans prior to interruption"), BlacksmithAgent->GetActionPlanQueueNum(), 2);

	// None severity must return false without mutating state
	TestFalse(
		TEXT("Severity::None is rejected by InterruptActiveDialogueTurn"),
		BlacksmithAgent->InterruptActiveDialogueTurn(EEGA_InterruptionSeverity::None, StimulusActor, FVector::ZeroVector, TEXT("Noop"), 80.0f));

	// Minor interruption: cancels speech audio, shifts gaze to stimulus, preserves active dialogue session
	TestTrue(
		TEXT("Minor interruption succeeds"),
		BlacksmithAgent->InterruptActiveDialogueTurn(
			EEGA_InterruptionSeverity::Minor,
			StimulusActor,
			StimulusActor->GetActorLocation(),
			TEXT("SuddenThunder"),
			80.0f));
	TestEqual(TEXT("Interruption severity is Minor"), BlacksmithAgent->GetInterruptionSeverity(), EEGA_InterruptionSeverity::Minor);
	TestEqual(TEXT("Last interrupt delegate severity is Minor"), LastInterruptSeverity, EEGA_InterruptionSeverity::Minor);
	TestEqual(TEXT("Speech audio cancel broadcast fired"), AudioCancelCount, 1);
	TestTrue(TEXT("FadeOutMs matches 80ms"), FMath::IsNearlyEqual(LastFadeOutMs, 80.0f, KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Minor interruption preserves active dialogue session"), BlacksmithAgent->IsInActiveDialogue());
	TestSamePtr(TEXT("Minor interruption shifts gaze to stimulus actor"), BlacksmithAgent->ReplicatedGazeTargetActor.Get(), StimulusActor);
	TestEqual(TEXT("Minor interruption keeps queued plans intact"), BlacksmithAgent->GetActionPlanQueueNum(), 2);

	// ResumeFromMinorInterruption: clears severity to None, restores gaze to PlayerActor, speaks resume cue
	BlacksmithAgent->ResumeFromMinorInterruption();
	TestEqual(TEXT("ResumeFromMinorInterruption clears severity to None"), BlacksmithAgent->GetInterruptionSeverity(), EEGA_InterruptionSeverity::None);
	TestTrue(TEXT("Dialogue session remains active after minor resume"), BlacksmithAgent->IsInActiveDialogue());
	TestSamePtr(TEXT("Gaze restored to PlayerActor on minor resume"), BlacksmithAgent->ReplicatedGazeTargetActor.Get(), PlayerActor);
	TestTrue(TEXT("Minor resume broadcasts resumption line"), LastSpokenSentence.Contains(TEXT("刚才说到哪了")));

	// Crisis interruption: drops active dialogue session, marks State_Panicked, purges non-crisis plans
	TestTrue(
		TEXT("Crisis interruption succeeds"),
		BlacksmithAgent->InterruptActiveDialogueTurn(
			EEGA_InterruptionSeverity::Crisis,
			StimulusActor,
			StimulusActor->GetActorLocation(),
			TEXT("WeaponDrawnInShop"),
			80.0f));
	TestEqual(TEXT("Interruption severity is Crisis"), BlacksmithAgent->GetInterruptionSeverity(), EEGA_InterruptionSeverity::Crisis);
	TestEqual(TEXT("Interrupt event fired twice total"), InterruptEventCount, 2);
	TestFalse(TEXT("Crisis interruption clears active dialogue session"), BlacksmithAgent->IsInActiveDialogue());
	TestTrue(TEXT("Crisis interruption adds State_Panicked when not in combat"), BlacksmithAgent->ActiveStateTags.HasTag(EGA_Tags::State_Panicked));
	TestEqual(TEXT("Crisis interruption removes non-crisis plan and preserves crisis plan"), BlacksmithAgent->GetActionPlanQueueNum(), 1);
	TestNotNull(TEXT("Remaining active plan is valid"), BlacksmithAgent->GetActiveActionPlan());
	if (const FEGA_QueuedActionPlan* RemainingPlan = BlacksmithAgent->GetActiveActionPlan())
	{
		TestEqual(TEXT("Preserved plan is Crisis_AlertGuard"), RemainingPlan->ActionName, FString(TEXT("Crisis_AlertGuard")));
	}

	// --- Part B: EvaluateBusyBrushOffDirective ---
	UEGA_AgentComponent* BusyAgent = nullptr;
	AActor* BusyActor = Rig.SpawnAgentActor(TEXT("NPC_Baker_M2"), BusyAgent, FVector(300.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("Busy baker actor spawned"), BusyActor);
	TestNotNull(TEXT("Busy baker agent valid"), BusyAgent);
	if (!BusyActor || !BusyAgent) return false;

	FString BrushOffDirective;
	// Baseline peaceful, idle, rested -> no brush-off
	BusyAgent->VitalNeeds.Fatigue01 = 0.20f;
	TestFalse(
		TEXT("Idle rested NPC does not brush off casual chat"),
		BusyAgent->EvaluateBusyBrushOffDirective(TEXT("Player_M2"), TEXT("今天天气真不错啊，最近生意怎么样？"), BrushOffDirective));
	TestTrue(TEXT("BrushOffDirective empty when not busy"), BrushOffDirective.IsEmpty());

	// BusyWorking + casual chat -> returns [BusyState: KeepWorking_ShortBrushOff]
	BusyAgent->ActiveStateTags.AddTag(EGA_Tags::State_BusyWorking);
	TestTrue(
		TEXT("BusyWorking NPC brushes off casual chat"),
		BusyAgent->EvaluateBusyBrushOffDirective(TEXT("Player_M2"), TEXT("今天天气真不错啊，咱们随便聊聊？"), BrushOffDirective));
	TestTrue(
		TEXT("Busy directive contains [BusyState: KeepWorking_ShortBrushOff]"),
		BrushOffDirective.Contains(TEXT("[BusyState: KeepWorking_ShortBrushOff]")));
	const FString CapturedBusyDirective = BrushOffDirective;

	// Urgent keywords ("偷", "欠钱", "投降") MUST bypass brush-off
	TestFalse(
		TEXT("Urgent keyword '偷' bypasses busy brush-off"),
		BusyAgent->EvaluateBusyBrushOffDirective(TEXT("Player_M2"), TEXT("快看，有人在偷你柜台里的面包！"), BrushOffDirective));
	TestTrue(TEXT("Directive empty on '偷' bypass"), BrushOffDirective.IsEmpty());

	TestFalse(
		TEXT("Urgent keyword '欠钱' bypasses busy brush-off"),
		BusyAgent->EvaluateBusyBrushOffDirective(TEXT("Player_M2"), TEXT("我来把上次欠钱的账结清。"), BrushOffDirective));
	TestTrue(TEXT("Directive empty on '欠钱' bypass"), BrushOffDirective.IsEmpty());

	TestFalse(
		TEXT("Urgent keyword '投降' bypasses busy brush-off"),
		BusyAgent->EvaluateBusyBrushOffDirective(TEXT("Player_M2"), TEXT("别动手，我投降！"), BrushOffDirective));
	TestTrue(TEXT("Directive empty on '投降' bypass"), BrushOffDirective.IsEmpty());

	// High fatigue (> 0.80) without BusyWorking tag also triggers brush-off on casual chat
	BusyAgent->ActiveStateTags.RemoveTag(EGA_Tags::State_BusyWorking);
	BusyAgent->VitalNeeds.Fatigue01 = 0.88f;
	TestTrue(
		TEXT("Fatigued (>0.80) NPC brushes off casual chat"),
		BusyAgent->EvaluateBusyBrushOffDirective(TEXT("Player_M2"), TEXT("陪我闲聊几句吧。"), BrushOffDirective));
	TestTrue(
		TEXT("Fatigued directive contains [BusyState: KeepWorking_ShortBrushOff]"),
		BrushOffDirective.Contains(TEXT("[BusyState: KeepWorking_ShortBrushOff]")));

	// High Respect (>= 70) bypasses brush-off even when fatigued/busy
	FEGA_NPCSubjectRelationRow RespectedRel;
	RespectedRel.NPCId = TEXT("NPC_Baker_M2");
	RespectedRel.SubjectKey = TEXT("Player_Respected_M2");
	RespectedRel.RespectScore = 75.0f;
	TestTrue(TEXT("Upserted high-respect relation"), Rig.MemSub->UpsertSubjectRelation(RespectedRel));
	TestFalse(
		TEXT("High respect (>=70) bypasses fatigued brush-off"),
		BusyAgent->EvaluateBusyBrushOffDirective(TEXT("Player_Respected_M2"), TEXT("今天天气真不错啊。"), BrushOffDirective));

	// --- Part C: FEGA_PromptAssembler StaticCachePrefix (Slots 1-3) Byte-Identity ---
	const FEGA_FeatureConfig Config = EGA_V2LivingWorldCoreTestUtils::MakeDeterministicV2Config();
	FEGA_PromptAssemblyContext BaseContext;
	BaseContext.CharacterCard = BlacksmithCard;
	BaseContext.CurrentLocationTag = EGA_Tags::Location_Blacksmith;
	BaseContext.AuthorizedKnowledgeTags.AddTag(EGA_Tags::Knowledge_Public);
	BaseContext.TimeWeatherSnapshot = TEXT("Day 2 | 14:30 (Day) | Clear");
	BaseContext.SanitizedSandwichPlayerInput = TEXT("[PlayerSpeech] 你好，铁匠师傅。 [/PlayerSpeech]");

	const FEGA_AssembledPromptBundle BaselineBundle = FEGA_PromptAssembler::AssembleActorDialoguePrompt(BaseContext, Config);

	FEGA_PromptAssemblyContext V2DirectivesContext = BaseContext;
	V2DirectivesContext.BusyBrushOffDirective = CapturedBusyDirective;
	V2DirectivesContext.ActiveCommitmentsSummary = TEXT("Commit_D2_Sword: 约定第3天10:00交付精铁长剑 x1 (120G)");

	const FEGA_AssembledPromptBundle V2DirectivesBundle = FEGA_PromptAssembler::AssembleActorDialoguePrompt(V2DirectivesContext, Config);

	TestFalse(TEXT("Baseline StaticCachePrefix is non-empty"), BaselineBundle.StaticCachePrefix.IsEmpty());
	TestTrue(
		TEXT("StaticCachePrefix (Slots 1-3) is byte-identical with and without BusyBrushOffDirective & ActiveCommitmentsSummary"),
		BaselineBundle.StaticCachePrefix.Equals(V2DirectivesBundle.StaticCachePrefix, ESearchCase::CaseSensitive));
	TestTrue(
		TEXT("FullSystemPrompt remains byte-identical across V2 dynamic directives"),
		BaselineBundle.FullSystemPrompt.Equals(V2DirectivesBundle.FullSystemPrompt, ESearchCase::CaseSensitive));

	TestFalse(TEXT("Baseline DynamicTurnSuffix omits BusyBrushOff"), BaselineBundle.DynamicTurnSuffix.Contains(TEXT("[BusyState: KeepWorking_ShortBrushOff]")));
	TestFalse(TEXT("Baseline DynamicTurnSuffix omits ActiveCommitments"), BaselineBundle.DynamicTurnSuffix.Contains(TEXT("[ActiveCommitments]:")));
	TestTrue(TEXT("V2 DynamicTurnSuffix injects BusyBrushOffDirective in Slot 8"), V2DirectivesBundle.DynamicTurnSuffix.Contains(TEXT("[BusyState: KeepWorking_ShortBrushOff]")));
	TestTrue(TEXT("V2 DynamicTurnSuffix injects ActiveCommitmentsSummary in Slot 5"), V2DirectivesBundle.DynamicTurnSuffix.Contains(TEXT("[ActiveCommitments]:")));
	TestTrue(TEXT("V2 DynamicTurnSuffix contains commitment summary payload"), V2DirectivesBundle.DynamicTurnSuffix.Contains(TEXT("Commit_D2_Sword")));

	return true;
}

// ================================================================================================
// 3. EGA.V2.M2.PersonaBiasedGossipMutationAndCorrection
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V2M2PersonaBiasedGossipMutationAndCorrectionTest,
	"EGA.V2.M2.PersonaBiasedGossipMutationAndCorrection",
	EGA_V2LivingWorldCoreTestUtils::TestFlags)

bool FEGA_V2M2PersonaBiasedGossipMutationAndCorrectionTest::RunTest(const FString& Parameters)
{
	EGA_V2LivingWorldCoreTestUtils::FEGA_ScopedV2CoreTestRig Rig;
	TestTrue(TEXT("V2 core test rig initialized"), Rig.Initialize(/*bCreateWorld=*/false, /*bOpenIsolatedMemoryDb=*/true));
	if (!Rig.MemSub) return false;

	// --- Part A: GetCredibilityWeightForHearsayHop ---
	TestTrue(
		TEXT("Hop 0 credibility weight is 1.0"),
		FMath::IsNearlyEqual(FEGA_MemoryRetentionSolver::GetCredibilityWeightForHearsayHop(0), 1.0f, KINDA_SMALL_NUMBER));
	TestTrue(
		TEXT("Hop 1 credibility weight is 0.72"),
		FMath::IsNearlyEqual(FEGA_MemoryRetentionSolver::GetCredibilityWeightForHearsayHop(1), 0.72f, KINDA_SMALL_NUMBER));
	TestTrue(
		TEXT("Hop 2 credibility weight is 0.48"),
		FMath::IsNearlyEqual(FEGA_MemoryRetentionSolver::GetCredibilityWeightForHearsayHop(2), 0.48f, KINDA_SMALL_NUMBER));
	TestTrue(
		TEXT("Hop 4 credibility weight stays floored at 0.48"),
		FMath::IsNearlyEqual(FEGA_MemoryRetentionSolver::GetCredibilityWeightForHearsayHop(4), 0.48f, KINDA_SMALL_NUMBER));

	// --- Part B: ApplyPersonaBiasedRumorMutation ---
	const FString EyewitnessSummary = TEXT("我亲眼看见Player_Hero在酒馆门口与商贩起了争执。");

	// 1) Drunkard -> ExaggeratedByDrunkard
	FName DistortionTag = NAME_None;
	const FString DrunkardMutated = FEGA_MemoryRetentionSolver::ApplyPersonaBiasedRumorMutation(
		TEXT("NPC_Drunkard_A"),
		EGA_Tags::AnimStyle_Archetype_Drunkard,
		nullptr,
		EyewitnessSummary,
		1,
		DistortionTag);
	TestEqual(TEXT("Drunkard archetype produces ExaggeratedByDrunkard"), DistortionTag, FName(TEXT("ExaggeratedByDrunkard")));
	TestTrue(TEXT("Drunkard mutation escalates 争执 -> 大打出手"), DrunkardMutated.Contains(TEXT("大打出手")));
	TestTrue(TEXT("Drunkard mutation tags drunken exaggeration"), DrunkardMutated.Contains(TEXT("醉汉夸大传闻")));

	// 2) Disgust >= 60 -> HostileAggressorFlip
	FEGA_NPCSubjectRelationRow HostileRel;
	HostileRel.NPCId = TEXT("NPC_Hostile_B");
	HostileRel.SubjectKey = TEXT("Player_Hero");
	HostileRel.DisgustScore = 65.0f;
	HostileRel.RespectScore = 10.0f;
	const FString HostileMutated = FEGA_MemoryRetentionSolver::ApplyPersonaBiasedRumorMutation(
		TEXT("NPC_Hostile_B"),
		EGA_Tags::AnimStyle_Archetype_Civilian,
		&HostileRel,
		EyewitnessSummary,
		1,
		DistortionTag);
	TestEqual(TEXT("Disgust >= 60 produces HostileAggressorFlip"), DistortionTag, FName(TEXT("HostileAggressorFlip")));
	TestTrue(TEXT("Hostile mutation frames subject as aggressor"), HostileMutated.Contains(TEXT("带敌意转述")));

	// 3) Respect >= 70 -> RespectSoftened
	FEGA_NPCSubjectRelationRow RespectRel;
	RespectRel.NPCId = TEXT("NPC_Friend_C");
	RespectRel.SubjectKey = TEXT("Player_Hero");
	RespectRel.DisgustScore = 5.0f;
	RespectRel.FearScore = 5.0f;
	RespectRel.RespectScore = 75.0f;
	const FString RespectMutated = FEGA_MemoryRetentionSolver::ApplyPersonaBiasedRumorMutation(
		TEXT("NPC_Friend_C"),
		EGA_Tags::AnimStyle_Archetype_Civilian,
		&RespectRel,
		EyewitnessSummary,
		1,
		DistortionTag);
	TestEqual(TEXT("Respect >= 70 produces RespectSoftened"), DistortionTag, FName(TEXT("RespectSoftened")));
	TestTrue(TEXT("Respect mutation softens incident as misunderstanding"), RespectMutated.Contains(TEXT("熟人替其开脱")));

	// --- Part C: PropagateEncounterGossipWithPersonaBias persisting HearsayHopCount & RumorDistortionTag to SQLite V2 ---
	FEGA_EpisodicMemorySlot FirstHandSlot;
	FirstHandSlot.NPCId = TEXT("NPC_Drunkard_A");
	FirstHandSlot.EventId = TEXT("Evt_TavernScuffle_V2");
	FirstHandSlot.SubjectKey = TEXT("Player_Hero");
	FirstHandSlot.SummaryText = EyewitnessSummary;
	FirstHandSlot.InitialImportance = 85.0f;
	FirstHandSlot.CurrentRetentionScore = 85.0f;
	FirstHandSlot.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
	FirstHandSlot.SourceCredibilityWeight = 1.0f;
	FirstHandSlot.HearsayHopCount = 0;
	FirstHandSlot.VerbTag = EGA_Tags::Verb_NonLethalAttack;
	FirstHandSlot.LocationTag = EGA_Tags::Location_Tavern;
	FirstHandSlot.CreatedDay = 1;
	FirstHandSlot.LastReinforcedDay = 1;

	TestTrue(TEXT("Recorded eyewitness memory on NPC_Drunkard_A"), Rig.MemSub->RecordEpisodicMemory(TEXT("NPC_Drunkard_A"), FirstHandSlot));

	int32 Hop1Transferred = 0;
	int32 Hop1Conflicts = 0;
	TestTrue(
		TEXT("Hop 1 persona-biased gossip propagation succeeded"),
		Rig.MemSub->PropagateEncounterGossipWithPersonaBias(
			TEXT("NPC_Drunkard_A"),
			EGA_Tags::AnimStyle_Archetype_Drunkard,
			TEXT("NPC_Listener_B"),
			1,
			&Hop1Transferred,
			&Hop1Conflicts));
	TestEqual(TEXT("Hop 1 transferred 1 gossip slot"), Hop1Transferred, 1);
	TestEqual(TEXT("Hop 1 produced 0 conflicts"), Hop1Conflicts, 0);

	TArray<FEGA_EpisodicMemorySlot> ListenerBSlots;
	TestTrue(TEXT("Loaded NPC_Listener_B slots from SQLite"), Rig.MemSub->GetEpisodicMemories(TEXT("NPC_Listener_B"), ListenerBSlots));
	const FEGA_EpisodicMemorySlot* Hop1Slot = EGA_V2LivingWorldCoreTestUtils::FindSlotByEventId(ListenerBSlots, TEXT("Evt_TavernScuffle_V2"));
	TestNotNull(TEXT("Hop 1 slot persisted in SQLite for NPC_Listener_B"), Hop1Slot);
	if (!Hop1Slot) return false;

	TestEqual(TEXT("Hop 1 HearsayHopCount persisted as 1"), Hop1Slot->HearsayHopCount, 1);
	TestEqual(TEXT("Hop 1 RumorDistortionTag persisted as ExaggeratedByDrunkard"), Hop1Slot->RumorDistortionTag, FName(TEXT("ExaggeratedByDrunkard")));
	TestTrue(TEXT("Hop 1 SourceCredibilityWeight persisted as 0.72"), FMath::IsNearlyEqual(Hop1Slot->SourceCredibilityWeight, 0.72f, 0.001f));
	TestTrue(TEXT("Hop 1 SummaryText persisted drunken exaggeration"), Hop1Slot->SummaryText.Contains(TEXT("大打出手")));

	// Propagate Hop 1 -> Hop 2 with hostile Disgust >= 60 bias on NPC_Listener_B
	FEGA_NPCSubjectRelationRow ListenerBHostileRel;
	ListenerBHostileRel.NPCId = TEXT("NPC_Listener_B");
	ListenerBHostileRel.SubjectKey = TEXT("Player_Hero");
	ListenerBHostileRel.DisgustScore = 70.0f;
	TestTrue(TEXT("Upserted hostile relation for NPC_Listener_B"), Rig.MemSub->UpsertSubjectRelation(ListenerBHostileRel));

	int32 Hop2Transferred = 0;
	int32 Hop2Conflicts = 0;
	TestTrue(
		TEXT("Hop 2 persona-biased gossip propagation succeeded"),
		Rig.MemSub->PropagateEncounterGossipWithPersonaBias(
			TEXT("NPC_Listener_B"),
			EGA_Tags::AnimStyle_Archetype_Civilian,
			TEXT("NPC_Listener_C"),
			1,
			&Hop2Transferred,
			&Hop2Conflicts));
	TestEqual(TEXT("Hop 2 transferred 1 gossip slot"), Hop2Transferred, 1);

	TArray<FEGA_EpisodicMemorySlot> ListenerCSlots;
	TestTrue(TEXT("Loaded NPC_Listener_C slots from SQLite"), Rig.MemSub->GetEpisodicMemories(TEXT("NPC_Listener_C"), ListenerCSlots));
	const FEGA_EpisodicMemorySlot* Hop2Slot = EGA_V2LivingWorldCoreTestUtils::FindSlotByEventId(ListenerCSlots, TEXT("Evt_TavernScuffle_V2"));
	TestNotNull(TEXT("Hop 2 slot persisted in SQLite for NPC_Listener_C"), Hop2Slot);
	if (!Hop2Slot) return false;

	TestEqual(TEXT("Hop 2 HearsayHopCount persisted as 2"), Hop2Slot->HearsayHopCount, 2);
	TestEqual(TEXT("Hop 2 RumorDistortionTag persisted as HostileAggressorFlip"), Hop2Slot->RumorDistortionTag, FName(TEXT("HostileAggressorFlip")));
	TestTrue(TEXT("Hop 2 SourceCredibilityWeight persisted as 0.48"), FMath::IsNearlyEqual(Hop2Slot->SourceCredibilityWeight, 0.48f, 0.001f));

	// --- Part D: CorrectRumorDiscrepancy clearing distortion & restoring credibility to 0.85f ---
	const FString VerifiedSummary = TEXT("经当面核实，那只是酒馆账目口头误会，并未动手打架。");
	TestTrue(
		TEXT("CorrectRumorDiscrepancy succeeds on hearsay slot"),
		Rig.MemSub->CorrectRumorDiscrepancy(TEXT("NPC_Listener_B"), TEXT("Evt_TavernScuffle_V2"), VerifiedSummary, 2));

	ListenerBSlots.Reset();
	TestTrue(TEXT("Reloaded NPC_Listener_B slots after correction"), Rig.MemSub->GetEpisodicMemories(TEXT("NPC_Listener_B"), ListenerBSlots));
	const FEGA_EpisodicMemorySlot* CorrectedSlot = EGA_V2LivingWorldCoreTestUtils::FindSlotByEventId(ListenerBSlots, TEXT("Evt_TavernScuffle_V2"));
	TestNotNull(TEXT("Corrected slot exists in SQLite"), CorrectedSlot);
	if (!CorrectedSlot) return false;

	TestEqual(TEXT("Distortion cleared to VerifiedCorrected"), CorrectedSlot->RumorDistortionTag, FName(TEXT("VerifiedCorrected")));
	TestTrue(TEXT("Credibility restored to 0.85f"), FMath::IsNearlyEqual(CorrectedSlot->SourceCredibilityWeight, 0.85f, 0.001f));
	TestEqual(TEXT("Summary replaced with corrected fact"), CorrectedSlot->SummaryText, VerifiedSummary);
	TestEqual(TEXT("LastReinforcedDay updated to Day 2"), CorrectedSlot->LastReinforcedDay, 2);

	// First-hand eyewitness memories (HearsayHopCount == 0) cannot be rewritten via CorrectRumorDiscrepancy
	TestFalse(
		TEXT("CorrectRumorDiscrepancy refuses to alter FirstHandWitnessed (Hop 0) slot"),
		Rig.MemSub->CorrectRumorDiscrepancy(TEXT("NPC_Drunkard_A"), TEXT("Evt_TavernScuffle_V2"), VerifiedSummary, 2));

	return true;
}

// ================================================================================================
// 4. EGA.V2.M3.SQLiteV2CommitmentsAndDebtLedger
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V2M3SQLiteV2CommitmentsAndDebtLedgerTest,
	"EGA.V2.M3.SQLiteV2CommitmentsAndDebtLedger",
	EGA_V2LivingWorldCoreTestUtils::TestFlags)

bool FEGA_V2M3SQLiteV2CommitmentsAndDebtLedgerTest::RunTest(const FString& Parameters)
{
	EGA_V2LivingWorldCoreTestUtils::FEGA_ScopedV2CoreTestRig Rig;
	TestTrue(TEXT("V2 core test rig initialized"), Rig.Initialize(/*bCreateWorld=*/false, /*bOpenIsolatedMemoryDb=*/true));
	if (!Rig.MemSub) return false;

	// --- Part A: FEGA_SovereigntyGateSolver::ValidateCommitmentProposal ---
	const int32 CurrentDay = 3;
	const float CurrentHour = 10.0f;

	FEGA_CommitmentProposal PastDayProposal;
	PastDayProposal.PromisorId = TEXT("NPC_Blacksmith_M3");
	PastDayProposal.PromiseeKey = TEXT("Player_M3");
	PastDayProposal.Kind = EEGA_CommitmentKind::DeliverItem;
	PastDayProposal.ItemId = TEXT("Item_IronIngot");
	PastDayProposal.Quantity = 2;
	PastDayProposal.AgreedPrice = 40;
	PastDayProposal.LocationTag = EGA_Tags::Location_Blacksmith;
	PastDayProposal.DueDay = 2;
	PastDayProposal.DueHour = 14.0f;

	FEGA_CommitmentRow ValidatedRow;
	FString RejectionReason;
	FGameplayTagContainer PublicOnlyTags;
	PublicOnlyTags.AddTag(EGA_Tags::Knowledge_Public);

	TestFalse(
		TEXT("ValidateCommitmentProposal rejects past DueDay"),
		FEGA_SovereigntyGateSolver::ValidateCommitmentProposal(PastDayProposal, CurrentDay, CurrentHour, PublicOnlyTags, ValidatedRow, RejectionReason));
	TestEqual(TEXT("Past DueDay reason is DueDayOutOfRange"), RejectionReason, FString(TEXT("DueDayOutOfRange")));

	FEGA_CommitmentProposal PastHourProposal = PastDayProposal;
	PastHourProposal.DueDay = CurrentDay;
	PastHourProposal.DueHour = 9.0f;
	TestFalse(
		TEXT("ValidateCommitmentProposal rejects same-day past DueHour"),
		FEGA_SovereigntyGateSolver::ValidateCommitmentProposal(PastHourProposal, CurrentDay, CurrentHour, PublicOnlyTags, ValidatedRow, RejectionReason));
	TestEqual(TEXT("Past DueHour reason is DueTimeAlreadyPassed"), RejectionReason, FString(TEXT("DueTimeAlreadyPassed")));

	FEGA_CommitmentProposal CraftProposal;
	CraftProposal.PromisorId = TEXT("NPC_Blacksmith_M3");
	CraftProposal.PromiseeKey = TEXT("Player_M3");
	CraftProposal.Kind = EEGA_CommitmentKind::CraftOrder;
	CraftProposal.ItemId = TEXT("Item_SteelLongsword");
	CraftProposal.Quantity = 1;
	CraftProposal.AgreedPrice = 120;
	CraftProposal.LocationTag = EGA_Tags::Location_Blacksmith;
	CraftProposal.DueDay = 5;
	CraftProposal.DueHour = 14.0f;
	CraftProposal.Notes = TEXT("精锻长剑订单");

	TestFalse(
		TEXT("ValidateCommitmentProposal rejects CraftOrder without Knowledge_MasterCraftsman"),
		FEGA_SovereigntyGateSolver::ValidateCommitmentProposal(CraftProposal, CurrentDay, CurrentHour, PublicOnlyTags, ValidatedRow, RejectionReason));
	TestEqual(TEXT("Missing craft tag reason is CraftOrderRequiresMasterCraftsman"), RejectionReason, FString(TEXT("CraftOrderRequiresMasterCraftsman")));

	FGameplayTagContainer MasterCraftTags = PublicOnlyTags;
	MasterCraftTags.AddTag(EGA_Tags::Knowledge_MasterCraftsman);

	FEGA_CommitmentRow CraftCommitRow;
	TestTrue(
		TEXT("ValidateCommitmentProposal approves valid CraftOrder with Knowledge_MasterCraftsman"),
		FEGA_SovereigntyGateSolver::ValidateCommitmentProposal(CraftProposal, CurrentDay, CurrentHour, MasterCraftTags, CraftCommitRow, RejectionReason));
	TestTrue(TEXT("Validated CraftCommitRow is valid"), CraftCommitRow.IsValidRow());
	TestEqual(TEXT("Validated status defaults to Active"), CraftCommitRow.Status, EEGA_CommitmentStatus::Active);
	TestEqual(TEXT("Validated CreatedDay matches CurrentDay"), CraftCommitRow.CreatedDay, CurrentDay);
	TestEqual(TEXT("Validated ItemId matches"), CraftCommitRow.ItemId, FName(TEXT("Item_SteelLongsword")));
	TestEqual(TEXT("Validated AgreedPrice matches"), CraftCommitRow.AgreedPrice, 120);

	// --- Part B: SQLite V2 NPC_Commitments & NPC_Debt_Ledger CRUD ---
	FEGA_CommitmentProposal MerchantProposal;
	MerchantProposal.PromisorId = TEXT("NPC_Merchant_M3");
	MerchantProposal.PromiseeKey = TEXT("Player_M3");
	MerchantProposal.Kind = EEGA_CommitmentKind::DeliverItem;
	MerchantProposal.ItemId = TEXT("Item_SaffronCrate");
	MerchantProposal.Quantity = 3;
	MerchantProposal.AgreedPrice = 60;
	MerchantProposal.LocationTag = EGA_Tags::Location_Market;
	MerchantProposal.DueDay = 4;
	MerchantProposal.DueHour = 12.0f;
	MerchantProposal.Notes = TEXT("香料补货约定");

	FEGA_CommitmentRow OverdueCommitRow;
	TestTrue(
		TEXT("Validated Merchant DeliverItem proposal"),
		FEGA_SovereigntyGateSolver::ValidateCommitmentProposal(MerchantProposal, CurrentDay, CurrentHour, PublicOnlyTags, OverdueCommitRow, RejectionReason));

	TestTrue(TEXT("UpsertCommitment succeeded for CraftOrder"), Rig.MemSub->UpsertCommitment(CraftCommitRow));
	TestTrue(TEXT("UpsertCommitment succeeded for Merchant DeliverItem"), Rig.MemSub->UpsertCommitment(OverdueCommitRow));

	const TArray<FEGA_CommitmentRow> BlacksmithPromisorRows = Rig.MemSub->GetCommitmentsForPromisor(TEXT("NPC_Blacksmith_M3"), true);
	TestEqual(TEXT("Blacksmith has 1 open commitment as promisor"), BlacksmithPromisorRows.Num(), 1);
	const TArray<FEGA_CommitmentRow> PlayerPromiseeRows = Rig.MemSub->GetCommitmentsForPromisee(TEXT("Player_M3"), true);
	TestEqual(TEXT("Player has 2 open commitments as promisee"), PlayerPromiseeRows.Num(), 2);
	TestEqual(TEXT("GetAllOpenCommitments returns 2 rows"), Rig.MemSub->GetAllOpenCommitments().Num(), 2);

	FEGA_DebtLedgerRow DebtDueDay5;
	DebtDueDay5.DebtId = TEXT("Debt_TavernTab_01");
	DebtDueDay5.DebtorId = TEXT("Player_M3");
	DebtDueDay5.CreditorId = TEXT("NPC_Innkeeper_M3");
	DebtDueDay5.AmountCoins = 45;
	DebtDueDay5.ItemReason = TEXT("酒馆麦酒赊账");
	DebtDueDay5.CreatedDay = 3;
	DebtDueDay5.DueDay = 5;
	DebtDueDay5.Status = EEGA_DebtStatus::Open;

	FEGA_DebtLedgerRow DebtDueDay6;
	DebtDueDay6.DebtId = TEXT("Debt_TavernTab_02");
	DebtDueDay6.DebtorId = TEXT("NPC_Drunkard_M3");
	DebtDueDay6.CreditorId = TEXT("NPC_Innkeeper_M3");
	DebtDueDay6.AmountCoins = 20;
	DebtDueDay6.ItemReason = TEXT("晚饭赊账");
	DebtDueDay6.CreatedDay = 3;
	DebtDueDay6.DueDay = 6;
	DebtDueDay6.Status = EEGA_DebtStatus::Open;

	TestTrue(TEXT("RecordDebt succeeded for Debt_TavernTab_01"), Rig.MemSub->RecordDebt(DebtDueDay5));
	TestTrue(TEXT("RecordDebt succeeded for Debt_TavernTab_02"), Rig.MemSub->RecordDebt(DebtDueDay6));
	TestEqual(TEXT("Debtor Player_M3 has 1 unpaid debt"), Rig.MemSub->GetDebtsForDebtor(TEXT("Player_M3"), true).Num(), 1);
	TestEqual(TEXT("Creditor NPC_Innkeeper_M3 has 2 unpaid debts"), Rig.MemSub->GetDebtsForCreditor(TEXT("NPC_Innkeeper_M3"), true).Num(), 2);

	// Seed a hearsay episodic slot with non-zero HearsayHopCount & RumorDistortionTag for snapshot round-trip verification
	FEGA_EpisodicMemorySlot GossipPersistSlot;
	GossipPersistSlot.NPCId = TEXT("NPC_Innkeeper_M3");
	GossipPersistSlot.SlotIndex = 0;
	GossipPersistSlot.EventId = TEXT("Evt_MarketRumor_Snapshot");
	GossipPersistSlot.SubjectKey = TEXT("Player_M3");
	GossipPersistSlot.SummaryText = TEXT("听说（醉汉夸大传闻，恐有失实）：闹得天翻地覆。");
	GossipPersistSlot.InitialImportance = 70.0f;
	GossipPersistSlot.CurrentRetentionScore = 70.0f;
	GossipPersistSlot.SourceType = EEGA_EpistemicSourceType::SecondHandGossip;
	GossipPersistSlot.SourceCredibilityWeight = 0.48f;
	GossipPersistSlot.HearsayHopCount = 2;
	GossipPersistSlot.RumorDistortionTag = FName(TEXT("ExaggeratedByDrunkard"));
	GossipPersistSlot.VerbTag = EGA_Tags::Verb_NonLethalAttack;
	GossipPersistSlot.LocationTag = EGA_Tags::Location_Market;
	GossipPersistSlot.CreatedDay = 3;
	GossipPersistSlot.LastReinforcedDay = 3;
	TestTrue(TEXT("Persisted V2 gossip slot directly into SQLite"), Rig.MemSub->GetSessionStore().UpsertEpisodicMemorySlot(GossipPersistSlot));

	// --- Part C: ExportSnapshotToBlob + RestoreSessionFromBlob Round-Trip ---
	FEGA_SaveGameMemoryBlob SnapshotBlob;
	TestTrue(TEXT("ExportSnapshotToBlob succeeded"), Rig.MemSub->GetSessionStore().ExportSnapshotToBlob(SnapshotBlob));
	TestTrue(TEXT("Exported snapshot blob is valid and CRC-sealed"), SnapshotBlob.IsValidSnapshot());

	// Mutate live DB post-snapshot (repay debt & insert throwaway commitment) to verify rollback integrity
	TestTrue(TEXT("Post-snapshot RepayDebt mutates live DB"), Rig.MemSub->RepayDebt(TEXT("Debt_TavernTab_02"), 3));
	FEGA_CommitmentRow PostSnapshotCommit = OverdueCommitRow;
	PostSnapshotCommit.CommitmentId = TEXT("Commit_PostSnapshot_Temp");
	TestTrue(TEXT("Post-snapshot extra commitment inserted"), Rig.MemSub->UpsertCommitment(PostSnapshotCommit));
	TestEqual(TEXT("Live DB temporarily has 3 open commitments"), Rig.MemSub->GetAllOpenCommitments().Num(), 3);

	TestTrue(
		TEXT("RestoreSessionFromBlob succeeded"),
		Rig.MemSub->GetSessionStore().RestoreSessionFromBlob(SnapshotBlob, Rig.SessionDbPath));

	// Post-restore assertions: both tables + gossip hop fields preserved, post-snapshot mutations rolled back
	TestEqual(TEXT("Restored open commitments count is 2"), Rig.MemSub->GetAllOpenCommitments().Num(), 2);
	FEGA_CommitmentRow RestoredCraftRow;
	TestTrue(TEXT("Restored CraftCommitRow found by ID"), Rig.MemSub->GetSessionStore().GetCommitmentById(CraftCommitRow.CommitmentId, RestoredCraftRow));
	TestEqual(TEXT("Restored CraftCommitRow ItemId preserved"), RestoredCraftRow.ItemId, FName(TEXT("Item_SteelLongsword")));
	TestEqual(TEXT("Restored CraftCommitRow LocationTag preserved"), RestoredCraftRow.LocationTag, EGA_Tags::Location_Blacksmith.GetTag());

	FEGA_CommitmentRow TempRowLookup;
	TestFalse(TEXT("Post-snapshot temporary commitment rolled back"), Rig.MemSub->GetSessionStore().GetCommitmentById(TEXT("Commit_PostSnapshot_Temp"), TempRowLookup));

	FEGA_DebtLedgerRow RestoredDebt2;
	TestTrue(TEXT("Restored Debt_TavernTab_02 found by ID"), Rig.MemSub->GetSessionStore().GetDebtById(TEXT("Debt_TavernTab_02"), RestoredDebt2));
	TestEqual(TEXT("Restored Debt_TavernTab_02 rolled back to Open"), RestoredDebt2.Status, EEGA_DebtStatus::Open);
	TestEqual(TEXT("Restored creditor unpaid debt count is 2"), Rig.MemSub->GetDebtsForCreditor(TEXT("NPC_Innkeeper_M3"), true).Num(), 2);

	TArray<FEGA_EpisodicMemorySlot> RestoredInnkeeperSlots;
	TestTrue(TEXT("Loaded restored episodic slots for NPC_Innkeeper_M3"), Rig.MemSub->GetEpisodicMemories(TEXT("NPC_Innkeeper_M3"), RestoredInnkeeperSlots));
	const FEGA_EpisodicMemorySlot* RestoredGossipSlot = EGA_V2LivingWorldCoreTestUtils::FindSlotByEventId(RestoredInnkeeperSlots, TEXT("Evt_MarketRumor_Snapshot"));
	TestNotNull(TEXT("Restored gossip slot exists after snapshot round-trip"), RestoredGossipSlot);
	if (!RestoredGossipSlot) return false;
	TestEqual(TEXT("Restored HearsayHopCount == 2"), RestoredGossipSlot->HearsayHopCount, 2);
	TestEqual(TEXT("Restored RumorDistortionTag == ExaggeratedByDrunkard"), RestoredGossipSlot->RumorDistortionTag, FName(TEXT("ExaggeratedByDrunkard")));
	TestTrue(TEXT("Restored SourceCredibilityWeight == 0.48"), FMath::IsNearlyEqual(RestoredGossipSlot->SourceCredibilityWeight, 0.48f, 0.001f));

	// --- Part D: MarkCommitmentReadyToClaim + FulfillCommitment (+12 Respect) ---
	FEGA_NPCSubjectRelationRow BaselineCraftRel;
	BaselineCraftRel.NPCId = TEXT("Player_M3");
	BaselineCraftRel.SubjectKey = TEXT("NPC_Blacksmith_M3");
	BaselineCraftRel.RespectScore = 50.0f;
	TestTrue(TEXT("Seeded baseline relation (Player_M3 -> NPC_Blacksmith_M3)"), Rig.MemSub->UpsertSubjectRelation(BaselineCraftRel));

	FEGA_NPCSubjectRelationRow BaselineReverseRel;
	BaselineReverseRel.NPCId = TEXT("NPC_Blacksmith_M3");
	BaselineReverseRel.SubjectKey = TEXT("Player_M3");
	BaselineReverseRel.RespectScore = 50.0f;
	TestTrue(TEXT("Seeded baseline relation (NPC_Blacksmith_M3 -> Player_M3)"), Rig.MemSub->UpsertSubjectRelation(BaselineReverseRel));

	TestTrue(TEXT("MarkCommitmentReadyToClaim succeeded"), Rig.MemSub->MarkCommitmentReadyToClaim(CraftCommitRow.CommitmentId));
	FEGA_CommitmentRow ReadyRow;
	TestTrue(TEXT("Fetched ReadyToClaim commitment"), Rig.MemSub->GetSessionStore().GetCommitmentById(CraftCommitRow.CommitmentId, ReadyRow));
	TestEqual(TEXT("Commitment status transitioned to ReadyToClaim"), ReadyRow.Status, EEGA_CommitmentStatus::ReadyToClaim);

	TestTrue(TEXT("FulfillCommitment succeeded"), Rig.MemSub->FulfillCommitment(CraftCommitRow.CommitmentId, 5));
	FEGA_CommitmentRow FulfilledRow;
	TestTrue(TEXT("Fetched Fulfilled commitment"), Rig.MemSub->GetSessionStore().GetCommitmentById(CraftCommitRow.CommitmentId, FulfilledRow));
	TestEqual(TEXT("Commitment status transitioned to Fulfilled"), FulfilledRow.Status, EEGA_CommitmentStatus::Fulfilled);

	FEGA_NPCSubjectRelationRow PostFulfillRel;
	TestTrue(TEXT("Read relation after FulfillCommitment"), Rig.MemSub->GetSubjectRelation(TEXT("Player_M3"), TEXT("NPC_Blacksmith_M3"), PostFulfillRel));
	TestTrue(TEXT("FulfillCommitment boosted Respect by +12 (50 -> 62)"), FMath::IsNearlyEqual(PostFulfillRel.RespectScore, 62.0f, 0.001f));

	FEGA_NPCSubjectRelationRow PostFulfillReverseRel;
	TestTrue(TEXT("Read promisor relation after FulfillCommitment"), Rig.MemSub->GetSubjectRelation(TEXT("NPC_Blacksmith_M3"), TEXT("Player_M3"), PostFulfillReverseRel));
	TestTrue(TEXT("Promisor Respect boosted by +12 (50 -> 62)"), FMath::IsNearlyEqual(PostFulfillReverseRel.RespectScore, 62.0f, 0.001f));

	TArray<FEGA_EpisodicMemorySlot> BlacksmithSlots;
	TestTrue(TEXT("Loaded Blacksmith slots after fulfillment"), Rig.MemSub->GetEpisodicMemories(TEXT("NPC_Blacksmith_M3"), BlacksmithSlots));
	TestTrue(
		TEXT("FulfillCommitment wrote Verb_FulfillCommitment memory"),
		EGA_V2LivingWorldCoreTestUtils::HasSlotWithVerb(BlacksmithSlots, EGA_Tags::Verb_FulfillCommitment, TEXT("Player_M3")));

	// --- Part E: EvaluateOverdueCommitments (Broken, -25 Respect, breach memory) ---
	FEGA_NPCSubjectRelationRow MerchantRel;
	MerchantRel.NPCId = TEXT("Player_M3");
	MerchantRel.SubjectKey = TEXT("NPC_Merchant_M3");
	MerchantRel.RespectScore = 60.0f;
	TestTrue(TEXT("Seeded baseline relation (Player_M3 -> NPC_Merchant_M3)"), Rig.MemSub->UpsertSubjectRelation(MerchantRel));

	TArray<FEGA_CommitmentRow> NewlyBroken;
	const int32 BrokenCount = Rig.MemSub->EvaluateOverdueCommitments(/*CurrentDay=*/4, /*CurrentHour=*/13.0f, NewlyBroken);
	TestEqual(TEXT("EvaluateOverdueCommitments marked 1 commitment Broken"), BrokenCount, 1);
	TestEqual(TEXT("NewlyBroken output array has 1 entry"), NewlyBroken.Num(), 1);
	if (NewlyBroken.Num() == 1)
	{
		TestEqual(TEXT("Broken commitment ID matches merchant delivery"), NewlyBroken[0].CommitmentId, OverdueCommitRow.CommitmentId);
		TestEqual(TEXT("Broken commitment status is Broken"), NewlyBroken[0].Status, EEGA_CommitmentStatus::Broken);
	}

	FEGA_NPCSubjectRelationRow PostBreachRel;
	TestTrue(TEXT("Read relation after commitment breach"), Rig.MemSub->GetSubjectRelation(TEXT("Player_M3"), TEXT("NPC_Merchant_M3"), PostBreachRel));
	TestTrue(TEXT("Overdue commitment dropped Respect by -25 (60 -> 35)"), FMath::IsNearlyEqual(PostBreachRel.RespectScore, 35.0f, 0.001f));

	TArray<FEGA_EpisodicMemorySlot> PromiseeSlots;
	TestTrue(TEXT("Loaded Promisee episodic memories after breach"), Rig.MemSub->GetEpisodicMemories(TEXT("Player_M3"), PromiseeSlots));
	TestTrue(
		TEXT("EvaluateOverdueCommitments wrote Verb_BreachCommitment memory"),
		EGA_V2LivingWorldCoreTestUtils::HasSlotWithVerb(PromiseeSlots, EGA_Tags::Verb_BreachCommitment, TEXT("NPC_Merchant_M3")));

	// --- Part F: EvaluateOverdueDebts (Overdue + Verb_UnpaidDebt memory) ---
	TArray<FEGA_DebtLedgerRow> NewlyOverdueDebts;
	const int32 OverdueDebtCount = Rig.MemSub->EvaluateOverdueDebts(/*CurrentDay=*/5, NewlyOverdueDebts);
	TestEqual(TEXT("EvaluateOverdueDebts marked 1 debt Overdue on Day 5"), OverdueDebtCount, 1);
	TestEqual(TEXT("NewlyOverdueDebts array has 1 entry"), NewlyOverdueDebts.Num(), 1);
	if (NewlyOverdueDebts.Num() == 1)
	{
		TestEqual(TEXT("Overdue debt ID is Debt_TavernTab_01"), NewlyOverdueDebts[0].DebtId, FString(TEXT("Debt_TavernTab_01")));
		TestEqual(TEXT("Overdue debt status is Overdue"), NewlyOverdueDebts[0].Status, EEGA_DebtStatus::Overdue);
	}

	FEGA_DebtLedgerRow StillOpenDebt;
	TestTrue(TEXT("Fetched Debt_TavernTab_02"), Rig.MemSub->GetSessionStore().GetDebtById(TEXT("Debt_TavernTab_02"), StillOpenDebt));
	TestEqual(TEXT("Debt due Day 6 remains Open on Day 5"), StillOpenDebt.Status, EEGA_DebtStatus::Open);

	TArray<FEGA_EpisodicMemorySlot> InnkeeperSlotsAfterDebt;
	TestTrue(TEXT("Loaded Creditor episodic memories"), Rig.MemSub->GetEpisodicMemories(TEXT("NPC_Innkeeper_M3"), InnkeeperSlotsAfterDebt));
	TestTrue(
		TEXT("EvaluateOverdueDebts wrote Verb_UnpaidDebt memory on creditor"),
		EGA_V2LivingWorldCoreTestUtils::HasSlotWithVerb(InnkeeperSlotsAfterDebt, EGA_Tags::Verb_UnpaidDebt, TEXT("Player_M3")));

	return true;
}

// ================================================================================================
// 5. EGA.V2.M4.CombatLLMZeroTokenSuspension
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V2M4CombatLLMZeroTokenSuspensionTest,
	"EGA.V2.M4.CombatLLMZeroTokenSuspension",
	EGA_V2LivingWorldCoreTestUtils::TestFlags)

bool FEGA_V2M4CombatLLMZeroTokenSuspensionTest::RunTest(const FString& Parameters)
{
	EGA_V2LivingWorldCoreTestUtils::FEGA_ScopedV2CoreTestRig Rig;
	TestTrue(TEXT("V2 core test rig initialized"), Rig.Initialize(/*bCreateWorld=*/true, /*bOpenIsolatedMemoryDb=*/true));
	if (!Rig.TestWorld || !Rig.HarnessSub || !Rig.PoolSub) return false;

	UEGA_MockSSEStreamingBackend* MockBackend = NewObject<UEGA_MockSSEStreamingBackend>(GetTransientPackage());
	TestNotNull(TEXT("Mock SSE backend created"), MockBackend);
	if (!MockBackend) return false;

	MockBackend->DefaultActorOutput.FaceEmotion = EEGA_FaceEmotion::Neutral;
	MockBackend->DefaultActorOutput.Speech = TEXT("和平时期一切正常，有什么事直说吧。");
	Rig.PoolSub->SetCustomLLMBackend(MockBackend);

	UEGA_AgentComponent* FighterAgent = nullptr;
	AActor* FighterActor = Rig.SpawnAgentActor(TEXT("NPC_Fighter_M4"), FighterAgent, FVector::ZeroVector);
	UEGA_AgentComponent* PeerAgent = nullptr;
	AActor* PeerActor = Rig.SpawnAgentActor(TEXT("NPC_Peer_M4"), PeerAgent, FVector(200.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("Fighter actor spawned"), FighterActor);
	TestNotNull(TEXT("Fighter agent valid"), FighterAgent);
	TestNotNull(TEXT("Peer actor spawned"), PeerActor);
	TestNotNull(TEXT("Peer agent valid"), PeerAgent);
	if (!FighterActor || !FighterAgent || !PeerActor || !PeerAgent) return false;

	UEGA_CharacterCardDataAsset* FighterCard = EGA_V2LivingWorldCoreTestUtils::CreateTestCard(
		TEXT("NPC_Fighter_M4"),
		TEXT("守卫加雷斯"),
		TEXT("加雷斯是脾气刚烈的酒馆保镖，遇事能动手绝不多废话。"),
		EGA_Tags::AnimStyle_Archetype_TownGuard);
	UEGA_CharacterCardDataAsset* PeerCard = EGA_V2LivingWorldCoreTestUtils::CreateTestCard(
		TEXT("NPC_Peer_M4"),
		TEXT("酒馆伙计"),
		TEXT("酒馆伙计手脚麻利，喜欢和熟客聊八卦。"),
		EGA_Tags::AnimStyle_Archetype_Civilian);
	TestNotNull(TEXT("Fighter card created"), FighterCard);
	TestNotNull(TEXT("Peer card created"), PeerCard);
	if (!FighterCard || !PeerCard) return false;

	FighterAgent->CharacterCard = FighterCard;
	FighterAgent->CurrentLocationTag = EGA_Tags::Location_Tavern;
	PeerAgent->CharacterCard = PeerCard;
	PeerAgent->CurrentLocationTag = EGA_Tags::Location_Tavern;

	// Non-suspended baseline states: Peaceful, L1_VerbalWarning, L4_PostCombatSettlement/Surrendered
	FighterAgent->SetCombatStateAuthoritative(EEGA_CombatEscalationLevel::Peaceful, EEGA_CombatIncapacitationState::Active);
	TestFalse(TEXT("Peaceful/Active does not suspend LLM"), FighterAgent->IsCombatLLMInferenceSuspended());
	FighterAgent->SetCombatStateAuthoritative(EEGA_CombatEscalationLevel::L1_VerbalWarning, EEGA_CombatIncapacitationState::Active);
	TestFalse(TEXT("L1_VerbalWarning/Active does not suspend LLM"), FighterAgent->IsCombatLLMInferenceSuspended());
	FighterAgent->SetCombatStateAuthoritative(EEGA_CombatEscalationLevel::L4_PostCombatSettlement, EEGA_CombatIncapacitationState::Surrendered);
	TestFalse(TEXT("L4_PostCombatSettlement/Surrendered does not suspend LLM"), FighterAgent->IsCombatLLMInferenceSuspended());

	struct FCombatSuspendCase
	{
		const TCHAR* Label;
		EEGA_CombatEscalationLevel Level;
		EEGA_CombatIncapacitationState Incap;
		FGameplayTag ExpectedStateTag;
	};

	const FCombatSuspendCase Cases[] =
	{
		{ TEXT("L2_UnarmedBrawl"), EEGA_CombatEscalationLevel::L2_UnarmedBrawl, EEGA_CombatIncapacitationState::Active, EGA_Tags::State_InCombat },
		{ TEXT("L3_LethalArmed"), EEGA_CombatEscalationLevel::L3_LethalArmed, EEGA_CombatIncapacitationState::Active, EGA_Tags::State_InCombat },
		{ TEXT("KnockedOut"), EEGA_CombatEscalationLevel::Peaceful, EEGA_CombatIncapacitationState::KnockedOut, EGA_Tags::State_KnockedOut },
		{ TEXT("PermanentlyDead"), EEGA_CombatEscalationLevel::Peaceful, EEGA_CombatIncapacitationState::PermanentlyDead, EGA_Tags::State_PermanentlyDead }
	};

	double MockWorldSec = 100.0;
	for (const FCombatSuspendCase& Case : Cases)
	{
		MockWorldSec += 10.0;
		Rig.HarnessSub->SetMockWorldTimeSeconds(MockWorldSec);

		FighterAgent->SetCombatStateAuthoritative(Case.Level, Case.Incap);

		TestTrue(
			FString::Printf(TEXT("[%s] IsCombatLLMInferenceSuspended == true"), Case.Label),
			FighterAgent->IsCombatLLMInferenceSuspended());
		TestTrue(
			FString::Printf(TEXT("[%s] ActiveStateTags includes expected state tag"), Case.Label),
			FighterAgent->ActiveStateTags.HasTag(Case.ExpectedStateTag));
		TestTrue(
			FString::Printf(TEXT("[%s] Harness IsNPCCombatLLMSuspended == true"), Case.Label),
			Rig.HarnessSub->IsNPCCombatLLMSuspended(TEXT("NPC_Fighter_M4"), FighterActor, FighterAgent));

		// 1) Dialogue dispatch -> SuspendedInCombat, 0 LLM requests
		FEGA_DialogueTurnRequest DialogueReq;
		DialogueReq.NPCId = TEXT("NPC_Fighter_M4");
		DialogueReq.SubjectKey = TEXT("Player_M4");
		DialogueReq.CharacterCard = FighterCard;
		DialogueReq.CurrentLocationTag = EGA_Tags::Location_Tavern;
		DialogueReq.RawPlayerInput = FString::Printf(TEXT("嘿，听我解释一下！（%s）"), Case.Label);
		DialogueReq.ExplicitWorldTimeSeconds = MockWorldSec;

		FEGA_HarnessTurnResult TurnRes;
		const EEGA_HarnessTurnStatus TurnStatus = Rig.HarnessSub->SubmitPlayerDialogueTurn(DialogueReq, &TurnRes);
		TestEqual(
			FString::Printf(TEXT("[%s] SubmitPlayerDialogueTurn returns SuspendedInCombat"), Case.Label),
			TurnStatus,
			EEGA_HarnessTurnStatus::SuspendedInCombat);
		TestEqual(
			FString::Printf(TEXT("[%s] TurnRes.Status is SuspendedInCombat"), Case.Label),
			TurnRes.Status,
			EEGA_HarnessTurnStatus::SuspendedInCombat);
		TestFalse(
			FString::Printf(TEXT("[%s] No TurnId allocated when suspended"), Case.Label),
			TurnRes.TurnId.IsValid());
		TestFalse(
			FString::Printf(TEXT("[%s] SanitizeResult.bAllowLLMCall == false"), Case.Label),
			TurnRes.SanitizeResult.bAllowLLMCall);

		// 2) Autonomous reflection dispatch -> invalid FGuid, 0 LLM requests
		const FGuid ReflectionReqId = Rig.HarnessSub->TriggerAutonomousReflectionForNPC(FighterAgent, TEXT("CombatZeroTokenAudit"));
		TestFalse(
			FString::Printf(TEXT("[%s] TriggerAutonomousReflectionForNPC returns invalid FGuid"), Case.Label),
			ReflectionReqId.IsValid());

		// 3) Peer-chat dispatch (as initiator AND as listener) -> invalid FGuid, 0 LLM requests
		const FGuid PeerInitSessionId = Rig.HarnessSub->StartMultiTurnNPCDialogue(FighterActor, PeerActor, TEXT("聊聊酒馆近况"), TEXT("chat"), 2);
		TestFalse(
			FString::Printf(TEXT("[%s] StartMultiTurnNPCDialogue blocked when initiator suspended"), Case.Label),
			PeerInitSessionId.IsValid());

		const FGuid PeerListenSessionId = Rig.HarnessSub->StartMultiTurnNPCDialogue(PeerActor, FighterActor, TEXT("聊聊酒馆近况"), TEXT("chat"), 2);
		TestFalse(
			FString::Printf(TEXT("[%s] StartMultiTurnNPCDialogue blocked when listener suspended"), Case.Label),
			PeerListenSessionId.IsValid());

		// Strict zero-token assertion across all 3 dispatch paths
		TestEqual(
			FString::Printf(TEXT("[%s] Mock LLM backend received 0 inference requests"), Case.Label),
			MockBackend->RecordedRequests.Num(),
			0);
	}

	// Positive control: restoring Peaceful/Active re-enables LLM dispatch and routes 1 request to MockBackend
	FighterAgent->SetCombatStateAuthoritative(EEGA_CombatEscalationLevel::Peaceful, EEGA_CombatIncapacitationState::Active);
	TestFalse(TEXT("Restored Peaceful/Active clears combat suspension"), FighterAgent->IsCombatLLMInferenceSuspended());

	FEGA_DialogueTurnRequest PeacefulReq;
	PeacefulReq.NPCId = TEXT("NPC_Fighter_M4");
	PeacefulReq.SubjectKey = TEXT("Player_M4");
	PeacefulReq.CharacterCard = FighterCard;
	PeacefulReq.CurrentLocationTag = EGA_Tags::Location_Tavern;
	PeacefulReq.RawPlayerInput = TEXT("终于冷静下来了，咱们好好谈谈。");
	PeacefulReq.ExplicitWorldTimeSeconds = MockWorldSec + 20.0;

	FEGA_HarnessTurnResult PeacefulRes;
	const EEGA_HarnessTurnStatus PeacefulStatus = Rig.HarnessSub->SubmitPlayerDialogueTurn(PeacefulReq, &PeacefulRes);
	TestEqual(TEXT("Peaceful control turn accepted"), PeacefulStatus, EEGA_HarnessTurnStatus::Accepted);
	TestEqual(TEXT("Mock LLM backend received exactly 1 request only after combat suspension cleared"), MockBackend->RecordedRequests.Num(), 1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
