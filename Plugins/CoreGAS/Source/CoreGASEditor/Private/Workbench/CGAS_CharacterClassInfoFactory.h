// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "CGAS_CharacterClassInfoFactory.generated.h"

/**
 * 角色类资产工厂 (Character Class Info Factory)
 * 支持在内容浏览器右键快速新建 UCGAS_CharacterClassInfo 资产，并自动套用合规模板。
 */
UCLASS(HideCategories = Object)
class UCGAS_CharacterClassInfoFactory final : public UFactory
{
	GENERATED_BODY()

public:
	UCGAS_CharacterClassInfoFactory();

	virtual UObject* FactoryCreateNew(
		UClass* InClass,
		UObject* InParent,
		FName InName,
		EObjectFlags Flags,
		UObject* Context,
		FFeedbackContext* Warn) override;

	virtual bool ShouldShowInNewMenu() const override { return true; }
};
