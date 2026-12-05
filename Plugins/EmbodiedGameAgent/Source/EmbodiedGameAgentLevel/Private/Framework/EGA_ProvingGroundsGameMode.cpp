// Copyright Cooker Project. All Rights Reserved.

#include "Framework/EGA_ProvingGroundsGameMode.h"

#include "Actors/EGA_ProvingGroundsBuilder.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/EGA_ProvingGroundsCharacter.h"
#include "Framework/EGA_ProvingGroundsPlayerController.h"
#include "Framework/EGA_SandboxArenaManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Subsystems/EGA_HarnessWorldSubsystem.h"
#include "Subsystems/EGA_MemorySubsystem.h"
#include "UI/EGA_LevelDebugHUD.h"

AEGA_ProvingGroundsGameMode::AEGA_ProvingGroundsGameMode()
{
	DefaultPawnClass = AEGA_ProvingGroundsCharacter::StaticClass();
	PlayerControllerClass = AEGA_ProvingGroundsPlayerController::StaticClass();
	HUDClass = AEGA_LevelDebugHUD::StaticClass();
}

AEGA_ProvingGroundsBuilder* AEGA_ProvingGroundsGameMode::FindOrSpawnProvingGroundsBuilder()
{
	UWorld* WorldPtr = GetWorld();
	if (!WorldPtr) return nullptr;

	for (TActorIterator<AEGA_ProvingGroundsBuilder> It(WorldPtr); It; ++It)
	{
		if (IsValid(*It)) return *It;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return WorldPtr->SpawnActor<AEGA_ProvingGroundsBuilder>(
		AEGA_ProvingGroundsBuilder::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
}

AEGA_SandboxArenaManager* AEGA_ProvingGroundsGameMode::FindOrSpawnSandboxArenaManager()
{
	UWorld* WorldPtr = GetWorld();
	if (!WorldPtr) return nullptr;

	for (TActorIterator<AEGA_SandboxArenaManager> It(WorldPtr); It; ++It)
	{
		if (IsValid(*It)) return *It;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return WorldPtr->SpawnActor<AEGA_SandboxArenaManager>(
		AEGA_SandboxArenaManager::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParams);
}

AActor* AEGA_ProvingGroundsGameMode::FindPlayerStart_Implementation(AController* Player, const FString& IncomingName)
{
	if (AEGA_ProvingGroundsBuilder* Builder = FindOrSpawnProvingGroundsBuilder(); IsValid(Builder))
	{
		Builder->EnsureFloorAndPlayerStarts();
	}
	return Super::FindPlayerStart_Implementation(Player, IncomingName);
}

void AEGA_ProvingGroundsGameMode::InitializeShowcaseSessionAndWorld()
{
	UWorld* WorldPtr = GetWorld();
	if (!WorldPtr) return;

	if (UEGA_MemorySubsystem* MemorySub = UEGA_MemorySubsystem::Get(WorldPtr))
	{
		const FString SessionDbFullPath = FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::ProjectSavedDir(), ShowcaseSessionRelativeDbPath));
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(SessionDbFullPath), true);

		if (MemorySub->IsSessionOpen()) MemorySub->CloseSession();
		IFileManager::Get().Delete(*SessionDbFullPath, false, true, true);
		IFileManager::Get().Delete(*(SessionDbFullPath + TEXT("-wal")), false, true, true);
		IFileManager::Get().Delete(*(SessionDbFullPath + TEXT("-shm")), false, true, true);
		MemorySub->StartIsolatedSession(SessionDbFullPath);
	}

	if (UEGA_HarnessWorldSubsystem* Harness = UEGA_HarnessWorldSubsystem::Get(WorldPtr))
	{
		Harness->ClearAllNPCContextState();
		Harness->SetTelemetrySessionId(TEXT("ProvingGrounds_Showcase"));
	}

	AEGA_ProvingGroundsBuilder* Builder = FindOrSpawnProvingGroundsBuilder();
	if (IsValid(Builder))
	{
		if (!Builder->bHasBuilt) Builder->BuildProvingGrounds();
		else Builder->EnsureLightingAndEnvironment(true);
	}

	AEGA_SandboxArenaManager* Arena = FindOrSpawnSandboxArenaManager();
	if (IsValid(Arena) && IsValid(Builder))
	{
		Arena->BindToProvingGroundsBuilder(Builder);
	}
}

void AEGA_ProvingGroundsGameMode::StartPlay()
{
	InitializeShowcaseSessionAndWorld();
	Super::StartPlay();

	if (AEGA_ProvingGroundsBuilder* Builder = FindOrSpawnProvingGroundsBuilder())
	{
		if (AEGA_SandboxArenaManager* Arena = FindOrSpawnSandboxArenaManager())
		{
			if (Arena->GetBoundProvingGroundsBuilder() != Builder)
			{
				Arena->BindToProvingGroundsBuilder(Builder);
			}
		}
	}
}
