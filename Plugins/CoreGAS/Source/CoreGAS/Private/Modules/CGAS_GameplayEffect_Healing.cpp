// Copyright Cooker. All Rights Reserved.

#include "Modules/CGAS_GameplayEffect_Healing.h"
#include "Solvers/CGAS_HealingExecutionCalculation.h"
#include "Types/CGAS_Tags.h"
#include "AbilitySystemComponent.h"

UCGAS_GameplayEffect_Healing::UCGAS_GameplayEffect_Healing()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;

	FGameplayEffectExecutionDefinition ExecDef;
	ExecDef.CalculationClass = UCGAS_HealingExecutionCalculation::StaticClass();
	Executions.Add(ExecDef);
}

FGameplayEffectSpecHandle UCGAS_GameplayEffect_Healing::MakeHealingSpec(
	UAbilitySystemComponent* SourceASC,
	float HealingAmount,
	const FGameplayEffectContextHandle& Context)
{
	if (!SourceASC) return FGameplayEffectSpecHandle();

	FGameplayEffectSpecHandle SpecHandle = SourceASC->MakeOutgoingSpec(StaticClass(), 1.0f, Context);
	if (SpecHandle.IsValid())
	{
		SpecHandle.Data->SetSetByCallerMagnitude(CGAS_Tags::SetByCaller::Healing, HealingAmount);
	}
	return SpecHandle;
}
