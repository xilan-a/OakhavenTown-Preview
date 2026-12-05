// Copyright Cooker. All Rights Reserved.

#include "Settings/CGAS_ConfigDataAsset.h"
#include "UObject/Package.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

UCGAS_ConfigDataAsset* UCGAS_ConfigDataAsset::MakeRealisticPreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UCGAS_ConfigDataAsset* Asset = NewObject<UCGAS_ConfigDataAsset>(ResolvedOuter);
	Asset->PresetDisplayName = FText::FromString(TEXT("Realistic Survival Preset"));
	Asset->Config.GlobalDamageScale = 1.25f;
	Asset->Config.GlobalHealingScale = 0.85f;
	Asset->Config.ArmorMitigationConstant = 80.0f;
	Asset->Config.GlobalSimDecayRateScale = 1.5f;
	Asset->Config.bEnableServerTargetDataValidation = true;
	Asset->Config.ServerTargetDataRangeTolerance = 60.0f;
	Asset->Config.ServerTargetDataBoundsTolerance = 20.0f;
	return Asset;
}

UCGAS_ConfigDataAsset* UCGAS_ConfigDataAsset::MakeArcadePreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UCGAS_ConfigDataAsset* Asset = NewObject<UCGAS_ConfigDataAsset>(ResolvedOuter);
	Asset->PresetDisplayName = FText::FromString(TEXT("Arcade Action Preset"));
	Asset->Config.GlobalDamageScale = 1.0f;
	Asset->Config.GlobalHealingScale = 1.5f;
	Asset->Config.ArmorMitigationConstant = 120.0f;
	Asset->Config.GlobalSimDecayRateScale = 0.5f;
	Asset->Config.ServerTargetDataRangeTolerance = 180.0f;
	Asset->Config.ServerTargetDataBoundsTolerance = 60.0f;
	return Asset;
}

UCGAS_ConfigDataAsset* UCGAS_ConfigDataAsset::MakeMinimalPerformancePreset(UObject* Outer)
{
	UObject* ResolvedOuter = Outer ? Outer : GetTransientPackage();
	UCGAS_ConfigDataAsset* Asset = NewObject<UCGAS_ConfigDataAsset>(ResolvedOuter);
	Asset->PresetDisplayName = FText::FromString(TEXT("Minimal Performance Preset"));
	Asset->Config.bEnableDamageMulticastRPC = false;
	Asset->Config.bEnableSimClientExtrapolation = false;
	Asset->Config.SimSimulationInterval = 2.0f;
	Asset->Config.SimNumBuckets = 20;
	Asset->Config.SimLOD0MaxDistance = 1000.0f;
	Asset->Config.SimLOD1MaxDistance = 3000.0f;
	Asset->Config.SimLODCheckInterval = 2.5f;
	Asset->Config.PromotedNetUpdateFrequency = 30.0f;
	Asset->Config.DemotedNetUpdateFrequency = 1.0f;
	return Asset;
}

#if WITH_EDITOR
EDataValidationResult UCGAS_ConfigDataAsset::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (Config.MinPlayerTemperatureCelsius > Config.MaxPlayerTemperatureCelsius)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("CGAS", "InvalidTempRange", "{0}: MinPlayerTemperatureCelsius ({1}) 不能大于 MaxPlayerTemperatureCelsius ({2})。"),
			FText::FromString(GetName()),
			FText::AsNumber(Config.MinPlayerTemperatureCelsius),
			FText::AsNumber(Config.MaxPlayerTemperatureCelsius)));
		Result = EDataValidationResult::Invalid;
	}
	else if (Config.InitialPlayerTemperatureCelsius < Config.MinPlayerTemperatureCelsius ||
		Config.InitialPlayerTemperatureCelsius > Config.MaxPlayerTemperatureCelsius)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("CGAS", "InvalidInitialTemp", "{0}: InitialPlayerTemperatureCelsius ({1}) 超出允许区间 [{2}, {3}]。"),
			FText::FromString(GetName()),
			FText::AsNumber(Config.InitialPlayerTemperatureCelsius),
			FText::AsNumber(Config.MinPlayerTemperatureCelsius),
			FText::AsNumber(Config.MaxPlayerTemperatureCelsius)));
		Result = EDataValidationResult::Invalid;
	}

	if (Config.SimLOD0MaxDistance <= 0.0f || Config.SimLOD1MaxDistance <= 0.0f ||
		Config.SimLOD0MaxDistance > Config.SimLOD1MaxDistance)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("CGAS", "InvalidSimLODRange", "{0}: SimLOD0MaxDistance ({1}) 必须 > 0 且 <= SimLOD1MaxDistance ({2})。"),
			FText::FromString(GetName()),
			FText::AsNumber(Config.SimLOD0MaxDistance),
			FText::AsNumber(Config.SimLOD1MaxDistance)));
		Result = EDataValidationResult::Invalid;
	}

	if (Config.SimNumBuckets < 1 || Config.SimNumBuckets > 64)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("CGAS", "InvalidSimBuckets", "{0}: SimNumBuckets ({1}) 必须在 [1, 64] 范围内。"),
			FText::FromString(GetName()),
			FText::AsNumber(Config.SimNumBuckets)));
		Result = EDataValidationResult::Invalid;
	}

	if (Config.ArmorMitigationConstant < 1.0f)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("CGAS", "InvalidArmorConstant", "{0}: ArmorMitigationConstant ({1}) 必须 >= 1.0。"),
			FText::FromString(GetName()),
			FText::AsNumber(Config.ArmorMitigationConstant)));
		Result = EDataValidationResult::Invalid;
	}

	if (Result != EDataValidationResult::Invalid) Result = EDataValidationResult::Valid;
	return Result;
}
#endif
