// Copyright Cooker. All Rights Reserved.

#include "Components/Submodules/CGAS_CombatSet.h"
#include "Net/UnrealNetwork.h"

UCGAS_CombatSet::UCGAS_CombatSet()
{
	InitArmor(0.f);
	InitAttackPower(10.f);
	InitCriticalRate(0.05f); // 5%
	InitCriticalDamageMultiplier(1.5f); // 150%
}

void UCGAS_CombatSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);

	if (Attribute == GetArmorAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Clamp(NewValue, -90.0f, 10000.0f) : 0.0f;
	}
	else if (Attribute == GetAttackPowerAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 0.0f) : 0.0f;
	}
	else if (Attribute == GetCriticalRateAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Clamp(NewValue, 0.0f, 1.0f) : 0.0f;
	}
	else if (Attribute == GetCriticalDamageMultiplierAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 1.0f) : 1.0f;
	}
}

void UCGAS_CombatSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);

	if (Attribute == GetArmorAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Clamp(NewValue, 0.0f, 10000.0f) : 0.0f;
	}
	else if (Attribute == GetAttackPowerAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 0.0f) : 0.0f;
	}
	else if (Attribute == GetCriticalRateAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Clamp(NewValue, 0.0f, 1.0f) : 0.0f;
	}
	else if (Attribute == GetCriticalDamageMultiplierAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 1.0f) : 1.0f;
	}
}

void UCGAS_CombatSet::PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue)
{
	Super::PostAttributeChange(Attribute, OldValue, NewValue);

	if (Attribute == GetArmorAttribute())
	{
		OnArmorChanged.Broadcast(nullptr, NewValue - OldValue, OldValue, NewValue);
	}
}

void UCGAS_CombatSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_CombatSet, Armor, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_CombatSet, AttackPower, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_CombatSet, CriticalRate, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_CombatSet, CriticalDamageMultiplier, COND_None, REPNOTIFY_Always);
}

void UCGAS_CombatSet::OnRep_Armor(const FGameplayAttributeData& OldArmor)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_CombatSet, Armor, OldArmor);
}

void UCGAS_CombatSet::OnRep_AttackPower(const FGameplayAttributeData& OldAttackPower)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_CombatSet, AttackPower, OldAttackPower);
}

void UCGAS_CombatSet::OnRep_CriticalRate(const FGameplayAttributeData& OldCriticalRate)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_CombatSet, CriticalRate, OldCriticalRate);
}

void UCGAS_CombatSet::OnRep_CriticalDamageMultiplier(const FGameplayAttributeData& OldCriticalDamageMultiplier)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_CombatSet, CriticalDamageMultiplier, OldCriticalDamageMultiplier);
}
