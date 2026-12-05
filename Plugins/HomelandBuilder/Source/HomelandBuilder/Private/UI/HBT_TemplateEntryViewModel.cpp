// Copyright @Xilan

#include "UI/HBT_TemplateEntryViewModel.h"

#include "Data/HBT_TemplateAssetDefinition.h"
#include "Subsystems/HBT_TemplateAuthorityService.h"

void UHBT_TemplateEntryViewModel::SetTemplateDefinition(UHBT_TemplateAssetDefinition* InDefinition)
{
	if (Definition == InDefinition) return;

	Definition = InDefinition;
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetTemplateDefinition);

	const FPrimaryAssetId NewId = InDefinition ? InDefinition->GetPrimaryAssetId() : FPrimaryAssetId();
	if (TemplateAssetId != NewId)
	{
		TemplateAssetId = NewId;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetTemplateAssetId);
	}

	RefreshDerived(this);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(CanPlaceOrder);
}

void UHBT_TemplateEntryViewModel::RefreshFromActiveConfig(const UObject* WorldContextObject)
{
	RefreshDerived(WorldContextObject ? WorldContextObject : this);
}

void UHBT_TemplateEntryViewModel::SetSelected(bool bInSelected)
{
	if (bSelected == bInSelected)
	{
		return;
	}
	bSelected = bInSelected;
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(IsSelected);
}

void UHBT_TemplateEntryViewModel::SetAffordable(bool bInAffordable)
{
	if (bAffordable == bInAffordable)
	{
		return;
	}
	bAffordable = bInAffordable;
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(IsAffordable);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(CanPlaceOrder);
}

void UHBT_TemplateEntryViewModel::SetParcelOccupied(bool bInOccupied)
{
	if (bParcelOccupied == bInOccupied)
	{
		return;
	}
	bParcelOccupied = bInOccupied;
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(IsParcelOccupied);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(CanPlaceOrder);
}

void UHBT_TemplateEntryViewModel::RefreshDerived(const UObject* WorldContextObject)
{
	const UObject* Context = WorldContextObject ? WorldContextObject : this;

	const FText NewDisplayName = Definition ? Definition->DisplayName : FText::GetEmpty();
	if (!NewDisplayName.EqualTo(DisplayName))
	{
		DisplayName = NewDisplayName;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetDisplayName);
	}

	const FText NewDescription = Definition ? Definition->Description : FText::GetEmpty();
	if (!NewDescription.EqualTo(Description))
	{
		Description = NewDescription;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetDescription);
	}

	const TSoftObjectPtr<UTexture2D> NewIcon = Definition ? Definition->Icon : TSoftObjectPtr<UTexture2D>();
	if (NewIcon.ToSoftObjectPath() != Icon.ToSoftObjectPath())
	{
		Icon = NewIcon;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetIcon);
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetIconTexture);
	}

	const int32 NewMoney = Definition ? UHBT_TemplateAuthorityService::ComputeEffectiveMoneyCost(Definition, Context) : 0;
	if (PriceMoney != NewMoney)
	{
		PriceMoney = NewMoney;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetPriceMoney);
	}

	const int32 NewDays = Definition ? UHBT_TemplateAuthorityService::ComputeEffectiveBuildDays(Definition, Context) : 0;
	if (DaysToBuild != NewDays)
	{
		DaysToBuild = NewDays;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetDaysToBuild);
	}

	TArray<FHBT_ResourceRequirement> EffectiveResources;
	if (Definition)
	{
		UHBT_TemplateAuthorityService::ComputeEffectiveResources(Definition, EffectiveResources, Context);
	}

	const FText NewResourcesText = Definition ? FormatResourcesList(EffectiveResources) : FText::GetEmpty();
	if (!ResourcesText.EqualTo(NewResourcesText))
	{
		ResourcesText = NewResourcesText;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetResourcesText);
	}

	const FText NewPriceText = Definition ? FormatCostSummary(NewMoney, EffectiveResources, 1.0f, true) : FText::GetEmpty();
	if (!PriceText.EqualTo(NewPriceText))
	{
		PriceText = NewPriceText;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetPriceText);
	}

	FText NewDaysText;
	if (Definition)
	{
		NewDaysText = (NewDays <= 0)
			? NSLOCTEXT("HomelandBuilder", "TemplateDaysInstant", "即时完成")
			: FText::Format(NSLOCTEXT("HomelandBuilder", "TemplateDaysFormat", "{0} 天"), FText::AsNumber(NewDays));
	}
	if (!DaysText.EqualTo(NewDaysText))
	{
		DaysText = NewDaysText;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetDaysText);
	}
}

FText UHBT_TemplateEntryViewModel::FormatResourceItemDisplayName(const FGameplayTag& ItemTag)
{
	if (!ItemTag.IsValid()) return FText::GetEmpty();

	const FString TagStr = ItemTag.ToString();
	FString Leaf = TagStr;
	int32 DotIndex = INDEX_NONE;
	if (TagStr.FindLastChar(TEXT('.'), DotIndex) && DotIndex + 1 < TagStr.Len())
	{
		Leaf = TagStr.Mid(DotIndex + 1);
	}

	static const TMap<FName, const TCHAR*> KnownLeafNames =
	{
		{ FName(TEXT("Wood")), TEXT("木材") },
		{ FName(TEXT("Stone")), TEXT("石材") },
		{ FName(TEXT("Brick")), TEXT("砖块") },
		{ FName(TEXT("Iron")), TEXT("铁矿") },
		{ FName(TEXT("Glass")), TEXT("玻璃") }
	};

	if (const TCHAR* const* Localized = KnownLeafNames.Find(FName(*Leaf)))
	{
		return FText::FromString(*Localized);
	}
	return FText::FromString(Leaf);
}

FText UHBT_TemplateEntryViewModel::FormatResourcesList(const TArray<FHBT_ResourceRequirement>& Resources, float Ratio)
{
	const float ClampedRatio = FMath::Clamp(Ratio, 0.0f, 1.0f);
	FString Combined;
	for (const FHBT_ResourceRequirement& Req : Resources)
	{
		if (!Req.ItemTag.IsValid() || Req.Count <= 0) continue;
		const int32 EffectiveCount = (Ratio >= 1.0f)
			? Req.Count
			: FMath::FloorToInt(static_cast<float>(Req.Count) * ClampedRatio);
		if (EffectiveCount <= 0) continue;

		const FText ItemLabel = FormatResourceItemDisplayName(Req.ItemTag);
		const FString Piece = FString::Printf(TEXT("%d %s"), EffectiveCount, *ItemLabel.ToString());
		if (!Combined.IsEmpty())
		{
			Combined += TEXT(" + ");
		}
		Combined += Piece;
	}
	return Combined.IsEmpty() ? FText::GetEmpty() : FText::FromString(Combined);
}

FText UHBT_TemplateEntryViewModel::FormatCostSummary(int32 Money, const TArray<FHBT_ResourceRequirement>& Resources, float Ratio, bool bFreeLabelWhenZero)
{
	const FText ResourcesSummary = FormatResourcesList(Resources, Ratio);
	const bool bHasMoney = Money > 0;
	const bool bHasResources = !ResourcesSummary.IsEmpty();

	if (bHasMoney && bHasResources)
	{
		return FText::Format(
			NSLOCTEXT("HomelandBuilder", "TemplateCostMoneyAndResFormat", "{0} 金币 + {1}"),
			FText::AsNumber(Money),
			ResourcesSummary);
	}
	if (bHasMoney)
	{
		return FText::Format(
			NSLOCTEXT("HomelandBuilder", "TemplateCostMoneyFormat", "{0} 金币"),
			FText::AsNumber(Money));
	}
	if (bHasResources)
	{
		return ResourcesSummary;
	}
	return bFreeLabelWhenZero
		? NSLOCTEXT("HomelandBuilder", "TemplateCostFree", "免费")
		: NSLOCTEXT("HomelandBuilder", "TemplateCostZeroMoney", "0 金币");
}

UTexture2D* UHBT_TemplateEntryViewModel::GetIconTexture() const
{
	if (Icon.IsNull()) return nullptr;
	if (UTexture2D* Loaded = Icon.Get()) return Loaded;
	return Icon.LoadSynchronous();
}
