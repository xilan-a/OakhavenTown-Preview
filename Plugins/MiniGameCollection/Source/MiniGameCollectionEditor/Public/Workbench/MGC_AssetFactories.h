// Copyright @Cooker Dev

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "MGC_AssetFactories.generated.h"

UCLASS(HideCategories = Object)
class MINIGAMECOLLECTIONEDITOR_API UMGC_MinigameSettingsFactory final : public UFactory
{
	GENERATED_BODY()
public:
	UMGC_MinigameSettingsFactory();
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ShouldShowInNewMenu() const override { return true; }
	virtual FText GetDisplayName() const override;
};
