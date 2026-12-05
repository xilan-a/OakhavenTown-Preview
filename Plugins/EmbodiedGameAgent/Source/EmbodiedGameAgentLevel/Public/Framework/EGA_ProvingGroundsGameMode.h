// Copyright Cooker Project. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "EGA_ProvingGroundsGameMode.generated.h"

class AEGA_ProvingGroundsBuilder;
class AEGA_SandboxArenaManager;

/**
 * Playable Showcase GameMode for `/EmbodiedGameAgent/Maps/L_EGA_ProvingGrounds`.
 *
 * Responsibilities:
 * 1. Configures `AEGA_ProvingGroundsCharacter`, `AEGA_ProvingGroundsPlayerController`, and `AEGA_LevelDebugHUD`.
 * 2. Guarantees safe solid-floor spawning in `FindPlayerStart_Implementation` via `AEGA_ProvingGroundsBuilder::EnsureFloorAndPlayerStarts()`.
 * 3. Opens an isolated SQLite session (`Saved/EGA/Sessions/ProvingGrounds_Session.db`) on `StartPlay` and binds
 *    `AEGA_ProvingGroundsBuilder` + `AEGA_SandboxArenaManager` across all 5 Exhibition Zones.
 */
UCLASS(BlueprintType, Blueprintable)
class EMBODIEDGAMEAGENTLEVEL_API AEGA_ProvingGroundsGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AEGA_ProvingGroundsGameMode();

	virtual AActor* FindPlayerStart_Implementation(AController* Player, const FString& IncomingName = TEXT("")) override;
	virtual void StartPlay() override;

	/** Relative path under `FPaths::ProjectSavedDir()` for the showcase SQLite WAL working database. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "EmbodiedAgent|Showcase")
	FString ShowcaseSessionRelativeDbPath = TEXT("EGA/Sessions/ProvingGrounds_Session.db");

	/** Ensures `AEGA_ProvingGroundsBuilder` exists in the world (spawning one at origin if absent). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	AEGA_ProvingGroundsBuilder* FindOrSpawnProvingGroundsBuilder();

	/** Ensures `AEGA_SandboxArenaManager` exists in the world (spawning one at origin if absent). */
	UFUNCTION(BlueprintCallable, Category = "EmbodiedAgent|Showcase")
	AEGA_SandboxArenaManager* FindOrSpawnSandboxArenaManager();

private:
	void InitializeShowcaseSessionAndWorld();
};
