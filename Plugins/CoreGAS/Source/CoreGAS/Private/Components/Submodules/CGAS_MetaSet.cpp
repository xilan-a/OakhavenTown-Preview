// Copyright Cooker. All Rights Reserved.

#include "Components/Submodules/CGAS_MetaSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Types/CGAS_GameplayEffectContext.h"
#include "Types/CGAS_Tags.h"
#include "GameplayEffectExtension.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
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

UCGAS_MetaSet::UCGAS_MetaSet()
{
	InitIncomingDamage(0.f);
	InitIncomingHealing(0.f);
}

void UCGAS_MetaSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	FGameplayEffectContextHandle Context = Data.EffectSpec.GetContext();
	AActor* SourceActor = Context.GetOriginalInstigator();
	AActor* EffectCauser = Context.GetEffectCauser();
	UAbilitySystemComponent* TargetASC = GetOwningAbilitySystemComponent();
	AActor* TargetActor = TargetASC ? TargetASC->GetAvatarActor() : nullptr;
	const AActor* TargetAuthorityActor = TargetActor ? TargetActor : (TargetASC ? TargetASC->GetOwnerActor() : nullptr);
	const bool bTargetHasAuthority = TargetAuthorityActor && TargetAuthorityActor->HasAuthority();

	const FCGAS_FeatureConfig& ActiveConfig = UCGAS_DeveloperSettings::GetActiveConfig();

	// 1. 伤害结算管线
	if (Data.EvaluatedData.Attribute == GetIncomingDamageAttribute())
	{
		float LocalDamage = GetIncomingDamage();
		SetIncomingDamage(0.0f);
		if (!ActiveConfig.bEnableDamageCalculation) return;

		if (FMath::IsFinite(LocalDamage) && LocalDamage > 0.0f)
		{
			// 优先结算至 VitalSet
			if (UCGAS_VitalSet* Vital = TargetASC ? const_cast<UCGAS_VitalSet*>(TargetASC->GetSet<UCGAS_VitalSet>()) : nullptr)
			{
				float RemainingDamage = LocalDamage;

				// 护盾先吸收伤害
				const float CurrentShield = Vital->GetShield();
				float ShieldAbsorbed = 0.0f;
				if (ActiveConfig.bEnableShieldAbsorption && CurrentShield > 0.0f)
				{
					const float ShieldDamage = FMath::Min(CurrentShield, RemainingDamage);
					const float NewShield = CurrentShield - ShieldDamage;
					Vital->SetShield(NewShield);
					RemainingDamage -= ShieldDamage;
					ShieldAbsorbed = ShieldDamage;
					if (bTargetHasAuthority)
					{
						Vital->OnShieldChanged.Broadcast(SourceActor, -ShieldDamage, CurrentShield, NewShield);
					}
				}

				const bool bWasAlive = (Vital->GetHealth() > 0.0f);
				const float OldHealth = Vital->GetHealth();
				float NewHealth = OldHealth;

				if (RemainingDamage > 0.0f)
				{
					NewHealth = FMath::Clamp(OldHealth - RemainingDamage, 0.0f, Vital->GetMaxHealth());
					Vital->SetHealth(NewHealth);

					if (bTargetHasAuthority)
					{
						Vital->OnHealthChanged.Broadcast(SourceActor, EffectCauser, &Data.EffectSpec, RemainingDamage, OldHealth, NewHealth);
					}
				}

				FCGAS_GameplayEffectContext* CGASCtx = FCGAS_GameplayEffectContext::ExtractEffectContext(Context);
				if (CGASCtx)
				{
					CGASCtx->SetOldHealth(OldHealth);
					CGASCtx->SetNewHealth(NewHealth);
					CGASCtx->SetShieldAbsorbed(ShieldAbsorbed);
					CGASCtx->SetMitigatedDamage(LocalDamage);
				}

				if (bTargetHasAuthority && TargetASC)
				{
					const FGameplayAbilityTargetDataHandle DamageTargetData = MakeTargetDataFromEffectContext(Context);
					const FGameplayEventData EventData = MakeDamageEventData(
						CGAS_Tags::Event::Damage::Received,
						SourceActor,
						TargetActor,
						LocalDamage,
						Context,
						DamageTargetData);
					TargetASC->HandleGameplayEvent(CGAS_Tags::Event::Damage::Received, &EventData);

					if (RemainingDamage > 0.0f && bWasAlive && NewHealth <= 0.0f)
					{
						if (!Vital->HasBroadcastedOutOfHealth())
						{
							Vital->SetOutOfHealthBroadcasted(true);
							Vital->OnOutOfHealth.Broadcast(SourceActor, EffectCauser, &Data.EffectSpec, RemainingDamage);
						}

						// [CGAS-P0-03] 仅通过单次可复制通道同步 State.Dead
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
							RemainingDamage,
							Context,
							DamageTargetData);
						TargetASC->HandleGameplayEvent(CGAS_Tags::Event::Damage::Death, &DeathEvent);
					}
				}
			}
			// 若存在旧版兼容集合 UCGAS_AttributeSet
			else if (UCGAS_AttributeSet* LegacySet = TargetASC ? const_cast<UCGAS_AttributeSet*>(TargetASC->GetSet<UCGAS_AttributeSet>()) : nullptr)
			{
				const float OldHealth = LegacySet->GetHealth();
				const bool bWasAlive = (OldHealth > 0.0f);
				const float NewHealth = FMath::Clamp(OldHealth - LocalDamage, 0.0f, LegacySet->GetMaxHealth());
				LegacySet->SetHealth(NewHealth);

				FCGAS_GameplayEffectContext* LegacyCGASCtx = FCGAS_GameplayEffectContext::ExtractEffectContext(Context);
				if (LegacyCGASCtx)
				{
					LegacyCGASCtx->SetOldHealth(OldHealth);
					LegacyCGASCtx->SetNewHealth(NewHealth);
					LegacyCGASCtx->SetShieldAbsorbed(0.0f);
					LegacyCGASCtx->SetMitigatedDamage(LocalDamage);
				}

				if (bTargetHasAuthority)
				{
					LegacySet->OnHealthChanged.Broadcast(SourceActor, EffectCauser, &Data.EffectSpec, LocalDamage, OldHealth, NewHealth);

					if (TargetASC)
					{
						const FGameplayAbilityTargetDataHandle DamageTargetData = MakeTargetDataFromEffectContext(Context);
						const FGameplayEventData EventData = MakeDamageEventData(
							CGAS_Tags::Event::Damage::Received,
							SourceActor,
							TargetActor,
							LocalDamage,
							Context,
							DamageTargetData);
						TargetASC->HandleGameplayEvent(CGAS_Tags::Event::Damage::Received, &EventData);

						if (bWasAlive && NewHealth <= 0.0f)
						{
							if (!LegacySet->HasBroadcastedOutOfHealth())
							{
								LegacySet->SetOutOfHealthBroadcasted(true);
								LegacySet->OnOutOfHealth.Broadcast(SourceActor, EffectCauser, &Data.EffectSpec, LocalDamage);
							}

							// [CGAS-P0-03] 仅通过单次可复制通道同步 State.Dead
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
								LocalDamage,
								Context,
								DamageTargetData);
							TargetASC->HandleGameplayEvent(CGAS_Tags::Event::Damage::Death, &DeathEvent);
						}
					}
				}
			}
		}
	}
	// 2. 治疗结算管线
	else if (Data.EvaluatedData.Attribute == GetIncomingHealingAttribute())
	{
		const float LocalHealing = GetIncomingHealing();
		SetIncomingHealing(0.0f);
		if (!ActiveConfig.bEnableHealingCalculation) return;

		if (FMath::IsFinite(LocalHealing) && LocalHealing > 0.0f)
		{
			if (UCGAS_VitalSet* Vital = TargetASC ? const_cast<UCGAS_VitalSet*>(TargetASC->GetSet<UCGAS_VitalSet>()) : nullptr)
			{
				const float OldHealth = Vital->GetHealth();
				const float NewHealth = FMath::Clamp(OldHealth + LocalHealing, 0.0f, Vital->GetMaxHealth());
				Vital->SetHealth(NewHealth);

				if (NewHealth > 0.0f)
				{
					Vital->ResetOutOfHealthState();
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
					Vital->OnHealthChanged.Broadcast(SourceActor, EffectCauser, &Data.EffectSpec, -LocalHealing, OldHealth, NewHealth);
				}
			}
			else if (UCGAS_AttributeSet* LegacySet = TargetASC ? const_cast<UCGAS_AttributeSet*>(TargetASC->GetSet<UCGAS_AttributeSet>()) : nullptr)
			{
				const float OldHealth = LegacySet->GetHealth();
				const float NewHealth = FMath::Clamp(OldHealth + LocalHealing, 0.0f, LegacySet->GetMaxHealth());
				LegacySet->SetHealth(NewHealth);

				if (NewHealth > 0.0f)
				{
					LegacySet->ResetOutOfHealthState();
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
					LegacySet->OnHealthChanged.Broadcast(SourceActor, EffectCauser, &Data.EffectSpec, -LocalHealing, OldHealth, NewHealth);
				}
			}
		}
	}
}
