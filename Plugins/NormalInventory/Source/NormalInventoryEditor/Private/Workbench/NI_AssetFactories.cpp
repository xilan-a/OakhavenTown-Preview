// Copyright Epic Games, Inc. All Rights Reserved.

#include "Workbench/NI_AssetFactories.h"

#include "Data/NI_ItemDefinition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NI_AssetFactories)

#define LOCTEXT_NAMESPACE "NI_AssetFactories"

UNI_ItemDefinitionFactory::UNI_ItemDefinitionFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UNI_ItemDefinition::StaticClass();
}

UObject* UNI_ItemDefinitionFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UClass* EffectiveClass = InClass ? InClass : UNI_ItemDefinition::StaticClass();
	if (!EffectiveClass->IsChildOf(UNI_ItemDefinition::StaticClass())) return nullptr;
	return NewObject<UNI_ItemDefinition>(InParent, EffectiveClass, InName, Flags | RF_Transactional);
}

FText UNI_ItemDefinitionFactory::GetDisplayName() const
{
	return LOCTEXT("NI_ItemDefinitionFactory_DisplayName", "Item Definition");
}

#undef LOCTEXT_NAMESPACE
