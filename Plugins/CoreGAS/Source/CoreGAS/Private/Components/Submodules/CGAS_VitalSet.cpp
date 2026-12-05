// Copyright Cooker. All Rights Reserved.

#include "Components/Submodules/CGAS_VitalSet.h"
#include "Net/UnrealNetwork.h"
#include "AbilitySystemComponent.h"

UCGAS_VitalSet::UCGAS_VitalSet()
{
	InitHealth(100.f);
	InitMaxHealth(100.f);
	InitShield(0.f);
	InitMaxShield(0.f);
}

void UCGAS_VitalSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);

	if (Attribute == GetMaxHealthAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 1.0f) : 1.0f;
	}
	else if (Attribute == GetHealthAttribute())
	{
		const float MaxVal = FMath::IsFinite(GetMaxHealth()) ? FMath::Max(GetMaxHealth(), 1.0f) : 1.0f;
		NewValue = FMath::IsFinite(NewValue) ? FMath::Clamp(NewValue, 0.0f, MaxVal) : 0.0f;
	}
	else if (Attribute == GetMaxShieldAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 0.0f) : 0.0f;
	}
	else if (Attribute == GetShieldAttribute())
	{
		const float MaxVal = FMath::IsFinite(GetMaxShield()) ? FMath::Max(GetMaxShield(), 0.0f) : 0.0f;
		NewValue = FMath::IsFinite(NewValue) ? FMath::Clamp(NewValue, 0.0f, MaxVal) : 0.0f;
	}
}

void UCGAS_VitalSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);

	if (Attribute == GetMaxHealthAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 1.0f) : 1.0f;
	}
	else if (Attribute == GetHealthAttribute())
	{
		const float MaxVal = FMath::IsFinite(GetMaxHealth()) ? FMath::Max(GetMaxHealth(), 1.0f) : 1.0f;
		NewValue = FMath::IsFinite(NewValue) ? FMath::Clamp(NewValue, 0.0f, MaxVal) : 0.0f;
	}
	else if (Attribute == GetMaxShieldAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 0.0f) : 0.0f;
	}
	else if (Attribute == GetShieldAttribute())
	{
		const float MaxVal = FMath::IsFinite(GetMaxShield()) ? FMath::Max(GetMaxShield(), 0.0f) : 0.0f;
		NewValue = FMath::IsFinite(NewValue) ? FMath::Clamp(NewValue, 0.0f, MaxVal) : 0.0f;
	}
}

void UCGAS_VitalSet::PostAttributeBaseChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) const
{
	Super::PostAttributeBaseChange(Attribute, OldValue, NewValue);

	UAbilitySystemComponent* AbilityComp = GetOwningAbilitySystemComponent();
	if (!AbilityComp) return;
	const AActor* AuthorityActor = AbilityComp->GetOwnerActor() ? AbilityComp->GetOwnerActor() : AbilityComp->GetAvatarActor();
	if (AuthorityActor && !AuthorityActor->HasAuthority()) return;

	if (Attribute == GetMaxHealthAttribute())
	{
		AdjustAttributeForMaxChange(Health, OldValue, NewValue, GetHealthAttribute(), HealthMaxChangePolicy);
	}
	else if (Attribute == GetMaxShieldAttribute())
	{
		AdjustAttributeForMaxChange(Shield, OldValue, NewValue, GetShieldAttribute(), ShieldMaxChangePolicy);
	}
}

void UCGAS_VitalSet::PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue)
{
	Super::PostAttributeChange(Attribute, OldValue, NewValue);

	if (Attribute == GetHealthAttribute() && NewValue > 0.0f)
	{
		bOutOfHealthBroadcasted = false;
	}

	if (Attribute == GetMaxHealthAttribute())
	{
		// [CGAS-P1-01] 临时减上限 Debuff 仅钳制 CurrentValue，不破坏永久 BaseValue；Debuff 消退时恢复至 BaseValue
		const float SafeNewMax = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 1.0f) : 1.0f;
		if (GetHealth() > SafeNewMax)
		{
			Health.SetCurrentValue(SafeNewMax);
		}
		else if (SafeNewMax > OldValue && OldValue < MaxHealth.GetBaseValue()
			&& Health.GetBaseValue() > GetHealth() && FMath::IsNearlyEqual(GetHealth(), OldValue))
		{
			Health.SetCurrentValue(FMath::Min(Health.GetBaseValue(), SafeNewMax));
		}
		OnMaxChanged.Broadcast(Attribute, OldValue, NewValue, HealthMaxChangePolicy);
	}
	else if (Attribute == GetMaxShieldAttribute())
	{
		const float SafeNewMax = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 0.0f) : 0.0f;
		if (GetShield() > SafeNewMax)
		{
			Shield.SetCurrentValue(SafeNewMax);
		}
		else if (SafeNewMax > OldValue && OldValue < MaxShield.GetBaseValue()
			&& Shield.GetBaseValue() > GetShield() && FMath::IsNearlyEqual(GetShield(), OldValue))
		{
			Shield.SetCurrentValue(FMath::Min(Shield.GetBaseValue(), SafeNewMax));
		}
		OnMaxChanged.Broadcast(Attribute, OldValue, NewValue, ShieldMaxChangePolicy);
	}
}

void UCGAS_VitalSet::AdjustAttributeForMaxChange(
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

	// [SEC-04 / CGAS-P1-01] 仅在权威端基于真实 OldBaseValue -> NewBaseValue 调整，避免跨端漂移或烘焙临时 Buff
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

void UCGAS_VitalSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_VitalSet, Health, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_VitalSet, MaxHealth, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_VitalSet, Shield, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_VitalSet, MaxShield, COND_None, REPNOTIFY_Always);
}

void UCGAS_VitalSet::OnRep_Health(const FGameplayAttributeData& OldHealth)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_VitalSet, Health, OldHealth);
}

void UCGAS_VitalSet::OnRep_MaxHealth(const FGameplayAttributeData& OldMaxHealth)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_VitalSet, MaxHealth, OldMaxHealth);
}

void UCGAS_VitalSet::OnRep_Shield(const FGameplayAttributeData& OldShield)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_VitalSet, Shield, OldShield);
}

void UCGAS_VitalSet::OnRep_MaxShield(const FGameplayAttributeData& OldMaxShield)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_VitalSet, MaxShield, OldMaxShield);
}
