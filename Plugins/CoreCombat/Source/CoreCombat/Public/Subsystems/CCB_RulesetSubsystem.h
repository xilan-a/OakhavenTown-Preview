// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Data/CCB_CombatRuleSet.h"
#include "Settings/CCB_ConfigDataAsset.h"
#include "CCB_RulesetSubsystem.generated.h"

/**
 * World subsystem managing active match combat rules, providing safe fallbacks and target routing.
 */
UCLASS()
class CORECOMBAT_API UCCB_RulesetSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	/** Static accessor retrieving subsystem from world context. */
	static UCCB_RulesetSubsystem* Get(const UObject* WorldContextObject);

	/** Assigns a new match-wide ruleset. */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Rules")
	void SetRuleset(UCCB_CombatRuleSet* NewRuleset);

	/** Retrieves the active ruleset (or fallback if unassigned). */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Rules")
	UCCB_CombatRuleSet* GetActiveRuleset() const;

	/** Resolves combat rules for a specific target actor through the active ruleset. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Rules")
	const FCCB_RulesetCombat& GetCombatRulesForTarget(const AActor* TargetActor) const;

	/** Retrieves active validation tolerances for network request verification. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Rules")
	const FCCB_ValidationTolerances& GetValidationTolerances() const;

	/** Checks whether server recoil trajectory replay is enabled. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Rules")
	bool ShouldServerReplayRecoil() const;

	/** Sets a world-scoped feature config override isolated from other PIE worlds. */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Settings")
	void SetWorldFeatureConfigOverride(const FCCB_FeatureConfig& InConfig);

	/** Clears the world-scoped feature config override. */
	UFUNCTION(BlueprintCallable, Category="CoreCombat|Settings")
	void ClearWorldFeatureConfigOverride();

	/** Returns pointer to world-scoped feature config override if set, otherwise nullptr. */
	const FCCB_FeatureConfig* GetWorldFeatureConfigOverride() const;

private:
	UPROPERTY(Transient)
	TObjectPtr<UCCB_CombatRuleSet> ActiveRuleset = nullptr;

	UPROPERTY(Transient)
	mutable TObjectPtr<UCCB_CombatRuleSet> FallbackDefaultRuleset = nullptr;

	TOptional<FCCB_FeatureConfig> WorldFeatureConfigOverride;

	UCCB_CombatRuleSet* GetOrCreateFallbackRuleset() const;
};
