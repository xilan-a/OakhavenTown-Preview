// Copyright Cooker Project. All Rights Reserved.

#include "Components/OC_CodexNetworkComponent.h"

#include "Data/OC_CodexEntryData.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "OmniCodex.h"
#include "Ports/OC_CodexDisplayableInterface.h"
#include "Settings/OC_DeveloperSettings.h"
#include "Subsystems/OC_CodexSubsystem.h"
#include "Types/OC_CodexFragments.h"

UOC_CodexNetworkComponent::UOC_CodexNetworkComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UOC_CodexNetworkComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(UOC_CodexNetworkComponent, UnlockedEntries, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UOC_CodexNetworkComponent, ReplicatedStateVersion, COND_OwnerOnly);
}

UGameInstance* UOC_CodexNetworkComponent::ResolveGameInstance() const
{
	if (const UWorld* World = GetWorld())
	{
		if (UGameInstance* WorldGI = World->GetGameInstance()) return WorldGI;
	}
	if (const AActor* OwnerActor = GetOwner())
	{
		if (UGameInstance* OwnerGI = OwnerActor->GetGameInstance()) return OwnerGI;
	}
	return UGameplayStatics::GetGameInstance(this);
}

void UOC_CodexNetworkComponent::RebuildUnlockedEntryLookup()
{
	UnlockedEntryLookup.Reset();
	UnlockedEntryLookup.Reserve(UnlockedEntries.Num());
	for (const FGameplayTag& Tag : UnlockedEntries)
	{
		if (Tag.IsValid()) UnlockedEntryLookup.Add(Tag);
	}
}

void UOC_CodexNetworkComponent::SyncReplicatedStateToLocalSubsystem()
{
	RebuildUnlockedEntryLookup();

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController()) return;

	UGameInstance* GameInstance = ResolveGameInstance();
	if (!GameInstance) return;

	if (UOC_CodexSubsystem* CodexSubsystem = GameInstance->GetSubsystem<UOC_CodexSubsystem>())
	{
		CodexSubsystem->ReplaceUnlockedEntriesFromServer(UnlockedEntries);
	}
}

void UOC_CodexNetworkComponent::BeginPlay()
{
	Super::BeginPlay();

	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.RegistryAndUnlock.bEnableCodexSystem) return;

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC) return;

	if (PC->HasAuthority())
	{
		if (PC->IsLocalController() && UnlockedEntries.IsEmpty())
		{
			if (UGameInstance* GameInstance = ResolveGameInstance())
			{
				if (UOC_CodexSubsystem* CodexSubsystem = GameInstance->GetSubsystem<UOC_CodexSubsystem>())
				{
					TArray<FGameplayTag> LocalTags;
					CodexSubsystem->GetUnlockedFactsContainer().GetGameplayTagArray(LocalTags);

					const int32 MaxLimit = FMath::Clamp(Config.RegistryAndUnlock.MaxUnlockedEntriesLimit, 1, 65535);
					for (const FGameplayTag& Tag : LocalTags)
					{
						if (UnlockedEntries.Num() >= MaxLimit) break;
						if (!Tag.IsValid() || !Tag.MatchesTag(OmniCodexTags::TAG_Codex_Root)) continue;
						if (UnlockedEntryLookup.Contains(Tag)) continue;
						UnlockedEntryLookup.Add(Tag);
						UnlockedEntries.Add(Tag);
					}
				}
			}
		}
		else
		{
			RebuildUnlockedEntryLookup();
		}

		// Ensure remote clients always receive an initial reconciliation signal even if UnlockedEntries is empty.
		if (!PC->IsLocalController() && ReplicatedStateVersion == 0)
		{
			++ReplicatedStateVersion;
		}
	}
	else
	{
		RebuildUnlockedEntryLookup();
	}
}

void UOC_CodexNetworkComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	InventoryRestoreDepth = 0;
	bHasProcessedInitialSync = false;
	Super::EndPlay(EndPlayReason);
}

bool UOC_CodexNetworkComponent::HasUnlockedEntry(const FGameplayTag EntryTag) const
{
	if (!EntryTag.IsValid()) return false;
	return UnlockedEntryLookup.Contains(EntryTag);
}

void UOC_CodexNetworkComponent::NotifyActorInteracted(AActor* InteractedActor)
{
	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.RegistryAndUnlock.bEnableCodexSystem || !Config.RegistryAndUnlock.bEnableInteractionUnlock) return;
	if (!IsValid(InteractedActor)) return;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	if (!InteractedActor->GetClass()->ImplementsInterface(UOC_CodexDisplayableInterface::StaticClass())) return;

	const UOC_CodexEntryData* EntryData = IOC_CodexDisplayableInterface::Execute_GetCodexEntryData(InteractedActor);
	if (IsValid(EntryData) && EntryData->EntryTag.IsValid())
	{
		ServerUnlockEntry(EntryData->EntryTag);
	}
}

void UOC_CodexNetworkComponent::NotifyItemAcquired(FGameplayTag ItemTag, int32 NewCount)
{
	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.RegistryAndUnlock.bEnableCodexSystem || !Config.RegistryAndUnlock.bEnableFirstAcquisitionUnlock) return;
	if (IsInventoryRestoreInProgress()) return;
	if (!ItemTag.IsValid() || NewCount <= 0) return;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	UGameInstance* GameInstance = ResolveGameInstance();
	if (!GameInstance) return;

	UOC_CodexSubsystem* CodexSubsystem = GameInstance->GetSubsystem<UOC_CodexSubsystem>();
	if (!CodexSubsystem) return;

	for (const FGameplayTag& EntryTag : CodexSubsystem->GetFirstAcquisitionEntryTags(ItemTag))
	{
		if (!EntryTag.IsValid()) continue;
		if (UnlockedEntryLookup.Contains(EntryTag)) continue;
		ServerUnlockEntry(EntryTag);
	}
}

void UOC_CodexNetworkComponent::SetInventoryRestoreInProgress(const bool bInProgress)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) return;

	if (bInProgress)
	{
		++InventoryRestoreDepth;
	}
	else if (InventoryRestoreDepth > 0)
	{
		--InventoryRestoreDepth;
	}
	else
	{
		UE_LOG(LogOmniCodex, Warning,
			TEXT("SetInventoryRestoreInProgress(false) called with depth already 0 on '%s'."),
			*GetNameSafe(GetOwner()));
	}
}

void UOC_CodexNetworkComponent::ServerUnlockEntry(FGameplayTag EntryTag)
{
	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.RegistryAndUnlock.bEnableCodexSystem) return;
	if (!EntryTag.IsValid() || !EntryTag.MatchesTag(OmniCodexTags::TAG_Codex_Root)) return;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	UGameInstance* GameInstance = ResolveGameInstance();
	if (!GameInstance) return;

	UOC_CodexSubsystem* CodexSubsystem = GameInstance->GetSubsystem<UOC_CodexSubsystem>();
	if (!CodexSubsystem) return;
	if (Config.RegistryAndUnlock.bEnableStrictRegisteredTagCheck && !CodexSubsystem->IsRegisteredEntryTag(EntryTag)) return;

	if (UnlockedEntryLookup.Contains(EntryTag)) return;

	const int32 MaxLimit = FMath::Clamp(Config.RegistryAndUnlock.MaxUnlockedEntriesLimit, 1, 65535);
	if (UnlockedEntries.Num() >= MaxLimit) return;

	UnlockedEntries.Add(EntryTag);
	UnlockedEntryLookup.Add(EntryTag);
	++ReplicatedStateVersion;

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (PC && PC->IsLocalController())
	{
		CodexSubsystem->ReplaceUnlockedEntriesFromServer(UnlockedEntries);
	}
}

void UOC_CodexNetworkComponent::ServerRestoreUnlockedEntries(const TArray<FGameplayTag>& InEntries, const bool bAllowDiskAutoSave)
{
	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.RegistryAndUnlock.bEnableCodexSystem) return;
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;

	UGameInstance* GameInstance = ResolveGameInstance();
	if (!GameInstance) return;

	UOC_CodexSubsystem* CodexSubsystem = GameInstance->GetSubsystem<UOC_CodexSubsystem>();
	if (!CodexSubsystem) return;

	const bool bRequireRegistered = Config.RegistryAndUnlock.bEnableStrictRegisteredTagCheck;
	const int32 MaxLimit = FMath::Clamp(Config.RegistryAndUnlock.MaxUnlockedEntriesLimit, 1, 65535);

	TArray<FGameplayTag> SanitizedEntries;
	TSet<FGameplayTag> SanitizedLookup;
	SanitizedEntries.Reserve(FMath::Min(InEntries.Num(), MaxLimit));
	SanitizedLookup.Reserve(FMath::Min(InEntries.Num(), MaxLimit));

	for (const FGameplayTag& Tag : InEntries)
	{
		if (SanitizedEntries.Num() >= MaxLimit) break;
		if (!Tag.IsValid() || !Tag.MatchesTag(OmniCodexTags::TAG_Codex_Root)) continue;
		if (bRequireRegistered && !CodexSubsystem->IsRegisteredEntryTag(Tag)) continue;
		if (SanitizedLookup.Contains(Tag)) continue;

		SanitizedLookup.Add(Tag);
		SanitizedEntries.Add(Tag);
	}

	UnlockedEntries = MoveTemp(SanitizedEntries);
	UnlockedEntryLookup = MoveTemp(SanitizedLookup);
	++ReplicatedStateVersion;

	GetOwner()->ForceNetUpdate();

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (PC && PC->IsLocalController())
	{
		CodexSubsystem->ReplaceUnlockedEntriesFromServer(UnlockedEntries, bAllowDiskAutoSave, !bAllowDiskAutoSave);
	}
}

void UOC_CodexNetworkComponent::RequestInitialSyncFromLocalSubsystem()
{
	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.RegistryAndUnlock.bEnableCodexSystem || !Config.NetworkAndAntiCheat.bEnableClientInitialSync) return;

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController()) return;

	UGameInstance* GameInstance = ResolveGameInstance();
	if (!GameInstance) return;

	const UOC_CodexSubsystem* CodexSubsystem = GameInstance->GetSubsystem<UOC_CodexSubsystem>();
	if (!CodexSubsystem) return;

	TArray<FGameplayTag> LocalEntries;
	CodexSubsystem->GetUnlockedFactsContainer().GetGameplayTagArray(LocalEntries);

	const int32 MaxBatchSize = FMath::Clamp(Config.NetworkAndAntiCheat.MaxClientSyncBatchSize, 1, 65535);
	if (LocalEntries.Num() > MaxBatchSize)
	{
		LocalEntries.SetNum(MaxBatchSize);
	}

	Server_SyncInitialUnlockedEntries(LocalEntries);
}

void UOC_CodexNetworkComponent::Server_SyncInitialUnlockedEntries_Implementation(const TArray<FGameplayTag>& ClientEntries)
{
	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	if (!Config.RegistryAndUnlock.bEnableCodexSystem || !Config.NetworkAndAntiCheat.bEnableClientInitialSync) return;

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC) return;

	if (bHasProcessedInitialSync)
	{
		UE_LOG(LogOmniCodex, Warning,
			TEXT("Server_SyncInitialUnlockedEntries: Duplicate initial sync request ignored for '%s'."),
			*GetNameSafe(PC));
		return;
	}
	bHasProcessedInitialSync = true;

	UGameInstance* GameInstance = ResolveGameInstance();
	if (!GameInstance) return;

	UOC_CodexSubsystem* CodexSubsystem = GameInstance->GetSubsystem<UOC_CodexSubsystem>();
	if (!CodexSubsystem) return;

	const bool bCheckRegistered = Config.NetworkAndAntiCheat.bEnableStrictClientSyncValidation
		&& Config.RegistryAndUnlock.bEnableStrictRegisteredTagCheck;

	int32 InvalidOrOutOfDomainCount = 0;
	int32 UnregisteredCount = 0;
	int32 UnauthorizedCount = 0;
	FGameplayTag FirstUnauthorizedTag;

	for (const FGameplayTag& Tag : ClientEntries)
	{
		if (!Tag.IsValid() || !Tag.MatchesTag(OmniCodexTags::TAG_Codex_Root))
		{
			++InvalidOrOutOfDomainCount;
			continue;
		}
		if (bCheckRegistered && !CodexSubsystem->IsRegisteredEntryTag(Tag))
		{
			++UnregisteredCount;
			continue;
		}
		if (!UnlockedEntryLookup.Contains(Tag))
		{
			if (UnauthorizedCount == 0) FirstUnauthorizedTag = Tag;
			++UnauthorizedCount;
		}
	}

	if (InvalidOrOutOfDomainCount > 0 || UnregisteredCount > 0)
	{
		UE_LOG(LogOmniCodex, Warning,
			TEXT("Server_SyncInitialUnlockedEntries: Ignored %d invalid/out-of-domain and %d unregistered tag(s) from '%s'."),
			InvalidOrOutOfDomainCount, UnregisteredCount, *GetNameSafe(PC));
	}

	if (UnauthorizedCount > 0)
	{
		UE_LOG(LogOmniCodex, Warning,
			TEXT("Server_SyncInitialUnlockedEntries: Client '%s' attempted to sync unauthorized codex entry tag(s) (Count=%d, First='%s')."),
			*GetNameSafe(PC), UnauthorizedCount, *FirstUnauthorizedTag.ToString());
	}

	++ReplicatedStateVersion;
	PC->ForceNetUpdate();

	if (PC->IsLocalController())
	{
		CodexSubsystem->ReplaceUnlockedEntriesFromServer(UnlockedEntries);
	}
}

bool UOC_CodexNetworkComponent::Server_SyncInitialUnlockedEntries_Validate(const TArray<FGameplayTag>& ClientEntries)
{
	const FOC_FeatureConfig Config = UOC_DeveloperSettings::GetActiveConfig();
	const int32 MaxBatchSize = FMath::Clamp(Config.NetworkAndAntiCheat.MaxClientSyncBatchSize, 1, 65535);
	return ClientEntries.Num() <= MaxBatchSize;
}

void UOC_CodexNetworkComponent::OnRep_UnlockedEntries()
{
	SyncReplicatedStateToLocalSubsystem();
}

void UOC_CodexNetworkComponent::OnRep_ReplicatedStateVersion()
{
	SyncReplicatedStateToLocalSubsystem();
}
