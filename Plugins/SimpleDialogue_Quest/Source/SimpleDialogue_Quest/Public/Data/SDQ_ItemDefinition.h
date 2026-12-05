// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/Texture2D.h"
#include "GameplayTagContainer.h"
#include "Interfaces/SDQ_ItemAssetInterface.h"
#include "UObject/SoftObjectPtr.h"
#include "SDQ_ItemDefinition.generated.h"

UCLASS(BlueprintType)
class SIMPLEDIALOGUE_QUEST_API USDQ_ItemDefinition : public UPrimaryDataAsset, public ISDQ_ItemAssetInterface
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item", meta = (Categories = "Item,GameItems,Quest"))
	FGameplayTag ItemTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item")
	TSoftObjectPtr<UTexture2D> Icon;

	UFUNCTION(BlueprintPure, Category = "Item")
	TSoftObjectPtr<UTexture2D> GetIconSoftPtr() const { return Icon; }

	virtual FPrimaryAssetId GetPrimaryAssetId() const override
	{
		return FPrimaryAssetId(TEXT("SDQ_ItemDefinition"), GetFName());
	}

	virtual FGameplayTag SDQ_GetItemTag_Implementation() const override { return ItemTag; }
	virtual FText SDQ_GetItemDisplayName_Implementation() const override { return DisplayName; }
	virtual UTexture2D* SDQ_GetItemIcon_Implementation() const override
	{
		if (Icon.IsNull()) return nullptr;
		return Icon.LoadSynchronous();
	}
};
