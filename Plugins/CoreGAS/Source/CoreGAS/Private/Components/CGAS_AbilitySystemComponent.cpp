// Copyright Cooker. All Rights Reserved.

#include "Components/CGAS_AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Modules/CGAS_BackendProfile.h"
#include "Modules/CGAS_GameplayAbility.h"
#include "Settings/CGAS_DeveloperSettings.h"
#include "Types/CGAS_Tags.h"
#include "Components/SGAS_NPCComponent.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"
#include "Components/Submodules/CGAS_CombatSet.h"
#include "Components/Submodules/CGAS_MovementSet.h"
#include "Components/Submodules/CGAS_DailyEnergyAttributeSet.h"
#include "Components/Submodules/CGAS_SurvivalAttributeSet.h"
#include "Types/CGAS_GameplayEffectContext.h"
#include "Engine/World.h"

UCGAS_AbilitySystemComponent::UCGAS_AbilitySystemComponent()
{
	// ASC does not rely on Tick for its update loop; avoid the per-frame cost.
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UCGAS_AbilitySystemComponent::BeginPlay()
{
	Super::BeginPlay();

	// Dynamic Sim->Full promotion compensation on non-authority clients (CGAS-P0-06):
	// dynamically replicated ASCs created during PromoteSimToFull never run server InitAbilityActorInfo on clients.
	AActor* Owner = GetOwner();
	if (!Owner || Owner->HasAuthority()) return;

	if (USGAS_NPCComponent* NPCComp = Owner->FindComponentByClass<USGAS_NPCComponent>())
	{
		const bool bNeedsActorInfoInit = !AbilityActorInfo.IsValid()
			|| !AbilityActorInfo->OwnerActor.IsValid()
			|| !AbilityActorInfo->AvatarActor.IsValid();
		if (bNeedsActorInfoInit)
		{
			InitAbilityActorInfo(Owner, Owner);
		}
		else
		{
			BindAttributeSourceDelegates();
		}
		NPCComp->NotifyPromotedASCReady(this);
	}
}

void UCGAS_AbilitySystemComponent::PostNetReceive()
{
	Super::PostNetReceive();
	RefreshAttributeSourceDelegatesIfNeeded();
}

void UCGAS_AbilitySystemComponent::InitAbilityActorInfo(AActor* InOwnerActor, AActor* InAvatarActor)
{
	Super::InitAbilityActorInfo(InOwnerActor, InAvatarActor);

	if (!bDamageEventBound)
	{
		GenericGameplayEventCallbacks.FindOrAdd(CGAS_Tags::Event::Damage::Received).AddUObject(this, &UCGAS_AbilitySystemComponent::HandleDamageGameplayEvent);
		bDamageEventBound = true;
	}
	BindAttributeSourceDelegates();

	// [CGAS-P2-10] Compensate for any attribute OnReps that arrived on the client before ASC actor info was ready.
	if (!IsOwnerActorAuthoritative())
	{
		for (const UAttributeSet* Set : GetSpawnedAttributes())
		{
			if (!Set) continue;
			TArray<FGameplayAttribute> Attributes;
			UAttributeSet::GetAttributesFromSetClass(Set->GetClass(), Attributes);
			for (const FGameplayAttribute& Attr : Attributes)
			{
				if (const FGameplayAttributeData* DataPtr = Attr.GetGameplayAttributeData(Set))
				{
					SetBaseAttributeValueFromReplication(Attr, *DataPtr, *DataPtr);
				}
			}
		}
	}

	// [P0-6 Fix] 玩家重生/换绑 AvatarActor 时主动补偿移速同步
	if (InAvatarActor)
	{
		if (UCGAS_MovementSet* MovementSet = const_cast<UCGAS_MovementSet*>(GetSet<UCGAS_MovementSet>()))
		{
			MovementSet->SyncMovementSpeedToAvatar();
		}
	}
}

void UCGAS_AbilitySystemComponent::NotifyAbilityFailed(const FGameplayAbilitySpecHandle Handle, UGameplayAbility* Ability, const FGameplayTagContainer& FailureReason)
{
	Super::NotifyAbilityFailed(Handle, Ability, FailureReason);

	// [CGAS-P1-08] Route cost/cooldown failure UI notifications only on explicit local-player activation failure.
	if (!Ability || !AbilityActorInfo.IsValid() || !AbilityActorInfo->IsLocallyControlledPlayer()) return;

	if (const UCGAS_GameplayAbility* CGASAbility = Cast<UCGAS_GameplayAbility>(Ability))
	{
		if (!CGASAbility->CheckCooldown(Handle, AbilityActorInfo.Get()))
		{
			CGASAbility->NotifyCooldownCheckFailed();
		}
		else if (!CGASAbility->CheckCost(Handle, AbilityActorInfo.Get()))
		{
			CGASAbility->NotifyCostCheckFailed();
		}
	}
}

FCGAS_OnAttributeChangedNative& UCGAS_AbilitySystemComponent::GetOnAttributeChangedNative()
{
	RefreshAttributeSourceDelegatesIfNeeded();
	return AttributeChangedNative;
}

FGameplayEffectContextHandle UCGAS_AbilitySystemComponent::MakeEffectContext() const
{
	FGameplayEffectContextHandle Context = FGameplayEffectContextHandle(new FCGAS_GameplayEffectContext());
	const FGameplayAbilityActorInfo* ActorInfo = AbilityActorInfo.Get();
	Context.AddInstigator(ActorInfo ? ActorInfo->OwnerActor.Get() : GetOwnerActor(), ActorInfo ? ActorInfo->AvatarActor.Get() : GetAvatarActor());
	return Context;
}

void UCGAS_AbilitySystemComponent::HandleDamageGameplayEvent(const FGameplayEventData* Payload)
{
	if (!Payload) return;

	FCGAS_DamageResolvedData ResolvedData;
	ResolvedData.TargetASC = this;
	ResolvedData.SourceASC = Cast<UCGAS_AbilitySystemComponent>(Payload->ContextHandle.GetOriginalInstigatorAbilitySystemComponent());
	ResolvedData.EffectContext = Payload->ContextHandle;
	ResolvedData.TargetData = Payload->TargetData;
	if (const FHitResult* Hit = Payload->ContextHandle.GetHitResult())
	{
		ResolvedData.bHasHitResult = true;
		ResolvedData.HitResult = *Hit;
	}

	if (const FCGAS_GameplayEffectContext* CGASCtx = FCGAS_GameplayEffectContext::ExtractEffectContext(Payload->ContextHandle))
	{
		ResolvedData.UnmitigatedDamage = CGASCtx->GetUnmitigatedDamage() > 0.0f ? CGASCtx->GetUnmitigatedDamage() : Payload->EventMagnitude;
		ResolvedData.MitigatedDamage = CGASCtx->GetMitigatedDamage() > 0.0f ? CGASCtx->GetMitigatedDamage() : Payload->EventMagnitude;
		ResolvedData.ShieldAbsorbed = CGASCtx->GetShieldAbsorbed();
		ResolvedData.bIsCriticalHit = CGASCtx->IsCriticalHit();
		if (CGASCtx->GetOldHealth() > 0.0f || CGASCtx->GetNewHealth() > 0.0f)
		{
			ResolvedData.OldHealth = CGASCtx->GetOldHealth();
			ResolvedData.NewHealth = CGASCtx->GetNewHealth();
		}
		else
		{
			float CurrentHealth = 0.0f;
			float MaxHealth = 100.0f;
			if (const UCGAS_VitalSet* VitalSet = GetSet<UCGAS_VitalSet>())
			{
				CurrentHealth = VitalSet->GetHealth();
				MaxHealth = VitalSet->GetMaxHealth();
			}
			else if (const UCGAS_AttributeSet* LegacySet = GetSet<UCGAS_AttributeSet>())
			{
				CurrentHealth = LegacySet->GetHealth();
				MaxHealth = LegacySet->GetMaxHealth();
			}

			ResolvedData.NewHealth = CurrentHealth;
			ResolvedData.OldHealth = FMath::Clamp(CurrentHealth + Payload->EventMagnitude, 0.0f, MaxHealth);
		}
	}
	else
	{
		ResolvedData.UnmitigatedDamage = Payload->EventMagnitude;
		ResolvedData.MitigatedDamage = Payload->EventMagnitude;

		float CurrentHealth = 0.0f;
		float MaxHealth = 100.0f;
		if (const UCGAS_VitalSet* VitalSet = GetSet<UCGAS_VitalSet>())
		{
			CurrentHealth = VitalSet->GetHealth();
			MaxHealth = VitalSet->GetMaxHealth();
		}
		else if (const UCGAS_AttributeSet* LegacySet = GetSet<UCGAS_AttributeSet>())
		{
			CurrentHealth = LegacySet->GetHealth();
			MaxHealth = LegacySet->GetMaxHealth();
		}

		ResolvedData.NewHealth = CurrentHealth;
		ResolvedData.OldHealth = FMath::Clamp(CurrentHealth + Payload->EventMagnitude, 0.0f, MaxHealth);
	}

	ReceiveDamage(ResolvedData);
}

void UCGAS_AbilitySystemComponent::AbilityInputTagPressed(const FGameplayTag& InputTag)
{
	if (!InputTag.IsValid()) return;

	TArray<FGameplayAbilitySpecHandle> AbilitiesToActivate;

	{
		ABILITYLIST_SCOPE_LOCK();
		for (FGameplayAbilitySpec& AbilitySpec : ActivatableAbilities.Items)
		{
			if (AbilitySpec.Ability && AbilitySpec.GetDynamicSpecSourceTags().HasTagExact(InputTag))
			{
				AbilitySpec.InputPressed = true;
				if (AbilitySpec.IsActive())
				{
					AbilitySpecInputPressed(AbilitySpec);
				}
				else
				{
					AbilitiesToActivate.Add(AbilitySpec.Handle);
				}
			}
		}
	}

	for (const FGameplayAbilitySpecHandle& AbilityHandle : AbilitiesToActivate)
	{
		TryActivateAbility(AbilityHandle);
	}
}

void UCGAS_AbilitySystemComponent::AbilityInputTagHeld(const FGameplayTag& InputTag)
{
	if (!InputTag.IsValid()) return;

	TArray<FGameplayAbilitySpecHandle> AbilitiesToActivate;

	{
		ABILITYLIST_SCOPE_LOCK();
		for (FGameplayAbilitySpec& AbilitySpec : ActivatableAbilities.Items)
		{
			if (AbilitySpec.Ability && AbilitySpec.GetDynamicSpecSourceTags().HasTagExact(InputTag))
			{
				AbilitySpec.InputPressed = true;
				if (!AbilitySpec.IsActive())
				{
					AbilitiesToActivate.Add(AbilitySpec.Handle);
				}
			}
		}
	}

	for (const FGameplayAbilitySpecHandle& AbilityHandle : AbilitiesToActivate)
	{
		TryActivateAbility(AbilityHandle);
	}
}

void UCGAS_AbilitySystemComponent::AbilityInputTagReleased(const FGameplayTag& InputTag)
{
	if (!InputTag.IsValid()) return;

	ABILITYLIST_SCOPE_LOCK();
	for (FGameplayAbilitySpec& AbilitySpec : ActivatableAbilities.Items)
	{
		if (AbilitySpec.Ability && AbilitySpec.GetDynamicSpecSourceTags().HasTagExact(InputTag))
		{
			AbilitySpec.InputPressed = false;
			if (AbilitySpec.IsActive())
			{
				AbilitySpecInputReleased(AbilitySpec);
			}
		}
	}
}

void UCGAS_AbilitySystemComponent::ApplyProfileReplicationMode(const UCGAS_FullProfile* FullProfile)
{
	if (!FullProfile) return;
	SetReplicationMode(FullProfile->ReplicationMode);
}

void UCGAS_AbilitySystemComponent::AbilitySpecInputPressed(FGameplayAbilitySpec& Spec)
{
	Super::AbilitySpecInputPressed(Spec);

	if (!Spec.IsActive()) return;

	const TArray<UGameplayAbility*> Instances = Spec.GetAbilityInstances();
	if (!Instances.IsEmpty())
	{
		for (UGameplayAbility* Instance : Instances)
		{
			if (!Instance) continue;
			const FGameplayAbilityActivationInfo& ActivationInfo = Instance->GetCurrentActivationInfoRef();
			InvokeReplicatedEvent(EAbilityGenericReplicatedEvent::InputPressed, Spec.Handle, ActivationInfo.GetActivationPredictionKey());
		}
	}
	else
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		const FGameplayAbilityActivationInfo& ActivationInfo = Spec.ActivationInfo;
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
		InvokeReplicatedEvent(EAbilityGenericReplicatedEvent::InputPressed, Spec.Handle, ActivationInfo.GetActivationPredictionKey());
	}
}

void UCGAS_AbilitySystemComponent::AbilitySpecInputReleased(FGameplayAbilitySpec& Spec)
{
	Super::AbilitySpecInputReleased(Spec);

	if (!Spec.IsActive()) return;

	const TArray<UGameplayAbility*> Instances = Spec.GetAbilityInstances();
	if (!Instances.IsEmpty())
	{
		for (UGameplayAbility* Instance : Instances)
		{
			if (!Instance) continue;
			const FGameplayAbilityActivationInfo& ActivationInfo = Instance->GetCurrentActivationInfoRef();
			InvokeReplicatedEvent(EAbilityGenericReplicatedEvent::InputReleased, Spec.Handle, ActivationInfo.GetActivationPredictionKey());
		}
	}
	else
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		const FGameplayAbilityActivationInfo& ActivationInfo = Spec.ActivationInfo;
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
		InvokeReplicatedEvent(EAbilityGenericReplicatedEvent::InputReleased, Spec.Handle, ActivationInfo.GetActivationPredictionKey());
	}
}

void UCGAS_AbilitySystemComponent::ReceiveDamage(UCGAS_AbilitySystemComponent* SourceASC, float UnmitigatedDamage, float MitigatedDamage)
{
	FCGAS_DamageResolvedData DamageData;
	DamageData.SourceASC = SourceASC;
	DamageData.TargetASC = this;
	DamageData.UnmitigatedDamage = UnmitigatedDamage;
	DamageData.MitigatedDamage = MitigatedDamage;
	ReceiveDamage(DamageData);
}

void UCGAS_AbilitySystemComponent::ReceiveDamage(const FCGAS_DamageResolvedData& DamageData)
{
	const AActor* AbilityOwnerActor = GetOwnerActor();
	if (!AbilityOwnerActor || !AbilityOwnerActor->HasAuthority()) return;

	FCGAS_DamageResolvedData ResolvedData = DamageData;
	if (!ResolvedData.TargetASC)
	{
		ResolvedData.TargetASC = this;
	}

	OnDamageResolvedNative.Broadcast(ResolvedData);

	// Called from the server-authoritative PostGameplayEffectExecute path. Forward the payload
	// through a NetMulticast RPC when enabled; when disabled, still broadcast locally on standalone/listen server (CGAS-P1-09).
	if (ResolvedData.UnmitigatedDamage > 0.0f || ResolvedData.MitigatedDamage > 0.0f || ResolvedData.ShieldAbsorbed > 0.0f)
	{
		if (UCGAS_DeveloperSettings::GetActiveConfig().bEnableDamageMulticastRPC)
		{
			Multicast_OnDamageReceived(ResolvedData.SourceASC, ResolvedData.UnmitigatedDamage, ResolvedData.MitigatedDamage, ResolvedData.ShieldAbsorbed, ResolvedData.bIsCriticalHit);
		}
		else
		{
			const UWorld* World = GetWorld();
			const bool bIsDedicatedServer = IsRunningDedicatedServer() || (World && World->GetNetMode() == NM_DedicatedServer);
			if (!bIsDedicatedServer)
			{
				OnDamageReceived.Broadcast(ResolvedData.SourceASC, ResolvedData.UnmitigatedDamage, ResolvedData.MitigatedDamage);
				OnDamageReceivedExtended.Broadcast(ResolvedData.SourceASC, ResolvedData.UnmitigatedDamage, ResolvedData.MitigatedDamage, ResolvedData.ShieldAbsorbed, ResolvedData.bIsCriticalHit);
			}
		}
	}
}

void UCGAS_AbilitySystemComponent::Multicast_OnDamageReceived_Implementation(UCGAS_AbilitySystemComponent* SourceASC, float UnmitigatedDamage, float MitigatedDamage, float ShieldAbsorbed, bool bIsCriticalHit)
{
	OnDamageReceived.Broadcast(SourceASC, UnmitigatedDamage, MitigatedDamage);
	OnDamageReceivedExtended.Broadcast(SourceASC, UnmitigatedDamage, MitigatedDamage, ShieldAbsorbed, bIsCriticalHit);
}

void UCGAS_AbilitySystemComponent::OnTagUpdated(const FGameplayTag& Tag, bool bTagExists)
{
	Super::OnTagUpdated(Tag, bTagExists);

	int32 TagCount = GetTagCount(Tag);
	OnGameplayTagEvent.Broadcast(Tag, TagCount);
	StateTagChangedNative.Broadcast(Tag, bTagExists);
}

void UCGAS_AbilitySystemComponent::SetReplicatedLooseTagCount(const FGameplayTag& Tag, int32 Count)
{
	const AActor* AbilityOwnerActor = GetOwnerActor();
	if (!Tag.IsValid() || !AbilityOwnerActor || !AbilityOwnerActor->HasAuthority()) return;

	SetLooseGameplayTagCount(Tag, Count, EGameplayTagReplicationState::TagOnly);
}

void UCGAS_AbilitySystemComponent::RefreshAttributeSourceDelegatesIfNeeded()
{
	const TArray<UAttributeSet*>& CurrentSets = GetSpawnedAttributes();
	bool bMatches = (CurrentSets.Num() == LastBoundAttributeSets.Num());
	if (bMatches)
	{
		for (int32 i = 0; i < CurrentSets.Num(); ++i)
		{
			if (LastBoundAttributeSets[i].Get() != CurrentSets[i])
			{
				bMatches = false;
				break;
			}
		}
	}
	if (!bMatches)
	{
		BindAttributeSourceDelegates();
	}
}

void UCGAS_AbilitySystemComponent::BindAttributeSourceDelegates()
{
	for (const TPair<FGameplayAttribute, FDelegateHandle>& Pair : AttributeSourceDelegateHandles)
	{
		GetGameplayAttributeValueChangeDelegate(Pair.Key).Remove(Pair.Value);
	}
	AttributeSourceDelegateHandles.Reset();

	LastBoundAttributeSets.Reset();
	for (const UAttributeSet* Set : GetSpawnedAttributes())
	{
		LastBoundAttributeSets.Add(Set);
	}

	auto BindAttr = [this](const FGameplayAttribute& Attr, const FGameplayTag& Tag, const FGameplayTag& SecondaryTag = FGameplayTag())
	{
		if (!Attr.IsValid()) return;
		FDelegateHandle Handle = GetGameplayAttributeValueChangeDelegate(Attr).AddWeakLambda(this, [this, Tag, SecondaryTag](const FOnAttributeChangeData& Data)
		{
			if (Tag.IsValid()) AttributeChangedNative.Broadcast(Tag, Data.NewValue);
			if (SecondaryTag.IsValid()) AttributeChangedNative.Broadcast(SecondaryTag, Data.NewValue);
		});
		AttributeSourceDelegateHandles.Emplace(Attr, Handle);
	};

	if (const UCGAS_VitalSet* VitalSet = GetSet<UCGAS_VitalSet>())
	{
		BindAttr(VitalSet->GetHealthAttribute(), CGAS_Tags::Attribute::Vital::Health, CGAS_Tags::Sim::Stat::Health);
		BindAttr(VitalSet->GetMaxHealthAttribute(), CGAS_Tags::Attribute::Vital::MaxHealth);
		BindAttr(VitalSet->GetShieldAttribute(), CGAS_Tags::Attribute::Vital::Shield);
		BindAttr(VitalSet->GetMaxShieldAttribute(), CGAS_Tags::Attribute::Vital::MaxShield);
	}
	else if (const UCGAS_AttributeSet* LegacySet = GetSet<UCGAS_AttributeSet>())
	{
		BindAttr(LegacySet->GetHealthAttribute(), CGAS_Tags::Attribute::Vital::Health, CGAS_Tags::Sim::Stat::Health);
		BindAttr(LegacySet->GetMaxHealthAttribute(), CGAS_Tags::Attribute::Vital::MaxHealth);
	}

	if (const UCGAS_ResourceSet* ResourceSet = GetSet<UCGAS_ResourceSet>())
	{
		BindAttr(ResourceSet->GetStaminaAttribute(), CGAS_Tags::Attribute::Resource::Stamina);
		BindAttr(ResourceSet->GetMaxStaminaAttribute(), CGAS_Tags::Attribute::Resource::MaxStamina);
		BindAttr(ResourceSet->GetStaminaRegenRateAttribute(), CGAS_Tags::Attribute::Resource::StaminaRegenRate);
	}
	else if (const UCGAS_AttributeSet* LegacySet = GetSet<UCGAS_AttributeSet>())
	{
		BindAttr(LegacySet->GetStaminaAttribute(), CGAS_Tags::Attribute::Resource::Stamina);
		BindAttr(LegacySet->GetMaxStaminaAttribute(), CGAS_Tags::Attribute::Resource::MaxStamina);
	}

	if (const UCGAS_MovementSet* MovementSet = GetSet<UCGAS_MovementSet>())
	{
		BindAttr(MovementSet->GetMoveSpeedAttribute(), CGAS_Tags::Attribute::Movement::MoveSpeed);
	}

	if (const UCGAS_CombatSet* CombatSet = GetSet<UCGAS_CombatSet>())
	{
		BindAttr(CombatSet->GetArmorAttribute(), CGAS_Tags::Attribute::Combat::Armor);
		BindAttr(CombatSet->GetAttackPowerAttribute(), CGAS_Tags::Attribute::Combat::AttackPower);
		BindAttr(CombatSet->GetCriticalRateAttribute(), CGAS_Tags::Attribute::Combat::CriticalRate);
		BindAttr(CombatSet->GetCriticalDamageMultiplierAttribute(), CGAS_Tags::Attribute::Combat::CriticalDamageMultiplier);
	}

	if (const UCGAS_DailyEnergyAttributeSet* DailyEnergySet = GetSet<UCGAS_DailyEnergyAttributeSet>())
	{
		BindAttr(DailyEnergySet->GetDailyEnergyAttribute(), CGAS_Tags::Attribute::DailyEnergy::DailyEnergy);
		BindAttr(DailyEnergySet->GetMaxDailyEnergyAttribute(), CGAS_Tags::Attribute::DailyEnergy::MaxDailyEnergy);
	}

	if (const UCGAS_SurvivalAttributeSet* SurvivalSet = GetSet<UCGAS_SurvivalAttributeSet>())
	{
		BindAttr(SurvivalSet->GetTemperatureAttribute(), CGAS_Tags::Attribute::Survival::Temperature);
		BindAttr(SurvivalSet->GetHumidityAttribute(), CGAS_Tags::Attribute::Survival::Humidity);
		BindAttr(SurvivalSet->GetHungerAttribute(), CGAS_Tags::Attribute::Survival::Hunger);
		BindAttr(SurvivalSet->GetEffectiveMaxStaminaAttribute(), CGAS_Tags::Attribute::Survival::EffectiveMaxStamina);
	}
}

bool UCGAS_AbilitySystemComponent::ResolveAttributeByTag(FGameplayTag AttrId, FGameplayAttribute& OutAttribute, FGameplayAttribute& OutMaxAttribute) const
{
	if (!AttrId.IsValid()) return false;

	// [BUG-07 / 性能优化] 使用 O(1) GameplayTag 直接比对替代堆内存 FString 分配与 EndsWith 子串查找
	const bool bHasVital = (GetSet<UCGAS_VitalSet>() != nullptr);
	const bool bHasResource = (GetSet<UCGAS_ResourceSet>() != nullptr);

	if (AttrId == CGAS_Tags::Attribute::Vital::Health || AttrId == CGAS_Tags::Sim::Stat::Health)
	{
		OutAttribute = bHasVital ? UCGAS_VitalSet::GetHealthAttribute() : UCGAS_AttributeSet::GetHealthAttribute();
		OutMaxAttribute = bHasVital ? UCGAS_VitalSet::GetMaxHealthAttribute() : UCGAS_AttributeSet::GetMaxHealthAttribute();
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Vital::MaxHealth)
	{
		OutAttribute = bHasVital ? UCGAS_VitalSet::GetMaxHealthAttribute() : UCGAS_AttributeSet::GetMaxHealthAttribute();
		OutMaxAttribute = OutAttribute;
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Vital::Shield)
	{
		OutAttribute = UCGAS_VitalSet::GetShieldAttribute();
		OutMaxAttribute = UCGAS_VitalSet::GetMaxShieldAttribute();
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Vital::MaxShield)
	{
		OutAttribute = UCGAS_VitalSet::GetMaxShieldAttribute();
		OutMaxAttribute = OutAttribute;
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Resource::Stamina)
	{
		OutAttribute = bHasResource ? UCGAS_ResourceSet::GetStaminaAttribute() : UCGAS_AttributeSet::GetStaminaAttribute();
		OutMaxAttribute = bHasResource ? UCGAS_ResourceSet::GetMaxStaminaAttribute() : UCGAS_AttributeSet::GetMaxStaminaAttribute();
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Resource::MaxStamina)
	{
		OutAttribute = bHasResource ? UCGAS_ResourceSet::GetMaxStaminaAttribute() : UCGAS_AttributeSet::GetMaxStaminaAttribute();
		OutMaxAttribute = OutAttribute;
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Resource::StaminaRegenRate)
	{
		OutAttribute = UCGAS_ResourceSet::GetStaminaRegenRateAttribute();
		OutMaxAttribute = FGameplayAttribute();
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Movement::MoveSpeed)
	{
		OutAttribute = UCGAS_MovementSet::GetMoveSpeedAttribute();
		OutMaxAttribute = OutAttribute;
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Combat::Armor)
	{
		OutAttribute = UCGAS_CombatSet::GetArmorAttribute();
		OutMaxAttribute = FGameplayAttribute();
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Combat::AttackPower)
	{
		OutAttribute = UCGAS_CombatSet::GetAttackPowerAttribute();
		OutMaxAttribute = FGameplayAttribute();
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Combat::CriticalRate)
	{
		OutAttribute = UCGAS_CombatSet::GetCriticalRateAttribute();
		OutMaxAttribute = FGameplayAttribute();
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Combat::CriticalDamageMultiplier)
	{
		OutAttribute = UCGAS_CombatSet::GetCriticalDamageMultiplierAttribute();
		OutMaxAttribute = FGameplayAttribute();
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::DailyEnergy::DailyEnergy)
	{
		OutAttribute = UCGAS_DailyEnergyAttributeSet::GetDailyEnergyAttribute();
		OutMaxAttribute = UCGAS_DailyEnergyAttributeSet::GetMaxDailyEnergyAttribute();
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::DailyEnergy::MaxDailyEnergy)
	{
		OutAttribute = UCGAS_DailyEnergyAttributeSet::GetMaxDailyEnergyAttribute();
		OutMaxAttribute = OutAttribute;
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Survival::Temperature)
	{
		OutAttribute = UCGAS_SurvivalAttributeSet::GetTemperatureAttribute();
		OutMaxAttribute = FGameplayAttribute();
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Survival::Humidity)
	{
		OutAttribute = UCGAS_SurvivalAttributeSet::GetHumidityAttribute();
		OutMaxAttribute = FGameplayAttribute();
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Survival::Hunger)
	{
		OutAttribute = UCGAS_SurvivalAttributeSet::GetHungerAttribute();
		OutMaxAttribute = FGameplayAttribute();
		return true;
	}
	if (AttrId == CGAS_Tags::Attribute::Survival::EffectiveMaxStamina)
	{
		OutAttribute = UCGAS_SurvivalAttributeSet::GetEffectiveMaxStaminaAttribute();
		OutMaxAttribute = bHasResource ? UCGAS_ResourceSet::GetMaxStaminaAttribute() : OutAttribute;
		return true;
	}

	// 动态反射兜底：根据 Tag 末端字段名查找属性，必须校验 IsSupportedProperty 防止非属性 UPROPERTY 触发引擎 ensureMsgf (CGAS-P1-12)
	const FString TagNameStr = AttrId.GetTagName().ToString();
	int32 LastDot = INDEX_NONE;
	TagNameStr.FindLastChar(TEXT('.'), LastDot);
	const FName FieldName = (LastDot != INDEX_NONE) ? FName(*TagNameStr.RightChop(LastDot + 1)) : AttrId.GetTagName();

	for (const UAttributeSet* Set : GetSpawnedAttributes())
	{
		if (!Set) continue;
		if (FProperty* Prop = Set->GetClass()->FindPropertyByName(FieldName))
		{
			if (!FGameplayAttribute::IsSupportedProperty(Prop)) continue;

			OutAttribute = FGameplayAttribute(Prop);
			const FName MaxFieldName(*FString::Printf(TEXT("Max%s"), *FieldName.ToString()));
			FProperty* MaxProp = Set->GetClass()->FindPropertyByName(MaxFieldName);
			OutMaxAttribute = (MaxProp && FGameplayAttribute::IsSupportedProperty(MaxProp))
				? FGameplayAttribute(MaxProp)
				: FGameplayAttribute();
			return true;
		}
	}

	return false;
}

bool UCGAS_AbilitySystemComponent::GetAttributeValue(FGameplayTag AttrId, float& OutValue) const
{
	FGameplayAttribute Attr, MaxAttr;
	if (!ResolveAttributeByTag(AttrId, Attr, MaxAttr) || !HasAttributeSetForAttribute(Attr)) return false;

	OutValue = GetNumericAttribute(Attr);
	return true;
}

bool UCGAS_AbilitySystemComponent::GetAttributeNormalized(FGameplayTag AttrId, float& OutNormalized) const
{
	FGameplayAttribute Attr, MaxAttr;
	if (!ResolveAttributeByTag(AttrId, Attr, MaxAttr) || !HasAttributeSetForAttribute(Attr)) return false;

	const float Current = GetNumericAttribute(Attr);
	if (MaxAttr.IsValid() && HasAttributeSetForAttribute(MaxAttr))
	{
		const float Max = GetNumericAttribute(MaxAttr);
		OutNormalized = Max > 0.0f ? FMath::Clamp(Current / Max, 0.0f, 1.0f) : 0.0f;
		return true;
	}

	if (AttrId == CGAS_Tags::Attribute::Survival::Humidity || AttrId == CGAS_Tags::Attribute::Survival::Hunger)
	{
		OutNormalized = FMath::Clamp(Current / 100.0f, 0.0f, 1.0f);
		return true;
	}

	if (AttrId == CGAS_Tags::Attribute::Survival::Temperature)
	{
		const FCGAS_FeatureConfig& Config = UCGAS_DeveloperSettings::GetActiveConfig();
		const float MinTemp = Config.MinPlayerTemperatureCelsius;
		const float MaxTemp = FMath::Max(Config.MaxPlayerTemperatureCelsius, MinTemp);
		const float Span = MaxTemp - MinTemp;
		OutNormalized = Span > 0.0f ? FMath::Clamp((Current - MinTemp) / Span, 0.0f, 1.0f) : 0.0f;
		return true;
	}

	OutNormalized = FMath::Clamp(Current, 0.0f, 1.0f);
	return true;
}

bool UCGAS_AbilitySystemComponent::HasStateTag(FGameplayTag Tag) const
{
	return HasMatchingGameplayTag(Tag);
}
