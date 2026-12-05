// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "CGAS_GameplayEffect_Damage.generated.h"

class UAbilitySystemComponent;

/**
 * 基础即时伤害 GameplayEffect。
 * 将伤害值写入 Meta 属性 IncomingDamage，由 UCGAS_AttributeSet 在 PostGameplayEffectExecute 中统一结算。
 * 支持通过 SetByCaller (Tag: SetByCaller.Damage) 动态传递数值，亦可在蓝图子类中覆写 ModifierMagnitude。
 */
UCLASS(Blueprintable, BlueprintType)
class COREGAS_API UCGAS_GameplayEffect_Damage : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UCGAS_GameplayEffect_Damage();

	/** 构造带指定伤害数值与上下文的 GameplayEffectSpecHandle */
	static FGameplayEffectSpecHandle MakeDamageSpec(
		UAbilitySystemComponent* SourceASC,
		float DamageAmount,
		const FGameplayEffectContextHandle& Context);
};
