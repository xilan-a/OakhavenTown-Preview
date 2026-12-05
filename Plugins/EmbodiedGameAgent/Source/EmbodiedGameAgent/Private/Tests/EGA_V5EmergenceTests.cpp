// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/SceneComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "NativeGameplayTags.h"
#include "Ports/EGA_CorePorts.h"
#include "SaveGame/EGA_MemorySaveGame.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_ContextualEvidenceRetriever.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Subsystems/EGA_ToolsetRegistrySubsystem.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_EpistemicContractTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"
#include "Types/EGA_ToolsetTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace EGA_V5EmergenceTestUtils
{
	static constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	static FEGA_FeatureConfig MakeDeterministicV5Config()
	{
		FEGA_FeatureConfig Config;
		Config.CoreAndTier.bEnableEmergentAgentEngine = true;
		Config.CoreAndTier.ActiveTier = EEGA_HardwareTier::Tier3_CloudEndpoint;
		Config.MemoryAndGossip.bEnableSQLiteWorkingMemory = true;
		Config.MemoryAndGossip.bEnableZeroComputeGossip = true;
		Config.bEnableAutonomousReflectionLoop = true;
		Config.bEnableMultiTurnNPCDialogue = true;
		Config.bEnableMultiStepReActEngine = true;
		Config.MaxInteractiveReActSteps = 5;
		Config.MaxAutonomousReActSteps = 3;
		Config.MaxConcurrentAutonomousDeliberations = 2;
		Config.AutonomousDeliberationCooldownSeconds = 30.0f;
		return Config;
	}

	struct FEGA_ScopedV5SettingsGuard final
	{
		bool bHadPrevOverride = false;
		FEGA_FeatureConfig PrevOverride;

		explicit FEGA_ScopedV5SettingsGuard(const FEGA_FeatureConfig& NewConfig)
		{
			bHadPrevOverride = UEGA_DeveloperSettings::HasRuntimeConfigOverride();
			if (bHadPrevOverride) PrevOverride = UEGA_DeveloperSettings::GetActiveConfig();
			UEGA_DeveloperSettings::SetRuntimeConfigOverride(NewConfig);
		}

		~FEGA_ScopedV5SettingsGuard()
		{
			if (bHadPrevOverride)
			{
				UEGA_DeveloperSettings::SetRuntimeConfigOverride(PrevOverride);
			}
			else
			{
				UEGA_DeveloperSettings::ClearRuntimeConfigOverride();
			}
		}

		FEGA_ScopedV5SettingsGuard(const FEGA_ScopedV5SettingsGuard&) = delete;
		FEGA_ScopedV5SettingsGuard& operator=(const FEGA_ScopedV5SettingsGuard&) = delete;
	};

	/**
	 * Standalone Module-A EGA v5 RAII test rig (strictly zero cross-plugin includes).
	 */
	struct FEGA_ScopedV5TestRig final
	{
		FEGA_ScopedV5SettingsGuard SettingsGuard;
		TStrongObjectPtr<UGameInstance> TestGI;
		UWorld* TestWorld = nullptr;
		UEGA_MemorySubsystem* MemSub = nullptr;
		UEGA_InferencePoolSubsystem* PoolSub = nullptr;
		UEGA_HarnessWorldSubsystem* HarnessSub = nullptr;
		UEGA_ToolsetRegistrySubsystem* ToolsetReg = nullptr;
		UEGA_MCPBridgeSubsystem* MCPBridge = nullptr;
		FString TempTestDir;
		FString SessionDbPath;
		FString TelemetryJsonlPath;
		bool bRegisteredWorldContext = false;

		FEGA_ScopedV5TestRig()
			: SettingsGuard(MakeDeterministicV5Config())
		{
		}

		FEGA_ScopedV5TestRig(const FEGA_ScopedV5TestRig&) = delete;
		FEGA_ScopedV5TestRig& operator=(const FEGA_ScopedV5TestRig&) = delete;

		bool Initialize()
		{
			if (!GEngine) return false;

			const FString GuidToken = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			TempTestDir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / (TEXT("EGA/Tests_V5_") + GuidToken));
			SessionDbPath = TempTestDir / TEXT("DB/Session_Working_Memory.db");
			TelemetryJsonlPath = TempTestDir / TEXT("Telemetry/V5_Trajectory.jsonl");

			UGameInstance* CreatedGI = NewObject<UGameInstance>(GEngine);
			if (!CreatedGI) return false;

			TestGI.Reset(CreatedGI);
			TestGI->Init();

			MemSub = UEGA_MemorySubsystem::Get(TestGI.Get());
			PoolSub = UEGA_InferencePoolSubsystem::Get(TestGI.Get());
			if (!MemSub || !PoolSub) return false;

			IFileManager::Get().MakeDirectory(*(TempTestDir / TEXT("DB")), true);
			if (!MemSub->StartIsolatedSession(SessionDbPath)) return false;

			const FName UniqueWorldName(*FString::Printf(TEXT("EGA_V5World_%s"), *GuidToken));
			TestWorld = UWorld::CreateWorld(EWorldType::Game, false, UniqueWorldName, GetTransientPackage());
			if (!TestWorld) return false;

			TestWorld->SetGameInstance(TestGI.Get());
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.OwningGameInstance = TestGI.Get();
			WorldContext.SetCurrentWorld(TestWorld);
			bRegisteredWorldContext = true;
			TestWorld->InitializeActorsForPlay(FURL());
			TestWorld->BeginPlay();

			HarnessSub = UEGA_HarnessWorldSubsystem::Get(TestWorld);
			ToolsetReg = UEGA_ToolsetRegistrySubsystem::Get(TestWorld);
			MCPBridge = UEGA_MCPBridgeSubsystem::Get(TestWorld);
			if (!HarnessSub || !ToolsetReg || !MCPBridge) return false;

			HarnessSub->SetActiveTelemetryFilePath(TelemetryJsonlPath);
			HarnessSub->SetTelemetrySessionId(FString::Printf(TEXT("V5_%s"), *GuidToken));
			return true;
		}

		static bool AttachSceneRootAtLocation(AActor* Actor, const FVector& Location)
		{
			if (!IsValid(Actor)) return false;
			USceneComponent* Root = NewObject<USceneComponent>(Actor);
			if (!IsValid(Root)) return false;
			Actor->SetRootComponent(Root);
			Actor->AddInstanceComponent(Root);
			Root->RegisterComponent();
			Root->SetWorldLocation(Location);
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
			if (!AttachSceneRootAtLocation(Actor, Location)) return nullptr;

			UEGA_AgentComponent* AgentComp = NewObject<UEGA_AgentComponent>(Actor);
			if (!AgentComp) return nullptr;

			AgentComp->NPCId = InNPCId;
			Actor->AddInstanceComponent(AgentComp);
			AgentComp->RegisterComponent();
			OutAgentComp = AgentComp;
			return Actor;
		}

		AActor* SpawnSmartObjectActor(
			FName InObjectId,
			const FText& InDisplayName,
			UEGA_SmartObjectAffordanceComponent*& OutAffComp,
			const FVector& Location = FVector::ZeroVector,
			EEGA_OwnershipNorm Ownership = EEGA_OwnershipNorm::PublicFree,
			FName OwnerId = NAME_None) const
		{
			OutAffComp = nullptr;
			if (!TestWorld) return nullptr;

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Actor = TestWorld->SpawnActor<AActor>(AActor::StaticClass(), Location, FRotator::ZeroRotator, SpawnParams);
			if (!Actor) return nullptr;
			if (!AttachSceneRootAtLocation(Actor, Location)) return nullptr;

			UEGA_SmartObjectAffordanceComponent* Aff = NewObject<UEGA_SmartObjectAffordanceComponent>(Actor);
			if (!Aff) return nullptr;

			Aff->ObjectId = InObjectId;
			Aff->DisplayName = InDisplayName;
			Aff->InteractableTag = EGA_Tags::Interactable_Workbench;
			Aff->OwnershipNorm = Ownership;
			Aff->OwnerEntityId = OwnerId;
			Aff->SupportedActions = { TEXT("use") };
			Aff->bRequireSmartObjectSlotClaim = false;
			Aff->bAutoRegisterSmartObjectOnBeginPlay = false;

			Actor->AddInstanceComponent(Aff);
			Aff->RegisterComponent();
			OutAffComp = Aff;
			return Actor;
		}

		~FEGA_ScopedV5TestRig()
		{
			if (HarnessSub)
			{
				HarnessSub->OnWorldActionReceiptEmittedNative.Clear();
				HarnessSub->OnCommitmentProposalUpdatedNative.Clear();
				HarnessSub->ClearEpistemicContractRuntimeState();
				HarnessSub->ClearQuestGuardPort();
				HarnessSub->ClearTimeWeatherPort();
				HarnessSub->ClearSubsystemOverrides();
				HarnessSub->ClearAllNPCContextState();
				HarnessSub = nullptr;
			}
			if (MCPBridge)
			{
				MCPBridge->ClearSocialGraphPort();
				MCPBridge = nullptr;
			}
			ToolsetReg = nullptr;
			if (PoolSub)
			{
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
				MemSub->ClearAllPerceivedWorldFacts();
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

	static UEGA_CharacterCardDataAsset* CreateV5TestCard(FName InNpcId, const FString& InDisplayName)
	{
		UEGA_CharacterCardDataAsset* Card = NewObject<UEGA_CharacterCardDataAsset>(GetTransientPackage());
		if (!Card) return nullptr;
		Card->NpcId = InNpcId;
		Card->DisplayName = FText::FromString(InDisplayName);
		Card->CorePersona = TEXT("Observant villager pursuing self-motivated goals.");
		return Card;
	}
}

// =================================================================================================
// TEST 1: Epistemic Fog-of-War, Three-Tier Ledger & Anti-Omniscience
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V5_EpistemicFogAndAntiOmniscienceTest,
	"EmbodiedGameAgent.V5.EpistemicFog.ThreeTierLedgerAndAntiOmniscience",
	EGA_V5EmergenceTestUtils::TestFlags)

bool FEGA_V5_EpistemicFogAndAntiOmniscienceTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace EGA_V5EmergenceTestUtils;

	FEGA_ScopedV5TestRig Rig;
	TestTrue(TEXT("V5 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.ToolsetReg || !Rig.MemSub) return false;

	UEGA_AgentComponent* ObserverAgent = nullptr;
	UEGA_AgentComponent* WandererAgent = nullptr;
	AActor* ObserverActor = Rig.SpawnAgentActor(TEXT("NPC_V5_Observer"), ObserverAgent, FVector(0.0f, 0.0f, 0.0f));
	AActor* WandererActor = Rig.SpawnAgentActor(TEXT("NPC_V5_Wanderer"), WandererAgent, FVector(2600.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("Spawned ObserverActor"), ObserverActor);
	TestNotNull(TEXT("Spawned WandererActor"), WandererActor);
	if (!ObserverAgent || !WandererAgent) return false;

	WandererAgent->SetCombatStateAuthoritative(EEGA_CombatEscalationLevel::L2_UnarmedBrawl, EEGA_CombatIncapacitationState::KnockedOut);

	UEGA_SmartObjectAffordanceComponent* FlourAff = nullptr;
	AActor* FlourActor = Rig.SpawnSmartObjectActor(
		TEXT("SO_V5_FlourSack"),
		FText::FromString(TEXT("Mill Flour Sack")),
		FlourAff,
		FVector(2400.0f, 0.0f, 0.0f),
		EEGA_OwnershipNorm::MerchantStock,
		TEXT("NPC_V5_Miller"));
	TestNotNull(TEXT("Spawned SO_V5_FlourSack"), FlourActor);
	if (!FlourAff) return false;
	FlourAff->SetTrackedStockAuthoritative(7, 10);

	FEGA_ToolCallContext ObsCtx;
	ObsCtx.World = Rig.TestWorld;
	ObsCtx.CallerNPCId = TEXT("NPC_V5_Observer");
	ObsCtx.CallerActor = ObserverActor;
	ObsCtx.BrainMode = EEGA_BrainMode::Autonomous;

	// 1A. Out-of-sight (>1500cm) world_search_affordances hides live stock/occupied/witnesses and emits unknown_until_visited_or_asked
	const FEGA_ToolExecutionOutcome OutOfSightSearch = Rig.ToolsetReg->ExecuteToolCall(
		ObsCtx,
		TEXT("world_search_affordances"),
		TEXT("{\"keyword\":\"Flour\",\"max_distance_cm\":6000}"));
	TestTrue(TEXT("Out-of-sight world_search_affordances succeeded"), OutOfSightSearch.bSuccess);
	TestTrue(TEXT("Out-of-sight search marks within_sensory_sight=false"),
		OutOfSightSearch.ResultJson.Contains(TEXT("\"within_sensory_sight\":false")));
	TestTrue(TEXT("Out-of-sight search masks tracked_stock=-1"),
		OutOfSightSearch.ResultJson.Contains(TEXT("\"tracked_stock\":-1")));
	TestTrue(TEXT("Out-of-sight search masks nearby_awake_witnesses=-1"),
		OutOfSightSearch.ResultJson.Contains(TEXT("\"nearby_awake_witnesses\":-1")));
	TestTrue(TEXT("Out-of-sight search masks occupied=false"),
		OutOfSightSearch.ResultJson.Contains(TEXT("\"occupied\":false")));
	TestTrue(TEXT("Out-of-sight search returns unknown_until_visited_or_asked"),
		OutOfSightSearch.ResultJson.Contains(TEXT("unknown_until_visited_or_asked")));
	TestFalse(TEXT("Out-of-sight search does NOT leak live stock=7"),
		OutOfSightSearch.ResultJson.Contains(TEXT("\"tracked_stock\":7")));

	// 1B. In-sight (<=1500cm) returns real stock=7 and writes Confidence01 == 1.0 direct sighting into subjective ledger
	ObserverActor->SetActorLocation(FVector(2200.0f, 0.0f, 0.0f));
	const FEGA_ToolExecutionOutcome InSightSearch = Rig.ToolsetReg->ExecuteToolCall(
		ObsCtx,
		TEXT("world_search_affordances"),
		TEXT("{\"keyword\":\"Flour\",\"max_distance_cm\":6000}"));
	TestTrue(TEXT("In-sight world_search_affordances succeeded"), InSightSearch.bSuccess);
	TestTrue(TEXT("In-sight search marks within_sensory_sight=true"),
		InSightSearch.ResultJson.Contains(TEXT("\"within_sensory_sight\":true")));
	TestTrue(TEXT("In-sight search returns real tracked_stock=7"),
		InSightSearch.ResultJson.Contains(TEXT("\"tracked_stock\":7")));

	FEGA_PerceivedWorldFact DirectSightFact;
	TestTrue(TEXT("In-sight search wrote direct sighting to UEGA_MemorySubsystem"),
		Rig.MemSub->FindPerceivedWorldFact(TEXT("NPC_V5_Observer"), TEXT("SO_V5_FlourSack"), TEXT("affordance_state"), DirectSightFact));
	TestTrue(TEXT("Direct sighting Confidence01 == 1.0"), FMath::IsNearlyEqual(DirectSightFact.Confidence01, 1.0f, 0.001f));
	TestTrue(TEXT("Direct sighting ObservedValue records stock=7"), DirectSightFact.ObservedValue.Contains(TEXT("stock=7")));

	// 1C. IngestDialogueRumorFact scales confidence by trust [0.15..0.90] and NEVER overwrites fresher 1.0 direct sighting
	const double NowSimHours = Rig.HarnessSub->GetCurrentAuthoritativeSimTimeHours();
	TestTrue(TEXT("Ingest low-trust rumor on unseen subject"),
		Rig.MemSub->IngestDialogueRumorFact(TEXT("NPC_V5_Observer"), TEXT("NPC_Shady"), TEXT("SO_V5_UnseenA"), TEXT("affordance_state"), TEXT("stock=2"), NowSimHours, 0.0f));
	FEGA_PerceivedWorldFact LowTrustFact;
	TestTrue(TEXT("Found low-trust rumor fact"),
		Rig.MemSub->FindPerceivedWorldFact(TEXT("NPC_V5_Observer"), TEXT("SO_V5_UnseenA"), TEXT("affordance_state"), LowTrustFact));
	TestTrue(TEXT("Low-trust rumor confidence clamped near 0.15 (<= 0.25)"),
		LowTrustFact.Confidence01 >= 0.149f && LowTrustFact.Confidence01 <= 0.25f);

	TestTrue(TEXT("Ingest high-trust rumor on unseen subject"),
		Rig.MemSub->IngestDialogueRumorFact(TEXT("NPC_V5_Observer"), TEXT("NPC_Trusted"), TEXT("SO_V5_UnseenB"), TEXT("affordance_state"), TEXT("stock=4"), NowSimHours, 1.0f));
	FEGA_PerceivedWorldFact HighTrustFact;
	TestTrue(TEXT("Found high-trust rumor fact"),
		Rig.MemSub->FindPerceivedWorldFact(TEXT("NPC_V5_Observer"), TEXT("SO_V5_UnseenB"), TEXT("affordance_state"), HighTrustFact));
	TestTrue(TEXT("High-trust rumor confidence clamped to <= 0.90 (>= 0.85)"),
		HighTrustFact.Confidence01 >= 0.85f && HighTrustFact.Confidence01 <= 0.901f);

	const bool bOverwroteDirect = Rig.MemSub->IngestDialogueRumorFact(
		TEXT("NPC_V5_Observer"),
		TEXT("NPC_Trusted"),
		TEXT("SO_V5_FlourSack"),
		TEXT("affordance_state"),
		TEXT("stock=0"),
		NowSimHours,
		1.0f);
	TestFalse(TEXT("Dialogue rumor rejected when fresher 1.0 direct sighting exists"), bOverwroteDirect);
	FEGA_PerceivedWorldFact ProtectedFact;
	TestTrue(TEXT("Direct sighting preserved intact after rumor attempt"),
		Rig.MemSub->FindPerceivedWorldFact(TEXT("NPC_V5_Observer"), TEXT("SO_V5_FlourSack"), TEXT("affordance_state"), ProtectedFact)
		&& FMath::IsNearlyEqual(ProtectedFact.Confidence01, 1.0f, 0.001f)
		&& ProtectedFact.ObservedValue.Contains(TEXT("stock=7")));

	// 1D. Out-of-sight world_locate_entity hides live moving NPC coords & incapacitation_state
	ObserverActor->SetActorLocation(FVector(0.0f, 0.0f, 0.0f));
	const FEGA_ToolExecutionOutcome LocateDistantOut = Rig.ToolsetReg->ExecuteToolCall(
		ObsCtx,
		TEXT("world_locate_entity"),
		TEXT("{\"entity_query\":\"NPC_V5_Wanderer\",\"max_distance_cm\":6000}"));
	TestTrue(TEXT("Out-of-sight world_locate_entity succeeded"), LocateDistantOut.bSuccess);
	TestTrue(TEXT("Out-of-sight locate reports within_sensory_sight=false"),
		LocateDistantOut.ResultJson.Contains(TEXT("\"within_sensory_sight\":false")));
	TestTrue(TEXT("Out-of-sight locate reports unknown_until_visited_or_asked"),
		LocateDistantOut.ResultJson.Contains(TEXT("unknown_until_visited_or_asked")));
	TestFalse(TEXT("Out-of-sight locate hides live incapacitation_state"),
		LocateDistantOut.ResultJson.Contains(TEXT("incapacitation_state")) || LocateDistantOut.ResultJson.Contains(TEXT("KnockedOut")));
	TestFalse(TEXT("Out-of-sight locate hides live distance_cm"),
		LocateDistantOut.ResultJson.Contains(TEXT("\"distance_cm\"")));

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 2: WorldActionReceipt Predicates, Anti-Replay & Bilateral Proposal Station-Scoped Auth
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V5_ReceiptContractsAndProposalsTest,
	"EmbodiedGameAgent.V5.ReceiptContracts.PredicateGuardAntiReplayAndBilateralProposal",
	EGA_V5EmergenceTestUtils::TestFlags)

bool FEGA_V5_ReceiptContractsAndProposalsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace EGA_V5EmergenceTestUtils;

	FEGA_ScopedV5TestRig Rig;
	TestTrue(TEXT("V5 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.ToolsetReg) return false;

	UEGA_AgentComponent* WorkerAgent = nullptr;
	UEGA_AgentComponent* OwnerAgent = nullptr;
	AActor* WorkerActor = Rig.SpawnAgentActor(TEXT("NPC_V5_Worker"), WorkerAgent, FVector(0.0f, 0.0f, 0.0f));
	AActor* OwnerActor = Rig.SpawnAgentActor(TEXT("NPC_V5_Owner"), OwnerAgent, FVector(200.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("Spawned WorkerActor"), WorkerActor);
	TestNotNull(TEXT("Spawned OwnerActor"), OwnerActor);
	if (!WorkerAgent || !OwnerAgent) return false;

	// 2A. task_complete_or_abandon(Completed) rejects unsatisfied CompletionPredicate with UnverifiedObjectivePredicate
	FEGA_AgentTask DeliverTask;
	DeliverTask.TaskId = TEXT("Task_V5_DeliverBread");
	DeliverTask.Title = TEXT("Deliver 2 bread loaves to Player_001");
	DeliverTask.Origin = EEGA_AgentTaskOrigin::PlayerCommission;
	DeliverTask.PrincipalEntityId = TEXT("Player_001");
	DeliverTask.Status = EEGA_AgentTaskStatus::InProgress;
	DeliverTask.CompletionPredicate.Kind = EEGA_CompletionPredicateKind::DeliverItem;
	DeliverTask.CompletionPredicate.TargetEntityId = TEXT("Player_001");
	DeliverTask.CompletionPredicate.SubjectItemOrTag = TEXT("Bread");
	DeliverTask.CompletionPredicate.RequiredQuantity = 2;
	DeliverTask.CompletionPredicate.FulfilledQuantity = 0;

	FEGA_TaskSubStep StepA;
	StepA.StepId = TEXT("step_move");
	StepA.StepKind = EEGA_ActionStepKind::MoveTo;
	StepA.TargetId = TEXT("SO_V5_Stove");
	StepA.Status = EEGA_TaskSubStepStatus::Done;
	DeliverTask.SubSteps.Add(StepA);
	FEGA_TaskSubStep StepB;
	StepB.StepId = TEXT("step_deliver");
	StepB.StepKind = EEGA_ActionStepKind::ReportToEntity;
	StepB.TargetId = TEXT("Player_001");
	StepB.Status = EEGA_TaskSubStepStatus::Active;
	DeliverTask.SubSteps.Add(StepB);

	TestTrue(TEXT("Created Task_V5_DeliverBread with DeliverItem predicate"), WorkerAgent->CreateOrUpdateAgentTask(DeliverTask));

	FEGA_ToolCallContext WorkerCtx;
	WorkerCtx.World = Rig.TestWorld;
	WorkerCtx.CallerNPCId = TEXT("NPC_V5_Worker");
	WorkerCtx.CallerActor = WorkerActor;
	WorkerCtx.InterlocutorEntityId = TEXT("Player_001");
	WorkerCtx.BrainMode = EEGA_BrainMode::Interactive;

	const FEGA_ToolExecutionOutcome FakeCompleteOut = Rig.ToolsetReg->ExecuteToolCall(
		WorkerCtx,
		TEXT("task_complete_or_abandon"),
		TEXT("{\"task_id\":\"Task_V5_DeliverBread\",\"status\":\"Completed\",\"resolution_note\":\"Verbally claimed done\"}"));
	TestFalse(TEXT("Unsatisfied predicate blocks forged Completed status"), FakeCompleteOut.bSuccess);
	TestEqual(TEXT("ErrorCode == UnverifiedObjectivePredicate"), FakeCompleteOut.ErrorCode, FString(TEXT("UnverifiedObjectivePredicate")));
	TestTrue(TEXT("Task remains open after forged completion rejection"), WorkerAgent->HasOpenAgentTasks());

	// 2B. Wrong-direction receipt ignored; exact-direction increments FulfilledQuantity; duplicate ReceiptId ignored; full quantity auto-completes + distills routine
	FEGA_WorldActionReceipt WrongDirReceipt;
	WrongDirReceipt.ReceiptId = FGuid::NewGuid();
	WrongDirReceipt.Kind = EEGA_WorldReceiptKind::DeliverItem;
	WrongDirReceipt.ActorEntityId = TEXT("Player_001");
	WrongDirReceipt.CounterpartyEntityId = TEXT("NPC_V5_Worker");
	WrongDirReceipt.ObjectOrItemId = TEXT("Bread");
	WrongDirReceipt.Quantity = 2;
	Rig.HarnessSub->EmitWorldActionReceipt(WrongDirReceipt);

	FEGA_AgentTask Snap;
	TestTrue(TEXT("Wrong-direction receipt leaves FulfilledQuantity == 0"),
		WorkerAgent->GetHighestPriorityOpenTask(Snap) && Snap.CompletionPredicate.FulfilledQuantity == 0);

	FEGA_WorldActionReceipt ValidReceipt1;
	ValidReceipt1.ReceiptId = FGuid::NewGuid();
	ValidReceipt1.Kind = EEGA_WorldReceiptKind::DeliverItem;
	ValidReceipt1.ActorEntityId = TEXT("NPC_V5_Worker");
	ValidReceipt1.CounterpartyEntityId = TEXT("Player_001");
	ValidReceipt1.ObjectOrItemId = TEXT("Bread");
	ValidReceipt1.Quantity = 1;
	Rig.HarnessSub->EmitWorldActionReceipt(ValidReceipt1);

	TestTrue(TEXT("First exact-direction receipt advances FulfilledQuantity to 1 and records ReceiptId"),
		WorkerAgent->GetHighestPriorityOpenTask(Snap)
		&& Snap.CompletionPredicate.FulfilledQuantity == 1
		&& Snap.ConsumedReceiptIds.Contains(ValidReceipt1.ReceiptId));

	// Duplicate replay of ValidReceipt1 MUST be idempotently ignored
	Rig.HarnessSub->EmitWorldActionReceipt(ValidReceipt1);
	TestTrue(TEXT("Duplicate ReceiptId replay ignored (FulfilledQuantity still 1)"),
		WorkerAgent->GetHighestPriorityOpenTask(Snap)
		&& Snap.CompletionPredicate.FulfilledQuantity == 1
		&& Snap.ConsumedReceiptIds.Num() == 1);

	// Second distinct receipt satisfies RequiredQuantity=2 -> auto-completes task & distills FEGA_LearnedRoutine
	FEGA_WorldActionReceipt ValidReceipt2 = ValidReceipt1;
	ValidReceipt2.ReceiptId = FGuid::NewGuid();
	Rig.HarnessSub->EmitWorldActionReceipt(ValidReceipt2);
	TestFalse(TEXT("Reaching RequiredQuantity auto-completed Task_V5_DeliverBread"), WorkerAgent->HasOpenAgentTasks());
	TestTrue(TEXT("Auto-completed multi-step task distilled >= 1 FEGA_LearnedRoutine"),
		WorkerAgent->GetLearnedRoutines().Num() >= 1);

	// 2C. Bilateral Proposal: self-accept rejected; target accept grants station-scoped auth (and NO blanket BilateralTrade wildcard!)
	FEGA_BilateralProposal FacilityProp;
	FacilityProp.Kind = EEGA_ProposalKind::FacilityAccess;
	FacilityProp.ProposerEntityId = TEXT("NPC_V5_Worker");
	FacilityProp.TargetEntityId = TEXT("NPC_V5_Owner");
	FacilityProp.TargetStationOrObjectId = TEXT("SO_V5_Stove");
	FacilityProp.OfferGold = 6;
	FacilityProp.AuthorizationDurationSimHours = 4.0f;
	FacilityProp.TermsSummary = TEXT("Rent stove for 4h");

	FString PropErr;
	TestTrue(TEXT("Submitted FacilityAccess bilateral proposal"), Rig.HarnessSub->SubmitCommitmentProposal(FacilityProp, PropErr));
	TestTrue(TEXT("Submitted proposal has valid ProposalId"), FacilityProp.ProposalId.IsValid());

	FGuid SelfAuthId;
	FString SelfErr;
	TestFalse(TEXT("Self-acceptance by proposer rejected"),
		Rig.HarnessSub->RespondToCommitmentProposal(FacilityProp.ProposalId, TEXT("NPC_V5_Worker"), EEGA_ProposalStatus::Accepted, TEXT(""), SelfAuthId, SelfErr));
	TestFalse(TEXT("Self-acceptance granted no auth"), SelfAuthId.IsValid());

	FGuid GrantedAuthId;
	FString AcceptErr;
	TestTrue(TEXT("Target owner accepted FacilityAccess proposal"),
		Rig.HarnessSub->RespondToCommitmentProposal(FacilityProp.ProposalId, TEXT("NPC_V5_Owner"), EEGA_ProposalStatus::Accepted, TEXT(""), GrantedAuthId, AcceptErr));
	TestTrue(TEXT("Accepted FacilityAccess granted valid FEGA_StandingAuthorization"), GrantedAuthId.IsValid());

	const double NowHours = Rig.HarnessSub->GetCurrentAuthoritativeSimTimeHours();
	TestTrue(TEXT("Station-scoped StandingAuthorization active for SO_V5_Stove"),
		Rig.HarnessSub->HasActiveStandingAuthorization(TEXT("NPC_V5_Worker"), TEXT("NPC_V5_Owner"), TEXT("SO_V5_Stove"), TEXT("use"), NowHours));
	TestFalse(TEXT("Station-scoped StandingAuthorization does NOT grant blanket access to another station"),
		Rig.HarnessSub->HasActiveStandingAuthorization(TEXT("NPC_V5_Worker"), TEXT("NPC_V5_Owner"), TEXT("SO_V5_OtherForge"), TEXT("use"), NowHours));

	// PrivateBarter acceptance MUST NOT mint a blanket "BilateralTrade" StandingAuthorization
	FEGA_BilateralProposal BarterProp;
	BarterProp.Kind = EEGA_ProposalKind::PrivateBarter;
	BarterProp.ProposerEntityId = TEXT("NPC_V5_Worker");
	BarterProp.TargetEntityId = TEXT("NPC_V5_Owner");
	BarterProp.OfferGold = 20;
	BarterProp.RequestItemOrTag = TEXT("Flour");
	BarterProp.RequestQuantity = 1;
	BarterProp.TermsSummary = TEXT("20g for 1 Flour");
	TestTrue(TEXT("Submitted PrivateBarter bilateral proposal"), Rig.HarnessSub->SubmitCommitmentProposal(BarterProp, PropErr));

	FGuid BarterAuthId;
	TestTrue(TEXT("Target owner accepted PrivateBarter proposal"),
		Rig.HarnessSub->RespondToCommitmentProposal(BarterProp.ProposalId, TEXT("NPC_V5_Owner"), EEGA_ProposalStatus::Accepted, TEXT(""), BarterAuthId, AcceptErr));
	TestFalse(TEXT("PrivateBarter does NOT grant blanket StandingAuthorization"), BarterAuthId.IsValid());
	TestFalse(TEXT("No blanket BilateralTrade wildcard authorization exists"),
		Rig.HarnessSub->HasActiveStandingAuthorization(TEXT("NPC_V5_Worker"), TEXT("NPC_V5_Owner"), TEXT("BilateralTrade"), TEXT("trade"), NowHours));

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 3: Contextual Retriever, PendingObservations, Aspirations, Zero-LLM Routine Replay & LOD2
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V5_TwoBrainAndProjectsTest,
	"EmbodiedGameAgent.V5.TwoBrainAndProjects.ContextualRetrieverAspirationsLearnedRoutineAndLOD2",
	EGA_V5EmergenceTestUtils::TestFlags)

bool FEGA_V5_TwoBrainAndProjectsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace EGA_V5EmergenceTestUtils;

	FEGA_ScopedV5TestRig Rig;
	TestTrue(TEXT("V5 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.MemSub) return false;

	UEGA_AgentComponent* BakerAgent = nullptr;
	AActor* BakerActor = Rig.SpawnAgentActor(TEXT("NPC_V5_Baker"), BakerAgent, FVector(0.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("Spawned BakerActor"), BakerActor);
	if (!BakerAgent) return false;

	UEGA_CharacterCardDataAsset* BakerCard = CreateV5TestCard(TEXT("NPC_V5_Baker"), TEXT("Baker"));
	BakerCard->AspirationSeeds = { TEXT("Bake fresh rye loaves before sunset"), TEXT("Trade surplus bread for spice") };
	BakerAgent->CharacterCard = BakerCard;
	Rig.HarnessSub->RegisterCharacterCardForNPC(TEXT("NPC_V5_Baker"), BakerCard);

	// 3A. ContextualEvidenceRetriever: 0c when empty; surfaces current-subject & topic-relevant facts past 2 unrelated slots within <= 280c
	const FEGA_ContextualEvidencePacket EmptyPacket = FEGA_ContextualEvidenceRetriever::BuildEvidencePacket(
		Rig.HarnessSub, TEXT("NPC_V5_Baker"), TEXT("NPC_V5_Tom"), TEXT("Mill_FlourSack_01"));
	TestTrue(TEXT("Empty ledger/proposals produces 0c ObservedWorldSummary"), EmptyPacket.ObservedWorldSummary.IsEmpty());
	TestTrue(TEXT("Empty ledger/proposals produces 0c PendingProposalsSummary"), EmptyPacket.PendingProposalsSummary.IsEmpty());

	const double NowHours = Rig.HarnessSub->GetCurrentAuthoritativeSimTimeHours();
	auto AddFact = [&](FName Subject, FName Key, const FString& Val, double HoursOffset)
	{
		FEGA_PerceivedWorldFact F;
		F.ObserverNPCId = TEXT("NPC_V5_Baker");
		F.SubjectId = Subject;
		F.FactKey = Key;
		F.SourceEntityId = TEXT("NPC_V5_Baker");
		F.ObservedValue = Val;
		F.ObservedSimHours = NowHours + HoursOffset;
		F.Confidence01 = 1.0f;
		Rig.MemSub->RecordPerceivedWorldFact(TEXT("NPC_V5_Baker"), F);
	};
	AddFact(TEXT("Unrelated_Rock_1"), TEXT("state"), TEXT("mossy"), 0.0);
	AddFact(TEXT("Unrelated_Tree_2"), TEXT("state"), TEXT("tall"), 0.0);
	AddFact(TEXT("Unrelated_Well_3"), TEXT("state"), TEXT("full"), 0.0);
	AddFact(TEXT("NPC_V5_Tom"), TEXT("status"), TEXT("seeking_flour_urgently"), -0.5);
	AddFact(TEXT("Mill_FlourSack_01"), TEXT("affordance_state"), TEXT("stock=2,occ=0,wit=0"), -0.5);

	FEGA_BilateralProposal IncomingProp;
	IncomingProp.Kind = EEGA_ProposalKind::FacilityAccess;
	IncomingProp.ProposerEntityId = TEXT("NPC_V5_Tom");
	IncomingProp.TargetEntityId = TEXT("NPC_V5_Baker");
	IncomingProp.TargetStationOrObjectId = TEXT("SO_V5_Oven");
	IncomingProp.TermsSummary = TEXT("Share tavern hearth for 2 loaves");
	FString PropErr;
	Rig.HarnessSub->SubmitCommitmentProposal(IncomingProp, PropErr);

	const FEGA_ContextualEvidencePacket PopulatedPacket = FEGA_ContextualEvidenceRetriever::BuildEvidencePacket(
		Rig.HarnessSub, TEXT("NPC_V5_Baker"), TEXT("NPC_V5_Tom"), TEXT("Mill_FlourSack_01"));
	TestTrue(TEXT("ContextualRetriever surfaced current-subject NPC_V5_Tom past unrelated slots"),
		PopulatedPacket.ObservedWorldSummary.Contains(TEXT("NPC_V5_Tom")));
	TestTrue(TEXT("ContextualRetriever surfaced active-topic Mill_FlourSack_01 past unrelated slots"),
		PopulatedPacket.ObservedWorldSummary.Contains(TEXT("Mill_FlourSack_01")));
	TestTrue(TEXT("ContextualRetriever surfaced incoming proposal"),
		PopulatedPacket.PendingProposalsSummary.Contains(TEXT("IN:")));
	TestTrue(TEXT("Combined [ObservedWorld]+[PendingProposals] strictly <= 280c"),
		(PopulatedPacket.ObservedWorldSummary.Len() + PopulatedPacket.PendingProposalsSummary.Len()) <= 280);

	// 3B. PendingObservations (cap 6/NPC) preserves multiple clues without single-slot overwrite + AspirationSeeds
	for (int32 Idx = 0; Idx < 8; ++Idx)
	{
		FEGA_PendingObservationEntry Obs;
		Obs.SourceEventTag = FName(*FString::Printf(TEXT("Clue_%d"), Idx));
		Obs.SubjectEntityId = TEXT("Mill_FlourSack_01");
		Obs.Summary = FString::Printf(TEXT("Observed clue #%d"), Idx);
		Obs.Urgency01 = 0.2f + static_cast<float>(Idx) * 0.1f;
		Obs.ObservedSimHours = NowHours;
		Rig.HarnessSub->EnqueuePendingObservation(TEXT("NPC_V5_Baker"), Obs);
	}
	const TArray<FEGA_PendingObservationEntry> ConsumedObs = Rig.HarnessSub->ConsumePendingObservations(TEXT("NPC_V5_Baker"), 10);
	TestEqual(TEXT("PendingObservations capped cleanly at 6/NPC (no single-slot overwrite)"), ConsumedObs.Num(), 6);
	TestTrue(TEXT("Highest-urgency observation ranked first"), ConsumedObs.Num() > 0 && ConsumedObs[0].Urgency01 >= 0.85f);

	const FString AspirationHint = FEGA_ContextualEvidenceRetriever::SelectIdleAspirationHint(BakerCard, TEXT("NPC_V5_Baker"), 1, NowHours);
	TestFalse(TEXT("SelectIdleAspirationHint returns non-empty seed from AspirationSeeds"), AspirationHint.IsEmpty());

	// 3C. TryReplayLearnedRoutineZeroLLM supports distant MoveTo -> UseSmartObject with prepended ResolveTarget & Plan.LinkedTaskId
	UEGA_SmartObjectAffordanceComponent* PublicOvenAff = nullptr;
	AActor* PublicOvenActor = Rig.SpawnSmartObjectActor(
		TEXT("SO_V5_PublicOven"),
		FText::FromString(TEXT("Village Public Oven")),
		PublicOvenAff,
		FVector(1800.0f, 0.0f, 0.0f),
		EEGA_OwnershipNorm::PublicFree,
		NAME_None);
	TestNotNull(TEXT("Spawned distant SO_V5_PublicOven"), PublicOvenActor);

	FEGA_LearnedRoutine BakeRoutine;
	BakeRoutine.RoutineSignatureKey = TEXT("Routine_V5_BakePublic");
	BakeRoutine.RoutineTitle = TEXT("Bake bread at village oven");
	BakeRoutine.TriggerGoalOrNeedTag = TEXT("BakeBread");
	BakeRoutine.RequiredStationObjectId = TEXT("SO_V5_PublicOven");
	BakeRoutine.RequiredRecipeOrItemId = TEXT("bake_rye_bread");
	FEGA_TaskSubStep RStep1;
	RStep1.StepId = TEXT("r_move");
	RStep1.StepKind = EEGA_ActionStepKind::MoveTo;
	RStep1.TargetId = TEXT("SO_V5_PublicOven");
	BakeRoutine.TemplateSubSteps.Add(RStep1);
	FEGA_TaskSubStep RStep2;
	RStep2.StepId = TEXT("r_use");
	RStep2.StepKind = EEGA_ActionStepKind::UseSmartObject;
	RStep2.TargetId = TEXT("SO_V5_PublicOven");
	BakeRoutine.TemplateSubSteps.Add(RStep2);
	BakerAgent->RestoreLearnedRoutinesFromSaveGame({ BakeRoutine });

	FString ReplayedTaskId;
	FString FallbackReason;
	TestTrue(TEXT("TryReplayLearnedRoutineZeroLLM succeeds from distant 1800cm"),
		BakerAgent->TryReplayLearnedRoutineZeroLLM(TEXT("BakeBread"), TEXT("SO_V5_PublicOven"), ReplayedTaskId, FallbackReason));
	TestFalse(TEXT("ReplayedTaskId non-empty"), ReplayedTaskId.IsEmpty());
	const FEGA_QueuedActionPlan* ReplayedPlan = BakerAgent->GetActiveActionPlan();
	TestNotNull(TEXT("Zero-LLM replay enqueued executable ActionPlan"), ReplayedPlan);
	if (ReplayedPlan)
	{
		TestEqual(TEXT("Replayed plan bound Plan.LinkedTaskId == ReplayedTaskId"), ReplayedPlan->LinkedTaskId, ReplayedTaskId);
		const bool bHasPrependedResolve = ReplayedPlan->Steps.Num() >= 2
			&& ReplayedPlan->Steps[0].StepType == EEGA_ActionStepType::ResolveTarget
			&& ReplayedPlan->Steps[1].StepType == EEGA_ActionStepType::MoveTo;
		TestTrue(TEXT("Replayed plan prepends ResolveTarget before MoveTo"), bHasPrependedResolve);
	}

	// 3D. TickLOD2SymbolicTaskStepper relocates LOD2 actor on MoveTo, advances via SimTime, wakes ReAct ONLY on Blocked
	UEGA_AgentComponent* LOD2Agent = nullptr;
	AActor* LOD2Actor = Rig.SpawnAgentActor(TEXT("NPC_V5_LOD2"), LOD2Agent, FVector(0.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("Spawned LOD2Actor"), LOD2Actor);
	if (!LOD2Agent) return false;
	Rig.HarnessSub->RegisterNPCSpatialState(TEXT("NPC_V5_LOD2"), FVector(0.0f, 0.0f, 0.0f), false);

	FEGA_AgentTask LOD2Task;
	LOD2Task.TaskId = TEXT("Task_V5_LOD2Step");
	LOD2Task.Title = TEXT("Walk to public oven then inspect missing bench");
	LOD2Task.Status = EEGA_AgentTaskStatus::InProgress;
	FEGA_TaskSubStep LStep1;
	LStep1.StepId = TEXT("lod2_move");
	LStep1.StepKind = EEGA_ActionStepKind::MoveTo;
	LStep1.TargetId = TEXT("SO_V5_PublicOven");
	LStep1.Status = EEGA_TaskSubStepStatus::Active;
	LOD2Task.SubSteps.Add(LStep1);
	FEGA_TaskSubStep LStep2;
	LStep2.StepId = TEXT("lod2_missing");
	LStep2.StepKind = EEGA_ActionStepKind::UseSmartObject;
	LStep2.TargetId = TEXT("SO_V5_NonExistentStation");
	LStep2.Status = EEGA_TaskSubStepStatus::Pending;
	LOD2Task.SubSteps.Add(LStep2);
	TestTrue(TEXT("Created LOD2 task"), LOD2Agent->CreateOrUpdateAgentTask(LOD2Task));

	const int32 SteppedTick1 = Rig.HarnessSub->TickLOD2SymbolicTaskStepper(0.25f);
	TestTrue(TEXT("LOD2 stepper advanced MoveTo substep on Tick 1"), SteppedTick1 >= 1);
	TestTrue(TEXT("LOD2 stepper relocated actor to SO_V5_PublicOven (<= 400cm)"),
		FVector::Dist2D(LOD2Actor->GetActorLocation(), PublicOvenActor->GetActorLocation()) <= 400.0f);
	FEGA_AgentTask LOD2Snap;
	TestTrue(TEXT("LOD2 task stays unblocked after successful MoveTo"),
		LOD2Agent->GetHighestPriorityOpenTask(LOD2Snap) && LOD2Snap.Status != EEGA_AgentTaskStatus::Blocked);

	const int32 SteppedTick2 = Rig.HarnessSub->TickLOD2SymbolicTaskStepper(0.25f);
	TestTrue(TEXT("LOD2 stepper processed missing-station substep on Tick 2"), SteppedTick2 >= 1);
	TestTrue(TEXT("LOD2 task transitioned to Blocked on missing station"),
		LOD2Agent->GetHighestPriorityOpenTask(LOD2Snap)
		&& LOD2Snap.Status == EEGA_AgentTaskStatus::Blocked
		&& LOD2Snap.BlockedReason.Contains(TEXT("LOD2_StationMissing")));

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 4: SaveGame v3 Atomic WorldState Round-Trip & v1/v2 Legacy Backward Compatibility
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V5_SaveGameV3RoundTripTest,
	"EmbodiedGameAgent.V5.SaveGameV3.AtomicRoundtripAndLegacyBackwardCompat",
	EGA_V5EmergenceTestUtils::TestFlags)

bool FEGA_V5_SaveGameV3RoundTripTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace EGA_V5EmergenceTestUtils;

	FEGA_ScopedV5TestRig Rig;
	TestTrue(TEXT("V5 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.MemSub) return false;

	UEGA_AgentComponent* PersistAgent = nullptr;
	AActor* PersistActor = Rig.SpawnAgentActor(TEXT("NPC_V5_Persist"), PersistAgent, FVector(0.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("Spawned PersistActor"), PersistActor);
	if (!PersistAgent) return false;

	// 1. Seed SQLite episodic memory
	FEGA_EpisodicMemorySlot EpSlot;
	EpSlot.NPCId = TEXT("NPC_V5_Persist");
	EpSlot.SlotIndex = 0;
	EpSlot.EventId = TEXT("V5_SaveEvt_01");
	EpSlot.SubjectKey = TEXT("Player_001");
	EpSlot.SummaryText = TEXT("Saw Player_001 buy flour at dawn.");
	EpSlot.InitialImportance = 85.0f;
	EpSlot.CurrentRetentionScore = 85.0f;
	EpSlot.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
	EpSlot.SourceCredibilityWeight = 1.0f;
	EpSlot.CreatedDay = 1;
	EpSlot.LastReinforcedDay = 1;
	TestTrue(TEXT("Recorded SQLite episodic memory"), Rig.MemSub->RecordEpisodicMemory(TEXT("NPC_V5_Persist"), EpSlot));

	// 2. Seed perceived world fact
	FEGA_PerceivedWorldFact Fact;
	Fact.ObserverNPCId = TEXT("NPC_V5_Persist");
	Fact.SubjectId = TEXT("SO_V5_Crate");
	Fact.FactKey = TEXT("affordance_state");
	Fact.SourceEntityId = TEXT("NPC_V5_Persist");
	Fact.ObservedValue = TEXT("stock=9,occ=0,wit=0");
	Fact.ObservedSimHours = 10.5;
	Fact.Confidence01 = 1.0f;
	TestTrue(TEXT("Recorded perceived world fact"), Rig.MemSub->RecordPerceivedWorldFact(TEXT("NPC_V5_Persist"), Fact));

	// 3. Seed open FEGA_AgentTask with CompletionPredicate & ConsumedReceiptIds
	const FGuid ConsumedReceiptGuid = FGuid::NewGuid();
	FEGA_AgentTask SavedTask;
	SavedTask.TaskId = TEXT("Task_V5_SaveTest");
	SavedTask.Title = TEXT("Deliver 3 bread loaves");
	SavedTask.PrincipalEntityId = TEXT("Player_001");
	SavedTask.Status = EEGA_AgentTaskStatus::InProgress;
	SavedTask.CompletionPredicate.Kind = EEGA_CompletionPredicateKind::DeliverItem;
	SavedTask.CompletionPredicate.TargetEntityId = TEXT("Player_001");
	SavedTask.CompletionPredicate.SubjectItemOrTag = TEXT("Bread");
	SavedTask.CompletionPredicate.RequiredQuantity = 3;
	SavedTask.CompletionPredicate.FulfilledQuantity = 1;
	SavedTask.ConsumedReceiptIds.Add(ConsumedReceiptGuid);
	TestTrue(TEXT("Created task with predicate + consumed receipt"), PersistAgent->CreateOrUpdateAgentTask(SavedTask));

	// 4. Seed bilateral proposal + standing authorization
	FEGA_BilateralProposal Prop;
	Prop.Kind = EEGA_ProposalKind::FacilityAccess;
	Prop.ProposerEntityId = TEXT("NPC_V5_Persist");
	Prop.TargetEntityId = TEXT("NPC_V5_Landlord");
	Prop.TargetStationOrObjectId = TEXT("SO_V5_Stove");
	Prop.OfferGold = 12;
	Prop.TermsSummary = TEXT("Rent stove");
	FString PropErr;
	TestTrue(TEXT("Submitted proposal"), Rig.HarnessSub->SubmitCommitmentProposal(Prop, PropErr));
	FGuid AuthId;
	TestTrue(TEXT("Accepted proposal granting StandingAuthorization"),
		Rig.HarnessSub->RespondToCommitmentProposal(Prop.ProposalId, TEXT("NPC_V5_Landlord"), EEGA_ProposalStatus::Accepted, TEXT(""), AuthId, PropErr));

	// 5. Seed distilled FEGA_LearnedRoutine
	FEGA_LearnedRoutine Routine;
	Routine.RoutineSignatureKey = TEXT("Routine_V5_Persist");
	Routine.RoutineTitle = TEXT("Bake bread routine");
	Routine.TriggerGoalOrNeedTag = TEXT("BakeBread");
	Routine.RequiredStationObjectId = TEXT("SO_V5_Stove");
	PersistAgent->RestoreLearnedRoutinesFromSaveGame({ Routine });

	// Capture atomic SaveGame v3 payload
	FEGA_WorldSaveData SaveData;
	TestTrue(TEXT("CaptureWorldStateToSaveData succeeded"), Rig.HarnessSub->CaptureWorldStateToSaveData(SaveData));
	TestEqual(TEXT("SaveSchemaVersion == 3"), SaveData.SaveSchemaVersion, 3);
	TestTrue(TEXT("Captured SQLite memory blob valid"), SaveData.SessionMemoryBlob.DatabaseBytes.Num() > 0);
	TestTrue(TEXT("Captured perceived facts"), SaveData.SavedPerceivedFacts.Num() >= 1);
	TestTrue(TEXT("Captured agent tasks"), SaveData.SavedAgentTasks.Num() >= 1);
	TestTrue(TEXT("Captured proposals"), SaveData.SavedProposals.Num() >= 1);
	TestTrue(TEXT("Captured standing authorizations"), SaveData.SavedAuthorizations.Num() >= 1);
	TestTrue(TEXT("Captured learned routines"), SaveData.SavedLearnedRoutines.Num() >= 1);

	// Wipe ALL live state cleanly
	Rig.MemSub->ClearAllPerceivedWorldFacts();
	Rig.HarnessSub->ClearEpistemicContractRuntimeState();
	PersistAgent->RestoreTasksFromSaveGame(TArray<FEGA_AgentTask>());
	PersistAgent->RestoreLearnedRoutinesFromSaveGame(TArray<FEGA_LearnedRoutine>());
	const FString FreshDbPath = Rig.TempTestDir / TEXT("DB/Wiped_Session.db");
	TestTrue(TEXT("Opened fresh wiped SQLite DB before restore"), Rig.MemSub->StartIsolatedSession(FreshDbPath));

	TArray<FEGA_EpisodicMemorySlot> EmptyEpisodic;
	Rig.MemSub->GetEpisodicMemories(TEXT("NPC_V5_Persist"), EmptyEpisodic);
	TestEqual(TEXT("Wiped SQLite has 0 episodic memories before restore"), EmptyEpisodic.Num(), 0);
	TestFalse(TEXT("Wiped agent has no open tasks before restore"), PersistAgent->HasOpenAgentTasks());
	TestEqual(TEXT("Wiped agent has 0 learned routines before restore"), PersistAgent->GetLearnedRoutines().Num(), 0);

	// Restore atomically from Schema v3 payload
	TestTrue(TEXT("RestoreWorldStateFromSaveData(v3) succeeded"), Rig.HarnessSub->RestoreWorldStateFromSaveData(SaveData));

	TArray<FEGA_EpisodicMemorySlot> RestoredEpisodic;
	Rig.MemSub->GetEpisodicMemories(TEXT("NPC_V5_Persist"), RestoredEpisodic);
	TestTrue(TEXT("Restored SQLite episodic memory V5_SaveEvt_01"),
		RestoredEpisodic.ContainsByPredicate([](const FEGA_EpisodicMemorySlot& S) { return S.EventId == TEXT("V5_SaveEvt_01"); }));

	FEGA_PerceivedWorldFact RestoredFact;
	TestTrue(TEXT("Restored perceived world fact SO_V5_Crate"),
		Rig.MemSub->FindPerceivedWorldFact(TEXT("NPC_V5_Persist"), TEXT("SO_V5_Crate"), TEXT("affordance_state"), RestoredFact)
		&& RestoredFact.ObservedValue.Contains(TEXT("stock=9")));

	FEGA_AgentTask RestoredTask;
	TestTrue(TEXT("Restored open task with predicate & consumed receipt intact"),
		PersistAgent->GetHighestPriorityOpenTask(RestoredTask)
		&& RestoredTask.TaskId == TEXT("Task_V5_SaveTest")
		&& RestoredTask.CompletionPredicate.FulfilledQuantity == 1
		&& RestoredTask.ConsumedReceiptIds.Contains(ConsumedReceiptGuid));

	FEGA_BilateralProposal RestoredProp;
	TestTrue(TEXT("Restored bilateral proposal"), Rig.HarnessSub->FindCommitmentProposalById(Prop.ProposalId, RestoredProp));
	TestTrue(TEXT("Restored active StandingAuthorization"),
		Rig.HarnessSub->HasActiveStandingAuthorization(TEXT("NPC_V5_Persist"), TEXT("NPC_V5_Landlord"), TEXT("SO_V5_Stove"), TEXT("use"), Rig.HarnessSub->GetCurrentAuthoritativeSimTimeHours()));
	TestTrue(TEXT("Restored distilled FEGA_LearnedRoutine"),
		PersistAgent->GetLearnedRoutines().ContainsByPredicate([](const FEGA_LearnedRoutine& R) { return R.RoutineSignatureKey == TEXT("Routine_V5_Persist"); }));

	// Legacy v1 & v2 backward compatibility
	FEGA_WorldSaveData LegacyV1;
	LegacyV1.SaveSchemaVersion = 1;
	LegacyV1.SessionMemoryBlob = SaveData.SessionMemoryBlob;
	TestTrue(TEXT("Legacy SaveSchemaVersion=1 loads cleanly"), Rig.HarnessSub->RestoreWorldStateFromSaveData(LegacyV1));

	FEGA_WorldSaveData LegacyV2;
	LegacyV2.SaveSchemaVersion = 2;
	LegacyV2.SessionMemoryBlob = SaveData.SessionMemoryBlob;
	LegacyV2.SavedAgentTasks = SaveData.SavedAgentTasks;
	TestTrue(TEXT("Legacy SaveSchemaVersion=2 loads cleanly"), Rig.HarnessSub->RestoreWorldStateFromSaveData(LegacyV2));

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 5: Dual Counterfactuals (Silent Stock Mutation Non-Leak & Low/High-Trust Rumor Attribution)
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V5_CounterfactualEpistemicTest,
	"EmbodiedGameAgent.V5.Counterfactual.SilentStockMutationAndUntrustedRumor",
	EGA_V5EmergenceTestUtils::TestFlags)

bool FEGA_V5_CounterfactualEpistemicTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace EGA_V5EmergenceTestUtils;

	FEGA_ScopedV5TestRig Rig;
	TestTrue(TEXT("V5 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.ToolsetReg || !Rig.MemSub) return false;

	// Counterfactual A: Observe stock=5 -> move >2500cm -> silently mutate 5->0 -> out-of-sight STILL returns last_seen stock=5 (zero omniscient leak!)
	UEGA_AgentComponent* ObsAgentA = nullptr;
	AActor* ObsActorA = Rig.SpawnAgentActor(TEXT("NPC_V5_CF_ObsA"), ObsAgentA, FVector(150.0f, 0.0f, 0.0f));
	UEGA_SmartObjectAffordanceComponent* CrateAffA = nullptr;
	AActor* CrateActorA = Rig.SpawnSmartObjectActor(
		TEXT("SO_V5_CF_CrateA"),
		FText::FromString(TEXT("Counterfactual Flour Crate")),
		CrateAffA,
		FVector(0.0f, 0.0f, 0.0f),
		EEGA_OwnershipNorm::MerchantStock,
		TEXT("NPC_V5_Merchant"));
	TestNotNull(TEXT("Spawned ObsActorA"), ObsActorA);
	TestNotNull(TEXT("Spawned CrateActorA"), CrateActorA);
	if (!ObsAgentA || !CrateAffA) return false;
	CrateAffA->SetTrackedStockAuthoritative(5, 10);

	FEGA_ToolCallContext CtxA;
	CtxA.World = Rig.TestWorld;
	CtxA.CallerNPCId = TEXT("NPC_V5_CF_ObsA");
	CtxA.CallerActor = ObsActorA;
	CtxA.BrainMode = EEGA_BrainMode::Autonomous;

	const FEGA_ToolExecutionOutcome SightOut = Rig.ToolsetReg->ExecuteToolCall(
		CtxA,
		TEXT("world_search_affordances"),
		TEXT("{\"keyword\":\"SO_V5_CF_CrateA\",\"max_distance_cm\":6000}"));
	TestTrue(TEXT("CF-A: Direct sight saw tracked_stock=5"),
		SightOut.bSuccess && SightOut.ResultJson.Contains(TEXT("\"tracked_stock\":5")));

	// Move out of sight (>2500cm) and silently mutate stock 5 -> 0
	ObsActorA->SetActorLocation(FVector(2800.0f, 0.0f, 0.0f));
	CrateAffA->SetTrackedStockAuthoritative(0, 10);

	const FEGA_ToolExecutionOutcome BlindOut = Rig.ToolsetReg->ExecuteToolCall(
		CtxA,
		TEXT("world_search_affordances"),
		TEXT("{\"keyword\":\"SO_V5_CF_CrateA\",\"max_distance_cm\":6000}"));
	TestTrue(TEXT("CF-A: Out-of-sight query succeeded"), BlindOut.bSuccess);
	TestTrue(TEXT("CF-A: Out-of-sight query masks live stock=-1"),
		BlindOut.ResultJson.Contains(TEXT("\"within_sensory_sight\":false"))
		&& BlindOut.ResultJson.Contains(TEXT("\"tracked_stock\":-1")));
	TestTrue(TEXT("CF-A: Out-of-sight query STILL returns cached last_seen stock=5 (zero omniscient leak)"),
		BlindOut.ResultJson.Contains(TEXT("stock=5")));
	TestFalse(TEXT("CF-A: Out-of-sight query MUST NOT leak silent stock=0 mutation"),
		BlindOut.ResultJson.Contains(TEXT("stock=0")));

	// Counterfactual B: Same rumor from Trust=10 vs Trust=90 speaker produces distinct source_entity_id & source_confidence (<=0.25 vs >=0.80)
	UEGA_AgentComponent* LowObsAgent = nullptr;
	UEGA_AgentComponent* HighObsAgent = nullptr;
	AActor* LowObsActor = Rig.SpawnAgentActor(TEXT("NPC_V5_CF_LowObs"), LowObsAgent, FVector(0.0f, 0.0f, 0.0f));
	AActor* HighObsActor = Rig.SpawnAgentActor(TEXT("NPC_V5_CF_HighObs"), HighObsAgent, FVector(0.0f, 0.0f, 0.0f));
	UEGA_SmartObjectAffordanceComponent* RumorCrateAff = nullptr;
	AActor* RumorCrateActor = Rig.SpawnSmartObjectActor(
		TEXT("SO_V5_CF_RumorCrate"),
		FText::FromString(TEXT("Rumor Supply Crate")),
		RumorCrateAff,
		FVector(2900.0f, 0.0f, 0.0f),
		EEGA_OwnershipNorm::MerchantStock,
		TEXT("NPC_V5_Merchant"));
	TestNotNull(TEXT("Spawned LowObsActor"), LowObsActor);
	TestNotNull(TEXT("Spawned HighObsActor"), HighObsActor);
	TestNotNull(TEXT("Spawned RumorCrateActor"), RumorCrateActor);
	if (!LowObsAgent || !HighObsAgent || !RumorCrateAff) return false;
	RumorCrateAff->SetTrackedStockAuthoritative(1, 10);

	const double NowSimHours = Rig.HarnessSub->GetCurrentAuthoritativeSimTimeHours();
	TestTrue(TEXT("CF-B: Ingested low-trust (10/100) rumor"),
		Rig.MemSub->IngestDialogueRumorFact(TEXT("NPC_V5_CF_LowObs"), TEXT("Speaker_LowTrust"), TEXT("SO_V5_CF_RumorCrate"), TEXT("affordance_state"), TEXT("stock=3,occ=0,wit=0"), NowSimHours, 0.10f));
	TestTrue(TEXT("CF-B: Ingested high-trust (90/100) rumor"),
		Rig.MemSub->IngestDialogueRumorFact(TEXT("NPC_V5_CF_HighObs"), TEXT("Speaker_HighTrust"), TEXT("SO_V5_CF_RumorCrate"), TEXT("affordance_state"), TEXT("stock=3,occ=0,wit=0"), NowSimHours, 0.90f));

	FEGA_ToolCallContext LowCtx;
	LowCtx.World = Rig.TestWorld;
	LowCtx.CallerNPCId = TEXT("NPC_V5_CF_LowObs");
	LowCtx.CallerActor = LowObsActor;
	LowCtx.BrainMode = EEGA_BrainMode::Autonomous;

	FEGA_ToolCallContext HighCtx = LowCtx;
	HighCtx.CallerNPCId = TEXT("NPC_V5_CF_HighObs");
	HighCtx.CallerActor = HighObsActor;

	const FEGA_ToolExecutionOutcome LowSearch = Rig.ToolsetReg->ExecuteToolCall(
		LowCtx,
		TEXT("world_search_affordances"),
		TEXT("{\"keyword\":\"SO_V5_CF_RumorCrate\",\"max_distance_cm\":6000}"));
	const FEGA_ToolExecutionOutcome HighSearch = Rig.ToolsetReg->ExecuteToolCall(
		HighCtx,
		TEXT("world_search_affordances"),
		TEXT("{\"keyword\":\"SO_V5_CF_RumorCrate\",\"max_distance_cm\":6000}"));

	FEGA_PerceivedWorldFact LowFact;
	FEGA_PerceivedWorldFact HighFact;
	TestTrue(TEXT("CF-B: Low-trust ledger fact has Speaker_LowTrust & confidence <= 0.25"),
		Rig.MemSub->FindPerceivedWorldFact(TEXT("NPC_V5_CF_LowObs"), TEXT("SO_V5_CF_RumorCrate"), TEXT("affordance_state"), LowFact)
		&& LowFact.SourceEntityId == TEXT("Speaker_LowTrust")
		&& LowFact.Confidence01 <= 0.25f);
	TestTrue(TEXT("CF-B: High-trust ledger fact has Speaker_HighTrust & confidence >= 0.80"),
		Rig.MemSub->FindPerceivedWorldFact(TEXT("NPC_V5_CF_HighObs"), TEXT("SO_V5_CF_RumorCrate"), TEXT("affordance_state"), HighFact)
		&& HighFact.SourceEntityId == TEXT("Speaker_HighTrust")
		&& HighFact.Confidence01 >= 0.80f);

	TestTrue(TEXT("CF-B: Out-of-sight JSON surfaces Speaker_LowTrust & source_confidence"),
		LowSearch.bSuccess
		&& LowSearch.ResultJson.Contains(TEXT("\"source_entity_id\":\"Speaker_LowTrust\""))
		&& LowSearch.ResultJson.Contains(TEXT("\"source_confidence\"")));
	TestTrue(TEXT("CF-B: Out-of-sight JSON surfaces Speaker_HighTrust & source_confidence"),
		HighSearch.bSuccess
		&& HighSearch.ResultJson.Contains(TEXT("\"source_entity_id\":\"Speaker_HighTrust\""))
		&& HighSearch.ResultJson.Contains(TEXT("\"source_confidence\"")));

	// Verify distinct attribution surfaces cleanly in ReAct contextual evidence packet
	const FEGA_ContextualEvidencePacket LowReActEv = FEGA_ContextualEvidenceRetriever::BuildEvidencePacket(
		Rig.HarnessSub, TEXT("NPC_V5_CF_LowObs"), NAME_None, TEXT("SO_V5_CF_RumorCrate"));
	const FEGA_ContextualEvidencePacket HighReActEv = FEGA_ContextualEvidenceRetriever::BuildEvidencePacket(
		Rig.HarnessSub, TEXT("NPC_V5_CF_HighObs"), NAME_None, TEXT("SO_V5_CF_RumorCrate"));
	TestTrue(TEXT("CF-B: Low-trust ReAct evidence tags via:Speaker_LowTrust@0.2"),
		LowReActEv.ObservedWorldSummary.Contains(TEXT("via:Speaker_LowTrust@0.2")));
	TestTrue(TEXT("CF-B: High-trust ReAct evidence tags via:Speaker_HighTrust@0.8"),
		HighReActEv.ObservedWorldSummary.Contains(TEXT("via:Speaker_HighTrust@0.8")));

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 6: EGA v5.0.1 Codex Audit Hardening (P0-1, P0-3, P0-4, P1-1, P2-1, P2-2)
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V5_HardeningCodexAuditTest,
	"EmbodiedGameAgent.V5.Hardening.CodexAuditSecurityAndParityGuards",
	EGA_V5EmergenceTestUtils::TestFlags)

bool FEGA_V5_HardeningCodexAuditTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace EGA_V5EmergenceTestUtils;

	FEGA_ScopedV5TestRig Rig;
	TestTrue(TEXT("V5 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.ToolsetReg || !Rig.MemSub) return false;

	// 6A [P0-1]: task_create_or_update(status="Completed") & CreateOrUpdateAgentTask(Completed) reject
	// unsatisfied objective predicates with ZERO partial mutation to existing task fields.
	UEGA_AgentComponent* GuardAgent = nullptr;
	AActor* GuardActor = Rig.SpawnAgentActor(TEXT("NPC_V5_HardenGuard"), GuardAgent, FVector(0.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("P0-1: Spawned GuardActor"), GuardActor);
	if (!GuardAgent) return false;

	FEGA_AgentTask OpenTask;
	OpenTask.TaskId = TEXT("Task_V5_Harden_P01");
	OpenTask.Title = TEXT("Original Title");
	OpenTask.CurrentObjective = TEXT("Original Objective");
	OpenTask.Origin = EEGA_AgentTaskOrigin::PlayerCommission;
	OpenTask.PrincipalEntityId = TEXT("Player_1");
	OpenTask.Status = EEGA_AgentTaskStatus::InProgress;
	OpenTask.CompletionPredicate.Kind = EEGA_CompletionPredicateKind::DeliverItem;
	OpenTask.CompletionPredicate.TargetEntityId = TEXT("Player_1");
	OpenTask.CompletionPredicate.SubjectItemOrTag = TEXT("Bread");
	OpenTask.CompletionPredicate.RequiredQuantity = 2;
	OpenTask.CompletionPredicate.FulfilledQuantity = 0;
	TestTrue(TEXT("P0-1: Created open task with unsatisfied DeliverItem predicate"),
		GuardAgent->CreateOrUpdateAgentTask(OpenTask));

	FEGA_ToolCallContext GuardCtx;
	GuardCtx.World = Rig.TestWorld;
	GuardCtx.CallerNPCId = TEXT("NPC_V5_HardenGuard");
	GuardCtx.CallerActor = GuardActor;
	GuardCtx.BrainMode = EEGA_BrainMode::Interactive;

	const FEGA_ToolExecutionOutcome ToolCompletedOut = Rig.ToolsetReg->ExecuteToolCall(
		GuardCtx,
		TEXT("task_create_or_update"),
		TEXT("{\"task_id\":\"Task_V5_Harden_P01\",\"title\":\"Forged Title\",\"objective\":\"Forged Objective\",\"status\":\"Completed\"}"));
	TestFalse(TEXT("P0-1: task_create_or_update(Completed) rejected while predicate unsatisfied"), ToolCompletedOut.bSuccess);
	TestEqual(TEXT("P0-1: ErrorCode == UnverifiedObjectivePredicate"), ToolCompletedOut.ErrorCode, TEXT("UnverifiedObjectivePredicate"));

	FEGA_AgentTask DirectMutatedTask = OpenTask;
	DirectMutatedTask.Title = TEXT("Direct Mutated Title");
	DirectMutatedTask.CurrentObjective = TEXT("Direct Mutated Objective");
	DirectMutatedTask.Status = EEGA_AgentTaskStatus::Completed;
	TestFalse(TEXT("P0-1: Direct CreateOrUpdateAgentTask(Completed) rejected while predicate unsatisfied"),
		GuardAgent->CreateOrUpdateAgentTask(DirectMutatedTask));

	FEGA_AgentTask SnapAfterReject;
	TestTrue(TEXT("P0-1: Existing task remains open with zero partial mutation"),
		GuardAgent->GetHighestPriorityOpenTask(SnapAfterReject)
		&& SnapAfterReject.TaskId == TEXT("Task_V5_Harden_P01")
		&& SnapAfterReject.Status == EEGA_AgentTaskStatus::InProgress
		&& SnapAfterReject.Title == TEXT("Original Title")
		&& SnapAfterReject.CurrentObjective == TEXT("Original Objective")
		&& SnapAfterReject.CompletionPredicate.FulfilledQuantity == 0);

	// 6B [P0-3]: CanActorUseSmartObject permits a non-profession guest with active StandingAuthorization
	// on a profession-tagged station (EGA.Knowledge.MasterCraftsman) while rejecting an unauthorized guest.
	UEGA_SmartObjectAffordanceComponent* MasterForgeAff = nullptr;
	AActor* MasterForgeActor = Rig.SpawnSmartObjectActor(
		TEXT("SO_V5_MasterForge"),
		FText::FromString(TEXT("Master Smith Forge")),
		MasterForgeAff,
		FVector(250.0f, 0.0f, 0.0f),
		EEGA_OwnershipNorm::PrivateOwned,
		TEXT("NPC_V5_MasterSmith"));
	TestNotNull(TEXT("P0-3: Spawned MasterForgeActor"), MasterForgeActor);
	if (!MasterForgeAff) return false;
	MasterForgeAff->RequiredKnowledgeTags.AddTag(EGA_Tags::Knowledge_MasterCraftsman);
	MasterForgeAff->SupportedActions = { FName(TEXT("use")), FName(TEXT("craft")) };

	UEGA_AgentComponent* AuthGuestAgent = nullptr;
	UEGA_AgentComponent* UnauthGuestAgent = nullptr;
	AActor* AuthGuestActor = Rig.SpawnAgentActor(TEXT("NPC_V5_GuestAuth"), AuthGuestAgent, FVector(150.0f, 0.0f, 0.0f));
	AActor* UnauthGuestActor = Rig.SpawnAgentActor(TEXT("NPC_V5_GuestUnauth"), UnauthGuestAgent, FVector(180.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("P0-3: Spawned AuthGuestActor"), AuthGuestActor);
	TestNotNull(TEXT("P0-3: Spawned UnauthGuestActor"), UnauthGuestActor);

	FString BlockedReason;
	TestFalse(TEXT("P0-3: Guest blocked before StandingAuthorization on MasterCraftsman station"),
		MasterForgeAff->CanActorUseSmartObject(AuthGuestActor, FName(TEXT("use")), BlockedReason));
	TestFalse(TEXT("P0-3: Unauthorized guest blocked on MasterCraftsman station"),
		MasterForgeAff->CanActorUseSmartObject(UnauthGuestActor, FName(TEXT("use")), BlockedReason));

	FEGA_BilateralProposal ForgeAuthProp;
	ForgeAuthProp.Kind = EEGA_ProposalKind::FacilityAccess;
	ForgeAuthProp.ProposerEntityId = TEXT("NPC_V5_GuestAuth");
	ForgeAuthProp.TargetEntityId = TEXT("NPC_V5_MasterSmith");
	ForgeAuthProp.TargetStationOrObjectId = TEXT("SO_V5_MasterForge");
	ForgeAuthProp.OfferGold = 8;
	ForgeAuthProp.AuthorizationDurationSimHours = 4.0f;
	ForgeAuthProp.TermsSummary = TEXT("Authorized guest forge access");
	FString ForgeAuthErr;
	FGuid ForgeAuthId;
	TestTrue(TEXT("P0-3: Submitted forge FacilityAccess proposal"),
		Rig.HarnessSub->SubmitCommitmentProposal(ForgeAuthProp, ForgeAuthErr));
	TestTrue(TEXT("P0-3: Owner accepted forge FacilityAccess proposal"),
		Rig.HarnessSub->RespondToCommitmentProposal(
			ForgeAuthProp.ProposalId, TEXT("NPC_V5_MasterSmith"), EEGA_ProposalStatus::Accepted, TEXT(""), ForgeAuthId, ForgeAuthErr));
	TestTrue(TEXT("P0-3: Granted valid ForgeAuthId"), ForgeAuthId.IsValid());

	BlockedReason.Reset();
	TestTrue(TEXT("P0-3: Non-profession guest with active StandingAuthorization permitted on MasterCraftsman station"),
		MasterForgeAff->CanActorUseSmartObject(AuthGuestActor, FName(TEXT("use")), BlockedReason));
	TestFalse(TEXT("P0-3: Unauthorized guest remains rejected on MasterCraftsman station"),
		MasterForgeAff->CanActorUseSmartObject(UnauthGuestActor, FName(TEXT("use")), BlockedReason));

	// 6C [P0-4]: Concrete Player_1 vs Player_2 isolation on proposal responses & StandingAuthorization.
	FEGA_BilateralProposal P1TargetProp;
	P1TargetProp.Kind = EEGA_ProposalKind::FacilityAccess;
	P1TargetProp.ProposerEntityId = TEXT("NPC_V5_MasterSmith");
	P1TargetProp.TargetEntityId = TEXT("Player_1");
	P1TargetProp.TargetStationOrObjectId = TEXT("SO_V5_PlayerWorkshop");
	P1TargetProp.OfferGold = 10;
	P1TargetProp.TermsSummary = TEXT("Rent Player_1 workshop");
	FString P1Err;
	FGuid P1AuthId;
	TestTrue(TEXT("P0-4: Submitted proposal targeting Player_1"),
		Rig.HarnessSub->SubmitCommitmentProposal(P1TargetProp, P1Err));
	TestFalse(TEXT("P0-4: Player_2 CANNOT accept Player_1's proposal"),
		Rig.HarnessSub->RespondToCommitmentProposal(
			P1TargetProp.ProposalId, TEXT("Player_2"), EEGA_ProposalStatus::Accepted, TEXT(""), P1AuthId, P1Err));
	TestFalse(TEXT("P0-4: Player_2 CANNOT reject Player_1's proposal"),
		Rig.HarnessSub->RespondToCommitmentProposal(
			P1TargetProp.ProposalId, TEXT("Player_2"), EEGA_ProposalStatus::Rejected, TEXT(""), P1AuthId, P1Err));
	TestTrue(TEXT("P0-4: Player_1 CAN accept Player_1's own proposal"),
		Rig.HarnessSub->RespondToCommitmentProposal(
			P1TargetProp.ProposalId, TEXT("Player_1"), EEGA_ProposalStatus::Accepted, TEXT(""), P1AuthId, P1Err));

	FEGA_BilateralProposal P1GrantProp;
	P1GrantProp.Kind = EEGA_ProposalKind::FacilityAccess;
	P1GrantProp.ProposerEntityId = TEXT("Player_1");
	P1GrantProp.TargetEntityId = TEXT("NPC_V5_MasterSmith");
	P1GrantProp.TargetStationOrObjectId = TEXT("SO_V5_MasterForge");
	P1GrantProp.OfferGold = 6;
	P1GrantProp.AuthorizationDurationSimHours = 4.0f;
	P1GrantProp.TermsSummary = TEXT("Player_1 forge rental");
	FGuid P1ForgeAuthId;
	TestTrue(TEXT("P0-4: Submitted Player_1 forge rental"),
		Rig.HarnessSub->SubmitCommitmentProposal(P1GrantProp, P1Err));
	TestTrue(TEXT("P0-4: MasterSmith accepted Player_1 forge rental"),
		Rig.HarnessSub->RespondToCommitmentProposal(
			P1GrantProp.ProposalId, TEXT("NPC_V5_MasterSmith"), EEGA_ProposalStatus::Accepted, TEXT(""), P1ForgeAuthId, P1Err));
	const double NowSimHours = Rig.HarnessSub->GetCurrentAuthoritativeSimTimeHours();
	TestTrue(TEXT("P0-4: Player_1 holds active StandingAuthorization on SO_V5_MasterForge"),
		Rig.HarnessSub->HasActiveStandingAuthorization(TEXT("Player_1"), TEXT("NPC_V5_MasterSmith"), TEXT("SO_V5_MasterForge"), TEXT("use"), NowSimHours));
	TestFalse(TEXT("P0-4: Player_2 CANNOT inherit Player_1's StandingAuthorization"),
		Rig.HarnessSub->HasActiveStandingAuthorization(TEXT("Player_2"), TEXT("NPC_V5_MasterSmith"), TEXT("SO_V5_MasterForge"), TEXT("use"), NowSimHours));

	// 6D [P1-1]: TickLOD2SymbolicTaskStepper marks Blocked("LOD2_MoveTargetMissing") with ZERO VisitLocation receipt.
	UEGA_AgentComponent* LOD2MissingAgent = nullptr;
	AActor* LOD2MissingActor = Rig.SpawnAgentActor(TEXT("NPC_V5_LOD2MissingMove"), LOD2MissingAgent, FVector(0.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("P1-1: Spawned LOD2MissingActor"), LOD2MissingActor);
	if (!LOD2MissingAgent) return false;
	Rig.HarnessSub->RegisterNPCSpatialState(TEXT("NPC_V5_LOD2MissingMove"), FVector::ZeroVector, false);

	FEGA_AgentTask MissingMoveTask;
	MissingMoveTask.TaskId = TEXT("Task_V5_LOD2MissingMove");
	MissingMoveTask.Title = TEXT("Walk to non-existent destination");
	MissingMoveTask.Status = EEGA_AgentTaskStatus::InProgress;
	FEGA_TaskSubStep MissingStep;
	MissingStep.StepId = TEXT("lod2_missing_move");
	MissingStep.StepKind = EEGA_ActionStepKind::MoveTo;
	MissingStep.TargetId = TEXT("SO_V5_MissingDest_999");
	MissingStep.Status = EEGA_TaskSubStepStatus::Active;
	MissingMoveTask.SubSteps.Add(MissingStep);
	TestTrue(TEXT("P1-1: Created LOD2 missing-destination task"),
		LOD2MissingAgent->CreateOrUpdateAgentTask(MissingMoveTask));

	int32 MissingMoveVisitReceiptCount = 0;
	const FDelegateHandle VisitReceiptHandle = Rig.HarnessSub->OnWorldActionReceiptEmittedNative.AddLambda(
		[&MissingMoveVisitReceiptCount](const FEGA_WorldActionReceipt& Receipt)
		{
			if (Receipt.Kind == EEGA_WorldReceiptKind::VisitLocation
				&& Receipt.ActorEntityId == FName(TEXT("NPC_V5_LOD2MissingMove")))
			{
				++MissingMoveVisitReceiptCount;
			}
		});
	Rig.HarnessSub->TickLOD2SymbolicTaskStepper(0.25f);
	Rig.HarnessSub->OnWorldActionReceiptEmittedNative.Remove(VisitReceiptHandle);

	FEGA_AgentTask MissingMoveSnap;
	TestTrue(TEXT("P1-1: LOD2 stepper marked missing MoveTo destination Blocked(LOD2_MoveTargetMissing)"),
		LOD2MissingAgent->GetHighestPriorityOpenTask(MissingMoveSnap)
		&& MissingMoveSnap.Status == EEGA_AgentTaskStatus::Blocked
		&& MissingMoveSnap.BlockedReason.Contains(TEXT("LOD2_MoveTargetMissing")));
	TestEqual(TEXT("P1-1: Missing MoveTo destination emitted ZERO VisitLocation receipts"),
		MissingMoveVisitReceiptCount, 0);

	// 6E [P2-1 / P2-2]: Out-of-sight world_locate_entity ignores max_distance_cm oracle;
	// RestoreTasksFromSaveGame clears stale ActionPlanQueue & bIsAwaitingDeliberation.
	UEGA_AgentComponent* LocateTargetAgent = nullptr;
	AActor* LocateTargetActor = Rig.SpawnAgentActor(TEXT("NPC_V5_LocateTarget"), LocateTargetAgent, FVector(3500.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("P2-1: Spawned distant LocateTargetActor at 3500cm"), LocateTargetActor);

	const FEGA_ToolExecutionOutcome SmallMaxDistLocate = Rig.ToolsetReg->ExecuteToolCall(
		GuardCtx,
		TEXT("world_locate_entity"),
		TEXT("{\"entity_query\":\"NPC_V5_LocateTarget\",\"max_distance_cm\":200}"));
	TestTrue(TEXT("P2-1: Out-of-sight world_locate_entity succeeded with small max_distance_cm=200"),
		SmallMaxDistLocate.bSuccess);
	TestTrue(TEXT("P2-1: Out-of-sight target NOT dropped by live-distance oracle"),
		SmallMaxDistLocate.ResultJson.Contains(TEXT("NPC_V5_LocateTarget"))
		&& SmallMaxDistLocate.ResultJson.Contains(TEXT("\"within_sensory_sight\":false")));
	TestFalse(TEXT("P2-1: Out-of-sight locate still conceals live distance_cm"),
		SmallMaxDistLocate.ResultJson.Contains(TEXT("\"distance_cm\"")));

	FEGA_QueuedActionPlan StalePlan;
	StalePlan.PlanId = FGuid::NewGuid();
	StalePlan.ActionName = TEXT("Plan_V5_StaleQueue");
	FEGA_ActionStep StaleStep;
	StaleStep.StepType = EEGA_ActionStepType::MoveTo;
	StaleStep.TargetActorId = TEXT("SO_V5_MasterForge");
	StalePlan.Steps.Add(StaleStep);
	TestTrue(TEXT("P2-2: Enqueued stale action plan"),
		GuardAgent->EnqueueActionPlan(StalePlan, /*bSendStateTreeEvent=*/false));
	GuardAgent->SetAwaitingDeliberation(true, TEXT("StaleDeliberation"));
	TestNotNull(TEXT("P2-2: Active action plan present before RestoreTasksFromSaveGame"),
		GuardAgent->GetActiveActionPlan());
	TestTrue(TEXT("P2-2: AwaitingDeliberation active before RestoreTasksFromSaveGame"),
		GuardAgent->IsAwaitingDeliberation());

	GuardAgent->RestoreTasksFromSaveGame(TArray<FEGA_AgentTask>());
	TestNull(TEXT("P2-2: RestoreTasksFromSaveGame cleared stale ActionPlanQueue"),
		GuardAgent->GetActiveActionPlan());
	TestFalse(TEXT("P2-2: RestoreTasksFromSaveGame cleared stale bIsAwaitingDeliberation"),
		GuardAgent->IsAwaitingDeliberation());

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 7: EGA v5.0.2 Post-Codex Security & Continuity Invariants (P0-1, P0-6, P0-7, P0-8, P1-9/10)
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V5_V502PostCodexInvariantsTest,
	"EmbodiedGameAgent.V5.Hardening.V502PostCodexInvariants",
	EGA_V5EmergenceTestUtils::TestFlags)

bool FEGA_V5_V502PostCodexInvariantsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace EGA_V5EmergenceTestUtils;

	FEGA_ScopedV5TestRig Rig;
	TestTrue(TEXT("V502 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.ToolsetReg || !Rig.MemSub) return false;

	const double NowSimHours = Rig.HarnessSub->GetCurrentAuthoritativeSimTimeHours();

	// 7A [P0-1]: Directional player alias matching (concrete Player_1 never matches generic Player_Local or Player_2;
	// concrete Player_1 CAN match a legacy generic stored Player_Local record).
	FString Err;
	FGuid AuthId;

	FEGA_BilateralProposal ConcreteTargetProp;
	ConcreteTargetProp.Kind = EEGA_ProposalKind::FacilityAccess;
	ConcreteTargetProp.ProposerEntityId = TEXT("NPC_V502_Smith");
	ConcreteTargetProp.TargetEntityId = TEXT("Player_1");
	ConcreteTargetProp.TargetStationOrObjectId = TEXT("SO_V502_Bench");
	ConcreteTargetProp.OfferGold = 5;
	ConcreteTargetProp.TermsSummary = TEXT("Concrete Player_1 proposal");
	TestTrue(TEXT("P0-1: Submitted concrete Player_1 proposal"),
		Rig.HarnessSub->SubmitCommitmentProposal(ConcreteTargetProp, Err));
	TestFalse(TEXT("P0-1: Generic Player_Local caller CANNOT accept concrete Player_1 proposal"),
		Rig.HarnessSub->RespondToCommitmentProposal(ConcreteTargetProp.ProposalId, TEXT("Player_Local"), EEGA_ProposalStatus::Accepted, TEXT(""), AuthId, Err));
	TestFalse(TEXT("P0-1: Concrete Player_2 caller CANNOT accept concrete Player_1 proposal"),
		Rig.HarnessSub->RespondToCommitmentProposal(ConcreteTargetProp.ProposalId, TEXT("Player_2"), EEGA_ProposalStatus::Accepted, TEXT(""), AuthId, Err));
	TestTrue(TEXT("P0-1: Concrete Player_1 caller CAN accept concrete Player_1 proposal"),
		Rig.HarnessSub->RespondToCommitmentProposal(ConcreteTargetProp.ProposalId, TEXT("Player_1"), EEGA_ProposalStatus::Accepted, TEXT(""), AuthId, Err));

	FEGA_BilateralProposal ConcreteGrantProp;
	ConcreteGrantProp.Kind = EEGA_ProposalKind::FacilityAccess;
	ConcreteGrantProp.ProposerEntityId = TEXT("Player_1");
	ConcreteGrantProp.TargetEntityId = TEXT("NPC_V502_Smith");
	ConcreteGrantProp.TargetStationOrObjectId = TEXT("SO_V502_Bench");
	ConcreteGrantProp.OfferGold = 5;
	ConcreteGrantProp.AuthorizationDurationSimHours = 4.0f;
	ConcreteGrantProp.TermsSummary = TEXT("Concrete Player_1 station grant");
	TestTrue(TEXT("P0-1: Submitted concrete Player_1 station grant"),
		Rig.HarnessSub->SubmitCommitmentProposal(ConcreteGrantProp, Err));
	TestTrue(TEXT("P0-1: Smith accepted concrete Player_1 station grant"),
		Rig.HarnessSub->RespondToCommitmentProposal(ConcreteGrantProp.ProposalId, TEXT("NPC_V502_Smith"), EEGA_ProposalStatus::Accepted, TEXT(""), AuthId, Err));
	TestFalse(TEXT("P0-1: Generic Player_Local caller CANNOT satisfy concrete Player_1 grant"),
		Rig.HarnessSub->HasActiveStandingAuthorization(TEXT("Player_Local"), TEXT("NPC_V502_Smith"), TEXT("SO_V502_Bench"), TEXT("use"), NowSimHours));
	TestFalse(TEXT("P0-1: Concrete Player_2 caller CANNOT satisfy concrete Player_1 grant"),
		Rig.HarnessSub->HasActiveStandingAuthorization(TEXT("Player_2"), TEXT("NPC_V502_Smith"), TEXT("SO_V502_Bench"), TEXT("use"), NowSimHours));
	TestTrue(TEXT("P0-1: Concrete Player_1 caller satisfies concrete Player_1 grant"),
		Rig.HarnessSub->HasActiveStandingAuthorization(TEXT("Player_1"), TEXT("NPC_V502_Smith"), TEXT("SO_V502_Bench"), TEXT("use"), NowSimHours));

	FEGA_BilateralProposal LegacyStoredProp;
	LegacyStoredProp.Kind = EEGA_ProposalKind::FacilityAccess;
	LegacyStoredProp.ProposerEntityId = TEXT("NPC_V502_Smith");
	LegacyStoredProp.TargetEntityId = TEXT("Player_Local");
	LegacyStoredProp.TargetStationOrObjectId = TEXT("SO_V502_LegacyBench");
	LegacyStoredProp.OfferGold = 4;
	LegacyStoredProp.TermsSummary = TEXT("Legacy generic Player_Local proposal");
	TestTrue(TEXT("P0-1: Submitted legacy generic Player_Local proposal"),
		Rig.HarnessSub->SubmitCommitmentProposal(LegacyStoredProp, Err));
	TestTrue(TEXT("P0-1: Concrete Player_1 caller CAN accept legacy generic stored Player_Local proposal"),
		Rig.HarnessSub->RespondToCommitmentProposal(LegacyStoredProp.ProposalId, TEXT("Player_1"), EEGA_ProposalStatus::Accepted, TEXT(""), AuthId, Err));

	FEGA_BilateralProposal LegacyGrantProp;
	LegacyGrantProp.Kind = EEGA_ProposalKind::FacilityAccess;
	LegacyGrantProp.ProposerEntityId = TEXT("Player_Local");
	LegacyGrantProp.TargetEntityId = TEXT("NPC_V502_Smith");
	LegacyGrantProp.TargetStationOrObjectId = TEXT("SO_V502_LegacyBench");
	LegacyGrantProp.OfferGold = 4;
	LegacyGrantProp.AuthorizationDurationSimHours = 4.0f;
	LegacyGrantProp.TermsSummary = TEXT("Legacy generic Player_Local station grant");
	TestTrue(TEXT("P0-1: Submitted legacy generic station grant"),
		Rig.HarnessSub->SubmitCommitmentProposal(LegacyGrantProp, Err));
	TestTrue(TEXT("P0-1: Smith accepted legacy generic station grant"),
		Rig.HarnessSub->RespondToCommitmentProposal(LegacyGrantProp.ProposalId, TEXT("NPC_V502_Smith"), EEGA_ProposalStatus::Accepted, TEXT(""), AuthId, Err));
	TestTrue(TEXT("P0-1: Concrete Player_1 caller satisfies legacy generic stored Player_Local grant"),
		Rig.HarnessSub->HasActiveStandingAuthorization(TEXT("Player_1"), TEXT("NPC_V502_Smith"), TEXT("SO_V502_LegacyBench"), TEXT("use"), NowSimHours));

	// 7B [P0-6]: One EmitWorldActionReceipt settles AT MOST ONE matching accepted proposal,
	// and Player_1 receipt MUST NOT satisfy a Player_10 delivery predicate (no substring collision).
	UEGA_AgentComponent* CourierAgent = nullptr;
	AActor* CourierActor = Rig.SpawnAgentActor(TEXT("NPC_V502_Courier"), CourierAgent, FVector(0.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("P0-6: Spawned CourierActor"), CourierActor);
	if (!CourierAgent) return false;

	auto SubmitAndAcceptBreadBarter = [&](const FString& Terms) -> FGuid
	{
		FEGA_BilateralProposal P;
		P.Kind = EEGA_ProposalKind::PrivateBarter;
		P.ProposerEntityId = TEXT("NPC_V502_Courier");
		P.TargetEntityId = TEXT("NPC_V502_Buyer");
		P.OfferItemOrTag = TEXT("GameItems.Food.Bread");
		P.OfferQuantity = 1;
		P.RequestGold = 15;
		P.TermsSummary = Terms;
		FString LocalErr;
		FGuid LocalAuth;
		if (!Rig.HarnessSub->SubmitCommitmentProposal(P, LocalErr)) return FGuid();
		if (!Rig.HarnessSub->RespondToCommitmentProposal(P.ProposalId, TEXT("NPC_V502_Buyer"), EEGA_ProposalStatus::Accepted, TEXT(""), LocalAuth, LocalErr)) return FGuid();
		return P.ProposalId;
	};

	const FGuid BarterId1 = SubmitAndAcceptBreadBarter(TEXT("Bread delivery #1"));
	const FGuid BarterId2 = SubmitAndAcceptBreadBarter(TEXT("Bread delivery #2"));
	TestTrue(TEXT("P0-6: Both identical accepted barter proposals created"), BarterId1.IsValid() && BarterId2.IsValid());

	FEGA_WorldActionReceipt SingleBreadReceipt;
	SingleBreadReceipt.Kind = EEGA_WorldReceiptKind::DeliverItem;
	SingleBreadReceipt.ActorEntityId = TEXT("NPC_V502_Courier");
	SingleBreadReceipt.CounterpartyEntityId = TEXT("NPC_V502_Buyer");
	SingleBreadReceipt.ObjectOrItemId = TEXT("GameItems.Food.Bread");
	SingleBreadReceipt.Quantity = 1;
	SingleBreadReceipt.SimTimeHours = NowSimHours;
	TestTrue(TEXT("P0-6: Emitted single DeliverItem receipt"), Rig.HarnessSub->EmitWorldActionReceipt(SingleBreadReceipt));

	FEGA_BilateralProposal SnapBarter1;
	FEGA_BilateralProposal SnapBarter2;
	TestTrue(TEXT("P0-6: Found both barter proposals"),
		Rig.HarnessSub->FindCommitmentProposalById(BarterId1, SnapBarter1)
		&& Rig.HarnessSub->FindCommitmentProposalById(BarterId2, SnapBarter2));
	const int32 FulfilledCount =
		(SnapBarter1.Status == EEGA_ProposalStatus::Fulfilled ? 1 : 0)
		+ (SnapBarter2.Status == EEGA_ProposalStatus::Fulfilled ? 1 : 0);
	const int32 StillAcceptedCount =
		(SnapBarter1.Status == EEGA_ProposalStatus::Accepted ? 1 : 0)
		+ (SnapBarter2.Status == EEGA_ProposalStatus::Accepted ? 1 : 0);
	TestEqual(TEXT("P0-6: Single receipt settled AT MOST ONE proposal (FulfilledCount == 1)"), FulfilledCount, 1);
	TestEqual(TEXT("P0-6: Second identical proposal remained Accepted (StillAcceptedCount == 1)"), StillAcceptedCount, 1);

	FEGA_AgentTask Player10Task;
	Player10Task.TaskId = TEXT("Task_V502_DeliverPlayer10");
	Player10Task.Title = TEXT("Deliver bread strictly to Player_10");
	Player10Task.PrincipalEntityId = TEXT("Player_10");
	Player10Task.Status = EEGA_AgentTaskStatus::InProgress;
	Player10Task.CompletionPredicate.Kind = EEGA_CompletionPredicateKind::DeliverItem;
	Player10Task.CompletionPredicate.TargetEntityId = TEXT("Player_10");
	Player10Task.CompletionPredicate.SubjectItemOrTag = TEXT("GameItems.Food.Bread");
	Player10Task.CompletionPredicate.RequiredQuantity = 1;
	TestTrue(TEXT("P0-6: Created Player_10 delivery task"), CourierAgent->CreateOrUpdateAgentTask(Player10Task));

	FEGA_WorldActionReceipt Player1Receipt;
	Player1Receipt.Kind = EEGA_WorldReceiptKind::DeliverItem;
	Player1Receipt.ActorEntityId = TEXT("NPC_V502_Courier");
	Player1Receipt.CounterpartyEntityId = TEXT("Player_1");
	Player1Receipt.ObjectOrItemId = TEXT("GameItems.Food.Bread");
	Player1Receipt.Quantity = 1;
	Player1Receipt.SimTimeHours = NowSimHours;
	TestTrue(TEXT("P0-6: Emitted Player_1 delivery receipt"), Rig.HarnessSub->EmitWorldActionReceipt(Player1Receipt));

	FEGA_AgentTask Player10Snap;
	TestTrue(TEXT("P0-6: Player_1 receipt MUST NOT satisfy Player_10 delivery predicate"),
		CourierAgent->GetHighestPriorityOpenTask(Player10Snap)
		&& Player10Snap.TaskId == TEXT("Task_V502_DeliverPlayer10")
		&& Player10Snap.CompletionPredicate.FulfilledQuantity == 0);

	FEGA_WorldActionReceipt Player10Receipt = Player1Receipt;
	Player10Receipt.ReceiptId = FGuid();
	Player10Receipt.CounterpartyEntityId = TEXT("Player_10");
	TestTrue(TEXT("P0-6: Emitted exact Player_10 delivery receipt"), Rig.HarnessSub->EmitWorldActionReceipt(Player10Receipt));
	TestFalse(TEXT("P0-6: Exact Player_10 delivery receipt completed Player_10 task"), CourierAgent->HasOpenAgentTasks());

	// 7C [P0-7]: Terminal task resurrection blocked in BOTH CompleteOrAbandonAgentTask and task_complete_or_abandon,
	// even when CompletionPredicate.Kind == None.
	FEGA_ToolCallContext CourierCtx;
	CourierCtx.World = Rig.TestWorld;
	CourierCtx.CallerNPCId = TEXT("NPC_V502_Courier");
	CourierCtx.CallerActor = CourierActor;
	CourierCtx.BrainMode = EEGA_BrainMode::Interactive;

	FEGA_AgentTask FailedTask;
	FailedTask.TaskId = TEXT("Task_V502_FailedNoPred");
	FailedTask.Title = TEXT("Predicate-less task that fails");
	FailedTask.Status = EEGA_AgentTaskStatus::InProgress;
	FailedTask.CompletionPredicate.Kind = EEGA_CompletionPredicateKind::None;
	TestTrue(TEXT("P0-7: Created predicate-less task (Failed test)"), CourierAgent->CreateOrUpdateAgentTask(FailedTask));
	TestTrue(TEXT("P0-7: Marked task Failed"),
		CourierAgent->CompleteOrAbandonAgentTask(TEXT("Task_V502_FailedNoPred"), EEGA_AgentTaskStatus::Failed, TEXT("Failed first")));
	TestFalse(TEXT("P0-7: Direct CompleteOrAbandonAgentTask(Completed) rejects Failed resurrection"),
		CourierAgent->CompleteOrAbandonAgentTask(TEXT("Task_V502_FailedNoPred"), EEGA_AgentTaskStatus::Completed, TEXT("Try resurrect")));
	const FEGA_ToolExecutionOutcome FailedToolResurrect = Rig.ToolsetReg->ExecuteToolCall(
		CourierCtx,
		TEXT("task_complete_or_abandon"),
		TEXT("{\"task_id\":\"Task_V502_FailedNoPred\",\"status\":\"Completed\"}"));
	TestFalse(TEXT("P0-7: task_complete_or_abandon(Completed) rejects Failed resurrection"), FailedToolResurrect.bSuccess);
	TestEqual(TEXT("P0-7: Failed resurrection ErrorCode == TaskAlreadyTerminal"), FailedToolResurrect.ErrorCode, TEXT("TaskAlreadyTerminal"));

	FEGA_AgentTask AbandonedTask;
	AbandonedTask.TaskId = TEXT("Task_V502_AbandonedNoPred");
	AbandonedTask.Title = TEXT("Predicate-less task that is abandoned");
	AbandonedTask.Status = EEGA_AgentTaskStatus::InProgress;
	AbandonedTask.CompletionPredicate.Kind = EEGA_CompletionPredicateKind::None;
	TestTrue(TEXT("P0-7: Created predicate-less task (Abandoned test)"), CourierAgent->CreateOrUpdateAgentTask(AbandonedTask));
	TestTrue(TEXT("P0-7: Marked task Abandoned"),
		CourierAgent->CompleteOrAbandonAgentTask(TEXT("Task_V502_AbandonedNoPred"), EEGA_AgentTaskStatus::Abandoned, TEXT("Abandoned first")));
	TestFalse(TEXT("P0-7: Direct CompleteOrAbandonAgentTask(Completed) rejects Abandoned resurrection"),
		CourierAgent->CompleteOrAbandonAgentTask(TEXT("Task_V502_AbandonedNoPred"), EEGA_AgentTaskStatus::Completed, TEXT("Try resurrect")));
	const FEGA_ToolExecutionOutcome AbandonedToolResurrect = Rig.ToolsetReg->ExecuteToolCall(
		CourierCtx,
		TEXT("task_complete_or_abandon"),
		TEXT("{\"task_id\":\"Task_V502_AbandonedNoPred\",\"status\":\"Completed\"}"));
	TestFalse(TEXT("P0-7: task_complete_or_abandon(Completed) rejects Abandoned resurrection"), AbandonedToolResurrect.bSuccess);
	TestEqual(TEXT("P0-7: Abandoned resurrection ErrorCode == TaskAlreadyTerminal"), AbandonedToolResurrect.ErrorCode, TEXT("TaskAlreadyTerminal"));

	// 7D [P0-8]: Counteroffer owner (LastCounteringEntityId) persists across SaveGame v3 Capture -> Restore.
	FEGA_BilateralProposal CounterProp;
	CounterProp.Kind = EEGA_ProposalKind::PrivateBarter;
	CounterProp.ProposerEntityId = TEXT("NPC_V502_PartyA");
	CounterProp.TargetEntityId = TEXT("NPC_V502_PartyB");
	CounterProp.OfferGold = 10;
	CounterProp.RequestItemOrTag = TEXT("GameItems.Food.Bread");
	CounterProp.RequestQuantity = 1;
	CounterProp.TermsSummary = TEXT("Initial 10g offer");
	TestTrue(TEXT("P0-8: PartyA submitted proposal to PartyB"),
		Rig.HarnessSub->SubmitCommitmentProposal(CounterProp, Err));
	TestTrue(TEXT("P0-8: PartyB countered proposal"),
		Rig.HarnessSub->RespondToCommitmentProposal(
			CounterProp.ProposalId, TEXT("NPC_V502_PartyB"), EEGA_ProposalStatus::Countered, TEXT("Counter: 18g"), AuthId, Err));

	FEGA_WorldSaveData CounterSaveData;
	TestTrue(TEXT("P0-8: Captured SaveGame v3 with countered proposal"),
		Rig.HarnessSub->CaptureWorldStateToSaveData(CounterSaveData));
	Rig.HarnessSub->ClearEpistemicContractRuntimeState();
	TestTrue(TEXT("P0-8: Restored SaveGame v3"),
		Rig.HarnessSub->RestoreWorldStateFromSaveData(CounterSaveData));

	TestFalse(TEXT("P0-8: PartyB CANNOT self-accept own counteroffer after Save/Reload"),
		Rig.HarnessSub->RespondToCommitmentProposal(
			CounterProp.ProposalId, TEXT("NPC_V502_PartyB"), EEGA_ProposalStatus::Accepted, TEXT(""), AuthId, Err));
	TestTrue(TEXT("P0-8: PartyA CAN accept PartyB's counteroffer after Save/Reload"),
		Rig.HarnessSub->RespondToCommitmentProposal(
			CounterProp.ProposalId, TEXT("NPC_V502_PartyA"), EEGA_ProposalStatus::Accepted, TEXT(""), AuthId, Err));

	// 7E [P1-9/10]: Unsupported LOD2 substep (SpeakToPeer) marks task Blocked instead of silently succeeding.
	UEGA_AgentComponent* LOD2SpeakAgent = nullptr;
	AActor* LOD2SpeakActor = Rig.SpawnAgentActor(TEXT("NPC_V502_LOD2Speak"), LOD2SpeakAgent, FVector(0.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("P1-9/10: Spawned LOD2SpeakActor"), LOD2SpeakActor);
	if (!LOD2SpeakAgent) return false;
	Rig.HarnessSub->RegisterNPCSpatialState(TEXT("NPC_V502_LOD2Speak"), FVector::ZeroVector, false);

	FEGA_AgentTask LOD2SpeakTask;
	LOD2SpeakTask.TaskId = TEXT("Task_V502_LOD2SpeakPeer");
	LOD2SpeakTask.Title = TEXT("Discuss rumor with buyer");
	LOD2SpeakTask.Status = EEGA_AgentTaskStatus::InProgress;
	FEGA_TaskSubStep SpeakStep;
	SpeakStep.StepId = TEXT("lod2_speak_peer");
	SpeakStep.StepKind = EEGA_ActionStepKind::SpeakToPeer;
	SpeakStep.TargetId = TEXT("NPC_V502_Buyer");
	SpeakStep.Status = EEGA_TaskSubStepStatus::Active;
	LOD2SpeakTask.SubSteps.Add(SpeakStep);
	TestTrue(TEXT("P1-9/10: Created LOD2 SpeakToPeer task"), LOD2SpeakAgent->CreateOrUpdateAgentTask(LOD2SpeakTask));

	const int32 SpeakStepped = Rig.HarnessSub->TickLOD2SymbolicTaskStepper(0.25f);
	TestTrue(TEXT("P1-9/10: LOD2 stepper processed SpeakToPeer substep"), SpeakStepped >= 1);
	FEGA_AgentTask LOD2SpeakSnap;
	TestTrue(TEXT("P1-9/10: Unsupported LOD2 SpeakToPeer marked Blocked(LOD2_RequiresActiveLODExecution)"),
		LOD2SpeakAgent->GetHighestPriorityOpenTask(LOD2SpeakSnap)
		&& LOD2SpeakSnap.Status == EEGA_AgentTaskStatus::Blocked
		&& LOD2SpeakSnap.BlockedReason.Contains(TEXT("LOD2_RequiresActiveLODExecution")));

	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
