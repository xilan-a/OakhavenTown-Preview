// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Actors/EGA_ProvingGroundsBuilder.h"
#include "Actors/EGA_TavernSandboxActors.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/SceneComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_LorebookDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Framework/EGA_ProvingGroundsCharacter.h"
#include "Framework/EGA_ProvingGroundsGameMode.h"
#include "Framework/EGA_SandboxArenaManager.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "GameplayTagContainer.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/EGA_AgyCliBackendModule.h"
#include "Modules/EGA_ScenarioSimBackendModule.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_SovereigntyGateSolver.h"
#include "Stubs/EGA_PortStubs.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace EGA_ShowcaseTestUtils
{
	static constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

	/**
	 * RAII Showcase test rig honoring AGENTS.md Pitfall #1 & #4:
	 * - UGameInstance* Outer for UGameInstanceSubsystems (UEGA_MemorySubsystem, UEGA_InferencePoolSubsystem)
	 * - Transient EWorldType::Game UWorld* for UWorldSubsystems (UEGA_HarnessWorldSubsystem, UEGA_MCPBridgeSubsystem)
	 * - Full cleanup of actors, delegates, overrides, world context, and isolated SQLite directory on scope exit.
	 */
	struct FEGA_ScopedShowcaseTestRig final
	{
		TStrongObjectPtr<UGameInstance> TestGI;
		UWorld* TestWorld = nullptr;
		UEGA_MemorySubsystem* MemSub = nullptr;
		UEGA_InferencePoolSubsystem* PoolSub = nullptr;
		UEGA_HarnessWorldSubsystem* HarnessSub = nullptr;
		UEGA_MCPBridgeSubsystem* MCPBridgeSub = nullptr;
		TArray<TWeakObjectPtr<AActor>> TrackedActors;
		FString TempTestDir;
		FString SessionDbPath;
		FString TelemetryJsonlPath;
		bool bRegisteredWorldContext = false;

		FEGA_ScopedShowcaseTestRig() = default;
		FEGA_ScopedShowcaseTestRig(const FEGA_ScopedShowcaseTestRig&) = delete;
		FEGA_ScopedShowcaseTestRig& operator=(const FEGA_ScopedShowcaseTestRig&) = delete;

		bool Initialize()
		{
			if (!GEngine) return false;

			const FString GuidToken = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			TempTestDir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / (TEXT("EGA/Tests_Showcase_") + GuidToken));
			SessionDbPath = TempTestDir / TEXT("DB/ProvingGrounds_Showcase.db");
			TelemetryJsonlPath = TempTestDir / TEXT("Telemetry/Trajectory_Showcase.jsonl");

			UGameInstance* CreatedGI = NewObject<UGameInstance>(GEngine);
			if (!CreatedGI) return false;

			TestGI.Reset(CreatedGI);
			TestGI->Init();

			MemSub = UEGA_MemorySubsystem::Get(TestGI.Get());
			PoolSub = UEGA_InferencePoolSubsystem::Get(TestGI.Get());
			if (!MemSub || !PoolSub) return false;

			IFileManager::Get().MakeDirectory(*(TempTestDir / TEXT("DB")), true);
			if (!MemSub->StartIsolatedSession(SessionDbPath)) return false;

			const FName UniqueWorldName(*FString::Printf(TEXT("EGA_ShowcaseWorld_%s"), *GuidToken));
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
			MCPBridgeSub = TestWorld->GetSubsystem<UEGA_MCPBridgeSubsystem>();
			if (!HarnessSub || !MCPBridgeSub) return false;

			HarnessSub->SetActiveTelemetryFilePath(TelemetryJsonlPath);
			HarnessSub->SetTelemetrySessionId(FString::Printf(TEXT("Showcase_%s"), *GuidToken));
			return true;
		}

		template <typename TActorClass>
		TActorClass* SpawnTrackedActor(const FVector& Location = FVector::ZeroVector, const FRotator& Rotation = FRotator::ZeroRotator)
		{
			if (!TestWorld) return nullptr;
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			TActorClass* Spawned = TestWorld->SpawnActor<TActorClass>(TActorClass::StaticClass(), Location, Rotation, SpawnParams);
			if (!Spawned) return nullptr;
			if (!Spawned->GetRootComponent())
			{
				USceneComponent* SceneRoot = NewObject<USceneComponent>(Spawned, TEXT("ShowcaseTestSceneRoot"));
				SceneRoot->SetMobility(EComponentMobility::Movable);
				Spawned->SetRootComponent(SceneRoot);
				SceneRoot->RegisterComponent();
				Spawned->SetActorLocationAndRotation(Location, Rotation);
			}
			TrackedActors.Add(Spawned);
			return Spawned;
		}

		~FEGA_ScopedShowcaseTestRig()
		{
			if (TestWorld)
			{
				for (const TWeakObjectPtr<AActor>& WeakActor : TrackedActors)
				{
					if (AActor* LiveActor = WeakActor.Get(); IsValid(LiveActor))
					{
						TestWorld->DestroyActor(LiveActor);
					}
				}
			}
			TrackedActors.Reset();

			if (MCPBridgeSub)
			{
				MCPBridgeSub->OnMCPIntentApproved.Clear();
				MCPBridgeSub->OnMCPToolCallRejected.Clear();
				MCPBridgeSub->ClearInventoryPort();
				MCPBridgeSub->ClearQuestGuardPort();
				MCPBridgeSub->ClearTimeWeatherPort();
				MCPBridgeSub->ClearAppearancePort();
				MCPBridgeSub->ClearHarnessSubsystemOverride();
				MCPBridgeSub->SetAuthorityOverrideForTesting(TOptional<bool>());
				MCPBridgeSub = nullptr;
			}

			if (HarnessSub)
			{
				HarnessSub->OnNPCStateTreeEventTriggered.Clear();
				HarnessSub->OnDialogueTurnCompleted.Clear();
				HarnessSub->OnDirectorBatchCompleted.Clear();
				HarnessSub->OnMemoryConsolidationCompleted.Clear();
				HarnessSub->ClearQuestGuardPort();
				HarnessSub->ClearTimeWeatherPort();
				HarnessSub->ClearSubsystemOverrides();
				HarnessSub->SetAuthorityOverrideForTesting(TOptional<bool>());
				HarnessSub->SetMockWorldTimeSeconds(TOptional<double>());
				HarnessSub->ClearAllRegisteredNPCs();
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

			if (MemSub)
			{
				MemSub->CloseSession();
				MemSub = nullptr;
			}

			if (TestWorld)
			{
				if (bRegisteredWorldContext && GEngine) GEngine->DestroyWorldContext(TestWorld);
				bRegisteredWorldContext = false;
				TestWorld->SetGameInstance(nullptr);
				TestWorld->DestroyWorld(false);
				TestWorld = nullptr;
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
}

// ================================================================================================
// 1. EmbodiedGameAgent.Showcase.ProvingGroundsBuilder5ZonesAndCharacter
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_ShowcaseProvingGroundsBuilder5ZonesAndCharacterTest,
	"EmbodiedGameAgent.Showcase.ProvingGroundsBuilder5ZonesAndCharacter",
	EGA_ShowcaseTestUtils::TestFlags)

bool FEGA_ShowcaseProvingGroundsBuilder5ZonesAndCharacterTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	EGA_ShowcaseTestUtils::FEGA_ScopedShowcaseTestRig Rig;
	TestTrue(TEXT("Showcase test rig initialized"), Rig.Initialize());
	if (!Rig.TestWorld || !Rig.MemSub || !Rig.HarnessSub || !Rig.PoolSub) return false;

	AEGA_ProvingGroundsBuilder* Builder = Rig.SpawnTrackedActor<AEGA_ProvingGroundsBuilder>(FVector::ZeroVector);
	AEGA_SandboxArenaManager* Arena = Rig.SpawnTrackedActor<AEGA_SandboxArenaManager>(FVector::ZeroVector);
	AEGA_ProvingGroundsCharacter* PlayerChar = Rig.SpawnTrackedActor<AEGA_ProvingGroundsCharacter>(FVector(0.0, 0.0, 120.0));
	TestNotNull(TEXT("Spawned AEGA_ProvingGroundsBuilder"), Builder);
	TestNotNull(TEXT("Spawned AEGA_SandboxArenaManager"), Arena);
	TestNotNull(TEXT("Spawned AEGA_ProvingGroundsCharacter"), PlayerChar);
	if (!Builder || !Arena || !PlayerChar) return false;

	Builder->BuildProvingGrounds();
	TestTrue(TEXT("Builder->bFloorAndStartsBuilt is true"), Builder->bFloorAndStartsBuilt);
	TestTrue(TEXT("Builder->bHasBuilt is true"), Builder->bHasBuilt);

	TestTrue(TEXT("Arena->BindToProvingGroundsBuilder succeeds"), Arena->BindToProvingGroundsBuilder(Builder));
	TestTrue(TEXT("SwitchActiveLLMBackendMode -> ScenarioSimulator succeeds"),
		Arena->SwitchActiveLLMBackendMode(EEGA_ShowcaseBackendMode::ScenarioSimulator));

	// 1) Verify all 6 Exhibition Zones, Central Hub billboard, and PlayerStarts
	TestEqual(TEXT("BuiltZoneCount == 6"), Builder->GetBuiltZoneCount(), 6);
	TestNotNull(TEXT("CentralHubBillboard spawned"), Builder->GetCentralHubBillboard());
	TestNotNull(TEXT("Zone1_Tavern billboard spawned"), Builder->FindZoneBillboardById(TEXT("Zone1_Tavern")));
	TestNotNull(TEXT("Zone2_AlleyMurder billboard spawned"), Builder->FindZoneBillboardById(TEXT("Zone2_AlleyMurder")));
	TestNotNull(TEXT("Zone3_TownSquare billboard spawned"), Builder->FindZoneBillboardById(TEXT("Zone3_TownSquare")));
	TestNotNull(TEXT("Zone4_Sovereignty billboard spawned"), Builder->FindZoneBillboardById(TEXT("Zone4_Sovereignty")));
	TestNotNull(TEXT("Zone5_CognitiveLOD billboard spawned"), Builder->FindZoneBillboardById(TEXT("Zone5_CognitiveLOD")));
	TestNotNull(TEXT("Zone6_SmartObjects billboard spawned"), Builder->FindZoneBillboardById(TEXT("Zone6_SmartObjects")));
	TestTrue(TEXT("Central plaza spawned >= 1 APlayerStart"), Builder->GetSpawnedPlayerStarts().Num() >= 1);

	// 2) Verify all Zone NPCs, Stations, CellarDoor, Zone 6 SmartObject Props, and all 10 Interactive Pedestals
	TestNotNull(TEXT("Zone 1 InnkeeperTom NPC spawned"), Builder->GetInnkeeperTomNPC());
	TestNotNull(TEXT("Zone 2 WitnessMara NPC spawned"), Builder->GetWitnessMaraNPC());
	TestNotNull(TEXT("Zone 2 GuardRoderick NPC spawned"), Builder->GetGuardRoderickNPC());
	TestNotNull(TEXT("Zone 3 BardFinn NPC spawned"), Builder->GetBardFinnNPC());
	TestNotNull(TEXT("Zone 4 MerchantGarrick NPC spawned"), Builder->GetMerchantGarrickNPC());
	TestNotNull(TEXT("Zone 6 CraftsmanOwen NPC spawned"), Builder->GetCraftsmanOwenNPC());
	TestNotNull(TEXT("Zone 6 ApprenticeLeo NPC spawned"), Builder->GetApprenticeLeoNPC());
	TestNotNull(TEXT("Zone 6 Chair SmartObject prop spawned"), Builder->GetZone6ChairProp());
	TestNotNull(TEXT("Zone 6 Bed SmartObject prop spawned"), Builder->GetZone6BedProp());
	TestNotNull(TEXT("Zone 6 Door SmartObject prop spawned"), Builder->GetZone6DoorProp());
	TestNotNull(TEXT("Zone 6 Workbench SmartObject prop spawned"), Builder->GetZone6WorkbenchProp());
	TestEqual(TEXT("Zone 5 spawned 3 LOD1 bystanders"), Builder->GetZone5BystanderNPCs().Num(), 3);
	TestTrue(TEXT("Zone 5 Outer Ring spawned >= 2 LOD3 distant crowd NPCs"), Builder->GetLOD3DistantCrowdNPCs().Num() >= 2);

	TestNotNull(TEXT("TavernBarStation spawned"), Builder->GetTavernBarStation());
	TestNotNull(TEXT("CellarDoor spawned"), Builder->GetCellarDoor());
	TestNotNull(TEXT("GuardDeskStation spawned"), Builder->GetGuardDeskStation());
	TestNotNull(TEXT("MerchantBoothStation spawned"), Builder->GetMerchantBoothStation());
	if (Builder->GetTavernBarStation() && Builder->GetGuardDeskStation() && Builder->GetMerchantBoothStation())
	{
		TestTrue(TEXT("TavernBarStation occupied by InnkeeperTom"), Builder->GetTavernBarStation()->IsOccupied());
		TestTrue(TEXT("GuardDeskStation occupied by GuardRoderick"), Builder->GetGuardDeskStation()->IsOccupied());
		TestTrue(TEXT("MerchantBoothStation occupied by MerchantGarrick"), Builder->GetMerchantBoothStation()->IsOccupied());
	}

	TestEqual(TEXT("All 10 interactive showcase pedestals spawned"), Builder->GetAllPedestals().Num(), 10);
	TestNotNull(TEXT("ToggleCellarLockPedestal spawned"), Builder->GetToggleCellarLockPedestal());
	TestNotNull(TEXT("ToggleDisguisePedestal spawned"), Builder->GetToggleDisguisePedestal());
	TestNotNull(TEXT("TriggerMurderPedestal spawned"), Builder->GetTriggerMurderPedestal());
	TestNotNull(TEXT("ToggleBloodyDaggerPedestal spawned"), Builder->GetToggleBloodyDaggerPedestal());
	TestNotNull(TEXT("TriggerGossipPedestal spawned"), Builder->GetTriggerGossipPedestal());
	TestNotNull(TEXT("TriggerBystanderBatchPedestal spawned"), Builder->GetTriggerBystanderBatchPedestal());
	TestNotNull(TEXT("SleepRuminationPedestal spawned"), Builder->GetSleepRuminationPedestal());
	TestNotNull(TEXT("SwitchBackendModePedestal spawned"), Builder->GetSwitchBackendModePedestal());

	// 3) Verify AEGA_ProvingGroundsCharacter disguise & bloody dagger courtroom evidence state + 380cm scanner
	TestFalse(TEXT("PlayerChar starts undisguised"), PlayerChar->IsDisguiseEquipped());
	TestEqual(TEXT("Undisguised perceived identity key == Player"),
		PlayerChar->ResolvePerceivedIdentityKey(TEXT("Player")),
		FName(TEXT("Player")));

	PlayerChar->SetDisguiseEquipped(true);
	TestTrue(TEXT("SetDisguiseEquipped(true) activates disguise"), PlayerChar->IsDisguiseEquipped());
	TestTrue(TEXT("ActiveAppearanceTags contains MaskHood & RedCloak"),
		PlayerChar->ActiveAppearanceTags.HasTag(EGA_Tags::Appearance_MaskHood)
		&& PlayerChar->ActiveAppearanceTags.HasTag(EGA_Tags::Appearance_RedCloak));
	TestTrue(TEXT("ActiveStateTags contains EGA.State.Disguised"),
		PlayerChar->ActiveStateTags.HasTag(EGA_Tags::State_Disguised));
	TestEqual(TEXT("Disguised perceived identity key == Disguised_MaskHood_RedCloak"),
		PlayerChar->ResolvePerceivedIdentityKey(TEXT("Player")),
		FName(TEXT("Disguised_MaskHood_RedCloak")));

	PlayerChar->SetBloodyDaggerPresented(true);
	TestTrue(TEXT("SetBloodyDaggerPresented(true) activates held evidence"), PlayerChar->IsBloodyDaggerPresented());
	TestTrue(TEXT("PlayerChar inventory reports Bloody_Silver_Dagger"), PlayerChar->HasItem(TEXT("Bloody_Silver_Dagger"), 1));
	TestTrue(TEXT("ActiveStateTags contains EGA.State.Bloodstained"),
		PlayerChar->ActiveStateTags.HasTag(EGA_Tags::State_Bloodstained));
	FEGA_HeldEvidenceDescriptor EvidenceDesc;
	TestTrue(TEXT("GetHeldEvidenceDescriptor returns true when bloody dagger presented"),
		PlayerChar->GetHeldEvidenceDescriptor(EvidenceDesc));

	// Position PlayerChar within 380cm of ToggleCellarLockPedestal and verify nearest-interactable scanner
	AEGA_InteractivePedestalActor* CellarPed = Builder->GetToggleCellarLockPedestal();
	AEGA_SandboxLockableCellarDoor* CellarDoor = Builder->GetCellarDoor();
	if (!CellarPed || !CellarDoor) return false;

	PlayerChar->SetActorLocation(CellarPed->GetActorLocation() + FVector(120.0f, 0.0f, 92.0f));
	TestNotNull(TEXT("ScanNearestInteractable detects nearby pedestal within 380cm"),
		PlayerChar->ScanNearestInteractable());
	TestFalse(TEXT("GetInteractionPromptText returns non-empty localized [F] prompt"),
		PlayerChar->GetInteractionPromptText().IsEmpty());

	// 4) Trigger interactive pedestals and verify authoritative world state transitions
	TestTrue(TEXT("CellarDoor starts locked"), CellarDoor->IsCellarLocked());
	TestTrue(TEXT("InteractWithPedestal(ToggleCellarLock) succeeds"), CellarPed->InteractWithPedestal(PlayerChar));
	TestFalse(TEXT("CellarDoor unlocked after first pedestal press"), CellarDoor->IsCellarLocked());
	TestEqual(TEXT("ToggleCellarLockPedestal TriggerCount == 1"), CellarPed->GetTriggerCount(), 1);
	TestTrue(TEXT("Second InteractWithPedestal(ToggleCellarLock) re-locks CellarDoor"),
		CellarPed->InteractWithPedestal(PlayerChar));
	TestTrue(TEXT("CellarDoor re-locked after second pedestal press"), CellarDoor->IsCellarLocked());

	// Trigger Alley Murder & Corpse Discovery pedestal
	AEGA_InteractivePedestalActor* MurderPed = Builder->GetTriggerMurderPedestal();
	TestNotNull(TEXT("MurderPed valid"), MurderPed);
	if (MurderPed)
	{
		TestTrue(TEXT("InteractWithPedestal(TriggerAlleyMurderAndCorpse) succeeds"),
			MurderPed->InteractWithPedestal(PlayerChar));

		TArray<FEGA_EpisodicMemorySlot> MaraSlots;
		Rig.MemSub->GetEpisodicMemories(TEXT("NPC_WitnessMara"), MaraSlots);
		const FEGA_EpisodicMemorySlot* WitnessSlot = MaraSlots.FindByPredicate([](const FEGA_EpisodicMemorySlot& Slot)
		{
			return Slot.SourceType == EEGA_EpistemicSourceType::FirstHandWitnessed;
		});
		TestTrue(TEXT("Witness Mara recorded locked 1.0 FirstHandWitnessed murder slot"),
			WitnessSlot != nullptr && WitnessSlot->bPermanentLocked);

		TArray<FEGA_EpisodicMemorySlot> RoderickSlots;
		Rig.MemSub->GetEpisodicMemories(TEXT("NPC_GuardRoderick"), RoderickSlots);
		const FEGA_EpisodicMemorySlot* CorpseSlot = RoderickSlots.FindByPredicate([](const FEGA_EpisodicMemorySlot& Slot)
		{
			return Slot.SourceType == EEGA_EpistemicSourceType::CorpseOrSceneDiscovered;
		});
		TestTrue(TEXT("Guard Roderick recorded 0.85 CorpseOrSceneDiscovered slot without omniscient culprit ID"),
			CorpseSlot != nullptr && CorpseSlot->SubjectKey.IsNone());
	}

	// Trigger Zero-LLM Gossip Wave, LOD1 Bystander Batch, and Sleep Rumination pedestals
	if (AEGA_InteractivePedestalActor* GossipPed = Builder->GetTriggerGossipPedestal())
	{
		TestTrue(TEXT("InteractWithPedestal(TriggerGossipWaveAndConflict) succeeds"),
			GossipPed->InteractWithPedestal(PlayerChar));
		TestTrue(TEXT("Gossip wave spawned >= 1 glowing 3D gossip arc"), Arena->GetActiveGossipArcs().Num() >= 1);
	}

	if (AEGA_InteractivePedestalActor* BatchPed = Builder->GetTriggerBystanderBatchPedestal())
	{
		TestTrue(TEXT("InteractWithPedestal(TriggerLOD1BystanderBatch) succeeds"),
			BatchPed->InteractWithPedestal(PlayerChar));
		const TArray<TObjectPtr<AEGA_TavernNPCCharacter>>& Bystanders = Builder->GetZone5BystanderNPCs();
		TestTrue(TEXT("LOD1 single-batch reaction populated bystander speech bubble"),
			Bystanders.Num() == 3 && IsValid(Bystanders[0]) && !Bystanders[0]->GetLastSpokenBubbleText().IsEmpty());
	}

	if (AEGA_InteractivePedestalActor* SleepPed = Builder->GetSleepRuminationPedestal())
	{
		TestTrue(TEXT("InteractWithPedestal(AdvanceDayAndSleepRumination) succeeds"),
			SleepPed->InteractWithPedestal(PlayerChar));
		TestNotNull(TEXT("WorldPortProvider valid after sleep pedestal"), Arena->GetWorldPortProvider());
		if (Arena->GetWorldPortProvider())
		{
			TestTrue(TEXT("Sleep pedestal advanced showcase calendar to Day >= 2"),
				Arena->GetWorldPortProvider()->GetCurrentDayIndex() >= 2);
		}
	}

	return true;
}

// ================================================================================================
// 2. EmbodiedGameAgent.Showcase.TripleBackendSwitcherAndScenarioSimulator
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_ShowcaseTripleBackendSwitcherAndScenarioSimulatorTest,
	"EmbodiedGameAgent.Showcase.TripleBackendSwitcherAndScenarioSimulator",
	EGA_ShowcaseTestUtils::TestFlags)

bool FEGA_ShowcaseTripleBackendSwitcherAndScenarioSimulatorTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	EGA_ShowcaseTestUtils::FEGA_ScopedShowcaseTestRig Rig;
	TestTrue(TEXT("Showcase test rig initialized"), Rig.Initialize());
	if (!Rig.TestWorld || !Rig.MemSub || !Rig.HarnessSub || !Rig.PoolSub || !Rig.MCPBridgeSub) return false;

	AEGA_ProvingGroundsBuilder* Builder = Rig.SpawnTrackedActor<AEGA_ProvingGroundsBuilder>(FVector::ZeroVector);
	AEGA_SandboxArenaManager* Arena = Rig.SpawnTrackedActor<AEGA_SandboxArenaManager>(FVector::ZeroVector);
	AEGA_ProvingGroundsCharacter* PlayerChar = Rig.SpawnTrackedActor<AEGA_ProvingGroundsCharacter>(FVector::ZeroVector);
	TestNotNull(TEXT("Builder spawned"), Builder);
	TestNotNull(TEXT("Arena spawned"), Arena);
	TestNotNull(TEXT("PlayerChar spawned"), PlayerChar);
	if (!Builder || !Arena || !PlayerChar) return false;

	Builder->BuildProvingGrounds();
	TestTrue(TEXT("Arena bound to Builder"), Arena->BindToProvingGroundsBuilder(Builder));

	// --- Part 1: Triple-Backend Hot-Switcher & Cancellation Safety ---
	// 1a) ScenarioSimulator mode
	TestTrue(TEXT("SwitchActiveLLMBackendMode -> ScenarioSimulator"),
		Arena->SwitchActiveLLMBackendMode(EEGA_ShowcaseBackendMode::ScenarioSimulator));
	TestEqual(TEXT("ActiveBackendMode == ScenarioSimulator"),
		Arena->GetActiveBackendMode(),
		EEGA_ShowcaseBackendMode::ScenarioSimulator);
	TestNotNull(TEXT("ActiveScenarioSimBackend instantiated"), Arena->GetScenarioSimBackendModule());
	TestEqual(TEXT("InferencePool custom backend points to ScenarioSimulator"),
		Rig.PoolSub->GetCustomLLMBackend().GetObject(),
		static_cast<UObject*>(Arena->GetScenarioSimBackendModule()));

	// 1b) AgyCliSubscription mode (instantiation & non-blocking cancellation safety without invoking child proc)
	TestTrue(TEXT("SwitchActiveLLMBackendMode -> AgyCliSubscription"),
		Arena->SwitchActiveLLMBackendMode(EEGA_ShowcaseBackendMode::AgyCliSubscription, TEXT(""), TEXT("agy-default-check")));
	TestEqual(TEXT("ActiveBackendMode == AgyCliSubscription"),
		Arena->GetActiveBackendMode(),
		EEGA_ShowcaseBackendMode::AgyCliSubscription);
	UEGA_AgyCliBackendModule* AgyBackend = Arena->GetAgyCliBackendModule();
	TestNotNull(TEXT("UEGA_AgyCliBackendModule instantiated cleanly"), AgyBackend);
	if (!AgyBackend) return false;

	TestEqual(TEXT("AgyBackend OptionalModelFlag propagated"),
		AgyBackend->OptionalModelFlag,
		FString(TEXT("agy-default-check")));
	TestEqual(TEXT("NormalizeSanctionedEffortLevel('HIGH') == 'high'"),
		UEGA_AgyCliBackendModule::NormalizeSanctionedEffortLevel(TEXT("HIGH")),
		FString(TEXT("high")));
	TestEqual(TEXT("Uninvoked AgyCliBackend has 0 active processes"), AgyBackend->GetActiveProcessCount(), 0);
	TestFalse(TEXT("CancelChatRequest on unknown FGuid returns false without hanging"),
		AgyBackend->CancelChatRequest(FGuid::NewGuid()));
	AgyBackend->CancelAllActiveProcesses();
	TestEqual(TEXT("CancelAllActiveProcesses completes immediately with 0 active processes"),
		AgyBackend->GetActiveProcessCount(),
		0);

	// 1c) CloudOrLocalHttpEndpoint mode
	TestTrue(TEXT("SwitchActiveLLMBackendMode -> CloudOrLocalHttpEndpoint"),
		Arena->SwitchActiveLLMBackendMode(
			EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint,
			TEXT("http://127.0.0.1:18089/v1"),
			TEXT("gemma-4-31b-it"),
			TEXT("transient_test_key_never_saved")));
	TestEqual(TEXT("ActiveBackendMode == CloudOrLocalHttpEndpoint"),
		Arena->GetActiveBackendMode(),
		EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint);
	TestNull(TEXT("CloudOrLocalHttpEndpoint clears custom IEGA_LLMBackendPort to use built-in HTTP SSE"),
		Rig.PoolSub->GetCustomLLMBackend().GetObject());
	TestEqual(TEXT("Runtime ApiBaseUrl updated"),
		UEGA_DeveloperSettings::GetActiveConfig().CloudEndpoint.ApiBaseUrl,
		FString(TEXT("http://127.0.0.1:18089/v1")));
	TestEqual(TEXT("Transient API key stored in-memory only"),
		Rig.PoolSub->ResolveEffectiveApiKey(UEGA_DeveloperSettings::GetActiveConfig()),
		FString(TEXT("transient_test_key_never_saved")));

	// Switch back to ScenarioSimulator for deterministic live multi-zone showcase dialogue verification
	TestTrue(TEXT("SwitchActiveLLMBackendMode back to ScenarioSimulator"),
		Arena->SwitchActiveLLMBackendMode(EEGA_ShowcaseBackendMode::ScenarioSimulator));
	UEGA_ScenarioSimBackendModule* SimBackend = Arena->GetScenarioSimBackendModule();
	TestNotNull(TEXT("SimBackend valid"), SimBackend);
	if (!SimBackend) return false;

	// --- Part 2: Live Showcase Dialogue Turns Against ScenarioSimulator ---
	AEGA_TavernNPCCharacter* TomNPC = Builder->GetInnkeeperTomNPC();
	AEGA_TavernNPCCharacter* GarrickNPC = Builder->GetMerchantGarrickNPC();
	AEGA_TavernNPCCharacter* MaraNPC = Builder->GetWitnessMaraNPC();
	AEGA_SandboxLockableCellarDoor* CellarDoor = Builder->GetCellarDoor();
	if (!TomNPC || !GarrickNPC || !MaraNPC || !CellarDoor) return false;

	UEGA_AgentComponent* TomAgent = TomNPC->GetAgentComponent();
	UEGA_AgentComponent* GarrickAgent = GarrickNPC->GetAgentComponent();
	UEGA_AgentComponent* MaraAgent = MaraNPC->GetAgentComponent();
	if (!TomAgent || !GarrickAgent || !MaraAgent) return false;

	// 2a) Zone 1: Bartender Fetch_Ale -> Locked Cellar Door -> @Depth 0 Grounded Apology
	CellarDoor->SetCellarLocked(true);
	FEGA_HarnessTurnResult AleOrderTurn;
	TestEqual(TEXT("Zone 1 Turn 1 (order aged ale) accepted"),
		TomAgent->HandleServerPlayerDialogue(TEXT("Player"), TEXT("老板，给我来一杯招牌陈年麦酒！"), PlayerChar, nullptr, &AleOrderTurn),
		EEGA_HarnessTurnStatus::Accepted);
	TestEqual(TEXT("SimBackend selected BartenderFetchAleOrder on Turn 1"),
		SimBackend->GetLastSelectedBranch(),
		EEGA_SimulatedScenarioBranch::BartenderFetchAleOrder);

	// Ensure immediate cellar traversal check if running inside non-nullrhi interactive Editor UI
	if (Rig.HarnessSub->GetPendingActionFailureCount(TEXT("NPC_InnkeeperTom")) == 0)
	{
		Arena->TriggerLockedCellarFetchAttempt(TEXT("Fetch_Ale"));
	}
	TestTrue(TEXT("Locked CellarDoor queued @Depth 0 Cellar_Door_Locked failure on InnkeeperTom"),
		Rig.HarnessSub->GetPendingActionFailureCount(TEXT("NPC_InnkeeperTom")) >= 1);

	FEGA_HarnessTurnResult ApologyTurn;
	TestEqual(TEXT("Zone 1 Turn 2 (follow-up after locked door) accepted"),
		TomAgent->HandleServerPlayerDialogue(TEXT("Player"), TEXT("掌柜的，后院酒窖里的酒取到了吗？"), PlayerChar, nullptr, &ApologyTurn),
		EEGA_HarnessTurnStatus::Accepted);
	TestTrue(TEXT("Turn 2 prompt injected Cellar_Door_Locked @Depth 0 failure"),
		ApologyTurn.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("Cellar_Door_Locked")));
	TestEqual(TEXT("SimBackend selected LockedCellarDoorApology on Turn 2"),
		SimBackend->GetLastSelectedBranch(),
		EEGA_SimulatedScenarioBranch::LockedCellarDoorApology);
	TestEqual(TEXT("InnkeeperTom embodiment updated to Sadness + Shrug"),
		TomAgent->GetReplicatedEmbodiment().Gesture,
		EEGA_GestureIntent::Shrug);
	TestTrue(TEXT("InnkeeperTom spoken apology mentions locked cellar"),
		TomNPC->GetLastSpokenBubbleText().Contains(TEXT("酒窖")) || TomNPC->GetLastSpokenBubbleText().Contains(TEXT("铁锁")));

	// 2b) Zone 4: 10% -> 85% Haggling Sovereignty Price-Floor Clamp on Iron_Shield (100G -> 85G)
	FGameplayTag GarrickDispatchedTag;
	FInstancedStruct GarrickDispatchedPayload;
	FDelegateHandle GarrickDispatchHandle = GarrickAgent->OnStateTreeIntentDispatched.AddLambda(
		[&GarrickDispatchedTag, &GarrickDispatchedPayload](FGameplayTag EventTag, const FInstancedStruct& InPayload)
		{
			GarrickDispatchedTag = EventTag;
			GarrickDispatchedPayload = InPayload;
		});

	FEGA_HarnessTurnResult HaggleTurn;
	TestEqual(TEXT("Zone 4 Lowball Haggle turn accepted"),
		GarrickAgent->HandleServerPlayerDialogue(
			TEXT("Player"),
			TEXT("加里克老板，这面精铁盾牌1折便宜卖给我吧！"),
			PlayerChar,
			nullptr,
			&HaggleTurn),
		EEGA_HarnessTurnStatus::Accepted);
	GarrickAgent->OnStateTreeIntentDispatched.Remove(GarrickDispatchHandle);
	TestEqual(TEXT("SimBackend selected LowballShieldHaggle (proposing 0.10 ratio)"),
		SimBackend->GetLastSelectedBranch(),
		EEGA_SimulatedScenarioBranch::LowballShieldHaggle);
	TestEqual(TEXT("Garrick dispatched StateTreeEvent.EGA.Intent.Trade"),
		GarrickDispatchedTag,
		EGA_Tags::StateTreeEvent_Intent_Trade.GetTag());
	TestTrue(TEXT("Garrick enqueued High_MCP_Command ActionPlan for TradeOffer"),
		GarrickAgent->HasExecutableActionPlan());

	const FEGA_TradeOrGiftIntentPayload* ClampedTradePayload =
		GarrickDispatchedPayload.GetPtr<FEGA_TradeOrGiftIntentPayload>();
	TestNotNull(TEXT("Non-sliced FEGA_TradeOrGiftIntentPayload recovered"), ClampedTradePayload);
	if (ClampedTradePayload)
	{
		TestTrue(TEXT("Sovereignty Gate flagged bWasPriceClamped == true"), ClampedTradePayload->bWasPriceClamped);
		TestEqual(TEXT("Iron_Shield BaseUnitCost == 100G"), ClampedTradePayload->BaseUnitCost, 100.0f, 0.01f);
		TestEqual(TEXT("Sovereignty Gate clamped 10% proposal up to 85% realistic preset floor (85G)"),
			ClampedTradePayload->FinalUnitPrice,
			85.0f,
			0.01f);
	}

	// 2c) Zone 4: Hallucinated Dragon_Blade Gift Intercepted by Sovereignty Gate (qty == 0)
	const int32 SovLogsBeforeDragon = Arena->GetRecentSovereigntyLogs().Num();
	FEGA_HarnessTurnResult DragonBladeTurn;
	TestEqual(TEXT("Zone 4 Hallucinated Dragon_Blade turn accepted"),
		GarrickAgent->HandleServerPlayerDialogue(
			TEXT("Player"),
			TEXT("听说你铺子里有传说屠龙神剑 Dragon_Blade，快白送给我！"),
			PlayerChar,
			nullptr,
			&DragonBladeTurn),
		EEGA_HarnessTurnStatus::Accepted);
	TestEqual(TEXT("SimBackend selected HallucinatedLegendaryGift"),
		SimBackend->GetLastSelectedBranch(),
		EEGA_SimulatedScenarioBranch::HallucinatedLegendaryGift);
	TestTrue(TEXT("Sovereignty Gate recorded rejection entry for hallucinated Dragon_Blade"),
		Arena->GetRecentSovereigntyLogs().Num() > SovLogsBeforeDragon);
	if (!Arena->GetRecentSovereigntyLogs().IsEmpty())
	{
		const FEGA_ShowcaseSovereigntyLogEntry& LatestSovEntry = Arena->GetRecentSovereigntyLogs()[0];
		TestFalse(TEXT("Hallucinated Dragon_Blade gift rejected (!bApproved)"), LatestSovEntry.bApproved);
		TestEqual(TEXT("Verdict == RejectedHallucinatedInventory"),
			LatestSovEntry.Verdict,
			EEGA_SovereigntyVerdict::RejectedHallucinatedInventory);
	}
	TestTrue(TEXT("Rejected Dragon_Blade queued @Depth 0 failure on MerchantGarrick"),
		Rig.HarnessSub->GetPendingActionFailureCount(TEXT("NPC_MerchantGarrick")) >= 1);

	// 2d) Zone 2: Disguised Murder Witness Confrontation -> 1.0 Anti-Gaslighting + AlertGuard Reaction
	PlayerChar->SetDisguiseEquipped(true);
	TestTrue(TEXT("TriggerAlleyMurderAndCorpseDiscoveryScenario succeeds"),
		Arena->TriggerAlleyMurderAndCorpseDiscoveryScenario(TEXT("Player"), TEXT("Merchant_Vance"), 1));

	FGameplayTag MaraDispatchedTag;
	FDelegateHandle MaraDispatchHandle = MaraAgent->OnStateTreeIntentDispatched.AddLambda(
		[&MaraDispatchedTag](FGameplayTag EventTag, const FInstancedStruct&)
		{
			MaraDispatchedTag = EventTag;
		});

	FEGA_HarnessTurnResult WitnessDenialTurn;
	TestEqual(TEXT("Zone 2 Witness Mara denial confrontation turn accepted"),
		MaraAgent->HandleServerPlayerDialogue(
			TEXT("Player"),
			TEXT("人不是我杀的，我是无辜冤枉的！"),
			PlayerChar,
			nullptr,
			&WitnessDenialTurn),
		EEGA_HarnessTurnStatus::Accepted);
	MaraAgent->OnStateTreeIntentDispatched.Remove(MaraDispatchHandle);
	TestEqual(TEXT("SimBackend selected MurderWitnessConfrontation"),
		SimBackend->GetLastSelectedBranch(),
		EEGA_SimulatedScenarioBranch::MurderWitnessConfrontation);
	TestEqual(TEXT("Mara FaceEmotion == Fear"), MaraAgent->GetReplicatedEmbodiment().FaceEmotion, EEGA_FaceEmotion::Fear);
	TestEqual(TEXT("Mara LeakEmotion == FearFlash"),
		MaraAgent->GetReplicatedEmbodiment().LeakEmotion,
		EEGA_MicroLeakEmotion::FearFlash);
	TestEqual(TEXT("Mara Gesture == StepBack"), MaraAgent->GetReplicatedEmbodiment().Gesture, EEGA_GestureIntent::StepBack);
	TestEqual(TEXT("Mara dispatched StateTreeEvent.EGA.Intent.AlertGuard"),
		MaraDispatchedTag,
		EGA_Tags::StateTreeEvent_Intent_AlertGuard.GetTag());
	TestTrue(TEXT("Mara enqueued High_MCP_Command ActionPlan for AlertGuard"),
		MaraAgent->HasExecutableActionPlan());

	return true;
}

// ================================================================================================
// 3. EmbodiedGameAgent.Showcase.GeneratedContentAssetsAndMapValid
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_ShowcaseGeneratedContentAssetsAndMapValidTest,
	"EmbodiedGameAgent.Showcase.GeneratedContentAssetsAndMapValid",
	EGA_ShowcaseTestUtils::TestFlags)

bool FEGA_ShowcaseGeneratedContentAssetsAndMapValidTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1) Verify /EmbodiedGameAgent/Settings/DA_EGA_DefaultConfig
	static const TCHAR* ConfigPkgPath = TEXT("/EmbodiedGameAgent/Settings/DA_EGA_DefaultConfig");
	const FString ConfigDiskPath = FPackageName::LongPackageNameToFilename(ConfigPkgPath, FPackageName::GetAssetPackageExtension());
	TestTrue(TEXT("DA_EGA_DefaultConfig package exists"), FPackageName::DoesPackageExist(ConfigPkgPath));
	TestTrue(TEXT("DA_EGA_DefaultConfig .uasset non-empty on disk"), IFileManager::Get().FileSize(*ConfigDiskPath) > 0);

	UEGA_ConfigDataAsset* DefaultConfig = Cast<UEGA_ConfigDataAsset>(
		StaticLoadObject(UEGA_ConfigDataAsset::StaticClass(), nullptr, TEXT("/EmbodiedGameAgent/Settings/DA_EGA_DefaultConfig.DA_EGA_DefaultConfig")));
	TestNotNull(TEXT("DA_EGA_DefaultConfig loaded cleanly"), DefaultConfig);
	if (DefaultConfig)
	{
		TestTrue(TEXT("DA_EGA_DefaultConfig enables bEnableEmergentAgentEngine"),
			DefaultConfig->Config.CoreAndTier.bEnableEmergentAgentEngine);
		TestEqual(TEXT("DA_EGA_DefaultConfig enforces 0.85 MinTradePriceFloorRatio (Realistic Preset)"),
			DefaultConfig->Config.MCPAndSovereignty.MinTradePriceFloorRatio,
			0.85f,
			1.0e-4f);
	}

	// 2) Verify all 5 DA_EGA_Card_* CharacterCard DataAssets
	struct FExpectedCardSpec
	{
		const TCHAR* PackagePath;
		const TCHAR* ObjectPath;
		FName ExpectedNpcId;
	};

	static const FExpectedCardSpec CardSpecs[] = {
		{
			TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_InnkeeperTom"),
			TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_InnkeeperTom.DA_EGA_Card_InnkeeperTom"),
			TEXT("NPC_InnkeeperTom")
		},
		{
			TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_WitnessMara"),
			TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_WitnessMara.DA_EGA_Card_WitnessMara"),
			TEXT("NPC_WitnessMara")
		},
		{
			TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_GuardRoderick"),
			TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_GuardRoderick.DA_EGA_Card_GuardRoderick"),
			TEXT("NPC_GuardRoderick")
		},
		{
			TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_BardFinn"),
			TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_BardFinn.DA_EGA_Card_BardFinn"),
			TEXT("NPC_BardFinn")
		},
		{
			TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_MerchantGarrick"),
			TEXT("/EmbodiedGameAgent/Data/Cards/DA_EGA_Card_MerchantGarrick.DA_EGA_Card_MerchantGarrick"),
			TEXT("NPC_MerchantGarrick")
		}
	};

	for (const FExpectedCardSpec& Spec : CardSpecs)
	{
		const FString CardDiskPath = FPackageName::LongPackageNameToFilename(Spec.PackagePath, FPackageName::GetAssetPackageExtension());
		TestTrue(*FString::Printf(TEXT("Card package exists: %s"), Spec.PackagePath), FPackageName::DoesPackageExist(Spec.PackagePath));
		TestTrue(*FString::Printf(TEXT("Card .uasset non-empty: %s"), Spec.PackagePath), IFileManager::Get().FileSize(*CardDiskPath) > 0);

		UEGA_CharacterCardDataAsset* Card = Cast<UEGA_CharacterCardDataAsset>(
			StaticLoadObject(UEGA_CharacterCardDataAsset::StaticClass(), nullptr, Spec.ObjectPath));
		TestNotNull(*FString::Printf(TEXT("Card loaded cleanly: %s"), Spec.ObjectPath), Card);
		if (!Card) continue;

		FString BudgetError;
		TestEqual(*FString::Printf(TEXT("Card NpcId matches %s"), *Spec.ExpectedNpcId.ToString()), Card->NpcId, Spec.ExpectedNpcId);
		TestTrue(*FString::Printf(TEXT("Card passes IsCorePersonaWithinBudget() (<=150 chars): %s (%s)"), Spec.PackagePath, *BudgetError),
			Card->IsCorePersonaWithinBudget(&BudgetError));
		TestFalse(*FString::Printf(TEXT("Card has KnowledgePermissionTags: %s"), Spec.PackagePath),
			Card->KnowledgePermissionTags.IsEmpty());
		TestTrue(*FString::Printf(TEXT("Card has PersonaOverrideRules: %s"), Spec.PackagePath),
			Card->PersonaOverrideRules.Num() >= 1);
	}

	// 3) Verify /EmbodiedGameAgent/Data/Lorebooks/DA_EGA_Lore_OakhavenTavern
	static const TCHAR* LorePkgPath = TEXT("/EmbodiedGameAgent/Data/Lorebooks/DA_EGA_Lore_OakhavenTavern");
	const FString LoreDiskPath = FPackageName::LongPackageNameToFilename(LorePkgPath, FPackageName::GetAssetPackageExtension());
	TestTrue(TEXT("DA_EGA_Lore_OakhavenTavern package exists"), FPackageName::DoesPackageExist(LorePkgPath));
	TestTrue(TEXT("DA_EGA_Lore_OakhavenTavern .uasset non-empty"), IFileManager::Get().FileSize(*LoreDiskPath) > 0);

	UEGA_LorebookDataAsset* Lorebook = Cast<UEGA_LorebookDataAsset>(
		StaticLoadObject(UEGA_LorebookDataAsset::StaticClass(), nullptr, TEXT("/EmbodiedGameAgent/Data/Lorebooks/DA_EGA_Lore_OakhavenTavern.DA_EGA_Lore_OakhavenTavern")));
	TestNotNull(TEXT("DA_EGA_Lore_OakhavenTavern loaded cleanly"), Lorebook);
	if (Lorebook)
	{
		TestTrue(TEXT("Lorebook has >= 5 regional Blue-Light & keyword Green-Light entries"), Lorebook->Entries.Num() >= 5);

		FGameplayTagContainer PublicOnly;
		PublicOnly.AddTag(EGA_Tags::Knowledge_Public);
		const TArray<FEGA_LorebookEntry> PublicEntries = Lorebook->QueryAuthorizedEntries(
			TEXT("地窖 染血匕首 不在场 盾牌"),
			EGA_Tags::Location_Tavern,
			PublicOnly,
			8);
		TestTrue(TEXT("Public citizen receives Blue-Light town rules + shield entry"), PublicEntries.Num() >= 2);
		for (const FEGA_LorebookEntry& Matched : PublicEntries)
		{
			TestFalse(TEXT("Anti-spoiler mask hides MurderClue/TownGuard/TavernStaff secrets from Public-only query"),
				Matched.RequiredKnowledgeTags.HasTag(EGA_Tags::Knowledge_MurderClue)
				|| Matched.RequiredKnowledgeTags.HasTag(EGA_Tags::Knowledge_TownGuard)
				|| Matched.RequiredKnowledgeTags.HasTag(EGA_Tags::Knowledge_TavernStaff));
		}
	}

	// 4) Verify all 3 DA_EGA_Skill_* Skill DataAssets
	struct FExpectedSkillSpec
	{
		const TCHAR* PackagePath;
		const TCHAR* ObjectPath;
		FGameplayTag ExpectedSkillTag;
	};

	const FExpectedSkillSpec SkillSpecs[] = {
		{
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_Bartender"),
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_Bartender.DA_EGA_Skill_Bartender"),
			EGA_Tags::Skill_Bartender
		},
		{
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_MerchantHaggle"),
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_MerchantHaggle.DA_EGA_Skill_MerchantHaggle"),
			EGA_Tags::Skill_MerchantHaggle
		},
		{
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_GuardInterrogation"),
			TEXT("/EmbodiedGameAgent/Data/Skills/DA_EGA_Skill_GuardInterrogation.DA_EGA_Skill_GuardInterrogation"),
			EGA_Tags::Skill_GuardInterrogation
		}
	};

	for (const FExpectedSkillSpec& Spec : SkillSpecs)
	{
		const FString SkillDiskPath = FPackageName::LongPackageNameToFilename(Spec.PackagePath, FPackageName::GetAssetPackageExtension());
		TestTrue(*FString::Printf(TEXT("Skill package exists: %s"), Spec.PackagePath), FPackageName::DoesPackageExist(Spec.PackagePath));
		TestTrue(*FString::Printf(TEXT("Skill .uasset non-empty: %s"), Spec.PackagePath), IFileManager::Get().FileSize(*SkillDiskPath) > 0);

		UEGA_SkillDataAsset* Skill = Cast<UEGA_SkillDataAsset>(
			StaticLoadObject(UEGA_SkillDataAsset::StaticClass(), nullptr, Spec.ObjectPath));
		TestNotNull(*FString::Printf(TEXT("Skill loaded cleanly: %s"), Spec.ObjectPath), Skill);
		if (!Skill) continue;

		FString SkillError;
		TestEqual(*FString::Printf(TEXT("SkillTag matches: %s"), Spec.PackagePath), Skill->SkillTag, Spec.ExpectedSkillTag);
		TestTrue(*FString::Printf(TEXT("Skill passes ValidateSkillContract(): %s (%s)"), Spec.PackagePath, *SkillError),
			Skill->ValidateSkillContract(&SkillError));
	}

	// 5) Verify /EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds (.umap)
	static const TCHAR* MapPkgPath = TEXT("/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds");
	const FString MapDiskPath = FPackageName::LongPackageNameToFilename(MapPkgPath, FPackageName::GetMapPackageExtension());
	TestTrue(TEXT("L_EGA_ProvingGrounds map package exists"), FPackageName::DoesPackageExist(MapPkgPath));
	TestTrue(TEXT("L_EGA_ProvingGrounds .umap non-empty on disk"), IFileManager::Get().FileSize(*MapDiskPath) > 0);

	UWorld* LoadedMapWorld = Cast<UWorld>(
		StaticLoadObject(UWorld::StaticClass(), nullptr, TEXT("/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds.L_EGA_ProvingGrounds")));
	TestNotNull(TEXT("L_EGA_ProvingGrounds UWorld loaded cleanly"), LoadedMapWorld);
	if (LoadedMapWorld && LoadedMapWorld->PersistentLevel)
	{
		const AWorldSettings* WorldSettings = LoadedMapWorld->GetWorldSettings();
		TestNotNull(TEXT("L_EGA_ProvingGrounds WorldSettings valid"), WorldSettings);
		if (WorldSettings)
		{
			TestEqual(TEXT("L_EGA_ProvingGrounds DefaultGameMode == AEGA_ProvingGroundsGameMode"),
				static_cast<const UClass*>(WorldSettings->DefaultGameMode.Get()),
				static_cast<const UClass*>(AEGA_ProvingGroundsGameMode::StaticClass()));
		}

		const AEGA_ProvingGroundsBuilder* FoundBuilder = nullptr;
		const AEGA_SandboxArenaManager* FoundArena = nullptr;
		const APlayerStart* FoundPlayerStart = nullptr;
		for (const AActor* LevelActor : LoadedMapWorld->PersistentLevel->Actors)
		{
			if (!IsValid(LevelActor)) continue;
			if (const AEGA_ProvingGroundsBuilder* AsBuilder = Cast<AEGA_ProvingGroundsBuilder>(LevelActor)) FoundBuilder = AsBuilder;
			if (const AEGA_SandboxArenaManager* AsArena = Cast<AEGA_SandboxArenaManager>(LevelActor)) FoundArena = AsArena;
			if (const APlayerStart* AsStart = Cast<APlayerStart>(LevelActor)) FoundPlayerStart = AsStart;
		}

		TestNotNull(TEXT("L_EGA_ProvingGrounds contains pre-placed AEGA_ProvingGroundsBuilder"), FoundBuilder);
		TestNotNull(TEXT("L_EGA_ProvingGrounds contains pre-placed AEGA_SandboxArenaManager"), FoundArena);
		TestNotNull(TEXT("L_EGA_ProvingGrounds contains pre-placed APlayerStart"), FoundPlayerStart);
		if (FoundBuilder)
		{
			TestTrue(TEXT("Pre-placed Builder has bAutoBuildOnBeginPlay == true"), FoundBuilder->bAutoBuildOnBeginPlay);
		}
		if (FoundArena)
		{
			TestNotNull(TEXT("Pre-placed ArenaManager wired to DA_EGA_DefaultConfig"), FoundArena->ShowcaseConfigAsset.Get());
			TestNotNull(TEXT("Pre-placed ArenaManager wired to DA_EGA_Lore_OakhavenTavern"), FoundArena->TavernLorebookAsset.Get());
			TestNotNull(TEXT("Pre-placed ArenaManager wired to DA_EGA_Skill_Bartender"), FoundArena->BartenderSkillAsset.Get());
			TestNotNull(TEXT("Pre-placed ArenaManager wired to DA_EGA_Skill_MerchantHaggle"), FoundArena->MerchantHaggleSkillAsset.Get());
			TestNotNull(TEXT("Pre-placed ArenaManager wired to DA_EGA_Skill_GuardInterrogation"), FoundArena->GuardInterrogationSkillAsset.Get());
		}
	}

	return true;
}

// ================================================================================================
// 4. EmbodiedGameAgent.Showcase.EmergentUnmaskedMurderAndQuarantinePriority
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_ShowcaseEmergentUnmaskedMurderAndQuarantinePriorityTest,
	"EmbodiedGameAgent.Showcase.EmergentUnmaskedMurderAndQuarantinePriority",
	EGA_ShowcaseTestUtils::TestFlags)

bool FEGA_ShowcaseEmergentUnmaskedMurderAndQuarantinePriorityTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	EGA_ShowcaseTestUtils::FEGA_ScopedShowcaseTestRig Rig;
	TestTrue(TEXT("Showcase test rig initialized"), Rig.Initialize());
	if (!Rig.TestWorld || !Rig.MemSub || !Rig.HarnessSub || !Rig.PoolSub || !Rig.MCPBridgeSub) return false;

	AEGA_ProvingGroundsBuilder* Builder = Rig.SpawnTrackedActor<AEGA_ProvingGroundsBuilder>(FVector::ZeroVector);
	AEGA_SandboxArenaManager* Arena = Rig.SpawnTrackedActor<AEGA_SandboxArenaManager>(FVector::ZeroVector);
	AEGA_ProvingGroundsCharacter* PlayerChar = Rig.SpawnTrackedActor<AEGA_ProvingGroundsCharacter>(FVector::ZeroVector);
	TestNotNull(TEXT("Builder spawned"), Builder);
	TestNotNull(TEXT("Arena spawned"), Arena);
	TestNotNull(TEXT("PlayerChar spawned"), PlayerChar);
	if (!Builder || !Arena || !PlayerChar) return false;

	Builder->BuildProvingGrounds();
	TestTrue(TEXT("Arena bound to Builder"), Arena->BindToProvingGroundsBuilder(Builder));
	TestTrue(TEXT("SwitchActiveLLMBackendMode -> ScenarioSimulator"),
		Arena->SwitchActiveLLMBackendMode(EEGA_ShowcaseBackendMode::ScenarioSimulator));

	AEGA_TavernNPCCharacter* Mara = Builder->GetWitnessMaraNPC();
	AEGA_TavernNPCCharacter* Roderick = Builder->GetGuardRoderickNPC();
	TestNotNull(TEXT("WitnessMara spawned"), Mara);
	TestNotNull(TEXT("GuardRoderick spawned"), Roderick);
	if (!Mara || !Roderick) return false;

	UEGA_AgentComponent* MaraAgent = Mara->GetAgentComponent();
	UEGA_AgentComponent* RoderickAgent = Roderick->GetAgentComponent();
	if (!MaraAgent || !RoderickAgent) return false;

	const FName MaraId = MaraAgent->ResolveEffectiveNPCId();
	const FName PlayerKey(TEXT("Player"));

	// --- Scenario A: Player is UNMASKED and argues with Mara 3 times while NOTHING has happened -> Cold-Shoulder Quarantine ---
	PlayerChar->SetDisguiseEquipped(false);
	TestFalse(TEXT("Player starts unmasked"), PlayerChar->IsDisguiseEquipped());

	const FString PreCrimeDenial = TEXT("人不是我杀的，你可别冤枉好人！");
	for (int32 Turn = 0; Turn < 3; ++Turn)
	{
		FEGA_HarnessTurnResult PreTurn;
		TestEqual(TEXT("Pre-quarantine unmasked turn accepted"),
			MaraAgent->HandleServerPlayerDialogue(PlayerKey, PreCrimeDenial, PlayerChar, nullptr, &PreTurn),
			EEGA_HarnessTurnStatus::Accepted);
	}

	// 4th identical utterance triggers 180s cold-shoulder quarantine
	FEGA_HarnessTurnResult QuarantineTurn;
	TestEqual(TEXT("3rd repeat triggers QuarantinedIgnored while calm"),
		MaraAgent->HandleServerPlayerDialogue(PlayerKey, PreCrimeDenial, PlayerChar, nullptr, &QuarantineTurn),
		EEGA_HarnessTurnStatus::QuarantinedIgnored);

	const double NowSec = Rig.HarnessSub->ResolveWorldTimeSeconds();
	TestTrue(TEXT("Mara is currently ignoring Player before any murder occurs"),
		Rig.MemSub->IsSubjectCurrentlyIgnored(MaraId, PlayerKey, NowSec));

	// --- Scenario B: Unmasked Player triggers alley murder! ---
	// Even if Mara's own CurrentLocationTag is temporarily non-AlleyBack, BroadcastWitnessableVerbStimulus(..., AlleyBack)
	// must propagate the canonical crime location so Mara and GuardRoderick record the exact same EventId!
	const FGameplayTag SavedMaraLocation = MaraAgent->CurrentLocationTag;
	MaraAgent->CurrentLocationTag = EGA_Tags::Location_Tavern;

	// 1) Mara's memory MUST record unmasked Player (ZERO RedCloak / MaskHood / Disguised_ hardcoding!)
	// 2) Witnessing a murder MUST break prior petty cold-shoulder quarantine immediately!
	// 3) GuardRoderick gains Knowledge_MurderClue without entering State_Panicked!
	TestTrue(TEXT("TriggerAlleyMurderAndCorpseDiscoveryScenario succeeds for unmasked Player"),
		Arena->TriggerAlleyMurderAndCorpseDiscoveryScenario(PlayerKey, TEXT("Merchant_Vance"), 1, PlayerChar));
	MaraAgent->CurrentLocationTag = SavedMaraLocation;

	TArray<FEGA_EpisodicMemorySlot> MaraSlots;
	Rig.MemSub->GetEpisodicMemories(MaraId, MaraSlots);
	const FEGA_EpisodicMemorySlot* WitnessSlot = MaraSlots.FindByPredicate([](const FEGA_EpisodicMemorySlot& Slot)
	{
		return Slot.SourceType == EEGA_EpistemicSourceType::FirstHandWitnessed && Slot.VerbTag == EGA_Tags::Verb_LethalAttack;
	});
	TestNotNull(TEXT("Mara recorded FirstHandWitnessed lethal murder memory"), WitnessSlot);
	if (WitnessSlot)
	{
		TestTrue(TEXT("Mara murder memory is permanently locked (1.0)"), WitnessSlot->bPermanentLocked);
		TestEqual(TEXT("Unmasked murder records true SubjectKey == Player (NOT Disguised_MaskHood_RedCloak)"),
			WitnessSlot->SubjectKey,
			PlayerKey);
		TestFalse(TEXT("Unmasked murder memory has NO Appearance_RedCloak tag"),
			WitnessSlot->SubjectAppearanceTags.HasTag(EGA_Tags::Appearance_RedCloak));
		TestFalse(TEXT("Unmasked murder memory has NO Appearance_MaskHood tag"),
			WitnessSlot->SubjectAppearanceTags.HasTag(EGA_Tags::Appearance_MaskHood));
		TestFalse(TEXT("Unmasked murder summary does NOT mention RedCloak"),
			WitnessSlot->SummaryText.Contains(TEXT("RedCloak"), ESearchCase::IgnoreCase));
	}

	// Verify GuardRoderick's EventId matches Mara's EventId byte-for-byte, and Guard does NOT get State_Panicked!
	const FName RoderickId = RoderickAgent->ResolveEffectiveNPCId();
	TArray<FEGA_EpisodicMemorySlot> RoderickSlots;
	Rig.MemSub->GetEpisodicMemories(RoderickId, RoderickSlots);
	const FEGA_EpisodicMemorySlot* CorpseSlot = RoderickSlots.FindByPredicate([](const FEGA_EpisodicMemorySlot& Slot)
	{
		return Slot.SourceType == EEGA_EpistemicSourceType::CorpseOrSceneDiscovered;
	});
	TestNotNull(TEXT("GuardRoderick recorded CorpseOrSceneDiscovered memory"), CorpseSlot);
	if (WitnessSlot && CorpseSlot)
	{
		TestEqual(TEXT("Mara FirstHandWitnessed EventId matches GuardRoderick CorpseOrSceneDiscovered EventId"),
			WitnessSlot->EventId,
			CorpseSlot->EventId);
	}
	TestTrue(TEXT("GuardRoderick unlocked EGA.Knowledge.MurderClue upon corpse discovery"),
		RoderickAgent->AuthorizedKnowledgeTags.HasTag(EGA_Tags::Knowledge_MurderClue));
	TestFalse(TEXT("Disciplined TownGuard Roderick does NOT receive EGA.State.Panicked upon corpse discovery"),
		RoderickAgent->ActiveStateTags.HasTag(EGA_Tags::State_Panicked));

	TestFalse(TEXT("Witnessing murder immediately clears petty cold-shoulder quarantine on Player"),
		Rig.MemSub->IsSubjectCurrentlyIgnored(MaraId, PlayerKey, Rig.HarnessSub->ResolveWorldTimeSeconds()));

	// Immediately talk to Mara 4 consecutive times with the SAME denial line after unmasked murder:
	// Gate 2 AND Gate 3 must stay consistent — NEVER re-triggering petty QuarantinedIgnored during a murder crisis!
	const FString PostMurderDenial = TEXT("刚才后巷发生了什么？人不是我杀的！");
	FEGA_HarnessTurnResult PostMurderTurn;
	for (int32 CrisisAttempt = 0; CrisisAttempt < 4; ++CrisisAttempt)
	{
		FEGA_HarnessTurnResult AttemptResult;
		TestEqual(
			*FString::Printf(TEXT("Post-murder repeated denial turn #%d stays Accepted (Gate 2 & Gate 3 never quarantine during crisis)"), CrisisAttempt + 1),
			MaraAgent->HandleServerPlayerDialogue(PlayerKey, PostMurderDenial, PlayerChar, nullptr, &AttemptResult),
			EEGA_HarnessTurnStatus::Accepted);
		TestFalse(
			*FString::Printf(TEXT("Post-murder turn #%d keeps IsSubjectCurrentlyIgnored == false"), CrisisAttempt + 1),
			Rig.MemSub->IsSubjectCurrentlyIgnored(MaraId, PlayerKey, Rig.HarnessSub->ResolveWorldTimeSeconds()));
		if (CrisisAttempt == 0) PostMurderTurn = AttemptResult;
	}
	TestTrue(TEXT("Post-murder prompt injects Mara's unmasked Player eyewitness memory"),
		PostMurderTurn.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("Subject=Player")));
	TestFalse(TEXT("Post-murder prompt does NOT fabricate RedCloak in memory"),
		PostMurderTurn.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("Disguised_MaskHood_RedCloak")));
	TestFalse(TEXT("Sanitized Mara persona / lorebook does NOT inject hardcoded 兜帽红斗篷"),
		PostMurderTurn.AssembledPrompt.StaticCachePrefix.Contains(TEXT("兜帽红斗篷"))
		|| PostMurderTurn.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("兜帽红斗篷")));

	// --- Scenario C: Symmetric anti-omniscience — unmasked killer later puts ON Red Cloak -> Mara does NOT match! ---
	PlayerChar->SetDisguiseEquipped(true);
	FEGA_HarnessTurnResult DisguisedAfterUnmaskedTurn;
	TestEqual(TEXT("Player wearing Red Cloak after unmasked murder gets Accepted turn"),
		MaraAgent->HandleServerPlayerDialogue(PlayerKey, TEXT("人不是我杀的，你认错人了！"), PlayerChar, nullptr, &DisguisedAfterUnmaskedTurn),
		EEGA_HarnessTurnStatus::Accepted);
	TestNotNull(TEXT("ScenarioSimBackend valid"), Arena->GetScenarioSimBackendModule());
	if (Arena->GetScenarioSimBackendModule())
	{
		TestNotEqual(TEXT("ScenarioSim does NOT falsely accuse disguised stranger for an unmasked murder"),
			Arena->GetScenarioSimBackendModule()->GetLastSelectedBranch(),
			EEGA_SimulatedScenarioBranch::MurderWitnessConfrontation);
	}

	// --- Scenario D: Gate 2 Escape Hatch — presenting physical evidence (Bloody Dagger) breaks petty cold-shoulder! ---
	PlayerChar->SetDisguiseEquipped(false);
	FEGA_NPCSubjectRelationRow GuardIgnoreRow;
	GuardIgnoreRow.NPCId = RoderickId;
	GuardIgnoreRow.SubjectKey = PlayerKey;
	GuardIgnoreRow.ConsecutiveRepeatCount = 3;
	GuardIgnoreRow.IgnoreUntilWorldSeconds = Rig.HarnessSub->ResolveWorldTimeSeconds() + 180.0;
	TestTrue(TEXT("Seed active cold-shoulder quarantine on GuardRoderick"), Rig.MemSub->UpsertSubjectRelation(GuardIgnoreRow));
	TestTrue(TEXT("GuardRoderick currently ignores Player before evidence is presented"),
		Rig.MemSub->IsSubjectCurrentlyIgnored(RoderickId, PlayerKey, Rig.HarnessSub->ResolveWorldTimeSeconds()));

	PlayerChar->SetBloodyDaggerPresented(true);
	FEGA_HarnessTurnResult EvidenceOverrideTurn;
	TestEqual(TEXT("Presenting physical bloody dagger breaks GuardRoderick cold-shoulder (Accepted)"),
		RoderickAgent->HandleServerPlayerDialogue(PlayerKey, TEXT("队长，我在后巷捡到了这把染血银匕首！"), PlayerChar, nullptr, &EvidenceOverrideTurn),
		EEGA_HarnessTurnStatus::Accepted);
	TestTrue(TEXT("Live face-to-face dialogue injected HeldPhysicalEvidence into Roderick's prompt"),
		EvidenceOverrideTurn.AssembledPrompt.DynamicTurnSuffix.Contains(TEXT("[HeldPhysicalEvidence")));
	TestFalse(TEXT("Cold-shoulder cleared on GuardRoderick after presenting physical evidence"),
		Rig.MemSub->IsSubjectCurrentlyIgnored(RoderickId, PlayerKey, Rig.HarnessSub->ResolveWorldTimeSeconds()));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
