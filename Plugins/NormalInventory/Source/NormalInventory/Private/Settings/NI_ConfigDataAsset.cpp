// Copyright @Xilan

#include "Settings/NI_ConfigDataAsset.h"
#include "Blueprint/UserWidget.h"
#include "Engine/Font.h"
#include "Materials/MaterialInterface.h"

FNI_FeatureConfig::FNI_FeatureConfig()
	: DefaultSpatialInventoryMenuClass(FSoftObjectPath(TEXT("/NormalInventory/UI/WBP_SpatialInventory.WBP_SpatialInventory_C")))
	, DefaultChestInventoryMenuClass(FSoftObjectPath(TEXT("/NormalInventory/UI/Chest/WBP_ChestWidget.WBP_ChestWidget_C")))
	, DefaultShopInventoryMenuClass(FSoftObjectPath(TEXT("/NormalInventory/UI/Shop/WBP_ShopWidget.WBP_ShopWidget_C")))
	, DefaultInventorySlotClass(FSoftObjectPath(TEXT("/NormalInventory/UI/WBP_GridSlot.WBP_GridSlot_C")))
	, DefaultSlottedItemClass(FSoftObjectPath(TEXT("/NormalInventory/UI/SlottedItem/WBP_SlottedItem.WBP_SlottedItem_C")))
	, DefaultHoverItemClass(FSoftObjectPath(TEXT("/NormalInventory/UI/HoverItem/WBP_HoverItem.WBP_HoverItem_C")))
	, DefaultItemPopUpClass(FSoftObjectPath(TEXT("/NormalInventory/UI/ItemPopUp/WBP_ItemPopUp.WBP_ItemPopUp_C")))
	, DefaultItemDescriptionClass(FSoftObjectPath(TEXT("/NormalInventory/UI/ItemDescription/WBP_ItemDescription.WBP_ItemDescription_C")))
	, DefaultDropSurfaceMaterial(FSoftObjectPath(TEXT("/NormalInventory/Art/Materials/M_NI_ColorSurface.M_NI_ColorSurface")))
	, DefaultHighlightMaterial(FSoftObjectPath(TEXT("/NormalInventory/Art/Materials/M_NI_HighlightOverlay.M_NI_HighlightOverlay")))
{
}

const FPrimaryAssetType UNI_ConfigDataAsset::PrimaryAssetType(TEXT("NI_ConfigDataAsset"));

FPrimaryAssetId UNI_ConfigDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(PrimaryAssetType, GetFName());
}

FNI_FeatureConfig UNI_ConfigDataAsset::MakeRealisticPreset()
{
	FNI_FeatureConfig Preset;
	Preset.StorageAndOrganization.GlobalMaxStackSizeScale = 1.0f;
	Preset.InteractionAndContainer.GlobalInteractionDistanceScale = 0.85f;
	Preset.InteractionAndContainer.bEnableInteractionLineOfSightCheck = true;
	Preset.ShopAndEconomy.GlobalShopBuyPriceScale = 1.25f;
	Preset.ShopAndEconomy.GlobalShopSellPriceScale = 0.6f;
	Preset.ItemStateAndEquipment.bEnableDurabilityConsumption = true;
	Preset.ItemStateAndEquipment.GlobalDurabilityLossScale = 1.5f;
	Preset.ItemStateAndEquipment.bEnableMagazineAmmoConsumption = true;
	return Preset;
}

FNI_FeatureConfig UNI_ConfigDataAsset::MakeArcadePreset()
{
	FNI_FeatureConfig Preset;
	Preset.StorageAndOrganization.GlobalMaxStackSizeScale = 2.0f;
	Preset.InteractionAndContainer.GlobalInteractionDistanceScale = 1.5f;
	Preset.InteractionAndContainer.bEnableInteractionLineOfSightCheck = false;
	Preset.ShopAndEconomy.GlobalShopBuyPriceScale = 0.8f;
	Preset.ShopAndEconomy.GlobalShopSellPriceScale = 1.0f;
	Preset.ItemStateAndEquipment.bEnableDurabilityConsumption = false;
	Preset.ItemStateAndEquipment.GlobalDurabilityLossScale = 0.0f;
	Preset.ItemStateAndEquipment.bEnableMagazineAmmoConsumption = false;
	return Preset;
}

FNI_FeatureConfig UNI_ConfigDataAsset::MakeMinimalPerformancePreset()
{
	FNI_FeatureConfig Preset;
	Preset.InteractionAndContainer.bEnableInteractionLineOfSightCheck = false;
	Preset.ItemStateAndEquipment.bEnableHeldItemVisuals = false;
	Preset.WorldDropAndPickup.bEnablePickupActorPreloading = false;
	Preset.NetworkAndPersistence.bEnableClientOptimisticPrediction = false;
	return Preset;
}
