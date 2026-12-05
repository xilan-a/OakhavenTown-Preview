// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemGlobals.h"
#include "Types/CGAS_GameplayEffectContext.h"
#include "CGAS_AbilitySystemGlobals.generated.h"

/**
 * 3A 工业级标准全局 AbilitySystemGlobals (WP1.2 / P1-6)
 * 重写 AllocGameplayEffectContext()，确保引擎各处创建的 EffectContext 均为 FCGAS_GameplayEffectContext。
 */
UCLASS()
class COREGAS_API UCGAS_AbilitySystemGlobals : public UAbilitySystemGlobals
{
	GENERATED_BODY()

public:
	UCGAS_AbilitySystemGlobals(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual FGameplayEffectContext* AllocGameplayEffectContext() const override;
};
