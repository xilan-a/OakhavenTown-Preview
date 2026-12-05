// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Types/CGAS_AttributeMacros.h"
#include "CGAS_MetaSet.generated.h"

/**
 * 元属性集 (Meta Set)
 * 纯服务端瞬时通道，不复制到客户端。
 * 在 PostGameplayEffectExecute 中统一截获伤害与治疗，并结算至 UCGAS_VitalSet 或旧版 UCGAS_AttributeSet。
 */
UCLASS()
class COREGAS_API UCGAS_MetaSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	UCGAS_MetaSet();

	virtual void PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data) override;

	// ---------- Meta 属性 (不复制，仅服务端通道) ----------

	UPROPERTY(BlueprintReadOnly, Category = "属性|伤害")
	FGameplayAttributeData IncomingDamage;
	ATTRIBUTE_ACCESSORS(UCGAS_MetaSet, IncomingDamage)

	UPROPERTY(BlueprintReadOnly, Category = "属性|治疗")
	FGameplayAttributeData IncomingHealing;
	ATTRIBUTE_ACCESSORS(UCGAS_MetaSet, IncomingHealing)
};
