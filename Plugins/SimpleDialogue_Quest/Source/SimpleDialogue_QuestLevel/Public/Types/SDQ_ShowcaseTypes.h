// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "SDQ_ShowcaseTypes.generated.h"

/**
 * Showcase 演示用轻量背包条目，解耦 ASDQ_ShowcaseCharacter 与 ASDQ_ShowcaseNPC 头文件依赖。
 */
USTRUCT(BlueprintType)
struct SIMPLEDIALOGUE_QUESTLEVEL_API FSDQ_ShowcaseItemEntry
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory", meta = (Categories = "GameItems"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Inventory")
	int32 Quantity = 0;

	bool operator==(const FSDQ_ShowcaseItemEntry& Other) const
	{
		return ItemTag == Other.ItemTag && Quantity == Other.Quantity;
	}
};
