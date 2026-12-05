// Copyright Cooker. All Rights Reserved.

#include "Data/CGAS_AttributeRegistry.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

UCGAS_AttributeRegistry::UCGAS_AttributeRegistry()
{
}

FPrimaryAssetId UCGAS_AttributeRegistry::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(TEXT("CGAS_AttributeRegistry"), GetFName());
}

const UCGAS_AttributeDefinition* UCGAS_AttributeRegistry::FindDefinition(FGameplayTag InAttrId) const
{
	if (!InAttrId.IsValid()) return nullptr;

	if (bCacheDirty && IsInGameThread())
	{
		const_cast<UCGAS_AttributeRegistry*>(this)->RebuildRuntimeCache();
	}

	const TObjectPtr<UCGAS_AttributeDefinition>* Found = TagToDefinitionMap.Find(InAttrId);
	if (Found) return Found->Get();

	// 兜底：若在运行时直接修改 Definitions 未调用 RebuildRuntimeCache 且之前已建空表
	if (TagToDefinitionMap.Num() == 0 && Definitions.Num() > 0 && IsInGameThread())
	{
		for (const TObjectPtr<UCGAS_AttributeDefinition>& Def : Definitions)
		{
			if (Def && Def->AttrId == InAttrId) return Def.Get();
		}
	}

	return nullptr;
}

bool UCGAS_AttributeRegistry::GetDefaultValue(FGameplayTag InAttrId, float& OutDefaultValue) const
{
	const UCGAS_AttributeDefinition* Def = FindDefinition(InAttrId);
	if (!Def) return false;

	OutDefaultValue = Def->DefaultValue;
	return true;
}

bool UCGAS_AttributeRegistry::ClampValue(FGameplayTag InAttrId, float InValue, float& OutClampedValue) const
{
	const UCGAS_AttributeDefinition* Def = FindDefinition(InAttrId);
	if (!Def) return false;

	OutClampedValue = Def->ClampValue(InValue);
	return true;
}

bool UCGAS_AttributeRegistry::FormatValue(FGameplayTag InAttrId, float InValue, FText& OutFormatted) const
{
	const UCGAS_AttributeDefinition* Def = FindDefinition(InAttrId);
	if (!Def) return false;

	OutFormatted = Def->FormatValue(InValue);
	return true;
}

void UCGAS_AttributeRegistry::GetAllDefinitions(TArray<UCGAS_AttributeDefinition*>& OutDefinitions) const
{
	OutDefinitions.Reset();
	for (const TObjectPtr<UCGAS_AttributeDefinition>& Def : Definitions)
	{
		if (Def) OutDefinitions.Add(Def.Get());
	}
}

void UCGAS_AttributeRegistry::GetDefinitionsByBackend(ECGAS_AttributeBackend Backend, TArray<UCGAS_AttributeDefinition*>& OutDefinitions) const
{
	OutDefinitions.Reset();
	for (const TObjectPtr<UCGAS_AttributeDefinition>& Def : Definitions)
	{
		if (!Def) continue;
		if (Def->Backend == Backend || Def->Backend == ECGAS_AttributeBackend::Both || Backend == ECGAS_AttributeBackend::Both)
		{
			OutDefinitions.Add(Def.Get());
		}
	}
}

void UCGAS_AttributeRegistry::RebuildRuntimeCache()
{
	TagToDefinitionMap.Reset();
	for (const TObjectPtr<UCGAS_AttributeDefinition>& Def : Definitions)
	{
		if (!Def) continue;
		if (Def->AttrId.IsValid())
		{
			TagToDefinitionMap.Add(Def->AttrId, Def);
		}
	}
	bCacheDirty = false;
}

void UCGAS_AttributeRegistry::PostLoad()
{
	Super::PostLoad();
	RebuildRuntimeCache();
}

void UCGAS_AttributeRegistry::PostInitProperties()
{
	Super::PostInitProperties();
	RebuildRuntimeCache();
}

#if WITH_EDITOR
void UCGAS_AttributeRegistry::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	RebuildRuntimeCache();
}

EDataValidationResult UCGAS_AttributeRegistry::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	TSet<FGameplayTag> SeenTags;
	for (int32 Index = 0; Index < Definitions.Num(); ++Index)
	{
		const TObjectPtr<UCGAS_AttributeDefinition>& Def = Definitions[Index];
		if (!Def)
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("CGAS", "NullDefinition", "属性注册表 {0} 中索引 [{1}] 处的属性定义为空指针！"),
				FText::FromString(GetName()),
				FText::AsNumber(Index)));
			Result = EDataValidationResult::Invalid;
			continue;
		}

		if (!Def->AttrId.IsValid())
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("CGAS", "InvalidDefAttrId", "属性注册表 {0} 中的属性定义 {1} 拥有无效的 AttrId！"),
				FText::FromString(GetName()),
				FText::FromString(Def->GetName())));
			Result = EDataValidationResult::Invalid;
		}
		else if (SeenTags.Contains(Def->AttrId))
		{
			Context.AddError(FText::Format(
				NSLOCTEXT("CGAS", "DuplicateAttrId", "属性注册表 {0} 存在重复注册的属性标签: {1} (定义资产: {2})！"),
				FText::FromString(GetName()),
				FText::FromName(Def->AttrId.GetTagName()),
				FText::FromString(Def->GetName())));
			Result = EDataValidationResult::Invalid;
		}
		else
		{
			SeenTags.Add(Def->AttrId);
		}

		// 级联验证子资产
		if (Def->IsDataValid(Context) == EDataValidationResult::Invalid)
		{
			Result = EDataValidationResult::Invalid;
		}
	}

	if (Result != EDataValidationResult::Invalid)
	{
		Result = EDataValidationResult::Valid;
	}

	return Result;
}
#endif
