// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "GameplayTagContainer.h"
#include "MNA_SaveGame.generated.h"

/**
 * Authoritative multiplayer session & roster snapshot that can be embedded in a project's master save
 * or persisted directly to a standalone slot.
 */
USTRUCT(BlueprintType)
struct MULTINETARCH_API FMNA_SessionSaveData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	int32 SaveVersion = 1;

	/** Persistent StablePlayerId of the campaign/session Host */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	FString HostStableId;

	/** Custom room display name */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	FString RoomDisplayName;

	/** Configured max player count for this multiplayer save */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save", meta = (ClampMin = "1", ClampMax = "64"))
	int32 MaxLobbyPlayers = 4;

	/** Gameplay mode tag associated with the session */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save", meta = (Categories = "MNA.Lobby.Mode"))
	FGameplayTag LobbyModeTag;

	/** Whitelisted StablePlayerIds & UniqueNetIds allowed to reconnect to this match */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	TArray<FString> AllowedMatchPlayerIds;

	/** Persistent ban list (StablePlayerIds & UniqueNetIds) rejected during PreLogin */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	TArray<FString> BannedPlayerIds;

	/** Mapping of StablePlayerId -> Last Known Display Nickname (for offline roster display) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	TMap<FString, FString> PlayerLastKnownNicknames;
};

/**
 * MultiNetArch Session & Roster SaveGame container.
 * Follows the same decoupled plugin persistence pattern as UHB_SaveGame, UNI_SaveGame, and UGWM_SaveGame.
 */
UCLASS(BlueprintType)
class MULTINETARCH_API UMNA_SaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentSaveVersion = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	FMNA_SessionSaveData SessionData;
};

/**
 * Per-client local profile preferences persisted automatically (isolated by -MNAInstanceId= / PIE instance).
 * Stores persistent mute/block lists so muted players remain muted across game restarts.
 */
UCLASS(BlueprintType)
class MULTINETARCH_API UMNA_ClientProfileSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentSaveVersion = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	int32 SaveVersion = CurrentSaveVersion;

	/** Persistent set of muted player StablePlayerIds */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	TArray<FString> MutedPlayerStableIds;

	/** Legacy mapping of Muted StablePlayerId -> Last Known Nickname (retained for backwards compatibility) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	TMap<FString, FString> MutedPlayerNicknames;

	/** Authoritative persistent mapping of Muted StablePlayerId -> Last Known Nickname (supports offline /unblock <Nickname>) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	TMap<FString, FString> SavedMutedNicknames;

	/** Override the ClientProfile save slot name for isolated automated testing (sanitized via [A-Za-z0-9_-] whitelist) */
	static void SetTestProfileSlotOverride(const FString& InOverrideSlotName);

	/** Clear any active automated testing slot override */
	static void ClearTestProfileSlotOverride();

	/** Resolve the profile-isolated slot name (e.g. "MNA_ClientProfile" or "MNA_ClientProfile_<8Hex>") */
	UFUNCTION(BlueprintPure, Category = "MNA|Save", meta = (WorldContext = "WorldContextObject"))
	static FString ResolveClientProfileSlotName(const UObject* WorldContextObject);

	/** Load existing or create new client profile save for the calling instance */
	UFUNCTION(BlueprintCallable, Category = "MNA|Save", meta = (WorldContext = "WorldContextObject"))
	static UMNA_ClientProfileSaveGame* LoadOrCreateClientProfile(const UObject* WorldContextObject);

	/** Save the client profile object synchronously to its profile-isolated slot (with .bak backup) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Save", meta = (WorldContext = "WorldContextObject"))
	static bool SaveClientProfile(const UObject* WorldContextObject, UMNA_ClientProfileSaveGame* ProfileSave);

	/** Save the client profile object asynchronously to its profile-isolated slot (with .bak backup) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Save", meta = (WorldContext = "WorldContextObject"))
	static void SaveClientProfileAsync(const UObject* WorldContextObject, UMNA_ClientProfileSaveGame* ProfileSave);

private:
	static FString TestProfileSlotOverride;
};
