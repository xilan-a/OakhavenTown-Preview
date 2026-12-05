// Copyright @Cooker Dev

#include "Workbench/MGC_AssetFactories.h"

#include "Settings/MGC_MinigameSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MGC_AssetFactories)

#define LOCTEXT_NAMESPACE "MGC_AssetFactories"

UMGC_MinigameSettingsFactory::UMGC_MinigameSettingsFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UMGC_MinigameSettings::StaticClass();
}

UObject* UMGC_MinigameSettingsFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UClass* EffectiveClass = InClass ? InClass : UMGC_MinigameSettings::StaticClass();
	if (!EffectiveClass->IsChildOf(UMGC_MinigameSettings::StaticClass())) return nullptr;
	return NewObject<UMGC_MinigameSettings>(InParent, EffectiveClass, InName, Flags | RF_Transactional);
}

FText UMGC_MinigameSettingsFactory::GetDisplayName() const
{
	return LOCTEXT("UMGC_MinigameSettingsFactory_DisplayName", "MGC MiniGame Settings");
}

#undef LOCTEXT_NAMESPACE
