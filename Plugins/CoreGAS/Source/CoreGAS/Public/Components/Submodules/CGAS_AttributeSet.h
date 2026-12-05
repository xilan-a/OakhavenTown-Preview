// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Types/CGAS_AttributeMacros.h"
#include "Types/CGAS_AttributeTypes.h"
#include "CGAS_AttributeSet.generated.h"

/** 生命值变化事件委托（服务端权威触发，广播伤害/治疗与变化前后数值） */
DECLARE_MULTICAST_DELEGATE_SixParams(
	FCGAS_OnHealthChanged,
	AActor* /* Instigator */,
	AActor* /* Causer */,
	const FGameplayEffectSpec* /* Spec */,
	float /* Magnitude (Damage > 0, Heal < 0) */,
	float /* OldValue */,
	float /* NewValue */);

/** 濒死/归零事件委托（服务端权威触发，仅在由生至死单次触发，防止连续伤害反复广播） */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FCGAS_OnOutOfHealth,
	AActor* /* Instigator */,
	AActor* /* Causer */,
	const FGameplayEffectSpec* /* Spec */,
	float /* FatalMagnitude */);

/** 上限属性变动委托（服务端权威触发，广播上限调整及策略） */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FCGAS_OnMaxChanged,
	const FGameplayAttribute& /* Attribute */,
	float /* OldMax */,
	float /* NewMax */,
	ECGAS_AttributeMaxChangePolicy /* Policy */);

/**
 * 历史通用属性集（已废弃，作为兼容层保留以兼容现有资产）
 * 新开发与角色配置请按领域使用 UCGAS_VitalSet, UCGAS_ResourceSet, UCGAS_CombatSet, UCGAS_MovementSet, UCGAS_MetaSet。
 */
UCLASS(meta = (DisplayName = "CGAS Attribute Set (Legacy)", DeprecationMessage = "UCGAS_AttributeSet is deprecated; please use UCGAS_VitalSet, UCGAS_ResourceSet, etc."))
class COREGAS_API UCGAS_AttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	UCGAS_AttributeSet();

	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
	virtual void PostAttributeBaseChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) const override;
	virtual void PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) override;
	virtual void PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data) override;

	// ---------- 生命值与上限 (Replicated) ----------

	UPROPERTY(BlueprintReadOnly, Category = "属性|生命", ReplicatedUsing = OnRep_Health)
	FGameplayAttributeData Health;
	ATTRIBUTE_ACCESSORS(UCGAS_AttributeSet, Health)

	UPROPERTY(BlueprintReadOnly, Category = "属性|生命", ReplicatedUsing = OnRep_MaxHealth)
	FGameplayAttributeData MaxHealth;
	ATTRIBUTE_ACCESSORS(UCGAS_AttributeSet, MaxHealth)

	// ---------- 耐力与上限 (Replicated) ----------

	UPROPERTY(BlueprintReadOnly, Category = "属性|耐力", ReplicatedUsing = OnRep_Stamina)
	FGameplayAttributeData Stamina;
	ATTRIBUTE_ACCESSORS(UCGAS_AttributeSet, Stamina)

	UPROPERTY(BlueprintReadOnly, Category = "属性|耐力", ReplicatedUsing = OnRep_MaxStamina)
	FGameplayAttributeData MaxStamina;
	ATTRIBUTE_ACCESSORS(UCGAS_AttributeSet, MaxStamina)

	// ---------- Meta 属性 (不复制，仅服务端瞬时计算通道) ----------

	/** 历史兼容 Meta 属性：接收伤害 */
	UPROPERTY(BlueprintReadOnly, Category = "属性|伤害")
	FGameplayAttributeData Damage;
	ATTRIBUTE_ACCESSORS(UCGAS_AttributeSet, Damage)

	/** 规范 Meta 属性：接收伤害（非同步，PostGameplayEffectExecute 结算后清零） */
	UPROPERTY(BlueprintReadOnly, Category = "属性|伤害")
	FGameplayAttributeData IncomingDamage;
	ATTRIBUTE_ACCESSORS(UCGAS_AttributeSet, IncomingDamage)

	/** 规范 Meta 属性：接收治疗（非同步，PostGameplayEffectExecute 结算后清零） */
	UPROPERTY(BlueprintReadOnly, Category = "属性|治疗")
	FGameplayAttributeData IncomingHealing;
	ATTRIBUTE_ACCESSORS(UCGAS_AttributeSet, IncomingHealing)

	// ---------- 事件委托 (权威端广播) ----------

	FCGAS_OnHealthChanged OnHealthChanged;
	FCGAS_OnOutOfHealth OnOutOfHealth;
	FCGAS_OnMaxChanged OnMaxChanged;

	// ---------- 策略配置与查询 ----------

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "属性|策略")
	ECGAS_AttributeMaxChangePolicy HealthMaxChangePolicy = ECGAS_AttributeMaxChangePolicy::KeepRatio;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "属性|策略")
	ECGAS_AttributeMaxChangePolicy StaminaMaxChangePolicy = ECGAS_AttributeMaxChangePolicy::Keep;

	void SetHealthMaxChangePolicy(ECGAS_AttributeMaxChangePolicy InPolicy) { HealthMaxChangePolicy = InPolicy; }
	ECGAS_AttributeMaxChangePolicy GetHealthMaxChangePolicy() const { return HealthMaxChangePolicy; }

	void SetStaminaMaxChangePolicy(ECGAS_AttributeMaxChangePolicy InPolicy) { StaminaMaxChangePolicy = InPolicy; }
	ECGAS_AttributeMaxChangePolicy GetStaminaMaxChangePolicy() const { return StaminaMaxChangePolicy; }

	bool HasBroadcastedOutOfHealth() const { return bOutOfHealthBroadcasted; }
	void SetOutOfHealthBroadcasted(bool bInBroadcasted) { bOutOfHealthBroadcasted = bInBroadcasted; }
	void ResetOutOfHealthState() { bOutOfHealthBroadcasted = false; }

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	virtual void OnRep_Health(const FGameplayAttributeData& OldHealth);

	UFUNCTION()
	virtual void OnRep_MaxHealth(const FGameplayAttributeData& OldMaxHealth);

	UFUNCTION()
	virtual void OnRep_Stamina(const FGameplayAttributeData& OldStamina);

	UFUNCTION()
	virtual void OnRep_MaxStamina(const FGameplayAttributeData& OldMaxStamina);

private:
	void AdjustAttributeForMaxChange(
		const FGameplayAttributeData& AffectedAttribute,
		float OldMaxValue,
		float NewMaxValue,
		const FGameplayAttribute& AffectedAttributeProperty,
		ECGAS_AttributeMaxChangePolicy Policy) const;

	/** 标记是否已广播过 OutOfHealth，防止重复伤害重复广播 */
	bool bOutOfHealthBroadcasted = false;
};
