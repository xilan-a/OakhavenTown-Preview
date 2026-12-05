// Copyright Epic Games, Inc. All Rights Reserved.

#include "Subsystems/HB_BuildAssetRegistry.h"

#include "AssetRegistry/AssetData.h"
#include "Data/HB_AssetDefinitions.h"
#include "Data/HBF_PlantAssetDefinition.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "GameplayTagsManager.h"
#include "HomelandBuilderLog.h"

UHB_BuildAssetRegistry* UHB_BuildAssetRegistry::Get(const UObject* WorldContext)
{
	if (!WorldContext) return nullptr;

	if (UWorld* World = WorldContext->GetWorld())
	{
		if (UGameInstance* GameInstance = World->GetGameInstance())
		{
			return GameInstance->GetSubsystem<UHB_BuildAssetRegistry>();
		}
	}
	return nullptr;
}

void UHB_BuildAssetRegistry::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	RebuildIndex();
}

void UHB_BuildAssetRegistry::Deinitialize()
{
	ItemTagToAssetId.Reset();
	AssetIdToItemTag.Reset();
	CachedDefinitions.Reset();
	Super::Deinitialize();
}

FGameplayTag UHB_BuildAssetRegistry::ResolveItemTagFromAssetId(const FPrimaryAssetId& AssetId) const
{
	if (!AssetId.IsValid()) return FGameplayTag::EmptyTag;

	// 1. 优先读取已缓存或已在内存中的资产对象（绝不原地修改已加载 DataAsset，P1-20）
	UBuildingAssetDefinition* LoadedDef = nullptr;
	if (const TObjectPtr<UBuildingAssetDefinition>* Cached = CachedDefinitions.Find(AssetId))
	{
		LoadedDef = Cached->Get();
	}

	UAssetManager& AssetManager = UAssetManager::Get();
	if (!LoadedDef)
	{
		LoadedDef = Cast<UBuildingAssetDefinition>(AssetManager.GetPrimaryAssetObject(AssetId));
		if (LoadedDef) CachedDefinitions.Add(AssetId, LoadedDef);
	}

	if (LoadedDef)
	{
		if (const UHBF_PlantAssetDefinition* PlantDef = Cast<UHBF_PlantAssetDefinition>(LoadedDef))
		{
			if (PlantDef->InventoryItemTag.IsValid())
			{
				UE_LOG(LogHomelandBuilder, Warning,
					TEXT("BuildAssetRegistry: PlantAssetDefinition '%s' has non-empty InventoryItemTag '%s'. Plant definitions must only use SeedItemTag; ignoring InventoryItemTag without mutating asset."),
					*AssetId.ToString(), *PlantDef->InventoryItemTag.ToString());
			}
			return FGameplayTag::EmptyTag;
		}
		return LoadedDef->InventoryItemTag;
	}

	// 2. 优先从 AssetRegistry 导出的 HB_InventoryItemTag 标签读取，避免启动期全量 TryLoad() 阻塞 (P1-20)
	FAssetData AssetData;
	if (AssetManager.GetPrimaryAssetData(AssetId, AssetData) && AssetData.IsValid())
	{
		if (AssetData.AssetClassPath == UHBF_PlantAssetDefinition::StaticClass()->GetClassPathName()
			|| AssetData.IsInstanceOf<UHBF_PlantAssetDefinition>(EResolveClass::No))
		{
			return FGameplayTag::EmptyTag;
		}

		if (AssetData.FindTag(UBuildingAssetDefinition::InventoryItemTagAssetRegistryTag))
		{
			FString ExportedTagStr;
			AssetData.GetTagValue<FString>(UBuildingAssetDefinition::InventoryItemTagAssetRegistryTag, ExportedTagStr);
			ExportedTagStr.TrimStartAndEndInline();
			if (ExportedTagStr.IsEmpty()) return FGameplayTag::EmptyTag;

			const FGameplayTag ResolvedTag = UGameplayTagsManager::Get().RequestGameplayTag(FName(*ExportedTagStr), /*ErrorIfNotFound*/false);
			if (ResolvedTag.IsValid()) return ResolvedTag;
		}
	}

	// 3. 兜底：对尚未导出 HB_InventoryItemTag 的旧资产或动态/瞬态资产按需加载读取，确保 100% 召回
	const FSoftObjectPath Path = AssetManager.GetPrimaryAssetPath(AssetId);
	if (!Path.IsValid()) return FGameplayTag::EmptyTag;

	UBuildingAssetDefinition* Def = FindAssetDefinition(AssetId);
	if (!Def) return FGameplayTag::EmptyTag;

	if (const UHBF_PlantAssetDefinition* PlantDef = Cast<UHBF_PlantAssetDefinition>(Def))
	{
		if (PlantDef->InventoryItemTag.IsValid())
		{
			UE_LOG(LogHomelandBuilder, Warning,
				TEXT("BuildAssetRegistry: PlantAssetDefinition '%s' has non-empty InventoryItemTag '%s'. Plant definitions must only use SeedItemTag; ignoring InventoryItemTag without mutating asset."),
				*AssetId.ToString(), *PlantDef->InventoryItemTag.ToString());
		}
		return FGameplayTag::EmptyTag;
	}
	return Def->InventoryItemTag;
}

void UHB_BuildAssetRegistry::SetPreferredAssetPathPrefix(const FString& InPrefix)
{
	if (PreferredAssetPathPrefix.Equals(InPrefix, ESearchCase::CaseSensitive)) return;
	PreferredAssetPathPrefix = InPrefix;
	RebuildIndex();
}

void UHB_BuildAssetRegistry::RebuildIndex()
{
	ItemTagToAssetId.Reset();
	AssetIdToItemTag.Reset();

	UAssetManager& AssetManager = UAssetManager::Get();

	auto ShouldPreferCandidate = [&AssetManager, this](const FPrimaryAssetId& Candidate, const FPrimaryAssetId& Existing) -> bool
	{
		const FString CandPath = AssetManager.GetPrimaryAssetPath(Candidate).GetAssetPathString();
		const FString ExistPath = AssetManager.GetPrimaryAssetPath(Existing).GetAssetPathString();
		if (!PreferredAssetPathPrefix.IsEmpty())
		{
			const bool bCandMatch = CandPath.StartsWith(PreferredAssetPathPrefix);
			const bool bExistMatch = ExistPath.StartsWith(PreferredAssetPathPrefix);
			if (bCandMatch != bExistMatch) return bCandMatch;
		}
		return CandPath < ExistPath;
	};

	// 同步取出 BuildingAssetDefinition 类型下的所有 PrimaryAssetId。
	const FPrimaryAssetType BuildingType = UBuildingAssetDefinition::PrimaryAssetType;

	TArray<FPrimaryAssetId> Ids;
	AssetManager.GetPrimaryAssetIdList(BuildingType, Ids);

	int32 Indexed = 0;
	for (const FPrimaryAssetId& AssetId : Ids)
	{
		if (!AssetId.IsValid()) continue;

		const FGameplayTag Tag = ResolveItemTagFromAssetId(AssetId);
		if (!Tag.IsValid()) continue;

		// 始终登记 AssetId -> Tag 反向索引，保证任何合法放置的建筑拆除时都能正确返还对应物品 Tag。
		AssetIdToItemTag.Add(AssetId, Tag);

		if (const FPrimaryAssetId* ExistingId = ItemTagToAssetId.Find(Tag))
		{
			if (ShouldPreferCandidate(AssetId, *ExistingId))
			{
				UE_LOG(LogHomelandBuilder, Verbose,
					TEXT("BuildAssetRegistry: duplicate InventoryItemTag '%s' replacing %s with preferred %s."),
					*Tag.ToString(),
					*ExistingId->ToString(),
					*AssetId.ToString());
				ItemTagToAssetId.Add(Tag, AssetId);
			}
			else
			{
				UE_LOG(LogHomelandBuilder, Verbose,
					TEXT("BuildAssetRegistry: duplicate InventoryItemTag '%s' between %s and %s; keeping %s."),
					*Tag.ToString(),
					*ExistingId->ToString(),
					*AssetId.ToString(),
					*ExistingId->ToString());
			}
			continue;
		}

		ItemTagToAssetId.Add(Tag, AssetId);
		++Indexed;
	}

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("BuildAssetRegistry: indexed %d UBuildingAssetDefinition entries with InventoryItemTag (out of %d total)."),
		Indexed, Ids.Num());
}

FPrimaryAssetId UHB_BuildAssetRegistry::FindAssetIdByItemTag(FGameplayTag ItemTag) const
{
	if (!ItemTag.IsValid())
	{
		return FPrimaryAssetId();
	}

	if (const FPrimaryAssetId* Found = ItemTagToAssetId.Find(ItemTag))
	{
		return *Found;
	}
	return FPrimaryAssetId();
}

UBuildingAssetDefinition* UHB_BuildAssetRegistry::FindAssetDefinition(const FPrimaryAssetId& AssetId) const
{
	if (!AssetId.IsValid()) return nullptr;
	if (const TObjectPtr<UBuildingAssetDefinition>* Found = CachedDefinitions.Find(AssetId))
	{
		if (Found && Found->Get()) return Found->Get();
	}

	UAssetManager& AssetManager = UAssetManager::Get();
	const FSoftObjectPath Path = AssetManager.GetPrimaryAssetPath(AssetId);
	if (!Path.IsValid()) return nullptr;

	UBuildingAssetDefinition* Def = Cast<UBuildingAssetDefinition>(Path.TryLoad());
	if (Def)
	{
		CachedDefinitions.Add(AssetId, Def);
	}
	return Def;
}

UBuildingAssetDefinition* UHB_BuildAssetRegistry::FindDefinitionByItemTag(FGameplayTag ItemTag) const
{
	const FPrimaryAssetId AssetId = FindAssetIdByItemTag(ItemTag);
	return FindAssetDefinition(AssetId);
}

FGameplayTag UHB_BuildAssetRegistry::FindItemTagByAssetId(const FPrimaryAssetId& AssetId) const
{
	if (!AssetId.IsValid())
	{
		return FGameplayTag::EmptyTag;
	}

	if (const FGameplayTag* Found = AssetIdToItemTag.Find(AssetId))
	{
		return *Found;
	}

	// 索引未命中时尝试现场解析（应对未及时 RebuildIndex 的场景）。
	return ResolveItemTagFromAssetId(AssetId);
}

TArray<UBuildingAssetDefinition*> UHB_BuildAssetRegistry::GetAllBuildingAssetDefinitions() const
{
	TArray<UBuildingAssetDefinition*> Definitions;
	UAssetManager& AssetManager = UAssetManager::Get();
	const FPrimaryAssetType BuildingType(TEXT("BuildingAssetDefinition"));
	TArray<FPrimaryAssetId> Ids;
	AssetManager.GetPrimaryAssetIdList(BuildingType, Ids);

	Definitions.Reserve(Ids.Num());
	for (const FPrimaryAssetId& AssetId : Ids)
	{
		if (!AssetId.IsValid()) continue;
		if (UBuildingAssetDefinition* Def = FindAssetDefinition(AssetId))
		{
			Definitions.Add(Def);
		}
	}
	return Definitions;
}

