// Copyright Cooker Team. All Rights Reserved.

#include "Framework/MNA_LevelGameMode.h"
#include "Framework/MNA_LevelCharacter.h"
#include "Framework/MNA_LevelGameState.h"
#include "Framework/MNA_LevelPlayerController.h"
#include "Framework/MNA_LevelPlayerState.h"
#include "Framework/MNA_LevelShowcaseSubsystem.h"
#include "Actors/MNA_LevelArenaBuilder.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Components/MNA_PlayerIdentityComponent.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Subsystems/MNA_SessionSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"

AMNA_LevelGameMode::AMNA_LevelGameMode()
{
	DefaultPawnClass = AMNA_LevelCharacter::StaticClass();
	PlayerControllerClass = AMNA_LevelPlayerController::StaticClass();
	PlayerStateClass = AMNA_LevelPlayerState::StaticClass();
	GameStateClass = AMNA_LevelGameState::StaticClass();
	bPauseable = true;
}

void AMNA_LevelGameMode::EnsureArenaBuilt()
{
	UWorld* World = GetWorld();
	if (!World) return;

	AMNA_LevelArenaBuilder* Builder = AMNA_LevelArenaBuilder::Get(World);
	if (!Builder)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Builder = World->SpawnActor<AMNA_LevelArenaBuilder>(
			AMNA_LevelArenaBuilder::StaticClass(),
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			SpawnParams);
	}
	if (!Builder) return;

	int32 ExistingConsoles = 0;
	for (TActorIterator<AMNA_LevelActionConsole> It(World); It; ++It)
	{
		if (IsValid(*It)) ++ExistingConsoles;
	}

	const bool bMissingRearWing = (Builder->FindConsoleByAction(EMNA_LevelConsoleAction::GrantReconnectTestGameplayState) == nullptr);
	if (ExistingConsoles < AMNA_LevelArenaBuilder::ExpectedArenaConsoleCount || bMissingRearWing)
	{
		Builder->BuildShowcaseArena();
	}
	else
	{
		Builder->EnsureArenaLighting();
	}
}

int32 AMNA_LevelGameMode::ResolveActiveListenPort() const
{
	const UWorld* World = GetWorld();
	if (World && World->URL.Port > 0) return World->URL.Port;
	if (World && World->WorldType == EWorldType::PIE) return 17777;
	return 7777;
}

void AMNA_LevelGameMode::ApplyPersistentSlotColorToPawn(AController* Controller, APawn* Pawn)
{
	AMNA_LevelCharacter* LevelChar = Cast<AMNA_LevelCharacter>(Pawn);
	if (!LevelChar || !Controller) return;

	int32 SlotIdx = 0;
	if (AMNA_LevelPlayerState* LevelPS = Controller->GetPlayerState<AMNA_LevelPlayerState>())
	{
		if (LevelPS->GetShowcaseColorSlotIndex() == INDEX_NONE)
		{
			LevelPS->SetShowcaseColorSlotIndex_Authority(FMath::Max(0, NextSpawnSlotCounter - 1) % 4);
		}
		SlotIdx = LevelPS->GetShowcaseColorSlotIndex();
	}
	else
	{
		SlotIdx = FMath::Max(0, NextSpawnSlotCounter - 1) % 4;
	}

	LevelChar->SetCharacterAccentColor(AMNA_LevelPlayerState::GetPaletteColorForSlot(SlotIdx));
}

void AMNA_LevelGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	bStartedAsDisconnectedPreview = UGameplayStatics::HasOption(Options, TEXT("MNADisconnected"));
	bDisconnectedFromRearSnapshotStation = UGameplayStatics::HasOption(Options, TEXT("MNARearSnap"));
	DisconnectedPreviewSavedPort = UGameplayStatics::GetIntOption(Options, TEXT("MNAPort"), 0);
	DisconnectedPreviewPIEInstance = UGameplayStatics::GetIntOption(Options, TEXT("MNAInst"), -1);
	DisconnectedPreviewSavedHost = UMNA_LevelShowcaseSubsystem::SanitizeEndpointHost(
		UGameplayStatics::ParseOption(Options, TEXT("MNAHost")));

	EnsureArenaBuilt();
}

void AMNA_LevelGameMode::PreLogin(
	const FString& Options,
	const FString& Address,
	const FUniqueNetIdRepl& UniqueId,
	FString& ErrorMessage)
{
	if (!UMNA_LobbyStateComponent::HandleGameModePreLogin(this, Options, Address, UniqueId, ErrorMessage)) return;
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
}

FString AMNA_LevelGameMode::InitNewPlayer(
	APlayerController* NewPlayerController,
	const FUniqueNetIdRepl& UniqueId,
	const FString& Options,
	const FString& Portal)
{
	const FString ErrorMsg = Super::InitNewPlayer(NewPlayerController, UniqueId, Options, Portal);

	if (NewPlayerController && NewPlayerController->PlayerState)
	{
		const FString UrlStableId = UGameplayStatics::ParseOption(Options, TEXT("StableId")).TrimStartAndEnd();
		const FString UrlToken = UGameplayStatics::ParseOption(Options, TEXT("MNAToken")).TrimStartAndEnd();
		if (!UrlStableId.IsEmpty())
		{
			const UMNA_SessionSubsystem* SessionSub = UMNA_SessionSubsystem::Get(this);
			const bool bServerTokenVerified = (SessionSub != nullptr &&
				!UrlToken.IsEmpty() &&
				SessionSub->VerifyReconnectToken_Authority(UrlStableId, UrlToken));
			const bool bTokenRequired = UMNA_DeveloperSettings::GetActiveConfig().bEnableReconnectTokenVerification;

			if (UMNA_PlayerIdentityComponent* IdComp = UMNA_PlayerIdentityComponent::FindPlayerIdentityComponent(NewPlayerController->PlayerState))
			{
				if (bServerTokenVerified)
				{
					IdComp->SetPreLoginVerifiedIdentity_Authority(UrlStableId);
				}
				else if (!bTokenRequired && UMNA_IdentityLibrary::IsValidHexGuid32(UrlStableId))
				{
					IdComp->SetStablePlayerId_Authority(UrlStableId);
				}
			}
		}
	}

	return ErrorMsg;
}

AActor* AMNA_LevelGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	EnsureArenaBuilt();

	UWorld* World = GetWorld();
	if (World)
	{
		TArray<APlayerStart*> Starts;
		for (TActorIterator<APlayerStart> It(World); It; ++It)
		{
			if (IsValid(*It)) Starts.Add(*It);
		}
		if (Starts.Num() > 0)
		{
			Starts.Sort([](const APlayerStart& A, const APlayerStart& B)
			{
				return A.GetActorLocation().Y < B.GetActorLocation().Y;
			});

			int32 ChosenIdx = 0;
			if (Player)
			{
				if (AMNA_LevelPlayerState* LevelPS = Player->GetPlayerState<AMNA_LevelPlayerState>())
				{
					if (LevelPS->GetShowcaseColorSlotIndex() != INDEX_NONE)
					{
						ChosenIdx = LevelPS->GetShowcaseColorSlotIndex() % Starts.Num();
						return Starts[ChosenIdx];
					}
					const int32 AssignedSlot = NextSpawnSlotCounter++;
					LevelPS->SetShowcaseColorSlotIndex_Authority(AssignedSlot % 4);
					ChosenIdx = AssignedSlot % Starts.Num();
					return Starts[ChosenIdx];
				}
			}
			ChosenIdx = (NextSpawnSlotCounter++) % Starts.Num();
			return Starts[ChosenIdx];
		}
	}

	return Super::ChoosePlayerStart_Implementation(Player);
}

void AMNA_LevelGameMode::StartPlay()
{
	EnsureArenaBuilt();

	if (AMNA_LevelGameState* LevelGS = GetGameState<AMNA_LevelGameState>())
	{
		LevelGS->SetDisconnectedStandalonePreview(bStartedAsDisconnectedPreview);
		LevelGS->SetReplicatedServerListenPort_Authority(ResolveActiveListenPort());
	}

	Super::StartPlay();

	if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
	{
		LobbyState->SetUseInPlaceMatchTransition_Authority(true);
		LobbyState->HandleGameModeStartPlay_Authority();
		LobbyState->SetLobbyPhase_Authority(EMNA_LobbyPhase::Lobby);
		if (LobbyState->GetRoomDisplayName().IsEmpty())
		{
			LobbyState->SetRoomDisplayName_Authority(TEXT("MNA 多窗口真实联机实操走廊"));
		}
	}
}

void AMNA_LevelGameMode::SetPlayerDefaults(APawn* PlayerPawn)
{
	Super::SetPlayerDefaults(PlayerPawn);
	if (!PlayerPawn) return;
	ApplyPersistentSlotColorToPawn(PlayerPawn->GetController(), PlayerPawn);
}

void AMNA_LevelGameMode::PostLogin(APlayerController* NewPlayer)
{
	if (NewPlayer)
	{
		UMNA_IdentityLibrary::EnableControllerFullTickWhenPaused(NewPlayer, true);
	}

	Super::PostLogin(NewPlayer);

	const int32 ActivePort = ResolveActiveListenPort();
	if (AMNA_LevelGameState* LevelGS = GetGameState<AMNA_LevelGameState>())
	{
		LevelGS->SetDisconnectedStandalonePreview(bStartedAsDisconnectedPreview);
		LevelGS->SetReplicatedServerListenPort_Authority(ActivePort);
	}

	// Ensure persistent slot accent color is applied on freshly spawned characters
	if (NewPlayer && NewPlayer->GetPawn())
	{
		ApplyPersistentSlotColorToPawn(NewPlayer, NewPlayer->GetPawn());
	}

	if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
	{
		LobbyState->HandleGameModePostLogin_Authority(NewPlayer);
	}

	if (AMNA_LevelPlayerController* LevelPC = Cast<AMNA_LevelPlayerController>(NewPlayer))
	{
		if (bStartedAsDisconnectedPreview)
		{
			LevelPC->ConfigureDisconnectedStandaloneState(
				DisconnectedPreviewSavedPort,
				DisconnectedPreviewPIEInstance,
				DisconnectedPreviewSavedHost);
			const FVector PreviewLoc = bDisconnectedFromRearSnapshotStation
				? FVector(-5040.0f, 0.0f, 108.0f)
				: FVector(5000.0f, 0.0f, 108.0f);
			const FRotator PreviewRot = bDisconnectedFromRearSnapshotStation
				? FRotator(0.0f, 180.0f, 0.0f)
				: FRotator(0.0f, 0.0f, 0.0f);
			if (APawn* StandalonePawn = LevelPC->GetPawn())
			{
				if (!StandalonePawn->TeleportTo(PreviewLoc, PreviewRot, false, false))
				{
					StandalonePawn->TeleportTo(PreviewLoc + FVector(0.0f, 0.0f, 24.0f), PreviewRot, false, false);
				}
			}
			LevelPC->SetControlRotation(PreviewRot);
		}
		else
		{
			LevelPC->ClientRememberServerEndpoint(ActivePort);
		}
	}
}

void AMNA_LevelGameMode::Logout(AController* Exiting)
{
	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	if (LobbyState) LobbyState->HandleGameModePreLogout_Authority(Exiting);

	Super::Logout(Exiting);

	if (LobbyState) LobbyState->HandleGameModePostLogout_Authority(Exiting);
}
