#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "CCB_HitboxProfile.generated.h"

USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_HitRegionRule
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Hitbox")
	FName BoneName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Hitbox",
		meta=(Categories="CoreCombat.HitRegion,CCB.Zone"))
	FGameplayTag HitRegionTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Hitbox",
		meta=(ClampMin="0.0"))
	float DamageMultiplier = 1.0f;
};

UCLASS(BlueprintType)
class CORECOMBAT_API UCCB_HitboxProfile : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Hitbox")
	TArray<FCCB_HitRegionRule> RegionRules;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Hitbox",
		meta=(Categories="CoreCombat.HitRegion,CCB.Zone"))
	FGameplayTag DefaultRegionTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Hitbox",
		meta=(ClampMin="0.0"))
	float DefaultMultiplier = 1.0f;

	bool ResolveRegion(FName BoneName, FGameplayTag& OutRegionTag,
		float& OutDamageMultiplier) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
