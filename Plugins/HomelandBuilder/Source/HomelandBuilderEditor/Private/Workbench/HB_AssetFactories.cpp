// Copyright Epic Games, Inc. All Rights Reserved.

#include "Workbench/HB_AssetFactories.h"

#include "Data/HBT_TemplateAssetDefinition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HB_AssetFactories)

#define LOCTEXT_NAMESPACE "HB_AssetFactories"

UHBT_TemplateAssetDefinitionFactory::UHBT_TemplateAssetDefinitionFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UHBT_TemplateAssetDefinition::StaticClass();
}

UObject* UHBT_TemplateAssetDefinitionFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UClass* EffectiveClass = InClass ? InClass : UHBT_TemplateAssetDefinition::StaticClass();
	if (!EffectiveClass->IsChildOf(UHBT_TemplateAssetDefinition::StaticClass())) return nullptr;
	return NewObject<UHBT_TemplateAssetDefinition>(InParent, EffectiveClass, InName, Flags | RF_Transactional);
}

FText UHBT_TemplateAssetDefinitionFactory::GetDisplayName() const
{
	return LOCTEXT("UHBT_TemplateAssetDefinitionFactory_DisplayName", "HB Template Asset Definition");
}

#undef LOCTEXT_NAMESPACE
