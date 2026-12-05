// Copyright Cooker Project. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"

#include "Actors/EGA_ProvingGroundsBuilder.h"
#include "Actors/EGA_TavernSandboxActors.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/EGA_AgentComponent.h"
#include "Components/EGA_PlayerDialogueComponent.h"
#include "Components/SceneComponent.h"
#include "Data/EGA_CharacterCardDataAsset.h"
#include "Data/EGA_LorebookDataAsset.h"
#include "Data/EGA_SkillDataAsset.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/EGA_ProvingGroundsCharacter.h"
#include "Framework/EGA_ProvingGroundsGameMode.h"
#include "Framework/EGA_ProvingGroundsPlayerController.h"
#include "Framework/EGA_SandboxArenaManager.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Layout/Geometry.h"
#include "Containers/Ticker.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "NavigationSystem.h"
#include "Modules/EGA_AgyCliBackendModule.h"
#include "Modules/EGA_ScenarioSimBackendModule.h"
#include "Settings/EGA_ConfigDataAsset.h"
#include "Settings/EGA_DeveloperSettings.h"
#include "Solvers/EGA_SchemaCompiler.h"
#include "Stubs/EGA_PortStubs.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_InferencePoolSubsystem.h"
#include "Subsystems/EGA_MCPBridgeSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "Types/EGA_CoreTypes.h"
#include "Types/EGA_MemoryTypes.h"
#include "Types/EGA_OutputContracts.h"
#include "Types/EGA_Tags.h"
#include "UI/SEGA_BrainInspectorOverlay.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace EGA_SelfCheckTestUtils
{
	static constexpr EAutomationTestFlags TestFlags =
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter;

	struct FEGA_ScopedLoadedMapPlayRig final
	{
		TStrongObjectPtr<UGameInstance> TestGI;
		UWorld* PlayWorld = nullptr;
		UEGA_MemorySubsystem* MemSub = nullptr;
		UEGA_InferencePoolSubsystem* PoolSub = nullptr;
		UEGA_HarnessWorldSubsystem* HarnessSub = nullptr;
		UEGA_MCPBridgeSubsystem* MCPBridgeSub = nullptr;
		bool bRegisteredWorldContext = false;

		FEGA_ScopedLoadedMapPlayRig() = default;
		FEGA_ScopedLoadedMapPlayRig(const FEGA_ScopedLoadedMapPlayRig&) = delete;
		FEGA_ScopedLoadedMapPlayRig& operator=(const FEGA_ScopedLoadedMapPlayRig&) = delete;

		bool LoadAndStartMap(const TCHAR* MapObjectPath)
		{
			if (!GEngine || !MapObjectPath) return false;

			UWorld* SourceMapWorld = Cast<UWorld>(StaticLoadObject(UWorld::StaticClass(), nullptr, MapObjectPath));
			if (!IsValid(SourceMapWorld)) return false;

			UGameInstance* CreatedGI = NewObject<UGameInstance>(GEngine);
			if (!CreatedGI) return false;
			TestGI.Reset(CreatedGI);
			TestGI->Init();

			MemSub = UEGA_MemorySubsystem::Get(TestGI.Get());
			PoolSub = UEGA_InferencePoolSubsystem::Get(TestGI.Get());
			if (!MemSub || !PoolSub) return false;

			static int32 NextSelfCheckPIEId = 840;
			const int32 TestPIEId = ++NextSelfCheckPIEId;
			const FString PkgName = FString::Printf(TEXT("/Temp/EGA_SelfCheckMap_%d_%s"),
				TestPIEId,
				*FGuid::NewGuid().ToString(EGuidFormats::Digits));
			UPackage* TransientWorldPkg = CreatePackage(*PkgName);
			if (!TransientWorldPkg) return false;

			TransientWorldPkg->SetPackageFlags(PKG_PlayInEditor | PKG_NewlyCreated);
			TransientWorldPkg->SetPIEInstanceID(TestPIEId);
			if (SourceMapWorld->GetOutermost())
			{
				TransientWorldPkg->SetLoadedPath(SourceMapWorld->GetOutermost()->GetLoadedPath());
			}
			TransientWorldPkg->MarkAsFullyLoaded();

			PlayWorld = UWorld::GetDuplicatedWorldForPIE(SourceMapWorld, TransientWorldPkg, TestPIEId);
			if (!IsValid(PlayWorld)) return false;

			PlayWorld->ClearFlags(RF_Standalone);
			PlayWorld->WorldType = EWorldType::Game;
			PlayWorld->SetFeatureLevel(SourceMapWorld->GetFeatureLevel());
			PlayWorld->SetGameInstance(TestGI.Get());

			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.OwningGameInstance = TestGI.Get();
			WorldContext.SetCurrentWorld(PlayWorld);
			bRegisteredWorldContext = true;

			if (!PlayWorld->bIsWorldInitialized) PlayWorld->InitWorld();
			PlayWorld->SetGameMode(FURL());
			PlayWorld->InitializeActorsForPlay(FURL());
			PlayWorld->BeginPlay();

			HarnessSub = PlayWorld->GetSubsystem<UEGA_HarnessWorldSubsystem>();
			MCPBridgeSub = PlayWorld->GetSubsystem<UEGA_MCPBridgeSubsystem>();
			return IsValid(HarnessSub) && IsValid(MCPBridgeSub);
		}

		~FEGA_ScopedLoadedMapPlayRig()
		{
			if (PlayWorld && PlayWorld->HasBegunPlay()) PlayWorld->EndPlay(EEndPlayReason::EndPlayInEditor);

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

			if (MemSub)
			{
				MemSub->CloseSession();
				MemSub = nullptr;
			}

			if (PlayWorld)
			{
				if (bRegisteredWorldContext && GEngine) GEngine->DestroyWorldContext(PlayWorld);
				bRegisteredWorldContext = false;
				PlayWorld->SetGameInstance(nullptr);
				PlayWorld->DestroyWorld(false);
				PlayWorld = nullptr;
			}

			if (TestGI.IsValid())
			{
				TestGI->Shutdown();
				TestGI->MarkAsGarbage();
				TestGI.Reset();
			}

			UEGA_DeveloperSettings::ClearAllRuntimeOverrides();
		}
	};

	struct FEGA_ScopedSyntheticWorldRig final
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

		FEGA_ScopedSyntheticWorldRig() = default;
		FEGA_ScopedSyntheticWorldRig(const FEGA_ScopedSyntheticWorldRig&) = delete;
		FEGA_ScopedSyntheticWorldRig& operator=(const FEGA_ScopedSyntheticWorldRig&) = delete;

		bool Initialize()
		{
			if (!GEngine) return false;

			const FString GuidToken = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			TempTestDir = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / (TEXT("EGA/Tests_SelfCheck_") + GuidToken));
			SessionDbPath = TempTestDir / TEXT("DB/SelfCheck.db");
			TelemetryJsonlPath = TempTestDir / TEXT("Telemetry/SelfCheck.jsonl");

			UGameInstance* CreatedGI = NewObject<UGameInstance>(GEngine);
			if (!CreatedGI) return false;

			TestGI.Reset(CreatedGI);
			TestGI->Init();

			MemSub = UEGA_MemorySubsystem::Get(TestGI.Get());
			PoolSub = UEGA_InferencePoolSubsystem::Get(TestGI.Get());
			if (!MemSub || !PoolSub) return false;

			IFileManager::Get().MakeDirectory(*(TempTestDir / TEXT("DB")), true);
			if (!MemSub->StartIsolatedSession(SessionDbPath)) return false;

			const FName UniqueWorldName(*FString::Printf(TEXT("EGA_SelfCheckWorld_%s"), *GuidToken));
			TestWorld = UWorld::CreateWorld(EWorldType::Game, false, UniqueWorldName, GetTransientPackage());
			if (!TestWorld) return false;

			TestWorld->SetGameInstance(TestGI.Get());
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.OwningGameInstance = TestGI.Get();
			WorldContext.SetCurrentWorld(TestWorld);
			bRegisteredWorldContext = true;
			TestWorld->InitializeActorsForPlay(FURL());
			TestWorld->BeginPlay();
			if (!TestWorld->HasBegunPlay() && TestWorld->GetWorldSettings()) TestWorld->GetWorldSettings()->NotifyBeginPlay();

			HarnessSub = TestWorld->GetSubsystem<UEGA_HarnessWorldSubsystem>();
			MCPBridgeSub = TestWorld->GetSubsystem<UEGA_MCPBridgeSubsystem>();
			if (!HarnessSub || !MCPBridgeSub) return false;

			HarnessSub->SetActiveTelemetryFilePath(TelemetryJsonlPath);
			HarnessSub->SetTelemetrySessionId(FString::Printf(TEXT("SelfCheck_%s"), *GuidToken));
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
			TrackedActors.Add(Spawned);
			return Spawned;
		}

		~FEGA_ScopedSyntheticWorldRig()
		{
			if (TestWorld)
			{
				if (TestWorld->HasBegunPlay()) TestWorld->EndPlay(EEndPlayReason::EndPlayInEditor);
				for (const TWeakObjectPtr<AActor>& WeakActor : TrackedActors)
				{
					if (AActor* LiveActor = WeakActor.Get(); IsValid(LiveActor)) TestWorld->DestroyActor(LiveActor);
				}
			}
			TrackedActors.Reset();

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

			UEGA_DeveloperSettings::ClearAllRuntimeOverrides();

			if (!TempTestDir.IsEmpty())
			{
				IFileManager::Get().DeleteDirectory(*TempTestDir, false, true);
			}
		}
	};
}

// ================================================================================================
// 1. EmbodiedGameAgent.SelfCheck.ProvingGroundsMapLoadAndCollision
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_SelfCheckProvingGroundsMapLoadAndCollisionTest,
	"EmbodiedGameAgent.SelfCheck.ProvingGroundsMapLoadAndCollision",
	EGA_SelfCheckTestUtils::TestFlags)

bool FEGA_SelfCheckProvingGroundsMapLoadAndCollisionTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	// Isolate from any developer-saved Colab URL in Config/DefaultGame.ini so PIE default fallback is deterministic.
	FEGA_FeatureConfig CleanDefaultCfg = FEGA_FeatureConfig::MakeRealisticPreset();
	CleanDefaultCfg.CloudEndpoint.ApiBaseUrl.Reset();
	CleanDefaultCfg.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(CleanDefaultCfg);

	EGA_SelfCheckTestUtils::FEGA_ScopedLoadedMapPlayRig MapRig;
	TestTrue(
		TEXT("Load /EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds into playable world"),
		MapRig.LoadAndStartMap(TEXT("/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds.L_EGA_ProvingGrounds")));
	if (!MapRig.PlayWorld) return false;

	AEGA_ProvingGroundsGameMode* GM = Cast<AEGA_ProvingGroundsGameMode>(MapRig.PlayWorld->GetAuthGameMode());
	TestNotNull(TEXT("Loaded ProvingGrounds AuthGameMode is AEGA_ProvingGroundsGameMode"), GM);
	if (!GM) return false;

	AEGA_ProvingGroundsBuilder* Builder = nullptr;
	for (TActorIterator<AEGA_ProvingGroundsBuilder> It(MapRig.PlayWorld); It; ++It)
	{
		if (IsValid(*It)) { Builder = *It; break; }
	}
	AEGA_SandboxArenaManager* Arena = AEGA_SandboxArenaManager::Get(MapRig.PlayWorld);
	TestNotNull(TEXT("Loaded map contains active AEGA_ProvingGroundsBuilder"), Builder);
	TestNotNull(TEXT("Loaded map contains active AEGA_SandboxArenaManager"), Arena);
	if (!Builder || !Arena) return false;

	TestTrue(TEXT("ProvingGroundsBuilder finished BuildProvingGrounds()"), Builder->bHasBuilt);
	TestTrue(TEXT("ArenaManager bound to ProvingGroundsBuilder"), Arena->GetBoundProvingGroundsBuilder() == Builder);
	TestEqual(TEXT("ProvingGrounds defaults immediately to ScenarioSimulator on PIE entry"),
		Arena->GetActiveBackendMode(),
		EEGA_ShowcaseBackendMode::ScenarioSimulator);
	TestTrue(TEXT("DeveloperSettings runtime config reflects DA_EGA_DefaultConfig 0.85 trade floor"),
		FMath::IsNearlyEqual(UEGA_DeveloperSettings::GetActiveConfig().MCPAndSovereignty.MinTradePriceFloorRatio, 0.85f, 1.0e-3f));

	// 1) FindPlayerStart & trace floor collision beneath it + spawn AEGA_ProvingGroundsCharacter cleanly
	AActor* FoundStart = GM->FindPlayerStart(nullptr);
	TestNotNull(TEXT("FindPlayerStart returns valid APlayerStart"), FoundStart);
	if (!FoundStart) return false;

	const FVector StartLoc = FoundStart->GetActorLocation();
	FCollisionQueryParams FloorTraceParams(SCENE_QUERY_STAT(EGA_SelfCheck_PlayerFloorTrace), false, FoundStart);
	FHitResult PlayerFloorHit;
	const bool bPlayerFloorHit = MapRig.PlayWorld->LineTraceSingleByChannel(
		PlayerFloorHit,
		StartLoc + FVector(0.0f, 0.0f, 40.0f),
		StartLoc - FVector(0.0f, 0.0f, 450.0f),
		ECC_Pawn,
		FloorTraceParams);
	TestTrue(TEXT("LineTraceSingleByChannel hits solid floor beneath PlayerStart"), bPlayerFloorHit);
	if (bPlayerFloorHit)
	{
		TestTrue(
			TEXT("PlayerStart Z clears floor TopZ for 92cm capsule half-height without penetration"),
			(StartLoc.Z - 92.0f) >= (PlayerFloorHit.ImpactPoint.Z - 1.0f));
	}

	FActorSpawnParameters PlayerSpawnParams;
	PlayerSpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding;
	AEGA_ProvingGroundsCharacter* SpawnedChar = MapRig.PlayWorld->SpawnActor<AEGA_ProvingGroundsCharacter>(
		AEGA_ProvingGroundsCharacter::StaticClass(),
		StartLoc,
		FoundStart->GetActorRotation(),
		PlayerSpawnParams);
	TestNotNull(TEXT("AEGA_ProvingGroundsCharacter spawns without blocking overlap at PlayerStart"), SpawnedChar);
	if (SpawnedChar)
	{
		TestEqual(TEXT("Player capsule half-height == 92cm"), SpawnedChar->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(), 92.0f, 0.5f);
	}

	// 2) Verify all 5 Exhibition Zone NPCs + 8 pedestals exist with non-empty CharacterCard / Lorebook / Skills
	const TArray<AEGA_TavernNPCCharacter*> PrimaryNPCs = {
		Builder->GetInnkeeperTomNPC(),
		Builder->GetWitnessMaraNPC(),
		Builder->GetGuardRoderickNPC(),
		Builder->GetBardFinnNPC(),
		Builder->GetMerchantGarrickNPC()
	};
	for (int32 Idx = 0; Idx < PrimaryNPCs.Num(); ++Idx)
	{
		AEGA_TavernNPCCharacter* ZoneNPC = PrimaryNPCs[Idx];
		TestNotNull(*FString::Printf(TEXT("Primary Exhibition Zone NPC #%d exists"), Idx), ZoneNPC);
		if (!ZoneNPC) continue;

		UEGA_AgentComponent* AgentComp = ZoneNPC->GetAgentComponent();
		TestNotNull(*FString::Printf(TEXT("Zone NPC #%d has AgentComponent"), Idx), AgentComp);
		if (AgentComp)
		{
			TestNotNull(*FString::Printf(TEXT("Zone NPC #%d has non-null CharacterCard"), Idx), AgentComp->CharacterCard.Get());
			TestNotNull(*FString::Printf(TEXT("Zone NPC #%d has non-null Lorebook"), Idx), AgentComp->Lorebook.Get());
		}
	}

	// Verify Stations carry non-empty Skills
	if (TestNotNull(TEXT("TavernBarStation valid"), Builder->GetTavernBarStation()))
	{
		TestTrue(TEXT("TavernBarStation mounts >= 1 SkillDataAsset"), Builder->GetTavernBarStation()->StationSkills.Num() >= 1);
	}
	if (TestNotNull(TEXT("GuardDeskStation valid"), Builder->GetGuardDeskStation()))
	{
		TestTrue(TEXT("GuardDeskStation mounts >= 1 SkillDataAsset"), Builder->GetGuardDeskStation()->StationSkills.Num() >= 1);
	}
	if (TestNotNull(TEXT("MerchantBoothStation valid"), Builder->GetMerchantBoothStation()))
	{
		TestTrue(TEXT("MerchantBoothStation mounts >= 1 SkillDataAsset"), Builder->GetMerchantBoothStation()->StationSkills.Num() >= 1);
	}

	TestEqual(TEXT("All 10 Interactive Pedestals spawned in loaded level"), Builder->GetAllPedestals().Num(), 10);

	// 3) Verify solid floor beneath every Zone/LOD3 NPC and zero floor overlap (capsule half-height 88cm)
	for (AEGA_TavernNPCCharacter* AnyNPC : Builder->GetAllSpawnedNPCs())
	{
		if (!IsValid(AnyNPC)) continue;
		const FVector NPCLoc = AnyNPC->GetActorLocation();
		FCollisionQueryParams NPCTraceParams(SCENE_QUERY_STAT(EGA_SelfCheck_NPCFloorTrace), false, AnyNPC);
		FHitResult NPCFloorHit;
		const bool bHitNPCFloor = MapRig.PlayWorld->LineTraceSingleByChannel(
			NPCFloorHit,
			NPCLoc + FVector(0.0f, 0.0f, 60.0f),
			NPCLoc - FVector(0.0f, 0.0f, 350.0f),
			ECC_Pawn,
			NPCTraceParams);
		TestTrue(*FString::Printf(TEXT("Solid floor exists beneath NPC %s"), *AnyNPC->GetName()), bHitNPCFloor);
		if (bHitNPCFloor)
		{
			TestTrue(
				*FString::Printf(TEXT("NPC %s spawn Z clears floor top without overlap"), *AnyNPC->GetName()),
				(NPCLoc.Z - 88.0f) >= (NPCFloorHit.ImpactPoint.Z - 0.5f));
		}
	}

	// 4) Verify Arena->EndPlay clears RuntimeConfigOverride and RuntimeAssetOverride cleanly (zero cross-PIE leak)
	Arena->ApplyEndpointConnectionParameters(TEXT("https://example.invalid/v1"), TEXT("selfcheck-model"), TEXT(""));
	TestTrue(TEXT("RuntimeConfigOverride active after ApplyEndpointConnectionParameters"),
		UEGA_DeveloperSettings::HasRuntimeConfigOverride());
	if (MapRig.PlayWorld && MapRig.PlayWorld->HasBegunPlay())
	{
		MapRig.PlayWorld->EndPlay(EEndPlayReason::EndPlayInEditor);
	}
	TestFalse(TEXT("Arena->EndPlay() cleared RuntimeConfigOverride with zero PIE leak"),
		UEGA_DeveloperSettings::HasRuntimeConfigOverride());
	TestFalse(TEXT("Arena->EndPlay() cleared RuntimeAssetOverride cleanly"),
		UEGA_DeveloperSettings::HasRuntimeAssetOverride());

	return true;
}

// ================================================================================================
// 2. EmbodiedGameAgent.SelfCheck.AgyCliStreamJsonAndFenceParser
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_SelfCheckAgyCliStreamJsonAndFenceParserTest,
	"EmbodiedGameAgent.SelfCheck.AgyCliStreamJsonAndFenceParser",
	EGA_SelfCheckTestUtils::TestFlags)

bool FEGA_SelfCheckAgyCliStreamJsonAndFenceParserTest::RunTest(const FString& Parameters)
{
	(void)Parameters;

	// 1) Incremental stream-json sequence matching real agy.exe --output-format stream-json protocol
	FEGA_AgyCliStreamParseState StreamState;
	FString CombinedEmitted;

	const TArray<FString> NdjsonLines = {
		TEXT("{\"event\":\"init\",\"session_id\":\"agy-selfcheck-001\"}"),
		TEXT("{\"event\":\"step_update\",\"step_update\":{\"step_type\":\"thinking\",\"thinking_delta\":\"酒窖门锁了，\"}}"),
		TEXT("{\"event\":\"step_update\",\"step_update\":{\"step_type\":\"thinking\",\"thinking_delta\":\"不能编造取酒成功。\"}}"),
		// Cumulative replay containing already-emitted prefix must NOT duplicate!
		TEXT("{\"event\":\"step_update\",\"step_update\":{\"step_type\":\"thinking\",\"thinking\":\"酒窖门锁了，不能编造取酒成功。\"}}"),
		TEXT("{\"event\":\"step_update\",\"step_update\":{\"step_type\":\"agent_response\",\"text_delta\":\"下面是我的回复：\\n```json\\n{\\n\"}}"),
		TEXT("{\"event\":\"step_update\",\"step_update\":{\"step_type\":\"agent_response\",\"text_delta\":\"  \\\"subtext\\\": \\\"酒窖锁着别丢面子\\\",\\n\"}}"),
		TEXT("{\"event\":\"step_update\",\"step_update\":{\"step_type\":\"agent_response\",\"text_delta\":\"  \\\"face_emotion\\\": \\\"Sadness\\\",\\n  \\\"leak_emotion\\\": \\\"GuiltTwitch\\\",\\n  \\\"gesture\\\": \\\"Shrug\\\",\\n\"}}"),
		TEXT("{\"event\":\"step_update\",\"step_update\":{\"step_type\":\"agent_response\",\"text_delta\":\"  \\\"mcp_tool_call\\\": {\\\"tool_name\\\": \\\"Fetch_Ale\\\", \\\"target_id\\\": \\\"Item_AgedOakAle\\\", \\\"quantity\\\": 1, \\\"unit_price_ratio\\\": 1.0},\\n\"}}"),
		TEXT("{\"event\":\"step_update\",\"step_update\":{\"step_type\":\"agent_response\",\"text_delta\":\"  \\\"speech\\\": \\\"抱歉客官，后院地窖大门还锁着呢，我这就去看看。\\\"\\n}\\n```\\n（输出完毕）\"}}"),
		TEXT("{\"event\":\"result\",\"result\":{\"status\":\"SUCCESS\"}}")
	};

	for (const FString& Line : NdjsonLines)
	{
		FString ChunkOut;
		TestTrue(*FString::Printf(TEXT("ConsumeStreamJsonLine recognizes NDJSON: %s"), *Line.Left(48)),
			UEGA_AgyCliBackendModule::ConsumeStreamJsonLine(Line, StreamState, ChunkOut));
		CombinedEmitted += ChunkOut;
	}

	FString DanglingClose;
	UEGA_AgyCliBackendModule::FlushStreamJsonThinkingCloseTag(StreamState, DanglingClose);
	CombinedEmitted += DanglingClose;

	TestFalse(TEXT("No error event flagged on SUCCESS stream"), StreamState.bSawResultErrorEvent);
	TestTrue(TEXT("Combined output contains isolated <think>...</think> block"),
		CombinedEmitted.Contains(TEXT("<think>酒窖门锁了，不能编造取酒成功。</think>")));

	// Verify cumulative replay did not duplicate thinking sentence
	const int32 FirstThinkPos = CombinedEmitted.Find(TEXT("酒窖门锁了"));
	const int32 SecondThinkPos = CombinedEmitted.Find(TEXT("酒窖门锁了"), ESearchCase::CaseSensitive, ESearchDir::FromStart, FirstThinkPos + 1);
	TestEqual(TEXT("Thinking delta not duplicated by cumulative replay"), SecondThinkPos, INDEX_NONE);

	// 2) Verify StripMarkdownJsonCodeFences preserves <think> while stripping ```json ... ``` fences & prose
	const FString FenceStripped = UEGA_AgyCliBackendModule::StripMarkdownJsonCodeFences(CombinedEmitted);
	TestTrue(TEXT("StripMarkdownJsonCodeFences preserves <think> block"), FenceStripped.Contains(TEXT("<think>酒窖门锁了，不能编造取酒成功。</think>")));
	TestFalse(TEXT("StripMarkdownJsonCodeFences removes ``` fence markers"), FenceStripped.Contains(TEXT("```")));

	// 3) Verify FEGA_SchemaCompiler::ExtractCleanJsonObjectText + DeserializeJsonToStruct
	FString ExtractedThink;
	const FString CleanJson = FEGA_SchemaCompiler::ExtractCleanJsonObjectText(CombinedEmitted, &ExtractedThink, false);
	TestEqual(TEXT("ExtractedThink equals clean inner reasoning trace"), ExtractedThink, TEXT("酒窖门锁了，不能编造取酒成功。"));
	TestTrue(TEXT("CleanJson starts with '{' and ends with '}'"), CleanJson.StartsWith(TEXT("{")) && CleanJson.EndsWith(TEXT("}")));

	FEGA_ActorStreamOutput ParsedOutput;
	FString ParseErr;
	TestTrue(*FString::Printf(TEXT("DeserializeJsonToStruct succeeds on extracted fenced payload (%s)"), *ParseErr),
		FEGA_SchemaCompiler::DeserializeJsonToStruct(CombinedEmitted, ParsedOutput, &ParseErr));
	TestEqual(TEXT("Parsed Subtext matches"), ParsedOutput.Subtext, TEXT("酒窖锁着别丢面子"));
	TestEqual(TEXT("Parsed FaceEmotion matches"), ParsedOutput.FaceEmotion, EEGA_FaceEmotion::Sadness);
	TestEqual(TEXT("Parsed LeakEmotion matches"), ParsedOutput.LeakEmotion, EEGA_MicroLeakEmotion::GuiltTwitch);
	TestEqual(TEXT("Parsed Gesture matches"), ParsedOutput.Gesture, EEGA_GestureIntent::Shrug);
	TestEqual(TEXT("Parsed McpToolCall.ToolName matches"), ParsedOutput.McpToolCall.ToolName, TEXT("Fetch_Ale"));
	TestTrue(TEXT("Parsed Speech matches"), ParsedOutput.Speech.Contains(TEXT("地窖大门还锁着")));

	// 4) Verify stream-json error event captures finished_reason diagnostic cleanly
	FEGA_AgyCliStreamParseState ErrorState;
	FString ErrorOut;
	TestTrue(TEXT("ERROR result event recognized"),
		UEGA_AgyCliBackendModule::ConsumeStreamJsonLine(
			TEXT("{\"event\":\"result\",\"result\":{\"status\":\"ERROR\",\"finished_reason\":\"print_timeout\"}}"),
			ErrorState,
			ErrorOut));
	TestTrue(TEXT("bSawResultErrorEvent set on ERROR result"), ErrorState.bSawResultErrorEvent);
	TestTrue(TEXT("DiagnosticErrorText records print_timeout"), ErrorState.DiagnosticErrorText.Contains(TEXT("print_timeout")));
	TestTrue(TEXT("DiagnosticErrorText includes actionable host MCP hint"), ErrorState.DiagnosticErrorText.Contains(TEXT("MCP")));

	return true;
}

// ================================================================================================
// 3. EmbodiedGameAgent.SelfCheck.DialogueOverlayAndControllerEndToEnd
// ================================================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEGA_SelfCheckDialogueOverlayAndControllerEndToEndTest,
	"EmbodiedGameAgent.SelfCheck.DialogueOverlayAndControllerEndToEnd",
	EGA_SelfCheckTestUtils::TestFlags)

bool FEGA_SelfCheckDialogueOverlayAndControllerEndToEndTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	FEGA_FeatureConfig Config = FEGA_FeatureConfig::MakeRealisticPreset();
	Config.HarnessAndLorebook.bEnableTelemetryJsonlLogger = false;
	FEGA_ScopedSettingsOverrideGuard SettingsGuard(Config);

	EGA_SelfCheckTestUtils::FEGA_ScopedSyntheticWorldRig Rig;
	TestTrue(TEXT("Synthetic ProvingGrounds rig initialized"), Rig.Initialize());
	if (!Rig.TestWorld || !Rig.MemSub || !Rig.HarnessSub || !Rig.PoolSub) return false;

	AEGA_ProvingGroundsBuilder* Builder = Rig.SpawnTrackedActor<AEGA_ProvingGroundsBuilder>();
	AEGA_SandboxArenaManager* Arena = Rig.SpawnTrackedActor<AEGA_SandboxArenaManager>();
	AEGA_ProvingGroundsCharacter* PlayerChar = Rig.SpawnTrackedActor<AEGA_ProvingGroundsCharacter>(FVector(-480.0f, 0.0f, 112.0f));
	AEGA_ProvingGroundsPlayerController* PC = Rig.SpawnTrackedActor<AEGA_ProvingGroundsPlayerController>();
	TestNotNull(TEXT("Spawned Builder"), Builder);
	TestNotNull(TEXT("Spawned Arena"), Arena);
	TestNotNull(TEXT("Spawned PlayerChar"), PlayerChar);
	TestNotNull(TEXT("Spawned PlayerController"), PC);
	if (!Builder || !Arena || !PlayerChar || !PC) return false;

	Builder->BuildProvingGrounds();
	Arena->BindToProvingGroundsBuilder(Builder);
	PC->Possess(PlayerChar);

	AEGA_TavernNPCCharacter* Tom = Builder->GetInnkeeperTomNPC();
	TestNotNull(TEXT("InnkeeperTom spawned by Builder"), Tom);
	if (!Tom) return false;
	PlayerChar->SetActorLocation(Tom->GetActorLocation() + FVector(-220.0f, 0.0f, 0.0f));

	// 1) Verify SpawnOrBindTavernRig preserves pre-existing saved CharacterCard instead of clobbering it
	const UEGA_CharacterCardDataAsset* SavedTomCard = Tom->GetAgentComponent() ? Tom->GetAgentComponent()->CharacterCard.Get() : nullptr;
	TestNotNull(TEXT("Tom starts with saved CharacterCard DA_EGA_Card_InnkeeperTom"), SavedTomCard);
	Arena->InnkeeperNPC = Tom;
	Arena->SpawnOrBindTavernRig();
	const UEGA_CharacterCardDataAsset* CurrentTomCard = Tom->GetAgentComponent() ? Tom->GetAgentComponent()->CharacterCard.Get() : nullptr;
	TestEqual(
		TEXT("SpawnOrBindTavernRig preserved Tom's saved CharacterCard without overwriting"),
		CurrentTomCard,
		SavedTomCard);

	// 2) Verify async mock turn lifecycle: pre-TTFT streaming wait -> early fields -> error state -> clear on next turn
	FGuid CapturedAsyncReqId;
	Rig.PoolSub->SetMockInferenceDispatch(FOnMockInferenceDispatch::CreateLambda(
		[&CapturedAsyncReqId](const FEGA_InferencePoolRequest& PoolReq, const FEGA_LLMChatRequest& /*ChatReq*/)
		{
			CapturedAsyncReqId = PoolReq.RequestId;
			return true;
		}));
	TestTrue(TEXT("Switch to CloudOrLocalHttpEndpoint for async lifecycle test"),
		Arena->SwitchActiveLLMBackendMode(EEGA_ShowcaseBackendMode::CloudOrLocalHttpEndpoint, TEXT("http://127.0.0.1:8000/v1"), TEXT("test-model")));

	PC->SelectTargetDialogueNPC(Tom, false);
	const bool bAsyncDispatched = PC->SendUtteranceToSelectedNPC(TEXT("老汤姆，你这酒窖门什么时候才开？"), Tom);
	TestTrue(TEXT("SendUtteranceToSelectedNPC dispatches async request cleanly"), bAsyncDispatched);
	TestTrue(TEXT("Captured valid async RequestId"), CapturedAsyncReqId.IsValid());

	FEGA_NPCLiveBrainXRaySnapshot PreFirstChunkSnap;
	TestTrue(TEXT("Live X-Ray snapshot created immediately on async dispatch"),
		Arena->GetLiveBrainXRaySnapshot(TEXT("NPC_InnkeeperTom"), PreFirstChunkSnap));
	TestTrue(TEXT("Snapshot marks bIsStreaming == true during pre-TTFT wait"), PreFirstChunkSnap.bIsStreaming);
	TestEqual(TEXT("Snapshot tracks dispatched RequestId before first token"), PreFirstChunkSnap.LastRequestId, CapturedAsyncReqId);

	const FString PartialPayload = TEXT(
		"<think>先把门锁的实情藏一藏</think>"
		"{\"subtext\":\"眼神闪躲\",\"face_emotion\":\"Suspicion\",\"leak_emotion\":\"Panic\",\"gesture\":\"Shrug\","
		"\"mcp_tool_call\":{\"tool_name\":\"none\",\"target_id\":\"\",\"quantity\":0,\"unit_price_ratio\":1.0},"
		"\"speech\":\"先别慌，");
	const FTCHARToUTF8 PartialUtf8(*PartialPayload);
	TestTrue(TEXT("Feed partial UTF-8 stream chunk into InferencePool"),
		Rig.PoolSub->PushDecodedModelUtf8Chunk(
			CapturedAsyncReqId,
			TConstArrayView<uint8>(reinterpret_cast<const uint8*>(PartialUtf8.Get()), PartialUtf8.Length())));
	Rig.PoolSub->FlushPendingGameThreadCallbacks();

	FEGA_NPCLiveBrainXRaySnapshot MidStreamSnap;
	Arena->GetLiveBrainXRaySnapshot(TEXT("NPC_InnkeeperTom"), MidStreamSnap);
	TestTrue(TEXT("Mid-stream snapshot retains bIsStreaming == true"), MidStreamSnap.bIsStreaming);
	TestEqual(TEXT("Early FaceEmotion streamed live into X-Ray"), MidStreamSnap.FaceEmotion, EEGA_FaceEmotion::Suspicion);
	TestEqual(TEXT("Early LeakEmotion streamed live into X-Ray"), MidStreamSnap.LeakEmotion, EEGA_MicroLeakEmotion::Panic);
	TestEqual(TEXT("Early Subtext streamed live into X-Ray"), MidStreamSnap.Subtext, TEXT("眼神闪躲"));
	TestTrue(TEXT("Partial Speech sentence streamed live into X-Ray"), MidStreamSnap.StreamingSpeechText.Contains(TEXT("先别慌")));

	// Simulate async timeout/error
	Rig.PoolSub->FinishManualInferenceRequest(CapturedAsyncReqId, false, TEXT("Simulated HTTP 503 Timeout"));
	Rig.PoolSub->FlushPendingGameThreadCallbacks();

	FEGA_NPCLiveBrainXRaySnapshot ErrorSnap;
	Arena->GetLiveBrainXRaySnapshot(TEXT("NPC_InnkeeperTom"), ErrorSnap);
	TestFalse(TEXT("bIsStreaming clears to false on failed async turn"), ErrorSnap.bIsStreaming);
	TestTrue(TEXT("LastErrorMessage captures failure reason for HUD"), ErrorSnap.LastErrorMessage.Contains(TEXT("503")));

	// 3) Switch to ScenarioSimulator and run full dialogue -> Fetch_Ale + @Depth 0 + EndActiveNPCDialogueSession
	Rig.PoolSub->ClearMockInferenceDispatch();
	TestTrue(TEXT("Switch back to ScenarioSimulator"),
		Arena->SwitchActiveLLMBackendMode(EEGA_ShowcaseBackendMode::ScenarioSimulator));

	TestTrue(TEXT("Send Fetch_Ale dialogue utterance via PlayerController"),
		PC->SendUtteranceToSelectedNPC(TEXT("老板，请去后院酒窖给我取一桶招牌陈年麦酒！"), Tom));

	FEGA_NPCLiveBrainXRaySnapshot CompletedSnap;
	TestTrue(TEXT("Completed X-Ray snapshot present after ScenarioSimulator turn"),
		Arena->GetLiveBrainXRaySnapshot(TEXT("NPC_InnkeeperTom"), CompletedSnap));
	TestFalse(TEXT("bIsStreaming cleared on completion"), CompletedSnap.bIsStreaming);
	TestTrue(TEXT("Previous LastErrorMessage cleared on successful turn"), CompletedSnap.LastErrorMessage.IsEmpty());
	TestFalse(TEXT("Completed speech populated"), CompletedSnap.StreamingSpeechText.IsEmpty());
	TestFalse(TEXT("Completed quarantined <think> trace populated"), CompletedSnap.ThinkTraceText.IsEmpty());

	if (Tom && Tom->HasActiveStateTree())
	{
		UNavigationSystemV1* NavSys = UNavigationSystemV1::GetCurrent(Rig.TestWorld);
		const bool bHasNavData = NavSys && NavSys->GetDefaultNavDataInstance() != nullptr;
		if (bHasNavData)
		{
			for (int32 StepIdx = 0; StepIdx < 60 && Rig.HarnessSub->GetPendingActionFailureCount(TEXT("NPC_InnkeeperTom")) == 0; ++StepIdx)
			{
				Rig.TestWorld->Tick(LEVELTICK_All, 0.05f);
				FTSTicker::GetCoreTicker().Tick(0.05f);
			}
		}
		else if (Rig.HarnessSub->GetPendingActionFailureCount(TEXT("NPC_InnkeeperTom")) == 0)
		{
			Arena->TriggerLockedCellarFetchAttempt(TEXT("Fetch_Ale"));
		}
	}

	TestTrue(TEXT("@Depth 0 pending action failure recorded when CellarDoor is locked"),
		Rig.HarnessSub->GetPendingActionFailureCount(TEXT("NPC_InnkeeperTom")) >= 1);

	// Optional Slate overlay key routing + UI refresh check when Slate is initialized (skipped safely in headless nullrhi if uninitialized)
	if (FSlateApplication::IsInitialized())
	{
		TSharedRef<SEGA_BrainInspectorOverlay> Overlay = SNew(SEGA_BrainInspectorOverlay).OwningController(PC);
		PC->SetUICursorMode(true, false);
		TestTrue(TEXT("Cursor mode enabled before Tab test"), PC->bShowMouseCursor);

		const FKeyEvent TabEvent(EKeys::Tab, FModifierKeysState(), 0, false, 0, 0);
		const FReply TabReply = Overlay->OnPreviewKeyDown(FGeometry(), TabEvent);
		TestTrue(TEXT("Overlay OnPreviewKeyDown intercepts Tab without focus trap"), TabReply.IsEventHandled());
		TestFalse(TEXT("Tab toggled bShowMouseCursor back to false"), PC->bShowMouseCursor);

		PC->SetUICursorMode(true, false);
		const FKeyEvent EscEvent(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0);
		const FReply EscReply = Overlay->OnPreviewKeyDown(FGeometry(), EscEvent);
		TestTrue(TEXT("Overlay OnPreviewKeyDown intercepts Escape cleanly"), EscReply.IsEventHandled());
	}
	else
	{
		PC->EndActiveNPCDialogueSession();
	}

	TestFalse(TEXT("EndActiveNPCDialogueSession returns cursor to free-look mode"), PC->bShowMouseCursor);
	TestNotNull(TEXT("PlayerDialogueComponent valid"), PC->GetPlayerDialogueComponent());
	if (PC->GetPlayerDialogueComponent())
	{
		TestTrue(
			TEXT("PrivateSessionState.ActiveNPCId cleared after EndActiveNPCDialogueSession"),
			PC->GetPlayerDialogueComponent()->GetPrivateSessionState().ActiveNPCId.IsNone());
	}

	TArray<FEGA_EpisodicMemorySlot> TomSlots;
	Rig.MemSub->GetEpisodicMemories(TEXT("NPC_InnkeeperTom"), TomSlots);
	FEGA_NPCSubjectRelationRow TomPlayerRel;
	Rig.MemSub->GetSubjectRelation(TEXT("NPC_InnkeeperTom"), TEXT("Player"), TomPlayerRel);
	TestTrue(
		TEXT("Departure P0-3b consolidation persisted SQLite relation impression or episodic memory"),
		!TomSlots.IsEmpty() || !TomPlayerRel.ImpressionSummary80.IsEmpty());

	// 4) Verify LOD1TickInterval (0.15s) & LOD2TickInterval (0.75s) runtime throttling on HarnessWorldSubsystem
	const FName LOD1NpcId(TEXT("SelfCheck_LOD1_NPC"));
	const FName LOD2NpcId(TEXT("SelfCheck_LOD2_NPC"));
	Rig.HarnessSub->RegisterNPCSpatialState(LOD1NpcId, FVector(900.0f, 0.0f, 0.0f), false);
	Rig.HarnessSub->RegisterNPCSpatialState(LOD2NpcId, FVector(2500.0f, 0.0f, 0.0f), false);

	TMap<FName, EEGA_CognitiveLOD> RecomputedLODs;
	Rig.HarnessSub->RecomputeAllNPCCognitiveLODs({ FVector::ZeroVector }, RecomputedLODs);
	TestEqual(TEXT("900cm NPC assigned LOD1_DirectorBystander"),
		RecomputedLODs.FindRef(LOD1NpcId),
		EEGA_CognitiveLOD::LOD1_DirectorBystander);
	TestEqual(TEXT("2500cm NPC assigned LOD2_SymbolicBackground"),
		RecomputedLODs.FindRef(LOD2NpcId),
		EEGA_CognitiveLOD::LOD2_SymbolicBackground);

	Rig.HarnessSub->ResetNPCLODTickTimers();
	TestTrue(TEXT("Initial LOD1 evaluation permitted at t=100.0"), Rig.HarnessSub->ShouldEvaluateNPCLogicAtLOD(LOD1NpcId, 100.0));
	TestTrue(TEXT("Initial LOD2 evaluation permitted at t=100.0"), Rig.HarnessSub->ShouldEvaluateNPCLogicAtLOD(LOD2NpcId, 100.0));
	TestFalse(TEXT("LOD1 throttled at dt=0.05s (< 0.15s)"), Rig.HarnessSub->ShouldEvaluateNPCLogicAtLOD(LOD1NpcId, 100.05));
	TestFalse(TEXT("LOD2 throttled at dt=0.05s (< 0.75s)"), Rig.HarnessSub->ShouldEvaluateNPCLogicAtLOD(LOD2NpcId, 100.05));
	TestTrue(TEXT("LOD1 evaluates again at dt=0.16s (>= 0.15s)"), Rig.HarnessSub->ShouldEvaluateNPCLogicAtLOD(LOD1NpcId, 100.16));
	TestFalse(TEXT("LOD2 remains throttled at dt=0.16s (< 0.75s)"), Rig.HarnessSub->ShouldEvaluateNPCLogicAtLOD(LOD2NpcId, 100.16));
	TestTrue(TEXT("LOD2 evaluates again at dt=0.76s (>= 0.75s)"), Rig.HarnessSub->ShouldEvaluateNPCLogicAtLOD(LOD2NpcId, 100.76));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
