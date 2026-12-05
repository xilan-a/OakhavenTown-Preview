// Copyright Cooker Team. All Rights Reserved.

#include "SaveGame/MNA_SaveGame.h"
#include "MultiNetArch.h"
#include "Settings/MNA_DeveloperSettings.h"
#include "Solvers/MNA_IdentityLibrary.h"
#include "Kismet/GameplayStatics.h"

FString UMNA_ClientProfileSaveGame::TestProfileSlotOverride;

namespace MNA_ClientProfile_Private
{
	static FString MakeBackupSlotName(const FString& PrimarySlotName)
	{
		return UMNA_IdentityLibrary::SanitizeSaveSlotName(PrimarySlotName + TEXT("_bak"), TEXT("MNA_ClientProfile_bak"));
	}

	static UMNA_ClientProfileSaveGame* TryLoadValidatedProfileSlot(const FString& SlotName)
	{
		if (SlotName.IsEmpty() || !UGameplayStatics::DoesSaveGameExist(SlotName, 0)) return nullptr;

		UMNA_ClientProfileSaveGame* Loaded = Cast<UMNA_ClientProfileSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
		if (!Loaded)
		{
			UE_LOG(LogMNA, Warning, TEXT("[MNA_Save] Failed to deserialize ClientProfile save slot '%s'."), *SlotName);
			return nullptr;
		}
		if (Loaded->SaveVersion < 1 || Loaded->SaveVersion > UMNA_ClientProfileSaveGame::CurrentSaveVersion)
		{
			UE_LOG(LogMNA, Warning, TEXT("[MNA_Save] Unsupported ClientProfile SaveVersion %d in slot '%s' (supported 1..%d)."),
				Loaded->SaveVersion, *SlotName, UMNA_ClientProfileSaveGame::CurrentSaveVersion);
			return nullptr;
		}
		if (Loaded->SavedMutedNicknames.Num() == 0 && Loaded->MutedPlayerNicknames.Num() > 0)
		{
			Loaded->SavedMutedNicknames = Loaded->MutedPlayerNicknames;
		}
		return Loaded;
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
}

void UMNA_ClientProfileSaveGame::SetTestProfileSlotOverride(const FString& InOverrideSlotName)
{
	const FString Trimmed = InOverrideSlotName.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		TestProfileSlotOverride.Empty();
		return;
	}
	TestProfileSlotOverride = UMNA_IdentityLibrary::SanitizeSaveSlotName(Trimmed, TEXT("MNA_ClientProfile_Test"));
}

void UMNA_ClientProfileSaveGame::ClearTestProfileSlotOverride()
{
	TestProfileSlotOverride.Empty();
}

FString UMNA_ClientProfileSaveGame::ResolveClientProfileSlotName(const UObject* WorldContextObject)
{
	if (!TestProfileSlotOverride.IsEmpty()) return TestProfileSlotOverride;

	const FString ClientGuid = UMNA_IdentityLibrary::GetOrCreateContextualClientPermanentGuid(WorldContextObject);
	const FString ShortGuid = UMNA_IdentityLibrary::FormatShortStableId(ClientGuid, 8);
	if (ShortGuid.IsEmpty()) return TEXT("MNA_ClientProfile");

	const FString RawSlot = FString::Printf(TEXT("MNA_ClientProfile_%s"), *ShortGuid);
	return UMNA_IdentityLibrary::SanitizeSaveSlotName(RawSlot, TEXT("MNA_ClientProfile"));
}

UMNA_ClientProfileSaveGame* UMNA_ClientProfileSaveGame::LoadOrCreateClientProfile(const UObject* WorldContextObject)
{
	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	const bool bCanTouchDisk = Config.bEnableClientProfilePersistence && (!IsRunningDedicatedServer() || !TestProfileSlotOverride.IsEmpty());
	if (bCanTouchDisk)
	{
		const FString SlotName = ResolveClientProfileSlotName(WorldContextObject);
		if (UMNA_ClientProfileSaveGame* Loaded = MNA_ClientProfile_Private::TryLoadValidatedProfileSlot(SlotName))
		{
			return Loaded;
		}

		const FString BackupSlot = MNA_ClientProfile_Private::MakeBackupSlotName(SlotName);
		if (UMNA_ClientProfileSaveGame* BackupLoaded = MNA_ClientProfile_Private::TryLoadValidatedProfileSlot(BackupSlot))
		{
			UE_LOG(LogMNA, Warning, TEXT("[MNA_Save] Recovered ClientProfile from backup slot '%s'."), *BackupSlot);
			return BackupLoaded;
		}
	}
	return Cast<UMNA_ClientProfileSaveGame>(UGameplayStatics::CreateSaveGameObject(UMNA_ClientProfileSaveGame::StaticClass()));
}

bool UMNA_ClientProfileSaveGame::SaveClientProfile(const UObject* WorldContextObject, UMNA_ClientProfileSaveGame* ProfileSave)
{
	if (!IsValid(ProfileSave)) return false;
	if (IsRunningDedicatedServer() && TestProfileSlotOverride.IsEmpty()) return false;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableClientProfilePersistence) return false;

	ProfileSave->SaveVersion = CurrentSaveVersion;
	const FString SlotName = ResolveClientProfileSlotName(WorldContextObject);
	MNA_ClientProfile_Private::BackupExistingSlotIfPresent(SlotName);

	const bool bSaved = UGameplayStatics::SaveGameToSlot(ProfileSave, SlotName, 0);
	if (!bSaved)
	{
		UE_LOG(LogMNA, Error, TEXT("[MNA_Save] Failed to write ClientProfile save slot '%s'."), *SlotName);
	}
	return bSaved;
}

void UMNA_ClientProfileSaveGame::SaveClientProfileAsync(const UObject* WorldContextObject, UMNA_ClientProfileSaveGame* ProfileSave)
{
	if (!IsValid(ProfileSave)) return;
	if (IsRunningDedicatedServer() && TestProfileSlotOverride.IsEmpty()) return;

	const FMNA_FeatureConfig& Config = UMNA_DeveloperSettings::GetActiveConfig();
	if (!Config.bEnableClientProfilePersistence) return;

	ProfileSave->SaveVersion = CurrentSaveVersion;
	const FString SlotName = ResolveClientProfileSlotName(WorldContextObject);
	MNA_ClientProfile_Private::BackupExistingSlotIfPresent(SlotName);

	UGameplayStatics::AsyncSaveGameToSlot(
		ProfileSave,
		SlotName,
		0,
		FAsyncSaveGameToSlotDelegate::CreateLambda([](const FString& CompletedSlot, const int32 UserIndex, bool bSuccess)
		{
			if (!bSuccess)
			{
				UE_LOG(LogMNA, Error, TEXT("[MNA_Save] Async write failed for ClientProfile save slot '%s'."), *CompletedSlot);
			}
		}));
}
