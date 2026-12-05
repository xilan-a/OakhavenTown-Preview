// Copyright @Xilan

#include "UI/GWM_LegendWidget.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"

void UGWM_LegendWidget::InitLegendItem(const FGWM_POIIconConfig& Config, const FGameplayTag& POITag)
{
	CachedConfig = Config;
	bHasCachedConfig = true;
	AssociatedPOITag = POITag;
	bIsFilteredOut = false;
	SetRenderOpacity(1.0f);

	ApplyLegendVisuals();
}

void UGWM_LegendWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetRenderOpacity(bIsFilteredOut ? 0.35f : 1.0f);
	if (bHasCachedConfig) ApplyLegendVisuals();
}

void UGWM_LegendWidget::ApplyLegendVisuals()
{
	if (IconImage)
	{
		if (CachedConfig.IconBrush.GetResourceObject() != nullptr)
		{
			IconImage->SetBrush(CachedConfig.IconBrush);
		}
		IconImage->SetColorAndOpacity(CachedConfig.IconColor);
	}

	if (NameText)
	{
		const FText DisplayText = CachedConfig.DisplayName.IsEmpty() ? FText::FromName(AssociatedPOITag.GetTagName()) : CachedConfig.DisplayName;
		NameText->SetText(DisplayText);
	}
}

void UGWM_LegendWidget::ToggleFilter()
{
	bIsFilteredOut = !bIsFilteredOut;
	SetRenderOpacity(bIsFilteredOut ? 0.35f : 1.0f);
	OnLegendFilterToggled.Broadcast(AssociatedPOITag, !bIsFilteredOut);
}

void UGWM_LegendWidget::SetFilteredOut(bool bInFilteredOut)
{
	if (bIsFilteredOut == bInFilteredOut) return;
	bIsFilteredOut = bInFilteredOut;
	SetRenderOpacity(bIsFilteredOut ? 0.35f : 1.0f);
}

FReply UGWM_LegendWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		ToggleFilter();
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}
