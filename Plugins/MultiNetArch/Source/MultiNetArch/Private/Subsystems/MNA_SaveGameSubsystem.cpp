// Copyright Cooker Team. All Rights Reserved.

#include "Subsystems/MNA_SaveGameSubsystem.h"
#include "MultiNetArch.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

namespace MNA_HostSave_Private
{
	static const TCHAR* DefaultHostSaveSlot = TEXT("MNA_HostAuthoritySave");

	static FString MakeBackupSlotName(const FString& PrimarySlotName)
	{
		return UMNA_IdentityLibrary::SanitizeSaveSlotName(PrimarySlotName + TEXT("_bak"), TEXT("MNA_HostAuthoritySave_bak"));
	}

	static void BackupExistingSlotIfPresent(const FString& PrimarySlotName)
	{
		if (PrimarySlotName.IsEmpty() || !UGameplayStatics::DoesSaveGameExist(PrimarySlotName, 0)) return;
		TArray<uint8> ExistingBytes;
		if (UGameplayStatics::LoadDataFromSlot(ExistingBytes, PrimarySlotName, 0) && ExistingBytes.Num() > 0)
		{
			const FString BackupSlot = MakeBackupSlotName(PrimarySlotName);
			UGameplayStatics::SaveDataToSlot(ExistingBytes, BackupSlot, 0);
		}
	}

	static UMNA_HostAuthoritySaveGame* TryLoadValidatedHostSaveSlot(const FString& SlotName)
	{
		if (SlotName.IsEmpty() || !UGameplayStatics::DoesSaveGameExist(SlotName, 0)) return nullptr;

		UMNA_HostAuthoritySaveGame* Loaded = Cast<UMNA_HostAuthoritySaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
		if (!Loaded)
		{
			UE_LOG(LogMNA, Error, TEXT("[MNA_Save] Failed to deserialize HostAuthority save slot '%s' (file may be corrupted)."), *SlotName);
			return nullptr;
		}
		if (Loaded->SaveVersion < 1 || Loaded->SaveVersion > UMNA_HostAuthoritySaveGame::CurrentSaveVersion)
		{
			UE_LOG(LogMNA, Warning, TEXT("[MNA_Save] Unsupported HostAuthority SaveVersion %d in slot '%s' (supported 1..%d)."),
				Loaded->SaveVersion, *SlotName, UMNA_HostAuthoritySaveGame::CurrentSaveVersion);
			return nullptr;
		}
		return Loaded;
	}
}

UMNA_SaveGameSubsystem::UMNA_SaveGameSubsystem()
{
}

UMNA_SaveGameSubsystem* UMNA_SaveGameSubsystem::Get(const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;
	if (const UGameInstance* DirectGI = Cast<UGameInstance>(WorldContextObject))
	{
		return DirectGI->GetSubsystem<UMNA_SaveGameSubsystem>();
	}
	const UWorld* World = WorldContextObject->GetWorld();
	if (!World || !World->GetGameInstance()) return nullptr;
	return World->GetGameInstance()->GetSubsystem<UMNA_SaveGameSubsystem>();
}

bool UMNA_SaveGameSubsystem::ShouldPersistHostBans()
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	return Config.bEnableSessionSavePersistence && Config.bPersistHostBans;
}

bool UMNA_SaveGameSubsystem::CanWriteAuthoritySaveToDisk() const
{
	if (!ShouldPersistHostBans()) return false;
	if (!SaveSlotNameOverride.IsEmpty()) return true;

	if (const UWorld* World = GetWorld())
	{
		if (World->GetNetMode() == NM_Client) return false;
	}
	return true;
}

void UMNA_SaveGameSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (CanWriteAuthoritySaveToDisk())
	{
		LoadHostAuthorityData();
	}
}

void UMNA_SaveGameSubsystem::Deinitialize()
{
	if (bPendingResaveAfterAsync && CanWriteAuthoritySaveToDisk())
	{
		bPendingResaveAfterAsync = false;
		SaveHostAuthorityDataSync();
	}
	bAsyncSaveInFlight = false;
	Super::Deinitialize();
}

FString UMNA_SaveGameSubsystem::ResolveActiveSaveSlotName() const
{
	if (!SaveSlotNameOverride.IsEmpty())
	{
		return UMNA_IdentityLibrary::SanitizeSaveSlotName(SaveSlotNameOverride, MNA_HostSave_Private::DefaultHostSaveSlot);
	}

	if (const UGameInstance* GI = GetGameInstance())
	{
		if (const FWorldContext* WorldContext = GI->GetWorldContext())
		{
			if (WorldContext->WorldType == EWorldType::PIE && WorldContext->PIEInstance >= 0)
			{
				const FString PieSlot = FString::Printf(TEXT("%s_PIE%d"), MNA_HostSave_Private::DefaultHostSaveSlot, WorldContext->PIEInstance);
				return UMNA_IdentityLibrary::SanitizeSaveSlotName(PieSlot, MNA_HostSave_Private::DefaultHostSaveSlot);
			}
		}
	}
	return MNA_HostSave_Private::DefaultHostSaveSlot;
}

void UMNA_SaveGameSubsystem::SetSaveSlotNameOverride(const FString& InOverrideSlot)
{
	const FString Trimmed = InOverrideSlot.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		SaveSlotNameOverride.Empty();
		return;
	}
	SaveSlotNameOverride = UMNA_IdentityLibrary::SanitizeSaveSlotName(Trimmed, MNA_HostSave_Private::DefaultHostSaveSlot);
}

bool UMNA_SaveGameSubsystem::IsPlayerBanned(const FString& StablePlayerId, FString* OutReason) const
{
	const FString Trimmed = StablePlayerId.TrimStartAndEnd();
	if (Trimmed.IsEmpty()) return false;

	for (const FMNA_HostBanRecord& Entry : CachedHostBanRecords)
	{
		if (Entry.StablePlayerId.Equals(Trimmed, ESearchCase::IgnoreCase))
		{
			if (OutReason) *OutReason = Entry.Reason;
			return true;
		}
	}
	return false;
}

void UMNA_SaveGameSubsystem::SyncHostBanRecords(const TArray<FMNA_HostBanRecord>& InBanRecords, bool bWriteToDisk)
{
	CachedHostBanRecords = InBanRecords;
	if (bWriteToDisk && CanWriteAuthoritySaveToDisk())
	{
		SaveHostAuthorityData();
	}
}

void UMNA_SaveGameSubsystem::AddOrUpdateHostBanRecord(const FMNA_HostBanRecord& InBanRecord, bool bWriteToDisk)
{
	const FString TrimmedId = InBanRecord.StablePlayerId.TrimStartAndEnd();
	if (TrimmedId.IsEmpty()) return;

	bool bUpdatedExisting = false;
	for (FMNA_HostBanRecord& Existing : CachedHostBanRecords)
	{
		if (Existing.StablePlayerId.Equals(TrimmedId, ESearchCase::IgnoreCase))
		{
			Existing = InBanRecord;
			Existing.StablePlayerId = TrimmedId;
			bUpdatedExisting = true;
			break;
		}
	}

	if (!bUpdatedExisting)
	{
		FMNA_HostBanRecord CleanCopy = InBanRecord;
		CleanCopy.StablePlayerId = TrimmedId;
		CachedHostBanRecords.Add(CleanCopy);
	}

	if (bWriteToDisk && CanWriteAuthoritySaveToDisk())
	{
		SaveHostAuthorityData();
	}
}

bool UMNA_SaveGameSubsystem::RemoveHostBanRecord(const FString& StablePlayerId, bool bWriteToDisk)
{
	const FString TrimmedId = StablePlayerId.TrimStartAndEnd();
	if (TrimmedId.IsEmpty()) return false;

	const int32 Removed = CachedHostBanRecords.RemoveAll([&TrimmedId](const FMNA_HostBanRecord& Entry)
	{
		return Entry.StablePlayerId.Equals(TrimmedId, ESearchCase::IgnoreCase);
	});

	if (Removed > 0 && bWriteToDisk && CanWriteAuthoritySaveToDisk())
	{
		SaveHostAuthorityData();
	}
	return Removed > 0;
}

void UMNA_SaveGameSubsystem::ClearHostBanRecords(bool bWriteToDisk)
{
	CachedHostBanRecords.Reset();
	if (bWriteToDisk && CanWriteAuthoritySaveToDisk())
	{
		SaveHostAuthorityData();
	}
}

bool UMNA_SaveGameSubsystem::GetCachedRoomBaseSettings(FMNA_RoomBaseSettings& OutSettings) const
{
	if (!bHasCachedRoomBaseSettings) return false;
	OutSettings = CachedRoomBaseSettings;
	return true;
}

void UMNA_SaveGameSubsystem::SetCachedRoomBaseSettings(const FMNA_RoomBaseSettings& InSettings, bool bWriteToDisk)
{
	CachedRoomBaseSettings = InSettings;
	bHasCachedRoomBaseSettings = true;
	if (bWriteToDisk && CanWriteAuthoritySaveToDisk())
	{
		SaveHostAuthorityData();
	}
}

void UMNA_SaveGameSubsystem::ClearCachedRoomBaseSettings(bool bWriteToDisk)
{
	CachedRoomBaseSettings = FMNA_RoomBaseSettings();
	bHasCachedRoomBaseSettings = false;
	if (bWriteToDisk && CanWriteAuthoritySaveToDisk())
	{
		SaveHostAuthorityData();
	}
}

UMNA_HostAuthoritySaveGame* UMNA_SaveGameSubsystem::BuildSaveObjectSnapshot() const
{
	UMNA_HostAuthoritySaveGame* SaveObj = Cast<UMNA_HostAuthoritySaveGame>(
		UGameplayStatics::CreateSaveGameObject(UMNA_HostAuthoritySaveGame::StaticClass()));
	if (!SaveObj) return nullptr;

	SaveObj->SaveVersion = UMNA_HostAuthoritySaveGame::CurrentSaveVersion;
	SaveObj->HostBanRecords = CachedHostBanRecords;
	SaveObj->SavedRoomBaseSettings = CachedRoomBaseSettings;
	SaveObj->bHasSavedRoomBaseSettings = bHasCachedRoomBaseSettings;
	return SaveObj;
}

bool UMNA_SaveGameSubsystem::SaveHostAuthorityData()
{
	if (!CanWriteAuthoritySaveToDisk()) return false;
	if (GIsAutomationTesting || !SaveSlotNameOverride.IsEmpty()) return SaveHostAuthorityDataSync();
	return SaveHostAuthorityDataAsync();
}

bool UMNA_SaveGameSubsystem::SaveHostAuthorityDataAsync()
{
	if (!CanWriteAuthoritySaveToDisk()) return false;

	if (bAsyncSaveInFlight)
	{
		bPendingResaveAfterAsync = true;
		return true;
	}

	UMNA_HostAuthoritySaveGame* SaveObj = BuildSaveObjectSnapshot();
	if (!SaveObj) return false;

	const FString SlotName = ResolveActiveSaveSlotName();
	MNA_HostSave_Private::BackupExistingSlotIfPresent(SlotName);

	bAsyncSaveInFlight = true;
	bPendingResaveAfterAsync = false;
	UGameplayStatics::AsyncSaveGameToSlot(
		SaveObj,
		SlotName,
		0,
		FAsyncSaveGameToSlotDelegate::CreateUObject(this, &ThisClass::HandleAsyncSaveFinished));
	return true;
}

void UMNA_SaveGameSubsystem::HandleAsyncSaveFinished(const FString& SlotName, int32 UserIndex, bool bSuccess)
{
	bAsyncSaveInFlight = false;
	if (!bSuccess)
	{
		UE_LOG(LogMNA, Error, TEXT("[MNA_Save] Async write failed for HostAuthority save slot '%s'."), *SlotName);
	}

	if (bPendingResaveAfterAsync && CanWriteAuthoritySaveToDisk())
	{
		bPendingResaveAfterAsync = false;
		SaveHostAuthorityDataAsync();
	}
}

bool UMNA_SaveGameSubsystem::SaveHostAuthorityDataSync()
{
	if (!CanWriteAuthoritySaveToDisk()) return false;

	UMNA_HostAuthoritySaveGame* SaveObj = BuildSaveObjectSnapshot();
	if (!SaveObj) return false;

	const FString SlotName = ResolveActiveSaveSlotName();
	MNA_HostSave_Private::BackupExistingSlotIfPresent(SlotName);

	const bool bSaved = UGameplayStatics::SaveGameToSlot(SaveObj, SlotName, 0);
	if (!bSaved)
	{
		UE_LOG(LogMNA, Error, TEXT("[MNA_Save] Synchronous write failed for HostAuthority save slot '%s'."), *SlotName);
	}
	return bSaved;
}

bool UMNA_SaveGameSubsystem::LoadHostAuthorityData()
{
	if (!ShouldPersistHostBans()) return false;

	const FString SlotName = ResolveActiveSaveSlotName();
	UMNA_HostAuthoritySaveGame* Loaded = MNA_HostSave_Private::TryLoadValidatedHostSaveSlot(SlotName);
	if (!Loaded)
	{
		const FString BackupSlot = MNA_HostSave_Private::MakeBackupSlotName(SlotName);
		Loaded = MNA_HostSave_Private::TryLoadValidatedHostSaveSlot(BackupSlot);
		if (Loaded)
		{
			UE_LOG(LogMNA, Warning, TEXT("[MNA_Save] Recovered HostAuthority save data from backup slot '%s'."), *BackupSlot);
		}
	}
	if (!Loaded) return false;

	CachedHostBanRecords = Loaded->HostBanRecords;
	if (Loaded->bHasSavedRoomBaseSettings)
	{
		CachedRoomBaseSettings = Loaded->SavedRoomBaseSettings;
		bHasCachedRoomBaseSettings = true;
	}
	else
	{
		CachedRoomBaseSettings = FMNA_RoomBaseSettings();
		bHasCachedRoomBaseSettings = false;
	}
	return true;
}
