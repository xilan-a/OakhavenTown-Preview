// Copyright Vinipi Studios 2024. All rights reserved.

#include "Workbench/EI_InteractionKeyFactory.h"

#include "AssetTypeCategories.h"
#include "Data/EI_InteractionKey.h"

#define LOCTEXT_NAMESPACE "EI_InteractionKeyFactory"

UEI_InteractionKeyFactory::UEI_InteractionKeyFactory()
{
	SupportedClass = UEI_InteractionKey::StaticClass();
	bCreateNew = true;
	bEditorImport = false;
	bEditAfterNew = true;
}

UObject* UEI_InteractionKeyFactory::FactoryCreateNew(
	UClass* InClass,
	UObject* InParent,
	FName InName,
	EObjectFlags Flags,
	UObject* Context,
	FFeedbackContext* Warn)
{
	UClass* EffectiveClass = InClass ? InClass : UEI_InteractionKey::StaticClass();
	if (!EffectiveClass->IsChildOf(UEI_InteractionKey::StaticClass())) return nullptr;
	return NewObject<UEI_InteractionKey>(InParent, EffectiveClass, InName, Flags | RF_Transactional);
}

bool UEI_InteractionKeyFactory::CanCreateNew() const
{
	return true;
}

uint32 UEI_InteractionKeyFactory::GetMenuCategories() const
{
	return Super::GetMenuCategories() | EAssetTypeCategories::Misc;
}

FText UEI_InteractionKeyFactory::GetDisplayName() const
{
	return LOCTEXT("DisplayName", "EI Interaction Key");
}

#undef LOCTEXT_NAMESPACE
