#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "CCB_AttackDefinition.generated.h"

class UCCB_CostModuleBase;
class UCCB_EffectModuleBase;
class UCCB_PresentationModuleBase;
class UCCB_TargetingModuleBase;
class UCCB_ValidationModuleBase;
class UTexture2D;

UCLASS(BlueprintType)
class CORECOMBAT_API UCCB_AttackDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Attack",
		meta=(Categories="CoreCombat.Attack"), AssetRegistrySearchable)
	FGameplayTag AttackTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Attack",
		meta=(Categories="CCB.Damage"))
	FGameplayTag DamageTypeTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Attack")
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Presentation",
		meta=(AssetBundles="UI", ToolTip="动作 UI 图标。用于工作台缩略图、技能栏与 UI 显示。"))
	TSoftObjectPtr<UTexture2D> Icon;

	UFUNCTION(BlueprintPure, Category="CoreCombat|Attack")
	TSoftObjectPtr<UTexture2D> GetIcon() const { return Icon; }

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Attack",
		meta=(ClampMin="0.0"))
	float BaseDamage = 10.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Attack",
		meta=(ClampMin="0.0"))
	float PoiseDamage = 10.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Attack",
		meta=(ClampMin="0.0", Units="s"))
	float CooldownSeconds = 0.25f;

	/** Maximum gap that still counts as the same recoil/spread sequence. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Attack",
		meta=(ClampMin="0.0", Units="s"))
	float ConsecutiveShotResetSeconds = 0.4f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Attack")
	bool bSupportsHeldInput = false;

	UPROPERTY(EditDefaultsOnly, Instanced, BlueprintReadOnly, Category="CoreCombat|Phases")
	TArray<TObjectPtr<UCCB_ValidationModuleBase>> ValidationModules;

	UPROPERTY(EditDefaultsOnly, Instanced, BlueprintReadOnly, Category="CoreCombat|Phases")
	TArray<TObjectPtr<UCCB_CostModuleBase>> CostModules;

	/** Exactly one targeting strategy is allowed by construction. */
	UPROPERTY(EditDefaultsOnly, Instanced, BlueprintReadOnly, Category="CoreCombat|Phases")
	TObjectPtr<UCCB_TargetingModuleBase> TargetingModule;

	UPROPERTY(EditDefaultsOnly, Instanced, BlueprintReadOnly, Category="CoreCombat|Phases")
	TArray<TObjectPtr<UCCB_EffectModuleBase>> EffectModules;

	UPROPERTY(EditDefaultsOnly, Instanced, BlueprintReadOnly, Category="CoreCombat|Phases")
	TArray<TObjectPtr<UCCB_PresentationModuleBase>> PresentationModules;

	/** Played only when authoritative targeting reports a world impact. */
	UPROPERTY(EditDefaultsOnly, Instanced, BlueprintReadOnly, Category="CoreCombat|Phases")
	TArray<TObjectPtr<UCCB_PresentationModuleBase>> ImpactPresentationModules;

	UFUNCTION(BlueprintPure, Category="CoreCombat|Attack")
	bool IsDefinitionValid(FText& OutFailureReason) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
