// Copyright Cooker Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "GameFramework/SaveGame.h"
#include "Types/MNA_SessionTypes.h"
#include "MNA_SaveGameSubsystem.generated.h"

/**
 * Persistent SaveGame container for Host Authority blacklists and room base settings.
 */
UCLASS(BlueprintType)
class MULTINETARCH_API UMNA_HostAuthoritySaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentSaveVersion = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	int32 SaveVersion = CurrentSaveVersion;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	TArray<FMNA_HostBanRecord> HostBanRecords;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	FMNA_RoomBaseSettings SavedRoomBaseSettings;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MNA|Save")
	bool bHasSavedRoomBaseSettings = false;
};

/**
 * GameInstanceSubsystem managing cross-session persistence of Host blacklists (FMNA_HostBanRecord)
 * and authoritative room base settings when bEnableSessionSavePersistence & bPersistHostBans are active.
 */
UCLASS()
class MULTINETARCH_API UMNA_SaveGameSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	UMNA_SaveGameSubsystem();

	UFUNCTION(BlueprintPure, Category = "MNA|Save", meta = (WorldContext = "WorldContextObject"))
	static UMNA_SaveGameSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category = "MNA|Save")
	FString ResolveActiveSaveSlotName() const;

	void SetSaveSlotNameOverride(const FString& InOverrideSlot);

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority|Save")
	const TArray<FMNA_HostBanRecord>& GetCachedHostBanRecords() const { return CachedHostBanRecords; }

	bool IsPlayerBanned(const FString& StablePlayerId, FString* OutReason = nullptr) const;

	UFUNCTION(BlueprintCallable, Category = "MNA|HostAuthority|Save")
	void SyncHostBanRecords(const TArray<FMNA_HostBanRecord>& InBanRecords, bool bWriteToDisk = true);

	UFUNCTION(BlueprintCallable, Category = "MNA|HostAuthority|Save")
	void AddOrUpdateHostBanRecord(const FMNA_HostBanRecord& InBanRecord, bool bWriteToDisk = true);

	UFUNCTION(BlueprintCallable, Category = "MNA|HostAuthority|Save")
	bool RemoveHostBanRecord(const FString& StablePlayerId, bool bWriteToDisk = true);

	UFUNCTION(BlueprintCallable, Category = "MNA|HostAuthority|Save")
	void ClearHostBanRecords(bool bWriteToDisk = true);

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority|Save")
	bool HasCachedRoomBaseSettings() const { return bHasCachedRoomBaseSettings; }

	UFUNCTION(BlueprintPure, Category = "MNA|HostAuthority|Save")
	bool GetCachedRoomBaseSettings(FMNA_RoomBaseSettings& OutSettings) const;

	UFUNCTION(BlueprintCallable, Category = "MNA|HostAuthority|Save")
	void SetCachedRoomBaseSettings(const FMNA_RoomBaseSettings& InSettings, bool bWriteToDisk = true);

	UFUNCTION(BlueprintCallable, Category = "MNA|HostAuthority|Save")
	void ClearCachedRoomBaseSettings(bool bWriteToDisk = true);

	UFUNCTION(BlueprintCallable, Category = "MNA|HostAuthority|Save")
	bool SaveHostAuthorityData();

	/** Explicitly queue an asynchronous disk write via AsyncSaveGameToSlot (coalesced serial queue with .bak backup) */
	UFUNCTION(BlueprintCallable, Category = "MNA|HostAuthority|Save")
	bool SaveHostAuthorityDataAsync();

	/** Explicitly perform a synchronous disk write (for deterministic tests and shutdown flush) */
	UFUNCTION(BlueprintCallable, Category = "MNA|HostAuthority|Save")
	bool SaveHostAuthorityDataSync();

	UFUNCTION(BlueprintCallable, Category = "MNA|HostAuthority|Save")
	bool LoadHostAuthorityData();

private:
	static bool ShouldPersistHostBans();
	bool CanWriteAuthoritySaveToDisk() const;
	UMNA_HostAuthoritySaveGame* BuildSaveObjectSnapshot() const;
	void HandleAsyncSaveFinished(const FString& SlotName, int32 UserIndex, bool bSuccess);

	UPROPERTY(Transient)
	TArray<FMNA_HostBanRecord> CachedHostBanRecords;

	UPROPERTY(Transient)
	FMNA_RoomBaseSettings CachedRoomBaseSettings;

	bool bHasCachedRoomBaseSettings = false;
	bool bAsyncSaveInFlight = false;
	bool bPendingResaveAfterAsync = false;
	FString SaveSlotNameOverride;
};
