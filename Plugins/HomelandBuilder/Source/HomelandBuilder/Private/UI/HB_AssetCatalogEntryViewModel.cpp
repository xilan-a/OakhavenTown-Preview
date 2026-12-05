// Copyright Epic Games, Inc. All Rights Reserved.

#include "UI/HB_AssetCatalogEntryViewModel.h"

#include "Data/HB_AssetDefinitions.h"

void UHB_AssetCatalogEntryViewModel::SetAssetDefinition(UBuildingAssetDefinition* InAssetDefinition)
{
	if (AssetDefinition == InAssetDefinition)
	{
		return;
	}

	AssetDefinition = InAssetDefinition;
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetAssetDefinition);
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(IsAvailable);

	RefreshDerivedFromAsset();
}

void UHB_AssetCatalogEntryViewModel::SetSelected(bool bInSelected)
{
	if (bSelected == bInSelected)
	{
		return;
	}

	bSelected = bInSelected;
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(IsSelected);
}

bool UHB_AssetCatalogEntryViewModel::IsAvailable() const
{
	if (AssetDefinition && !AssetDefinition->InventoryItemTag.IsValid()) return true;
	return Quantity > 0;
}

void UHB_AssetCatalogEntryViewModel::SetQuantity(int32 InQuantity)
{
	const int32 Clamped = FMath::Max(0, InQuantity);
	if (Quantity == Clamped)
	{
		return;
	}

	const bool bWasAvailable = IsAvailable();
	Quantity = Clamped;
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetQuantity);

	const bool bNowAvailable = IsAvailable();
	if (bWasAvailable != bNowAvailable)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(IsAvailable);
	}
}

void UHB_AssetCatalogEntryViewModel::RefreshDerivedFromAsset()
{
	const FText NewDisplayName = AssetDefinition ? AssetDefinition->DisplayName : FText::GetEmpty();
	if (!NewDisplayName.EqualTo(DisplayName))
	{
		DisplayName = NewDisplayName;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetDisplayName);
	}

	const FText NewDescription = AssetDefinition ? AssetDefinition->Description : FText::GetEmpty();
	if (!NewDescription.EqualTo(Description))
	{
		Description = NewDescription;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetDescription);
	}

	const TSoftObjectPtr<UTexture2D> NewIcon = AssetDefinition ? AssetDefinition->Icon : TSoftObjectPtr<UTexture2D>();
	if (NewIcon.ToSoftObjectPath() != Icon.ToSoftObjectPath())
	{
		Icon = NewIcon;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetIcon);
	}

	const FGameplayTagContainer NewTags = AssetDefinition ? AssetDefinition->AssetTags : FGameplayTagContainer();
	if (NewTags != AssetTags)
	{
		AssetTags = NewTags;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetAssetTags);
	}
}
