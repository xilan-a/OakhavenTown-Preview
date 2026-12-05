// Copyright @Xilan

#include "Workbench/SDQ_DialogueAssetFactory.h"

#include "Data/SDQ_DialogueAsset.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SDQ_DialogueAssetFactory)

#define LOCTEXT_NAMESPACE "SDQ_DialogueAssetFactory"

USDQ_DialogueAssetFactory::USDQ_DialogueAssetFactory()
{
	SupportedClass = USDQ_DialogueAsset::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* USDQ_DialogueAssetFactory::FactoryCreateNew(
	UClass* InClass,
	UObject* InParent,
	FName InName,
	EObjectFlags Flags,
	UObject* Context,
	FFeedbackContext* Warn)
{
	UClass* EffectiveClass = InClass ? InClass : USDQ_DialogueAsset::StaticClass();
	if (!EffectiveClass->IsChildOf(USDQ_DialogueAsset::StaticClass())) return nullptr;
	return NewObject<USDQ_DialogueAsset>(InParent, EffectiveClass, InName, Flags | RF_Transactional);
}

FText USDQ_DialogueAssetFactory::GetDisplayName() const
{
	return LOCTEXT("DisplayName", "SDQ Dialogue Asset");
}

#undef LOCTEXT_NAMESPACE
