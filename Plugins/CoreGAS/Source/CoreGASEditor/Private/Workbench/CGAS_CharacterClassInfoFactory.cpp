// Copyright Cooker. All Rights Reserved.

#include "Workbench/CGAS_CharacterClassInfoFactory.h"
#include "Data/CGAS_CharacterClassInfo.h"
#include "Workbench/CGAS_CharacterPresetTemplates.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CGAS_CharacterClassInfoFactory)

UCGAS_CharacterClassInfoFactory::UCGAS_CharacterClassInfoFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UCGAS_CharacterClassInfo::StaticClass();
}

UObject* UCGAS_CharacterClassInfoFactory::FactoryCreateNew(
	UClass* InClass,
	UObject* InParent,
	FName InName,
	EObjectFlags Flags,
	UObject* Context,
	FFeedbackContext* Warn)
{
	UClass* EffectiveClass = InClass ? InClass : UCGAS_CharacterClassInfo::StaticClass();
	if (!EffectiveClass->IsChildOf(UCGAS_CharacterClassInfo::StaticClass())) return nullptr;
	UCGAS_CharacterClassInfo* NewAsset = NewObject<UCGAS_CharacterClassInfo>(InParent, EffectiveClass, InName, Flags | RF_Transactional);
	if (!NewAsset) return nullptr;

	// 自动预装标准玩家预设模板，保证新建资产合规且开箱即用
	FCGAS_CharacterPresetRegistry::ApplyPreset(TEXT("Player_Standard"), NewAsset);

	return NewAsset;
}
