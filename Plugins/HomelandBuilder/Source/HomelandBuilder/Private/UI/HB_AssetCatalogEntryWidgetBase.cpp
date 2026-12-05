// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/HB_AssetCatalogEntryWidgetBase.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Data/HB_AssetDefinitions.h"
#include "Engine/Engine.h"
#include "MVVMSubsystem.h"
#include "Styling/SlateColor.h"
#include "UI/HB_AssetCatalogEntryViewModel.h"
#include "View/MVVMView.h"

void UHB_AssetCatalogEntryWidgetBase::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	CacheDefaultVisualsIfNeeded();
	CacheExtraPlaceholderTextBlocksIfNeeded();
}

void UHB_AssetCatalogEntryWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();

	CacheDefaultVisualsIfNeeded();
	CacheExtraPlaceholderTextBlocksIfNeeded();

	if (SelectButton)
	{
		SelectButton->OnClicked.RemoveAll(this);
		SelectButton->OnClicked.AddUniqueDynamic(this, &UHB_AssetCatalogEntryWidgetBase::HandleSelectButtonClicked);
	}

	if (EntryViewModel) BindToEntryViewModel();
	RefreshFromViewModel();
}

void UHB_AssetCatalogEntryWidgetBase::NativeDestruct()
{
	UnbindFromEntryViewModel();

	if (SelectButton) SelectButton->OnClicked.RemoveAll(this);

	Super::NativeDestruct();
}

void UHB_AssetCatalogEntryWidgetBase::SetEntryViewModel(UHB_AssetCatalogEntryViewModel* InEntryViewModel)
{
	if (EntryViewModel == InEntryViewModel)
	{
		RefreshFromViewModel();
		return;
	}

	UnbindFromEntryViewModel();
	EntryViewModel = InEntryViewModel;
	BindToEntryViewModel();

	if (GEngine && GEngine->GetEngineSubsystem<UMVVMSubsystem>())
	{
		if (UMVVMView* View = UMVVMSubsystem::GetViewFromUserWidget(this))
		{
			View->SetViewModel(TEXT("EntryVM"), InEntryViewModel);
		}
	}

	K2_OnEntryViewModelSet();
	RefreshFromViewModel();
}

void UHB_AssetCatalogEntryWidgetBase::RefreshFromViewModel()
{
	CacheDefaultVisualsIfNeeded();
	CacheExtraPlaceholderTextBlocksIfNeeded();

	if (!EntryViewModel)
	{
		if (DisplayNameText)
		{
			DisplayNameText->SetText(FText::GetEmpty());
			DisplayNameText->SetColorAndOpacity(FSlateColor(DefaultDisplayNameColor));
		}
		if (QuantityText) QuantityText->SetText(FText::GetEmpty());
		if (IconImage)
		{
			IconImage->SetBrushFromTexture(nullptr, false);
			IconImage->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (SelectButton) SelectButton->SetBackgroundColor(DefaultButtonBackgroundColor);
		SetRenderOpacity(1.0f);
		return;
	}

	const UBuildingAssetDefinition* Asset = EntryViewModel->GetAssetDefinition();
	FText ResolvedName = EntryViewModel->GetDisplayName();
	if (ResolvedName.IsEmpty() && Asset)
	{
		ResolvedName = !Asset->DisplayName.IsEmpty() ? Asset->DisplayName : FText::FromName(Asset->GetFName());
	}

	if (DisplayNameText) DisplayNameText->SetText(ResolvedName);

	const bool bPrimaryDisplayNameVisible = DisplayNameText
		&& DisplayNameText->GetVisibility() != ESlateVisibility::Collapsed
		&& DisplayNameText->GetVisibility() != ESlateVisibility::Hidden;

	for (const TWeakObjectPtr<UTextBlock>& WeakExtra : ExtraNameTextBlocks)
	{
		UTextBlock* ExtraText = WeakExtra.Get();
		if (!ExtraText) continue;
		ExtraText->SetText(ResolvedName);
		if (bPrimaryDisplayNameVisible) ExtraText->SetVisibility(ESlateVisibility::Collapsed);
	}

	if (QuantityText)
	{
		const int32 Qty = EntryViewModel->GetQuantity();
		QuantityText->SetText(FText::Format(
			NSLOCTEXT("HB_AssetCatalogEntry", "QuantityFormat", "x{0}"),
			FText::AsNumber(Qty, &FNumberFormattingOptions::DefaultNoGrouping())));
	}

	if (IconImage)
	{
		const TSoftObjectPtr<UTexture2D> SoftIcon = EntryViewModel->GetIcon();
		if (!SoftIcon.IsNull())
		{
			IconImage->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			IconImage->SetBrushFromSoftTexture(SoftIcon, false);
		}
		else
		{
			IconImage->SetBrushFromTexture(nullptr, false);
			IconImage->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	const bool bAvailable = EntryViewModel->IsAvailable();
	const bool bSelected = EntryViewModel->IsSelected();
	SetRenderOpacity(bAvailable ? 1.0f : 0.45f);

	if (SelectButton)
	{
		const FLinearColor SelectedButtonColor(0.18f, 0.62f, 1.0f, FMath::Max(0.85f, DefaultButtonBackgroundColor.A));
		SelectButton->SetBackgroundColor(bSelected ? SelectedButtonColor : DefaultButtonBackgroundColor);
	}

	if (DisplayNameText)
	{
		const FLinearColor SelectedTextColor(1.0f, 0.90f, 0.35f, 1.0f);
		DisplayNameText->SetColorAndOpacity(FSlateColor(bSelected ? SelectedTextColor : DefaultDisplayNameColor));
	}
}

void UHB_AssetCatalogEntryWidgetBase::NativeOnListItemObjectSet(UObject* ListItemObject)
{
	IUserObjectListEntry::NativeOnListItemObjectSet(ListItemObject);
	UHB_AssetCatalogEntryViewModel* IncomingViewModel = Cast<UHB_AssetCatalogEntryViewModel>(ListItemObject);
	SetEntryViewModel(IncomingViewModel);
}

void UHB_AssetCatalogEntryWidgetBase::NativeOnEntryReleased()
{
	UnbindFromEntryViewModel();
	EntryViewModel = nullptr;

	if (GEngine && GEngine->GetEngineSubsystem<UMVVMSubsystem>())
	{
		if (UMVVMView* View = UMVVMSubsystem::GetViewFromUserWidget(this))
		{
			View->SetViewModel(TEXT("EntryVM"), nullptr);
		}
	}

	RefreshFromViewModel();
	IUserObjectListEntry::NativeOnEntryReleased();
}

void UHB_AssetCatalogEntryWidgetBase::HandleSelectButtonClicked()
{
	if (!EntryViewModel) return;
	OnEntrySelected.Broadcast(EntryViewModel);
}

void UHB_AssetCatalogEntryWidgetBase::CacheDefaultVisualsIfNeeded()
{
	if (bCachedDefaultColors) return;
	if (!SelectButton && !DisplayNameText) return;

	if (SelectButton) DefaultButtonBackgroundColor = SelectButton->GetBackgroundColor();
	if (DisplayNameText) DefaultDisplayNameColor = DisplayNameText->GetColorAndOpacity().GetSpecifiedColor();
	bCachedDefaultColors = true;
}

void UHB_AssetCatalogEntryWidgetBase::CacheExtraPlaceholderTextBlocksIfNeeded()
{
	if (bCachedExtraNameTextBlocks || !WidgetTree) return;
	bCachedExtraNameTextBlocks = true;

	if (UTextBlock* ExtraItemNameText = WidgetTree->FindWidget<UTextBlock>(TEXT("ItemNameTextBlock")))
	{
		if (ExtraItemNameText != DisplayNameText && ExtraItemNameText != QuantityText)
		{
			ExtraNameTextBlocks.AddUnique(ExtraItemNameText);
		}
	}

	WidgetTree->ForEachWidget([this](UWidget* Widget)
	{
		UTextBlock* TextWidget = Cast<UTextBlock>(Widget);
		if (!TextWidget || TextWidget == DisplayNameText || TextWidget == QuantityText) return;
		if (TextWidget->GetText().ToString().Equals(TEXT("ItemNameTextBlock"), ESearchCase::IgnoreCase))
		{
			ExtraNameTextBlocks.AddUnique(TextWidget);
		}
	});
}

void UHB_AssetCatalogEntryWidgetBase::BindToEntryViewModel()
{
	if (!EntryViewModel) return;

	EntryViewModel->RemoveAllFieldValueChangedDelegates(this);

	const INotifyFieldValueChanged::FFieldValueChangedDelegate Delegate =
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(
			this, &UHB_AssetCatalogEntryWidgetBase::HandleEntryFieldValueChanged);

	EntryViewModel->AddFieldValueChangedDelegate(UHB_AssetCatalogEntryViewModel::FFieldNotificationClassDescriptor::GetAssetDefinition, Delegate);
	EntryViewModel->AddFieldValueChangedDelegate(UHB_AssetCatalogEntryViewModel::FFieldNotificationClassDescriptor::GetDisplayName, Delegate);
	EntryViewModel->AddFieldValueChangedDelegate(UHB_AssetCatalogEntryViewModel::FFieldNotificationClassDescriptor::GetIcon, Delegate);
	EntryViewModel->AddFieldValueChangedDelegate(UHB_AssetCatalogEntryViewModel::FFieldNotificationClassDescriptor::GetQuantity, Delegate);
	EntryViewModel->AddFieldValueChangedDelegate(UHB_AssetCatalogEntryViewModel::FFieldNotificationClassDescriptor::IsAvailable, Delegate);
	EntryViewModel->AddFieldValueChangedDelegate(UHB_AssetCatalogEntryViewModel::FFieldNotificationClassDescriptor::IsSelected, Delegate);
}

void UHB_AssetCatalogEntryWidgetBase::UnbindFromEntryViewModel()
{
	if (!EntryViewModel) return;
	EntryViewModel->RemoveAllFieldValueChangedDelegates(this);
}

void UHB_AssetCatalogEntryWidgetBase::HandleEntryFieldValueChanged(UObject* Object, UE::FieldNotification::FFieldId FieldId)
{
	(void)Object;
	(void)FieldId;
	RefreshFromViewModel();
}
