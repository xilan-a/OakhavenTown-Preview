// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "GWM_AssetFactories.generated.h"

UCLASS(HideCategories = Object)
class UGWM_MapDataAssetFactory final : public UFactory
{
	GENERATED_BODY()
public:
	UGWM_MapDataAssetFactory();
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ShouldShowInNewMenu() const override { return true; }
	virtual FText GetDisplayName() const override;
};
