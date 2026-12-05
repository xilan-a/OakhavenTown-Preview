// Copyright Cooker. All Rights Reserved.

#include "Components/Submodules/CGAS_SurvivalAttributeSet.h"
#include "GameplayEffectExtension.h"
#include "Net/UnrealNetwork.h"
#include "Settings/CGAS_DeveloperSettings.h"

UCGAS_SurvivalAttributeSet::UCGAS_SurvivalAttributeSet()
{
	// [CGAS-P1-11] 构造期（含 CDO）使用安全常量默认，避免早期初始化读取 DeveloperSettings
	InitTemperature(20.0f);
	InitHumidity(0.0f);
	InitHunger(0.0f);
	InitEffectiveMaxStamina(100.0f);
}

void UCGAS_SurvivalAttributeSet::PostInitProperties()
{
	Super::PostInitProperties();
	if (HasAnyFlags(RF_ClassDefaultObject)) return;

	const FCGAS_FeatureConfig& Config = UCGAS_DeveloperSettings::GetActiveConfig();
	const float MinTemperature = FMath::IsFinite(Config.MinPlayerTemperatureCelsius) ? Config.MinPlayerTemperatureCelsius : -40.0f;
	const float RawMaxTemp = FMath::IsFinite(Config.MaxPlayerTemperatureCelsius) ? Config.MaxPlayerTemperatureCelsius : 60.0f;
	const float MaxTemperature = FMath::Max(RawMaxTemp, MinTemperature);
	const float RawInitTemp = FMath::IsFinite(Config.InitialPlayerTemperatureCelsius) ? Config.InitialPlayerTemperatureCelsius : 20.0f;
	const float RawInitHumidity = FMath::IsFinite(Config.InitialPlayerHumidity) ? Config.InitialPlayerHumidity : 0.0f;
	const float RawInitHunger = FMath::IsFinite(Config.InitialPlayerHunger) ? Config.InitialPlayerHunger : 0.0f;

	InitTemperature(FMath::Clamp(RawInitTemp, MinTemperature, MaxTemperature));
	InitHumidity(FMath::Clamp(RawInitHumidity, 0.0f, 100.0f));
	InitHunger(FMath::Clamp(RawInitHunger, 0.0f, 100.0f));
	InitEffectiveMaxStamina(100.0f);
}

void UCGAS_SurvivalAttributeSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);
	NewValue = ClampAttributeValue(Attribute, NewValue);
}

void UCGAS_SurvivalAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);
	NewValue = ClampAttributeValue(Attribute, NewValue);
}

void UCGAS_SurvivalAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	if (Data.EvaluatedData.Attribute == GetTemperatureAttribute())
	{
		SetTemperature(ClampAttributeValue(GetTemperatureAttribute(), GetTemperature()));
	}
	else if (Data.EvaluatedData.Attribute == GetHumidityAttribute())
	{
		SetHumidity(ClampAttributeValue(GetHumidityAttribute(), GetHumidity()));
	}
	else if (Data.EvaluatedData.Attribute == GetHungerAttribute())
	{
		SetHunger(ClampAttributeValue(GetHungerAttribute(), GetHunger()));
	}
	else if (Data.EvaluatedData.Attribute == GetEffectiveMaxStaminaAttribute())
	{
		SetEffectiveMaxStamina(ClampAttributeValue(GetEffectiveMaxStaminaAttribute(), GetEffectiveMaxStamina()));
	}
}

void UCGAS_SurvivalAttributeSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_SurvivalAttributeSet, Temperature, COND_OwnerOnly, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_SurvivalAttributeSet, Humidity, COND_OwnerOnly, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_SurvivalAttributeSet, Hunger, COND_OwnerOnly, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UCGAS_SurvivalAttributeSet, EffectiveMaxStamina, COND_OwnerOnly, REPNOTIFY_Always);
}

void UCGAS_SurvivalAttributeSet::OnRep_Temperature(const FGameplayAttributeData& OldTemperature)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_SurvivalAttributeSet, Temperature, OldTemperature);
}

void UCGAS_SurvivalAttributeSet::OnRep_Humidity(const FGameplayAttributeData& OldHumidity)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_SurvivalAttributeSet, Humidity, OldHumidity);
}

void UCGAS_SurvivalAttributeSet::OnRep_Hunger(const FGameplayAttributeData& OldHunger)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_SurvivalAttributeSet, Hunger, OldHunger);
}

void UCGAS_SurvivalAttributeSet::OnRep_EffectiveMaxStamina(const FGameplayAttributeData& OldEffectiveMaxStamina)
{
	CGAS_ATTRIBUTE_REPNOTIFY(UCGAS_SurvivalAttributeSet, EffectiveMaxStamina, OldEffectiveMaxStamina);
}

float UCGAS_SurvivalAttributeSet::ClampAttributeValue(const FGameplayAttribute& Attribute, float NewValue) const
{
	if (Attribute == GetTemperatureAttribute())
	{
		const FCGAS_FeatureConfig& Config = UCGAS_DeveloperSettings::GetActiveConfig();
		const float MinTemperature = FMath::IsFinite(Config.MinPlayerTemperatureCelsius) ? Config.MinPlayerTemperatureCelsius : -40.0f;
		const float RawMaxTemp = FMath::IsFinite(Config.MaxPlayerTemperatureCelsius) ? Config.MaxPlayerTemperatureCelsius : 60.0f;
		const float MaxTemperature = FMath::Max(RawMaxTemp, MinTemperature);
		if (!FMath::IsFinite(NewValue))
		{
			const float FallbackTemp = FMath::IsFinite(Config.InitialPlayerTemperatureCelsius) ? Config.InitialPlayerTemperatureCelsius : 20.0f;
			return FMath::Clamp(FallbackTemp, MinTemperature, MaxTemperature);
		}
		return FMath::Clamp(NewValue, MinTemperature, MaxTemperature);
	}

	if (Attribute == GetHumidityAttribute() || Attribute == GetHungerAttribute())
	{
		if (!FMath::IsFinite(NewValue)) return 0.0f;
		return FMath::Clamp(NewValue, 0.0f, 100.0f);
	}

	if (Attribute == GetEffectiveMaxStaminaAttribute())
	{
		if (!FMath::IsFinite(NewValue)) return 0.0f;
		return FMath::Max(NewValue, 0.0f);
	}

	return FMath::IsFinite(NewValue) ? NewValue : 0.0f;
}
