// Copyright @Xilan

#include "Workbench/GWM_AssetFactories.h"

#include "Data/GWM_MapDataAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GWM_AssetFactories)

#define LOCTEXT_NAMESPACE "GWM_AssetFactories"

UGWM_MapDataAssetFactory::UGWM_MapDataAssetFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UGWM_MapDataAsset::StaticClass();
}

UObject* UGWM_MapDataAssetFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	if (!InParent) return nullptr;
	UClass* EffectiveClass = InClass ? InClass : UGWM_MapDataAsset::StaticClass();
	if (!EffectiveClass->IsChildOf(UGWM_MapDataAsset::StaticClass())) return nullptr;
	return NewObject<UGWM_MapDataAsset>(InParent, EffectiveClass, InName, Flags | RF_Transactional);
}

FText UGWM_MapDataAssetFactory::GetDisplayName() const
{
	return LOCTEXT("UGWM_MapDataAssetFactory_DisplayName", "World Map Data Asset");
}

#undef LOCTEXT_NAMESPACE
