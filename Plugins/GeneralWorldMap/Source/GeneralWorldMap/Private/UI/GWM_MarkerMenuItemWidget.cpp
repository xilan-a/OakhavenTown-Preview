// Copyright @Xilan

#include "UI/GWM_MarkerMenuItemWidget.h"
#include "UI/GWM_MarkerMenuWidget.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Data/GWM_MapDataAsset.h"

namespace
{
	void ApplyMenuItemIcon(UImage* MarkerImage, const FGWM_POIIconConfig& IconConfig)
	{
		if (!MarkerImage) return;

		FVector2D TargetSize = IconConfig.IconSize;
		if (TargetSize.X <= 1.0f || TargetSize.Y <= 1.0f) TargetSize = FVector2D(32.0f, 32.0f);
		TargetSize.X = FMath::Clamp(TargetSize.X, 16.0f, 48.0f);
		TargetSize.Y = FMath::Clamp(TargetSize.Y, 16.0f, 48.0f);

		if (IconConfig.IconBrush.GetResourceObject() != nullptr)
		{
			FSlateBrush SizedBrush = IconConfig.IconBrush;
			SizedBrush.ImageSize = TargetSize;
			MarkerImage->SetBrush(SizedBrush);
		}
		MarkerImage->SetDesiredSizeOverride(TargetSize);
		MarkerImage->SetColorAndOpacity(IconConfig.IconColor);
	}
}

void UGWM_MarkerMenuItemWidget::InitMenuItem(UGWM_MarkerMenuWidget* InParentMenu, const FGameplayTag& InMarkerTag, const FGWM_POIIconConfig& IconConfig)
{
	ParentMenu = InParentMenu;
	MarkerTag = InMarkerTag;
	CachedIconConfig = IconConfig;
	bHasCachedIconConfig = true;

	ApplyMenuItemIcon(MarkerImage, IconConfig);
}

void UGWM_MarkerMenuItemWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (bHasCachedIconConfig) ApplyMenuItemIcon(MarkerImage, CachedIconConfig);

	if (MarkerButton)
	{
		MarkerButton->OnClicked.AddUniqueDynamic(this, &UGWM_MarkerMenuItemWidget::OnButtonClicked);
	}
}

void UGWM_MarkerMenuItemWidget::NativeDestruct()
{
	if (MarkerButton)
	{
		MarkerButton->OnClicked.RemoveDynamic(this, &UGWM_MarkerMenuItemWidget::OnButtonClicked);
	}

	Super::NativeDestruct();
}

void UGWM_MarkerMenuItemWidget::OnButtonClicked()
{
	if (UGWM_MarkerMenuWidget* Menu = ParentMenu.Get())
	{
		Menu->ExecuteAddMarker(MarkerTag);
	}
}
