// Copyright Cooker Project. All Rights Reserved.

#include "Subsystems/OC_CodexSubsystem.h"

#include "Algo/Sort.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Components/OC_CodexNetworkComponent.h"
#include "Data/OC_CodexEntryData.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CoreMisc.h"
#include "Modules/ModuleManager.h"
#include "OmniCodex.h"
#include "SaveGame/OC_CodexSaveGame.h"
#include "Settings/OC_DeveloperSettings.h"
#include "Types/OC_CodexFragments.h"

namespace OC_CodexRegistry
{
	constexpr TCHAR FallbackSaveSlotName[] = TEXT("OmniCodexSaveSlot");

	FGameplayTag ReadGameplayTag(
		const FAssetData& AssetData,
		const FName RegistryTag,
		bool& bOutMetadataPresent)
	{
		FString TagName;
		bOutMetadataPresent = AssetData.GetTagValue(RegistryTag, TagName);
		if (!bOutMetadataPresent || TagName.IsEmpty()) return FGameplayTag();
		return FGameplayTag::RequestGameplayTag(FName(*TagName), false);
	}

	bool ReadBool(
		const FAssetData& AssetData,
		const FName RegistryTag,
		const bool DefaultValue,
		bool& bOutMetadataPresent)
	{
		FString Value;
		bOutMetadataPresent = AssetData.GetTagValue(RegistryTag, Value);
		return bOutMetadataPresent ? Value.ToBool() : DefaultValue;
	}
}

void UOC_CodexSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.RegistryAndUnlock.bEnableCodexSystem) return;

	IAssetRegistry* AssetRegistry = ResolveAssetRegistry();
	if (AssetRegistry)
	{
		AssetRegistry->OnKnownGathersComplete().AddUObject(this, &UOC_CodexSubsystem::HandleAssetRegistryGathersComplete);
		AssetRegistry->OnAssetAdded().AddUObject(this, &UOC_CodexSubsystem::HandleAssetAddedOrUpdated);
		AssetRegistry->OnAssetUpdated().AddUObject(this, &UOC_CodexSubsystem::HandleAssetAddedOrUpdated);
		AssetRegistry->OnAssetRemoved().AddUObject(this, &UOC_CodexSubsystem::HandleAssetRemoved);
		AssetRegistry->OnAssetRenamed().AddUObject(this, &UOC_CodexSubsystem::HandleAssetRenamed);
	}

	BuildStaticRegistryCache();
	bRegistryReady = (AssetRegistry == nullptr) || !AssetRegistry->IsGathering();

	if (!IsDedicatedServerContext() && Config.Persistence.bEnableDiskPersistence && Config.Persistence.bAutoLoadOnInitialize)
	{
		if (bRegistryReady)
		{
			LoadCodexFromDisk();
		}
		else
		{
			bPendingAutoLoadAfterRegistryReady = true;
		}
	}
}

void UOC_CodexSubsystem::Deinitialize()
{
	if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
	{
		AssetRegistry->OnKnownGathersComplete().RemoveAll(this);
		AssetRegistry->OnAssetAdded().RemoveAll(this);
		AssetRegistry->OnAssetUpdated().RemoveAll(this);
		AssetRegistry->OnAssetRemoved().RemoveAll(this);
		AssetRegistry->OnAssetRenamed().RemoveAll(this);
	}

	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().ClearTimer(SaveTimerHandle);
	}

	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!IsDedicatedServerContext() && (bIsSaveDirty || bPendingAsyncSaveRetry) && Config.Persistence.bEnableDiskPersistence)
	{
		SaveCodexInternal(TEXT(""), true);
	}

	bAsyncSaveInFlight = false;
	bPendingAsyncSaveRetry = false;
	PendingAsyncSaveSlotName.Reset();
	bPendingAutoLoadAfterRegistryReady = false;
	bHasPendingRawLoadedTags = false;
	PendingRawLoadedTags.Reset();
	bRegistryReady = false;

	RegistryDatabase.Empty();
	RegistryDatabaseLookup.Empty();
	CategoryDatabase.Empty();
	CategoryEntryLookup.Empty();
	EntryTagToDataMap.Empty();
	EntryTagToAssetPathMap.Empty();
	AssetPathToEntryTagMap.Empty();
	CategoryAssetPathDatabase.Empty();
	CategoryAssetPathLookup.Empty();
	FirstAcquisitionEntryTagsByItemTag.Empty();
	RelatedItemToEntryTagsMap.Empty();

	Super::Deinitialize();
}

IAssetRegistry* UOC_CodexSubsystem::ResolveAssetRegistry() const
{
	if (UAssetManager* AssetManager = UAssetManager::GetIfInitialized()) return &AssetManager->GetAssetRegistry();
	if (IAssetRegistry* Registry = IAssetRegistry::Get()) return Registry;
	if (!IsEngineExitRequested())
	{
		if (FAssetRegistryModule* RegistryModule = FModuleManager::LoadModulePtr<FAssetRegistryModule>(AssetRegistryConstants::ModuleName))
		{
			return RegistryModule->TryGet();
		}
	}
	return nullptr;
}

bool UOC_CodexSubsystem::IsDedicatedServerContext() const
{
	if (IsRunningDedicatedServer()) return true;
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() == NM_DedicatedServer;
}

FString UOC_CodexSubsystem::ResolveSaveSlotName(const FString& RequestedSlotName, const FOC_FeatureConfig& Config) const
{
	if (!RequestedSlotName.IsEmpty()) return RequestedSlotName;
	if (!ActiveSaveSlotOverride.IsEmpty()) return ActiveSaveSlotOverride;
	if (!Config.Persistence.DefaultSaveSlotName.IsEmpty()) return Config.Persistence.DefaultSaveSlotName;
	return FString(OC_CodexRegistry::FallbackSaveSlotName);
}

bool UOC_CodexSubsystem::IsCodexEntryAssetData(const FAssetData& AssetData)
{
	if (!AssetData.IsValid()) return false;
	static const FTopLevelAssetPath CodexClassPath = UOC_CodexEntryData::StaticClass()->GetClassPathName();
	if (AssetData.AssetClassPath == CodexClassPath) return true;
	return AssetData.IsInstanceOf<UOC_CodexEntryData>(EResolveClass::No);
}

void UOC_CodexSubsystem::HandleAssetRegistryGathersComplete()
{
	BuildStaticRegistryCache();
	bRegistryReady = true;

	if (bHasPendingRawLoadedTags)
	{
		TArray<FGameplayTag> RawTags = MoveTemp(PendingRawLoadedTags);
		PendingRawLoadedTags.Reset();
		bHasPendingRawLoadedTags = false;
		bPendingAutoLoadAfterRegistryReady = false;
		ApplyLoadedTagsFromDisk(RawTags);
		return;
	}

	if (bPendingAutoLoadAfterRegistryReady)
	{
		bPendingAutoLoadAfterRegistryReady = false;
		const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
		if (!IsDedicatedServerContext() && Config.RegistryAndUnlock.bEnableCodexSystem && Config.Persistence.bEnableDiskPersistence)
		{
			LoadCodexFromDisk();
		}
	}
}

void UOC_CodexSubsystem::HandleAssetAddedOrUpdated(const FAssetData& AssetData)
{
	if (!bRegistryReady) return;
	if (!IsCodexEntryAssetData(AssetData)) return;
	BuildStaticRegistryCache();
}

void UOC_CodexSubsystem::HandleAssetRemoved(const FAssetData& AssetData)
{
	if (!bRegistryReady) return;
	if (!IsCodexEntryAssetData(AssetData) && !AssetPathToEntryTagMap.Contains(AssetData.GetSoftObjectPath())) return;
	BuildStaticRegistryCache();
}

void UOC_CodexSubsystem::HandleAssetRenamed(const FAssetData& AssetData, const FString& OldObjectPath)
{
	if (!bRegistryReady) return;
	const FSoftObjectPath OldPath(OldObjectPath);
	if (!IsCodexEntryAssetData(AssetData) && !AssetPathToEntryTagMap.Contains(OldPath)) return;
	BuildStaticRegistryCache();
}

void UOC_CodexSubsystem::BuildStaticRegistryCache()
{
	RegistryDatabase.Reset();
	RegistryDatabaseLookup.Reset();
	CategoryDatabase.Reset();
	CategoryEntryLookup.Reset();
	EntryTagToDataMap.Reset();
	EntryTagToAssetPathMap.Reset();
	AssetPathToEntryTagMap.Reset();
	CategoryAssetPathDatabase.Reset();
	CategoryAssetPathLookup.Reset();
	FirstAcquisitionEntryTagsByItemTag.Reset();
	RelatedItemToEntryTagsMap.Reset();

	IAssetRegistry* AssetRegistry = ResolveAssetRegistry();
	if (!AssetRegistry) return;

	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	const bool bUseMetadataOnly = Config.RegistryAndUnlock.bEnableMetadataOnlyIndexing;

	TArray<FAssetData> AssetDataList;
	AssetRegistry->GetAssetsByClass(UOC_CodexEntryData::StaticClass()->GetClassPathName(), AssetDataList, true);

	for (const FAssetData& AssetData : AssetDataList)
	{
		bool bHasEntryTagMetadata = false;
		bool bHasCategoryTagMetadata = false;
		bool bHasRelatedItemMetadata = false;
		bool bHasFirstAcquisitionMetadata = false;

		FGameplayTag EntryTag = OC_CodexRegistry::ReadGameplayTag(
			AssetData, UOC_CodexEntryData::EntryTagAssetRegistryTag, bHasEntryTagMetadata);
		FGameplayTag CategoryTag = OC_CodexRegistry::ReadGameplayTag(
			AssetData, UOC_CodexEntryData::CategoryTagAssetRegistryTag, bHasCategoryTagMetadata);
		FGameplayTag RelatedItemTag = OC_CodexRegistry::ReadGameplayTag(
			AssetData, UOC_CodexEntryData::RelatedItemTagAssetRegistryTag, bHasRelatedItemMetadata);
		bool bUnlockOnFirstAcquisition = OC_CodexRegistry::ReadBool(
			AssetData, UOC_CodexEntryData::UnlockOnFirstAcquisitionAssetRegistryTag, true, bHasFirstAcquisitionMetadata);

		const bool bMissingMetadata = !bHasEntryTagMetadata || !bHasCategoryTagMetadata || !bHasRelatedItemMetadata || !bHasFirstAcquisitionMetadata;
		UOC_CodexEntryData* LoadedEntry = nullptr;
		if (!bUseMetadataOnly || bMissingMetadata)
		{
			LoadedEntry = Cast<UOC_CodexEntryData>(AssetData.GetAsset());
			if (LoadedEntry)
			{
				EntryTag = LoadedEntry->EntryTag;
				CategoryTag = LoadedEntry->CategoryTag;
				RelatedItemTag = LoadedEntry->RelatedItemTag;
				bUnlockOnFirstAcquisition = LoadedEntry->bUnlockOnFirstAcquisition;
			}
		}

		IndexEntryMetadata(
			EntryTag,
			CategoryTag,
			RelatedItemTag,
			bUnlockOnFirstAcquisition,
			AssetData.GetSoftObjectPath(),
			LoadedEntry);
	}
}

void UOC_CodexSubsystem::CacheLoadedEntry(
	UOC_CodexEntryData* LoadedEntry,
	const FGameplayTag FallbackCategoryTag,
	const FSoftObjectPath& AssetPath)
{
	if (!IsValid(LoadedEntry)) return;

	if (LoadedEntry->EntryTag.IsValid())
	{
		EntryTagToDataMap.Add(LoadedEntry->EntryTag, LoadedEntry);
		if (AssetPath.IsValid())
		{
			EntryTagToAssetPathMap.Add(LoadedEntry->EntryTag, AssetPath);
			AssetPathToEntryTagMap.Add(AssetPath, LoadedEntry->EntryTag);
		}
	}

	const FGameplayTag EffectiveCategory = LoadedEntry->CategoryTag.IsValid() ? LoadedEntry->CategoryTag : FallbackCategoryTag;
	if (EffectiveCategory.IsValid())
	{
		TSet<const UOC_CodexEntryData*>& CategorySet = CategoryEntryLookup.FindOrAdd(EffectiveCategory);
		if (!CategorySet.Contains(LoadedEntry))
		{
			CategorySet.Add(LoadedEntry);
			CategoryDatabase.FindOrAdd(EffectiveCategory).Entries.Add(LoadedEntry);
		}
	}

	if (!RegistryDatabaseLookup.Contains(LoadedEntry))
	{
		RegistryDatabaseLookup.Add(LoadedEntry);
		RegistryDatabase.Add(LoadedEntry);
	}
}

void UOC_CodexSubsystem::IndexEntryMetadata(
	const FGameplayTag EntryTag,
	const FGameplayTag CategoryTag,
	const FGameplayTag RelatedItemTag,
	const bool bUnlockOnFirstAcquisition,
	const FSoftObjectPath& AssetPath,
	UOC_CodexEntryData* LoadedEntry)
{
	if (EntryTag.IsValid())
	{
		if (AssetPath.IsValid())
		{
			if (const FSoftObjectPath* ExistingPath = EntryTagToAssetPathMap.Find(EntryTag))
			{
				if (*ExistingPath != AssetPath)
				{
					UE_LOG(LogOmniCodex, Warning,
						TEXT("IndexEntryMetadata: Duplicate Codex EntryTag '%s' detected ('%s' overrides '%s')."),
						*EntryTag.ToString(), *AssetPath.ToString(), *ExistingPath->ToString());
				}
			}
			EntryTagToAssetPathMap.Add(EntryTag, AssetPath);
			AssetPathToEntryTagMap.Add(AssetPath, EntryTag);
		}

		if (IsValid(LoadedEntry))
		{
			if (const TObjectPtr<UOC_CodexEntryData>* ExistingData = EntryTagToDataMap.Find(EntryTag))
			{
				if (ExistingData->Get() && ExistingData->Get() != LoadedEntry)
				{
					UE_LOG(LogOmniCodex, Warning,
						TEXT("IndexEntryMetadata: Duplicate loaded Codex EntryTag '%s' ('%s' overrides '%s')."),
						*EntryTag.ToString(), *GetNameSafe(LoadedEntry), *GetNameSafe(ExistingData->Get()));
				}
			}
			EntryTagToDataMap.Add(EntryTag, LoadedEntry);
		}
	}

	if (CategoryTag.IsValid())
	{
		if (AssetPath.IsValid())
		{
			TSet<FSoftObjectPath>& PathSet = CategoryAssetPathLookup.FindOrAdd(CategoryTag);
			if (!PathSet.Contains(AssetPath))
			{
				PathSet.Add(AssetPath);
				CategoryAssetPathDatabase.FindOrAdd(CategoryTag).EntryPaths.Add(AssetPath);
			}
		}

		if (IsValid(LoadedEntry))
		{
			TSet<const UOC_CodexEntryData*>& EntrySet = CategoryEntryLookup.FindOrAdd(CategoryTag);
			if (!EntrySet.Contains(LoadedEntry))
			{
				EntrySet.Add(LoadedEntry);
				CategoryDatabase.FindOrAdd(CategoryTag).Entries.Add(LoadedEntry);
			}
		}
	}

	if (EntryTag.IsValid() && RelatedItemTag.IsValid())
	{
		RelatedItemToEntryTagsMap.FindOrAdd(RelatedItemTag).AddTag(EntryTag);
		if (bUnlockOnFirstAcquisition)
		{
			FirstAcquisitionEntryTagsByItemTag.FindOrAdd(RelatedItemTag).AddTag(EntryTag);
		}
	}

	if (IsValid(LoadedEntry) && !RegistryDatabaseLookup.Contains(LoadedEntry))
	{
		RegistryDatabaseLookup.Add(LoadedEntry);
		RegistryDatabase.Add(LoadedEntry);
	}
}

bool UOC_CodexSubsystem::GrantEntryToPlayer(APlayerController* PlayerController, FGameplayTag EntryTag)
{
	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.RegistryAndUnlock.bEnableCodexSystem) return false;
	if (!IsValid(PlayerController) || !EntryTag.IsValid()) return false;
	if (!PlayerController->HasAuthority()) return false;

	UOC_CodexNetworkComponent* NetComp = PlayerController->FindComponentByClass<UOC_CodexNetworkComponent>();
	if (!NetComp)
	{
		UE_LOG(LogOmniCodex, Warning,
			TEXT("GrantEntryToPlayer: PlayerController '%s' is missing UOC_CodexNetworkComponent; failed to grant '%s'."),
			*GetNameSafe(PlayerController), *EntryTag.ToString());
		return false;
	}

	NetComp->ServerUnlockEntry(EntryTag);
	return NetComp->HasUnlockedEntry(EntryTag);
}

bool UOC_CodexSubsystem::UnlockEntryLocal(FGameplayTag EntryTag)
{
	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.RegistryAndUnlock.bEnableCodexSystem) return false;
	if (!EntryTag.IsValid()) return false;
	if (!EntryTag.MatchesTag(OmniCodexTags::TAG_Codex_Root)) return false;

	const UWorld* World = GetWorld();
	if (World && World->GetNetMode() == NM_Client)
	{
		UE_LOG(LogOmniCodex, Warning,
			TEXT("UnlockEntryLocal: Blocked direct client-side unlock for '%s'. Use server-authoritative GrantEntryToPlayer or ServerUnlockEntry."),
			*EntryTag.ToString());
		return false;
	}

	if (Config.RegistryAndUnlock.bEnableStrictRegisteredTagCheck && !IsRegisteredEntryTag(EntryTag)) return false;
	if (UnlockedFactsContainer.HasTagExact(EntryTag)) return false;

	const int32 MaxLimit = FMath::Clamp(Config.RegistryAndUnlock.MaxUnlockedEntriesLimit, 1, 65535);
	if (UnlockedFactsContainer.Num() >= MaxLimit) return false;

	UnlockedFactsContainer.AddTag(EntryTag);
	OnCodexEntryStateUpdated.Broadcast(EntryTag, true);
	OnCodexEntryStateChanged.Broadcast(EntryTag);

	if (!IsDedicatedServerContext() && Config.Persistence.bEnableDiskPersistence)
	{
		ScheduleAutoSave(Config);
	}
	return true;
}

void UOC_CodexSubsystem::ReplaceUnlockedEntriesFromServer(
	const TArray<FGameplayTag>& ServerEntries,
	const bool bExplicitSaveIntent,
	const bool bSuppressDiskAutoSave)
{
	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.RegistryAndUnlock.bEnableCodexSystem) return;

	const bool bRequireRegistered = Config.NetworkAndAntiCheat.bPruneUnregisteredTagsOnServerReplace;
	const int32 MaxLimit = FMath::Clamp(Config.RegistryAndUnlock.MaxUnlockedEntriesLimit, 1, 65535);

	FGameplayTagContainer ReplacedFacts;
	for (const FGameplayTag& EntryTag : ServerEntries)
	{
		if (ReplacedFacts.Num() >= MaxLimit) break;
		if (!EntryTag.IsValid() || !EntryTag.MatchesTag(OmniCodexTags::TAG_Codex_Root)) continue;
		if (bRequireRegistered && !IsRegisteredEntryTag(EntryTag)) continue;
		ReplacedFacts.AddTag(EntryTag);
	}

	TArray<FGameplayTag> OldTags;
	UnlockedFactsContainer.GetGameplayTagArray(OldTags);
	TArray<FGameplayTag> NewTags;
	ReplacedFacts.GetGameplayTagArray(NewTags);

	TSet<FGameplayTag> OldSet(OldTags);
	TSet<FGameplayTag> NewSet(NewTags);

	TArray<FGameplayTag> AddedTags;
	for (const FGameplayTag& Tag : NewSet)
	{
		if (!OldSet.Contains(Tag)) AddedTags.Add(Tag);
	}

	TArray<FGameplayTag> RemovedTags;
	for (const FGameplayTag& Tag : OldSet)
	{
		if (!NewSet.Contains(Tag)) RemovedTags.Add(Tag);
	}

	if (AddedTags.IsEmpty() && RemovedTags.IsEmpty()) return;

	UnlockedFactsContainer = MoveTemp(ReplacedFacts);

	for (const FGameplayTag& AddedTag : AddedTags)
	{
		OnCodexEntryStateUpdated.Broadcast(AddedTag, true);
		OnCodexEntryStateChanged.Broadcast(AddedTag);
	}
	for (const FGameplayTag& RemovedTag : RemovedTags)
	{
		OnCodexEntryStateUpdated.Broadcast(RemovedTag, false);
		OnCodexEntryStateChanged.Broadcast(RemovedTag);
	}

	const UWorld* World = GetWorld();
	const bool bHasLocalAuthority = World && (World->GetNetMode() == NM_Standalone || World->GetNetMode() == NM_ListenServer);
	const bool bShouldSave = !bSuppressDiskAutoSave
		&& !IsDedicatedServerContext()
		&& (bExplicitSaveIntent || bHasLocalAuthority)
		&& Config.Persistence.bEnableDiskPersistence;

	if (bShouldSave)
	{
		ScheduleAutoSave(Config);
	}
}

void UOC_CodexSubsystem::ScheduleAutoSave(const FOC_FeatureConfig& Config)
{
	bIsSaveDirty = true;
	const float DebounceSeconds = FMath::Clamp(Config.Persistence.AutoSaveDebounceSeconds, 0.0f, 60.0f);
	if (Config.Persistence.bEnableDebouncedAutoSave && DebounceSeconds > 0.0f)
	{
		if (UGameInstance* GI = GetGameInstance())
		{
			GI->GetTimerManager().SetTimer(SaveTimerHandle, this, &UOC_CodexSubsystem::OnSaveTimerTriggered, DebounceSeconds, false);
			return;
		}
	}

	SaveCodexInternal(TEXT(""), true);
}

void UOC_CodexSubsystem::SetActiveSaveSlotName(const FString& InSaveSlotName)
{
	ActiveSaveSlotOverride = InSaveSlotName;
}

void UOC_CodexSubsystem::ApplyLoadedTagsFromDisk(const TArray<FGameplayTag>& RawTags)
{
	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	const bool bRequireRegistered = Config.RegistryAndUnlock.bEnableStrictRegisteredTagCheck;
	const int32 MaxLimit = FMath::Clamp(Config.RegistryAndUnlock.MaxUnlockedEntriesLimit, 1, 65535);

	FGameplayTagContainer LoadedFacts;
	if (bIsSaveDirty)
	{
		LoadedFacts = UnlockedFactsContainer;
	}

	for (const FGameplayTag& Tag : RawTags)
	{
		if (LoadedFacts.Num() >= MaxLimit) break;
		if (!Tag.IsValid() || !Tag.MatchesTag(OmniCodexTags::TAG_Codex_Root)) continue;
		if (bRequireRegistered && !IsRegisteredEntryTag(Tag)) continue;
		LoadedFacts.AddTag(Tag);
	}

	UnlockedFactsContainer = MoveTemp(LoadedFacts);
	OnCodexStateReset.Broadcast();
}

void UOC_CodexSubsystem::LoadCodexFromDisk(const FString& SaveSlotName)
{
	if (IsDedicatedServerContext()) return;

	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.RegistryAndUnlock.bEnableCodexSystem || !Config.Persistence.bEnableDiskPersistence) return;

	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().ClearTimer(SaveTimerHandle);
	}

	const FString TargetSlot = ResolveSaveSlotName(SaveSlotName, Config);
	if (TargetSlot.IsEmpty()) return;

	const int32 UserIndex = FMath::Clamp(Config.Persistence.DefaultSaveUserIndex, 0, 16);

	if (!UGameplayStatics::DoesSaveGameExist(TargetSlot, UserIndex))
	{
		UnlockedFactsContainer.Reset();
		bIsSaveDirty = false;
		OnCodexStateReset.Broadcast();
		return;
	}

	UOC_CodexSaveGame* SaveInstance = Cast<UOC_CodexSaveGame>(UGameplayStatics::LoadGameFromSlot(TargetSlot, UserIndex));
	if (!SaveInstance)
	{
		UE_LOG(LogOmniCodex, Error,
			TEXT("LoadCodexFromDisk: Save slot '%s' (UserIndex=%d) exists on disk but failed to deserialize. Aborting load to preserve existing state and avoid overwriting corrupted save data."),
			*TargetSlot, UserIndex);
		return;
	}

	TArray<FGameplayTag> RawLoadedTags;
	SaveInstance->UnlockedFactsContainer.GetGameplayTagArray(RawLoadedTags);

	if (!bRegistryReady && Config.RegistryAndUnlock.bEnableStrictRegisteredTagCheck)
	{
		PendingRawLoadedTags = MoveTemp(RawLoadedTags);
		bHasPendingRawLoadedTags = true;
		return;
	}

	bIsSaveDirty = false;
	ApplyLoadedTagsFromDisk(RawLoadedTags);
}

void UOC_CodexSubsystem::SaveCodexToDisk(const FString& SaveSlotName)
{
	SaveCodexInternal(SaveSlotName, true);
}

void UOC_CodexSubsystem::SaveCodexToDiskAsync(const FString& SaveSlotName)
{
	SaveCodexInternal(SaveSlotName, false);
}

void UOC_CodexSubsystem::SaveCodexInternal(const FString& SaveSlotName, const bool bSynchronous)
{
	if (IsDedicatedServerContext()) return;

	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.Persistence.bEnableDiskPersistence) return;

	const FString TargetSlot = ResolveSaveSlotName(SaveSlotName, Config);
	if (TargetSlot.IsEmpty()) return;

	const int32 UserIndex = FMath::Clamp(Config.Persistence.DefaultSaveUserIndex, 0, 16);

	if (!bSynchronous && bAsyncSaveInFlight)
	{
		bPendingAsyncSaveRetry = true;
		PendingAsyncSaveSlotName = SaveSlotName;
		return;
	}

	UOC_CodexSaveGame* SaveInstance = Cast<UOC_CodexSaveGame>(
		UGameplayStatics::CreateSaveGameObject(UOC_CodexSaveGame::StaticClass()));
	if (!SaveInstance) return;

	SaveInstance->SaveVersion = UOC_CodexSaveGame::CurrentSaveVersion;
	SaveInstance->UnlockedFactsContainer = UnlockedFactsContainer;

	if (bSynchronous)
	{
		bPendingAsyncSaveRetry = false;
		PendingAsyncSaveSlotName.Reset();
		if (UGameplayStatics::SaveGameToSlot(SaveInstance, TargetSlot, UserIndex))
		{
			bIsSaveDirty = false;
		}
		else
		{
			UE_LOG(LogOmniCodex, Warning,
				TEXT("SaveCodexToDisk: Failed to save codex to slot '%s' (UserIndex=%d)."),
				*TargetSlot, UserIndex);
		}
		return;
	}

	bAsyncSaveInFlight = true;
	bIsSaveDirty = false;

	TWeakObjectPtr<UOC_CodexSubsystem> WeakThis(this);
	FAsyncSaveGameToSlotDelegate SavedDelegate;
	SavedDelegate.BindLambda([WeakThis](const FString& SavedSlot, const int32 SavedUserIndex, const bool bSuccess)
	{
		UOC_CodexSubsystem* Self = WeakThis.Get();
		if (!Self) return;

		Self->bAsyncSaveInFlight = false;
		if (!bSuccess)
		{
			Self->bIsSaveDirty = true;
			UE_LOG(LogOmniCodex, Warning,
				TEXT("SaveCodexToDiskAsync: Failed to save codex to slot '%s' (UserIndex=%d)."),
				*SavedSlot, SavedUserIndex);
			return;
		}

		if (Self->bPendingAsyncSaveRetry || Self->bIsSaveDirty)
		{
			const FString RetrySlot = Self->bPendingAsyncSaveRetry ? Self->PendingAsyncSaveSlotName : FString();
			Self->bPendingAsyncSaveRetry = false;
			Self->PendingAsyncSaveSlotName.Reset();
			Self->SaveCodexInternal(RetrySlot, false);
		}
	});

	UGameplayStatics::AsyncSaveGameToSlot(SaveInstance, TargetSlot, UserIndex, SavedDelegate);
}

void UOC_CodexSubsystem::OnSaveTimerTriggered()
{
	if (IsDedicatedServerContext()) return;
	if (bIsSaveDirty && UOC_DeveloperSettings::GetActiveConfig().Persistence.bEnableDiskPersistence)
	{
		SaveCodexInternal(TEXT(""), false);
	}
}

bool UOC_CodexSubsystem::IsEntryUnlocked(FGameplayTag EntryTag) const
{
	if (!UOC_DeveloperSettings::GetActiveConfig().RegistryAndUnlock.bEnableCodexSystem) return false;
	if (!EntryTag.IsValid()) return false;
	return UnlockedFactsContainer.HasTagExact(EntryTag);
}

bool UOC_CodexSubsystem::IsRegisteredEntryTag(FGameplayTag EntryTag) const
{
	return EntryTag.IsValid() && (EntryTagToAssetPathMap.Contains(EntryTag) || EntryTagToDataMap.Contains(EntryTag));
}

UOC_CodexEntryData* UOC_CodexSubsystem::FindEntryDataByTag(FGameplayTag EntryTag) const
{
	if (!EntryTag.IsValid()) return nullptr;
	const TObjectPtr<UOC_CodexEntryData>* FoundData = EntryTagToDataMap.Find(EntryTag);
	return (FoundData && IsValid(*FoundData)) ? FoundData->Get() : nullptr;
}

UOC_CodexEntryData* UOC_CodexSubsystem::FindOrLoadEntryDataByTag(FGameplayTag EntryTag)
{
	if (!EntryTag.IsValid()) return nullptr;
	if (UOC_CodexEntryData* Cached = FindEntryDataByTag(EntryTag)) return Cached;

	const FSoftObjectPath* AssetPath = EntryTagToAssetPathMap.Find(EntryTag);
	if (!AssetPath || !AssetPath->IsValid()) return nullptr;

	UOC_CodexEntryData* LoadedEntry = Cast<UOC_CodexEntryData>(AssetPath->TryLoad());
	if (!IsValid(LoadedEntry)) return nullptr;

	CacheLoadedEntry(LoadedEntry, LoadedEntry->CategoryTag, *AssetPath);
	return LoadedEntry;
}

TArray<FGameplayTag> UOC_CodexSubsystem::GetEntryTagsByRelatedItem(const FGameplayTag ItemTag) const
{
	if (!UOC_DeveloperSettings::GetActiveConfig().RegistryAndUnlock.bEnableCodexSystem) return TArray<FGameplayTag>();
	if (!ItemTag.IsValid()) return TArray<FGameplayTag>();

	TArray<FGameplayTag> Result;
	if (const FGameplayTagContainer* EntryTags = RelatedItemToEntryTagsMap.Find(ItemTag))
	{
		EntryTags->GetGameplayTagArray(Result);
		Result.Sort([](const FGameplayTag& A, const FGameplayTag& B)
		{
			return A.GetTagName().LexicalLess(B.GetTagName());
		});
	}
	return Result;
}

TArray<UOC_CodexEntryData*> UOC_CodexSubsystem::QueryEntriesByCategory(FGameplayTag CategoryTag)
{
	if (!UOC_DeveloperSettings::GetActiveConfig().RegistryAndUnlock.bEnableCodexSystem) return TArray<UOC_CodexEntryData*>();
	if (!CategoryTag.IsValid()) return TArray<UOC_CodexEntryData*>();

	TSet<UOC_CodexEntryData*> UniqueResults;

	for (const TPair<FGameplayTag, FOC_CodexEntryAssetPathArray>& Pair : CategoryAssetPathDatabase)
	{
		if (!Pair.Key.MatchesTag(CategoryTag)) continue;

		for (const FSoftObjectPath& EntryPath : Pair.Value.EntryPaths)
		{
			if (const FGameplayTag* MappedTag = AssetPathToEntryTagMap.Find(EntryPath))
			{
				if (UOC_CodexEntryData* CachedEntry = FindEntryDataByTag(*MappedTag))
				{
					UniqueResults.Add(CachedEntry);
					continue;
				}
			}

			if (UOC_CodexEntryData* Entry = Cast<UOC_CodexEntryData>(EntryPath.TryLoad()))
			{
				UniqueResults.Add(Entry);
				CacheLoadedEntry(Entry, Pair.Key, EntryPath);
			}
		}
	}

	for (const TPair<FGameplayTag, FOC_CodexEntryArray>& Pair : CategoryDatabase)
	{
		if (!Pair.Key.MatchesTag(CategoryTag)) continue;

		for (UOC_CodexEntryData* Entry : Pair.Value.Entries)
		{
			if (IsValid(Entry)) UniqueResults.Add(Entry);
		}
	}

	TArray<UOC_CodexEntryData*> SortedResults = UniqueResults.Array();
	Algo::Sort(SortedResults, [](const UOC_CodexEntryData* A, const UOC_CodexEntryData* B)
	{
		if (!A || !B) return A != nullptr;
		if (A->EntryTag != B->EntryTag)
		{
			return A->EntryTag.GetTagName().LexicalLess(B->EntryTag.GetTagName());
		}
		return A->GetFName().LexicalLess(B->GetFName());
	});
	return SortedResults;
}

void UOC_CodexSubsystem::ReleaseLoadedEntryCache()
{
	RegistryDatabase.Reset();
	RegistryDatabaseLookup.Reset();
	CategoryDatabase.Reset();
	CategoryEntryLookup.Reset();
	EntryTagToDataMap.Reset();
}

TArray<FGameplayTag> UOC_CodexSubsystem::GetFirstAcquisitionItemTags() const
{
	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.RegistryAndUnlock.bEnableCodexSystem || !Config.RegistryAndUnlock.bEnableFirstAcquisitionUnlock) return TArray<FGameplayTag>();

	TArray<FGameplayTag> Result;
	FirstAcquisitionEntryTagsByItemTag.GetKeys(Result);
	Result.Sort([](const FGameplayTag& A, const FGameplayTag& B)
	{
		return A.GetTagName().LexicalLess(B.GetTagName());
	});
	return Result;
}

TArray<FGameplayTag> UOC_CodexSubsystem::GetFirstAcquisitionEntryTags(const FGameplayTag ItemTag) const
{
	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.RegistryAndUnlock.bEnableCodexSystem || !Config.RegistryAndUnlock.bEnableFirstAcquisitionUnlock) return TArray<FGameplayTag>();
	if (!ItemTag.IsValid()) return TArray<FGameplayTag>();

	TArray<FGameplayTag> Result;
	if (const FGameplayTagContainer* EntryTags = FirstAcquisitionEntryTagsByItemTag.Find(ItemTag))
	{
		EntryTags->GetGameplayTagArray(Result);
		Result.Sort([](const FGameplayTag& A, const FGameplayTag& B)
		{
			return A.GetTagName().LexicalLess(B.GetTagName());
		});
	}
	return Result;
}

#if WITH_DEV_AUTOMATION_TESTS
void UOC_CodexSubsystem::AddTestEntry(FGameplayTag EntryTag, UOC_CodexEntryData* EntryData)
{
	if (!EntryTag.IsValid() || !IsValid(EntryData)) return;

	EntryData->EntryTag = EntryTag;
	IndexEntryMetadata(
		EntryTag,
		EntryData->CategoryTag,
		EntryData->RelatedItemTag,
		EntryData->bUnlockOnFirstAcquisition,
		FSoftObjectPath(),
		EntryData);
}

void UOC_CodexSubsystem::ResetForAutomationTest(const bool bClearRegistryCache)
{
	ClearUnlockedFactsForTest();

	ActiveSaveSlotOverride.Reset();
	bAsyncSaveInFlight = false;
	bPendingAsyncSaveRetry = false;
	PendingAsyncSaveSlotName.Reset();
	bPendingAutoLoadAfterRegistryReady = false;
	bHasPendingRawLoadedTags = false;
	PendingRawLoadedTags.Reset();

	if (bClearRegistryCache)
	{
		bRegistryReady = true;
		RegistryDatabase.Reset();
		RegistryDatabaseLookup.Reset();
		CategoryDatabase.Reset();
		CategoryEntryLookup.Reset();
		EntryTagToDataMap.Reset();
		EntryTagToAssetPathMap.Reset();
		AssetPathToEntryTagMap.Reset();
		CategoryAssetPathDatabase.Reset();
		CategoryAssetPathLookup.Reset();
		FirstAcquisitionEntryTagsByItemTag.Reset();
		RelatedItemToEntryTagsMap.Reset();
	}
}

void UOC_CodexSubsystem::ClearUnlockedFactsForTest()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().ClearTimer(SaveTimerHandle);
	}
	bIsSaveDirty = false;
	UnlockedFactsContainer.Reset();
}
#endif
