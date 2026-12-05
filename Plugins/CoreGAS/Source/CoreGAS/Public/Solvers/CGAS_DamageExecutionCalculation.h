#pragma once

#include "CoreMinimal.h"
#include "GameplayEffectExecutionCalculation.h"
#include "CGAS_DamageExecutionCalculation.generated.h"

/**
 * Standard damage execution calculation for CoreGAS
 * This class captures attributes from Source and Target to compute final damage
 * and outputs it to the Target's Damage meta-attribute.
 */
UCLASS()
class COREGAS_API UCGAS_DamageExecutionCalculation : public UGameplayEffectExecutionCalculation
{
	GENERATED_BODY()

public:
	UCGAS_DamageExecutionCalculation();

	virtual void Execute_Implementation(const FGameplayEffectCustomExecutionParameters& ExecutionParams, OUT FGameplayEffectCustomExecutionOutput& OutExecutionOutput) const override;
};
