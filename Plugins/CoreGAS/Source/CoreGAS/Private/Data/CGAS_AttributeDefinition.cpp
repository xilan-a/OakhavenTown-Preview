// Copyright Cooker. All Rights Reserved.

#include "Data/CGAS_AttributeDefinition.h"

#if WITH_EDITOR
#include "Data/CGAS_AttributeRegistry.h"
#include "Misc/DataValidation.h"
#include "UObject/UObjectIterator.h"
#endif

UCGAS_AttributeDefinition::UCGAS_AttributeDefinition()
{
}

FPrimaryAssetId UCGAS_AttributeDefinition::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(TEXT("CGAS_AttributeDefinition"), GetFName());
}

FText UCGAS_AttributeDefinition::FormatValue(float Value) const
{
	if (!FMath::IsFinite(Value)) Value = 0.0f;

	switch (Format)
	{
	case ECGAS_AttributeFormat::Integer:
		return FText::AsNumber(FMath::RoundToInt(Value));

	case ECGAS_AttributeFormat::Percentage:
	{
		const bool bTreatAsFraction = bPercentageIsFraction || (MaxValue <= 1.0f && MaxValue > 0.0f);
		const float PctVal = bTreatAsFraction ? (Value * 100.0f) : Value;
		return FText::Format(NSLOCTEXT("CGAS", "PercentageFmt", "{0}%"), FText::AsNumber(FMath::RoundToInt(PctVal)));
	}

	case ECGAS_AttributeFormat::OneDecimal:
	{
		FNumberFormattingOptions Opts;
		Opts.MinimumFractionalDigits = 1;
		Opts.MaximumFractionalDigits = 1;
		return FText::AsNumber(Value, &Opts);
	}

	case ECGAS_AttributeFormat::TwoDecimals:
	{
		FNumberFormattingOptions Opts;
		Opts.MinimumFractionalDigits = 2;
		Opts.MaximumFractionalDigits = 2;
		return FText::AsNumber(Value, &Opts);
	}

	case ECGAS_AttributeFormat::RawFloat:
	default:
		return FText::AsNumber(Value);
	}
}

float UCGAS_AttributeDefinition::ClampValue(float Value) const
{
	if (!FMath::IsFinite(Value)) return DefaultValue;

	switch (ClampPolicy)
	{
	case ECGAS_AttributeClampPolicy::ClampMin:
		return FMath::Max(Value, MinValue);

	case ECGAS_AttributeClampPolicy::ClampMax:
		return FMath::Min(Value, MaxValue);

	case ECGAS_AttributeClampPolicy::ClampBoth:
	{
		const float Lo = FMath::Min(MinValue, MaxValue);
		const float Hi = FMath::Max(MinValue, MaxValue);
		return FMath::Clamp(Value, Lo, Hi);
	}

	case ECGAS_AttributeClampPolicy::None:
	default:
		return Value;
	}
}

float UCGAS_AttributeDefinition::CalculateNormalized(float CurrentValue, float InMaxValue, bool bUseOverrideMaxValue) const
{
	if (bUseOverrideMaxValue) return CalculateNormalizedOptional(CurrentValue, TOptional<float>(InMaxValue));
	return CalculateNormalizedOptional(CurrentValue, InMaxValue > 0.0f ? TOptional<float>(InMaxValue) : TOptional<float>());
}

float UCGAS_AttributeDefinition::CalculateNormalizedOptional(float CurrentValue, TOptional<float> OverrideMaxValue) const
{
	if (!FMath::IsFinite(CurrentValue)) return 0.0f;

	const float EffectiveMax = OverrideMaxValue.IsSet() ? OverrideMaxValue.GetValue() : MaxValue;
	if (!FMath::IsFinite(EffectiveMax) || EffectiveMax <= MinValue) return 0.0f;

	const float Clamped = FMath::Clamp(CurrentValue, MinValue, EffectiveMax);
	return (Clamped - MinValue) / (EffectiveMax - MinValue);
}

#if WITH_EDITOR
void UCGAS_AttributeDefinition::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UCGAS_AttributeDefinition, AttrId))
	{
		for (TObjectIterator<UCGAS_AttributeRegistry> It; It; ++It)
		{
			UCGAS_AttributeRegistry* Registry = *It;
			if (!Registry || Registry->HasAnyFlags(RF_ClassDefaultObject)) continue;
			if (Registry->Definitions.Contains(this))
			{
				Registry->RebuildRuntimeCache();
			}
		}
	}
}
EDataValidationResult UCGAS_AttributeDefinition::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (!AttrId.IsValid())
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("CGAS", "InvalidAttrId", "属性定义 {0} 的 AttrId 无效或为空！"),
			FText::FromString(GetName())));
		Result = EDataValidationResult::Invalid;
	}

	if (ClampPolicy == ECGAS_AttributeClampPolicy::ClampBoth && MinValue > MaxValue)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("CGAS", "MinGreaterThanMax", "属性定义 {0} 的 MinValue ({1}) 大于 MaxValue ({2})！"),
			FText::FromString(GetName()),
			FText::AsNumber(MinValue),
			FText::AsNumber(MaxValue)));
		Result = EDataValidationResult::Invalid;
	}

	if ((ClampPolicy == ECGAS_AttributeClampPolicy::ClampMin || ClampPolicy == ECGAS_AttributeClampPolicy::ClampBoth) && DefaultValue < MinValue)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("CGAS", "DefaultLessThanMin", "属性定义 {0} 的 DefaultValue ({1}) 小于 MinValue ({2})！"),
			FText::FromString(GetName()),
			FText::AsNumber(DefaultValue),
			FText::AsNumber(MinValue)));
		Result = EDataValidationResult::Invalid;
	}

	if ((ClampPolicy == ECGAS_AttributeClampPolicy::ClampMax || ClampPolicy == ECGAS_AttributeClampPolicy::ClampBoth) && DefaultValue > MaxValue)
	{
		Context.AddError(FText::Format(
			NSLOCTEXT("CGAS", "DefaultGreaterThanMax", "属性定义 {0} 的 DefaultValue ({1}) 大于 MaxValue ({2})！"),
			FText::FromString(GetName()),
			FText::AsNumber(DefaultValue),
			FText::AsNumber(MaxValue)));
		Result = EDataValidationResult::Invalid;
	}

	if (Result != EDataValidationResult::Invalid)
	{
		Result = EDataValidationResult::Valid;
	}

	return Result;
}
#endif
