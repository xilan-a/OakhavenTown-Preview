// Copyright @Cooker Dev

#include "Workbench/UDSC_AssetFactories.h"

#include "Data/UDSC_SkyWeatherProfile.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UDSC_AssetFactories)

#define LOCTEXT_NAMESPACE "UDSC_AssetFactories"

UUDSC_SkyWeatherProfileFactory::UUDSC_SkyWeatherProfileFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UUDSC_SkyWeatherProfile::StaticClass();
}

UObject* UUDSC_SkyWeatherProfileFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UClass* EffectiveClass = InClass ? InClass : UUDSC_SkyWeatherProfile::StaticClass();
	if (!EffectiveClass->IsChildOf(UUDSC_SkyWeatherProfile::StaticClass())) return nullptr;
	return NewObject<UUDSC_SkyWeatherProfile>(InParent, EffectiveClass, InName, Flags | RF_Transactional);
}

FText UUDSC_SkyWeatherProfileFactory::GetDisplayName() const
{
	return LOCTEXT("UUDSC_SkyWeatherProfileFactory_DisplayName", "UDSC Sky Weather Profile");
}

#undef LOCTEXT_NAMESPACE
