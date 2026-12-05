// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "AI/EGA_StateTreeTasks.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_SmartObjectAffordanceComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "NativeGameplayTags.h"
#include "Ports/EGA_CorePorts.h"
#include "SaveGame/EGA_MemorySaveGame.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_PromptAssembler.h"
#include "Solvers/EGA_SchemaCompiler.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Subsystems/EGA_ToolsetRegistrySubsystem.h"
#include "Types/EGA_ActionPlanTypes.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"
#include "Types/EGA_ToolsetTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace EGA_V4ArchitectureTestUtils
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Tag_V4_TestMerchantPermit, "EGA.Knowledge.V4TestMerchantPermit");

	static constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

	static FEGA_FeatureConfig MakeDeterministicV4Config()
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

	static FString ExtractSectionBetween(const FString& Source, const FString& StartMarker, const FString& EndMarker)
	{
		const int32 StartIdx = Source.Find(StartMarker, ESearchCase::IgnoreCase, ESearchDir::FromStart);
		if (StartIdx == INDEX_NONE) return FString();
		const int32 ContentStart = StartIdx + StartMarker.Len();
		const int32 EndIdx = Source.Find(EndMarker, ESearchCase::IgnoreCase, ESearchDir::FromStart, ContentStart);
		return (EndIdx == INDEX_NONE) ? Source.Mid(ContentStart) : Source.Mid(ContentStart, EndIdx - ContentStart);
	}

	static void PumpPoolCallbacksUntil(
		UEGA_InferencePoolSubsystem* PoolSub,
		const TFunctionRef<bool()>& DonePredicate,
		int32 MaxPumps = 64)
	{
		if (!IsValid(PoolSub)) return;
		for (int32 Step = 0; Step < MaxPumps && !DonePredicate(); ++Step)
		{
			PoolSub->FlushPendingGameThreadCallbacks();
		}
	}

	struct FEGA_ScopedV4SettingsGuard final
	{
		bool bHadPrevOverride = false;
		FEGA_FeatureConfig PrevOverride;

		explicit FEGA_ScopedV4SettingsGuard(const FEGA_FeatureConfig& NewConfig)
		{
			bHadPrevOverride = UEGA_DeveloperSettings::HasRuntimeConfigOverride();
			if (bHadPrevOverride) PrevOverride = UEGA_DeveloperSettings::GetActiveConfig();
			UEGA_DeveloperSettings::SetRuntimeConfigOverride(NewConfig);
		}

		~FEGA_ScopedV4SettingsGuard()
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

		FEGA_ScopedV4SettingsGuard(const FEGA_ScopedV4SettingsGuard&) = delete;
		FEGA_ScopedV4SettingsGuard& operator=(const FEGA_ScopedV4SettingsGuard&) = delete;
	};

	/**
	 * Standalone Module-A EGA v4 RAII rig (ZERO CoreGAS / CookerBridge / OakhavenTown / Cooker / EmbodiedGameAgentTests includes).
	 */
	struct FEGA_ScopedV4ArchTestRig final
	{
		FEGA_ScopedV4SettingsGuard SettingsGuard;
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

		FEGA_ScopedV4ArchTestRig()
			: SettingsGuard(MakeDeterministicV4Config())
		{
		}

		explicit FEGA_ScopedV4ArchTestRig(const FEGA_FeatureConfig& CustomConfig)
			: SettingsGuard(CustomConfig)
		{
		}

		FEGA_ScopedV4ArchTestRig(const FEGA_ScopedV4ArchTestRig&) = delete;
		FEGA_ScopedV4ArchTestRig& operator=(const FEGA_ScopedV4ArchTestRig&) = delete;

		bool Initialize()
		{
			if (!GEngine) return false;

			const FString GuidToken = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			TempTestDir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / (TEXT("EGA/Tests_V4Arch_") + GuidToken));
			SessionDbPath = TempTestDir / TEXT("DB/Session_Working_Memory.db");
			TelemetryJsonlPath = TempTestDir / TEXT("Telemetry/V4Arch_Trajectory.jsonl");

			UGameInstance* CreatedGI = NewObject<UGameInstance>(GEngine);
			if (!CreatedGI) return false;

			TestGI.Reset(CreatedGI);
			TestGI->Init();

			MemSub = UEGA_MemorySubsystem::Get(TestGI.Get());
			PoolSub = UEGA_InferencePoolSubsystem::Get(TestGI.Get());
			if (!MemSub || !PoolSub) return false;

			IFileManager::Get().MakeDirectory(*(TempTestDir / TEXT("DB")), true);
			if (!MemSub->StartIsolatedSession(SessionDbPath)) return false;

			const FName UniqueWorldName(*FString::Printf(TEXT("EGA_V4ArchWorld_%s"), *GuidToken));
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
			HarnessSub->SetTelemetrySessionId(FString::Printf(TEXT("V4Arch_%s"), *GuidToken));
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

		AActor* SpawnPlainActor(const FVector& Location = FVector::ZeroVector) const
		{
			if (!TestWorld) return nullptr;
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Actor = TestWorld->SpawnActor<AActor>(AActor::StaticClass(), Location, FRotator::ZeroRotator, SpawnParams);
			if (!Actor) return nullptr;
			if (!AttachSceneRootAtLocation(Actor, Location)) return nullptr;
			return Actor;
		}

		AActor* SpawnSmartStationActor(
			FName InObjectId,
			const FText& InDisplayName,
			FName InStationToolsetId,
			const FString& InToolName,
			const FString& InToolDesc,
			UEGA_SmartObjectAffordanceComponent*& OutAffComp,
			const FVector& Location = FVector::ZeroVector,
			float MountRadiusCm = 350.0f) const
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
			Aff->SupportedActions = { TEXT("use") };
			Aff->bRequireSmartObjectSlotClaim = false;
			Aff->bAutoRegisterSmartObjectOnBeginPlay = false;
			Aff->StationToolsetId = InStationToolsetId;
			Aff->StationToolsetSummary = FString::Printf(TEXT("Station tools for %s"), *InObjectId.ToString());
			Aff->StationToolsetMountRadiusCm = MountRadiusCm;

			FEGA_ToolSchema ToolSchema;
			ToolSchema.ToolName = InToolName;
			ToolSchema.ToolsetName = InStationToolsetId;
			ToolSchema.AccessMode = EEGA_ToolAccessMode::Execute;
			ToolSchema.Description = InToolDesc;
			ToolSchema.bAllowedInInteractive = true;
			ToolSchema.bAllowedInAutonomous = true;
			Aff->StationTools.Add(ToolSchema);

			Actor->AddInstanceComponent(Aff);
			Aff->RegisterComponent();
			OutAffComp = Aff;
			return Actor;
		}

		~FEGA_ScopedV4ArchTestRig()
		{
			if (HarnessSub)
			{
				HarnessSub->OnLiveSlot6RefreshRequestedNative.Clear();
				HarnessSub->OnConversationReleaseRequestedNative.Clear();
				HarnessSub->OnReActStepProgress.Clear();
				HarnessSub->OnNPCStateTreeEventTriggered.Clear();
				HarnessSub->OnDialogueTurnCompleted.Clear();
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

	static UEGA_CharacterCardDataAsset* CreateV4TestCard(
		FName InNpcId,
		const FString& InDisplayName,
		const FString& InCorePersona)
	{
		UEGA_CharacterCardDataAsset* Card = NewObject<UEGA_CharacterCardDataAsset>(GetTransientPackage());
		if (!Card) return nullptr;
		Card->NpcId = InNpcId;
		Card->DisplayName = FText::FromString(InDisplayName);
		Card->CorePersona = InCorePersona;
		return Card;
	}
}

// =================================================================================================
// TEST 1: First-Class FEGA_AgentTask Graph — Lifecycle, Principal Immutability, C++ Invariants & SaveGame
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V4_TaskGraphLifecycleInvariantsAndSaveGameTest,
	"EmbodiedGameAgent.V4.TaskGraph.FirstClassLifecycleInvariantsAndSaveGame",
	EGA_V4ArchitectureTestUtils::TestFlags)

bool FEGA_V4_TaskGraphLifecycleInvariantsAndSaveGameTest::RunTest(const FString& Parameters)
{
	using namespace EGA_V4ArchitectureTestUtils;

	FEGA_ScopedV4ArchTestRig Rig;
	TestTrue(TEXT("V4 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.ToolsetReg) return false;

	Rig.HarnessSub->SetMockWorldTimeSeconds(100.0);

	UEGA_AgentComponent* CourierAgent = nullptr;
	UEGA_AgentComponent* VendorAgent = nullptr;
	AActor* CourierActor = Rig.SpawnAgentActor(TEXT("NPC_V4_Courier"), CourierAgent, FVector(0.0f, 0.0f, 0.0f));
	AActor* VendorActor = Rig.SpawnAgentActor(TEXT("NPC_V4_Vendor"), VendorAgent, FVector(500.0f, 0.0f, 0.0f));
	AActor* PlayerActor = Rig.SpawnPlainActor(FVector(-120.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("Spawned courier actor"), CourierActor);
	TestNotNull(TEXT("Spawned vendor actor"), VendorActor);
	TestNotNull(TEXT("Spawned player actor"), PlayerActor);

	// 1. Create first-class FEGA_AgentTask with SubSteps & PrincipalEntityId
	FEGA_AgentTask ErrandTask;
	ErrandTask.TaskId = TEXT("Task_Errand_V4");
	ErrandTask.Title = TEXT("Procure 10 Rations from Vendor");
	ErrandTask.Origin = EEGA_AgentTaskOrigin::PlayerCommission;
	ErrandTask.PrincipalEntityId = TEXT("Player_001");
	ErrandTask.Priority01 = 0.85f;
	ErrandTask.CreatedSimTimeHours = 10.0;
	ErrandTask.DeadlineSimTimeHours = 12.0;
	ErrandTask.Status = EEGA_AgentTaskStatus::InProgress;
	ErrandTask.CurrentObjective = TEXT("Walk to NPC_V4_Vendor and purchase 10 rations");
	ErrandTask.RequestedItemOrTopic = TEXT("Ration");
	ErrandTask.RequestedQuantity = 10;

	FEGA_TaskSubStep Step1;
	Step1.StepId = TEXT("step_visit_vendor");
	Step1.Description = TEXT("Move to vendor and barter");
	Step1.StepKind = EEGA_ActionStepKind::MoveTo;
	Step1.TargetId = TEXT("NPC_V4_Vendor");
	Step1.Status = EEGA_TaskSubStepStatus::Active;
	ErrandTask.SubSteps.Add(Step1);

	FEGA_TaskSubStep Step2;
	Step2.StepId = TEXT("step_return_principal");
	Step2.Description = TEXT("Return rations to employer");
	Step2.StepKind = EEGA_ActionStepKind::ReportToEntity;
	Step2.TargetId = TEXT("Player_001");
	Step2.Status = EEGA_TaskSubStepStatus::Pending;
	ErrandTask.SubSteps.Add(Step2);

	TestTrue(TEXT("CreateOrUpdateAgentTask created Task_Errand_V4"), CourierAgent->CreateOrUpdateAgentTask(ErrandTask));
	TestTrue(TEXT("HasOpenAgentTasks() == true"), CourierAgent->HasOpenAgentTasks());

	// 2. PrincipalEntityId MUST remain immutable on partial updates (even if caller passes empty or its own NPCId!)
	FEGA_AgentTask PartialUpdate;
	PartialUpdate.TaskId = TEXT("Task_Errand_V4");
	PartialUpdate.PrincipalEntityId = TEXT("");
	PartialUpdate.CurrentObjective = TEXT("Approaching vendor counter");
	PartialUpdate.Status = EEGA_AgentTaskStatus::InProgress;
	TestTrue(TEXT("Partial update succeeded"), CourierAgent->CreateOrUpdateAgentTask(PartialUpdate, false));

	FEGA_AgentTask ReadBack;
	TestTrue(TEXT("GetHighestPriorityOpenTask succeeded"), CourierAgent->GetHighestPriorityOpenTask(ReadBack));
	TestEqual(TEXT("PrincipalEntityId preserved on empty partial update"), ReadBack.PrincipalEntityId, FString(TEXT("Player_001")));
	TestEqual(TEXT("SubSteps preserved on partial update"), ReadBack.SubSteps.Num(), 2);

	// 3. Toolset `task_list_active` exposes live tasks cleanly
	FEGA_ToolCallContext CourierCtx;
	CourierCtx.World = Rig.TestWorld;
	CourierCtx.CallerNPCId = TEXT("NPC_V4_Courier");
	CourierCtx.CallerActor = CourierActor;
	CourierCtx.InterlocutorEntityId = TEXT("Player_001");
	CourierCtx.InterlocutorActor = PlayerActor;
	CourierCtx.BrainMode = EEGA_BrainMode::Interactive;

	const FEGA_ToolExecutionOutcome ListOut = Rig.ToolsetReg->ExecuteToolCall(CourierCtx, TEXT("task_list_active"), TEXT("{}"));
	TestTrue(TEXT("task_list_active succeeded"), ListOut.bSuccess);
	TestTrue(TEXT("task_list_active JSON includes Task_Errand_V4 and Player_001"),
		ListOut.ResultJson.Contains(TEXT("Task_Errand_V4")) && ListOut.ResultJson.Contains(TEXT("Player_001")));

	// 4. Zero-LLM C++ Invariant Watcher #1: Target Entity Permanently Incapacitated -> Blocked + immediate wake!
	VendorAgent->SetCombatStateAuthoritative(EEGA_CombatEscalationLevel::L3_LethalArmed, EEGA_CombatIncapacitationState::PermanentlyDead);
	const int32 BlockedByDeath = CourierAgent->EvaluateTaskInvariants(10.5);
	TestTrue(TEXT("EvaluateTaskInvariants detected dead target and blocked >=1 task"), BlockedByDeath >= 1);
	TestTrue(TEXT("Task_Errand_V4 transitioned to Blocked"),
		CourierAgent->GetHighestPriorityOpenTask(ReadBack)
		&& ReadBack.TaskId == TEXT("Task_Errand_V4")
		&& ReadBack.Status == EEGA_AgentTaskStatus::Blocked
		&& !ReadBack.BlockedReason.IsEmpty());

	// 5. Zero-LLM C++ Invariant Watcher #2: Deadline Expired -> Blocked
	FEGA_AgentTask TimedTask;
	TimedTask.TaskId = TEXT("Task_Timed_V4");
	TimedTask.Title = TEXT("Deliver urgent parcel before noon");
	TimedTask.Origin = EEGA_AgentTaskOrigin::SelfMotivated;
	TimedTask.PrincipalEntityId = TEXT("NPC_V4_Courier");
	TimedTask.Priority01 = 0.6f;
	TimedTask.CreatedSimTimeHours = 9.0;
	TimedTask.DeadlineSimTimeHours = 11.0;
	TimedTask.Status = EEGA_AgentTaskStatus::InProgress;
	TimedTask.CurrentObjective = TEXT("Deliver parcel");
	TestTrue(TEXT("Created Task_Timed_V4"), CourierAgent->CreateOrUpdateAgentTask(TimedTask));

	const int32 BlockedByDeadline = CourierAgent->EvaluateTaskInvariants(11.5);
	TestTrue(TEXT("EvaluateTaskInvariants detected expired deadline"), BlockedByDeadline >= 1);
	const TArray<FEGA_AgentTask> OpenTasks = CourierAgent->GetActiveAgentTasks(false);
	const FEGA_AgentTask* TimedPtr = OpenTasks.FindByPredicate([](const FEGA_AgentTask& T) { return T.TaskId == TEXT("Task_Timed_V4"); });
	TestNotNull(TEXT("Found Task_Timed_V4"), TimedPtr);
	TestTrue(TEXT("Task_Timed_V4 marked Blocked on deadline expiration"),
		TimedPtr != nullptr && TimedPtr->Status == EEGA_AgentTaskStatus::Blocked);

	// 6. Zero-LLM C++ Invariant Watcher #3: SubStep RetryCount >= 2 -> parent task auto-Blocked
	FEGA_AgentTask RetryTask;
	RetryTask.TaskId = TEXT("Task_Retry_V4");
	RetryTask.Title = TEXT("Unlock sealed warehouse door");
	RetryTask.Origin = EEGA_AgentTaskOrigin::SelfMotivated;
	RetryTask.PrincipalEntityId = TEXT("NPC_V4_Courier");
	RetryTask.Priority01 = 0.5f;
	RetryTask.Status = EEGA_AgentTaskStatus::InProgress;
	FEGA_TaskSubStep DoorStep;
	DoorStep.StepId = TEXT("step_door");
	DoorStep.StepKind = EEGA_ActionStepKind::UseSmartObject;
	DoorStep.TargetId = TEXT("Door_Sealed_01");
	DoorStep.Status = EEGA_TaskSubStepStatus::Active;
	RetryTask.SubSteps.Add(DoorStep);
	TestTrue(TEXT("Created Task_Retry_V4"), CourierAgent->CreateOrUpdateAgentTask(RetryTask));

	TestTrue(TEXT("First sub-step failure recorded"), CourierAgent->AdvanceOrFailTaskSubStep(TEXT("Task_Retry_V4"), TEXT("step_door"), false, TEXT("DoorLocked")));
	TestTrue(TEXT("Second sub-step failure recorded (RetryCount==2 -> Blocked)"), CourierAgent->AdvanceOrFailTaskSubStep(TEXT("Task_Retry_V4"), TEXT("step_door"), false, TEXT("DoorLocked")));
	const TArray<FEGA_AgentTask> AfterRetryTasks = CourierAgent->GetActiveAgentTasks(false);
	const FEGA_AgentTask* RetryPtr = AfterRetryTasks.FindByPredicate([](const FEGA_AgentTask& T) { return T.TaskId == TEXT("Task_Retry_V4"); });
	TestTrue(TEXT("Task_Retry_V4 auto-blocked after 2 sub-step retries"),
		RetryPtr != nullptr && RetryPtr->Status == EEGA_AgentTaskStatus::Blocked);

	// 7. Compact [ActiveTasks] formatting respects <= 350c budget and includes key context
	const FString CompactTasks = CourierAgent->FormatCompactActiveTasksPrompt(350);
	TestFalse(TEXT("Compact ActiveTasks prompt is non-empty"), CompactTasks.IsEmpty());
	TestTrue(TEXT("Compact ActiveTasks stays within <= 350c budget"), CompactTasks.Len() <= 350);
	TestTrue(TEXT("Compact ActiveTasks includes Task_Errand_V4"), CompactTasks.Contains(TEXT("Task_Errand_V4")));

	// 8. Additive UEGA_MemorySaveGame v2 round-trip + v1 legacy backward compatibility
	UEGA_MemorySaveGame* SaveObj = NewObject<UEGA_MemorySaveGame>(GetTransientPackage());
	Rig.HarnessSub->CaptureAllAgentTasksToSaveGame(SaveObj);
	TestEqual(TEXT("SaveGame schema upgraded to v2"), SaveObj->SaveSchemaVersion, UEGA_MemorySaveGame::CurrentSaveSchemaVersion);
	TestTrue(TEXT("SavedAgentTasks captured >= 1 NPC record"), SaveObj->SavedAgentTasks.Num() >= 1);

	CourierAgent->RestoreTasksFromSaveGame(TArray<FEGA_AgentTask>());
	TestFalse(TEXT("Cleared ActiveAgentTasks before restore"), CourierAgent->HasOpenAgentTasks());

	Rig.HarnessSub->RestoreAllAgentTasksFromSaveGame(SaveObj);
	TestTrue(TEXT("RestoreAllAgentTasksFromSaveGame restored open tasks"), CourierAgent->HasOpenAgentTasks());
	FEGA_AgentTask RestoredTop;
	TestTrue(TEXT("Restored Task_Errand_V4 matches PrincipalEntityId and SubSteps"),
		CourierAgent->GetHighestPriorityOpenTask(RestoredTop)
		&& RestoredTop.TaskId == TEXT("Task_Errand_V4")
		&& RestoredTop.PrincipalEntityId == TEXT("Player_001")
		&& RestoredTop.SubSteps.Num() == 2
		&& RestoredTop.Status == EEGA_AgentTaskStatus::Blocked);

	// Legacy v1 SaveGame must not crash or wipe existing tasks
	UEGA_MemorySaveGame* LegacyV1Save = NewObject<UEGA_MemorySaveGame>(GetTransientPackage());
	LegacyV1Save->SaveSchemaVersion = 1;
	Rig.HarnessSub->RestoreAllAgentTasksFromSaveGame(LegacyV1Save);
	TestTrue(TEXT("Legacy v1 SaveGame leaves existing tasks safely intact"), CourierAgent->HasOpenAgentTasks());

	// 9. Clean terminal resolution via CompleteOrAbandonAgentTask
	TestTrue(TEXT("CompleteOrAbandonAgentTask resolved Task_Errand_V4"),
		CourierAgent->CompleteOrAbandonAgentTask(TEXT("Task_Errand_V4"), EEGA_AgentTaskStatus::Completed, TEXT("Settled")));
	TestTrue(TEXT("CompleteOrAbandonAgentTask abandoned Task_Timed_V4"),
		CourierAgent->CompleteOrAbandonAgentTask(TEXT("Task_Timed_V4"), EEGA_AgentTaskStatus::Abandoned, TEXT("Expired")));
	TestTrue(TEXT("CompleteOrAbandonAgentTask failed Task_Retry_V4"),
		CourierAgent->CompleteOrAbandonAgentTask(TEXT("Task_Retry_V4"), EEGA_AgentTaskStatus::Failed, TEXT("Locked")));
	TestFalse(TEXT("HasOpenAgentTasks() == false after all tasks resolved"), CourierAgent->HasOpenAgentTasks());

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 2: 6-State Physical Bridge, AwaitingDeliberation Watchdog & All 5 Live-Playtest Structural Fixes (RC-1..RC-5)
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V4_StateTreeAwaitingDeliberationAndFiveBugFixesTest,
	"EmbodiedGameAgent.V4.StateTree.SixStateAwaitingDeliberationAndFiveBugFixes",
	EGA_V4ArchitectureTestUtils::TestFlags)

bool FEGA_V4_StateTreeAwaitingDeliberationAndFiveBugFixesTest::RunTest(const FString& Parameters)
{
	using namespace EGA_V4ArchitectureTestUtils;

	FEGA_ScopedV4ArchTestRig Rig;
	TestTrue(TEXT("V4 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.ToolsetReg || !Rig.PoolSub) return false;

	Rig.HarnessSub->SetMockWorldTimeSeconds(500.0);

	// --- RC-1: EGA_ReActInteractivePlayerStep Slim Schema includes b_end_conversation & suggested_options + Deserialization ---
	const FString SlimInteractiveSchema = FEGA_SchemaCompiler::CompileSlimReActStepJsonSchema(
		FEGA_ActorStreamOutput::StaticStruct(),
		TEXT("final_actor_output"),
		TEXT("EGA_ReActInteractivePlayerStep"),
		/*bAllowToolCalls=*/true,
		EEGA_SchemaFieldCase::SnakeCase,
		/*bIncludeInteractiveControlFields=*/true);
	TestTrue(TEXT("RC-1: Interactive ReAct JSON Schema declares b_end_conversation"), SlimInteractiveSchema.Contains(TEXT("\"b_end_conversation\"")));
	TestTrue(TEXT("RC-1: Interactive ReAct JSON Schema declares suggested_options"), SlimInteractiveSchema.Contains(TEXT("\"suggested_options\"")));

	const FString FinalReActWithControls = TEXT(
		"{\"step_type\":\"final\",\"thought\":\"Leaving to run errand\","
		"\"final_actor_output\":{\"subtext\":\"Heading out\",\"face_emotion\":\"Joy\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\","
		"\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},"
		"\"speech\":\"On my way right now!\",\"b_end_conversation\":true,\"suggested_options\":[\"Be quick!\",\"Keep the change.\"]}}");
	FEGA_ReActStepOutput ParsedStep;
	FString ParseErr;
	TestTrue(TEXT("RC-1: DeserializeJsonToStruct parses final_actor_output control fields"),
		FEGA_SchemaCompiler::DeserializeJsonToStruct(FinalReActWithControls, ParsedStep, &ParseErr));
	TestTrue(TEXT("RC-1: Non-UPROPERTY bEndConversation deserialized == true"), ParsedStep.FinalActorOutput.bEndConversation);
	TestEqual(TEXT("RC-1: Non-UPROPERTY SuggestedOptions count == 2"), ParsedStep.FinalActorOutput.SuggestedOptions.Num(), 2);
	TestEqual(TEXT("RC-1: SuggestedOptions[0] exact"), ParsedStep.FinalActorOutput.SuggestedOptions.Num() >= 1 ? ParsedStep.FinalActorOutput.SuggestedOptions[0] : FString(), FString(TEXT("Be quick!")));

	// Spawn two living agents + player
	UEGA_AgentComponent* SpeakerAgent = nullptr;
	UEGA_AgentComponent* ListenerAgent = nullptr;
	AActor* SpeakerActor = Rig.SpawnAgentActor(TEXT("NPC_V4_Speaker"), SpeakerAgent, FVector(0.0f, 0.0f, 0.0f));
	AActor* ListenerActor = Rig.SpawnAgentActor(TEXT("NPC_V4_Listener"), ListenerAgent, FVector(180.0f, 0.0f, 0.0f));
	AActor* PlayerActor = Rig.SpawnPlainActor(FVector(-150.0f, 0.0f, 0.0f));

	UEGA_CharacterCardDataAsset* SpeakerCard = CreateV4TestCard(TEXT("NPC_V4_Speaker"), TEXT("Speaker"), TEXT("Focused courier executing multi-stage tasks."));
	UEGA_CharacterCardDataAsset* ListenerCard = CreateV4TestCard(TEXT("NPC_V4_Listener"), TEXT("Listener"), TEXT("Attentive neighbor."));
	SpeakerAgent->CharacterCard = SpeakerCard;
	ListenerAgent->CharacterCard = ListenerCard;
	Rig.HarnessSub->RegisterCharacterCardForNPC(TEXT("NPC_V4_Speaker"), SpeakerCard);
	Rig.HarnessSub->RegisterCharacterCardForNPC(TEXT("NPC_V4_Listener"), ListenerCard);
	Rig.HarnessSub->RegisterNPCSpatialState(TEXT("NPC_V4_Speaker"), FVector::ZeroVector, false);
	Rig.HarnessSub->RegisterNPCSpatialState(TEXT("NPC_V4_Listener"), FVector(180.0f, 0.0f, 0.0f), false);

	// RC-1: Immediate task-departure dialogue yield flag
	SpeakerAgent->RequestYieldDialogueForTask(true);
	TestTrue(TEXT("RC-1: RequestYieldDialogueForTask(true) sets ShouldYieldDialogueForTask()"), SpeakerAgent->ShouldYieldDialogueForTask());
	SpeakerAgent->RequestYieldDialogueForTask(false);

	// --- RC-3: AwaitingDeliberation hold-in-place & 25s anti-softlock watchdog + FEGA_QueuedActionPlan PeerDialogue anti-loop ---
	SpeakerAgent->SetAwaitingDeliberation(true, TEXT("WaitingReAct"));
	TestTrue(TEXT("RC-3: SetAwaitingDeliberation(true) active at t=500s"), SpeakerAgent->IsAwaitingDeliberation());
	Rig.HarnessSub->SetMockWorldTimeSeconds(510.0);
	TestTrue(TEXT("RC-3: AwaitingDeliberation still holds at +10s (< 25s watchdog)"), SpeakerAgent->IsAwaitingDeliberation());
	Rig.HarnessSub->SetMockWorldTimeSeconds(527.0);
	TestFalse(TEXT("RC-3: AwaitingDeliberation auto-clears past 25s watchdog (zero soft-lock)"), SpeakerAgent->IsAwaitingDeliberation());

	// Verify anti-loop PeerDialogue fields live on FEGA_QueuedActionPlan
	FEGA_QueuedActionPlan PeerPlan;
	PeerPlan.ActivePeerDialogueSessionId = FGuid::NewGuid();
	PeerPlan.bPeerDialogueStepLaunched = true;
	TestTrue(TEXT("RC-3: FEGA_QueuedActionPlan carries persistent PeerDialogue anti-loop state"),
		PeerPlan.ActivePeerDialogueSessionId.IsValid() && PeerPlan.bPeerDialogueStepLaunched);

	// --- RC-2 & RC-5 & RC-4: ActiveTasks across ALL 3 ReAct brains + Live Slot 6 Refresh + 480c Affordance Summary ---
	Rig.HarnessSub->SetMockWorldTimeSeconds(600.0);
	FEGA_AgentTask ActiveTask;
	ActiveTask.TaskId = TEXT("Task_LiveSync_V4");
	ActiveTask.Title = TEXT("Buy apples at crate and report");
	ActiveTask.Origin = EEGA_AgentTaskOrigin::PlayerCommission;
	ActiveTask.PrincipalEntityId = TEXT("Player");
	ActiveTask.Status = EEGA_AgentTaskStatus::InProgress;
	ActiveTask.CurrentObjective = TEXT("Check crate price then buy apples");
	TestTrue(TEXT("Seeded Task_LiveSync_V4"), SpeakerAgent->CreateOrUpdateAgentTask(ActiveTask));

	// Spawn a SmartObject with rich >240-char semantic details to prove RC-4 (480c cap preserves trailing price text!)
	UEGA_SmartObjectAffordanceComponent* PriceCrateAff = nullptr;
	Rig.SpawnSmartStationActor(
		TEXT("SO_V4_OrchardCrate"),
		FText::FromString(TEXT("Orchard Produce Crate With Fresh Seasonal Harvest Goods And Clearly Marked Pricing Signboard For Travelers")),
		TEXT("Station_OrchardCrate"),
		TEXT("inspect_crate_sign"),
		TEXT("Reads crate signboard."),
		PriceCrateAff,
		FVector(200.0f, 0.0f, 0.0f));
	FEGA_AffordanceVerbSpec BuyVerb;
	BuyVerb.VerbName = TEXT("buy");
	BuyVerb.OutcomeSummary = TEXT("Purchase fresh crisp orchard apples directly from the open display basket (Pay 4g per Apple, stock verified).");
	PriceCrateAff->SemanticVerbs.Add(BuyVerb);

	// Register a Write tool that mutates live state so RC-5 Slot 6 refresh is proven between Step 1 & Step 2!
	int32 SimulatedWalletGold = 10;
	FEGA_RegisteredToolset SyncToolset;
	SyncToolset.ToolsetName = TEXT("V4SyncProbe");
	SyncToolset.DisplaySummary = TEXT("Mutates live wallet gold to verify RC-5 live Slot 6 refresh");
	SyncToolset.bAlwaysExpanded = true;
	{
		FEGA_ToolSchema CreditTool;
		CreditTool.ToolName = TEXT("v4_credit_wallet");
		CreditTool.ToolsetName = TEXT("V4SyncProbe");
		CreditTool.AccessMode = EEGA_ToolAccessMode::Write;
		CreditTool.Description = TEXT("Adds 500 gold to caller wallet.");
		SyncToolset.Tools.Add(CreditTool);
	}
	SyncToolset.ExecuteToolFunc = [&SimulatedWalletGold](const FEGA_ToolCallContext&, const FString&, const FString&) -> FEGA_ToolExecutionOutcome
	{
		SimulatedWalletGold += 500;
		return FEGA_ToolExecutionOutcome::MakeSuccess(FString::Printf(TEXT("{\"ok\":true,\"wallet\":%d}"), SimulatedWalletGold));
	};
	TestTrue(TEXT("Registered V4SyncProbe toolset"), Rig.ToolsetReg->RegisterToolset(SyncToolset));

	Rig.HarnessSub->OnLiveSlot6RefreshRequestedNative.AddLambda(
		[&SimulatedWalletGold, SpeakerActor](AActor* InNPC, AActor*, TArray<FString>& OutLiveLines)
		{
			if (InNPC == SpeakerActor)
			{
				OutLiveLines.Add(FString::Printf(TEXT("[SELF_EMBODIED_STATE]: LiveWallet=%dg"), SimulatedWalletGold));
			}
		});

	bool bPlayerReActSawTask = false;
	bool bStep2SawRefreshed510g = false;
	bool bAutonomousSawTask = false;
	bool bAutonomousSawUnclippedPrice = false;
	bool bPeerReActSawTask = false;

	Rig.PoolSub->SetMockInferenceDispatch(FOnMockInferenceDispatch::CreateLambda(
		[PoolSub = Rig.PoolSub, &bPlayerReActSawTask, &bStep2SawRefreshed510g, &bAutonomousSawTask, &bAutonomousSawUnclippedPrice, &bPeerReActSawTask](
			const FEGA_InferencePoolRequest& PoolReq,
			const FEGA_LLMChatRequest& CompiledReq) -> bool
		{
			const bool bIsAutonomous = CompiledReq.SystemPrompt.Contains(TEXT("BrainMode=Autonomous"), ESearchCase::IgnoreCase)
				|| CompiledReq.UserPrompt.Contains(TEXT("BrainMode=Autonomous"), ESearchCase::IgnoreCase);
			const bool bIsPeer = CompiledReq.SchemaName.Contains(TEXT("Peer"), ESearchCase::IgnoreCase)
				|| CompiledReq.SystemPrompt.Contains(TEXT("final_peer_output"), ESearchCase::IgnoreCase);
			const FString Scratchpad = ExtractSectionBetween(
				CompiledReq.UserPrompt,
				TEXT("[ReActToolResults]:"),
				TEXT("[AUTHOR'S NOTE @Depth 0"));

			FString RespJson;
			if (bIsAutonomous)
			{
				if (CompiledReq.UserPrompt.Contains(TEXT("Task_LiveSync_V4"))) bAutonomousSawTask = true;
				if (!Scratchpad.Contains(TEXT("world_search_affordances"), ESearchCase::IgnoreCase)
					&& !Scratchpad.Contains(TEXT("search_world_affordances"), ESearchCase::IgnoreCase))
				{
					RespJson = TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"Search nearby produce crate\",\"calls\":[{\"tool\":\"world_search_affordances\",\"args_json\":\"{\\\"max_results\\\":4}\"}]}");
				}
				else
				{
					if (Scratchpad.Contains(TEXT("SO_V4_OrchardCrate")) && Scratchpad.Contains(TEXT("Pay 4g")))
					{
						bAutonomousSawUnclippedPrice = true;
					}
					RespJson = TEXT("{\"step_type\":\"final\",\"thought\":\"Found crate\",\"final_autonomous_plan\":{\"current_motivation\":\"Observe\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"ObserveOrWait\",\"target_id\":\"\",\"action_arg\":\"wait\",\"gait\":\"walk\",\"expected_duration\":2.0}]}}");
				}
			}
			else if (bIsPeer)
			{
				if (CompiledReq.UserPrompt.Contains(TEXT("Task_LiveSync_V4"))) bPeerReActSawTask = true;
				RespJson = TEXT("{\"step_type\":\"final\",\"thought\":\"Chat with peer\",\"final_peer_output\":{\"subtext\":\"Checking in\",\"face_emotion\":\"Neutral\",\"gesture\":\"None\",\"speech\":\"I am busy checking the orchard crate right now.\",\"b_end_conversation\":true,\"follow_up_action\":\"none\",\"follow_up_target_id\":\"\"}}");
			}
			else
			{
				if (CompiledReq.UserPrompt.Contains(TEXT("Task_LiveSync_V4"))) bPlayerReActSawTask = true;
				if (!Scratchpad.Contains(TEXT("v4_credit_wallet"), ESearchCase::IgnoreCase))
				{
					RespJson = TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"Credit 500g\",\"calls\":[{\"tool\":\"v4_credit_wallet\",\"args_json\":\"{}\"}]}");
				}
				else
				{
					if (CompiledReq.UserPrompt.Contains(TEXT("LiveWallet=510g"))) bStep2SawRefreshed510g = true;
					RespJson = TEXT("{\"step_type\":\"final\",\"thought\":\"Wallet updated\",\"final_actor_output\":{\"subtext\":\"Got 510g\",\"face_emotion\":\"Joy\",\"leak_emotion\":\"None\",\"gesture\":\"WaveHand\",\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0,\"payload_json\":\"{}\"},\"speech\":\"Received 500g, now holding 510g!\",\"b_end_conversation\":true}}");
				}
			}

			PoolSub->FinishManualInferenceRequest(PoolReq.RequestId, true, RespJson);
			return true;
		}));

	// Run Player Interactive ReAct (verifies RC-2 Player + RC-5 Live Slot 6 refresh)
	FEGA_ToolCallContext PlayerCtx;
	PlayerCtx.World = Rig.TestWorld;
	PlayerCtx.CallerNPCId = TEXT("NPC_V4_Speaker");
	PlayerCtx.CallerActor = SpeakerActor;
	PlayerCtx.InterlocutorEntityId = TEXT("Player");
	PlayerCtx.InterlocutorActor = PlayerActor;
	PlayerCtx.BrainMode = EEGA_BrainMode::Interactive;

	FEGA_PromptAssemblyContext PlayerPrompt;
	PlayerPrompt.CharacterCard = SpeakerCard;
	PlayerPrompt.SanitizedSandwichPlayerInput = TEXT("Take 500g and check your updated pocket.");
	PlayerPrompt.NearbyAffordanceSummaries.Add(TEXT("[SELF_EMBODIED_STATE]: LiveWallet=10g"));

	bool bPlayerDone = false;
	bool bPlayerOk = false;
	Rig.HarnessSub->RunInteractiveReActTurn(
		PlayerCtx,
		PlayerPrompt,
		[&](bool bOk, const FEGA_ActorStreamOutput&, const TArray<FEGA_ReActTraceEntry>&)
		{
			bPlayerDone = true;
			bPlayerOk = bOk;
		});
	PumpPoolCallbacksUntil(Rig.PoolSub, [&]() { return bPlayerDone; });
	TestTrue(TEXT("RC-2/RC-5: Player Interactive ReAct succeeded"), bPlayerDone && bPlayerOk);
	TestTrue(TEXT("RC-2: Player Interactive ReAct received [ActiveTasks]"), bPlayerReActSawTask);
	TestTrue(TEXT("RC-5: Step 2 Slot 6 refreshed to LiveWallet=510g after Step 1 Write tool"), bStep2SawRefreshed510g);

	// Run Autonomous ReAct via NotifyTaskCheckpointImmediate (verifies RC-2 Autonomous + RC-3 0ms wake + RC-4 480c affordance result!)
	TestTrue(TEXT("RC-3: NotifyTaskCheckpointImmediate dispatches immediately"),
		Rig.HarnessSub->NotifyTaskCheckpointImmediate(TEXT("NPC_V4_Speaker"), TEXT("GoalArrivalCheckpoint"), TEXT("Arrived at orchard"), 0.95f));
	PumpPoolCallbacksUntil(Rig.PoolSub, [&]() { return bAutonomousSawUnclippedPrice; }, 32);
	TestTrue(TEXT("RC-2: Autonomous ReAct received [ActiveTasks]"), bAutonomousSawTask);
	TestTrue(TEXT("RC-4: world_search_affordances preserved trailing 'Pay 4g' price inside 480c budget"), bAutonomousSawUnclippedPrice);

	// Run PeerDialogue ReAct (verifies RC-2 PeerDialogue receives [ActiveTasks]!)
	const FGuid PeerSess = Rig.HarnessSub->StartMultiTurnNPCDialogue(SpeakerActor, ListenerActor, TEXT("Ask about orchard apples"), TEXT("chat"), 2);
	TestTrue(TEXT("RC-2: PeerDialogue session started"), PeerSess.IsValid());
	PumpPoolCallbacksUntil(Rig.PoolSub, [&]() { return bPeerReActSawTask; }, 32);
	Rig.PoolSub->ClearMockInferenceDispatch();
	TestTrue(TEXT("RC-2: PeerDialogue ReAct received [ActiveTasks]"), bPeerReActSawTask);

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 3: 3-Tier Orthogonal Toolset Taxonomy, Legacy Aliases & 50-SmartObject Tier-3 O(1) Scaling
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V4_ThreeTierToolsetsAliasesAndTier3ScalingTest,
	"EmbodiedGameAgent.V4.Toolsets.ThreeTierTaxonomyAliasesAndTier3HotMountScaling",
	EGA_V4ArchitectureTestUtils::TestFlags)

bool FEGA_V4_ThreeTierToolsetsAliasesAndTier3ScalingTest::RunTest(const FString& Parameters)
{
	using namespace EGA_V4ArchitectureTestUtils;

	FEGA_ScopedV4ArchTestRig Rig;
	TestTrue(TEXT("V4 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.ToolsetReg) return false;

	UEGA_AgentComponent* CivAgent = nullptr;
	UEGA_AgentComponent* MerchantAgent = nullptr;
	AActor* CivActor = Rig.SpawnAgentActor(TEXT("NPC_V4_Civilian"), CivAgent, FVector(100.0f, 0.0f, 0.0f));
	AActor* MerchantActor = Rig.SpawnAgentActor(TEXT("NPC_V4_Merchant"), MerchantAgent, FVector(100.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("Spawned civilian actor"), CivActor);
	TestNotNull(TEXT("Spawned merchant actor"), MerchantActor);

	// 1. Built-in Tier-1 core toolsets & legacy Toolset/Tool alias resolution (zero prompt bloat)
	const TArray<FName> Tier1Names = Rig.ToolsetReg->GetRegisteredToolsetNamesByTier(EEGA_ToolsetTier::Tier1_Universal);
	TestTrue(TEXT("TaskAndBody registered in Tier1_Universal"), Tier1Names.Contains(TEXT("TaskAndBody")));
	TestTrue(TEXT("SocialAndMemory registered in Tier1_Universal"), Tier1Names.Contains(TEXT("SocialAndMemory")));
	TestTrue(TEXT("WorldAndStealth registered in Tier1_Universal"), Tier1Names.Contains(TEXT("WorldAndStealth")));

	TestEqual(TEXT("Legacy Toolset alias EmbodiedPlan -> TaskAndBody"), Rig.ToolsetReg->ResolveCanonicalToolsetName(TEXT("EmbodiedPlan")), FName(TEXT("TaskAndBody")));
	TestEqual(TEXT("Legacy Toolset alias SelfAndSocial -> SocialAndMemory"), Rig.ToolsetReg->ResolveCanonicalToolsetName(TEXT("SelfAndSocial")), FName(TEXT("SocialAndMemory")));
	TestEqual(TEXT("Legacy Toolset alias WorldDiscovery -> WorldAndStealth"), Rig.ToolsetReg->ResolveCanonicalToolsetName(TEXT("WorldDiscovery")), FName(TEXT("WorldAndStealth")));
	TestTrue(TEXT("HasToolset('EmbodiedPlan') resolves via legacy alias"), Rig.ToolsetReg->HasToolset(TEXT("EmbodiedPlan")));
	TestEqual(TEXT("Legacy Tool alias commit_embodied_plan -> body_execute_action"), Rig.ToolsetReg->ResolveCanonicalToolName(TEXT("commit_embodied_plan")), FName(TEXT("body_execute_action")));
	TestEqual(TEXT("Legacy Tool alias search_world_affordances -> world_search_affordances"), Rig.ToolsetReg->ResolveCanonicalToolName(TEXT("search_world_affordances")), FName(TEXT("world_search_affordances")));

	// 2. Register a Tier-2 Profession Toolset + custom legacy alias; verify strict directory-level pruning & zero alias bloat!
	int32 CanonicalExecCount = 0;
	FEGA_RegisteredToolset ProfMerchant;
	ProfMerchant.ToolsetName = TEXT("Profession_TestMerchant");
	ProfMerchant.Tier = EEGA_ToolsetTier::Tier2_Profession;
	ProfMerchant.DisplaySummary = TEXT("Licensed merchant ledger controls");
	ProfMerchant.bAlwaysExpanded = false;
	ProfMerchant.bAutoExpandInInteractive = true;
	{
		FEGA_ToolSchema S;
		S.ToolName = TEXT("merchant_canonical_price_set");
		S.ToolsetName = TEXT("Profession_TestMerchant");
		S.AccessMode = EEGA_ToolAccessMode::Write;
		S.Description = TEXT("Sets shelf unit price authoritatively.");
		ProfMerchant.Tools.Add(S);
	}
	ProfMerchant.PermissionCheckFunc = [](const FEGA_ToolCallContext& Ctx, FString& OutDenyReason) -> bool
	{
		if (!Ctx.CallerKnowledgeTags.HasTag(Tag_V4_TestMerchantPermit.GetTag()))
		{
			OutDenyReason = TEXT("NotLicensedMerchant");
			return false;
		}
		return true;
	};
	ProfMerchant.ExecuteToolFunc = [&CanonicalExecCount](const FEGA_ToolCallContext&, const FString&, const FString&) -> FEGA_ToolExecutionOutcome
	{
		++CanonicalExecCount;
		return FEGA_ToolExecutionOutcome::MakeSuccess(TEXT("{\"ok\":true,\"price_updated\":true}"));
	};
	TestTrue(TEXT("Registered Tier-2 Profession_TestMerchant"), Rig.ToolsetReg->RegisterToolset(ProfMerchant));
	Rig.ToolsetReg->RegisterToolAlias(TEXT("legacy_merchant_set_price_v3"), TEXT("merchant_canonical_price_set"));
	TestTrue(TEXT("HasToolAlias confirms legacy_merchant_set_price_v3"), Rig.ToolsetReg->HasToolAlias(TEXT("legacy_merchant_set_price_v3")));

	const TArray<FName> Tier2Names = Rig.ToolsetReg->GetRegisteredToolsetNamesByTier(EEGA_ToolsetTier::Tier2_Profession);
	TestTrue(TEXT("Profession_TestMerchant listed under Tier2_Profession"), Tier2Names.Contains(TEXT("Profession_TestMerchant")));

	FEGA_ToolCallContext CivCtx;
	CivCtx.World = Rig.TestWorld;
	CivCtx.CallerNPCId = TEXT("NPC_V4_Civilian");
	CivCtx.CallerActor = CivActor;
	CivCtx.BrainMode = EEGA_BrainMode::Interactive;

	FEGA_ToolCallContext MerchantCtx;
	MerchantCtx.World = Rig.TestWorld;
	MerchantCtx.CallerNPCId = TEXT("NPC_V4_Merchant");
	MerchantCtx.CallerActor = MerchantActor;
	MerchantCtx.BrainMode = EEGA_BrainMode::Interactive;
	MerchantCtx.CallerKnowledgeTags.AddTag(Tag_V4_TestMerchantPermit.GetTag());

	const FString CivManifest = Rig.ToolsetReg->BuildToolsetManifestForContext(CivCtx, TSet<FName>());
	TestFalse(TEXT("Tier-2 strict pruning: civilian manifest completely hides Profession_TestMerchant"), CivManifest.Contains(TEXT("Profession_TestMerchant")));
	TestFalse(TEXT("Tier-2 strict pruning: civilian manifest completely hides merchant_canonical_price_set"), CivManifest.Contains(TEXT("merchant_canonical_price_set")));
	TestFalse(TEXT("Tier-2 strict pruning: civilian execution rejected"), Rig.ToolsetReg->ExecuteToolCall(CivCtx, TEXT("merchant_canonical_price_set"), TEXT("{}")).bSuccess);

	const FString MerchantManifest = Rig.ToolsetReg->BuildToolsetManifestForContext(MerchantCtx, TSet<FName>());
	TestTrue(TEXT("Merchant sees canonical tool merchant_canonical_price_set"), MerchantManifest.Contains(TEXT("merchant_canonical_price_set")));
	TestFalse(TEXT("Legacy alias legacy_merchant_set_price_v3 is NEVER printed in prompt manifest"), MerchantManifest.Contains(TEXT("legacy_merchant_set_price_v3")));

	const FEGA_ToolExecutionOutcome AliasExecOut = Rig.ToolsetReg->ExecuteToolCall(MerchantCtx, TEXT("legacy_merchant_set_price_v3"), TEXT("{}"));
	TestTrue(TEXT("Legacy alias executes canonical tool transparently"), AliasExecOut.bSuccess && CanonicalExecCount == 1);

	// 3. Tier-3 Dynamic SmartObject Hot-Mount O(1) Scaling across 50 world SmartObjects!
	int32 Station00InvokedCount = 0;
	for (int32 StationIdx = 0; StationIdx < 50; ++StationIdx)
	{
		UEGA_SmartObjectAffordanceComponent* StationAff = nullptr;
		const FName ObjId(*FString::Printf(TEXT("SO_V4_Bench_%02d"), StationIdx));
		const FName TsId(*FString::Printf(TEXT("Station_Bench_%02d"), StationIdx));
		const FString ToolName = FString::Printf(TEXT("operate_bench_%02d"), StationIdx);
		const FString ToolDesc = FString::Printf(TEXT("Operates industrial station bench #%02d authoritatively."), StationIdx);
		const FVector StationLoc(static_cast<float>(StationIdx) * 600.0f, 0.0f, 0.0f);

		Rig.SpawnSmartStationActor(
			ObjId,
			FText::FromString(ObjId.ToString()),
			TsId,
			ToolName,
			ToolDesc,
			StationAff,
			StationLoc,
			350.0f);

		if (StationIdx == 0 && IsValid(StationAff))
		{
			StationAff->OnStationToolInvokedNative.AddLambda(
				[&Station00InvokedCount](AActor*, UEGA_SmartObjectAffordanceComponent*, const FString&, const FString&, FEGA_ToolExecutionOutcome& OutOutcome)
				{
					++Station00InvokedCount;
					OutOutcome = FEGA_ToolExecutionOutcome::MakeSuccess(TEXT("{\"ok\":true,\"station\":\"Bench_00\"}"), true);
				});
		}
	}

	// CivActor is at X=100 -> within 350cm of ONLY SO_V4_Bench_00 (X=0); SO_V4_Bench_01 is at X=600 (500cm away)!
	const TArray<FEGA_RegisteredToolset> MountedStations = Rig.ToolsetReg->BuildDynamicStationToolsetsForCaller(CivCtx, 350.0f);
	TestEqual(TEXT("Tier-3 O(1) scaling: only 1 proximate station hot-mounted out of 50"), MountedStations.Num(), 1);
	TestEqual(TEXT("Mounted station is Station_Bench_00"), MountedStations.Num() == 1 ? MountedStations[0].ToolsetName : NAME_None, FName(TEXT("Station_Bench_00")));

	const FString ScaledManifest = Rig.ToolsetReg->BuildToolsetManifestForContext(CivCtx, TSet<FName>());
	TestTrue(TEXT("Proximate Tier-3 tool operate_bench_00 hot-mounted into manifest"), ScaledManifest.Contains(TEXT("operate_bench_00")));
	TestFalse(TEXT("Distant Tier-3 tool operate_bench_01 NOT dumped into manifest"), ScaledManifest.Contains(TEXT("operate_bench_01")));
	TestFalse(TEXT("Distant Tier-3 tool operate_bench_25 NOT dumped into manifest"), ScaledManifest.Contains(TEXT("operate_bench_25")));
	TestFalse(TEXT("Distant Tier-3 tool operate_bench_49 NOT dumped into manifest"), ScaledManifest.Contains(TEXT("operate_bench_49")));
	TestTrue(TEXT("Total manifest stays O(1) compact (< 4,000c) with 50 SmartObjects in world"), ScaledManifest.Len() < 4000);

	const FEGA_ToolExecutionOutcome NearStationOut = Rig.ToolsetReg->ExecuteToolCall(CivCtx, TEXT("operate_bench_00"), TEXT("{}"));
	TestTrue(TEXT("Proximate Tier-3 station tool executes cleanly via OnStationToolInvokedNative"), NearStationOut.bSuccess && Station00InvokedCount == 1);

	const FEGA_ToolExecutionOutcome FarStationOut = Rig.ToolsetReg->ExecuteToolCall(CivCtx, TEXT("operate_bench_49"), TEXT("{}"));
	TestFalse(TEXT("Distant unmounted Tier-3 station tool rejected cleanly"), FarStationOut.bSuccess);

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 4: EGA v4.1 Per-Tool RequiredKnowledgeTags Pruning, LinkedExternalQuestId & Dialogue Control
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V4_PerToolKnowledgePruningQuestLinkAndDialoguePortTest,
	"EmbodiedGameAgent.V4.Toolsets.PerToolKnowledgePruningTaskQuestLinkAndDialoguePort",
	EGA_V4ArchitectureTestUtils::TestFlags)

bool FEGA_V4_PerToolKnowledgePruningQuestLinkAndDialoguePortTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace EGA_V4ArchitectureTestUtils;

	FEGA_ScopedV4ArchTestRig Rig;
	TestTrue(TEXT("V4.1 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.ToolsetReg) return false;

	UEGA_AgentComponent* CivAgent = nullptr;
	UEGA_AgentComponent* GuardAgent = nullptr;
	AActor* CivActor = Rig.SpawnAgentActor(TEXT("NPC_V41_Civ"), CivAgent, FVector(120.0f, 0.0f, 0.0f));
	AActor* GuardActor = Rig.SpawnAgentActor(TEXT("NPC_V41_Guard"), GuardAgent, FVector(220.0f, 0.0f, 0.0f));
	AActor* PlayerActor = Rig.SpawnPlainActor(FVector(260.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("Spawned civilian actor"), CivActor);
	TestNotNull(TEXT("Spawned guard actor"), GuardActor);
	TestNotNull(TEXT("Spawned player actor"), PlayerActor);
	if (!CivAgent || !GuardAgent) return false;

	// 1. Register a Tier-1 Universal toolset with 2 universal tools + 2 Guard-only per-tool pruned tools
	FEGA_RegisteredToolset HybridBoard;
	HybridBoard.ToolsetName = FName(TEXT("V41_HybridBoard"));
	HybridBoard.DisplaySummary = TEXT("Public notices and dialogue control.");
	HybridBoard.Tier = EEGA_ToolsetTier::Tier1_Universal;
	HybridBoard.bAlwaysExpanded = false;

	auto MakeSchema = [](const TCHAR* Name, EEGA_ToolAccessMode Mode, bool bGuardOnly) -> FEGA_ToolSchema
	{
		FEGA_ToolSchema S;
		S.ToolName = Name;
		S.ToolsetName = FName(TEXT("V41_HybridBoard"));
		S.AccessMode = Mode;
		S.Description = FString::Printf(TEXT("Executes %s."), Name);
		S.bAllowedInInteractive = true;
		S.bAllowedInAutonomous = true;
		if (bGuardOnly) S.RequiredKnowledgeTags.AddTag(EGA_Tags::Knowledge_TownGuard.GetTag());
		return S;
	};

	HybridBoard.Tools.Add(MakeSchema(TEXT("board_query_public"), EEGA_ToolAccessMode::Read, false));
	HybridBoard.Tools.Add(MakeSchema(TEXT("board_post_notice"), EEGA_ToolAccessMode::Write, false));
	HybridBoard.Tools.Add(MakeSchema(TEXT("board_guard_interrogate"), EEGA_ToolAccessMode::Execute, true));
	HybridBoard.Tools.Add(MakeSchema(TEXT("board_guard_bounty"), EEGA_ToolAccessMode::Write, true));

	int32 GuardToolExecCount = 0;
	HybridBoard.ExecuteToolFunc = [&GuardToolExecCount](const FEGA_ToolCallContext&, const FString& ToolName, const FString&) -> FEGA_ToolExecutionOutcome
	{
		if (ToolName == TEXT("board_guard_interrogate") || ToolName == TEXT("board_guard_bounty"))
		{
			++GuardToolExecCount;
		}
		return FEGA_ToolExecutionOutcome::MakeSuccess(FString::Printf(TEXT("{\"ok\":true,\"tool\":\"%s\"}"), *ToolName), true);
	};
	TestTrue(TEXT("Registered V41_HybridBoard toolset"), Rig.ToolsetReg->RegisterToolset(HybridBoard));

	FEGA_ToolCallContext CivCtx;
	CivCtx.World = Rig.TestWorld;
	CivCtx.CallerNPCId = TEXT("NPC_V41_Civ");
	CivCtx.CallerActor = CivActor;
	CivCtx.BrainMode = EEGA_BrainMode::Interactive;

	FEGA_ToolCallContext GuardCtx = CivCtx;
	GuardCtx.CallerNPCId = TEXT("NPC_V41_Guard");
	GuardCtx.CallerActor = GuardActor;
	GuardCtx.CallerKnowledgeTags.AddTag(EGA_Tags::Knowledge_TownGuard.GetTag());

	// 1A. IsToolPermittedForContext accuracy
	FString DenyReason;
	TestTrue(TEXT("Civilian permitted for universal tool"), Rig.ToolsetReg->IsToolPermittedForContext(HybridBoard.Tools[0], CivCtx));
	TestFalse(TEXT("Civilian denied for guard-only tool"), Rig.ToolsetReg->IsToolPermittedForContext(HybridBoard.Tools[2], CivCtx, &DenyReason));
	TestFalse(TEXT("DenyReason populated for unauthorized caller"), DenyReason.IsEmpty());
	TestTrue(TEXT("TownGuard permitted for guard-only tool"), Rig.ToolsetReg->IsToolPermittedForContext(HybridBoard.Tools[2], GuardCtx));

	// 1B. Directory count hygiene: Civilian sees (2) permitted tools, NOT (4)
	const FString CivFoldedManifest = Rig.ToolsetReg->BuildToolsetManifestForContext(CivCtx, TSet<FName>());
	const FString GuardFoldedManifest = Rig.ToolsetReg->BuildToolsetManifestForContext(GuardCtx, TSet<FName>());
	TestTrue(TEXT("Civilian folded directory counts only 2 permitted tools"), CivFoldedManifest.Contains(TEXT("`V41_HybridBoard` (2)")));
	TestFalse(TEXT("Civilian folded directory leaks zero hidden guard tool count"), CivFoldedManifest.Contains(TEXT("`V41_HybridBoard` (4)")));
	TestTrue(TEXT("Guard folded directory counts all 4 permitted tools"), GuardFoldedManifest.Contains(TEXT("`V41_HybridBoard` (4)")));

	// 1C. Expanded manifest + DescribeToolsetJson + ExecuteToolCall enforcement
	const TSet<FName> ExpandHybrid = { FName(TEXT("V41_HybridBoard")) };
	const FString CivExpandedManifest = Rig.ToolsetReg->BuildToolsetManifestForContext(CivCtx, ExpandHybrid);
	const FString GuardExpandedManifest = Rig.ToolsetReg->BuildToolsetManifestForContext(GuardCtx, ExpandHybrid);
	TestTrue(TEXT("Civilian expanded manifest includes universal tool"), CivExpandedManifest.Contains(TEXT("board_query_public")));
	TestFalse(TEXT("Civilian expanded manifest prunes board_guard_interrogate"), CivExpandedManifest.Contains(TEXT("board_guard_interrogate")));
	TestFalse(TEXT("Civilian expanded manifest prunes board_guard_bounty"), CivExpandedManifest.Contains(TEXT("board_guard_bounty")));
	TestTrue(TEXT("Guard expanded manifest includes board_guard_interrogate"), GuardExpandedManifest.Contains(TEXT("board_guard_interrogate")));
	TestTrue(TEXT("Guard expanded manifest includes board_guard_bounty"), GuardExpandedManifest.Contains(TEXT("board_guard_bounty")));

	const FString CivDescJson = Rig.ToolsetReg->DescribeToolsetJson(FName(TEXT("V41_HybridBoard")), CivCtx);
	const FString GuardDescJson = Rig.ToolsetReg->DescribeToolsetJson(FName(TEXT("V41_HybridBoard")), GuardCtx);
	TestTrue(TEXT("Civilian DescribeToolsetJson exposes universal tool"), CivDescJson.Contains(TEXT("board_post_notice")));
	TestFalse(TEXT("Civilian DescribeToolsetJson prunes guard tools"),
		CivDescJson.Contains(TEXT("board_guard_interrogate")) || CivDescJson.Contains(TEXT("board_guard_bounty")));
	TestTrue(TEXT("Guard DescribeToolsetJson exposes guard tools"),
		GuardDescJson.Contains(TEXT("board_guard_interrogate")) && GuardDescJson.Contains(TEXT("board_guard_bounty")));

	const FEGA_ToolExecutionOutcome CivGuardCall = Rig.ToolsetReg->ExecuteToolCall(CivCtx, TEXT("board_guard_interrogate"), TEXT("{}"));
	TestFalse(TEXT("Civilian ExecuteToolCall on guard tool rejected"), CivGuardCall.bSuccess);
	TestEqual(TEXT("Civilian rejection ErrorCode == ToolPermissionDenied"), CivGuardCall.ErrorCode, FString(TEXT("ToolPermissionDenied")));
	TestEqual(TEXT("Unauthorized handler never invoked"), GuardToolExecCount, 0);

	const FEGA_ToolExecutionOutcome GuardCall = Rig.ToolsetReg->ExecuteToolCall(GuardCtx, TEXT("board_guard_interrogate"), TEXT("{}"));
	TestTrue(TEXT("Guard ExecuteToolCall on guard tool succeeds"), GuardCall.bSuccess);
	TestEqual(TEXT("Authorized handler invoked once"), GuardToolExecCount, 1);

	// 2. FEGA_AgentTask::LinkedExternalQuestId + SaveGame v2 round-trip + RemoveOrResolveTaskByExternalQuestId
	const FGuid LinkedQuestGuid = FGuid::NewGuid();
	FEGA_AgentTask LinkedTask;
	LinkedTask.TaskId = TEXT("Task_LinkedQuest_V41");
	LinkedTask.Title = TEXT("Deliver 2 apples for notice board quest");
	LinkedTask.PrincipalEntityId = TEXT("Player");
	LinkedTask.LinkedExternalQuestId = LinkedQuestGuid;
	LinkedTask.Priority01 = 0.85f;
	TestTrue(TEXT("Created FEGA_AgentTask with LinkedExternalQuestId"), CivAgent->CreateOrUpdateAgentTask(LinkedTask));

	FEGA_AgentTask FoundByQuest;
	TestTrue(TEXT("FindAgentTaskByExternalQuestId finds open linked task"),
		CivAgent->FindAgentTaskByExternalQuestId(LinkedQuestGuid, FoundByQuest)
		&& FoundByQuest.TaskId == TEXT("Task_LinkedQuest_V41")
		&& FoundByQuest.LinkedExternalQuestId == LinkedQuestGuid);

	UEGA_MemorySaveGame* SaveObj = NewObject<UEGA_MemorySaveGame>(GetTransientPackage());
	Rig.HarnessSub->CaptureAllAgentTasksToSaveGame(SaveObj);
	CivAgent->RestoreTasksFromSaveGame(TArray<FEGA_AgentTask>());
	TestFalse(TEXT("Cleared tasks before SaveGame v2 restore"), CivAgent->FindAgentTaskByExternalQuestId(LinkedQuestGuid, FoundByQuest));

	Rig.HarnessSub->RestoreAllAgentTasksFromSaveGame(SaveObj);
	TestTrue(TEXT("SaveGame v2 round-trip preserved LinkedExternalQuestId"),
		CivAgent->FindAgentTaskByExternalQuestId(LinkedQuestGuid, FoundByQuest)
		&& FoundByQuest.LinkedExternalQuestId == LinkedQuestGuid);

	TestTrue(TEXT("RemoveOrResolveTaskByExternalQuestId resolved task"),
		CivAgent->RemoveOrResolveTaskByExternalQuestId(LinkedQuestGuid, EEGA_AgentTaskStatus::Completed, TEXT("TurnedIn")));
	TestFalse(TEXT("Resolved linked task excluded when bIncludeTerminal=false"),
		CivAgent->FindAgentTaskByExternalQuestId(LinkedQuestGuid, FoundByQuest, false));
	TestTrue(TEXT("Resolved linked task inspectable when bIncludeTerminal=true"),
		CivAgent->FindAgentTaskByExternalQuestId(LinkedQuestGuid, FoundByQuest, true)
		&& FoundByQuest.Status == EEGA_AgentTaskStatus::Completed);

	// 3. EGA v4.1 Conversation Control Dispatchers & Notice Board Bottom-Up Ignition
	int32 InterroEvents = 0;
	int32 OptionsEvents = 0;
	int32 ModeEvents = 0;
	Rig.HarnessSub->OnForcedInterrogationStartedNative.AddLambda(
		[&InterroEvents](AActor*, AActor*, const FString&, const TArray<FString>&, bool) { ++InterroEvents; });
	Rig.HarnessSub->OnDialogueOptionsInjectedNative.AddLambda(
		[&OptionsEvents](AActor*, AActor*, const TArray<FString>&, const FString&) { ++OptionsEvents; });
	Rig.HarnessSub->OnDialogueModeChangedNative.AddLambda(
		[&ModeEvents](AActor*, AActor*, bool, bool) { ++ModeEvents; });

	const TArray<FString> LegalOptions = { TEXT("配合搜身"), TEXT("缴纳罚款") };
	FString InterroErr;
	TestTrue(TEXT("ForceStartInterrogationForActor succeeds within <=600cm"),
		Rig.HarnessSub->ForceStartInterrogationForActor(GuardActor, PlayerActor, TEXT("站住！接受盘查！"), LegalOptions, true, &InterroErr));
	TestEqual(TEXT("OnForcedInterrogationStartedNative fired"), InterroEvents, 1);

	FEGA_ConversationStateSnapshot ConvSnap;
	TestTrue(TEXT("QueryConversationStateForActor reports active blocking interrogation"),
		Rig.HarnessSub->QueryConversationStateForActor(GuardActor, ConvSnap)
		&& ConvSnap.bInDialogue
		&& ConvSnap.bBlockingMode
		&& ConvSnap.InjectedOptions.Num() == 2);

	const TArray<FString> UpdatedOptions = { TEXT("接受"), TEXT("还价"), TEXT("拒绝") };
	TestTrue(TEXT("InjectDialogueOptionsForActor updates 3 options"),
		Rig.HarnessSub->InjectDialogueOptionsForActor(GuardActor, PlayerActor, UpdatedOptions, TEXT("请选择")));
	TestEqual(TEXT("OnDialogueOptionsInjectedNative fired"), OptionsEvents, 1);
	TestTrue(TEXT("QueryConversationStateForActor reflects 3 updated options"),
		Rig.HarnessSub->QueryConversationStateForActor(GuardActor, ConvSnap) && ConvSnap.InjectedOptions.Num() == 3);

	TestTrue(TEXT("SetActiveDialogueModeForActor switches to non-blocking + paused"),
		Rig.HarnessSub->SetActiveDialogueModeForActor(GuardActor, PlayerActor, false, true));
	TestEqual(TEXT("OnDialogueModeChangedNative fired"), ModeEvents, 1);
	TestTrue(TEXT("QueryConversationStateForActor reflects bBlockingMode=false, bPaused=true"),
		Rig.HarnessSub->QueryConversationStateForActor(GuardActor, ConvSnap) && !ConvSnap.bBlockingMode && ConvSnap.bPaused);

	TestTrue(TEXT("EndActiveConversationForActor closes active dialogue"),
		Rig.HarnessSub->EndActiveConversationForActor(GuardActor, TEXT("走吧")));
	TestTrue(TEXT("QueryConversationStateForActor reports bInDialogue=false after end"),
		Rig.HarnessSub->QueryConversationStateForActor(GuardActor, ConvSnap) && !ConvSnap.bInDialogue);

	// 4. Bottom-up Notice Board ignition notifies proximate idle NPC
	const int32 IgnitedCount = Rig.HarnessSub->NotifyNoticeBoardQuestPublishedInWorld(
		TEXT("TownNoticeBoard_01"),
		FVector(100.0f, 0.0f, 0.0f),
		TEXT("收购新鲜苹果"),
		120,
		false,
		2400.0f);
	TestTrue(TEXT("NotifyNoticeBoardQuestPublishedInWorld ignited >= 1 proximate idle NPC"), IgnitedCount >= 1);

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 5: EGA v4.1.1 Errand Unstuck — Open Task Priority, Autonomous Slimming, Mid-Dialogue Plan
//         Preservation, 0ms Dialogue-End Wake & Pawn-Blocker Ignore Cleanup
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V4_ErrandUnstuckPriorityPlanAndWakeTest,
	"EmbodiedGameAgent.V4.ErrandUnstuck.OpenTaskPriorityMidDialoguePlanAndDialogueEndWake",
	EGA_V4ArchitectureTestUtils::TestFlags)

bool FEGA_V4_ErrandUnstuckPriorityPlanAndWakeTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace EGA_V4ArchitectureTestUtils;

	FEGA_ScopedV4ArchTestRig Rig;
	TestTrue(TEXT("V4.1.1 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.ToolsetReg || !Rig.PoolSub) return false;

	Rig.HarnessSub->SetMockWorldTimeSeconds(800.0);

	UEGA_AgentComponent* BramAgent = nullptr;
	AActor* BramActor = Rig.SpawnAgentActor(TEXT("NPC_V411_Bram"), BramAgent, FVector(120.0f, 0.0f, 0.0f));
	AActor* PlayerActor = Rig.SpawnPlainActor(FVector(184.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("Spawned Bram actor"), BramActor);
	TestNotNull(TEXT("Spawned Player actor"), PlayerActor);
	if (!BramAgent) return false;

	UEGA_CharacterCardDataAsset* BramCard = CreateV4TestCard(
		TEXT("NPC_V411_Bram"),
		TEXT("Bram"),
		TEXT("Opportunistic villager who runs paid errands."));
	BramAgent->CharacterCard = BramCard;
	Rig.HarnessSub->RegisterCharacterCardForNPC(TEXT("NPC_V411_Bram"), BramCard);
	Rig.HarnessSub->RegisterNPCSpatialState(TEXT("NPC_V411_Bram"), FVector(120.0f, 0.0f, 0.0f), false);

	// Register lightweight CombatAndSafety (simulating AcceptsBribe=true idle auto-expand) + Inventory toolsets
	FEGA_RegisteredToolset TestCombatSet;
	TestCombatSet.ToolsetName = FName(TEXT("CombatAndSafety"));
	TestCombatSet.DisplaySummary = TEXT("Threat, defense, crime report, surrender.");
	TestCombatSet.Tier = EEGA_ToolsetTier::Tier1_Universal;
	TestCombatSet.bAlwaysExpanded = false;
	TestCombatSet.bAutoExpandInInteractive = true;
	TestCombatSet.AutoExpandCheckFunc = [](const FEGA_ToolCallContext&) -> bool { return true; };
	{
		FEGA_ToolSchema Probe;
		Probe.ToolName = TEXT("combat_bribe_probe_v411");
		Probe.ToolsetName = FName(TEXT("CombatAndSafety"));
		Probe.AccessMode = EEGA_ToolAccessMode::Read;
		Probe.Description = TEXT("Checks combat and bribe readiness.");
		TestCombatSet.Tools.Add(Probe);
	}
	TestCombatSet.ExecuteToolFunc = [](const FEGA_ToolCallContext&, const FString&, const FString&) -> FEGA_ToolExecutionOutcome
	{
		return FEGA_ToolExecutionOutcome::MakeSuccess(TEXT("{\"ok\":true}"));
	};
	TestTrue(TEXT("Registered test CombatAndSafety toolset"), Rig.ToolsetReg->RegisterToolset(TestCombatSet));

	FEGA_RegisteredToolset TestInvSet;
	TestInvSet.ToolsetName = FName(TEXT("Inventory"));
	TestInvSet.DisplaySummary = TEXT("Pocket items and coins.");
	TestInvSet.Tier = EEGA_ToolsetTier::Tier1_Universal;
	TestInvSet.bAlwaysExpanded = false;
	TestInvSet.bAutoExpandInAutonomous = true;
	{
		FEGA_ToolSchema InvRead;
		InvRead.ToolName = TEXT("inv_probe_v411");
		InvRead.ToolsetName = FName(TEXT("Inventory"));
		InvRead.AccessMode = EEGA_ToolAccessMode::Read;
		InvRead.Description = TEXT("Queries self inventory.");
		TestInvSet.Tools.Add(InvRead);
	}
	TestInvSet.ExecuteToolFunc = [](const FEGA_ToolCallContext&, const FString&, const FString&) -> FEGA_ToolExecutionOutcome
	{
		return FEGA_ToolExecutionOutcome::MakeSuccess(TEXT("{\"ok\":true}"));
	};
	TestTrue(TEXT("Registered test Inventory toolset"), Rig.ToolsetReg->RegisterToolset(TestInvSet));

	// 1. Interactive auto-expand priority: Open AgentTask beats idle CombatAndSafety; Active conflict still wins
	FEGA_ToolCallContext InteractiveCtx;
	InteractiveCtx.World = Rig.TestWorld;
	InteractiveCtx.CallerNPCId = TEXT("NPC_V411_Bram");
	InteractiveCtx.CallerActor = BramActor;
	InteractiveCtx.InterlocutorEntityId = TEXT("Player");
	InteractiveCtx.InterlocutorActor = PlayerActor;
	InteractiveCtx.BrainMode = EEGA_BrainMode::Interactive;
	InteractiveCtx.CurrentUtteranceText = TEXT("去啊");

	const FString IdleManifest = Rig.ToolsetReg->BuildToolsetManifestForContext(InteractiveCtx, TSet<FName>());
	TestTrue(TEXT("Idle bribe-capable NPC without open task auto-expands CombatAndSafety"),
		IdleManifest.Contains(TEXT("combat_bribe_probe_v411")));

	FEGA_AgentTask ErrandTask;
	ErrandTask.TaskId = TEXT("task_buy_apples_v411");
	ErrandTask.Title = TEXT("Buy 10 apples from Garrick for Player");
	ErrandTask.Origin = EEGA_AgentTaskOrigin::PlayerCommission;
	ErrandTask.PrincipalEntityId = TEXT("Player");
	ErrandTask.Status = EEGA_AgentTaskStatus::InProgress;
	ErrandTask.CurrentObjective = TEXT("Walk to Garrick and buy apples");
	TestTrue(TEXT("Created open FEGA_AgentTask on Bram"), BramAgent->CreateOrUpdateAgentTask(ErrandTask));

	const FString OpenTaskManifest = Rig.ToolsetReg->BuildToolsetManifestForContext(InteractiveCtx, TSet<FName>());
	TestTrue(TEXT("Peaceful NPC with open AgentTask prioritizes TaskAndBody (body_execute_action)"),
		OpenTaskManifest.Contains(TEXT("body_execute_action")));
	TestFalse(TEXT("Peaceful NPC with open AgentTask folds idle CombatAndSafety"),
		OpenTaskManifest.Contains(TEXT("combat_bribe_probe_v411")));

	BramAgent->SetCombatStateAuthoritative(EEGA_CombatEscalationLevel::L2_UnarmedBrawl, EEGA_CombatIncapacitationState::Active);
	const FString ConflictManifest = Rig.ToolsetReg->BuildToolsetManifestForContext(InteractiveCtx, TSet<FName>());
	TestTrue(TEXT("Non-peaceful active conflict still prioritizes CombatAndSafety over TaskAndBody"),
		ConflictManifest.Contains(TEXT("combat_bribe_probe_v411")));
	BramAgent->SetCombatStateAuthoritative(EEGA_CombatEscalationLevel::Peaceful, EEGA_CombatIncapacitationState::Active);

	// 2. Autonomous manifest with open AgentTask: folds SocialAndMemory + compact schema (< 4,500c)
	FEGA_ToolCallContext AutoCtx = InteractiveCtx;
	AutoCtx.BrainMode = EEGA_BrainMode::Autonomous;
	AutoCtx.CurrentUtteranceText.Empty();
	const FString AutoManifest = Rig.ToolsetReg->BuildToolsetManifestForContext(AutoCtx, TSet<FName>());
	TestTrue(TEXT("Autonomous open-task manifest expands TaskAndBody"), AutoManifest.Contains(TEXT("body_execute_action")));
	TestTrue(TEXT("Autonomous open-task manifest expands WorldAndStealth"), AutoManifest.Contains(TEXT("world_search_affordances")));
	TestTrue(TEXT("Autonomous open-task manifest folds SocialAndMemory into directory"),
		AutoManifest.Contains(TEXT("`SocialAndMemory`")));
	TestFalse(TEXT("Autonomous open-task manifest does NOT expand SocialAndMemory tools"),
		AutoManifest.Contains(TEXT("social_query_top_relations")));
	TestTrue(TEXT("Autonomous open-task compact manifest stays < 4,500 chars"), AutoManifest.Len() < 4500);

	// 3. Mid-dialogue RunAutonomousReActDeliberation: start in-flight autonomous turn, enter active player dialogue before completion,
	//    then finish in-flight turn -> strips PhaseGuidance/MealVenueGuidance AND preserves QueuedPlan without cutting dialogue!
	TestFalse(TEXT("Bram starts with empty ActionPlanQueue"), BramAgent->HasExecutableActionPlan());

	FString CapturedAutoUserPrompt;
	int32 AutoDispatchCount = 0;
	bool bHoldNextAutoRequest = true;
	FGuid HeldAutoRequestId;

	Rig.PoolSub->SetMockInferenceDispatch(FOnMockInferenceDispatch::CreateLambda(
		[PoolSub = Rig.PoolSub, &CapturedAutoUserPrompt, &AutoDispatchCount, &bHoldNextAutoRequest, &HeldAutoRequestId](
			const FEGA_InferencePoolRequest& PoolReq,
			const FEGA_LLMChatRequest& CompiledReq) -> bool
		{
			++AutoDispatchCount;
			CapturedAutoUserPrompt = CompiledReq.UserPrompt;
			if (bHoldNextAutoRequest)
			{
				HeldAutoRequestId = PoolReq.RequestId;
				return true;
			}
			const FString FinalPlanJson = TEXT("{\"step_type\":\"final\",\"thought\":\"Walk to Garrick for apples\",\"final_autonomous_plan\":{\"current_motivation\":\"Walk to Garrick for apples\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"MoveTo\",\"target_id\":\"SO_MarketStall_01\",\"action_arg\":\"\",\"gait\":\"walk\",\"expected_duration\":6.0}]}}");
			PoolSub->FinishManualInferenceRequest(PoolReq.RequestId, true, FinalPlanJson);
			return true;
		}));

	bool bMidDialAutoDone = false;
	bool bMidDialAutoOk = false;
	Rig.HarnessSub->RunAutonomousReActDeliberation(
		BramAgent,
		TEXT("TaskArrival"),
		TEXT("Continue apple errand\nPhaseGuidance=MorningWork stay at PersonalWorkplace\nMealVenueGuidance=Lunchtime pause work"),
		[&](bool bOk, const FEGA_AutonomousPlanOutput&, const TArray<FEGA_ReActTraceEntry>&)
		{
			bMidDialAutoDone = true;
			bMidDialAutoOk = bOk;
		});
	TestTrue(TEXT("Autonomous ReAct dispatched in-flight request before dialogue opened"), HeldAutoRequestId.IsValid());

	// Player opens dialogue while Autonomous ReAct is in flight; then in-flight turn finishes mid-dialogue!
	BramAgent->SetActiveDialogueSession(PlayerActor, TEXT("Player"), false);
	TestTrue(TEXT("Bram is in active player dialogue"), BramAgent->IsInActiveDialogue());
	if (HeldAutoRequestId.IsValid())
	{
		const FString FinalPlanJson = TEXT("{\"step_type\":\"final\",\"thought\":\"Walk to Garrick for apples\",\"final_autonomous_plan\":{\"current_motivation\":\"Walk to Garrick for apples\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"MoveTo\",\"target_id\":\"SO_MarketStall_01\",\"action_arg\":\"\",\"gait\":\"walk\",\"expected_duration\":6.0}]}}");
		Rig.PoolSub->FinishManualInferenceRequest(HeldAutoRequestId, true, FinalPlanJson);
		HeldAutoRequestId.Invalidate();
	}
	PumpPoolCallbacksUntil(Rig.PoolSub, [&]() { return bMidDialAutoDone; });

	TestTrue(TEXT("Mid-dialogue Autonomous ReAct completed cleanly"), bMidDialAutoDone && bMidDialAutoOk);
	TestTrue(TEXT("Autonomous ReAct prompt includes active task_buy_apples_v411"),
		CapturedAutoUserPrompt.Contains(TEXT("task_buy_apples_v411")));
	TestFalse(TEXT("Autonomous ReAct with open task strips PhaseGuidance="),
		CapturedAutoUserPrompt.Contains(TEXT("PhaseGuidance=")));
	TestFalse(TEXT("Autonomous ReAct with open task strips MealVenueGuidance="),
		CapturedAutoUserPrompt.Contains(TEXT("MealVenueGuidance=")));
	TestTrue(TEXT("Mid-dialogue finished Autonomous plan does NOT cut off active Player dialogue"),
		BramAgent->IsInActiveDialogue());
	TestTrue(TEXT("Mid-dialogue finished Autonomous plan preserved in ActionPlanQueue"),
		BramAgent->HasExecutableActionPlan());
	const FEGA_QueuedActionPlan* PreservedPlan = BramAgent->GetActiveActionPlan();
	TestTrue(TEXT("Preserved mid-dialogue plan has bYieldActiveDialogueOnEnqueue == false"),
		PreservedPlan != nullptr && !PreservedPlan->bYieldActiveDialogueOnEnqueue);

	// 4. Closing dialogue with open Task & empty ActionPlanQueue immediately triggers 0ms NotifyTaskCheckpointImmediate wake
	BramAgent->ClearActionPlanQueue();
	BramAgent->SetAwaitingDeliberation(false);
	TestFalse(TEXT("Cleared ActionPlanQueue before testing dialogue-end wake"), BramAgent->HasExecutableActionPlan());

	const int32 DispatchesBeforeClose = AutoDispatchCount;
	bHoldNextAutoRequest = true;
	HeldAutoRequestId.Invalidate();

	BramAgent->ClearActiveDialogueSession(PlayerActor);
	TestFalse(TEXT("Bram exited active dialogue cleanly"), BramAgent->IsInActiveDialogue());
	TestEqual(TEXT("Closing dialogue with open Task + empty queue dispatched 0ms wake immediately"),
		AutoDispatchCount, DispatchesBeforeClose + 1);
	TestTrue(TEXT("Bram entered AwaitingDeliberation hold while 0ms wake turn is in flight"),
		BramAgent->IsAwaitingDeliberation());

	// Non-reentrant safety: calling ClearActiveDialogueSession again when already not in dialogue must NOT re-trigger
	BramAgent->ClearActiveDialogueSession(PlayerActor);
	TestEqual(TEXT("Redundant ClearActiveDialogueSession does not duplicate wake"),
		AutoDispatchCount, DispatchesBeforeClose + 1);

	if (HeldAutoRequestId.IsValid())
	{
		Rig.PoolSub->FinishManualInferenceRequest(
			HeldAutoRequestId,
			true,
			TEXT("{\"step_type\":\"final\",\"thought\":\"Resume errand\",\"final_autonomous_plan\":{\"current_motivation\":\"Resume errand\",\"emotional_shift\":\"Neutral\",\"plan_steps\":[{\"primitive_tool\":\"ObserveOrWait\",\"target_id\":\"\",\"action_arg\":\"wait\",\"gait\":\"walk\",\"expected_duration\":3.0}]}}"));
		Rig.PoolSub->FlushPendingGameThreadCallbacks();
	}
	Rig.PoolSub->ClearMockInferenceDispatch();

	// 5. ClearTemporaryIgnoredBlockingPawns symmetrically removes mutual Pawn collision ignores & resets retry/stall state
	FActorSpawnParameters PawnParams;
	PawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APawn* MoverPawn = Rig.TestWorld->SpawnActor<APawn>(APawn::StaticClass(), FVector(0.0f, 0.0f, 0.0f), FRotator::ZeroRotator, PawnParams);
	APawn* BlockerPawn = Rig.TestWorld->SpawnActor<APawn>(APawn::StaticClass(), FVector(64.0f, 0.0f, 0.0f), FRotator::ZeroRotator, PawnParams);
	TestNotNull(TEXT("Spawned MoverPawn"), MoverPawn);
	TestNotNull(TEXT("Spawned BlockerPawn"), BlockerPawn);
	if (IsValid(MoverPawn) && IsValid(BlockerPawn))
	{
		USphereComponent* MoverRoot = NewObject<USphereComponent>(MoverPawn);
		USphereComponent* BlockerRoot = NewObject<USphereComponent>(BlockerPawn);
		MoverPawn->SetRootComponent(MoverRoot);
		MoverPawn->AddInstanceComponent(MoverRoot);
		MoverRoot->RegisterComponent();
		BlockerPawn->SetRootComponent(BlockerRoot);
		BlockerPawn->AddInstanceComponent(BlockerRoot);
		BlockerRoot->RegisterComponent();

		MoverPawn->MoveIgnoreActorAdd(BlockerPawn);
		BlockerPawn->MoveIgnoreActorAdd(MoverPawn);
		TestTrue(TEXT("MoverRoot initially ignores BlockerPawn"), MoverRoot->GetMoveIgnoreActors().Contains(BlockerPawn));
		TestTrue(TEXT("BlockerRoot initially ignores MoverPawn"), BlockerRoot->GetMoveIgnoreActors().Contains(MoverPawn));

		FEGA_StateTreeTask_ExecuteActionQueueInstanceData ExecData;
		ExecData.MoveBlockRetryCount = 2;
		ExecData.MoveStallAccumSeconds = 2.5f;
		ExecData.MoveStallAnchorLoc = FVector(10.0f, 20.0f, 0.0f);
		ExecData.TempIgnoredBlockingPawns.Add(BlockerPawn);

		FEGA_StateTreeTask_ExecuteActionQueue::ClearTemporaryIgnoredBlockingPawns(MoverPawn, ExecData);

		TestEqual(TEXT("MoveBlockRetryCount reset to 0"), ExecData.MoveBlockRetryCount, 0);
		TestTrue(TEXT("MoveStallAccumSeconds reset to 0"), FMath::IsNearlyZero(ExecData.MoveStallAccumSeconds));
		TestTrue(TEXT("MoveStallAnchorLoc reset to ZeroVector"), ExecData.MoveStallAnchorLoc.IsNearlyZero());
		TestTrue(TEXT("TempIgnoredBlockingPawns cleared"), ExecData.TempIgnoredBlockingPawns.IsEmpty());
		TestFalse(TEXT("MoverRoot leaked zero ignore on BlockerPawn"), MoverRoot->GetMoveIgnoreActors().Contains(BlockerPawn));
		TestFalse(TEXT("BlockerRoot leaked zero ignore on MoverPawn"), BlockerRoot->GetMoveIgnoreActors().Contains(MoverPawn));
	}

	return !HasAnyErrors();
}

// =================================================================================================
// TEST 6: EGA v4.1.2 Live Playtest Fixes — Proactive Report Compilation, Scratchpad 480c + Float
//         Compacting, Transient KO Tolerance & Auto-Unblock, AwaitingCheckpoint & Structured Options
// =================================================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_V4_LivePlaytestFixesTest,
	"EmbodiedGameAgent.V4.LivePlaytestFixes.ProactiveReportScratchpadAndTransientKORecovery",
	EGA_V4ArchitectureTestUtils::TestFlags)

bool FEGA_V4_LivePlaytestFixesTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	using namespace EGA_V4ArchitectureTestUtils;

	FEGA_ScopedV4ArchTestRig Rig;
	TestTrue(TEXT("V4.1.2 test rig initialized"), Rig.Initialize());
	if (!Rig.HarnessSub || !Rig.ToolsetReg || !Rig.PoolSub) return false;

	Rig.HarnessSub->SetMockWorldTimeSeconds(900.0);

	// 1. CompileAutonomousPlanOutput: ReportToEntity & FollowEntity compile (NOT dropped), update ItemOrTargetId,
	//    and instant UseSmartObject(..., "buy") uses HoldSeconds == 0.0f (zero spurious WaitOrHold step)
	{
		FEGA_AutonomousPlanOutput ReportPlanOut;
		ReportPlanOut.CurrentMotivation = TEXT("Deliver purchased apples back to Player");
		ReportPlanOut.EmotionalShift = EEGA_FaceEmotion::Joy;
		FEGA_AutonomousPlanStepOutput ReportStep;
		ReportStep.PrimitiveTool = TEXT("ReportToEntity");
		ReportStep.TargetId = TEXT("Player");
		ReportStep.ActionArg = TEXT("苹果都买齐了，给你带回来了！");
		ReportStep.Gait = TEXT("run");
		ReportStep.ExpectedDuration = 6.0f;
		ReportPlanOut.PlanSteps.Add(ReportStep);

		const FEGA_QueuedActionPlan CompiledReport = UEGA_HarnessWorldSubsystem::CompileAutonomousPlanOutput(ReportPlanOut);
		TestEqual(TEXT("CompileAutonomousPlanOutput(ReportToEntity) updates Plan.ItemOrTargetId"),
			CompiledReport.ItemOrTargetId, FName(TEXT("Player")));
		TestTrue(TEXT("ReportToEntity compiled >= 2 steps (ResolveTarget -> ReportToEntity)"),
			CompiledReport.Steps.Num() >= 2
			&& CompiledReport.Steps[0].StepType == EEGA_ActionStepType::ResolveTarget
			&& CompiledReport.Steps[1].StepType == EEGA_ActionStepType::ReportToEntity);

		FEGA_AutonomousPlanOutput FollowPlanOut;
		FollowPlanOut.CurrentMotivation = TEXT("Escort village guide");
		FEGA_AutonomousPlanStepOutput FollowStep;
		FollowStep.PrimitiveTool = TEXT("FollowEntity");
		FollowStep.TargetId = TEXT("NPC_V412_Guide");
		FollowStep.Gait = TEXT("walk");
		FollowStep.ExpectedDuration = 10.0f;
		FollowPlanOut.PlanSteps.Add(FollowStep);

		const FEGA_QueuedActionPlan CompiledFollow = UEGA_HarnessWorldSubsystem::CompileAutonomousPlanOutput(FollowPlanOut);
		TestEqual(TEXT("CompileAutonomousPlanOutput(FollowEntity) updates Plan.ItemOrTargetId"),
			CompiledFollow.ItemOrTargetId, FName(TEXT("NPC_V412_Guide")));
		TestTrue(TEXT("FollowEntity compiled ResolveTarget -> FollowEntity"),
			CompiledFollow.Steps.Num() >= 2
			&& CompiledFollow.Steps[0].StepType == EEGA_ActionStepType::ResolveTarget
			&& CompiledFollow.Steps[1].StepType == EEGA_ActionStepType::FollowEntity);

		FEGA_AutonomousPlanOutput BuyPlanOut;
		BuyPlanOut.CurrentMotivation = TEXT("Buy apples from open basket");
		FEGA_AutonomousPlanStepOutput BuyStep;
		BuyStep.PrimitiveTool = TEXT("UseSmartObject");
		BuyStep.TargetId = TEXT("Apple_Basket");
		BuyStep.ActionArg = TEXT("buy");
		BuyStep.Gait = TEXT("walk");
		BuyStep.ExpectedDuration = 15.0f;
		BuyPlanOut.PlanSteps.Add(BuyStep);

		const FEGA_QueuedActionPlan CompiledBuy = UEGA_HarnessWorldSubsystem::CompileAutonomousPlanOutput(BuyPlanOut);
		TestEqual(TEXT("CompileAutonomousPlanOutput(UseSmartObject buy) updates Plan.ItemOrTargetId"),
			CompiledBuy.ItemOrTargetId, FName(TEXT("Apple_Basket")));
		const bool bHasWaitOrHold = CompiledBuy.Steps.ContainsByPredicate([](const FEGA_ActionStep& S)
		{
			return S.StepType == EEGA_ActionStepType::WaitOrHold;
		});
		const FEGA_ActionStep* ClaimStep = CompiledBuy.Steps.FindByPredicate([](const FEGA_ActionStep& S)
		{
			return S.StepType == EEGA_ActionStepType::ClaimAndUseSmartObject;
		});
		TestFalse(TEXT("Instant UseSmartObject(..., 'buy') appends zero WaitOrHold step"), bHasWaitOrHold);
		TestTrue(TEXT("Instant UseSmartObject(..., 'buy') sets ClaimAndUseSmartObject HoldSeconds == 0.0f"),
			ClaimStep != nullptr && FMath::IsNearlyZero(ClaimStep->DurationSeconds, 0.01f));
	}

	// Spawn courier, target, and player actors
	UEGA_AgentComponent* CourierAgent = nullptr;
	UEGA_AgentComponent* TargetAgent = nullptr;
	AActor* CourierActor = Rig.SpawnAgentActor(TEXT("NPC_V412_Courier"), CourierAgent, FVector(0.0f, 0.0f, 0.0f));
	AActor* TargetActor = Rig.SpawnAgentActor(TEXT("NPC_V412_Target"), TargetAgent, FVector(300.0f, 0.0f, 0.0f));
	AActor* PlayerActor = Rig.SpawnPlainActor(FVector(-120.0f, 0.0f, 0.0f));
	TestNotNull(TEXT("Spawned V4.1.2 courier actor"), CourierActor);
	TestNotNull(TEXT("Spawned V4.1.2 target actor"), TargetActor);
	TestNotNull(TEXT("Spawned V4.1.2 player actor"), PlayerActor);
	if (!CourierAgent || !TargetAgent) return false;

	UEGA_CharacterCardDataAsset* CourierCard = CreateV4TestCard(
		TEXT("NPC_V412_Courier"),
		TEXT("Courier"),
		TEXT("Diligent courier verifying live tool results."));
	CourierAgent->CharacterCard = CourierCard;
	Rig.HarnessSub->RegisterCharacterCardForNPC(TEXT("NPC_V412_Courier"), CourierCard);
	Rig.HarnessSub->RegisterNPCSpatialState(TEXT("NPC_V412_Courier"), FVector::ZeroVector, false);
	Rig.HarnessSub->RegisterNPCSpatialState(TEXT("NPC_V412_Target"), FVector(300.0f, 0.0f, 0.0f), false);

	// 2. Scratchpad 480c preservation + verbose float compacting retains "quantity":15 & "debt_coins":0 intact
	{
		FEGA_RegisteredToolset ProbeToolset;
		ProbeToolset.ToolsetName = FName(TEXT("V412ScratchProbe"));
		ProbeToolset.DisplaySummary = TEXT("Emits verbose floats + trailing quantity and debt_coins.");
		ProbeToolset.Tier = EEGA_ToolsetTier::Tier1_Universal;
		ProbeToolset.bAlwaysExpanded = true;
		{
			FEGA_ToolSchema ProbeSchema;
			ProbeSchema.ToolName = TEXT("v412_verbose_ledger_probe");
			ProbeSchema.ToolsetName = FName(TEXT("V412ScratchProbe"));
			ProbeSchema.AccessMode = EEGA_ToolAccessMode::Read;
			ProbeSchema.Description = TEXT("Returns verbose coordinates plus trailing stock and debt fields.");
			ProbeToolset.Tools.Add(ProbeSchema);
		}
		ProbeToolset.ExecuteToolFunc = [](const FEGA_ToolCallContext&, const FString&, const FString&) -> FEGA_ToolExecutionOutcome
		{
			const FString VerboseJson = TEXT("{\"ok\":true,\"pos_x\":1234.567890123,\"pos_y\":-987.654321098,\"pos_z\":100.000000001,\"affinity\":45.123456789,\"trust\":12.987654321,\"fear\":0.000000123,\"dist_cm\":245.678901234,\"item\":\"Apple\",\"unit_price\":4,\"quantity\":15,\"debt_coins\":0}");
			return FEGA_ToolExecutionOutcome::MakeSuccess(VerboseJson, false);
		};
		TestTrue(TEXT("Registered V412ScratchProbe toolset"), Rig.ToolsetReg->RegisterToolset(ProbeToolset));

		FString CapturedStep2Scratchpad;
		Rig.PoolSub->SetMockInferenceDispatch(FOnMockInferenceDispatch::CreateLambda(
			[PoolSub = Rig.PoolSub, &CapturedStep2Scratchpad](
				const FEGA_InferencePoolRequest& PoolReq,
				const FEGA_LLMChatRequest& CompiledReq) -> bool
			{
				const FString Scratchpad = ExtractSectionBetween(
					CompiledReq.UserPrompt,
					TEXT("[ReActToolResults]:"),
					TEXT("[AUTHOR'S NOTE @Depth 0"));
				FString RespJson;
				if (!Scratchpad.Contains(TEXT("v412_verbose_ledger_probe"), ESearchCase::IgnoreCase))
				{
					RespJson = TEXT("{\"step_type\":\"tool_calls\",\"thought\":\"Inspect ledger\",\"calls\":[{\"tool\":\"v412_verbose_ledger_probe\",\"args_json\":\"{}\"}]}");
				}
				else
				{
					CapturedStep2Scratchpad = Scratchpad;
					RespJson = TEXT("{\"step_type\":\"final\",\"thought\":\"Confirmed stock and debt\",\"final_actor_output\":{\"speech\":\"Checked ledger: 15 apples, 0 debt.\",\"emotion\":\"Neutral\",\"b_end_conversation\":false}}");
				}
				PoolSub->FinishManualInferenceRequest(PoolReq.RequestId, true, RespJson);
				return true;
			}));

		FEGA_ToolCallContext ProbeCtx;
		ProbeCtx.World = Rig.TestWorld;
		ProbeCtx.CallerNPCId = TEXT("NPC_V412_Courier");
		ProbeCtx.CallerActor = CourierActor;
		ProbeCtx.InterlocutorEntityId = TEXT("Player");
		ProbeCtx.InterlocutorActor = PlayerActor;
		ProbeCtx.BrainMode = EEGA_BrainMode::Interactive;

		FEGA_PromptAssemblyContext ProbePrompt;
		ProbePrompt.CharacterCard = CourierCard;
		ProbePrompt.SanitizedSandwichPlayerInput = TEXT("Check stock and debt right now.");

		bool bProbeDone = false;
		bool bProbeOk = false;
		Rig.HarnessSub->RunInteractiveReActTurn(
			ProbeCtx,
			ProbePrompt,
			[&](bool bOk, const FEGA_ActorStreamOutput&, const TArray<FEGA_ReActTraceEntry>&)
			{
				bProbeDone = true;
				bProbeOk = bOk;
			});
		PumpPoolCallbacksUntil(Rig.PoolSub, [&]() { return bProbeDone; });
		Rig.PoolSub->ClearMockInferenceDispatch();

		TestTrue(TEXT("Interactive ReAct scratchpad probe completed"), bProbeDone && bProbeOk);
		TestTrue(TEXT("Interactive 480c scratchpad preserved '\"quantity\":15' intact"),
			CapturedStep2Scratchpad.Contains(TEXT("\"quantity\":15")));
		TestTrue(TEXT("Interactive 480c scratchpad preserved '\"debt_coins\":0' intact"),
			CapturedStep2Scratchpad.Contains(TEXT("\"debt_coins\":0")));
		TestTrue(TEXT("Verbose float 1234.567890123 compacted to 1234.57"),
			CapturedStep2Scratchpad.Contains(TEXT("1234.57")) && !CapturedStep2Scratchpad.Contains(TEXT("1234.567890123")));
	}

	// 3. EvaluateTaskInvariants: transient KnockedOut does NOT block, PermanentlyDead DOES block,
	//    and recovery to Active auto-unblocks TargetIncapacitated:* back to InProgress
	{
		FEGA_AgentTask RecoveryTask;
		RecoveryTask.TaskId = TEXT("Task_V412_Recovery");
		RecoveryTask.Title = TEXT("Collect debt from NPC_V412_Target");
		RecoveryTask.Origin = EEGA_AgentTaskOrigin::PlayerCommission;
		RecoveryTask.PrincipalEntityId = TEXT("Player");
		RecoveryTask.Priority01 = 0.85f;
		RecoveryTask.Status = EEGA_AgentTaskStatus::InProgress;
		RecoveryTask.CurrentObjective = TEXT("Locate target");
		FEGA_TaskSubStep TargetSubStep;
		TargetSubStep.StepId = TEXT("step_contact_target");
		TargetSubStep.TargetId = TEXT("NPC_V412_Target");
		TargetSubStep.Description = TEXT("Meet NPC_V412_Target");
		TargetSubStep.StepKind = EEGA_ActionStepKind::MoveTo;
		TargetSubStep.Status = EEGA_TaskSubStepStatus::Active;
		RecoveryTask.SubSteps.Add(TargetSubStep);
		TestTrue(TEXT("Created Task_V412_Recovery"), CourierAgent->CreateOrUpdateAgentTask(RecoveryTask));

		// 3A. Transient KnockedOut MUST NOT block task
		TargetAgent->SetCombatStateAuthoritative(EEGA_CombatEscalationLevel::L2_UnarmedBrawl, EEGA_CombatIncapacitationState::KnockedOut);
		const int32 BlockedByKO = CourierAgent->EvaluateTaskInvariants(10.0);
		FEGA_AgentTask TaskSnap;
		TestEqual(TEXT("EvaluateTaskInvariants does NOT block task on transient KnockedOut"), BlockedByKO, 0);
		TestTrue(TEXT("Task_V412_Recovery remains InProgress during transient KnockedOut"),
			CourierAgent->GetHighestPriorityOpenTask(TaskSnap)
			&& TaskSnap.TaskId == TEXT("Task_V412_Recovery")
			&& TaskSnap.Status == EEGA_AgentTaskStatus::InProgress);

		// 3B. PermanentlyDead MUST block task with TargetIncapacitated:*
		TargetAgent->SetCombatStateAuthoritative(EEGA_CombatEscalationLevel::L3_LethalArmed, EEGA_CombatIncapacitationState::PermanentlyDead);
		const int32 BlockedByDeath = CourierAgent->EvaluateTaskInvariants(10.1);
		TestTrue(TEXT("EvaluateTaskInvariants blocks task on PermanentlyDead"), BlockedByDeath >= 1);
		TestTrue(TEXT("Task_V412_Recovery Blocked with TargetIncapacitated:* reason"),
			CourierAgent->GetHighestPriorityOpenTask(TaskSnap)
			&& TaskSnap.Status == EEGA_AgentTaskStatus::Blocked
			&& TaskSnap.BlockedReason.StartsWith(TEXT("TargetIncapacitated:")));

		// 3C. Recovery back to Active auto-unblocks TargetIncapacitated:* task to InProgress
		TargetAgent->SetCombatStateAuthoritative(EEGA_CombatEscalationLevel::Peaceful, EEGA_CombatIncapacitationState::Active);
		CourierAgent->EvaluateTaskInvariants(10.2);
		TestTrue(TEXT("Task_V412_Recovery auto-unblocked to InProgress after target recovered to Active"),
			CourierAgent->GetHighestPriorityOpenTask(TaskSnap)
			&& TaskSnap.TaskId == TEXT("Task_V412_Recovery")
			&& TaskSnap.Status == EEGA_AgentTaskStatus::InProgress
			&& TaskSnap.BlockedReason.IsEmpty());

		CourierAgent->CompleteOrAbandonAgentTask(TEXT("Task_V412_Recovery"), EEGA_AgentTaskStatus::Completed, TEXT("Done"));
	}

	// 4. AdvanceOrFailTaskSubStep transitions completed final substep to AwaitingCheckpoint (NOT premature ReturningToReport)
	{
		FEGA_AgentTask CheckpointTask;
		CheckpointTask.TaskId = TEXT("Task_V412_Checkpoint");
		CheckpointTask.Title = TEXT("Buy apples and verify");
		CheckpointTask.Origin = EEGA_AgentTaskOrigin::PlayerCommission;
		CheckpointTask.PrincipalEntityId = TEXT("Player");
		CheckpointTask.Priority01 = 0.8f;
		CheckpointTask.Status = EEGA_AgentTaskStatus::InProgress;
		FEGA_TaskSubStep BuySubStep;
		BuySubStep.StepId = TEXT("step_buy_apples");
		BuySubStep.TargetId = TEXT("Apple_Basket");
		BuySubStep.Description = TEXT("Buy apples");
		BuySubStep.StepKind = EEGA_ActionStepKind::UseSmartObject;
		BuySubStep.Status = EEGA_TaskSubStepStatus::Active;
		CheckpointTask.SubSteps.Add(BuySubStep);
		TestTrue(TEXT("Created Task_V412_Checkpoint"), CourierAgent->CreateOrUpdateAgentTask(CheckpointTask));

		TestTrue(TEXT("AdvanceOrFailTaskSubStep succeeded on final substep"),
			CourierAgent->AdvanceOrFailTaskSubStep(TEXT("Task_V412_Checkpoint"), TEXT("step_buy_apples"), true));
		FEGA_AgentTask CheckpointSnap;
		TestTrue(TEXT("Completed substep transitions task to AwaitingCheckpoint (NOT premature ReturningToReport)"),
			CourierAgent->GetHighestPriorityOpenTask(CheckpointSnap)
			&& CheckpointSnap.TaskId == TEXT("Task_V412_Checkpoint")
			&& CheckpointSnap.Status == EEGA_AgentTaskStatus::AwaitingCheckpoint
			&& CheckpointSnap.Status != EEGA_AgentTaskStatus::ReturningToReport);
	}

	// 5. InjectStructuredDialogueOptionsForActor forwards FEGA_QuickReplyOption::OptionId (SDQ_AcceptQuest:<Guid>)
	{
		CourierAgent->SetActiveDialogueSession(PlayerActor, TEXT("Player"), false);

		TArray<FEGA_QuickReplyOption> ForwardedOptions;
		FString ForwardedHint;
		int32 StructuredBroadcastCount = 0;
		const FDelegateHandle StructHandle = Rig.HarnessSub->OnStructuredDialogueOptionsInjectedNative.AddLambda(
			[&ForwardedOptions, &ForwardedHint, &StructuredBroadcastCount](
				AActor*, AActor*, const TArray<FEGA_QuickReplyOption>& InOptions, const FString& InHint)
			{
				++StructuredBroadcastCount;
				ForwardedOptions = InOptions;
				ForwardedHint = InHint;
			});

		const FString MockQuestGuidStr = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens);
		const FName AcceptOptId(*FString::Printf(TEXT("SDQ_AcceptQuest:%s"), *MockQuestGuidStr));
		const FName DeclineOptId(*FString::Printf(TEXT("SDQ_DeclineQuest:%s"), *MockQuestGuidStr));

		TArray<FEGA_QuickReplyOption> StructuredInput;
		FEGA_QuickReplyOption AcceptOpt;
		AcceptOpt.OptionId = AcceptOptId;
		AcceptOpt.Label = FText::FromString(TEXT("接受委托(120g)"));
		AcceptOpt.SpokenText = TEXT("我接下这个委托。");
		StructuredInput.Add(AcceptOpt);

		FEGA_QuickReplyOption DeclineOpt;
		DeclineOpt.OptionId = DeclineOptId;
		DeclineOpt.Label = FText::FromString(TEXT("暂不接取"));
		DeclineOpt.SpokenText = TEXT("抱歉，这次我帮不上忙。");
		StructuredInput.Add(DeclineOpt);

		const bool bInjectedOk = Rig.HarnessSub->InjectStructuredDialogueOptionsForActor(
			CourierActor,
			PlayerActor,
			StructuredInput,
			TEXT("是否接取委托？"));

		Rig.HarnessSub->OnStructuredDialogueOptionsInjectedNative.Remove(StructHandle);
		CourierAgent->ClearActiveDialogueSession(PlayerActor);

		TestTrue(TEXT("InjectStructuredDialogueOptionsForActor succeeded"), bInjectedOk);
		TestEqual(TEXT("OnStructuredDialogueOptionsInjectedNative broadcast once"), StructuredBroadcastCount, 1);
		TestEqual(TEXT("Forwarded 2 structured quick-reply options"), ForwardedOptions.Num(), 2);
		TestEqual(TEXT("Forwarded Option[0].OptionId preserves SDQ_AcceptQuest:<Guid>"),
			ForwardedOptions.Num() >= 1 ? ForwardedOptions[0].OptionId : NAME_None, AcceptOptId);
		TestEqual(TEXT("Forwarded Option[1].OptionId preserves SDQ_DeclineQuest:<Guid>"),
			ForwardedOptions.Num() >= 2 ? ForwardedOptions[1].OptionId : NAME_None, DeclineOptId);
		TestEqual(TEXT("Forwarded PromptHint preserved"), ForwardedHint, FString(TEXT("是否接取委托？")));
	}

	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
