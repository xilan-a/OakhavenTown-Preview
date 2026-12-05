// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "MNA_LevelGameMode.generated.h"

/**
 * MultiNetArch 10-Station Bidirectional Guided Playtest Hall GameMode.
 * Configures default classes, routes PreLogin / InitNewPlayer / StartPlay / PostLogin / Logout through MultiNetArch,
 * preserves persistent player slot accent colors across respawns, replicates the Listen Server port for [F6] reconnect,
 * and ensures AMNA_LevelArenaBuilder + 4 color-coded PlayerStarts exist before spawn.
 */
UCLASS()
class MULTINETARCHLEVEL_API AMNA_LevelGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AMNA_LevelGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;
	virtual void StartPlay() override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void SetPlayerDefaults(APawn* PlayerPawn) override;
	virtual void Logout(AController* Exiting) override;

protected:
	virtual FString InitNewPlayer(APlayerController* NewPlayerController, const FUniqueNetIdRepl& UniqueId, const FString& Options, const FString& Portal = TEXT("")) override;

private:
	void EnsureArenaBuilt();
	int32 ResolveActiveListenPort() const;
	void ApplyPersistentSlotColorToPawn(AController* Controller, APawn* Pawn);

	int32 NextSpawnSlotCounter = 0;
	bool bStartedAsDisconnectedPreview = false;
	bool bDisconnectedFromRearSnapshotStation = false;
	int32 DisconnectedPreviewSavedPort = 0;
	int32 DisconnectedPreviewPIEInstance = -1;
	FString DisconnectedPreviewSavedHost;
};
