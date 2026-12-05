// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "CGAS_GameplayEffect_Healing.generated.h"

class UAbilitySystemComponent;

/**
 * 基础即时治疗 GameplayEffect。
 * 将治疗值写入 Meta 属性 IncomingHealing，由 UCGAS_AttributeSet 在 PostGameplayEffectExecute 中统一结算。
 * 支持通过 SetByCaller (Tag: SetByCaller.Healing) 动态传递数值，亦可在蓝图子类中覆写 ModifierMagnitude。
 */
UCLASS(Blueprintable, BlueprintType)
class COREGAS_API UCGAS_GameplayEffect_Healing : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UCGAS_GameplayEffect_Healing();

	/** 构造带指定治疗数值与上下文的 GameplayEffectSpecHandle */
	static FGameplayEffectSpecHandle MakeHealingSpec(
		UAbilitySystemComponent* SourceASC,
		float HealingAmount,
		const FGameplayEffectContextHandle& Context);
};
