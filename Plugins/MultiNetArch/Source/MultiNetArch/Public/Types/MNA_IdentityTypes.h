// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MNA_IdentityTypes.generated.h"

/**
 * Snapshot of a player's persistent and platform identity across sessions.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_PlayerIdentityData
{
	GENERATED_BODY()

	/** Persistent cross-session player identifier (e.g. SteamID64, EOS ProductUserId, or local permanent GUID) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Identity")
	FString StablePlayerId;

	/** Sanitized display nickname verified by server authority */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Identity")
	FString VerifiedNickname;

	/** Raw platform UniqueNetId string reported by the active OnlineSubsystem */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Identity")
	FString PlatformUniqueNetId;

	/** PIE / Multi-instance index (0 for primary instance) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Identity")
	int32 InstanceIndex = 0;

	/** True once the client identity handshake or platform verification has completed on server */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Identity")
	bool bIsVerified = false;
};
