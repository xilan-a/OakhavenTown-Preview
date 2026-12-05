// Copyright Vinipi Studios 2024. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "EI_InteractionKeyFactory.generated.h"

UCLASS(HideCategories = Object)
class EXAMPLEINTERACTIONEDITOR_API UEI_InteractionKeyFactory : public UFactory
{
	GENERATED_BODY()

public:
	UEI_InteractionKeyFactory();

	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool CanCreateNew() const override;
	virtual bool ShouldShowInNewMenu() const override { return true; }
	virtual uint32 GetMenuCategories() const override;
	virtual FText GetDisplayName() const override;
};
