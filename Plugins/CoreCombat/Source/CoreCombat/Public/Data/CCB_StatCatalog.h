// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Types/CCB_StatTypes.h"
#include "CCB_StatCatalog.generated.h"

/**
 * Authoritative combat stat catalog data asset.
 * Validates range consistency, operation policies, and maintains 1:1 dense indexing.
 */
UCLASS(BlueprintType)
class CORECOMBAT_API UCCB_StatCatalog : public UDataAsset
{
	GENERATED_BODY()

public:
	UCCB_StatCatalog();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="CoreCombat|Stats")
	TArray<FCCB_StatMetadata> Stats;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Stats")
	void ResetToDefaultCatalog();

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Stats")
	bool FindStatMetadata(ECCB_StatKey Key, FCCB_StatMetadata& OutMeta) const;

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Stats")
	bool FindStatMetadataByTag(FGameplayTag Tag, FCCB_StatMetadata& OutMeta) const;

	UFUNCTION(BlueprintCallable, Category="CoreCombat|Stats")
	uint8 GetDenseIndex(FGameplayTag Tag) const;
};
