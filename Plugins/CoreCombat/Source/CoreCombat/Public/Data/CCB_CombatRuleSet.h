// Copyright @Xilan

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Types/CCB_CombatTypes.h"
#include "CCB_CombatRuleSet.generated.h"

/**
 * Combat tuning and scaling parameters for a specific target class (Player vs AI).
 */
USTRUCT(BlueprintType)
struct CORECOMBAT_API FCCB_RulesetCombat
{
	GENERATED_BODY()

	/** Direct scale applied to outgoing raw base damage. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Ruleset", meta=(ClampMin="0.0"))
	float DamageScale = 1.0f;

	/** Multiplier scale applied specifically to headshot damage. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Ruleset", meta=(ClampMin="0.0"))
	float HeadshotDamageScale = 1.0f;

	/** Hit reaction flinch impulse scaling factor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Ruleset", meta=(ClampMin="0.0"))
	float FlinchScale = 1.0f;

	/** Visual/physical recoil randomness scaling multiplier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Ruleset", meta=(ClampMin="0.0"))
	float RecoilRandomnessScale = 1.0f;

	/** Aim assist friction/magnetism scale. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Ruleset", meta=(ClampMin="0.0"))
	float AimAssistScale = 1.0f;

	/** Suppression blur and screen shake multiplier. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Ruleset", meta=(ClampMin="0.0"))
	float SuppressionScale = 1.0f;

	/** Whether friendly fire is permitted against this category. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Ruleset")
	bool bFriendlyFire = false;

	/** Whether hit-stop micro-freeze is enabled on impact. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="CoreCombat|Ruleset")
	bool bHitStopEnabled = true;
};

/**
 * Match-wide combat ruleset data asset configuring network tolerances and target-specific combat scaling.
 */
UCLASS(BlueprintType)
class CORECOMBAT_API UCCB_CombatRuleSet : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UCCB_CombatRuleSet();

	// --------------------------------------------------------------------------------------------
	// Match-Level Validation Parameters (Evaluated prior to target resolution)
	// --------------------------------------------------------------------------------------------

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Rules|Validation")
	FCCB_ValidationTolerances ValidationTolerances;

	/** Whether the server deterministically replays and validates recoil trajectory. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Rules|Validation")
	bool bServerRecoilReplay = false;

	// --------------------------------------------------------------------------------------------
	// Target Category Rules (Evaluated at hit / damage resolution phase)
	// --------------------------------------------------------------------------------------------

	/** Combat rules applied when targeting player-controlled characters. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Rules|Combat")
	FCCB_RulesetCombat VsPlayer;

	/** Combat rules applied when targeting AI-controlled or non-player entities. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Rules|Combat")
	FCCB_RulesetCombat VsAI;

	// --------------------------------------------------------------------------------------------
	// Legacy / Compatibility API
	// --------------------------------------------------------------------------------------------

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Rules|Compatibility")
	bool bEnablePvE = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Rules|Compatibility")
	bool bEnablePvP = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Rules|Compatibility")
	bool bAllowFriendlyFire = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Rules|Compatibility")
	bool bAllowSelfDamage = false;

	/** When actors lack IGenericTeamAgentInterface, treat two players as teammates (opt-in Co-op mode). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Rules|Compatibility")
	bool bTreatPlayersWithoutTeamAsTeammates = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="CoreCombat|Rules|Compatibility",
		meta=(Categories="CoreCombat.State,CCB.State"))
	FGameplayTag InvincibleTag;

	/** Determines whether the target actor represents a player entity. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Rules")
	bool IsTargetPlayer(const AActor* TargetActor) const;

	/** Retrieves the appropriate combat rule subset based on target classification. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Rules")
	const FCCB_RulesetCombat& GetCombatRulesForTarget(const AActor* TargetActor) const;

	/** Validates if source can damage target. */
	UFUNCTION(BlueprintPure, Category="CoreCombat|Rules")
	bool CanDamage(const AActor* SourceActor, const AActor* TargetActor, FText& OutFailureReason) const;

	/** C++ overload returning the exact failure GameplayTag (FriendlyFire vs Validation vs InvalidRequest). */
	bool CanDamage(const AActor* SourceActor, const AActor* TargetActor, FText& OutFailureReason, FGameplayTag& OutFailureTag) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
