// Copyright Cooker Team. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Actors/MNA_LevelArenaBuilder.h"
#include "Actors/MNA_LevelTestActors.h"
#include "Actors/MNA_WorldPingActor.h"
#include "Framework/MNA_LevelCharacter.h"
#include "Framework/MNA_LevelGameMode.h"
#include "Framework/MNA_LevelGameState.h"
#include "Framework/MNA_LevelPlayerController.h"
#include "Framework/MNA_LevelPlayerState.h"
#include "SaveGame/MNA_SaveGame.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_NetDiagnosticsLibrary.h"
#include "Subsystems/MNA_NetDiagnosticsWorldSubsystem.h"
#include "Types/MNA_Tags.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "UI/MNA_ChatMessageEntryWidget.h"
#include "UI/MNA_ChatWidget.h"
#include "UI/MNA_MandatoryVoteWidget.h"
#include "UI/MNA_LevelControlCenterWidget.h"
#include "UI/MNA_LevelRuntimeWidgets.h"
#include "UI/MNA_NetHealthWidget.h"
#include "Engine/DemoNetDriver.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/NetDriver.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Guid.h"
#include "UObject/UnrealType.h"

#if WITH_EDITOR
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"
#endif

#include <limits>

namespace
{
	constexpr int32 ExpectedTotalStationSignboards = AMNA_LevelArenaBuilder::ExpectedTotalStationCount;
	constexpr int32 ExpectedTotalStationConsoles = AMNA_LevelArenaBuilder::ExpectedArenaConsoleCount;

	/**
	 * Self-contained RAII guard for runtime FMNA_FeatureConfig overrides.
	 * Never mutates UMNA_DeveloperSettings CDO; unconditionally restores defaults on scope exit.
	 */
	struct FMNA_ScopedLevelConfigOverride
	{
		FMNA_ScopedLevelConfigOverride() = default;

		explicit FMNA_ScopedLevelConfigOverride(const FMNA_FeatureConfig& InConfig)
		{
			UMNA_DeveloperSettings::SetRuntimeFeatureConfigOverride(InConfig);
		}

		FMNA_ScopedLevelConfigOverride(const FMNA_ScopedLevelConfigOverride&) = delete;
		FMNA_ScopedLevelConfigOverride& operator=(const FMNA_ScopedLevelConfigOverride&) = delete;

		void Apply(const FMNA_FeatureConfig& InConfig) const
		{
			UMNA_DeveloperSettings::SetRuntimeFeatureConfigOverride(InConfig);
		}

		void Clear() const
		{
			UMNA_DeveloperSettings::ClearRuntimeConfigOverride();
		}

		~FMNA_ScopedLevelConfigOverride()
		{
			UMNA_DeveloperSettings::ClearRuntimeConfigOverride();
		}
	};

	/**
	 * Self-contained RAII isolated GUID save slot for UMNA_ClientProfileSaveGame.
	 * Ensures tests never overwrite the developer machine's real ClientProfile save slot,
	 * and removes both primary and _bak temporary files on scope exit.
	 */
	struct FMNA_ScopedLevelProfileSlot
	{
		FString SlotName;

		explicit FMNA_ScopedLevelProfileSlot(const TCHAR* Prefix = TEXT("MNA_LevelTestProfile"))
		{
			SlotName = FString::Printf(TEXT("%s_%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
			UMNA_ClientProfileSaveGame::SetTestProfileSlotOverride(SlotName);
		}

		FMNA_ScopedLevelProfileSlot(const FMNA_ScopedLevelProfileSlot&) = delete;
		FMNA_ScopedLevelProfileSlot& operator=(const FMNA_ScopedLevelProfileSlot&) = delete;

		const FString& GetSlotName() const { return SlotName; }

		~FMNA_ScopedLevelProfileSlot()
		{
			if (!SlotName.IsEmpty())
			{
				UGameplayStatics::DeleteGameInSlot(SlotName, 0);
				UGameplayStatics::DeleteGameInSlot(SlotName + TEXT("_bak"), 0);
			}
			UMNA_ClientProfileSaveGame::ClearTestProfileSlotOverride();
		}
	};

	/**
	 * Self-contained RAII transient ULocalPlayer binding for local PlayerController UI/authority tests.
	 */
	struct FMNA_ScopedLevelLocalPlayer
	{
		TWeakObjectPtr<APlayerController> PC;
		ULocalPlayer* LocalPlayer = nullptr;

		explicit FMNA_ScopedLevelLocalPlayer(APlayerController* InPC)
			: PC(InPC)
		{
			if (!GEngine || !InPC) return;
			LocalPlayer = NewObject<ULocalPlayer>(GEngine);
			if (!LocalPlayer) return;
			LocalPlayer->AddToRoot();
			InPC->SetAsLocalPlayerController();
			LocalPlayer->PlayerController = InPC;
			InPC->Player = LocalPlayer;
		}

		FMNA_ScopedLevelLocalPlayer(const FMNA_ScopedLevelLocalPlayer&) = delete;
		FMNA_ScopedLevelLocalPlayer& operator=(const FMNA_ScopedLevelLocalPlayer&) = delete;

		bool IsValid() const { return LocalPlayer != nullptr; }

		~FMNA_ScopedLevelLocalPlayer()
		{
			if (!LocalPlayer) return;
			LocalPlayer->PlayerController = nullptr;
			if (APlayerController* Controller = PC.Get()) Controller->Player = nullptr;
			LocalPlayer->RemoveFromRoot();
			LocalPlayer->MarkAsGarbage();
			LocalPlayer = nullptr;
		}
	};

	struct FMNA_SpawnedLevelPlayer
	{
		AMNA_LevelPlayerController* PC = nullptr;
		AMNA_LevelPlayerState* PS = nullptr;
		AMNA_LevelCharacter* Pawn = nullptr;
		UMNA_PlayerIdentityComponent* IdentityComp = nullptr;
		UMNA_LobbyPlayerComponent* LobbyComp = nullptr;
		UMNA_ChatControllerComponent* ChatCtrl = nullptr;

		bool IsValid(bool bExpectPawn = false) const
		{
			if (!PC || !PS || !IdentityComp || !LobbyComp || !ChatCtrl) return false;
			if (bExpectPawn && !Pawn) return false;
			return true;
		}
	};

	/**
	 * Self-contained RAII transient UWorld + UGameInstance + FWorldContext fixture for MultiNetArchLevel tests.
	 * Validates GEngine, initializes GameInstance, binds WorldContext.OwningGameInstance,
	 * runs InitializeActorsForPlay + BeginPlay, and unconditionally resets weak-net presets,
	 * detaches any mock NetDriver, destroys the world, and shuts down GameInstance on scope exit.
	 */
	struct FMNA_ScopedLevelTestWorld
	{
		struct FOptions
		{
			FName WorldName = FName(TEXT("MNA_ShowcaseTestWorld"));
			bool bSpawnGameState = true;
			bool bAttachMockNetDriver = false;
			bool bSetDefaultShowcaseGameMode = false;
		};

		UGameInstance* GameInstance = nullptr;
		UWorld* World = nullptr;
		AMNA_LevelGameState* GameState = nullptr;
		UNetDriver* MockNetDriver = nullptr;

		explicit FMNA_ScopedLevelTestWorld(const FOptions& Options = FOptions())
		{
			if (!GEngine) return;

			GameInstance = NewObject<UGameInstance>(GEngine);
			if (!GameInstance) return;
			GameInstance->AddToRoot();
			GameInstance->Init();

			World = UWorld::CreateWorld(EWorldType::Game, false, Options.WorldName);
			if (!World) return;

			World->SetGameInstance(GameInstance);
			FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
			WorldContext.OwningGameInstance = GameInstance;
			WorldContext.SetCurrentWorld(World);

			if (Options.bSetDefaultShowcaseGameMode)
			{
				if (AWorldSettings* WS = World->GetWorldSettings()) WS->DefaultGameMode = AMNA_LevelGameMode::StaticClass();
			}

			FURL URL;
			World->InitializeActorsForPlay(URL);
			World->BeginPlay();

			if (Options.bAttachMockNetDriver) AttachMockNetDriver();

			if (!Options.bSpawnGameState) return;

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			GameState = World->SpawnActor<AMNA_LevelGameState>(
				AMNA_LevelGameState::StaticClass(),
				FVector::ZeroVector,
				FRotator::ZeroRotator,
				SpawnParams);
			if (GameState) World->SetGameState(GameState);
		}

		FMNA_ScopedLevelTestWorld(const FMNA_ScopedLevelTestWorld&) = delete;
		FMNA_ScopedLevelTestWorld& operator=(const FMNA_ScopedLevelTestWorld&) = delete;

		bool IsValid() const { return GameInstance != nullptr && World != nullptr; }

		UNetDriver* AttachMockNetDriver()
		{
			if (!World) return nullptr;
			if (MockNetDriver) return MockNetDriver;

			UDemoNetDriver* Driver = NewObject<UDemoNetDriver>(World);
			if (!Driver) return nullptr;
			// UDemoNetDriver::InitDefaults() sets bNeverApplyNetworkEmulationSettings = true;
			// clear it so this mock driver accepts UNetDriver::SetPacketSimulationSettings() in weak-net tests.
			Driver->bNeverApplyNetworkEmulationSettings = false;
			World->SetNetDriver(Driver);
			MockNetDriver = Driver;
			return MockNetDriver;
		}

		void DetachMockNetDriver()
		{
			if (World && MockNetDriver && World->GetNetDriver() == MockNetDriver) World->SetNetDriver(nullptr);
			MockNetDriver = nullptr;
		}

		void AdvanceTime(float TotalSeconds) const
		{
			if (!World || TotalSeconds <= 0.0f) return;
			float Remaining = TotalSeconds;
			while (Remaining > KINDA_SMALL_NUMBER)
			{
				const float Step = FMath::Min(Remaining, 0.2f);
				World->Tick(LEVELTICK_All, Step);
				Remaining -= Step;
			}
		}

		FMNA_SpawnedLevelPlayer SpawnLevelPlayer(
			const FString& StableId,
			const FString& Nickname,
			bool bSpawnPawn = false,
			const FVector& SpawnLoc = FVector::ZeroVector,
			const FRotator& SpawnRot = FRotator::ZeroRotator) const
		{
			FMNA_SpawnedLevelPlayer Out;
			if (!World) return Out;

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

			Out.PC = World->SpawnActor<AMNA_LevelPlayerController>(
				AMNA_LevelPlayerController::StaticClass(), SpawnLoc, SpawnRot, SpawnParams);
			Out.PS = World->SpawnActor<AMNA_LevelPlayerState>(
				AMNA_LevelPlayerState::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
			if (!Out.PC || !Out.PS) return Out;

			Out.PC->PlayerState = Out.PS;
			Out.PS->SetOwner(Out.PC);
			Out.IdentityComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(Out.PS);
			Out.LobbyComp = UMNA_LobbyPlayerComponent::FindLobbyPlayerComponent(Out.PS);
			Out.ChatCtrl = UMNA_ChatControllerComponent::FindChatControllerComponent(Out.PC);

			if (Out.IdentityComp)
			{
				Out.IdentityComp->SetStablePlayerId_Authority(StableId);
				Out.IdentityComp->ApplyClientIdentity_Authority(StableId, Nickname);
			}
			else
			{
				Out.PS->SetPlayerName(Nickname);
			}

			if (bSpawnPawn)
			{
				Out.Pawn = World->SpawnActor<AMNA_LevelCharacter>(
					AMNA_LevelCharacter::StaticClass(), SpawnLoc, SpawnRot, SpawnParams);
				if (Out.Pawn) Out.PC->Possess(Out.Pawn);
			}

			if (GameState) GameState->AddPlayerState(Out.PS);
			return Out;
		}

		~FMNA_ScopedLevelTestWorld()
		{
			if (World)
			{
				UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(World, EMNA_NetSimPreset::Off);
				if (UMNA_NetDiagnosticsWorldSubsystem* DiagSub = UMNA_NetDiagnosticsWorldSubsystem::Get(World))
				{
					DiagSub->ResetNetSimulation();
				}
				DetachMockNetDriver();
				World->DestroyWorld(false);
				if (GEngine) GEngine->DestroyWorldContext(World);
				World = nullptr;
			}
			GameState = nullptr;
			if (GameInstance)
			{
				GameInstance->Shutdown();
				GameInstance->RemoveFromRoot();
				GameInstance = nullptr;
			}
		}
	};

	UStaticMeshComponent* FindStaticMeshComponentByName(const AActor* Actor, FName CompName)
	{
		if (!Actor) return nullptr;
		TArray<UStaticMeshComponent*> MeshComps;
		Actor->GetComponents<UStaticMeshComponent>(MeshComps);
		for (UStaticMeshComponent* Comp : MeshComps)
		{
			if (Comp && Comp->GetFName() == CompName) return Comp;
		}
		return nullptr;
	}
}

// ============================================================================
// 1. 10-Station Bidirectional Multi-Window Hall & Zero Fake Bots Verification
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ShowcaseLinearHallAndZeroBotsTest,
	"MultiNetArch.ShowcaseLevel.LinearHallAndZeroBots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ShowcaseLinearHallAndZeroBotsTest::RunTest(const FString& Parameters)
{
	FMNA_ScopedLevelConfigOverride ConfigGuard(FMNA_FeatureConfig::MakeDefaultPreset());
	FMNA_ScopedLevelProfileSlot ProfileSlotGuard(TEXT("MNA_LvlHallProfile"));
	FMNA_ScopedLevelTestWorld ScopedWorld;
	if (!TestTrue(TEXT("Scoped test world created"), ScopedWorld.IsValid())) return false;
	if (!TestNotNull(TEXT("AMNA_LevelGameState spawned"), ScopedWorld.GameState)) return false;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AMNA_LevelArenaBuilder* Builder = ScopedWorld.World->SpawnActor<AMNA_LevelArenaBuilder>(
		AMNA_LevelArenaBuilder::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		Params);
	if (!TestNotNull(TEXT("AMNA_LevelArenaBuilder spawned"), Builder)) return false;

	Builder->BuildShowcaseArena();

	const TArray<FMNA_ShowcaseZoneDescriptor>& Zones = Builder->GetZoneDescriptors();
	TestEqual(TEXT("10 Bidirectional Stations initialized (0..5 +X and 6..9 -X)"), Zones.Num(), 10);

	for (int32 Idx = 0; Idx < Zones.Num(); ++Idx)
	{
		const FMNA_ShowcaseZoneDescriptor& Zone = Zones[Idx];
		TestEqual(TEXT("Station ZoneIndex matches array index"), Zone.ZoneIndex, Idx);
		if (Idx <= 5)
		{
			TestTrue(TEXT("Forward station title localized with 第 N 站"), Zone.ZoneTitle.Contains(FString::Printf(TEXT("第 %d 站"), Idx)));
			TestNearlyEqual(TEXT("Forward station spaced every +1800 cm along +X"), static_cast<float>(Zone.CenterLocation.X), static_cast<float>(Idx * 1800), 1.0f);
		}
		else
		{
			const int32 RearStep = Idx - 5;
			TestTrue(TEXT("Rear station title localized with 后 N 站"), Zone.ZoneTitle.Contains(FString::Printf(TEXT("后 %d 站"), RearStep)));
			TestNearlyEqual(TEXT("Rear station spaced every -1800 cm along -X"), static_cast<float>(Zone.CenterLocation.X), -static_cast<float>(RearStep * 1800), 1.0f);
		}
		TestNearlyEqual(TEXT("Station aligned on Y = 0 linear walkway"), static_cast<float>(Zone.CenterLocation.Y), 0.0f, 1.0f);
		TestEqual(TEXT("ResolveNearestZoneIndex maps Station CenterLocation"), Builder->ResolveNearestZoneIndex(Zone.CenterLocation), Idx);
	}

	int32 SignboardCount = 0;
	TSet<int32> CoveredSignboardZones;
	for (TActorIterator<AMNA_LevelSignboard> It(ScopedWorld.World); It; ++It)
	{
		AMNA_LevelSignboard* Sign = *It;
		if (!IsValid(Sign)) continue;
		++SignboardCount;
		CoveredSignboardZones.Add(Sign->GetZoneIndex());
		TestTrue(TEXT("Signboard contains three-part Chinese guide ①"), Sign->GetStaticDescription().Contains(TEXT("①")));
		TestTrue(TEXT("Signboard contains three-part Chinese guide ②"), Sign->GetStaticDescription().Contains(TEXT("②")));
		TestTrue(TEXT("Signboard contains three-part Chinese guide ③"), Sign->GetStaticDescription().Contains(TEXT("③")));
	}
	TestEqual(TEXT("10 Eye-Level Station Signboards spawned (6 forward + 4 rear)"), SignboardCount, ExpectedTotalStationSignboards);
	TestEqual(TEXT("Signboards uniquely cover all 10 stations 0..9"), CoveredSignboardZones.Num(), ExpectedTotalStationSignboards);

	int32 ConsoleCount = 0;
	for (TActorIterator<AMNA_LevelActionConsole> It(ScopedWorld.World); It; ++It)
	{
		if (IsValid(*It)) ++ConsoleCount;
	}
	TestEqual(
		TEXT("30 Real-Window Interactive Consoles spawned across Forward Stations 0..5 & Rear Stations 6..9"),
		ConsoleCount,
		ExpectedTotalStationConsoles);
	TestEqual(TEXT("ArenaBuilder CachedConsoles matches 30 consoles"), Builder->GetCachedConsoles().Num(), ExpectedTotalStationConsoles);
	TestNotNull(TEXT("Station 2 OpenHostAdminPanel console exists"), Builder->FindConsoleByAction(EMNA_LevelConsoleAction::OpenHostAdminPanel));
	TestNotNull(TEXT("Station 3 ClientDisconnectSelf console exists"), Builder->FindConsoleByAction(EMNA_LevelConsoleAction::ClientDisconnectSelf));
	TestNotNull(TEXT("Station 3 ReconnectToSavedServer console exists"), Builder->FindConsoleByAction(EMNA_LevelConsoleAction::ReconnectToSavedServer));
	TestNotNull(TEXT("Station 4 StartMandatoryUnanimousVote console exists"), Builder->FindConsoleByAction(EMNA_LevelConsoleAction::StartMandatoryUnanimousVote));
	TestNotNull(TEXT("Station 4 StartMandatoryMajorityVote console exists"), Builder->FindConsoleByAction(EMNA_LevelConsoleAction::StartMandatoryMajorityVote));
	TestNotNull(TEXT("Station 5 OpenChatModerationSampleGuide console exists"), Builder->FindConsoleByAction(EMNA_LevelConsoleAction::OpenChatModerationSampleGuide));
	TestNotNull(TEXT("Station 5 SendFadeTestAnnouncement console exists"), Builder->FindConsoleByAction(EMNA_LevelConsoleAction::SendFadeTestAnnouncement));

	int32 PlayerStartCount = 0;
	for (TActorIterator<APlayerStart> It(ScopedWorld.World); It; ++It)
	{
		if (IsValid(*It)) ++PlayerStartCount;
	}
	TestEqual(TEXT("4 Side-by-Side PlayerStarts (1P~4P) spawned at Station 0"), PlayerStartCount, 4);

	int32 SpinnerCount = 0;
	for (TActorIterator<AMNA_LevelTimeSpinner> It(ScopedWorld.World); It; ++It)
	{
		if (IsValid(*It)) ++SpinnerCount;
	}
	TestEqual(TEXT("Station 4 AMNA_LevelTimeSpinner spawned"), SpinnerCount, 1);

	int32 FakeBotCharacterCount = 0;
	for (TActorIterator<AMNA_LevelCharacter> It(ScopedWorld.World); It; ++It)
	{
		if (IsValid(*It)) ++FakeBotCharacterCount;
	}
	TestEqual(TEXT("Zero fake bot characters spawned in playtest hall"), FakeBotCharacterCount, 0);

	// Verify SendFadeTestAnnouncement actually commits a system message into UMNA_ChatStateComponent
	UMNA_ChatStateComponent* ChatState = ScopedWorld.GameState->GetChatStateComponent();
	if (!TestNotNull(TEXT("UMNA_ChatStateComponent valid on AMNA_LevelGameState"), ChatState)) return false;
	const int32 HistoryCountBefore = ChatState->GetChatHistory().Num();

	bool bActionOk = false;
	const FString FadeReport = Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::SendFadeTestAnnouncement, nullptr, bActionOk);
	TestTrue(TEXT("SendFadeTestAnnouncement console action succeeds"), bActionOk);
	TestTrue(TEXT("SendFadeTestAnnouncement returns auto-fade localized feedback"), FadeReport.Contains(TEXT("淡出")));
	TestEqual(TEXT("SendFadeTestAnnouncement appends exactly 1 message to ChatState history"), ChatState->GetChatHistory().Num(), HistoryCountBefore + 1);
	if (ChatState->GetChatHistory().Num() > HistoryCountBefore)
	{
		TestTrue(
			TEXT("Committed ChatState message matches fade test announcement"),
			ChatState->GetChatHistory().Last().MessageContent.Contains(TEXT("聊天自动淡出测试")));
	}

	// Verify RunSaveGameRoundTripCheck runs inside isolated GUID profile slot and respects persistence toggle
	bool bSaveOk = false;
	const FString SaveReport = Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::RunSaveGameRoundTripCheck, nullptr, bSaveOk);
	TestTrue(TEXT("RunSaveGameRoundTripCheck console action succeeds in isolated slot"), bSaveOk);
	TestTrue(TEXT("RunSaveGameRoundTripCheck confirms dual-track round-trip pass"), SaveReport.Contains(TEXT("双轨存档回环校验通过")));

	FMNA_FeatureConfig DisabledSaveCfg = FMNA_FeatureConfig::MakeDefaultPreset();
	DisabledSaveCfg.bEnableSessionSavePersistence = false;
	ConfigGuard.Apply(DisabledSaveCfg);
	bool bDisabledSaveOk = true;
	const FString DisabledSaveReport = Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::RunSaveGameRoundTripCheck, nullptr, bDisabledSaveOk);
	TestFalse(TEXT("RunSaveGameRoundTripCheck fails cleanly when bEnableSessionSavePersistence is false"), bDisabledSaveOk);
	TestTrue(TEXT("Disabled save report explains persistence toggle"), DisabledSaveReport.Contains(TEXT("存档校验已关闭")));

	return true;
}

// ============================================================================
// 2. Station 4 Time Spinner & Station 5 Chat Auto-Fade / Multi-Line Tick Verification
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ShowcaseTimeSpinnerAndChatFadeTest,
	"MultiNetArch.ShowcaseLevel.TimeSpinnerAndChatAutoFade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ShowcaseTimeSpinnerAndChatFadeTest::RunTest(const FString& Parameters)
{
	FMNA_ScopedLevelConfigOverride ConfigGuard(FMNA_FeatureConfig::MakeDefaultPreset());
	FMNA_ScopedLevelTestWorld ScopedWorld;
	if (!TestTrue(TEXT("Scoped test world created"), ScopedWorld.IsValid())) return false;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AMNA_LevelTimeSpinner* Spinner = ScopedWorld.World->SpawnActor<AMNA_LevelTimeSpinner>(
		AMNA_LevelTimeSpinner::StaticClass(),
		FVector(7200.0f, 0.0f, 4.0f),
		FRotator::ZeroRotator,
		Params);
	if (!TestNotNull(TEXT("AMNA_LevelTimeSpinner spawned"), Spinner)) return false;

	TestTrue(TEXT("TimeSpinner ticks during normal world time"), Spinner->PrimaryActorTick.bCanEverTick);
	TestFalse(TEXT("TimeSpinner freezes automatically when UWorld is paused"), Spinner->PrimaryActorTick.bTickEvenWhenPaused);

	const float InitialDegrees = Spinner->GetAccumulatedSpinDegrees();
	Spinner->Tick(0.5f);
	TestTrue(TEXT("TimeSpinner advances rotation when world time flows"), Spinner->GetAccumulatedSpinDegrees() > InitialDegrees);

	UMNA_LevelChatWidget* ChatWidget = NewObject<UMNA_LevelChatWidget>(ScopedWorld.World);
	if (!TestNotNull(TEXT("UMNA_LevelChatWidget created"), ChatWidget)) return false;
	ChatWidget->Initialize();
	TSharedRef<SWidget> ChatSlate = ChatWidget->TakeWidget();

	UMNA_DefaultChatWidget* CoreDefaultChatWidget = NewObject<UMNA_DefaultChatWidget>(ScopedWorld.World);
	if (!TestNotNull(TEXT("UMNA_DefaultChatWidget created"), CoreDefaultChatWidget)) return false;
	CoreDefaultChatWidget->Initialize();
	TSharedRef<SWidget> CoreChatSlate = CoreDefaultChatWidget->TakeWidget();

	UMNA_ChatStateComponent* ChatState = UMNA_ChatStateComponent::Get(ScopedWorld.World);
	if (!TestNotNull(TEXT("UMNA_ChatStateComponent exists on test GameState"), ChatState)) return false;

	const FString ExpectedChatLine = TEXT("第5站聊天框闲置自动淡出与唤醒验证");
	ChatState->SendSystemAnnouncement_Authority(ExpectedChatLine, false);
	ChatWidget->ForceSyncWithChatState();
	CoreDefaultChatWidget->ForceSyncWithChatState();

	TestEqual(TEXT("LevelChatWidget displays pushed chat message"), ChatWidget->GetDisplayedMessageCount(), 1);
	UMNA_ChatMessageEntryWidget* LevelEntry = ChatWidget->GetDisplayedMessageEntryAt(0);
	if (!TestNotNull(TEXT("LevelChatWidget entry 0 is non-null"), LevelEntry)) return false;
	TestEqual(TEXT("LevelChatWidget entry content matches committed chat line"), LevelEntry->GetDisplayedContentText(), ExpectedChatLine);
	TestNearlyEqual(TEXT("LevelChatWidget messages initially 100% opaque"), ChatWidget->GetMessagesRenderOpacity(), 1.0f, 0.01f);
	TestFalse(TEXT("LevelChatWidget input starts closed"), ChatWidget->IsChatInputOpen());

	// Also assert CoreDefaultChatWidget mirrors synced content & idle fade/wake behavior (no zero-assertion dead object)
	TestEqual(TEXT("CoreDefaultChatWidget displays pushed chat message"), CoreDefaultChatWidget->GetDisplayedMessageCount(), 1);
	UMNA_ChatMessageEntryWidget* CoreEntry = CoreDefaultChatWidget->GetDisplayedMessageEntryAt(0);
	if (!TestNotNull(TEXT("CoreDefaultChatWidget entry 0 is non-null"), CoreEntry)) return false;
	TestEqual(TEXT("CoreDefaultChatWidget entry content matches committed chat line"), CoreEntry->GetDisplayedContentText(), ExpectedChatLine);
	TestNearlyEqual(TEXT("CoreDefaultChatWidget messages initially 100% opaque"), CoreDefaultChatWidget->GetMessagesRenderOpacity(), 1.0f, 0.01f);

	// Simulate multi-line announcement + deferred NativeTick scroll pass
	ChatState->SendSystemAnnouncement_Authority(TEXT("多行自动触底第1行\n多行自动触底第2行\n多行自动触底第3行\n多行自动触底第4行"), false);
	for (int32 TickStep = 0; TickStep < 4; ++TickStep)
	{
		ChatWidget->NativeTick(FGeometry(), 0.016f);
	}
	TestEqual(TEXT("LevelChatWidget displays multi-line message cleanly"), ChatWidget->GetDisplayedMessageCount(), 2);
	TestEqual(TEXT("CoreDefaultChatWidget receives multi-line message cleanly"), CoreDefaultChatWidget->GetDisplayedMessageCount(), 2);

	// Simulate 10 seconds of idle time while unfocused -> messages & border must smoothly fade to 0.0 opacity
	ChatWidget->SimulateInactiveTimeForTest(10.0f);
	CoreDefaultChatWidget->SimulateInactiveTimeForTest(10.0f);
	TestNearlyEqual(TEXT("LevelChatWidget messages fade to 0.0 opacity when idle"), ChatWidget->GetMessagesRenderOpacity(), 0.0f, 0.01f);
	TestNearlyEqual(TEXT("CoreDefaultChatWidget messages fade to 0.0 opacity when idle"), CoreDefaultChatWidget->GetMessagesRenderOpacity(), 0.0f, 0.01f);

	// Pushing a new chat message wakes the faded chat history back to 100% opacity immediately
	ChatState->SendSystemAnnouncement_Authority(TEXT("新消息唤醒聊天面板验证"), false);
	TestNearlyEqual(TEXT("Incoming chat message restores LevelChatWidget opacity to 1.0"), ChatWidget->GetMessagesRenderOpacity(), 1.0f, 0.01f);
	TestNearlyEqual(TEXT("Incoming chat message restores CoreDefaultChatWidget opacity to 1.0"), CoreDefaultChatWidget->GetMessagesRenderOpacity(), 1.0f, 0.01f);

	// Fade out again, then verify pressing Enter (OpenChatInput) also wakes opacity back to 1.0 and prevents fading while open
	ChatWidget->SimulateInactiveTimeForTest(10.0f);
	TestNearlyEqual(TEXT("LevelChatWidget fades out again after second idle window"), ChatWidget->GetMessagesRenderOpacity(), 0.0f, 0.01f);

	ChatWidget->OpenChatInput();
	TestTrue(TEXT("OpenChatInput opens input box"), ChatWidget->IsChatInputOpen());
	TestNearlyEqual(TEXT("OpenChatInput restores LevelChatWidget opacity to 1.0"), ChatWidget->GetMessagesRenderOpacity(), 1.0f, 0.01f);
	ChatWidget->SimulateInactiveTimeForTest(12.0f);
	TestNearlyEqual(TEXT("Focused chat input never fades out while typing"), ChatWidget->GetMessagesRenderOpacity(), 1.0f, 0.01f);
	ChatWidget->CloseChatInput();

	return true;
}

// ============================================================================
// 3. Mandatory Pause Blocking Vote, HUD Guide Card & Full-Screen Control Center
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ShowcaseMandatoryVoteAndControlCenterTest,
	"MultiNetArch.ShowcaseLevel.MandatoryVoteAndControlCenter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ShowcaseMandatoryVoteAndControlCenterTest::RunTest(const FString& Parameters)
{
	FMNA_ScopedLevelConfigOverride ConfigGuard;
	ConfigGuard.Clear();
	const FMNA_FeatureConfig BaselineDefaultCfg = UMNA_DeveloperSettings::GetActiveConfig();
	ConfigGuard.Apply(FMNA_FeatureConfig::MakeDefaultPreset());

	FMNA_ScopedLevelTestWorld ScopedWorld;
	if (!TestTrue(TEXT("Scoped test world created"), ScopedWorld.IsValid())) return false;

	UMNA_LobbyStateComponent* LobbyState = ScopedWorld.GameState ? ScopedWorld.GameState->GetLobbyStateComponent() : nullptr;
	if (!TestNotNull(TEXT("UMNA_LobbyStateComponent exists on AMNA_LevelGameState"), LobbyState)) return false;

	// Spawn 2 PlayerStates representing 2 real connected windows
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AMNA_LevelPlayerState* PS1 = ScopedWorld.World->SpawnActor<AMNA_LevelPlayerState>(AMNA_LevelPlayerState::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	AMNA_LevelPlayerState* PS2 = ScopedWorld.World->SpawnActor<AMNA_LevelPlayerState>(AMNA_LevelPlayerState::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("PlayerState 1 spawned"), PS1)) return false;
	if (!TestNotNull(TEXT("PlayerState 2 spawned"), PS2)) return false;

	const FString Id1 = TEXT("A0000000000000000000000000000001");
	const FString Id2 = TEXT("B0000000000000000000000000000002");
	UMNA_PlayerIdentityComponent* IdComp1 = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PS1);
	UMNA_PlayerIdentityComponent* IdComp2 = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(PS2);
	if (!TestNotNull(TEXT("PS1 IdentityComponent valid"), IdComp1)) return false;
	if (!TestNotNull(TEXT("PS2 IdentityComponent valid"), IdComp2)) return false;

	IdComp1->SetStablePlayerId_Authority(Id1);
	IdComp1->ApplyClientIdentity_Authority(Id1, TEXT("窗口1房主"));
	IdComp2->SetStablePlayerId_Authority(Id2);
	IdComp2->ApplyClientIdentity_Authority(Id2, TEXT("窗口2客户端"));
	ScopedWorld.GameState->AddPlayerState(PS1);
	ScopedWorld.GameState->AddPlayerState(PS2);
	LobbyState->SetHostStableId_Authority(Id1);

	// Non-host member cannot initiate a mandatory pause vote directly
	const bool bUnauthorizedStart = LobbyState->StartMandatoryVoteSession_Authority(
		EMNA_VoteType::ReadyCheck,
		TEXT("普通成员越权发起强制暂停表决"),
		TEXT(""),
		Id2,
		TEXT("窗口2客户端"));
	TestFalse(TEXT("Non-host player cannot start Mandatory Blocking Vote"), bUnauthorizedStart);
	TestFalse(TEXT("World stays unpaused after unauthorized mandatory vote attempt"), ScopedWorld.World->IsPaused());

	const bool bStarted = LobbyState->StartMandatoryVoteSession_Authority(
		EMNA_VoteType::ReadyCheck,
		TEXT("第4站强制暂停表决：是否全员进入下一阶段？"),
		TEXT(""),
		Id1,
		TEXT("窗口1房主"));
	TestTrue(TEXT("StartMandatoryVoteSession_Authority started cleanly for Host"), bStarted);
	TestTrue(TEXT("IsMandatoryVoteActive is true"), LobbyState->IsMandatoryVoteActive());
	TestTrue(TEXT("IsWorldPausedByMandatoryVote is true"), LobbyState->IsWorldPausedByMandatoryVote());
	TestTrue(TEXT("UWorld::IsPaused() is true during Mandatory Blocking Vote"), ScopedWorld.World->IsPaused());
	TestTrue(TEXT("Mandatory vote sets bNoTimeLimit = true"), LobbyState->GetActiveVoteSession().bNoTimeLimit);
	TestEqual(TEXT("Initiator is NOT auto-voted in Mandatory Vote"), LobbyState->GetActiveVoteSession().YesVoterIds.Num(), 0);

	UMNA_MandatoryVoteWidget* MandatoryWidget = NewObject<UMNA_MandatoryVoteWidget>(ScopedWorld.World);
	if (!TestNotNull(TEXT("UMNA_MandatoryVoteWidget created"), MandatoryWidget)) return false;
	MandatoryWidget->Initialize();
	TSharedRef<SWidget> MandatorySlate = MandatoryWidget->TakeWidget();
	MandatoryWidget->RefreshVoteDisplay();
	TestTrue(TEXT("MandatoryVoteWidget displays active topic title"), MandatoryWidget->GetDisplayedTopicText().Contains(TEXT("第4站强制暂停表决")));

	UMNA_LevelHUDWidget* HUDWidget = NewObject<UMNA_LevelHUDWidget>(ScopedWorld.World);
	if (!TestNotNull(TEXT("UMNA_LevelHUDWidget created"), HUDWidget)) return false;
	HUDWidget->Initialize();
	TSharedRef<SWidget> HUDSlate = HUDWidget->TakeWidget();
	HUDWidget->RefreshHUDTelemetry();
	TestTrue(TEXT("HUD Station Guide Card shows 第 0 站 at origin"), HUDWidget->GetCurrentStationTitleText().Contains(TEXT("第 0 站")));
	TestFalse(TEXT("HUD Station Guide Card body is non-empty"), HUDWidget->GetCurrentStationGuideText().IsEmpty());
	TestTrue(TEXT("HUD WindowStatusText displays current selected ping type"), HUDWidget->GetDisplayedWindowStatusText().Contains(TEXT("当前标点类型：[1~5 切换]")));

	// Cast votes from both real player identities -> vote resolves and world unpauses immediately
	TestTrue(TEXT("Player 1 casts Yes vote"), LobbyState->CastVote_Authority(Id1, true));
	TestTrue(TEXT("Mandatory vote remains active while waiting for Player 2"), LobbyState->IsMandatoryVoteActive());
	TestTrue(TEXT("Player 2 casts Yes vote"), LobbyState->CastVote_Authority(Id2, true));
	TestFalse(TEXT("Mandatory vote resolves once all connected players vote"), LobbyState->IsMandatoryVoteActive());
	TestFalse(TEXT("World pause flag cleared upon resolution"), LobbyState->IsWorldPausedByMandatoryVote());
	TestFalse(TEXT("UWorld::IsPaused() restored to false upon resolution"), ScopedWorld.World->IsPaused());

	// Verify Control Center 8 tabs + Host privilege banner + config overrides
	UMNA_LevelControlCenterWidget* ControlCenter = NewObject<UMNA_LevelControlCenterWidget>(ScopedWorld.GameInstance);
	if (!TestNotNull(TEXT("UMNA_LevelControlCenterWidget created"), ControlCenter)) return false;
	ControlCenter->Initialize();
	TSharedRef<SWidget> ControlSlate = ControlCenter->TakeWidget();
	TestTrue(TEXT("Headless ControlCenter defaults to Host privilege"), ControlCenter->IsLocalViewerHost());
	TestTrue(TEXT("Headless ControlCenter displays Host privilege banner"), ControlCenter->GetPrivilegeBannerText().Contains(TEXT("房主")));
	for (int32 TabIdx = 0; TabIdx < 8; ++TabIdx)
	{
		ControlCenter->SetActiveTabIndex(TabIdx);
		TestEqual(TEXT("ControlCenter ActiveTabIndex updated"), ControlCenter->GetActiveTabIndex(), TabIdx);
	}

	FMNA_FeatureConfig CustomCfg = FMNA_FeatureConfig::MakeDefaultPreset();
	CustomCfg.bEnableMandatoryBlockingVote = !BaselineDefaultCfg.bEnableMandatoryBlockingVote;
	CustomCfg.bPauseWorldDuringMandatoryVote = !BaselineDefaultCfg.bPauseWorldDuringMandatoryVote;
	CustomCfg.ChatWidgetFadeDelayScale = (FMath::IsNearlyEqual(BaselineDefaultCfg.ChatWidgetFadeDelayScale, 2.0f, 0.05f)) ? 3.0f : 2.0f;
	ConfigGuard.Apply(CustomCfg);

	ControlCenter->RefreshFromActiveSettings();
	TestTrue(TEXT("Runtime override is active before reset"), UMNA_DeveloperSettings::HasRuntimeConfigOverride());
	TestEqual(TEXT("Live bEnableMandatoryBlockingVote override active"), UMNA_DeveloperSettings::GetActiveConfig().bEnableMandatoryBlockingVote, CustomCfg.bEnableMandatoryBlockingVote);
	TestEqual(TEXT("Live bPauseWorldDuringMandatoryVote override active"), UMNA_DeveloperSettings::GetActiveConfig().bPauseWorldDuringMandatoryVote, CustomCfg.bPauseWorldDuringMandatoryVote);
	TestNearlyEqual(TEXT("Live ChatWidgetFadeDelayScale override active"), UMNA_DeveloperSettings::GetActiveConfig().ChatWidgetFadeDelayScale, CustomCfg.ChatWidgetFadeDelayScale, 0.01f);

	ControlCenter->ResetToDefaultConfig();
	TestFalse(TEXT("ResetToDefaultConfig clears active runtime config override"), UMNA_DeveloperSettings::HasRuntimeConfigOverride());
	TestEqual(TEXT("ResetToDefaultConfig restores baseline bEnableMandatoryBlockingVote"), UMNA_DeveloperSettings::GetActiveConfig().bEnableMandatoryBlockingVote, BaselineDefaultCfg.bEnableMandatoryBlockingVote);
	TestEqual(TEXT("ResetToDefaultConfig restores baseline bPauseWorldDuringMandatoryVote"), UMNA_DeveloperSettings::GetActiveConfig().bPauseWorldDuringMandatoryVote, BaselineDefaultCfg.bPauseWorldDuringMandatoryVote);
	TestNearlyEqual(TEXT("ResetToDefaultConfig restores baseline ChatWidgetFadeDelayScale"), UMNA_DeveloperSettings::GetActiveConfig().ChatWidgetFadeDelayScale, BaselineDefaultCfg.ChatWidgetFadeDelayScale, 0.01f);

	return true;
}

// ============================================================================
// 4. Station 4 Ping Type Switch (1~5 vs G), 5 Distinct 3D Shapes, 0.0m Capsule
//    Distance & Host-Only Settings Privilege Guard Verification
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ShowcasePingShapesDistanceAndHostSettingsTest,
	"MultiNetArch.ShowcaseLevel.PingShapesDistanceAndHostSettingsAuth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ShowcasePingShapesDistanceAndHostSettingsTest::RunTest(const FString& Parameters)
{
	FMNA_ScopedLevelConfigOverride ConfigGuard;
	ConfigGuard.Clear();
	const FMNA_FeatureConfig BaselineDefaultCfg = UMNA_DeveloperSettings::GetActiveConfig();
	ConfigGuard.Apply(FMNA_FeatureConfig::MakeDefaultPreset());

	FMNA_ScopedLevelTestWorld ScopedWorld;
	if (!TestTrue(TEXT("Scoped test world created"), ScopedWorld.IsValid())) return false;

	UMNA_LobbyStateComponent* LobbyState = ScopedWorld.GameState ? ScopedWorld.GameState->GetLobbyStateComponent() : nullptr;
	if (!TestNotNull(TEXT("UMNA_LobbyStateComponent exists"), LobbyState)) return false;

	const FString HostId = TEXT("A1111111111111111111111111111111");
	const FString ClientId = TEXT("B2222222222222222222222222222222");
	const FMNA_SpawnedLevelPlayer Host = ScopedWorld.SpawnLevelPlayer(HostId, TEXT("房主一号"));
	const FMNA_SpawnedLevelPlayer Client = ScopedWorld.SpawnLevelPlayer(ClientId, TEXT("普通客户端二号"));
	if (!TestTrue(TEXT("Host spawned with valid PC/PS/Identity/Lobby/ChatCtrl"), Host.IsValid())) return false;
	if (!TestTrue(TEXT("Client spawned with valid PC/PS/Identity/Lobby/ChatCtrl"), Client.IsValid())) return false;

	LobbyState->SetHostStableId_Authority(HostId);
	ScopedWorld.GameState->SetShowcaseNetSimPreset_Authority(EMNA_NetSimPreset::Off);

	// Spawn a target wall directly in front of Host.PC (+X) so [G] raycast has valid geometry to hit
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AMNA_LevelTintedBlock* TargetWall = ScopedWorld.World->SpawnActor<AMNA_LevelTintedBlock>(
		AMNA_LevelTintedBlock::StaticClass(),
		FVector(450.0f, 0.0f, 0.0f),
		FRotator::ZeroRotator,
		SpawnParams);
	if (!TestNotNull(TEXT("Raycast target wall spawned"), TargetWall)) return false;
	TargetWall->ConfigureBlock(FVector(1.0f, 4.0f, 4.0f), FLinearColor::White, true);

	// 1) Verify [1]~[5] (SelectPingTypeOnly) ONLY updates SelectedPingType and NEVER spawns a world ping!
	const EMNA_PingType AllTypes[5] = {
		EMNA_PingType::Location,
		EMNA_PingType::Danger,
		EMNA_PingType::Item,
		EMNA_PingType::Help,
		EMNA_PingType::Acknowledge
	};
	for (EMNA_PingType CandidateType : AllTypes)
	{
		Host.PC->SelectPingTypeOnly(CandidateType);
		TestEqual(TEXT("SelectPingTypeOnly updates SelectedPingType"), Host.PC->GetSelectedPingType(), CandidateType);
		TestTrue(TEXT("SelectPingTypeOnly updates localized HUD feedback"), Host.PC->GetLastActionFeedback().Contains(TEXT("已切换 3D 标点类型为")));
		TestEqual(TEXT("[1]~[5] SelectPingTypeOnly NEVER places a world ping"), LobbyState->GetActiveWorldPings().Num(), 0);
	}

	// Switch to EMNA_PingType::Help ([4]) then place via PlaceSelectedPingFromView ([G]) -> exactly 1 Help ping placed!
	Host.PC->SelectPingTypeOnly(EMNA_PingType::Help);
	TestEqual(TEXT("Zero pings before pressing [G]"), LobbyState->GetActiveWorldPings().Num(), 0);
	const bool bPlacedOnG = Host.PC->PlaceSelectedPingFromView();
	TestTrue(TEXT("PlaceSelectedPingFromView ([G]) succeeds against target wall"), bPlacedOnG);
	TestEqual(TEXT("Exactly 1 world ping active after [G]"), LobbyState->GetActiveWorldPings().Num(), 1);
	if (LobbyState->GetActiveWorldPings().Num() == 1)
	{
		TestEqual(TEXT("Placed world ping matches selected EMNA_PingType::Help"), LobbyState->GetActiveWorldPings()[0].PingType, EMNA_PingType::Help);
	}

	// 2) Verify capsule-segment distance calculation returns 0.0m on BOTH floor ping and chest-high wall ping (fixing 4m camera bug)
	AMNA_LevelCharacter* TestPawn = ScopedWorld.World->SpawnActor<AMNA_LevelCharacter>(
		AMNA_LevelCharacter::StaticClass(),
		FVector(7200.0f, 0.0f, 96.0f),
		FRotator::ZeroRotator,
		SpawnParams);
	if (!TestNotNull(TEXT("AMNA_LevelCharacter spawned for distance test"), TestPawn)) return false;

	const UCapsuleComponent* Capsule = TestPawn->GetCapsuleComponent();
	if (!TestNotNull(TEXT("AMNA_LevelCharacter CapsuleComponent valid"), Capsule)) return false;
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const FVector PawnOrigin(7200.0f, 0.0f, HalfHeight);
	TestPawn->SetActorLocation(PawnOrigin);

	const FVector FloorPingUnderFeet(7200.0f, 0.0f, 0.0f);
	const float FloorDistMeters = AMNA_LevelWorldPingBeacon::ComputePingDistanceMetersForPawn(TestPawn, FloorPingUnderFeet);
	TestNearlyEqual(TEXT("Standing directly on a floor ping reads 0.0m (no 4m camera offset)"), FloorDistMeters, 0.0f, 0.05f);

	const FVector ChestHighWallPing(7200.0f + Radius, 0.0f, HalfHeight + 30.0f);
	const float WallDistMeters = AMNA_LevelWorldPingBeacon::ComputePingDistanceMetersForPawn(TestPawn, ChestHighWallPing);
	TestNearlyEqual(TEXT("Touching a chest-high wall ping with capsule reads 0.0m"), WallDistMeters, 0.0f, 0.05f);

	const FVector TenMeterAheadPing(7200.0f + Radius + 1000.0f, 0.0f, HalfHeight);
	const float TenMeterDist = AMNA_LevelWorldPingBeacon::ComputePingDistanceMetersForPawn(TestPawn, TenMeterAheadPing);
	TestNearlyEqual(TEXT("Ping 10m ahead of capsule surface reads 10.0m"), TenMeterDist, 10.0f, 0.08f);

	// 3) Verify all 5 EMNA_PingType beacons have 5 distinct non-zero 3D silhouettes & 5 distinct Chinese header badges
	AMNA_LevelWorldPingBeacon* Beacon = ScopedWorld.World->SpawnActor<AMNA_LevelWorldPingBeacon>(
		AMNA_LevelWorldPingBeacon::StaticClass(),
		FVector(7200.0f, 200.0f, 4.0f),
		FRotator::ZeroRotator,
		SpawnParams);
	if (!TestNotNull(TEXT("AMNA_LevelWorldPingBeacon spawned"), Beacon)) return false;

	TSet<int32> UniqueShapeMasks;
	TSet<FString> UniqueCardTitles;
	for (int32 Idx = 0; Idx < 5; ++Idx)
	{
		FMNA_WorldPingItem Item;
		Item.PingId = 500 + Idx;
		Item.PingType = AllTypes[Idx];
		Item.WorldLocation = FVector(7200.0f, 200.0f, 4.0f);
		Item.SurfaceNormal = FVector::UpVector;
		Item.SenderStableId = HostId;
		Item.SenderNickname = TEXT("房主一号");
		Item.ServerTimestamp = 0.0;
		Item.DurationSeconds = 20.0f;

		Beacon->UpdateFromPingItem(Item, 0.0);
		Beacon->Tick(0.1f);

		const int32 ShapeMask = Beacon->GetVisibleShapeComponentMask();
		const FString CardTitle = Beacon->GetDisplayedCardTitle();
		TestTrue(TEXT("Beacon visible shape mask is non-zero"), ShapeMask != 0);
		TestFalse(TEXT("Beacon card header title is non-empty"), CardTitle.IsEmpty());
		UniqueShapeMasks.Add(ShapeMask);
		UniqueCardTitles.Add(CardTitle);
	}
	TestEqual(TEXT("All 5 EMNA_PingTypes produce 5 distinct 3D shape visibility masks"), UniqueShapeMasks.Num(), 5);
	TestEqual(TEXT("All 5 EMNA_PingTypes produce 5 distinct Chinese card header titles"), UniqueCardTitles.Num(), 5);

	// 4) Verify Host-only privilege enforcement on ServerApplyFeatureConfigOverride & ServerResetFeatureConfigOverride
	const int32 InitialMaxPlayers = (BaselineDefaultCfg.DefaultLobbyMaxPlayers == 6) ? 10 : 6;
	const int32 MutatedMaxPlayers = (BaselineDefaultCfg.DefaultLobbyMaxPlayers == 31) ? 24 : 31;

	FMNA_FeatureConfig BaseCfg = FMNA_FeatureConfig::MakeDefaultPreset();
	BaseCfg.bEnableHostAuthority = true;
	BaseCfg.bRestrictSettingsChangesToHost = true;
	BaseCfg.DefaultLobbyMaxPlayers = InitialMaxPlayers;
	ConfigGuard.Apply(BaseCfg);

	TestTrue(TEXT("Host.PC holds local Host settings privilege"), Host.PC->HasLocalHostSettingsPrivilege());
	TestFalse(TEXT("Non-Host Client.PC does NOT hold Host settings privilege"), Client.PC->HasLocalHostSettingsPrivilege());

	FMNA_FeatureConfig UnauthorizedMutation = BaseCfg;
	UnauthorizedMutation.DefaultLobbyMaxPlayers = MutatedMaxPlayers;
	Client.PC->ServerApplyFeatureConfigOverride(UnauthorizedMutation);
	TestEqual(
		TEXT("Non-Host Client.PC ServerApplyFeatureConfigOverride is rejected by server"),
		UMNA_DeveloperSettings::GetActiveConfig().DefaultLobbyMaxPlayers,
		InitialMaxPlayers);

	Host.PC->ServerApplyFeatureConfigOverride(UnauthorizedMutation);
	TestEqual(
		TEXT("Host.PC ServerApplyFeatureConfigOverride succeeds on server"),
		UMNA_DeveloperSettings::GetActiveConfig().DefaultLobbyMaxPlayers,
		MutatedMaxPlayers);

	Client.PC->ServerResetFeatureConfigOverride();
	TestEqual(
		TEXT("Non-Host Client.PC ServerResetFeatureConfigOverride is rejected by server"),
		UMNA_DeveloperSettings::GetActiveConfig().DefaultLobbyMaxPlayers,
		MutatedMaxPlayers);

	Host.PC->ServerResetFeatureConfigOverride();
	TestFalse(
		TEXT("Host.PC ServerResetFeatureConfigOverride clears active runtime override"),
		UMNA_DeveloperSettings::HasRuntimeConfigOverride());
	TestEqual(
		TEXT("Host.PC ServerResetFeatureConfigOverride restores exact baseline DefaultLobbyMaxPlayers"),
		UMNA_DeveloperSettings::GetActiveConfig().DefaultLobbyMaxPlayers,
		BaselineDefaultCfg.DefaultLobbyMaxPlayers);

	return true;
}

// ============================================================================
// 5. Side-Effect-Free Transient Showcase Arena Build & Read-Only Map Audit (MNA-P0-10)
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ShowcaseMapGenerationTest,
	"MultiNetArch.ShowcaseLevel.ShowcaseMapGeneration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ShowcaseMapGenerationTest::RunTest(const FString& Parameters)
{
	FMNA_ScopedLevelConfigOverride ConfigGuard(FMNA_FeatureConfig::MakeDefaultPreset());

	auto VerifyShowcaseWorldContents = [this](UWorld* TargetWorld, const TCHAR* AuditTag) -> bool
	{
		if (!TestNotNull(FString::Printf(TEXT("[%s] Showcase UWorld valid"), AuditTag), TargetWorld)) return false;

		AWorldSettings* WS = TargetWorld->GetWorldSettings();
		if (!TestNotNull(FString::Printf(TEXT("[%s] WorldSettings exists"), AuditTag), WS)) return false;
		TestEqual(
			FString::Printf(TEXT("[%s] DefaultGameMode is AMNA_LevelGameMode"), AuditTag),
			WS->DefaultGameMode.Get(),
			static_cast<UClass*>(AMNA_LevelGameMode::StaticClass()));

		int32 PlayerStartCount = 0;
		int32 SunLightCount = 0;
		int32 SkyAtmoCount = 0;
		int32 SkyLightCount = 0;
		int32 HeightFogCount = 0;
		int32 SignboardCount = 0;
		int32 ConsoleCount = 0;
		int32 SpinnerCount = 0;
		int32 TintedBlockCount = 0;
		int32 FakeBotCharacterCount = 0;

		for (TActorIterator<AActor> It(TargetWorld); It; ++It)
		{
			AActor* Actor = *It;
			if (!IsValid(Actor) || Actor->IsActorBeingDestroyed()) continue;
			if (Actor->IsA<APlayerStart>()) ++PlayerStartCount;
			if (Actor->IsA<ADirectionalLight>()) ++SunLightCount;
			if (Actor->IsA<ASkyAtmosphere>()) ++SkyAtmoCount;
			if (Actor->IsA<ASkyLight>()) ++SkyLightCount;
			if (Actor->IsA<AExponentialHeightFog>()) ++HeightFogCount;
			if (Actor->IsA<AMNA_LevelSignboard>()) ++SignboardCount;
			if (Actor->IsA<AMNA_LevelActionConsole>()) ++ConsoleCount;
			if (Actor->IsA<AMNA_LevelTimeSpinner>()) ++SpinnerCount;
			if (Actor->IsA<AMNA_LevelTintedBlock>()) ++TintedBlockCount;
			if (Actor->IsA<AMNA_LevelCharacter>()) ++FakeBotCharacterCount;
		}

		TestEqual(FString::Printf(TEXT("[%s] contains 4 side-by-side APlayerStarts"), AuditTag), PlayerStartCount, 4);
		TestTrue(FString::Printf(TEXT("[%s] contains ADirectionalLight"), AuditTag), SunLightCount >= 1);
		TestTrue(FString::Printf(TEXT("[%s] contains ASkyAtmosphere"), AuditTag), SkyAtmoCount >= 1);
		TestTrue(FString::Printf(TEXT("[%s] contains ASkyLight"), AuditTag), SkyLightCount >= 1);
		TestTrue(FString::Printf(TEXT("[%s] contains AExponentialHeightFog"), AuditTag), HeightFogCount >= 1);
		TestEqual(FString::Printf(TEXT("[%s] contains 10 Chinese station signboards"), AuditTag), SignboardCount, ExpectedTotalStationSignboards);
		TestEqual(FString::Printf(TEXT("[%s] contains 30 real-window interactive consoles"), AuditTag), ConsoleCount, ExpectedTotalStationConsoles);
		TestEqual(FString::Printf(TEXT("[%s] contains 1 Station 4 world-time spinner"), AuditTag), SpinnerCount, 1);
		TestTrue(FString::Printf(TEXT("[%s] contains >= 20 linear walkway & station blocks"), AuditTag), TintedBlockCount >= 20);
		TestEqual(FString::Printf(TEXT("[%s] contains zero serialized fake bot characters"), AuditTag), FakeBotCharacterCount, 0);

		return PlayerStartCount == 4
			&& SignboardCount == ExpectedTotalStationSignboards
			&& ConsoleCount == ExpectedTotalStationConsoles
			&& SpinnerCount == 1
			&& FakeBotCharacterCount == 0;
	};

	// Part 1: Pure side-effect-free Transient UWorld verification (never writes or saves any asset to disk)
	bool bTransientValid = false;
	{
		FMNA_ScopedLevelTestWorld::FOptions TransientOpts;
		TransientOpts.WorldName = FName(TEXT("MNA_ShowcaseTransientAuditWorld"));
		TransientOpts.bSpawnGameState = true;
		TransientOpts.bSetDefaultShowcaseGameMode = true;
		FMNA_ScopedLevelTestWorld ScopedWorld(TransientOpts);
		if (!TestTrue(TEXT("Transient audit world created"), ScopedWorld.IsValid())) return false;
		TestFalse(TEXT("Transient audit world does NOT carry RF_Standalone"), ScopedWorld.World->HasAnyFlags(RF_Standalone));

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AMNA_LevelArenaBuilder* Builder = ScopedWorld.World->SpawnActor<AMNA_LevelArenaBuilder>(
			AMNA_LevelArenaBuilder::StaticClass(),
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			SpawnParams);
		if (!TestNotNull(TEXT("AMNA_LevelArenaBuilder spawned in transient world"), Builder)) return false;

		Builder->BuildShowcaseArena();
		TestEqual(TEXT("Transient ArenaBuilder exposes 10 station descriptors"), Builder->GetZoneDescriptors().Num(), ExpectedTotalStationSignboards);
		TestEqual(TEXT("Transient ArenaBuilder caches all 30 consoles"), Builder->GetCachedConsoles().Num(), ExpectedTotalStationConsoles);
		bTransientValid = VerifyShowcaseWorldContents(ScopedWorld.World, TEXT("Transient"));

		// Verify live world-ping beacon synchronization and teardown inside the transient showcase arena
		UMNA_LobbyStateComponent* LobbyState = ScopedWorld.GameState ? ScopedWorld.GameState->GetLobbyStateComponent() : nullptr;
		if (TestNotNull(TEXT("Transient world LobbyState valid"), LobbyState))
		{
			// 1. Default config (bAutoSpawnWorldPingActors = true): core LobbyState spawns AMNA_WorldPingActor
			//    and ArenaBuilder yields (0 legacy AMNA_LevelWorldPingBeacon) to prevent duplicate beacons.
			const int32 CorePingId = LobbyState->AddWorldPing_Authority(
				TEXT("E0000000000000000000000000000001"),
				TEXT("标点完整性核验"),
				EMNA_PingType::Location,
				FVector(1800.0f, 0.0f, 10.0f));
			TestTrue(TEXT("Transient arena accepts active world ping (auto-spawn path)"), CorePingId > 0);
			Builder->Tick(0.1f);

			int32 CorePingActorCount = 0;
			for (TActorIterator<AMNA_WorldPingActor> It(ScopedWorld.World); It; ++It)
			{
				if (IsValid(*It) && !It->IsActorBeingDestroyed()) ++CorePingActorCount;
			}
			int32 LegacyBeaconWhileAutoCount = 0;
			for (TActorIterator<AMNA_LevelWorldPingBeacon> It(ScopedWorld.World); It; ++It)
			{
				if (IsValid(*It) && !It->IsActorBeingDestroyed()) ++LegacyBeaconWhileAutoCount;
			}
			TestEqual(TEXT("Default bAutoSpawnWorldPingActors=true spawns 1 core AMNA_WorldPingActor"), CorePingActorCount, 1);
			TestEqual(TEXT("Transient ArenaBuilder yields legacy ping beacons when core auto-spawn is active"), LegacyBeaconWhileAutoCount, 0);

			LobbyState->ClearAllWorldPings_Authority();
			Builder->Tick(0.1f);
			int32 RemainingCorePingActors = 0;
			for (TActorIterator<AMNA_WorldPingActor> It(ScopedWorld.World); It; ++It)
			{
				if (IsValid(*It) && !It->IsActorBeingDestroyed()) ++RemainingCorePingActors;
			}
			TestEqual(TEXT("Core AMNA_WorldPingActor destroyed upon clear"), RemainingCorePingActors, 0);

			// 2. Fallback config (bAutoSpawnWorldPingActors = false): ArenaBuilder spawns & cleans legacy AMNA_LevelWorldPingBeacon
			FMNA_FeatureConfig FallbackPingCfg = FMNA_FeatureConfig::MakeDefaultPreset();
			FallbackPingCfg.bAutoSpawnWorldPingActors = false;
			ConfigGuard.Apply(FallbackPingCfg);

			const int32 LegacyPingId = LobbyState->AddWorldPing_Authority(
				TEXT("E0000000000000000000000000000002"),
				TEXT("标点完整性核验"),
				EMNA_PingType::Location,
				FVector(1800.0f, 0.0f, 10.0f));
			TestTrue(TEXT("Transient arena accepts active world ping (legacy builder path)"), LegacyPingId > 0);
			Builder->Tick(0.1f);

			int32 BeaconCount = 0;
			for (TActorIterator<AMNA_LevelWorldPingBeacon> It(ScopedWorld.World); It; ++It)
			{
				if (IsValid(*It) && !It->IsActorBeingDestroyed()) ++BeaconCount;
			}
			TestEqual(TEXT("Transient ArenaBuilder spawns 1 3D ping beacon when bAutoSpawnWorldPingActors=false"), BeaconCount, 1);

			LobbyState->ClearAllWorldPings_Authority();
			Builder->Tick(0.1f);
			int32 RemainingBeacons = 0;
			for (TActorIterator<AMNA_LevelWorldPingBeacon> It(ScopedWorld.World); It; ++It)
			{
				if (IsValid(*It) && !It->IsActorBeingDestroyed()) ++RemainingBeacons;
			}
			TestEqual(TEXT("Transient ArenaBuilder destroys 3D ping beacons upon clear"), RemainingBeacons, 0);

			ConfigGuard.Apply(FMNA_FeatureConfig::MakeDefaultPreset());
		}

		// Verify ClearSpawnedArenaActors cleans all generated actors and rebuild is idempotent
		Builder->ClearSpawnedArenaActors();
		int32 ConsolesAfterClear = 0;
		for (TActorIterator<AMNA_LevelActionConsole> It(ScopedWorld.World); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed()) ++ConsolesAfterClear;
		}
		TestEqual(TEXT("ClearSpawnedArenaActors removes all generated consoles"), ConsolesAfterClear, 0);

		Builder->BuildShowcaseArena();
		bTransientValid = bTransientValid && VerifyShowcaseWorldContents(ScopedWorld.World, TEXT("TransientRebuild"));
	}

	// Part 2: Strictly read-only Editor asset audit (NEVER creates, mutates, or calls UPackage::SavePackage!)
	bool bDiskAuditValid = true;
#if WITH_EDITOR
	const FString MapPackagePath = TEXT("/MultiNetArch/MultiNetArchLevel/L_MNA_Showcase");
	const FString MapFileName = FPackageName::LongPackageNameToFilename(MapPackagePath, FPackageName::GetMapPackageExtension());
	if (FPaths::FileExists(MapFileName))
	{
		UPackage* PreExistingPkg = FindPackage(nullptr, *MapPackagePath);
		if (PreExistingPkg)
		{
			UWorld* ExistingWorld = FindObject<UWorld>(PreExistingPkg, TEXT("L_MNA_Showcase"));
			if (TestNotNull(TEXT("Pre-loaded L_MNA_Showcase UWorld valid for read-only audit"), ExistingWorld))
			{
				bDiskAuditValid = VerifyShowcaseWorldContents(ExistingWorld, TEXT("EditorReadOnlyPreLoaded"));
			}
			else
			{
				bDiskAuditValid = false;
			}
		}
		else
		{
			UPackage* LoadedPkg = LoadPackage(nullptr, *MapPackagePath, LOAD_NoRedirects | LOAD_Quiet);
			if (TestNotNull(TEXT("Existing L_MNA_Showcase package loads read-only"), LoadedPkg))
			{
				UWorld* LoadedWorld = FindObject<UWorld>(LoadedPkg, TEXT("L_MNA_Showcase"));
				if (TestNotNull(TEXT("Existing L_MNA_Showcase UWorld loads read-only"), LoadedWorld))
				{
					bDiskAuditValid = VerifyShowcaseWorldContents(LoadedWorld, TEXT("EditorReadOnlyDisk"));
					TestFalse(TEXT("Read-only audit NEVER marks L_MNA_Showcase package dirty"), LoadedPkg->IsDirty());

					// Deinitialize world subsystems (e.g. WorldPartitionSubsystem) before GC so
					// UTickableWorldSubsystem::BeginDestroy() does not hit !bInitialized when GC destroys
					// the subsystem prior to UWorld::BeginDestroy().
					if (LoadedWorld->IsInitialized()) LoadedWorld->CleanupWorld();

					// Strip RF_Standalone from all objects in the temporary loaded package and detach loaders so GC releases it cleanly
					ForEachObjectWithPackage(LoadedPkg, [](UObject* Obj)
					{
						if (Obj) Obj->ClearFlags(RF_Standalone);
						return true;
					}, EGetObjectsFlags::IncludeNestedObjects);
					LoadedWorld->ClearFlags(RF_Standalone);
					TestFalse(TEXT("Read-only LoadedWorld RF_Standalone cleared prior to GC"), LoadedWorld->HasAnyFlags(RF_Standalone));
					LoadedWorld->MarkAsGarbage();
				}
				else
				{
					bDiskAuditValid = false;
				}
				LoadedPkg->ClearFlags(RF_Standalone);
				TestFalse(TEXT("Read-only LoadedPkg RF_Standalone cleared prior to GC"), LoadedPkg->HasAnyFlags(RF_Standalone));
				ResetLoaders(LoadedPkg);
				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			}
			else
			{
				bDiskAuditValid = false;
			}
		}
	}
#endif

	return bTransientValid && bDiskAuditValid;
}

// ============================================================================
// 6. Rear Expansion Wing (-X Behind Station 0) & All Newly Added Feature Consoles
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ShowcaseRearExpansionWingAndNewFeaturesTest,
	"MultiNetArch.ShowcaseLevel.RearExpansionWingAndNewFeatures",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ShowcaseRearExpansionWingAndNewFeaturesTest::RunTest(const FString& Parameters)
{
	FMNA_ScopedLevelConfigOverride ConfigGuard(FMNA_FeatureConfig::MakeDefaultPreset());

	FMNA_ScopedLevelTestWorld::FOptions WorldOpts;
	WorldOpts.WorldName = FName(TEXT("MNA_ShowcaseRearWingTestWorld"));
	WorldOpts.bSpawnGameState = true;
	WorldOpts.bAttachMockNetDriver = true;
	FMNA_ScopedLevelTestWorld ScopedWorld(WorldOpts);
	if (!TestTrue(TEXT("Scoped test world created"), ScopedWorld.IsValid())) return false;
	if (!TestNotNull(TEXT("MockNetDriver attached"), ScopedWorld.MockNetDriver)) return false;

	UMNA_LobbyStateComponent* LobbyState = ScopedWorld.GameState ? ScopedWorld.GameState->GetLobbyStateComponent() : nullptr;
	if (!TestNotNull(TEXT("UMNA_LobbyStateComponent exists"), LobbyState)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AMNA_LevelArenaBuilder* Builder = ScopedWorld.World->SpawnActor<AMNA_LevelArenaBuilder>(
		AMNA_LevelArenaBuilder::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	if (!TestNotNull(TEXT("AMNA_LevelArenaBuilder spawned"), Builder)) return false;
	Builder->BuildShowcaseArena();

	// 1) Verify X = -590 behind Station 0 has NO blocking barrier wall (walkway to -X is wide open!)
	bool bBlockedBehindSpawn = false;
	bool bHasFarRearEndBarrier = false;
	for (TActorIterator<AMNA_LevelTintedBlock> It(ScopedWorld.World); It; ++It)
	{
		AMNA_LevelTintedBlock* Block = *It;
		if (!IsValid(Block)) continue;
		const FVector Loc = Block->GetActorLocation();
		if (FMath::IsNearlyEqual(static_cast<float>(Loc.X), -590.0f, 30.0f) && Loc.Z > 20.0f && Loc.Z < 180.0f)
		{
			bBlockedBehindSpawn = true;
		}
		if (FMath::IsNearlyEqual(static_cast<float>(Loc.X), -8190.0f, 30.0f) && Loc.Z > 20.0f && Loc.Z < 180.0f)
		{
			bHasFarRearEndBarrier = true;
		}
	}
	TestFalse(TEXT("Old X = -590 barrier behind Station 0 removed so -X Rear Wing is wide open"), bBlockedBehindSpawn);
	TestTrue(TEXT("Far rear end-cap barrier placed at X = -8190 behind Rear Station B4"), bHasFarRearEndBarrier);

	// 2) Verify all 13 Rear Expansion consoles exist in -X corridor (X < -1000)
	const EMNA_LevelConsoleAction RearActions[] = {
		EMNA_LevelConsoleAction::RunCommercialModerationSelfCheck,
		EMNA_LevelConsoleAction::RearOpenHostAdminCenter,
		EMNA_LevelConsoleAction::RearHostTransferPrivilege,
		EMNA_LevelConsoleAction::SpawnSurroundFivePingShowcase,
		EMNA_LevelConsoleAction::CycleWorldPingStyleThemePreset,
		EMNA_LevelConsoleAction::ClearAllActiveWorldPings,
		EMNA_LevelConsoleAction::GrantReconnectTestGameplayState,
		EMNA_LevelConsoleAction::RearClientDisconnectForSnapshotTest,
		EMNA_LevelConsoleAction::InspectReconnectGameplayState,
		EMNA_LevelConsoleAction::ToggleLocalSpectatorMode,
		EMNA_LevelConsoleAction::HostToggleInGameLateJoinHoldMode,
		EMNA_LevelConsoleAction::HostDeployWaitingSpectatorsNow,
		EMNA_LevelConsoleAction::CycleWeakNetSimulationPreset
	};
	for (EMNA_LevelConsoleAction Act : RearActions)
	{
		AMNA_LevelActionConsole* Found = Builder->FindConsoleByAction(Act);
		TestNotNull(TEXT("Rear expansion console exists"), Found);
		if (Found)
		{
			TestTrue(TEXT("Rear expansion console sits in -X corridor behind Station 0"), Found->GetActorLocation().X < -1000.0f);
		}
	}

	// Spawn Host + Client with Pawns to verify interactive server actions end-to-end
	const FString HostId = TEXT("C1111111111111111111111111111111");
	const FString ClientId = TEXT("D2222222222222222222222222222222");
	const FMNA_SpawnedLevelPlayer Host = ScopedWorld.SpawnLevelPlayer(
		HostId, TEXT("后廊房主"), true, FVector(-1800.0f, 0.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f));
	const FMNA_SpawnedLevelPlayer Client = ScopedWorld.SpawnLevelPlayer(
		ClientId, TEXT("后廊客户端"), true, FVector(-5400.0f, 0.0f, 100.0f), FRotator(0.0f, 180.0f, 0.0f));
	if (!TestTrue(TEXT("Rear Wing Host spawned cleanly"), Host.IsValid(true))) return false;
	if (!TestTrue(TEXT("Rear Wing Client spawned cleanly"), Client.IsValid(true))) return false;

	LobbyState->SetHostStableId_Authority(HostId);
	ScopedWorld.GameState->SetShowcaseNetSimPreset_Authority(EMNA_NetSimPreset::Off);

	// Rear Station B1: Commercial Chat Moderation 6-way live self-check
	bool bModOk = false;
	const FString ModReport = Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::RunCommercialModerationSelfCheck, Host.PC, bModOk);
	TestTrue(TEXT("RunCommercialModerationSelfCheck passes all checks"), bModOk);
	TestTrue(TEXT("RunCommercialModerationSelfCheck reports lexicon count & pass badge"), ModReport.Contains(TEXT("全部通过")));

	// Rear Station B2: Surround 5 Pings + Cooldown Restoration + Live Default Style Theme Cycle + Clear
	const float OriginalPingCooldown = LobbyState->GetWorldPingCooldownSeconds();
	bool bPingOk = false;
	Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::SpawnSurroundFivePingShowcase, Host.PC, bPingOk);
	TestTrue(TEXT("SpawnSurroundFivePingShowcase succeeds for Host"), bPingOk);
	TestEqual(TEXT("5 surround tactical pings active at Rear Station B2"), LobbyState->GetActiveWorldPings().Num(), 5);
	TestNearlyEqual(TEXT("SpawnSurroundFivePingShowcase restores original world ping cooldown"), LobbyState->GetWorldPingCooldownSeconds(), OriginalPingCooldown, 0.001f);

	bool bStyleOk = false;
	Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::CycleWorldPingStyleThemePreset, Host.PC, bStyleOk);
	TestTrue(TEXT("CycleWorldPingStyleThemePreset succeeds for Host"), bStyleOk);
	TestNearlyEqual(
		TEXT("Live WorldPingTypeStyles theme scaled BeaconScale to 1.35x"),
		UMNA_DeveloperSettings::GetActiveConfig().ResolveWorldPingStyle(EMNA_PingType::Location).BeaconScale,
		1.35f,
		0.02f);

	bool bClearOk = false;
	Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::ClearAllActiveWorldPings, Host.PC, bClearOk);
	TestTrue(TEXT("ClearAllActiveWorldPings succeeds for Host"), bClearOk);
	TestEqual(TEXT("ClearAllActiveWorldPings clears all pings"), LobbyState->GetActiveWorldPings().Num(), 0);

	// Rear Station B3: Grant Reconnect Gameplay Snapshot State & Inspect
	bool bGrantOk = false;
	Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::GrantReconnectTestGameplayState, Client.PC, bGrantOk);
	TestTrue(TEXT("GrantReconnectTestGameplayState succeeds"), bGrantOk);
	TestNearlyEqual(TEXT("Client.PS granted +250 Score"), Client.PS->GetScore(), 250.0f, 0.1f);

	bool bInspectOk = false;
	const FString InspectReport = Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::InspectReconnectGameplayState, Client.PC, bInspectOk);
	TestTrue(TEXT("InspectReconnectGameplayState succeeds"), bInspectOk);
	TestTrue(TEXT("InspectReconnectGameplayState reports Gold=1880 and Rifle_DragonLore"),
		InspectReport.Contains(TEXT("1880")) && InspectReport.Contains(TEXT("Rifle_DragonLore")));

	// Rear Station B4: Enforce Host-only phase transition on HostToggleInGameLateJoinHoldMode (MNA-P0-09 / MNA-P2-30)
	TestEqual(TEXT("Initial LobbyPhase is Lobby before B4 console tests"), LobbyState->GetLobbyPhase(), EMNA_LobbyPhase::Lobby);

	bool bUnauthorizedClientToggleOk = true;
	const FString RejectHoldReport = Builder->ExecuteServerConsoleAction(
		EMNA_LevelConsoleAction::HostToggleInGameLateJoinHoldMode, Client.PC, bUnauthorizedClientToggleOk);
	TestFalse(TEXT("Non-host client is REJECTED from mutating LobbyPhase via HostToggleInGameLateJoinHoldMode"), bUnauthorizedClientToggleOk);
	TestEqual(TEXT("LobbyPhase stays Lobby after non-host rejection"), LobbyState->GetLobbyPhase(), EMNA_LobbyPhase::Lobby);
	TestTrue(TEXT("Rejection feedback instructs Host to enable InGame hold first"), RejectHoldReport.Contains(TEXT("仅限房主")));
	TestFalse(TEXT("Client is NOT moved to waiting-deploy spectator on rejection"), Client.LobbyComp->IsWaitingForLateJoinDeploy());
	TestNotNull(TEXT("Client Pawn stays alive on rejection"), Client.PC->GetPawn().Get());

	bool bHostEnableHoldOk = false;
	Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::HostToggleInGameLateJoinHoldMode, Host.PC, bHostEnableHoldOk);
	TestTrue(TEXT("Host enabling HostToggleInGameLateJoinHoldMode succeeds"), bHostEnableHoldOk);
	TestEqual(TEXT("LobbyPhase transitions to InGame after Host enables hold mode"), LobbyState->GetLobbyPhase(), EMNA_LobbyPhase::InGame);

	// Once Host enabled InGame + HoldLateJoinersInSpectator, non-host client may enter spectator hold without altering LobbyPhase
	bool bClientEnterHoldOk = false;
	Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::HostToggleInGameLateJoinHoldMode, Client.PC, bClientEnterHoldOk);
	TestTrue(TEXT("Non-host client enters late-join spectator hold AFTER Host enabled InGame hold mode"), bClientEnterHoldOk);
	TestEqual(TEXT("LobbyPhase remains InGame when client enters hold"), LobbyState->GetLobbyPhase(), EMNA_LobbyPhase::InGame);
	TestTrue(TEXT("Client is now WaitingForLateJoinDeploy"), Client.LobbyComp->IsWaitingForLateJoinDeploy());
	TestNull(TEXT("Client Pawn destroyed while held in spectator box"), Client.PC->GetPawn().Get());

	bool bUnauthorizedDeployOk = true;
	Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::HostDeployWaitingSpectatorsNow, Client.PC, bUnauthorizedDeployOk);
	TestFalse(TEXT("Non-host client cannot deploy waiting spectators"), bUnauthorizedDeployOk);
	TestTrue(TEXT("Client remains WaitingForLateJoinDeploy after unauthorized deploy"), Client.LobbyComp->IsWaitingForLateJoinDeploy());

	bool bDeployOk = false;
	const FString DeployReport = Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::HostDeployWaitingSpectatorsNow, Host.PC, bDeployOk);
	TestTrue(TEXT("HostDeployWaitingSpectatorsNow succeeds for Host"), bDeployOk);
	TestTrue(TEXT("DeployReport confirms 1 waiting spectator deployed"), DeployReport.Contains(TEXT("1 名")));
	TestFalse(TEXT("Client exited spectator hold after Host deploy"), Client.LobbyComp->IsSpectating());
	TestNotNull(TEXT("Client received newly spawned playable Pawn upon Host deploy"), Client.PC->GetPawn().Get());

	// Rear Station B4 Weak-Net Simulation Cycle & NetHealthWidget Adaptive Inner-Card Visibility
	FMNA_ScopedLevelLocalPlayer HostLocalLP(Host.PC);
	FMNA_ScopedLevelLocalPlayer ClientLocalLP(Client.PC);
	if (!TestTrue(TEXT("HostLocalLP attached"), HostLocalLP.IsValid())) return false;
	if (!TestTrue(TEXT("ClientLocalLP attached"), ClientLocalLP.IsValid())) return false;

	UMNA_NetHealthWidget* HostNetHealth = CreateWidget<UMNA_NetHealthWidget>(Host.PC, UMNA_NetHealthWidget::StaticClass());
	UMNA_NetHealthWidget* ClientNetHealth = CreateWidget<UMNA_NetHealthWidget>(Client.PC, UMNA_NetHealthWidget::StaticClass());
	if (!TestNotNull(TEXT("HostNetHealth valid"), HostNetHealth)) return false;
	if (!TestNotNull(TEXT("ClientNetHealth valid"), ClientNetHealth)) return false;

	TSharedRef<SWidget> HostNetHealthSlate = HostNetHealth->TakeWidget();
	TSharedRef<SWidget> ClientNetHealthSlate = ClientNetHealth->TakeWidget();
	Host.ChatCtrl->RegisterNetHealthWidget(HostNetHealth);
	Client.ChatCtrl->RegisterNetHealthWidget(ClientNetHealth);

	TestEqual(TEXT("Showcase Host NetHealthWidget keeps top-level SelfHitTestInvisible"), HostNetHealth->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	TestEqual(TEXT("Showcase Client NetHealthWidget keeps top-level SelfHitTestInvisible"), ClientNetHealth->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
	TestFalse(TEXT("Showcase Host NetHealthWidget inner card starts hidden when Off"), HostNetHealth->IsNetHealthCardVisible());
	TestFalse(TEXT("Showcase Client NetHealthWidget inner card starts hidden when Off"), ClientNetHealth->IsNetHealthCardVisible());

#if DO_ENABLE_NET_TEST
	bool bNetSimOk = false;
	Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::CycleWeakNetSimulationPreset, Host.PC, bNetSimOk);
	TestTrue(TEXT("CycleWeakNetSimulationPreset press 1 succeeds for Host"), bNetSimOk);
	TestEqual(TEXT("Active NetSimPreset advanced to MildJitter"), UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(ScopedWorld.World), EMNA_NetSimPreset::MildJitter);
	TestEqual(TEXT("MildJitter sets NetDriver PktLag = 40ms"), ScopedWorld.MockNetDriver->PacketSimulationSettings.PktLag, 40);
	TestTrue(TEXT("Press 1 reveals Host NetHealthWidget inner card"), HostNetHealth->IsNetHealthCardVisible());
	TestTrue(TEXT("Press 1 reveals Client NetHealthWidget inner card via GameState refresh"), ClientNetHealth->IsNetHealthCardVisible());
	TestEqual(TEXT("MildJitter shows Warning level on Host NetHealthWidget"), HostNetHealth->GetLastSnapshot().HealthLevel, EMNA_NetHealthLevel::Warning);
	TestEqual(TEXT("MildJitter lights 2 amber bars"), HostNetHealth->GetLitSignalBarCount(), 2);
	TestTrue(TEXT("MildJitter shows alert '!' badge"), HostNetHealth->IsAlertBadgeVisible());
	TestTrue(TEXT("MildJitter displays 80 ms metrics"), HostNetHealth->GetDisplayedMetricsText().Contains(TEXT("80 ms")));

	// Press 2 -> HighLatency, Press 3 -> SeverePacketLoss (Critical 1 red bar + 300 ms)
	Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::CycleWeakNetSimulationPreset, Host.PC, bNetSimOk);
	TestTrue(TEXT("CycleWeakNetSimulationPreset press 2 succeeds"), bNetSimOk);
	TestEqual(TEXT("Press 2 sets HighLatency"), UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(ScopedWorld.World), EMNA_NetSimPreset::HighLatency);
	TestEqual(TEXT("HighLatency sets NetDriver PktLag = 90ms"), ScopedWorld.MockNetDriver->PacketSimulationSettings.PktLag, 90);
	TestTrue(TEXT("HighLatency displays 180 ms metrics"), HostNetHealth->GetDisplayedMetricsText().Contains(TEXT("180 ms")));

	Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::CycleWeakNetSimulationPreset, Host.PC, bNetSimOk);
	TestTrue(TEXT("CycleWeakNetSimulationPreset press 3 succeeds"), bNetSimOk);
	TestEqual(TEXT("Press 3 sets SeverePacketLoss"), UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(ScopedWorld.World), EMNA_NetSimPreset::SeverePacketLoss);
	TestEqual(TEXT("SeverePacketLoss sets NetDriver PktLag = 150ms"), ScopedWorld.MockNetDriver->PacketSimulationSettings.PktLag, 150);
	TestEqual(TEXT("SeverePacketLoss sets NetDriver PktLoss = 12%"), ScopedWorld.MockNetDriver->PacketSimulationSettings.PktLoss, 12);
	TestEqual(TEXT("SeverePacketLoss shows Critical level"), HostNetHealth->GetLastSnapshot().HealthLevel, EMNA_NetHealthLevel::Critical);
	TestEqual(TEXT("SeverePacketLoss drops to 1 lit red bar"), HostNetHealth->GetLitSignalBarCount(), 1);
	TestTrue(TEXT("SeverePacketLoss keeps '!' alert badge visible"), HostNetHealth->IsAlertBadgeVisible());
	TestTrue(TEXT("SeverePacketLoss displays 300 ms metrics"), HostNetHealth->GetDisplayedMetricsText().Contains(TEXT("300 ms")));

	// Press 4 -> Off: returns both Host and Client inner cards to hidden automatically while top-level stays SelfHitTestInvisible
	Builder->ExecuteServerConsoleAction(EMNA_LevelConsoleAction::CycleWeakNetSimulationPreset, Host.PC, bNetSimOk);
	TestTrue(TEXT("CycleWeakNetSimulationPreset press 4 succeeds"), bNetSimOk);
	TestEqual(TEXT("Press 4 returns NetSimPreset to Off"), UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(ScopedWorld.World), EMNA_NetSimPreset::Off);
	TestEqual(TEXT("Off clears NetDriver PktLag to 0"), ScopedWorld.MockNetDriver->PacketSimulationSettings.PktLag, 0);
	TestFalse(TEXT("Host NetHealthWidget inner card hides on Off"), HostNetHealth->IsNetHealthCardVisible());
	TestFalse(TEXT("Client NetHealthWidget inner card hides on Off"), ClientNetHealth->IsNetHealthCardVisible());
	TestEqual(TEXT("Host NetHealthWidget top-level stays SelfHitTestInvisible on Off"), HostNetHealth->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);

	// Verify independent widget timer sample entry (RefreshNetHealthNow) wakes inner card without GameState UI push
	UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(ScopedWorld.World, EMNA_NetSimPreset::MildJitter);
	TestFalse(TEXT("Card remains hidden prior to sample poll"), HostNetHealth->IsNetHealthCardVisible());
	HostNetHealth->RefreshNetHealthNow();
	TestTrue(TEXT("HostNetHealth->RefreshNetHealthNow() transitions hidden inner card to visible"), HostNetHealth->IsNetHealthCardVisible());
	TestEqual(TEXT("HostNetHealth->RefreshNetHealthNow() classifies MildJitter as Warning"), HostNetHealth->GetLastSnapshot().HealthLevel, EMNA_NetHealthLevel::Warning);
#endif

	return true;
}

// ============================================================================
// 7. Showcase Security Regression: ServerExecuteConsoleAction Host Auth,
//    Safe Teleport Guards, FeatureConfig Sanitization & Fail-Closed Authority
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ShowcaseSecurityAuthTeleportAndConfigSanitizationTest,
	"MultiNetArch.ShowcaseLevel.SecurityAuthTeleportAndConfigSanitization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ShowcaseSecurityAuthTeleportAndConfigSanitizationTest::RunTest(const FString& Parameters)
{
	FMNA_ScopedLevelConfigOverride ConfigGuard(FMNA_FeatureConfig::MakeDefaultPreset());
	FMNA_ScopedLevelProfileSlot ProfileSlotGuard(TEXT("MNA_LvlSecurityProfile"));
	FMNA_ScopedLevelTestWorld ScopedWorld;
	if (!TestTrue(TEXT("Scoped test world created"), ScopedWorld.IsValid())) return false;

	UMNA_LobbyStateComponent* LobbyState = ScopedWorld.GameState ? ScopedWorld.GameState->GetLobbyStateComponent() : nullptr;
	if (!TestNotNull(TEXT("UMNA_LobbyStateComponent valid"), LobbyState)) return false;

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AMNA_LevelArenaBuilder* Builder = ScopedWorld.World->SpawnActor<AMNA_LevelArenaBuilder>(
		AMNA_LevelArenaBuilder::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
	if (!TestNotNull(TEXT("AMNA_LevelArenaBuilder spawned"), Builder)) return false;
	Builder->BuildShowcaseArena();
	if (!TestTrue(TEXT("ArenaBuilder initialized all 10 station descriptors"), Builder->GetZoneDescriptors().Num() >= ExpectedTotalStationSignboards)) return false;

	const FString HostId = TEXT("E1111111111111111111111111111111");
	const FString ClientId = TEXT("F2222222222222222222222222222222");
	const FMNA_SpawnedLevelPlayer Host = ScopedWorld.SpawnLevelPlayer(
		HostId, TEXT("安全测试房主"), true, FVector(-200.0f, 0.0f, 108.0f), FRotator::ZeroRotator);
	const FMNA_SpawnedLevelPlayer Client = ScopedWorld.SpawnLevelPlayer(
		ClientId, TEXT("安全测试客户端"), true, FVector(-200.0f, 200.0f, 108.0f), FRotator::ZeroRotator);
	if (!TestTrue(TEXT("Security test Host spawned"), Host.IsValid(true))) return false;
	if (!TestTrue(TEXT("Security test Client spawned"), Client.IsValid(true))) return false;

	LobbyState->SetHostStableId_Authority(HostId);

	// ------------------------------------------------------------------------
	// 1. ServerExecuteConsoleAction Validation, Local-Only Block, Distance Guard & Host Auth
	// ------------------------------------------------------------------------
	TestFalse(
		TEXT("ServerExecuteConsoleAction_Validate rejects out-of-range enum"),
		Client.PC->ServerExecuteConsoleAction_Validate(static_cast<EMNA_LevelConsoleAction>(255)));
	TestTrue(
		TEXT("ServerExecuteConsoleAction_Validate accepts valid enum"),
		Client.PC->ServerExecuteConsoleAction_Validate(EMNA_LevelConsoleAction::CycleWorldPingStyleThemePreset));

	// Client-local-only actions MUST be blocked from entering server RPC execution
	Host.PC->ServerExecuteConsoleAction(EMNA_LevelConsoleAction::OpenControlCenterUI);
	TestTrue(TEXT("Client-local-only action rejected by ServerExecuteConsoleAction"), Host.PC->GetLastActionFeedback().Contains(TEXT("安全拦截")));
	ScopedWorld.AdvanceTime(0.6f);

	// (a) CycleWorldPingStyleThemePreset: Client rejected, Host allowed
	const float InitialPingScale = UMNA_DeveloperSettings::GetActiveConfig().ResolveWorldPingStyle(EMNA_PingType::Location).BeaconScale;
	Client.PC->ServerExecuteConsoleAction(EMNA_LevelConsoleAction::CycleWorldPingStyleThemePreset);
	TestTrue(TEXT("Client rejected from CycleWorldPingStyleThemePreset via RPC"), Client.PC->GetLastActionFeedback().Contains(TEXT("仅限房主")));
	TestNearlyEqual(
		TEXT("Global ping style scale unchanged after non-host RPC"),
		UMNA_DeveloperSettings::GetActiveConfig().ResolveWorldPingStyle(EMNA_PingType::Location).BeaconScale,
		InitialPingScale,
		0.001f);

	Host.PC->ServerExecuteConsoleAction(EMNA_LevelConsoleAction::CycleWorldPingStyleThemePreset);
	TestNearlyEqual(
		TEXT("Host CycleWorldPingStyleThemePreset RPC updates global BeaconScale to 1.35x"),
		UMNA_DeveloperSettings::GetActiveConfig().ResolveWorldPingStyle(EMNA_PingType::Location).BeaconScale,
		1.35f,
		0.02f);
	ScopedWorld.AdvanceTime(0.6f);

	// (b) RunSaveGameRoundTripCheck: Client rejected, Host allowed (isolated by ProfileSlotGuard)
	Client.PC->ServerExecuteConsoleAction(EMNA_LevelConsoleAction::RunSaveGameRoundTripCheck);
	TestTrue(TEXT("Client rejected from RunSaveGameRoundTripCheck via RPC"), Client.PC->GetLastActionFeedback().Contains(TEXT("仅限房主")));

	Host.PC->ServerExecuteConsoleAction(EMNA_LevelConsoleAction::RunSaveGameRoundTripCheck);
	TestTrue(TEXT("Host RunSaveGameRoundTripCheck RPC succeeds in isolated slot"), Host.PC->GetLastActionFeedback().Contains(TEXT("双轨存档回环校验通过")));
	ScopedWorld.AdvanceTime(0.6f);

	// (c) HostToggleInGameLateJoinHoldMode: Distance check + Client rejected + Host allowed
	AMNA_LevelActionConsole* HoldConsole = Builder->FindConsoleByAction(EMNA_LevelConsoleAction::HostToggleInGameLateJoinHoldMode);
	if (!TestNotNull(TEXT("HostToggleInGameLateJoinHoldMode console valid"), HoldConsole)) return false;

	// Host is currently at Station 0 (X = -200), far from Rear Station B4 (X = -7200) -> distance guard intercepts
	Host.PC->ServerExecuteConsoleAction(EMNA_LevelConsoleAction::HostToggleInGameLateJoinHoldMode);
	TestTrue(TEXT("Out-of-range non-global console RPC blocked by distance guard"), Host.PC->GetLastActionFeedback().Contains(TEXT("距离校验拦截")));
	TestEqual(TEXT("LobbyPhase unchanged when blocked by distance guard"), LobbyState->GetLobbyPhase(), EMNA_LobbyPhase::Lobby);
	ScopedWorld.AdvanceTime(0.6f);

	// Move both Host and Client beside B4 console to test strict Host authority
	const FVector NearHoldLoc = HoldConsole->GetActorLocation() + FVector(120.0f, 0.0f, 100.0f);
	Host.Pawn->SetActorLocation(NearHoldLoc);
	Client.Pawn->SetActorLocation(NearHoldLoc + FVector(0.0f, 120.0f, 0.0f));

	Client.PC->ServerExecuteConsoleAction(EMNA_LevelConsoleAction::HostToggleInGameLateJoinHoldMode);
	TestTrue(TEXT("Client rejected from HostToggleInGameLateJoinHoldMode RPC"), Client.PC->GetLastActionFeedback().Contains(TEXT("仅限房主")));
	TestEqual(TEXT("LobbyPhase remains Lobby after Client RPC attempt"), LobbyState->GetLobbyPhase(), EMNA_LobbyPhase::Lobby);

	Host.PC->ServerExecuteConsoleAction(EMNA_LevelConsoleAction::HostToggleInGameLateJoinHoldMode);
	TestEqual(TEXT("Host RPC switches LobbyPhase to InGame cleanly"), LobbyState->GetLobbyPhase(), EMNA_LobbyPhase::InGame);
	LobbyState->SetLobbyPhase_Authority(EMNA_LobbyPhase::Lobby);
	ScopedWorld.AdvanceTime(0.6f);

	// (d) ClearAllActiveWorldPings: Client rejected, Host allowed
	AMNA_LevelActionConsole* ClearPingsConsole = Builder->FindConsoleByAction(EMNA_LevelConsoleAction::ClearAllActiveWorldPings);
	if (!TestNotNull(TEXT("ClearAllActiveWorldPings console valid"), ClearPingsConsole)) return false;

	const int32 ActivePingId = LobbyState->AddWorldPing_Authority(
		HostId, TEXT("安全测试房主"), EMNA_PingType::Danger, FVector(-3600.0f, 0.0f, 40.0f));
	TestTrue(TEXT("Test ping created before ClearAllActiveWorldPings check"), ActivePingId > 0);
	TestEqual(TEXT("1 active world ping present"), LobbyState->GetActiveWorldPings().Num(), 1);

	const FVector NearClearLoc = ClearPingsConsole->GetActorLocation() + FVector(120.0f, 0.0f, 100.0f);
	Host.Pawn->SetActorLocation(NearClearLoc);
	Client.Pawn->SetActorLocation(NearClearLoc + FVector(0.0f, 140.0f, 0.0f));

	Client.PC->ServerExecuteConsoleAction(EMNA_LevelConsoleAction::ClearAllActiveWorldPings);
	TestTrue(TEXT("Client rejected from ClearAllActiveWorldPings RPC"), Client.PC->GetLastActionFeedback().Contains(TEXT("仅限房主")));
	TestEqual(TEXT("Active world ping preserved after unauthorized Client RPC"), LobbyState->GetActiveWorldPings().Num(), 1);

	Host.PC->ServerExecuteConsoleAction(EMNA_LevelConsoleAction::ClearAllActiveWorldPings);
	TestEqual(TEXT("Host ClearAllActiveWorldPings RPC clears all active pings"), LobbyState->GetActiveWorldPings().Num(), 0);
	ScopedWorld.AdvanceTime(0.6f);

	// ------------------------------------------------------------------------
	// 2. ServerTeleportToLocation (NaN / Out-of-Bounds / Mandatory Vote Lock) & ServerTeleportToZone
	// ------------------------------------------------------------------------
	Host.Pawn->SetActorLocation(Builder->GetZoneDescriptors()[7].TeleportLandingLocation);
	ScopedWorld.AdvanceTime(0.6f);
	const FVector BeforeTeleportLoc = Host.Pawn->GetActorLocation();

	const double QuietNaN = std::numeric_limits<double>::quiet_NaN();
	const FVector NanLocation(QuietNaN, 0.0, 108.0);
	const FRotator NanRotation(QuietNaN, 0.0, 0.0);
	TestTrue(TEXT("Constructed NaN vector verifies ContainsNaN()"), NanLocation.ContainsNaN());

	TestFalse(TEXT("ServerTeleportToLocation_Validate rejects NaN location"), Host.PC->ServerTeleportToLocation_Validate(NanLocation, FRotator::ZeroRotator, TEXT("NaN")));
	TestFalse(TEXT("ServerTeleportToLocation_Validate rejects NaN rotation"), Host.PC->ServerTeleportToLocation_Validate(FVector::ZeroVector, NanRotation, TEXT("NaNRot")));
	TestFalse(TEXT("ServerTeleportToLocation_Validate rejects ZoneTitle > 128 chars"), Host.PC->ServerTeleportToLocation_Validate(FVector::ZeroVector, FRotator::ZeroRotator, FString::ChrN(160, TEXT('Z'))));

	// Direct _Implementation call with NaN must also be ignored safely
	Host.PC->ServerTeleportToLocation_Implementation(NanLocation, FRotator::ZeroRotator, TEXT("NaNDirect"));
	TestTrue(TEXT("Host Pawn stays put after NaN teleport attempt"), Host.Pawn->GetActorLocation().Equals(BeforeTeleportLoc, 1.0f));

	// Arbitrary non-whitelisted / out-of-bounds coordinates rejected
	const FVector IllegalOutOfBounds(999999.0f, 888888.0f, 5000.0f);
	Host.PC->ServerTeleportToLocation(IllegalOutOfBounds, FRotator::ZeroRotator, TEXT("OutOfBounds"));
	TestTrue(TEXT("Host Pawn stays put after out-of-bounds teleport attempt"), Host.Pawn->GetActorLocation().Equals(BeforeTeleportLoc, 1.0f));
	TestTrue(TEXT("Out-of-bounds teleport feedback reports security block"), Host.PC->GetLastActionFeedback().Contains(TEXT("安全拦截")));

	// Invalid zone indices rejected
	TestFalse(TEXT("ServerTeleportToZone_Validate rejects negative zone index"), Host.PC->ServerTeleportToZone_Validate(-1));
	TestFalse(TEXT("ServerTeleportToZone_Validate rejects zone index >= 64"), Host.PC->ServerTeleportToZone_Validate(64));
	Host.PC->ServerTeleportToZone(42);
	TestTrue(TEXT("Unknown station index 42 does not move Pawn"), Host.Pawn->GetActorLocation().Equals(BeforeTeleportLoc, 1.0f));
	TestTrue(TEXT("Unknown station index feedback reports teleport block"), Host.PC->GetLastActionFeedback().Contains(TEXT("传送拦截")));
	ScopedWorld.AdvanceTime(0.6f);

	// Mandatory Pause Vote Lock blocks BOTH ServerTeleportToZone and ServerTeleportToLocation
	const FVector BeforeVoteTeleportLoc = Host.Pawn->GetActorLocation();
	const bool bLockVoteStarted = LobbyState->StartMandatoryVoteSession_Authority(
		EMNA_VoteType::ReadyCheck,
		TEXT("传送锁屏验证投票"),
		TEXT(""),
		HostId,
		TEXT("安全测试房主"));
	TestTrue(TEXT("Mandatory vote started to verify teleport lock"), bLockVoteStarted);

	Host.PC->ServerTeleportToZone(2);
	TestTrue(TEXT("ServerTeleportToZone blocked during mandatory pause vote"), Host.Pawn->GetActorLocation().Equals(BeforeVoteTeleportLoc, 1.0f));
	TestTrue(TEXT("Mandatory vote teleport block feedback mentions vote lock"), Host.PC->GetLastActionFeedback().Contains(TEXT("强制暂停投票")));

	const FVector ValidStation2Landing = Builder->GetZoneDescriptors()[2].TeleportLandingLocation;
	Host.PC->ServerTeleportToLocation(ValidStation2Landing, FRotator::ZeroRotator, TEXT("Station2DuringVote"));
	TestTrue(TEXT("ServerTeleportToLocation blocked during mandatory pause vote"), Host.Pawn->GetActorLocation().Equals(BeforeVoteTeleportLoc, 1.0f));

	LobbyState->CancelVoteSession_Authority();
	TestFalse(TEXT("Mandatory vote cancelled cleanly"), LobbyState->IsMandatoryVoteActive());
	ScopedWorld.AdvanceTime(0.6f);

	// Legal ServerTeleportToZone moves Pawn cleanly to authoritative Station 2 & Rear Station B3 (Zone 8)
	Host.PC->ServerTeleportToZone(2);
	TestEqual(TEXT("ServerTeleportToZone(2) lands Host Pawn at Station 2"), Builder->ResolveNearestZoneIndex(Host.Pawn->GetActorLocation()), 2);
	TestTrue(
		TEXT("ServerTeleportToZone(2) lands within safe slot radius of Station 2 landing transform"),
		FVector::Dist2D(Host.Pawn->GetActorLocation(), ValidStation2Landing) <= 250.0f);
	ScopedWorld.AdvanceTime(0.6f);

	Host.PC->ServerTeleportToZone(8);
	TestEqual(TEXT("ServerTeleportToZone(8) lands Host Pawn at Rear Station B3"), Builder->ResolveNearestZoneIndex(Host.Pawn->GetActorLocation()), 8);
	ScopedWorld.AdvanceTime(0.6f);

	const FVector ValidStation5Landing = Builder->GetZoneDescriptors()[5].TeleportLandingLocation;
	Host.PC->ServerTeleportToLocation(ValidStation5Landing, FRotator::ZeroRotator, TEXT("Station5"));
	TestEqual(TEXT("Whitelisted ServerTeleportToLocation lands Host Pawn at Station 5"), Builder->ResolveNearestZoneIndex(Host.Pawn->GetActorLocation()), 5);

	// ------------------------------------------------------------------------
	// 3. ServerApplyFeatureConfigOverride Sanitization, Non-Host Rejection & Fail-Closed Guard
	// ------------------------------------------------------------------------
	FMNA_FeatureConfig OversizedWordsCfg = FMNA_FeatureConfig::MakeDefaultPreset();
	for (int32 i = 0; i < 520; ++i)
	{
		OversizedWordsCfg.BlockedProfanityWords.Add(FString::Printf(TEXT("word_%d"), i));
	}
	TestFalse(
		TEXT("ServerApplyFeatureConfigOverride_Validate rejects >512 BlockedProfanityWords"),
		Host.PC->ServerApplyFeatureConfigOverride_Validate(OversizedWordsCfg));

	FMNA_FeatureConfig OversizedStylesCfg = FMNA_FeatureConfig::MakeDefaultPreset();
	OversizedStylesCfg.WorldPingTypeStyles.SetNum(35);
	TestFalse(
		TEXT("ServerApplyFeatureConfigOverride_Validate rejects >32 WorldPingTypeStyles"),
		Host.PC->ServerApplyFeatureConfigOverride_Validate(OversizedStylesCfg));

	// Non-host client rejection must NOT pollute Station 0 console 3D display (MNA-P1-41)
	AMNA_LevelActionConsole* Station0Console = Builder->FindConsoleByAction(EMNA_LevelConsoleAction::OpenControlCenterUI);
	if (!TestNotNull(TEXT("Station 0 OpenControlCenterUI console exists"), Station0Console)) return false;
	const FString ConsoleReportBeforeReject = Station0Console->GetLastExecutionReport();

	FMNA_FeatureConfig ProtectedBaseCfg = FMNA_FeatureConfig::MakeDefaultPreset();
	ProtectedBaseCfg.bEnableHostAuthority = true;
	ProtectedBaseCfg.bRestrictSettingsChangesToHost = true;
	ProtectedBaseCfg.DefaultLobbyMaxPlayers = 8;
	ConfigGuard.Apply(ProtectedBaseCfg);

	FMNA_FeatureConfig ClientMutation = ProtectedBaseCfg;
	ClientMutation.DefaultLobbyMaxPlayers = 42;
	Client.PC->ServerApplyFeatureConfigOverride(ClientMutation);
	TestEqual(TEXT("Non-host ServerApplyFeatureConfigOverride rejected"), UMNA_DeveloperSettings::GetActiveConfig().DefaultLobbyMaxPlayers, 8);
	TestTrue(TEXT("Non-host receives dedicated permission rejection feedback"), Client.PC->GetLastActionFeedback().Contains(TEXT("权限拦截")));
	TestEqual(TEXT("Station 0 3D console text untouched by config rejection"), Station0Console->GetLastExecutionReport(), ConsoleReportBeforeReject);

	// Host submitting extreme / NaN / Infinity / path-traversal / non-sendable channel config gets clamped & sanitized
	ScopedWorld.AdvanceTime(0.6f);
	FMNA_FeatureConfig MalformedCfg = FMNA_FeatureConfig::MakeDefaultPreset();
	MalformedCfg.MaxNicknameLength = 9999;
	MalformedCfg.DefaultNicknamePrefix = TEXT("Chef?Admin=1&Role=#X");
	MalformedCfg.DefaultLobbyMaxPlayers = 999;
	MalformedCfg.ReconnectGracePeriodSeconds = std::numeric_limits<float>::quiet_NaN();
	MalformedCfg.ChatWidgetFadeDelayScale = std::numeric_limits<float>::infinity();
	MalformedCfg.ExternalSensitiveLexiconPath = TEXT("../../Windows/System32/secret.txt");
	MalformedCfg.DefaultGameMapPath = TEXT("C:\\evil\\path?Hack=1");
	MalformedCfg.DefaultChatChannelTag = MNA_Tags::Chat_Channel_System;
	MalformedCfg.BlockedProfanityWords.Reset();
	for (int32 i = 0; i < 200; ++i)
	{
		MalformedCfg.BlockedProfanityWords.Add(FString::Printf(TEXT("badword_%d"), i));
	}
	if (MalformedCfg.WorldPingTypeStyles.Num() > 0)
	{
		MalformedCfg.WorldPingTypeStyles[0].BeaconScale = std::numeric_limits<float>::quiet_NaN();
		MalformedCfg.WorldPingTypeStyles[0].MeshScale = FVector(999.0, -5.0, QuietNaN);
	}

	Host.PC->ServerApplyFeatureConfigOverride(MalformedCfg);
	const FMNA_FeatureConfig& Sanitized = UMNA_DeveloperSettings::GetActiveConfig();
	TestEqual(TEXT("SanitizeFeatureConfig clamps MaxNicknameLength to 64"), Sanitized.MaxNicknameLength, 64);
	TestEqual(TEXT("SanitizeFeatureConfig clamps DefaultLobbyMaxPlayers to 64"), Sanitized.DefaultLobbyMaxPlayers, 64);
	TestFalse(TEXT("SanitizeFeatureConfig strips URL metacharacters from DefaultNicknamePrefix"),
		Sanitized.DefaultNicknamePrefix.Contains(TEXT("?")) || Sanitized.DefaultNicknamePrefix.Contains(TEXT("&")) ||
		Sanitized.DefaultNicknamePrefix.Contains(TEXT("=")) || Sanitized.DefaultNicknamePrefix.Contains(TEXT("#")));
	TestNearlyEqual(TEXT("SanitizeFeatureConfig recovers NaN ReconnectGracePeriodSeconds to 60s"), Sanitized.ReconnectGracePeriodSeconds, 60.0f, 0.01f);
	TestNearlyEqual(TEXT("SanitizeFeatureConfig recovers Inf ChatWidgetFadeDelayScale to 1.0"), Sanitized.ChatWidgetFadeDelayScale, 1.0f, 0.01f);
	TestTrue(TEXT("SanitizeFeatureConfig clears path-traversal ExternalSensitiveLexiconPath"), Sanitized.ExternalSensitiveLexiconPath.IsEmpty());
	TestFalse(TEXT("SanitizeFeatureConfig rejects unsafe DefaultGameMapPath"), Sanitized.DefaultGameMapPath.Contains(TEXT("evil")));
	TestEqual(TEXT("SanitizeFeatureConfig resets non-sendable DefaultChatChannelTag to Global"), Sanitized.DefaultChatChannelTag, FGameplayTag(MNA_Tags::Chat_Channel_Global));
	TestEqual(TEXT("SanitizeFeatureConfig caps BlockedProfanityWords at 128"), Sanitized.BlockedProfanityWords.Num(), 128);
	if (TestTrue(TEXT("Sanitized WorldPingTypeStyles non-empty"), Sanitized.WorldPingTypeStyles.Num() > 0))
	{
		TestNearlyEqual(TEXT("SanitizeFeatureConfig recovers NaN BeaconScale to 1.0"), Sanitized.WorldPingTypeStyles[0].BeaconScale, 1.0f, 0.01f);
		TestTrue(TEXT("SanitizeFeatureConfig recovers NaN MeshScale to OneVector"), Sanitized.WorldPingTypeStyles[0].MeshScale.Equals(FVector::OneVector, 0.01));
	}

	// Fail-Closed verification when LobbyState == nullptr (MNA-P0-03)
	{
		FMNA_ScopedLevelTestWorld::FOptions NoGSOpts;
		NoGSOpts.WorldName = FName(TEXT("MNA_ShowcaseFailClosedNoGSWorld"));
		NoGSOpts.bSpawnGameState = false;
		FMNA_ScopedLevelTestWorld NoGSWorld(NoGSOpts);
		if (!TestTrue(TEXT("No-GameState world created for Fail-Closed check"), NoGSWorld.IsValid())) return false;

		AMNA_LevelPlayerController* RemotePC = NoGSWorld.World->SpawnActor<AMNA_LevelPlayerController>(
			AMNA_LevelPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		AMNA_LevelPlayerController* LocalServerPC = NoGSWorld.World->SpawnActor<AMNA_LevelPlayerController>(
			AMNA_LevelPlayerController::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		if (!TestNotNull(TEXT("RemotePC spawned in NoGS world"), RemotePC)) return false;
		if (!TestNotNull(TEXT("LocalServerPC spawned in NoGS world"), LocalServerPC)) return false;

		FMNA_ScopedLevelLocalPlayer LocalServerLP(LocalServerPC);
		if (!TestTrue(TEXT("LocalServerLP attached"), LocalServerLP.IsValid())) return false;

		FMNA_FeatureConfig FailClosedBase = FMNA_FeatureConfig::MakeDefaultPreset();
		FailClosedBase.bRestrictSettingsChangesToHost = true;
		FailClosedBase.DefaultLobbyMaxPlayers = 12;
		ConfigGuard.Apply(FailClosedBase);

		TestFalse(TEXT("Remote PC denied settings privilege when LobbyState == nullptr (Fail-Closed)"), RemotePC->HasLocalHostSettingsPrivilege());
		TestTrue(TEXT("Local server PC retains settings privilege when LobbyState == nullptr"), LocalServerPC->HasLocalHostSettingsPrivilege());

		FMNA_FeatureConfig FailClosedAttempt = FailClosedBase;
		FailClosedAttempt.DefaultLobbyMaxPlayers = 28;
		RemotePC->ServerApplyFeatureConfigOverride(FailClosedAttempt);
		TestEqual(
			TEXT("Remote PC ServerApplyFeatureConfigOverride rejected when LobbyState == nullptr"),
			UMNA_DeveloperSettings::GetActiveConfig().DefaultLobbyMaxPlayers,
			12);

		LocalServerPC->ServerApplyFeatureConfigOverride(FailClosedAttempt);
		TestEqual(
			TEXT("Local server PC ServerApplyFeatureConfigOverride succeeds when LobbyState == nullptr"),
			UMNA_DeveloperSettings::GetActiveConfig().DefaultLobbyMaxPlayers,
			28);
	}

	return true;
}

// ============================================================================
// 8. Single-End Weak-Net Injection, Multi-PIE EndPlay Isolation, Character MID
//    Cache Reuse & Network-Predicted Sprint Regression (MNA-P1-40/42/44)
// ============================================================================

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMNA_ShowcaseSingleEndWeakNetAndCharacterMidReuseTest,
	"MultiNetArch.ShowcaseLevel.SingleEndWeakNetAndCharacterMidReuse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FMNA_ShowcaseSingleEndWeakNetAndCharacterMidReuseTest::RunTest(const FString& Parameters)
{
	FMNA_ScopedLevelConfigOverride ConfigGuard(FMNA_FeatureConfig::MakeDefaultPreset());

	FMNA_ScopedLevelTestWorld::FOptions ServerOpts;
	ServerOpts.WorldName = FName(TEXT("MNA_ShowcaseServerNetSimWorld"));
	ServerOpts.bSpawnGameState = true;
	ServerOpts.bAttachMockNetDriver = true;
	FMNA_ScopedLevelTestWorld ServerWorld(ServerOpts);
	if (!TestTrue(TEXT("ServerWorld valid"), ServerWorld.IsValid())) return false;
	if (!TestNotNull(TEXT("ServerWorld GameState valid"), ServerWorld.GameState)) return false;
	if (!TestNotNull(TEXT("ServerWorld MockNetDriver valid"), ServerWorld.MockNetDriver)) return false;

	UMNA_LobbyStateComponent* ServerLobby = ServerWorld.GameState->GetLobbyStateComponent();
	if (!TestNotNull(TEXT("ServerWorld LobbyState valid"), ServerLobby)) return false;

	const FString HostId = TEXT("11111111111111111111111111111111");
	const FString ClientId = TEXT("22222222222222222222222222222222");
	const FMNA_SpawnedLevelPlayer Host = ServerWorld.SpawnLevelPlayer(HostId, TEXT("弱网测试房主"), true);
	const FMNA_SpawnedLevelPlayer Client = ServerWorld.SpawnLevelPlayer(ClientId, TEXT("弱网测试客户端"), true);
	if (!TestTrue(TEXT("Weak-net Host spawned"), Host.IsValid(true))) return false;
	if (!TestTrue(TEXT("Weak-net Client spawned"), Client.IsValid(true))) return false;
	ServerLobby->SetHostStableId_Authority(HostId);

	// 1. ServerSetShowcaseNetSimPreset strict Host auth & single-end server injection
	TestFalse(
		TEXT("ServerSetShowcaseNetSimPreset_Validate rejects out-of-range preset"),
		Client.PC->ServerSetShowcaseNetSimPreset_Validate(static_cast<EMNA_NetSimPreset>(99)));

	Client.PC->ServerSetShowcaseNetSimPreset(EMNA_NetSimPreset::SeverePacketLoss);
	TestEqual(TEXT("Non-host cannot mutate ReplicatedNetSimPreset"), ServerWorld.GameState->GetShowcaseNetSimPreset(), EMNA_NetSimPreset::Off);
	TestTrue(TEXT("Non-host receives permission rejection feedback for NetSim RPC"), Client.PC->GetLastActionFeedback().Contains(TEXT("权限拦截")));

	Host.PC->ServerSetShowcaseNetSimPreset(EMNA_NetSimPreset::HighLatency);
	TestEqual(TEXT("Host ServerSetShowcaseNetSimPreset sets ReplicatedNetSimPreset to HighLatency"), ServerWorld.GameState->GetShowcaseNetSimPreset(), EMNA_NetSimPreset::HighLatency);
#if DO_ENABLE_NET_TEST
	TestEqual(TEXT("ServerWorld active NetSimPreset is HighLatency"), UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(ServerWorld.World), EMNA_NetSimPreset::HighLatency);
	TestEqual(TEXT("ServerWorld NetDriver applies single-end HighLatency PktLag = 90ms"), ServerWorld.MockNetDriver->PacketSimulationSettings.PktLag, 90);
	TestEqual(TEXT("ServerWorld NetDriver applies single-end HighLatency PktLoss = 3%"), ServerWorld.MockNetDriver->PacketSimulationSettings.PktLoss, 3);
#endif

	// 2. Client OnRep_ReplicatedNetSimPreset MUST NOT double-stack weak-net injection,
	//    and tearing down a secondary disconnected preview world MUST NOT wipe ServerWorld's config override (MNA-P1-40 / MNA-P1-42)
	FMNA_FeatureConfig SharedServerCfg = FMNA_FeatureConfig::MakeDefaultPreset();
	SharedServerCfg.DefaultLobbyMaxPlayers = 19;
	ServerWorld.GameState->SetShowcaseFeatureConfigOverride_Authority(SharedServerCfg);
	TestEqual(TEXT("ServerWorld shared runtime config override active"), UMNA_DeveloperSettings::GetActiveConfig().DefaultLobbyMaxPlayers, 19);

	{
		FMNA_ScopedLevelTestWorld::FOptions ClientOpts;
		ClientOpts.WorldName = FName(TEXT("MNA_ShowcaseClientOnRepWorld"));
		ClientOpts.bSpawnGameState = true;
		ClientOpts.bAttachMockNetDriver = true;
		FMNA_ScopedLevelTestWorld ClientWorld(ClientOpts);
		if (!TestTrue(TEXT("ClientWorld valid"), ClientWorld.IsValid())) return false;
		if (!TestNotNull(TEXT("ClientWorld GameState valid"), ClientWorld.GameState)) return false;
		if (!TestNotNull(TEXT("ClientWorld MockNetDriver valid"), ClientWorld.MockNetDriver)) return false;

		ClientWorld.GameState->SetDisconnectedStandalonePreview(true);

		FProperty* PresetProp = AMNA_LevelGameState::StaticClass()->FindPropertyByName(TEXT("ReplicatedNetSimPreset"));
		UFunction* OnRepFn = ClientWorld.GameState->FindFunction(TEXT("OnRep_ReplicatedNetSimPreset"));
		if (!TestNotNull(TEXT("AMNA_LevelGameState::ReplicatedNetSimPreset property found"), PresetProp)) return false;
		if (!TestNotNull(TEXT("AMNA_LevelGameState::OnRep_ReplicatedNetSimPreset UFunction found"), OnRepFn)) return false;

		if (FEnumProperty* EnumProp = CastField<FEnumProperty>(PresetProp))
		{
			void* ValuePtr = EnumProp->ContainerPtrToValuePtr<void>(ClientWorld.GameState);
			EnumProp->GetUnderlyingProperty()->SetIntPropertyValue(ValuePtr, static_cast<int64>(EMNA_NetSimPreset::SeverePacketLoss));
		}
		else if (FByteProperty* ByteProp = CastField<FByteProperty>(PresetProp))
		{
			ByteProp->SetPropertyValue_InContainer(ClientWorld.GameState, static_cast<uint8>(EMNA_NetSimPreset::SeverePacketLoss));
		}

		TestEqual(
			TEXT("ClientWorld GameState reflects replicated SeverePacketLoss preset"),
			ClientWorld.GameState->GetShowcaseNetSimPreset(),
			EMNA_NetSimPreset::SeverePacketLoss);

		ClientWorld.GameState->ProcessEvent(OnRepFn, nullptr);

		TestEqual(
			TEXT("OnRep_ReplicatedNetSimPreset does NOT inject weak-net preset onto client WorldSubsystem"),
			UMNA_NetDiagnosticsLibrary::GetActiveNetSimulationPreset(ClientWorld.World),
			EMNA_NetSimPreset::Off);
#if DO_ENABLE_NET_TEST
		TestEqual(TEXT("Client NetDriver PktLag stays 0 after OnRep (no double-RTT stacking)"), ClientWorld.MockNetDriver->PacketSimulationSettings.PktLag, 0);
		TestEqual(TEXT("Client NetDriver PktLagVariance stays 0 after OnRep"), ClientWorld.MockNetDriver->PacketSimulationSettings.PktLagVariance, 0);
		TestEqual(TEXT("Client NetDriver PktLoss stays 0 after OnRep (no compounded packet loss)"), ClientWorld.MockNetDriver->PacketSimulationSettings.PktLoss, 0);
#endif
	}

	TestTrue(TEXT("ServerWorld runtime override survives secondary preview world EndPlay"), UMNA_DeveloperSettings::HasRuntimeConfigOverride());
	TestEqual(TEXT("ServerWorld DefaultLobbyMaxPlayers preserved after secondary world EndPlay"), UMNA_DeveloperSettings::GetActiveConfig().DefaultLobbyMaxPlayers, 19);

	// 3. AMNA_LevelCharacter MID cache reuse across repeated RefreshOverheadBadge / Tick / color changes (MNA-P1-44)
	AMNA_LevelCharacter* Char = Host.Pawn;
	UStaticMeshComponent* BodyMesh = FindStaticMeshComponentByName(Char, TEXT("BodyVisualMesh"));
	UStaticMeshComponent* HeadMesh = FindStaticMeshComponentByName(Char, TEXT("HeadVisualMesh"));
	UStaticMeshComponent* VisorMesh = FindStaticMeshComponentByName(Char, TEXT("VisorVisualMesh"));
	if (!TestNotNull(TEXT("Character BodyVisualMesh found"), BodyMesh)) return false;
	if (!TestNotNull(TEXT("Character HeadVisualMesh found"), HeadMesh)) return false;
	if (!TestNotNull(TEXT("Character VisorVisualMesh found"), VisorMesh)) return false;

	const FLinearColor ColorA(0.18f, 0.72f, 0.96f, 1.0f);
	const FLinearColor ColorB(0.95f, 0.36f, 0.22f, 1.0f);
	Char->SetCharacterAccentColor(ColorA);

	UMaterialInstanceDynamic* InitialBodyMID = Cast<UMaterialInstanceDynamic>(BodyMesh->GetMaterial(0));
	UMaterialInstanceDynamic* InitialHeadMID = Cast<UMaterialInstanceDynamic>(HeadMesh->GetMaterial(0));
	UMaterialInstanceDynamic* InitialVisorMID = Cast<UMaterialInstanceDynamic>(VisorMesh->GetMaterial(0));
	if (!TestNotNull(TEXT("BodyVisualMesh created cached MID"), InitialBodyMID)) return false;
	if (!TestNotNull(TEXT("HeadVisualMesh created cached MID"), InitialHeadMID)) return false;
	if (!TestNotNull(TEXT("VisorVisualMesh created cached MID"), InitialVisorMID)) return false;

	// Repeated ticks and RefreshOverheadBadge calls with identical color MUST reuse all 3 MID instances
	for (int32 Step = 0; Step < 10; ++Step)
	{
		Char->Tick(0.30f);
		Char->RefreshOverheadBadge();
	}
	TestEqual(TEXT("BodyVisualMesh reuses identical MID pointer after repeated ticks & badge refreshes"),
		Cast<UMaterialInstanceDynamic>(BodyMesh->GetMaterial(0)), InitialBodyMID);
	TestEqual(TEXT("HeadVisualMesh reuses identical MID pointer after repeated ticks & badge refreshes"),
		Cast<UMaterialInstanceDynamic>(HeadMesh->GetMaterial(0)), InitialHeadMID);
	TestEqual(TEXT("VisorVisualMesh reuses identical MID pointer after repeated ticks & badge refreshes"),
		Cast<UMaterialInstanceDynamic>(VisorMesh->GetMaterial(0)), InitialVisorMID);

	// Alternating accent colors MUST still reuse the exact same cached MID instances and update vector parameters in place
	for (int32 Step = 0; Step < 10; ++Step)
	{
		Char->SetCharacterAccentColor((Step % 2 == 0) ? ColorB : ColorA);
	}
	Char->SetCharacterAccentColor(ColorB);

	TestEqual(TEXT("BodyVisualMesh reuses identical MID pointer across color updates"),
		Cast<UMaterialInstanceDynamic>(BodyMesh->GetMaterial(0)), InitialBodyMID);
	TestEqual(TEXT("HeadVisualMesh reuses identical MID pointer across color updates"),
		Cast<UMaterialInstanceDynamic>(HeadMesh->GetMaterial(0)), InitialHeadMID);
	TestEqual(TEXT("VisorVisualMesh reuses identical MID pointer across color updates"),
		Cast<UMaterialInstanceDynamic>(VisorMesh->GetMaterial(0)), InitialVisorMID);

	FLinearColor AppliedBodyColor = FLinearColor::Black;
	TestTrue(TEXT("Cached Body MID stores updated 'Color' vector parameter"),
		InitialBodyMID->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Color")), AppliedBodyColor) &&
		AppliedBodyColor.Equals(ColorB, 0.01f));

	// 4. UMNA_LevelCharacterMovementComponent compressed-flag predicted sprint verification (MNA-P1-42)
	UMNA_LevelCharacterMovementComponent* MoveComp = Cast<UMNA_LevelCharacterMovementComponent>(Char->GetCharacterMovement());
	if (!TestNotNull(TEXT("Character uses UMNA_LevelCharacterMovementComponent"), MoveComp)) return false;
	MoveComp->SetMovementMode(MOVE_Walking);
	TestNearlyEqual(TEXT("Default walking speed matches DefaultWalkSpeed"), MoveComp->GetMaxSpeed(), UMNA_LevelCharacterMovementComponent::DefaultWalkSpeed, 0.1f);

	MoveComp->UpdateFromCompressedFlags(FSavedMove_Character::FLAG_Custom_0);
	TestTrue(TEXT("FLAG_Custom_0 activates predicted sprint state"), MoveComp->IsSprinting());
	TestNearlyEqual(TEXT("Predicted sprint speed matches SprintWalkSpeed"), MoveComp->GetMaxSpeed(), UMNA_LevelCharacterMovementComponent::SprintWalkSpeed, 0.1f);

	Char->ForceStopSprinting();
	TestFalse(TEXT("ForceStopSprinting clears predicted sprint state"), MoveComp->IsSprinting());
	TestNearlyEqual(TEXT("Stopping sprint restores DefaultWalkSpeed"), MoveComp->GetMaxSpeed(), UMNA_LevelCharacterMovementComponent::DefaultWalkSpeed, 0.1f);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
