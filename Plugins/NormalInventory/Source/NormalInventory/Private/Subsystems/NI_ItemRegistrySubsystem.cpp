#include "Subsystems/NI_ItemRegistrySubsystem.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Data/NI_ItemDefinition.h"
#include "Settings/NI_DeveloperSettings.h"
#include "Solvers/NI_InventoryIconLoader.h"

void UNI_ItemRegistrySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	RebuildDefinitionCache();

	TWeakObjectPtr<UNI_ItemRegistrySubsystem> WeakThis(this);
	if (UAssetManager::IsInitialized())
	{
		UAssetManager::CallOrRegister_OnCompletedInitialScan(
			FSimpleMulticastDelegate::FDelegate::CreateLambda([WeakThis]()
			{
				if (UNI_ItemRegistrySubsystem* Self = WeakThis.Get())
				{
					Self->RebuildDefinitionCache();
				}
			}));
	}

	if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
	{
		if (AssetRegistry->IsLoadingAssets())
		{
			AssetRegistryFilesLoadedHandle = AssetRegistry->OnFilesLoaded().AddLambda([WeakThis]()
			{
				if (UNI_ItemRegistrySubsystem* Self = WeakThis.Get())
				{
					Self->RebuildDefinitionCache();
				}
			});
		}
	}
}

void UNI_ItemRegistrySubsystem::Deinitialize()
{
	if (AssetRegistryFilesLoadedHandle.IsValid())
	{
		if (IAssetRegistry* AssetRegistry = IAssetRegistry::Get())
		{
			AssetRegistry->OnFilesLoaded().Remove(AssetRegistryFilesLoadedHandle);
		}
		AssetRegistryFilesLoadedHandle.Reset();
	}

	for (TSharedPtr<FStreamableHandle>& Handle : ActivePreloadHandles)
	{
		if (Handle.IsValid()) Handle->CancelHandle();
	}
	ActivePreloadHandles.Reset();

	DefinitionsByTag.Reset();
	AssetIdByTag.Reset();
	bCacheBuilt = false;
#if WITH_EDITOR
	bool bOtherPieWorldExists = false;
	if (GEngine)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::PIE && Context.OwningGameInstance != GetGameInstance())
			{
				bOtherPieWorldExists = true;
				break;
			}
		}
	}
	if (!bOtherPieWorldExists)
	{
		NI_InventoryIconLoader::ClearHandleCache();
	}
#else
	NI_InventoryIconLoader::ClearHandleCache();
#endif
	Super::Deinitialize();
}

void UNI_ItemRegistrySubsystem::RebuildDefinitionCache()
{
	AssetIdByTag.Reset();
	DefinitionsByTag.Reset();

	UAssetManager& AssetManager = UAssetManager::Get();

	TArray<FAssetData> AssetDataList;
	AssetManager.GetPrimaryAssetDataList(UNI_ItemDefinition::PrimaryAssetType,
		AssetDataList);

	for (const FAssetData& AssetData : AssetDataList)
	{
		FString TagName;
		if (!AssetData.GetTagValue(UNI_ItemDefinition::ItemTagAssetRegistryTag,
				TagName))
		{
			continue;
		}
		if (TagName.IsEmpty()) continue;

		const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(*TagName), false);
		if (!Tag.IsValid()) continue;

		const FPrimaryAssetId AssetId = AssetData.GetPrimaryAssetId();
		if (!AssetId.IsValid()) continue;

		if (const FPrimaryAssetId* ExistingAssetId = AssetIdByTag.Find(Tag);
			ExistingAssetId && *ExistingAssetId != AssetId)
		{
			const bool bNewIsGameAsset = AssetData.PackageName.ToString().StartsWith(TEXT("/Game/"));
			const FSoftObjectPath ExistingPath = AssetManager.GetPrimaryAssetPath(*ExistingAssetId);
			const bool bExistingIsGameAsset = ExistingPath.GetLongPackageName().StartsWith(TEXT("/Game/"));

			if (bExistingIsGameAsset && !bNewIsGameAsset)
			{
				UE_LOG(LogTemp, Verbose,
					TEXT("[NI ItemRegistry] Ignoring plugin/demo ItemTag '%s' from '%s' in favor of project asset '%s'."),
					*Tag.ToString(), *AssetId.ToString(), *ExistingAssetId->ToString());
				continue;
			}
			if (bNewIsGameAsset && !bExistingIsGameAsset)
			{
				UE_LOG(LogTemp, Verbose,
					TEXT("[NI ItemRegistry] Project asset '%s' overrides plugin/demo ItemTag '%s' (was '%s')."),
					*AssetId.ToString(), *Tag.ToString(), *ExistingAssetId->ToString());
				DefinitionsByTag.Remove(Tag);
			}
			else
			{
				UE_LOG(LogTemp, Error,
					TEXT("[NI ItemRegistry] Duplicate ItemTag '%s' registered by '%s' (already mapped to '%s')."),
					*Tag.ToString(), *AssetId.ToString(), *ExistingAssetId->ToString());
			}
		}

		AssetIdByTag.Add(Tag, AssetId);

		if (UNI_ItemDefinition* LoadedDefinition =
			AssetManager.GetPrimaryAssetObject<UNI_ItemDefinition>(AssetId))
		{
			DefinitionsByTag.Add(Tag, LoadedDefinition);
		}
	}

	bCacheBuilt = true;
}

void UNI_ItemRegistrySubsystem::RegisterItemDefinition(
	UNI_ItemDefinition* Definition)
{
	if (!IsValid(Definition) || !Definition->GetItemTag().IsValid()) return;
	if (!bCacheBuilt) RebuildDefinitionCache();

	const FGameplayTag Tag = Definition->GetItemTag();
	DefinitionsByTag.Add(Tag, Definition);
	AssetIdByTag.Add(Tag, Definition->GetPrimaryAssetId());
}

UNI_ItemDefinition* UNI_ItemRegistrySubsystem::LoadDefinitionForTag(FGameplayTag ItemTag)
{
	const FPrimaryAssetId* AssetId = AssetIdByTag.Find(ItemTag);
	if (!AssetId || !AssetId->IsValid()) return nullptr;

	UAssetManager& AssetManager = UAssetManager::Get();
	const FSoftObjectPath AssetPath = AssetManager.GetPrimaryAssetPath(*AssetId);
	if (!AssetPath.IsValid()) return nullptr;

	UNI_ItemDefinition* Definition = Cast<UNI_ItemDefinition>(AssetPath.TryLoad());
	if (IsValid(Definition))
	{
		DefinitionsByTag.Add(ItemTag, Definition);
	}
	return Definition;
}

UNI_ItemDefinition* UNI_ItemRegistrySubsystem::FindItemDefinition(
	FGameplayTag ItemTag)
{
	if (!ItemTag.IsValid()) return nullptr;
	if (!bCacheBuilt) RebuildDefinitionCache();

	if (const TObjectPtr<UNI_ItemDefinition>* Cached =
		DefinitionsByTag.Find(ItemTag))
	{
		if (IsValid(Cached->Get())) return Cached->Get();
		DefinitionsByTag.Remove(ItemTag);
	}

	return LoadDefinitionForTag(ItemTag);
}

TSharedPtr<FStreamableHandle> UNI_ItemRegistrySubsystem::PreloadItemDefinitions(
	const TArray<FGameplayTag>& ItemTags, FStreamableDelegate OnComplete)
{
	if (!UNI_DeveloperSettings::GetActiveConfig().WorldDropAndPickup.bEnablePickupActorPreloading)
	{
		if (OnComplete.IsBound()) OnComplete.Execute();
		return nullptr;
	}

	if (!bCacheBuilt) RebuildDefinitionCache();

	UAssetManager& AssetManager = UAssetManager::Get();
	TArray<FPrimaryAssetId> AssetIdsToLoad;
	AssetIdsToLoad.Reserve(ItemTags.Num());
	for (const FGameplayTag& Tag : ItemTags)
	{
		if (!Tag.IsValid()) continue;
		const FPrimaryAssetId* AssetId = AssetIdByTag.Find(Tag);
		if (!AssetId || !AssetId->IsValid()) continue;
		if (AssetManager.GetPrimaryAssetPath(*AssetId).IsValid())
		{
			AssetIdsToLoad.AddUnique(*AssetId);
		}
	}

	if (AssetIdsToLoad.IsEmpty())
	{
		if (OnComplete.IsBound()) OnComplete.Execute();
		return nullptr;
	}

	const TWeakObjectPtr<UNI_ItemRegistrySubsystem> WeakThis(this);
	const TArray<FGameplayTag> TagsCopy = ItemTags;
	FStreamableDelegate Wrapped = FStreamableDelegate::CreateLambda(
		[WeakThis, TagsCopy, OnComplete]()
		{
			if (UNI_ItemRegistrySubsystem* Self = WeakThis.Get())
			{
				UAssetManager& AM = UAssetManager::Get();
				for (const FGameplayTag& Tag : TagsCopy)
				{
					if (!Tag.IsValid() || Self->DefinitionsByTag.Contains(Tag)) continue;
					const FPrimaryAssetId* AssetId = Self->AssetIdByTag.Find(Tag);
					if (!AssetId || !AssetId->IsValid()) continue;

					UNI_ItemDefinition* ResolvedDef =
						AM.GetPrimaryAssetObject<UNI_ItemDefinition>(*AssetId);
					if (!IsValid(ResolvedDef))
					{
						const FSoftObjectPath AssetPath = AM.GetPrimaryAssetPath(*AssetId);
						if (AssetPath.IsValid())
						{
							ResolvedDef = Cast<UNI_ItemDefinition>(AssetPath.ResolveObject());
						}
					}
					if (IsValid(ResolvedDef))
					{
						Self->DefinitionsByTag.Add(Tag, ResolvedDef);
					}
				}
			}
			if (OnComplete.IsBound()) OnComplete.Execute();
		});

	static const TArray<FName> LoadBundles = { FName(TEXT("Game")), FName(TEXT("UI")) };
	TSharedPtr<FStreamableHandle> Handle = AssetManager.LoadPrimaryAssets(
		AssetIdsToLoad, LoadBundles, MoveTemp(Wrapped));
	if (Handle.IsValid())
	{
		ActivePreloadHandles.RemoveAll([](const TSharedPtr<FStreamableHandle>& Existing)
		{
			return !Existing.IsValid() || Existing->WasCanceled();
		});
		ActivePreloadHandles.Add(Handle);
	}
	return Handle;
}

TSharedPtr<FStreamableHandle> UNI_ItemRegistrySubsystem::PreloadPickupActorClasses(
	const TArray<FGameplayTag>& ItemTags, FStreamableDelegate OnComplete)
{
	if (!UNI_DeveloperSettings::GetActiveConfig().WorldDropAndPickup.bEnablePickupActorPreloading)
	{
		if (OnComplete.IsBound()) OnComplete.Execute();
		return nullptr;
	}

	if (!bCacheBuilt) RebuildDefinitionCache();

	const TWeakObjectPtr<UNI_ItemRegistrySubsystem> WeakThis(this);
	const TArray<FGameplayTag> TagsCopy = ItemTags;

	return PreloadItemDefinitions(ItemTags, FStreamableDelegate::CreateLambda(
		[WeakThis, TagsCopy, OnComplete]() mutable
		{
			UNI_ItemRegistrySubsystem* Self = WeakThis.Get();
			if (!Self)
			{
				if (OnComplete.IsBound()) OnComplete.Execute();
				return;
			}

			UAssetManager& AM = UAssetManager::Get();
			TArray<FSoftObjectPath> ClassPaths;
			for (const FGameplayTag& Tag : TagsCopy)
			{
				if (!Tag.IsValid()) continue;
				UNI_ItemDefinition* Def = nullptr;
				if (const TObjectPtr<UNI_ItemDefinition>* Cached = Self->DefinitionsByTag.Find(Tag))
				{
					Def = Cached->Get();
				}
				if (!IsValid(Def))
				{
					if (const FPrimaryAssetId* AssetId = Self->AssetIdByTag.Find(Tag);
						AssetId && AssetId->IsValid())
					{
						Def = AM.GetPrimaryAssetObject<UNI_ItemDefinition>(*AssetId);
						if (!IsValid(Def))
						{
							const FSoftObjectPath AssetPath = AM.GetPrimaryAssetPath(*AssetId);
							if (AssetPath.IsValid())
							{
								Def = Cast<UNI_ItemDefinition>(AssetPath.ResolveObject());
							}
						}
					}
				}
				if (IsValid(Def))
				{
					const FSoftObjectPath Path = Def->GetPickupActorClass().ToSoftObjectPath();
					if (Path.IsValid())
					{
						ClassPaths.AddUnique(Path);
					}
				}
			}

			if (ClassPaths.IsEmpty())
			{
				if (OnComplete.IsBound()) OnComplete.Execute();
				return;
			}

			TSharedPtr<FStreamableHandle> ClassHandle =
				AM.GetStreamableManager().RequestAsyncLoad(
					ClassPaths, MoveTemp(OnComplete));
			if (ClassHandle.IsValid())
			{
				Self->ActivePreloadHandles.RemoveAll([](const TSharedPtr<FStreamableHandle>& Existing)
				{
					return !Existing.IsValid() || Existing->WasCanceled();
				});
				Self->ActivePreloadHandles.Add(MoveTemp(ClassHandle));
			}
		}));
}

UNI_ItemRegistrySubsystem* UNI_ItemRegistrySubsystem::Get(
	const UObject* WorldContextObject)
{
	if (!IsValid(WorldContextObject)) return nullptr;

	if (const UWorld* World = WorldContextObject->GetWorld())
	{
		if (UGameInstance* GameInstance = World->GetGameInstance()) return GameInstance->GetSubsystem<UNI_ItemRegistrySubsystem>();
	}

	return nullptr;
}

UNI_ItemDefinition* UNI_ItemRegistrySubsystem::FindDefinition(
	const UObject* WorldContextObject, FGameplayTag ItemTag)
{
	if (UNI_ItemRegistrySubsystem* Registry = Get(WorldContextObject))
	{
		if (!Registry->bCacheBuilt)
		{
			Registry->RebuildDefinitionCache();
		}

		return Registry->FindItemDefinition(ItemTag);
	}

	return nullptr;
}
