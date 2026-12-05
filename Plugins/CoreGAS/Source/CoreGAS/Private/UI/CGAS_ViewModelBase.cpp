#include "UI/CGAS_ViewModelBase.h"
#include "Components/CGAS_AbilitySystemComponent.h"
#include "Solvers/CGAS_AttributeLibrary.h"
#include "Ports/CGAS_AttributeSourceInterface.h"
#include "Types/CGAS_Tags.h"
#include "Components/Submodules/CGAS_AttributeSet.h"
#include "Components/Submodules/CGAS_VitalSet.h"
#include "Components/Submodules/CGAS_ResourceSet.h"

UCGAS_ViewModelBase::UCGAS_ViewModelBase()
{
	Health = 0.f;
	MaxHealth = 1.f; // Avoid division by zero
	Stamina = 0.f;
	MaxStamina = 1.f; // Avoid division by zero
	Shield = 0.f;
	MaxShield = 1.f; // Avoid division by zero
}

void UCGAS_ViewModelBase::InitializeViewModel(UCGAS_AbilitySystemComponent* InASC)
{
	if (!InASC) return;

	// Unbind any previous ASC delegates before rebinding.
	DeinitializeViewModel();

	WeakASC = InASC;

	// 优先绑定 Schema V2 的 VitalSet 与 ResourceSet，不存在时回退至旧版 UCGAS_AttributeSet
	if (const UCGAS_VitalSet* VitalSet = InASC->GetSet<UCGAS_VitalSet>())
	{
		BoundHealthAttr = VitalSet->GetHealthAttribute();
		BoundMaxHealthAttr = VitalSet->GetMaxHealthAttribute();
		BoundShieldAttr = VitalSet->GetShieldAttribute();
		BoundMaxShieldAttr = VitalSet->GetMaxShieldAttribute();
		SetHealth(VitalSet->GetHealth());
		SetMaxHealth(VitalSet->GetMaxHealth());
		SetShield(VitalSet->GetShield());
		SetMaxShield(VitalSet->GetMaxShield());
	}
	else if (const UCGAS_AttributeSet* LegacySet = InASC->GetSet<UCGAS_AttributeSet>())
	{
		WeakAttributeSet = LegacySet;
		BoundHealthAttr = LegacySet->GetHealthAttribute();
		BoundMaxHealthAttr = LegacySet->GetMaxHealthAttribute();
		SetHealth(LegacySet->GetHealth());
		SetMaxHealth(LegacySet->GetMaxHealth());
		// [CGAS-P2-02] 切换到无护盾的旧属性集时复位护盾数值，防止残留上一个目标的护盾条
		SetShield(0.f);
		SetMaxShield(0.f);
	}
	else
	{
		SetShield(0.f);
		SetMaxShield(0.f);
	}

	if (BoundHealthAttr.IsValid())
	{
		HealthChangedHandle = InASC->GetGameplayAttributeValueChangeDelegate(BoundHealthAttr).AddUObject(this, &UCGAS_ViewModelBase::OnHealthChanged);
	}
	if (BoundMaxHealthAttr.IsValid())
	{
		MaxHealthChangedHandle = InASC->GetGameplayAttributeValueChangeDelegate(BoundMaxHealthAttr).AddUObject(this, &UCGAS_ViewModelBase::OnMaxHealthChanged);
	}
	if (BoundShieldAttr.IsValid())
	{
		ShieldChangedHandle = InASC->GetGameplayAttributeValueChangeDelegate(BoundShieldAttr).AddUObject(this, &UCGAS_ViewModelBase::OnShieldChanged);
	}
	if (BoundMaxShieldAttr.IsValid())
	{
		MaxShieldChangedHandle = InASC->GetGameplayAttributeValueChangeDelegate(BoundMaxShieldAttr).AddUObject(this, &UCGAS_ViewModelBase::OnMaxShieldChanged);
	}

	if (const UCGAS_ResourceSet* ResourceSet = InASC->GetSet<UCGAS_ResourceSet>())
	{
		BoundStaminaAttr = ResourceSet->GetStaminaAttribute();
		BoundMaxStaminaAttr = ResourceSet->GetMaxStaminaAttribute();
		SetStamina(ResourceSet->GetStamina());
		SetMaxStamina(ResourceSet->GetMaxStamina());
	}
	else if (const UCGAS_AttributeSet* LegacySet = InASC->GetSet<UCGAS_AttributeSet>())
	{
		BoundStaminaAttr = LegacySet->GetStaminaAttribute();
		BoundMaxStaminaAttr = LegacySet->GetMaxStaminaAttribute();
		SetStamina(LegacySet->GetStamina());
		SetMaxStamina(LegacySet->GetMaxStamina());
	}

	if (BoundStaminaAttr.IsValid())
	{
		StaminaChangedHandle = InASC->GetGameplayAttributeValueChangeDelegate(BoundStaminaAttr).AddUObject(this, &UCGAS_ViewModelBase::OnStaminaChanged);
	}
	if (BoundMaxStaminaAttr.IsValid())
	{
		MaxStaminaChangedHandle = InASC->GetGameplayAttributeValueChangeDelegate(BoundMaxStaminaAttr).AddUObject(this, &UCGAS_ViewModelBase::OnMaxStaminaChanged);
	}
}

void UCGAS_ViewModelBase::InitializeFromAttributeSource(TScriptInterface<ICGAS_AttributeSource> InSource)
{
	DeinitializeViewModel();

	UObject* SourceObject = InSource.GetObject();
	if (!IsValid(SourceObject) || !InSource.GetInterface()) return;

	WeakAttributeSource = TWeakInterfacePtr<ICGAS_AttributeSource>(SourceObject);
	ICGAS_AttributeSource* Source = WeakAttributeSource.Get();
	if (!Source) return;

	float Val = 0.0f;
	if (Source->GetAttributeValue(CGAS_Tags::Attribute::Vital::Health, Val)) SetHealth(Val);
	else if (Source->GetAttributeValue(CGAS_Tags::Sim::Stat::Health, Val)) SetHealth(Val);
	if (Source->GetAttributeValue(CGAS_Tags::Attribute::Vital::MaxHealth, Val)) SetMaxHealth(Val);

	// [CGAS-P2-02] 无护盾来源时复位护盾，避免切换绑定残留旧护盾值
	if (Source->GetAttributeValue(CGAS_Tags::Attribute::Vital::Shield, Val)) SetShield(Val);
	else SetShield(0.f);
	if (Source->GetAttributeValue(CGAS_Tags::Attribute::Vital::MaxShield, Val)) SetMaxShield(Val);
	else SetMaxShield(0.f);

	if (Source->GetAttributeValue(CGAS_Tags::Attribute::Resource::Stamina, Val)) SetStamina(Val);
	else if (Source->GetAttributeValue(CGAS_Tags::Sim::Stat::Energy, Val)) SetStamina(Val);
	if (Source->GetAttributeValue(CGAS_Tags::Attribute::Resource::MaxStamina, Val)) SetMaxStamina(Val);

	SourceAttributeChangedHandle = Source->GetOnAttributeChangedNative().AddUObject(this, &UCGAS_ViewModelBase::OnSourceAttributeChanged);
}

void UCGAS_ViewModelBase::InitializeFromActor(AActor* InActor)
{
	if (!InActor) return;
	TScriptInterface<ICGAS_AttributeSource> Source = UCGAS_AttributeLibrary::FindAttributeSource(InActor);
	InitializeFromAttributeSource(Source);
}

void UCGAS_ViewModelBase::DeinitializeViewModel()
{
	// [CGAS-P0-11] 先校验 WeakAttributeSource 存活再解绑，杜绝 GC 悬垂指针 UAF
	if (SourceAttributeChangedHandle.IsValid())
	{
		if (WeakAttributeSource.IsValid())
		{
			WeakAttributeSource->GetOnAttributeChangedNative().Remove(SourceAttributeChangedHandle);
		}
		SourceAttributeChangedHandle.Reset();
	}
	WeakAttributeSource.Reset();

	if (UCGAS_AbilitySystemComponent* InASC = WeakASC.Get())
	{
		if (HealthChangedHandle.IsValid() && BoundHealthAttr.IsValid())
		{
			InASC->GetGameplayAttributeValueChangeDelegate(BoundHealthAttr).Remove(HealthChangedHandle);
			HealthChangedHandle.Reset();
		}
		if (MaxHealthChangedHandle.IsValid() && BoundMaxHealthAttr.IsValid())
		{
			InASC->GetGameplayAttributeValueChangeDelegate(BoundMaxHealthAttr).Remove(MaxHealthChangedHandle);
			MaxHealthChangedHandle.Reset();
		}
		if (StaminaChangedHandle.IsValid() && BoundStaminaAttr.IsValid())
		{
			InASC->GetGameplayAttributeValueChangeDelegate(BoundStaminaAttr).Remove(StaminaChangedHandle);
			StaminaChangedHandle.Reset();
		}
		if (MaxStaminaChangedHandle.IsValid() && BoundMaxStaminaAttr.IsValid())
		{
			InASC->GetGameplayAttributeValueChangeDelegate(BoundMaxStaminaAttr).Remove(MaxStaminaChangedHandle);
			MaxStaminaChangedHandle.Reset();
		}
		if (ShieldChangedHandle.IsValid() && BoundShieldAttr.IsValid())
		{
			InASC->GetGameplayAttributeValueChangeDelegate(BoundShieldAttr).Remove(ShieldChangedHandle);
			ShieldChangedHandle.Reset();
		}
		if (MaxShieldChangedHandle.IsValid() && BoundMaxShieldAttr.IsValid())
		{
			InASC->GetGameplayAttributeValueChangeDelegate(BoundMaxShieldAttr).Remove(MaxShieldChangedHandle);
			MaxShieldChangedHandle.Reset();
		}
	}

	BoundHealthAttr = FGameplayAttribute();
	BoundMaxHealthAttr = FGameplayAttribute();
	BoundStaminaAttr = FGameplayAttribute();
	BoundMaxStaminaAttr = FGameplayAttribute();
	BoundShieldAttr = FGameplayAttribute();
	BoundMaxShieldAttr = FGameplayAttribute();
	WeakASC.Reset();
	WeakAttributeSet.Reset();
}

void UCGAS_ViewModelBase::BeginDestroy()
{
	DeinitializeViewModel();
	Super::BeginDestroy();
}

void UCGAS_ViewModelBase::SetHealth(float InHealth)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(Health, InHealth))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetHealthPercent);
	}
}

void UCGAS_ViewModelBase::SetMaxHealth(float InMaxHealth)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(MaxHealth, InMaxHealth))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetHealthPercent);
	}
}

void UCGAS_ViewModelBase::SetStamina(float InStamina)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(Stamina, InStamina))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetStaminaPercent);
	}
}

void UCGAS_ViewModelBase::SetMaxStamina(float InMaxStamina)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(MaxStamina, InMaxStamina))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetStaminaPercent);
	}
}

void UCGAS_ViewModelBase::SetShield(float InShield)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(Shield, InShield))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetShieldPercent);
	}
}

void UCGAS_ViewModelBase::SetMaxShield(float InMaxShield)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(MaxShield, InMaxShield))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetShieldPercent);
	}
}

void UCGAS_ViewModelBase::OnHealthChanged(const FOnAttributeChangeData& Data)
{
	SetHealth(Data.NewValue);
}

void UCGAS_ViewModelBase::OnMaxHealthChanged(const FOnAttributeChangeData& Data)
{
	SetMaxHealth(Data.NewValue);
}

void UCGAS_ViewModelBase::OnStaminaChanged(const FOnAttributeChangeData& Data)
{
	SetStamina(Data.NewValue);
}

void UCGAS_ViewModelBase::OnMaxStaminaChanged(const FOnAttributeChangeData& Data)
{
	SetMaxStamina(Data.NewValue);
}

void UCGAS_ViewModelBase::OnShieldChanged(const FOnAttributeChangeData& Data)
{
	SetShield(Data.NewValue);
}

void UCGAS_ViewModelBase::OnMaxShieldChanged(const FOnAttributeChangeData& Data)
{
	SetMaxShield(Data.NewValue);
}

void UCGAS_ViewModelBase::OnSourceAttributeChanged(FGameplayTag AttributeTag, float NewValue)
{
	if (AttributeTag == CGAS_Tags::Attribute::Vital::Health || AttributeTag == CGAS_Tags::Sim::Stat::Health) SetHealth(NewValue);
	else if (AttributeTag == CGAS_Tags::Attribute::Vital::MaxHealth) SetMaxHealth(NewValue);
	else if (AttributeTag == CGAS_Tags::Attribute::Vital::Shield) SetShield(NewValue);
	else if (AttributeTag == CGAS_Tags::Attribute::Vital::MaxShield) SetMaxShield(NewValue);
	else if (AttributeTag == CGAS_Tags::Attribute::Resource::Stamina || AttributeTag == CGAS_Tags::Sim::Stat::Energy) SetStamina(NewValue);
	else if (AttributeTag == CGAS_Tags::Attribute::Resource::MaxStamina) SetMaxStamina(NewValue);
}
