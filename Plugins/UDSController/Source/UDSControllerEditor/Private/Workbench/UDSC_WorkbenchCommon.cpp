// Copyright @Cooker Dev

#include "Workbench/UDSC_WorkbenchCommon.h"

#include "Types/UDSC_ClimateTypes.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "UDSC_WorkbenchCommon"

EUDSC_Focus FUDSC_ParamMeta::ParseFocus(const FString& Value)
{
	if (Value.Equals(TEXT("SkyZenith"), ESearchCase::IgnoreCase)) return EUDSC_Focus::SkyZenith;
	if (Value.Equals(TEXT("SkyHorizon"), ESearchCase::IgnoreCase)) return EUDSC_Focus::SkyHorizon;
	if (Value.Equals(TEXT("Sun"), ESearchCase::IgnoreCase)) return EUDSC_Focus::Sun;
	if (Value.Equals(TEXT("Moon"), ESearchCase::IgnoreCase)) return EUDSC_Focus::Moon;
	if (Value.Equals(TEXT("Ground"), ESearchCase::IgnoreCase)) return EUDSC_Focus::Ground;
	if (Value.Equals(TEXT("MidAir"), ESearchCase::IgnoreCase)) return EUDSC_Focus::MidAir;
	if (Value.Equals(TEXT("Wide"), ESearchCase::IgnoreCase)) return EUDSC_Focus::Wide;
	return EUDSC_Focus::None;
}

FUDSC_ParamMeta FUDSC_ParamMeta::Read(const FProperty* Property)
{
	FUDSC_ParamMeta Meta;
	if (!Property) return Meta;

	Meta.Label = Property->HasMetaData(TEXT("DisplayName")) ? FText::AsCultureInvariant(Property->GetMetaData(TEXT("DisplayName"))) : Property->GetDisplayNameText();
	if (Property->HasMetaData(TEXT("ToolTip"))) Meta.ToolTip = FText::AsCultureInvariant(Property->GetMetaData(TEXT("ToolTip")));
	if (Property->HasMetaData(TEXT("UDSCHintLow"))) Meta.HintLow = FText::AsCultureInvariant(Property->GetMetaData(TEXT("UDSCHintLow")));
	if (Property->HasMetaData(TEXT("UDSCHintHigh"))) Meta.HintHigh = FText::AsCultureInvariant(Property->GetMetaData(TEXT("UDSCHintHigh")));
	Meta.Unit = Property->GetMetaData(TEXT("UDSCUnit"));
	Meta.EditCondition = Property->GetMetaData(TEXT("EditCondition"));
	Meta.Focus = ParseFocus(Property->GetMetaData(TEXT("UDSCFocus")));
	Meta.bAdvanced = Property->GetMetaData(TEXT("UDSCAdvanced")).Equals(TEXT("true"), ESearchCase::IgnoreCase);
	Meta.bCompass = Property->GetMetaData(TEXT("UDSCWidget")).Equals(TEXT("Compass"), ESearchCase::IgnoreCase);

	Meta.bHasClampMin = Property->HasMetaData(TEXT("ClampMin"));
	Meta.bHasClampMax = Property->HasMetaData(TEXT("ClampMax"));
	Meta.ClampMin = Meta.bHasClampMin ? FCString::Atod(*Property->GetMetaData(TEXT("ClampMin"))) : 0.0;
	Meta.ClampMax = Meta.bHasClampMax ? FCString::Atod(*Property->GetMetaData(TEXT("ClampMax"))) : 1.0;
	Meta.UIMin = Property->HasMetaData(TEXT("UIMin")) ? FCString::Atod(*Property->GetMetaData(TEXT("UIMin"))) : Meta.ClampMin;
	Meta.UIMax = Property->HasMetaData(TEXT("UIMax"))
		? FCString::Atod(*Property->GetMetaData(TEXT("UIMax")))
		: (Meta.bHasClampMax ? Meta.ClampMax : (Meta.UIMin + 1.0));
	if (Meta.UIMax <= Meta.UIMin) Meta.UIMax = Meta.UIMin + 1.0;
	return Meta;
}

FLinearColor UDSC_WorkbenchColors::ForFamily(uint8 FamilyValue)
{
	switch (static_cast<EUDSC_WeatherFamily>(FamilyValue))
	{
	case EUDSC_WeatherFamily::Clear:  return FLinearColor(0.98f, 0.80f, 0.25f);
	case EUDSC_WeatherFamily::Cloudy: return FLinearColor(0.62f, 0.67f, 0.74f);
	case EUDSC_WeatherFamily::Fog:    return FLinearColor(0.75f, 0.78f, 0.82f);
	case EUDSC_WeatherFamily::Rain:   return FLinearColor(0.25f, 0.52f, 0.95f);
	case EUDSC_WeatherFamily::Snow:   return FLinearColor(0.80f, 0.92f, 1.00f);
	case EUDSC_WeatherFamily::Storm:  return FLinearColor(0.50f, 0.32f, 0.85f);
	case EUDSC_WeatherFamily::Dust:   return FLinearColor(0.78f, 0.58f, 0.32f);
	default:                          return FLinearColor(0.85f, 0.45f, 0.75f);
	}
}

FText UDSC_WorkbenchColors::FamilyLabel(uint8 FamilyValue)
{
	switch (static_cast<EUDSC_WeatherFamily>(FamilyValue))
	{
	case EUDSC_WeatherFamily::Clear:  return LOCTEXT("FamClear", "晴朗");
	case EUDSC_WeatherFamily::Cloudy: return LOCTEXT("FamCloudy", "多云阴天");
	case EUDSC_WeatherFamily::Fog:    return LOCTEXT("FamFog", "雾");
	case EUDSC_WeatherFamily::Rain:   return LOCTEXT("FamRain", "雨");
	case EUDSC_WeatherFamily::Snow:   return LOCTEXT("FamSnow", "雪");
	case EUDSC_WeatherFamily::Storm:  return LOCTEXT("FamStorm", "雷暴");
	case EUDSC_WeatherFamily::Dust:   return LOCTEXT("FamDust", "沙尘");
	default:                          return LOCTEXT("FamCustom", "自定义");
	}
}

#undef LOCTEXT_NAMESPACE
