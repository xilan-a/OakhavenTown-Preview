// Copyright @Cooker Dev

#include "Settings/MGC_ConfigDataAsset.h"

FPrimaryAssetId UMGC_ConfigDataAsset::GetPrimaryAssetId() const
{
	return FPrimaryAssetId(TEXT("MGC_ConfigDataAsset"), GetFName());
}
