// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "AI/EGA_MassCrowdRepresentation.h"
#include "AI/EGA_NPCAIController.h"
#include "AI/EGA_StateTreeTasks.h"
#include "AI/NavigationSystemBase.h"
#include "Actors/EGA_ProvingGroundsBuilder.h"
#include "Actors/EGA_TavernSandboxActors.h"
#include "Animation/EGA_NPCAnimInstance.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SensoryTranscriberComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Containers/Ticker.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/EGA_ProvingGroundsCharacter.h"
#include "Framework/EGA_ProvingGroundsPlayerController.h"
#include "Framework/EGA_SandboxArenaManager.h"
#include "GameFramework/WorldSettings.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AIPerceptionSystem.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_SovereigntyGateSolver.h"
#include "StateTree.h"
#include "Stubs/EGA_PortStubs.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Tickable.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"
#include "UObject/Package.h"

namespace EGA_StateTreeClosedLoopTestInternal
{
	static int32 GClosedLoopPIEInstanceCounter = 120;

	/** Pumps World actors, StateTree, Navigation, Core Ticker, and AIPerceptionSystem deterministically in headless tests. */
	static void PumpClosedLoopWorld(UWorld* World, int32 Steps, float DeltaSeconds = 0.05f)
	{
		if (!World || Steps <= 0) return;

		for (int32 StepIndex = 0; StepIndex < Steps; ++StepIndex)
		{
			++GFrameCounter;
			World->Tick(LEVELTICK_All, DeltaSeconds);
			FTSTicker::GetCoreTicker().Tick(DeltaSeconds);
			FTickableGameObject::TickObjects(World, LEVELTICK_All, false, DeltaSeconds);
			if (UAIPerceptionSystem* PerceptionSys = UAIPerceptionSystem::GetCurrent(World)) PerceptionSys->Tick(DeltaSeconds);
		}
	}

	/** Pumps World until `Predicate()` returns true or `MaxSteps` expires. */
	template <typename PredicateType>
	static bool PumpClosedLoopWorldUntil(UWorld* World, int32 MaxSteps, float DeltaSeconds, PredicateType&& Predicate)
	{
		if (Predicate()) return true;
		if (!World) return false;

		for (int32 StepIndex = 0; StepIndex < MaxSteps; ++StepIndex)
		{
			PumpClosedLoopWorld(World, 1, DeltaSeconds);
			if (Predicate()) return true;
		}
		return Predicate();
	}

	/** Returns true when `SkillName` appears inside `Tools`. */
	static bool HasToolNamed(const TArray<FEGA_MCPToolSignature>& Tools, const FString& ToolName)
	{
		for (const FEGA_MCPToolSignature& Sig : Tools)
		{
			if (Sig.ToolName.Equals(ToolName, ESearchCase::IgnoreCase)) return true;
		}
		return false;
	}

	/** Creates a valid 2-tool progressive Skill DataAsset for station enter/exit mount verification. */
	static UEGA_SkillDataAsset* CreateStationTestSkill(UObject* Outer, FName SuffixName, const FString& ExclusiveToolA, const FString& ExclusiveToolB)
	{
		UEGA_SkillDataAsset* Skill = NewObject<UEGA_SkillDataAsset>(Outer ? Outer : GetTransientPackage(), SuffixName);
		if (!Skill) return nullptr;

		Skill->SkillTag = EGA_Tags::Skill_Bartender;
		Skill->DisplayName = FText::FromString(TEXT("Station Test Skill"));
		Skill->SOPInstruction = TEXT("Operate assigned counter station cleanly and polish bar mugs when idle.");

		FEGA_MCPToolSignature SigA;
		SigA.ToolName = ExclusiveToolA;
		SigA.Description = TEXT("Operate station tool A cleanly.");
		SigA.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_Trade;

		FEGA_MCPToolSignature SigB;
		SigB.ToolName = ExclusiveToolB;
		SigB.Description = TEXT("Operate station tool B cleanly.");
		SigB.IntentEventTag = EGA_Tags::StateTreeEvent_Intent_LeadWay;

		Skill->ToolSignatures = { SigA, SigB };
		return Skill;
	}

	/**
	 * Boots an isolated PIE-duplicated copy of `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds`
	 * with real RecastNavMesh, UAISystem / UAIPerceptionSystem, GameInstance subsystems, and ScenarioSimulator.
	 */
	struct FEGA_ClosedLoopProvingGroundsRig final
	{
		FEGA_ScopedSettingsOverrideGuard SettingsGuard;
		UWorld* PrevGWorld = nullptr;
		UGameInstance* GameInstance = nullptr;
		UPackage* TransientWorldPkg = nullptr;
		UWorld* PlayWorld = nullptr;

		UEGA_MemorySubsystem* MemorySub = nullptr;
		UEGA_HarnessWorldSubsystem* HarnessSub = nullptr;
		UEGA_InferencePoolSubsystem* PoolSub = nullptr;
		UEGA_MCPBridgeSubsystem* MCPBridgeSub = nullptr;

		AEGA_ProvingGroundsBuilder* Builder = nullptr;
		AEGA_SandboxArenaManager* Arena = nullptr;
		AEGA_ProvingGroundsPlayerController* PC = nullptr;
		AEGA_ProvingGroundsCharacter* PlayerChar = nullptr;

		AEGA_TavernNPCCharacter* Tom = nullptr;
		AEGA_TavernNPCCharacter* WitnessMara = nullptr;
		AEGA_TavernNPCCharacter* GuardRoderick = nullptr;
		AEGA_TavernNPCCharacter* BardFinn = nullptr;
		AEGA_TavernNPCCharacter* MerchantGarrick = nullptr;
		AEGA_SandboxLockableCellarDoor* CellarDoor = nullptr;
		AEGA_SandboxSmartObjectStation* TavernBarStation = nullptr;
		AEGA_SandboxSmartObjectStation* MerchantStation = nullptr;
		AEGA_SandboxSmartObjectStation* GuardStation = nullptr;
		AEGA_SandboxSensoryPropActor* CorpseProp = nullptr;

		bool bInitialized = false;

		FEGA_ClosedLoopProvingGroundsRig()
			: PrevGWorld(GWorld)
		{
			FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
			Config.CoreAndTier.ActiveTier = EEGA_HardwareTier::Tier1_Local4GB;
			Config.SensoryAndAntiAbuse.bEnableSymbolicPerception = true;
			Config.HarnessAndLorebook.bEnableProgressiveSkillMounting = true;
			Config.MemoryAndGossip.bEnableSQLiteWorkingMemory = true;
			Config.MemoryAndGossip.bEnableLazyMemoryConsolidation = true;
			Config.MemoryAndGossip.bEnableSleepRumination = true;
			Config.MemoryAndGossip.bEnableZeroComputeGossip = true;
			Config.MCPAndSovereignty.bEnableInMemoryMCPRouter = true;
			Config.MCPAndSovereignty.bEnableSovereigntyGate = true;
			Config.EmbodimentAndLOD.bEnableAudioToVisemeLipSync = true;
			Config.EmbodimentAndLOD.bEnableUpperFaceMicroExpression = true;
			Config.EmbodimentAndLOD.bEnableChooserGestureBlend = true;
			Config.EmbodimentAndLOD.LOD2MaxDistanceCm = 6000.0f;
			UEGA_DeveloperSettings::SetRuntimeConfigOverride(Config);

			if (!GEngine) return;

			GameInstance = NewObject<UGameInstance>(GEngine);
			if (!GameInstance) return;
			GameInstance->AddToRoot();
			GameInstance->InitializeStandalone();

			MemorySub = GameInstance->GetSubsystem<UEGA_MemorySubsystem>();
			PoolSub = GameInstance->GetSubsystem<UEGA_InferencePoolSubsystem>();
			if (MemorySub) MemorySub->StartIsolatedSession();

			UPackage* MapPackage = LoadPackage(nullptr, TEXT("/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds"), LOAD_None);
			UWorld* SourceWorld = MapPackage ? UWorld::FindWorldInPackage(MapPackage) : nullptr;
			if (!SourceWorld) return;

			const FString PkgName = FString::Printf(TEXT("/Temp/EGA_ClosedLoopPIE_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
			TransientWorldPkg = CreatePackage(*PkgName);
			if (!TransientWorldPkg) return;
			TransientWorldPkg->AddToRoot();

			FObjectDuplicationParameters DupParams = InitStaticDuplicateObjectParams(
				SourceWorld,
				TransientWorldPkg,
				SourceWorld->GetFName(),
				RF_AllFlags & ~RF_Standalone,
				SourceWorld->GetClass(),
				EDuplicateMode::PIE);
			DupParams.PortFlags = PPF_DuplicateForPIE;
			PlayWorld = Cast<UWorld>(StaticDuplicateObjectEx(DupParams));
			if (!PlayWorld) return;
			PlayWorld->StreamingLevelsPrefix = UWorld::BuildPIEPackagePrefix(++GClosedLoopPIEInstanceCounter);
			PlayWorld->ClearFlags(RF_Standalone);

			PlayWorld->WorldType = EWorldType::Game;
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.SetCurrentWorld(PlayWorld);
			WorldContext.OwningGameInstance = GameInstance;
			PlayWorld->SetGameInstance(GameInstance);

			PlayWorld->InitWorld(UWorld::InitializationValues()
				.AllowAudioPlayback(false)
				.CreatePhysicsScene(true)
				.RequiresHitProxies(false)
				.CreateNavigation(false)
				.CreateAISystem(true)
				.ShouldSimulatePhysics(false)
				.EnableTraceCollision(true));

			GWorld = PlayWorld;
			PlayWorld->SetGameMode(FURL());
			PlayWorld->InitializeActorsForPlay(FURL());
			FNavigationSystem::AddNavigationSystemToWorld(
				*PlayWorld,
				FNavigationSystemRunMode::GameMode,
				PlayWorld->GetWorldSettings() ? PlayWorld->GetWorldSettings()->GetNavigationSystemConfig() : nullptr,
				true,
				false);
			PlayWorld->BeginPlay();
			if (MemorySub)
			{
				MemorySub->CloseSession();
				MemorySub->StartIsolatedSession();
			}
			HarnessSub = PlayWorld->GetSubsystem<UEGA_HarnessWorldSubsystem>();
			MCPBridgeSub = PlayWorld->GetSubsystem<UEGA_MCPBridgeSubsystem>();

			for (TActorIterator<AEGA_ProvingGroundsBuilder> It(PlayWorld); It; ++It)
			{
				Builder = *It;
				break;
			}

			Arena = AEGA_SandboxArenaManager::Get(PlayWorld);
			if (Arena && Builder) Arena->BindToProvingGroundsBuilder(Builder);

			for (TActorIterator<AEGA_ProvingGroundsPlayerController> It(PlayWorld); It; ++It)
			{
				PC = *It;
				break;
			}
			for (TActorIterator<AEGA_ProvingGroundsCharacter> It(PlayWorld); It; ++It)
			{
				PlayerChar = *It;
				break;
			}

			if (!PC)
			{
				FActorSpawnParameters PCSpawnParams;
				PCSpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				PC = PlayWorld->SpawnActor<AEGA_ProvingGroundsPlayerController>(FVector::ZeroVector, FRotator::ZeroRotator, PCSpawnParams);
			}
			if (!PlayerChar)
			{
				const FVector SpawnLoc = Builder ? (Builder->GetActorLocation() + FVector(-200.0f, 0.0f, 120.0f)) : FVector(-200.0f, 0.0f, 120.0f);
				FActorSpawnParameters CharSpawnParams;
				CharSpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				PlayerChar = PlayWorld->SpawnActor<AEGA_ProvingGroundsCharacter>(SpawnLoc, FRotator::ZeroRotator, CharSpawnParams);
			}
			if (PC && PlayerChar && PC->GetPawn() != PlayerChar) PC->Possess(PlayerChar);

			if (Arena)
			{
				Tom = Arena->InnkeeperNPC;
				WitnessMara = Arena->WitnessNPC;
				GuardRoderick = Arena->GuardDiscovererNPC;
				BardFinn = Arena->RumorCarrierNPC;
				MerchantGarrick = Arena->MerchantGarrickNPC;
				CellarDoor = Arena->CellarDoor;
				TavernBarStation = Arena->TavernBarStation;
				Arena->SwitchActiveLLMBackendMode(EEGA_ShowcaseBackendMode::ScenarioSimulator);
			}
			if (Builder)
			{
				if (!BardFinn) BardFinn = Builder->GetBardFinnNPC();
				MerchantStation = Builder->GetMerchantBoothStation();
				GuardStation = Builder->GetGuardDeskStation();
			}

			for (TActorIterator<AEGA_TavernNPCCharacter> It(PlayWorld); It; ++It)
			{
				AEGA_TavernNPCCharacter* NPC = *It;
				if (!IsValid(NPC)) continue;
				const FName NPCId = NPC->GetAgentComponent() ? NPC->GetAgentComponent()->ResolveEffectiveNPCId() : NAME_None;
				if (!Tom && NPCId == TEXT("NPC_InnkeeperTom")) Tom = NPC;
				if (!WitnessMara && NPCId == TEXT("NPC_WitnessMara")) WitnessMara = NPC;
				if (!GuardRoderick && NPCId == TEXT("NPC_GuardRoderick")) GuardRoderick = NPC;
				if (!BardFinn && NPCId == TEXT("NPC_BardFinn")) BardFinn = NPC;
				if (!MerchantGarrick && NPCId == TEXT("NPC_MerchantGarrick")) MerchantGarrick = NPC;
			}

			for (TActorIterator<AEGA_SandboxSensoryPropActor> It(PlayWorld); It; ++It)
			{
				CorpseProp = *It;
				break;
			}

			if (Tom && !Tom->HasActiveStateTree()) Tom->EnsureDefaultStateTreeLoadedAndBound();
			if (WitnessMara && !WitnessMara->HasActiveStateTree()) WitnessMara->EnsureDefaultStateTreeLoadedAndBound();
			if (GuardRoderick && !GuardRoderick->HasActiveStateTree()) GuardRoderick->EnsureDefaultStateTreeLoadedAndBound();
			if (BardFinn && !BardFinn->HasActiveStateTree()) BardFinn->EnsureDefaultStateTreeLoadedAndBound();
			if (MerchantGarrick && !MerchantGarrick->HasActiveStateTree()) MerchantGarrick->EnsureDefaultStateTreeLoadedAndBound();

			if (UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(PlayWorld))
			{
				if (!NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate))
				{
					NavSys->GetDefaultNavDataInstance(FNavigationSystem::Create);
					NavSys->Build();
				}
				PumpClosedLoopWorldUntil(PlayWorld, 120, 0.05f,
					[&]() { return !NavSys->IsNavigationBuildInProgress() && NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate) != nullptr; });
			}

			for (AEGA_TavernNPCCharacter* NPC : { Tom, WitnessMara, GuardRoderick, BardFinn, MerchantGarrick })
			{
				if (AEGA_NPCAIController* Ctrl = NPC ? Cast<AEGA_NPCAIController>(NPC->GetController()) : nullptr)
				{
					if (UStateTreeAIComponent* STComp = Ctrl->GetStateTreeAIComponent()) STComp->RestartLogic();
				}
			}

			PumpClosedLoopWorld(PlayWorld, 2, 0.05f);
			bInitialized = (PlayWorld != nullptr && Arena != nullptr && PC != nullptr && PlayerChar != nullptr
				&& Tom != nullptr && WitnessMara != nullptr && GuardRoderick != nullptr && CellarDoor != nullptr);
		}

		~FEGA_ClosedLoopProvingGroundsRig()
		{
			if (MemorySub) MemorySub->CloseSession();

			if (PlayWorld)
			{
				PlayWorld->EndPlay(EEndPlayReason::Quit);
				if (GEngine) GEngine->DestroyWorldContext(PlayWorld);
				PlayWorld->DestroyWorld(false);
				PlayWorld = nullptr;
			}

			if (GameInstance)
			{
				GameInstance->Shutdown();
				GameInstance->RemoveFromRoot();
				GameInstance = nullptr;
			}

			if (TransientWorldPkg)
			{
				TransientWorldPkg->RemoveFromRoot();
				TransientWorldPkg = nullptr;
			}

			GWorld = PrevGWorld;
		}
	};
}

// ================================================================================================
// 1. Bidirectional Pawn <-> AEGA_NPCAIController (UStateTreeAIComponent) & Brain Eval
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_StateTreeBidirectionalPawnControllerAndEvalTest,
	"EmbodiedGameAgent.StateTreeClosedLoop.BidirectionalPawnControllerAndEval",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_StateTreeBidirectionalPawnControllerAndEvalTest::RunTest(const FString& Parameters)
{
	UStateTree* MasterTree = LoadObject<UStateTree>(nullptr, TEXT("/EmbodiedGameAgent/AI/ST_EGA_NPCMaster.ST_EGA_NPCMaster"));
	TestNotNull(TEXT("ST_EGA_NPCMaster asset loads cleanly"), MasterTree);
	if (!MasterTree) return false;

	EGA_StateTreeClosedLoopTestInternal::FEGA_ClosedLoopProvingGroundsRig Rig;
	TestTrue(TEXT("L_EGA_ProvingGrounds closed-loop rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	UEGA_AgentComponent* TomAgent = Rig.Tom->GetAgentComponent();
	TestNotNull(TEXT("Tom has UEGA_AgentComponent"), TomAgent);
	AEGA_NPCAIController* TomCtrl = Cast<AEGA_NPCAIController>(Rig.Tom->GetController());
	TestNotNull(TEXT("Tom is possessed by AEGA_NPCAIController"), TomCtrl);
	if (!TomAgent || !TomCtrl) return false;

	UStateTreeAIComponent* StateTreeAIComp = TomCtrl->GetStateTreeAIComponent();
	TestNotNull(TEXT("AEGA_NPCAIController exposes UStateTreeAIComponent"), StateTreeAIComp);
	TestEqual(TEXT("Pawn AgentComponent resolves Controller UStateTreeAIComponent bidirectionally"),
		static_cast<UStateTreeComponent*>(TomAgent->ResolveStateTreeComponent()),
		static_cast<UStateTreeComponent*>(StateTreeAIComp));
	TestTrue(TEXT("Tom reports active running StateTree"), Rig.Tom->HasActiveStateTree());
	TestTrue(TEXT("TomCtrl confirms StateTree is running"), TomCtrl->IsStateTreeRunning());

	// Release transient work posture (preserving Job/Shift assignment) & restart StateTree so Controller->Pawn
	// live Work_OccupyStation resolution executes cleanly from entry.
	if (Rig.TavernBarStation && Rig.TavernBarStation->IsOccupied()) Rig.TavernBarStation->EndWorkPosture(Rig.Tom);
	TomAgent->ClearActiveDialogueSession();
	StateTreeAIComp->RestartLogic();

	const bool bOccupiedViaStateTree = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 80, 0.05f,
		[&]() { return Rig.TavernBarStation && Rig.TavernBarStation->IsOccupied() && Rig.TavernBarStation->GetCurrentOccupant() == Rig.Tom; });
	TestTrue(TEXT("Live UStateTreeAIComponent (Context Owner = AEGA_NPCAIController) resolves Pawn via ResolveOwnerOrContextActor and occupies TavernBarStation"),
		bOccupiedViaStateTree);

	FEGA_StateTreeEvaluator_AgentBrainBridgeInstanceData EvalData;
	const bool bEvalOk = FEGA_StateTreeEvaluator_AgentBrainBridge::EvaluateForActor(Rig.Tom, TEXT("Player_Default"), EvalData);
	TestTrue(TEXT("BrainBridge evaluator succeeds on Tom Pawn"), bEvalOk);
	TestEqual(TEXT("BrainBridge evaluator reflects assigned TavernBarStation"),
		EvalData.AssignedWorkStationActor.Get(), static_cast<AActor*>(Rig.TavernBarStation));
	TestEqual(TEXT("BrainBridge evaluator default goal is Goal_Idle"), EvalData.AutonomousGoalTag, EGA_Tags::Goal_Idle.GetTag());

	// Pawn -> Controller SendStateTreeEvent & intent consumption verification
	int32 DispatchedCount = 0;
	FGameplayTag DispatchedTag;
	FDelegateHandle DispatchHandle = TomAgent->OnStateTreeIntentDispatched.AddLambda(
		[&DispatchedCount, &DispatchedTag](FGameplayTag EventTag, const FInstancedStruct&)
		{
			++DispatchedCount;
			DispatchedTag = EventTag;
		});

	FEGA_NavigationOrActionIntentPayload DismissPayload;
	DismissPayload.NPCId = TEXT("NPC_InnkeeperTom");
	DismissPayload.TargetSubjectKey = TEXT("Player_Default");
	DismissPayload.ToolName = TEXT("Dismiss");
	TomAgent->DispatchIntentToStateTree(EGA_Tags::StateTreeEvent_Intent_Dismiss, MakeIntentPayloadInstanced(DismissPayload));

	TestEqual(TEXT("Pawn OnStateTreeIntentDispatched fired once"), DispatchedCount, 1);
	TestEqual(TEXT("Dispatched StateTree event tag matches Dismiss"), DispatchedTag, EGA_Tags::StateTreeEvent_Intent_Dismiss.GetTag());

	bool bEnteredDismissOrVacated = false;
	const bool bConsumedByStateTree = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 80, 0.05f,
		[&]()
		{
			if (!Rig.TavernBarStation || !Rig.TavernBarStation->IsOccupied()) bEnteredDismissOrVacated = true;
			for (const FName S : StateTreeAIComp->GetActiveStateNames())
			{
				if (S == TEXT("State_ExecuteActionPlan")) bEnteredDismissOrVacated = true;
			}
			return !TomAgent->HasExecutableActionPlan() && bEnteredDismissOrVacated;
		});
	TomAgent->OnStateTreeIntentDispatched.Remove(DispatchHandle);

	TestTrue(TEXT("Controller UStateTreeAIComponent consumed Pawn SendStateTreeEvent and exited WorkAtStation cleanly"), bConsumedByStateTree);
	return true;
}

// ================================================================================================
// 2. UAIPerceptionComponent Sight & Hearing -> TranscribeWitnessedEvent & Corpse Discovery
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_StateTreeAIPerceptionSightHearingAndDisguiseTest,
	"EmbodiedGameAgent.StateTreeClosedLoop.AIPerceptionSightHearingAndDisguise",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_StateTreeAIPerceptionSightHearingAndDisguiseTest::RunTest(const FString& Parameters)
{
	EGA_StateTreeClosedLoopTestInternal::FEGA_ClosedLoopProvingGroundsRig Rig;
	TestTrue(TEXT("L_EGA_ProvingGrounds closed-loop rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	AEGA_NPCAIController* MaraCtrl = Cast<AEGA_NPCAIController>(Rig.WitnessMara->GetController());
	AEGA_NPCAIController* RoderickCtrl = Cast<AEGA_NPCAIController>(Rig.GuardRoderick->GetController());
	TestNotNull(TEXT("WitnessMara has AEGA_NPCAIController"), MaraCtrl);
	TestNotNull(TEXT("GuardRoderick has AEGA_NPCAIController"), RoderickCtrl);
	if (!MaraCtrl || !RoderickCtrl) return false;

	UAIPerceptionComponent* MaraPerception = MaraCtrl->GetPerceptionComponent();
	UAIPerceptionComponent* RoderickPerception = RoderickCtrl->GetPerceptionComponent();
	TestNotNull(TEXT("WitnessMara has UAIPerceptionComponent"), MaraPerception);
	TestNotNull(TEXT("GuardRoderick has UAIPerceptionComponent"), RoderickPerception);
	TestNotNull(TEXT("PlayWorld has UAIPerceptionSystem"), UAIPerceptionSystem::GetCurrent(Rig.PlayWorld));
	if (!MaraPerception || !RoderickPerception) return false;

	UEGA_SensoryTranscriberComponent* MaraTranscriber = Rig.WitnessMara->GetSensoryTranscriberComponent();
	UEGA_SensoryTranscriberComponent* RoderickTranscriber = Rig.GuardRoderick->GetSensoryTranscriberComponent();
	TestNotNull(TEXT("WitnessMara has UEGA_SensoryTranscriberComponent"), MaraTranscriber);
	TestNotNull(TEXT("GuardRoderick has UEGA_SensoryTranscriberComponent"), RoderickTranscriber);
	if (!MaraTranscriber || !RoderickTranscriber) return false;

	const FName CanonicalPlayerId = Rig.PlayerChar->ResolvePerceivedIdentityKey(TEXT("Player"));

	// 2A) Sight + Disguise Anti-Omniscience (without calling F3 manual cheat!)
	// Keep Mara/Roderick stationary and sync AIController ControlRotation so sight cone faces target directly.
	MaraCtrl->StopStateTreeForLOD3(TEXT("IsolatePerceptionTest"));
	RoderickCtrl->StopStateTreeForLOD3(TEXT("IsolatePerceptionTest"));
	const FVector OpenAlleyBase(3680.0f, 2100.0f, 100.0f);
	Rig.WitnessMara->SetActorLocation(OpenAlleyBase);
	const FRotator FacingPlusY(0.0f, 90.0f, 0.0f);
	Rig.WitnessMara->SetActorRotation(FacingPlusY);
	MaraCtrl->SetControlRotation(FacingPlusY);
	const FVector MaraLoc = Rig.WitnessMara->GetActorLocation();
	const FVector MaraForward(0.0f, 1.0f, 0.0f);
	Rig.PlayerChar->SetActorLocation(MaraLoc - MaraForward * 3600.0f);
	EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorld(Rig.PlayWorld, 6, 0.05f);
	MaraTranscriber->ClearRecentPerceptionBuffer();

	Rig.PlayerChar->SetDisguiseEquipped(true);
	Rig.PlayerChar->BroadcastWitnessableVerbStimulus(EGA_Tags::Verb_Steal, 15.0f);
	Rig.PlayerChar->SetActorLocation(MaraLoc + MaraForward * 280.0f);
	Rig.PlayerChar->SetActorRotation((MaraLoc - Rig.PlayerChar->GetActorLocation()).Rotation());
	MaraPerception->RequestStimuliListenerUpdate();

	const bool bSawDisguisedSteal = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 60, 0.05f,
		[&]()
		{
			for (const FEGA_PhysicalEventAtom& Atom : MaraTranscriber->GetRecentPerceptionAtoms())
			{
				if (Atom.SourceType == EEGA_EpistemicSourceType::FirstHandWitnessed && Atom.VerbTag == EGA_Tags::Verb_Steal) return true;
			}
			return false;
		});
	TestTrue(TEXT("UAISense_Sight automatically triggers TranscribeWitnessedEvent for disguised Verb_Steal without F3 cheat"), bSawDisguisedSteal);

	bool bVerifiedConcealedIdentity = false;
	for (const FEGA_PhysicalEventAtom& Atom : MaraTranscriber->GetRecentPerceptionAtoms())
	{
		if (Atom.SourceType == EEGA_EpistemicSourceType::FirstHandWitnessed && Atom.VerbTag == EGA_Tags::Verb_Steal)
		{
			const bool bNotTruePlayerId = (Atom.InstigatorId != CanonicalPlayerId);
			const bool bDisguiseKey = Atom.InstigatorId.IsNone() || Atom.InstigatorId.ToString().StartsWith(TEXT("Disguised_"));
			bVerifiedConcealedIdentity = bNotTruePlayerId && bDisguiseKey && !Atom.InstigatorAppearanceTags.IsEmpty();
			break;
		}
	}
	TestTrue(TEXT("Anti-omniscience conceals true PlayerId behind Disguised_* signature when disguised"), bVerifiedConcealedIdentity);

	// 2B) Hearing + Undisguised Witnessing (behind WitnessMara outside sight cone, inside HearingRangeCm = 2800cm)
	MaraTranscriber->ClearRecentPerceptionBuffer();
	Rig.PlayerChar->SetDisguiseEquipped(false);
	const FVector BehindMaraLoc = MaraLoc - MaraForward * 500.0f;
	Rig.PlayerChar->SetActorLocation(BehindMaraLoc);
	EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorld(Rig.PlayWorld, 2, 0.05f);
	Rig.PlayerChar->BroadcastWitnessableVerbStimulus(EGA_Tags::Verb_Lockpick, 15.0f);

	const bool bHeardUndisguisedLockpick = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 60, 0.05f,
		[&]()
		{
			for (const FEGA_PhysicalEventAtom& Atom : MaraTranscriber->GetRecentPerceptionAtoms())
			{
				if (Atom.SourceType == EEGA_EpistemicSourceType::FirstHandWitnessed && Atom.VerbTag == EGA_Tags::Verb_Lockpick) return true;
			}
			return false;
		});
	TestTrue(TEXT("UAISense_Hearing automatically triggers TranscribeWitnessedEvent for Verb_Lockpick behind Mara"), bHeardUndisguisedLockpick);

	bool bVerifiedTrueIdentity = false;
	for (const FEGA_PhysicalEventAtom& Atom : MaraTranscriber->GetRecentPerceptionAtoms())
	{
		if (Atom.SourceType == EEGA_EpistemicSourceType::FirstHandWitnessed && Atom.VerbTag == EGA_Tags::Verb_Lockpick)
		{
			bVerifiedTrueIdentity = (Atom.InstigatorId == CanonicalPlayerId);
			break;
		}
	}
	TestTrue(TEXT("Undisguised hearing/witnessing attributes CanonicalPlayerId accurately"), bVerifiedTrueIdentity);
	Rig.PlayerChar->ClearActiveWitnessableVerbStimulus();

	// 2C) Corpse / Crime Scene Discovery via UAIPerceptionComponent without F3 manual cheat
	TestNotNull(TEXT("AlleyCorpseProp exists in L_EGA_ProvingGrounds"), Rig.CorpseProp);
	if (!Rig.CorpseProp) return false;

	RoderickTranscriber->ClearRecentPerceptionBuffer();
	const FVector RoderickSpot(3680.0f, 2320.0f, 100.0f);
	Rig.GuardRoderick->SetActorLocation(RoderickSpot);
	Rig.GuardRoderick->SetActorRotation(FRotator(0.0f, 90.0f, 0.0f));
	RoderickCtrl->SetControlRotation(FRotator(0.0f, 90.0f, 0.0f));
	const FVector RoderickForward(0.0f, 1.0f, 0.0f);
	Rig.CorpseProp->SetSensoryCueActive(false);
	Rig.CorpseProp->SetActorLocation(RoderickSpot - RoderickForward * 3600.0f);
	EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorld(Rig.PlayWorld, 4, 0.05f);

	Rig.CorpseProp->SetSensoryCueActive(true);
	Rig.CorpseProp->SetActorLocation(RoderickSpot + FVector(0.0f, 260.0f, -30.0f));
	RoderickPerception->RequestStimuliListenerUpdate();

	const bool bDiscoveredCorpse = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 60, 0.05f,
		[&]()
		{
			for (const FEGA_PhysicalEventAtom& Atom : RoderickTranscriber->GetRecentPerceptionAtoms())
			{
				if (Atom.SourceType == EEGA_EpistemicSourceType::CorpseOrSceneDiscovered) return true;
			}
			return false;
		});
	TestTrue(TEXT("GuardRoderick UAIPerceptionComponent automatically calls TranscribeDiscoveredCorpseOrScene without F3 cheat"), bDiscoveredCorpse);

	bool bVerifiedUnknownCulprit = false;
	for (const FEGA_PhysicalEventAtom& Atom : RoderickTranscriber->GetRecentPerceptionAtoms())
	{
		if (Atom.SourceType == EEGA_EpistemicSourceType::CorpseOrSceneDiscovered)
		{
			bVerifiedUnknownCulprit = Atom.InstigatorId.IsNone() && !Atom.TargetId.IsNone();
			break;
		}
	}
	TestTrue(TEXT("Corpse discovery records CorpseOrSceneDiscovered with NAME_None perpetrator (anti-omniscience)"), bVerifiedUnknownCulprit);
	return true;
}

// ================================================================================================
// 3. ST_EGA_NPCMaster CellarDoor Locked Failure (@Depth 0 + Proactive Speak) & Unlocked Success
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_StateTreeCellarDoorFailureAndSuccessLoopTest,
	"EmbodiedGameAgent.StateTreeClosedLoop.CellarDoorFailureAndSuccessLoop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_StateTreeCellarDoorFailureAndSuccessLoopTest::RunTest(const FString& Parameters)
{
	EGA_StateTreeClosedLoopTestInternal::FEGA_ClosedLoopProvingGroundsRig Rig;
	TestTrue(TEXT("L_EGA_ProvingGrounds closed-loop rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(Rig.PlayWorld);
	TestNotNull(TEXT("RecastNavMesh exists in duplicated L_EGA_ProvingGrounds"), NavSys ? NavSys->GetDefaultNavDataInstance() : nullptr);
	TestTrue(TEXT("Tom runs ST_EGA_NPCMaster"), Rig.Tom->HasActiveStateTree());

	UEGA_AgentComponent* TomAgent = Rig.Tom->GetAgentComponent();
	TestNotNull(TEXT("Tom AgentComponent valid"), TomAgent);
	if (!TomAgent || !NavSys || !NavSys->GetDefaultNavDataInstance()) return false;

	// Move Player near Tom for natural dialogue turn
	Rig.PlayerChar->SetActorLocation(Rig.Tom->GetActorLocation() + Rig.Tom->GetActorForwardVector() * 160.0f);
	EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorld(Rig.PlayWorld, 2, 0.05f);

	// 3A) Locked CellarDoor -> State_ExecuteActionPlan IEGA_WorldInteractablePort fails -> @Depth 0 + Proactive Speak + Return
	Rig.CellarDoor->SetCellarLocked(true);
	const int32 InitialRejections = Rig.CellarDoor->GetRejectedTraversalCount();
	int32 ProactiveSpeechCount = 0;
	FString LastDelegateDirective;
	FString LastDelegateSpeech;
	FDelegateHandle ProactiveHandle = TomAgent->OnProactiveSpeechTriggered.AddLambda(
		[&ProactiveSpeechCount, &LastDelegateDirective, &LastDelegateSpeech](FName, const FString& FailureDirective, const FString& SpokenText)
		{
			++ProactiveSpeechCount;
			LastDelegateDirective = FailureDirective;
			LastDelegateSpeech = SpokenText;
		});

	TestTrue(TEXT("Send Fetch_Ale utterance via PlayerController in ScenarioSimulator mode"),
		Rig.PC->SendUtteranceToSelectedNPC(TEXT("老板，请去后院酒窖给我取一桶招牌陈年麦酒！"), Rig.Tom));

	bool bSawPendingDepth0Failure = false;
	const bool bFailureClosedLoopCompleted = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 300, 0.05f,
		[&]()
		{
			if (Rig.HarnessSub->GetPendingActionFailureCount(TEXT("NPC_InnkeeperTom")) >= 1) bSawPendingDepth0Failure = true;
			return ProactiveSpeechCount >= 1
				&& !TomAgent->GetLastProactiveSpeechText().IsEmpty()
				&& (bSawPendingDepth0Failure || LastDelegateDirective.Contains(TEXT("Cellar_Door_Locked")));
		});
	TomAgent->OnProactiveSpeechTriggered.Remove(ProactiveHandle);

	TestTrue(TEXT("State_ExecuteActionPlan executed full locked IEGA_WorldInteractablePort failure loop"), bFailureClosedLoopCompleted);
	TestTrue(TEXT("Locked CellarDoor recorded physical rejection"), Rig.CellarDoor->GetRejectedTraversalCount() > InitialRejections);
	TestTrue(TEXT("@Depth 0 pending action failure queued/dispatched for NPC_InnkeeperTom"),
		bSawPendingDepth0Failure || Rig.HarnessSub->GetPendingActionFailureCount(TEXT("NPC_InnkeeperTom")) >= 1 || LastDelegateDirective.Contains(TEXT("Cellar_Door_Locked")));
	TestFalse(TEXT("Proactive NPC speech generated on failure"), TomAgent->GetLastProactiveSpeechText().IsEmpty());
	TestFalse(TEXT("OnProactiveSpeechTriggered emitted non-empty speech"), LastDelegateSpeech.IsEmpty());

	// 3B) Wait for ReturnToWorkStation -> re-occupy TavernBarStation -> unlock & traverse cleanly
	Rig.PC->EndActiveNPCDialogueSession();
	TomAgent->ClearActiveDialogueSession();
	const bool bReturnedToPost = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 240, 0.05f,
		[&]() { return Rig.TavernBarStation && Rig.TavernBarStation->IsOccupied() && Rig.TavernBarStation->GetCurrentOccupant() == Rig.Tom; });
	TestTrue(TEXT("Tom returned to TavernBarStation after locked-door failure and re-entered Work_OccupyStation"), bReturnedToPost);

	Rig.CellarDoor->SetCellarLocked(false);
	EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorld(Rig.PlayWorld, 6, 0.05f);
	const int32 InitialApprovals = Rig.CellarDoor->GetApprovedTraversalCount();

	TestTrue(TEXT("Send second Fetch_Ale utterance after unlocking CellarDoor"),
		Rig.PC->SendUtteranceToSelectedNPC(TEXT("酒窖门锁已经开了，请去取一桶招牌陈年麦酒。"), Rig.Tom));

	const bool bUnlockedDoorSucceeded = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 300, 0.05f,
		[&]() { return Rig.CellarDoor->GetApprovedTraversalCount() > InitialApprovals; });

	TestTrue(TEXT("Unlocked CellarDoor IEGA_WorldInteractablePort succeeded via ST_EGA_NPCMaster State_ExecuteActionPlan"), bUnlockedDoorSucceeded);
	return true;
}

// ================================================================================================
// 4. ST_EGA_NPCMaster AlertGuard Execution & 1.0 Eyewitness Gossip Transfer
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_StateTreeAlertGuardEyewitnessGossipTest,
	"EmbodiedGameAgent.StateTreeClosedLoop.AlertGuardEyewitnessGossipTransfer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_StateTreeAlertGuardEyewitnessGossipTest::RunTest(const FString& Parameters)
{
	EGA_StateTreeClosedLoopTestInternal::FEGA_ClosedLoopProvingGroundsRig Rig;
	TestTrue(TEXT("L_EGA_ProvingGrounds closed-loop rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	UEGA_AgentComponent* MaraAgent = Rig.WitnessMara->GetAgentComponent();
	UEGA_SensoryTranscriberComponent* MaraTranscriber = Rig.WitnessMara->GetSensoryTranscriberComponent();
	TestNotNull(TEXT("WitnessMara AgentComponent & SensoryTranscriber valid"), MaraAgent && MaraTranscriber ? MaraAgent : nullptr);
	if (!MaraAgent || !MaraTranscriber || !Rig.MemorySub) return false;

	const FString EyewitnessEventId = TEXT("Evt_ClosedLoop_AlertGuardMurder");
	EEGA_EpistemicVerdict Verdict = EEGA_EpistemicVerdict::BypassedByFeatureToggle;
	FEGA_PhysicalEventAtom RecordedAtom;
	const bool bRecorded = MaraTranscriber->TranscribeWitnessedEvent(
		TEXT("Player_Default"),
		FGameplayTagContainer(),
		FGameplayTagContainer(),
		EGA_Tags::Verb_LethalAttack,
		TEXT("NPC_VictimInnkeeper"),
		EGA_Tags::State_CorpseViolent,
		EGA_Tags::Location_AlleyBack,
		1,
		EyewitnessEventId,
		96.0f,
		&RecordedAtom,
		&Verdict);
	TestTrue(TEXT("WitnessMara recorded FirstHandWitnessed (1.0) eyewitness memory"), bRecorded);

	TArray<FEGA_EpisodicMemorySlot> PreGuardSlots;
	Rig.MemorySub->GetEpisodicMemories(TEXT("NPC_GuardRoderick"), PreGuardSlots);
	const bool bHadPre = PreGuardSlots.ContainsByPredicate([&](const FEGA_EpisodicMemorySlot& Slot) { return Slot.EventId == EyewitnessEventId; });
	TestFalse(TEXT("GuardRoderick does not hold eyewitness event prior to AlertGuard"), bHadPre);

	MaraAgent->ClearActiveDialogueSession();
	FEGA_NavigationOrActionIntentPayload AlertPayload;
	AlertPayload.NPCId = TEXT("NPC_WitnessMara");
	AlertPayload.TargetSubjectKey = TEXT("Player_Default");
	AlertPayload.ToolName = TEXT("AlertGuard");
	AlertPayload.ItemOrTargetId = TEXT("NPC_GuardRoderick");
	MaraAgent->DispatchIntentToStateTree(EGA_Tags::StateTreeEvent_Intent_AlertGuard, MakeIntentPayloadInstanced(AlertPayload));

	const bool bGuardReceivedGossip = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 360, 0.05f,
		[&]()
		{
			TArray<FEGA_EpisodicMemorySlot> GuardSlots;
			if (!Rig.MemorySub->GetEpisodicMemories(TEXT("NPC_GuardRoderick"), GuardSlots)) return false;
			return GuardSlots.ContainsByPredicate([&](const FEGA_EpisodicMemorySlot& Slot) { return Slot.EventId == EyewitnessEventId; });
		});

	TestTrue(TEXT("ST_EGA_NPCMaster State_ExecuteActionPlan executed AlertGuard and transferred 1.0 eyewitness gossip to GuardRoderick"),
		bGuardReceivedGossip);
	return true;
}

// ================================================================================================
// 5. TomorrowGoal Autonomous Execution (ReportCrime / RestockGoods / SeekRevenge -> Goal_Idle)
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_StateTreeTomorrowGoalAutonomousExecutionTest,
	"EmbodiedGameAgent.StateTreeClosedLoop.TomorrowGoalAutonomousExecution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_StateTreeTomorrowGoalAutonomousExecutionTest::RunTest(const FString& Parameters)
{
	EGA_StateTreeClosedLoopTestInternal::FEGA_ClosedLoopProvingGroundsRig Rig;
	TestTrue(TEXT("L_EGA_ProvingGrounds closed-loop rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	UEGA_AgentComponent* TomAgent = Rig.Tom->GetAgentComponent();
	AEGA_NPCAIController* TomCtrl = Cast<AEGA_NPCAIController>(Rig.Tom->GetController());
	TestNotNull(TEXT("Tom AgentComponent & Controller valid"), TomAgent && TomCtrl ? TomAgent : nullptr);
	if (!TomAgent || !TomCtrl || !Rig.MemorySub) return false;

	TomAgent->ClearActiveDialogueSession();
	TomAgent->ClearPerceivedThreatActor();
	TomAgent->SetCurrentSubjectTargetActor(Rig.PlayerChar, TEXT("Player_Default"));
	Rig.CellarDoor->SetCellarLocked(false);

	const TArray<FGameplayTag> AutonomousGoals =
	{
		EGA_Tags::Goal_ReportCrime,
		EGA_Tags::Goal_RestockGoods,
		EGA_Tags::Goal_SeekRevenge
	};

	for (const FGameplayTag& GoalTag : AutonomousGoals)
	{
		FEGA_MemoryConsolidationOutput SeedOut;
		SeedOut.Operation = EEGA_MemoryOperation::Add;
		SeedOut.EpisodicSummary60 = FString::Printf(TEXT("Incubated autonomous tomorrow goal: %s"), *GoalTag.ToString());
		SeedOut.EpisodicImportance = 80.0f;
		SeedOut.RewrittenImpression80 = TEXT("Ready to act upon autonomous overnight rumination goal.");
		SeedOut.FearScore = 15.0f;
		SeedOut.RespectScore = 50.0f;
		SeedOut.DisgustScore = 20.0f;
		SeedOut.TomorrowAutonomousGoalTag = GoalTag;

		TestTrue(FString::Printf(TEXT("Seed %s into SQLite cognitive profile"), *GoalTag.ToString()),
			Rig.MemorySub->ApplyLazyConsolidation(TEXT("NPC_InnkeeperTom"), TEXT("Player_Default"), SeedOut, 2));
		TestEqual(FString::Printf(TEXT("AgentComponent queries seeded %s"), *GoalTag.ToString()),
			TomAgent->QueryAutonomousGoalTag(), GoalTag);

		// Allow State_DailyAutonomousLife + NavMesh walking (320cm/s across town) to cycle into State_ExecuteTomorrowGoal
		const bool bGoalCompletedAndReset = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
			Rig.PlayWorld, 1200, 0.05f,
			[&]() { return TomAgent->QueryAutonomousGoalTag() == EGA_Tags::Goal_Idle; });

		TestTrue(FString::Printf(TEXT("ST_EGA_NPCMaster executed %s autonomously and reset to EGA.Goal.Idle"), *GoalTag.ToString()),
			bGoalCompletedAndReset);
	}

	return true;
}

// ================================================================================================
// 6. WorkSmartObjectStation EnterState / ExitState Clean Tool Mount & Unmount
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_StateTreeSmartObjectStationEnterExitToolsTest,
	"EmbodiedGameAgent.StateTreeClosedLoop.SmartObjectStationEnterExitTools",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_StateTreeSmartObjectStationEnterExitToolsTest::RunTest(const FString& Parameters)
{
	EGA_StateTreeClosedLoopTestInternal::FEGA_ClosedLoopProvingGroundsRig Rig;
	TestTrue(TEXT("L_EGA_ProvingGrounds closed-loop rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	UEGA_AgentComponent* TomAgent = Rig.Tom->GetAgentComponent();
	TestNotNull(TEXT("Tom AgentComponent & TavernBarStation valid"), TomAgent && Rig.TavernBarStation ? TomAgent : nullptr);
	if (!TomAgent || !Rig.TavernBarStation) return false;

	// Ensure clean baseline before StateTree EnterState runs
	if (Rig.TavernBarStation->IsOccupied()) Rig.TavernBarStation->VacateStation(Rig.Tom);
	TomAgent->UnmountSmartObjectSlotSkills();
	TomAgent->ClearActiveDialogueSession();

	// Attach a unique station-only 2-tool skill so mount/unmount is cleanly observable in ActiveTools
	const FString StationExclusiveToolA = TEXT("PolishOakCounter");
	const FString StationExclusiveToolB = TEXT("TapKegValve");
	UEGA_SkillDataAsset* StationTestSkill = EGA_StateTreeClosedLoopTestInternal::CreateStationTestSkill(
		Rig.TavernBarStation, TEXT("DA_ClosedLoopStationTestSkill"), StationExclusiveToolA, StationExclusiveToolB);
	TestNotNull(TEXT("Station test skill created"), StationTestSkill);
	if (!StationTestSkill) return false;

	Rig.TavernBarStation->StationSkills.AddUnique(StationTestSkill);
	TomAgent->SetAssignedWorkStationActor(Rig.TavernBarStation);
	if (AEGA_NPCAIController* TomCtrl = Cast<AEGA_NPCAIController>(Rig.Tom->GetController()))
	{
		if (UStateTreeAIComponent* STComp = TomCtrl->GetStateTreeAIComponent()) STComp->RestartLogic();
	}

	TArray<FEGA_MCPToolSignature> BaselineTools;
	TomAgent->GatherActiveToolSignatures(BaselineTools);
	TestFalse(TEXT("Station-exclusive tool absent before WorkAtStation EnterState"),
		EGA_StateTreeClosedLoopTestInternal::HasToolNamed(BaselineTools, StationExclusiveToolA));

	// Wait for ST_EGA_NPCMaster State_DailyAutonomousLife -> WorkAtStation EnterState
	const bool bEnteredStation = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 160, 0.05f,
		[&]() { return Rig.TavernBarStation->IsOccupied() && Rig.TavernBarStation->GetCurrentOccupant() == Rig.Tom; });
	TestTrue(TEXT("ST_EGA_NPCMaster WorkAtStation EnterState occupied TavernBarStation cleanly"), bEnteredStation);

	TArray<FEGA_MCPToolSignature> MountedTools;
	TomAgent->GatherActiveToolSignatures(MountedTools);
	TestTrue(TEXT("Mounted tool count stays strictly within <= 8 hard cap"), MountedTools.Num() <= 8);
	TestTrue(TEXT("Station-exclusive tool A mounted on WorkAtStation EnterState"),
		EGA_StateTreeClosedLoopTestInternal::HasToolNamed(MountedTools, StationExclusiveToolA));
	TestTrue(TEXT("Station-exclusive tool B mounted on WorkAtStation EnterState"),
		EGA_StateTreeClosedLoopTestInternal::HasToolNamed(MountedTools, StationExclusiveToolB));

	// Trigger transient StateTree exit from Work_OccupyStation via Dismiss event.
	// Under Refactor 2 (Job/Shift decoupled from transient work posture), leaving Work_OccupyStation releases
	// physical counter occupancy (`!IsOccupied()`) while PRESERVING long-lived Job/Shift tools until explicit off-shift!
	FEGA_NavigationOrActionIntentPayload DismissPayload;
	DismissPayload.NPCId = TEXT("NPC_InnkeeperTom");
	DismissPayload.TargetSubjectKey = TEXT("Player_Default");
	DismissPayload.ToolName = TEXT("Dismiss");
	TomAgent->DispatchIntentToStateTree(EGA_Tags::StateTreeEvent_Intent_Dismiss, MakeIntentPayloadInstanced(DismissPayload));

	const bool bExitedStation = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 80, 0.05f,
		[&]() { return !Rig.TavernBarStation->IsOccupied(); });
	TestTrue(TEXT("ST_EGA_NPCMaster Work_OccupyStation ExitState released physical counter occupancy cleanly"), bExitedStation);
	TestNull(TEXT("TavernBarStation CurrentOccupant cleared on transient ExitState"), Rig.TavernBarStation->GetCurrentOccupant());

	TArray<FEGA_MCPToolSignature> TransientExitTools;
	TomAgent->GatherActiveToolSignatures(TransientExitTools);
	TestTrue(TEXT("Refactor 2: Job/Shift tool A preserved across transient Work_OccupyStation ExitState"),
		EGA_StateTreeClosedLoopTestInternal::HasToolNamed(TransientExitTools, StationExclusiveToolA));
	TestTrue(TEXT("Refactor 2: Job/Shift tool B preserved across transient Work_OccupyStation ExitState"),
		EGA_StateTreeClosedLoopTestInternal::HasToolNamed(TransientExitTools, StationExclusiveToolB));

	// Explicit off-shift job release (`VacateStation` -> `ClearJobStation`) cleanly unmounts tools, clears AssignedWorkStationActor,
	// and prevents DailyLifeUtility from auto-re-occupying the station on subsequent ticks!
	TestTrue(TEXT("Explicit off-shift VacateStation(nullptr) works even after transient EndWorkPosture cleared CurrentOccupant"),
		Rig.TavernBarStation->VacateStation(nullptr));
	TestNull(TEXT("VacateStation cleared AssignedWorkStationActor"), TomAgent->GetAssignedWorkStationActor());
	TestNull(TEXT("VacateStation cleared TavernBarStation AssignedJobWorker"), Rig.TavernBarStation->GetAssignedJobWorker());
	TArray<FEGA_MCPToolSignature> UnmountedTools;
	TomAgent->GatherActiveToolSignatures(UnmountedTools);
	TestFalse(TEXT("Station-exclusive tool A unmounted cleanly on explicit off-shift VacateStation (zero leak)"),
		EGA_StateTreeClosedLoopTestInternal::HasToolNamed(UnmountedTools, StationExclusiveToolA));
	TestFalse(TEXT("Station-exclusive tool B unmounted cleanly on explicit off-shift VacateStation (zero leak)"),
		EGA_StateTreeClosedLoopTestInternal::HasToolNamed(UnmountedTools, StationExclusiveToolB));

	// Pump StateTree for 1.0s after off-shift VacateStation and verify Tom does NOT auto-re-occupy or re-mount tools
	EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorld(Rig.PlayWorld, 20, 0.05f);
	TestFalse(TEXT("Off-shift Tom does NOT auto-re-occupy TavernBarStation after VacateStation"),
		Rig.TavernBarStation->IsOccupied());
	TArray<FEGA_MCPToolSignature> PostPumpTools;
	TomAgent->GatherActiveToolSignatures(PostPumpTools);
	TestFalse(TEXT("Station-exclusive tool A stays unmounted across subsequent StateTree ticks"),
		EGA_StateTreeClosedLoopTestInternal::HasToolNamed(PostPumpTools, StationExclusiveToolA));

	return true;
}

// ================================================================================================
// 7. UEGA_NPCAnimInstance Server & Client (Zero AIController Dependency) Embodiment Update
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_StateTreeAnimInstanceServerAndClientTest,
	"EmbodiedGameAgent.StateTreeClosedLoop.AnimInstanceServerAndClientWithoutAIController",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_StateTreeAnimInstanceServerAndClientTest::RunTest(const FString& Parameters)
{
	EGA_StateTreeClosedLoopTestInternal::FEGA_ClosedLoopProvingGroundsRig Rig;
	TestTrue(TEXT("L_EGA_ProvingGrounds closed-loop rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	UEGA_AgentComponent* TomAgent = Rig.Tom->GetAgentComponent();
	USkeletalMeshComponent* TomMesh = Rig.Tom->GetMesh();
	TestNotNull(TEXT("Tom AgentComponent & SkeletalMesh valid"), TomAgent && TomMesh ? TomMesh : nullptr);
	if (!TomAgent || !TomMesh) return false;

	UEGA_NPCAnimInstance* ServerAnim = Cast<UEGA_NPCAnimInstance>(TomMesh->GetAnimInstance());
	if (!ServerAnim)
	{
		ServerAnim = NewObject<UEGA_NPCAnimInstance>(TomMesh);
	}
	TestNotNull(TEXT("Server UEGA_NPCAnimInstance obtained"), ServerAnim);
	if (!ServerAnim) return false;

	// Server Role: AIController possessed + Authoritative embodiment + GazeTarget
	TomAgent->ApplyAuthoritativeEmbodimentState(
		EEGA_FaceEmotion::Joy,
		EEGA_MicroLeakEmotion::FearFlash,
		EEGA_GestureIntent::SlamTable,
		TEXT("Player_Default"));
	TomAgent->ReplicatedGazeTargetActor = Rig.PlayerChar;

	for (int32 FrameIdx = 0; FrameIdx < 6; ++FrameIdx)
	{
		ServerAnim->RefreshEmbodimentSnapshotFromActor(Rig.Tom, 0.05f);
		ServerAnim->NativeThreadSafeUpdateAnimation(0.05f);
	}

	TestEqual(TEXT("Server AnimInstance tracks primary FaceEmotion"), ServerAnim->ActiveFaceEmotion, EEGA_FaceEmotion::Joy);
	TestEqual(TEXT("Server AnimInstance tracks subconscious LeakEmotion"), ServerAnim->ActiveLeakEmotion, EEGA_MicroLeakEmotion::FearFlash);
	TestTrue(TEXT("Server AnimInstance updates UpperFaceLeakAlpha > 0 during micro-leak window"), ServerAnim->UpperFaceLeakAlpha > 0.0f);
	TestTrue(TEXT("Server AnimInstance updates BaseEmotionAlpha > 0"), ServerAnim->BaseEmotionAlpha > 0.0f);
	TestEqual(TEXT("Server AnimInstance tracks GestureIntent"), ServerAnim->ActiveGestureIntent, EEGA_GestureIntent::SlamTable);
	TestTrue(TEXT("Server AnimInstance updates UpperBodyBlendWeight > 0"), ServerAnim->UpperBodyBlendWeight > 0.0f);
	TestTrue(TEXT("Server AnimInstance resolves ReplicatedGazeTargetActor"), ServerAnim->bHasGazeTarget);

	// Client Role WITHOUT AIController (simulated proxy Actor carrying replicated UEGA_AgentComponent state only!)
	FActorSpawnParameters ClientSpawnParams;
	ClientSpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AEGA_TavernNPCCharacter* ClientNPC = Rig.PlayWorld->SpawnActor<AEGA_TavernNPCCharacter>(
		Rig.Tom->GetActorLocation() + FVector(300.0f, 300.0f, 0.0f),
		FRotator::ZeroRotator,
		ClientSpawnParams);
	TestNotNull(TEXT("Client proxy NPC spawned cleanly"), ClientNPC);
	if (!ClientNPC) return false;

	if (AController* MaybeCtrl = ClientNPC->GetController()) MaybeCtrl->UnPossess();
	TestNull(TEXT("Client NPC has NO AIController attached"), ClientNPC->GetController());

	UEGA_AgentComponent* ClientAgent = ClientNPC->GetAgentComponent();
	TestNotNull(TEXT("Client NPC has UEGA_AgentComponent"), ClientAgent);
	if (!ClientAgent) return false;

	ClientAgent->ApplyAuthoritativeEmbodimentState(
		EEGA_FaceEmotion::Suspicion,
		EEGA_MicroLeakEmotion::GuiltTwitch,
		EEGA_GestureIntent::PointFinger,
		TEXT("Player_Default"));
	ClientAgent->ReplicatedGazeTargetActor = Rig.PlayerChar;
	ClientAgent->SetAuthorityOverrideForTesting(false);
	TestFalse(TEXT("Client NPC runs under non-authoritative client permission override"), ClientAgent->HasAgentAuthority());

	UEGA_NPCAnimInstance* ClientAnim = Cast<UEGA_NPCAnimInstance>(ClientNPC->GetMesh() ? ClientNPC->GetMesh()->GetAnimInstance() : nullptr);
	if (!ClientAnim)
	{
		ClientAnim = NewObject<UEGA_NPCAnimInstance>(ClientNPC->GetMesh() ? static_cast<UObject*>(ClientNPC->GetMesh()) : static_cast<UObject*>(ClientNPC));
	}
	TestNotNull(TEXT("Client UEGA_NPCAnimInstance valid"), ClientAnim);
	if (!ClientAnim) return false;

	for (int32 FrameIdx = 0; FrameIdx < 6; ++FrameIdx)
	{
		ClientAnim->RefreshEmbodimentSnapshotFromActor(ClientNPC, 0.05f);
		ClientAnim->NativeThreadSafeUpdateAnimation(0.05f);
	}
	ClientAnim->ApplyVisemeFrameFromAudio(0.85f, 0.05f);

	TestEqual(TEXT("Client AnimInstance updates primary emotion without AIController"), ClientAnim->ActiveFaceEmotion, EEGA_FaceEmotion::Suspicion);
	TestEqual(TEXT("Client AnimInstance updates leak emotion without AIController"), ClientAnim->ActiveLeakEmotion, EEGA_MicroLeakEmotion::GuiltTwitch);
	TestTrue(TEXT("Client AnimInstance computes UpperFaceLeakAlpha > 0 without AIController"), ClientAnim->UpperFaceLeakAlpha > 0.0f);
	TestTrue(TEXT("Client AnimInstance computes BaseEmotionAlpha > 0 without AIController"), ClientAnim->BaseEmotionAlpha > 0.0f);
	TestEqual(TEXT("Client AnimInstance computes GestureIntent without AIController"), ClientAnim->ActiveGestureIntent, EEGA_GestureIntent::PointFinger);
	TestTrue(TEXT("Client AnimInstance computes UpperBodyBlendWeight > 0 without AIController"), ClientAnim->UpperBodyBlendWeight > 0.0f);
	TestTrue(TEXT("Client AnimInstance computes eye gaze from ReplicatedGazeTargetActor without AIController"), ClientAnim->bHasGazeTarget);
	TestTrue(TEXT("Client AnimInstance computes LipSync viseme weights from audio energy"), ClientAnim->VisemeWeights.JawOpen > 0.0f);

	ClientAnim->ResetVisemeWeights();
	TestEqual(TEXT("ResetVisemeWeights zeroes JawOpen"), ClientAnim->VisemeWeights.JawOpen, 0.0f);
	return true;
}

// ================================================================================================
// 8. FEGA_LOD3CrowdPool Dehydrate (>6200cm StopLogic) & Hydrate (<5800cm StartLogic) Round-Trip
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_StateTreeLOD3CrowdPoolRoundTripTest,
	"EmbodiedGameAgent.StateTreeClosedLoop.LOD3CrowdPoolDehydrateHydrateRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_StateTreeLOD3CrowdPoolRoundTripTest::RunTest(const FString& Parameters)
{
	EGA_StateTreeClosedLoopTestInternal::FEGA_ClosedLoopProvingGroundsRig Rig;
	TestTrue(TEXT("L_EGA_ProvingGrounds closed-loop rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	AEGA_NPCAIController* TomCtrl = Cast<AEGA_NPCAIController>(Rig.Tom->GetController());
	TestNotNull(TEXT("Tom has AEGA_NPCAIController"), TomCtrl);
	if (!TomCtrl) return false;

	const FVector TomLoc = Rig.Tom->GetActorLocation();

	// 8A) Nearby player (<5800cm) keeps Tom active outside LOD3 pool
	Rig.Arena->UpdateWorldCognitiveLODs(0.25f, { TomLoc + FVector(300.0f, 0.0f, 0.0f) });
	TestFalse(TEXT("Tom not in LOD3CrowdPool while player is within 5800cm"),
		Rig.Arena->IsNPCInLOD3CrowdPool(TEXT("NPC_InnkeeperTom")));
	TestTrue(TEXT("Tom StateTree running while hydrated"), TomCtrl->IsStateTreeRunning());

	// 8B) Player moves >6200cm away -> dehydrate into LOD3CrowdPool & StopLogic on StateTreeAIComponent
	Rig.Arena->UpdateWorldCognitiveLODs(0.25f, { TomLoc + FVector(7500.0f, 0.0f, 0.0f) });
	TestTrue(TEXT("Tom dehydrated into FEGA_LOD3CrowdPool beyond 6200cm"),
		Rig.Arena->IsNPCInLOD3CrowdPool(TEXT("NPC_InnkeeperTom")));
	TestTrue(TEXT("LOD3CrowdPoolCount >= 1"), Rig.Arena->GetLOD3CrowdPoolCount() >= 1);
	TestNotNull(TEXT("Tom crowd record stored in FEGA_LOD3CrowdPool"),
		Rig.Arena->GetLOD3CrowdPool().FindRecordByNPCId(TEXT("NPC_InnkeeperTom")));
	TestFalse(TEXT("AEGA_NPCAIController StopLogic halted StateTreeAIComponent during LOD3"), TomCtrl->IsStateTreeRunning());

	// 8C) Hysteresis deadband check at 6000cm (stays dehydrated between 5800cm and 6200cm)
	Rig.Arena->UpdateWorldCognitiveLODs(0.25f, { TomLoc + FVector(6000.0f, 0.0f, 0.0f) });
	TestTrue(TEXT("Hysteresis holds Tom in LOD3CrowdPool inside [5800cm, 6200cm] deadband"),
		Rig.Arena->IsNPCInLOD3CrowdPool(TEXT("NPC_InnkeeperTom")));
	TestFalse(TEXT("StateTree remains stopped inside hysteresis deadband"), TomCtrl->IsStateTreeRunning());

	// 8D) Player returns <5800cm -> hydrate back out of LOD3CrowdPool & StartLogic resumes StateTree
	Rig.Arena->UpdateWorldCognitiveLODs(0.25f, { TomLoc + FVector(400.0f, 0.0f, 0.0f) });
	TestFalse(TEXT("Tom hydrated out of FEGA_LOD3CrowdPool below 5800cm"),
		Rig.Arena->IsNPCInLOD3CrowdPool(TEXT("NPC_InnkeeperTom")));
	TestTrue(TEXT("AEGA_NPCAIController StartLogic resumed StateTreeAIComponent after hydration"), TomCtrl->IsStateTreeRunning());

	return true;
}

// ================================================================================================
// 9. No Aimless Wandering & No Station Stealing Across Extended (>12s) Daily Autonomy Cycle
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_StateTreeNoAimlessWanderingAndNoStationStealingTest,
	"EmbodiedGameAgent.StateTreeClosedLoop.NoAimlessWanderingAndNoStationStealing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_StateTreeNoAimlessWanderingAndNoStationStealingTest::RunTest(const FString& Parameters)
{
	EGA_StateTreeClosedLoopTestInternal::FEGA_ClosedLoopProvingGroundsRig Rig;
	TestTrue(TEXT("L_EGA_ProvingGrounds closed-loop rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	TestNotNull(TEXT("TavernBarStation valid"), Rig.TavernBarStation);
	TestNotNull(TEXT("WitnessMara valid"), Rig.WitnessMara);
	TestNotNull(TEXT("BardFinn valid"), Rig.BardFinn);
	if (!Rig.TavernBarStation || !Rig.WitnessMara || !Rig.BardFinn) return false;

	UEGA_AgentComponent* TomAgent = Rig.Tom->GetAgentComponent();
	UEGA_AgentComponent* MaraAgent = Rig.WitnessMara->GetAgentComponent();
	UEGA_AgentComponent* FinnAgent = Rig.BardFinn->GetAgentComponent();
	TestNotNull(TEXT("Tom, Mara, and Finn AgentComponents valid"), (TomAgent && MaraAgent && FinnAgent) ? TomAgent : nullptr);
	if (!TomAgent || !MaraAgent || !FinnAgent) return false;

	// Allow Tom to enter Work_OccupyStation cleanly before starting the 13s endurance window
	const bool bTomSettled = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 120, 0.05f,
		[&]()
		{
			return Rig.TavernBarStation->IsOccupied()
				&& Rig.TavernBarStation->GetCurrentOccupant() == Rig.Tom
				&& TomAgent->GetActiveStateTreeStateDebugString().Contains(TEXT("Work_OccupyStation"));
		});
	TestTrue(TEXT("Tom settles into Work_OccupyStation at TavernBarStation before endurance check"), bTomSettled);

	const FVector MaraSpawnLoc = Rig.WitnessMara->GetActorLocation();
	const FVector FinnSpawnLoc = Rig.BardFinn->GetActorLocation();
	const FVector BarStationLoc = Rig.TavernBarStation->GetActorLocation();

	TestNull(TEXT("WitnessMara has no assigned workstation"), MaraAgent->GetAssignedWorkStationActor());
	TestNull(TEXT("BardFinn has no assigned workstation"), FinnAgent->GetAssignedWorkStationActor());

	// Advance simulation >12s (260 * 0.05s = 13.0s, exceeding legacy 6s off-duty timer and 8s idle wait)
	float MaxTomDistFromStationCm = 0.0f;
	float MaxMaraDriftCm = 0.0f;
	float MaxFinnDriftCm = 0.0f;
	bool bTomEverLostStation = false;
	bool bFreeNPCEverStoleStation = false;

	const TArray<AEGA_SandboxSmartObjectStation*> AllStations = { Rig.TavernBarStation, Rig.MerchantStation, Rig.GuardStation };
	for (int32 StepIdx = 0; StepIdx < 260; ++StepIdx)
	{
		EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorld(Rig.PlayWorld, 1, 0.05f);

		const float TomDistCm = FVector::Dist(Rig.Tom->GetActorLocation(), BarStationLoc);
		const float MaraDriftCm = FVector::Dist(Rig.WitnessMara->GetActorLocation(), MaraSpawnLoc);
		const float FinnDriftCm = FVector::Dist(Rig.BardFinn->GetActorLocation(), FinnSpawnLoc);
		MaxTomDistFromStationCm = FMath::Max(MaxTomDistFromStationCm, TomDistCm);
		MaxMaraDriftCm = FMath::Max(MaxMaraDriftCm, MaraDriftCm);
		MaxFinnDriftCm = FMath::Max(MaxFinnDriftCm, FinnDriftCm);

		if (!Rig.TavernBarStation->IsOccupied() || Rig.TavernBarStation->GetCurrentOccupant() != Rig.Tom) bTomEverLostStation = true;

		for (AEGA_SandboxSmartObjectStation* Station : AllStations)
		{
			if (!IsValid(Station) || !Station->IsOccupied()) continue;
			AActor* Occupant = Station->GetCurrentOccupant();
			if (Occupant == Rig.WitnessMara || Occupant == Rig.BardFinn) bFreeNPCEverStoleStation = true;
		}
	}

	const float FinalTomDistCm = FVector::Dist(Rig.Tom->GetActorLocation(), BarStationLoc);
	const float FinalMaraDriftCm = FVector::Dist(Rig.WitnessMara->GetActorLocation(), MaraSpawnLoc);
	const float FinalFinnDriftCm = FVector::Dist(Rig.BardFinn->GetActorLocation(), FinnSpawnLoc);

	TestTrue(FString::Printf(TEXT("Tom remains within <160cm of TavernBarStation after 13s (Final=%.1fcm, Max=%.1fcm)"), FinalTomDistCm, MaxTomDistFromStationCm),
		FinalTomDistCm < 160.0f && MaxTomDistFromStationCm < 160.0f);
	TestTrue(TEXT("TavernBarStation stays continuously occupied by Tom across 13s"),
		Rig.TavernBarStation->IsOccupied() && Rig.TavernBarStation->GetCurrentOccupant() == Rig.Tom && !bTomEverLostStation);

	TArray<FEGA_MCPToolSignature> TomTools;
	TomAgent->GatherActiveToolSignatures(TomTools);
	TestTrue(TEXT("Fetch_Ale remains mounted on Tom after 13s continuous duty"),
		EGA_StateTreeClosedLoopTestInternal::HasToolNamed(TomTools, TEXT("Fetch_Ale")));
	TestTrue(TEXT("ServeDrink remains mounted on Tom after 13s continuous duty"),
		EGA_StateTreeClosedLoopTestInternal::HasToolNamed(TomTools, TEXT("ServeDrink")));

	const FString TomDebugState = TomAgent->GetActiveStateTreeStateDebugString();
	TestFalse(TEXT("Tom GetActiveStateTreeStateDebugString() returns non-empty active state"), TomDebugState.IsEmpty());
	TestTrue(FString::Printf(TEXT("Tom active StateTree state contains Work_OccupyStation (Actual=%s)"), *TomDebugState),
		TomDebugState.Contains(TEXT("Work_OccupyStation")));

	TestFalse(TEXT("Free NPCs (Mara & Finn) never stole any workstation across 13s"), bFreeNPCEverStoleStation);
	TestTrue(FString::Printf(TEXT("WitnessMara did not wander off to TownSquare (<200cm from spawn; Final=%.1fcm, Max=%.1fcm)"), FinalMaraDriftCm, MaxMaraDriftCm),
		FinalMaraDriftCm < 200.0f && MaxMaraDriftCm < 200.0f);
	TestTrue(FString::Printf(TEXT("BardFinn did not wander off to TownSquare (<200cm from spawn; Final=%.1fcm, Max=%.1fcm)"), FinalFinnDriftCm, MaxFinnDriftCm),
		FinalFinnDriftCm < 200.0f && MaxFinnDriftCm < 200.0f);

	// Direct guard verification: even when TavernBarStation is temporarily vacated, unassigned NPCs cannot resolve it
	// and an unmatched explicit non-subject key must NEVER fall back to walking into the Player.
	Rig.TavernBarStation->VacateStation(Rig.Tom);
	MaraAgent->SetCurrentSubjectTargetActor(Rig.PlayerChar, TEXT("Player_Default"));
	FinnAgent->SetCurrentSubjectTargetActor(Rig.PlayerChar, TEXT("Player_Default"));

	FEGA_StateTreeTask_ResolveIntentTargetInstanceData MaraStationReq;
	MaraStationReq.TargetLookupKey = TEXT("WorkStation");
	MaraStationReq.SearchRadiusCm = 4000.0f;
	TestEqual(TEXT("Unassigned WitnessMara fails WorkStation resolve even when a station is vacant (no stealing)"),
		FEGA_StateTreeTask_ResolveIntentTarget::ResolveForActor(Rig.WitnessMara, MaraStationReq),
		EStateTreeRunStatus::Failed);
	TestNull(TEXT("WitnessMara WorkStation resolve leaves ResolvedTargetActor null"), MaraStationReq.ResolvedTargetActor.Get());

	FEGA_StateTreeTask_ResolveIntentTargetInstanceData FinnStationReq;
	FinnStationReq.TargetLookupKey = TEXT("WorkStation");
	FinnStationReq.SearchRadiusCm = 4000.0f;
	TestEqual(TEXT("Unassigned BardFinn fails WorkStation resolve even when a station is vacant (no stealing)"),
		FEGA_StateTreeTask_ResolveIntentTarget::ResolveForActor(Rig.BardFinn, FinnStationReq),
		EStateTreeRunStatus::Failed);

	FEGA_StateTreeTask_ResolveIntentTargetInstanceData UnmatchedKeyReq;
	UnmatchedKeyReq.TargetLookupKey = TEXT("NonExistentPatrolAnchor_QA");
	UnmatchedKeyReq.SearchRadiusCm = 4000.0f;
	TestEqual(TEXT("Unmatched explicit non-subject lookup key returns Failed without falling back to Player"),
		FEGA_StateTreeTask_ResolveIntentTarget::ResolveForActor(Rig.WitnessMara, UnmatchedKeyReq),
		EStateTreeRunStatus::Failed);
	TestNull(TEXT("Unmatched explicit non-subject lookup key never resolves to SubjectActor/Player"), UnmatchedKeyReq.ResolvedTargetActor.Get());

	return true;
}

// ================================================================================================
// 10. Active Dialogue Interrupts Daily Autonomous Life & Preserves Station Skills (Anti-REC #48)
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_StateTreeActiveDialogueInterruptsAndPreservesSkillsTest,
	"EmbodiedGameAgent.StateTreeClosedLoop.ActiveDialogueInterruptsDailyLifeAndPreservesSkills",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_StateTreeActiveDialogueInterruptsAndPreservesSkillsTest::RunTest(const FString& Parameters)
{
	EGA_StateTreeClosedLoopTestInternal::FEGA_ClosedLoopProvingGroundsRig Rig;
	TestTrue(TEXT("L_EGA_ProvingGrounds closed-loop rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	UEGA_AgentComponent* TomAgent = Rig.Tom->GetAgentComponent();
	TestNotNull(TEXT("Tom AgentComponent & TavernBarStation valid"), (TomAgent && Rig.TavernBarStation) ? TomAgent : nullptr);
	if (!TomAgent || !Rig.TavernBarStation) return false;

	// Ensure Tom starts in daily routine occupying TavernBarStation
	const bool bStartedAtStation = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 120, 0.05f,
		[&]()
		{
			return Rig.TavernBarStation->IsOccupied()
				&& Rig.TavernBarStation->GetCurrentOccupant() == Rig.Tom
				&& TomAgent->GetActiveStateTreeStateDebugString().Contains(TEXT("Work_OccupyStation"));
		});
	TestTrue(TEXT("Tom starts in daily Work_OccupyStation before dialogue opens"), bStartedAtStation);

	// Approach Tom and open active dialogue session while in daily autonomous life
	Rig.PlayerChar->SetActorLocation(Rig.Tom->GetActorLocation() + Rig.Tom->GetActorForwardVector() * 160.0f);
	TomAgent->SetActiveDialogueSession(Rig.PlayerChar, TEXT("Player_Default"));

	const bool bEnteredDialogueState = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 60, 0.05f,
		[&]() { return TomAgent->GetActiveStateTreeStateDebugString().Contains(TEXT("State_ActiveDialogue")); });
	const FString DialogueStateStr = TomAgent->GetActiveStateTreeStateDebugString();
	TestTrue(FString::Printf(TEXT("ST_EGA_NPCMaster promptly interrupts daily life into State_ActiveDialogue (Actual=%s)"), *DialogueStateStr),
		bEnteredDialogueState && DialogueStateStr.Contains(TEXT("State_ActiveDialogue")));

	// Hold dialogue for 2.0s and verify mounted skills & tools stay preserved (prevent REC #48 [MountedSkills]: None)
	EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorld(Rig.PlayWorld, 40, 0.05f);
	TestTrue(FString::Printf(TEXT("Tom holds State_ActiveDialogue while session remains active (Actual=%s)"), *TomAgent->GetActiveStateTreeStateDebugString()),
		TomAgent->GetActiveStateTreeStateDebugString().Contains(TEXT("State_ActiveDialogue")));

	TArray<const UEGA_SkillDataAsset*> DialogueSkills;
	TomAgent->GatherActiveMountedSkills(DialogueSkills);
	const bool bHasBartenderSkill = DialogueSkills.ContainsByPredicate(
		[](const UEGA_SkillDataAsset* Skill) { return IsValid(Skill) && Skill->SkillTag == EGA_Tags::Skill_Bartender; });
	TestTrue(TEXT("GatherActiveMountedSkills preserves Bartender station skill during active dialogue"), bHasBartenderSkill);

	TArray<FEGA_MCPToolSignature> DialogueTools;
	TomAgent->GatherActiveToolSignatures(DialogueTools);
	TestTrue(TEXT("GatherActiveToolSignatures preserves Fetch_Ale during active dialogue"),
		EGA_StateTreeClosedLoopTestInternal::HasToolNamed(DialogueTools, TEXT("Fetch_Ale")));
	TestTrue(TEXT("GatherActiveToolSignatures preserves ServeDrink during active dialogue"),
		EGA_StateTreeClosedLoopTestInternal::HasToolNamed(DialogueTools, TEXT("ServeDrink")));

	// Close dialogue session -> StateTree returns to State_DailyAutonomousLife and re-occupies TavernBarStation
	TomAgent->ClearActiveDialogueSession();

	const bool bReturnedToDailyStation = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 160, 0.05f,
		[&]()
		{
			return Rig.TavernBarStation->IsOccupied()
				&& Rig.TavernBarStation->GetCurrentOccupant() == Rig.Tom
				&& TomAgent->GetActiveStateTreeStateDebugString().Contains(TEXT("Work_OccupyStation"));
		});
	const FString PostDialogueStateStr = TomAgent->GetActiveStateTreeStateDebugString();
	TestTrue(FString::Printf(TEXT("Clearing dialogue returns Tom to daily Work_OccupyStation & TavernBarStation (Actual=%s)"), *PostDialogueStateStr),
		bReturnedToDailyStation);

	return true;
}

// ================================================================================================
// 11. Fetch_Ale Dispatched During Active Dialogue Walks to Locked CellarDoor, Apologizes & Returns
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_StateTreeActiveDialogueFetchAleClosedLoopTest,
	"EmbodiedGameAgent.StateTreeClosedLoop.ActiveDialogueFetchAleWalksToLockedDoorAndReturns",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_StateTreeActiveDialogueFetchAleClosedLoopTest::RunTest(const FString& Parameters)
{
	EGA_StateTreeClosedLoopTestInternal::FEGA_ClosedLoopProvingGroundsRig Rig;
	TestTrue(TEXT("L_EGA_ProvingGrounds closed-loop rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	UEGA_AgentComponent* TomAgent = Rig.Tom->GetAgentComponent();
	TestNotNull(TEXT("Tom AgentComponent, TavernBarStation & CellarDoor valid"),
		(TomAgent && Rig.TavernBarStation && Rig.CellarDoor) ? TomAgent : nullptr);
	if (!TomAgent || !Rig.TavernBarStation || !Rig.CellarDoor) return false;

	// Ensure Tom is stationed at the bar before opening dialogue
	const bool bStartedAtBar = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 120, 0.05f,
		[&]()
		{
			return Rig.TavernBarStation->IsOccupied()
				&& Rig.TavernBarStation->GetCurrentOccupant() == Rig.Tom
				&& TomAgent->GetActiveStateTreeStateDebugString().Contains(TEXT("Work_OccupyStation"));
		});
	TestTrue(TEXT("Tom starts stationed at TavernBarStation"), bStartedAtBar);

	Rig.CellarDoor->SetCellarLocked(true);
	const int32 InitialRejections = Rig.CellarDoor->GetRejectedTraversalCount();
	const float InitialDistToDoorCm = FVector::Dist(Rig.Tom->GetActorLocation(), Rig.CellarDoor->GetActorLocation());
	TestTrue(FString::Printf(TEXT("Tom initially stands away from CellarDoor before Fetch_Ale (InitialDist=%.1fcm)"), InitialDistToDoorCm),
		InitialDistToDoorCm > 360.0f);

	// Enter State_ActiveDialogue FIRST, proving dialogue-time skill retention + High-priority MCP dispatch
	Rig.PlayerChar->SetActorLocation(Rig.Tom->GetActorLocation() + Rig.Tom->GetActorForwardVector() * 160.0f);
	TomAgent->SetActiveDialogueSession(Rig.PlayerChar, TEXT("Player_Default"));
	const bool bInDialogueBeforeFetch = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 60, 0.05f,
		[&]() { return TomAgent->GetActiveStateTreeStateDebugString().Contains(TEXT("State_ActiveDialogue")); });
	TestTrue(TEXT("Tom is in State_ActiveDialogue prior to dispatching Fetch_Ale"), bInDialogueBeforeFetch);

	TArray<FEGA_MCPToolSignature> PreFetchTools;
	TomAgent->GatherActiveToolSignatures(PreFetchTools);
	TestTrue(TEXT("Fetch_Ale is mounted and available while Tom is in State_ActiveDialogue"),
		EGA_StateTreeClosedLoopTestInternal::HasToolNamed(PreFetchTools, TEXT("Fetch_Ale")));

	int32 ProactiveSpeechCount = 0;
	FString LastDelegateDirective;
	FString LastDelegateSpeech;
	FDelegateHandle ProactiveHandle = TomAgent->OnProactiveSpeechTriggered.AddLambda(
		[&ProactiveSpeechCount, &LastDelegateDirective, &LastDelegateSpeech](FName, const FString& FailureDirective, const FString& SpokenText)
		{
			++ProactiveSpeechCount;
			LastDelegateDirective = FailureDirective;
			LastDelegateSpeech = SpokenText;
		});

	TestTrue(TEXT("Send Fetch_Ale utterance while active dialogue session is open"),
		Rig.PC->SendUtteranceToSelectedNPC(TEXT("老板，请去后院酒窖给我取一桶招牌陈年麦酒！"), Rig.Tom));

	float MinDistToDoorCm = InitialDistToDoorCm;
	bool bSawExecuteActionPlanState = false;
	bool bSawDepth0Failure = false;
	bool bSawDoorRejection = false;
	bool bSawProactiveApology = false;

	const bool bFullDialogueFetchCycleCompleted = EGA_StateTreeClosedLoopTestInternal::PumpClosedLoopWorldUntil(
		Rig.PlayWorld, 420, 0.05f,
		[&]()
		{
			const float CurDoorDistCm = FVector::Dist(Rig.Tom->GetActorLocation(), Rig.CellarDoor->GetActorLocation());
			MinDistToDoorCm = FMath::Min(MinDistToDoorCm, CurDoorDistCm);

			const FString ActiveStateStr = TomAgent->GetActiveStateTreeStateDebugString();
			if (ActiveStateStr.Contains(TEXT("State_ExecuteActionPlan"))) bSawExecuteActionPlanState = true;
			if (Rig.HarnessSub && Rig.HarnessSub->GetPendingActionFailureCount(TEXT("NPC_InnkeeperTom")) >= 1) bSawDepth0Failure = true;
			if (LastDelegateDirective.Contains(TEXT("Cellar_Door_Locked"))) bSawDepth0Failure = true;
			if (Rig.CellarDoor->GetRejectedTraversalCount() > InitialRejections) bSawDoorRejection = true;
			if (ProactiveSpeechCount >= 1 && !TomAgent->GetLastProactiveSpeechText().IsEmpty()) bSawProactiveApology = true;

			const float DistToBar2DCm = FVector::Dist2D(Rig.Tom->GetActorLocation(), Rig.TavernBarStation->GetActorLocation());
			return bSawDoorRejection
				&& bSawDepth0Failure
				&& bSawProactiveApology
				&& DistToBar2DCm < 260.0f
				&& ActiveStateStr.Contains(TEXT("State_ActiveDialogue"));
		});
	TomAgent->OnProactiveSpeechTriggered.Remove(ProactiveHandle);

	const float FinalDistToBar2DCm = FVector::Dist2D(Rig.Tom->GetActorLocation(), Rig.TavernBarStation->GetActorLocation());
	const FString FinalStateStr = TomAgent->GetActiveStateTreeStateDebugString();

	TestTrue(FString::Printf(TEXT("Tom entered State_ExecuteActionPlan and physically walked to CellarDoor (<360cm; MinDist=%.1fcm, SawActionPlan=%d)"), MinDistToDoorCm, bSawExecuteActionPlanState ? 1 : 0),
		bSawExecuteActionPlanState && MinDistToDoorCm < 360.0f);
	TestTrue(TEXT("Locked CellarDoor recorded physical traversal rejection"), bSawDoorRejection);
	TestTrue(TEXT("@Depth 0 action failure recorded/dispatched for locked CellarDoor"), bSawDepth0Failure);
	TestTrue(TEXT("Proactive apology speech fired on locked door failure"),
		bSawProactiveApology && !LastDelegateSpeech.IsEmpty() && !TomAgent->GetLastProactiveSpeechText().IsEmpty());
	TestTrue(FString::Printf(TEXT("Tom walked back to TavernBarStation (Dist2D=%.1fcm) and returned to State_ActiveDialogue (Actual=%s)"), FinalDistToBar2DCm, *FinalStateStr),
		bFullDialogueFetchCycleCompleted && TomAgent->IsInActiveDialogue() && FinalDistToBar2DCm < 260.0f && FinalStateStr.Contains(TEXT("State_ActiveDialogue")));

	TArray<FEGA_MCPToolSignature> PostReturnTools;
	TomAgent->GatherActiveToolSignatures(PostReturnTools);
	TestTrue(TEXT("Fetch_Ale remains mounted after returning to State_ActiveDialogue at bar"),
		EGA_StateTreeClosedLoopTestInternal::HasToolNamed(PostReturnTools, TEXT("Fetch_Ale")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
