// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "HB_AssetFactories.generated.h"

UCLASS(HideCategories = Object)
class HOMELANDBUILDEREDITOR_API UHBT_TemplateAssetDefinitionFactory final : public UFactory
{
	GENERATED_BODY()
public:
	UHBT_TemplateAssetDefinitionFactory();
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ShouldShowInNewMenu() const override { return true; }
	virtual FText GetDisplayName() const override;
};
