// Copyright Cooker. All Rights Reserved.

#include "Modules/CGAS_AbilitySystemGlobals.h"

UCGAS_AbilitySystemGlobals::UCGAS_AbilitySystemGlobals(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

FGameplayEffectContext* UCGAS_AbilitySystemGlobals::AllocGameplayEffectContext() const
{
	return new FCGAS_GameplayEffectContext();
}
