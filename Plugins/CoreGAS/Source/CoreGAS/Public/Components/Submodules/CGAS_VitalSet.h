// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Types/CGAS_AttributeMacros.h"
#include "Types/CGAS_AttributeTypes.h"
#include "CGAS_VitalSet.generated.h"

/** 生命值变化事件委托 */
DECLARE_MULTICAST_DELEGATE_SixParams(
	FCGAS_OnVitalHealthChanged,
	AActor* /* Instigator */,
	AActor* /* Causer */,
	const FGameplayEffectSpec* /* Spec */,
	float /* Magnitude */,
	float /* OldValue */,
	float /* NewValue */);

/** 濒死/归零事件委托 */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FCGAS_OnVitalOutOfHealth,
	AActor* /* Instigator */,
	AActor* /* Causer */,
	const FGameplayEffectSpec* /* Spec */,
	float /* FatalMagnitude */);

/** 护盾变化事件委托 */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FCGAS_OnVitalShieldChanged,
	AActor* /* Instigator */,
	float /* Delta */,
	float /* OldValue */,
	float /* NewValue */);

/** 上限属性变动委托 */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FCGAS_OnVitalMaxChanged,
	const FGameplayAttribute& /* Attribute */,
	float /* OldMax */,
	float /* NewMax */,
	ECGAS_AttributeMaxChangePolicy /* Policy */);

/**
 * 核心生命与生存属性集 (Vital Set)
 * 包含生命值 (Health)、生命上限 (MaxHealth)、护盾 (Shield)、护盾上限 (MaxShield)。
 */
UCLASS()
class COREGAS_API UCGAS_VitalSet : public UAttributeSet
{
	GENERATED_BODY()

public:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FCGAS_AttributeSetReplicationGracefulFallbackTest;
#endif

	UCGAS_VitalSet();

	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
	virtual void PostAttributeBaseChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) const override;
	virtual void PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) override;

	// ---------- 生命值与上限 (Replicated) ----------

	UPROPERTY(BlueprintReadOnly, Category = "属性|生命", ReplicatedUsing = OnRep_Health)
	FGameplayAttributeData Health;
	ATTRIBUTE_ACCESSORS(UCGAS_VitalSet, Health)

	UPROPERTY(BlueprintReadOnly, Category = "属性|生命", ReplicatedUsing = OnRep_MaxHealth)
	FGameplayAttributeData MaxHealth;
	ATTRIBUTE_ACCESSORS(UCGAS_VitalSet, MaxHealth)

	// ---------- 护盾与上限 (Replicated) ----------

	UPROPERTY(BlueprintReadOnly, Category = "属性|护盾", ReplicatedUsing = OnRep_Shield)
	FGameplayAttributeData Shield;
	ATTRIBUTE_ACCESSORS(UCGAS_VitalSet, Shield)

	UPROPERTY(BlueprintReadOnly, Category = "属性|护盾", ReplicatedUsing = OnRep_MaxShield)
	FGameplayAttributeData MaxShield;
	ATTRIBUTE_ACCESSORS(UCGAS_VitalSet, MaxShield)

	// ---------- 事件委托 (权威端广播) ----------

	FCGAS_OnVitalHealthChanged OnHealthChanged;
	FCGAS_OnVitalOutOfHealth OnOutOfHealth;
	FCGAS_OnVitalShieldChanged OnShieldChanged;
	FCGAS_OnVitalMaxChanged OnMaxChanged;

	// ---------- 策略配置与查询 ----------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "属性|策略")
	ECGAS_AttributeMaxChangePolicy HealthMaxChangePolicy = ECGAS_AttributeMaxChangePolicy::KeepRatio;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "属性|策略")
	ECGAS_AttributeMaxChangePolicy ShieldMaxChangePolicy = ECGAS_AttributeMaxChangePolicy::Keep;

	void SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy InPolicy) { HealthMaxChangePolicy = InPolicy; }
	ECGAS_AttributeMaxChangePolicy GetHealthMaxChangePolicy() const { return HealthMaxChangePolicy; }

	void SetShieldMaxChangePolicy(ECGAS_AttributeMaxChangePolicy InPolicy) { ShieldMaxChangePolicy = InPolicy; }
	ECGAS_AttributeMaxChangePolicy GetShieldMaxChangePolicy() const { return ShieldMaxChangePolicy; }

	bool HasBroadcastedOutOfHealth() const { return bOutOfHealthBroadcasted; }
	void SetOutOfHealthBroadcasted(bool bBroadcasted) { bOutOfHealthBroadcasted = bBroadcasted; }
	void ResetOutOfHealthState() { bOutOfHealthBroadcasted = false; }

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	virtual void OnRep_Health(const FGameplayAttributeData& OldHealth);

	UFUNCTION()
	virtual void OnRep_MaxHealth(const FGameplayAttributeData& OldMaxHealth);

	UFUNCTION()
	virtual void OnRep_Shield(const FGameplayAttributeData& OldShield);

	UFUNCTION()
	virtual void OnRep_MaxShield(const FGameplayAttributeData& OldMaxShield);

private:
	void AdjustAttributeForMaxChange(
		const FGameplayAttributeData& AffectedAttribute,
		float OldMaxValue,
		float NewMaxValue,
		const FGameplayAttribute& AffectedAttributeProperty,
		ECGAS_AttributeMaxChangePolicy Policy) const;

	bool bOutOfHealthBroadcasted = false;
};
