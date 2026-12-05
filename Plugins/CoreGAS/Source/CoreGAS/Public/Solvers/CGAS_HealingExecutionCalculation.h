// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayEffectExecutionCalculation.h"
#include "CGAS_HealingExecutionCalculation.generated.h"

/**
 * Execution calculation for healing.
 * Dynamically outputs to UCGAS_MetaSet::IncomingHealing if target has MetaSet,
 * or falls back to UCGAS_AttributeSet::IncomingHealing.
 * This completely avoids creating unwanted attribute sets via static GE modifiers.
 */
UCLASS()
class COREGAS_API UCGAS_HealingExecutionCalculation : public UGameplayEffectExecutionCalculation
{
	GENERATED_BODY()

public:
	UCGAS_HealingExecutionCalculation();

	virtual void Execute_Implementation(
		const FGameplayEffectCustomExecutionParameters& ExecutionParams,
		OUT FGameplayEffectCustomExecutionOutput& OutExecutionOutput) const override;
};
