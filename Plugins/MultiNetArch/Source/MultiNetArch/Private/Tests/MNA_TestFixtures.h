// Copyright Cooker Team. All Rights Reserved.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Components/MNA_ChatControllerComponent.h"
#include "Components/MNA_ChatStateComponent.h"
#include "Components/MNA_LobbyPlayerComponent.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Engine/DemoNetDriver.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Moderation/MNA_ChatModerationLibrary.h"
#include "SaveGame/MNA_SaveGame.h"
#include "Settings/MNA_ConfigDataAsset.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_NetDiagnosticsLibrary.h"
#include "Subsystems/MNA_NetDiagnosticsWorldSubsystem.h"
#include "Subsystems/MNA_SessionSubsystem.h"

namespace MNA_TestFixtures
{
	/**
	 * RAII guard for runtime FMNA_FeatureConfig / UMNA_ConfigDataAsset overrides.
	 * Never mutates UMNA_DeveloperSettings CDO; always restores defaults on scope exit.
	 */
	struct FMNA_ScopedFeatureConfigOverride
	{
		bool bReloadLexiconOnRestore = false;

		explicit FMNA_ScopedFeatureConfigOverride(bool bInReloadLexiconOnRestore = false)
			: bReloadLexiconOnRestore(bInReloadLexiconOnRestore)
		{
		}

		explicit FMNA_ScopedFeatureConfigOverride(const FMNA_FeatureConfig& InConfig, bool bInReloadLexiconOnRestore = false)
			: bReloadLexiconOnRestore(bInReloadLexiconOnRestore)
		{
			UMNA_DeveloperSettings::SetRuntimeFeatureConfigOverride(InConfig);
		}

		FMNA_ScopedFeatureConfigOverride(const FMNA_ScopedFeatureConfigOverride&) = delete;
		FMNA_ScopedFeatureConfigOverride& operator=(const FMNA_ScopedFeatureConfigOverride&) = delete;

		void Apply(const FMNA_FeatureConfig& InConfig) const
		{
			UMNA_DeveloperSettings::SetRuntimeFeatureConfigOverride(InConfig);
		}

		void ApplyAsset(const UMNA_ConfigDataAsset* InAsset) const
		{
			UMNA_DeveloperSettings::SetRuntimeConfigOverride(InAsset);
		}

		~FMNA_ScopedFeatureConfigOverride()
		{
			UMNA_DeveloperSettings::ClearRuntimeConfigOverride();
			if (bReloadLexiconOnRestore) UMNA_ChatModerationLibrary::ReloadSensitiveLexicon();
		}
	};

	/**
	 * RAII isolated GUID save slot override for UMNA_ClientProfileSaveGame.
	 * Protects developer machine's real ClientProfile slot and removes both slot and _bak on exit.
	 */
	struct FMNA_ScopedClientProfileSlot
	{
		FString SlotName;

		explicit FMNA_ScopedClientProfileSlot(const TCHAR* Prefix = TEXT("MNA_TestProfile"))
		{
			SlotName = FString::Printf(TEXT("%s_%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
			UMNA_ClientProfileSaveGame::SetTestProfileSlotOverride(SlotName);
		}

		FMNA_ScopedClientProfileSlot(const FMNA_ScopedClientProfileSlot&) = delete;
		FMNA_ScopedClientProfileSlot& operator=(const FMNA_ScopedClientProfileSlot&) = delete;

		const FString& GetSlotName() const { return SlotName; }

		~FMNA_ScopedClientProfileSlot()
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
	 * RAII isolated GUID save slot for UMNA_SaveGameSubsystem tests.
	 * Automatically deletes primary and _bak files on exit.
	 */
	struct FMNA_ScopedSaveSlot
	{
		FString SlotName;

		explicit FMNA_ScopedSaveSlot(const TCHAR* Prefix = TEXT("MNA_TestSave"))
		{
			SlotName = FString::Printf(TEXT("%s_%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
		}

		FMNA_ScopedSaveSlot(const FMNA_ScopedSaveSlot&) = delete;
		FMNA_ScopedSaveSlot& operator=(const FMNA_ScopedSaveSlot&) = delete;

		const FString& GetSlotName() const { return SlotName; }

		~FMNA_ScopedSaveSlot()
		{
			if (!SlotName.IsEmpty())
			{
				UGameplayStatics::DeleteGameInSlot(SlotName, 0);
				UGameplayStatics::DeleteGameInSlot(SlotName + TEXT("_bak"), 0);
			}
		}
	};

	/**
	 * RAII temporary file under FPaths::ProjectSavedDir(), deleted unconditionally on scope exit.
	 */
	struct FMNA_ScopedTempFile
	{
		FString FilePath;

		explicit FMNA_ScopedTempFile(const TCHAR* Prefix = TEXT("MNA_TestTemp"), const TCHAR* Extension = TEXT(".txt"))
		{
			const FString FileName = FString::Printf(TEXT("%s_%s%s"), Prefix, *FGuid::NewGuid().ToString(EGuidFormats::Digits), Extension);
			FilePath = FPaths::Combine(FPaths::ProjectSavedDir(), FileName);
		}

		FMNA_ScopedTempFile(const FMNA_ScopedTempFile&) = delete;
		FMNA_ScopedTempFile& operator=(const FMNA_ScopedTempFile&) = delete;

		const FString& GetFilePath() const { return FilePath; }

		bool WriteUtf8(const FString& Content) const
		{
			if (FilePath.IsEmpty()) return false;
			return FFileHelper::SaveStringToFile(Content, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}

		~FMNA_ScopedTempFile()
		{
			if (!FilePath.IsEmpty()) IFileManager::Get().Delete(*FilePath, false, true, true);
		}
	};

	/**
	 * RAII backup and restore for a single GConfig INI key (e.g. GGameUserSettingsIni).
	 */
	struct FMNA_ScopedIniValueBackup
	{
		FString Section;
		FString Key;
		FString IniFile;
		FString OriginalValue;
		bool bHadOriginalValue = false;

		FMNA_ScopedIniValueBackup(const FString& InSection, const FString& InKey, const FString& InIniFile)
			: Section(InSection)
			, Key(InKey)
			, IniFile(InIniFile)
		{
			if (!GConfig) return;
			bHadOriginalValue = GConfig->GetString(*Section, *Key, OriginalValue, IniFile);
		}

		FMNA_ScopedIniValueBackup(const FMNA_ScopedIniValueBackup&) = delete;
		FMNA_ScopedIniValueBackup& operator=(const FMNA_ScopedIniValueBackup&) = delete;

		~FMNA_ScopedIniValueBackup()
		{
			if (!GConfig) return;
			if (bHadOriginalValue) GConfig->SetString(*Section, *Key, *OriginalValue, IniFile);
			else GConfig->RemoveKey(*Section, *Key, IniFile);
			GConfig->Flush(false, IniFile);
		}
	};

	/**
	 * RAII transient ULocalPlayer attachment to an APlayerController for headless local UI & input tests.
	 */
	struct FMNA_ScopedLocalPlayer
	{
		TWeakObjectPtr<APlayerController> PC;
		ULocalPlayer* LocalPlayer = nullptr;

		explicit FMNA_ScopedLocalPlayer(APlayerController* InPC)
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

		FMNA_ScopedLocalPlayer(const FMNA_ScopedLocalPlayer&) = delete;
		FMNA_ScopedLocalPlayer& operator=(const FMNA_ScopedLocalPlayer&) = delete;

		bool IsValid() const { return LocalPlayer != nullptr; }

		~FMNA_ScopedLocalPlayer()
		{
			if (!LocalPlayer) return;
			LocalPlayer->PlayerController = nullptr;
			if (APlayerController* Controller = PC.Get()) Controller->Player = nullptr;
			LocalPlayer->RemoveFromRoot();
			LocalPlayer->MarkAsGarbage();
			LocalPlayer = nullptr;
		}
	};

	struct FMNA_SpawnedTestPlayer
	{
		APlayerController* PC = nullptr;
		APlayerState* PS = nullptr;
		UMNA_PlayerIdentityComponent* IdentityComp = nullptr;
		UMNA_LobbyPlayerComponent* LobbyPlayerComp = nullptr;
		UMNA_ChatControllerComponent* ChatCtrl = nullptr;
		ADefaultPawn* Pawn = nullptr;

		bool IsValid() const
		{
			return PC != nullptr && PS != nullptr && IdentityComp != nullptr && LobbyPlayerComp != nullptr && ChatCtrl != nullptr;
		}
	};

	/**
	 * Unified RAII transient UWorld + UGameInstance + FWorldContext fixture for MultiNetArch automation tests.
	 * Uses UGameInstance::InitializeStandalone so GameInstance->GetWorld() and all GameInstanceSubsystems
	 * (including UMNA_SessionSubsystem::GetWorld()) resolve cleanly, and guarantees safe teardown of
	 * weak-net presets, mock NetDriver, GameInstance, World, and FWorldContext.
	 */
	struct FMNA_ScopedTestWorld
	{
		struct FOptions
		{
			FName WorldName = FName(TEXT("MNA_ScopedTestWorld"));
			bool bSpawnGameState = true;
			bool bAddLobbyState = true;
			bool bAddChatState = true;
			bool bAttachMockNetDriver = false;
		};

		UGameInstance* GameInstance = nullptr;
		UWorld* World = nullptr;
		AGameStateBase* GameState = nullptr;
		UMNA_LobbyStateComponent* LobbyState = nullptr;
		UMNA_ChatStateComponent* ChatState = nullptr;
		UNetDriver* MockNetDriver = nullptr;

		explicit FMNA_ScopedTestWorld(const FOptions& Options = FOptions())
		{
			if (!GEngine) return;

			GameInstance = NewObject<UGameInstance>(GEngine);
			if (!GameInstance) return;
			GameInstance->AddToRoot();

			const FName SafeWorldName = Options.WorldName.IsNone()
				? FName(TEXT("MNA_ScopedTestWorld"))
				: Options.WorldName;
			GameInstance->InitializeStandalone(SafeWorldName);
			World = GameInstance->GetWorld();
			if (!World) return;

			FURL URL;
			World->InitializeActorsForPlay(URL);
			World->BeginPlay();

			if (Options.bAttachMockNetDriver) AttachMockNetDriver();

			if (!Options.bSpawnGameState) return;

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			GameState = World->SpawnActor<AGameStateBase>(AGameStateBase::StaticClass(), FTransform::Identity, SpawnParams);
			if (!GameState) return;
			World->SetGameState(GameState);

			if (Options.bAddLobbyState)
			{
				LobbyState = NewObject<UMNA_LobbyStateComponent>(GameState);
				GameState->AddOwnedComponent(LobbyState);
				LobbyState->RegisterComponent();
			}

			if (Options.bAddChatState)
			{
				ChatState = NewObject<UMNA_ChatStateComponent>(GameState);
				GameState->AddOwnedComponent(ChatState);
				ChatState->RegisterComponent();
			}
		}

		FMNA_ScopedTestWorld(const FMNA_ScopedTestWorld&) = delete;
		FMNA_ScopedTestWorld& operator=(const FMNA_ScopedTestWorld&) = delete;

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
			if (World && MockNetDriver && World->GetNetDriver() == MockNetDriver)
			{
				World->SetNetDriver(nullptr);
			}
			MockNetDriver = nullptr;
		}

		UMNA_SessionSubsystem* GetSessionSubsystem() const
		{
			return GameInstance ? GameInstance->GetSubsystem<UMNA_SessionSubsystem>() : nullptr;
		}

		FMNA_SpawnedTestPlayer SpawnConnectedPlayer(
			const FString& StableId,
			const FString& Nickname,
			bool bSpawnPawn = false,
			const FVector& SpawnLoc = FVector(300.f, 200.f, 120.f),
			bool bVerifyIdentity = false) const
		{
			FMNA_SpawnedTestPlayer Out;
			if (!World || !GameState) return Out;

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

			Out.PC = World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform(SpawnLoc), SpawnParams);
			Out.PS = World->SpawnActor<APlayerState>(APlayerState::StaticClass(), FTransform::Identity, SpawnParams);
			if (!Out.PC || !Out.PS) return Out;

			Out.PS->SetPlayerName(Nickname);
			Out.PS->SetOwner(Out.PC);
			Out.PC->PlayerState = Out.PS;

			Out.IdentityComp = NewObject<UMNA_PlayerIdentityComponent>(Out.PS);
			Out.PS->AddOwnedComponent(Out.IdentityComp);
			Out.IdentityComp->RegisterComponent();
			Out.IdentityComp->SetStablePlayerId_Authority(StableId);
			if (bVerifyIdentity) Out.IdentityComp->ApplyClientIdentity_Authority(StableId, Nickname);

			Out.LobbyPlayerComp = NewObject<UMNA_LobbyPlayerComponent>(Out.PS);
			Out.PS->AddOwnedComponent(Out.LobbyPlayerComp);
			Out.LobbyPlayerComp->RegisterComponent();

			Out.ChatCtrl = NewObject<UMNA_ChatControllerComponent>(Out.PC);
			Out.PC->AddOwnedComponent(Out.ChatCtrl);
			Out.ChatCtrl->RegisterComponent();

			if (bSpawnPawn)
			{
				Out.Pawn = World->SpawnActor<ADefaultPawn>(ADefaultPawn::StaticClass(), FTransform(SpawnLoc), SpawnParams);
				if (Out.Pawn) Out.PC->Possess(Out.Pawn);
			}

			GameState->AddPlayerState(Out.PS);
			return Out;
		}

		~FMNA_ScopedTestWorld()
		{
			if (World)
			{
				UMNA_NetDiagnosticsLibrary::ApplyNetSimulationPreset(World, EMNA_NetSimPreset::Off);
				if (UMNA_NetDiagnosticsWorldSubsystem* DiagSub = UMNA_NetDiagnosticsWorldSubsystem::Get(World))
				{
					DiagSub->ResetNetSimulation();
				}
				DetachMockNetDriver();
			}

			// Shut down GameInstance & its subsystems while World/WorldContext are still valid;
			// UGameInstance::Shutdown() deinitializes GameInstanceSubsystems and clears WorldContext.
			if (GameInstance)
			{
				GameInstance->Shutdown();
			}

			if (World)
			{
				World->DestroyWorld(false);
				if (GEngine) GEngine->DestroyWorldContext(World);
				World = nullptr;
			}

			if (GameInstance)
			{
				GameInstance->RemoveFromRoot();
				GameInstance = nullptr;
			}
		}
	};

	/** Append a Unicode codepoint (including supplementary-plane UTF-16 surrogate pairs) to Out */
	inline void AppendUtf32Codepoint(FString& Out, uint32 Cp)
	{
		if (Cp <= 0xFFFFu)
		{
			Out.AppendChar(static_cast<TCHAR>(Cp));
			return;
		}
		const uint32 U = Cp - 0x10000u;
		Out.AppendChar(static_cast<TCHAR>(0xD800u + (U >> 10)));
		Out.AppendChar(static_cast<TCHAR>(0xDC00u + (U & 0x3FFu)));
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
