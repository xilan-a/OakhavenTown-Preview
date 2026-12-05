// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Types/MNA_IdentityTypes.h"
#include "MNA_IdentitySubsystem.generated.h"

/**
 * GameInstanceSubsystem responsible for managing local persistent identity,
 * PIE/multi-instance GUID isolation, nickname sanitization, and reconnect token verification.
 */
UCLASS()
class MULTINETARCH_API UMNA_IdentitySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UMNA_IdentitySubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Get the contextual persistent GUID for this GameInstance (automatically isolated per PIE client instance if enabled) */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	FString GetContextualLocalPermanentGuid() const;

	/** Get the Contextual Nickname for this GameInstance */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	FString GetContextualLocalNickname() const;

	/** Set the Contextual Nickname (secondary PIE instances keep overrides in instance memory without polluting shared INI) */
	UFUNCTION(BlueprintCallable, Category = "MNA|Identity")
	void SetContextualLocalNickname(const FString& InNickname);

	/** Override the instance index for testing or multi-client isolation on the same machine */
	UFUNCTION(BlueprintCallable, Category = "MNA|Identity")
	void SetExplicitInstanceIndex(int32 InInstanceIndex);

	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	int32 ResolveActiveInstanceIndex() const;

	/** Cache a server-issued high-entropy reconnect token isolated to this GameInstance */
	UFUNCTION(BlueprintCallable, Category = "MNA|Identity")
	void CacheServerReconnectToken(const FString& StablePlayerId, const FString& ReconnectToken);

	/** Retrieve the cached server-issued reconnect token for StablePlayerId (empty if none cached) */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	FString GetCachedServerReconnectToken(const FString& StablePlayerId) const;

	/** Clear all cached server-issued reconnect tokens for this GameInstance */
	UFUNCTION(BlueprintCallable, Category = "MNA|Identity")
	void ClearCachedServerReconnectToken();

	/** Build URL options (?StableId=...?MNAToken=...) appended during ClientTravel (prefers server-issued token cache) */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	FString BuildConnectIdentityOptions() const;

	/** Alias for BuildConnectIdentityOptions() */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	FString BuildConnectionOptionsWithIdentity() const { return BuildConnectIdentityOptions(); }

	/** Legacy deterministic token helper retained for backwards compilation compatibility only (NOT trusted by PreLogin) */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	static FString ComputeIdentityToken(const FString& StableId);

	/** Legacy deterministic token verifier retained for backwards compilation compatibility only (NOT trusted by PreLogin) */
	UFUNCTION(BlueprintPure, Category = "MNA|Identity")
	static bool VerifyIdentityToken(const FString& StableId, const FString& Token);

private:
	int32 ExplicitInstanceIndex = INDEX_NONE;
	FString CachedInstanceNicknameOverride;
	TMap<FString, FString> CachedServerReconnectTokens;
};
