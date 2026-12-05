// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Types/CGAS_AttributeMacros.h"
#include "Types/CGAS_AttributeTypes.h"
#include "CGAS_ResourceSet.generated.h"

/** 耐力变动委托 */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FCGAS_OnResourceStaminaChanged,
	AActor* /* Instigator */,
	float /* Delta */,
	float /* OldValue */,
	float /* NewValue */);

/** 上限变动委托 */
DECLARE_MULTICAST_DELEGATE_FourParams(
	FCGAS_OnResourceMaxChanged,
	const FGameplayAttribute& /* Attribute */,
	float /* OldMax */,
	float /* NewMax */,
	ECGAS_AttributeMaxChangePolicy /* Policy */);

/**
 * 玩家/角色行动资源集 (Resource Set)
 * 包含耐力 (Stamina)、耐力上限 (MaxStamina)、耐力恢复速率 (StaminaRegenRate)。
 * 遵循 COND_OwnerOnly 仅向拥有者客户端复制，消除跨玩家无谓复制开销。
 */
UCLASS()
class COREGAS_API UCGAS_ResourceSet : public UAttributeSet
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FCGAS_AttributeSetResourceOwnerOnlyTest;
#endif

public:
	UCGAS_ResourceSet();

	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
	virtual void PostAttributeBaseChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) const override;
	virtual void PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) override;

	// ---------- 耐力与上限 (Owner-Only Replicated) ----------

	UPROPERTY(BlueprintReadOnly, Category = "属性|耐力", ReplicatedUsing = OnRep_Stamina)
	FGameplayAttributeData Stamina;
	ATTRIBUTE_ACCESSORS(UCGAS_ResourceSet, Stamina)

	UPROPERTY(BlueprintReadOnly, Category = "属性|耐力", ReplicatedUsing = OnRep_MaxStamina)
	FGameplayAttributeData MaxStamina;
	ATTRIBUTE_ACCESSORS(UCGAS_ResourceSet, MaxStamina)

	UPROPERTY(BlueprintReadOnly, Category = "属性|耐力", ReplicatedUsing = OnRep_StaminaRegenRate)
	FGameplayAttributeData StaminaRegenRate;
	ATTRIBUTE_ACCESSORS(UCGAS_ResourceSet, StaminaRegenRate)

	// ---------- 委托与策略 ----------

	FCGAS_OnResourceStaminaChanged OnStaminaChanged;
	FCGAS_OnResourceMaxChanged OnMaxChanged;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "属性|策略")
	ECGAS_AttributeMaxChangePolicy StaminaMaxChangePolicy = ECGAS_AttributeMaxChangePolicy::Keep;

	void SetStaminaMaxChangePolicy(ECGAS_AttributeMaxChangePolicy InPolicy) { StaminaMaxChangePolicy = InPolicy; }
	ECGAS_AttributeMaxChangePolicy GetStaminaMaxChangePolicy() const { return StaminaMaxChangePolicy; }

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	virtual void OnRep_Stamina(const FGameplayAttributeData& OldStamina);

	UFUNCTION()
	virtual void OnRep_MaxStamina(const FGameplayAttributeData& OldMaxStamina);

	UFUNCTION()
	virtual void OnRep_StaminaRegenRate(const FGameplayAttributeData& OldStaminaRegenRate);

private:
	void AdjustAttributeForMaxChange(
		const FGameplayAttributeData& AffectedAttribute,
		float OldMaxValue,
		float NewMaxValue,
		const FGameplayAttribute& AffectedAttributeProperty,
		ECGAS_AttributeMaxChangePolicy Policy) const;
};
