// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Types/CGAS_AttributeMacros.h"
#include "CGAS_CombatSet.generated.h"

/** 护甲变化委托 */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FCGAS_OnCombatArmorChanged,
	AActor* /* Instigator */,
	float /* Delta */,
	float /* OldValue */,
	float /* NewValue */);

/**
 * 战斗属性集 (Combat Set)
 * 包含护甲 (Armor)、攻击力 (AttackPower)、暴击率 (CriticalRate)、暴击伤害倍率 (CriticalDamageMultiplier)。
 */
UCLASS()
class COREGAS_API UCGAS_CombatSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	UCGAS_CombatSet();

	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
	virtual void PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) override;

	// ---------- 战斗属性 (Replicated) ----------

	UPROPERTY(BlueprintReadOnly, Category = "属性|战斗", ReplicatedUsing = OnRep_Armor)
	FGameplayAttributeData Armor;
	ATTRIBUTE_ACCESSORS(UCGAS_CombatSet, Armor)

	UPROPERTY(BlueprintReadOnly, Category = "属性|战斗", ReplicatedUsing = OnRep_AttackPower)
	FGameplayAttributeData AttackPower;
	ATTRIBUTE_ACCESSORS(UCGAS_CombatSet, AttackPower)

	UPROPERTY(BlueprintReadOnly, Category = "属性|战斗", ReplicatedUsing = OnRep_CriticalRate)
	FGameplayAttributeData CriticalRate;
	ATTRIBUTE_ACCESSORS(UCGAS_CombatSet, CriticalRate)

	UPROPERTY(BlueprintReadOnly, Category = "属性|战斗", ReplicatedUsing = OnRep_CriticalDamageMultiplier)
	FGameplayAttributeData CriticalDamageMultiplier;
	ATTRIBUTE_ACCESSORS(UCGAS_CombatSet, CriticalDamageMultiplier)

	FCGAS_OnCombatArmorChanged OnArmorChanged;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	virtual void OnRep_Armor(const FGameplayAttributeData& OldArmor);

	UFUNCTION()
	virtual void OnRep_AttackPower(const FGameplayAttributeData& OldAttackPower);

	UFUNCTION()
	virtual void OnRep_CriticalRate(const FGameplayAttributeData& OldCriticalRate);

	UFUNCTION()
	virtual void OnRep_CriticalDamageMultiplier(const FGameplayAttributeData& OldCriticalDamageMultiplier);
};
