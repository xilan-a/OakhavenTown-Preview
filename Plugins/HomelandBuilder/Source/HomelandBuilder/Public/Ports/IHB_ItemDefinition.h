// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"
#include "UObject/Object.h"
#include "IHB_ItemDefinition.generated.h"

UINTERFACE(MinimalAPI, BlueprintType)
class UHB_ItemDefinitionInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * 物品定义接口。
 * 供 HomelandBuilder 核心解耦提取外部物品 Tag，无需直接依赖外部具体的 InventoryItemDefinition 类。
 */
class HOMELANDBUILDER_API IHB_ItemDefinitionInterface
{
	GENERATED_BODY()

public:
	virtual FGameplayTag GetItemDefinitionTag() const { return FGameplayTag::EmptyTag; }
};

/**
 * 轻量纯端口物品定义桩对象（供插件独立靶场与无外部库存插件依赖的自动化测试使用）。
 */
UCLASS(Hidden, NotBlueprintable)
class HOMELANDBUILDER_API UHB_MockItemDefinition : public UObject, public IHB_ItemDefinitionInterface
{
	GENERATED_BODY()

public:
	UPROPERTY(meta = (Categories = "GameItems,HB,Farming"))
	FGameplayTag ItemTag;

	virtual FGameplayTag GetItemDefinitionTag() const override { return ItemTag; }
};
