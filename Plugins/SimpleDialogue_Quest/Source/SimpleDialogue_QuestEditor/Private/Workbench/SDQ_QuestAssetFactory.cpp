// Copyright @Xilan

#include "Workbench/SDQ_QuestAssetFactory.h"

#include "Data/SDQ_QuestAsset.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SDQ_QuestAssetFactory)

#define LOCTEXT_NAMESPACE "SDQ_QuestAssetFactory"

USDQ_QuestAssetFactory::USDQ_QuestAssetFactory()
{
	SupportedClass = USDQ_QuestAsset::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* USDQ_QuestAssetFactory::FactoryCreateNew(
	UClass* InClass,
	UObject* InParent,
	FName InName,
	EObjectFlags Flags,
	UObject* Context,
	FFeedbackContext* Warn)
{
	UClass* EffectiveClass = InClass ? InClass : USDQ_QuestAsset::StaticClass();
	if (!EffectiveClass->IsChildOf(USDQ_QuestAsset::StaticClass())) return nullptr;
	return NewObject<USDQ_QuestAsset>(InParent, EffectiveClass, InName, Flags | RF_Transactional);
}

FText USDQ_QuestAssetFactory::GetDisplayName() const
{
	return LOCTEXT("DisplayName", "SDQ Quest Asset");
}

#undef LOCTEXT_NAMESPACE
