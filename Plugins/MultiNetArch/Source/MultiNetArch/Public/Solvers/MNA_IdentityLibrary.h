// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "MNA_IdentityLibrary.generated.h"

class APlayerState;
class AController;
class APlayerController;

/**
 * Unified Persistent Player Identity stateless solver library.
 * Resolves cross-session StablePlayerId across OnlineSubsystems (Steam/EOS/Null),
 * UMNA_PlayerIdentityComponent, and local permanent GUID storage.
 */
UCLASS()
class MULTINETARCH_API UMNA_IdentityLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Resolve a player's persistent cross-session ID from APlayerState.
	 * Priority:
	 * 1. UMNA_PlayerIdentityComponent::GetStablePlayerId() (or IMNA_PlayerIdentityInterface)
	 * 2. PlayerState->GetUniqueId() (excluding volatile OnlineSubsystemNull IDs when component ID exists)
	 * 3. PlayerState->GetPlayerName() fallback
	 */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	static FString ResolvePlayerStableId(const APlayerState* PlayerState);

	/** Overload accepting AController (falls back to contextual local permanent GUID if PlayerState is not spawned yet on local controller) */
	static FString ResolvePlayerStableId(const AController* Controller);

	/** FName wrapper for ResolvePlayerStableId */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	static FName ResolvePlayerStableIdName(const APlayerState* PlayerState);

	/** Overload accepting AController */
	static FName ResolvePlayerStableIdName(const AController* Controller);

	/**
	 * Populate all candidate IDs for a player in priority order (StableId -> UniqueId -> PlayerName).
	 * Used by save/inventory restoration to seamlessly match legacy or migrated records.
	 */
	static void BuildPlayerStableIdCandidates(const APlayerState* PlayerState, TArray<FString>& OutCandidates);
	static void BuildPlayerStableIdCandidates(const AController* Controller, TArray<FString>& OutCandidates);

	/** FName version of BuildPlayerStableIdCandidates */
	static void BuildPlayerStableIdNameCandidates(const APlayerState* PlayerState, TArray<FName>& OutCandidates);
	static void BuildPlayerStableIdNameCandidates(const AController* Controller, TArray<FName>& OutCandidates);

	/**
	 * Get or create the local machine's permanent 32-hex GUID stored in GGameUserSettingsIni.
	 * Automatically migrates legacy [CookerIdentity] settings if present.
	 */
	UFUNCTION(BlueprintCallable, Category = "MNA|Identity")
	static FString GetOrCreateLocalClientPermanentGuid();

	/**
	 * Context-aware version of GetOrCreateLocalClientPermanentGuid that respects PIE multi-instance isolation.
	 */
	UFUNCTION(BlueprintCallable, Category = "MNA|Identity", meta = (WorldContext = "WorldContextObject"))
	static FString GetOrCreateContextualClientPermanentGuid(const UObject* WorldContextObject);

	/** Derive a deterministic 32-hex GUID for a specific instance index from a base GUID */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	static FString DeriveInstanceGuid(const FString& BaseGuid, int32 InstanceIndex);

	/** Read or initialize the local player's custom nickname from GGameUserSettingsIni */
	UFUNCTION(BlueprintCallable, Category = "MNA|Identity")
	static FString GetLocalClientNickname();

	/** Context-aware nickname lookup that appends instance suffix for secondary PIE windows */
	UFUNCTION(BlueprintCallable, Category = "MNA|Identity", meta = (WorldContext = "WorldContextObject"))
	static FString GetContextualClientNickname(const UObject* WorldContextObject);

	/** Save the local player's custom nickname into GGameUserSettingsIni */
	UFUNCTION(BlueprintCallable, Category = "MNA|Identity")
	static void SetLocalClientNickname(const FString& InNickname);

	/** Sanitize a raw nickname (strip control/newline chars, trim whitespace, clamp to MaxNicknameLength) */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	static FString SanitizePlayerNickname(const FString& RawNickname);

	/** Safely truncate a UTF-16 FString to at most MaxCodeUnits without splitting a surrogate pair */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	static FString TruncateUtf16Safe(const FString& InText, int32 MaxCodeUnits);

	/** Format a consistent short StablePlayerId prefix for UI display */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	static FString FormatShortStableId(const FString& InStableId, int32 PrefixLength = 8);

	/** Enable or disable full tick when paused on a PlayerController without per-call reflection lookup */
	UFUNCTION(BlueprintCallable, Category = "MNA|Identity")
	static void EnableControllerFullTickWhenPaused(APlayerController* PC, bool bEnable = true);

	/** Sanitize a SaveGame slot name using a strict [A-Za-z0-9_-] whitelist to block path traversal */
	UFUNCTION(BlueprintPure, Category = "MNA|Save")
	static FString SanitizeSaveSlotName(const FString& RawSlotName, const FString& FallbackSlotName);

	/** Validate whether Candidate is strictly a 32-character ASCII hexadecimal GUID */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	static bool IsValidHexGuid32(const FString& Candidate);
};
