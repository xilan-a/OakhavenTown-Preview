// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Types/CGAS_AttributeMacros.h"
#include "CGAS_SurvivalAttributeSet.generated.h"

/**
 * 玩家生存属性集 (Survival Attribute Set)
 * 包含体感温度 (Temperature)、湿度 (Humidity)、饥饿度 (Hunger) 与有效最大耐力 (EffectiveMaxStamina)。
 * 全部采用 COND_OwnerOnly 仅向拥有者客户端复制，保证多人联机安全性与带宽精简。
 */
UCLASS()
class COREGAS_API UCGAS_SurvivalAttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	UCGAS_SurvivalAttributeSet();

	virtual void PostInitProperties() override;
	virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 有效体感温度（摄氏度） */
	UPROPERTY(BlueprintReadOnly, Category = "属性|生存", ReplicatedUsing = OnRep_Temperature)
	FGameplayAttributeData Temperature;
	ATTRIBUTE_ACCESSORS(UCGAS_SurvivalAttributeSet, Temperature)

	/** 潮湿度百分比 [0, 100] */
	UPROPERTY(BlueprintReadOnly, Category = "属性|生存", ReplicatedUsing = OnRep_Humidity)
	FGameplayAttributeData Humidity;
	ATTRIBUTE_ACCESSORS(UCGAS_SurvivalAttributeSet, Humidity)

	/** 饥饿度百分比 [0, 100]，0 为完全饱腹，100 为极度饥饿 */
	UPROPERTY(BlueprintReadOnly, Category = "属性|生存", ReplicatedUsing = OnRep_Hunger)
	FGameplayAttributeData Hunger;
	ATTRIBUTE_ACCESSORS(UCGAS_SurvivalAttributeSet, Hunger)

	/** 经受伤/饥饿/冷热/潮湿折算后的有效最大耐力上限 */
	UPROPERTY(BlueprintReadOnly, Category = "属性|生存", ReplicatedUsing = OnRep_EffectiveMaxStamina)
	FGameplayAttributeData EffectiveMaxStamina;
	ATTRIBUTE_ACCESSORS(UCGAS_SurvivalAttributeSet, EffectiveMaxStamina)

protected:
	UFUNCTION()
	void OnRep_Temperature(const FGameplayAttributeData& OldTemperature);

	UFUNCTION()
	void OnRep_Humidity(const FGameplayAttributeData& OldHumidity);

	UFUNCTION()
	void OnRep_Hunger(const FGameplayAttributeData& OldHunger);

	UFUNCTION()
	void OnRep_EffectiveMaxStamina(const FGameplayAttributeData& OldEffectiveMaxStamina);

private:
	float ClampAttributeValue(const FGameplayAttribute& Attribute, float NewValue) const;
};
