// Copyright Cooker. All Rights Reserved.

#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_MetaSet.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Types/CGAS_GameplayEffectContext.h"
#include "Net/UnrealNetwork.h"
#include "GameplayEffectExtension.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "Types/CGAS_Tags.h"
#include "AbilitySystemComponent.h"
#include "Components/CGAS_AbilitySystemComponent.h"

namespace
{
	FGameplayAbilityTargetDataHandle MakeTargetDataFromEffectContext(const FGameplayEffectContextHandle& Context)
	{
		FGameplayAbilityTargetDataHandle TargetData;
		if (const FHitResult* HitResult = Context.GetHitResult())
		{
			FGameplayAbilityTargetData_SingleTargetHit* SingleTargetHit = new FGameplayAbilityTargetData_SingleTargetHit();
			SingleTargetHit->HitResult = *HitResult;
			TargetData.Add(SingleTargetHit);
		}
		return TargetData;
	}

	FGameplayEventData MakeDamageEventData(
		const FGameplayTag EventTag,
		AActor* SourceActor,
		AActor* TargetActor,
		const float Damage,
		const FGameplayEffectContextHandle& Context,
		const FGameplayAbilityTargetDataHandle& TargetData)
	{
		FGameplayEventData EventData;
		EventData.EventTag = EventTag;
		EventData.Instigator = SourceActor;
		EventData.Target = TargetActor;
		EventData.EventMagnitude = Damage;
		EventData.ContextHandle = Context;
		EventData.TargetData = TargetData;
		return EventData;
	}
}

UCGAS_AttributeSet::UCGAS_AttributeSet()
{
	InitHealth(100.f);
	InitMaxHealth(100.f);
	InitStamina(100.f);
	InitMaxStamina(100.f);
	InitDamage(0.f);
	InitIncomingDamage(0.f);
	InitIncomingHealing(0.f);
}

void UCGAS_AttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);

	if (Attribute == GetMaxHealthAttribute())
	{
		// MaxHealth 下限为 1，禁止为 0 或负数
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 1.0f) : 1.0f;
	}
	else if (Attribute == GetHealthAttribute())
	{
		const float MaxVal = FMath::IsFinite(GetMaxHealth()) ? FMath::Max(GetMaxHealth(), 1.0f) : 1.0f;
		NewValue = FMath::IsFinite(NewValue) ? FMath::Clamp(NewValue, 0.0f, MaxVal) : 0.0f;
	}
	else if (Attribute == GetMaxStaminaAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 0.0f) : 0.0f;
	}
	else if (Attribute == GetStaminaAttribute())
	{
		const float MaxVal = FMath::IsFinite(GetMaxStamina()) ? FMath::Max(GetMaxStamina(), 0.0f) : 0.0f;
		NewValue = FMath::IsFinite(NewValue) ? FMath::Clamp(NewValue, 0.0f, MaxVal) : 0.0f;
	}
}

void UCGAS_AttributeSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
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
	else if (Attribute == GetMaxStaminaAttribute())
	{
		NewValue = FMath::IsFinite(NewValue) ? FMath::Max(NewValue, 0.0f) : 0.0f;
	}
	else if (Attribute == GetStaminaAttribute())
	{
		const float MaxVal = FMath::IsFinite(GetMaxStamina()) ? FMath::Max(GetMaxStamina(), 0.0f) : 0.0f;
		NewValue = FMath::IsFinite(NewValue) ? FMath::Clamp(NewValue, 0.0f, MaxVal) : 0.0f;
	}
}

void UCGAS_AttributeSet::PostAttributeBaseChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) const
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
	else if (Attribute == GetMaxStaminaAttribute())
	{
		AdjustAttributeForMaxChange(Stamina, OldValue, NewValue, GetStaminaAttribute(), StaminaMaxChangePolicy);
	}
}

void UCGAS_AttributeSet::PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue)
{
	Super::PostAttributeChange(Attribute, OldValue, NewValue);

	// [CGAS-P1-13] 生命恢复大于 0 时自动复位 OutOfHealth 标记，与 VitalSet 保持一致
	if (Attribute == GetHealthAttribute() && NewValue > 0.0f)
	{
		bOutOfHealthBroadcasted = false;
	}

	if (Attribute == GetMaxHealthAttribute())
	{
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
	else if (Attribute == GetMaxStaminaAttribute())
	{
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

void UCGAS_AttributeSet::AdjustAttributeForMaxChange(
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

void UCGAS_AttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	UAbilitySystemComponent* TargetASC = GetOwningAbilitySystemComponent();
	// [BUG-10 Fix] 若角色挂载了 VitalSet 或 MetaSet，让位给新架构，清理元属性并避免重复扣血/治疗和广播
	if (TargetASC && (TargetASC->GetSet<UCGAS_VitalSet>() || TargetASC->GetSet<UCGAS_MetaSet>()))
	{
		SetIncomingDamage(0.0f);
		SetIncomingHealing(0.0f);
		SetDamage(0.0f);
		return;
	}

	FGameplayEffectContextHandle Context = Data.EffectSpec.GetContext();
	UAbilitySystemComponent* SourceASC = Context.GetOriginalInstigatorAbilitySystemComponent();
	AActor* SourceActor = Context.GetOriginalInstigator();
	AActor* EffectCauser = Context.GetEffectCauser();
	AActor* TargetActor = TargetASC ? TargetASC->GetAvatarActor() : nullptr;
	const AActor* TargetAuthorityActor = TargetActor ? TargetActor : (TargetASC ? TargetASC->GetOwnerActor() : nullptr);
	const bool bTargetHasAuthority = TargetAuthorityActor && TargetAuthorityActor->HasAuthority();

	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();

	// 1. 伤害结算管线 (IncomingDamage 或旧版 Damage)
	if (Data.EvaluatedData.Attribute == GetIncomingDamageAttribute() || Data.EvaluatedData.Attribute == GetDamageAttribute())
	{
		float LocalDamageDone = 0.0f;
		if (Data.EvaluatedData.Attribute == GetIncomingDamageAttribute())
		{
			LocalDamageDone = GetIncomingDamage();
			SetIncomingDamage(0.0f);
		}
		else
		{
			LocalDamageDone = GetDamage();
			SetDamage(0.0f);
		}
		if (!ActiveConfig.bEnableDamageCalculation) return;

		if (FMath::IsFinite(LocalDamageDone) && LocalDamageDone > 0.0f)
		{
			const float OldHealth = GetHealth();
			const bool bWasAlive = (OldHealth > 0.0f);
			const float NewHealth = FMath::Clamp(OldHealth - LocalDamageDone, 0.0f, GetMaxHealth());
			SetHealth(NewHealth);

			FCGAS_GameplayEffectContext* CGASCtx = FCGAS_GameplayEffectContext::ExtractEffectContext(Context);
			if (CGASCtx)
			{
				CGASCtx->SetOldHealth(OldHealth);
				CGASCtx->SetNewHealth(NewHealth);
				CGASCtx->SetShieldAbsorbed(0.0f);
				CGASCtx->SetMitigatedDamage(LocalDamageDone);
			}

			if (bTargetHasAuthority)
			{
				OnHealthChanged.Broadcast(SourceActor, EffectCauser, &Data.EffectSpec, LocalDamageDone, OldHealth, NewHealth);

				if (TargetASC)
				{
					const FGameplayAbilityTargetDataHandle DamageTargetData = MakeTargetDataFromEffectContext(Context);
					const FGameplayEventData EventData = MakeDamageEventData(
						CGAS_Tags::Event::Damage::Received,
						SourceActor,
						TargetActor,
						LocalDamageDone,
						Context,
						DamageTargetData);
					TargetASC->HandleGameplayEvent(CGAS_Tags::Event::Damage::Received, &EventData);

					// 单次触发濒死/归零广播
					if (bWasAlive && NewHealth <= 0.0f)
					{
						if (!bOutOfHealthBroadcasted)
						{
							bOutOfHealthBroadcasted = true;
							OnOutOfHealth.Broadcast(SourceActor, EffectCauser, &Data.EffectSpec, LocalDamageDone);
						}

						// [CGAS-P0-03] 仅通过单次可复制通道同步 State.Dead，避免前置非复制计数干扰服务端复制差异检测
						if (UCGAS_AbilitySystemComponent* CGAS_ASC = Cast<UCGAS_AbilitySystemComponent>(TargetASC))
						{
							CGAS_ASC->SetReplicatedLooseTagCount(CGAS_Tags::State::Dead, 1);
						}
						else
						{
							TargetASC->SetLooseGameplayTagCount(CGAS_Tags::State::Dead, 1, EGameplayTagReplicationState::TagOnly);
						}

						const FGameplayEventData DeathEvent = MakeDamageEventData(
							CGAS_Tags::Event::Damage::Death,
							SourceActor,
							TargetActor,
							LocalDamageDone,
							Context,
							DamageTargetData);
						TargetASC->HandleGameplayEvent(CGAS_Tags::Event::Damage::Death, &DeathEvent);
					}
				}
			}
		}
	}
	// 2. 治疗结算管线 (IncomingHealing)
	else if (Data.EvaluatedData.Attribute == GetIncomingHealingAttribute())
	{
		const float LocalHealing = GetIncomingHealing();
		SetIncomingHealing(0.0f);
		if (!ActiveConfig.bEnableHealingCalculation) return;

		if (FMath::IsFinite(LocalHealing) && LocalHealing > 0.0f)
		{
			const float OldHealth = GetHealth();
			const float NewHealth = FMath::Clamp(OldHealth + LocalHealing, 0.0f, GetMaxHealth());
			SetHealth(NewHealth);

			if (NewHealth > 0.0f)
			{
				bOutOfHealthBroadcasted = false; // 恢复生命后重置 OutOfHealth 标记
			}

			if (bTargetHasAuthority)
			{
				if (NewHealth > 0.0f && TargetASC)
				{
					if (UCGAS_AbilitySystemComponent* CGAS_ASC = Cast<UCGAS_AbilitySystemComponent>(TargetASC))
					{
						CGAS_ASC->SetReplicatedLooseTagCount(CGAS_Tags::State::Dead, 0);
					}
					else
					{
						TargetASC->SetLooseGameplayTagCount(CGAS_Tags::State::Dead, 0, EGameplayTagReplicationState::TagOnly);
					}
				}
				OnHealthChanged.Broadcast(SourceActor, EffectCauser, &Data.EffectSpec, -LocalHealing, OldHealth, NewHealth);
			}
		}
	}
	else if (Data.EvaluatedData.Attribute == GetHealthAttribute())
	{
		SetHealth(FMath::Clamp(GetHealth(), 0.0f, GetMaxHealth()));
	}
	else if (Data.EvaluatedData.Attribute == GetStaminaAttribute())
	{
		SetStamina(FMath::Clamp(GetStamina(), 0.0f, GetMaxStamina()));
	}
	else if (Data.EvaluatedData.Attribute == GetMaxHealthAttribute())
	{
		SetHealth(FMath::Clamp(GetHealth(), 0.0f, GetMaxHealth()));
	}
	else if (Data.EvaluatedData.Attribute == GetMaxStaminaAttribute())
	{
		SetStamina(FMath::Clamp(GetStamina(), 0.0f, GetMaxStamina()));
	}
}

void UCGAS_AttributeSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_AttributeSet, Health, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_AttributeSet, MaxHealth, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_AttributeSet, Stamina, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_AttributeSet, MaxStamina, COND_None, REPNOTIFY_Always);
}

void UCGAS_AttributeSet::OnRep_Health(const FGameplayAttributeData& OldHealth)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_AttributeSet, Health, OldHealth);
}

void UCGAS_AttributeSet::OnRep_MaxHealth(const FGameplayAttributeData& OldMaxHealth)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_AttributeSet, MaxHealth, OldMaxHealth);
}

void UCGAS_AttributeSet::OnRep_Stamina(const FGameplayAttributeData& OldStamina)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_AttributeSet, Stamina, OldStamina);
}

void UCGAS_AttributeSet::OnRep_MaxStamina(const FGameplayAttributeData& OldMaxStamina)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_AttributeSet, MaxStamina, OldMaxStamina);
}
