// Copyright Cooker. All Rights Reserved.

#include "Components/Submodules/CGAS_DailyEnergyAttributeSet.h"
#include "GameplayEffectExtension.h"
#include "Net/UnrealNetwork.h"
#include "Settings/CGAS_DeveloperSettings.h"

UCGAS_DailyEnergyAttributeSet::UCGAS_DailyEnergyAttributeSet()
{
	// [CGAS-P1-11] 构造期（含 CDO）使用安全常量默认，避免早期初始化读取 DeveloperSettings
	InitMaxDailyEnergy(100.0f);
	InitDailyEnergy(100.0f);
}

void UCGAS_DailyEnergyAttributeSet::PostInitProperties()
{
	Super::PostInitProperties();
	if (HasAnyFlags(RF_ClassDefaultObject)) return;

	const FCGAS_FeatureConfig& Config = UCGAS_DeveloperSettings::GetActiveConfig();
	const float RawDefaultMax = FMath::IsFinite(Config.DefaultMaxDailyEnergy) ? Config.DefaultMaxDailyEnergy : 100.0f;
	const float DefaultMax = FMath::Max(RawDefaultMax, 0.0f);
	InitMaxDailyEnergy(DefaultMax);
	InitDailyEnergy(DefaultMax);
}

void UCGAS_DailyEnergyAttributeSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);
	NewValue = ClampAttributeValue(Attribute, NewValue);
}

void UCGAS_DailyEnergyAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);
	NewValue = ClampAttributeValue(Attribute, NewValue);
}

void UCGAS_DailyEnergyAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	if (Data.EvaluatedData.Attribute == GetDailyEnergyAttribute())
	{
		SetDailyEnergy(ClampAttributeValue(GetDailyEnergyAttribute(), GetDailyEnergy()));
	}
	else if (Data.EvaluatedData.Attribute == GetMaxDailyEnergyAttribute())
	{
		SetMaxDailyEnergy(ClampAttributeValue(GetMaxDailyEnergyAttribute(), GetMaxDailyEnergy()));
		SetDailyEnergy(ClampAttributeValue(GetDailyEnergyAttribute(), GetDailyEnergy()));
	}
}

void UCGAS_DailyEnergyAttributeSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_DailyEnergyAttributeSet, DailyEnergy, COND_OwnerOnly, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_DailyEnergyAttributeSet, MaxDailyEnergy, COND_OwnerOnly, REPNOTIFY_Always);
}

void UCGAS_DailyEnergyAttributeSet::OnRep_DailyEnergy(const FGameplayAttributeData& OldDailyEnergy)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_DailyEnergyAttributeSet, DailyEnergy, OldDailyEnergy);
}

void UCGAS_DailyEnergyAttributeSet::OnRep_MaxDailyEnergy(const FGameplayAttributeData& OldMaxDailyEnergy)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_DailyEnergyAttributeSet, MaxDailyEnergy, OldMaxDailyEnergy);
}

float UCGAS_DailyEnergyAttributeSet::ClampAttributeValue(const FGameplayAttribute& Attribute, float NewValue) const
{
	if (Attribute == GetDailyEnergyAttribute())
	{
		if (!FMath::IsFinite(NewValue)) return 0.0f;
		const float MaxVal = FMath::IsFinite(GetMaxDailyEnergy()) ? FMath::Max(GetMaxDailyEnergy(), 0.0f) : 0.0f;
		return FMath::Clamp(NewValue, 0.0f, MaxVal);
	}

	if (Attribute == GetMaxDailyEnergyAttribute())
	{
		if (!FMath::IsFinite(NewValue)) return 0.0f;
		return FMath::Max(NewValue, 0.0f);
	}

	return FMath::IsFinite(NewValue) ? NewValue : 0.0f;
}
