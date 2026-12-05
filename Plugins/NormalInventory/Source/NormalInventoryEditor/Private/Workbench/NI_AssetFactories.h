// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "NI_AssetFactories.generated.h"

UCLASS(HideCategories = Object)
class UNI_ItemDefinitionFactory final : public UFactory
{
	GENERATED_BODY()
public:
	UNI_ItemDefinitionFactory();
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ShouldShowInNewMenu() const override { return true; }
	virtual FText GetDisplayName() const override;
};
