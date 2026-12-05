// Copyright Cooker. All Rights Reserved.

#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Net/UnrealNetwork.h"
#include "AbilitySystemComponent.h"

UCGAS_ResourceSet::UCGAS_ResourceSet()
{
	InitStamina(100.f);
	InitMaxStamina(100.f);
	InitStaminaRegenRate(5.f);
}

void UCGAS_ResourceSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);

	if (Attribute == GetMaxStaminaAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 0.0f) : 0.0f;
	}
	else if (Attribute == GetStaminaAttribute())
	{
		const float MaxVal = FMath::IsFinite(GetMaxStamina()) ? FMath::Max(GetMaxStamina(), 0.0f) : 0.0f;
		NewValue = FMath::IsFinite(NewValue) ? FMath::Clamp(NewValue, 0.0f, MaxVal) : 0.0f;
	}
	else if (Attribute == GetStaminaRegenRateAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 0.0f) : 0.0f;
	}
}

void UCGAS_ResourceSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);

	if (Attribute == GetMaxStaminaAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 0.0f) : 0.0f;
	}
	else if (Attribute == GetStaminaAttribute())
	{
		const float MaxVal = FMath::IsFinite(GetMaxStamina()) ? FMath::Max(GetMaxStamina(), 0.0f) : 0.0f;
		NewValue = FMath::IsFinite(NewValue) ? FMath::Clamp(NewValue, 0.0f, MaxVal) : 0.0f;
	}
	else if (Attribute == GetStaminaRegenRateAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 0.0f) : 0.0f;
	}
}

void UCGAS_ResourceSet::PostAttributeBaseChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) const
{
	Super::PostAttributeBaseChange(Attribute, OldValue, NewValue);

	UAbilitySystemComponent* AbilityComp = GetOwningAbilitySystemComponent();
	if (!AbilityComp) return;
	const AActor* AuthorityActor = AbilityComp->GetOwnerActor() ? AbilityComp->GetOwnerActor() : AbilityComp->GetAvatarActor();
	if (AuthorityActor && !AuthorityActor->HasAuthority()) return;

	if (Attribute == GetMaxStaminaAttribute())
	{
		AdjustAttributeForMaxChange(Stamina, OldValue, NewValue, GetStaminaAttribute(), StaminaMaxChangePolicy);
	}
}

void UCGAS_ResourceSet::PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue)
{
	Super::PostAttributeChange(Attribute, OldValue, NewValue);

	if (Attribute == GetStaminaAttribute())
	{
		OnStaminaChanged.Broadcast(nullptr, NewValue - OldValue, OldValue, NewValue);
	}
	else if (Attribute == GetMaxStaminaAttribute())
	{
		// [CGAS-P1-01] 临时减上限 Debuff 仅钳制 CurrentValue，不破坏永久 BaseValue
		const float SafeNewMax = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 0.0f) : 0.0f;
		if (GetStamina() > SafeNewMax)
		{
			Stamina.SetCurrentValue(SafeNewMax);
		}
		else if (SafeNewMax > OldValue && OldValue < MaxStamina.GetBaseValue()
			&& Stamina.GetBaseValue() > GetStamina() && FMath::IsNearlyEqual(GetStamina(), OldValue))
		{
			Stamina.SetCurrentValue(FMath::Min(Stamina.GetBaseValue(), SafeNewMax));
		}
		OnMaxChanged.Broadcast(Attribute, OldValue, NewValue, StaminaMaxChangePolicy);
	}
}

void UCGAS_ResourceSet::AdjustAttributeForMaxChange(
	const FGameplayAttributeData& AffectedAttribute,
	float OldMaxValue,
	float NewMaxValue,
	const FGameplayAttribute& AffectedAttributeProperty,
	ECGAS_AttributeMaxChangePolicy Policy) const
{
	UAbilitySystemComponent* AbilityComp = GetOwningAbilitySystemComponent();
	if (!AbilityComp) return;
	if (!FMath::IsFinite(OldMaxValue) || !FMath::IsFinite(NewMaxValue)) return;
	if (FMath::IsNearlyEqual(OldMaxValue, NewMaxValue)) return;

	// [SEC-04 / CGAS-P1-01] 仅在权威端基于真实 OldBaseValue -> NewBaseValue 调整
	const float CurrentBase = AffectedAttribute.GetBaseValue();
	if (!FMath::IsFinite(CurrentBase)) return;
	float NewBaseVal = CurrentBase;

	if (NewMaxValue > OldMaxValue)
	{
		switch (Policy)
		{
		case ECGAS_AttributeMaxChangePolicy::Keep:
			NewBaseVal = FMath::Min(CurrentBase, NewMaxValue);
			break;
		case ECGAS_AttributeMaxChangePolicy::KeepRatio:
			NewBaseVal = (OldMaxValue > 0.0f) ? (CurrentBase * (NewMaxValue / OldMaxValue)) : NewMaxValue;
			break;
		case ECGAS_AttributeMaxChangePolicy::FillDelta:
			NewBaseVal = CurrentBase + (NewMaxValue - OldMaxValue);
			break;
		}
	}
	else
	{
		if (Policy == ECGAS_AttributeMaxChangePolicy::KeepRatio && OldMaxValue > 0.0f)
		{
			NewBaseVal = CurrentBase * (NewMaxValue / OldMaxValue);
		}
		else
		{
			NewBaseVal = FMath::Min(CurrentBase, NewMaxValue);
		}
	}

	NewBaseVal = FMath::Clamp(NewBaseVal, 0.0f, FMath::Max(NewMaxValue, 0.0f));
	if (!FMath::IsNearlyEqual(CurrentBase, NewBaseVal))
	{
		AbilityComp->SetNumericAttributeBase(AffectedAttributeProperty, NewBaseVal);
	}
}

void UCGAS_ResourceSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_ResourceSet, Stamina, COND_OwnerOnly, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_ResourceSet, MaxStamina, COND_OwnerOnly, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_ResourceSet, StaminaRegenRate, COND_OwnerOnly, REPNOTIFY_Always);
}

void UCGAS_ResourceSet::OnRep_Stamina(const FGameplayAttributeData& OldStamina)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_ResourceSet, Stamina, OldStamina);
}

void UCGAS_ResourceSet::OnRep_MaxStamina(const FGameplayAttributeData& OldMaxStamina)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_ResourceSet, MaxStamina, OldMaxStamina);
}

void UCGAS_ResourceSet::OnRep_StaminaRegenRate(const FGameplayAttributeData& OldStaminaRegenRate)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_ResourceSet, StaminaRegenRate, OldStaminaRegenRate);
}
