#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimMontage.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Types/CCB_DirectionalHitReactionTypes.h"
#include "CCB_HitReactionProfile.generated.h"

UCLASS(BlueprintType)
class CORECOMBAT_API UCCB_HitReactionProfile : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Reaction",
		meta=(ClampMin="0.0"))
	float HeavyDamageThreshold = 30.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Reaction",
		meta=(AssetBundles="Game"))
	TSoftObjectPtr<UAnimMontage> LightHitMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Reaction",
		meta=(AssetBundles="Game"))
	TSoftObjectPtr<UAnimMontage> HeavyHitMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Reaction",
		meta=(AssetBundles="Game"))
	TSoftObjectPtr<UAnimMontage> StaggerMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Reaction",
		meta=(Categories="CoreCombat.Event.Impact"))
	FGameplayTag LightReactionTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Reaction",
		meta=(Categories="CoreCombat.Event.Impact"))
	FGameplayTag HeavyReactionTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Reaction",
		meta=(Categories="CoreCombat.Event.Impact"))
	FGameplayTag StaggerReactionTag;

	/** 结构化四向/八向受击反应配置表 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|DirectionalReaction")
	TArray<FCCB_DirectionalHitReactionEntry> DirectionalReactions;

	/** Flinch 枪击累积触发阈值与衰减率 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Flinch", meta=(ClampMin="0.0"))
	float FlinchTriggerThreshold = 40.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Flinch", meta=(ClampMin="0.0", Units="s"))
	float FlinchCooldownSeconds = 0.4f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Flinch", meta=(ClampMin="0.0"))
	float FlinchDecayRate = 20.0f;

	/**
	 * 查表：根据反应类型、扇区、部位组查询条目，支持缺格优雅回退到默认项
	 */
	const FCCB_DirectionalHitReactionEntry* FindReactionEntry(
		ECCB_HitReactionType InType,
		ECCB_HitDirectionSector InSector,
		ECCB_HitRegionGroup InRegionGroup) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
