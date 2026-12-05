// Copyright Cooker. All Rights Reserved.

#include "Modules/CGAS_GameplayEffect_Damage.h"
#include "Solvers/CGAS_DamageExecutionCalculation.h"
#include "Types/CGAS_Tags.h"
#include "AbilitySystemComponent.h"

UCGAS_GameplayEffect_Damage::UCGAS_GameplayEffect_Damage()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;

	FGameplayEffectExecutionDefinition ExecDef;
	ExecDef.CalculationClass = UCGAS_DamageExecutionCalculation::StaticClass();
	Executions.Add(ExecDef);
}

FGameplayEffectSpecHandle UCGAS_GameplayEffect_Damage::MakeDamageSpec(
	UAbilitySystemComponent* SourceASC,
	float DamageAmount,
	const FGameplayEffectContextHandle& Context)
{
	if (!SourceASC) return FGameplayEffectSpecHandle();

	FGameplayEffectSpecHandle SpecHandle = SourceASC->MakeOutgoingSpec(StaticClass(), 1.0f, Context);
	if (SpecHandle.IsValid())
	{
		SpecHandle.Data->SetSetByCallerMagnitude(CGAS_Tags::SetByCaller::Damage, DamageAmount);
	}
	return SpecHandle;
}
