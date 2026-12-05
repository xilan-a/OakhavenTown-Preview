// Copyright @Xilan

#include "Subsystems/HBT_TemplateRegistry.h"

#include "Data/HBT_TemplateAssetDefinition.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HomelandBuilderLog.h"

namespace
{
	UHBT_TemplateAssetDefinition* LoadTemplateAssetDefinition(const FPrimaryAssetId& AssetId)
	{
		if (!AssetId.IsValid())
		{
			return nullptr;
		}
		const FSoftObjectPath Path = UAssetManager::Get().GetPrimaryAssetPath(AssetId);
		if (!Path.IsValid())
		{
			return nullptr;
		}
		return Cast<UHBT_TemplateAssetDefinition>(Path.TryLoad());
	}
}

UHBT_TemplateRegistry* UHBT_TemplateRegistry::Get(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}
	if (UWorld* World = WorldContext->GetWorld())
	{
		if (UGameInstance* GameInstance = World->GetGameInstance())
		{
			return GameInstance->GetSubsystem<UHBT_TemplateRegistry>();
		}
	}
	return nullptr;
}

void UHBT_TemplateRegistry::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	RebuildIndex();
}

void UHBT_TemplateRegistry::Deinitialize()
{
	AssetIdToDefinition.Reset();
	Super::Deinitialize();
}

void UHBT_TemplateRegistry::RebuildIndex()
{
	AssetIdToDefinition.Reset();

	UAssetManager& AssetManager = UAssetManager::Get();

	// HBT_TemplateAssetDefinition 类型在 DefaultGame.ini 注册扫描。
	const FPrimaryAssetType TemplateType(TEXT("HBT_TemplateAssetDefinition"));

	TArray<FPrimaryAssetId> Ids;
	AssetManager.GetPrimaryAssetIdList(TemplateType, Ids);

	int32 Indexed = 0;
	for (const FPrimaryAssetId& AssetId : Ids)
	{
		if (!AssetId.IsValid())
		{
			continue;
		}
		UHBT_TemplateAssetDefinition* Def = LoadTemplateAssetDefinition(AssetId);
		if (!Def)
		{
			continue;
		}
		AssetIdToDefinition.Add(AssetId, Def);
		++Indexed;
	}

	UE_LOG(LogHomelandBuilder, Log,
		TEXT("HBT_TemplateRegistry: indexed %d UHBT_TemplateAssetDefinition entries (out of %d total scanned)."),
		Indexed, Ids.Num());
}

UHBT_TemplateAssetDefinition* UHBT_TemplateRegistry::FindByAssetId(const FPrimaryAssetId& AssetId) const
{
	if (const TObjectPtr<UHBT_TemplateAssetDefinition>* Found = AssetIdToDefinition.Find(AssetId))
	{
		return Found->Get();
	}
	return nullptr;
}

TArray<UHBT_TemplateAssetDefinition*> UHBT_TemplateRegistry::GetAllTemplates() const
{
	TArray<UHBT_TemplateAssetDefinition*> Result;
	Result.Reserve(AssetIdToDefinition.Num());
	for (const TPair<FPrimaryAssetId, TObjectPtr<UHBT_TemplateAssetDefinition>>& Pair : AssetIdToDefinition)
	{
		if (Pair.Value)
		{
			Result.Add(Pair.Value);
		}
	}
	return Result;
}

TArray<UHBT_TemplateAssetDefinition*> UHBT_TemplateRegistry::GetCandidatesForParcel(const FParcelDefinition& ParcelDefinition) const
{
	TArray<UHBT_TemplateAssetDefinition*> Result;
	Result.Reserve(AssetIdToDefinition.Num());

	const bool bFilterByTags  = !ParcelDefinition.AllowedTemplateTags.IsEmpty();
	const bool bFilterByTypes = ParcelDefinition.AllowedTemplateTypes.Num() > 0;

	for (const TPair<FPrimaryAssetId, TObjectPtr<UHBT_TemplateAssetDefinition>>& Pair : AssetIdToDefinition)
	{
		UHBT_TemplateAssetDefinition* Def = Pair.Value.Get();
		if (!Def)
		{
			continue;
		}

		if (bFilterByTypes)
		{
			const FPrimaryAssetType ThisType = Def->GetPrimaryAssetId().PrimaryAssetType;
			if (!ParcelDefinition.AllowedTemplateTypes.Contains(ThisType))
			{
				continue;
			}
		}

		if (bFilterByTags)
		{
			// 模板侧的分类 Tag 在 UHBT_TemplateAssetDefinition::TemplateTags 上声明；
			// Parcel.AllowedTemplateTags 命中其中任一即可下单（HasAny 语义）。
			if (!Def->TemplateTags.HasAny(ParcelDefinition.AllowedTemplateTags))
			{
				continue;
			}
		}

		Result.Add(Def);
	}

	return Result;
}
