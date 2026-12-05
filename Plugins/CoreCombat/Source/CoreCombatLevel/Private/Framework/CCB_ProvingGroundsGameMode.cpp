// Copyright Cooker Game. All Rights Reserved.

#include "Framework/CCB_ProvingGroundsGameMode.h"
#include "Framework/CCB_ProvingGroundsCharacter.h"
#include "Framework/CCB_ProvingGroundsPlayerController.h"
#include "UI/CCB_LevelDebugHUD.h"
#include "Actors/CCB_ProvingGroundsBuilder.h"
#include "Engine/World.h"
#include "EngineUtils.h"

ACCB_ProvingGroundsGameMode::ACCB_ProvingGroundsGameMode()
{
	DefaultPawnClass = ACCB_ProvingGroundsCharacter::StaticClass();
	PlayerControllerClass = ACCB_ProvingGroundsPlayerController::StaticClass();
	HUDClass = ACCB_LevelDebugHUD::StaticClass();
}

void ACCB_ProvingGroundsGameMode::EnsureProvingGroundsBuilt()
{
	UWorld* World = GetWorld();
	if (!World) return;

	ACCB_ProvingGroundsBuilder* Builder = nullptr;
	for (TActorIterator<ACCB_ProvingGroundsBuilder> It(World); It; ++It)
	{
		if (IsValid(*It))
		{
			Builder = *It;
			break;
		}
	}

	if (!Builder)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Builder = World->SpawnActor<ACCB_ProvingGroundsBuilder>(
			ACCB_ProvingGroundsBuilder::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	}

	if (Builder)
	{
		if (!Builder->bHasBuilt) Builder->BuildProvingGrounds();
		else Builder->EnsureLightingAndEnvironment(true);
	}
}

AActor* ACCB_ProvingGroundsGameMode::FindPlayerStart_Implementation(AController* Player, const FString& IncomingName)
{
	if (UWorld* World = GetWorld())
	{
		ACCB_ProvingGroundsBuilder* Builder = nullptr;
		for (TActorIterator<ACCB_ProvingGroundsBuilder> It(World); It; ++It)
		{
			if (IsValid(*It))
			{
				Builder = *It;
				break;
			}
		}
		if (!Builder)
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Builder = World->SpawnActor<ACCB_ProvingGroundsBuilder>(
				ACCB_ProvingGroundsBuilder::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
		}
		if (Builder) Builder->EnsureFloorAndPlayerStarts();
	}
	return Super::FindPlayerStart_Implementation(Player, IncomingName);
}

void ACCB_ProvingGroundsGameMode::StartPlay()
{
	Super::StartPlay();
	EnsureProvingGroundsBuilt();
}
