// Copyright Cooker Game. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Actors/CCB_CombatDummy.h"
#include "AbilitySystemInterface.h"
#include "CCB_GASCombatDummy.generated.h"

class UCGAS_AbilitySystemComponent;
class UCGAS_VitalSet;
class UCGAS_MetaSet;
class UTextRenderComponent;

/**
 * 演示关卡专用 GAS 双轨对账假人 (挂载 CoreGAS ASC + VitalSet + MetaSet + Port B 桥接)
 * 与普通 Non-GAS 假人并列放置在 Lab 8，用于验证伤害公式、护盾折算与属性结算的一致性
 */
UCLASS(Blueprintable)
class CORECOMBATLEVEL_API ACCB_GASCombatDummy : public ACCB_CombatDummy, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	ACCB_GASCombatDummy();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// IAbilitySystemInterface
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

	// ICCB_DamageReceiver (Port B 重写，走 GAS 属性管线)
	virtual FCCB_DamageResult ReceiveDamage(const FCCB_DamagePacket& Packet) override;

	virtual void ResetCombatTestDummy() override;

	virtual void OnRep_CurrentHealth() override;

	UFUNCTION()
	void OnRep_ConfiguredArmor();

	virtual void RefreshStatusWidget() override;

	void SetArmorValue(float InArmor);
	float GetConfiguredArmor() const { return ConfiguredArmor; }

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|GAS")
	TObjectPtr<UCGAS_AbilitySystemComponent> AbilitySystemComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|GAS")
	TObjectPtr<UCGAS_VitalSet> VitalAttributeSet;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "CCB|GAS")
	TObjectPtr<UCGAS_MetaSet> MetaAttributeSet;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UTextRenderComponent> GASTitleText;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, ReplicatedUsing = OnRep_ConfiguredArmor, Category = "CCB|GAS", meta = (ClampMin = "0.0", UIMin = "0.0"))
	float ConfiguredArmor = 0.0f;

private:
	void RefreshGASDisplay();
};
