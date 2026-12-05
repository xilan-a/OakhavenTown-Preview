// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "UDSC_AssetFactories.generated.h"

// Note: Per CookerEditor DataAsset NewMenu whitelist (CED_DataAssetFactoryTests),
// only UUDSC_SkyWeatherProfile is exposed as a Miscellaneous NewMenu factory.
// UUDSC_ClimateProfileAsset and UUDSC_CalendarConfigAsset are created via DataAsset Hub.
UCLASS(HideCategories = Object)
class UUDSC_SkyWeatherProfileFactory final : public UFactory
{
	GENERATED_BODY()
public:
	UUDSC_SkyWeatherProfileFactory();
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ShouldShowInNewMenu() const override { return true; }
	virtual FText GetDisplayName() const override;
};
