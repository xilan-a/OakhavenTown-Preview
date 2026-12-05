// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "MNA_PlayerIdentityInterface.generated.h"

class AController;
class APlayerController;
class APawn;
struct FMNA_ReconnectPlayerSnapshot;

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UMNA_PlayerIdentityInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * Decoupled port interface implemented by custom APlayerState / APawn / AGameModeBase classes
 * to expose persistent identity and optional disconnect/reconnect gameplay state snapshot hooks.
 */
class MULTINETARCH_API IMNA_PlayerIdentityInterface
{
	GENERATED_BODY()

public:
	virtual FString GetMNAStablePlayerId() const = 0;
	virtual void SetMNAStablePlayerId_Authority(const FString& InId) = 0;

	/** Server-only hook called right before ExitingController/PlayerState destruction during ReconnectGrace preservation */
	virtual void CaptureMNAReconnectSnapshot_Authority(
		AController* ExitingController,
		APawn* PreservedPawn,
		FMNA_ReconnectPlayerSnapshot& InOutSnapshot) {}

	/** Server-only hook called when ReconnectedPC/PlayerState re-possesses RestoredPawn within ReconnectGrace */
	virtual void RestoreMNAReconnectSnapshot_Authority(
		APlayerController* ReconnectedPC,
		APawn* RestoredPawn,
		const FMNA_ReconnectPlayerSnapshot& Snapshot) {}
};
