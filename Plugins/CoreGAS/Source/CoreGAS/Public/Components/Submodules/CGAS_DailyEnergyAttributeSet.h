// Copyright Cooker. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Types/CGAS_AttributeMacros.h"
#include "CGAS_DailyEnergyAttributeSet.generated.h"

/**
 * 玩家每日体力属性集 (Daily Energy Attribute Set)
 * 包含每日体力 (DailyEnergy) 与每日体力上限 (MaxDailyEnergy)，用于种田、工具使用及睡眠恢复。
 */
UCLASS()
class COREGAS_API UCGAS_DailyEnergyAttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	UCGAS_DailyEnergyAttributeSet();

	virtual void PostInitProperties() override;
	virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(BlueprintReadOnly, Category = "属性|每日体力", ReplicatedUsing = OnRep_DailyEnergy)
	FGameplayAttributeData DailyEnergy;
	ATTRIBUTE_ACCESSORS(UCGAS_DailyEnergyAttributeSet, DailyEnergy)

	UPROPERTY(BlueprintReadOnly, Category = "属性|每日体力", ReplicatedUsing = OnRep_MaxDailyEnergy)
	FGameplayAttributeData MaxDailyEnergy;
	ATTRIBUTE_ACCESSORS(UCGAS_DailyEnergyAttributeSet, MaxDailyEnergy)

protected:
	UFUNCTION()
	void OnRep_DailyEnergy(const FGameplayAttributeData& OldDailyEnergy);

	UFUNCTION()
	void OnRep_MaxDailyEnergy(const FGameplayAttributeData& OldMaxDailyEnergy);

private:
	float ClampAttributeValue(const FGameplayAttribute& Attribute, float NewValue) const;
};
