// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "MNA_MenuGameMode.generated.h"

class ACameraActor;

/**
 * Menu & Startup GameMode (DefaultPawnClass = nullptr).
 * Automatically routes every joining PlayerController's ViewTarget to a replicated CameraActor tagged with MenuCameraTag
 * (or the first CameraActor / transient replicated fallback CameraActor at PlayerStart) without spawning a physical pawn.
 * For local controllers, configures GameAndUI cursor input directly; remote clients configure local mouse/UI input
 * through their client-side HUD, PlayerController, or menu widget (since AGameModeBase exists on server only).
 */
UCLASS()
class MULTINETARCH_API AMNA_MenuGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AMNA_MenuGameMode();

	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual void StartPlay() override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;

	/** Optional actor tag used to prioritize a specific ACameraActor in the menu level */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MNA|Menu")
	FName MenuCameraActorTag = FName(TEXT("MenuCamera"));

protected:
	ACameraActor* ResolveOrSpawnMenuCamera();
	void SetupMenuCameraForPlayer(APlayerController* PC);

	UPROPERTY(Transient)
	TWeakObjectPtr<ACameraActor> CachedMenuCamera;
};
