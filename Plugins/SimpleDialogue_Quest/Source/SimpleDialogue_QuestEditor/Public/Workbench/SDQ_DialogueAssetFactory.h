// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "SDQ_DialogueAssetFactory.generated.h"

UCLASS(HideCategories = Object)
class SIMPLEDIALOGUE_QUESTEDITOR_API USDQ_DialogueAssetFactory final : public UFactory
{
	GENERATED_BODY()

public:
	USDQ_DialogueAssetFactory();

	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ShouldShowInNewMenu() const override { return true; }
	virtual FText GetDisplayName() const override;
};
