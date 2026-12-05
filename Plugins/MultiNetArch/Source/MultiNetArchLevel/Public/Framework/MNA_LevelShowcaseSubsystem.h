// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "MNA_LevelShowcaseSubsystem.generated.h"

/**
 * Per-GameInstance showcase session memory (replaces process-global static disconnect maps
 * so Multi-PIE windows never leak or cross-contaminate reconnect endpoints).
 */
UCLASS()
class MULTINETARCHLEVEL_API UMNA_LevelShowcaseSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "MNA|Showcase", meta = (WorldContext = "WorldContextObject"))
	static UMNA_LevelShowcaseSubsystem* Get(const UObject* WorldContextObject);

	virtual void Deinitialize() override;

	/** Record the latest active server host/port and clean map package path */
	void RememberServerEndpoint(const FString& InHost, int32 InPort, const FString& InMapPath);

	/** Mark this GameInstance as intentionally traveling to standalone disconnected preview awaiting [F6] reconnect */
	void MarkDisconnectedStandalone(const FString& InHost, int32 InPort, const FString& InMapPath, int32 InPIEInstanceIndex);

	/** Clear the standalone disconnected flag once reconnected */
	void ClearDisconnectedStandalone();

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	bool IsDisconnectedStandalone() const { return bDisconnectedStandalone; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	bool HasRememberedServerEndpoint() const { return bHasRememberedServerEndpoint && RememberedServerPort > 0; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	FString GetRememberedServerHost() const { return RememberedServerHost.IsEmpty() ? TEXT("127.0.0.1") : RememberedServerHost; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	int32 GetRememberedServerPort() const { return RememberedServerPort; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	const FString& GetRememberedMapPath() const { return RememberedMapPath; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	int32 GetSavedPIEInstanceIndex() const { return SavedPIEInstanceIndex; }

	UFUNCTION(BlueprintPure, Category = "MNA|Showcase")
	FString FormatRememberedEndpoint() const;

	/** Sanitize a host string (strip control chars / URL option delimiters) */
	static FString SanitizeEndpointHost(const FString& RawHost);

	/** Resolve a clean package map path for the given world without PIE prefix */
	static FString ResolveCleanMapPath(const UWorld* World);

private:
	FString RememberedServerHost;
	int32 RememberedServerPort = 0;
	FString RememberedMapPath;
	int32 SavedPIEInstanceIndex = INDEX_NONE;
	bool bDisconnectedStandalone = false;
	bool bHasRememberedServerEndpoint = false;
};
