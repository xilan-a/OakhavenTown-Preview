// Copyright Cooker Team. All Rights Reserved.

#include "Actors/MNA_MenuGameMode.h"
#include "Components/MNA_LobbyStateComponent.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Camera/CameraActor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"

AMNA_MenuGameMode::AMNA_MenuGameMode()
{
	DefaultPawnClass = nullptr;
	bStartPlayersAsSpectators = false;
}

void AMNA_MenuGameMode::PreLogin(
	const FString& Options,
	const FString& Address,
	const FUniqueNetIdRepl& UniqueId,
	FString& ErrorMessage)
{
	if (!UMNA_LobbyStateComponent::HandleGameModePreLogin(this, Options, Address, UniqueId, ErrorMessage)) return;
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
}

void AMNA_MenuGameMode::StartPlay()
{
	Super::StartPlay();

	if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
	{
		LobbyState->HandleGameModeStartPlay_Authority();
	}

	if (UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (APlayerController* PC = It->Get())
			{
				UMNA_IdentityLibrary::EnableControllerFullTickWhenPaused(PC, true);
				SetupMenuCameraForPlayer(PC);
			}
		}
	}
}

void AMNA_MenuGameMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);

	if (UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this))
	{
		LobbyState->HandleGameModePostLogin_Authority(NewPlayer);
	}

	UMNA_IdentityLibrary::EnableControllerFullTickWhenPaused(NewPlayer, true);
	SetupMenuCameraForPlayer(NewPlayer);
}

void AMNA_MenuGameMode::Logout(AController* Exiting)
{
	UMNA_LobbyStateComponent* LobbyState = UMNA_LobbyStateComponent::Get(this);
	if (LobbyState)
	{
		LobbyState->HandleGameModePreLogout_Authority(Exiting);
	}

	Super::Logout(Exiting);

	if (LobbyState)
	{
		LobbyState->HandleGameModePostLogout_Authority(Exiting);
	}
}

ACameraActor* AMNA_MenuGameMode::ResolveOrSpawnMenuCamera()
{
	if (CachedMenuCamera.IsValid() && !CachedMenuCamera->IsActorBeingDestroyed()) return CachedMenuCamera.Get();

	UWorld* World = GetWorld();
	if (!World) return nullptr;

	// 1. Prefer CameraActor tagged with MenuCameraActorTag
	TArray<AActor*> FoundCameras;
	UGameplayStatics::GetAllActorsOfClass(World, ACameraActor::StaticClass(), FoundCameras);

	ACameraActor* TargetCam = nullptr;
	for (AActor* Actor : FoundCameras)
	{
		if (Actor && !MenuCameraActorTag.IsNone() && Actor->ActorHasTag(MenuCameraActorTag))
		{
			TargetCam = Cast<ACameraActor>(Actor);
			break;
		}
	}
	if (!TargetCam && FoundCameras.Num() > 0)
	{
		TargetCam = Cast<ACameraActor>(FoundCameras[0]);
	}

	// 2. Fallback: Spawn a transient replicated CameraActor at PlayerStart so remote clients also receive a valid ViewTarget
	if (!TargetCam)
	{
		AActor* StartSpot = UGameplayStatics::GetActorOfClass(World, APlayerStart::StaticClass());
		const FVector CamLoc = StartSpot ? (StartSpot->GetActorLocation() + FVector(0.f, 0.f, 120.f)) : FVector(0.f, 0.f, 300.f);
		const FRotator CamRot = StartSpot ? StartSpot->GetActorRotation() : FRotator(-10.f, 0.f, 0.f);

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SpawnParams.ObjectFlags |= RF_Transient;
		TargetCam = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), CamLoc, CamRot, SpawnParams);
		if (TargetCam)
		{
			TargetCam->SetReplicates(true);
			TargetCam->bAlwaysRelevant = true;
		}
	}

	CachedMenuCamera = TargetCam;
	return TargetCam;
}

void AMNA_MenuGameMode::SetupMenuCameraForPlayer(APlayerController* PC)
{
	if (!IsValid(PC)) return;

	// Local controller input & cursor setup (remote clients manage their own local mouse/UI input mode via client HUD/PC/Menu widgets)
	if (PC->IsLocalController())
	{
		PC->SetIgnoreMoveInput(false);
		PC->SetIgnoreLookInput(false);
		PC->SetShowMouseCursor(true);

		FInputModeGameAndUI InputMode;
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(InputMode);
	}

	if (ACameraActor* TargetCam = ResolveOrSpawnMenuCamera())
	{
		if (PC->GetViewTarget() != TargetCam)
		{
			PC->SetViewTarget(TargetCam);
		}
	}
}
