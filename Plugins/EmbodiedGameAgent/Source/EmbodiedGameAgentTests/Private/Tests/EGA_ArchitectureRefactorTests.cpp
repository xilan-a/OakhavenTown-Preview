// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "AI/EGA_NPCAIController.h"
#include "AI/EGA_StateTreeTasks.h"
#include "AI/NavigationSystemBase.h"
#include "Actors/EGA_ProvingGroundsBuilder.h"
#include "Actors/EGA_TavernSandboxActors.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SensoryTranscriberComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Containers/Ticker.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/EGA_ProvingGroundsCharacter.h"
#include "Framework/EGA_ProvingGroundsPlayerController.h"
#include "Framework/EGA_SandboxArenaManager.h"
#include "GameFramework/WorldSettings.h"
#include "NavigationSystem.h"
#include "Perception/AIPerceptionSystem.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_SovereigntyGateSolver.h"
#include "StateTree.h"
#include "StateTreeTypes.h"
#include "Stubs/EGA_PortStubs.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Tickable.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"
#include "UObject/Package.h"

namespace EGA_ArchRefactorTestInternal
{
	static int32 GArchRefactorPIEInstanceCounter = 240;

	static void PumpWorld(UWorld* World, int32 Steps, float DeltaSeconds = 0.05f)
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

	template <typename PredicateType>
	static bool PumpWorldUntil(UWorld* World, int32 MaxSteps, float DeltaSeconds, PredicateType&& Predicate)
	{
		if (Predicate()) return true;
		if (!World) return false;

		for (int32 StepIndex = 0; StepIndex < MaxSteps; ++StepIndex)
		{
			PumpWorld(World, 1, DeltaSeconds);
			if (Predicate()) return true;
		}
		return Predicate();
	}

	static bool HasToolNamed(const TArray<FEGA_MCPToolSignature>& Tools, const FString& ToolName)
	{
		for (const FEGA_MCPToolSignature& Sig : Tools)
		{
			if (Sig.ToolName.Equals(ToolName, ESearchCase::IgnoreCase)) return true;
		}
		return false;
	}

	struct FEGA_ArchRefactorRig final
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

		bool bInitialized = false;

		FEGA_ArchRefactorRig()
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

			const FString PkgName = FString::Printf(TEXT("/Temp/EGA_ArchRefactorPIE_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Digits));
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
			PlayWorld->StreamingLevelsPrefix = UWorld::BuildPIEPackagePrefix(++GArchRefactorPIEInstanceCounter);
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
				FActorSpawnParameters SpawnParams;
				SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				PC = PlayWorld->SpawnActor<AEGA_ProvingGroundsPlayerController>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
			}
			if (!PlayerChar)
			{
				FActorSpawnParameters SpawnParams;
				SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				PlayerChar = PlayWorld->SpawnActor<AEGA_ProvingGroundsCharacter>(FVector(-200.0f, 0.0f, 120.0f), FRotator::ZeroRotator, SpawnParams);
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
			if (Builder && !BardFinn) BardFinn = Builder->GetBardFinnNPC();

			for (AEGA_TavernNPCCharacter* NPC : { Tom, WitnessMara, GuardRoderick, BardFinn, MerchantGarrick })
			{
				if (NPC && !NPC->HasActiveStateTree()) NPC->EnsureDefaultStateTreeLoadedAndBound();
			}

			if (UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(PlayWorld))
			{
				if (!NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate))
				{
					NavSys->GetDefaultNavDataInstance(FNavigationSystem::Create);
					NavSys->Build();
				}
				PumpWorldUntil(PlayWorld, 120, 0.05f,
					[&]() { return !NavSys->IsNavigationBuildInProgress() && NavSys->GetDefaultNavDataInstance(FNavigationSystem::DontCreate) != nullptr; });
			}

			for (AEGA_TavernNPCCharacter* NPC : { Tom, WitnessMara, GuardRoderick, BardFinn, MerchantGarrick })
			{
				if (AEGA_NPCAIController* Ctrl = NPC ? Cast<AEGA_NPCAIController>(NPC->GetController()) : nullptr)
				{
					if (UStateTreeAIComponent* STComp = Ctrl->GetStateTreeAIComponent()) STComp->RestartLogic();
				}
			}

			PumpWorld(PlayWorld, 2, 0.05f);
			bInitialized = (PlayWorld != nullptr && Arena != nullptr && PC != nullptr && PlayerChar != nullptr
				&& Tom != nullptr && WitnessMara != nullptr && GuardRoderick != nullptr && BardFinn != nullptr
				&& TavernBarStation != nullptr && CellarDoor != nullptr);
		}

		~FEGA_ArchRefactorRig()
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
// Refactor 1: Thin Spine ST_EGA_NPCMaster + Data-Driven HTN-lite Action Plan + Unified World Port
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_Refactor1DataDrivenActionPlanAndPortTest,
	"EmbodiedGameAgent.Refactor1.DataDrivenActionPlanAndUnifiedInteractablePort",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_Refactor1DataDrivenActionPlanAndPortTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1A) Verify compiled runtime ST_EGA_NPCMaster spine topology (zero State_MCP_* branches, depth <= 4, Utility Selector)
	UStateTree* MasterTree = LoadObject<UStateTree>(nullptr, TEXT("/EmbodiedGameAgent/AI/ST_EGA_NPCMaster.ST_EGA_NPCMaster"));
	TestNotNull(TEXT("Compiled /EmbodiedGameAgent/AI/ST_EGA_NPCMaster loaded"), MasterTree);
	if (!MasterTree) return false;

	const TConstArrayView<FCompactStateTreeState> CompiledStates = MasterTree->GetStates();
	TestTrue(TEXT("Compiled StateTree has states"), CompiledStates.Num() > 0);

	bool bFoundExecuteActionPlan = false;
	bool bFoundLegacyHardcodedMCPBranch = false;
	bool bDailyLifeUsesHighestUtility = false;
	bool bAllDailyChildrenHaveConsiderations = false;
	uint8 MaxDepth = 0;

	for (int32 StateIdx = 0; StateIdx < CompiledStates.Num(); ++StateIdx)
	{
		const FCompactStateTreeState& St = CompiledStates[StateIdx];
		MaxDepth = FMath::Max(MaxDepth, St.Depth);

		const FString StateName = St.Name.ToString();
		if (StateName == TEXT("State_ExecuteActionPlan")) bFoundExecuteActionPlan = true;
		if (StateName.StartsWith(TEXT("State_MCP_")) || StateName == TEXT("State_ReportFailureAndReturn"))
		{
			bFoundLegacyHardcodedMCPBranch = true;
		}

		if (StateName == TEXT("State_DailyAutonomousLife"))
		{
			bDailyLifeUsesHighestUtility =
				(St.SelectionBehavior == EStateTreeStateSelectionBehavior::TrySelectChildrenWithHighestUtility);
			bAllDailyChildrenHaveConsiderations = St.HasChildren();
			for (uint16 ChildIdx = St.ChildrenBegin; ChildIdx < St.ChildrenEnd; ++ChildIdx)
			{
				const FCompactStateTreeState& Child = CompiledStates[ChildIdx];
				if (Child.Parent.Index == StateIdx && Child.UtilityConsiderationsNum == 0)
				{
					bAllDailyChildrenHaveConsiderations = false;
				}
			}
		}
	}

	TestTrue(TEXT("ST_EGA_NPCMaster contains unified State_ExecuteActionPlan"), bFoundExecuteActionPlan);
	TestFalse(TEXT("ST_EGA_NPCMaster contains ZERO legacy hardcoded State_MCP_* branches"), bFoundLegacyHardcodedMCPBranch);
	TestTrue(FString::Printf(TEXT("ST_EGA_NPCMaster max depth <= 4 (Actual=%u)"), MaxDepth), MaxDepth <= 4);
	TestTrue(TEXT("State_DailyAutonomousLife uses UE 5.9 native TrySelectChildrenWithHighestUtility"), bDailyLifeUsesHighestUtility);
	TestTrue(TEXT("All direct children of State_DailyAutonomousLife have compiled Utility Considerations"), bAllDailyChildrenHaveConsiderations);

	// 1B) Prove a brand-new tool (`Forge_Sword`) + brand-new IEGA_WorldInteractablePort prop (`EGA.Interactable.Anvil`)
	// executes end-to-end inside State_ExecuteActionPlan with ZERO StateTree edits & explicit InventoryCommitTiming!
	EGA_ArchRefactorTestInternal::FEGA_ArchRefactorRig Rig;
	TestTrue(TEXT("ArchRefactor PIE rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	UEGA_AgentComponent* TomAgent = Rig.Tom->GetAgentComponent();
	TestNotNull(TEXT("Tom AgentComponent valid"), TomAgent);
	if (!TomAgent || !Rig.MCPBridgeSub || !Rig.HarnessSub) return false;

	// Spawn a custom Forge Anvil implementing IEGA_WorldInteractablePort 260cm from Tom
	FActorSpawnParameters AnvilSpawn;
	AnvilSpawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector AnvilLoc = Rig.Tom->GetActorLocation() + FVector(260.0f, 0.0f, 0.0f);
	AEGA_StubWorldInteractableActor* ForgeAnvil = Rig.PlayWorld->SpawnActor<AEGA_StubWorldInteractableActor>(
		AnvilLoc, FRotator::ZeroRotator, AnvilSpawn);
	TestNotNull(TEXT("Custom ForgeAnvil actor spawned"), ForgeAnvil);
	if (!ForgeAnvil) return false;
	ForgeAnvil->PortTag = EGA_Tags::Interactable_Anvil;
	ForgeAnvil->PortId = TEXT("ForgeAnvil");

	// Bind isolated inventory port for Tom with 2x Steel_Ingot
	UEGA_StubInventoryObject* StubInv = NewObject<UEGA_StubInventoryObject>(Rig.PlayWorld);
	StubInv->SetItemStock(TEXT("Steel_Ingot"), 2, 50.0f);
	Rig.MCPBridgeSub->RegisterNPCInventoryPort(TEXT("NPC_InnkeeperTom"), StubInv);

	// Define brand-new data-driven MCP tool signature WITHOUT touching ST_EGA_NPCMaster!
	FEGA_MCPToolSignature ForgeSig;
	ForgeSig.ToolName = TEXT("Forge_Sword");
	ForgeSig.Description = TEXT("Walk to forge anvil, hammer a blade, and consume steel ingot on completion.");
	ForgeSig.IntentEventTag = EGA_Tags::StateTreeEvent_ActionPlan_Execute;
	ForgeSig.bRequiresInventoryOwnershipCheck = true;
	ForgeSig.bRequiresPriceFloorClamp = false;
	ForgeSig.InventoryCommitTiming = EEGA_InventoryCommitTiming::DeferredToActionPlanStep;
	ForgeSig.bProactiveSpeakOnFailure = false;
	ForgeSig.ActionPlanSteps = {
		FEGA_ActionPlanBuilder::MakeResolveStep(EEGA_ActionTargetSelector::InteractablePortTag, EGA_Tags::Interactable_Anvil, FGameplayTag(), TEXT("ForgeAnvil"), 3500.0f),
		FEGA_ActionPlanBuilder::MakeMoveToStep(140.0f, true, false),
		FEGA_ActionPlanBuilder::MakeInteractPortStep(EGA_Tags::Interactable_Anvil, 320.0f, false, TEXT("Anvil_Forge_Cold")),
		FEGA_ActionPlanBuilder::MakeEmoteStep(EEGA_FaceEmotion::Joy, EEGA_MicroLeakEmotion::None, EEGA_GestureIntent::SlamTable),
		FEGA_ActionPlanBuilder::MakeCommitInventoryStep(false)
	};

	TArray<FEGA_MCPToolSignature> CustomTools = { ForgeSig };
	FEGA_MCPToolCallPayload ForgeCall;
	ForgeCall.ToolName = TEXT("Forge_Sword");
	ForgeCall.TargetId = TEXT("Steel_Ingot");
	ForgeCall.Quantity = 1;
	ForgeCall.PayloadJson = TEXT("{\"temper\":\"oil\"}");

	// Phase A: Blocked Anvil -> Deferred stock NOT deducted + step failure pushed to @Depth 0!
	ForgeAnvil->bBlocked = true;
	ForgeAnvil->BlockedReason = TEXT("Anvil_Forge_Cold");
	const FEGA_SovereigntyArbitrationResult BlockedArb = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		TEXT("NPC_InnkeeperTom"), TEXT("Player_Default"), ForgeCall, CustomTools, Rig.PlayerChar, Rig.Tom);
	TestTrue(TEXT("Forge_Sword passed Sovereignty Gate arbitration"), BlockedArb.bPermittedToExecute);
	TestEqual(TEXT("DeferredToActionPlanStep did NOT deduct Steel_Ingot prematurely in MCPBridge (no Sell string hack)"),
		StubInv->GetItemQuantity(TEXT("Steel_Ingot")), 2);

	const bool bBlockedFailureReported = EGA_ArchRefactorTestInternal::PumpWorldUntil(
		Rig.PlayWorld, 160, 0.05f,
		[&]()
		{
			return ForgeAnvil->RejectedInteractionCount >= 1
				&& TomAgent->GetLastPhysicalFailureReason() == TEXT("Anvil_Forge_Cold")
				&& Rig.HarnessSub->GetPendingActionFailureCount(TEXT("NPC_InnkeeperTom")) >= 1;
		});
	TestTrue(TEXT("Blocked ForgeAnvil step failure pushed Anvil_Forge_Cold to @Depth 0 via State_ExecuteActionPlan"), bBlockedFailureReported);
	TestEqual(TEXT("Steel_Ingot remains intact (2) when InteractPort step fails before CommitInventoryOrTrade"),
		StubInv->GetItemQuantity(TEXT("Steel_Ingot")), 2);

	// Phase B: Unblocked Anvil -> Executes Resolve -> MoveTo -> InteractPort -> Emote(SlamTable) -> CommitInventory!
	ForgeAnvil->bBlocked = false;
	const FEGA_SovereigntyArbitrationResult ReadyArb = Rig.MCPBridgeSub->ExecuteToolCallAuthoritative(
		TEXT("NPC_InnkeeperTom"), TEXT("Player_Default"), ForgeCall, CustomTools, Rig.PlayerChar, Rig.Tom);
	TestTrue(TEXT("Second Forge_Sword arbitration approved"), ReadyArb.bPermittedToExecute);

	const bool bForgeSucceeded = EGA_ArchRefactorTestInternal::PumpWorldUntil(
		Rig.PlayWorld, 160, 0.05f,
		[&]()
		{
			return ForgeAnvil->ApprovedInteractionCount >= 1
				&& StubInv->GetItemQuantity(TEXT("Steel_Ingot")) == 1
				&& TomAgent->GetReplicatedEmbodiment().Gesture == EEGA_GestureIntent::SlamTable;
		});
	TestTrue(TEXT("Custom Forge_Sword executed full 5-step data-driven plan through State_ExecuteActionPlan"), bForgeSucceeded);
	TestEqual(TEXT("IEGA_WorldInteractablePort received exact ItemId Steel_Ingot"), ForgeAnvil->LastInteractedItemId, FName(TEXT("Steel_Ingot")));
	TestEqual(TEXT("IEGA_WorldInteractablePort received ExtraArgsJson"), ForgeAnvil->LastExtraArgsJson, FString(TEXT("{\"temper\":\"oil\"}")));

	return true;
}

// ================================================================================================
// Refactor 2: Job/Shift Assignment Decoupled From Transient Work Action (Zero 500cm Patch)
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_Refactor2JobShiftDecoupledFromWorkActionTest,
	"EmbodiedGameAgent.Refactor2.JobShiftAssignmentDecoupledFromWorkAction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_Refactor2JobShiftDecoupledFromWorkActionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	EGA_ArchRefactorTestInternal::FEGA_ArchRefactorRig Rig;
	TestTrue(TEXT("ArchRefactor PIE rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	UEGA_AgentComponent* TomAgent = Rig.Tom->GetAgentComponent();
	TestNotNull(TEXT("Tom AgentComponent & TavernBarStation valid"), (TomAgent && Rig.TavernBarStation) ? TomAgent : nullptr);
	if (!TomAgent || !Rig.TavernBarStation) return false;

	// Settle Tom into Work_OccupyStation
	const bool bSettled = EGA_ArchRefactorTestInternal::PumpWorldUntil(
		Rig.PlayWorld, 120, 0.05f,
		[&]() { return TomAgent->GetActiveStateTreeStateDebugString().Contains(TEXT("Work_OccupyStation")); });
	TestTrue(TEXT("Tom settles into Work_OccupyStation with active Job Shift"), bSettled && TomAgent->HasActiveJobShift());

	// Interrupt Work_OccupyStation via dialogue AND move Tom 950cm away (> legacy deleted 500cm distance hack!)
	TomAgent->SetActiveDialogueSession(Rig.PlayerChar, TEXT("Player_Default"));
	const bool bEnteredDialogue = EGA_ArchRefactorTestInternal::PumpWorldUntil(
		Rig.PlayWorld, 60, 0.05f,
		[&]() { return TomAgent->GetActiveStateTreeStateDebugString().Contains(TEXT("State_ActiveDialogue")); });
	TestTrue(TEXT("Tom transitioned cleanly to State_ActiveDialogue"), bEnteredDialogue);
	TestFalse(TEXT("Physical bar counter occupancy released on transient Work_OccupyStation ExitState"), Rig.TavernBarStation->IsOccupied());

	const FVector FarLocation = Rig.TavernBarStation->GetActorLocation() + FVector(950.0f, 0.0f, 0.0f);
	Rig.Tom->SetActorLocation(FarLocation);
	TestTrue(TEXT("Tom moved >900cm from TavernBarStation (far beyond retired 500cm hack)"),
		FVector::Dist(Rig.Tom->GetActorLocation(), Rig.TavernBarStation->GetActorLocation()) > 900.0f);

	TArray<FEGA_MCPToolSignature> FarTools;
	TomAgent->GatherActiveToolSignatures(FarTools);
	TestTrue(TEXT("Refactor 2: Job/Shift preserves Fetch_Ale at >900cm without 500cm cache hack"),
		EGA_ArchRefactorTestInternal::HasToolNamed(FarTools, TEXT("Fetch_Ale")));
	TestTrue(TEXT("Refactor 2: Job/Shift preserves ServeDrink at >900cm without 500cm cache hack"),
		EGA_ArchRefactorTestInternal::HasToolNamed(FarTools, TEXT("ServeDrink")));
	TestTrue(TEXT("HasActiveJobShift remains true while on shift away from counter"), TomAgent->HasActiveJobShift());

	// Verify NM_Client authority guard blocks ClearJobStation
	TomAgent->SetAuthorityOverrideForTesting(false);
	TomAgent->ClearJobStation(Rig.TavernBarStation);
	TestTrue(TEXT("NM_Client cannot clear Job/Shift assignment"), TomAgent->HasActiveJobShift());
	TomAgent->SetAuthorityOverrideForTesting(TOptional<bool>());

	// Explicit server-authoritative ClearJobStation unmounts all job skills & clears assignment cleanly
	TomAgent->ClearJobStation(Rig.TavernBarStation);
	TestFalse(TEXT("ClearJobStation deactivates Job Shift"), TomAgent->HasActiveJobShift());
	TestNull(TEXT("ClearJobStation clears AssignedWorkStationActor"), TomAgent->GetAssignedWorkStationActor());

	TArray<FEGA_MCPToolSignature> PostClearTools;
	TomAgent->GatherActiveToolSignatures(PostClearTools);
	TestFalse(TEXT("Fetch_Ale cleanly unmounted after explicit ClearJobStation"),
		EGA_ArchRefactorTestInternal::HasToolNamed(PostClearTools, TEXT("Fetch_Ale")));
	TestFalse(TEXT("ServeDrink cleanly unmounted after explicit ClearJobStation"),
		EGA_ArchRefactorTestInternal::HasToolNamed(PostClearTools, TEXT("ServeDrink")));

	return true;
}

// ================================================================================================
// Refactor 3: 3-Slot Pauseable / Resumable Action Queue & High-Priority MCP Preemption
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_Refactor3ThreeSlotActionQueuePauseResumeAndPreemptTest,
	"EmbodiedGameAgent.Refactor3.ThreeSlotActionQueuePauseResumeAndPreempt",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_Refactor3ThreeSlotActionQueuePauseResumeAndPreemptTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	EGA_ArchRefactorTestInternal::FEGA_ArchRefactorRig Rig;
	TestTrue(TEXT("ArchRefactor PIE rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	UEGA_AgentComponent* TomAgent = Rig.Tom->GetAgentComponent();
	TestNotNull(TEXT("Tom AgentComponent & MemorySub valid"), (TomAgent && Rig.MemorySub) ? TomAgent : nullptr);
	if (!TomAgent || !Rig.MemorySub) return false;

	// 3A) Queue capacity (3 slots) & authority gate check
	TomAgent->ClearActionPlanQueue();
	for (int32 SlotIdx = 0; SlotIdx < 4; ++SlotIdx)
	{
		FEGA_QueuedActionPlan RoutinePlan;
		RoutinePlan.Priority = EEGA_ActionPlanPriority::Low_Routine;
		RoutinePlan.ActionName = FString::Printf(TEXT("RoutineSlot_%d"), SlotIdx);
		RoutinePlan.Steps = { FEGA_ActionPlanBuilder::MakeWaitStep(1.0f) };
		const bool bAccepted = TomAgent->EnqueueActionPlan(RoutinePlan, /*bSendStateTreeEvent=*/false);
		if (SlotIdx < UEGA_AgentComponent::MaxActionQueueCapacity)
		{
			TestTrue(FString::Printf(TEXT("Queue accepts slot %d within 3-slot cap"), SlotIdx), bAccepted);
		}
		else
		{
			TestFalse(TEXT("4th equal-priority slot rejected at 3-slot cap"), bAccepted);
		}
	}
	TestEqual(TEXT("ActionPlanQueue holds exact 3-slot max capacity"), TomAgent->GetActionPlanQueueNum(), 3);
	TomAgent->ClearActionPlanQueue();

	// 3B) Live PIE Pause & Resume: Seed Goal_ReportCrime -> Pause mid-walk in dialogue -> Resume from exact step!
	TomAgent->ClearActiveDialogueSession();
	TomAgent->ClearPerceivedThreatActor();

	FEGA_MemoryConsolidationOutput SeedOut;
	SeedOut.Operation = EEGA_MemoryOperation::Add;
	SeedOut.EpisodicSummary60 = TEXT("Tom intends to walk to GuardRoderick to report crime.");
	SeedOut.EpisodicImportance = 85.0f;
	SeedOut.RewrittenImpression80 = TEXT("Must inform guard captain promptly.");
	SeedOut.TomorrowAutonomousGoalTag = EGA_Tags::Goal_ReportCrime;
	TestTrue(TEXT("Seed Goal_ReportCrime on NPC_InnkeeperTom"),
		Rig.MemorySub->ApplyLazyConsolidation(TEXT("NPC_InnkeeperTom"), TEXT("Player_Default"), SeedOut, 2));

	// Wait until Tom enters State_ExecuteActionPlan and starts walking (Step 1 = MoveTo GuardRoderick)
	const bool bStartedReportWalk = EGA_ArchRefactorTestInternal::PumpWorldUntil(
		Rig.PlayWorld, 160, 0.05f,
		[&]()
		{
			const FEGA_QueuedActionPlan* ActivePlan = TomAgent->GetActiveActionPlan();
			return ActivePlan
				&& ActivePlan->Priority == EEGA_ActionPlanPriority::Normal_TomorrowGoal
				&& ActivePlan->CurrentStepIndex == 1
				&& TomAgent->GetActiveStateTreeStateDebugString().Contains(TEXT("State_ExecuteActionPlan"));
		});
	TestTrue(TEXT("Tom entered State_ExecuteActionPlan on Goal_ReportCrime and advanced to MoveTo step (CurrentStepIndex == 1)"),
		bStartedReportWalk);

	// Interrupt mid-walk by opening player dialogue!
	Rig.PlayerChar->SetActorLocation(Rig.Tom->GetActorLocation() + FVector(140.0f, 0.0f, 0.0f));
	TomAgent->SetActiveDialogueSession(Rig.PlayerChar, TEXT("Player_Default"));

	const bool bPausedInDialogue = EGA_ArchRefactorTestInternal::PumpWorldUntil(
		Rig.PlayWorld, 60, 0.05f,
		[&]()
		{
			return TomAgent->HasPausedActionPlan()
				&& TomAgent->GetActiveStateTreeStateDebugString().Contains(TEXT("State_ActiveDialogue"));
		});
	TestTrue(TEXT("Opening dialogue paused Normal_TomorrowGoal plan and transitioned to State_ActiveDialogue"), bPausedInDialogue);
	TestNotNull(TEXT("Paused plan still retained in queue"), TomAgent->GetActiveActionPlan());
	if (const FEGA_QueuedActionPlan* PausedPlan = TomAgent->GetActiveActionPlan())
	{
		TestEqual(TEXT("Paused plan preserved exact CurrentStepIndex == 1"), PausedPlan->CurrentStepIndex, 1);
		TestTrue(TEXT("Paused plan marked bPaused == true"), PausedPlan->bPaused);
	}

	// Hold dialogue briefly to verify goal is NOT prematurely completed or discarded
	EGA_ArchRefactorTestInternal::PumpWorld(Rig.PlayWorld, 15, 0.05f);
	TestEqual(TEXT("Tomorrow goal still active while paused in dialogue"),
		TomAgent->QueryAutonomousGoalTag(), EGA_Tags::Goal_ReportCrime.GetTag());

	// Close dialogue -> plan resumes from CurrentStepIndex == 1 and completes Goal_ReportCrime -> Goal_Idle!
	TomAgent->ClearActiveDialogueSession();
	TestFalse(TEXT("Closing dialogue unpaused queued plan immediately"), TomAgent->HasPausedActionPlan());
	TestTrue(TEXT("Closing dialogue made resumed plan executable"), TomAgent->HasExecutableActionPlan());

	const bool bResumedAndCompletedGoal = EGA_ArchRefactorTestInternal::PumpWorldUntil(
		Rig.PlayWorld, 900, 0.05f,
		[&]() { return TomAgent->QueryAutonomousGoalTag() == EGA_Tags::Goal_Idle; });
	TestTrue(TEXT("Resumed Goal_ReportCrime finished walk & reset to Goal_Idle cleanly"), bResumedAndCompletedGoal);

	// 3C) High_MCP_Command preemption clears lower-priority queued plans immediately!
	FEGA_QueuedActionPlan LowerGoalPlan = FEGA_ActionPlanBuilder::BuildTomorrowGoalPlan(EGA_Tags::Goal_RestockGoods);
	TestTrue(TEXT("Enqueued Normal_TomorrowGoal plan"), TomAgent->EnqueueActionPlan(LowerGoalPlan, /*bSendStateTreeEvent=*/false));
	TomAgent->SetActiveDialogueSession(Rig.PlayerChar, TEXT("Player_Default"));
	TestTrue(TEXT("Normal_TomorrowGoal paused while dialogue open"), TomAgent->HasPausedActionPlan());

	FEGA_NavigationOrActionIntentPayload DismissPayload;
	DismissPayload.NPCId = TEXT("NPC_InnkeeperTom");
	DismissPayload.TargetSubjectKey = TEXT("Player_Default");
	DismissPayload.ToolName = TEXT("DismissSuspect");
	TomAgent->DispatchIntentToStateTree(EGA_Tags::StateTreeEvent_Intent_Dismiss, MakeIntentPayloadInstanced(DismissPayload));

	TestEqual(TEXT("High_MCP_Command cleared lower-priority queue and took slot 0 (QueueNum == 1)"),
		TomAgent->GetActionPlanQueueNum(), 1);
	TestTrue(TEXT("Front plan is now running High_MCP_Command"), TomAgent->HasRunningHighPriorityActionPlan());
	if (const FEGA_QueuedActionPlan* PreemptPlan = TomAgent->GetActiveActionPlan())
	{
		TestEqual(TEXT("Preempting plan ActionName == DismissSuspect"), PreemptPlan->ActionName, FString(TEXT("DismissSuspect")));
	}

	return true;
}

// ================================================================================================
// Refactor 4: UE 5.9 Native Utility Selector & Offline LOD 2 Social Gossip Walk
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_Refactor4DailyLifeNativeUtilitySelectorAndGossipWalkTest,
	"EmbodiedGameAgent.Refactor4.DailyLifeNativeUtilitySelectorAndGossipWalk",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEGA_Refactor4DailyLifeNativeUtilitySelectorAndGossipWalkTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	EGA_ArchRefactorTestInternal::FEGA_ArchRefactorRig Rig;
	TestTrue(TEXT("ArchRefactor PIE rig initialized"), Rig.bInitialized);
	if (!Rig.bInitialized) return false;

	UEGA_AgentComponent* TomAgent = Rig.Tom->GetAgentComponent();
	UEGA_AgentComponent* FinnAgent = Rig.BardFinn->GetAgentComponent();
	TestNotNull(TEXT("Tom, Finn, MCPBridge & MemorySub valid"),
		(TomAgent && FinnAgent && Rig.MCPBridgeSub && Rig.MemorySub) ? TomAgent : nullptr);
	if (!TomAgent || !FinnAgent || !Rig.MCPBridgeSub || !Rig.MemorySub) return false;

	// Bind programmable time port so test deterministically sweeps Daytime (10:00) vs Late Night (02:00)
	UEGA_StubTimeWeatherObject* TimeStub = NewObject<UEGA_StubTimeWeatherObject>(Rig.PlayWorld);
	TimeStub->ProgrammableSnapshot.DayIndex = 1;
	TimeStub->ProgrammableSnapshot.HourOfDay = 10.0f;
	TimeStub->ProgrammableSnapshot.WeatherSummary = TEXT("Clear");
	TimeStub->ProgrammableSnapshot.bIsNight = false;
	Rig.MCPBridgeSub->SetTimeWeatherPort(TimeStub);

	// 4A) Verify direct Consideration scoring curves at Daytime (10:00) vs Late Night (02:00)
	const float TomDayWorkScore = FEGA_StateTreeConsideration_DailyLifeUtility::EvaluateScoreForActor(
		Rig.Tom, EEGA_DailyUtilityAxis::WorkAtAssignedStation);
	const float TomDayRestScore = FEGA_StateTreeConsideration_DailyLifeUtility::EvaluateScoreForActor(
		Rig.Tom, EEGA_DailyUtilityAxis::RestOrIdleWatch);
	TestTrue(FString::Printf(TEXT("Daytime 10:00 WorkAtStation (%.2f) > RestOrIdleWatch (%.2f) for Tom"), TomDayWorkScore, TomDayRestScore),
		TomDayWorkScore > TomDayRestScore);

	const float FinnDayWorkScore = FEGA_StateTreeConsideration_DailyLifeUtility::EvaluateScoreForActor(
		Rig.BardFinn, EEGA_DailyUtilityAxis::WorkAtAssignedStation);
	TestEqual(TEXT("Unassigned BardFinn WorkAtStation utility == 0.0 (zero station stealing)"), FinnDayWorkScore, 0.0f);

	// 4B) Live PIE: Daytime 10:00 -> Tom settles into Work_OccupyStation
	const bool bTomWorksDaytime = EGA_ArchRefactorTestInternal::PumpWorldUntil(
		Rig.PlayWorld, 120, 0.05f,
		[&]() { return TomAgent->GetActiveStateTreeStateDebugString().Contains(TEXT("Work_OccupyStation")); });
	TestTrue(TEXT("Utility Selector picks State_WorkAtStation -> Work_OccupyStation at 10:00"), bTomWorksDaytime);

	// 4C) Switch clock to Late Night 02:00 -> Utility Selector flips Tom to State_RestOrEat!
	TimeStub->ProgrammableSnapshot.HourOfDay = 2.0f;
	TimeStub->ProgrammableSnapshot.bIsNight = true;

	const float TomNightWorkScore = FEGA_StateTreeConsideration_DailyLifeUtility::EvaluateScoreForActor(
		Rig.Tom, EEGA_DailyUtilityAxis::WorkAtAssignedStation);
	const float TomNightRestScore = FEGA_StateTreeConsideration_DailyLifeUtility::EvaluateScoreForActor(
		Rig.Tom, EEGA_DailyUtilityAxis::RestOrIdleWatch);
	TestTrue(FString::Printf(TEXT("Late Night 02:00 RestOrIdleWatch (%.2f) > WorkAtStation (%.2f)"), TomNightRestScore, TomNightWorkScore),
		TomNightRestScore > TomNightWorkScore);

	const bool bTomRestsLateNight = EGA_ArchRefactorTestInternal::PumpWorldUntil(
		Rig.PlayWorld, 120, 0.05f,
		[&]() { return TomAgent->GetActiveStateTreeStateDebugString().Contains(TEXT("State_RestOrEat")); });
	TestTrue(TEXT("Native Utility Selector transitions Tom to State_RestOrEat at 02:00"), bTomRestsLateNight);

	// 4D) Switch back to Daytime 10:00 & seed high-importance rumor onto free NPC BardFinn -> State_SocialGossipWalk!
	TimeStub->ProgrammableSnapshot.HourOfDay = 10.0f;
	TimeStub->ProgrammableSnapshot.bIsNight = false;

	// Place WitnessMara nearby (420cm away) so BardFinn walks over smoothly and spreads rumor with 0 LLM calls
	Rig.WitnessMara->SetActorLocation(Rig.BardFinn->GetActorLocation() + FVector(420.0f, 0.0f, 0.0f));
	FinnAgent->ClearActiveDialogueSession();
	if (UEGA_AgentComponent* MaraAgent = Rig.WitnessMara->GetAgentComponent()) MaraAgent->ClearActiveDialogueSession();

	const FString GossipEventId = TEXT("Evt_Refactor4_UtilitySocialGossip");
	FEGA_EpisodicMemorySlot HotRumor;
	HotRumor.NPCId = TEXT("NPC_BardFinn");
	HotRumor.EventId = GossipEventId;
	HotRumor.SourceType = EEGA_EpistemicSourceType::FirstHandWitnessed;
	HotRumor.SourceCredibilityWeight = 1.0f;
	HotRumor.InitialImportance = 88.0f;
	HotRumor.CurrentRetentionScore = 88.0f;
	HotRumor.CreatedDay = 1;
	HotRumor.LastReinforcedDay = 1;
	HotRumor.LocationTag = EGA_Tags::Location_TownSquare;
	HotRumor.SummaryText = TEXT("Finn witnessed a hooded smuggler slip behind the tavern cellar!");
	TestTrue(TEXT("Seed high-importance unshared memory onto BardFinn"),
		Rig.MemorySub->RecordEpisodicMemory(TEXT("NPC_BardFinn"), HotRumor));

	const float FinnGossipScore = FEGA_StateTreeConsideration_DailyLifeUtility::EvaluateScoreForActor(
		Rig.BardFinn, EEGA_DailyUtilityAxis::SocialGossipWalk);
	TestTrue(FString::Printf(TEXT("BardFinn SocialGossipWalk utility (%.2f) > daytime RestOrIdleWatch (0.25)"), FinnGossipScore),
		FinnGossipScore > 0.25f);

	bool bSawGossipWalkState = false;
	const bool bGossipTransferred = EGA_ArchRefactorTestInternal::PumpWorldUntil(
		Rig.PlayWorld, 360, 0.05f,
		[&]()
		{
			if (FinnAgent->GetActiveStateTreeStateDebugString().Contains(TEXT("State_SocialGossipWalk"))) bSawGossipWalkState = true;
			TArray<FEGA_EpisodicMemorySlot> MaraMemories;
			if (!Rig.MemorySub->GetEpisodicMemories(TEXT("NPC_WitnessMara"), MaraMemories)) return false;
			return MaraMemories.ContainsByPredicate([&](const FEGA_EpisodicMemorySlot& Slot) { return Slot.EventId == GossipEventId; });
		});

	TestTrue(TEXT("Utility Selector activated State_SocialGossipWalk on BardFinn"), bSawGossipWalkState);
	TestTrue(TEXT("Offline LOD 2 SocialGossipWalk physically walked to WitnessMara and propagated rumor with 0 LLM calls"), bGossipTransferred);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
